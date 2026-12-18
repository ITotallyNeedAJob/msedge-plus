// SPDX-License-Identifier: MIT
//
// Built-in 5x7 bitmap font metrics shared by layout and the software
// rasterizer. Font design units: 10 units per em, 5x7 glyph cell, 6-unit
// advance, baseline 8 units below the em top.
#pragma once

#include <cstdint>

#include "edgehtml/types.h"

namespace edgehtml {

// Returns 7 row bytes (5 bits each, bit 4 = leftmost) for ASCII 32..126.
// Unknown code points map to '?'.
const unsigned char* font5x7_glyph(char32_t codepoint);

// 6 font units per character = 0.6em.
float font_char_advance(char32_t codepoint, float font_size, bool bold = false);
float font_text_width(u16string_view text, float font_size, bool bold = false);
float font_ascent(float font_size);   // 0.8em
float font_descent(float font_size);  // 0.2em
float font_line_height(float font_size);  // 1.2em

}  // namespace edgehtml
