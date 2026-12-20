// SPDX-License-Identifier: MIT
//
// Computed style representation and CSS cascade for the reconstructed
// EdgeHTML layout pipeline. Applies the UA stylesheet, author stylesheets
// (with @media/@supports filtering), inline style attributes, selector
// specificity, !important and inheritance, and expands the common CSS
// shorthands into computed values used by layout/painting.
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "edgehtml/color_value.h"
#include "edgehtml/css_parser.h"
#include "edgehtml/dom.h"
#include "edgehtml/font.h"
#include "edgehtml/types.h"

namespace edgehtml {

struct Length {
  enum class Unit {
    Auto,
    Px,
    Em,
    Rem,
    Percent,
    Pt,
    Pc,
    In,
    Cm,
    Mm,
    Q,
    Ex,
    Ch,
    Vw,
    Vh,
    Vmin,
    Vmax,
    Number,
  };
  // One component of a calc() result. EdgeHTML keeps a per-unit stack group
  // (MergeCalcStackGroups 0x18041FA3C sorts and sums the entries), so a Length
  // can hold any number of unit components, not just one extra.
  struct Component {
    Unit unit = Unit::Auto;
    float value = 0.0f;
  };
  Length() = default;
  Length(float v, Unit u) : value(v), unit(u) {}
  float value = 0.0f;
  Unit unit = Unit::Auto;
  // Additional components beyond the primary unit, including percentages
  // (a Component with Unit::Percent). calc(100% - 20px) is value -20px plus
  // a 100% component.
  std::vector<Component> extra_terms;

  static Length auto_length() { return Length{0.0f, Unit::Auto}; }
  static Length px(float v) { return Length{v, Unit::Px}; }
  static Length percent(float v) { return Length{v, Unit::Percent}; }
  static Length em(float v) { return Length{v, Unit::Em}; }
  static Length number(float v) { return Length{v, Unit::Number}; }

  bool is_auto() const { return unit == Unit::Auto; }
  bool is_percent() const { return unit == Unit::Percent; }
  bool has_percent() const {
    if (unit == Unit::Percent) return true;
    for (const Component& term : extra_terms) {
      if (term.unit == Unit::Percent) return true;
    }
    return false;
  }
  // Sum of the percentage components (the primary unit included).
  float percent_value() const {
    float total = unit == Unit::Percent ? value : 0.0f;
    for (const Component& term : extra_terms) {
      if (term.unit == Unit::Percent) total += term.value;
    }
    return total;
  }
  // Largest additional component; used to prove a calc() result is negative.
  float max_extra_value() const {
    float maximum = 0.0f;
    for (const Component& term : extra_terms) {
      if (term.value > maximum) maximum = term.value;
    }
    return maximum;
  }
  bool is_number() const { return unit == Unit::Number; }
  bool is_fixed() const { return unit == Unit::Px; }

  float resolve(float basis, float font_size, float root_font_size,
                float viewport_width, float viewport_height) const;
  // resolve() for the primary unit only, without the percent component.
  float resolve_without_percent(float basis, float font_size,
                                float root_font_size, float viewport_width,
                                float viewport_height) const;
  u16string to_string() const;
};

struct Color {
  float r = 0.0f, g = 0.0f, b = 0.0f, a = 0.0f;  // channels 0..1
  bool valid = false;

  static Color from_rgba(float r, float g, float b, float a = 1.0f);
  static Color black() { return from_rgba(0.0f, 0.0f, 0.0f, 1.0f); }
  static Color transparent() { return from_rgba(0.0f, 0.0f, 0.0f, 0.0f); }
  std::uint32_t argb() const;
};

enum class Display {
  None,
  Block,
  Inline,
  InlineBlock,
  ListItem,
  Table,
  TableRow,
  TableCell,
  TableRowGroup,
  Flex,
  InlineFlex,
  Grid,
  InlineGrid,
};

enum class Position { Static, Relative, Absolute, Fixed };
enum class TextAlign { Left, Center, Right, Justify };
enum class WhiteSpace { Normal, NoWrap, Pre, PreWrap, PreLine };
enum class BorderStyle { None, Hidden, Solid, Dashed, Dotted, Double };
enum class Visibility { Visible, Hidden };
enum class BoxSizing { ContentBox, BorderBox };
enum class FlexDirection { Row, Column };
enum class Overflow { Visible, Hidden, Scroll, Auto };
enum class FloatMode { None, Left, Right };
enum class ClearMode { None, Left, Right, Both };
enum class ListStyleType { Disc, Circle, Square, Decimal, None };
enum class FontStyle { Normal, Italic, Oblique };
enum class VerticalAlign { Baseline, Top, Middle, Bottom };
enum class BackgroundSize { Auto, Cover, Contain, Explicit };

// One track of a grid-template-* list. `Fixed` covers lengths and percentages,
// `Fr` is the flexible fraction unit, and `Auto` is content-sized.
struct GridTrack {
  enum class Kind { Auto, Fixed, Fr };
  Kind kind = Kind::Auto;
  Length size;
  float fr = 1.0f;
};

// A grid-column/grid-row placement. Zero means auto. Positive lines count from
// the start (1-based), negative lines from the end (-1 is the last line), and
// `span` counts tracks when an explicit span was given. Names refer to lines
// declared with `[name]` in grid-template-*.
struct GridPlacement {
  int start = 0;
  int end = 0;
  int span = 0;
  u16string start_name;
  u16string end_name;
};

struct ComputedStyle {
  Display display = Display::Inline;
  Position position = Position::Static;
  Length top, right, bottom, left;
  Length width, height, min_width, max_width, min_height, max_height;
  // CSS initial margins/padding are 0 (not auto).
  Length margin[4] = {Length{0.0f, Length::Unit::Px},
                      Length{0.0f, Length::Unit::Px},
                      Length{0.0f, Length::Unit::Px},
                      Length{0.0f, Length::Unit::Px}};
  Length padding[4] = {Length{0.0f, Length::Unit::Px},
                       Length{0.0f, Length::Unit::Px},
                       Length{0.0f, Length::Unit::Px},
                       Length{0.0f, Length::Unit::Px}};
  Length border_width[4];
  BorderStyle border_style[4] = {BorderStyle::None, BorderStyle::None,
                                 BorderStyle::None, BorderStyle::None};
  Color border_color[4];
  Color color = Color::black();
  Color background_color = Color::transparent();
  // CSS background image layer (first layer only). The URL is kept as written
  // and resolved against the document base when resources are collected.
  u16string background_image_url;
  bool background_repeat_x = true;
  bool background_repeat_y = true;
  // Position offsets: percentages resolve against (area - image) per CSS.
  Length background_position_x = Length::percent(0.0f);
  Length background_position_y = Length::percent(0.0f);
  BackgroundSize background_size = BackgroundSize::Auto;
  Length background_size_width = Length::auto_length();
  Length background_size_height = Length::auto_length();
  float font_size = 16.0f;  // computed px
  Length line_height_spec;  // Number = multiplier, otherwise length
  bool line_height_normal = true;
  float line_height = 0.0f;  // computed px (0 when normal until resolved)
  int font_weight = 400;
  FontStyle font_style = FontStyle::Normal;
  u16string font_family;
  TextAlign text_align = TextAlign::Left;
  bool text_decoration_underline = false;
  bool text_decoration_line_through = false;
  WhiteSpace white_space = WhiteSpace::Normal;
  Length text_indent;
  VerticalAlign vertical_align = VerticalAlign::Baseline;
  Overflow overflow = Overflow::Visible;
  Visibility visibility = Visibility::Visible;
  float opacity = 1.0f;
  BoxSizing box_sizing = BoxSizing::ContentBox;
  FlexDirection flex_direction = FlexDirection::Row;
  bool flex_wrap = false;
  float flex_grow = 0.0f;
  float flex_shrink = 1.0f;
  Length flex_basis;
  Length gap;
  // CSS Grid tracks. Placement is auto-flow row-major; explicit line/area
  // placement is not modeled.
  std::vector<GridTrack> grid_template_columns;
  std::vector<GridTrack> grid_template_rows;
  // Named lines: one entry per line (tracks + 1), each holding the names
  // declared in `[name ...]` brackets.
  std::vector<std::vector<u16string>> grid_column_line_names;
  std::vector<std::vector<u16string>> grid_row_line_names;
  // grid-template-areas cells; an empty string is a null cell.
  std::vector<std::vector<u16string>> grid_template_areas;
  u16string grid_area_name;
  Length grid_auto_rows;
  GridPlacement grid_column;
  GridPlacement grid_row;
  int justify_content = 0;  // 0 start, 1 center, 2 end, 3 space-between, 4 space-around
  int align_items = 0;      // 0 stretch, 1 start, 2 center, 3 end
  FloatMode float_mode = FloatMode::None;
  ClearMode clear = ClearMode::None;
  int z_index = 0;
  ListStyleType list_style_type = ListStyleType::Disc;
  float border_radius[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  // CSS custom properties (--*) from the cascade, inherited by descendants.
  // Later entries win, matching cascade order.
  std::vector<std::pair<u16string, u16string>> custom_properties;

  bool is_bold() const { return font_weight >= 600; }
  bool is_italic() const {
    return font_style == FontStyle::Italic || font_style == FontStyle::Oblique;
  }
  FontSpec font() const { return {font_family, font_size, font_weight, is_italic()}; }
  float resolved_line_height() const {
    return line_height > 0.0f ? line_height : font_size * 1.2f;
  }
  bool is_block_level() const {
    return display == Display::Block || display == Display::ListItem ||
           display == Display::Flex || display == Display::Grid ||
           display == Display::Table ||
           display == Display::TableRow || display == Display::TableCell ||
           display == Display::TableRowGroup;
  }
};

class ContentSecurityPolicy;

struct StyleContext {
  float viewport_width = 1024.0f;
  float viewport_height = 768.0f;
  bool print = false;
  float root_font_size = 16.0f;
  // Optional policy gating inline style="" attributes.
  const ContentSecurityPolicy* csp = nullptr;
};

class StyleEngine {
 public:
  explicit StyleEngine(const StyleContext& context = StyleContext());

  void set_context(const StyleContext& context) { context_ = context; }
  const StyleContext& context() const { return context_; }

  void add_stylesheet(const CssStylesheet& sheet) { sheets_.push_back(sheet); }
  void add_stylesheet_text(u16string_view css) {
    sheets_.push_back(parse_stylesheet(css));
  }

  // Computes styles for every element in the document subtree. The root
  // element starts with the initial style plus inherited defaults.
  void compute(Node* document);

  const ComputedStyle* style_for(const Node* node) const;
  const std::unordered_map<const Node*, ComputedStyle>& computed_styles() const {
    return styles_;
  }

  // Flattens a stylesheet into the style rules active under `media`
  // (evaluating @media and @supports blocks).
  static std::vector<CssStyleRule> flatten_rules(const CssStylesheet& sheet,
                                                 const MediaContext& media);

  // UA stylesheet used as the lowest cascade origin.
  static const CssStylesheet& user_agent_stylesheet();

 private:
  StyleContext context_;
  std::vector<CssStylesheet> sheets_;
  std::unordered_map<const Node*, ComputedStyle> styles_;
};

}  // namespace edgehtml
