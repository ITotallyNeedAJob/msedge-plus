// SPDX-License-Identifier: MIT
// Static content helper. Only the launcher is responsible for namespace setup.
#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <sstream>
#include <string>
#include <unordered_map>
#include <vector>
#include <optional>

#include <fcntl.h>
#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "edgehtml/detail/layout_hit.h"
#include "edgehtml/csp.h"
#include "edgehtml/detail/sandbox_wire.h"
#include "edgehtml/form.h"
#include "edgehtml/html_parser.h"
#include "edgehtml/page.h"
#ifdef EDGEHTML_CONTENT_SCRIPT_HELPER
#include "sandbox_script_runtime.h"
#endif

namespace {

bool limit(int resource, rlim_t value) {
  const rlimit pair{value, value};
  return setrlimit(resource, &pair) == 0;
}

bool restrict_worker(bool scripts) {
  if (!limit(RLIMIT_CPU, scripts ? 30 : 4) || !limit(RLIMIT_FSIZE, 4u * 1024u * 1024u) ||
      !limit(RLIMIT_AS, 512u * 1024u * 1024u) ||
      !limit(RLIMIT_DATA, 512u * 1024u * 1024u) || !limit(RLIMIT_CORE, 0)) return false;
  constexpr auto denied = SECCOMP_RET_ERRNO | EPERM;
#define ALLOW_SYSCALL(name) BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_##name, 0, 1), \
                           BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)
  // Allow memory, stream I/O, read-only system font/config access and basic
  // runtime bookkeeping only. No pathname writes, process creation, network
  // sockets, new namespaces or executable memory.
  constexpr unsigned kOpenWriteFlags =
      O_WRONLY | O_RDWR | O_CREAT | O_TRUNC | O_APPEND | O_TMPFILE;
  sock_filter rules[] = {
    BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, arch)),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, AUDIT_ARCH_X86_64, 1, 0),
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_KILL_PROCESS),
    BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, nr)),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_mmap, 1, 0),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_mprotect, 0, 4),
    BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, args[2])),
    BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, PROT_EXEC, 0, 1),
    BPF_STMT(BPF_RET | BPF_K, denied),
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_openat, 0, 4),
    BPF_STMT(BPF_LD | BPF_W | BPF_ABS, offsetof(seccomp_data, args[2])),
    BPF_JUMP(BPF_JMP | BPF_JSET | BPF_K, kOpenWriteFlags, 0, 1),
    BPF_STMT(BPF_RET | BPF_K, denied),
    BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW),
    ALLOW_SYSCALL(read), ALLOW_SYSCALL(write), ALLOW_SYSCALL(readv), ALLOW_SYSCALL(writev),
    ALLOW_SYSCALL(close), ALLOW_SYSCALL(lseek), ALLOW_SYSCALL(fstat),
    ALLOW_SYSCALL(pread64), ALLOW_SYSCALL(newfstatat), ALLOW_SYSCALL(statx),
    ALLOW_SYSCALL(access), ALLOW_SYSCALL(faccessat), ALLOW_SYSCALL(faccessat2),
    ALLOW_SYSCALL(readlink), ALLOW_SYSCALL(readlinkat), ALLOW_SYSCALL(getdents64),
    ALLOW_SYSCALL(fcntl), ALLOW_SYSCALL(getuid), ALLOW_SYSCALL(geteuid),
    ALLOW_SYSCALL(getgid), ALLOW_SYSCALL(getegid), ALLOW_SYSCALL(getpid),
    ALLOW_SYSCALL(gettid),
    ALLOW_SYSCALL(brk), ALLOW_SYSCALL(munmap), ALLOW_SYSCALL(mremap), ALLOW_SYSCALL(madvise),
    ALLOW_SYSCALL(futex), ALLOW_SYSCALL(clock_gettime), ALLOW_SYSCALL(getrandom),
    ALLOW_SYSCALL(rt_sigaction), ALLOW_SYSCALL(rt_sigprocmask), ALLOW_SYSCALL(rt_sigreturn),
    ALLOW_SYSCALL(exit), ALLOW_SYSCALL(exit_group),
    BPF_STMT(BPF_RET | BPF_K, denied),
  };
#undef ALLOW_SYSCALL
  sock_fprog policy{static_cast<unsigned short>(sizeof(rules) / sizeof(rules[0])), rules};
  return prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) == 0 &&
         prctl(PR_SET_SECCOMP, SECCOMP_MODE_FILTER, &policy) == 0;
}
bool receive(char* data, std::size_t size) {
  while (size) {
    auto n = read(STDIN_FILENO, data, size);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    data += n;
    size -= static_cast<std::size_t>(n);
  }
  return true;
}

bool transmit(const char* data, std::size_t size) {
  while (size) {
    auto n = write(STDOUT_FILENO, data, size);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) return false;
    data += n;
    size -= static_cast<std::size_t>(n);
  }
  return true;
}

edgehtml::Rect intersect(const edgehtml::Rect& a, const edgehtml::Rect& b) {
  const auto x = std::max(a.x, b.x);
  const auto y = std::max(a.y, b.y);
  return {x, y, std::min(a.right(), b.right()) - x, std::min(a.bottom(), b.bottom()) - y};
}

struct HitRegions {
  edgehtml::ContentFrame frame;
  std::string_view document_url;
  const edgehtml::Node* document = nullptr;
  std::vector<const edgehtml::Node*> submitted_controls;

  void collect_form(const edgehtml::Node* control, const edgehtml::Rect& box) {
    using namespace sandbox_wire;
    if (!document || !control || frame.forms.size() >= kFormActionMax ||
        std::find(submitted_controls.begin(), submitted_controls.end(), control) !=
            submitted_controls.end()) return;
    submitted_controls.push_back(control);
    const auto* form = edgehtml::form_owner(*control, *document);
    if (!form) return;
    const auto submission = edgehtml::build_form_submission(
        *document, *form, control, std::string(document_url),
        static_cast<int>(std::max(0.0f, std::floor(box.w / 2))),
        static_cast<int>(std::max(0.0f, std::floor(box.h / 2))));
    if (!submission.valid) return;
    const auto left = static_cast<std::uint32_t>(std::clamp(
        std::floor(box.x), 0.0f, static_cast<float>(frame.width)));
    const auto top = static_cast<std::uint32_t>(std::clamp(
        std::floor(box.y), 0.0f, static_cast<float>(frame.height)));
    const auto right = static_cast<std::uint32_t>(std::clamp(
        std::ceil(box.right()), 0.0f, static_cast<float>(frame.width)));
    const auto bottom = static_cast<std::uint32_t>(std::clamp(
        std::ceil(box.bottom()), 0.0f, static_cast<float>(frame.height)));
    if (left >= right || top >= bottom) return;
    frame.forms.push_back({left, top, right, bottom, submission.method,
                           submission.url, submission.body,
                           submission.content_type});
  }

  void collect_node(const edgehtml::Node* node, const edgehtml::Rect& bounds,
                    const edgehtml::Rect& clip, bool text) {
    using namespace sandbox_wire;
    if (!node || !(std::isfinite(bounds.x) && std::isfinite(bounds.y) &&
                   std::isfinite(bounds.right()) && std::isfinite(bounds.bottom()))) return;
    const auto box = intersect(bounds, clip);
    if (!(box.w > 0 && box.h > 0)) return;
    if (node->is_element() && edgehtml::is_submit_control(*node))
      collect_form(node, box);
    bool found_link = false;
    for (auto* n = node; n && !n->is_document(); n = n->parent()) {
      if (!n->is_element()) continue;
      // Inline elements lack their own rectangle; use their first text fragment.
      const auto* id = n->get_attribute(u"id");
      if (id && !id->empty() && id->size() <= kAnchorIdMax && (text || n == node) &&
          frame.anchors.size() < kAnchorMax) {
        auto key = edgehtml::utf16_to_utf8(*id);
        if (!key.empty() && std::none_of(frame.anchors.begin(), frame.anchors.end(),
                                        [&](const auto& a) { return a.id == key; })) {
          frame.anchors.push_back({static_cast<std::uint32_t>(std::floor(box.y)), std::move(key)});
        }
      }
      if (!found_link && n->ns == edgehtml::Namespace::HTML && n->tag_name == u"a") {
        const auto* href = n->get_attribute(u"href");
        if (!href) continue;
        found_link = true;
        if (href->size() > kUrlMax || frame.links.size() >= kLinkMax) continue;
        const auto url = edgehtml::resolve_url(std::string(document_url), edgehtml::utf16_to_utf8(*href));
        if (url.size() > kUrlMax || url.find_first_of(" \\") != std::string::npos) continue;
        const auto parsed = edgehtml::parse_url(url);
        if (parsed.has_authority && !parsed.host.empty() && parsed.userinfo.empty() &&
            (parsed.scheme == "http" || parsed.scheme == "https")) {
          frame.links.push_back({static_cast<std::uint32_t>(std::floor(box.x)),
            static_cast<std::uint32_t>(std::floor(box.y)),
            std::min(frame.width, static_cast<std::uint32_t>(std::ceil(box.right()))),
            std::min(frame.height, static_cast<std::uint32_t>(std::ceil(box.bottom()))), url});
        }
      }
    }
  }

  void collect(const edgehtml::LayoutBox& box, const edgehtml::Rect& clip) {
    if (box.style.visibility != edgehtml::Visibility::Hidden) {
      if (box.type != edgehtml::BoxType::Text) collect_node(box.node, box.border_box, clip, false);
      for (const auto& line : box.lines) for (const auto& f : line.fragments) {
        if (f.box) collect(*f.box, clip);
        else if (!f.style || f.style->visibility != edgehtml::Visibility::Hidden)
          collect_node(f.node, {f.x, f.y, f.width, f.height}, clip, true);
      }
    }
    const bool clip_children = box.style.overflow != edgehtml::Overflow::Visible &&
                               box.border_box.w > 0 && box.border_box.h > 0;
    const auto child_clip = clip_children ? intersect(clip, box.content_box) : clip;
    for (const auto& child : box.children) if (!child->painted_in_line) collect(*child, child_clip);
  }
};

int render_brokered(const char* document_url, const char* content_type,
                    int width = 1024, int viewport_height = 768,
                    bool as_frame = false, bool allow_assets = true, bool scripts = false) {
  using namespace sandbox_wire;
  Header header{};
  std::string payload;
  if (!read_header(receive, header) || header.kind != Kind::Document ||
      !read_payload(receive, header,
                    kDocumentMax + edgehtml::ContentSecurityPolicy::kMaxHeaderBytes + 1,
                    payload)) return 3;
  // The parent prefixes the document with "csp\0markup".
  std::string csp_text;
  if (const auto separator = payload.find('\0');
      separator != std::string::npos) {
    csp_text = payload.substr(0, separator);
    payload.erase(0, separator + 1);
  }
  const std::string markup = std::move(payload);
  const edgehtml::ContentSecurityPolicy csp(document_url, csp_text);

  edgehtml::ResourceFetcher fetcher;
  unsigned requests = 0;
  bool channel_ok = true;
  auto download = [&](Kind kind, const std::string& url, edgehtml::NetResponse& response) {
    if (!channel_ok || requests >= kRequestMax || url.empty() || url.size() > kUrlMax) return false;
    ++requests;
    const auto limit = kind == Kind::GetScript ? kScriptMax : kAssetMax;
    std::string payload;
    Header reply{};
    channel_ok = write_packet(transmit, kind, url) && read_header(receive, reply) &&
                 ((reply.kind == Kind::Denied && reply.size == 0) ||
                  (reply.kind == Kind::Asset && read_payload(receive, reply, limit + kMimeMax + 1, payload)));
    if (!channel_ok || reply.kind == Kind::Denied) return false;
    const auto separator = payload.find('\0');
    if (separator == std::string::npos || separator > kMimeMax || payload.size() - separator - 1 > limit) {
      channel_ok = false;
      return false;
    }
    response.content_type = payload.substr(0, separator);
    response.body = payload.substr(separator + 1);
    response.ok = true;
    return true;
  };
  std::unordered_map<std::string, edgehtml::NetResponse> cached;
  std::size_t cache_budget = 8u * 1024u * 1024u;
  fetcher.set_transport([&](const std::string& url, const edgehtml::NetRequestOptions&,
                            edgehtml::NetResponse* response) {
    if (channel_ok && scripts) {
      if (const auto it = cached.find(url); it != cached.end()) {
        *response = it->second;
        return response->ok;
      }
    }
    const auto requested_before = requests;
    const bool ok = download(Kind::Get, url, *response);
    if (scripts && channel_ok && requests != requested_before && response->body.size() <= cache_budget) {
      cache_budget -= response->body.size();
      cached.emplace(url, *response);
    }
    return ok;
  });
  edgehtml::HtmlParser parser;
  edgehtml::HtmlParseOptions parse_options;
  parse_options.scripting_enabled = scripts;
  auto document = parser.parse(edgehtml::decode_text_payload(markup, content_type), parse_options);
  if (!document) return 4;
#ifdef EDGEHTML_CONTENT_SCRIPT_HELPER
  unsigned script_requests = 0;
  auto load_script = [&](std::string_view ref, bool module) -> std::optional<std::string> {
    if (script_requests >= kScriptRequestMax) return std::nullopt;
    const auto url = edgehtml::resolve_url(document_url, std::string(ref));
    if (!edgehtml::is_http_or_https_url(url) ||
        !csp.allows(edgehtml::CspResource::Script, url))
      return std::nullopt;
    ++script_requests;
    edgehtml::NetResponse response;
    if (!download(Kind::GetScript, url, response)) return std::nullopt;
    return edgehtml::utf16_to_utf8(edgehtml::decode_text_payload(response.body,
        module ? "text/javascript; charset=utf-8" : response.content_type));
  };
  auto load_fetch = [&](std::string_view resolved) -> SandboxFetchResult {
    SandboxFetchResult result;
    if (!channel_ok || requests >= kRequestMax || resolved.empty() ||
        resolved.size() > kUrlMax ||
        !edgehtml::is_http_or_https_url(std::string(resolved)) ||
        !csp.allows(edgehtml::CspResource::Connect, std::string(resolved))) {
      result.error = "Fetch denied or unavailable";
      return result;
    }
    ++requests;
    std::string payload;
    Header reply{};
    channel_ok = write_packet(transmit, Kind::GetFetch, resolved) &&
                 read_header(receive, reply) &&
                 ((reply.kind == Kind::Denied && reply.size == 0) ||
                  (reply.kind == Kind::FetchResponse &&
                   read_payload(receive, reply, kAssetMax + kUrlMax + kMimeMax + 6, payload)));
    if (!channel_ok || reply.kind == Kind::Denied) {
      result.error = "Failed to fetch";
      return result;
    }
    if (payload.size() < 4) {
      channel_ok = false;
      result.error = "Invalid fetch response";
      return result;
    }
    std::array<std::uint32_t, 1> words;
    if (!decode_words(std::string_view(payload).substr(0, 4), words) || words[0] > 999u) {
      channel_ok = false;
      result.error = "Invalid fetch response";
      return result;
    }
    const auto first = payload.find('\0', 4);
    const auto second = first == std::string::npos ? std::string::npos : payload.find('\0', first + 1);
    if (first == std::string::npos || second == std::string::npos || first - 4 > kUrlMax ||
        second - first - 1 > kMimeMax || payload.size() - second - 1 > kAssetMax) {
      channel_ok = false;
      result.error = "Invalid fetch response";
      return result;
    }
    result.ok = true;
    result.status = static_cast<int>(words[0]);
    result.url = payload.substr(4, first - 4);
    result.content_type = payload.substr(first + 1, second - first - 1);
    result.body = payload.substr(second + 1);
    return result;
  };
  std::unique_ptr<edgehtml::PageScript> script;
  if (scripts) {
    edgehtml::PageScript::EvaluateModule evaluate_module;
    try {
      script = std::make_unique<edgehtml::PageScript>(*document, [&](edgehtml::JsRuntime::HostCall host) {
        auto runtime = make_sandbox_script_runtime(std::move(host), document_url,
            [&](std::string_view ref) { return load_script(ref, true); },
            [&](std::string_view url) { return load_fetch(url); });
        evaluate_module = std::move(runtime.evaluate_module);
        return std::move(runtime.evaluate);
      });
      script->set_script_policy([&](bool inline_element, std::string_view src,
                                    std::string_view nonce) {
        if (inline_element)
          return csp.allows_inline(edgehtml::CspResource::Script, src, nonce);
        return csp.allows(edgehtml::CspResource::Script,
                          edgehtml::resolve_url(document_url, std::string(src))) ||
               csp.allows_inline(edgehtml::CspResource::Script, {}, nonce);
      });
      // document.cookie is mediated by the parent's origin-scoped jar; the
      // sandbox itself never stores credentials.
      script->set_cookie_access(
          [&]() -> std::string {
            if (!channel_ok) return {};
            Header reply{};
            std::string payload;
            if (!write_packet(transmit, Kind::CookieRequest, "get") ||
                !read_header(receive, reply) || reply.kind != Kind::CookieReply ||
                !read_payload(receive, reply, kUrlMax, payload)) {
              channel_ok = false;
              return {};
            }
            return payload;
          },
          [&](std::string_view value) {
            if (!channel_ok || value.size() > kUrlMax) return;
            std::string payload = "set";
            payload.push_back('\0');
            payload.append(value);
            Header reply{};
            std::string ignored;
            if (!write_packet(transmit, Kind::CookieRequest, payload) ||
                !read_header(receive, reply) || reply.kind != Kind::CookieReply ||
                !read_payload(receive, reply, 0, ignored))
              channel_ok = false;
          });
    } catch (...) {
      return 4;
    }
    if (!script->available()) return 4;
    script->run_startup_scripts([&](std::string_view ref) { return load_script(ref, false); }, evaluate_module);
    script->take_dirty();
  }
#endif
  edgehtml::PageOptions options;
  options.document_url = document_url;
  options.scripting_enabled = scripts;
  options.allow_local_resources = false;
  options.allow_network = allow_assets; // Requests go only to the supplied transport above.
  options.viewport_width = static_cast<float>(width);
  options.viewport_height = static_cast<float>(viewport_height);
  options.full_page = options.truncate_full_page = as_frame;
  options.csp = &csp;
  auto page = edgehtml::paint_document(*document, options, fetcher);
  if (!channel_ok || !page.error.empty()) return 4;
  const auto send_frame = [&]() {
    HitRegions hits{{}, document_url, document.get(), {}};
    hits.frame.width = static_cast<std::uint32_t>(page.width);
    hits.frame.height = static_cast<std::uint32_t>(page.height);
    hits.frame.content_height = static_cast<std::uint32_t>(std::clamp(
        std::ceil(page.content_height), 0.0f, static_cast<float>(kDimensionMax + 1)));
    if (const auto* title = document->query_selector(u"title")) {
      auto text = title->text_content().substr(0, 100);
      for (auto& c : text) if (c < 32 || c == 127) c = u' ';
      hits.frame.title = edgehtml::utf16_to_utf8(text);
    }
    if (page.layout_root) hits.collect(*page.layout_root, {0, 0,
        static_cast<float>(page.width), static_cast<float>(page.height)});
    const auto metadata = encode_frame(hits.frame);
    const std::string_view pixels(reinterpret_cast<const char*>(page.pixels.data()),
                                  page.pixels.size() * sizeof(std::uint32_t));
    return write_packet(transmit, Kind::Frame, metadata) && write_packet(transmit, Kind::Pixels, pixels);
  };
  if (as_frame) {
    if (!send_frame()) return 4;
#ifndef EDGEHTML_CONTENT_SCRIPT_HELPER
    return 0;
#else
    if (!script) return 0;
    const auto state = [&](bool prevented) {
      const auto delay = script->timer_delay();
      const auto ms = delay ? static_cast<std::uint32_t>(std::min<std::int64_t>(delay->count(), kLongestTimer))
                            : kNoTimer;
      const auto words = encode_words<2>({prevented ? 1u : 0u, ms});
      return write_packet(transmit, Kind::State, {words.data(), words.size()});
    };
    if (!state(false)) return 4;
    for (;;) {
      std::string payload;
      if (!read_header(receive, header)) return 0;
      if (!read_payload(receive, header, 12, payload)) return 3;
      bool prevented = false;
      bool reflow = false;
      std::optional<edgehtml::FormSubmission> form_submission;
      if (header.kind == Kind::Click) {
        std::array<std::uint32_t, 2> point;
        if (!decode_words(payload, point) || point[0] >= static_cast<unsigned>(page.width) ||
            point[1] >= static_cast<unsigned>(page.height)) return 3;
        if (page.layout_root) {
          const auto* target = edgehtml::detail::hit_element(*page.layout_root, point[0] + 0.5f, point[1] + 0.5f);
          if (target) {
            prevented = script->dispatch_click(*target);
            if (!prevented) {
              if (const auto* submit = edgehtml::find_submit_control(*document, target)) {
                if (const auto* form = edgehtml::form_owner(*submit, *document)) {
                  auto submission = edgehtml::build_form_submission(
                      *document, *form, submit, document_url);
                  if (submission.valid) form_submission = std::move(submission);
                }
              }
            }
          }
        }
      } else if (header.kind == Kind::Tick && payload.empty()) {
        script->run_due_timers();
      } else if (header.kind == Kind::View) {
        std::array<std::uint32_t, 3> view;
        if (!decode_words(payload, view) || !view[0] || view[0] > kDimensionMax ||
            !view[1] || view[1] > kDimensionMax || view[2] > 1) return 3;
        options.viewport_width = static_cast<float>(view[0]);
        options.viewport_height = static_cast<float>(view[1]);
        options.allow_network = view[2] == 1;
        reflow = true;
      } else {
        return 3;
      }
      if (script->take_dirty() || reflow) {
        page = edgehtml::paint_document(*document, options, fetcher);
        if (!channel_ok || !page.error.empty() || !send_frame()) return 4;
      }
      if (form_submission) {
        const auto packet = encode_form_submission(*form_submission);
        if (!packet.empty() && !write_packet(transmit, Kind::FormRequest, packet)) return 4;
      }
      if (!state(prevented)) return 4;
    }
#endif
  }
  std::ostringstream png;
  if (!edgehtml::write_png(png, page.width, page.height, page.pixels)) return 4;
  const auto data = png.str();
  return data.size() <= kImageMax && write_packet(transmit, Kind::Png, data) ? 0 : 4;
}
}  // namespace

int main(int argc, char** argv) {
  const bool scripts = argc == 7 && std::string_view(argv[1]) == "--script-frame";
#ifndef EDGEHTML_CONTENT_SCRIPT_HELPER
  if (scripts) return 2;
#endif
  if (!restrict_worker(scripts)) return 2;
  if (argc == 4 && std::string_view(argv[1]) == "--brokered")
    return render_brokered(argv[2], argv[3]);
  if (scripts || (argc == 7 && std::string_view(argv[1]) == "--frame")) {
    auto dimension = [](std::string_view s) {
      int n = 0;
      const auto parsed = std::from_chars(s.data(), s.data() + s.size(), n);
      return parsed.ec == std::errc{} && parsed.ptr == s.data() + s.size() && n >= 1 &&
             n <= static_cast<int>(sandbox_wire::kDimensionMax) ? n : 0;
    };
    const auto width = dimension(argv[4]);
    const auto height = dimension(argv[5]);
    const std::string_view assets = argv[6];
    if (!width || !height || (assets != "0" && assets != "1")) return 2;
    return render_brokered(argv[2], argv[3], width, height, true, assets == "1", scripts);
  }
  if (argc != 1) return 2;
  std::string markup;
  std::array<char, 16384> chunk{};
  while (std::cin) {
    std::cin.read(chunk.data(), chunk.size());
    const auto size = static_cast<std::size_t>(std::cin.gcount());
    if (size > sandbox_wire::kDocumentMax - markup.size()) return 3;
    markup.append(chunk.data(), size);
  }
  if (!std::cin.eof() || std::cin.bad()) return 3;
  edgehtml::PageOptions options;
  options.document_url = "about:blank";
  options.scripting_enabled = false;
  options.allow_local_resources = false;
  options.load_local_stylesheets = false;
  const auto page = edgehtml::render_html_to_page(edgehtml::decode_text_payload(markup, ""), options);
  if (!page.error.empty() || !edgehtml::write_png(std::cout, page.width, page.height, page.pixels))
    return 4;
  std::cout.flush();
  return std::cout ? 0 : 4;
}
