// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace edgehtml {

// Portable view of edgeIso!BuildProcessSecurityAttributeBlob (18362.329,
// VA 0x18000b19c). Does not apply Windows attributes or claim Linux equivalence.
struct EdgeIsoAttribute {
  std::uint32_t id;
  std::uint32_t size;
  std::uint64_t first;
  std::uint64_t second;
};
struct EdgeIsoAttributes {
  std::array<EdgeIsoAttribute, 4> entries{};
  std::size_t count = 0;
};

// Win32k policy is supplied as the two words returned by the original helper;
// that helper's caller/context-dependent decisions are not reconstructed here.
constexpr EdgeIsoAttributes edgeiso_process_attributes(
    std::uint32_t launch_flags, std::uint32_t win32k_1 = 0, std::uint32_t win32k_2 = 0) {
  EdgeIsoAttributes attrs;
  if (launch_flags & 1) attrs.entries[attrs.count++] = {0x2000E, 4, 1, 0};
  if (launch_flags & 8) attrs.entries[attrs.count++] = {0x2000F, 4, 1, 0};
  if (win32k_1 && win32k_2)
    attrs.entries[attrs.count++] = {0x20010, 8, win32k_1 | (std::uint64_t{win32k_2} << 32), 0};
  if (launch_flags) {
    std::uint64_t first = launch_flags & 2 ? 0x100000000111305ULL : 1118981ULL;
    if (launch_flags & 4) first |= 0x10000000000000ULL;
    if (launch_flags & 0x80) first |= 0x300000000000ULL;
    attrs.entries[attrs.count++] = {0x20007, 16, first, launch_flags & 0x1000 ? 0x10000ULL : 0};
  }
  return attrs;
}

}  // namespace edgehtml
