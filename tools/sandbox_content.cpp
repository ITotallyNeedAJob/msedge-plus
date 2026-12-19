// SPDX-License-Identifier: MIT
// Static content helper. Only the launcher is responsible for namespace setup.
#include <array>
#include <cerrno>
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

#include "sandbox_wire.h"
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

int render_brokered(const char* document_url, const char* content_type) {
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
  options.allow_network = true; // Requests go only to the supplied transport above.
  const auto page = edgehtml::paint_document(*document, options, fetcher);
  std::ostringstream png;
  if (!channel_ok || !page.error.empty() || !edgehtml::write_png(png, page.width, page.height, page.pixels))
    return 4;
  const auto data = png.str();
  return data.size() <= kImageMax && write_packet(transmit, Kind::Png, data) ? 0 : 4;
}
}  // namespace

int main(int argc, char** argv) {
  edgehtml::set_system_fonts_enabled_for_thread(false);
  if (!restrict_worker()) return 2;
  if (argc == 4 && std::string_view(argv[1]) == "--brokered")
    return render_brokered(argv[2], argv[3]);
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
