// SPDX-License-Identifier: MIT
// Bounded byte protocol for the one-shot, network-brokered content helper.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace sandbox_wire {
constexpr std::size_t kDocumentMax = 8u * 1024u * 1024u;
constexpr std::size_t kUrlMax = 8192;
constexpr std::size_t kMimeMax = 256;
constexpr std::size_t kAssetMax = 2u * 1024u * 1024u;
constexpr std::size_t kImageMax = 4u * 1024u * 1024u;
constexpr unsigned kRequestMax = 32;

enum class Kind : unsigned char { Document = 1, Get, Asset, Denied, Png };

struct Header {
  Kind kind;
  std::size_t size;
};

// Reader/writer callbacks transfer exactly the requested length or fail.
template<class Read>
bool read_header(Read read, Header& header) {
  unsigned char bytes[5];
  if (!read(reinterpret_cast<char*>(bytes), sizeof(bytes))) return false;
  header.kind = static_cast<Kind>(bytes[0]);
  header.size = (std::uint32_t{bytes[1]} << 24) | (std::uint32_t{bytes[2]} << 16) |
                (std::uint32_t{bytes[3]} << 8) | bytes[4];
  return true;
}

template<class Read>
bool read_payload(Read read, const Header& header, std::size_t limit, std::string& payload) {
  if (header.size > limit) return false;
  payload.resize(header.size);
  return payload.empty() || read(payload.data(), payload.size());
}

template<class Write>
bool write_packet(Write write, Kind kind, std::string_view payload) {
  if (payload.size() > kDocumentMax) return false;
  const auto size = static_cast<std::uint32_t>(payload.size());
  const unsigned char bytes[] = {static_cast<unsigned char>(kind),
      static_cast<unsigned char>(size >> 24), static_cast<unsigned char>(size >> 16),
      static_cast<unsigned char>(size >> 8), static_cast<unsigned char>(size)};
  return write(reinterpret_cast<const char*>(bytes), sizeof(bytes)) &&
         (payload.empty() || write(payload.data(), payload.size()));
}
}  // namespace sandbox_wire
