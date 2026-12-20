// SPDX-License-Identifier: MIT
//
// Computed style cascade: UA stylesheet, author stylesheets, inline styles,
// selector specificity, !important, inheritance, shorthand expansion and
// length/color value resolution.
#include "edgehtml/style.h"

#include "edgehtml/csp.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace edgehtml {
namespace {

constexpr float kPi = 3.14159265358979323846f;

char16_t lower_char(char16_t c) {
  return (c >= u'A' && c <= u'Z') ? static_cast<char16_t>(c + 32) : c;
}

u16string lower_u16(u16string_view s) {
  u16string out;
  out.reserve(s.size());
  for (char16_t c : s) out.push_back(lower_char(c));
  return out;
}

bool ieq(u16string_view a, const char16_t* b) {
  std::size_t n = 0;
  while (b[n] != 0) ++n;
  if (a.size() != n) return false;
  for (std::size_t i = 0; i < n; ++i) {
    if (lower_char(a[i]) != lower_char(b[i])) return false;
  }
  return true;
}

float clampf(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}

using SigTokens = std::vector<const CssToken*>;

SigTokens significant_tokens(const std::vector<CssToken>& value) {
  SigTokens out;
  for (const CssToken& t : value) {
    if (t.type == CssTokenType::Whitespace ||
        t.type == CssTokenType::EndOfFile) {
      continue;
    }
    out.push_back(&t);
  }
  return out;
}

bool parse_calc_at(const SigTokens& toks, std::size_t& i, Length* out);

bool parse_length_at(const SigTokens& toks, std::size_t& i, Length* out,
                     bool allow_auto, bool allow_percent = true,
                     bool allow_negative = true, bool border_keywords = false) {
  if (i >= toks.size()) return false;
  // calc() / -webkit-calc(): Css3Calc::Create (0x18080B6EC) and the
  // CssCalcExpressionHelpers grammar (0x1804200FC).
  if (toks[i]->type == CssTokenType::Function) {
    const u16string calc_name = lower_u16(toks[i]->string);
    if (calc_name == u"calc" || calc_name == u"-webkit-calc") {
      Length result;
      if (!parse_calc_at(toks, i, &result)) return false;
      if (result.unit == Length::Unit::Number) {
        if (result.value != 0.0f) return false;
        result = Length::px(0.0f);
      }
      if (!allow_percent && result.has_percent()) return false;
      // With a percentage component the sign depends on the basis, so only a
      // definitely negative result is rejected.
      if (!allow_negative && result.value < 0.0f &&
          result.max_extra_value() <= 0.0f && !result.has_percent())
        return false;
      *out = result;
      return true;
    }
  }
  std::size_t start = i;
  int sign = 1;
  if (toks[i]->type == CssTokenType::Minus) {
    sign = -1;
    ++i;
  } else if (toks[i]->type == CssTokenType::Plus) {
    ++i;
  }
  if (i >= toks.size()) {
    i = start;
    return false;
  }
  const CssToken* t = toks[i];
  if (t->type == CssTokenType::Number) {
    double v = t->get_numeric_double() * sign;
    if (v != 0.0) {
      i = start;
      return false;
    }
    *out = Length::px(0.0f);
    ++i;
    return true;
  }
  if (t->type == CssTokenType::Percentage) {
    if (!allow_percent) {
      i = start;
      return false;
    }
    double v = t->get_numeric_double() * sign;
    if (!allow_negative && v < 0) {
      i = start;
      return false;
    }
    *out = Length::percent(static_cast<float>(v));
    ++i;
    return true;
  }
  if (t->type == CssTokenType::Dimension) {
    u16string unit = lower_u16(t->string);
    double v = t->get_numeric_double() * sign;
    if (!allow_negative && v < 0) {
      i = start;
      return false;
    }
    Length result;
    if (unit == u"px") result = Length::px(static_cast<float>(v));
    else if (unit == u"em") result = Length{static_cast<float>(v), Length::Unit::Em};
    else if (unit == u"rem") result = Length{static_cast<float>(v), Length::Unit::Rem};
    else if (unit == u"pt") result = Length{static_cast<float>(v), Length::Unit::Pt};
    else if (unit == u"pc") result = Length{static_cast<float>(v), Length::Unit::Pc};
    else if (unit == u"in") result = Length{static_cast<float>(v), Length::Unit::In};
    else if (unit == u"cm") result = Length{static_cast<float>(v), Length::Unit::Cm};
    else if (unit == u"mm") result = Length{static_cast<float>(v), Length::Unit::Mm};
    else if (unit == u"q") result = Length{static_cast<float>(v), Length::Unit::Q};
    else if (unit == u"ex") result = Length{static_cast<float>(v), Length::Unit::Ex};
    else if (unit == u"ch") result = Length{static_cast<float>(v), Length::Unit::Ch};
    else if (unit == u"vw") result = Length{static_cast<float>(v), Length::Unit::Vw};
    else if (unit == u"vh") result = Length{static_cast<float>(v), Length::Unit::Vh};
    else if (unit == u"vmin") result = Length{static_cast<float>(v), Length::Unit::Vmin};
    else if (unit == u"vmax") result = Length{static_cast<float>(v), Length::Unit::Vmax};
    else {
      i = start;
      return false;
    }
    *out = result;
    ++i;
    return true;
  }
  if (t->type == CssTokenType::Ident) {
    if (sign != 1) {
      i = start;
      return false;
    }
    u16string kw = lower_u16(t->string);
    if (allow_auto && kw == u"auto") {
      *out = Length::auto_length();
      ++i;
      return true;
    }
    if (border_keywords) {
      if (kw == u"thin") { *out = Length::px(1.0f); ++i; return true; }
      if (kw == u"medium") { *out = Length::px(3.0f); ++i; return true; }
      if (kw == u"thick") { *out = Length::px(5.0f); ++i; return true; }
    }
  }
  i = start;
  return false;
}

// calc() expression evaluator. Recovered precedence from
// CssCalcExpressionHelpers::HandleOp (0x180420524): '(' = 1, '+' = 2, '-' = 3,
// '*' = 4, '/' = 5, 'mod' = 6, left-associative, popped while the stack top is
// >= the new operator (never popping '('). EdgeHTML keeps each operand as a
// stack group of per-unit entries (MergeCalcStackGroups 0x18041FA3C sorts and
// sums them); Length carries one primary unit, one extra unit and a percentage
// component, so an expression with more than two absolute units is rejected.
bool parse_calc_at(const SigTokens& toks, std::size_t& i, Length* out) {
  struct Term {
    std::vector<std::pair<Length::Unit, float>> parts;  // one value per unit
    float percent = 0.0f;
    bool is_number() const {
      return parts.size() == 1 && parts[0].first == Length::Unit::Number;
    }
  };
  const auto add_part = [](Term* term, Length::Unit unit, float value) {
    for (auto& part : term->parts) {
      if (part.first == unit) {
        part.second += value;
        return true;
      }
    }
    if (unit != Length::Unit::Number) {
      // Any number of length units are allowed (per-unit stack group).
    } else if (!term->parts.empty()) {
      return false;  // a number cannot mix with a length
    }
    for (const auto& part : term->parts) {
      if (part.first == Length::Unit::Number && unit != Length::Unit::Number)
        return false;
    }
    term->parts.emplace_back(unit, value);
    return true;
  };
  const auto normalize = [](Term* term) {
    for (std::size_t k = term->parts.size(); k > 1; --k) {
      if (term->parts[k - 1].second == 0.0f)
        term->parts.erase(term->parts.begin() +
                          static_cast<std::ptrdiff_t>(k - 1));
    }
  };
  const std::size_t start = i;
  const auto operand = [&](const CssToken& t, Term* term) {
    if (t.type == CssTokenType::Number) {
      term->parts.emplace_back(Length::Unit::Number,
                               static_cast<float>(t.get_numeric_double()));
      return true;
    }
    if (t.type == CssTokenType::Percentage) {
      term->percent = static_cast<float>(t.get_numeric_double());
      return true;
    }
    if (t.type == CssTokenType::Dimension) {
      SigTokens one{&t};
      std::size_t idx = 0;
      Length value;
      if (!parse_length_at(one, idx, &value, false, true, true, false))
        return false;
      term->parts.emplace_back(value.unit, value.value);
      return true;
    }
    return false;
  };
  std::vector<int> ops;
  std::vector<Term> values;
  const auto apply = [&](int op) {
    if (values.size() < 2) return false;
    Term b = values.back();
    values.pop_back();
    Term a = values.back();
    values.pop_back();
    if (op == 3) {  // subtraction negates the right operand
      for (auto& part : b.parts) part.second = -part.second;
      b.percent = -b.percent;
      op = 2;
    }
    if (op == 2) {  // +
      Term r;
      if (a.parts.empty()) {
        r = b;
        r.percent += a.percent;
      } else if (b.parts.empty()) {
        r = a;
        r.percent += b.percent;
      } else {
        if (a.is_number() != b.is_number()) return false;
        r = a;
        for (const auto& part : b.parts) {
          if (!add_part(&r, part.first, part.second)) return false;
        }
        r.percent += b.percent;
      }
      normalize(&r);
      values.push_back(r);
      return true;
    }
    if (op == 4) {  // *
      Term r;
      if (a.is_number() && a.percent == 0.0f) {
        r = b;
        for (auto& part : r.parts) part.second *= a.parts[0].second;
        r.percent *= a.parts[0].second;
      } else if (b.is_number() && b.percent == 0.0f) {
        r = a;
        for (auto& part : r.parts) part.second *= b.parts[0].second;
        r.percent *= b.parts[0].second;
      } else {
        return false;
      }
      normalize(&r);
      values.push_back(r);
      return true;
    }
    if (op == 5 || op == 6) {
      // SimplifyBinaryOp (0x18041F8A0) for '/' and 'mod': the right operand
      // must be a number group, its float sum must be nonzero (AreCloseF
      // against 0), and ApplyScalarToCalcStackGroup (0x18041F804) applies the
      // scalar to every entry of the left group, percentages included.
      Term r;
      const bool numeric_right =
          b.is_number() && b.percent == 0.0f &&
          std::fabs(b.parts[0].second) > 1e-6f;  // AreCloseF tolerance unknown
      if (numeric_right) {
        r = a;
        for (auto& part : r.parts) {
          part.second = op == 5 ? part.second / b.parts[0].second
                                : std::fmod(part.second, b.parts[0].second);
        }
        r.percent = op == 5 ? r.percent / b.parts[0].second
                            : std::fmod(r.percent, b.parts[0].second);
      } else if (a.parts.size() == 1 && b.parts.size() == 1 &&
                 a.parts[0].first == b.parts[0].first && a.percent == 0.0f &&
                 b.percent == 0.0f && b.parts[0].second != 0.0f) {
        // Same-unit fallback: IsCalcStackGroupANumber's element types
        // (12/13) are not resolved, so this case is kept rather than
        // dropping behaviour the earlier grammar dump exercised.
        if (op == 5) {
          r.parts.emplace_back(Length::Unit::Number,
                               a.parts[0].second / b.parts[0].second);
        } else {
          r.parts.emplace_back(
              a.parts[0].first,
              std::fmod(a.parts[0].second, b.parts[0].second));
        }
      } else {
        return false;
      }
      normalize(&r);
      values.push_back(r);
      return true;
    }
    return false;
  };
  const auto push_op = [&](int op) {
    // HandleOp never pops when the new operator is '(' (op == 1).
    while (!ops.empty() && ops.back() != 1 && op != 1 && ops.back() >= op) {
      if (!apply(ops.back())) return false;
      ops.pop_back();
    }
    ops.push_back(op);
    return true;
  };

  int depth = 1;  // the opening calc(
  bool finished = false;
  bool prev_operand = false;
  for (i = start + 1; i < toks.size(); ++i) {
    const CssToken& t = *toks[i];
    switch (t.type) {
      case CssTokenType::Number:
      case CssTokenType::Percentage:
      case CssTokenType::Dimension: {
        Term value;
        if (!operand(t, &value)) return false;
        values.push_back(value);  // values go straight to the postfix stack
        prev_operand = true;
        break;
      }
      case CssTokenType::Star:
        if (!push_op(4)) return false;
        prev_operand = false;
        break;
      case CssTokenType::Slash:
        if (!push_op(5)) return false;
        prev_operand = false;
        break;
      case CssTokenType::Ident:
        if (lower_u16(t.string) != u"mod" || !push_op(6)) return false;
        prev_operand = false;
        break;
      case CssTokenType::Minus:
      case CssTokenType::Plus: {
        const int op = t.type == CssTokenType::Minus ? 3 : 2;
        if (prev_operand) {
          if (!push_op(op)) return false;
          prev_operand = false;
        } else {
          // Unary sign: the next value token carries it.
          const float sign = t.type == CssTokenType::Minus ? -1.0f : 1.0f;
          if (i + 1 >= toks.size()) return false;
          Term value;
          if (!operand(*toks[++i], &value)) return false;
          for (auto& part : value.parts) part.second *= sign;
          value.percent *= sign;
          values.push_back(value);
          prev_operand = true;
        }
        break;
      }
      case CssTokenType::LParen:
        if (!push_op(1)) return false;
        ++depth;
        prev_operand = false;
        break;
      case CssTokenType::Function: {
        const u16string name = lower_u16(t.string);
        if (name != u"calc" && name != u"-webkit-calc") return false;
        if (!push_op(1)) return false;
        ++depth;
        prev_operand = false;
        break;
      }
      case CssTokenType::RParen:
        --depth;
        if (depth == 0) {
          finished = true;
          ++i;
          break;
        }
        while (!ops.empty() && ops.back() != 1) {
          if (!apply(ops.back())) return false;
          ops.pop_back();
        }
        if (ops.empty()) return false;
        ops.pop_back();
        prev_operand = true;
        break;
      default: return false;
    }
    if (finished) break;
  }
  if (!finished || depth != 0) return false;
  while (!ops.empty()) {
    if (ops.back() == 1) return false;  // unmatched '('
    if (!apply(ops.back())) return false;
    ops.pop_back();
  }
  if (values.size() != 1) return false;
  const Term& r = values.front();
  if (r.parts.empty()) {
    *out = r.percent == 0.0f ? Length::number(0.0f) : Length::percent(r.percent);
    return true;
  }
  if (r.is_number()) {
    if (r.percent != 0.0f) return false;
    *out = Length{r.parts[0].second, Length::Unit::Number};
    return true;
  }
  Length result{r.parts[0].second, r.parts[0].first};
  for (std::size_t k = 1; k < r.parts.size(); ++k) {
    if (r.parts[k].second == 0.0f) continue;
    result.extra_terms.push_back({r.parts[k].first, r.parts[k].second});
  }
  if (r.percent != 0.0f) {
    if (result.value == 0.0f && result.extra_terms.empty()) {
      *out = Length::percent(r.percent);
      return true;
    }
    result.extra_terms.push_back({Length::Unit::Percent, r.percent});
  }
  *out = result;
  return true;
}

bool parse_number_at(const SigTokens& toks, std::size_t& i, float* out) {
  if (i >= toks.size()) return false;
  std::size_t start = i;
  int sign = 1;
  if (toks[i]->type == CssTokenType::Minus) {
    sign = -1;
    ++i;
  } else if (toks[i]->type == CssTokenType::Plus) {
    ++i;
  }
  if (i >= toks.size() || toks[i]->type != CssTokenType::Number) {
    i = start;
    return false;
  }
  *out = static_cast<float>(toks[i]->get_numeric_double() * sign);
  ++i;
  return true;
}

void hsl_to_rgb(double h, double s, double l, double* r, double* g, double* b) {
  h = std::fmod(h, 360.0);
  if (h < 0) h += 360.0;
  s = clampf(static_cast<float>(s), 0.0f, 1.0f);
  l = clampf(static_cast<float>(l), 0.0f, 1.0f);
  double c = (1.0 - std::fabs(2.0 * l - 1.0)) * s;
  double hp = h / 60.0;
  double x = c * (1.0 - std::fabs(std::fmod(hp, 2.0) - 1.0));
  double m = l - c / 2.0;
  double r1 = 0, g1 = 0, b1 = 0;
  if (hp < 1.0) { r1 = c; g1 = x; }
  else if (hp < 2.0) { r1 = x; g1 = c; }
  else if (hp < 3.0) { g1 = c; b1 = x; }
  else if (hp < 4.0) { g1 = x; b1 = c; }
  else if (hp < 5.0) { r1 = x; b1 = c; }
  else { r1 = c; b1 = x; }
  *r = r1 + m;
  *g = g1 + m;
  *b = b1 + m;
}

bool parse_color_at(const SigTokens& toks, std::size_t& i, Color* out,
                    const Color& current_color) {
  if (i >= toks.size()) return false;
  const CssToken* t = toks[i];
  if (t->type == CssTokenType::Ident) {
    u16string name = lower_u16(t->string);
    if (name == u"currentcolor") {
      *out = current_color;
      ++i;
      return true;
    }
    if (name == u"transparent") {
      *out = Color::transparent();
      ++i;
      return true;
    }
    CColorValue cv;
    std::int32_t hr = cv.from_html_string(t->string.data(),
                                          static_cast<int>(t->string.size()));
    if (hr != kColorOk) return false;
    float r = 0, g = 0, b = 0, a = 0;
    cv.get_color_channels(r, g, b, a);
    *out = Color::from_rgba(r, g, b, a);
    ++i;
    return true;
  }
  if (t->type == CssTokenType::Hash || t->type == CssTokenType::HashId) {
    u16string text = u"#" + t->string;
    CColorValue cv;
    std::int32_t hr =
        cv.from_html_string(text.data(), static_cast<int>(text.size()));
    if (hr != kColorOk) return false;
    float r = 0, g = 0, b = 0, a = 0;
    cv.get_color_channels(r, g, b, a);
    *out = Color::from_rgba(r, g, b, a);
    ++i;
    return true;
  }
  if (t->type == CssTokenType::Function) {
    u16string fn = lower_u16(t->string);
    bool is_rgb = fn == u"rgb" || fn == u"rgba";
    bool is_hsl = fn == u"hsl" || fn == u"hsla";
    if (!is_rgb && !is_hsl) return false;
    ++i;
    std::vector<const CssToken*> args;
    int depth = 1;
    while (i < toks.size()) {
      const CssToken* a = toks[i];
      if (a->type == CssTokenType::RParen) {
        --depth;
        ++i;
        if (depth == 0) break;
        continue;
      }
      if (a->type == CssTokenType::LParen ||
          a->type == CssTokenType::Function) {
        ++depth;
      }
      args.push_back(a);
      ++i;
    }
    struct Comp {
      double value;
      bool percent;
    };
    // CssValueParsingHelpers::TryConsumeColorFunction (0x18036A3F0): the
    // legacy comma syntax only - no slash or space separated components, no
    // angle units, and alpha only for the "a" forms as a plain number.
    const bool allows_alpha = fn == u"rgba" || fn == u"hsla";
    std::vector<Comp> comps;
    bool expect_component = true;
    for (const CssToken* a : args) {
      if (a->type == CssTokenType::Whitespace) continue;
      if (a->type == CssTokenType::Comma) {
        if (expect_component) return false;
        expect_component = true;
        continue;
      }
      if (!expect_component) return false;
      if (a->type != CssTokenType::Number &&
          a->type != CssTokenType::Percentage) {
        return false;
      }
      comps.push_back({a->get_numeric_double(),
                       a->type == CssTokenType::Percentage});
      expect_component = false;
    }
    if (expect_component) return false;
    if (comps.size() != 3 && !(allows_alpha && comps.size() == 4))
      return false;
    if (is_rgb) {
      if (comps.size() == 4 && comps[3].percent) return false;
    } else {
      if (comps[0].percent) return false;
      if (!comps[1].percent || !comps[2].percent) return false;
      if (comps.size() == 4 && comps[3].percent) return false;
    }
    double alpha = comps.size() == 4 ? comps[3].value : 1.0;
    alpha = clampf(static_cast<float>(alpha), 0.0f, 1.0f);
    if (is_rgb) {
      auto chan = [](const Comp& c) {
        double v = c.percent ? c.value * 255.0 / 100.0 : c.value;
        return clampf(static_cast<float>(v), 0.0f, 255.0f) / 255.0f;
      };
      *out = Color::from_rgba(chan(comps[0]), chan(comps[1]), chan(comps[2]),
                              static_cast<float>(alpha));
      return true;
    }
    double r = 0, g = 0, b = 0;
    hsl_to_rgb(comps[0].value, comps[1].value / 100.0, comps[2].value / 100.0,
               &r, &g, &b);
    *out = Color::from_rgba(static_cast<float>(r), static_cast<float>(g),
                            static_cast<float>(b), static_cast<float>(alpha));
    return true;
  }
  return false;
}

bool parse_border_style_name(const u16string& kw, BorderStyle* out) {
  if (kw == u"none") *out = BorderStyle::None;
  else if (kw == u"hidden") *out = BorderStyle::Hidden;
  else if (kw == u"solid") *out = BorderStyle::Solid;
  else if (kw == u"dashed") *out = BorderStyle::Dashed;
  else if (kw == u"dotted") *out = BorderStyle::Dotted;
  else if (kw == u"double") *out = BorderStyle::Double;
  else if (kw == u"inset" || kw == u"outset" || kw == u"groove" ||
           kw == u"ridge") {
    *out = BorderStyle::Solid;
  } else {
    return false;
  }
  return true;
}

bool parse_four_lengths(const SigTokens& toks, Length out[4], bool allow_auto,
                        bool allow_percent, bool allow_negative) {
  Length vals[4];
  std::size_t count = 0;
  std::size_t i = 0;
  while (i < toks.size() && count < 4) {
    Length l;
    if (!parse_length_at(toks, i, &l, allow_auto, allow_percent,
                         allow_negative)) {
      return false;
    }
    vals[count++] = l;
  }
  if (count == 0 || i != toks.size()) return false;
  if (count == 1) {
    out[0] = out[1] = out[2] = out[3] = vals[0];
  } else if (count == 2) {
    out[0] = out[2] = vals[0];
    out[1] = out[3] = vals[1];
  } else if (count == 3) {
    out[0] = vals[0];
    out[1] = out[3] = vals[1];
    out[2] = vals[2];
  } else {
    out[0] = vals[0];
    out[1] = vals[1];
    out[2] = vals[2];
    out[3] = vals[3];
  }
  return true;
}

bool parse_four_styles(const SigTokens& toks, BorderStyle out[4]) {
  BorderStyle vals[4];
  std::size_t count = 0;
  for (const CssToken* t : toks) {
    if (t->type != CssTokenType::Ident || count >= 4) return false;
    if (!parse_border_style_name(lower_u16(t->string), &vals[count])) return false;
    ++count;
  }
  if (count == 0) return false;
  if (count == 1) out[0] = out[1] = out[2] = out[3] = vals[0];
  else if (count == 2) { out[0] = out[2] = vals[0]; out[1] = out[3] = vals[1]; }
  else if (count == 3) { out[0] = vals[0]; out[1] = out[3] = vals[1]; out[2] = vals[2]; }
  else { out[0] = vals[0]; out[1] = vals[1]; out[2] = vals[2]; out[3] = vals[3]; }
  return true;
}

bool parse_four_colors(const SigTokens& toks, Color out[4],
                       const Color& current_color) {
  Color vals[4];
  std::size_t count = 0;
  std::size_t i = 0;
  while (i < toks.size() && count < 4) {
    if (!parse_color_at(toks, i, &vals[count], current_color)) return false;
    ++count;
  }
  if (count == 0 || i != toks.size()) return false;
  if (count == 1) out[0] = out[1] = out[2] = out[3] = vals[0];
  else if (count == 2) { out[0] = out[2] = vals[0]; out[1] = out[3] = vals[1]; }
  else if (count == 3) { out[0] = vals[0]; out[1] = out[3] = vals[1]; out[2] = vals[2]; }
  else { out[0] = vals[0]; out[1] = vals[1]; out[2] = vals[2]; out[3] = vals[3]; }
  return true;
}

bool parse_border_components(const SigTokens& toks, Length* width,
                             BorderStyle* style, Color* color,
                             const Color& current_color) {
  bool got_width = false, got_style = false, got_color = false;
  std::size_t i = 0;
  while (i < toks.size()) {
    std::size_t save = i;
    if (!got_width) {
      Length w;
      if (parse_length_at(toks, i, &w, false, false, false, true)) {
        *width = w;
        got_width = true;
        continue;
      }
      i = save;
    }
    if (!got_style && toks[i]->type == CssTokenType::Ident) {
      BorderStyle bs;
      if (parse_border_style_name(lower_u16(toks[i]->string), &bs)) {
        *style = bs;
        got_style = true;
        ++i;
        continue;
      }
    }
    if (!got_color) {
      Color c;
      if (parse_color_at(toks, i, &c, current_color)) {
        *color = c;
        got_color = true;
        continue;
      }
    }
    return false;
  }
  return got_width || got_style || got_color;
}

bool parse_font_size_value(const SigTokens& toks, std::size_t& i,
                           float parent_font_size, float root_font_size,
                           const StyleContext& ctx, float* out_px) {
  if (i >= toks.size()) return false;
  const CssToken* t = toks[i];
  if (t->type == CssTokenType::Ident) {
    u16string kw = lower_u16(t->string);
    float v = 0.0f;
    if (kw == u"xx-small") v = 9.0f;
    else if (kw == u"x-small") v = 10.0f;
    else if (kw == u"small") v = 13.0f;
    else if (kw == u"medium") v = 16.0f;
    else if (kw == u"large") v = 18.0f;
    else if (kw == u"x-large") v = 24.0f;
    else if (kw == u"xx-large") v = 32.0f;
    else if (kw == u"smaller") v = parent_font_size * 0.83f;
    else if (kw == u"larger") v = parent_font_size * 1.2f;
    else if (kw == u"initial") v = 16.0f;
    else if (kw == u"inherit") v = parent_font_size;
    else return false;
    *out_px = v;
    ++i;
    return true;
  }
  Length l;
  if (!parse_length_at(toks, i, &l, false, true, false)) return false;
  if (l.has_percent()) {
    *out_px = l.resolve(parent_font_size, parent_font_size, parent_font_size,
                        parent_font_size, parent_font_size);
    ++i;
    return true;
  }
  switch (l.unit) {
    case Length::Unit::Percent:
      *out_px = parent_font_size * l.value / 100.0f;
      break;
    case Length::Unit::Em:
      *out_px = parent_font_size * l.value;
      break;
    case Length::Unit::Rem:
      *out_px = root_font_size * l.value;
      break;
    default:
      *out_px = l.resolve(0.0f, parent_font_size, root_font_size,
                          ctx.viewport_width, ctx.viewport_height);
      break;
  }
  if (*out_px < 0.0f) *out_px = 0.0f;
  return true;
}

void apply_font_shorthand(ComputedStyle& s, const SigTokens& toks,
                          float parent_font_size, float root_font_size,
                          const StyleContext& ctx) {
  if (toks.empty()) return;
  // Reset the font properties set by the shorthand.
  s.font_style = FontStyle::Normal;
  s.font_weight = 400;
  s.line_height_normal = true;
  s.line_height_spec = Length::auto_length();
  std::size_t i = 0;
  bool got_size = false;
  while (i < toks.size()) {
    const CssToken* t = toks[i];
    if (t->type == CssTokenType::Ident) {
      u16string kw = lower_u16(t->string);
      if (kw == u"italic") { s.font_style = FontStyle::Italic; ++i; continue; }
      if (kw == u"oblique") { s.font_style = FontStyle::Oblique; ++i; continue; }
      if (kw == u"bold") { s.font_weight = 700; ++i; continue; }
      if (kw == u"bolder") { s.font_weight = 700; ++i; continue; }
      if (kw == u"lighter") { s.font_weight = 300; ++i; continue; }
      if (kw == u"normal" || kw == u"small-caps") { ++i; continue; }
    }
    if (t->type == CssTokenType::Number) {
      float n = static_cast<float>(t->get_numeric_double());
      if (n >= 100.0f && n <= 900.0f) {
        s.font_weight = static_cast<int>(n);
        ++i;
        continue;
      }
    }
    // Otherwise this should be the font-size.
    float px = 0.0f;
    if (parse_font_size_value(toks, i, parent_font_size, root_font_size, ctx,
                              &px)) {
      s.font_size = px;
      got_size = true;
      break;
    }
    ++i;
  }
  if (!got_size) return;
  if (i < toks.size() && toks[i]->type == CssTokenType::Slash) {
    ++i;
    if (i < toks.size()) {
      const CssToken* lh = toks[i];
      if (lh->type == CssTokenType::Ident && ieq(lh->string, u"normal")) {
        s.line_height_normal = true;
        ++i;
      } else if (lh->type == CssTokenType::Number) {
        s.line_height_normal = false;
        s.line_height_spec =
            Length::number(static_cast<float>(lh->get_numeric_double()));
        ++i;
      } else {
        Length l;
        std::size_t save = i;
        if (parse_length_at(toks, i, &l, false, true, false)) {
          s.line_height_normal = false;
          s.line_height_spec = l;
        } else {
          i = save;
        }
      }
    }
  }
  // Remaining tokens are the font family list.
  u16string family;
  for (; i < toks.size(); ++i) {
    const CssToken* t = toks[i];
    if (t->type == CssTokenType::Comma) {
      family += u", ";
    } else if (t->type == CssTokenType::Ident ||
               t->type == CssTokenType::String) {
      if (!family.empty() && family.back() != u' ') family += u" ";
      family += t->string;
    }
  }
  if (!family.empty()) s.font_family = family;
}

bool parse_background_position_component(const SigTokens& toks, std::size_t& i,
                                         Length* out, int* axis) {
  if (i >= toks.size()) return false;
  const CssToken* t = toks[i];
  if (t->type == CssTokenType::Ident) {
    const u16string kw = lower_u16(t->string);
    if (kw == u"left") {
      *out = Length::percent(0.0f);
      *axis = 0;
      ++i;
      return true;
    }
    if (kw == u"right") {
      *out = Length::percent(100.0f);
      *axis = 0;
      ++i;
      return true;
    }
    if (kw == u"top") {
      *out = Length::percent(0.0f);
      *axis = 1;
      ++i;
      return true;
    }
    if (kw == u"bottom") {
      *out = Length::percent(100.0f);
      *axis = 1;
      ++i;
      return true;
    }
    if (kw == u"center") {
      *out = Length::percent(50.0f);
      *axis = -1;
      ++i;
      return true;
    }
    return false;
  }
  *axis = -1;
  return parse_length_at(toks, i, out, false, true, true);
}

// Parses one or two background-position components starting at `start`.
bool parse_background_position(const SigTokens& toks, std::size_t start,
                               std::size_t* consumed, Length* x, Length* y) {
  std::size_t i = start;
  Length first;
  int first_axis = -1;
  if (!parse_background_position_component(toks, i, &first, &first_axis))
    return false;
  Length second;
  int second_axis = -1;
  if (!parse_background_position_component(toks, i, &second, &second_axis)) {
    if (first_axis == 1) {
      *x = Length::percent(50.0f);
      *y = first;
    } else {
      *x = first;
      *y = Length::percent(50.0f);
    }
    *consumed = i - start;
    return true;
  }
  // A vertical first keyword or horizontal second keyword means the pair is
  // written in the opposite order ("top left", "50% left").
  if (first_axis == 1 || second_axis == 0) std::swap(first, second);
  *x = first;
  *y = second;
  *consumed = i - start;
  return true;
}

// Parses `auto | cover | contain | <length-percentage>{1,2}`.
bool parse_background_size(const SigTokens& toks, std::size_t start,
                           std::size_t* consumed, BackgroundSize* size,
                           Length* width, Length* height) {
  std::size_t i = start;
  if (i >= toks.size()) return false;
  if (toks[i]->type == CssTokenType::Ident) {
    const u16string kw = lower_u16(toks[i]->string);
    if (kw == u"cover" || kw == u"contain") {
      *size = kw == u"cover" ? BackgroundSize::Cover : BackgroundSize::Contain;
      *consumed = 1;
      return true;
    }
  }
  Length w = Length::auto_length();
  if (toks[i]->type == CssTokenType::Ident && ieq(toks[i]->string, u"auto")) {
    ++i;
  } else if (!parse_length_at(toks, i, &w, false, true, false)) {
    return false;
  }
  Length h = Length::auto_length();
  if (i < toks.size() && toks[i]->type != CssTokenType::Comma &&
      toks[i]->type != CssTokenType::Slash) {
    if (toks[i]->type == CssTokenType::Ident && ieq(toks[i]->string, u"auto")) {
      ++i;
    } else if (!parse_length_at(toks, i, &h, false, true, false)) {
      return false;
    }
  }
  *size = BackgroundSize::Explicit;
  *width = w;
  *height = h;
  *consumed = i - start;
  return true;
}

void apply_background_repeat(ComputedStyle* s, const u16string& first,
                             const u16string* second) {
  if (first == u"repeat-x" && second == nullptr) {
    s->background_repeat_x = true;
    s->background_repeat_y = false;
    return;
  }
  if (first == u"repeat-y" && second == nullptr) {
    s->background_repeat_x = false;
    s->background_repeat_y = true;
    return;
  }
  s->background_repeat_x = first != u"no-repeat";
  s->background_repeat_y =
      second != nullptr ? *second != u"no-repeat" : s->background_repeat_x;
}

constexpr std::size_t kGridTrackMax = 64;

// Parses one grid track list (grid-template-columns/rows) starting at `i`.
// Supports lengths/percentages, `fr`, `auto`/content keywords and a bounded
// one-level `repeat()`; stops at a comma or closing parenthesis.
void parse_grid_track_list(const SigTokens& toks, std::size_t& i,
                           std::vector<GridTrack>* out, int depth,
                           std::vector<std::vector<u16string>>* line_names) {
  while (i < toks.size() && out->size() < kGridTrackMax) {
    const CssToken* t = toks[i];
    if (t->type == CssTokenType::Comma || t->type == CssTokenType::RParen)
      break;
    if (t->type == CssTokenType::LBracket && line_names != nullptr) {
      ++i;
      std::vector<u16string> names;
      while (i < toks.size() && toks[i]->type != CssTokenType::RBracket) {
        if (toks[i]->type == CssTokenType::Ident && names.size() < 8)
          names.push_back(lower_u16(toks[i]->string));
        ++i;
      }
      if (i < toks.size()) ++i;  // RBracket
      if (line_names->size() < out->size() + 1)
        line_names->resize(out->size() + 1);
      for (u16string& name : names)
        (*line_names)[out->size()].push_back(std::move(name));
      continue;
    }
    if (t->type == CssTokenType::Ident) {
      // auto | min-content | max-content | subgrid | masonry: content-sized.
      ++i;
      out->push_back(GridTrack{});
      continue;
    }
    if (t->type == CssTokenType::Dimension) {
      const u16string unit = lower_u16(t->string);
      if (unit == u"fr") {
        const double v = t->get_numeric_double();
        ++i;
        if (v > 0.0 && v <= 1000000.0) {
          GridTrack track;
          track.kind = GridTrack::Kind::Fr;
          track.fr = static_cast<float>(v);
          out->push_back(track);
        }
        continue;
      }
    }
    if (t->is_function(u"repeat") && depth < 4) {
      ++i;
      int count = 1;
      if (i < toks.size() && toks[i]->type == CssTokenType::Number) {
        count = static_cast<int>(toks[i]->get_numeric_double());
        ++i;
      }
      count = std::clamp(count, 0, 64);
      if (i < toks.size() && toks[i]->type == CssTokenType::Comma) ++i;
      std::vector<GridTrack> repeated;
      while (i < toks.size() && toks[i]->type != CssTokenType::RParen &&
             repeated.size() < kGridTrackMax) {
        const std::size_t before = repeated.size();
        parse_grid_track_list(toks, i, &repeated, depth + 1, nullptr);
        if (repeated.size() == before) ++i;  // no progress: skip one token
      }
      if (i < toks.size() && toks[i]->type == CssTokenType::RParen) ++i;
      for (int k = 0; k < count && out->size() < kGridTrackMax; ++k)
        for (const GridTrack& track : repeated) {
          if (out->size() >= kGridTrackMax) break;
          out->push_back(track);
        }
      continue;
    }
    Length l;
    if (parse_length_at(toks, i, &l, false, true, false)) {
      GridTrack track;
      track.kind = GridTrack::Kind::Fixed;
      track.size = l;
      out->push_back(track);
      continue;
    }
    ++i;
  }
}

// Parses one half of a grid placement: `auto`, a line number (optionally
// signed), `span <integer>` or a named line. Line-name occurrence counts
// (`foo 2`) are not modeled.
bool parse_grid_line(const SigTokens& toks, std::size_t& i, int* line,
                     int* span, u16string* name) {
  if (i >= toks.size()) return false;
  if (toks[i]->type == CssTokenType::Ident) {
    const u16string kw = lower_u16(toks[i]->string);
    ++i;
    if (kw == u"span") {
      if (i < toks.size() && toks[i]->type == CssTokenType::Number) {
        const int n = static_cast<int>(toks[i]->get_numeric_double());
        ++i;
        if (n > 0) *span = std::min(n, 64);
      }
    } else if (kw != u"auto") {
      *name = kw;
    }
    return true;
  }
  int sign = 1;
  if (toks[i]->type == CssTokenType::Minus) {
    sign = -1;
    ++i;
  }
  if (i >= toks.size() || toks[i]->type != CssTokenType::Number) return false;
  const double v = toks[i]->get_numeric_double() * sign;
  ++i;
  if (v != 0.0)
    *line = static_cast<int>(std::clamp(v, -100000.0, 100000.0));
  return true;
}

GridPlacement parse_grid_placement(const SigTokens& toks) {
  GridPlacement p;
  std::size_t i = 0;
  int first_line = 0, first_span = 0;
  u16string first_name;
  if (!parse_grid_line(toks, i, &first_line, &first_span, &first_name)) return p;
  int second_line = 0, second_span = 0;
  u16string second_name;
  if (i < toks.size() && toks[i]->type == CssTokenType::Slash) {
    ++i;
    parse_grid_line(toks, i, &second_line, &second_span, &second_name);
  }
  if (first_span > 0) {
    p.span = first_span;
    p.end = second_line;
    p.end_name = second_name;
  } else {
    p.start = first_line;
    p.start_name = first_name;
    if (second_span > 0)
      p.span = second_span;
    else {
      p.end = second_line;
      p.end_name = second_name;
    }
  }
  return p;
}

// grid-area: either one area name or up to four slash-separated line values
// (row-start / column-start / row-end / column-end).
void parse_grid_area(const SigTokens& toks, ComputedStyle* s) {
  GridPlacement row;
  GridPlacement column;
  int lines[4] = {0, 0, 0, 0};
  int spans[4] = {0, 0, 0, 0};
  u16string names[4];
  std::size_t count = 0;
  std::size_t i = 0;
  while (i < toks.size() && count < 4) {
    if (!parse_grid_line(toks, i, &lines[count], &spans[count],
                         &names[count]))
      break;
    ++count;
    if (i < toks.size() && toks[i]->type == CssTokenType::Slash)
      ++i;
    else
      break;
  }
  if (count == 1 && !names[0].empty()) {
    s->grid_area_name = names[0];
    return;
  }
  s->grid_area_name.clear();
  row.start = lines[0];
  row.start_name = names[0];
  if (spans[0] > 0) row.span = spans[0];
  column.start = lines[1];
  column.start_name = names[1];
  if (spans[1] > 0) column.span = spans[1];
  row.end = lines[2];
  row.end_name = names[2];
  if (spans[2] > 0) row.span = spans[2];
  column.end = lines[3];
  column.end_name = names[3];
  if (spans[3] > 0) column.span = spans[3];
  s->grid_row = row;
  s->grid_column = column;
}

ComputedStyle initial_style(const ComputedStyle* parent,
                            const StyleContext& ctx);

void apply_property(ComputedStyle& s, const u16string& prop,
                    const std::vector<CssToken>& value,
                    const ComputedStyle* parent, const StyleContext& ctx,
                    float root_font_size) {
  SigTokens toks = significant_tokens(value);
  if (toks.empty()) return;
  float parent_font_size =
      parent != nullptr ? parent->font_size : ctx.root_font_size;

  // CSS-wide keywords, matched case-insensitively by exact text
  // (CssValueParser::ParseValueFromCharactersNative 0x18036BBA0):
  // inherit, initial and unset. `unset` is inherit for inherited properties
  // and initial otherwise.
  if (toks.size() == 1 && toks[0]->type == CssTokenType::Ident) {
    u16string keyword = lower_u16(toks[0]->string);
    auto is_inherited = [](const u16string& name) {
      return name == u"color" || name == u"font-size" ||
             name == u"font-weight" || name == u"font-style" ||
             name == u"font-family" || name == u"line-height" ||
             name == u"text-align" || name == u"white-space" ||
             name == u"visibility" || name == u"list-style-type" ||
             name == u"text-indent";
    };
    if (keyword == u"unset")
      keyword = is_inherited(prop) ? u"inherit" : u"initial";
    if (keyword == u"inherit" || keyword == u"initial") {
      const ComputedStyle from =
          keyword == u"inherit" && parent != nullptr
              ? *parent
              : initial_style(nullptr, ctx);
      if (prop == u"color") s.color = from.color;
      else if (prop == u"font-size") s.font_size = from.font_size;
      else if (prop == u"font-weight") s.font_weight = from.font_weight;
      else if (prop == u"font-style") s.font_style = from.font_style;
      else if (prop == u"font-family") s.font_family = from.font_family;
      else if (prop == u"line-height") {
        s.line_height_normal = from.line_height_normal;
        s.line_height_spec = from.line_height_normal
                                 ? Length::auto_length()
                                 : Length::px(from.line_height);
      } else if (prop == u"text-align") s.text_align = from.text_align;
      else if (prop == u"white-space") s.white_space = from.white_space;
      else if (prop == u"visibility") s.visibility = from.visibility;
      else if (prop == u"list-style-type")
        s.list_style_type = from.list_style_type;
      else if (prop == u"text-indent") s.text_indent = from.text_indent;
      else if (prop == u"display") s.display = from.display;
      return;
    }
  }

  if (prop == u"display") {
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Ident) {
      u16string kw = lower_u16(toks[0]->string);
      if (kw == u"none") s.display = Display::None;
      else if (kw == u"block") s.display = Display::Block;
      else if (kw == u"inline") s.display = Display::Inline;
      else if (kw == u"inline-block") s.display = Display::InlineBlock;
      else if (kw == u"list-item") s.display = Display::ListItem;
      else if (kw == u"table") s.display = Display::Table;
      else if (kw == u"table-row") s.display = Display::TableRow;
      else if (kw == u"table-cell") s.display = Display::TableCell;
      else if (kw == u"table-row-group" || kw == u"table-header-group" ||
               kw == u"table-footer-group")
        s.display = Display::TableRowGroup;
      else if (kw == u"table-caption" || kw == u"table-column" ||
               kw == u"table-column-group")
        s.display = kw == u"table-caption" ? Display::Block : Display::None;
      else if (kw == u"flex") s.display = Display::Flex;
      else if (kw == u"inline-flex") s.display = Display::InlineFlex;
      else if (kw == u"grid") s.display = Display::Grid;
      else if (kw == u"inline-grid") s.display = Display::InlineGrid;
      else if (kw == u"inherit" && parent != nullptr)
        s.display = parent->display;
      else if (kw == u"initial") s.display = Display::Inline;
    }
    return;
  }
  if (prop == u"position") {
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Ident) {
      u16string kw = lower_u16(toks[0]->string);
      if (kw == u"static") s.position = Position::Static;
      else if (kw == u"relative") s.position = Position::Relative;
      else if (kw == u"absolute") s.position = Position::Absolute;
      else if (kw == u"fixed") s.position = Position::Fixed;
    }
    return;
  }
  if (prop == u"top" || prop == u"right" || prop == u"bottom" ||
      prop == u"left") {
    Length l;
    std::size_t i = 0;
    if (parse_length_at(toks, i, &l, true, true, true) && i == toks.size()) {
      if (prop == u"top") s.top = l;
      else if (prop == u"right") s.right = l;
      else if (prop == u"bottom") s.bottom = l;
      else s.left = l;
    }
    return;
  }
  if (prop == u"width" || prop == u"height" || prop == u"min-width" ||
      prop == u"max-width" || prop == u"min-height" || prop == u"max-height") {
    Length l;
    std::size_t i = 0;
    if (i < toks.size() && toks[i]->type == CssTokenType::Ident &&
        (ieq(toks[i]->string, u"min-content") ||
         ieq(toks[i]->string, u"max-content") ||
         ieq(toks[i]->string, u"fit-content"))) {
      l = Length::auto_length();
      ++i;
    } else if (!parse_length_at(toks, i, &l, true, true, false)) {
      return;
    }
    if (i != toks.size()) return;
    if (prop == u"width") s.width = l;
    else if (prop == u"height") s.height = l;
    else if (prop == u"min-width") s.min_width = l;
    else if (prop == u"max-width") s.max_width = l;
    else if (prop == u"min-height") s.min_height = l;
    else s.max_height = l;
    return;
  }
  if (prop == u"margin") {
    Length vals[4];
    if (parse_four_lengths(toks, vals, true, true, true)) {
      for (int k = 0; k < 4; ++k) s.margin[k] = vals[k];
    }
    return;
  }
  if (prop == u"margin-top" || prop == u"margin-right" ||
      prop == u"margin-bottom" || prop == u"margin-left") {
    Length l;
    std::size_t i = 0;
    if (parse_length_at(toks, i, &l, true, true, true) && i == toks.size()) {
      int side = prop == u"margin-top" ? 0
                 : prop == u"margin-right" ? 1
                 : prop == u"margin-bottom" ? 2 : 3;
      s.margin[side] = l;
    }
    return;
  }
  if (prop == u"padding") {
    Length vals[4];
    if (parse_four_lengths(toks, vals, false, true, false)) {
      for (int k = 0; k < 4; ++k) s.padding[k] = vals[k];
    }
    return;
  }
  if (prop == u"padding-top" || prop == u"padding-right" ||
      prop == u"padding-bottom" || prop == u"padding-left") {
    Length l;
    std::size_t i = 0;
    if (parse_length_at(toks, i, &l, false, true, false) &&
        i == toks.size()) {
      int side = prop == u"padding-top" ? 0
                 : prop == u"padding-right" ? 1
                 : prop == u"padding-bottom" ? 2 : 3;
      s.padding[side] = l;
    }
    return;
  }
  if (prop == u"border-width") {
    Length vals[4];
    std::size_t i = 0;
    Length tmp[4];
    std::size_t count = 0;
    while (i < toks.size() && count < 4) {
      if (!parse_length_at(toks, i, &tmp[count], false, false, false, true))
        return;
      ++count;
    }
    if (count == 0 || i != toks.size()) return;
    if (count == 1) vals[0] = vals[1] = vals[2] = vals[3] = tmp[0];
    else if (count == 2) { vals[0] = vals[2] = tmp[0]; vals[1] = vals[3] = tmp[1]; }
    else if (count == 3) { vals[0] = tmp[0]; vals[1] = vals[3] = tmp[1]; vals[2] = tmp[2]; }
    else { for (int k = 0; k < 4; ++k) vals[k] = tmp[k]; }
    for (int k = 0; k < 4; ++k) s.border_width[k] = vals[k];
    return;
  }
  if (prop == u"border-style") {
    BorderStyle vals[4];
    if (parse_four_styles(toks, vals)) {
      for (int k = 0; k < 4; ++k) s.border_style[k] = vals[k];
    }
    return;
  }
  if (prop == u"border-color") {
    Color vals[4];
    if (parse_four_colors(toks, vals, s.color)) {
      for (int k = 0; k < 4; ++k) s.border_color[k] = vals[k];
    }
    return;
  }
  if (prop == u"border") {
    Length w = Length::px(3.0f);
    BorderStyle bs = BorderStyle::None;
    Color c;
    if (!parse_border_components(toks, &w, &bs, &c, s.color)) return;
    for (int k = 0; k < 4; ++k) {
      s.border_width[k] = w;
      s.border_style[k] = bs;
      s.border_color[k] = c.valid ? c : s.color;
    }
    return;
  }
  if (prop == u"border-top" || prop == u"border-right" ||
      prop == u"border-bottom" || prop == u"border-left") {
    int side = prop == u"border-top" ? 0
               : prop == u"border-right" ? 1
               : prop == u"border-bottom" ? 2 : 3;
    Length w = Length::px(3.0f);
    BorderStyle bs = BorderStyle::None;
    Color c;
    if (!parse_border_components(toks, &w, &bs, &c, s.color)) return;
    s.border_width[side] = w;
    s.border_style[side] = bs;
    s.border_color[side] = c.valid ? c : s.color;
    return;
  }
  if (prop == u"border-radius") {
    Length vals[4];
    if (parse_four_lengths(toks, vals, false, true, false)) {
      for (int k = 0; k < 4; ++k) {
        // The field is a float: a percentage part cannot be kept, but the
        // absolute part of a mixed calc() still counts.
        s.border_radius[k] = vals[k].resolve(0, s.font_size, root_font_size,
                                            ctx.viewport_width,
                                            ctx.viewport_height);
      }
    }
    return;
  }
  if (prop == u"box-sizing") {
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Ident) {
      if (ieq(toks[0]->string, u"border-box")) s.box_sizing = BoxSizing::BorderBox;
      else if (ieq(toks[0]->string, u"content-box")) s.box_sizing = BoxSizing::ContentBox;
    }
    return;
  }
  if (prop == u"color") {
    Color c;
    std::size_t i = 0;
    if (parse_color_at(toks, i, &c, parent ? parent->color : s.color) &&
        i == toks.size()) {
      s.color = c;
    }
    return;
  }
  if (prop == u"background-color") {
    Color c;
    std::size_t i = 0;
    if (parse_color_at(toks, i, &c, s.color) && i == toks.size()) {
      s.background_color = c;
    }
    return;
  }
  if (prop == u"background-image") {
    // Only the first layer is modeled.
    if (toks[0]->type == CssTokenType::Ident) {
      const u16string kw = lower_u16(toks[0]->string);
      if (kw == u"none") s.background_image_url.clear();
      else if (kw == u"inherit" && parent != nullptr)
        s.background_image_url = parent->background_image_url;
      return;
    }
    if (toks[0]->type == CssTokenType::Uri)
      s.background_image_url = toks[0]->string;
    return;
  }
  if (prop == u"background-repeat") {
    std::size_t i = 0;
    u16string first;
    if (i < toks.size() && toks[i]->type == CssTokenType::Ident)
      first = lower_u16(toks[i++]->string);
    else
      return;
    u16string second;
    if (i < toks.size() && toks[i]->type == CssTokenType::Ident)
      second = lower_u16(toks[i++]->string);
    if (i != toks.size()) return;
    apply_background_repeat(&s, first, second.empty() ? nullptr : &second);
    return;
  }
  if (prop == u"background-position") {
    Length x, y;
    std::size_t consumed = 0;
    if (!parse_background_position(toks, 0, &consumed, &x, &y) ||
        consumed != toks.size())
      return;
    s.background_position_x = x;
    s.background_position_y = y;
    return;
  }
  if (prop == u"background-size") {
    std::size_t consumed = 0;
    if (!parse_background_size(toks, 0, &consumed, &s.background_size,
                               &s.background_size_width,
                               &s.background_size_height) ||
        consumed != toks.size())
      return;
    return;
  }
  if (prop == u"background") {
    // The shorthand resets every background longhand, then applies the first
    // layer only (matching the single-image model).
    s.background_color = Color::transparent();
    s.background_image_url.clear();
    s.background_repeat_x = true;
    s.background_repeat_y = true;
    s.background_position_x = Length::percent(0.0f);
    s.background_position_y = Length::percent(0.0f);
    s.background_size = BackgroundSize::Auto;
    s.background_size_width = Length::auto_length();
    s.background_size_height = Length::auto_length();
    bool after_slash = false;
    bool have_position = false;
    auto try_position = [&](std::size_t* i) {
      if (have_position) return false;
      Length x, y;
      std::size_t consumed = 0;
      if (!parse_background_position(toks, *i, &consumed, &x, &y)) return false;
      s.background_position_x = x;
      s.background_position_y = y;
      have_position = true;
      *i += consumed;
      return true;
    };
    for (std::size_t i = 0; i < toks.size();) {
      const CssToken* t = toks[i];
      if (t->type == CssTokenType::Comma) break;
      if (t->type == CssTokenType::Slash) {
        after_slash = true;
        ++i;
        std::size_t consumed = 0;
        if (parse_background_size(toks, i, &consumed, &s.background_size,
                                  &s.background_size_width,
                                  &s.background_size_height))
          i += consumed;
        continue;
      }
      if (t->type == CssTokenType::Uri) {
        s.background_image_url = t->string;
        ++i;
        continue;
      }
      if (t->type == CssTokenType::Ident) {
        const u16string kw = lower_u16(t->string);
        if (kw == u"none") {
          s.background_image_url.clear();
          ++i;
          continue;
        }
        if (kw == u"repeat" || kw == u"repeat-x" || kw == u"repeat-y" ||
            kw == u"no-repeat" || kw == u"space" || kw == u"round") {
          apply_background_repeat(&s, kw, nullptr);
          ++i;
          continue;
        }
        if (kw == u"left" || kw == u"right" || kw == u"top" ||
            kw == u"bottom" || kw == u"center") {
          if (try_position(&i)) continue;
          ++i;
          continue;
        }
        if (kw == u"scroll" || kw == u"fixed" || kw == u"local" ||
            kw == u"border-box" || kw == u"padding-box" ||
            kw == u"content-box") {
          ++i;  // attachment/clip/origin accepted but not modeled
          continue;
        }
      }
      if (!after_slash) {
        std::size_t save = i;
        Color c;
        if (parse_color_at(toks, i, &c, s.color)) {
          s.background_color = c;
          continue;
        }
        i = save;
        Length l;
        if (parse_length_at(toks, i, &l, false, true, true)) {
          i = save;
          if (try_position(&i)) continue;
        }
        i = save;
      }
      ++i;
    }
    return;
  }
  if (prop == u"font-size") {
    std::size_t i = 0;
    float px = 0.0f;
    if (parse_font_size_value(toks, i, parent_font_size, root_font_size, ctx,
                              &px) &&
        i == toks.size()) {
      s.font_size = px;
    }
    return;
  }
  if (prop == u"font-weight") {
    if (toks.size() == 1) {
      const CssToken* t = toks[0];
      if (t->type == CssTokenType::Number) {
        s.font_weight = static_cast<int>(t->get_numeric_double());
      } else if (t->type == CssTokenType::Ident) {
        u16string kw = lower_u16(t->string);
        if (kw == u"normal") s.font_weight = 400;
        else if (kw == u"bold") s.font_weight = 700;
        else if (kw == u"bolder")
          s.font_weight = parent ? std::min(900, parent->font_weight + 300) : 700;
        else if (kw == u"lighter")
          s.font_weight = parent ? std::max(100, parent->font_weight - 300) : 100;
      }
    }
    return;
  }
  if (prop == u"font-style") {
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Ident) {
      u16string kw = lower_u16(toks[0]->string);
      if (kw == u"normal") s.font_style = FontStyle::Normal;
      else if (kw == u"italic") s.font_style = FontStyle::Italic;
      else if (kw == u"oblique") s.font_style = FontStyle::Oblique;
    }
    return;
  }
  if (prop == u"font-family") {
    u16string family;
    for (const CssToken* t : toks) {
      if (t->type == CssTokenType::Comma) {
        family += u", ";
      } else if (t->type == CssTokenType::Ident ||
                 t->type == CssTokenType::String) {
        if (!family.empty() && family.back() != u' ') family += u" ";
        family += t->string;
      }
    }
    if (!family.empty()) s.font_family = family;
    return;
  }
  if (prop == u"font") {
    apply_font_shorthand(s, toks, parent_font_size, root_font_size, ctx);
    return;
  }
  if (prop == u"line-height") {
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Ident &&
        ieq(toks[0]->string, u"normal")) {
      s.line_height_normal = true;
      s.line_height_spec = Length::auto_length();
      return;
    }
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Number) {
      s.line_height_normal = false;
      s.line_height_spec =
          Length::number(static_cast<float>(toks[0]->get_numeric_double()));
      return;
    }
    Length l;
    std::size_t i = 0;
    if (parse_length_at(toks, i, &l, false, true, false) && i == toks.size()) {
      s.line_height_normal = false;
      s.line_height_spec = l;
    }
    return;
  }
  if (prop == u"text-align") {
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Ident) {
      u16string kw = lower_u16(toks[0]->string);
      if (kw == u"left" || kw == u"start") s.text_align = TextAlign::Left;
      else if (kw == u"center") s.text_align = TextAlign::Center;
      else if (kw == u"right" || kw == u"end") s.text_align = TextAlign::Right;
      else if (kw == u"justify") s.text_align = TextAlign::Justify;
    }
    return;
  }
  if (prop == u"text-decoration" || prop == u"text-decoration-line") {
    bool underline = false, line_through = false;
    bool saw_keyword = false;
    for (const CssToken* t : toks) {
      if (t->type != CssTokenType::Ident) continue;
      u16string kw = lower_u16(t->string);
      if (kw == u"underline") { underline = true; saw_keyword = true; }
      else if (kw == u"line-through") { line_through = true; saw_keyword = true; }
      else if (kw == u"none") { saw_keyword = true; }
      else if (kw == u"overline" || kw == u"blink") { saw_keyword = true; }
    }
    if (saw_keyword) {
      s.text_decoration_underline = underline;
      s.text_decoration_line_through = line_through;
    }
    return;
  }
  if (prop == u"text-indent") {
    Length l;
    std::size_t i = 0;
    if (parse_length_at(toks, i, &l, false, true, true) && i == toks.size()) {
      s.text_indent = l;
    }
    return;
  }
  if (prop == u"white-space") {
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Ident) {
      u16string kw = lower_u16(toks[0]->string);
      if (kw == u"normal") s.white_space = WhiteSpace::Normal;
      else if (kw == u"nowrap") s.white_space = WhiteSpace::NoWrap;
      else if (kw == u"pre") s.white_space = WhiteSpace::Pre;
      else if (kw == u"pre-wrap") s.white_space = WhiteSpace::PreWrap;
      else if (kw == u"pre-line") s.white_space = WhiteSpace::PreLine;
    }
    return;
  }
  if (prop == u"vertical-align") {
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Ident) {
      u16string kw = lower_u16(toks[0]->string);
      if (kw == u"top" || kw == u"text-top") s.vertical_align = VerticalAlign::Top;
      else if (kw == u"middle") s.vertical_align = VerticalAlign::Middle;
      else if (kw == u"bottom" || kw == u"text-bottom")
        s.vertical_align = VerticalAlign::Bottom;
      else s.vertical_align = VerticalAlign::Baseline;
    }
    return;
  }
  if (prop == u"overflow" || prop == u"overflow-x" || prop == u"overflow-y") {
    if (toks.size() >= 1 && toks[0]->type == CssTokenType::Ident) {
      u16string kw = lower_u16(toks[0]->string);
      if (kw == u"hidden") s.overflow = Overflow::Hidden;
      else if (kw == u"scroll") s.overflow = Overflow::Scroll;
      else if (kw == u"auto") s.overflow = Overflow::Auto;
      else if (kw == u"visible") s.overflow = Overflow::Visible;
    }
    return;
  }
  if (prop == u"visibility") {
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Ident) {
      if (ieq(toks[0]->string, u"hidden") || ieq(toks[0]->string, u"collapse"))
        s.visibility = Visibility::Hidden;
      else if (ieq(toks[0]->string, u"visible"))
        s.visibility = Visibility::Visible;
    }
    return;
  }
  if (prop == u"opacity") {
    float v = 1.0f;
    std::size_t i = 0;
    if (parse_number_at(toks, i, &v) && i == toks.size()) {
      s.opacity = clampf(v, 0.0f, 1.0f);
    } else if (toks.size() == 1 && toks[0]->type == CssTokenType::Percentage) {
      s.opacity = clampf(static_cast<float>(toks[0]->get_numeric_double() / 100.0),
                         0.0f, 1.0f);
    }
    return;
  }
  if (prop == u"flex-direction") {
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Ident) {
      u16string kw = lower_u16(toks[0]->string);
      if (kw == u"column" || kw == u"column-reverse")
        s.flex_direction = FlexDirection::Column;
      else if (kw == u"row" || kw == u"row-reverse")
        s.flex_direction = FlexDirection::Row;
    }
    return;
  }
  if (prop == u"flex-wrap") {
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Ident) {
      s.flex_wrap = !ieq(toks[0]->string, u"nowrap");
    }
    return;
  }
  if (prop == u"flex-grow") {
    float v = 0.0f;
    std::size_t i = 0;
    if (parse_number_at(toks, i, &v) && i == toks.size())
      s.flex_grow = std::max(0.0f, v);
    return;
  }
  if (prop == u"flex-shrink") {
    float v = 1.0f;
    std::size_t i = 0;
    if (parse_number_at(toks, i, &v) && i == toks.size())
      s.flex_shrink = std::max(0.0f, v);
    return;
  }
  if (prop == u"flex-basis") {
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Ident &&
        (ieq(toks[0]->string, u"auto") || ieq(toks[0]->string, u"content"))) {
      s.flex_basis = Length::auto_length();
      return;
    }
    Length l;
    std::size_t i = 0;
    if (parse_length_at(toks, i, &l, false, true, false) && i == toks.size()) {
      s.flex_basis = l;
    }
    return;
  }
  if (prop == u"flex") {
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Ident) {
      u16string kw = lower_u16(toks[0]->string);
      if (kw == u"none") {
        s.flex_grow = 0.0f;
        s.flex_shrink = 0.0f;
        s.flex_basis = Length::auto_length();
        return;
      }
      if (kw == u"auto") {
        s.flex_grow = 1.0f;
        s.flex_shrink = 1.0f;
        s.flex_basis = Length::auto_length();
        return;
      }
      if (kw == u"initial") {
        s.flex_grow = 0.0f;
        s.flex_shrink = 1.0f;
        s.flex_basis = Length::auto_length();
        return;
      }
    }
    s.flex_grow = 0.0f;
    s.flex_shrink = 1.0f;
    s.flex_basis = Length::auto_length();
    std::size_t i = 0;
    float grow = 0.0f;
    bool got_grow = false;
    if (parse_number_at(toks, i, &grow)) {
      s.flex_grow = std::max(0.0f, grow);
      got_grow = true;
      float shrink = 1.0f;
      std::size_t save = i;
      if (parse_number_at(toks, i, &shrink)) {
        s.flex_shrink = std::max(0.0f, shrink);
      } else {
        i = save;
      }
    }
    if (i < toks.size()) {
      if (toks[i]->type == CssTokenType::Ident &&
          (ieq(toks[i]->string, u"auto") || ieq(toks[i]->string, u"content"))) {
        s.flex_basis = Length::auto_length();
        ++i;
      } else {
        Length l;
        if (parse_length_at(toks, i, &l, false, true, false)) {
          s.flex_basis = l;
        } else if (got_grow && toks[i]->type == CssTokenType::Number) {
          s.flex_basis = Length::px(0.0f);
        }
      }
    } else if (got_grow) {
      s.flex_basis = Length::px(0.0f);
    }
    return;
  }
  if (prop == u"gap" || prop == u"row-gap" || prop == u"column-gap") {
    Length l;
    std::size_t i = 0;
    if (parse_length_at(toks, i, &l, false, true, false)) {
      s.gap = l;
    }
    return;
  }
  if (prop == u"grid-template-columns" || prop == u"grid-template-rows") {
    std::vector<GridTrack> tracks;
    std::size_t i = 0;
    std::vector<std::vector<u16string>> line_names;
    const bool none = toks.size() == 1 &&
                      toks[0]->type == CssTokenType::Ident &&
                      ieq(toks[0]->string, u"none");
    if (!none) parse_grid_track_list(toks, i, &tracks, 0, &line_names);
    if (line_names.size() < tracks.size() + 1)
      line_names.resize(tracks.size() + 1);
    if (prop == u"grid-template-columns") {
      s.grid_template_columns = std::move(tracks);
      s.grid_column_line_names = std::move(line_names);
    } else {
      s.grid_template_rows = std::move(tracks);
      s.grid_row_line_names = std::move(line_names);
    }
    return;
  }
  if (prop == u"grid-template-areas") {
    std::vector<std::vector<u16string>> rows;
    if (!(toks.size() == 1 && toks[0]->type == CssTokenType::Ident &&
          ieq(toks[0]->string, u"none"))) {
      auto is_space_char = [](char16_t c) {
        return c == u' ' || c == u'\t' || c == u'\r' || c == u'\n' ||
               c == u'\f';
      };
      for (const CssToken* t : toks) {
        if (t->type != CssTokenType::String || rows.size() >= 64) continue;
        std::vector<u16string> cells;
        std::size_t j = 0;
        while (j < t->string.size() && cells.size() < kGridTrackMax) {
          while (j < t->string.size() && is_space_char(t->string[j])) ++j;
          if (j >= t->string.size()) break;
          const std::size_t begin = j;
          while (j < t->string.size() && !is_space_char(t->string[j])) ++j;
          u16string cell = t->string.substr(begin, j - begin);
          bool null_cell =
              std::all_of(cell.begin(), cell.end(), [](char16_t c) {
                return c == u'.';
              });
          cells.push_back(null_cell ? u16string{} : std::move(cell));
        }
        rows.push_back(std::move(cells));
      }
    }
    s.grid_template_areas = std::move(rows);
    return;
  }
  if (prop == u"grid-area") {
    parse_grid_area(toks, &s);
    return;
  }
  if (prop == u"grid-auto-rows") {
    Length l;
    std::size_t i = 0;
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Ident &&
        ieq(toks[0]->string, u"auto")) {
      s.grid_auto_rows = Length::auto_length();
    } else if (parse_length_at(toks, i, &l, false, true, false) &&
               i == toks.size()) {
      s.grid_auto_rows = l;
    }
    return;
  }
  if (prop == u"grid-column" || prop == u"grid-row") {
    GridPlacement placement = parse_grid_placement(toks);
    if (prop == u"grid-column")
      s.grid_column = placement;
    else
      s.grid_row = placement;
    return;
  }
  if (prop == u"grid-column-start" || prop == u"grid-column-end" ||
      prop == u"grid-row-start" || prop == u"grid-row-end") {
    std::size_t i = 0;
    int line = 0, span = 0;
    u16string name;
    if (!parse_grid_line(toks, i, &line, &span, &name)) return;
    const bool column = prop.find(u"column") != u16string::npos;
    const bool start = prop.find(u"start") != u16string::npos;
    GridPlacement& placement = column ? s.grid_column : s.grid_row;
    if (start) {
      placement.start = line;
      placement.start_name = name;
      if (span > 0) placement.span = span;
    } else {
      placement.end = line;
      placement.end_name = name;
      if (span > 0) placement.span = span;
    }
    return;
  }
  if (prop == u"justify-content") {
    if (toks.size() >= 1 && toks[0]->type == CssTokenType::Ident) {
      u16string kw = lower_u16(toks[0]->string);
      if (kw == u"center") s.justify_content = 1;
      else if (kw == u"flex-end" || kw == u"end" || kw == u"right")
        s.justify_content = 2;
      else if (kw == u"space-between") s.justify_content = 3;
      else if (kw == u"space-around" || kw == u"space-evenly")
        s.justify_content = 4;
      else s.justify_content = 0;
    }
    return;
  }
  if (prop == u"align-items") {
    if (toks.size() >= 1 && toks[0]->type == CssTokenType::Ident) {
      u16string kw = lower_u16(toks[0]->string);
      if (kw == u"stretch") s.align_items = 0;
      else if (kw == u"center") s.align_items = 2;
      else if (kw == u"flex-end" || kw == u"end") s.align_items = 3;
      else s.align_items = 1;
    }
    return;
  }
  if (prop == u"float") {
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Ident) {
      u16string kw = lower_u16(toks[0]->string);
      if (kw == u"left") s.float_mode = FloatMode::Left;
      else if (kw == u"right") s.float_mode = FloatMode::Right;
      else s.float_mode = FloatMode::None;
    }
    return;
  }
  if (prop == u"clear") {
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Ident) {
      u16string kw = lower_u16(toks[0]->string);
      if (kw == u"left") s.clear = ClearMode::Left;
      else if (kw == u"right") s.clear = ClearMode::Right;
      else if (kw == u"both") s.clear = ClearMode::Both;
      else s.clear = ClearMode::None;
    }
    return;
  }
  if (prop == u"z-index") {
    if (toks.size() == 1 && toks[0]->type == CssTokenType::Number) {
      s.z_index = static_cast<int>(toks[0]->get_numeric_double());
    } else {
      s.z_index = 0;
    }
    return;
  }
  if (prop == u"list-style-type" || prop == u"list-style") {
    if (prop == u"list-style-type" && toks.size() == 1 &&
        toks[0]->type == CssTokenType::Ident) {
      u16string kw = lower_u16(toks[0]->string);
      if (kw == u"disc") s.list_style_type = ListStyleType::Disc;
      else if (kw == u"circle") s.list_style_type = ListStyleType::Circle;
      else if (kw == u"square") s.list_style_type = ListStyleType::Square;
      else if (kw == u"decimal") s.list_style_type = ListStyleType::Decimal;
      else if (kw == u"none") s.list_style_type = ListStyleType::None;
      return;
    }
    for (const CssToken* t : toks) {
      if (t->type != CssTokenType::Ident) continue;
      u16string kw = lower_u16(t->string);
      if (kw == u"disc") s.list_style_type = ListStyleType::Disc;
      else if (kw == u"circle") s.list_style_type = ListStyleType::Circle;
      else if (kw == u"square") s.list_style_type = ListStyleType::Square;
      else if (kw == u"decimal") s.list_style_type = ListStyleType::Decimal;
      else if (kw == u"none") s.list_style_type = ListStyleType::None;
    }
    return;
  }
  // Unknown properties, custom properties (--*), and unsupported properties
  // (cursor, transform, box-shadow, content, ...) are ignored.
}

void finalize_style(ComputedStyle& s, const StyleContext& ctx,
                    float root_font_size) {
  auto resolve_abs = [&](Length& l) {
    if (l.unit == Length::Unit::Auto || l.has_percent() ||
        l.unit == Length::Unit::Number) {
      return;
    }
    l.value = l.resolve_without_percent(0.0f, s.font_size, root_font_size,
                                       ctx.viewport_width,
                                       ctx.viewport_height);
    l.unit = Length::Unit::Px;
    l.extra_terms.clear();
  };
  for (int k = 0; k < 4; ++k) {
    resolve_abs(s.margin[k]);
    resolve_abs(s.padding[k]);
    resolve_abs(s.border_width[k]);
    if (s.border_style[k] == BorderStyle::None ||
        s.border_style[k] == BorderStyle::Hidden) {
      s.border_width[k] = Length::px(0.0f);
    }
    if (!s.border_color[k].valid) s.border_color[k] = s.color;
  }
  resolve_abs(s.top);
  resolve_abs(s.right);
  resolve_abs(s.bottom);
  resolve_abs(s.left);
  resolve_abs(s.width);
  resolve_abs(s.height);
  resolve_abs(s.min_width);
  resolve_abs(s.max_width);
  resolve_abs(s.min_height);
  resolve_abs(s.max_height);
  resolve_abs(s.text_indent);
  resolve_abs(s.flex_basis);
  resolve_abs(s.gap);
  if (s.line_height_normal) {
    s.line_height = s.font_size * 1.2f;
  } else if (s.line_height_spec.unit == Length::Unit::Number) {
    s.line_height = s.line_height_spec.value * s.font_size;
  } else {
    float v = s.line_height_spec.resolve(s.font_size, s.font_size,
                                         root_font_size, ctx.viewport_width,
                                         ctx.viewport_height);
    s.line_height = v > 0.0f ? v : s.font_size * 1.2f;
  }
}

ComputedStyle initial_style(const ComputedStyle* parent,
                            const StyleContext& ctx) {
  ComputedStyle s;
  s.border_width[0] = s.border_width[1] = s.border_width[2] =
      s.border_width[3] = Length::px(3.0f);
  s.font_size = ctx.root_font_size;
  if (parent != nullptr) {
    s.color = parent->color;
    s.custom_properties = parent->custom_properties;
    s.font_size = parent->font_size;
    s.font_weight = parent->font_weight;
    s.font_style = parent->font_style;
    s.font_family = parent->font_family;
    s.text_align = parent->text_align;
    s.white_space = parent->white_space;
    s.text_indent = parent->text_indent;
    s.visibility = parent->visibility;
    s.list_style_type = parent->list_style_type;
    if (parent->line_height_normal) {
      s.line_height_normal = true;
    } else {
      s.line_height_normal = false;
      s.line_height_spec = Length::px(parent->line_height);
    }
  }
  return s;
}

struct Candidate {
  bool important = false;
  int origin = 0;  // 0 UA, 1 author, 2 inline
  Specificity specificity;
  std::size_t order = 0;
  const CssDeclaration* declaration = nullptr;
};

bool candidate_less(const Candidate& a, const Candidate& b) {
  if (a.important != b.important) return a.important < b.important;
  if (a.origin != b.origin) return a.origin < b.origin;
  if (a.specificity != b.specificity) return a.specificity < b.specificity;
  return a.order < b.order;
}

}  // namespace

// ---- Length / Color --------------------------------------------------------

static float length_unit_to_px(Length::Unit unit, float value, float basis,
                                float font_size, float root_font_size,
                                float viewport_width, float viewport_height) {
  using Unit = Length::Unit;
  switch (unit) {
    case Unit::Auto: return 0.0f;
    case Unit::Px: return value;
    case Unit::Em: return value * font_size;
    case Unit::Rem: return value * root_font_size;
    case Unit::Percent: return value * basis / 100.0f;
    case Unit::Pt: return value * 96.0f / 72.0f;
    case Unit::Pc: return value * 16.0f;
    case Unit::In: return value * 96.0f;
    case Unit::Cm: return value * 96.0f / 2.54f;
    case Unit::Mm: return value * 96.0f / 25.4f;
    case Unit::Q: return value * 96.0f / 101.6f;
    case Unit::Ex: return value * font_size * 0.5f;
    case Unit::Ch: return value * font_size * 0.5f;
    case Unit::Vw: return value * viewport_width / 100.0f;
    case Unit::Vh: return value * viewport_height / 100.0f;
    case Unit::Vmin:
      return value * std::min(viewport_width, viewport_height) / 100.0f;
    case Unit::Vmax:
      return value * std::max(viewport_width, viewport_height) / 100.0f;
    case Unit::Number: return value;
  }
  return 0.0f;
}

float Length::resolve(float basis, float font_size, float root_font_size,
                      float viewport_width, float viewport_height) const {
  float total = length_unit_to_px(unit, value, basis, font_size,
                                  root_font_size, viewport_width,
                                  viewport_height);
  for (const Component& term : extra_terms) {
    total += length_unit_to_px(term.unit, term.value, basis, font_size,
                               root_font_size, viewport_width,
                               viewport_height);
  }
  return total;
}


float Length::resolve_without_percent(float basis, float font_size,
                                      float root_font_size,
                                      float viewport_width,
                                      float viewport_height) const {
  float total = unit == Unit::Percent
                    ? 0.0f
                    : length_unit_to_px(unit, value, basis, font_size,
                                        root_font_size, viewport_width,
                                        viewport_height);
  for (const Component& term : extra_terms) {
    if (term.unit == Unit::Percent) continue;
    total += length_unit_to_px(term.unit, term.value, basis, font_size,
                               root_font_size, viewport_width,
                               viewport_height);
  }
  return total;
}

u16string Length::to_string() const {
  auto num = [](float v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%g", static_cast<double>(v));
    u16string out;
    for (const char* p = buf; *p; ++p) out.push_back(static_cast<char16_t>(*p));
    return out;
  };
  if (!extra_terms.empty()) {
    Length primary = *this;
    primary.extra_terms.clear();
    u16string out = u"calc(" + primary.to_string();
    for (const Component& term : extra_terms) {
      Length extra;
      extra.value = term.value >= 0.0f ? term.value : -term.value;
      extra.unit = term.unit;
      out += term.value >= 0.0f ? u" + " : u" - ";
      out += extra.to_string();
    }
    out += u")";
    return out;
  }
  switch (unit) {
    case Unit::Auto: return u"auto";
    case Unit::Px: return num(value) + u"px";
    case Unit::Em: return num(value) + u"em";
    case Unit::Rem: return num(value) + u"rem";
    case Unit::Percent: return num(value) + u"%";
    case Unit::Pt: return num(value) + u"pt";
    case Unit::Pc: return num(value) + u"pc";
    case Unit::In: return num(value) + u"in";
    case Unit::Cm: return num(value) + u"cm";
    case Unit::Mm: return num(value) + u"mm";
    case Unit::Q: return num(value) + u"Q";
    case Unit::Ex: return num(value) + u"ex";
    case Unit::Ch: return num(value) + u"ch";
    case Unit::Vw: return num(value) + u"vw";
    case Unit::Vh: return num(value) + u"vh";
    case Unit::Vmin: return num(value) + u"vmin";
    case Unit::Vmax: return num(value) + u"vmax";
    case Unit::Number: return num(value);
  }
  return u"0px";
}

Color Color::from_rgba(float r, float g, float b, float a) {
  Color c;
  c.r = clampf(r, 0.0f, 1.0f);
  c.g = clampf(g, 0.0f, 1.0f);
  c.b = clampf(b, 0.0f, 1.0f);
  c.a = clampf(a, 0.0f, 1.0f);
  c.valid = true;
  return c;
}

std::uint32_t Color::argb() const {
  auto ch = [](float v) -> std::uint32_t {
    float f = clampf(v, 0.0f, 1.0f) * 255.0f + 0.5f;
    std::uint32_t i = static_cast<std::uint32_t>(f);
    return i > 255u ? 255u : i;
  };
  return (ch(a) << 24) | (ch(r) << 16) | (ch(g) << 8) | ch(b);
}

// ---- StyleEngine -----------------------------------------------------------

StyleEngine::StyleEngine(const StyleContext& context) : context_(context) {}

const CssStylesheet& StyleEngine::user_agent_stylesheet() {
  static const CssStylesheet sheet = parse_stylesheet(uR"CSS(
html, body, div, p, h1, h2, h3, h4, h5, h6, ul, ol, li, dl, dt, dd,
blockquote, pre, form, fieldset, legend, figure, figcaption, header, footer,
main, nav, section, article, aside, address, center, details, summary, dialog,
menu, dir, hr, table { display: block; }
head, title, meta, link, style, script, base, noscript, template, param,
source, track, col, colgroup { display: none; }
li { display: list-item; }
body { margin: 8px; }
p { margin-top: 1em; margin-bottom: 1em; }
h1 { font-size: 2em; font-weight: bold; margin-top: 0.67em; margin-bottom: 0.67em; }
h2 { font-size: 1.5em; font-weight: bold; margin-top: 0.83em; margin-bottom: 0.83em; }
h3 { font-size: 1.17em; font-weight: bold; margin-top: 1em; margin-bottom: 1em; }
h4 { font-weight: bold; margin-top: 1.33em; margin-bottom: 1.33em; }
h5 { font-size: 0.83em; font-weight: bold; margin-top: 1.67em; margin-bottom: 1.67em; }
h6 { font-size: 0.67em; font-weight: bold; margin-top: 2.33em; margin-bottom: 2.33em; }
ul, ol { margin-top: 1em; margin-bottom: 1em; padding-left: 40px; }
ul, menu, dir { list-style-type: disc; }
ol { list-style-type: decimal; }
dl { margin-top: 1em; margin-bottom: 1em; }
dd { margin-left: 40px; }
blockquote { margin-top: 1em; margin-bottom: 1em; margin-left: 40px; margin-right: 40px; }
pre { white-space: pre; margin-top: 1em; margin-bottom: 1em; }
code, pre, kbd, samp, tt { font-family: monospace; }
b, strong { font-weight: bold; }
i, em, cite, var, dfn { font-style: italic; }
u, ins { text-decoration: underline; }
s, strike, del { text-decoration: line-through; }
small { font-size: 0.83em; }
big { font-size: 1.17em; }
sub { font-size: 0.83em; vertical-align: bottom; }
sup { font-size: 0.83em; vertical-align: top; }
center { text-align: center; }
a:link { color: #0000EE; text-decoration: underline; }
hr { border-top: 1px solid #999999; margin-top: 0.5em; margin-bottom: 0.5em; height: 0; }
img { display: inline-block; }
table { display: table; }
thead { display: table-row-group; }
tbody { display: table-row-group; }
tfoot { display: table-row-group; }
tr { display: table-row; }
td, th { display: table-cell; padding: 1px; }
th { font-weight: bold; text-align: center; }
caption { display: block; text-align: center; }
input, button, select, textarea { display: inline-block; border: 1px solid #767676; padding: 2px 4px; background-color: #FFFFFF; color: #000000; }
input[type=hidden] { display: none; }
button { padding: 2px 8px; text-align: center; }
textarea { white-space: pre-wrap; }
span, a, em, strong, b, i, u, s, small, big, code, kbd, samp, var, cite,
dfn, abbr, acronym, label, q, sub, sup, br, wbr, mark, time, data, del, ins,
font, nobr { display: inline; }
[hidden] { display: none; }
)CSS");
  return sheet;
}

std::vector<CssStyleRule> StyleEngine::flatten_rules(const CssStylesheet& sheet,
                                                     const MediaContext& media) {
  std::vector<CssStyleRule> out;
  for (const CssStyleRule& rule : sheet.rules) out.push_back(rule);
  for (const CssAtRule& at : sheet.at_rules) {
    if (at.name == u"media") {
      if (media_query_matches(at.prelude, media)) {
        CssStylesheet nested;
        nested.rules = at.rules;
        nested.at_rules = at.at_rules;
        auto sub = flatten_rules(nested, media);
        out.insert(out.end(), sub.begin(), sub.end());
      }
    } else if (at.name == u"supports") {
      if (supports_query_matches(at.prelude)) {
        CssStylesheet nested;
        nested.rules = at.rules;
        nested.at_rules = at.at_rules;
        auto sub = flatten_rules(nested, media);
        out.insert(out.end(), sub.begin(), sub.end());
      }
    } else if (at.name == u"layer" || at.name == u"document" ||
               at.name == u"-moz-document") {
      CssStylesheet nested;
      nested.rules = at.rules;
      nested.at_rules = at.at_rules;
      auto sub = flatten_rules(nested, media);
      out.insert(out.end(), sub.begin(), sub.end());
    }
  }
  return out;
}

namespace {

void collect_rule_candidates(const std::vector<CssStyleRule>& rules, int origin,
                             std::size_t* order, const Node& element,
                             std::vector<Candidate>* candidates) {
  for (const CssStyleRule& rule : rules) {
    bool matched = false;
    Specificity best;
    for (const ComplexSelector& sel : rule.selectors.selectors) {
      if (sel.has_pseudo_element()) continue;
      if (!matches_selector(sel, element)) continue;
      matched = true;
      Specificity sp = sel.specificity();
      if (best < sp) best = sp;
    }
    if (!matched) continue;
    for (const CssDeclaration& decl : rule.declarations) {
      Candidate c;
      c.important = decl.important;
      c.origin = origin;
      c.specificity = best;
      c.order = (*order)++;
      c.declaration = &decl;
      candidates->push_back(c);
    }
  }
}

const u16string* find_custom_property(
    const std::vector<std::pair<u16string, u16string>>& props,
    const u16string& name) {
  for (auto it = props.rbegin(); it != props.rend(); ++it) {
    if (it->first == name) return &it->second;
  }
  return nullptr;
}

// Substitutes var(--name[, fallback]) using the element's custom properties.
// EdgeHTML defers property validation for values containing var()
// (ParseOneValueCore 0x18036E0F0); an unresolvable reference makes the
// declaration invalid at computed-value time.
bool substitute_vars(const std::vector<CssToken>& in,
                     const std::vector<std::pair<u16string, u16string>>& props,
                     int depth, std::vector<CssToken>* out) {
  if (depth > 8) return false;  // also breaks reference cycles
  for (std::size_t i = 0; i < in.size(); ++i) {
    const CssToken& token = in[i];
    if (!token.is_function(u"var")) {
      out->push_back(token);
      continue;
    }
    std::size_t end = i + 1;
    int nesting = 1;
    for (; end < in.size(); ++end) {
      if (in[end].type == CssTokenType::Function ||
          in[end].type == CssTokenType::LParen) {
        ++nesting;
      } else if (in[end].type == CssTokenType::RParen && --nesting == 0) {
        break;
      }
    }
    if (end >= in.size()) return false;
    std::size_t comma = end;
    int inner = 0;
    for (std::size_t k = i + 1; k < end; ++k) {
      if (in[k].type == CssTokenType::Function ||
          in[k].type == CssTokenType::LParen) {
        ++inner;
      } else if (in[k].type == CssTokenType::RParen) {
        --inner;
      } else if (inner == 0 && in[k].type == CssTokenType::Comma) {
        comma = k;
        break;
      }
    }
    u16string name = css_tokens_text(in, i + 1, comma);
    while (!name.empty() && name.front() == u' ') name.erase(name.begin());
    while (!name.empty() && name.back() == u' ') name.pop_back();
    const u16string* custom = find_custom_property(props, name);
    if (custom != nullptr) {
      CssTokenizer tokenizer;
      std::vector<CssToken> replacement = tokenizer.tokenize(*custom);
      if (!substitute_vars(replacement, props, depth + 1, out)) return false;
    } else if (comma < end) {
      std::vector<CssToken> fallback(in.begin() + comma + 1, in.begin() + end);
      if (!substitute_vars(fallback, props, depth + 1, out)) return false;
    } else {
      return false;
    }
    i = end;  // skip the closing ')'
  }
  return true;
}

ComputedStyle compute_element_style(
    const Node& element, const ComputedStyle* parent,
    const std::vector<CssStyleRule>& ua_rules,
    const std::vector<CssStyleRule>& author_rules, const StyleContext& ctx,
    float root_font_size) {
  ComputedStyle style = initial_style(parent, ctx);
  std::vector<Candidate> candidates;
  std::size_t order = 0;
  collect_rule_candidates(ua_rules, 0, &order, element, &candidates);
  collect_rule_candidates(author_rules, 1, &order, element, &candidates);
  // Inline style attribute.
  std::vector<CssDeclaration> inline_decls;
  const u16string* style_attr = element.get_attribute(u"style");
  if (style_attr != nullptr &&
      (ctx.csp == nullptr ||
       ctx.csp->allows_style_attribute(utf16_to_utf8(*style_attr)))) {
    inline_decls = parse_declarations(*style_attr);
    for (const CssDeclaration& decl : inline_decls) {
      Candidate c;
      c.important = decl.important;
      c.origin = 2;
      c.specificity = Specificity{1, 0, 0};
      c.order = order++;
      c.declaration = &decl;
      candidates.push_back(c);
    }
  }
  std::stable_sort(candidates.begin(), candidates.end(), candidate_less);
  // Custom properties first (cascade order; later entries win), then apply the
  // remaining declarations with var() substitution.
  for (const Candidate& c : candidates) {
    const u16string& prop = c.declaration->property;
    if (prop.size() >= 2 && prop[0] == u'-' && prop[1] == u'-') {
      style.custom_properties.emplace_back(
          prop, css_tokens_text(c.declaration->value, 0,
                                c.declaration->value.size()));
    }
  }
  for (const Candidate& c : candidates) {
    const u16string& prop = c.declaration->property;
    if (prop.size() >= 2 && prop[0] == u'-' && prop[1] == u'-') continue;
    std::vector<CssToken> value;
    if (!substitute_vars(c.declaration->value, style.custom_properties, 0,
                         &value)) {
      continue;  // invalid at computed-value time
    }
    apply_property(style, prop, value, parent, ctx, root_font_size);
  }
  finalize_style(style, ctx, root_font_size);
  return style;
}

void compute_children(Node* node, const ComputedStyle* parent_style,
                      const std::vector<CssStyleRule>& ua_rules,
                      const std::vector<CssStyleRule>& author_rules,
                      const StyleContext& ctx, float root_font_size,
                      std::unordered_map<const Node*, ComputedStyle>* styles) {
  for (const auto& child : node->children()) {
    if (!child->is_element()) continue;
    ComputedStyle style = compute_element_style(
        *child, parent_style, ua_rules, author_rules, ctx, root_font_size);
    auto inserted = styles->emplace(child.get(), std::move(style));
    compute_children(child.get(), &inserted.first->second, ua_rules,
                     author_rules, ctx, root_font_size, styles);
  }
}

}  // namespace

void StyleEngine::compute(Node* document) {
  styles_.clear();
  if (document == nullptr) return;
  MediaContext media;
  media.width = context_.viewport_width;
  media.height = context_.viewport_height;
  media.print = context_.print;

  std::vector<CssStyleRule> ua_rules =
      flatten_rules(user_agent_stylesheet(), media);
  std::vector<CssStyleRule> author_rules;
  for (const CssStylesheet& sheet : sheets_) {
    auto rules = flatten_rules(sheet, media);
    author_rules.insert(author_rules.end(), rules.begin(), rules.end());
  }

  Node* root = document->document_element();
  if (root == nullptr) return;
  ComputedStyle root_style =
      compute_element_style(*root, nullptr, ua_rules, author_rules, context_,
                            context_.root_font_size);
  float root_font_size = root_style.font_size;
  auto inserted = styles_.emplace(root, std::move(root_style));
  compute_children(root, &inserted.first->second, ua_rules, author_rules,
                   context_, root_font_size, &styles_);
}

const ComputedStyle* StyleEngine::style_for(const Node* node) const {
  auto it = styles_.find(node);
  return it == styles_.end() ? nullptr : &it->second;
}

}  // namespace edgehtml
