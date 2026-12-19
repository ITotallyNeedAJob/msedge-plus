// SPDX-License-Identifier: MIT
// Bounded byte protocol for the one-shot, network-brokered content helper.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "edgehtml/content_process.h"

namespace sandbox_wire {
constexpr std::size_t kDocumentMax = 8u * 1024u * 1024u;
constexpr std::size_t kUrlMax = 8192;
constexpr std::size_t kMimeMax = 256;
constexpr std::size_t kAssetMax = 2u * 1024u * 1024u;
constexpr std::size_t kScriptMax = 512u * 1024u;
constexpr std::size_t kScriptBudget = 2u * 1024u * 1024u;
constexpr unsigned kScriptRequestMax = 16;
constexpr std::size_t kImageMax = 4u * 1024u * 1024u;
constexpr unsigned kRequestMax = 32;
constexpr std::size_t kMetadataMax = 512u * 1024u;
constexpr std::uint32_t kDimensionMax = 4096;
constexpr std::size_t kPixelsMax = std::size_t{kDimensionMax} * kDimensionMax * 4;
constexpr std::size_t kLinkMax = 2048;
constexpr std::size_t kFormActionMax = 64;
constexpr std::size_t kAnchorMax = 1024;
constexpr std::size_t kTitleMax = 512;
constexpr std::size_t kAnchorIdMax = 1024;

constexpr std::uint32_t kNoTimer = 0xffffffffu;
constexpr std::uint32_t kLongestTimer = 0x7fffffffu;
enum class Kind : unsigned char { Document = 1, Get, Asset, Denied, Png, Frame, Pixels,
                                  Click, Tick, View, State, GetScript, GetFetch,
                                  FetchResponse, FormRequest, CookieRequest,
                                  CookieReply };

template<std::size_t N>
std::array<char, N * 4> encode_words(const std::array<std::uint32_t, N>& words) {
  std::array<char, N * 4> bytes{};
  std::size_t index = 0;
  for (std::uint32_t value : words) for (int shift = 24; shift >= 0; shift -= 8)
    bytes[index++] = static_cast<char>((value >> shift) & 0xff);
  return bytes;
}

template<std::size_t N>
bool decode_words(std::string_view bytes, std::array<std::uint32_t, N>& words) {
  if (bytes.size() != N * 4) return false;
  std::size_t index = 0;
  for (auto& value : words) {
    value = 0;
    for (unsigned j = 0; j < 4; ++j) value = (value << 8) | static_cast<unsigned char>(bytes[index++]);
  }
  return true;
}

std::string encode_frame(const edgehtml::ContentFrame& frame);
// On failure, leaves the caller's previous snapshot unchanged.
bool decode_frame(std::string_view bytes, edgehtml::ContentFrame& frame);
std::string encode_form_submission(const edgehtml::FormSubmission& submission);
bool decode_form_submission(std::string_view bytes, edgehtml::FormSubmission& submission);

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
  if (payload.size() > (kind == Kind::Pixels ? kPixelsMax : kDocumentMax)) return false;
  const auto size = static_cast<std::uint32_t>(payload.size());
  const unsigned char bytes[] = {static_cast<unsigned char>(kind),
      static_cast<unsigned char>(size >> 24), static_cast<unsigned char>(size >> 16),
      static_cast<unsigned char>(size >> 8), static_cast<unsigned char>(size)};
  return write(reinterpret_cast<const char*>(bytes), sizeof(bytes)) &&
         (payload.empty() || write(payload.data(), payload.size()));
}
}  // namespace sandbox_wire
