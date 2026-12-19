// SPDX-License-Identifier: MIT
//
// Software rasterizer for the reconstructed EdgeHTML layout pipeline:
// RGBA8888/ARGB framebuffer, rectangles, borders, bitmap text, list markers,
// replaced-element placeholders, clipping and PNG/PPM output.
#pragma once

#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

#include "edgehtml/layout.h"
#include "edgehtml/types.h"

namespace edgehtml {

class Framebuffer {
 public:
  Framebuffer() = default;
  Framebuffer(int width, int height);

  void resize(int width, int height);
  int width() const { return width_; }
  int height() const { return height_; }

  void clear(std::uint32_t argb);
  const std::vector<std::uint32_t>& pixels() const { return pixels_; }
  std::vector<std::uint32_t>& pixels() { return pixels_; }

  // Clip rectangle (intersected with the current clip; nested push/pop).
  void push_clip(float x, float y, float w, float h);
  void pop_clip();

  // Blending primitives. Channels r,g,b,a are 0..1.
  void blend_pixel(int x, int y, float r, float g, float b, float a);
  void fill_rect(float x, float y, float w, float h, float r, float g, float b,
                 float a);
  void draw_text(u16string_view text, float x, float baseline, const FontSpec& font,
                 float r, float g, float b, float a);
  void draw_text(u16string_view text, float x, float baseline, float font_size,
                 bool bold, bool italic, float r, float g, float b, float a) {
    draw_text(text, x, baseline, {{}, font_size, bold ? 700 : 400, italic}, r, g, b, a);
  }
  void draw_circle(float cx, float cy, float radius, float r, float g, float b,
                   float a);
  void draw_line(float x1, float y1, float x2, float y2, float thickness,
                 float r, float g, float b, float a);

 private:
  struct ClipRect {
    int x0, y0, x1, y1;
  };
  void apply_clip(int* x0, int* y0, int* x1, int* y1) const;

  int width_ = 0;
  int height_ = 0;
  std::vector<std::uint32_t> pixels_;
  std::vector<ClipRect> clip_stack_;
};

struct RenderOptions {
  std::uint32_t background = 0xFFFFFFFFu;
  bool debug_boxes = false;
};

class Renderer {
 public:
  void render(const LayoutBox& root, Framebuffer& framebuffer,
              const RenderOptions& options = RenderOptions());
};

// Writes an opaque PNG (RGB8, stored deflate blocks - no external deps).
bool write_png(std::ostream& out, int width, int height,
               const std::vector<std::uint32_t>& pixels);
bool write_png(const std::string& path, int width, int height,
               const std::vector<std::uint32_t>& pixels);
bool write_ppm(const std::string& path, int width, int height,
               const std::vector<std::uint32_t>& pixels);

}  // namespace edgehtml
