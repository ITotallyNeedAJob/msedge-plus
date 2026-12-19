// SPDX-License-Identifier: MIT
// Parent-side launcher for a fail-closed, single-shot static content process.
#include <array>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>

#include "edgehtml/content_process.h"

#include "edgehtml/csp.h"
#include "edgehtml/detail/sandbox_wire.h"

#ifdef EDGEHTML_HAVE_CONTENT_SANDBOX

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

bool header_name_is(const std::string& name, const char* expected) {
  std::size_t i = 0;
  for (; i < name.size() && expected[i]; ++i) {
    char a = name[i];
    if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
    char b = expected[i];
    if (b >= 'A' && b <= 'Z') b = static_cast<char>(b - 'A' + 'a');
    if (a != b) return false;
  }
  return i == name.size() && expected[i] == 0;
}

// The isolated helper receives "csp\0markup" so it can enforce the document's
// Content-Security-Policy while parsing and running scripts.
std::string document_payload(const edgehtml::NetResponse& document) {
  std::string csp;
  for (const auto& header : document.headers) {
    if (!header_name_is(header.name, "Content-Security-Policy")) continue;
    if (!csp.empty()) csp += ", ";
    const std::size_t room =
        edgehtml::ContentSecurityPolicy::kMaxHeaderBytes > csp.size()
            ? edgehtml::ContentSecurityPolicy::kMaxHeaderBytes - csp.size()
            : 0;
    csp.append(header.value, 0, std::min(room, header.value.size()));
    if (csp.size() >= edgehtml::ContentSecurityPolicy::kMaxHeaderBytes) break;
  }
  std::string payload;
  payload.reserve(csp.size() + 1 + document.body.size());
  payload += csp;
  payload.push_back('\0');
  payload += document.body;
  return payload;
}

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

std::string content_executable(bool scripts = false) {
  std::error_code ec;
  auto path = std::filesystem::read_symlink("/proc/self/exe", ec);
  if (ec || !path.is_absolute()) return {};
  const auto dir = path.parent_path();
  const auto* name = scripts ? "msedge-script-content" : "msedge-content";
  for (const auto& candidate : {dir / name, dir.parent_path() / "lib/msedge+" / name}) {
    if (std::filesystem::is_regular_file(candidate, ec)) return candidate.string();
  }
  return {};
}

struct FrameRequest {
  int width;
  int viewport_height;
  bool allow_assets;
  bool scripts = false;
};

pid_t spawn_content(const std::string& helper, int input, int output, int errors,
                    const edgehtml::NetResponse* document = nullptr,
                    const FrameRequest* frame = nullptr) {
  // Fontconfig and FreeType need read-only access to system font metadata and
  // face files. The rest of the host filesystem stays absent from this mount
  // namespace; seccomp permits only read-only opens of what remains.
  std::vector<std::string> command = {
    kBubblewrap, "--unshare-user", "--unshare-pid", "--unshare-net", "--unshare-ipc",
    "--unshare-uts", "--disable-userns", "--assert-userns-disabled", "--die-with-parent",
    "--new-session", "--cap-drop", "ALL", "--clearenv", "--setenv", "LANG", "C",
    "--ro-bind", "/usr", "/usr", "--symlink", "usr/lib", "/lib",
    "--symlink", "usr/lib", "/lib64",
    "--ro-bind-try", "/etc/fonts", "/etc/fonts",
    "--ro-bind-try", "/var/cache/fontconfig", "/var/cache/fontconfig",
    "--ro-bind", helper, "/content"
  };
#ifdef EDGEHTML_QUICKJS_BUNDLE_PATH
  if (frame && frame->scripts) {
    std::error_code ec;
    const auto sibling = std::filesystem::path(helper).parent_path() / EDGEHTML_QUICKJS_SONAME;
    const auto library = std::filesystem::is_regular_file(sibling, ec) ? sibling.string()
                                                                    : EDGEHTML_QUICKJS_BUNDLE_PATH;
    command.insert(command.end(), {"--ro-bind", library, "/runtime/" EDGEHTML_QUICKJS_SONAME,
                                    "--setenv", "LD_LIBRARY_PATH", "/runtime"});
  }
#endif
  command.insert(command.end(), {"--remount-ro", "/", "--chdir", "/", "--", "/content"});
  if (document) {
    command.push_back(frame ? (frame->scripts ? "--script-frame" : "--frame") : "--brokered");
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
  ~ContentProcess() { terminate(); }
  void terminate() {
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

bool clean_wire_text(std::string_view text, std::size_t limit) {
  return text.size() <= limit &&
         std::none_of(text.begin(), text.end(), [](unsigned char c) { return c < 0x20 || c >= 0x7f; });
}

bool acceptable_asset_mime(const std::string& content_type, bool script) {
  if (content_type.size() > sandbox_wire::kMimeMax ||
      std::any_of(content_type.begin(), content_type.end(), [](unsigned char c) { return c < 32 || c >= 127; }))
    return false;
  auto type = content_type.substr(0, content_type.find(';'));
  while (!type.empty() && type.back() == ' ') type.pop_back();
  if (script) return edgehtml::is_classic_javascript_mime(type);
  for (auto& c : type) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  return type == "text/css" || (type.size() > 6 && type.compare(0, 6, "image/") == 0);
}

struct AssetBudget {
  std::size_t bytes = 8u * 1024u * 1024u;
  unsigned requests = 0;
  std::size_t script_bytes = sandbox_wire::kScriptBudget;
  unsigned script_requests = 0;
};

bool serve_asset(const Channel& channel, const sandbox_wire::Header& header,
                 const std::string& origin, edgehtml::ResourceFetcher& fetcher,
                 bool enabled, AssetBudget& budget, bool startup_scripts = false,
                 bool fetch_enabled = false) {
  using namespace sandbox_wire;
  auto read = [&](char* data, std::size_t size) { return channel.read(data, size); };
  auto write = [&](const char* data, std::size_t size) { return channel.write(data, size); };
  if (header.kind == Kind::GetFetch) {
    if (!fetch_enabled || ++budget.requests > kRequestMax) return false;
    std::string url;
    if (!read_payload(read, header, kUrlMax, url)) return false;
    const auto ms = remaining_ms(channel.deadline);
    if (ms <= 0) return false;
    const auto fetch_url = url.substr(0, url.find('#'));
    const auto limit = std::min(budget.bytes, kAssetMax);
    const bool same_origin = edgehtml::http_origin_key(fetch_url) == origin;
    if (limit && edgehtml::is_http_or_https_url(fetch_url)) {
      edgehtml::NetRequestOptions options;
      options.allow_file = false;
      options.use_cache = false;
      options.follow_redirects = false;
      // Isolated script fetch is credentialless, like the rest of the broker.
      options.allow_cookies = false;
      options.max_bytes = limit;
      options.timeout_ms = std::min(ms, 2500);
      options.connect_timeout_ms = std::min(ms, 1500);
      if (!same_origin) options.headers.push_back(edgehtml::HttpHeader{"Origin", origin});
      auto response = fetcher.fetch(fetch_url, options);
      budget.bytes -= std::min(budget.bytes, response.body.size());
      const bool status = (response.status_code >= 200 && response.status_code < 300) ||
                          (response.status_code >= 400 && response.status_code < 600);
      // Cross-origin reads require a matching CORS response; requests stay
      // credentialless and never follow redirects.
      const bool cors_ok = same_origin ||
          edgehtml::cors_origin_allowed(
              response.header_value("Access-Control-Allow-Origin"), origin);
      if (status && response.body.size() <= limit &&
          clean_wire_text(response.final_url, kUrlMax) &&
          clean_wire_text(response.content_type, kMimeMax) &&
          edgehtml::is_http_or_https_url(response.final_url) && cors_ok &&
          (same_origin ? edgehtml::http_origin_key(response.final_url) == origin
                       : true)) {
        const auto words = encode_words<1>({static_cast<std::uint32_t>(response.status_code)});
        std::string payload(words.begin(), words.end());
        payload += response.final_url;
        payload.push_back('\0');
        payload += response.content_type;
        payload.push_back('\0');
        payload += response.body;
        return write_packet(write, Kind::FetchResponse, payload);
      }
    }
    return write_packet(write, Kind::Denied, {});
  }
  const bool script = header.kind == Kind::GetScript;
  if ((!script && header.kind != Kind::Get) || (script && !startup_scripts) ||
      ++budget.requests > kRequestMax) return false;
  const bool within_script_count = !script || ++budget.script_requests <= kScriptRequestMax;
  std::string url;
  if (!read_payload(read, header, kUrlMax, url)) return false;
  const auto ms = remaining_ms(channel.deadline);
  if (ms <= 0) return false;
  const auto limit = script ? std::min({budget.bytes, budget.script_bytes, kScriptMax})
                            : std::min(budget.bytes, kAssetMax);
  if ((script ? within_script_count : enabled) && limit && edgehtml::http_origin_key(url) == origin) {
    edgehtml::NetRequestOptions options;
    options.allow_file = false;
    options.use_cache = false;
    options.follow_redirects = false;
    // Subresource/script brokering never forwards or accepts session cookies.
    options.allow_cookies = false;
    options.max_bytes = limit;
    options.timeout_ms = std::min(ms, 2500);
    options.connect_timeout_ms = std::min(ms, 1500);
    auto response = fetcher.fetch(url.substr(0, url.find('#')), options);
    budget.bytes -= std::min(budget.bytes, response.body.size());
    if (script) budget.script_bytes -= std::min(budget.script_bytes, response.body.size());
    if (response.ok && response.body.size() <= limit && acceptable_asset_mime(response.content_type, script) &&
        edgehtml::http_origin_key(response.final_url) == origin) {
      return write_packet(write, Kind::Asset, response.content_type + '\0' + response.body);
    }
  }
  return write_packet(write, Kind::Denied, {});
}

bool receive_child_frame(const Channel& channel, sandbox_wire::Header header,
                         const FrameRequest& wanted, edgehtml::ContentFrame& frame) {
  using namespace sandbox_wire;
  auto read = [&](char* data, std::size_t size) { return channel.read(data, size); };
  edgehtml::ContentFrame candidate;
  std::string metadata;
  if (!read_payload(read, header, kMetadataMax, metadata) || !decode_frame(metadata, candidate) ||
      candidate.width != static_cast<unsigned>(wanted.width) ||
      candidate.height != std::max(static_cast<unsigned>(wanted.viewport_height),
                                   std::min(candidate.content_height, kDimensionMax))) return false;
  const std::size_t count = std::size_t{candidate.width} * candidate.height;
  if (!read_header(read, header) || header.kind != Kind::Pixels ||
      header.size != count * sizeof(std::uint32_t) || header.size > kPixelsMax) return false;
  candidate.pixels.resize(count);
  if (!read(reinterpret_cast<char*>(candidate.pixels.data()), header.size)) return false;
  frame = std::move(candidate);
  return true;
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
  if (!write_packet(write, Kind::Document, document_payload(document)))
    return false;
  AssetBudget budget;
  for (;;) {
    Header header{};
    if (!read_header(read, header)) return false;
    if (header.kind == Kind::Png && png && !wanted)
      return read_payload(read, header, kImageMax, *png) && process.wait(channel.deadline, &fetcher);
    if (header.kind == Kind::Frame && frame && wanted) {
      edgehtml::ContentFrame candidate;
      if (!receive_child_frame(channel, header, *wanted, candidate) ||
          !process.wait(channel.deadline, &fetcher)) return false;
      *frame = std::move(candidate);
      return true;
    }
    if (!serve_asset(channel, header, origin, fetcher, !wanted || wanted->allow_assets, budget))
      return false;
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

namespace edgehtml {

struct RemoteScriptSession::Impl {
  ResourceFetcher& broker;
#ifdef EDGEHTML_HAVE_CONTENT_SANDBOX
  Fd channel_fd{-1};
  ContentProcess process{-1};
  FrameRequest view{0, 0, false, true};
  std::string origin;
  std::string document_url;
  AssetBudget budget;
#endif
  explicit Impl(ResourceFetcher& fetcher) : broker(fetcher) {}

  bool exchange(sandbox_wire::Kind command, std::string_view payload,
                RemoteScriptUpdate& update, std::string& error) {
#ifdef EDGEHTML_HAVE_CONTENT_SANDBOX
    using namespace sandbox_wire;
    const bool initial = command == Kind::Document;
    const Channel channel{channel_fd.fd, Clock::now() +
        (initial ? std::chrono::milliseconds(6000) : std::chrono::milliseconds(2000)), broker};
    auto read = [&](char* data, std::size_t size) { return channel.read(data, size); };
    auto write = [&](const char* data, std::size_t size) { return channel.write(data, size); };
    auto operation = [&] {
      if (process.pid < 0 || !write_packet(write, command, payload)) return false;
      RemoteScriptUpdate candidate;
      for (;;) {
        Header header{};
        if (!read_header(read, header)) return false;
        if (header.kind == Kind::Frame && !candidate.frame) {
          candidate.frame.emplace();
          if (!receive_child_frame(channel, header, view, *candidate.frame)) return false;
        } else if (header.kind == Kind::FormRequest) {
          if (command != Kind::Click || candidate.form_submission) return false;
          std::string body;
          edgehtml::FormSubmission parsed;
          if (!read_payload(read, header, kMetadataMax, body) ||
              !decode_form_submission(body, parsed)) return false;
          // The helper is untrusted: only a validated same-origin, bounded
          // submission may ever cause a navigation in the tab worker.
          if (edgehtml::validate_form_submission(parsed, document_url))
            candidate.form_submission = std::move(parsed);
        } else if (header.kind == Kind::CookieRequest) {
          if (command != Kind::Document && command != Kind::Click &&
              command != Kind::Tick) return false;
          std::string payload;
          if (!read_payload(read, header, kUrlMax + 8, payload)) return false;
          std::string reply;
          const auto separator = payload.find('\0');
          const std::string op = payload.substr(0, separator);
          if (auto jar = broker.cookie_jar();
              jar && !origin.empty() && edgehtml::http_origin_key(document_url) == origin) {
            if (op == "get") {
              reply = jar->script_cookie_header(document_url);
            } else if (op == "set" && separator != std::string::npos) {
              jar->set_script_cookie(document_url,
                                     payload.substr(separator + 1));
            }
          }
          if (!write_packet(write, Kind::CookieReply, reply)) return false;
        } else if (header.kind == Kind::State) {
          if ((initial || command == Kind::View) && !candidate.frame) return false;
          std::string body;
          std::array<std::uint32_t, 2> words;
          if (!read_payload(read, header, 8, body) || !decode_words(body, words) || words[0] > 1 ||
              (words[0] && command != Kind::Click) ||
              (words[1] != kNoTimer && words[1] > kLongestTimer)) return false;
          candidate.default_prevented = words[0] == 1;
          if (words[1] != kNoTimer) candidate.next_timer_ms = std::max(16u, words[1]);
          update = std::move(candidate);
          return true;
        } else if (candidate.frame || !serve_asset(channel, header, origin, broker,
                                                   view.allow_assets, budget, initial, true)) {
          return false;
        }
      }
    };
    if (operation()) { error.clear(); return true; }
    // Close the only IPC descriptor and kill/reap the worker on every broken,
    // cancelled or timed-out exchange. Keep the caller's last checked frame.
    if (channel_fd.fd >= 0) { close(channel_fd.fd); channel_fd.fd = -1; }
    process.terminate();
    error = broker.cancelled() ? "Loading stopped" :
        "Isolated script process failed or exceeded its deadline; reload to restart it.";
    return false;
#else
    (void)command; (void)payload; (void)update;
    error = "Isolated remote scripts are unavailable in this build.";
    return false;
#endif
  }
};

RemoteScriptSession::RemoteScriptSession(ResourceFetcher& broker) : impl_(std::make_unique<Impl>(broker)) {}
RemoteScriptSession::~RemoteScriptSession() = default;

bool RemoteScriptSession::start(const NetResponse& document, int width, int height, bool load_assets,
                                RemoteScriptUpdate& update, std::string& error) {
#if defined(EDGEHTML_HAVE_CONTENT_SANDBOX) && defined(EDGEHTML_HAVE_REMOTE_INTERPRETER)
  using namespace sandbox_wire;
  if (impl_->process.pid >= 0) { error = "An isolated script process is already running."; return false; }
  impl_->origin = http_origin_key(document.final_url);
  impl_->document_url = document.final_url;
  if (!document.ok || impl_->origin.empty() || document.body.size() > kDocumentMax ||
      document.content_type.size() > kMimeMax || document.content_type.find('\0') != std::string::npos ||
      width < 1 || width > static_cast<int>(kDimensionMax) ||
      height < 1 || height > static_cast<int>(kDimensionMax)) {
    error = "Invalid document or viewport for isolated scripts.";
    return false;
  }
  const auto helper = content_executable(true);
  const Fd errors(open("/dev/null", O_WRONLY | O_CLOEXEC));
  int pair[2];
  if (helper.empty() || access(kBubblewrap, X_OK) != 0 || errors.fd < 3 ||
      socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, pair) != 0) {
    error = "Isolated scripts need Bubblewrap and the content helper.";
    return false;
  }
  Fd child(pair[1]);
  impl_->channel_fd.fd = pair[0];
  impl_->view = {width, height, load_assets, true};
  impl_->budget = {};
  impl_->process.pid = spawn_content(helper, child.fd, child.fd, errors.fd, &document, &impl_->view);
  close(child.fd);
  child.fd = -1;
  return impl_->exchange(Kind::Document, document_payload(document), update,
                         error);
#else
  (void)document; (void)width; (void)height; (void)load_assets; (void)update;
  error = "Isolated remote scripts require the Linux QuickJS-NG content helper.";
  return false;
#endif
}

bool RemoteScriptSession::click(std::uint32_t x, std::uint32_t y,
                                RemoteScriptUpdate& update, std::string& error) {
  const auto packet = sandbox_wire::encode_words<2>({x, y});
  return impl_->exchange(sandbox_wire::Kind::Click, {packet.data(), packet.size()}, update, error);
}

bool RemoteScriptSession::tick(RemoteScriptUpdate& update, std::string& error) {
  return impl_->exchange(sandbox_wire::Kind::Tick, {}, update, error);
}

bool RemoteScriptSession::resize(int width, int height, bool load_assets,
                                 RemoteScriptUpdate& update, std::string& error) {
  using namespace sandbox_wire;
  if (width < 1 || width > static_cast<int>(kDimensionMax) ||
      height < 1 || height > static_cast<int>(kDimensionMax)) {
    error = "Invalid viewport for isolated scripts.";
    return false;
  }
#ifdef EDGEHTML_HAVE_CONTENT_SANDBOX
  impl_->view = {width, height, load_assets, true};
#endif
  const auto packet = encode_words<3>({static_cast<std::uint32_t>(width),
                                      static_cast<std::uint32_t>(height), load_assets ? 1u : 0u});
  return impl_->exchange(Kind::View, {packet.data(), packet.size()}, update, error);
}
}  // namespace edgehtml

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
