// SPDX-License-Identifier: MIT
//
// Software rasterizer and PNG writer (no external dependencies).
#include "edgehtml/render.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

#include "edgehtml/font.h"

namespace edgehtml {
namespace {

inline float clamp01(float v) {
  return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

u16string lower_u16(u16string_view s) {
  u16string out;
  out.reserve(s.size());
  for (char16_t c : s) {
    out.push_back((c >= u'A' && c <= u'Z') ? static_cast<char16_t>(c + 32) : c);
  }
  return out;
}

inline std::uint32_t pack_argb(float r, float g, float b, float a) {
  auto ch = [](float v) -> std::uint32_t {
    float f = clamp01(v) * 255.0f + 0.5f;
    std::uint32_t i = static_cast<std::uint32_t>(f);
    return i > 255u ? 255u : i;
  };
  return (ch(a) << 24) | (ch(r) << 16) | (ch(g) << 8) | ch(b);
}

}  // namespace

// ---- Framebuffer -----------------------------------------------------------

Framebuffer::Framebuffer(int width, int height) { resize(width, height); }

void Framebuffer::resize(int width, int height) {
  width_ = std::max(0, width);
  height_ = std::max(0, height);
  pixels_.assign(static_cast<std::size_t>(width_) *
                     static_cast<std::size_t>(height_),
                 0xFFFFFFFFu);
  clip_stack_.clear();
}

void Framebuffer::clear(std::uint32_t argb) {
  std::fill(pixels_.begin(), pixels_.end(), argb);
}

void Framebuffer::push_clip(float x, float y, float w, float h) {
  ClipRect r;
  r.x0 = static_cast<int>(std::floor(x));
  r.y0 = static_cast<int>(std::floor(y));
  r.x1 = static_cast<int>(std::ceil(x + w));
  r.y1 = static_cast<int>(std::ceil(y + h));
  if (!clip_stack_.empty()) {
    const ClipRect& p = clip_stack_.back();
    r.x0 = std::max(r.x0, p.x0);
    r.y0 = std::max(r.y0, p.y0);
    r.x1 = std::min(r.x1, p.x1);
    r.y1 = std::min(r.y1, p.y1);
  }
  clip_stack_.push_back(r);
}

void Framebuffer::pop_clip() {
  if (!clip_stack_.empty()) clip_stack_.pop_back();
}

void Framebuffer::apply_clip(int* x0, int* y0, int* x1, int* y1) const {
  *x0 = std::max(*x0, 0);
  *y0 = std::max(*y0, 0);
  *x1 = std::min(*x1, width_);
  *y1 = std::min(*y1, height_);
  if (!clip_stack_.empty()) {
    const ClipRect& c = clip_stack_.back();
    *x0 = std::max(*x0, c.x0);
    *y0 = std::max(*y0, c.y0);
    *x1 = std::min(*x1, c.x1);
    *y1 = std::min(*y1, c.y1);
  }
}

void Framebuffer::blend_pixel(int x, int y, float r, float g, float b, float a) {
  if (x < 0 || y < 0 || x >= width_ || y >= height_) return;
  if (!clip_stack_.empty()) {
    const ClipRect& c = clip_stack_.back();
    if (x < c.x0 || y < c.y0 || x >= c.x1 || y >= c.y1) return;
  }
  a = clamp01(a);
  if (a <= 0.0f) return;
  std::uint32_t& dst = pixels_[static_cast<std::size_t>(y) *
                                    static_cast<std::size_t>(width_) +
                                static_cast<std::size_t>(x)];
  if (a >= 0.999f) {
    dst = pack_argb(r, g, b, 1.0f);
    return;
  }
  float dr = static_cast<float>((dst >> 16) & 0xFF) / 255.0f;
  float dg = static_cast<float>((dst >> 8) & 0xFF) / 255.0f;
  float db = static_cast<float>(dst & 0xFF) / 255.0f;
  float nr = r * a + dr * (1.0f - a);
  float ng = g * a + dg * (1.0f - a);
  float nb = b * a + db * (1.0f - a);
  dst = pack_argb(nr, ng, nb, 1.0f);
}

void Framebuffer::fill_rect(float x, float y, float w, float h, float r,
                            float g, float b, float a) {
  if (w <= 0.0f || h <= 0.0f || a <= 0.0f) return;
  int x0 = static_cast<int>(std::floor(x));
  int y0 = static_cast<int>(std::floor(y));
  int x1 = static_cast<int>(std::ceil(x + w));
  int y1 = static_cast<int>(std::ceil(y + h));
  apply_clip(&x0, &y0, &x1, &y1);
  if (x0 >= x1 || y0 >= y1) return;
  a = clamp01(a);
  if (a >= 0.999f) {
    std::uint32_t argb = pack_argb(r, g, b, 1.0f);
    for (int py = y0; py < y1; ++py) {
      std::uint32_t* row = pixels_.data() +
                           static_cast<std::size_t>(py) *
                               static_cast<std::size_t>(width_);
      for (int px = x0; px < x1; ++px) row[px] = argb;
    }
    return;
  }
  for (int py = y0; py < y1; ++py) {
    for (int px = x0; px < x1; ++px) blend_pixel(px, py, r, g, b, a);
  }
}

void Framebuffer::draw_text(u16string_view text, float x, float baseline,
                            const FontSpec& font, float r, float g, float b, float a) {
  if (!(font.size > 0.0f && a > 0.0f) || !std::isfinite(font.size) ||
      !(std::abs(x) < 1e8f && std::abs(baseline) < 1e8f)) return;
  const int origin_x = static_cast<int>(std::floor(x));
  const int origin_y = static_cast<int>(snap_text_baseline(baseline));
  if (rasterize_text(text, font, [&](const GlyphMask& glyph) {
        const int left = origin_x + glyph.left;
        const int top = origin_y + glyph.top;
        int x0 = left, y0 = top, x1 = left + glyph.width, y1 = top + glyph.height;
        apply_clip(&x0, &y0, &x1, &y1);
        for (int py = y0; py < y1; ++py) {
          const auto* row = glyph.row(py - top);
          for (int px = x0; px < x1; ++px) {
            const auto coverage = row[px - left];
            if (coverage) blend_pixel(px, py, r, g, b, a * (coverage / 255.0f));
          }
        }
      }, x - origin_x)) return;
  const float font_size = std::min(font.size, 512.0f);
  const bool bold = font.weight >= 600;
  const bool italic = font.italic;
  float scale = font_size / 10.0f;
  if (scale <= 0.0f) return;
  float bold_extra = bold ? std::max(1.0f, scale * 0.35f) : 0.0f;
  float cursor = x;
  for (std::size_t i = 0; i < text.size(); ++i) {
    char16_t c = text[i];
    char32_t cp = c;
    if (c >= 0xD800 && c <= 0xDBFF && i + 1 < text.size() &&
        text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF) {
      ++i;
      cp = 0xFFFD;
    }
    const unsigned char* glyph = font5x7_glyph(cp);
    for (int row = 0; row < 7; ++row) {
      unsigned char bits = glyph[row];
      if (bits == 0) continue;
      float row_x = cursor;
      if (italic) row_x += static_cast<float>(6 - row) * 0.18f * scale;
      float py = baseline - static_cast<float>(7 - row) * scale;
      for (int col = 0; col < 5; ++col) {
        if ((bits & (1u << (4 - col))) == 0) continue;
        float px = row_x + static_cast<float>(col) * scale;
        fill_rect(px, py, scale + bold_extra, scale, r, g, b, a);
      }
    }
    cursor += font_char_advance(cp, font_size, bold);
  }
}

void Framebuffer::draw_circle(float cx, float cy, float radius, float r,
                              float g, float b, float a) {
  if (radius <= 0.0f || a <= 0.0f) return;
  int x0 = static_cast<int>(std::floor(cx - radius));
  int y0 = static_cast<int>(std::floor(cy - radius));
  int x1 = static_cast<int>(std::ceil(cx + radius));
  int y1 = static_cast<int>(std::ceil(cy + radius));
  apply_clip(&x0, &y0, &x1, &y1);
  float r2 = radius * radius;
  for (int py = y0; py < y1; ++py) {
    for (int px = x0; px < x1; ++px) {
      float dx = static_cast<float>(px) + 0.5f - cx;
      float dy = static_cast<float>(py) + 0.5f - cy;
      if (dx * dx + dy * dy <= r2) blend_pixel(px, py, r, g, b, a);
    }
  }
}

void Framebuffer::draw_line(float x1, float y1, float x2, float y2,
                            float thickness, float r, float g, float b,
                            float a) {
  if (thickness <= 0.0f || a <= 0.0f) return;
  float half = thickness * 0.5f;
  int bx0 = static_cast<int>(std::floor(std::min(x1, x2) - half));
  int by0 = static_cast<int>(std::floor(std::min(y1, y2) - half));
  int bx1 = static_cast<int>(std::ceil(std::max(x1, x2) + half));
  int by1 = static_cast<int>(std::ceil(std::max(y1, y2) + half));
  apply_clip(&bx0, &by0, &bx1, &by1);
  float dx = x2 - x1;
  float dy = y2 - y1;
  float len2 = dx * dx + dy * dy;
  for (int py = by0; py < by1; ++py) {
    for (int px = bx0; px < bx1; ++px) {
      float pxc = static_cast<float>(px) + 0.5f - x1;
      float pyc = static_cast<float>(py) + 0.5f - y1;
      float t = len2 > 0.0f ? (pxc * dx + pyc * dy) / len2 : 0.0f;
      t = std::max(0.0f, std::min(1.0f, t));
      float qx = pxc - t * dx;
      float qy = pyc - t * dy;
      if (qx * qx + qy * qy <= half * half) blend_pixel(px, py, r, g, b, a);
    }
  }
}

// ---- Painter ---------------------------------------------------------------

namespace {

struct PaintState {
  float opacity = 1.0f;
};

void draw_border_side(Framebuffer& fb, const Rect& r, int side, float width,
                      BorderStyle style, const Color& color, float opacity) {
  if (width <= 0.0f || style == BorderStyle::None ||
      style == BorderStyle::Hidden) {
    return;
  }
  float a = color.a * opacity;
  if (a <= 0.0f) return;
  float x = r.x, y = r.y, w = r.w, h = r.h;
  bool horizontal = (side == 0 || side == 2);
  if (side == 0) {
    y = r.y;
    h = width;
  } else if (side == 1) {
    x = r.right() - width;
    w = width;
  } else if (side == 2) {
    y = r.bottom() - width;
    h = width;
  } else {
    x = r.x;
    w = width;
  }
  if (style == BorderStyle::Solid) {
    fb.fill_rect(x, y, w, h, color.r, color.g, color.b, a);
    return;
  }
  if (style == BorderStyle::Double) {
    float part = std::max(1.0f, width / 3.0f);
    if (horizontal) {
      fb.fill_rect(x, y, w, part, color.r, color.g, color.b, a);
      fb.fill_rect(x, y + h - part, w, part, color.r, color.g, color.b, a);
    } else {
      fb.fill_rect(x, y, part, h, color.r, color.g, color.b, a);
      fb.fill_rect(x + w - part, y, part, h, color.r, color.g, color.b, a);
    }
    return;
  }
  // Dashed / dotted.
  float dash = style == BorderStyle::Dotted ? std::max(1.0f, width)
                                            : std::max(3.0f, width * 2.0f);
  float gap = dash;
  if (horizontal) {
    for (float cx = x; cx < x + w; cx += dash + gap) {
      float seg = std::min(dash, x + w - cx);
      fb.fill_rect(cx, y, seg, h, color.r, color.g, color.b, a);
    }
  } else {
    for (float cy = y; cy < y + h; cy += dash + gap) {
      float seg = std::min(dash, y + h - cy);
      fb.fill_rect(x, cy, w, seg, color.r, color.g, color.b, a);
    }
  }
}

void paint_box(const LayoutBox& box, Framebuffer& fb, float parent_opacity,
               const RenderOptions& options);

void paint_abs_in_subtree(const LayoutBox& box, Framebuffer& fb,
                          float opacity, const RenderOptions& options);

void paint_box_children(const LayoutBox& box, Framebuffer& fb, float opacity,
                        const RenderOptions& options) {
  bool has_lines = !box.lines.empty();
  for (const auto& cp : box.children) {
    const LayoutBox* child = cp.get();
    if (child->style.display == Display::None) continue;
    if (child->painted_in_line) continue;
    if (has_lines) {
      // Inline-level children are painted through the line fragments; only
      // out-of-flow boxes (absolute/fixed) are painted directly.
      if (child->is_absolute) {
        paint_box(*child, fb, opacity, options);
      } else if (child->type == BoxType::Inline) {
        paint_abs_in_subtree(*child, fb, opacity, options);
      }
      continue;
    } else {
      if (child->type == BoxType::Text || child->type == BoxType::Inline ||
          child->type == BoxType::InlineBlock ||
          (child->type == BoxType::Replaced && !child->is_absolute)) {
        // Inline boxes are painted via line fragments of their container.
        if (child->is_absolute) paint_box(*child, fb, opacity, options);
        continue;
      }
    }
    paint_box(*child, fb, opacity, options);
  }
}

void paint_abs_in_subtree(const LayoutBox& box, Framebuffer& fb,
                          float opacity, const RenderOptions& options) {
  for (const auto& cp : box.children) {
    if (cp->is_absolute) paint_box(*cp, fb, opacity, options);
    else paint_abs_in_subtree(*cp, fb, opacity, options);
  }
}

void paint_replaced(const LayoutBox& box, Framebuffer& fb, float opacity) {
  const ComputedStyle& s = box.style;
  const Rect& r = box.border_box;
  if (r.w <= 0.0f || r.h <= 0.0f) return;
  const Node* n = box.node;
  u16string tag = n != nullptr ? n->tag_name : u16string();
  if (tag == u"img") {
    if (box.image && box.image->valid()) {
      const Rect& c = box.content_box;
      if (!(c.w > 0 && c.h > 0 && std::isfinite(c.x) && std::isfinite(c.y) &&
            std::isfinite(c.w) && std::isfinite(c.h))) return;
      auto bound = [](float v, int limit) {
        return static_cast<int>(std::clamp(std::ceil(v - 0.5f), 0.0f,
                                           static_cast<float>(limit)));
      };
      const auto& image = *box.image;
      for (int y = bound(c.y, fb.height()); y < bound(c.bottom(), fb.height()); ++y) {
        int sy = std::clamp(static_cast<int>((y + 0.5f - c.y) / c.h * image.height),
                            0, image.height - 1);
        for (int x = bound(c.x, fb.width()); x < bound(c.right(), fb.width()); ++x) {
          int sx = std::clamp(static_cast<int>((x + 0.5f - c.x) / c.w * image.width),
                              0, image.width - 1);
          auto pixel = image.pixels[static_cast<std::size_t>(sy) * image.width + sx];
          fb.blend_pixel(x, y, ((pixel >> 16) & 255) / 255.0f,
                         ((pixel >> 8) & 255) / 255.0f, (pixel & 255) / 255.0f,
                         (pixel >> 24) / 255.0f * opacity);
        }
      }
      return;
    }
    // Placeholder image: light panel with border and a simple mountain/sun.
    if (s.background_color.a <= 0.0f)
      fb.fill_rect(r.x, r.y, r.w, r.h, 0.94f, 0.94f, 0.94f, opacity);
    Color border = s.border_style[0] == BorderStyle::None
                       ? Color::from_rgba(0.75f, 0.75f, 0.75f, 1.0f)
                       : s.border_color[0];
    if (s.border_style[0] == BorderStyle::None) {
      float t = 1.0f;
      fb.fill_rect(r.x, r.y, r.w, t, border.r, border.g, border.b,
                   border.a * opacity);
      fb.fill_rect(r.x, r.bottom() - t, r.w, t, border.r, border.g, border.b,
                   border.a * opacity);
      fb.fill_rect(r.x, r.y, t, r.h, border.r, border.g, border.b,
                   border.a * opacity);
      fb.fill_rect(r.right() - t, r.y, t, r.h, border.r, border.g, border.b,
                   border.a * opacity);
    }
    // Simple icon: sun + mountains inside the content box.
    const Rect& c = box.content_box;
    if (c.w > 16.0f && c.h > 12.0f) {
      fb.draw_circle(c.x + c.w * 0.75f, c.y + c.h * 0.28f,
                     std::min(c.w, c.h) * 0.1f, 0.95f, 0.8f, 0.35f, opacity);
      float base_y = c.y + c.h * 0.82f;
      for (int i = 0; i < 24; ++i) {
        float t = static_cast<float>(i) / 24.0f;
        float mx = c.x + c.w * (0.12f + 0.5f * t);
        float my = base_y - std::sin(t * 3.14159f) * c.h * 0.35f;
        fb.fill_rect(mx, my, c.w * 0.5f / 24.0f + 1.0f,
                     base_y - my, 0.55f, 0.68f, 0.55f, opacity);
      }
      fb.fill_rect(c.x + c.w * 0.12f, base_y, c.w * 0.5f,
                   std::max(1.0f, c.h * 0.02f), 0.4f, 0.55f, 0.4f, opacity);
    }
    if (!box.replaced_label.empty()) {
      const auto m = measure_text(box.replaced_label, s.font());
      fb.draw_text(box.replaced_label, c.x + (c.w - m.advance) * 0.5f,
                   c.y + (c.h + m.ascent - m.descent) * 0.5f, s.font(),
                   s.color.r, s.color.g, s.color.b, s.color.a * opacity);
    }
    return;
  }
  if (tag == u"input") {
    const u16string* type_attr = n != nullptr ? n->get_attribute(u"type") : nullptr;
    u16string ty = type_attr != nullptr ? lower_u16(*type_attr) : u"text";
    if (ty == u"checkbox" || ty == u"radio") {
      const Rect& c = box.content_box;
      bool checked = n != nullptr && n->has_attribute(u"checked");
      float cx = c.x + c.w * 0.5f;
      float cy = c.y + c.h * 0.5f;
      float rad = std::min(c.w, c.h) * 0.45f;
      if (ty == u"radio") {
        fb.draw_circle(cx, cy, rad, 0.6f, 0.6f, 0.6f, opacity);
        fb.draw_circle(cx, cy, std::max(1.0f, rad - 1.5f), 1.0f, 1.0f, 1.0f,
                       opacity);
        if (checked)
          fb.draw_circle(cx, cy, std::max(1.0f, rad * 0.5f), 0.1f, 0.1f, 0.1f,
                         opacity);
      } else {
        fb.fill_rect(cx - rad, cy - rad, rad * 2.0f, rad * 2.0f, 0.6f, 0.6f,
                     0.6f, opacity);
        fb.fill_rect(cx - rad + 1.5f, cy - rad + 1.5f, rad * 2.0f - 3.0f,
                     rad * 2.0f - 3.0f, 1.0f, 1.0f, 1.0f, opacity);
        if (checked) {
          fb.draw_line(cx - rad * 0.55f, cy, cx - rad * 0.1f, cy + rad * 0.45f,
                       1.5f, 0.1f, 0.1f, 0.1f, opacity);
          fb.draw_line(cx - rad * 0.1f, cy + rad * 0.45f, cx + rad * 0.6f,
                       cy - rad * 0.4f, 1.5f, 0.1f, 0.1f, 0.1f, opacity);
        }
      }
      return;
    }
  }
  // Other controls: default background/border painted by caller; draw label.
  if (!box.replaced_label.empty()) {
    const Rect& c = box.content_box;
    const auto m = measure_text(box.replaced_label, s.font());
    fb.draw_text(box.replaced_label, c.x + (c.w - m.advance) * 0.5f,
                 c.y + (c.h + m.ascent - m.descent) * 0.5f, s.font(),
                 s.color.r, s.color.g, s.color.b, s.color.a * opacity);
  }
}

// Paints the CSS background image layer of a box: positioned inside the
// padding box, clipped to the border box, tiled according to
// background-repeat, and scaled according to background-size.
void paint_background_image(const LayoutBox& box, Framebuffer& fb,
                            float opacity) {
  const auto& image = box.background_image;
  if (!image || !image->valid() || opacity <= 0.0f) return;
  const Rect& border = box.border_box;
  if (!(border.w > 0.0f && border.h > 0.0f) || !std::isfinite(border.x) ||
      !std::isfinite(border.y) || !std::isfinite(border.w) ||
      !std::isfinite(border.h))
    return;
  const float left = std::max(0.0f, box.border[3]);
  const float top = std::max(0.0f, box.border[0]);
  const float right = std::max(0.0f, box.border[1]);
  const float bottom = std::max(0.0f, box.border[2]);
  const Rect area{border.x + left, border.y + top,
                  std::max(0.0f, border.w - left - right),
                  std::max(0.0f, border.h - top - bottom)};
  if (!(area.w > 0.0f && area.h > 0.0f)) return;

  const ComputedStyle& s = box.style;
  const float iw = static_cast<float>(image->width);
  const float ih = static_cast<float>(image->height);
  float draw_w = iw;
  float draw_h = ih;
  if (s.background_size == BackgroundSize::Cover ||
      s.background_size == BackgroundSize::Contain) {
    const float scale_x = area.w / iw;
    const float scale_y = area.h / ih;
    const float scale = s.background_size == BackgroundSize::Cover
                            ? std::max(scale_x, scale_y)
                            : std::min(scale_x, scale_y);
    draw_w = iw * scale;
    draw_h = ih * scale;
  } else if (s.background_size == BackgroundSize::Explicit) {
    const bool auto_w = s.background_size_width.is_auto();
    const bool auto_h = s.background_size_height.is_auto();
    if (!auto_w)
      draw_w = s.background_size_width.resolve(area.w, s.font_size,
                                               s.font_size, area.w, area.h);
    if (!auto_h)
      draw_h = s.background_size_height.resolve(area.h, s.font_size,
                                                s.font_size, area.w, area.h);
    if (auto_w && auto_h) {
      draw_w = iw;
      draw_h = ih;
    } else if (auto_w) {
      draw_w = draw_h * iw / ih;
    } else if (auto_h) {
      draw_h = draw_w * ih / iw;
    }
  }
  if (!(draw_w > 0.0f && draw_h > 0.0f) || !std::isfinite(draw_w) ||
      !std::isfinite(draw_h))
    return;

  const float origin_x =
      area.x + s.background_position_x.resolve(area.w - draw_w, s.font_size,
                                               s.font_size, area.w, area.h);
  const float origin_y =
      area.y + s.background_position_y.resolve(area.h - draw_h, s.font_size,
                                               s.font_size, area.w, area.h);
  if (!std::isfinite(origin_x) || !std::isfinite(origin_y)) return;

  fb.push_clip(border.x, border.y, border.w, border.h);
  const int x0 = static_cast<int>(std::floor(area.x));
  const int x1 = static_cast<int>(std::ceil(area.right()));
  const int y0 = static_cast<int>(std::floor(area.y));
  const int y1 = static_cast<int>(std::ceil(area.bottom()));
  for (int y = y0; y < y1; ++y) {
    float ty = (static_cast<float>(y) + 0.5f) - origin_y;
    if (s.background_repeat_y) {
      ty = std::fmod(ty, draw_h);
      if (ty < 0.0f) ty += draw_h;
    } else if (ty < 0.0f || ty >= draw_h) {
      continue;
    }
    const int sy = std::clamp(
        static_cast<int>(ty / draw_h * ih), 0, image->height - 1);
    for (int x = x0; x < x1; ++x) {
      float tx = (static_cast<float>(x) + 0.5f) - origin_x;
      if (s.background_repeat_x) {
        tx = std::fmod(tx, draw_w);
        if (tx < 0.0f) tx += draw_w;
      } else if (tx < 0.0f || tx >= draw_w) {
        continue;
      }
      const int sx = std::clamp(
          static_cast<int>(tx / draw_w * iw), 0, image->width - 1);
      const auto pixel =
          image->pixels[static_cast<std::size_t>(sy) * image->width + sx];
      fb.blend_pixel(x, y, ((pixel >> 16) & 255) / 255.0f,
                     ((pixel >> 8) & 255) / 255.0f, (pixel & 255) / 255.0f,
                     (pixel >> 24) / 255.0f * opacity);
    }
  }
  fb.pop_clip();
}

void paint_box(const LayoutBox& box, Framebuffer& fb, float parent_opacity,
               const RenderOptions& options) {
  const ComputedStyle& s = box.style;
  float opacity = parent_opacity * std::max(0.0f, std::min(1.0f, s.opacity));
  bool visible = s.visibility != Visibility::Hidden;

  if (visible) {
    const Rect& r = box.border_box;
    if (s.background_color.a > 0.0f && r.w > 0.0f && r.h > 0.0f) {
      fb.fill_rect(r.x, r.y, r.w, r.h, s.background_color.r,
                   s.background_color.g, s.background_color.b,
                   s.background_color.a * opacity);
    }
    paint_background_image(box, fb, opacity);
    if (box.type == BoxType::Replaced) {
      paint_replaced(box, fb, opacity);
    }
    // Borders.
    for (int side = 0; side < 4; ++side) {
      draw_border_side(fb, r, side, box.border[side], s.border_style[side],
                       s.border_color[side], opacity);
    }
    if (options.debug_boxes && r.w > 0.0f && r.h > 0.0f) {
      float t = 1.0f;
      fb.fill_rect(r.x, r.y, r.w, t, 1.0f, 0.0f, 0.0f, 0.5f);
      fb.fill_rect(r.x, r.bottom() - t, r.w, t, 1.0f, 0.0f, 0.0f, 0.5f);
      fb.fill_rect(r.x, r.y, t, r.h, 1.0f, 0.0f, 0.0f, 0.5f);
      fb.fill_rect(r.right() - t, r.y, t, r.h, 1.0f, 0.0f, 0.0f, 0.5f);
    }
    // List marker.
    if (box.type == BoxType::ListItem && box.has_marker) {
      float fs = s.font_size;
      const auto marker = measure_text(box.marker_text, s.font());
      float baseline = box.content_box.y + marker.ascent;
      if (!box.lines.empty()) baseline = box.lines.front().baseline;
      float marker_x = box.content_box.x - std::max(12.0f, fs * 0.9f);
      if (box.marker_text == u"\u2022") {
        fb.draw_circle(marker_x + fs * 0.2f, baseline - fs * 0.3f,
                       std::max(1.5f, fs * 0.12f), s.color.r, s.color.g,
                       s.color.b, s.color.a * opacity);
      } else if (box.marker_text == u"\u25AA") {
        float sq = std::max(3.0f, fs * 0.25f);
        fb.fill_rect(marker_x, baseline - fs * 0.35f, sq, sq, s.color.r,
                     s.color.g, s.color.b, s.color.a * opacity);
      } else if (!box.marker_text.empty()) {
        fb.draw_text(box.marker_text, marker_x + fs * 0.5f - marker.advance,
                     baseline, s.font(), s.color.r, s.color.g, s.color.b,
                     s.color.a * opacity);
      }
    }
    // Inline content.
    for (const LineBox& line : box.lines) {
      for (const LineFragment& f : line.fragments) {
        if (f.kind == LineFragment::Kind::Text) {
          const ComputedStyle* ts = f.style != nullptr ? f.style : &s;
          const Color& col = ts->color;
          float a = col.a * opacity;
          if (a <= 0.0f) continue;
          float fs = ts->font_size;
          if (ts->text_decoration_underline) {
            fb.draw_line(f.x, f.baseline + std::max(1.0f, fs * 0.08f),
                         f.x + f.width, f.baseline + std::max(1.0f, fs * 0.08f),
                         std::max(1.0f, fs / 14.0f), col.r, col.g, col.b, a);
          }
          if (ts->text_decoration_line_through) {
            fb.draw_line(f.x, f.baseline - fs * 0.3f, f.x + f.width,
                         f.baseline - fs * 0.3f, std::max(1.0f, fs / 14.0f),
                         col.r, col.g, col.b, a);
          }
          fb.draw_text(f.text, f.x, f.baseline, ts->font(), col.r, col.g, col.b, a);
        } else if (f.box != nullptr) {
          paint_box(*f.box, fb, opacity, options);
        }
      }
    }
  }

  // Clip descendants when overflow is hidden/scroll/auto.
  bool clip = (s.overflow == Overflow::Hidden || s.overflow == Overflow::Scroll ||
               s.overflow == Overflow::Auto) &&
              box.border_box.w > 0.0f && box.border_box.h > 0.0f;
  if (clip) {
    fb.push_clip(box.content_box.x, box.content_box.y, box.content_box.w,
                 box.content_box.h);
  }
  paint_box_children(box, fb, opacity, options);
  if (clip) fb.pop_clip();
}

// ---- PNG / PPM writers -----------------------------------------------------

std::uint32_t crc32_update(std::uint32_t crc, const unsigned char* data,
                           std::size_t len) {
  static std::uint32_t table[256];
  static bool init = false;
  if (!init) {
    for (std::uint32_t i = 0; i < 256; ++i) {
      std::uint32_t c = i;
      for (int k = 0; k < 8; ++k) {
        c = (c & 1u) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
      }
      table[i] = c;
    }
    init = true;
  }
  crc = crc ^ 0xFFFFFFFFu;
  for (std::size_t i = 0; i < len; ++i) {
    crc = table[(crc ^ data[i]) & 0xFFu] ^ (crc >> 8);
  }
  return crc ^ 0xFFFFFFFFu;
}

void append_be32(std::vector<unsigned char>& out, std::uint32_t v) {
  out.push_back(static_cast<unsigned char>((v >> 24) & 0xFF));
  out.push_back(static_cast<unsigned char>((v >> 16) & 0xFF));
  out.push_back(static_cast<unsigned char>((v >> 8) & 0xFF));
  out.push_back(static_cast<unsigned char>(v & 0xFF));
}

void append_chunk(std::vector<unsigned char>& out, const char type[4],
                  const std::vector<unsigned char>& data) {
  append_be32(out, static_cast<std::uint32_t>(data.size()));
  std::size_t type_start = out.size();
  out.insert(out.end(), type, type + 4);
  out.insert(out.end(), data.begin(), data.end());
  std::uint32_t crc = crc32_update(0, out.data() + type_start,
                                   out.size() - type_start);
  append_be32(out, crc);
}

std::uint32_t adler32(const std::vector<unsigned char>& data) {
  std::uint32_t a = 1, b = 0;
  for (unsigned char c : data) {
    a = (a + c) % 65521u;
    b = (b + a) % 65521u;
  }
  return (b << 16) | a;
}

}  // namespace

void Renderer::render(const LayoutBox& root, Framebuffer& framebuffer,
                      const RenderOptions& options) {
  std::uint32_t canvas = options.background;
  if (root.style.background_color.a > 0.0f) {
    canvas = root.style.background_color.argb();
  } else {
    for (const auto& cp : root.children) {
      const LayoutBox* child = cp.get();
      if (child->node != nullptr && child->node->is_element() &&
          child->node->tag_name == u"body" &&
          child->style.background_color.a > 0.0f) {
        canvas = child->style.background_color.argb();
        break;
      }
    }
  }
  framebuffer.clear(canvas);
  paint_box(root, framebuffer, 1.0f, options);
}

static bool valid_png_input(int width, int height, std::size_t pixels) {
  return width > 0 && height > 0 &&
         pixels / static_cast<std::size_t>(width) >= static_cast<std::size_t>(height);
}

bool write_png(std::ostream& file, int width, int height,
               const std::vector<std::uint32_t>& pixels) {
  if (!valid_png_input(width, height, pixels.size())) return false;
  // Raw scanlines: filter byte 0 + RGB triples.
  std::vector<unsigned char> raw;
  raw.reserve(static_cast<std::size_t>(height) *
              (1 + static_cast<std::size_t>(width) * 3));
  for (int y = 0; y < height; ++y) {
    raw.push_back(0);
    const std::uint32_t* row = pixels.data() +
                               static_cast<std::size_t>(y) *
                                   static_cast<std::size_t>(width);
    for (int x = 0; x < width; ++x) {
      std::uint32_t p = row[x];
      raw.push_back(static_cast<unsigned char>((p >> 16) & 0xFF));
      raw.push_back(static_cast<unsigned char>((p >> 8) & 0xFF));
      raw.push_back(static_cast<unsigned char>(p & 0xFF));
    }
  }
  // zlib stream with stored deflate blocks.
  std::vector<unsigned char> z;
  z.push_back(0x78);
  z.push_back(0x01);
  std::size_t offset = 0;
  while (offset < raw.size()) {
    std::size_t chunk = std::min<std::size_t>(65535, raw.size() - offset);
    bool final_block = (offset + chunk >= raw.size());
    z.push_back(final_block ? 0x01 : 0x00);
    z.push_back(static_cast<unsigned char>(chunk & 0xFF));
    z.push_back(static_cast<unsigned char>((chunk >> 8) & 0xFF));
    std::uint16_t nlen = static_cast<std::uint16_t>(~chunk);
    z.push_back(static_cast<unsigned char>(nlen & 0xFF));
    z.push_back(static_cast<unsigned char>((nlen >> 8) & 0xFF));
    z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(offset),
             raw.begin() + static_cast<std::ptrdiff_t>(offset + chunk));
    offset += chunk;
  }
  if (raw.empty()) {
    // Degenerate empty image: emit an empty stored block.
    z.push_back(0x01);
    z.push_back(0);
    z.push_back(0);
    z.push_back(0xFF);
    z.push_back(0xFF);
  }
  std::uint32_t adler = adler32(raw);
  z.push_back(static_cast<unsigned char>((adler >> 24) & 0xFF));
  z.push_back(static_cast<unsigned char>((adler >> 16) & 0xFF));
  z.push_back(static_cast<unsigned char>((adler >> 8) & 0xFF));
  z.push_back(static_cast<unsigned char>(adler & 0xFF));

  std::vector<unsigned char> out = {0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A,
                                    0x0A};
  std::vector<unsigned char> ihdr;
  append_be32(ihdr, static_cast<std::uint32_t>(width));
  append_be32(ihdr, static_cast<std::uint32_t>(height));
  ihdr.push_back(8);  // bit depth
  ihdr.push_back(2);  // colour type RGB
  ihdr.push_back(0);  // compression
  ihdr.push_back(0);  // filter
  ihdr.push_back(0);  // interlace
  append_chunk(out, "IHDR", ihdr);
  append_chunk(out, "IDAT", z);
  append_chunk(out, "IEND", {});

  file.write(reinterpret_cast<const char*>(out.data()),
             static_cast<std::streamsize>(out.size()));
  return static_cast<bool>(file);
}

bool write_png(const std::string& path, int width, int height,
               const std::vector<std::uint32_t>& pixels) {
  if (!valid_png_input(width, height, pixels.size())) return false;
  std::ofstream file(path, std::ios::binary);
  return file && write_png(file, width, height, pixels);
}

bool write_ppm(const std::string& path, int width, int height,
               const std::vector<std::uint32_t>& pixels) {
  if (width <= 0 || height <= 0 ||
      pixels.size() < static_cast<std::size_t>(width) *
                         static_cast<std::size_t>(height)) {
    return false;
  }
  std::ofstream file(path, std::ios::binary);
  if (!file) return false;
  file << "P6\n" << width << " " << height << "\n255\n";
  std::vector<unsigned char> rgb;
  rgb.reserve(static_cast<std::size_t>(width) * height * 3);
  for (int i = 0; i < width * height; ++i) {
    std::uint32_t p = pixels[static_cast<std::size_t>(i)];
    rgb.push_back(static_cast<unsigned char>((p >> 16) & 0xFF));
    rgb.push_back(static_cast<unsigned char>((p >> 8) & 0xFF));
    rgb.push_back(static_cast<unsigned char>(p & 0xFF));
  }
  file.write(reinterpret_cast<const char*>(rgb.data()),
             static_cast<std::streamsize>(rgb.size()));
  return static_cast<bool>(file);
}

}  // namespace edgehtml
