// SPDX-License-Identifier: MIT
#include "edgehtml/command_line.h"

namespace edgehtml {

std::vector<u16string> command_line_to_argv(u16string_view command_line) {
  std::vector<u16string> argv;
  std::size_t i = 0;
  const std::size_t n = command_line.size();

  while (i < n) {
    while (i < n && (command_line[i] == u' ' || command_line[i] == u'\t')) ++i;
    if (i >= n) break;

    u16string arg;
    bool in_quotes = false;
    while (i < n) {
      char16_t c = command_line[i];
      if (!in_quotes && (c == u' ' || c == u'\t')) break;
      if (c == u'\\') {
        std::size_t backslashes = 0;
        while (i < n && command_line[i] == u'\\') {
          ++backslashes;
          ++i;
        }
        if (i < n && command_line[i] == u'"') {
          arg.append(backslashes / 2, u'\\');
          if (backslashes % 2 == 1) {
            arg.push_back(u'"');
            ++i;
          } else {
            in_quotes = !in_quotes;
            ++i;
          }
        } else {
          arg.append(backslashes, u'\\');
        }
        continue;
      }
      if (c == u'"') {
        if (in_quotes && i + 1 < n && command_line[i + 1] == u'"') {
          arg.push_back(u'"');
          i += 2;
        } else {
          in_quotes = !in_quotes;
          ++i;
        }
        continue;
      }
      arg.push_back(c);
      ++i;
    }
    argv.push_back(std::move(arg));
  }
  return argv;
}

}  // namespace edgehtml
