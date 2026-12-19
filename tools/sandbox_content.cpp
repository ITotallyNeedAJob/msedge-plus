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

#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "edgehtml/detail/sandbox_wire.h"
#include "edgehtml/font.h"
#include "edgehtml/html_parser.h"
#include "edgehtml/page.h"

namespace {

bool limit(int resource, rlim_t value) {
  const rlimit pair{value, value};
  return setrlimit(resource, &pair) == 0;
}

bool restrict_worker() {
  if (!limit(RLIMIT_CPU, 4) || !limit(RLIMIT_FSIZE, 4u * 1024u * 1024u) ||
      !limit(RLIMIT_AS, 512u * 1024u * 1024u) || !limit(RLIMIT_CORE, 0)) return false;
  constexpr auto denied = SECCOMP_RET_ERRNO | EPERM;
#define ALLOW_SYSCALL(name) BPF_JUMP(BPF_JMP | BPF_JEQ | BPF_K, __NR_##name, 0, 1), \
                           BPF_STMT(BPF_RET | BPF_K, SECCOMP_RET_ALLOW)
  // Allow memory, stream I/O and basic runtime bookkeeping only. No pathname
  // opens, process creation, network sockets, new namespaces or executable memory.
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
    ALLOW_SYSCALL(read), ALLOW_SYSCALL(write), ALLOW_SYSCALL(readv), ALLOW_SYSCALL(writev),
    ALLOW_SYSCALL(close), ALLOW_SYSCALL(lseek), ALLOW_SYSCALL(fstat),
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

  void collect_node(const edgehtml::Node* node, const edgehtml::Rect& bounds,
                    const edgehtml::Rect& clip, bool text) {
    using namespace sandbox_wire;
    if (!node || !(std::isfinite(bounds.x) && std::isfinite(bounds.y) &&
                   std::isfinite(bounds.right()) && std::isfinite(bounds.bottom()))) return;
    const auto box = intersect(bounds, clip);
    if (!(box.w > 0 && box.h > 0)) return;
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
                    bool as_frame = false, bool allow_assets = true) {
  using namespace sandbox_wire;
  Header header{};
  std::string markup;
  if (!read_header(receive, header) || header.kind != Kind::Document ||
      !read_payload(receive, header, kDocumentMax, markup)) return 3;

  edgehtml::ResourceFetcher fetcher;
  unsigned requests = 0;
  bool channel_ok = true;
  fetcher.set_transport([&](const std::string& url, const edgehtml::NetRequestOptions&,
                            edgehtml::NetResponse* response) {
    if (!channel_ok || requests >= kRequestMax || url.size() > kUrlMax) return false;
    ++requests;
    std::string payload;
    Header reply{};
    channel_ok = write_packet(transmit, Kind::Get, url) && read_header(receive, reply) &&
                 ((reply.kind == Kind::Denied && reply.size == 0) ||
                  (reply.kind == Kind::Asset && read_payload(receive, reply, kAssetMax + kMimeMax + 1, payload)));
    if (!channel_ok || reply.kind == Kind::Denied) return false;
    const auto separator = payload.find('\0');
    if (separator == std::string::npos || separator > kMimeMax || payload.size() - separator - 1 > kAssetMax) {
      channel_ok = false;
      return false;
    }
    response->content_type = payload.substr(0, separator);
    response->body = payload.substr(separator + 1);
    response->ok = true;
    return true;
  });
  edgehtml::HtmlParser parser;
  edgehtml::HtmlParseOptions parse_options;
  parse_options.scripting_enabled = false;
  auto document = parser.parse(edgehtml::decode_text_payload(markup, content_type), parse_options);
  if (!document) return 4;
  edgehtml::PageOptions options;
  options.document_url = document_url;
  options.scripting_enabled = false;
  options.allow_local_resources = false;
  options.allow_network = allow_assets; // Requests go only to the supplied transport above.
  options.viewport_width = static_cast<float>(width);
  options.viewport_height = static_cast<float>(viewport_height);
  options.full_page = options.truncate_full_page = as_frame;
  const auto page = edgehtml::paint_document(*document, options, fetcher);
  if (!channel_ok || !page.error.empty()) return 4;
  if (as_frame) {
    HitRegions hits{{}, document_url};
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
    return write_packet(transmit, Kind::Frame, metadata) &&
           write_packet(transmit, Kind::Pixels, pixels) ? 0 : 4;
  }
  std::ostringstream png;
  if (!edgehtml::write_png(png, page.width, page.height, page.pixels)) return 4;
  const auto data = png.str();
  return data.size() <= kImageMax && write_packet(transmit, Kind::Png, data) ? 0 : 4;
}
}  // namespace

int main(int argc, char** argv) {
  edgehtml::set_system_fonts_enabled_for_thread(false);
  if (!restrict_worker()) return 2;
  if (argc == 4 && std::string_view(argv[1]) == "--brokered")
    return render_brokered(argv[2], argv[3]);
  if (argc == 7 && std::string_view(argv[1]) == "--frame") {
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
    return render_brokered(argv[2], argv[3], width, height, true, assets == "1");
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
