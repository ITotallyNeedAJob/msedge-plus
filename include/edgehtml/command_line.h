// SPDX-License-Identifier: MIT
#pragma once

#include <vector>

#include "edgehtml/types.h"

namespace edgehtml {

// Portable CommandLineToArgvW-compatible tokenizer used by
// ActivationArgsParser::ParseArguments (0x14002d3c0, call at 0x14002d61c).
//
// Rules implemented (matching the Windows CRT / shell32 parsing):
//  * whitespace (space, tab) separates arguments outside quotes;
//  * 2n backslashes followed by a quote produce n backslashes and toggle the
//    "in quotes" state (the quote is consumed);
//  * 2n+1 backslashes followed by a quote produce n backslashes and a literal
//    quote;
//  * backslashes not followed by a quote are copied verbatim;
//  * consecutive quotes inside quotes produce a literal quote;
//  * an unterminated quote runs to the end of the string.
// argv[0] has no special treatment here because the shell passes only the
// activation/command-line payload string (not the executable path).
std::vector<u16string> command_line_to_argv(u16string_view command_line);

}  // namespace edgehtml
