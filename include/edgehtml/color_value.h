// SPDX-License-Identifier: MIT
//
// Portable reconstruction of CColorValue / GetColorValueFromString from
// edgehtml.dll 11.00.17763.9623 (Windows 10 1809). See docs/EVIDENCE.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

#include "edgehtml/types.h"

namespace edgehtml {

// COLORTYPE byte stored at CColorValue+3. Values and semantics recovered from
// CColorValue::IsValid / IsDefined / HasDirectColorRef / GetStringFormat.
enum class ColorType : std::uint8_t {
  Direct = 0,          // direct 0x00BBGGRR value, #rrggbb format
  Rgba = 1,            // direct BGR + float alpha, rgba(...) format
  Hex1 = 2,            // 1 hex digit  -> "#%x%x%x"
  Hex2 = 3,            // 2 hex digits -> "#%x%x%x"
  Hex3 = 4,            // 3 hex digits -> "#%x%x%x"
  Hex4 = 5,            // 4 hex digits -> "#%02x%02x%02x"
  Hex5 = 6,            // 5 hex digits -> "#%02x%02x%02x"
  Hex6 = 7,            // 6 hex digits -> "#%02x%02x%02x"
  Transparent = 8,     // "transparent"
  Invert = 9,          // "invert"
  CurrentColor = 10,   // "currentColor"
  CssNamed = 11,       // low 16 bits = index into g_CssColorTable
  SystemNamed = 12,    // low 16 bits = index into g_SystemColorTable
  SystemIndex = 13,    // low 16 bits = GetSysColor index
  Unset = 14,          // IsUnsetColor() == true
  Reserved15 = 15,
  Rgb = 16,            // rgb(...) format
  RgbaExplicit = 17,   // rgba(...) format with float alpha
  Hsl = 18,            // hsl(...) format
  Hsla = 19,           // hsla(...) format with float alpha
  TransparentExplicit = 20,  // IsDefined() == false, GetAlpha() == 0
  Invalid = 255,       // uninitialised / parse failure
};

// CColorValue::ParsingFlags (passed to FromHtmlString / HexColor / NameColor).
enum class ParsingFlags : std::uint32_t {
  None = 0,
  AllowInvert = 1,   // accept the "invert" keyword
  Lenient = 2,       // allow arbitrary hex lengths and non-hex digits as 0
  HexFallback = 4,   // fall back to HexColor when NameColor fails
  NoTrim = 8,        // do not trim leading/trailing whitespace
};

constexpr ParsingFlags operator|(ParsingFlags a, ParsingFlags b) {
  return static_cast<ParsingFlags>(static_cast<std::uint32_t>(a) |
                                   static_cast<std::uint32_t>(b));
}
constexpr ParsingFlags operator&(ParsingFlags a, ParsingFlags b) {
  return static_cast<ParsingFlags>(static_cast<std::uint32_t>(a) &
                                   static_cast<std::uint32_t>(b));
}
constexpr bool has_flag(ParsingFlags flags, ParsingFlags flag) {
  return (static_cast<std::uint32_t>(flags) &
          static_cast<std::uint32_t>(flag)) != 0;
}

constexpr std::int32_t kColorOk = 0;
constexpr std::int32_t kColorInvalidArg =
    static_cast<std::int32_t>(0x80070057u);
constexpr std::int32_t kColorInsufficientBuffer =
    static_cast<std::int32_t>(0x8007007Au);

// Original COLORVALUE_PAIR entry (24 bytes in the PE image).
struct ColorTableEntry {
  const char16_t* name;
  std::size_t length;
  std::uint32_t color;        // CSS: 0x00BBGGRR; system: GetSysColor index
  std::uint32_t table_index;  // byte at entry+19
};

// g_CssColorTable (148 entries) and g_SystemColorTable (29 entries).
const ColorTableEntry* css_color_table(std::size_t* count = nullptr);
const ColorTableEntry* system_color_table(std::size_t* count = nullptr);
const ColorTableEntry* css_color_entry_by_index(std::uint32_t index);
const ColorTableEntry* system_color_entry_by_index(std::uint32_t index);
const ColorTableEntry* find_css_color_entry(u16string_view name);
const ColorTableEntry* find_system_color_entry(u16string_view name);

// GetSysColor is a Windows OS dependency. The reconstruction exposes a hook so
// callers/tests can supply deterministic values; the default provider returns
// the Windows 10 1809 default palette approximation.
using SystemColorProvider = std::function<std::uint32_t(std::uint32_t)>;
void set_system_color_provider(SystemColorProvider provider);
void reset_system_color_provider();
std::uint32_t get_sys_color(std::uint32_t index);

class CColorValue {
 public:
  CColorValue();
  CColorValue(std::uint32_t raw_data, float alpha);

  std::uint32_t raw_data() const { return data_; }
  float alpha() const { return alpha_; }
  void set_raw_data(std::uint32_t data) { data_ = data; }
  void set_alpha(float alpha) { alpha_ = alpha; }
  ColorType type() const {
    return static_cast<ColorType>((data_ >> 24) & 0xFFu);
  }

  // CColorValue::FromHtmlString (0x18043d9a0). length == -1 means NUL-terminated.
  std::int32_t from_html_string(const char16_t* text, int length,
                                ParsingFlags flags = ParsingFlags::None);
  std::int32_t from_html_string(u16string_view text,
                                ParsingFlags flags = ParsingFlags::None);

  // CColorValue::HexColor (0x18043dae0) / NameColor (0x180440548).
  std::int32_t hex_color(const char16_t* text, int length,
                         ParsingFlags flags = ParsingFlags::None);
  std::int32_t name_color(const char16_t* text, int length,
                          ParsingFlags flags = ParsingFlags::None);

  bool is_valid() const;              // 0x1802e57b8
  bool is_defined() const;            // 0x18035db50
  bool is_unset_color() const;        // 0x1807a8588
  bool has_direct_color_ref() const;  // 0x180429b88
  std::uint32_t get_pure_color_ref() const;  // 0x180428f20
  // CColorValue::RenderEquals (0x180043D58): equal pure color refs and equal
  // alpha (an exact float comparison).
  bool render_equals(const CColorValue& other) const;
  // CColorValue::HasAlpha (0x180068E50): true only for types 1, 17 and 19.
  bool has_alpha() const;
  // CColorValue::IsVisible (0x180429E50): false for Invalid (255), for types
  // 8/14/20 and for the alpha-bearing types whose alpha is below 0.003.
  bool is_visible() const;
  // CColorValue::IsOpaque (0x18042868C): not CurrentColor, visible and alpha
  // exactly 1.
  bool is_opaque() const;
  // CColorValue::GetIntoRGB (0x18005FFC4): 0 for Transparent, otherwise the
  // pure color ref rearranged to 0x00RRGGBB.
  std::uint32_t get_into_rgb() const;
  // CColorValue::GetIntoABGR (0x1807F5060): 0 for Transparent, otherwise the
  // pure color ref plus the clamped alpha (times 255) in the top byte.
  std::uint32_t get_into_abgr() const;
  // CColorValue::GetIntoPARGB (0x1807F50B4): the premultiplied ARGB value -
  // the clamped alpha in the top byte (times 255) and each pure-ref channel
  // (0x00BBGGRR) multiplied by it. No Transparent special case.
  std::uint32_t get_into_pargb() const;
  // CColorValue::SetFromOleColor (0x1807F5170): a non-negative OLE color
  // becomes its low 24 bits with type 0; a negative one (a system color index)
  // keeps byte 1, sets byte 0 to the index, byte 2 to 0xFF and the type to 13.
  // Returns the type byte.
  unsigned char set_from_ole_color(int ole_color);
  // CColorValue::GetHSL (0x1807F4FFC): the pure color ref's channels (zeros
  // for Transparent) through GetHSLFromRGB.
  void get_hsl(int& h, int& s, int& l) const;
  std::uint32_t get_color_ref() const;       // 0x1804289a4
  float get_alpha() const;                   // 0x18042a4a0
  void get_color_channels(float& r, float& g, float& b,
                          float& a) const;  // 0x180428e30

  // 0x1801caee4 / 0x1801cae60 / 0x1801cc260.
  static int get_hex_color_length(ColorType type);
  int get_hex_color_length() const { return get_hex_color_length(type()); }
  static const char16_t* get_string_format(ColorType type, bool spaced);
  static void get_hsl_from_rgb(int r, int g, int b, int& h, int& s, int& l);

  // CColorValue::FormatBuffer (0x1801cac00). format_type == 255 means "use the
  // value's own type", matching the original callers.
  std::int32_t format_buffer(char16_t* buffer, std::uint32_t capacity,
                             std::uint32_t format_type = 255,
                             bool spaced = false) const;
  u16string format(std::uint32_t format_type = 255,
                   bool spaced = false) const;

  // 0x1802f7aa4.
  static void composite_source_over(const CColorValue& source,
                                    const CColorValue& dest,
                                    CColorValue& out);

 private:
  std::uint32_t data_;
  float alpha_;
};

// GetColorValueFromString export (0x1807f51a0). fStrictCSS1 is ignored by the
// original function; non-standards CSS uses ParsingFlags::Lenient (2).
std::int32_t get_color_value_from_string(const char16_t* text,
                                         bool strict_css1,
                                         bool is_standards_css,
                                         std::uint32_t* color_ref);

}  // namespace edgehtml
