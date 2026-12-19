// SPDX-License-Identifier: MIT
#include "edgehtml/detail/sandbox_wire.h"

#include <algorithm>
#include <utility>

namespace sandbox_wire {
namespace {

void put_u32(std::string& out, std::uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8)
    out.push_back(static_cast<char>((value >> shift) & 0xff));
}

void put_string(std::string& out, std::string_view text) {
  put_u32(out, static_cast<std::uint32_t>(text.size()));
  out.append(text);
}

bool clean_utf8(std::string_view input) {
  // No embedded NULs/control bytes for GTK strings or navigation fields.
  for (std::size_t i = 0; i < input.size();) {
    const auto c = static_cast<unsigned char>(input[i++]);
    if (c < 0x20 || c == 0x7f) return false;
    if (c < 0x80) continue;
    std::uint32_t scalar = 0;
    unsigned more = 0;
    if (c >= 0xc2 && c <= 0xdf) { more = 1; scalar = c & 0x1f; }
    else if (c >= 0xe0 && c <= 0xef) { more = 2; scalar = c & 0x0f; }
    else if (c >= 0xf0 && c <= 0xf4) { more = 3; scalar = c & 0x07; }
    else return false;
    if (more > input.size() - i) return false;
    const auto min = more == 1 ? 0x80u : more == 2 ? 0x800u : 0x10000u;
    for (; more > 0; --more) {
      const auto next = static_cast<unsigned char>(input[i++]);
      if ((next & 0xc0) != 0x80) return false;
      scalar = (scalar << 6) | (next & 0x3f);
    }
    if (scalar < min || scalar > 0x10ffff || (scalar >= 0xd800 && scalar <= 0xdfff)) return false;
  }
  return true;
}

struct Reader {
  std::string_view remaining;

  bool u32(std::uint32_t& result) {
    if (remaining.size() < 4) return false;
    result = 0;
    for (unsigned char c : remaining.substr(0, 4)) result = (result << 8) | c;
    remaining.remove_prefix(4);
    return true;
  }

  bool string(std::string& result, std::size_t limit) {
    std::uint32_t size;
    if (!u32(size) || size > limit || size > remaining.size()) return false;
    const auto text = remaining.substr(0, size);
    if (!clean_utf8(text)) return false;
    result.assign(text);
    remaining.remove_prefix(size);
    return true;
  }
};

}  // namespace

std::string encode_frame(const edgehtml::ContentFrame& frame) {
  std::string out;
  put_u32(out, frame.width);
  put_u32(out, frame.height);
  put_u32(out, frame.content_height);
  put_string(out, clean_utf8(frame.title) ? std::string_view(frame.title) : std::string_view{});
  // Keep the first visible records if a very dense document exceeds the budget.
  std::string links, anchors;
  std::uint32_t link_count = 0, anchor_count = 0;
  for (const auto& link : frame.links) {
    if (link_count >= kLinkMax || links.size() + link.url.size() + 20 > kMetadataMax / 2) break;
    if (!clean_utf8(link.url) || link.url.size() > kUrlMax) continue;
    ++link_count;
    put_u32(links, link.left); put_u32(links, link.top);
    put_u32(links, link.right); put_u32(links, link.bottom);
    put_string(links, link.url);
  }
  for (const auto& anchor : frame.anchors) {
    if (anchor_count >= kAnchorMax || out.size() + links.size() + anchors.size() +
        anchor.id.size() + 16 > kMetadataMax) break;
    if (!clean_utf8(anchor.id) || anchor.id.empty() || anchor.id.size() > kAnchorIdMax) continue;
    ++anchor_count;
    put_u32(anchors, anchor.y);
    put_string(anchors, anchor.id);
  }
  put_u32(out, link_count); out += links;
  put_u32(out, anchor_count); out += anchors;
  return out;
}

bool decode_frame(std::string_view bytes, edgehtml::ContentFrame& frame) {
  if (bytes.size() > kMetadataMax) return false;
  Reader r{bytes};
  edgehtml::ContentFrame decoded;
  std::uint32_t count;
  if (!r.u32(decoded.width) || decoded.width == 0 || decoded.width > kDimensionMax ||
      !r.u32(decoded.height) || decoded.height == 0 || decoded.height > kDimensionMax ||
      !r.u32(decoded.content_height) || decoded.content_height > kDimensionMax + 1 ||
      !r.string(decoded.title, kTitleMax) || !r.u32(count) || count > kLinkMax) return false;
  for (std::uint32_t i = 0; i < count; ++i) {
    edgehtml::ContentLink link{};
    if (!r.u32(link.left) || !r.u32(link.top) || !r.u32(link.right) || !r.u32(link.bottom) ||
        link.left >= link.right || link.top >= link.bottom || link.right > decoded.width ||
        link.bottom > decoded.height || !r.string(link.url, kUrlMax) ||
        link.url.find_first_of(" \\") != std::string::npos) return false;
    const auto url = edgehtml::parse_url(link.url);
    if (!url.has_authority || url.host.empty() || !url.userinfo.empty() ||
        (url.scheme != "http" && url.scheme != "https")) return false;
    decoded.links.push_back(std::move(link));
  }
  if (!r.u32(count) || count > kAnchorMax) return false;
  for (std::uint32_t i = 0; i < count; ++i) {
    edgehtml::ContentAnchor anchor{};
    if (!r.u32(anchor.y) || anchor.y >= decoded.height ||
        !r.string(anchor.id, kAnchorIdMax) || anchor.id.empty()) return false;
    decoded.anchors.push_back(std::move(anchor));
  }
  if (!r.remaining.empty()) return false;
  frame = std::move(decoded);
  return true;
}

}  // namespace sandbox_wire
