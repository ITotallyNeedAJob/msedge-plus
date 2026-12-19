// SPDX-License-Identifier: MIT
// Parent-side launcher for a fail-closed, single-shot static content process.
#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>

#ifdef EDGEHTML_HAVE_CONTENT_SANDBOX
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
constexpr std::size_t kMaxInput = 8u * 1024u * 1024u;
constexpr std::size_t kMaxOutput = 4u * 1024u * 1024u;
constexpr char kBubblewrap[] = "/usr/bin/bwrap";

struct Fd {
  explicit Fd(int d) : fd(d) {}
  ~Fd() { if (fd >= 0) close(fd); }
  Fd(const Fd&) = delete;
  Fd& operator=(const Fd&) = delete;
  int fd;
};

bool copy_input(std::istream& stream, int fd) {
  std::array<char, 16384> buffer;
  std::size_t total = 0;
  while (stream) {
    stream.read(buffer.data(), buffer.size());
    auto remaining = static_cast<std::size_t>(stream.gcount());
    if (remaining > kMaxInput - total) return false;
    total += remaining;
    auto* data = buffer.data();
    while (remaining) {
      const auto n = write(fd, data, remaining);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) return false;
      remaining -= n;
      data += n;
    }
  }
  return stream.eof() && !stream.bad() && lseek(fd, 0, SEEK_SET) == 0 &&
         fcntl(fd, F_ADD_SEALS, F_SEAL_WRITE | F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL) == 0;
}

std::string content_executable() {
  std::error_code ec;
  auto path = std::filesystem::read_symlink("/proc/self/exe", ec);
  if (ec || !path.is_absolute()) return {};
  const auto dir = path.parent_path();
  for (const auto& candidate : {dir / "msedge-content",
                                dir.parent_path() / "lib/msedge+/msedge-content"}) {
    if (std::filesystem::is_regular_file(candidate, ec)) return candidate.string();
  }
  return {};
}

bool run_content(const std::string& helper, int input, int output, int errors) {
  std::vector<std::string> command = {
    kBubblewrap, "--unshare-user", "--unshare-pid", "--unshare-net", "--unshare-ipc",
    "--unshare-uts", "--disable-userns", "--assert-userns-disabled", "--die-with-parent",
    "--new-session", "--cap-drop", "ALL", "--clearenv", "--setenv", "LANG", "C",
    "--ro-bind", "/usr", "/usr", "--symlink", "usr/lib", "/lib",
    "--symlink", "usr/lib", "/lib64", "--ro-bind", helper, "/content",
    "--remount-ro", "/", "--chdir", "/", "--", "/content"
  };
  std::vector<char*> args;
  for (auto& argument : command) args.push_back(argument.data());
  args.push_back(nullptr);
  char lang[] = "LANG=C";
  char* const environment[] = {lang, nullptr};

  posix_spawn_file_actions_t actions;
  if (posix_spawn_file_actions_init(&actions) != 0) return false;
  pid_t pid = -1;
  const bool spawned = posix_spawn_file_actions_adddup2(&actions, input, STDIN_FILENO) == 0 &&
      posix_spawn_file_actions_adddup2(&actions, output, STDOUT_FILENO) == 0 &&
      posix_spawn_file_actions_adddup2(&actions, errors, STDERR_FILENO) == 0 &&
      posix_spawn_file_actions_addclosefrom_np(&actions, 3) == 0 &&
      posix_spawn(&pid, kBubblewrap, &actions, nullptr, args.data(), environment) == 0;
  posix_spawn_file_actions_destroy(&actions);
  if (!spawned) return false;

  // Also require a wall-clock deadline so a hung launcher cannot hang the UI.
  const Fd pidfd(static_cast<int>(syscall(SYS_pidfd_open, pid, 0)));
  pollfd ready{pidfd.fd, POLLIN, 0};
  const bool finished = pidfd.fd >= 0 && poll(&ready, 1, 10000) == 1 && (ready.revents & POLLIN);
  if (!finished) kill(pid, SIGKILL);
  int status = 0;
  pid_t reaped;
  do { reaped = waitpid(pid, &status, 0); } while (reaped < 0 && errno == EINTR);
  return finished && reaped == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
}  // namespace
#endif

int cmd_sandbox_render(int argc, char** argv) {
  if (argc != 4 || std::string(argv[2]) == "--help") {
    std::cerr << "usage: msedge+ sandbox-render <local-html-file|-> <output.png>\n";
    return argc == 3 && std::string(argv[2]) == "--help" ? 0 : 2;
  }
#ifdef EDGEHTML_HAVE_CONTENT_SANDBOX
  const auto helper = content_executable();
  if (helper.empty() || access(kBubblewrap, X_OK) != 0) {
    std::cerr << "Content sandbox unavailable: need msedge-content and /usr/bin/bwrap.\n";
    return 1;
  }
  const Fd input(memfd_create("msedge-content-input", MFD_CLOEXEC | MFD_ALLOW_SEALING));
  const Fd output(memfd_create("msedge-content-output", MFD_CLOEXEC));
  const Fd errors(open("/dev/null", O_WRONLY | O_CLOEXEC));
  if (input.fd < 0 || output.fd < 0 || errors.fd < 0) return 1;
  std::ifstream file;
  if (std::strcmp(argv[2], "-") != 0) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(argv[2], ec)) {
      std::cerr << "Sandbox render needs a local HTML file or stdin.\n";
      return 1;
    }
    file.open(argv[2], std::ios::binary);
    if (!file) return 1;
  }
  if (!copy_input(file.is_open() ? static_cast<std::istream&>(file) : std::cin, input.fd)) {
    std::cerr << "Could not read input or it exceeded 8 MiB.\n";
    return 1;
  }
  if (!run_content(helper, input.fd, output.fd, errors.fd)) {
    std::cerr << "Content sandbox could not start or the render failed. No unsandboxed fallback.\n";
    return 1;
  }
  struct stat st{};
  if (fstat(output.fd, &st) != 0 || st.st_size < 8 ||
      static_cast<std::uintmax_t>(st.st_size) > kMaxOutput ||
      lseek(output.fd, 0, SEEK_SET) != 0) return 1;
  std::string bytes(static_cast<std::size_t>(st.st_size), '\0');
  std::size_t used = 0;
  while (used < bytes.size()) {
    const auto n = read(output.fd, bytes.data() + used, bytes.size() - used);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return 1;
    used += n;
  }
  constexpr char png_magic[] = "\x89PNG\r\n\x1a\n";
  if (bytes.compare(0, 8, png_magic, 8) != 0) return 1;
  std::ofstream out(argv[3], std::ios::binary);
  out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
  out.close();
  return out ? 0 : 1;
#else
  std::cerr << "Content sandbox unavailable in this build.\n";
  return 1;
#endif
}
