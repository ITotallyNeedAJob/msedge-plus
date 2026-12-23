// SPDX-License-Identifier: MIT
//
// Box tree construction and layout engine for the reconstructed EdgeHTML
// rendering pipeline: block formatting, inline formatting with line breaking,
// inline-block/replaced elements, tables, flex containers, floats and
// absolute/fixed positioning.
#pragma once

#include <memory>
#include <string>
#include <unordered_map>

#include "edgehtml/image.h"
#include <vector>

#include "edgehtml/dom.h"
#include "edgehtml/style.h"
#include "edgehtml/types.h"

namespace edgehtml {

struct Rect {
  float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
  float right() const { return x + w; }
  float bottom() const { return y + h; }
};

// CRect: the Win32-style integer rectangle {left, top, right, bottom} the
// EdgeHTML rectangle helpers operate on.
struct IntRect {
  int left = 0, top = 0, right = 0, bottom = 0;
};

// CRect::SafeAddOffsets (0x180066350): left += offsets.left,
// top += offsets.top, right -= offsets.right, bottom -= offsets.bottom; when
// the result is empty or inverted (left >= right or top >= bottom) the right
// and bottom are zeroed.
void safe_add_offsets(IntRect* rect, const IntRect& offsets);

// A Win32 POINT.
struct IntPoint {
  int x = 0, y = 0;
};

// CRect::IsClear (0x180065458): true only when all four edges are zero.
bool is_clear(const IntRect& rect);

// CRect::FastIntersects (0x18006B0C0): left < other.right,
// top < other.bottom, right > other.left and bottom > other.top (a strict
// overlap; touching edges do not intersect).
bool fast_intersects(const IntRect& rect, const IntRect& other);

// CRect::Contains (0x180127D3C): left <= point.x < right and
// top <= point.y < bottom.
bool contains(const IntRect& rect, const IntPoint& point);

// CRect::ExtendTo (0x18012D43C): includes the point - left/top shrink to it,
// right/bottom grow to it.
void extend_to(IntRect* rect, const IntPoint& point);

// CRect::IsRectStraight (0x18019FD10): left <= right and top <= bottom.
bool is_rect_straight(const IntRect& rect);

// CRect::Size (0x180209554): the height (bottom - top) when `vertical` is
// non-zero, otherwise the width (right - left), as an unsigned value.
unsigned rect_size(const IntRect& rect, int vertical);

// CRect::ClipTo (0x18023514C): when both rects are non-empty (strictly) and
// they overlap, the rect is clamped to the other (left/top raised to it,
// right/bottom lowered to it) and true is returned; otherwise the rect is
// unchanged and false is returned.
bool clip_to(IntRect* rect, const IntRect& clip);

// CRect::IntersectRectFast (0x180126C50): clamps the rect to the other on every
// edge; true when the result is non-empty (top < bottom and left < right),
// otherwise the whole rect is zeroed and false returned.
bool intersect_rect_fast(IntRect* rect, const IntRect& other);

// CRect::FastContains (0x180223D10): other.left >= left, other.top >= top,
// other.right <= right and other.bottom <= bottom.
bool fast_contains(const IntRect& rect, const IntRect& other);

// CRect::Area (0x1803B0514): width times height, or 0 when either is not
// positive (the product wraps as 32-bit unsigned).
unsigned rect_area(const IntRect& rect);

// CRect::IsRectEmpty (0x1803B5ED0): left >= right or top >= bottom.
bool is_rect_empty(const IntRect& rect);

// CRect::IsNear (0x1803AF400): every edge's absolute difference from the
// other's is within the tolerance - x edges by `x_tolerance`, y edges by
// `y_tolerance`.
bool is_near(const IntRect& rect, const IntRect& other, int x_tolerance,
             int y_tolerance);

// CRect::SetMaxSize (0x180870930): when the width exceeds cx the right edge is
// set to left + cx, and when the height exceeds cy the bottom is top + cy.
void set_max_size(IntRect* rect, int cx, int cy);

// CRect::CanContain (0x180AD21B0): the other's width and height are at most
// this rect's.
bool can_contain(const IntRect& rect, const IntRect& other);

// CRect::StraightenRect (0x18052A140): swaps left/right when left > right and
// top/bottom when top > bottom.
void straighten_rect(IntRect* rect);

// CRect::RestrictRange (0x18004EF68): clamps every edge to [-0x40000000,
// 0x3FFFFFFF].
void restrict_range(IntRect* rect);

// CRect::InflateRectRestrictRange (0x180CCB7AC): left -= dx, top -= dy,
// right += dx, bottom += dy, every edge clamped like RestrictRange (the
// 64-bit sums are clamped).
void inflate_rect_restrict_range(IntRect* rect, int dx, int dy);

// CRect::OffsetRectRestrictRange (0x180CCBEEC): every edge moved by dx (x
// edges) or dy (y edges) and clamped like RestrictRange.
void offset_rect_restrict_range(IntRect* rect, int dx, int dy);

// CRect::IntersectRect (0x1803B5560): the rect becomes the intersection
// (left/top raised to the other's, right/bottom lowered); when it is empty
// (right <= left or bottom <= top) the whole rect is zeroed and false is
// returned. (SSE in the DLL; the semantics were established by replaying the
// intrinsic sequence.)
bool intersect_rect(IntRect* rect, const IntRect& other);

// CRect::Union (0x180A5D89C): the rect becomes the bounding box of both
// (left/top lowered, right/bottom raised).
void union_rect(IntRect* rect, const IntRect& other);

// CRect::CalcScrollDelta (0x1802AD468): computes the scroll delta for both
// axes from the visible rect, the scrolled range and the two SCROLLPIN
// values. Only the low 3 bits of each pin and the 0x20/0x100 flags are read
// (the pin enum's names are not recovered). Returns true when either delta is
// non-zero; `delta` is the CSize (x = cx, y = cy).
bool calc_scroll_delta(const IntRect& rect, const IntRect& range,
                       IntPoint* delta, int pin_x, int pin_y);

// CRect::CalculateSubtractionRectangles (0x180516060): writes to `out` (room
// for four) the parts of `rect` not covered by its intersection with `other`
// - the top strip, the left strip, the right strip and the bottom strip, each
// only when the intersection is strictly inside that edge - and returns the
// count. With no intersection the whole rect is written once (count 1); when
// the intersection covers the rect nothing is written (count 0).
int calculate_subtraction_rectangles(const IntRect& rect,
                                     const IntRect& other, IntRect* out);

enum class BoxType {
  Block,
  Inline,
  InlineBlock,
  Text,
  Table,
  TableRowGroup,
  TableRow,
  TableCell,
  Flex,
  Grid,
  ListItem,
  Replaced,
};

const char* box_type_name(BoxType type);

struct LayoutBox;

struct LineFragment {
  enum class Kind { Text, Box } kind = Kind::Text;
  float x = 0.0f;
  float y = 0.0f;
  float width = 0.0f;
  float height = 0.0f;
  float baseline = 0.0f;
  u16string text;
  const Node* node = nullptr;
  const ComputedStyle* style = nullptr;
  LayoutBox* box = nullptr;
};

struct LineBox {
  float x = 0.0f, y = 0.0f, width = 0.0f, height = 0.0f, baseline = 0.0f;
  std::vector<LineFragment> fragments;
};

using LayoutImages = std::unordered_map<const Node*, std::shared_ptr<const DecodedImage>>;

struct LayoutBox {
  std::shared_ptr<const DecodedImage> image;
  // CSS background image for this element (painted behind content).
  std::shared_ptr<const DecodedImage> background_image;
  const Node* node = nullptr;
  BoxType type = BoxType::Block;
  ComputedStyle style;

  // Border box and content box in absolute page coordinates.
  Rect border_box;
  Rect content_box;

  float margin[4] = {0.0f, 0.0f, 0.0f, 0.0f};  // top right bottom left (px)
  float border[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  float padding[4] = {0.0f, 0.0f, 0.0f, 0.0f};

  std::vector<std::unique_ptr<LayoutBox>> children;

  u16string text;            // Text boxes
  std::vector<LineBox> lines;  // inline formatting context lines
  u16string replaced_label;  // Replaced boxes (img/input/button/select/textarea)
  u16string marker_text;     // list marker text (bullet or "1.")
  bool has_marker = false;

  bool out_of_flow = false;
  bool is_absolute = false;
  bool painted_in_line = false;
};

struct Viewport {
  float width = 1024.0f;
  float height = 768.0f;
  // Quirks-mode documents get EdgeHTML's body min-height sizing.
  bool quirks = false;
};

struct LayoutResult {
  std::unique_ptr<LayoutBox> root;
  float content_width = 0.0f;
  float content_height = 0.0f;
};

class LayoutEngine {
 public:
  LayoutEngine();
  ~LayoutEngine();
  LayoutEngine(LayoutEngine&&) noexcept;
  LayoutEngine& operator=(LayoutEngine&&) noexcept;

  LayoutResult layout(Node* document, const StyleEngine& styles,
                      const Viewport& viewport, const LayoutImages& images = {});

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// Human-readable layout dump for CLI diagnostics.
u16string dump_layout(const LayoutBox& box, int depth = 0);

}  // namespace edgehtml
