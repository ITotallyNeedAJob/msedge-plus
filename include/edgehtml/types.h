// SPDX-License-Identifier: MIT
//
// Portable reconstruction of the Microsoft Edge legacy (SpartanXAML) shell.
// All behaviour in this project is reconstructed from Hex-Rays pseudocode of
// MicrosoftEdge.exe 44.18362.387.0; see docs/EVIDENCE.md for the mapping.
#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace edgehtml {

using u16string = std::u16string;
using u16string_view = std::u16string_view;

// Windows GUID / IID (16 bytes, little-endian layout as stored in memory).
struct Guid {
  std::uint32_t data1 = 0;
  std::uint16_t data2 = 0;
  std::uint16_t data3 = 0;
  std::uint8_t data4[8] = {};

  friend bool operator==(const Guid& a, const Guid& b) {
    return a.data1 == b.data1 && a.data2 == b.data2 && a.data3 == b.data3 &&
           std::equal(std::begin(a.data4), std::end(a.data4), std::begin(b.data4));
  }
  friend bool operator!=(const Guid& a, const Guid& b) { return !(a == b); }
  bool is_null() const { return *this == Guid{}; }
};

// IIDFromString-compatible parser. Accepts "{xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx}"
// (and the form without braces, which IIDFromString also tolerates).
// Reconstructed from the callers' use of IIDFromString (0x14030e760,
// 0x14030fa80/ParseOtherPathProtocolArgs, 0x14000a778).
std::optional<Guid> iid_from_string(u16string_view text);

// _wcsicmp / _wcsnicmp equivalents as used throughout the activation parser.
// The binary compares with the user's ANSI code page via the CRT; for the
// recovered ASCII tokens this is a 1:1 mapping, and non-ASCII code units fall
// back to a simple towlower-style fold.
int wcsicmp(u16string_view a, u16string_view b);
int wcsnicmp(u16string_view a, u16string_view b, std::size_t count);
bool equals_case_insensitive(u16string_view a, u16string_view b);
bool starts_with_case_insensitive(u16string_view value, u16string_view prefix);
bool ends_with_case_insensitive(u16string_view value, u16string_view suffix);

// Platform::String concatenation helpers used by the decompiled code.
u16string concat(u16string_view a, u16string_view b);

// UTF-8 <-> UTF-16 conversion for the CLI tool and tests.
std::u16string utf8_to_utf16(std::string_view utf8);
std::string utf16_to_utf8(u16string_view utf16);

}  // namespace edgehtml
