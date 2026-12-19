// SPDX-License-Identifier: MIT
// Static content helper. Only the launcher is responsible for namespace setup.
#include <array>
#include <cerrno>
#include <cstddef>
#include <iostream>
#include <string>

#include <linux/audit.h>
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>

#include "edgehtml/font.h"
#include "edgehtml/page.h"

namespace {
constexpr std::size_t kMaxInput = 8u * 1024u * 1024u;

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
}  // namespace

int main() {
  edgehtml::set_system_fonts_enabled_for_thread(false);
  if (!restrict_worker()) return 2;
  std::string markup;
  std::array<char, 16384> chunk{};
  while (std::cin) {
    std::cin.read(chunk.data(), chunk.size());
    const auto size = static_cast<std::size_t>(std::cin.gcount());
    if (size > kMaxInput - markup.size()) return 3;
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
