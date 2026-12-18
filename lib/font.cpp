// SPDX-License-Identifier: MIT
//
// Built-in 5x7 bitmap font metrics.
#include "edgehtml/font.h"

namespace edgehtml {
namespace {

#include "font5x7.inc"

}  // namespace

const unsigned char* font5x7_glyph(char32_t codepoint) {
  if (codepoint < 32 || codepoint > 126) codepoint = '?';
  return kFont5x7[codepoint - 32];
}

float font_char_advance(char32_t codepoint, float font_size, bool bold) {
  (void)codepoint;
  (void)bold;
  return font_size * 0.6f;
}

float font_text_width(u16string_view text, float font_size, bool bold) {
  float width = 0.0f;
  for (std::size_t i = 0; i < text.size(); ++i) {
    char16_t c = text[i];
    if (c >= 0xD800 && c <= 0xDBFF && i + 1 < text.size() &&
        text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF) {
      ++i;  // surrogate pair counts as one glyph (rendered as '?')
    }
    width += font_char_advance(c, font_size, bold);
  }
  return width;
}

float font_ascent(float font_size) { return font_size * 0.8f; }
float font_descent(float font_size) { return font_size * 0.2f; }
float font_line_height(float font_size) { return font_size * 1.2f; }

}  // namespace edgehtml
