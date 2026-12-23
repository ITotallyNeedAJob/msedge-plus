// SPDX-License-Identifier: MIT
//
// Box tree construction and layout: block formatting, inline formatting,
// inline-block/replaced elements, tables, flex containers, floats and
// absolute/fixed positioning.
#include "edgehtml/layout.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <functional>
#include <utility>

#include "edgehtml/font.h"

namespace edgehtml {

void safe_add_offsets(IntRect* rect, const IntRect& offsets) {
  // SafeAddOffsets (0x180066350), from the assembly:
  //   left += o.left; top += o.top; right -= o.right; bottom -= o.bottom;
  //   if (left < right && top < bottom) return;
  //   right = 0; bottom = 0;
  rect->left += offsets.left;
  rect->top += offsets.top;
  rect->right -= offsets.right;
  rect->bottom -= offsets.bottom;
  if (rect->left < rect->right && rect->top < rect->bottom) return;
  rect->right = 0;
  rect->bottom = 0;
}

bool is_clear(const IntRect& rect) {
  // IsClear (0x180065458): the four dwords are tested as
  // left == 0 && right == 0 && top == 0, then bottom == 0.
  return rect.left == 0 && rect.right == 0 && rect.top == 0 &&
         rect.bottom == 0;
}

bool fast_intersects(const IntRect& rect, const IntRect& other) {
  // FastIntersects (0x18006B0C0):
  //   this->left < a2->right && this->top < a2->bottom &&
  //   this->right > a2->left && this->bottom > a2->top
  return rect.left < other.right && rect.top < other.bottom &&
         rect.right > other.left && rect.bottom > other.top;
}

bool contains(const IntRect& rect, const IntPoint& point) {
  // Contains (0x180127D3C):
  //   result = false;
  //   if (a2->x >= this->left && a2->x < this->right) {
  //     y = a2->y;
  //     if (y >= this->top && y < this->bottom) return true;
  //   }
  //   return result;
  if (point.x >= rect.left && point.x < rect.right) {
    if (point.y >= rect.top && point.y < rect.bottom) return true;
  }
  return false;
}

void extend_to(IntRect* rect, const IntPoint& point) {
  // ExtendTo (0x18012D43C):
  //   x = a2->x;
  //   if (x < this->left) this->left = x;
  //   if (x > this->right) this->right = x;
  //   y = a2->y;
  //   if (y < this->top) this->top = y;
  //   if (y > this->bottom) this->bottom = y;
  if (point.x < rect->left) rect->left = point.x;
  if (point.x > rect->right) rect->right = point.x;
  if (point.y < rect->top) rect->top = point.y;
  if (point.y > rect->bottom) rect->bottom = point.y;
}

bool is_rect_straight(const IntRect& rect) {
  // IsRectStraight (0x18019FD10):
  //   return this->left <= this->right && this->top <= this->bottom;
  return rect.left <= rect.right && rect.top <= rect.bottom;
}

unsigned rect_size(const IntRect& rect, int vertical) {
  // Size (0x180209554):
  //   if (a2 != 0) return (unsigned)(this->bottom - this->top);
  //   return (unsigned)(this->right - this->left);
  if (vertical != 0) {
    return static_cast<unsigned>(rect.bottom - rect.top);
  }
  return static_cast<unsigned>(rect.right - rect.left);
}

bool clip_to(IntRect* rect, const IntRect& clip) {
  // ClipTo (0x18023514C): the SSE test requires, for all four lanes,
  //   this->right > this->left, this->bottom > this->top,
  //   a2->right > a2->left, a2->bottom > a2->top,
  //   a2->right > this->left, a2->bottom > this->top,
  //   this->right > a2->left, this->bottom > a2->top.
  // Then: left = max(left, a2->left); top = max(top, a2->top);
  //       right = min(right, a2->right); bottom = min(bottom, a2->bottom);
  // and it returns 1; otherwise it returns 0 without changing the rect.
  const bool valid = rect->right > rect->left &&
                     rect->bottom > rect->top &&
                     clip.right > clip.left && clip.bottom > clip.top &&
                     clip.right > rect->left && clip.bottom > rect->top &&
                     rect->right > clip.left && rect->bottom > clip.top;
  if (!valid) return false;
  if (rect->left < clip.left) rect->left = clip.left;
  if (rect->top < clip.top) rect->top = clip.top;
  if (rect->right > clip.right) rect->right = clip.right;
  if (rect->bottom > clip.bottom) rect->bottom = clip.bottom;
  return true;
}

bool intersect_rect_fast(IntRect* rect, const IntRect& other) {
  // IntersectRectFast (0x180126C50):
  //   left = max(left, a2->left); top = max(top, a2->top);
  //   right = min(right, a2->right); bottom = min(bottom, a2->bottom);
  //   if (top < bottom && left < right) return 1;
  //   right = bottom = 0; left = top = 0; return 0;
  if (rect->left < other.left) rect->left = other.left;
  if (rect->top < other.top) rect->top = other.top;
  if (rect->right > other.right) rect->right = other.right;
  if (rect->bottom > other.bottom) rect->bottom = other.bottom;
  if (rect->top < rect->bottom && rect->left < rect->right) return true;
  *rect = IntRect{};
  return false;
}

bool fast_contains(const IntRect& rect, const IntRect& other) {
  // FastContains (0x180223D10):
  //   return a2->left >= this->left && a2->top >= this->top &&
  //          a2->right <= this->right && a2->bottom <= this->bottom;
  return other.left >= rect.left && other.top >= rect.top &&
         other.right <= rect.right && other.bottom <= rect.bottom;
}

namespace {

// abs32: the unsigned magnitude of an int, as the DLL computes it.
unsigned abs32(int value) {
  return value < 0 ? 0u - static_cast<unsigned>(value)
                   : static_cast<unsigned>(value);
}

}  // namespace

unsigned rect_area(const IntRect& rect) {
  // Area (0x1803B0514):
  //   if (right - left <= 0 || bottom - top <= 0) return 0;
  //   return (unsigned)((right - left) * (bottom - top));
  const int width = rect.right - rect.left;
  const int height = rect.bottom - rect.top;
  if (width <= 0 || height <= 0) return 0;
  return static_cast<unsigned>(width * height);
}

bool is_rect_empty(const IntRect& rect) {
  // IsRectEmpty (0x1803B5ED0):
  //   return this->left >= this->right || this->top >= this->bottom;
  return rect.left >= rect.right || rect.top >= rect.bottom;
}

bool is_near(const IntRect& rect, const IntRect& other, int x_tolerance,
             int y_tolerance) {
  // IsNear (0x1803AF400):
  //   return (int)abs32(left - a2->left) <= a3 &&
  //          (int)abs32(top - a2->top) <= a4 &&
  //          (int)abs32(right - a2->right) <= a3 &&
  //          (int)abs32(bottom - a2->bottom) <= a4;
  return static_cast<int>(abs32(rect.left - other.left)) <= x_tolerance &&
         static_cast<int>(abs32(rect.top - other.top)) <= y_tolerance &&
         static_cast<int>(abs32(rect.right - other.right)) <= x_tolerance &&
         static_cast<int>(abs32(rect.bottom - other.bottom)) <= y_tolerance;
}

void set_max_size(IntRect* rect, int cx, int cy) {
  // SetMaxSize (0x180870930):
  //   if (right - left > a2->cx) right = a2->cx + left;
  //   if (bottom - top > a2->cy) bottom = a2->cy + top;
  if (rect->right - rect->left > cx) rect->right = cx + rect->left;
  if (rect->bottom - rect->top > cy) rect->bottom = cy + rect->top;
}

bool can_contain(const IntRect& rect, const IntRect& other) {
  // CanContain (0x180AD21B0):
  //   return a2->right - a2->left <= this->right - this->left &&
  //          a2->bottom - a2->top <= this->bottom - this->top;
  return other.right - other.left <= rect.right - rect.left &&
         other.bottom - other.top <= rect.bottom - rect.top;
}

void straighten_rect(IntRect* rect) {
  // StraightenRect (0x18052A140):
  //   right = this->right;
  //   if (this->left > right) { this->right = this->left; this->left = right; }
  //   bottom = this->bottom;
  //   if (this->top > bottom) { this->bottom = this->top; this->top = bottom; }
  const int right = rect->right;
  if (rect->left > right) {
    rect->right = rect->left;
    rect->left = right;
  }
  const int bottom = rect->bottom;
  if (rect->top > bottom) {
    rect->bottom = rect->top;
    rect->top = bottom;
  }
}

namespace {

// The edge clamp shared by RestrictRange and the inflate/offset variants.
int restrict_edge(std::int64_t value) {
  if (value < -1073741824LL) return -1073741824;
  if (value > 0x3FFFFFFFLL) return 0x3FFFFFFF;
  return static_cast<int>(value);
}

}  // namespace

void restrict_range(IntRect* rect) {
  // RestrictRange (0x18004EF68): every edge is clamped to [-0x40000000,
  // 0x3FFFFFFF] (the bottom edge through a result variable, same bounds).
  rect->left = restrict_edge(rect->left);
  rect->top = restrict_edge(rect->top);
  rect->right = restrict_edge(rect->right);
  rect->bottom = restrict_edge(rect->bottom);
}

void inflate_rect_restrict_range(IntRect* rect, int dx, int dy) {
  // InflateRectRestrictRange (0x180CCB7AC): left -= dx; top -= dy;
  // right += dx; bottom += dy; each 64-bit sum clamped to [-0x40000000,
  // 0x3FFFFFFF] and stored back as int.
  rect->left = restrict_edge(static_cast<std::int64_t>(rect->left) - dx);
  rect->top = restrict_edge(static_cast<std::int64_t>(rect->top) - dy);
  rect->right = restrict_edge(static_cast<std::int64_t>(rect->right) + dx);
  rect->bottom = restrict_edge(static_cast<std::int64_t>(rect->bottom) + dy);
}

void offset_rect_restrict_range(IntRect* rect, int dx, int dy) {
  // OffsetRectRestrictRange (0x180CCBEEC): left/right += dx; top/bottom += dy;
  // each 64-bit sum clamped to [-0x40000000, 0x3FFFFFFF].
  rect->left = restrict_edge(static_cast<std::int64_t>(rect->left) + dx);
  rect->top = restrict_edge(static_cast<std::int64_t>(rect->top) + dy);
  rect->right = restrict_edge(static_cast<std::int64_t>(rect->right) + dx);
  rect->bottom = restrict_edge(static_cast<std::int64_t>(rect->bottom) + dy);
}

bool intersect_rect(IntRect* rect, const IntRect& other) {
  // IntersectRect (0x1803B5560), SSE in the DLL; replayed on samples:
  //   left = max(left, a2->left); top = max(top, a2->top);
  //   right = min(right, a2->right); bottom = min(bottom, a2->bottom);
  //   non-empty = right > left && bottom > top;
  //   if (!non-empty) rect = {0, 0, 0, 0};
  //   return non-empty;
  if (rect->left < other.left) rect->left = other.left;
  if (rect->top < other.top) rect->top = other.top;
  if (rect->right > other.right) rect->right = other.right;
  if (rect->bottom > other.bottom) rect->bottom = other.bottom;
  const bool non_empty =
      rect->right > rect->left && rect->bottom > rect->top;
  if (!non_empty) *rect = IntRect{};
  return non_empty;
}

void union_rect(IntRect* rect, const IntRect& other) {
  // Union (0x180A5D89C), SSE in the DLL; replayed on samples:
  //   left = min(left, a2->left); top = min(top, a2->top);
  //   right = max(right, a2->right); bottom = max(bottom, a2->bottom);
  if (other.left < rect->left) rect->left = other.left;
  if (other.top < rect->top) rect->top = other.top;
  if (other.right > rect->right) rect->right = other.right;
  if (other.bottom > rect->bottom) rect->bottom = other.bottom;
}

bool calc_scroll_delta(const IntRect& rect, const IntRect& range,
                       IntPoint* delta, int pin_x, int pin_y) {
  // CalcScrollDelta (0x1802AD468), translated from the pseudocode. Only the
  // low 3 bits of each pin and the 0x20/0x100 flags are read; the pin enum's
  // names are not recovered.
  int v5 = pin_y & 0xF8;
  bool v32 = true;
  bool v33 = true;
  const int v7 = pin_x & 0x1F8;
  int v8 = pin_x & 7;
  const int v34 = v8;
  int v9 = pin_y & 7;
  bool v13 = true;
  if ((pin_x & 0x100) != 0 || (pin_y & 0x100) != 0) {
    IntRect clipped = range;
    if (intersect_rect(&clipped, rect)) {
      bool v14;
      if ((pin_y & 0x100) != 0 && clipped.right - clipped.left >= 1000) {
        v13 = false;
        delta->x = 0;
      }
      if ((v7 & 0x100) != 0 && clipped.bottom - clipped.top >= 1000) {
        v14 = false;
        delta->y = 0;
        v33 = false;
      } else {
        v14 = true;
      }
      if (!v13 && !v14) return false;
    }
  }
  IntRect expanded = range;
  bool v21;
  if (static_cast<unsigned>(v8 - 3) > 1u ||
      static_cast<unsigned>(v9 - 3) > 1u) {
    v21 = true;  // LABEL_26
  } else {
    if ((v7 & 0x20) != 0) {
      expanded.top -= 2000;
      expanded.bottom += 2000;
    }
    if ((pin_y & 0x20) != 0) {
      expanded.left -= 2000;
      expanded.right += 2000;
    }
    // v17: this.left <= expanded.left, this.top <= expanded.top and expanded
    // is non-empty.
    const bool v17 = rect.left <= expanded.left && rect.top <= expanded.top &&
                     expanded.right > expanded.left &&
                     expanded.bottom > expanded.top;
    bool v16 = false;
    if (!(expanded.right > rect.right || expanded.bottom > rect.bottom)) {
      v16 = v17;
    }
    if (v16) {
      *delta = IntPoint{};
      return false;
    }
    if (!can_contain(rect, range)) {
      v21 = true;
    } else {
      v21 = can_contain(rect, expanded);
      v32 = v21;
    }
  }
  for (int axis = 0; axis < 2; ++axis) {
    const int edge = axis == 0 ? rect.right : rect.bottom;
    const int origin = axis == 0 ? rect.left : rect.top;
    const int other_origin = axis == 0 ? range.left : range.top;
    const int other_edge = axis == 0 ? range.right : range.bottom;
    if (v13) {
      int v27 = other_origin - origin;
      int v28 = 0;
      bool written = false;
      if (v9 == 5) {
        if (other_edge <= origin || other_origin >= edge) {
          v28 = (edge + other_origin - origin - other_edge) / 2;
          v27 -= v28;  // LABEL_34
          written = true;
        }
      }
      if (!written && v9 != 1) {  // v9 == 1 jumps to LABEL_46
        v28 = edge - other_edge;
        if (v9 == 2) {
          v27 = other_edge - edge;
          written = true;
        } else if (v9 == 3 && (v5 & 0x20) != 0 && v21) {
          v27 = 2000 - v28;
          written = true;
        } else if (v27 > 0) {
          if (v28 < 0) {
            if (other_edge - edge < v27) v27 = other_edge - edge;
          } else {
            v27 = 0;
          }
        }
      }
      if (!written && v9 == 4) {  // LABEL_46
        const int width = edge - origin;
        if (v27 <= 0) {
          if (v27 < 0) {
            const int v29 = -(width / 3);
            if (v29 < v27) v27 = v29;
          }
        } else {
          const int v29 = width / 3;
          if (v27 < v29) v27 = v29;
        }
      }
      (axis == 0 ? delta->x : delta->y) = v27;  // LABEL_53
    }
    v21 = v32;  // LABEL_56
    v9 = v34;
    v5 = v7;
    v13 = v33;
  }
  return delta->x != 0 || delta->y != 0;
}

int calculate_subtraction_rectangles(const IntRect& rect,
                                     const IntRect& other, IntRect* out) {
  // CalculateSubtractionRectangles (0x180516060): v13 is the IntersectRect
  // result and v10 != 0 is its non-empty flag. Then:
  //   if (inter.top > this.top)
  //     out[0] = {this.left, this.top, this.right, inter.top};
  //   if (inter.left > this.left)
  //     out[n] = {this.left, inter.top, inter.left, inter.bottom};
  //   if (this.right > inter.right)
  //     out[n] = {inter.right, inter.top, this.right, inter.bottom};
  //   if (this.bottom > inter.bottom)
  //     out[n] = {this.left, inter.bottom, this.right, this.bottom};
  //   count = n;
  // else: out[0] = this; count = 1;
  IntRect inter = rect;
  int count = 0;
  if (intersect_rect(&inter, other)) {
    if (inter.top > rect.top) {
      out[count++] = IntRect{rect.left, rect.top, rect.right, inter.top};
    }
    if (inter.left > rect.left) {
      out[count++] = IntRect{rect.left, inter.top, inter.left, inter.bottom};
    }
    if (rect.right > inter.right) {
      out[count++] = IntRect{inter.right, inter.top, rect.right, inter.bottom};
    }
    if (rect.bottom > inter.bottom) {
      out[count++] = IntRect{rect.left, inter.bottom, rect.right, rect.bottom};
    }
  } else {
    out[count++] = rect;
  }
  return count;
}
namespace {

char16_t lower_char(char16_t c) {
  return (c >= u'A' && c <= u'Z') ? static_cast<char16_t>(c + 32) : c;
}

u16string lower_u16(u16string_view s) {
  u16string out;
  out.reserve(s.size());
  for (char16_t c : s) out.push_back(lower_char(c));
  return out;
}

u16string ascii_u16(const char* s) {
  u16string out;
  for (; *s; ++s) out.push_back(static_cast<char16_t>(*s));
  return out;
}

u16string fmt_float(float v) {
  char buf[48];
  std::snprintf(buf, sizeof(buf), "%.2f", static_cast<double>(v));
  u16string out;
  for (const char* p = buf; *p; ++p) out.push_back(static_cast<char16_t>(*p));
  return out;
}

bool is_replaced_tag(const u16string& tag) {
  return tag == u"img" || tag == u"input" || tag == u"button" ||
         tag == u"select" || tag == u"textarea";
}

bool is_block_level_box(const LayoutBox* box) {
  switch (box->type) {
    case BoxType::Block:
    case BoxType::ListItem:
    case BoxType::Flex:
    case BoxType::Grid:
    case BoxType::Table:
    case BoxType::TableRowGroup:
    case BoxType::TableRow:
    case BoxType::TableCell:
      return true;
    case BoxType::Replaced:
      return box->style.display == Display::Block ||
             box->style.display == Display::ListItem;
    default:
      return false;
  }
}

}  // namespace

const char* box_type_name(BoxType type) {
  switch (type) {
    case BoxType::Block: return "Block";
    case BoxType::Inline: return "Inline";
    case BoxType::InlineBlock: return "InlineBlock";
    case BoxType::Text: return "Text";
    case BoxType::Table: return "Table";
    case BoxType::TableRowGroup: return "TableRowGroup";
    case BoxType::TableRow: return "TableRow";
    case BoxType::TableCell: return "TableCell";
    case BoxType::Flex: return "Flex";
    case BoxType::Grid: return "Grid";
    case BoxType::ListItem: return "ListItem";
    case BoxType::Replaced: return "Replaced";
  }
  return "Unknown";
}

// ---- Layout engine implementation -----------------------------------------

struct LayoutEngine::Impl {
  struct InlineItem {
    enum class Kind { Word, Space, Break, Box } kind = Kind::Word;
    u16string text;
    const Node* node = nullptr;
    const ComputedStyle* style = nullptr;
    LayoutBox* box = nullptr;
    float width = 0.0f;
    float height = 0.0f;
    float space_width = 0.0f;
    TextMetrics metrics;
  };

  struct AbsItem {
    LayoutBox* box = nullptr;
    LayoutBox* containing_block = nullptr;
    float static_x = 0.0f;
    float static_y = 0.0f;
  };

  const StyleEngine* styles_ = nullptr;
  const LayoutImages* images_ = nullptr;
  float vp_w_ = 1024.0f;
  float vp_h_ = 768.0f;
  bool quirks_ = false;
  float root_font_size_ = 16.0f;
  LayoutBox* current_positioned_ = nullptr;
  std::vector<AbsItem> abs_items_;

  float resolve_len(const Length& l, float basis, const ComputedStyle& s) const {
    return l.resolve(basis, s.font_size, root_font_size_, vp_w_, vp_h_);
  }

  float margin_value(const ComputedStyle& s, int side, float basis) const {
    if (s.margin[side].is_auto()) return 0.0f;
    return resolve_len(s.margin[side], basis, s);
  }

  // ---- Box tree building ----
  std::unique_ptr<LayoutBox> build_box(const Node* node,
                                       const ComputedStyle& style) {
    if (style.display == Display::None) return nullptr;
    auto box = std::make_unique<LayoutBox>();
    box->node = node;
    box->style = style;
    const u16string& tag = node->tag_name;
    bool replaced = node->ns == Namespace::HTML && is_replaced_tag(tag);
    if (replaced) {
      box->type = BoxType::Replaced;
      auto image = images_->find(node);
      if (image != images_->end()) box->image = image->second;
      return box;
    }
    switch (style.display) {
      case Display::Inline: box->type = BoxType::Inline; break;
      case Display::InlineBlock:
      case Display::InlineFlex:
      case Display::InlineGrid: box->type = BoxType::InlineBlock; break;
      case Display::Block: box->type = BoxType::Block; break;
      case Display::ListItem: box->type = BoxType::ListItem; break;
      case Display::Flex: box->type = BoxType::Flex; break;
      case Display::Grid: box->type = BoxType::Grid; break;
      case Display::Table: box->type = BoxType::Table; break;
      case Display::TableRowGroup: box->type = BoxType::TableRowGroup; break;
      case Display::TableRow: box->type = BoxType::TableRow; break;
      case Display::TableCell: box->type = BoxType::TableCell; break;
      case Display::None: return nullptr;
    }
    if (box->type == BoxType::ListItem) {
      if (style.list_style_type == ListStyleType::None) {
        box->has_marker = false;
      } else if (style.list_style_type == ListStyleType::Decimal) {
        int idx = 1;
        if (node->parent() != nullptr) {
          int count = 0;
          for (const auto& sib : node->parent()->children()) {
            if (sib->is_element() && sib->tag_name == u"li") {
              ++count;
              if (sib.get() == node) break;
            }
          }
          if (count > 0) idx = count;
        }
        u16string digits;
        int v = idx;
        while (v > 0) {
          digits.insert(digits.begin(), static_cast<char16_t>(u'0' + (v % 10)));
          v /= 10;
        }
        box->marker_text = digits + u".";
        box->has_marker = true;
      } else if (style.list_style_type == ListStyleType::Square) {
        box->marker_text = u"\u25AA";
        box->has_marker = true;
      } else {
        box->marker_text = u"\u2022";
        box->has_marker = true;
      }
    }
    for (const auto& child : node->children()) {
      if (child->is_element()) {
        const ComputedStyle* cs = styles_->style_for(child.get());
        if (cs == nullptr || cs->display == Display::None) continue;
        auto cb = build_box(child.get(), *cs);
        if (cb) box->children.push_back(std::move(cb));
      } else if (child->is_text()) {
        if (child->data.empty()) continue;
        auto tb = std::make_unique<LayoutBox>();
        tb->node = child.get();
        tb->type = BoxType::Text;
        tb->style = style;
        tb->text = child->data;
        box->children.push_back(std::move(tb));
      }
    }
    normalize_children(box.get());
    return box;
  }

  void reset_anonymous_style(ComputedStyle* s) {
    s->display = Display::Block;
    for (int k = 0; k < 4; ++k) {
      s->margin[k] = Length::px(0.0f);
      s->padding[k] = Length::px(0.0f);
      s->border_width[k] = Length::px(0.0f);
      s->border_style[k] = BorderStyle::None;
    }
    s->width = Length::auto_length();
    s->height = Length::auto_length();
    s->min_width = Length::auto_length();
    s->max_width = Length::auto_length();
    s->min_height = Length::auto_length();
    s->max_height = Length::auto_length();
    s->top = Length::auto_length();
    s->right = Length::auto_length();
    s->bottom = Length::auto_length();
    s->left = Length::auto_length();
    s->position = Position::Static;
    s->float_mode = FloatMode::None;
    s->clear = ClearMode::None;
    s->text_indent = Length::auto_length();
  }

  std::unique_ptr<LayoutBox> make_anonymous_block(const LayoutBox* parent) {
    auto anon = std::make_unique<LayoutBox>();
    anon->type = BoxType::Block;
    anon->style = parent->style;
    reset_anonymous_style(&anon->style);
    return anon;
  }

  void normalize_children(LayoutBox* box) {
    if (box->type == BoxType::Table || box->type == BoxType::TableRow ||
        box->type == BoxType::TableRowGroup || box->type == BoxType::Replaced) {
      return;
    }
    if (box->type == BoxType::Flex || box->type == BoxType::Grid) {
      std::vector<std::unique_ptr<LayoutBox>> out;
      std::unique_ptr<LayoutBox> anon;
      auto flush = [&]() {
        if (anon) {
          out.push_back(std::move(anon));
          anon.reset();
        }
      };
      for (auto& child : box->children) {
        if (child->type == BoxType::Text) {
          // White-space-only text runs do not generate flex/grid items.
          bool blank = true;
          for (char16_t c : child->text) {
            if (c != u' ' && c != u'\t' && c != u'\r' && c != u'\n' &&
                c != u'\f') {
              blank = false;
              break;
            }
          }
          if (blank) continue;
          if (!anon) anon = make_anonymous_block(box);
          anon->children.push_back(std::move(child));
        } else {
          flush();
          out.push_back(std::move(child));
        }
      }
      flush();
      box->children = std::move(out);
      return;
    }
    bool has_block = false;
    bool has_inline = false;
    for (const auto& child : box->children) {
      if (is_block_level_box(child.get())) has_block = true;
      else has_inline = true;
    }
    if (!has_block || !has_inline) return;
    std::vector<std::unique_ptr<LayoutBox>> out;
    std::unique_ptr<LayoutBox> anon;
    auto flush = [&]() {
      if (anon) {
        out.push_back(std::move(anon));
        anon.reset();
      }
    };
    for (auto& child : box->children) {
      if (is_block_level_box(child.get())) {
        flush();
        out.push_back(std::move(child));
      } else {
        if (!anon) anon = make_anonymous_block(box);
        anon->children.push_back(std::move(child));
      }
    }
    flush();
    box->children = std::move(out);
  }

  // ---- Replaced elements ----
  static bool attr_number(const Node* node, const char16_t* name, float* out) {
    if (node == nullptr) return false;
    const u16string* attr = node->get_attribute(name);
    if (attr == nullptr || attr->empty()) return false;
    double value = 0.0;
    bool any = false;
    for (char16_t c : *attr) {
      if (c >= u'0' && c <= u'9') {
        value = value * 10.0 + (c - u'0');
        any = true;
      } else if (any) {
        break;
      } else if (c == u' ' || c == u'+') {
        continue;
      } else {
        break;
      }
    }
    if (!any) return false;
    *out = static_cast<float>(value);
    return true;
  }

  void replaced_intrinsic_size(const LayoutBox* box, float* out_w,
                               float* out_h) const {
    const Node* n = box->node;
    u16string tag = (n != nullptr) ? n->tag_name : u16string();
    float w = 48.0f, h = 32.0f;
    if (tag == u"img") {
      w = 48.0f;
      h = 32.0f;
      float aw = 0, ah = 0;
      bool hw = attr_number(n, u"width", &aw);
      bool hh = attr_number(n, u"height", &ah);
      hw = hw && aw > 0 && std::isfinite(aw);
      hh = hh && ah > 0 && std::isfinite(ah);
      if (box->image) {
        w = static_cast<float>(box->image->width);
        h = static_cast<float>(box->image->height);
        if (hw && !hh) h *= aw / w;
        if (hh && !hw) w *= ah / h;
      }
      if (hw) w = aw;
      if (hh) h = ah;
    } else if (tag == u"input") {
      const u16string* type_attr =
          n != nullptr ? n->get_attribute(u"type") : nullptr;
      u16string ty = type_attr != nullptr ? lower_u16(*type_attr) : u"text";
      if (ty == u"checkbox" || ty == u"radio") {
        w = 13.0f;
        h = 13.0f;
      } else if (ty == u"submit" || ty == u"button" || ty == u"reset") {
        const u16string* value_attr =
            n != nullptr ? n->get_attribute(u"value") : nullptr;
        u16string label = value_attr != nullptr
                              ? *value_attr
                              : (ty == u"reset" ? u"Reset" : u"Submit");
        w = measure_text(label, box->style.font()).advance + 16.0f;
        h = box->style.resolved_line_height() + 6.0f;
      } else if (ty == u"hidden") {
        w = 0.0f;
        h = 0.0f;
      } else {
        float size = 20.0f;
        attr_number(n, u"size", &size);
        if (size < 1.0f) size = 20.0f;
        w = size * 8.0f + 8.0f;
        h = box->style.resolved_line_height() + 4.0f;
      }
    } else if (tag == u"button") {
      u16string label = n != nullptr ? n->text_content() : u16string();
      w = measure_text(label, box->style.font()).advance + 16.0f;
      h = box->style.resolved_line_height() + 6.0f;
    } else if (tag == u"textarea") {
      float cols = 20.0f, rows = 2.0f;
      attr_number(n, u"cols", &cols);
      attr_number(n, u"rows", &rows);
      if (cols < 1.0f) cols = 20.0f;
      if (rows < 1.0f) rows = 2.0f;
      w = cols * 8.0f + 8.0f;
      h = rows * box->style.resolved_line_height() + 6.0f;
    } else if (tag == u"select") {
      float maxw = 40.0f;
      if (n != nullptr) {
        for (Node* opt : n->get_elements_by_tag_name(u"option")) {
          float tw = measure_text(opt->text_content(), box->style.font()).advance;
          if (tw > maxw) maxw = tw;
        }
      }
      w = maxw + 24.0f;
      h = box->style.resolved_line_height() + 6.0f;
    }
    *out_w = w;
    *out_h = h;
  }

  void set_replaced_label(LayoutBox* box) const {
    const Node* n = box->node;
    if (n == nullptr) return;
    const u16string& tag = n->tag_name;
    if (tag == u"img") {
      const u16string* alt = n->get_attribute(u"alt");
      box->replaced_label = alt != nullptr ? *alt : u"";
    } else if (tag == u"input") {
      const u16string* type_attr = n->get_attribute(u"type");
      u16string ty = type_attr != nullptr ? lower_u16(*type_attr) : u"text";
      const u16string* value_attr = n->get_attribute(u"value");
      if (ty == u"submit" || ty == u"button" || ty == u"reset") {
        box->replaced_label = value_attr != nullptr
                                  ? *value_attr
                                  : (ty == u"reset" ? u"Reset" : u"Submit");
      } else if (ty == u"checkbox" || ty == u"radio") {
        box->replaced_label = u"";
      } else {
        box->replaced_label =
            value_attr != nullptr ? *value_attr : u"";
      }
    } else if (tag == u"button") {
      box->replaced_label = n->text_content();
    } else if (tag == u"textarea") {
      box->replaced_label = n->text_content();
    } else if (tag == u"select") {
      Node* opt = n->query_selector(u"option");
      box->replaced_label = opt != nullptr ? opt->text_content() : u"";
    }
  }

  // ---- Intrinsic widths ----
  float intrinsic_content_width(const LayoutBox* box) {
    if (box->type == BoxType::Replaced) {
      float w = 0, h = 0;
      replaced_intrinsic_size(box, &w, &h);
      return w;
    }
    if (box->type == BoxType::Text) {
      return measure_text(box->text, box->style.font()).advance;
    }
    if (box->type == BoxType::Table) {
      return table_intrinsic_content_width(box);
    }
    if (box->type == BoxType::Inline || box->type == BoxType::InlineBlock) {
      bool has_block = false;
      for (const auto& child : box->children) {
        if (is_block_level_box(child.get())) {
          has_block = true;
          break;
        }
      }
      if (has_block) {
        float mx = 0.0f;
        for (const auto& child : box->children) {
          float w = intrinsic_outer_width(child.get());
          if (w > mx) mx = w;
        }
        return mx;
      }
      float sum = 0.0f;
      for (const auto& child : box->children) {
        sum += intrinsic_outer_width(child.get());
      }
      return sum;
    }
    float mx = 0.0f;
    for (const auto& child : box->children) {
      float w = intrinsic_outer_width(child.get());
      if (w > mx) mx = w;
    }
    return mx;
  }

  float intrinsic_border_width(const LayoutBox* box) const {
    const ComputedStyle& s = box->style;
    float pl = resolve_len(s.padding[3], 0.0f, s);
    float pr = resolve_len(s.padding[1], 0.0f, s);
    float bl = resolve_len(s.border_width[3], 0.0f, s);
    float br = resolve_len(s.border_width[1], 0.0f, s);
    if (!s.width.is_auto()) {
      float w = s.width.resolve(0.0f, s.font_size, root_font_size_, vp_w_,
                                vp_h_);
      if (s.box_sizing == BoxSizing::BorderBox) return w;
      return w + pl + pr + bl + br;
    }
    // intrinsic_content_width is non-const because of table helper; use
    // const_cast on ourselves via a mutable-friendly wrapper.
    float content = const_cast<Impl*>(this)->intrinsic_content_width(box);
    return content + pl + pr + bl + br;
  }

  float intrinsic_outer_width(const LayoutBox* box) const {
    const ComputedStyle& s = box->style;
    return intrinsic_border_width(box) + margin_value(s, 3, 0.0f) +
           margin_value(s, 1, 0.0f);
  }

  float table_intrinsic_content_width(const LayoutBox* box) {
    std::vector<float> col_w;
    auto add_row = [&](const LayoutBox* row) {
      std::size_t idx = 0;
      for (const auto& cellp : row->children) {
        if (cellp->type != BoxType::TableCell) continue;
        if (idx >= col_w.size()) col_w.resize(idx + 1, 0.0f);
        float w = intrinsic_border_width(cellp.get()) +
                  margin_value(cellp->style, 3, 0.0f) +
                  margin_value(cellp->style, 1, 0.0f);
        if (w > col_w[idx]) col_w[idx] = w;
        ++idx;
      }
    };
    for (const auto& cp : box->children) {
      if (cp->type == BoxType::TableRowGroup) {
        for (const auto& rp : cp->children) {
          if (rp->type == BoxType::TableRow) add_row(rp.get());
        }
      } else if (cp->type == BoxType::TableRow) {
        add_row(cp.get());
      }
    }
    float sum = 0.0f;
    for (float w : col_w) sum += w;
    return sum;
  }

  // ---- Shifting ----
  void shift_box(LayoutBox* box, float dx, float dy) {
    if (box == nullptr) return;
    box->border_box.x += dx;
    box->border_box.y += dy;
    box->content_box.x += dx;
    box->content_box.y += dy;
    for (LineBox& line : box->lines) {
      line.x += dx;
      line.y += dy;
      line.baseline += dy;
      for (LineFragment& f : line.fragments) {
        f.x += dx;
        f.y += dy;
        f.baseline += dy;
      }
    }
    for (auto& child : box->children) shift_box(child.get(), dx, dy);
  }

  // ---- Inline content ----
  void append_text_items(const u16string& text, const ComputedStyle* style,
                         std::vector<InlineItem>& out) {
    WhiteSpace ws = style->white_space;
    auto push_word = [&](u16string& word) {
      if (word.empty()) return;
      InlineItem it;
      it.kind = InlineItem::Kind::Word;
      it.text = word;
      it.style = style;
      it.metrics = measure_text(word, style->font());
      it.width = it.metrics.advance;
      out.push_back(std::move(it));
      word.clear();
    };
    if (ws == WhiteSpace::Pre || ws == WhiteSpace::PreWrap) {
      u16string word;
      u16string spaces;
      auto push_spaces = [&]() {
        if (spaces.empty()) return;
        InlineItem it;
        it.kind = InlineItem::Kind::Space;
        it.text = spaces;
        it.style = style;
        it.space_width = measure_text(spaces, style->font()).advance;
        out.push_back(std::move(it));
        spaces.clear();
      };
      for (char16_t c : text) {
        if (c == u'\n') {
          push_word(word);
          push_spaces();
          InlineItem br;
          br.kind = InlineItem::Kind::Break;
          br.style = style;
          out.push_back(br);
        } else if (c == u' ' || c == u'\t' || c == u'\r' || c == u'\f') {
          push_word(word);
          spaces.push_back(u' ');
        } else {
          push_spaces();
          word.push_back(c);
        }
      }
      push_word(word);
      push_spaces();
      return;
    }
    u16string word;
    bool pending_space = false;
    auto push_space = [&]() {
      if (!pending_space) return;
      InlineItem it;
      it.kind = InlineItem::Kind::Space;
      it.text = u" ";
      it.style = style;
      it.space_width = measure_text(u" ", style->font()).advance;
      out.push_back(std::move(it));
      pending_space = false;
    };
    for (char16_t c : text) {
      if (ws == WhiteSpace::PreLine && c == u'\n') {
        push_word(word);
        pending_space = false;
        InlineItem br;
        br.kind = InlineItem::Kind::Break;
        br.style = style;
        out.push_back(br);
      } else if (c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' ||
                 c == u'\f') {
        push_word(word);
        pending_space = true;
      } else {
        push_space();
        word.push_back(c);
      }
    }
    push_word(word);
    push_space();
  }

  void collect_inline_items(LayoutBox* box, std::vector<InlineItem>& out) {
    if (box->style.display == Display::None) return;
    if (box->type == BoxType::Text) {
      const auto begin = out.size();
      append_text_items(box->text, &box->style, out);
      for (auto i = begin; i < out.size(); ++i) out[i].node = box->node;
      return;
    }
    if (box->type == BoxType::Inline) {
      for (auto& child : box->children) collect_inline_items(child.get(), out);
      return;
    }
    if (box->type == BoxType::InlineBlock || box->type == BoxType::Replaced) {
      InlineItem it;
      it.kind = InlineItem::Kind::Box;
      it.box = box;
      it.style = &box->style;
      out.push_back(it);
      return;
    }
    if (box->style.position == Position::Absolute ||
        box->style.position == Position::Fixed) {
      return;
    }
    // Floated or block-level child inside inline content: place as a box item.
    InlineItem it;
    it.kind = InlineItem::Kind::Box;
    it.box = box;
    it.style = &box->style;
    out.push_back(it);
  }

  void collect_abs_in_inline(LayoutBox* box, float static_x, float static_y,
                             LayoutBox* positioned) {
    for (auto& child : box->children) {
      if (child->style.position == Position::Absolute ||
          child->style.position == Position::Fixed) {
        child->out_of_flow = true;
        child->is_absolute = true;
        AbsItem item;
        item.box = child.get();
        item.containing_block = child->style.position == Position::Fixed
                                    ? nullptr
                                    : positioned;
        item.static_x = static_x;
        item.static_y = static_y;
        abs_items_.push_back(item);
      } else if (child->type == BoxType::Inline) {
        collect_abs_in_inline(child.get(), static_x, static_y, positioned);
      }
    }
  }

  float layout_inline_content(LayoutBox* box) {
    const ComputedStyle& bs = box->style;
    float content_x = box->content_box.x;
    float content_y = box->content_box.y;
    float available = box->content_box.w;
    box->lines.clear();
    LayoutBox* saved_positioned = current_positioned_;
    if (bs.position != Position::Static) current_positioned_ = box;

    for (auto& child : box->children) {
      if (child->style.display == Display::None) continue;
      if (child->style.position == Position::Absolute ||
          child->style.position == Position::Fixed) {
        child->out_of_flow = true;
        child->is_absolute = true;
        AbsItem item;
        item.box = child.get();
        item.containing_block = child->style.position == Position::Fixed
                                    ? nullptr
                                    : current_positioned_;
        item.static_x = content_x;
        item.static_y = content_y;
        abs_items_.push_back(item);
      } else if (child->type == BoxType::Inline) {
        collect_abs_in_inline(child.get(), content_x, content_y,
                              current_positioned_);
      }
    }

    std::vector<InlineItem> items;
    for (auto& child : box->children) {
      if (child->style.display == Display::None) continue;
      if (child->style.position == Position::Absolute ||
          child->style.position == Position::Fixed) {
        continue;
      }
      collect_inline_items(child.get(), items);
    }

    for (InlineItem& it : items) {
      if (it.kind != InlineItem::Kind::Box) continue;
      LayoutBox* b = it.box;
      layout_block_box(b, 0.0f, available, 0.0f, 0.0f, true);
      it.width = b->margin[3] + b->border_box.w + b->margin[1];
      it.height = b->margin[0] + b->border_box.h + b->margin[2];
    }

    bool wrap = bs.white_space != WhiteSpace::NoWrap &&
                bs.white_space != WhiteSpace::Pre;
    float indent = bs.text_indent.is_auto()
                       ? 0.0f
                       : resolve_len(bs.text_indent, available, bs);
    if (indent < 0.0f) indent = 0.0f;

    float line_y = content_y;
    float line_x_start = content_x;
    float cursor_x = content_x + indent;
    bool line_has_content = false;
    bool pending_space = false;
    float pending_space_width = 0.0f;
    std::vector<LineFragment> frags;
    float max_ascent = 0.0f;
    float max_descent = 0.0f;

    auto finish_line = [&](const ComputedStyle* empty_style) {
      if (frags.empty()) {
        if (empty_style != nullptr) {
          float lh = empty_style->resolved_line_height();
          LineBox line;
          line.x = line_x_start;
          line.y = line_y;
          line.width = 0.0f;
          line.height = lh;
          const auto metrics = measure_text({}, empty_style->font());
          line.baseline = line_y + metrics.ascent +
                          (lh - metrics.ascent - metrics.descent) * 0.5f;
          box->lines.push_back(std::move(line));
          line_y += lh;
        }
      } else {
        float line_h = max_ascent + max_descent;
        if (line_h < 0.0f) line_h = 0.0f;
        float baseline_y = line_y + max_ascent;
        float used = cursor_x - line_x_start;
        float offset = 0.0f;
        if (bs.text_align == TextAlign::Center)
          offset = (available - used) * 0.5f;
        else if (bs.text_align == TextAlign::Right)
          offset = available - used;
        if (offset < 0.0f) offset = 0.0f;
        LineBox line;
        line.x = line_x_start;
        line.y = line_y;
        line.width = used;
        line.height = line_h;
        line.baseline = baseline_y;
        for (LineFragment& f : frags) {
          f.x += offset;
          if (f.kind == LineFragment::Kind::Text) {
            f.y = line_y;
            f.height = line_h;
            f.baseline = baseline_y;
          } else {
            f.y = baseline_y - f.height;
            f.baseline = baseline_y;
            LayoutBox* b = f.box;
            float target_border_x = f.x + b->margin[3];
            float target_border_y = f.y + b->margin[0];
            shift_box(b, target_border_x - b->border_box.x,
                      target_border_y - b->border_box.y);
          }
        }
        line.fragments = frags;
        box->lines.push_back(std::move(line));
        line_y += line_h;
      }
      line_x_start = content_x;
      cursor_x = content_x;
      line_has_content = false;
      pending_space = false;
      frags.clear();
      max_ascent = 0.0f;
      max_descent = 0.0f;
    };

    for (const InlineItem& it : items) {
      if (it.kind == InlineItem::Kind::Space) {
        if (line_has_content) {
          pending_space = true;
          pending_space_width = it.space_width;
        }
        continue;
      }
      if (it.kind == InlineItem::Kind::Break) {
        finish_line(it.style);
        continue;
      }
      if (it.kind == InlineItem::Kind::Word) {
        float w = it.width;
        if (wrap && line_has_content) {
          float sw = pending_space ? pending_space_width : 0.0f;
          if (cursor_x + sw + w > content_x + available + 0.01f) {
            finish_line(nullptr);
            pending_space = false;
          }
        }
        if (pending_space && line_has_content) cursor_x += pending_space_width;
        pending_space = false;
        LineFragment f;
        f.kind = LineFragment::Kind::Text;
        f.text = it.text;
        f.node = it.node;
        f.style = it.style;
        f.width = w;
        f.x = cursor_x;
        frags.push_back(std::move(f));
        const float lh = it.style->resolved_line_height();
        const float half = (lh - it.metrics.ascent - it.metrics.descent) * 0.5f;
        const float ascent = half + it.metrics.ascent;
        const float descent = half + it.metrics.descent;
        if (ascent > max_ascent) max_ascent = ascent;
        if (descent > max_descent) max_descent = descent;
        cursor_x += w;
        line_has_content = true;
        continue;
      }
      if (it.kind == InlineItem::Kind::Box) {
        float w = it.width;
        if (wrap && line_has_content) {
          float sw = pending_space ? pending_space_width : 0.0f;
          if (cursor_x + sw + w > content_x + available + 0.01f) {
            finish_line(nullptr);
            pending_space = false;
          }
        }
        if (pending_space && line_has_content) cursor_x += pending_space_width;
        pending_space = false;
        LayoutBox* b = it.box;
        b->painted_in_line = true;
        LineFragment f;
        f.kind = LineFragment::Kind::Box;
        f.box = b;
        f.style = &b->style;
        f.width = w;
        f.height = it.height;
        f.x = cursor_x;
        frags.push_back(std::move(f));
        if (it.height > max_ascent) max_ascent = it.height;
        cursor_x += w;
        line_has_content = true;
        continue;
      }
    }
    if (!frags.empty()) finish_line(nullptr);
    current_positioned_ = saved_positioned;
    return std::max(0.0f, line_y - content_y);
  }

  // ---- Block content ----
  float layout_block_children(LayoutBox* box) {
    float content_x = box->content_box.x;
    float content_w = box->content_box.w;
    float flow_y = box->content_box.y;
    float prev_mb = 0.0f;
    bool first = true;
    float cb_height = box->content_box.h;

    LayoutBox* saved_positioned = current_positioned_;
    if (box->style.position != Position::Static) current_positioned_ = box;

    float float_y = flow_y;
    float left_cursor = content_x;
    float right_cursor = content_x + content_w;
    float float_row_h = 0.0f;
    bool have_floats = false;
    auto flush_floats = [&]() {
      if (!have_floats) return;
      float bottom = float_y + float_row_h;
      if (bottom > flow_y) flow_y = bottom;
      have_floats = false;
      float_y = flow_y;
      left_cursor = content_x;
      right_cursor = content_x + content_w;
      float_row_h = 0.0f;
    };

    for (auto& child_ptr : box->children) {
      LayoutBox* child = child_ptr.get();
      if (child->style.display == Display::None) continue;
      if (child->style.position == Position::Absolute ||
          child->style.position == Position::Fixed) {
        child->out_of_flow = true;
        child->is_absolute = true;
        AbsItem item;
        item.box = child;
        item.containing_block = child->style.position == Position::Fixed
                                    ? nullptr
                                    : current_positioned_;
        item.static_x = content_x;
        item.static_y = flow_y;
        abs_items_.push_back(item);
        continue;
      }
      if (child->style.float_mode != FloatMode::None) {
        if (!have_floats) {
          float_y = flow_y;
          left_cursor = content_x;
          right_cursor = content_x + content_w;
          float_row_h = 0.0f;
          have_floats = true;
        }
        layout_block_box(child, 0.0f, content_w, 0.0f, cb_height, true);
        float outer_w =
            child->margin[3] + child->border_box.w + child->margin[1];
        float outer_h =
            child->margin[0] + child->border_box.h + child->margin[2];
        float box_left = 0.0f;
        if (child->style.float_mode == FloatMode::Left) {
          box_left = left_cursor;
          left_cursor += outer_w;
        } else {
          right_cursor -= outer_w;
          box_left = right_cursor;
        }
        float target_x = box_left + child->margin[3];
        float target_y = float_y + child->margin[0];
        shift_box(child, target_x - child->border_box.x,
                  target_y - child->border_box.y);
        if (outer_h > float_row_h) float_row_h = outer_h;
        continue;
      }
      flush_floats();
      float child_mt = margin_value(child->style, 0, content_w);
      float gap = first ? child_mt : std::max(prev_mb, child_mt);
      float border_y = flow_y + gap;
      layout_block_box(child, content_x, content_w, border_y, cb_height, false);
      if (child->style.position == Position::Relative) {
        float dx = 0.0f, dy = 0.0f;
        if (!child->style.left.is_auto())
          dx = resolve_len(child->style.left, content_w, child->style);
        else if (!child->style.right.is_auto())
          dx = -resolve_len(child->style.right, content_w, child->style);
        if (!child->style.top.is_auto())
          dy = resolve_len(child->style.top, cb_height, child->style);
        else if (!child->style.bottom.is_auto())
          dy = -resolve_len(child->style.bottom, cb_height, child->style);
        if (dx != 0.0f || dy != 0.0f) shift_box(child, dx, dy);
      }
      flow_y = child->border_box.bottom();
      prev_mb = child->margin[2];
      first = false;
    }
    flush_floats();
    current_positioned_ = saved_positioned;
    float h = 0.0f;
    if (!first) h = (flow_y - box->content_box.y) + prev_mb;
    return std::max(0.0f, h);
  }

  // ---- Table ----
  float layout_table(LayoutBox* box) {
    float x0 = box->content_box.x;
    float y0 = box->content_box.y;
    float inner_w = box->content_box.w;

    struct RowInfo {
      LayoutBox* row = nullptr;
      std::vector<LayoutBox*> cells;
    };
    std::vector<RowInfo> rows;
    LayoutBox* caption = nullptr;
    for (auto& cp : box->children) {
      LayoutBox* c = cp.get();
      if (c->type == BoxType::TableRowGroup) {
        for (auto& rp : c->children) {
          if (rp->type != BoxType::TableRow) continue;
          RowInfo ri;
          ri.row = rp.get();
          for (auto& cellp : rp->children) {
            if (cellp->type == BoxType::TableCell)
              ri.cells.push_back(cellp.get());
          }
          rows.push_back(std::move(ri));
        }
      } else if (c->type == BoxType::TableRow) {
        RowInfo ri;
        ri.row = c;
        for (auto& cellp : c->children) {
          if (cellp->type == BoxType::TableCell)
            ri.cells.push_back(cellp.get());
        }
        rows.push_back(std::move(ri));
      } else if (c->node != nullptr && c->node->is_element() &&
                 c->node->tag_name == u"caption") {
        caption = c;
      } else if (c->type == BoxType::Block || c->type == BoxType::TableCell) {
        RowInfo ri;
        ri.cells.push_back(c);
        rows.push_back(std::move(ri));
      }
    }

    float y = y0;
    if (caption != nullptr) {
      layout_block_box(caption, x0, inner_w, y, 0.0f, false);
      y = caption->border_box.bottom() + caption->margin[2];
    }

    std::size_t ncols = 0;
    for (const RowInfo& r : rows) ncols = std::max(ncols, r.cells.size());
    std::vector<float> col_w(ncols, 0.0f);
    for (const RowInfo& r : rows) {
      for (std::size_t c = 0; c < r.cells.size(); ++c) {
        LayoutBox* cell = r.cells[c];
        float w = intrinsic_border_width(cell) +
                  margin_value(cell->style, 3, inner_w) +
                  margin_value(cell->style, 1, inner_w);
        if (w > col_w[c]) col_w[c] = w;
      }
    }
    float sum = 0.0f;
    for (float w : col_w) sum += w;
    if (sum > inner_w && sum > 0.0f) {
      float scale = inner_w / sum;
      for (float& w : col_w) w *= scale;
      sum = inner_w;
    } else if (sum < inner_w && sum > 0.0f && !box->style.width.is_auto()) {
      float extra = inner_w - sum;
      for (float& w : col_w) w += extra * (w / sum);
      sum = inner_w;
    }
    float table_used_w = sum;

    for (const RowInfo& r : rows) {
      float x = x0;
      float row_h = 0.0f;
      for (std::size_t c = 0; c < r.cells.size(); ++c) {
        LayoutBox* cell = r.cells[c];
        float cw = col_w[c];
        Length saved_w = cell->style.width;
        cell->style.width = Length::auto_length();
        layout_block_box(cell, x, cw, y, 0.0f, false);
        cell->style.width = saved_w;
        if (cell->border_box.h > row_h) row_h = cell->border_box.h;
        x += cw;
      }
      x = x0;
      for (std::size_t c = 0; c < r.cells.size(); ++c) {
        LayoutBox* cell = r.cells[c];
        float delta = row_h - cell->border_box.h;
        if (delta > 0.0f) {
          cell->border_box.h = row_h;
          cell->content_box.h += delta;
        }
        x += col_w[c];
      }
      if (r.row != nullptr) {
        r.row->border_box = {x0, y, table_used_w, row_h};
        r.row->content_box = r.row->border_box;
      }
      y += row_h;
    }
    return std::max(0.0f, y - y0);
  }

  // ---- Flex ----
  float layout_flex(LayoutBox* box) {
    float x0 = box->content_box.x;
    float y0 = box->content_box.y;
    float inner_w = box->content_box.w;
    float inner_h = box->content_box.h;
    bool has_height = !box->style.height.is_auto();
    float gap = box->style.gap.is_auto()
                    ? 0.0f
                    : resolve_len(box->style.gap, inner_w, box->style);

    LayoutBox* saved_positioned = current_positioned_;
    if (box->style.position != Position::Static) current_positioned_ = box;

    for (auto& cp : box->children) {
      LayoutBox* item = cp.get();
      if (item->style.position == Position::Absolute ||
          item->style.position == Position::Fixed) {
        item->out_of_flow = true;
        item->is_absolute = true;
        AbsItem abs;
        abs.box = item;
        abs.containing_block = item->style.position == Position::Fixed
                                   ? nullptr
                                   : current_positioned_;
        abs.static_x = x0;
        abs.static_y = y0;
        abs_items_.push_back(abs);
      }
    }

    if (box->style.flex_direction == FlexDirection::Column) {
      float total_h = 0.0f;
      bool first = true;
      for (auto& cp : box->children) {
        LayoutBox* item = cp.get();
        if (item->out_of_flow) continue;
        layout_block_box(item, x0, inner_w, 0.0f, 0.0f, false);
        float outer_h = item->margin[0] + item->border_box.h + item->margin[2];
        total_h += outer_h + (first ? 0.0f : gap);
        first = false;
      }
      float free = has_height ? inner_h - total_h : 0.0f;
      float grow_sum = 0.0f;
      for (auto& cp : box->children) {
        if (!cp->out_of_flow) grow_sum += cp->style.flex_grow;
      }
      float extra_per_grow =
          (free > 0.0f && grow_sum > 0.0f) ? free / grow_sum : 0.0f;
      float offset_y = 0.0f;
      if (box->style.justify_content == 1)
        offset_y = std::max(0.0f, free) * 0.5f;
      else if (box->style.justify_content == 2)
        offset_y = std::max(0.0f, free);
      float y = y0 + offset_y;
      first = true;
      for (auto& cp : box->children) {
        LayoutBox* item = cp.get();
        if (item->out_of_flow) continue;
        if (!first) y += gap;
        float outer_h = item->margin[0] + item->border_box.h + item->margin[2];
        if (extra_per_grow > 0.0f && item->style.flex_grow > 0.0f)
          outer_h += extra_per_grow * item->style.flex_grow;
        shift_box(item, (x0 + item->margin[3]) - item->border_box.x,
                  (y + item->margin[0]) - item->border_box.y);
        y += outer_h;
        first = false;
      }
      current_positioned_ = saved_positioned;
      return std::max(0.0f, y - y0);
    }

    struct RowItem {
      LayoutBox* box = nullptr;
      float base = 0.0f;
      float outer_h = 0.0f;
      float grow = 0.0f;
      float shrink = 1.0f;
    };
    std::vector<RowItem> row;
    float total = 0.0f;
    for (auto& cp : box->children) {
      LayoutBox* item = cp.get();
      if (item->out_of_flow) continue;
      const ComputedStyle& s = item->style;
      float ml = margin_value(s, 3, inner_w);
      float mr = margin_value(s, 1, inner_w);
      float pl = resolve_len(s.padding[3], inner_w, s);
      float pr = resolve_len(s.padding[1], inner_w, s);
      float bl = resolve_len(s.border_width[3], inner_w, s);
      float br = resolve_len(s.border_width[1], inner_w, s);
      float base = 0.0f;
      if (!s.width.is_auto()) {
        float w = s.width.resolve(inner_w, s.font_size, root_font_size_, vp_w_,
                                  vp_h_);
        base = (s.box_sizing == BoxSizing::BorderBox
                    ? w
                    : w + pl + pr + bl + br) +
               ml + mr;
      } else if (!s.flex_basis.is_auto()) {
        float w = s.flex_basis.resolve(inner_w, s.font_size, root_font_size_,
                                       vp_w_, vp_h_);
        base = w + pl + pr + bl + br + ml + mr;
      } else {
        base = intrinsic_border_width(item) + ml + mr;
      }
      if (base < 0.0f) base = 0.0f;
      RowItem ri;
      ri.box = item;
      ri.base = base;
      ri.grow = s.flex_grow;
      ri.shrink = s.flex_shrink;
      row.push_back(ri);
      total += base;
    }
    total += gap * (row.empty() ? 0.0f : static_cast<float>(row.size() - 1));
    float free = inner_w - total;
    if (free > 0.0f) {
      float grow_sum = 0.0f;
      for (const RowItem& ri : row) grow_sum += ri.grow;
      if (grow_sum > 0.0f) {
        for (RowItem& ri : row) ri.base += free * ri.grow / grow_sum;
      }
    } else if (free < 0.0f) {
      float shrink_weight = 0.0f;
      for (const RowItem& ri : row) shrink_weight += ri.shrink * ri.base;
      if (shrink_weight > 0.0f) {
        for (RowItem& ri : row) {
          ri.base = std::max(
              0.0f, ri.base + free * (ri.shrink * ri.base) / shrink_weight);
        }
      }
    }
    float used = 0.0f;
    for (const RowItem& ri : row) used += ri.base;
    used += gap * (row.empty() ? 0.0f : static_cast<float>(row.size() - 1));
    float free_after = inner_w - used;
    float start_offset = 0.0f;
    float extra_gap = 0.0f;
    int jc = box->style.justify_content;
    if (jc == 1) start_offset = std::max(0.0f, free_after) * 0.5f;
    else if (jc == 2) start_offset = std::max(0.0f, free_after);
    else if (jc == 3 && row.size() > 1)
      extra_gap = std::max(0.0f, free_after) / static_cast<float>(row.size() - 1);
    else if (jc == 4) {
      float g = std::max(0.0f, free_after) /
                static_cast<float>(row.size() * 2);
      start_offset = g;
      extra_gap = 2.0f * g;
    }

    float x = x0 + start_offset;
    float max_outer_h = 0.0f;
    for (RowItem& ri : row) {
      LayoutBox* item = ri.box;
      ComputedStyle& s = item->style;
      float ml = margin_value(s, 3, inner_w);
      float mr = margin_value(s, 1, inner_w);
      float pl = resolve_len(s.padding[3], inner_w, s);
      float pr = resolve_len(s.padding[1], inner_w, s);
      float bl = resolve_len(s.border_width[3], inner_w, s);
      float br = resolve_len(s.border_width[1], inner_w, s);
      float border_w = std::max(0.0f, ri.base - ml - mr);
      float content_w = std::max(0.0f, border_w - pl - pr - bl - br);
      Length saved_width = s.width;
      BoxSizing saved_bs = s.box_sizing;
      Length saved_ml = s.margin[3];
      Length saved_mr = s.margin[1];
      s.width = Length::px(content_w);
      s.box_sizing = BoxSizing::ContentBox;
      if (s.margin[3].is_auto()) s.margin[3] = Length::px(0.0f);
      if (s.margin[1].is_auto()) s.margin[1] = Length::px(0.0f);
      layout_block_box(item, x, inner_w, 0.0f, has_height ? inner_h : 0.0f,
                       false);
      s.width = saved_width;
      s.box_sizing = saved_bs;
      s.margin[3] = saved_ml;
      s.margin[1] = saved_mr;
      ri.outer_h = item->margin[0] + item->border_box.h + item->margin[2];
      if (ri.outer_h > max_outer_h) max_outer_h = ri.outer_h;
      x += ri.base + gap + extra_gap;
    }

    x = x0 + start_offset;
    for (RowItem& ri : row) {
      LayoutBox* item = ri.box;
      float target_margin_top = 0.0f;
      int ai = box->style.align_items;
      if (ai == 2)
        target_margin_top = (max_outer_h - ri.outer_h) * 0.5f;
      else if (ai == 3)
        target_margin_top = max_outer_h - ri.outer_h;
      float dy = (y0 + target_margin_top + item->margin[0]) -
                 item->border_box.y;
      shift_box(item, 0.0f, dy);
      if (ai == 0 && item->style.height.is_auto()) {
        float target_border_h =
            std::max(0.0f, max_outer_h - item->margin[0] - item->margin[2]);
        float old_bh = item->border_box.h;
        if (target_border_h > old_bh) {
          item->border_box.h = target_border_h;
          item->content_box.h += target_border_h - old_bh;
        }
      }
      x += ri.base + gap + extra_gap;
    }
    current_positioned_ = saved_positioned;
    return max_outer_h;
  }

  // Resolves a track list against `available` space: fixed tracks first,
  // then `fr` tracks share the remaining space (or auto tracks share it when
  // no fraction is present).
  void resolve_grid_tracks(const std::vector<GridTrack>& tracks,
                           float available, float font_size,
                           std::vector<float>* sizes) const {
    sizes->assign(tracks.size(), 0.0f);
    float fixed_total = 0.0f;
    float fr_sum = 0.0f;
    int auto_count = 0;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
      const GridTrack& track = tracks[i];
      if (track.kind == GridTrack::Kind::Fixed) {
        (*sizes)[i] = std::max(
            0.0f, track.size.resolve(available, font_size, root_font_size_,
                                     vp_w_, vp_h_));
        fixed_total += (*sizes)[i];
      } else if (track.kind == GridTrack::Kind::Fr) {
        fr_sum += track.fr;
      } else {
        ++auto_count;
      }
    }
    const float remaining = std::max(0.0f, available - fixed_total);
    if (fr_sum > 0.0f) {
      for (std::size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i].kind == GridTrack::Kind::Fr)
          (*sizes)[i] = remaining * tracks[i].fr / fr_sum;
    } else if (auto_count > 0 && remaining > 0.0f) {
      for (std::size_t i = 0; i < tracks.size(); ++i)
        if (tracks[i].kind == GridTrack::Kind::Auto)
          (*sizes)[i] = remaining / static_cast<float>(auto_count);
    }
  }

  // ---- Grid container layout ----
  float layout_grid(LayoutBox* box) {
    constexpr std::size_t kMaxGridColumns = 64;
    constexpr std::size_t kMaxGridRows = 1024;
    const float x0 = box->content_box.x;
    const float y0 = box->content_box.y;
    const float inner_w = box->content_box.w;
    const float inner_h = box->content_box.h;
    const bool has_height = !box->style.height.is_auto();
    const float gap = box->style.gap.is_auto()
                          ? 0.0f
                          : resolve_len(box->style.gap, inner_w, box->style);

    LayoutBox* saved_positioned = current_positioned_;
    if (box->style.position != Position::Static) current_positioned_ = box;

    struct GridItem {
      LayoutBox* box = nullptr;
      std::size_t col = 0;
      std::size_t row = 0;
      std::size_t col_span = 1;
      std::size_t row_span = 1;
    };
    std::vector<GridItem> items;
    for (auto& cp : box->children) {
      LayoutBox* item = cp.get();
      if (item->style.position == Position::Absolute ||
          item->style.position == Position::Fixed) {
        item->out_of_flow = true;
        item->is_absolute = true;
        AbsItem abs;
        abs.box = item;
        abs.containing_block = item->style.position == Position::Fixed
                                   ? nullptr
                                   : current_positioned_;
        abs.static_x = x0;
        abs.static_y = y0;
        abs_items_.push_back(abs);
      } else {
        GridItem grid_item;
        grid_item.box = item;
        items.push_back(grid_item);
      }
    }

    std::size_t template_columns =
        std::max<std::size_t>(1, box->style.grid_template_columns.size());
    for (const auto& area_row : box->style.grid_template_areas)
      template_columns = std::max(template_columns, area_row.size());
    const std::size_t template_rows = box->style.grid_template_rows.size();

    // Positive lines are 1-based from the start; negative lines count from
    // the end of the explicit grid (-1 is the final line).
    auto line_index = [](int line, std::size_t count) -> long {
      const long n = static_cast<long>(count);
      return line > 0 ? static_cast<long>(line) - 1
                      : n + 1 + static_cast<long>(line);
    };
    auto find_named_line = [](const std::vector<std::vector<u16string>>& names,
                              const u16string& name) -> long {
      if (name.empty()) return -1;
      for (std::size_t i = 0; i < names.size(); ++i)
        for (const u16string& entry : names[i])
          if (entry == name) return static_cast<long>(i);
      return -1;
    };
    auto resolve_axis = [&](const GridPlacement& placement, std::size_t count,
                            std::size_t limit,
                            const std::vector<std::vector<u16string>>& line_names,
                            std::size_t* start, std::size_t* span) {
      long first = placement.start != 0
                       ? line_index(placement.start, count)
                       : find_named_line(line_names, placement.start_name);
      long second = placement.end != 0
                        ? line_index(placement.end, count)
                        : find_named_line(line_names, placement.end_name);
      if (placement.span > 0) {
        if (first >= 0) {
          second = first + placement.span;
        } else if (second >= 0) {
          first = second - placement.span;
        } else {
          // Bare `span N`: auto start, but the span still constrains
          // auto-placement.
          *span = std::min<std::size_t>(
              static_cast<std::size_t>(placement.span), limit);
          *start = 0;
          return false;
        }
      } else if (first >= 0 && second >= 0) {
        if (second < first) std::swap(first, second);
      } else if (first >= 0) {
        second = first + 1;
      } else if (second >= 0) {
        first = second - 1;
      }
      if (first < 0) return false;
      const long clamped = std::min<long>(first, static_cast<long>(limit) - 1);
      *start = static_cast<std::size_t>(clamped);
      *span = static_cast<std::size_t>(std::max<long>(
          1, std::min<long>(second - first,
                           static_cast<long>(limit) - clamped)));
      return true;
    };

    // Occupancy of explicitly and previously auto-placed items.
    std::vector<std::vector<bool>> occupied;
    std::size_t occupied_columns = 0;
    auto ensure_grid = [&](std::size_t rows, std::size_t cols) {
      cols = std::min(cols, kMaxGridColumns);
      rows = std::min(rows, kMaxGridRows);
      if (cols > occupied_columns) occupied_columns = cols;
      for (auto& row : occupied) row.resize(occupied_columns, false);
      while (occupied.size() < rows) occupied.emplace_back(occupied_columns, false);
    };
    auto fits = [&](std::size_t row, std::size_t col, std::size_t row_span,
                    std::size_t col_span) {
      if (row + row_span > kMaxGridRows || col + col_span > kMaxGridColumns)
        return false;
      for (std::size_t r = row; r < row + row_span && r < occupied.size(); ++r)
        for (std::size_t c = col;
             c < col + col_span && c < occupied[r].size(); ++c)
          if (occupied[r][c]) return false;
      return true;
    };
    auto mark = [&](std::size_t row, std::size_t col, std::size_t row_span,
                    std::size_t col_span) {
      ensure_grid(row + row_span, col + col_span);
      for (std::size_t r = row; r < row + row_span; ++r)
        for (std::size_t c = col; c < col + col_span; ++c)
          occupied[r][c] = true;
    };

    std::size_t cursor_row = 0;
    std::size_t cursor_col = 0;
    std::size_t max_col = 0;
    std::size_t max_row = 0;
    for (GridItem& item : items) {
      std::size_t col = 0, row = 0, col_span = 1, row_span = 1;
      bool has_col = false;
      bool has_row = false;
      // Named areas place the item over the whole area rectangle.
      if (!item.box->style.grid_area_name.empty()) {
        std::size_t r0 = kMaxGridRows, r1 = 0, c0 = kMaxGridColumns, c1 = 0;
        bool found = false;
        const auto& areas = box->style.grid_template_areas;
        for (std::size_t r = 0; r < areas.size(); ++r)
          for (std::size_t c = 0; c < areas[r].size(); ++c)
            if (areas[r][c] == item.box->style.grid_area_name) {
              found = true;
              r0 = std::min(r0, r);
              r1 = std::max(r1, r);
              c0 = std::min(c0, c);
              c1 = std::max(c1, c);
            }
        if (found) {
          row = r0;
          row_span = r1 - r0 + 1;
          col = c0;
          col_span = c1 - c0 + 1;
          has_row = true;
          has_col = true;
        }
      }
      if (!has_col)
        has_col = resolve_axis(item.box->style.grid_column, template_columns,
                               kMaxGridColumns, box->style.grid_column_line_names,
                               &col, &col_span);
      if (!has_row)
        has_row = resolve_axis(item.box->style.grid_row, template_rows,
                               kMaxGridRows, box->style.grid_row_line_names,
                               &row, &row_span);
      if (!has_col || !has_row) {
        std::size_t r = has_row ? row : cursor_row;
        std::size_t c = has_col ? col : cursor_col;
        if (r >= kMaxGridRows) r = kMaxGridRows - 1;
        if (c >= kMaxGridColumns) c = kMaxGridColumns - 1;
        bool found = false;
        while (r < kMaxGridRows) {
          if (fits(r, c, row_span, col_span)) {
            found = true;
            break;
          }
          if (has_col) {
            ++r;
          } else if (has_row) {
            if (++c + col_span > kMaxGridColumns) break;
          } else {
            // Row-major auto flow wraps at the explicit column count; only a
            // span wider than the explicit grid creates implicit columns.
            const std::size_t wrap =
                std::max(template_columns, col_span);
            if (++c + col_span > wrap) {
              c = 0;
              ++r;
            }
          }
        }
        if (!found) {
          r = 0;
          c = 0;
        }
        row = r;
        col = c;
        if (!has_row) cursor_row = row;
        if (!has_col) cursor_col = col;
      }
      item.col = col;
      item.row = row;
      item.col_span = col_span;
      item.row_span = row_span;
      mark(row, col, row_span, col_span);
      max_col = std::max(max_col, col + col_span);
      max_row = std::max(max_row, row + row_span);
    }

    std::size_t column_count =
        std::min(std::max(template_columns, max_col), kMaxGridColumns);
    column_count = std::max<std::size_t>(1, column_count);
    const std::size_t row_count = std::min(max_row, kMaxGridRows);

    std::vector<GridTrack> columns = box->style.grid_template_columns;
    columns.resize(column_count);  // implicit columns are auto-sized
    const float column_gaps = gap * static_cast<float>(column_count - 1);
    std::vector<float> widths;
    resolve_grid_tracks(columns,
                        std::max(0.0f, inner_w - column_gaps),
                        box->style.font_size, &widths);

    // First pass: lay each item out at its spanned column width and measure
    // row heights.
    std::vector<float> row_heights(row_count, 0.0f);
    for (GridItem& item : items) {
      ComputedStyle& s = item.box->style;
      float cw = gap * static_cast<float>(item.col_span - 1);
      for (std::size_t c = item.col; c < item.col + item.col_span; ++c)
        cw += widths[c];
      const float ml = margin_value(s, 3, cw);
      const float mr = margin_value(s, 1, cw);
      const float pl = resolve_len(s.padding[3], cw, s);
      const float pr = resolve_len(s.padding[1], cw, s);
      const float bl = resolve_len(s.border_width[3], cw, s);
      const float br = resolve_len(s.border_width[1], cw, s);
      const float border_w = std::max(0.0f, cw - ml - mr);
      const float content_w = std::max(0.0f, border_w - pl - pr - bl - br);
      const Length saved_width = s.width;
      const BoxSizing saved_bs = s.box_sizing;
      const Length saved_ml = s.margin[3];
      const Length saved_mr = s.margin[1];
      if (s.width.is_auto()) {
        s.width = Length::px(content_w);
        s.box_sizing = BoxSizing::ContentBox;
      }
      if (s.margin[3].is_auto()) s.margin[3] = Length::px(0.0f);
      if (s.margin[1].is_auto()) s.margin[1] = Length::px(0.0f);
      layout_block_box(item.box, x0, cw, y0, 0.0f, false);
      s.width = saved_width;
      s.box_sizing = saved_bs;
      s.margin[3] = saved_ml;
      s.margin[1] = saved_mr;
      const float outer_h =
          item.box->margin[0] + item.box->border_box.h + item.box->margin[2];
      const float share = outer_h / static_cast<float>(item.row_span);
      for (std::size_t r = item.row; r < item.row + item.row_span; ++r)
        row_heights[r] = std::max(row_heights[r], share);
    }

    // Explicit template rows: fixed lengths apply; fraction rows share the
    // container height when it is definite. Implicit rows honor auto-rows.
    const std::vector<GridTrack>& template_row_list = box->style.grid_template_rows;
    float fr_rows_sum = 0.0f;
    for (std::size_t r = 0; r < row_count; ++r) {
      if (r < template_row_list.size()) {
        const GridTrack& track = template_row_list[r];
        if (track.kind == GridTrack::Kind::Fixed) {
          row_heights[r] = std::max(
              0.0f, track.size.resolve(has_height ? inner_h : 0.0f,
                                       box->style.font_size, root_font_size_,
                                       vp_w_, vp_h_));
        } else if (track.kind == GridTrack::Kind::Fr) {
          fr_rows_sum += track.fr;
        }
      } else if (!box->style.grid_auto_rows.is_auto()) {
        row_heights[r] = std::max(
            0.0f, resolve_len(box->style.grid_auto_rows,
                              has_height ? inner_h : 0.0f, box->style));
      }
    }
    const float row_gaps =
        gap * (row_count > 0 ? static_cast<float>(row_count - 1) : 0.0f);
    if (has_height && fr_rows_sum > 0.0f) {
      float consumed = 0.0f;
      for (std::size_t r = 0; r < row_count; ++r) {
        const bool is_fr = r < template_row_list.size() &&
                           template_row_list[r].kind == GridTrack::Kind::Fr;
        if (!is_fr) consumed += row_heights[r];
      }
      const float remaining = std::max(0.0f, inner_h - consumed - row_gaps);
      for (std::size_t r = 0; r < row_count; ++r) {
        if (r < template_row_list.size() &&
            template_row_list[r].kind == GridTrack::Kind::Fr)
          row_heights[r] = remaining * template_row_list[r].fr / fr_rows_sum;
      }
    }

    float total_h = 0.0f;
    for (float h : row_heights) total_h += h;
    total_h += row_gaps;

    std::vector<float> column_offsets(column_count, 0.0f);
    float x = x0;
    for (std::size_t c = 0; c < column_count; ++c) {
      column_offsets[c] = x;
      x += widths[c] + gap;
    }
    std::vector<float> row_offsets(row_count, 0.0f);
    float y = y0;
    for (std::size_t r = 0; r < row_count; ++r) {
      row_offsets[r] = y;
      y += row_heights[r] + gap;
    }

    // Second pass: move items into their cells and stretch auto heights.
    const int align = box->style.align_items;
    for (GridItem& item : items) {
      float cell_h = gap * static_cast<float>(item.row_span - 1);
      for (std::size_t r = item.row; r < item.row + item.row_span; ++r)
        cell_h += row_heights[r];
      const float outer_h =
          item.box->margin[0] + item.box->border_box.h + item.box->margin[2];
      float target_y = row_offsets[item.row] + item.box->margin[0];
      if (align == 2)
        target_y = row_offsets[item.row] +
                   std::max(0.0f, cell_h - outer_h) * 0.5f +
                   item.box->margin[0];
      else if (align == 3)
        target_y = row_offsets[item.row] +
                   std::max(0.0f, cell_h - outer_h) + item.box->margin[0];
      shift_box(item.box,
                column_offsets[item.col] + item.box->margin[3] -
                    item.box->border_box.x,
                target_y - item.box->border_box.y);
      if (align == 0 && item.box->style.height.is_auto()) {
        const float target_border_h = std::max(
            0.0f, cell_h - item.box->margin[0] - item.box->margin[2]);
        const float old_bh = item.box->border_box.h;
        if (target_border_h > old_bh) {
          item.box->border_box.h = target_border_h;
          item.box->content_box.h += target_border_h - old_bh;
        }
      }
    }
    current_positioned_ = saved_positioned;
    return total_h;
  }

  // ---- Block box layout ----
  void layout_block_box(LayoutBox* box, float cb_x, float cb_width,
                        float border_y, float cb_height, bool shrink_to_fit) {
    ComputedStyle& s = box->style;
    for (int k = 0; k < 4; ++k) {
      box->margin[k] = margin_value(s, k, cb_width);
      box->padding[k] = resolve_len(s.padding[k], cb_width, s);
      box->border[k] = resolve_len(s.border_width[k], cb_width, s);
    }
    float pad_h = box->padding[1] + box->padding[3];
    float bor_h = box->border[1] + box->border[3];
    float pad_v = box->padding[0] + box->padding[2];
    float bor_v = box->border[0] + box->border[2];

    bool is_replaced = box->type == BoxType::Replaced;
    float replaced_w = 0.0f, replaced_h = 0.0f;
    if (is_replaced) {
      replaced_intrinsic_size(box, &replaced_w, &replaced_h);
      set_replaced_label(box);
    }

    float content_w = 0.0f;
    bool width_auto = s.width.is_auto();
    bool shrink = shrink_to_fit || box->type == BoxType::InlineBlock ||
                  is_replaced || box->type == BoxType::Table;
    if (!width_auto) {
      float w = s.width.resolve(cb_width, s.font_size, root_font_size_, vp_w_,
                                vp_h_);
      if (s.box_sizing == BoxSizing::BorderBox)
        content_w = std::max(0.0f, w - pad_h - bor_h);
      else
        content_w = std::max(0.0f, w);
      bool auto_l = s.margin[3].is_auto();
      bool auto_r = s.margin[1].is_auto();
      if (auto_l || auto_r) {
        float leftover = cb_width - (content_w + pad_h + bor_h) -
                         box->margin[1] - box->margin[3];
        if (leftover > 0.0f) {
          if (auto_l && auto_r) {
            box->margin[3] = leftover * 0.5f;
            box->margin[1] = leftover * 0.5f;
          } else if (auto_l) {
            box->margin[3] = leftover;
          } else {
            box->margin[1] = leftover;
          }
        }
      }
    } else if (is_replaced) {
      content_w = replaced_w;
      if (box->image && !s.height.is_auto()) {
        float h = resolve_len(s.height, cb_height, s);
        if (s.box_sizing == BoxSizing::BorderBox) h -= pad_v + bor_v;
        content_w = std::max(0.0f, h) * box->image->width / box->image->height;
      }
    } else if (shrink) {
      float max_border = std::max(0.0f, cb_width - box->margin[1] - box->margin[3]);
      float border_w = std::min(intrinsic_border_width(box), max_border);
      content_w = std::max(0.0f, border_w - pad_h - bor_h);
    } else {
      content_w = std::max(
          0.0f, cb_width - box->margin[1] - box->margin[3] - pad_h - bor_h);
    }

    // min/max-width
    {
      float minw = 0.0f;
      float maxw = FLT_MAX;
      if (!s.min_width.is_auto())
        minw = s.min_width.resolve(cb_width, s.font_size, root_font_size_,
                                   vp_w_, vp_h_);
      if (!s.max_width.is_auto())
        maxw = s.max_width.resolve(cb_width, s.font_size, root_font_size_,
                                   vp_w_, vp_h_);
      if (s.box_sizing == BoxSizing::BorderBox) {
        minw = std::max(0.0f, minw - pad_h - bor_h);
        if (maxw != FLT_MAX) maxw = std::max(0.0f, maxw - pad_h - bor_h);
      }
      if (content_w < minw) content_w = minw;
      if (content_w > maxw) content_w = maxw;
    }

    float x = cb_x + box->margin[3];
    box->border_box = {x, border_y, content_w + pad_h + bor_h, 0.0f};
    box->content_box = {x + box->border[3] + box->padding[3],
                        border_y + box->border[0] + box->padding[0],
                        content_w, 0.0f};

    float auto_content_h = 0.0f;
    if (is_replaced) {
      auto_content_h = replaced_h;
      if (box->image && content_w != replaced_w)
        auto_content_h = content_w * box->image->height / box->image->width;
    } else if (box->type == BoxType::Flex || s.display == Display::Flex ||
               s.display == Display::InlineFlex) {
      auto_content_h = layout_flex(box);
    } else if (box->type == BoxType::Grid || s.display == Display::Grid ||
               s.display == Display::InlineGrid) {
      auto_content_h = layout_grid(box);
    } else if (box->type == BoxType::Table) {
      auto_content_h = layout_table(box);
    } else if (box->type == BoxType::TableRowGroup ||
               box->type == BoxType::TableRow) {
      auto_content_h = 0.0f;
    } else {
      bool has_block_children = false;
      for (const auto& child : box->children) {
        if (is_block_level_box(child.get())) {
          has_block_children = true;
          break;
        }
      }
      if (!box->children.empty() && has_block_children) {
        auto_content_h = layout_block_children(box);
      } else if (!box->children.empty()) {
        auto_content_h = layout_inline_content(box);
      }
    }

    float content_h = auto_content_h;
    if (!s.height.is_auto()) {
      float h = s.height.resolve(cb_height, s.font_size, root_font_size_,
                                 vp_w_, vp_h_);
      if (s.box_sizing == BoxSizing::BorderBox)
        content_h = std::max(0.0f, h - pad_v - bor_v);
      else
        content_h = std::max(0.0f, h);
    }
    {
      float minh = 0.0f;
      float maxh = FLT_MAX;
      if (!s.min_height.is_auto())
        minh = s.min_height.resolve(cb_height, s.font_size, root_font_size_,
                                    vp_w_, vp_h_);
      if (!s.max_height.is_auto())
        maxh = s.max_height.resolve(cb_height, s.font_size, root_font_size_,
                                    vp_w_, vp_h_);
      if (s.box_sizing == BoxSizing::BorderBox) {
        minh = std::max(0.0f, minh - pad_v - bor_v);
        if (maxh != FLT_MAX) maxh = std::max(0.0f, maxh - pad_v - bor_v);
      }
      if (content_h < minh) content_h = minh;
      if (content_h > maxh) content_h = maxh;
    }
    // ApplyQuirksBodyMinHeightSizing (0x1802E76D8): in quirks mode the body
    // content box is at least the viewport height minus its vertical margins,
    // borders and padding.
    if (quirks_ && box->node != nullptr && box->node->is_element() &&
        box->node->ns == Namespace::HTML &&
        box->node->tag_name == u"body") {
      const float edges = box->margin[0] + box->margin[2] +
                          box->border[0] + box->border[2] +
                          box->padding[0] + box->padding[2];
      const float wanted = vp_h_ - edges;
      if (wanted > 0.0f && content_h < wanted) content_h = wanted;
    }
    box->content_box.h = content_h;
    box->border_box.h = content_h + pad_v + bor_v;
  }

  // ---- Absolute / fixed positioning ----
  void layout_absolute_boxes() {
    for (std::size_t i = 0; i < abs_items_.size(); ++i) {
      AbsItem item = abs_items_[i];
      LayoutBox* box = item.box;
      ComputedStyle& s = box->style;
      float cb_x = 0.0f, cb_y = 0.0f, cb_w = vp_w_, cb_h = vp_h_;
      if (item.containing_block != nullptr) {
        LayoutBox* cb = item.containing_block;
        cb_x = cb->border_box.x + cb->border[3];
        cb_y = cb->border_box.y + cb->border[0];
        cb_w = cb->content_box.w + cb->padding[3] + cb->padding[1];
        cb_h = cb->content_box.h + cb->padding[0] + cb->padding[2];
        if (cb_w <= 0.0f) cb_w = cb->border_box.w;
        if (cb_h <= 0.0f) cb_h = cb->border_box.h;
      }
      float ml = margin_value(s, 3, cb_w);
      float mr = margin_value(s, 1, cb_w);
      bool left_auto = s.left.is_auto();
      bool right_auto = s.right.is_auto();
      bool top_auto = s.top.is_auto();
      bool bottom_auto = s.bottom.is_auto();
      float left = left_auto ? 0.0f : resolve_len(s.left, cb_w, s);
      float right = right_auto ? 0.0f : resolve_len(s.right, cb_w, s);
      float top = top_auto ? 0.0f : resolve_len(s.top, cb_h, s);
      float bottom = bottom_auto ? 0.0f : resolve_len(s.bottom, cb_h, s);

      if (s.width.is_auto() && !left_auto && !right_auto) {
        float pl = resolve_len(s.padding[3], cb_w, s);
        float pr = resolve_len(s.padding[1], cb_w, s);
        float bl = resolve_len(s.border_width[3], cb_w, s);
        float br = resolve_len(s.border_width[1], cb_w, s);
        float border_w = std::max(0.0f, cb_w - left - right - ml - mr);
        float content_w = std::max(0.0f, border_w - pl - pr - bl - br);
        s.width = Length::px(content_w);
        s.box_sizing = BoxSizing::ContentBox;
      }
      if (s.height.is_auto() && !top_auto && !bottom_auto) {
        float pt = resolve_len(s.padding[0], cb_w, s);
        float pb = resolve_len(s.padding[2], cb_w, s);
        float bt = resolve_len(s.border_width[0], cb_w, s);
        float bb = resolve_len(s.border_width[2], cb_w, s);
        float mt = margin_value(s, 0, cb_w);
        float mb = margin_value(s, 2, cb_w);
        float border_h = std::max(0.0f, cb_h - top - bottom - mt - mb);
        float content_h = std::max(0.0f, border_h - pt - pb - bt - bb);
        s.height = Length::px(content_h);
        s.box_sizing = BoxSizing::ContentBox;
      }

      layout_block_box(box, 0.0f, cb_w, 0.0f, cb_h, true);

      float border_x;
      if (!left_auto)
        border_x = cb_x + left + ml;
      else if (!right_auto)
        border_x = cb_x + cb_w - right - mr - box->border_box.w;
      else
        border_x = item.static_x + ml;
      float border_y;
      if (!top_auto)
        border_y = cb_y + top + box->margin[0];
      else if (!bottom_auto)
        border_y = cb_y + cb_h - bottom - box->margin[2] - box->border_box.h;
      else
        border_y = item.static_y + box->margin[0];
      shift_box(box, border_x - box->border_box.x,
                border_y - box->border_box.y);
    }
  }

  LayoutResult layout(Node* document, const StyleEngine& styles,
                      const Viewport& viewport) {
    styles_ = &styles;
    vp_w_ = viewport.width;
    vp_h_ = viewport.height;
    quirks_ = viewport.quirks;
    root_font_size_ = 16.0f;
    current_positioned_ = nullptr;
    abs_items_.clear();
    LayoutResult result;
    if (document == nullptr) return result;
    Node* html = document->document_element();
    if (html == nullptr) return result;
    const ComputedStyle* html_style = styles.style_for(html);
    if (html_style == nullptr) return result;
    auto root = build_box(html, *html_style);
    if (!root) return result;
    root_font_size_ = root->style.font_size;
    layout_block_box(root.get(), 0.0f, viewport.width, 0.0f, viewport.height,
                     false);
    layout_absolute_boxes();
    result.content_width = viewport.width;
    // Scrollable overflow: out-of-flow descendants can extend below the root
    // box, and full-page rendering must include them.
    float bottom = root->border_box.bottom();
    auto visit = [&](const LayoutBox& box, auto&& self) -> void {
      bottom = std::max(bottom, box.border_box.bottom());
      for (const auto& child : box.children) self(*child, self);
    };
    visit(*root, visit);
    result.content_height = bottom;
    result.root = std::move(root);
    return result;
  }
};

LayoutEngine::LayoutEngine() : impl_(std::make_unique<Impl>()) {}
LayoutEngine::~LayoutEngine() = default;
LayoutEngine::LayoutEngine(LayoutEngine&&) noexcept = default;
LayoutEngine& LayoutEngine::operator=(LayoutEngine&&) noexcept = default;

LayoutResult LayoutEngine::layout(Node* document, const StyleEngine& styles,
                                  const Viewport& viewport, const LayoutImages& images) {
  impl_->images_ = &images;
  auto result = impl_->layout(document, styles, viewport);
  impl_->images_ = nullptr;
  return result;
}

u16string dump_layout(const LayoutBox& box, int depth) {
  u16string out;
  for (int i = 0; i < depth; ++i) out += u"  ";
  out += u"<";
  out += ascii_u16(box_type_name(box.type));
  if (box.node != nullptr && box.node->is_element()) {
    out += u" ";
    out += box.node->tag_name;
  } else if (box.node != nullptr && box.node->is_text()) {
    out += u" #text";
  }
  out += u"> border=(" + fmt_float(box.border_box.x) + u"," +
         fmt_float(box.border_box.y) + u" " + fmt_float(box.border_box.w) +
         u"x" + fmt_float(box.border_box.h) + u") content=(" +
         fmt_float(box.content_box.x) + u"," + fmt_float(box.content_box.y) +
         u" " + fmt_float(box.content_box.w) + u"x" +
         fmt_float(box.content_box.h) + u") margin=(" +
         fmt_float(box.margin[0]) + u"," + fmt_float(box.margin[1]) + u"," +
         fmt_float(box.margin[2]) + u"," + fmt_float(box.margin[3]) + u")\n";
  if (!box.replaced_label.empty()) {
    for (int i = 0; i < depth + 1; ++i) out += u"  ";
    out += u"label=\"" + box.replaced_label + u"\"\n";
  }
  for (const LineBox& line : box.lines) {
    for (int i = 0; i < depth + 1; ++i) out += u"  ";
    out += u"line y=" + fmt_float(line.y) + u" h=" + fmt_float(line.height) +
           u" x=" + fmt_float(line.x) + u" w=" + fmt_float(line.width) +
           u" baseline=" + fmt_float(line.baseline) + u"\n";
    for (const LineFragment& f : line.fragments) {
      for (int i = 0; i < depth + 2; ++i) out += u"  ";
      if (f.kind == LineFragment::Kind::Text) {
        out += u"text \"" + f.text + u"\" x=" + fmt_float(f.x) +
               u" w=" + fmt_float(f.width) + u" baseline=" +
               fmt_float(f.baseline) + u"\n";
      } else {
        out += u"inline-box x=" + fmt_float(f.x) + u" w=" + fmt_float(f.width) +
               u" h=" + fmt_float(f.height) + u"\n";
      }
    }
  }
  for (const auto& child : box.children) {
    out += dump_layout(*child, depth + 1);
  }
  return out;
}

}  // namespace edgehtml
