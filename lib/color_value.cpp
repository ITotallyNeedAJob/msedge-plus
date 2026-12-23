// SPDX-License-Identifier: MIT
//
// Portable reconstruction of CColorValue / GetColorValueFromString from
// edgehtml.dll 11.00.17763.9623. Every routine mirrors the Hex-Rays pseudocode
// addresses listed in docs/EVIDENCE.md.
#include "edgehtml/color_value.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <stdexcept>
#include <utility>

namespace edgehtml {
namespace {

char16_t ascii_lower(char16_t c) {
  if (c >= u'A' && c <= u'Z') return static_cast<char16_t>(c + 32);
  return c;
}

bool is_char_space_w(char16_t wch) {
  // api-ms-win-core-shlwapi-legacy IsCharSpaceW: ASCII whitespace + NBSP.
  return wch == u' ' || (wch >= 0x09 && wch <= 0x0D) || wch == 0x00A0;
}

int hex_digit(char16_t c) {
  if (c >= u'0' && c <= u'9') return c - u'0';
  if (c >= u'a' && c <= u'f') return c - u'a' + 10;
  if (c >= u'A' && c <= u'F') return c - u'A' + 10;
  return -1;
}

// CColorTable::CompareColorValuePairsByName (0x180515e40) / _7csiMatches
// (0x180430038): ASCII-only case-insensitive comparison by length first.
int compare_color_name(u16string_view key, const ColorTableEntry& entry) {
  const std::size_t n = std::min(key.size(), entry.length);
  for (std::size_t i = 0; i < n; ++i) {
    char16_t a = ascii_lower(key[i]);
    char16_t b = ascii_lower(entry.name[i]);
    if (a != b) return a < b ? -1 : 1;
  }
  if (key.size() < entry.length) return -1;
  if (key.size() > entry.length) return 1;
  return 0;
}

bool csi_equals(u16string_view value, const char16_t* literal,
                std::size_t literal_length) {
  if (value.size() != literal_length) return false;
  for (std::size_t i = 0; i < literal_length; ++i) {
    if (ascii_lower(value[i]) != ascii_lower(literal[i])) return false;
  }
  return true;
}

const ColorTableEntry* find_entry(const ColorTableEntry* table, std::size_t count,
                                  u16string_view name) {
  std::size_t lo = 0;
  std::size_t hi = count;
  while (lo < hi) {
    const std::size_t mid = lo + (hi - lo) / 2;
    const int cmp = compare_color_name(name, table[mid]);
    if (cmp == 0) return &table[mid];
    if (cmp < 0) {
      hi = mid;
    } else {
      lo = mid + 1;
    }
  }
  return nullptr;
}

constexpr std::uint32_t bgr(std::uint32_t r, std::uint32_t g, std::uint32_t b) {
  return (r & 0xFFu) | ((g & 0xFFu) << 8) | ((b & 0xFFu) << 16);
}

// Default Windows 10 1809 system colour approximation. GetSysColor is a live
// OS/theme query in the original binary; this provider can be replaced.
constexpr std::uint32_t kDefaultSystemColors[] = {
    bgr(200, 200, 200),  // 0  COLOR_SCROLLBAR
    bgr(0, 0, 0),        // 1  COLOR_BACKGROUND
    bgr(0, 120, 215),    // 2  COLOR_ACTIVECAPTION
    bgr(191, 205, 219),  // 3  COLOR_INACTIVECAPTION
    bgr(240, 240, 240),  // 4  COLOR_MENU
    bgr(255, 255, 255),  // 5  COLOR_WINDOW
    bgr(100, 100, 100),  // 6  COLOR_WINDOWFRAME
    bgr(0, 0, 0),        // 7  COLOR_MENUTEXT
    bgr(0, 0, 0),        // 8  COLOR_WINDOWTEXT
    bgr(255, 255, 255),  // 9  COLOR_CAPTIONTEXT
    bgr(180, 180, 180),  // 10 COLOR_ACTIVEBORDER
    bgr(240, 240, 240),  // 11 COLOR_INACTIVEBORDER
    bgr(171, 171, 171),  // 12 COLOR_APPWORKSPACE
    bgr(0, 120, 215),    // 13 COLOR_HIGHLIGHT
    bgr(255, 255, 255),  // 14 COLOR_HIGHLIGHTTEXT
    bgr(240, 240, 240),  // 15 COLOR_BTNFACE
    bgr(160, 160, 160),  // 16 COLOR_BTNSHADOW
    bgr(109, 109, 109),  // 17 COLOR_GRAYTEXT
    bgr(0, 0, 0),        // 18 COLOR_BTNTEXT
    bgr(0, 0, 0),        // 19 COLOR_INACTIVECAPTIONTEXT
    bgr(255, 255, 255),  // 20 COLOR_BTNHIGHLIGHT
    bgr(105, 105, 105),  // 21 COLOR_3DDKSHADOW
    bgr(227, 227, 227),  // 22 COLOR_3DLIGHT
    bgr(0, 0, 0),        // 23 COLOR_INFOTEXT
    bgr(255, 255, 225),  // 24 COLOR_INFOBK
    bgr(0, 0, 0),        // 25 unused
    bgr(0, 102, 204),    // 26 COLOR_HOTLIGHT
    bgr(0, 120, 215),    // 27 COLOR_GRADIENTACTIVECAPTION
    bgr(191, 205, 219),  // 28 COLOR_GRADIENTINACTIVECAPTION
    bgr(0, 120, 215),    // 29 COLOR_MENUHILIGHT
    bgr(240, 240, 240),  // 30 COLOR_MENUBAR
};

SystemColorProvider& system_color_provider() {
  static SystemColorProvider provider;
  return provider;
}

// Windows MulDiv (rounds to nearest integer, halfway away from zero).
int mul_div(int number, int numerator, int denominator) {
  if (denominator == 0) return -1;
  const std::int64_t product =
      static_cast<std::int64_t>(number) * static_cast<std::int64_t>(numerator);
  if (product >= 0) {
    return static_cast<int>((product + denominator / 2) / denominator);
  }
  return -static_cast<int>((-product + denominator / 2) / denominator);
}

// Mirrors the inline literal copy in CColorValue::FormatBuffer: on overflow it
// overwrites the last copied character with NUL and returns
// STRSAFE_E_INSUFFICIENT_BUFFER.
std::int32_t copy_literal(char16_t* buffer, std::uint32_t capacity,
                          const char16_t* literal) {
  if (capacity == 0 || capacity > 0x7FFFFFFFu || buffer == nullptr) {
    return kColorInvalidArg;
  }
  std::uint32_t remaining = capacity;
  const char16_t* src = literal;
  char16_t* out = buffer;
  while (remaining != 0) {
    const char16_t ch = *src;
    if (ch == 0) break;
    *out++ = ch;
    ++src;
    --remaining;
  }
  if (remaining != 0) {
    *out = 0;
    return kColorOk;
  }
  out[-1] = 0;
  return kColorInsufficientBuffer;
}

std::int32_t copy_n(char16_t* buffer, std::uint32_t capacity,
                    const char16_t* source, std::size_t source_length) {
  if (capacity == 0 || buffer == nullptr) return kColorInvalidArg;
  std::uint32_t remaining = capacity;
  std::size_t to_copy = source_length;
  char16_t* out = buffer;
  while (remaining > 1 && to_copy > 0 && *source != 0) {
    *out++ = *source++;
    --remaining;
    --to_copy;
  }
  *out = 0;
  if (to_copy > 0) return kColorInsufficientBuffer;
  return kColorOk;
}

std::int32_t cch_printf(char16_t* buffer, std::uint32_t capacity,
                        const char16_t* format, int a, int b, int c,
                        float alpha) {
  if (capacity == 0 || buffer == nullptr) return kColorInvalidArg;
  std::string narrow;
  for (const char16_t* p = format; *p; ++p) {
    narrow.push_back(static_cast<char>(*p));
  }
  char temp[256];
  int written;
  if (narrow.find("%g") != std::string::npos) {
    written = std::snprintf(temp, sizeof(temp), narrow.c_str(), a, b, c,
                            static_cast<double>(alpha));
  } else {
    written = std::snprintf(temp, sizeof(temp), narrow.c_str(), a, b, c);
  }
  if (written < 0) {
    buffer[0] = 0;
    return kColorInvalidArg;
  }
  const std::size_t length = static_cast<std::size_t>(written);
  if (length >= capacity) {
    for (std::uint32_t i = 0; i + 1 < capacity; ++i) {
      buffer[i] = static_cast<char16_t>(static_cast<unsigned char>(temp[i]));
    }
    buffer[capacity - 1] = 0;
    return kColorInsufficientBuffer;
  }
  for (std::size_t i = 0; i < length; ++i) {
    buffer[i] = static_cast<char16_t>(static_cast<unsigned char>(temp[i]));
  }
  buffer[length] = 0;
  return kColorOk;
}

std::int32_t format_printf(char16_t* buffer, std::uint32_t capacity,
                           const char16_t* format, int a, int b, int c,
                           float alpha, int hex_color_length) {
  if (format == nullptr) return 0;
  std::uint32_t cch = capacity;
  if (hex_color_length != -1 &&
      static_cast<std::uint32_t>(hex_color_length + 2) < capacity) {
    cch = static_cast<std::uint32_t>(hex_color_length + 2);
  }
  const std::int32_t hr = cch_printf(buffer, cch, format, a, b, c, alpha);
  if (hr == kColorInsufficientBuffer && hex_color_length != -1) return 0;
  return hr;
}

}  // namespace

const ColorTableEntry* css_color_entry_by_index(std::uint32_t index) {
  std::size_t count = 0;
  const ColorTableEntry* table = css_color_table(&count);
  if (index >= count) return nullptr;
  return &table[index];
}

const ColorTableEntry* system_color_entry_by_index(std::uint32_t index) {
  std::size_t count = 0;
  const ColorTableEntry* table = system_color_table(&count);
  if (index >= count) return nullptr;
  return &table[index];
}

const ColorTableEntry* find_css_color_entry(u16string_view name) {
  std::size_t count = 0;
  const ColorTableEntry* table = css_color_table(&count);
  return find_entry(table, count, name);
}

const ColorTableEntry* find_system_color_entry(u16string_view name) {
  std::size_t count = 0;
  const ColorTableEntry* table = system_color_table(&count);
  return find_entry(table, count, name);
}

void set_system_color_provider(SystemColorProvider provider) {
  system_color_provider() = std::move(provider);
}

void reset_system_color_provider() { system_color_provider() = nullptr; }

std::uint32_t get_sys_color(std::uint32_t index) {
  const SystemColorProvider& provider = system_color_provider();
  if (provider) return provider(index);
  constexpr std::size_t kCount =
      sizeof(kDefaultSystemColors) / sizeof(kDefaultSystemColors[0]);
  if (index < kCount) return kDefaultSystemColors[index];
  return 0;
}

CColorValue::CColorValue() : data_(0xFFFFFFFFu), alpha_(1.0f) {}

CColorValue::CColorValue(std::uint32_t raw_data, float alpha)
    : data_(raw_data), alpha_(alpha) {}

std::int32_t CColorValue::from_html_string(const char16_t* text, int length,
                                           ParsingFlags flags) {
  if (text == nullptr || length == 0) {
    data_ = 0xFFFFFFFFu;
    return kColorOk;
  }
  int effective_length = length;
  if (length == -1) {
    effective_length = 0;
    while (text[effective_length] != 0) ++effective_length;
  }

  const char16_t* cursor = text;
  u16string trimmed_storage;
  if (!has_flag(flags, ParsingFlags::NoTrim)) {
    if (effective_length > 0) {
      while (is_char_space_w(*cursor)) {
        ++cursor;
        --effective_length;
        if (effective_length <= 0) break;
      }
      if (effective_length > 0 &&
          is_char_space_w(cursor[effective_length - 1])) {
        trimmed_storage.assign(cursor,
                               static_cast<std::size_t>(effective_length));
        while (!trimmed_storage.empty() &&
               is_char_space_w(trimmed_storage.back())) {
          trimmed_storage.pop_back();
        }
        cursor = trimmed_storage.data();
        effective_length = static_cast<int>(trimmed_storage.size());
      }
    }
  }

  if (effective_length == 0) {
    data_ = 0xFFFFFFFFu;
    return kColorOk;
  }

  if (*cursor == u'#') {
    ++cursor;
    --effective_length;
    return hex_color(cursor, effective_length, flags);
  }

  const std::int32_t hr = name_color(cursor, effective_length, flags);
  if (hr < 0 &&
      (has_flag(flags, ParsingFlags::Lenient) ||
       has_flag(flags, ParsingFlags::HexFallback))) {
    return hex_color(cursor, effective_length, flags);
  }
  return hr;
}

std::int32_t CColorValue::from_html_string(u16string_view text,
                                           ParsingFlags flags) {
  return from_html_string(text.data(), static_cast<int>(text.size()), flags);
}

std::int32_t CColorValue::hex_color(const char16_t* text, int length,
                                    ParsingFlags flags) {
  const bool lenient = has_flag(flags, ParsingFlags::Lenient);
  if (text == nullptr && length > 0) return kColorInvalidArg;
  if (!lenient && length != 6 && length != 3) return kColorInvalidArg;
  if (length < 0) return kColorInvalidArg;

  const int group_size = (length + 2) / 3;
  const char16_t* cursor = text;
  int remaining = length;
  bool valid = true;
  std::uint32_t components[3] = {0, 0, 0};

  for (int component = 0; component < 3; ++component) {
    std::uint32_t value = 0;
    for (int i = 0; i < group_size; ++i) {
      value *= 16;
      if (remaining > 0) {
        const int digit = hex_digit(*cursor);
        if (digit < 0) {
          valid = false;
          value += 0;
        } else {
          value += static_cast<std::uint32_t>(digit);
        }
      }
      if (!lenient && !valid) return kColorInvalidArg;
      if (remaining > 0) {
        ++cursor;
        --remaining;
      }
    }
    components[component] = value;
  }

  std::uint32_t maximum = std::max(components[0], std::max(components[1], components[2]));
  int shifts = 0;
  while (maximum > 0xFFu) {
    maximum >>= 4;
    ++shifts;
  }
  if (shifts > 0) {
    const int shift_bits = 4 * shifts;
    components[0] >>= shift_bits;
    components[1] >>= shift_bits;
    components[2] >>= shift_bits;
  }
  if (length == 3 && group_size == 1) {
    components[0] *= 17;
    components[1] *= 17;
    components[2] *= 17;
  }

  int color_type;
  if (length == 3) {
    color_type = length + 1;
  } else if (length >= 1 && length <= 6) {
    color_type = length + 1;
  } else {
    color_type = 7;
  }

  const std::uint32_t r = components[0] & 0xFFu;
  const std::uint32_t g = components[1] & 0xFFu;
  const std::uint32_t b = components[2] & 0xFFu;
  data_ = r | (g << 8) | (b << 16) |
          (static_cast<std::uint32_t>(color_type) << 24);
  return kColorOk;
}

std::int32_t CColorValue::name_color(const char16_t* text, int length,
                                     ParsingFlags flags) {
  if (text == nullptr || length < 0) return kColorInvalidArg;
  const u16string_view name(text, static_cast<std::size_t>(length));

  if (const ColorTableEntry* entry = find_css_color_entry(name)) {
    data_ = (entry->table_index & 0xFFFFu) | 0x0BFF0000u;
    return kColorOk;
  }
  if (const ColorTableEntry* entry = find_system_color_entry(name)) {
    data_ = (entry->table_index & 0xFFFFu) | 0x0CFF0000u;
    return kColorOk;
  }
  if (csi_equals(name, u"transparent", 11)) {
    data_ = 0x08FFFFFFu;
    return kColorOk;
  }
  if (csi_equals(name, u"currentcolor", 12)) {
    data_ = 0x0AFFFFFFu;
    return kColorOk;
  }
  if (has_flag(flags, ParsingFlags::AllowInvert) &&
      csi_equals(name, u"invert", 6)) {
    data_ = 0x09FFFFFFu;
    return kColorOk;
  }
  return kColorInvalidArg;
}

bool CColorValue::is_valid() const {
  const std::uint32_t t = static_cast<std::uint32_t>(type());
  auto alpha_valid = [&]() { return alpha_ >= 0.0f && alpha_ <= 1.0f; };
  if (t > 0x10u) {
    if (t == 17u || t == 19u) return alpha_valid();
    if (t == 18u) return true;
    if (t == 20u || t == 255u) return true;
    return false;
  }
  if (t >= 0x0Du || t == 0u) return true;
  if (t == 1u) return alpha_valid();
  if (t <= 0x0Au) return true;
  if (t == 11u) return (data_ & 0xFFFFu) < 148u;
  return (data_ & 0xFFFFu) < 29u;
}

bool CColorValue::is_defined() const {
  const std::uint32_t t = static_cast<std::uint32_t>(type());
  if (t == 255u) return false;
  if (t > 0x14u) return true;
  constexpr std::uint32_t kUndefinedMask = 0x104300u;  // bits 8,9,14,20
  return (kUndefinedMask & (1u << t)) == 0;
}

bool CColorValue::is_unset_color() const {
  return type() == ColorType::Unset;
}

bool CColorValue::has_direct_color_ref() const {
  const std::uint32_t t = static_cast<std::uint32_t>(type());
  return t <= 7u || (t > 0x0Fu && t <= 0x13u);
}

std::uint32_t CColorValue::get_pure_color_ref() const {
  const std::uint32_t t = static_cast<std::uint32_t>(type());
  if (t == 1u || t == 7u) return data_ & 0xFFFFFFu;
  if (t != 11u) {
    if (t > 0x13u || (t < 0x10u && t > 6u)) {
      if (t == 9u) return static_cast<std::uint32_t>(-2);
      if (t == 12u) {
        const ColorTableEntry* entry =
            system_color_entry_by_index(data_ & 0xFFFFu);
        if (!entry) return 0;
        return get_sys_color(entry->color & 0xFFFFFFu);
      }
      if (t == 13u) return get_sys_color(data_ & 0xFFFFu);
      return static_cast<std::uint32_t>(-1);
    }
    return data_ & 0xFFFFFFu;
  }
  const ColorTableEntry* entry = css_color_entry_by_index(data_ & 0xFFFFu);
  if (!entry) return 0;
  return entry->color & 0xFFFFFFu;
}

std::uint32_t CColorValue::get_color_ref() const {
  std::uint32_t result = get_pure_color_ref();
  if ((result & 0xFF000000u) == 0) result |= 0x02000000u;
  return result;
}

float CColorValue::get_alpha() const {
  const std::uint32_t t = static_cast<std::uint32_t>(type());
  if (t != 7u && t != 4u && t != 16u && t != 11u) {
    if (t > 0x12u) {
      if (t == 19u) return alpha_;
    } else if (t != 18u && t != 0u && (t == 1u || t > 0x0Fu)) {
      return alpha_;
    }
  }
  if (t == 8u || t == 20u) return 0.0f;
  return 1.0f;
}

void CColorValue::get_color_channels(float& r, float& g, float& b,
                                     float& a) const {
  if (type() == ColorType::Transparent) {
    a = 0.0f;
    b = 0.0f;
    g = 0.0f;
    r = 0.0f;
    return;
  }
  const std::uint32_t ref = get_pure_color_ref();
  r = static_cast<float>(ref & 0xFFu) / 255.0f;
  g = static_cast<float>((ref >> 8) & 0xFFu) / 255.0f;
  b = static_cast<float>((ref >> 16) & 0xFFu) / 255.0f;
  const std::uint32_t t = static_cast<std::uint32_t>(type());
  if (t != 7u &&
      (t == 1u || (t != 16u && t != 4u && (t == 17u || t == 19u)))) {
    a = alpha_;
  } else if (t == 8u || t == 20u) {
    a = 0.0f;
  } else {
    a = 1.0f;
  }
}

int CColorValue::get_hex_color_length(ColorType type) {
  const int t = static_cast<int>(type);
  if (t == 0) return 6;
  const int result = t - 1;
  if (result > 6) return 6;
  return result;
}

const char16_t* CColorValue::get_string_format(ColorType type, bool spaced) {
  const int t = static_cast<int>(type);
  if (t == 0) return u"#%02x%02x%02x";
  if (t == 1) return u"rgba(%d, %d, %d, %g)";
  if (t >= 2 && t <= 4) return u"#%x%x%x";
  if (t >= 5 && t <= 7) return u"#%02x%02x%02x";
  if (t == 13) return u"#%02x%02x%02x";
  if (t == 16) {
    return spaced ? u"rgb(%d, %d, %d)" : u"rgb(%d,%d,%d)";
  }
  if (t == 17) {
    return spaced ? u"rgba(%d, %d, %d, %g)" : u"rgba(%d,%d,%d,%g)";
  }
  if (t == 18) {
    return spaced ? u"hsl(%d, %d%%, %d%%)" : u"hsl(%d,%d%%,%d%%)";
  }
  if (t == 19) {
    return spaced ? u"hsla(%d, %d%%, %d%%, %g)"
                  : u"hsla(%d,%d%%,%d%%,%g)";
  }
  throw std::logic_error("CColorValue::GetStringFormat: unsupported color type");
}

void CColorValue::get_hsl_from_rgb(int r, int g, int b, int& h, int& s,
                                   int& l) {
  const int min_channel = std::min(r, std::min(g, b));
  const int max_channel = std::max(r, std::max(g, b));
  const int lightness = mul_div(max_channel + min_channel, 100, 510);
  l = lightness;
  int hue = 0;
  int saturation = 0;
  if (min_channel == max_channel) {
    hue = 0;
    saturation = 0;
  } else {
    const int delta = max_channel - min_channel;
    const int denominator =
        lightness >= 50 ? (510 - max_channel - min_channel)
                        : (max_channel + min_channel);
    saturation = mul_div(delta, 100, denominator);
    int raw_hue;
    if (r == max_channel) {
      raw_hue = mul_div(g - b, 60, delta);
    } else if (g == max_channel) {
      raw_hue = mul_div(b - r, 60, delta) + 120;
    } else {
      raw_hue = mul_div(r - g, 60, delta) + 240;
    }
    hue = raw_hue < 0 ? raw_hue + 360 : raw_hue;
  }
  h = hue;
  s = saturation;
}

std::int32_t CColorValue::format_buffer(char16_t* buffer, std::uint32_t capacity,
                                        std::uint32_t format_type,
                                        bool spaced) const {
  if (buffer != nullptr && capacity > 0) buffer[0] = 0;

  int r = -1;
  int g = -1;
  int b = -1;
  int hsl_h = -1;
  int hsl_s = -1;
  int hsl_l = -1;
  int hex_length = -1;

  if (has_direct_color_ref()) {
    r = static_cast<int>(data_ & 0xFFu);
    g = static_cast<int>((data_ >> 8) & 0xFFu);
    b = static_cast<int>((data_ >> 16) & 0xFFu);
    hsl_h = r;
    hsl_s = g;
    hsl_l = b;
  }

  if (format_type != 255u && is_defined()) {
    const ColorType actual = type();
    if (actual == ColorType::CssNamed) {
      const ColorTableEntry* entry =
          css_color_entry_by_index(data_ & 0xFFFFu);
      if (entry) {
        r = static_cast<int>(entry->color & 0xFFu);
        g = static_cast<int>((entry->color >> 8) & 0xFFu);
        b = static_cast<int>((entry->color >> 16) & 0xFFu);
      }
    } else if (actual == ColorType::SystemNamed) {
      const ColorTableEntry* entry =
          system_color_entry_by_index(data_ & 0xFFFFu);
      const std::uint32_t sys =
          get_sys_color(entry ? (entry->color & 0xFFFFFFu) : 0u);
      r = static_cast<int>(sys & 0xFFu);
      g = static_cast<int>((sys >> 8) & 0xFFu);
      b = static_cast<int>((sys >> 16) & 0xFFu);
    } else if (actual == ColorType::SystemIndex) {
      const std::uint32_t sys = get_sys_color(data_ & 0xFFFFu);
      r = static_cast<int>(sys & 0xFFu);
      g = static_cast<int>((sys >> 8) & 0xFFu);
      b = static_cast<int>((sys >> 16) & 0xFFu);
    }
    // The original does not run GetHSLFromRGB in this conversion path even
    // when format_type is 18/19; it passes the RGB channel values straight to
    // the HSL format string.
    const char16_t* format =
        get_string_format(static_cast<ColorType>(format_type), spaced);
    return format_printf(buffer, capacity, format, r, g, b, alpha_,
                         hex_length);
  }

  const ColorType actual = type();
  const std::uint32_t t = static_cast<std::uint32_t>(actual);
  if (t == 255u) return 0;

  if (t > 0x0Au) {
    if (t == 11u) {
      const ColorTableEntry* entry =
          css_color_entry_by_index(data_ & 0xFFFFu);
      if (!entry) return kColorInvalidArg;
      return copy_n(buffer, capacity, entry->name, entry->length);
    }
    if (t == 12u) {
      const ColorTableEntry* entry =
          system_color_entry_by_index(data_ & 0xFFFFu);
      if (!entry) return kColorInvalidArg;
      return copy_n(buffer, capacity, entry->name, entry->length);
    }
    if (t == 13u) {
      const std::uint32_t sys = get_sys_color(data_ & 0xFFFFu);
      r = static_cast<int>(sys & 0xFFu);
      g = static_cast<int>((sys >> 8) & 0xFFu);
      b = static_cast<int>((sys >> 16) & 0xFFu);
      const char16_t* format =
          get_string_format(static_cast<ColorType>(t), spaced);
      return format_printf(buffer, capacity, format, r, g, b, alpha_,
                           hex_length);
    }
    if (t < 0x10u) return 0;
    if (t > 0x11u) {
      if (t > 0x13u) return 0;
      const char16_t* format =
          get_string_format(static_cast<ColorType>(t), spaced);
      get_hsl_from_rgb(r, g, b, hsl_h, hsl_s, hsl_l);
      return format_printf(buffer, capacity, format, hsl_h, hsl_s, hsl_l,
                           alpha_, hex_length);
    }
    // Types 16 and 17.
    const char16_t* format =
        get_string_format(static_cast<ColorType>(t), spaced);
    return format_printf(buffer, capacity, format, r, g, b, alpha_,
                         hex_length);
  }

  if (t == 10u) {
    return copy_literal(buffer, capacity, u"currentColor");
  }

  if (t == 0u) goto hex_format;
  if (t == 1u) {
    const char16_t* format = get_string_format(ColorType::Rgba, spaced);
    return format_printf(buffer, capacity, format, r, g, b, alpha_,
                         hex_length);
  }
  if (t <= 3u) goto hex_format;
  if (t == 4u) {
    r &= 0xF;
    g &= 0xF;
    b &= 0xF;
    goto hex_format;
  }
  if (t <= 7u) {
  hex_format:
    const char16_t* format =
        get_string_format(static_cast<ColorType>(t), spaced);
    hex_length = get_hex_color_length(actual);
    return format_printf(buffer, capacity, format, r, g, b, alpha_,
                         hex_length);
  }
  if (t == 8u) return copy_literal(buffer, capacity, u"transparent");
  return copy_literal(buffer, capacity, u"invert");
}

u16string CColorValue::format(std::uint32_t format_type, bool spaced) const {
  char16_t buffer[256];
  format_buffer(buffer, sizeof(buffer) / sizeof(buffer[0]), format_type,
                spaced);
  return u16string(buffer);
}

void CColorValue::composite_source_over(const CColorValue& source,
                                        const CColorValue& dest,
                                        CColorValue& out) {
  float sr, sg, sb, sa;
  float dr, dg, db, da;
  source.get_color_channels(sr, sg, sb, sa);
  dest.get_color_channels(dr, dg, db, da);

  float src_alpha = sa;
  if (src_alpha < 0.0f) {
    src_alpha = 0.0f;
  } else if (src_alpha > 1.0f) {
    src_alpha = 1.0f;
  }
  float dst_alpha = da;
  if (dst_alpha < 0.0f) {
    dst_alpha = 0.0f;
  } else if (dst_alpha > 1.0f) {
    dst_alpha = 1.0f;
  }

  const float dst_weight = (1.0f - src_alpha) * dst_alpha;
  std::uint32_t color = 0;
  float out_alpha = 0.0f;
  if (src_alpha + dst_weight != 0.0f) {
    const float out_channels[3] = {
        (src_alpha * sr + dst_weight * dr) / (src_alpha + dst_weight),
        (src_alpha * sg + dst_weight * dg) / (src_alpha + dst_weight),
        (src_alpha * sb + dst_weight * db) / (src_alpha + dst_weight),
    };
    out_alpha = src_alpha + dst_weight;
    const std::uint32_t rr = static_cast<std::uint8_t>(
        std::floor(out_channels[0] * 255.0f + 0.5f));
    const std::uint32_t gg = static_cast<std::uint8_t>(
        std::floor(out_channels[1] * 255.0f + 0.5f));
    const std::uint32_t bb = static_cast<std::uint8_t>(
        std::floor(out_channels[2] * 255.0f + 0.5f));
    color = rr | (gg << 8) | (bb << 16);
  }
  color |= (static_cast<std::uint32_t>(ColorType::Rgba) << 24);
  out.data_ = color;
  out.alpha_ = out_alpha;
}

std::int32_t get_color_value_from_string(const char16_t* text,
                                         bool /*strict_css1*/,
                                         bool is_standards_css,
                                         std::uint32_t* color_ref) {
  if (text == nullptr || color_ref == nullptr) return kColorInvalidArg;
  CColorValue value;
  const ParsingFlags flags =
      is_standards_css ? ParsingFlags::None : ParsingFlags::Lenient;
  const std::int32_t hr = value.from_html_string(text, -1, flags);
  if (hr >= 0) {
    std::uint32_t ref = value.get_pure_color_ref();
    if ((ref & 0xFF000000u) == 0) ref |= 0x02000000u;
    *color_ref = ref;
  }
  return hr;
}

bool CColorValue::render_equals(const CColorValue& other) const {
  // RenderEquals (0x180043D58):
  //   if (GetPureColorRef(this) != GetPureColorRef(a2)) return false;
  //   return GetAlpha(this) == GetAlpha(a2);
  if (get_pure_color_ref() != other.get_pure_color_ref()) return false;
  return alpha_ == other.alpha_;
}

bool CColorValue::has_alpha() const {
  // HasAlpha (0x180068E50):
  //   t = this[3];
  //   switch (t) { case 4: case 11: return false; case 1: return true; }
  //   if (t <= 0x12) return t != 18 && t > 0x10;
  //   if (t - 19 == 0) return true;
  //   return false;
  const unsigned int t = static_cast<unsigned int>(type());
  if (t == 4u || t == 11u) return false;
  if (t == 1u) return true;
  if (t <= 0x12u) return t != 18u && t > 0x10u;
  return t == 19u;
}

bool CColorValue::is_visible() const {
  // IsVisible (0x180429E50):
  //   t = this[3];
  //   if (t == 0xFF) return false;
  //   if (t <= 0x14 && _bittest(&0x104100, t)) return false;
  //   if (t == 7 || t == 4) return true;
  //   if (t == 17) return alpha >= 0.003f;
  //   if (t == 11) return true;
  //   switch (t) { case 0: case 18: return true;
  //                case 1: case 19: return alpha >= 0.003f;
  //                default: return true; }
  const unsigned int t = static_cast<unsigned int>(type());
  if (t == 0xFFu) return false;
  if (t <= 0x14u && ((0x104100u >> t) & 1u) != 0) return false;
  if (t == 7u || t == 4u) return true;
  if (t == 17u) return alpha_ >= 0.003f;
  if (t == 11u) return true;
  switch (t) {
    case 0u:
    case 18u:
      return true;
    case 1u:
    case 19u:
      return alpha_ >= 0.003f;
    default:
      return true;
  }
}

bool CColorValue::is_opaque() const {
  // IsOpaque (0x18042868C):
  //   return this[3] != 10 && IsVisible(this) && GetAlpha(this) == 1.0;
  return static_cast<unsigned int>(type()) != 10u && is_visible() &&
         alpha_ == 1.0f;
}

std::uint32_t CColorValue::get_into_rgb() const {
  // GetIntoRGB (0x18005FFC4):
  //   if (this[3] == 8) return 0;
  //   p = GetPureColorRef(this);
  //   return (p & 0xFF00) | ((u8)p << 16) | BYTE2(p);
  if (type() == ColorType::Transparent) return 0;
  const std::uint32_t p = get_pure_color_ref();
  return (p & 0xFF00u) | ((p & 0xFFu) << 16) | ((p >> 16) & 0xFFu);
}

std::uint32_t CColorValue::get_into_abgr() const {
  // GetIntoABGR (0x1807F5060):
  //   if (this[3] == 8) return 0;
  //   p = GetPureColorRef(this); a = GetAlpha(this);
  //   return p + ((int)(fminf(1, fmaxf(0, a)) * 255.0f) << 24);
  if (type() == ColorType::Transparent) return 0;
  const std::uint32_t p = get_pure_color_ref();
  const float a = std::min(1.0f, std::max(0.0f, alpha_));
  return p + (static_cast<std::uint32_t>(static_cast<int>(a * 255.0f)) << 24);
}

void CColorValue::get_hsl(int& h, int& s, int& l) const {
  // GetHSL (0x1807F4FFC):
  //   if (this[3] == 8) { r = g = b = 0; }
  //   else { p = GetPureColorRef(this); r = (u8)p; g = BYTE1(p); b = BYTE2(p); }
  //   GetHSLFromRGB(r, g, b, a2, a3, a4);
  int r = 0;
  int g = 0;
  int b = 0;
  if (type() != ColorType::Transparent) {
    const std::uint32_t p = get_pure_color_ref();
    r = static_cast<int>(p & 0xFFu);
    g = static_cast<int>((p >> 8) & 0xFFu);
    b = static_cast<int>((p >> 16) & 0xFFu);
  }
  get_hsl_from_rgb(r, g, b, h, s, l);
}

std::uint32_t CColorValue::get_into_pargb() const {
  // GetIntoPARGB (0x1807F50B4), from the assembly:
  //   p = GetPureColorRef(this);            // 0x00BBGGRR
  //   a = fminf(1.0, fmaxf(0.0, GetAlpha(this)));
  //   return ((int)(a * 255.0f) << 24) | ((int)(R * a) << 16) |
  //          ((int)(G * a) << 8) | (int)(B * a);
  // (the shifts build A, R, G, B from the low byte upwards).
  const std::uint32_t p = get_pure_color_ref();
  const float a = std::min(1.0f, std::max(0.0f, alpha_));
  const auto channel = [a](std::uint32_t value) {
    return static_cast<std::uint32_t>(
               static_cast<int>(static_cast<float>(value) * a))
           << 0;
  };
  const std::uint32_t r = channel(p & 0xFFu);
  const std::uint32_t g = channel((p >> 8) & 0xFFu);
  const std::uint32_t b = channel((p >> 16) & 0xFFu);
  const std::uint32_t a255 = static_cast<std::uint32_t>(
      static_cast<int>(a * 255.0f));
  return (a255 << 24) | (r << 16) | (g << 8) | b;
}

unsigned char CColorValue::set_from_ole_color(int ole_color) {
  // SetFromOleColor (0x1807F5170):
  //   if (a2 >= 0) *(DWORD*)this = a2 & 0xFFFFFF;
  //   else { this[3] = 13; this[2] = 0xFF; *(WORD*)this = (u8)a2; }
  //   this[3] = result;
  std::uint32_t data = data_;
  unsigned char type = 0;
  if (ole_color >= 0) {
    data = static_cast<std::uint32_t>(ole_color) & 0xFFFFFFu;
  } else {
    type = 13;
    data = (data & 0x0000FF00u) |
           static_cast<std::uint32_t>(
               static_cast<unsigned char>(ole_color)) |
           0x00FF0000u;  // byte 2 = 0xFF, byte 1 kept
  }
  data = (data & 0x00FFFFFFu) | (static_cast<std::uint32_t>(type) << 24);
  data_ = data;
  return type;
}

}  // namespace edgehtml
