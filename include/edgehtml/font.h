// SPDX-License-Identifier: MIT
//
// Built-in 5x7 bitmap font metrics shared by layout and the software
// rasterizer. Font design units: 10 units per em, 5x7 glyph cell, 6-unit
// advance, baseline 8 units below the em top.
#pragma once

#include <cstdint>
#include <functional>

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

struct FontSpec {
  u16string_view families;
  float size = 16.0f;
  int weight = 400;
  bool italic = false;
};

struct TextMetrics {
  float advance = 0.0f;
  float ascent = 0.0f;
  float descent = 0.0f;
};

// Measure the same shaped run that the rasterizer uses. Does not rasterize.
TextMetrics measure_text(u16string_view text, const FontSpec& font);

struct GlyphMask {
  int left, top, width, height;
  int pitch;
  const unsigned char* pixels;  // 8-bit grayscale, valid only during the callback

  const unsigned char* row(int y) const {
    return pitch >= 0 ? pixels + y * pitch : pixels + (height - 1 - y) * -pitch;
  }
};
using GlyphMaskSink = std::function<void(const GlyphMask&)>;

// Coordinates are relative to the run's baseline, with positive Y downward.
// Returns false only if no real face could be used (caller draws bitmap text).
bool rasterize_text(u16string_view text, const FontSpec& font,
                    const GlyphMaskSink& sink, float fractional_x = 0.0f);

// Identity-transform content path of CDXRenderTarget::SnapGlyphRunBaseline.
float snap_text_baseline(float baseline);

// Restricted content helpers must disable system fonts before touching them.
// This only changes the calling thread (including its layout and paint passes).
void set_system_fonts_enabled_for_thread(bool enabled);

}  // namespace edgehtml
