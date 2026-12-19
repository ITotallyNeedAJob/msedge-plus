// SPDX-License-Identifier: MIT
// Parent-side launcher for a fail-closed, single-shot static content process.
#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>

#include "edgehtml/content_process.h"

#ifdef EDGEHTML_HAVE_CONTENT_SANDBOX
#include "edgehtml/detail/sandbox_wire.h"

#include <algorithm>
#include <chrono>
#include <cerrno>
#include <cstring>
#include <filesystem>
#include <vector>

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/wait.h>
#include <unistd.h>

namespace {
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
    if (remaining > sandbox_wire::kDocumentMax - total) return false;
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

struct FrameRequest {
  int width;
  int viewport_height;
  bool allow_assets;
};

pid_t spawn_content(const std::string& helper, int input, int output, int errors,
                    const edgehtml::NetResponse* document = nullptr,
                    const FrameRequest* frame = nullptr) {
  std::vector<std::string> command = {
    kBubblewrap, "--unshare-user", "--unshare-pid", "--unshare-net", "--unshare-ipc",
    "--unshare-uts", "--disable-userns", "--assert-userns-disabled", "--die-with-parent",
    "--new-session", "--cap-drop", "ALL", "--clearenv", "--setenv", "LANG", "C",
    "--ro-bind", "/usr", "/usr", "--symlink", "usr/lib", "/lib",
    "--symlink", "usr/lib", "/lib64", "--ro-bind", helper, "/content",
    "--remount-ro", "/", "--chdir", "/", "--", "/content"
  };
  if (document) {
    command.push_back(frame ? "--frame" : "--brokered");
    command.push_back(document->final_url);
    command.push_back(document->content_type);
    if (frame) {
      command.push_back(std::to_string(frame->width));
      command.push_back(std::to_string(frame->viewport_height));
      command.push_back(frame->allow_assets ? "1" : "0");
    }
  }
  std::vector<char*> args;
  for (auto& argument : command) args.push_back(argument.data());
  args.push_back(nullptr);
  char lang[] = "LANG=C";
  char* const environment[] = {lang, nullptr};

  posix_spawn_file_actions_t actions;
  if (posix_spawn_file_actions_init(&actions) != 0) return -1;
  pid_t pid = -1;
  const bool spawned = posix_spawn_file_actions_adddup2(&actions, input, STDIN_FILENO) == 0 &&
      posix_spawn_file_actions_adddup2(&actions, output, STDOUT_FILENO) == 0 &&
      posix_spawn_file_actions_adddup2(&actions, errors, STDERR_FILENO) == 0 &&
      posix_spawn_file_actions_addclosefrom_np(&actions, 3) == 0 &&
      posix_spawn(&pid, kBubblewrap, &actions, nullptr, args.data(), environment) == 0;
  posix_spawn_file_actions_destroy(&actions);
  return spawned ? pid : -1;
}

using Clock = std::chrono::steady_clock;
int remaining_ms(Clock::time_point deadline) {
  return static_cast<int>(std::max(0LL, static_cast<long long>(
      std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count())));
}

bool wait_ready(int fd, short events, Clock::time_point deadline,
                const edgehtml::ResourceFetcher* broker = nullptr) {
  if (fd < 0) return false;
  for (;;) {
    const auto remaining = remaining_ms(deadline);
    if (remaining <= 0 || (broker && broker->cancelled())) return false;
    pollfd ready{fd, events, 0};
    const int n = poll(&ready, 1, broker ? std::min(remaining, 50) : remaining);
    if ((n < 0 && errno == EINTR) || (n == 0 && broker)) continue;
    return n == 1 && (ready.revents & events);
  }
}

struct ContentProcess {
  pid_t pid;
  explicit ContentProcess(pid_t value) : pid(value) {}
  ContentProcess(const ContentProcess&) = delete;
  ContentProcess& operator=(const ContentProcess&) = delete;
  ~ContentProcess() {
    if (pid >= 0) {
      kill(pid, SIGKILL);
      reap();
    }
  }
  bool wait(Clock::time_point deadline, const edgehtml::ResourceFetcher* broker = nullptr) {
    if (pid < 0) return false;
    const Fd pidfd(static_cast<int>(syscall(SYS_pidfd_open, pid, 0)));
    return wait_ready(pidfd.fd, POLLIN, deadline, broker) && reap();
  }
 private:
  bool reap() {
    int status = 0;
    pid_t reaped;
    do { reaped = waitpid(pid, &status, 0); } while (reaped < 0 && errno == EINTR);
    const bool ok = reaped == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
    pid = -1;
    return ok;
  }
};

struct Channel {
  int fd;
  Clock::time_point deadline;
  const edgehtml::ResourceFetcher& broker;
  bool read(char* data, std::size_t size) const {
    while (size) {
      if (!wait_ready(fd, POLLIN, deadline, &broker)) return false;
      const auto n = recv(fd, data, size, MSG_DONTWAIT);
      if (n < 0 && (errno == EAGAIN || errno == EINTR)) continue;
      if (n <= 0) return false;
      data += n;
      size -= static_cast<std::size_t>(n);
    }
    return true;
  }
  bool write(const char* data, std::size_t size) const {
    while (size) {
      if (!wait_ready(fd, POLLOUT, deadline, &broker)) return false;
      const auto n = send(fd, data, size, MSG_DONTWAIT | MSG_NOSIGNAL);
      if (n < 0 && (errno == EAGAIN || errno == EINTR)) continue;
      if (n <= 0) return false;
      data += n;
      size -= static_cast<std::size_t>(n);
    }
    return true;
  }
};

bool acceptable_asset_mime(const std::string& content_type) {
  if (content_type.size() > sandbox_wire::kMimeMax ||
      std::any_of(content_type.begin(), content_type.end(), [](unsigned char c) { return c < 32 || c >= 127; }))
    return false;
  auto type = content_type.substr(0, content_type.find(';'));
  while (!type.empty() && type.back() == ' ') type.pop_back();
  for (auto& c : type) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  return type == "text/css" || (type.size() > 6 && type.compare(0, 6, "image/") == 0);
}

bool run_brokered(const std::string& helper, int errors, const std::string& origin,
                  const edgehtml::NetResponse& document, edgehtml::ResourceFetcher& fetcher,
                  std::string* png, const FrameRequest* wanted = nullptr,
                  edgehtml::ContentFrame* frame = nullptr) {
  using namespace sandbox_wire;
  int pair[2];
  if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair) != 0) return false;
  const Fd parent(pair[0]);
  if (pair[1] < 3 || errors < 3) { close(pair[1]); return false; }
  ContentProcess process(spawn_content(helper, pair[1], pair[1], errors, &document, wanted));
  close(pair[1]);
  if (process.pid < 0) return false;
  const Channel channel{parent.fd, Clock::now() + std::chrono::seconds(12), fetcher};
  auto read = [&](char* data, std::size_t size) { return channel.read(data, size); };
  auto write = [&](const char* data, std::size_t size) { return channel.write(data, size); };
  if (!write_packet(write, Kind::Document, document.body)) return false;
  std::size_t budget = 8u * 1024u * 1024u;
  for (unsigned requests = 0;;) {
    Header header{};
    if (!read_header(read, header)) return false;
    if (header.kind == Kind::Png && png && !wanted)
      return read_payload(read, header, kImageMax, *png) && process.wait(channel.deadline, &fetcher);
    if (header.kind == Kind::Frame && frame && wanted) {
      edgehtml::ContentFrame candidate;
      std::string metadata;
      if (!read_payload(read, header, kMetadataMax, metadata) || !decode_frame(metadata, candidate) ||
          candidate.width != static_cast<unsigned>(wanted->width) ||
          candidate.height != std::max(static_cast<unsigned>(wanted->viewport_height),
                                      std::min(candidate.content_height, kDimensionMax))) return false;
      const std::size_t count = std::size_t{candidate.width} * candidate.height;
      if (!read_header(read, header) || header.kind != Kind::Pixels ||
          header.size != count * sizeof(std::uint32_t) || header.size > kPixelsMax) return false;
      candidate.pixels.resize(count); // Raw native-endian ARGB on the x86-64 worker; no decoder in the host.
      if (!read(reinterpret_cast<char*>(candidate.pixels.data()), header.size) ||
          !process.wait(channel.deadline, &fetcher)) return false;
      *frame = std::move(candidate);
      return true;
    }
    if (header.kind != Kind::Get || ++requests > kRequestMax) return false;
    std::string url;
    if (!read_payload(read, header, kUrlMax, url)) return false;
    const auto ms = remaining_ms(channel.deadline);
    if (ms <= 0) return false;
    if ((!wanted || wanted->allow_assets) && budget && edgehtml::http_origin_key(url) == origin) {
      edgehtml::NetRequestOptions options;
      options.allow_file = false;
      options.use_cache = false;
      options.follow_redirects = false;
      options.max_bytes = std::min(budget, kAssetMax);
      options.timeout_ms = std::min(ms, 2500);
      options.connect_timeout_ms = std::min(ms, 1500);
      auto response = fetcher.fetch(url.substr(0, url.find('#')), options);
      // Charge any bytes returned, even a failed transfer or denied media type.
      budget -= std::min(budget, response.body.size());
      if (response.ok && acceptable_asset_mime(response.content_type) &&
          edgehtml::http_origin_key(response.final_url) == origin) {
        std::string payload = response.content_type + '\0' + response.body;
        if (!write_packet(write, Kind::Asset, payload)) return false;
        continue;
      }
    }
    if (!write_packet(write, Kind::Denied, {})) return false;
  }
}
}  // namespace
#endif

bool edgehtml::render_remote_content(const NetResponse& document, ResourceFetcher& broker,
                                     int width, int viewport_height, bool load_assets,
                                     ContentFrame& frame, std::string& error) {
#ifdef EDGEHTML_HAVE_CONTENT_SANDBOX
  using namespace sandbox_wire;
  error.clear();
  const auto origin = http_origin_key(document.final_url);
  if (!document.ok || origin.empty() || document.body.size() > kDocumentMax ||
      document.content_type.size() > kMimeMax || document.content_type.find('\0') != std::string::npos ||
      width < 1 || width > static_cast<int>(kDimensionMax) ||
      viewport_height < 1 || viewport_height > static_cast<int>(kDimensionMax)) {
    error = "Invalid document or viewport for isolated rendering.";
    return false;
  }
  const auto helper = content_executable();
  const Fd errors(open("/dev/null", O_WRONLY | O_CLOEXEC));
  if (helper.empty() || access(kBubblewrap, X_OK) != 0 || errors.fd < 3) {
    error = "Content sandbox unavailable: install Bubblewrap and the content helper.";
    return false;
  }
  const FrameRequest wanted{width, viewport_height, load_assets};
  if (run_brokered(helper, errors.fd, origin, document, broker, nullptr, &wanted, &frame)) return true;
  error = broker.cancelled() ? "Loading stopped" : "Isolated renderer failed; no unsandboxed fallback.";
  return false;
#else
  (void)document; (void)broker; (void)width; (void)viewport_height; (void)load_assets; (void)frame;
  error = "Content sandbox unavailable in this build.";
  return false;
#endif
}

int cmd_sandbox_render(int argc, char** argv) {
  if (argc != 4 || std::string(argv[2]) == "--help") {
    std::cerr << "usage: msedge+ sandbox-render <local-html-file|http(s)-url|-> <output.png>\n";
    return argc == 3 && std::string(argv[2]) == "--help" ? 0 : 2;
  }
#ifdef EDGEHTML_HAVE_CONTENT_SANDBOX
  const auto helper = content_executable();
  if (helper.empty() || access(kBubblewrap, X_OK) != 0) {
    std::cerr << "Content sandbox unavailable: need msedge-content and /usr/bin/bwrap.\n";
    return 1;
  }
  const Fd errors(open("/dev/null", O_WRONLY | O_CLOEXEC));
  if (errors.fd < 3) return 1;
  std::string bytes;
  if (edgehtml::is_http_or_https_url(argv[2])) {
    using namespace sandbox_wire;
    if (edgehtml::http_origin_key(argv[2]).empty()) {
      std::cerr << "Invalid or unsupported HTTP(S) URL.\n";
      return 1;
    }
    edgehtml::ResourceFetcher fetcher;
    edgehtml::NetRequestOptions request;
    request.allow_file = false;
    request.use_cache = false;
    request.max_bytes = kDocumentMax;
    request.timeout_ms = 5000;
    request.connect_timeout_ms = 3000;
    auto document = fetcher.fetch(argv[2], request);
    const auto origin = edgehtml::http_origin_key(document.final_url);
    if (!document.ok || origin.empty() || document.content_type.size() > kMimeMax ||
        document.content_type.find('\0') != std::string::npos) {
      std::cerr << "Could not fetch the document for isolated rendering.\n";
      return 1;
    }
    if (!run_brokered(helper, errors.fd, origin, document, fetcher, &bytes)) {
      std::cerr << "Isolated render or resource exchange failed. No unsandboxed fallback.\n";
      return 1;
    }
  } else {
    const Fd input(memfd_create("msedge-content-input", MFD_CLOEXEC | MFD_ALLOW_SEALING));
    const Fd output(memfd_create("msedge-content-output", MFD_CLOEXEC));
    if (input.fd < 3 || output.fd < 3) return 1;
    std::ifstream file;
    if (std::strcmp(argv[2], "-") != 0) {
      std::error_code ec;
      if (!std::filesystem::is_regular_file(argv[2], ec)) {
        std::cerr << "Sandbox render needs an HTTP(S) URL, local HTML file or stdin.\n";
        return 1;
      }
      file.open(argv[2], std::ios::binary);
      if (!file) return 1;
    }
    if (!copy_input(file.is_open() ? static_cast<std::istream&>(file) : std::cin, input.fd)) {
      std::cerr << "Could not read input or it exceeded 8 MiB.\n";
      return 1;
    }
    ContentProcess process(spawn_content(helper, input.fd, output.fd, errors.fd));
    if (!process.wait(Clock::now() + std::chrono::seconds(10))) {
      std::cerr << "Content sandbox could not start or the render failed. No unsandboxed fallback.\n";
      return 1;
    }
    struct stat st{};
    if (fstat(output.fd, &st) != 0 || st.st_size < 8 ||
        static_cast<std::uintmax_t>(st.st_size) > sandbox_wire::kImageMax ||
        lseek(output.fd, 0, SEEK_SET) != 0) return 1;
    bytes.resize(static_cast<std::size_t>(st.st_size));
    std::size_t used = 0;
    while (used < bytes.size()) {
      const auto n = read(output.fd, bytes.data() + used, bytes.size() - used);
      if (n < 0 && errno == EINTR) continue;
      if (n <= 0) return 1;
      used += n;
    }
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
