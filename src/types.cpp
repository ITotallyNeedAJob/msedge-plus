// SPDX-License-Identifier: MIT
#include "edgehtml/types.h"

#include <cctype>
#include <cwctype>

namespace edgehtml {
namespace {

constexpr char16_t kHexDigits[] = u"0123456789abcdef";

int hex_value(char16_t c) {
  if (c >= u'0' && c <= u'9') return c - u'0';
  if (c >= u'a' && c <= u'f') return c - u'a' + 10;
  if (c >= u'A' && c <= u'F') return c - u'A' + 10;
  return -1;
}

char16_t fold(char16_t c) {
  // _wcsicmp uses the process ANSI code page; the recovered tokens are ASCII,
  // and for other BMP code units a simple case fold matches the observed use.
  if (c >= u'A' && c <= u'Z') return static_cast<char16_t>(c - u'A' + u'a');
  return c;
}

}  // namespace

std::optional<Guid> iid_from_string(u16string_view text) {
  // IIDFromString accepts an optional leading '{' and trailing '}' and the
  // canonical 8-4-4-4-12 hyphenated form (36 characters).
  std::size_t begin = 0;
  std::size_t end = text.size();
  if (begin < end && text[begin] == u'{') ++begin;
  if (begin < end && text[end - 1] == u'}') --end;
  if (end - begin != 36) return std::nullopt;

  Guid g;
  std::size_t pos = begin;
  auto parse_hex = [&](std::size_t count, std::uint32_t* out) -> bool {
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < count; ++i) {
      int v = hex_value(text[pos + i]);
      if (v < 0) return false;
      value = (value << 4) | static_cast<std::uint32_t>(v);
    }
    pos += count;
    *out = value;
    return true;
  };
  auto expect_dash = [&]() -> bool {
    if (pos >= end || text[pos] != u'-') return false;
    ++pos;
    return true;
  };

  if (!parse_hex(8, &g.data1) || !expect_dash()) return std::nullopt;
  std::uint32_t part = 0;
  if (!parse_hex(4, &part) || !expect_dash()) return std::nullopt;
  g.data2 = static_cast<std::uint16_t>(part);
  if (!parse_hex(4, &part) || !expect_dash()) return std::nullopt;
  g.data3 = static_cast<std::uint16_t>(part);
  if (!parse_hex(4, &part) || !expect_dash()) return std::nullopt;
  g.data4[0] = static_cast<std::uint8_t>(part >> 8);
  g.data4[1] = static_cast<std::uint8_t>(part & 0xFF);
  if (!parse_hex(4, &part)) return std::nullopt;
  g.data4[2] = static_cast<std::uint8_t>(part >> 8);
  g.data4[3] = static_cast<std::uint8_t>(part & 0xFF);
  if (!parse_hex(4, &part)) return std::nullopt;
  g.data4[4] = static_cast<std::uint8_t>(part >> 8);
  g.data4[5] = static_cast<std::uint8_t>(part & 0xFF);
  if (!parse_hex(4, &part)) return std::nullopt;
  g.data4[6] = static_cast<std::uint8_t>(part >> 8);
  g.data4[7] = static_cast<std::uint8_t>(part & 0xFF);
  if (pos != end) return std::nullopt;
  return g;
}

int wcsicmp(u16string_view a, u16string_view b) {
  const std::size_t n = std::min(a.size(), b.size());
  for (std::size_t i = 0; i < n; ++i) {
    char16_t ca = fold(a[i]);
    char16_t cb = fold(b[i]);
    if (ca != cb) return ca < cb ? -1 : 1;
  }
  if (a.size() == b.size()) return 0;
  return a.size() < b.size() ? -1 : 1;
}

int wcsnicmp(u16string_view a, u16string_view b, std::size_t count) {
  for (std::size_t i = 0; i < count; ++i) {
    char16_t ca = i < a.size() ? fold(a[i]) : 0;
    char16_t cb = i < b.size() ? fold(b[i]) : 0;
    if (ca != cb) return ca < cb ? -1 : 1;
    if (ca == 0) return 0;
  }
  return 0;
}

bool equals_case_insensitive(u16string_view a, u16string_view b) {
  return wcsicmp(a, b) == 0;
}

bool starts_with_case_insensitive(u16string_view value, u16string_view prefix) {
  if (value.size() < prefix.size()) return false;
  return wcsnicmp(value, prefix, prefix.size()) == 0;
}

bool ends_with_case_insensitive(u16string_view value, u16string_view suffix) {
  if (value.size() < suffix.size()) return false;
  return wcsnicmp(value.substr(value.size() - suffix.size()), suffix,
                  suffix.size()) == 0;
}

u16string concat(u16string_view a, u16string_view b) {
  u16string result;
  result.reserve(a.size() + b.size());
  result.append(a);
  result.append(b);
  return result;
}

std::u16string utf8_to_utf16(std::string_view utf8) {
  std::u16string out;
  out.reserve(utf8.size());
  std::size_t i = 0;
  while (i < utf8.size()) {
    unsigned char c = static_cast<unsigned char>(utf8[i]);
    std::uint32_t cp = 0;
    std::size_t extra = 0;
    if (c < 0x80) {
      cp = c;
    } else if ((c & 0xE0) == 0xC0) {
      cp = c & 0x1F;
      extra = 1;
    } else if ((c & 0xF0) == 0xE0) {
      cp = c & 0x0F;
      extra = 2;
    } else if ((c & 0xF8) == 0xF0) {
      cp = c & 0x07;
      extra = 3;
    } else {
      cp = 0xFFFD;
    }
    ++i;
    for (std::size_t k = 0; k < extra && i < utf8.size(); ++k, ++i) {
      cp = (cp << 6) | (static_cast<unsigned char>(utf8[i]) & 0x3F);
    }
    if (cp <= 0xFFFF) {
      out.push_back(static_cast<char16_t>(cp));
    } else {
      cp -= 0x10000;
      out.push_back(static_cast<char16_t>(0xD800 + (cp >> 10)));
      out.push_back(static_cast<char16_t>(0xDC00 + (cp & 0x3FF)));
    }
  }
  return out;
}

std::string utf16_to_utf8(u16string_view utf16) {
  std::string out;
  out.reserve(utf16.size());
  std::size_t i = 0;
  while (i < utf16.size()) {
    std::uint32_t cp = utf16[i++];
    if (cp >= 0xD800 && cp <= 0xDBFF && i < utf16.size()) {
      std::uint32_t low = utf16[i];
      if (low >= 0xDC00 && low <= 0xDFFF) {
        ++i;
        cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
      }
    }
    if (cp < 0x80) {
      out.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
      out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp < 0x10000) {
      out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
      out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
  }
  return out;
}

}  // namespace edgehtml
