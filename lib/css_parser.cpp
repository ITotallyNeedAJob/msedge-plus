// SPDX-License-Identifier: MIT
//
// Portable CSS selector / declaration / stylesheet parser built on top of
// the reconstructed CssTokenizer. Selector matching operates on the DOM node
// tree from dom.h.
#include "edgehtml/css_parser.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <regex>
#include <utility>

#include "edgehtml/dom.h"
#include "edgehtml/form.h"
#include "edgehtml/uri.h"

namespace edgehtml {
namespace {

char16_t ascii_lower_char(char16_t c) {
  return (c >= u'A' && c <= u'Z') ? static_cast<char16_t>(c + 32) : c;
}

u16string ascii_lower(u16string_view s) {
  u16string out;
  out.reserve(s.size());
  for (char16_t c : s) out.push_back(ascii_lower_char(c));
  return out;
}

bool equals_ci(u16string_view a, u16string_view b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (ascii_lower_char(a[i]) != ascii_lower_char(b[i])) return false;
  }
  return true;
}

bool equals_ci(u16string_view a, const char16_t* b) {
  std::size_t n = 0;
  while (b[n] != 0) ++n;
  return equals_ci(a, u16string_view(b, n));
}

bool starts_with(u16string_view s, u16string_view prefix) {
  return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

bool ends_with(u16string_view s, u16string_view suffix) {
  return s.size() >= suffix.size() &&
         s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

bool is_ws(char16_t c) {
  return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' || c == u'\f';
}

u16string int_to_u16(int value) {
  if (value == 0) return u"0";
  bool neg = value < 0;
  unsigned long long v = neg ? static_cast<unsigned long long>(-(long long)value)
                             : static_cast<unsigned long long>(value);
  u16string digits;
  while (v > 0) {
    digits.push_back(static_cast<char16_t>(u'0' + (v % 10)));
    v /= 10;
  }
  if (neg) digits.push_back(u'-');
  std::reverse(digits.begin(), digits.end());
  return digits;
}

u16string trim_ws(u16string_view s) {
  std::size_t b = 0;
  std::size_t e = s.size();
  while (b < e && is_ws(s[b])) ++b;
  while (e > b && is_ws(s[e - 1])) --e;
  return u16string(s.substr(b, e - b));
}

const CssToken& eof_token() {
  static const CssToken token = [] {
    CssToken t;
    t.type = CssTokenType::EndOfFile;
    return t;
  }();
  return token;
}

bool is_at_token(CssTokenType t) {
  switch (t) {
    case CssTokenType::AtImport:
    case CssTokenType::AtPage:
    case CssTokenType::AtMedia:
    case CssTokenType::AtFontFace:
    case CssTokenType::AtCharset:
    case CssTokenType::AtNamespace:
    case CssTokenType::AtKeyframes:
    case CssTokenType::AtViewport:
    case CssTokenType::AtList:
    case CssTokenType::AtUnknown:
    case CssTokenType::AtSupports:
      return true;
    default:
      return false;
  }
}

// ---- Token cursor over a slice --------------------------------------------

struct TokenCursor {
  const std::vector<CssToken>& tokens;
  std::size_t pos;
  std::size_t end;

  bool at_end() const {
    return pos >= end || tokens[pos].type == CssTokenType::EndOfFile;
  }
  const CssToken& peek(std::size_t off = 0) const {
    std::size_t i = pos + off;
    return (i < end) ? tokens[i] : eof_token();
  }
  bool skip_ws() {
    bool any = false;
    while (!at_end() && tokens[pos].type == CssTokenType::Whitespace) {
      ++pos;
      any = true;
    }
    return any;
  }
};

u16string token_value_text(const CssToken& t) {
  switch (t.type) {
    case CssTokenType::String:
    case CssTokenType::Ident:
    case CssTokenType::Hash:
    case CssTokenType::HashId:
      return t.string;
    case CssTokenType::Number:
      return t.number_text;
    case CssTokenType::Percentage:
      return t.number_text + u"%";
    case CssTokenType::Dimension:
      return t.number_text + t.string;
    default:
      return u16string();
  }
}

// Collects tokens up to and including the ')' matching a Function token that
// sits at cursor.pos. Advances past both the Function token and its ')'.
bool collect_function_args(TokenCursor& c, std::vector<CssToken>* args) {
  if (c.at_end() || c.tokens[c.pos].type != CssTokenType::Function) return false;
  int depth = 1;
  ++c.pos;
  while (!c.at_end()) {
    const CssToken& t = c.tokens[c.pos];
    if (t.type == CssTokenType::RParen) {
      ++c.pos;
      if (--depth == 0) return true;
      continue;
    }
    if (t.type == CssTokenType::LParen || t.type == CssTokenType::Function ||
        t.type == CssTokenType::LBrace || t.type == CssTokenType::LBracket) {
      ++depth;
    } else if (t.type == CssTokenType::RBrace ||
               t.type == CssTokenType::RBracket) {
      if (depth > 1) --depth;
    }
    args->push_back(t);
    ++c.pos;
  }
  return false;
}

// ---- Selector parsing ------------------------------------------------------

PseudoClassKind pseudo_kind_from_name(const u16string& name) {
  if (name == u"root") return PseudoClassKind::Root;
  if (name == u"first-child") return PseudoClassKind::FirstChild;
  if (name == u"last-child") return PseudoClassKind::LastChild;
  if (name == u"only-child") return PseudoClassKind::OnlyChild;
  if (name == u"empty") return PseudoClassKind::Empty;
  if (name == u"nth-child") return PseudoClassKind::NthChild;
  if (name == u"nth-last-child") return PseudoClassKind::NthLastChild;
  if (name == u"nth-of-type") return PseudoClassKind::NthOfType;
  if (name == u"nth-last-of-type") return PseudoClassKind::NthLastOfType;
  if (name == u"first-of-type") return PseudoClassKind::FirstOfType;
  if (name == u"last-of-type") return PseudoClassKind::LastOfType;
  if (name == u"only-of-type") return PseudoClassKind::OnlyOfType;
  if (name == u"not") return PseudoClassKind::Not;
  if (name == u"is" || name == u"matches" || name == u"-webkit-any" ||
      name == u"any")
    return PseudoClassKind::Is;
  if (name == u"where") return PseudoClassKind::Where;
  if (name == u"has") return PseudoClassKind::Has;
  if (name == u"link") return PseudoClassKind::Link;
  if (name == u"visited") return PseudoClassKind::Visited;
  if (name == u"hover") return PseudoClassKind::Hover;
  if (name == u"active") return PseudoClassKind::Active;
  if (name == u"focus") return PseudoClassKind::Focus;
  if (name == u"focus-within") return PseudoClassKind::FocusWithin;
  if (name == u"focus-visible") return PseudoClassKind::FocusVisible;
  if (name == u"target") return PseudoClassKind::Target;
  if (name == u"checked") return PseudoClassKind::Checked;
  if (name == u"disabled") return PseudoClassKind::Disabled;
  if (name == u"enabled") return PseudoClassKind::Enabled;
  if (name == u"any-link") return PseudoClassKind::AnyLink;
  if (name == u"lang") return PseudoClassKind::Lang;
  if (name == u"read-write") return PseudoClassKind::ReadWrite;
  if (name == u"read-only") return PseudoClassKind::ReadOnly;
  if (name == u"required") return PseudoClassKind::Required;
  if (name == u"optional") return PseudoClassKind::Optional;
  if (name == u"valid") return PseudoClassKind::Valid;
  if (name == u"invalid") return PseudoClassKind::Invalid;
  return PseudoClassKind::Unknown;
}

// AddPseudoFromPartMap reads off_1812B1760: 63 entries of
// {name, handler}. Entries whose handler is SetPseudoElementPart create a
// pseudo-element part; every other handler creates a pseudo-class part.
enum class PseudoPartKind { Class, Element };

struct PseudoPartEntry {
  const char16_t* name;
  PseudoPartKind kind;
};

constexpr PseudoPartEntry kPseudoPartMap[] = {
    {u"link", PseudoPartKind::Class},
    {u"visited", PseudoPartKind::Class},
    {u"first-letter", PseudoPartKind::Element},
    {u"first-line", PseudoPartKind::Element},
    {u"first-child", PseudoPartKind::Class},
    {u"focus", PseudoPartKind::Class},
    {u"before", PseudoPartKind::Element},
    {u"after", PseudoPartKind::Element},
    {u"active", PseudoPartKind::Class},
    {u"hover", PseudoPartKind::Class},
    {u"empty", PseudoPartKind::Class},
    {u"last-child", PseudoPartKind::Class},
    {u"only-child", PseudoPartKind::Class},
    {u"root", PseudoPartKind::Class},
    {u"first-of-type", PseudoPartKind::Class},
    {u"last-of-type", PseudoPartKind::Class},
    {u"only-of-type", PseudoPartKind::Class},
    {u"enabled", PseudoPartKind::Class},
    {u"disabled", PseudoPartKind::Class},
    {u"checked", PseudoPartKind::Class},
    {u"indeterminate", PseudoPartKind::Class},
    {u"target", PseudoPartKind::Class},
    {u"selection", PseudoPartKind::Element},
    {u"-ms-keyboard-active", PseudoPartKind::Class},
    {u"-ms-input-placeholder", PseudoPartKind::Element},
    {u"-webkit-input-placeholder", PseudoPartKind::Element},
    {u"-ms-clear", PseudoPartKind::Element},
    {u"-webkit-search-cancel-button", PseudoPartKind::Element},
    {u"-webkit-search-decoration", PseudoPartKind::Element},
    {u"-webkit-search-results-decoration", PseudoPartKind::Element},
    {u"-webkit-search-results-button", PseudoPartKind::Element},
    {u"-ms-reveal", PseudoPartKind::Element},
    {u"-ms-expand", PseudoPartKind::Element},
    {u"-ms-browse", PseudoPartKind::Element},
    {u"-ms-check", PseudoPartKind::Element},
    {u"-ms-value", PseudoPartKind::Element},
    {u"-ms-fill", PseudoPartKind::Element},
    {u"-ms-fill-lower", PseudoPartKind::Element},
    {u"-ms-fill-upper", PseudoPartKind::Element},
    {u"-ms-thumb", PseudoPartKind::Element},
    {u"-webkit-slider-thumb", PseudoPartKind::Element},
    {u"-ms-ticks-after", PseudoPartKind::Element},
    {u"-ms-ticks-before", PseudoPartKind::Element},
    {u"-ms-track", PseudoPartKind::Element},
    {u"-ms-tooltip", PseudoPartKind::Element},
    {u"-webkit-scrollbar", PseudoPartKind::Element},
    {u"valid", PseudoPartKind::Class},
    {u"invalid", PseudoPartKind::Class},
    {u"required", PseudoPartKind::Class},
    {u"optional", PseudoPartKind::Class},
    {u"fullscreen", PseudoPartKind::Class},
    {u"-webkit-full-screen", PseudoPartKind::Class},
    {u"backdrop", PseudoPartKind::Element},
    {u"-webkit-autofill", PseudoPartKind::Class},
    {u"-webkit-meter-bar", PseudoPartKind::Element},
    {u"-webkit-meter-inner-element", PseudoPartKind::Element},
    {u"-webkit-meter-optimum-value", PseudoPartKind::Element},
    {u"-webkit-meter-suboptimum-value", PseudoPartKind::Element},
    {u"-webkit-meter-even-less-good-value", PseudoPartKind::Element},
    {u"in-range", PseudoPartKind::Class},
    {u"out-of-range", PseudoPartKind::Class},
    {u"read-write", PseudoPartKind::Class},
    {u"read-only", PseudoPartKind::Class},
};

const PseudoPartEntry* find_pseudo_part(const u16string& name) {
  for (const auto& entry : kPseudoPartMap) {
    if (name == entry.name) return &entry;
  }
  return nullptr;
}

bool parse_selector_list_cursor(TokenCursor& c, SelectorList* out,
                                const NamespaceContext* namespaces,
                                const SelectorParseOptions& options);

bool parse_attribute_selector(TokenCursor& c, AttributeSelector* out,
                               const NamespaceContext* namespaces) {
  // Current token is '['.
  ++c.pos;
  c.skip_ws();
  // Optional namespace prefix (HandleAttributeSelector 0x180437890).
  if (!c.at_end() && c.peek().type == CssTokenType::Pipe) {
    out->namespace_kind = 2;
    ++c.pos;
  } else if (!c.at_end() && c.peek().type == CssTokenType::Star &&
             c.peek(1).type == CssTokenType::Pipe) {
    out->namespace_kind = 1;
    c.pos += 2;
  } else if (!c.at_end() && c.peek().type == CssTokenType::Ident &&
             c.peek(1).type == CssTokenType::Pipe) {
    out->namespace_kind = 3;
    out->namespace_prefix = c.peek().string;
    c.pos += 2;
  }
  if (out->namespace_kind == 3 && namespaces != nullptr) {
    const u16string* uri = namespaces->lookup(out->namespace_prefix);
    if (uri != nullptr) out->namespace_uri = *uri;
  }
  c.skip_ws();
  if (c.at_end() || c.peek().type != CssTokenType::Ident) return false;
  // Keep the case: attribute names are case-sensitive for non-HTML elements
  // (IsCaseSensitiveForAttributes) and folded only when matching HTML.
  out->name = c.peek().string;
  ++c.pos;
  c.skip_ws();
  if (!c.at_end() && c.peek().type == CssTokenType::RBracket) {
    ++c.pos;
    out->op = AttributeOperator::Exists;
    return true;
  }
  if (c.at_end()) return false;
  switch (c.peek().type) {
    case CssTokenType::Equals: out->op = AttributeOperator::Equals; break;
    case CssTokenType::Includes: out->op = AttributeOperator::Includes; break;
    case CssTokenType::DashMatch: out->op = AttributeOperator::DashMatch; break;
    case CssTokenType::PrefixMatch: out->op = AttributeOperator::Prefix; break;
    case CssTokenType::SuffixMatch: out->op = AttributeOperator::Suffix; break;
    case CssTokenType::SubstringMatch:
      out->op = AttributeOperator::Substring;
      break;
    default: return false;
  }
  ++c.pos;
  c.skip_ws();
  if (c.at_end()) return false;
  const CssToken& v = c.peek();
  // EdgeHTML's CssSelectorParser::HandleAttributeSelector (0x180437890)
  // only accepts a string or identifier value, and has no Selectors 4
  // case-sensitivity flag.
  if (v.type != CssTokenType::String && v.type != CssTokenType::Ident)
    return false;
  out->value = token_value_text(v);
  ++c.pos;
  c.skip_ws();
  if (c.at_end() || c.peek().type != CssTokenType::RBracket) return false;
  ++c.pos;
  return true;
}

// EdgeHTML 1809's pseudo map (off_1812B1760, 63 entries, extracted from the
// DLL) plus the explicit handlers contain no :is/:where/:has/:matches/:any/
// :-webkit-any/:focus-within/:focus-visible/:any-link. Unknown pseudo-classes
// make the selector invalid in the original parser.
bool is_email_atext_or_period(char16_t c) {
  if ((c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') ||
      (c >= u'0' && c <= u'9') || c == u'.')
    return true;
  switch (c) {
    case u'!': case u'#': case u'$': case u'%': case u'&': case u'\'':
    case u'*': case u'+': case u'-': case u'/': case u'=': case u'?':
    case u'^': case u'_': case u'`': case u'{': case u'|': case u'}':
    case u'~':
      return true;
    default:
      return false;
  }
}

bool is_email_ldh(char16_t c) {
  return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') ||
         (c >= u'0' && c <= u'9') || c == u'-';
}

// Ported from CInput::ValidateEmail (0x1802E099C): local part of
// atext/period, '@', then LDH labels separated by dots. Note it accepts a
// domain without a dot ("a@b").
bool edge_validate_email(const u16string& text) {
  int state = 0;
  for (char16_t c : text) {
    if (state == 0) {
      if (!is_email_atext_or_period(c)) return false;
      state = 1;
    } else if (state == 1) {
      if (!is_email_atext_or_period(c)) {
        if (c != u'@') return false;
        state = 2;
      }
    } else if (state == 2 || state == 4) {
      state = is_email_ldh(c) ? 3 : 5;
      if (state == 5) return false;
    } else if (state == 3) {
      if (c == u'.')
        state = 4;
      else if (!is_email_ldh(c))
        return false;
    } else {
      return false;
    }
  }
  return state == 3;
}

bool parse_compound_cursor(TokenCursor& c, CompoundSelector* out,
                           const NamespaceContext* namespaces,
                           const SelectorParseOptions& options);

bool parse_pseudo(TokenCursor& c, CompoundSelector* out,
                  const NamespaceContext* namespaces,
                  const SelectorParseOptions& options) {
  // Current token is ':'.
  ++c.pos;
  if (c.at_end()) return false;
  if (c.peek().type == CssTokenType::Colon) {
    // Pseudo-element.
    ++c.pos;
    if (c.at_end()) return false;
    const CssToken& t = c.peek();
    // After "::" the part map must create a pseudo-element part; the
    // selector's pseudo-element flag is checked at the end of
    // HandlePseudoSelector. No function-form entry is a pseudo-element.
    if (t.type == CssTokenType::Ident) {
      const u16string name = ascii_lower(t.string);
      const PseudoPartEntry* part = find_pseudo_part(name);
      if (part == nullptr || part->kind != PseudoPartKind::Element)
        return false;
      out->pseudo_element = name;
      ++c.pos;
      return true;
    }
    return false;
  }
  const CssToken& t = c.peek();
  if (t.type == CssTokenType::Ident) {
    u16string name = ascii_lower(t.string);
    ++c.pos;
    const PseudoPartEntry* part = find_pseudo_part(name);
    if (part == nullptr) return false;
    // Legacy single-colon pseudo-elements (:before, :first-line, ...).
    if (part->kind == PseudoPartKind::Element) {
      out->pseudo_element = name;
      return true;
    }
    PseudoClass p;
    p.name = name;
    p.kind = pseudo_kind_from_name(name);
    // HandleLangPseudoSelector (0x1804F39E8) rejects a second :lang() in the
    // same compound selector (selector flag bit 2).
    if (p.kind == PseudoClassKind::Lang) {
      for (const PseudoClass& existing : out->pseudo_classes) {
        if (existing.kind == PseudoClassKind::Lang) return false;
      }
    }
    out->pseudo_classes.push_back(std::move(p));
    return true;
  }
  if (t.type == CssTokenType::Function) {
    u16string name = ascii_lower(t.string);
    // HandlePseudoSelector (0x18034E2F0) accepts -ms-lang as an alias of
    // :lang().
    if (name == u"-ms-lang") name = u"lang";
    // Legacy :-xpath-any(): only with the XPath flag (this+74). It builds a
    // CAnySelectorPart from a comma-separated list of simple selectors;
    // an empty list is valid and matches nothing.
    if (name == u"-xpath-any") {
      if (!options.legacy_xpath_any) return false;
      std::vector<CssToken> args;
      if (!collect_function_args(c, &args)) return false;
      auto list = std::make_shared<SelectorList>();
      TokenCursor sub{args, 0, args.size()};
      sub.skip_ws();
      while (!sub.at_end()) {
        CompoundSelector compound;
        if (!parse_compound_cursor(sub, &compound, namespaces, options))
          return false;
        ComplexSelector complex;
        complex.parts.push_back(
            SelectorPart{std::move(compound), SelectorCombinator::None});
        list->selectors.push_back(std::move(complex));
        sub.skip_ws();
        if (sub.at_end()) break;
        if (sub.peek().type != CssTokenType::Comma) return false;
        ++sub.pos;
        sub.skip_ws();
      }
      PseudoClass p;
      p.name = name;
      p.kind = PseudoClassKind::Is;
      p.selectors = list;
      out->pseudo_classes.push_back(std::move(p));
      return true;
    }
    // HandlePseudoSelector only builds parts for these function forms;
    // every other function pseudo is an error (E_FAIL).
    if (name != u"lang" && name != u"not" && name != u"nth-child" &&
        name != u"nth-last-child" && name != u"nth-of-type" &&
        name != u"nth-last-of-type") {
      return false;
    }
    std::vector<CssToken> args;
    if (!collect_function_args(c, &args)) return false;
    PseudoClass p;
    p.name = name;
    p.kind = pseudo_kind_from_name(name);
    switch (p.kind) {
      case PseudoClassKind::Not:
      case PseudoClassKind::Is:
      case PseudoClassKind::Where:
      case PseudoClassKind::Has: {
        TokenCursor sub{args, 0, args.size()};
        sub.skip_ws();
        // :has() accepts relative selectors; strip a leading combinator.
        if (p.kind == PseudoClassKind::Has && !sub.at_end() &&
            (sub.peek().type == CssTokenType::Greater ||
             sub.peek().type == CssTokenType::Plus ||
             sub.peek().type == CssTokenType::Tilde)) {
          ++sub.pos;
          sub.skip_ws();
        }
        if (p.kind == PseudoClassKind::Not) {
          // HandlePseudoSelector (0x18034E2F0) parses exactly one simple
          // selector sequence inside :not(): no comma list, no combinator.
          CompoundSelector compound;
          if (!parse_compound_cursor(sub, &compound, namespaces, options)) return false;
          sub.skip_ws();
          if (!sub.at_end()) return false;
          auto list = std::make_shared<SelectorList>();
          ComplexSelector complex;
          complex.parts.push_back(
              SelectorPart{std::move(compound), SelectorCombinator::None});
          list->selectors.push_back(std::move(complex));
          p.selectors = list;
        } else {
          auto list = std::make_shared<SelectorList>();
          if (parse_selector_list_cursor(sub, list.get(), namespaces, options))
            p.selectors = list;
        }
        break;
      }
      case PseudoClassKind::NthChild:
      case PseudoClassKind::NthLastChild:
      case PseudoClassKind::NthOfType:
      case PseudoClassKind::NthLastOfType: {
        u16string text = css_tokens_text(args, 0, args.size());
        // css_tokens_text drops leading whitespace; EdgeHTML's token
        // accumulator keeps it (and LoadParam rejects it).
        if (!args.empty() && args.front().type == CssTokenType::Whitespace)
          text.insert(text.begin(), u' ');
        // EdgeHTML's accumulator never appends the trailing whitespace token.
        while (!text.empty() && text.back() == u' ') text.pop_back();
        if (!parse_nth_expression(text, &p.nth_a, &p.nth_b)) return false;
        break;
      }
      case PseudoClassKind::Lang: {
        p.argument = trim_ws(css_tokens_text(args, 0, args.size()));
        break;
      }
      default: {
        p.argument = trim_ws(css_tokens_text(args, 0, args.size()));
        break;
      }
    }
    if (p.kind == PseudoClassKind::Lang) {
      for (const PseudoClass& existing : out->pseudo_classes) {
        if (existing.kind == PseudoClassKind::Lang) return false;
      }
    }
    out->pseudo_classes.push_back(std::move(p));
    return true;
  }
  return false;
}

bool parse_compound_cursor(TokenCursor& c, CompoundSelector* out,
                           const NamespaceContext* namespaces,
                           const SelectorParseOptions& options) {
  *out = CompoundSelector{};
  bool any = false;
  c.skip_ws();

  // Optional type selector (with optional namespace prefix: ns|E, *|E, |E).
  // HandleNamespaceAndElementName (0x1803700D0) resolves the prefix through
  // the namespace context and applies the default namespace to unprefixed
  // selectors (universal included).
  if (!c.at_end()) {
    const CssToken& t = c.peek();
    bool have_name = false;
    if (t.type == CssTokenType::Pipe) {
      out->namespace_kind = 2;  // |E: no namespace
      ++c.pos;
      if (c.at_end() || (c.peek().type != CssTokenType::Ident &&
                         c.peek().type != CssTokenType::Star))
        return false;
      have_name = true;
    } else if ((t.type == CssTokenType::Ident ||
                t.type == CssTokenType::Star) &&
               c.peek(1).type == CssTokenType::Pipe &&
               (c.peek(2).type == CssTokenType::Ident ||
                c.peek(2).type == CssTokenType::Star)) {
      if (t.type == CssTokenType::Star) {
        out->namespace_kind = 1;  // *|E
      } else {
        out->namespace_kind = 3;  // ns|E
        out->namespace_prefix = t.string;
      }
      c.pos += 2;
      have_name = true;
    } else if (t.type == CssTokenType::Ident ||
               t.type == CssTokenType::Star) {
      have_name = true;
    }
    if (have_name) {
      if (c.peek().type == CssTokenType::Ident) {
        out->has_type = true;
        out->type_name = c.peek().string;
      }
      ++c.pos;
      any = true;
      if (out->namespace_kind == 3) {
        const u16string* uri =
            namespaces != nullptr
                ? namespaces->lookup(out->namespace_prefix)
                : nullptr;
        // Undeclared prefix: LookupNamespaceAtomAndURI returns false and the
        // original parser rejects the selector.
        if (uri == nullptr) return false;
        out->namespace_uri = *uri;
      } else if (out->namespace_kind == 0 && namespaces != nullptr &&
                 !namespaces->default_uri.empty()) {
        out->namespace_uri = namespaces->default_uri;
      }
    }
  }

  while (!c.at_end()) {
    const CssToken& t = c.peek();
    if (t.type == CssTokenType::Dot) {
      ++c.pos;
      if (c.at_end() || c.peek().type != CssTokenType::Ident) return false;
      out->classes.push_back(ascii_lower(c.peek().string));
      ++c.pos;
      any = true;
    } else if (t.type == CssTokenType::HashId ||
               t.type == CssTokenType::Hash) {
      if (!out->id.empty()) return false;
      out->id = t.string;
      ++c.pos;
      any = true;
    } else if (t.type == CssTokenType::LBracket) {
      AttributeSelector attr;
      if (!parse_attribute_selector(c, &attr, namespaces)) return false;
      out->attributes.push_back(std::move(attr));
      any = true;
    } else if (t.type == CssTokenType::Colon) {
      if (!out->pseudo_element.empty()) {
        // HandleSimpleSelectorSequenceAfterPseudoElement (0x1804E05B0):
        // after a pseudo-element only :hover, :active and :checked are
        // accepted (the per-kind allowance table is not fully resolved).
        ++c.pos;
        if (c.at_end() || c.peek().type != CssTokenType::Ident) return false;
        const u16string name = ascii_lower(c.peek().string);
        if (name != u"hover" && name != u"active" && name != u"checked")
          return false;
        PseudoClass p;
        p.name = name;
        p.kind = pseudo_kind_from_name(name);
        out->pseudo_classes.push_back(std::move(p));
        ++c.pos;
        any = true;
        continue;
      }
      if (!parse_pseudo(c, out, namespaces, options)) return false;
      any = true;
    } else {
      break;
    }
  }
  return any;
}

bool parse_complex_cursor(TokenCursor& c, ComplexSelector* out,
                          const NamespaceContext* namespaces,
                          const SelectorParseOptions& options) {
  out->parts.clear();
  c.skip_ws();
  if (c.at_end()) return false;
  CompoundSelector first;
  if (!parse_compound_cursor(c, &first, namespaces, options)) return false;
  out->parts.push_back(SelectorPart{std::move(first), SelectorCombinator::None});

  while (true) {
    bool had_ws = c.skip_ws();
    if (c.at_end() || c.peek().type == CssTokenType::Comma) break;
    SelectorCombinator comb = SelectorCombinator::Descendant;
    if (c.peek().type == CssTokenType::Greater) {
      comb = SelectorCombinator::Child;
      ++c.pos;
      c.skip_ws();
    } else if (c.peek().type == CssTokenType::Plus) {
      comb = SelectorCombinator::AdjacentSibling;
      ++c.pos;
      c.skip_ws();
    } else if (c.peek().type == CssTokenType::Tilde) {
      comb = SelectorCombinator::GeneralSibling;
      ++c.pos;
      c.skip_ws();
    } else if (!had_ws) {
      return false;
    }
    if (c.at_end() || c.peek().type == CssTokenType::Comma) return false;
    CompoundSelector next;
    if (!parse_compound_cursor(c, &next, namespaces, options)) return false;
    out->parts.push_back(SelectorPart{std::move(next), comb});
    // VerifySelector (0x18051C1E0) walks at most 0x40 parts per complex
    // selector and returns E_FAIL beyond that.
    if (out->parts.size() > 0x40) return false;
  }
  return !out->parts.empty();
}

bool parse_selector_list_cursor(TokenCursor& c, SelectorList* out,
                                const NamespaceContext* namespaces,
                                const SelectorParseOptions& options) {
  out->selectors.clear();
  c.skip_ws();
  if (c.at_end()) return false;
  while (true) {
    ComplexSelector sel;
    if (!parse_complex_cursor(c, &sel, namespaces, options)) return false;
    out->selectors.push_back(std::move(sel));
    c.skip_ws();
    if (!c.at_end() && c.peek().type == CssTokenType::Comma) {
      ++c.pos;
      c.skip_ws();
      if (c.at_end()) return false;  // trailing comma invalidates selector list
      continue;
    }
    break;
  }
  return !c.at_end() ? false : !out->selectors.empty();
}

// ---- Serialization helpers -------------------------------------------------

void append_compound(const CompoundSelector& c, u16string& out) {
  if (c.namespace_kind == 1) out += u"*|";
  else if (c.namespace_kind == 2) out += u"|";
  else if (c.namespace_kind == 3) {
    out += c.namespace_prefix;
    out += u"|";
  }
  if (c.has_type) {
    out += c.type_name;
  } else if (c.id.empty() && c.classes.empty() && c.attributes.empty() &&
             c.pseudo_classes.empty() && c.pseudo_element.empty()) {
    out += u"*";
  }
  if (!c.id.empty()) {
    out += u"#";
    out += c.id;
  }
  for (const u16string& cls : c.classes) {
    out += u".";
    out += cls;
  }
  for (const AttributeSelector& a : c.attributes) {
    out += u"[";
    if (a.namespace_kind == 1) out += u"*|";
    else if (a.namespace_kind == 2) out += u"|";
    else if (a.namespace_kind == 3) out += a.namespace_prefix + u"|";
    out += a.name;
    switch (a.op) {
      case AttributeOperator::Exists: break;
      case AttributeOperator::Equals: out += u"="; break;
      case AttributeOperator::Includes: out += u"~="; break;
      case AttributeOperator::DashMatch: out += u"|="; break;
      case AttributeOperator::Prefix: out += u"^="; break;
      case AttributeOperator::Suffix: out += u"$="; break;
      case AttributeOperator::Substring: out += u"*="; break;
    }
    if (a.op != AttributeOperator::Exists) {
      out += u"\"";
      out += a.value;
      out += u"\"";
      if (a.case_insensitive) out += u" i";
    }
    out += u"]";
  }
  for (const PseudoClass& p : c.pseudo_classes) {
    out += u":";
    out += p.name;
    if (p.kind == PseudoClassKind::NthChild ||
        p.kind == PseudoClassKind::NthLastChild ||
        p.kind == PseudoClassKind::NthOfType ||
        p.kind == PseudoClassKind::NthLastOfType) {
      out += u"(";
      out += int_to_u16(p.nth_a) + u"n";
      if (p.nth_b >= 0) out += u"+";
      out += int_to_u16(p.nth_b);
      out += u")";
    } else if (p.selectors) {
      out += u"(";
      out += p.selectors->to_string();
      out += u")";
    } else if (!p.argument.empty()) {
      out += u"(";
      out += p.argument;
      out += u")";
    }
  }
  if (!c.pseudo_element.empty()) {
    out += u"::";
    out += c.pseudo_element;
  }
}

// ---- Declaration / stylesheet parsing -------------------------------------

bool is_valid_property_name(u16string_view name) {
  if (name.empty()) return false;
  bool all_ok = true;
  for (char16_t c : name) {
    bool ok = (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') ||
              (c >= u'0' && c <= u'9') || c == u'-' || c == u'_' || c >= 0x80;
    if (!ok) {
      all_ok = false;
      break;
    }
  }
  return all_ok;
}

// Ported from CssParser::ParseKeyframeSelector (0x18041BDD0): a comma
// separated list of `from`, `to` or percentages (plain numbers only when the
// caller allows them). A leading/trailing/double comma and any other token
// invalidate the list.
bool parse_keyframe_selector_list(const std::vector<CssToken>& tokens,
                                  std::size_t begin, std::size_t end,
                                  bool allow_numbers,
                                  std::vector<float>* out) {
  TokenCursor c{tokens, begin, end};
  bool negative = false;
  bool expecting = true;
  while (true) {
    c.skip_ws();
    if (c.at_end()) break;
    const CssToken& t = c.peek();
    if (t.type == CssTokenType::Comma) {
      if (!expecting) {
        expecting = true;
        ++c.pos;
        continue;
      }
      break;
    }
    if (t.type == CssTokenType::Ident && expecting) {
      if (negative) return false;
      const u16string name = ascii_lower(t.string);
      if (name == u"from") {
        out->push_back(0.0f);
      } else if (name == u"to") {
        out->push_back(1.0f);
      } else {
        return false;
      }
      negative = false;
      expecting = false;
      ++c.pos;
      continue;
    }
    if (allow_numbers && t.type == CssTokenType::Number && expecting) {
      double v = t.get_numeric_double();
      if (negative) v = -v;
      out->push_back(static_cast<float>(v));
      negative = false;
      expecting = false;
      ++c.pos;
      continue;
    }
    if (t.type == CssTokenType::Percentage && expecting) {
      double v = t.get_numeric_double() / 100.0;
      if (negative) v = -v;
      out->push_back(static_cast<float>(v));
      negative = false;
      expecting = false;
      ++c.pos;
      continue;
    }
    if (t.type == CssTokenType::Minus && expecting) {
      if (negative) return false;
      negative = true;
      ++c.pos;
      continue;
    }
    break;
  }
  return !expecting;
}

void parse_keyframes_block(const std::vector<CssToken>& tokens,
                           std::size_t begin, std::size_t end,
                           std::vector<CssKeyframeRule>* out) {
  std::size_t i = begin;
  while (i < end) {
    while (i < end && tokens[i].type == CssTokenType::Whitespace) ++i;
    if (i >= end || tokens[i].type == CssTokenType::EndOfFile) break;
    std::size_t brace = i;
    while (brace < end && tokens[brace].type != CssTokenType::LBrace &&
           tokens[brace].type != CssTokenType::EndOfFile) {
      ++brace;
    }
    if (brace >= end || tokens[brace].type != CssTokenType::LBrace) break;
    std::size_t block_end = brace + 1;
    int depth = 1;
    while (block_end < end && depth > 0) {
      const CssTokenType type = tokens[block_end].type;
      if (type == CssTokenType::LBrace) ++depth;
      else if (type == CssTokenType::RBrace) --depth;
      ++block_end;
    }
    const std::size_t close = depth == 0 ? block_end - 1 : block_end;
    CssKeyframeRule frame;
    if (parse_keyframe_selector_list(tokens, i, brace, false,
                                     &frame.selectors)) {
      parse_declaration_list(tokens, brace + 1, close, &frame.declarations);
      out->push_back(std::move(frame));
    }
    i = block_end;
  }
}

void parse_namespace_rule(const std::vector<CssToken>& prelude,
                          NamespaceContext* out) {
  std::size_t i = 0;
  while (i < prelude.size() && prelude[i].type == CssTokenType::Whitespace)
    ++i;
  u16string prefix;
  if (i < prelude.size() && prelude[i].type == CssTokenType::Ident) {
    prefix = prelude[i].string;
    ++i;
    while (i < prelude.size() && prelude[i].type == CssTokenType::Whitespace)
      ++i;
  }
  if (i >= prelude.size()) return;
  const CssToken& uri = prelude[i];
  if (uri.type != CssTokenType::Uri && uri.type != CssTokenType::String) return;
  if (prefix.empty()) {
    out->default_uri = uri.string;
    return;
  }
  for (auto& entry : out->prefixes) {
    if (entry.first == prefix) {
      entry.second = uri.string;
      return;
    }
  }
  out->prefixes.emplace_back(prefix, uri.string);
}

void parse_stylesheet_range(const std::vector<CssToken>& tokens,
                            std::size_t begin, std::size_t end,
                            CssStylesheet* out,
                            NamespaceContext* inherited = nullptr) {
  NamespaceContext local;
  NamespaceContext& namespaces =
      inherited != nullptr ? *inherited : local;
  // @namespace is only valid before all other rules except @charset/@import.
  bool namespace_allowed = inherited == nullptr;
  std::size_t i = begin;
  while (i < end) {
    while (i < end && (tokens[i].type == CssTokenType::Whitespace ||
                       tokens[i].type == CssTokenType::CDO ||
                       tokens[i].type == CssTokenType::CDC ||
                       tokens[i].type == CssTokenType::Semicolon)) {
      ++i;
    }
    if (i >= end || tokens[i].type == CssTokenType::EndOfFile) break;

    if (is_at_token(tokens[i].type)) {
      CssAtRule rule;
      rule.name = ascii_lower(tokens[i].string);
      ++i;
      std::size_t pstart = i;
      int depth = 0;
      while (i < end) {
        const CssToken& x = tokens[i];
        if (x.type == CssTokenType::EndOfFile) break;
        if (depth == 0 && (x.type == CssTokenType::LBrace ||
                           x.type == CssTokenType::Semicolon ||
                           x.type == CssTokenType::RBrace)) {
          break;
        }
        depth += x.nesting_depth_change();
        if (depth < 0) depth = 0;
        ++i;
      }
      std::size_t pbegin = pstart, pend = i;
      while (pbegin < pend && tokens[pbegin].type == CssTokenType::Whitespace) ++pbegin;
      while (pend > pbegin && tokens[pend - 1].type == CssTokenType::Whitespace) --pend;
      rule.prelude.assign(tokens.begin() + static_cast<std::ptrdiff_t>(pbegin),
                          tokens.begin() + static_cast<std::ptrdiff_t>(pend));

      if (i < end && tokens[i].type == CssTokenType::LBrace) {
        rule.has_block = true;
        ++i;
        std::size_t bstart = i;
        int bdepth = 1;
        while (i < end && bdepth > 0) {
          const CssToken& x = tokens[i];
          if (x.type == CssTokenType::EndOfFile) break;
          if (x.type == CssTokenType::LBrace) {
            ++bdepth;
          } else if (x.type == CssTokenType::RBrace) {
            --bdepth;
            if (bdepth == 0) break;
          }
          ++i;
        }
        std::size_t bend = i;
        if (i < end && tokens[i].type == CssTokenType::RBrace) ++i;
        rule.block.assign(tokens.begin() + static_cast<std::ptrdiff_t>(bstart),
                          tokens.begin() + static_cast<std::ptrdiff_t>(bend));
        if (rule.name == u"media" || rule.name == u"supports" ||
            rule.name == u"document" || rule.name == u"layer" ||
            rule.name == u"-moz-document") {
          CssStylesheet nested;
          parse_stylesheet_range(tokens, bstart, bend, &nested, &namespaces);
          rule.rules = std::move(nested.rules);
          rule.at_rules = std::move(nested.at_rules);
        } else if (rule.name == u"font-face" || rule.name == u"page" ||
                   rule.name == u"viewport" || rule.name == u"-ms-viewport") {
          parse_declaration_list(tokens, bstart, bend, &rule.declarations);
        } else if (rule.name == u"keyframes" ||
                   rule.name == u"-webkit-keyframes") {
          parse_keyframes_block(tokens, bstart, bend, &rule.keyframes);
        }
      } else if (i < end && tokens[i].type == CssTokenType::Semicolon) {
        ++i;
      }
      if (rule.name == u"namespace") {
        if (namespace_allowed) parse_namespace_rule(rule.prelude, &namespaces);
      } else if (rule.name != u"charset" && rule.name != u"import") {
        namespace_allowed = false;
      }
      out->at_rules.push_back(std::move(rule));
      continue;
    }

    // Qualified rule.
    std::size_t sstart = i;
    int depth = 0;
    while (i < end) {
      const CssToken& x = tokens[i];
      if (x.type == CssTokenType::EndOfFile) break;
      if (depth == 0 && (x.type == CssTokenType::LBrace ||
                         x.type == CssTokenType::Semicolon ||
                         x.type == CssTokenType::RBrace)) {
        break;
      }
      depth += x.nesting_depth_change();
      if (depth < 0) depth = 0;
      ++i;
    }
    std::size_t send = i;
    if (i < end && tokens[i].type == CssTokenType::LBrace) {
      ++i;
      std::size_t bstart = i;
      int bdepth = 1;
      while (i < end && bdepth > 0) {
        const CssToken& x = tokens[i];
        if (x.type == CssTokenType::EndOfFile) break;
        if (x.type == CssTokenType::LBrace) {
          ++bdepth;
        } else if (x.type == CssTokenType::RBrace) {
          --bdepth;
          if (bdepth == 0) break;
        }
        ++i;
      }
      std::size_t bend = i;
      if (i < end && tokens[i].type == CssTokenType::RBrace) ++i;
      SelectorList sels;
      std::vector<CssDeclaration> decls;
      namespace_allowed = false;
      if (parse_selector_list_tokens(tokens, sstart, send, &sels,
                                     &namespaces)) {
        parse_declaration_list(tokens, bstart, bend, &decls);
        CssStyleRule rule;
        rule.selectors = std::move(sels);
        rule.declarations = std::move(decls);
        out->rules.push_back(std::move(rule));
      }
    } else {
      // Stray token or block-less rule: skip it.
      if (i == sstart) {
        ++i;
      } else if (i < end) {
        ++i;
      }
    }
  }
  if (inherited == nullptr) out->namespaces = std::move(local);
}

// ---- Media query helpers ---------------------------------------------------

float media_length_px(const CssToken& number_token, const CssToken& unit_token,
                      bool* ok) {
  *ok = true;
  double value = number_token.get_numeric_double();
  if (unit_token.type == CssTokenType::Number) return static_cast<float>(value);
  if (unit_token.type == CssTokenType::Dimension) {
    u16string unit = ascii_lower(unit_token.string);
    if (unit == u"px") return static_cast<float>(value);
    if (unit == u"em" || unit == u"rem") return static_cast<float>(value * 16.0);
    if (unit == u"pt") return static_cast<float>(value * 96.0 / 72.0);
    if (unit == u"pc") return static_cast<float>(value * 16.0);
    if (unit == u"in") return static_cast<float>(value * 96.0);
    if (unit == u"cm") return static_cast<float>(value * 96.0 / 2.54);
    if (unit == u"mm") return static_cast<float>(value * 96.0 / 25.4);
    if (unit == u"q") return static_cast<float>(value * 96.0 / 101.6);
  }
  *ok = false;
  return 0.0f;
}

// Evaluates a parenthesized media feature from tokens[begin..end) where the
// outer parentheses have already been stripped.
bool eval_media_feature(const std::vector<CssToken>& tokens,
                        std::size_t begin, std::size_t end,
                        const MediaContext& ctx) {
  std::vector<std::size_t> significant;
  for (std::size_t i = begin; i < end; ++i) {
    if (tokens[i].type != CssTokenType::Whitespace) significant.push_back(i);
  }
  if (significant.empty()) return false;
  const CssToken& name_tok = tokens[significant[0]];
  if (name_tok.type != CssTokenType::Ident) return false;
  u16string name = ascii_lower(name_tok.string);
  if (significant.size() == 1) {
    if (name == u"color" || name == u"grid" || name == u"hover") return true;
    return false;
  }
  if (significant.size() < 3 || tokens[significant[1]].type != CssTokenType::Colon)
    return false;
  const CssToken& val = tokens[significant[2]];
  if (name == u"orientation") {
    if (val.type != CssTokenType::Ident) return false;
    bool landscape = ctx.width >= ctx.height;
    return equals_ci(val.string, landscape ? u"landscape" : u"portrait");
  }
  bool ok = false;
  float px = 0.0f;
  if (val.type == CssTokenType::Number || val.type == CssTokenType::Dimension) {
    px = media_length_px(val, val, &ok);
  } else if (val.type == CssTokenType::Percentage) {
    px = static_cast<float>(val.get_numeric_double()) / 100.0f * ctx.width;
    ok = true;
  }
  if (!ok) return false;
  if (name == u"min-width" || name == u"width")
    return name == u"width" ? ctx.width == px : ctx.width >= px;
  if (name == u"max-width") return ctx.width <= px;
  if (name == u"min-height" || name == u"height")
    return name == u"height" ? ctx.height == px : ctx.height >= px;
  if (name == u"max-height") return ctx.height <= px;
  if (name == u"min-device-width") return ctx.width >= px;
  if (name == u"max-device-width") return ctx.width <= px;
  if (name == u"min-device-height") return ctx.height >= px;
  if (name == u"max-device-height") return ctx.height <= px;
  return false;
}

bool eval_media_query(const std::vector<CssToken>& tokens,
                      std::size_t begin, std::size_t end,
                      const MediaContext& ctx) {
  std::size_t i = begin;
  auto skip_ws = [&]() {
    while (i < end && tokens[i].type == CssTokenType::Whitespace) ++i;
  };
  skip_ws();
  bool negate = false;
  if (i < end && tokens[i].type == CssTokenType::Ident &&
      equals_ci(tokens[i].string, u"not")) {
    negate = true;
    ++i;
    skip_ws();
  } else if (i < end && tokens[i].type == CssTokenType::Ident &&
             equals_ci(tokens[i].string, u"only")) {
    ++i;
    skip_ws();
  }
  if (i >= end) return false;

  bool result = true;
  bool saw_condition = false;
  if (tokens[i].type == CssTokenType::Ident) {
    u16string type = ascii_lower(tokens[i].string);
    if (type == u"all") {
      result = true;
    } else if (type == u"screen") {
      result = !ctx.print;
    } else if (type == u"print") {
      result = ctx.print;
    } else {
      result = false;  // unknown media type
    }
    saw_condition = true;
    ++i;
    skip_ws();
    if (i < end && tokens[i].type == CssTokenType::Ident &&
        equals_ci(tokens[i].string, u"and")) {
      ++i;
      skip_ws();
    } else if (i < end) {
      // Trailing garbage.
      return false;
    }
  }

  // Conditions: sequences of "(feature)" joined by "and".
  while (i < end) {
    if (tokens[i].type == CssTokenType::Ident &&
        equals_ci(tokens[i].string, u"and")) {
      ++i;
      skip_ws();
      continue;
    }
    if (tokens[i].type == CssTokenType::LParen) {
      int depth = 1;
      std::size_t fstart = i + 1;
      ++i;
      while (i < end && depth > 0) {
        if (tokens[i].type == CssTokenType::LParen) ++depth;
        else if (tokens[i].type == CssTokenType::RParen) {
          --depth;
          if (depth == 0) break;
        }
        ++i;
      }
      std::size_t fend = i;
      if (i < end && tokens[i].type == CssTokenType::RParen) ++i;
      bool feature = eval_media_feature(tokens, fstart, fend, ctx);
      result = result && feature;
      saw_condition = true;
      skip_ws();
      continue;
    }
    // Unexpected token: ignore the rest of the query.
    break;
  }
  if (!saw_condition) return false;
  return negate ? !result : result;
}

bool is_known_supported_property(u16string_view prop) {
  static const char16_t* kProps[] = {
      u"display", u"position", u"top", u"right", u"bottom", u"left",
      u"width", u"height", u"min-width", u"max-width", u"min-height",
      u"max-height", u"margin", u"margin-top", u"margin-right",
      u"margin-bottom", u"margin-left", u"padding", u"padding-top",
      u"padding-right", u"padding-bottom", u"padding-left", u"border",
      u"border-width", u"border-style", u"border-color", u"border-top",
      u"border-right", u"border-bottom", u"border-left", u"border-radius",
      u"box-sizing", u"color", u"background", u"background-color",
      u"font", u"font-size", u"font-family", u"font-weight", u"font-style",
      u"line-height", u"text-align", u"text-decoration", u"text-indent",
      u"white-space", u"vertical-align", u"overflow", u"visibility",
      u"opacity", u"flex", u"flex-direction", u"justify-content",
      u"align-items", u"flex-wrap", u"flex-grow", u"flex-shrink",
      u"flex-basis", u"gap", u"float", u"clear", u"z-index",
      u"list-style", u"list-style-type", u"cursor", u"transform",
      u"box-shadow", u"text-shadow", u"content", u"word-wrap",
      u"overflow-wrap", u"letter-spacing", u"text-transform",
  };
  for (const char16_t* p : kProps) {
    if (equals_ci(prop, p)) return true;
  }
  return false;
}

}  // namespace

// ---- Public selector helpers ----------------------------------------------

bool parse_nth_expression(u16string_view text, int* a, int* b) {
  // Ported from CNthSelectorPart::LoadParam (edgehtml.dll 0x1804695C0).
  // EdgeHTML's grammar is: optional sign, digits, optional 'n', optional
  // whitespace, optional sign, digits. Whitespace is only legal after 'n'
  // and before the offset; the selector parser never appends a trailing
  // whitespace token, so trailing spaces are stripped here.
  if (a == nullptr || b == nullptr) return false;
  const u16string text_as_string(text);
  const u16string& s = text_as_string;
  if (s.empty()) return false;
  if (equals_ci(s, u"odd")) {
    *a = 2;
    *b = 1;
    return true;
  }
  if (equals_ci(s, u"even")) {
    *a = 2;
    *b = 0;
    return true;
  }

  unsigned int value = 0;   // accumulated integer
  int coeff = 0;            // 'a' once 'n' was seen
  bool seen_n = false;
  bool sign_pending = false;
  bool negative = false;
  bool digits = false;      // currently in a digit run
  bool integer_group = false;  // the current run has digits
  bool overflow = false;

  for (char16_t ch : s) {
    const bool previous_digits = digits;
    const bool sign_char = ch == u'+' || ch == u'-';
    if (!sign_char || sign_pending || digits) {
      if (ch >= u'0' && ch <= u'9' && (!seen_n || sign_pending)) {
        digits = true;
        integer_group = true;
        if (!overflow) {
          const unsigned long long scaled = 10ull * value;
          const unsigned long long candidate = scaled + (ch - u'0');
          if (scaled > 0xFFFFFFFFull || candidate > 0x7FFFFFFFull) {
            overflow = true;
            if (negative) {
              value = 0x80000000u;
              negative = false;
            } else {
              value = 0x7FFFFFFFu;
            }
          } else {
            value = static_cast<unsigned int>(candidate);
          }
        }
      } else if ((ch == u'n' || ch == u'N') && !seen_n) {
        int coefficient = static_cast<int>(value);
        sign_pending = false;
        if (!integer_group) coefficient = 1;
        coeff = negative ? -coefficient : coefficient;
        negative = false;
        seen_n = true;
        digits = false;
        integer_group = false;
        if (previous_digits) value = 0;
        overflow = false;
      } else if (ch == u' ') {
        digits = integer_group;
        if (integer_group || !seen_n) return false;
      } else {
        return false;
      }
    } else {
      if (ch == u'-') negative = true;
      sign_pending = true;
    }
  }
  if (seen_n && sign_pending && !digits) return false;

  int offset = static_cast<int>(value);
  if (negative) offset = static_cast<int>(0u - value);
  *a = coeff;
  *b = offset;
  // Same normalization as the original tail (v7 > 0 && v11 < 0).
  if (coeff > 0 && offset < 0) {
    if (coeff == 1) {
      *b = 0;
      return true;
    }
    *b = coeff + offset % coeff;
  }
  return true;
}

Specificity CompoundSelector::specificity() const {
  Specificity s;
  if (has_type) ++s.types;
  if (!id.empty()) ++s.ids;
  s.classes += static_cast<int>(classes.size());
  s.classes += static_cast<int>(attributes.size());
  if (!pseudo_element.empty()) ++s.types;
  for (const PseudoClass& p : pseudo_classes) {
    if (p.kind == PseudoClassKind::Where) continue;
    if (p.kind == PseudoClassKind::Not || p.kind == PseudoClassKind::Is ||
        p.kind == PseudoClassKind::Has) {
      if (p.selectors) {
        Specificity max;
        for (const ComplexSelector& sel : p.selectors->selectors) {
          Specificity cur = sel.specificity();
          if (max < cur) max = cur;
        }
        s.ids += max.ids;
        s.classes += max.classes;
        s.types += max.types;
      }
      continue;
    }
    ++s.classes;
  }
  return s;
}

Specificity ComplexSelector::specificity() const {
  Specificity total;
  for (const SelectorPart& part : parts) {
    Specificity s = part.compound.specificity();
    total.ids += s.ids;
    total.classes += s.classes;
    total.types += s.types;
  }
  return total;
}

bool ComplexSelector::has_pseudo_element() const {
  return !parts.empty() && !parts.back().compound.pseudo_element.empty();
}

u16string Specificity::to_string() const {
  return u"(" + int_to_u16(ids) + u"," + int_to_u16(classes) + u"," +
         int_to_u16(types) + u")";
}

u16string CompoundSelector::to_string() const {
  u16string out;
  append_compound(*this, out);
  return out;
}

u16string ComplexSelector::to_string() const {
  u16string out;
  for (std::size_t i = 0; i < parts.size(); ++i) {
    if (i > 0) {
      switch (parts[i].combinator) {
        case SelectorCombinator::Descendant: out += u" "; break;
        case SelectorCombinator::Child: out += u" > "; break;
        case SelectorCombinator::AdjacentSibling: out += u" + "; break;
        case SelectorCombinator::GeneralSibling: out += u" ~ "; break;
        case SelectorCombinator::None: break;
      }
    }
    append_compound(parts[i].compound, out);
  }
  return out;
}

u16string SelectorList::to_string() const {
  u16string out;
  for (std::size_t i = 0; i < selectors.size(); ++i) {
    if (i) out += u", ";
    out += selectors[i].to_string();
  }
  return out;
}

bool parse_selector_list_tokens(
    const std::vector<CssToken>& tokens, std::size_t begin, std::size_t end,
    SelectorList* out, const NamespaceContext* namespaces,
    const SelectorParseOptions& options) {
  if (out == nullptr) return false;
  TokenCursor cursor{tokens, begin, std::min(end, tokens.size())};
  return parse_selector_list_cursor(cursor, out, namespaces, options);
}

bool parse_selector_list(u16string_view text, SelectorList* out,
                         const NamespaceContext* namespaces,
                         const SelectorParseOptions& options) {
  if (out == nullptr) return false;
  CssTokenizer tokenizer;
  std::vector<CssToken> tokens = tokenizer.tokenize(text);
  return parse_selector_list_tokens(tokens, 0, tokens.size(), out,
                                    namespaces, options);
}

bool parse_complex_selector(u16string_view text, ComplexSelector* out,
                            const NamespaceContext* namespaces,
                            const SelectorParseOptions& options) {
  if (out == nullptr) return false;
  SelectorList list;
  if (!parse_selector_list(text, &list, namespaces, options)) return false;
  if (list.selectors.size() != 1) return false;
  *out = std::move(list.selectors[0]);
  return true;
}

// ---- Matching --------------------------------------------------------------

bool is_nth_match(int a, int b, int index_one_based) {
  if (index_one_based <= 0) return false;
  if (a == 0) return index_one_based == b;
  int diff = index_one_based - b;
  if (diff % a != 0) return false;
  return diff / a >= 0;
}

namespace {

bool is_form_control(const Node& el) {
  const u16string& t = el.tag_name;
  return t == u"button" || t == u"input" || t == u"select" ||
         t == u"textarea" || t == u"optgroup" || t == u"option" ||
         t == u"fieldset";
}

std::size_t element_sibling_count(const Node& el) {
  if (el.parent() == nullptr) return 0;
  std::size_t count = 0;
  for (const auto& child : el.parent()->children()) {
    if (child->is_element()) ++count;
  }
  return count;
}

bool has_lang(const Node& el, const u16string& lang) {
  u16string wanted = ascii_lower(lang);
  for (const Node* cur = &el; cur != nullptr; cur = cur->parent()) {
    if (!cur->is_element()) continue;
    const u16string* attr = cur->get_attribute(u"lang");
    if (attr == nullptr) continue;
    u16string value = ascii_lower(*attr);
    if (value == wanted) return true;
    if (value.size() > wanted.size() && starts_with(value, wanted) &&
        value[wanted.size()] == u'-') {
      return true;
    }
    return false;
  }
  return false;
}

bool attribute_value_matches(const AttributeSelector& attr,
                             const u16string& value) {
  u16string lhs = attr.case_insensitive ? ascii_lower(value) : value;
  u16string rhs = attr.case_insensitive ? ascii_lower(attr.value) : attr.value;
  switch (attr.op) {
    case AttributeOperator::Exists: return true;
    case AttributeOperator::Equals: return lhs == rhs;
    case AttributeOperator::Includes: {
      if (rhs.empty()) return false;
      std::size_t i = 0;
      while (i < lhs.size()) {
        while (i < lhs.size() && is_ws(lhs[i])) ++i;
        std::size_t start = i;
        while (i < lhs.size() && !is_ws(lhs[i])) ++i;
        if (i > start && lhs.compare(start, i - start, rhs) == 0) return true;
      }
      return false;
    }
    case AttributeOperator::DashMatch:
      if (rhs.empty()) return false;
      return lhs == rhs ||
             (lhs.size() > rhs.size() && starts_with(lhs, rhs) &&
              lhs[rhs.size()] == u'-');
    case AttributeOperator::Prefix:
      return !rhs.empty() && lhs.size() >= rhs.size() &&
             lhs.compare(0, rhs.size(), rhs) == 0;
    case AttributeOperator::Suffix:
      return !rhs.empty() && ends_with(lhs, rhs);
    case AttributeOperator::Substring:
      return !rhs.empty() && lhs.find(rhs) != u16string::npos;
  }
  return false;
}

ValidityState compute_validity_state(const Node& el) {
  ValidityState state;
  bool candidate = false;
  // CInput::IsValidationCandidate (0x1802611D0): not button/reset/hidden,
  // not disabled and not read-only (bit 2 of byte +368, which
  // CInput::IsReadOnly 0x1801305E4 returns). CButton::IsValidationCandidate
  // (0x180BEBBc0) admits button elements unless their type is button/reset or
  // they are disabled. CSite::IsValidationCandidate (0x18031CFC0):
  // select/textarea, not disabled.
  if (el.ns == Namespace::HTML && equals_ci(el.tag_name, u"input")) {
    const u16string* type = el.get_attribute(u"type");
    const int type_id =
        type ? input_type_id(*type) : kInputTypeText;
    // CInput::IsReadOnlyEligible (0x180087554): text-like types
    // (IsTextAndNotHiddenInternal, mask 0x1F1040) and the date/time controls
    // (IsDateTimeControl 0x180089410, ids 21..25).
    const bool readonly_eligible =
        type_id == kInputTypePassword || type_id == kInputTypeText ||
        type_id == kInputTypeUrl || type_id == kInputTypeEmail ||
        type_id == kInputTypeNumber || type_id == kInputTypeTel ||
        type_id == kInputTypeSearch ||
        (type_id >= kInputTypeDate && type_id <= kInputTypeDatetimeLocal);
    candidate = type_id != kInputTypeButton && type_id != kInputTypeReset &&
                type_id != kInputTypeHidden &&
                !el.has_attribute(u"disabled") &&
                !(readonly_eligible && el.has_attribute(u"readonly"));
  } else if (el.ns == Namespace::HTML && equals_ci(el.tag_name, u"button")) {
    const u16string* type = el.get_attribute(u"type");
    const u16string t = type ? ascii_lower(*type) : u"submit";
    candidate = t != u"button" && t != u"reset" &&
                !el.has_attribute(u"disabled");
  } else if (el.ns == Namespace::HTML &&
             (equals_ci(el.tag_name, u"select") ||
              equals_ci(el.tag_name, u"textarea"))) {
    candidate = !el.has_attribute(u"disabled");
  }
  if (!candidate) {
    state.barred = true;
    return state;
  }
  // CInput::GetValueForValidation (0x180085F00): checkbox/radio report
  // "Checked" when checked; textarea uses its text; others their value.
  u16string value;
  const u16string* type_attr = el.get_attribute(u"type");
  const u16string type =
      type_attr ? ascii_lower(*type_attr) : u16string();
  const bool is_input =
      el.ns == Namespace::HTML && equals_ci(el.tag_name, u"input");
  if (is_input && type == u"checkbox") {
    if (el.has_attribute(u"checked")) value = u"Checked";
  } else if (is_input && type == u"radio") {
    // GetValueForValidation (0x180085F00) -> TraverseGroup
    // (0x180BC6830) with the callback at 0x180BC1670: a named radio
    // reports "Checked" when any radio in the document with the same
    // name (case-insensitive) is checked; an unnamed radio uses its own
    // checked flag.
    bool checked = el.has_attribute(u"checked");
    const u16string* name = el.get_attribute(u"name");
    if (name != nullptr) {
      checked = false;
      const Node* root = &el;
      while (root->parent() != nullptr) root = root->parent();
      // With a form owner the group is the form's elements collection
      // (FormTraverseGroup 0x180E7639C), i.e. controls whose form owner
      // is the same form; otherwise the whole document is walked
      // (MarkupTraverseGroup 0x1808907B4).
      Node* owner = form_owner(el, *root);
      std::vector<const Node*> stack;
      for (const auto& child : root->children()) {
        if (child->is_element()) stack.push_back(child.get());
      }
      while (!stack.empty() && !checked) {
        const Node* cur = stack.back();
        stack.pop_back();
        if (cur->ns == Namespace::HTML &&
            equals_ci(cur->tag_name, u"input")) {
          const u16string* cur_type = cur->get_attribute(u"type");
          const u16string* cur_name = cur->get_attribute(u"name");
          if (cur_type != nullptr && equals_ci(*cur_type, u"radio") &&
              cur_name != nullptr && equals_ci(*cur_name, *name) &&
              (owner == nullptr || form_owner(*cur, *root) == owner) &&
              cur->has_attribute(u"checked")) {
            checked = true;
          }
        }
        for (const auto& child : cur->children()) {
          if (child->is_element()) stack.push_back(child.get());
        }
      }
    }
    if (checked) value = u"Checked";
  } else if (el.ns == Namespace::HTML &&
             equals_ci(el.tag_name, u"textarea")) {
    value = el.text_content();
  } else {
    const u16string* value_attr = el.get_attribute(u"value");
    if (value_attr != nullptr) value = *value_attr;
  }
  // The htmlInput enum (12 = text) gates the type-specific constraints.
  const int type_id = type.empty() ? kInputTypeText : input_type_id(type);
  // CSite::DoValidation (0x180086D18): value-missing, gated by mask bit 0x1
  // (GetSupportedValidationContraints 0x18026FB20).
  if (el.has_attribute(u"required") && value.empty() &&
      (!is_input || (supported_validation_constraints(type_id) & 0x1) != 0))
    state.value_missing = true;
  // too-short, from CInput::GetMinLength (0x180BC1D80); DoValidation applies
  // it only when the control's capability mask has bit 0x200
  // (GetSupportedValidationContraints 0x18026FB20).
  const u16string* min_attr = el.get_attribute(u"minlength");
  if (state.valid() && min_attr != nullptr && !value.empty() &&
      (equals_ci(el.tag_name, u"textarea") ||
       (is_input &&
        (supported_validation_constraints(type_id) & 0x200) != 0))) {
    int min_length = 0;
    bool ok = !min_attr->empty();
    for (char16_t ch : *min_attr) {
      if (ch < u'0' || ch > u'9') {
        ok = false;
        break;
      }
      min_length = min_length * 10 + (ch - u'0');
    }
    if (ok && static_cast<int>(value.size()) < min_length) state.too_short = true;
  }
  // pattern (CSite::DoValidation 0x180086D18, vtable slot 399 ->
  // CInput::ValidatePatternConstraint 0x180085E40, error bit 4). For a
  // control that supports `multiple` with the attribute set, each
  // comma-separated token is whitespace-stripped and checked separately
  // (empty tokens are skipped); otherwise the whole value is checked.
  // The regex engine itself is approximated with std::regex ECMAScript:
  // the HTML spec anchors the pattern implicitly and an invalid pattern
  // is ignored.
  const u16string* pattern_attr = el.get_attribute(u"pattern");
  // The type gate is the capability mask bit 0x4.
  if (state.valid() && is_input && pattern_attr != nullptr && !value.empty() &&
      (supported_validation_constraints(type_id) & 0x4) != 0) {
    auto pattern_matches = [&](const u16string& text) {
      try {
        const std::regex re(
            utf16_to_utf8(u"^(?:" + *pattern_attr + u")$"),
            std::regex::ECMAScript);
        return std::regex_match(utf16_to_utf8(text), re);
      } catch (const std::regex_error&) {
        return true;  // Invalid pattern: the constraint does not apply.
      }
    };
    // CInput::SupportMultiple (0x180085704) is true only for email (17)
    // and file (3); GetAAmultiple == -1 means the attribute is present.
    if ((type_id == kInputTypeEmail || type_id == kInputTypeFile) &&
        el.has_attribute(u"multiple")) {
      std::size_t start = 0;
      while (start <= value.size()) {
        std::size_t comma = value.find(u',', start);
        if (comma == u16string::npos) comma = value.size();
        // CCharPreprocess::StripWhiteSpace (0x180BC66E4): IsCharSpaceW,
        // which includes the vertical tab.
        const u16string part =
            strip_char_space_w(value.substr(start, comma - start));
        if (!part.empty() && !pattern_matches(part)) {
          state.pattern_mismatch = true;
          break;
        }
        if (comma == value.size()) break;
        start = comma + 1;
      }
    } else {
      state.pattern_mismatch = !pattern_matches(value);
    }
  }
  // Numeric constraints for number/range inputs (GetMinimumHelper
  // 0x1800D2E5C, GetMaximumHelper 0x1800D2EF4, GetStepHelper 0x1800D2FA0,
  // ValidateNumericConstraints 0x1800D2900). Range defaults are 0..100
  // with step 1; the step base is min when present, otherwise 0.
  if (is_input && state.valid() && !value.empty() &&
      (type == u"number" || type == u"range")) {
    auto parse_number = [](const u16string& text, double* out) {
      // CInput::IsValidNumber (0x1800D30E8): trailing spaces allowed.
      return is_valid_number(text, true, out);
    };
    // GetMinimum/Maximum/StepHelper (0x1800D2E5C/0x1800D2EF4/0x1800D2FA0)
    // parse the attributes non-strictly: no leading or trailing spaces.
    auto parse_attribute_number = [](const u16string& text, double* out) {
      return is_valid_number(text, false, out);
    };
    double number = 0.0;
    if (!parse_number(value, &number)) {
      state.bad_input = true;  // badInput
    } else {
      bool has_min = type == u"range";
      bool has_max = type == u"range";
      double minimum = type == u"range" ? 0.0 : 0.0;
      double maximum = 100.0;
      const u16string* min_attr = el.get_attribute(u"min");
      if (min_attr != nullptr && parse_attribute_number(*min_attr, &minimum))
        has_min = true;
      const u16string* max_attr = el.get_attribute(u"max");
      if (max_attr != nullptr && parse_attribute_number(*max_attr, &maximum))
        has_max = true;
      if (has_min && number < minimum) state.range_underflow = true;
      if (has_max && number > maximum) state.range_overflow = true;
      double step = 1.0;
      const u16string* step_attr = el.get_attribute(u"step");
      if (step_attr != nullptr) {
        if (equals_ci(*step_attr, u"any"))
          step = 0.0;
        else
          parse_attribute_number(*step_attr, &step);
      }
      if (state.valid() && step > 0.0) {
        const double base = has_min ? minimum : 0.0;
        const double quotient = (number - base) / step;
        const double tolerance =
            std::fabs(quotient) * 2.220446049250313e-16;
        if (std::fabs(quotient - std::floor(quotient)) > tolerance &&
            std::fabs(quotient - std::ceil(quotient)) > tolerance)
          state.step_mismatch = true;
      }
    }
  }
  // Type constraint (ValidateTypeConstraint 0x1802E08A0), gated by mask bit
  // 0x2 as DoValidation does - only url and email have it.
  if (is_input && state.valid() && !value.empty() &&
      (supported_validation_constraints(type_id) & 0x2) != 0) {
    if (type == u"url") {
      // CreateUri must accept the value. The flags (0x3002B80) do not allow
      // relative URIs. MSEdge+ uses its portable absolute-URI parser.
      try {
        Uri uri(value);
        // INET_E_SECURITY_PROBLEM (HTTP(S) with userinfo) is valid for
        // the URL type constraint; CUri::Init returns it as an error.
        (void)uri;
      } catch (const Uri::UriFormatError& error) {
        // E_INVALIDARG and INET_E_INVALID_URL are invalid,
        // INET_E_SECURITY_PROBLEM is valid.
        if (error.create_uri_result != Uri::kInetSecurityProblem)
          state.type_mismatch = true;
      }
    } else if (type == u"email") {
      // GetValueHelper sanitizes the email value before validation
      // (SanitizeEmailValue 0x1802DD94C).
      u16string sanitized = value;
      sanitize_email_value(sanitized, el.has_attribute(u"multiple"));
      // Comma-separated values when `multiple` is set, empty parts skipped.
      if (el.has_attribute(u"multiple")) {
        std::size_t start = 0;
        while (start <= sanitized.size()) {
          std::size_t comma = sanitized.find(u',', start);
          if (comma == u16string::npos) comma = sanitized.size();
          u16string part = sanitized.substr(start, comma - start);
          while (!part.empty() && (part.front() == u' ' || part.front() == u'\t'))
            part.erase(part.begin());
          while (!part.empty() && (part.back() == u' ' || part.back() == u'\t'))
            part.pop_back();
          if (!part.empty() && !edge_validate_email(part)) state.type_mismatch = true;
          if (comma == value.size()) break;
          start = comma + 1;
        }
      } else if (!edge_validate_email(sanitized)) {
        state.type_mismatch = true;
      }
    }
  }
  // A custom validity error is one more validity bit (DoValidation
  // 0x180086D18 sets it from the stored message), so it makes the
  // control invalid regardless of the other constraints.
  if (el.custom_error()) state.custom_error = true;
  return state;
}

bool matches_pseudo_class_impl(const PseudoClass& p, const Node& el) {
  switch (p.kind) {
    case PseudoClassKind::Root:
      return el.parent() != nullptr && el.parent()->is_document();
    case PseudoClassKind::FirstChild:
      return el.parent() != nullptr && el.index_in_parent() == 1;
    case PseudoClassKind::LastChild:
      return el.parent() != nullptr && el.index_in_parent() > 0 &&
             el.next_element_sibling() == nullptr;
    case PseudoClassKind::OnlyChild:
      return el.parent() != nullptr && el.index_in_parent() == 1 &&
             el.next_element_sibling() == nullptr;
    case PseudoClassKind::Empty:
      return el.is_empty_element();
    case PseudoClassKind::NthChild:
      return is_nth_match(p.nth_a, p.nth_b,
                          static_cast<int>(el.index_in_parent()));
    case PseudoClassKind::NthLastChild: {
      std::size_t count = element_sibling_count(el);
      std::size_t idx = el.index_in_parent();
      if (idx == 0) return false;
      return is_nth_match(p.nth_a, p.nth_b,
                          static_cast<int>(count - idx + 1));
    }
    case PseudoClassKind::NthOfType:
      return is_nth_match(p.nth_a, p.nth_b,
                          static_cast<int>(el.index_in_parent_of_type()));
    case PseudoClassKind::NthLastOfType: {
      std::size_t count = 0;
      if (el.parent() != nullptr) {
        for (const auto& c : el.parent()->children()) {
          if (c->is_element() && equals_ci(c->tag_name, el.tag_name)) ++count;
        }
      }
      std::size_t idx = el.index_in_parent_of_type();
      if (idx == 0) return false;
      return is_nth_match(p.nth_a, p.nth_b,
                          static_cast<int>(count - idx + 1));
    }
    case PseudoClassKind::FirstOfType:
      return el.parent() != nullptr && el.index_in_parent_of_type() == 1;
    case PseudoClassKind::LastOfType: {
      if (el.parent() == nullptr || el.index_in_parent_of_type() == 0)
        return false;
      for (Node* s = el.next_element_sibling(); s != nullptr;
           s = s->next_element_sibling()) {
        if (equals_ci(s->tag_name, el.tag_name)) return false;
      }
      return true;
    }
    case PseudoClassKind::OnlyOfType: {
      if (el.parent() == nullptr || el.index_in_parent_of_type() != 1)
        return false;
      for (Node* s = el.next_element_sibling(); s != nullptr;
           s = s->next_element_sibling()) {
        if (equals_ci(s->tag_name, el.tag_name)) return false;
      }
      return true;
    }
    case PseudoClassKind::Not:
      return p.selectors && !matches_selector_list(*p.selectors, el);
    case PseudoClassKind::Is:
    case PseudoClassKind::Where:
      return p.selectors && matches_selector_list(*p.selectors, el);
    case PseudoClassKind::Has: {
      if (!p.selectors) return false;
      std::vector<const Node*> stack;
      for (const auto& child : el.children()) {
        if (child->is_element()) stack.push_back(child.get());
      }
      while (!stack.empty()) {
        const Node* cur = stack.back();
        stack.pop_back();
        if (matches_selector_list(*p.selectors, *cur)) return true;
        for (const auto& child : cur->children()) {
          if (child->is_element()) stack.push_back(child.get());
        }
      }
      return false;
    }
    case PseudoClassKind::Link:
    case PseudoClassKind::AnyLink:
      return (el.tag_name == u"a" || el.tag_name == u"area") &&
             el.has_attribute(u"href");
    case PseudoClassKind::Visited:
    case PseudoClassKind::Hover:
    case PseudoClassKind::Active:
    case PseudoClassKind::Focus:
    case PseudoClassKind::FocusWithin:
    case PseudoClassKind::FocusVisible:
    case PseudoClassKind::Target:
      return false;
    case PseudoClassKind::Checked:
      if (el.tag_name == u"input") return el.has_attribute(u"checked");
      if (el.tag_name == u"option") return el.has_attribute(u"selected");
      return false;
    case PseudoClassKind::Disabled:
      return is_form_control(el) && el.has_attribute(u"disabled");
    case PseudoClassKind::Enabled:
      return is_form_control(el) && !el.has_attribute(u"disabled");
    case PseudoClassKind::Valid:
    case PseudoClassKind::Invalid: {
      // CSite::MatchValidOrInvalidSelector (0x1808C6090) matches only for
      // validation candidates; CInput::IsValidationCandidate (0x1802611D0)
      // excludes button/reset/hidden types and disabled controls.
      const ValidityState state = compute_validity_state(el);
      if (state.barred) return false;
      return p.kind == PseudoClassKind::Invalid ? !state.valid() : state.valid();
    }
    case PseudoClassKind::Required:
    case PseudoClassKind::Optional: {
      // CSite::MatchRequiredOrOptionalSelector (0x1808C6030): only the three
      // form controls participate (tags 61 input, 109 select, 113 textarea);
      // the required attribute is a VARIANT_BOOL compared to the argument.
      const bool control =
          el.ns == Namespace::HTML &&
          (equals_ci(el.tag_name, u"input") ||
           equals_ci(el.tag_name, u"select") ||
           equals_ci(el.tag_name, u"textarea"));
      if (!control) return false;
      const bool required = el.has_attribute(u"required");
      return required == (p.kind == PseudoClassKind::Required);
    }
    case PseudoClassKind::ReadWrite:
    case PseudoClassKind::ReadOnly: {
      // CWritableSelectorPart::MatchReadWriteOrReadOnlySelector
      // (0x18084E30C): input/textarea use their read-only flag, other
      // elements use content editability. CInput::IsReadOnlyEligible
      // (0x180087554) admits text-like and date/time inputs only, and an
      // ineligible input matches NEITHER :read-write nor :read-only.
      const bool want_writable = p.kind == PseudoClassKind::ReadWrite;
      bool writable = false;
      if (el.ns == Namespace::HTML && equals_ci(el.tag_name, u"input")) {
        const u16string* type = el.get_attribute(u"type");
        const u16string t = type ? ascii_lower(*type) : u16string();
        const bool eligible =
            t.empty() || t == u"text" || t == u"search" || t == u"url" ||
            t == u"tel" || t == u"email" || t == u"password" ||
            t == u"number" || t == u"date" || t == u"month" ||
            t == u"week" || t == u"time" || t == u"datetime-local";
        if (!eligible) return false;
        writable = !el.has_attribute(u"readonly") &&
                   !el.has_attribute(u"disabled");
      } else if (el.ns == Namespace::HTML &&
                 equals_ci(el.tag_name, u"textarea")) {
        writable = !el.has_attribute(u"readonly") &&
                   !el.has_attribute(u"disabled");
      } else {
        // ContentEditabilityFromAttribute (0x180476AD4): contenteditable is
        // inherited from ancestors; the nearest value wins.
        for (const Node* cur = &el; cur != nullptr; cur = cur->parent()) {
          if (!cur->is_element()) continue;
          const u16string* editable = cur->get_attribute(u"contenteditable");
          if (editable == nullptr) continue;
          if (editable->empty() || equals_ci(*editable, u"true"))
            writable = true;
          else if (equals_ci(*editable, u"false"))
            writable = false;
          else
            continue;  // invalid value inherits
          break;
        }
      }
      return want_writable ? writable : !writable;
    }
    case PseudoClassKind::Lang: {
      // EdgeHTML stores a comma-separated list of language ranges
      // (CMsLangSelectorPart); a match against any range wins.
      std::size_t start = 0;
      while (start <= p.argument.size()) {
        std::size_t comma = p.argument.find(u',', start);
        if (comma == u16string::npos) comma = p.argument.size();
        u16string range(trim_ws(u16string_view(p.argument).substr(
            start, comma - start)));
        if (!range.empty() && has_lang(el, range)) return true;
        if (comma == p.argument.size()) break;
        start = comma + 1;
      }
      return false;
    }
    case PseudoClassKind::Unknown:
      return false;
  }
  return false;
}

bool match_complex_from(const ComplexSelector& selector, std::size_t index,
                        const Node& el);

}  // namespace

ValidityState validity_state(const Node& element) {
  return compute_validity_state(element);
}

u16string element_namespace_uri(const Node& element) {
  switch (element.ns) {
    case Namespace::SVG: return u"http://www.w3.org/2000/svg";
    case Namespace::MathML: return u"http://www.w3.org/1998/Math/MathML";
    default: return u"http://www.w3.org/1999/xhtml";
  }
}

bool matches_compound(const CompoundSelector& compound, const Node& element) {
  if (!element.is_element()) return false;
  if (!compound.pseudo_element.empty()) return false;
  // Namespace component: |E only matches elements in no namespace (none in
  // an HTML document), and a resolved URI must match the element namespace.
  if (compound.namespace_kind == 2) return false;
  if (!compound.namespace_uri.empty() &&
      element_namespace_uri(element) != compound.namespace_uri) {
    return false;
  }
  if (compound.has_type) {
    // CNamespaceSelectorPart::Match (0x180184480) compares names
    // case-insensitively only when the element is not case-sensitive for
    // attributes (HTML); foreign element names are case-sensitive.
    if (element.ns == Namespace::HTML) {
      if (!equals_ci(element.tag_name, compound.type_name)) return false;
    } else {
      if (element.tag_name != compound.type_name) return false;
    }
  }
  if (!compound.id.empty()) {
    const u16string* attr = element.get_attribute(u"id");
    if (attr == nullptr || *attr != compound.id) return false;
  }
  for (const u16string& cls : compound.classes) {
    if (!element.has_class(cls)) return false;
  }
  for (const AttributeSelector& attr : compound.attributes) {
    const u16string* value = nullptr;
    for (const DomAttribute& dom_attr : element.attributes) {
      u16string prefix, local = dom_attr.name;
      const std::size_t colon = local.find(u':');
      if (colon != u16string::npos) {
        prefix = local.substr(0, colon);
        local = local.substr(colon + 1);
      }
      const bool case_sensitive = element.ns != Namespace::HTML;
      if (case_sensitive ? local != attr.name : !equals_ci(local, attr.name))
        continue;
      if (attr.namespace_kind == 0 && !prefix.empty()) continue;
      if (attr.namespace_kind == 2 && !prefix.empty()) continue;
      if (attr.namespace_kind == 3) {
        if (!attr.namespace_uri.empty()) {
          if (dom_attr.namespace_uri != attr.namespace_uri) continue;
        } else if (prefix != attr.namespace_prefix) {
          continue;
        }
      }
      value = &dom_attr.value;
      break;
    }
    if (value == nullptr) return false;
    if (attr.op == AttributeOperator::Exists) continue;
    if (!attribute_value_matches(attr, *value)) return false;
  }
  for (const PseudoClass& pseudo : compound.pseudo_classes) {
    if (!matches_pseudo_class_impl(pseudo, element)) return false;
  }
  return true;
}

namespace {

bool match_complex_from(const ComplexSelector& selector, std::size_t index,
                        const Node& el) {
  if (!matches_compound(selector.parts[index].compound, el)) return false;
  if (index == 0) return true;
  switch (selector.parts[index].combinator) {
    case SelectorCombinator::Descendant:
      for (Node* anc = el.parent(); anc != nullptr; anc = anc->parent()) {
        if (anc->is_element() && match_complex_from(selector, index - 1, *anc))
          return true;
      }
      return false;
    case SelectorCombinator::Child: {
      Node* parent = el.parent();
      return parent != nullptr && parent->is_element() &&
             match_complex_from(selector, index - 1, *parent);
    }
    case SelectorCombinator::AdjacentSibling: {
      Node* prev = el.previous_element_sibling();
      return prev != nullptr && match_complex_from(selector, index - 1, *prev);
    }
    case SelectorCombinator::GeneralSibling:
      for (Node* prev = el.previous_element_sibling(); prev != nullptr;
           prev = prev->previous_element_sibling()) {
        if (match_complex_from(selector, index - 1, *prev)) return true;
      }
      return false;
    case SelectorCombinator::None:
      return false;
  }
  return false;
}

}  // namespace

bool matches_selector(const ComplexSelector& selector, const Node& element) {
  if (!element.is_element() || selector.parts.empty()) return false;
  return match_complex_from(selector, selector.parts.size() - 1, element);
}

bool matches_selector_list(const SelectorList& list, const Node& element) {
  for (const ComplexSelector& sel : list.selectors) {
    if (matches_selector(sel, element)) return true;
  }
  return false;
}

bool matches_pseudo_element(const ComplexSelector& selector,
                            const Node& element, u16string_view pseudo_name) {
  if (!element.is_element() || selector.parts.empty()) return false;
  const CompoundSelector& last = selector.parts.back().compound;
  if (!equals_ci(last.pseudo_element, pseudo_name)) return false;
  ComplexSelector copy = selector;
  copy.parts.back().compound.pseudo_element.clear();
  return match_complex_from(copy, copy.parts.size() - 1, element);
}

// ---- Token text ------------------------------------------------------------

u16string css_tokens_text(const std::vector<CssToken>& tokens,
                          std::size_t begin, std::size_t end) {
  u16string out;
  end = std::min(end, tokens.size());
  auto append_space = [&]() {
    if (!out.empty() && out.back() != u' ') out.push_back(u' ');
  };
  for (std::size_t i = begin; i < end; ++i) {
    const CssToken& t = tokens[i];
    switch (t.type) {
      case CssTokenType::Whitespace:
        append_space();
        break;
      case CssTokenType::Ident:
      case CssTokenType::String:
        out += t.string;
        break;
      case CssTokenType::Function:
        out += t.string;
        out += u"(";
        break;
      case CssTokenType::Hash:
      case CssTokenType::HashId:
        out += u"#";
        out += t.string;
        break;
      case CssTokenType::Number:
        out += t.number_text;
        break;
      case CssTokenType::Percentage:
        out += t.number_text;
        out += u"%";
        break;
      case CssTokenType::Dimension:
        out += t.number_text;
        out += t.string;
        break;
      case CssTokenType::Uri:
        out += u"url(";
        out += t.string;
        out += u")";
        break;
      case CssTokenType::Bang: out += u"!"; break;
      case CssTokenType::Plus: out += u"+"; break;
      case CssTokenType::Minus: out += u"-"; break;
      case CssTokenType::Slash: out += u"/"; break;
      case CssTokenType::Comma: out += u","; break;
      case CssTokenType::Semicolon: out += u";"; break;
      case CssTokenType::Dot: out += u"."; break;
      case CssTokenType::Colon: out += u":"; break;
      case CssTokenType::Equals: out += u"="; break;
      case CssTokenType::Star: out += u"*"; break;
      case CssTokenType::Greater: out += u">"; break;
      case CssTokenType::Tilde: out += u"~"; break;
      case CssTokenType::LParen: out += u"("; break;
      case CssTokenType::RParen: out += u")"; break;
      case CssTokenType::LBrace: out += u"{"; break;
      case CssTokenType::RBrace: out += u"}"; break;
      case CssTokenType::LBracket: out += u"["; break;
      case CssTokenType::RBracket: out += u"]"; break;
      case CssTokenType::Pipe: out += u"|"; break;
      case CssTokenType::CDO: out += u"<!--"; break;
      case CssTokenType::CDC: out += u"-->"; break;
      case CssTokenType::Includes: out += u"~="; break;
      case CssTokenType::DashMatch: out += u"|="; break;
      case CssTokenType::PrefixMatch: out += u"^="; break;
      case CssTokenType::SuffixMatch: out += u"$="; break;
      case CssTokenType::SubstringMatch: out += u"*="; break;
      default:
        break;
    }
  }
  return out;
}

// ---- Declarations ----------------------------------------------------------

bool parse_declaration_list(const std::vector<CssToken>& tokens,
                            std::size_t begin, std::size_t end,
                            std::vector<CssDeclaration>* out) {
  if (out == nullptr) return false;
  out->clear();
  end = std::min(end, tokens.size());
  std::size_t i = begin;
  while (i < end) {
    while (i < end && (tokens[i].type == CssTokenType::Whitespace ||
                       tokens[i].type == CssTokenType::Semicolon)) {
      ++i;
    }
    if (i >= end || tokens[i].type == CssTokenType::EndOfFile) break;
    if (tokens[i].type == CssTokenType::RBrace) {
      ++i;
      continue;
    }

    std::size_t decl_end = i;
    int depth = 0;
    while (decl_end < end) {
      const CssToken& t = tokens[decl_end];
      if (t.type == CssTokenType::EndOfFile) break;
      if (depth == 0 &&
          (t.type == CssTokenType::Semicolon ||
           t.type == CssTokenType::RBrace)) {
        break;
      }
      int d = t.nesting_depth_change();
      depth += d;
      if (depth < 0) depth = 0;
      ++decl_end;
    }

    std::size_t colon = decl_end;
    depth = 0;
    for (std::size_t k = i; k < decl_end; ++k) {
      const CssToken& t = tokens[k];
      if (depth == 0 && t.type == CssTokenType::Colon) {
        colon = k;
        break;
      }
      int d = t.nesting_depth_change();
      depth += d;
      if (depth < 0) depth = 0;
    }

    if (colon < decl_end) {
      std::size_t pbegin = i, pend = colon;
      while (pbegin < pend && tokens[pbegin].type == CssTokenType::Whitespace)
        ++pbegin;
      while (pend > pbegin &&
             tokens[pend - 1].type == CssTokenType::Whitespace)
        --pend;
      u16string prop;
      // CssDeclarationParser::ParseOneDeclaration (0x18036D7A0): the property
      // name is one identifier token; whitespace may surround it but cannot
      // split it into several identifiers.
      const bool ok =
          pend == pbegin + 1 && tokens[pbegin].type == CssTokenType::Ident;
      if (ok) prop = tokens[pbegin].string;
      if (ok && is_valid_property_name(prop)) {
        std::size_t vbegin = colon + 1, vend = decl_end;
        while (vbegin < vend && tokens[vbegin].type == CssTokenType::Whitespace)
          ++vbegin;
        while (vend > vbegin &&
               tokens[vend - 1].type == CssTokenType::Whitespace)
          --vend;
        // CssDeclarationParser::ParseOneValueCore (0x18036E0F0): the value
        // loop stops at the first Bang. It must then be exactly
        // "!important" followed by the declaration terminator, otherwise the
        // whole declaration is discarded.
        bool important = false;
        bool discard = false;
        std::size_t bang = vend;
        for (std::size_t k = vbegin; k < vend; ++k) {
          if (tokens[k].type == CssTokenType::Bang) {
            bang = k;
            break;
          }
        }
        if (bang < vend) {
          std::size_t k = bang + 1;
          while (k < vend && tokens[k].type == CssTokenType::Whitespace) ++k;
          if (k < vend && tokens[k].type == CssTokenType::Ident &&
              equals_ci(tokens[k].string, u"important")) {
            ++k;
            while (k < vend && tokens[k].type == CssTokenType::Whitespace) ++k;
            if (k == vend) {
              important = true;
              vend = bang;
              while (vend > vbegin &&
                     tokens[vend - 1].type == CssTokenType::Whitespace)
                --vend;
            } else {
              discard = true;
            }
          } else {
            discard = true;
          }
        }
        if (!discard && vend > vbegin) {
          CssDeclaration decl;
          bool custom = prop.size() >= 2 && prop[0] == u'-' && prop[1] == u'-';
          decl.property = custom ? prop : ascii_lower(prop);
          decl.value.assign(
              tokens.begin() + static_cast<std::ptrdiff_t>(vbegin),
              tokens.begin() + static_cast<std::ptrdiff_t>(vend));
          decl.important = important;
          out->push_back(std::move(decl));
        }
      }
    }

    if (decl_end < end) {
      if (tokens[decl_end].type == CssTokenType::EndOfFile) break;
      ++decl_end;  // consume ';' or stray '}'
    }
    i = decl_end;
  }
  return true;
}

std::vector<CssDeclaration> parse_declarations(u16string_view css) {
  CssTokenizer tokenizer;
  std::vector<CssToken> tokens = tokenizer.tokenize(css);
  std::vector<CssDeclaration> decls;
  parse_declaration_list(tokens, 0, tokens.size(), &decls);
  return decls;
}

// ---- Stylesheets -----------------------------------------------------------

namespace {
// Splits a declaration value into top-level space-separated components.
std::vector<u16string> split_component_values(const std::vector<CssToken>& value) {
  std::vector<u16string> parts;
  std::size_t i = 0;
  while (i < value.size()) {
    while (i < value.size() && value[i].type == CssTokenType::Whitespace) ++i;
    if (i >= value.size()) break;
    const std::size_t start = i;
    int depth = 0;
    while (i < value.size()) {
      const CssToken& token = value[i];
      if (depth == 0 && token.type == CssTokenType::Whitespace) break;
      depth += token.nesting_depth_change();
      if (depth < 0) depth = 0;
      ++i;
    }
    parts.push_back(css_tokens_text(value, start, i));
  }
  return parts;
}
}  // namespace

namespace {
// CTypedValue::TypeNames (0x1812B1B50), all 32 records (24-byte records:
// UTF-16 name, UNITVALUETYPE id, match length, integer scale, float scale,
// flags). Index == type id. Records 13-15, 23 and 28 have no name; record 29
// has an empty one; record 8 is the internal "zzz" sentinel.
constexpr CssUnitInfo kTypeNames[32] = {
    {u"null", 0, 0, 0.0f, 0},        {u"pt", 1, 1000, 1000.0f, 3},
    {u"pc", 2, 100, 100.0f, 2},      {u"in", 3, 1000, 1000.0f, 3},
    {u"cm", 4, 1000, 1000.0f, 3},    {u"mm", 5, 100, 100.0f, 2},
    {u"em", 6, 100, 100.0f, 2},      {u"ex", 7, 100, 100.0f, 2},
    {u"zzz", 8, 1, 1.0f, 0},         {u"px", 9, 100, 100.0f, 2},
    {u"%", 10, 100, 100.0f, 2},      {u"*", 11, 100, 100.0f, 2},
    {u"float", 12, 10000, 10000.0f, 4}, {nullptr, 13, 1, 1.0f, 0},
    {nullptr, 14, 1, 1.0f, 0},       {nullptr, 15, 1, 1.0f, 0},
    {u"vh", 16, 100, 100.0f, 2},     {u"vw", 17, 100, 100.0f, 2},
    {u"vmin", 18, 100, 100.0f, 2},   {u"vmax", 19, 100, 100.0f, 2},
    {u"ch", 20, 100, 100.0f, 2},     {u"rem", 21, 100, 100.0f, 2},
    {u"fr", 22, 10000, 10000.0f, 4}, {nullptr, 23, 1, 1.0f, 0},
    {u"rad", 24, 1, 1.0f, 0},        {u"deg", 25, 1, 1.0f, 0},
    {u"grad", 26, 1, 1.0f, 0},       {u"turn", 27, 1, 1.0f, 0},
    {nullptr, 28, 1, 1.0f, 0},       {u"", 29, 1, 1.0f, 0},
    {u"ms", 30, 100, 100.0f, 2},     {u"s", 31, 100, 100.0f, 1},
};
}  // namespace

const CssUnitInfo* find_css_unit(u16string_view name) {
  const u16string lower = ascii_lower(name);
  if (lower.empty()) return nullptr;
  for (const CssUnitInfo& unit : kTypeNames) {
    if (unit.name == nullptr || unit.name[0] == 0) continue;
    if (unit.type == 8) continue;  // internal sentinel, never name-matched
    if (lower == unit.name) return &unit;
  }
  return nullptr;
}

const CssUnitInfo* css_unit_by_type(int type) {
  if (type < 0 || type >= 32) return nullptr;
  return &kTypeNames[type];
}

bool css_accumulate_digit(unsigned* value, unsigned digit) {
  // if (v < 0x19999999 || (v == 0x19999999 && d <= 5)) v = d + 10*v;
  // else overflow (v unchanged).
  if (*value < 0x19999999u || (*value == 0x19999999u && digit <= 5u)) {
    *value = digit + 10u * *value;
    return false;
  }
  return true;
}

namespace {
// IsCharSpaceW (api-ms-win-core-shlwapi-legacy): ASCII whitespace + NBSP.
bool css_is_space_w(char16_t wch) {
  return wch == u' ' || (wch >= 0x09 && wch <= 0x0D) || wch == 0x00A0;
}

// iswalpha in the default C locale: ASCII letters only.
bool css_is_alpha(char16_t wch) {
  return (wch >= u'a' && wch <= u'z') || (wch >= u'A' && wch <= u'Z');
}

// cvttss2si: NaN and out-of-range values produce INT_MIN.
int truncate_float_to_int32(float x) {
  if (!(x >= -2147483648.0f && x < 2147483648.0f)) {
    return std::numeric_limits<int>::min();
  }
  return static_cast<int>(x);
}

// Shared by the GetPixelValueT instantiations: TypeNames[unit].float_scale
// times the stored float, truncated, then rounded half-up.
int round_scaled_unit_value(const UnitValueStorage& value) {
  const CssUnitInfo* unit = css_unit_by_type(value.unit_type);
  const float v5 =
      (unit != nullptr ? unit->float_scale : 0.0f) * value.float_value;
  const int v6 = truncate_float_to_int32(v5);
  const float v7 = std::fmod(v5, 1.0f);
  int v8 = static_cast<int>(static_cast<unsigned>(v6) + 1u);
  if (v7 < 0.5f) v8 = v6;
  return v8;
}
}  // namespace

bool css_parse_integer(u16string_view text, int* out) {
  if (out == nullptr) return false;
  std::size_t i = 0;
  while (i < text.size() && css_is_space_w(text[i])) ++i;
  bool negative = false;
  if (i < text.size() && (text[i] == u'-' || text[i] == u'+')) {
    negative = text[i] == u'-';
    ++i;
  }
  unsigned value = 0;
  bool overflow = false;
  bool saw_digit = false;
  while (i < text.size() && text[i] >= u'0' && text[i] <= u'9') {
    saw_digit = true;
    if (css_accumulate_digit(&value, static_cast<unsigned>(text[i] - u'0'))) {
      overflow = true;
    }
    ++i;
  }
  // No digit run, or a letter glued to the digits ("12px"), is invalid.
  if (!saw_digit) return false;
  if (i < text.size() && css_is_alpha(text[i])) return false;
  if (overflow) {
    *out = negative ? std::numeric_limits<int>::min()
                    : std::numeric_limits<int>::max();
    return true;
  }
  if (negative) {
    // -v for v <= 0x80000000 (0x80000000 negates to itself = INT_MIN).
    *out = value <= 0x80000000u
               ? static_cast<int>(0u - value)
               : std::numeric_limits<int>::min();
    return true;
  }
  *out = value <= 0x7FFFFFFFu ? static_cast<int>(value)
                             : std::numeric_limits<int>::max();
  return true;
}

int get_truncated_digits(u16string_view text) {
  // GetTruncatedDigits (0x180294EC4):
  //   if (!a2 || *a1 < '5') return 0;
  //   i = leading run of '9's;
  //   if (i + 1 < a2 && a1[i] == '8' && a1[i+1] >= '5') ++i;
  //   return i <= 3 ? i + 1 : 5;
  if (text.empty() || text[0] < u'5') return 0;
  std::size_t i = 0;
  while (i < text.size() && text[i] == u'9') ++i;
  if (i + 1 < text.size() && text[i] == u'8' && text[i + 1] >= u'5') ++i;
  if (i <= 3) return static_cast<int>(i) + 1;
  return 5;
}

int css_round_truncated(int value, int truncated_digits, int sign) {
  // NumberFromString tail (assembly 0x18036CAC1): the counter is zeroed at
  // 0x18036C824, then incremented once per decimal digit of a positive value.
  //   1: >= 7 digits  2: >= 6  3: >= 5  4: >= 4  5: always  else: never
  // Then, unless the buffer starts with '-', value+1 (saturating at
  // INT_MAX); with '-' value-1 (saturating at INT_MIN).
  if (truncated_digits == 0) return value;
  int digits = 0;
  if (value > 0) {
    int v = value;
    do {
      ++digits;
      v /= 10;
    } while (v > 0);
  }
  bool round = false;
  switch (truncated_digits) {
    case 1: round = digits >= 7; break;
    case 2: round = digits >= 6; break;
    case 3: round = digits >= 5; break;
    case 4: round = digits >= 4; break;
    case 5: round = true; break;
    default: round = false; break;
  }
  if (!round) return value;
  if (sign >= 0) {
    if (value != std::numeric_limits<int>::max()) ++value;
  } else if (value != std::numeric_limits<int>::min()) {
    --value;
  }
  return value;
}

int adjust_mantissa(int mantissa, int exponent, bool divide) {
  // NumberFromString (0x18036C520), exponent adjustment:
  //   if (divide) {
  //     do { n = exponent--; if (n <= 0) break; mantissa /= 10; }
  //     while (mantissa != 0);
  //   } else if (exponent > 0) {
  //     for (;;) { --exponent; if (mantissa > 214748364) break;
  //                mantissa *= 10; if (exponent <= 0) return mantissa; }
  //     mantissa = 0x7FFFFFFF;
  //   }
  //   return mantissa;
  if (divide) {
    int remaining = exponent;
    do {
      const int current = remaining--;
      if (current <= 0) break;
      mantissa /= 10;
    } while (mantissa != 0);
    return mantissa;
  }
  if (exponent > 0) {
    int remaining = exponent;
    for (;;) {
      --remaining;
      if (mantissa > 214748364) break;
      mantissa *= 10;
      if (remaining <= 0) return mantissa;
    }
    mantissa = 0x7FFFFFFF;
  }
  return mantissa;
}

int get_string_representation(NumericValueParseContext* ctx,
                              unsigned unit_length, const char16_t** string,
                              bool* nonempty, int* truncated_digits) {
  // GetStringRepresentation (0x18030411C), counter names from the dump.
  int v5 = ctx->exponent;           // +20
  const int v7 = ctx->digit_count;  // +24
  const unsigned int v9 = static_cast<unsigned>(ctx->buffer_len);  // +28
  char16_t* v10 = ctx->buffer;      // +32
  const unsigned int capacity = static_cast<unsigned>(ctx->capacity);  // +40
  *truncated_digits = 0;
  *string = nullptr;
  *nonempty = false;
  // A positive exponent eats trailing characters when there is room.
  if (v5 != 0 && ctx->neg_exponent == 0 &&
      unit_length + static_cast<unsigned>(v7) < v9) {
    const unsigned int room = v9 - unit_length - static_cast<unsigned>(v7);
    int v16 = v5;
    if (static_cast<int>(room) <= v5) v16 = static_cast<int>(room);
    unit_length += static_cast<unsigned>(v16);
    ctx->exponent = v5 - v16;
  }
  // v11 is a 16-bit index in the DLL.
  unsigned short v11;
  if (static_cast<unsigned>(v7) + unit_length >= capacity) {
    v11 = static_cast<unsigned short>(capacity & 0xFFFFu) - 1;
  } else {
    v11 = static_cast<unsigned short>(unit_length + static_cast<unsigned>(v7));
  }
  if (static_cast<unsigned>(v11) < v9 && v9 <= capacity) {
    *truncated_digits =
        get_truncated_digits(u16string_view(v10 + v11, v9 - v11));
  }
  v10[v11] = 0;
  // Pad with '0' when the requested end is past the written length.
  if (static_cast<unsigned short>(v9) < v11) {
    std::size_t count =
        static_cast<unsigned short>(v11 - static_cast<unsigned short>(v9));
    char16_t* p = v10 + static_cast<unsigned short>(v9);
    while (count != 0) {
      *p++ = u'0';
      --count;
    }
  }
  if (v10[0] == u'0') {
    do {
      if (v10[1] == 0) break;
      ++v10;
    } while (v10[0] == u'0');
  }
  *nonempty = v10[0] != 0;
  *string = *nonempty ? v10 : nullptr;
  return 0;
}

std::size_t enum_lookup_length(const char16_t* text) {
  // LookupEnumString (0x18025CBB4): null -> 0, else the length up to the
  // terminating zero, passed on to the (treatment, text, length, out)
  // overload.
  if (text == nullptr) return 0;
  std::size_t v4 = 0;
  while (text[v4] != 0) ++v4;
  return v4;
}

namespace {
constexpr int kInvalidArgument = static_cast<int>(0x80070057u);
}  // namespace

bool wcs_matches(u16string_view text, const char16_t* name, int name_length) {
  // _wcsMatches (0x18028E9E0): if (len != name_len) false;
  // for (i = 0; i < len; ++i) if (text[i] != name[i]) false; true.
  if (static_cast<int>(text.size()) != name_length) return false;
  for (int i = 0; i < name_length; ++i) {
    if (text[i] != name[i]) return false;
  }
  return true;
}

int enum_from_string(const EnumDesc& desc, u16string_view text, int* out,
                     bool exact) {
  // ENUMDESC::EnumFromString (0x180368840).
  const int count = static_cast<int>(desc.entries.size());
  const int text_len = static_cast<int>(text.size());
  int index = -1;
  for (int i = count - 1; i >= 0; --i) {
    const EnumDescEntry& entry = desc.entries[i];
    if (exact) {
      if (wcs_matches(text, entry.name, entry.length)) {
        index = i;
        break;
      }
      continue;
    }
    // Raw length equality first; -1 lengths are resolved only inside.
    if (text_len != entry.length) continue;
    const int name_len =
        entry.length == -1
            ? static_cast<int>(std::char_traits<char16_t>::length(entry.name))
            : entry.length;
    if (text_len > name_len) continue;
    bool matched = true;
    for (int k = 0; k < text_len; ++k) {
      char16_t a = text[k];
      char16_t b = entry.name[k];
      if (a != b) {
        // The text character is folded first, then the name character.
        if (a >= u'A' && a <= u'Z') {
          a = static_cast<char16_t>(a + 32);
        } else if (b >= u'A' && b <= u'Z') {
          b = static_cast<char16_t>(b + 32);
        }
        if (a != b) {
          matched = false;
          break;
        }
      }
    }
    if (matched) {
      index = i;
      break;
    }
  }
  if (index < 0) return kInvalidArgument;
  *out = desc.entries[index].value;
  return 0;
}

int ttol_with_error(u16string_view text, int* out) {
  // ttol_with_error (0x18046FD9C), counter names from the dump.
  *out = 0;
  const std::size_t v9 = text.size();
  std::size_t v6 = 0;
  if (v9 == 1) {
    if (text[0] == u'0') return 0;
  } else if (v9 == 0) {
    return kInvalidArgument;
  }
  bool v7;
  if (text[0] >= u'0' && text[0] <= u'9') {
    v7 = true;
  } else {
    v7 = false;
    if (((static_cast<int>(text[0]) - 43) & 0xFFFD) != 0 &&
        !css_is_space_w(text[0])) {
      return kInvalidArgument;
    }
  }
  int v11 = 0;  // bit 0 negative, bit 1 overflow, bit 2 saw a digit
  unsigned v10 = 0;
  if (!v7) {
    while (v6 < v9 && css_is_space_w(text[v6])) ++v6;
    if (v6 < v9) {
      if (text[v6] == u'-') {
        v11 = 1;
        ++v6;
      } else if (text[v6] == u'+') {
        ++v6;
      }
    }
  }
  while (v6 < v9) {
    const char16_t c = text[v6];
    if (!(c >= u'0' && c <= u'9')) {
      // iswalpha in the default C locale: ASCII letters only.
      if ((c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z')) {
        return kInvalidArgument;  // *out stays 0
      }
      break;
    }
    v11 |= 4;
    const unsigned d = c - u'0';
    if (v10 < 0x19999999u || (v10 == 429496729u && d <= 5u)) {
      v10 = d + 10u * v10;
    } else {
      v11 |= 2;
    }
    ++v6;
  }
  bool stored = false;
  if ((v11 & 4) != 0) {
    if ((v11 & 2) == 0) {
      if ((v11 & 1) != 0) {
        if (v10 <= 0x80000000u) {
          v10 = 0u - v10;
          stored = true;
        }
      } else if (v10 <= 0x7FFFFFFFu) {
        stored = true;
      }
    }
    if (!stored) {
      v10 = static_cast<unsigned>((v11 & 1) != 0) + 0x7FFFFFFFu;
    }
    *out = static_cast<int>(v10);
    return 0;
  }
  return kInvalidArgument;
}

int lookup_enum_string(const EnumDesc* desc, u16string_view text, int* out,
                       const CssParseTreatment& treatment) {
  // LookupEnumString (0x1803587B8): a1 is the treatment, *a1 the ENUMDESC.
  //   if (!*a1) return E_INVALIDARG;
  //   result = EnumFromString(..., ((_BYTE)a1[5] & 4) != 0);
  //   if (result == E_INVALIDARG && ((_BYTE)a1[5] & 2)) return ttol_with_error(...);
  //   return result;
  if (desc == nullptr) return kInvalidArgument;
  const int result =
      enum_from_string(*desc, text, out, (treatment.flags40 & 4) != 0);
  if (result == kInvalidArgument && (treatment.flags40 & 2) != 0) {
    return ttol_with_error(text, out);
  }
  return result;
}

bool css_length_to_thousandths(u16string_view text, int* thousandths) {
  unsigned count = 0;
  const CssUnitInfo* const* order = css_unit_search_order(&count);
  char16_t buffer[129] = {};
  NumericValueParseContext ctx;
  ctx.buffer = buffer;
  ctx.capacity = 129;
  const CssParseTreatment treatment;
  if (parse_value_and_type(text, order, count, treatment, true, true, &ctx) !=
      0) {
    return false;
  }
  if (ctx.unit_type == 0) return false;  // no unit matched
  float value = 0.0f;
  if (convert_float_number(ctx, &value) != 0) return false;
  exponent_shift_float_number(&value, ctx.exponent, ctx.neg_exponent);
  // Base unit types 1..5 (pt, pc, in, cm, mm) convert to inches with the
  // DLL's own BasicConversions table; px and relative units need CUnitInfo
  // (device DPI, font metrics).
  if (ctx.unit_type < 1 || ctx.unit_type > 5) return false;
  const float inches = static_cast<float>(
      apply_basic_conversion(static_cast<double>(value), ctx.unit_type, 3));
  // Store the thousandths with the recovered rounding of SetFloatValueHelper
  // (§201), using the 'in' record (float scale 1000).
  UnitValueStorage storage;
  storage.is_float = false;
  storage.unit_type = 3;
  set_float_value_helper(&storage, inches);
  *thousandths = storage.int_value;
  return true;
}

bool page_margin_thousandths(const PageMargin& margin, int* thousandths) {
  return css_length_to_thousandths(margin.value, thousandths);
}

const CssConversionFactor* find_basic_conversion(int from_type, int to_type) {
  // CUnitValue::BasicConversions (0x18154CC60), 6x6 pairs of int32
  // {numerator, denominator} for the base types 1..6 (pt pc in cm mm em),
  // read directly from the DLL. Rows are the source type, columns the target.
  static const CssConversionFactor kTable[6][6] = {
      // pt
      {{1, 1}, {1, 12}, {1, 72}, {254, 7200}, {2540, 7200}, {20, 1}},
      // pc
      {{12, 1}, {1, 1}, {12, 72}, {3048, 7200}, {30480, 7200}, {240, 1}},
      // in
      {{72, 1}, {72, 12}, {1, 1}, {254, 100}, {2540, 100}, {1440, 1}},
      // cm
      {{7200, 254}, {7200, 3048}, {100, 254}, {1, 1}, {10, 1}, {144000, 254}},
      // mm
      {{7200, 2540}, {7200, 30480}, {100, 2540}, {1, 10}, {1, 1}, {144000, 2540}},
      // em (the 1/1440-inch reference)
      {{1, 20}, {1, 240}, {1, 1440}, {254, 144000}, {2540, 144000}, {1, 1}},
  };
  if (from_type < 1 || from_type > 6 || to_type < 1 || to_type > 6) {
    return nullptr;
  }
  return &kTable[from_type - 1][to_type - 1];
}

double apply_basic_conversion(double value, int from_type, int to_type) {
  const CssConversionFactor* factor = find_basic_conversion(from_type, to_type);
  if (factor == nullptr) return 0.0;
  return value * factor->numerator / factor->denominator;
}

int convert_to_worker(int value, int multiplier, int dpi) {
  // ConvertToWorkerT<21,8,1,1,1> (0x18021C500):
  //   v3 = 10 * a2 * a1 * (__int64)dpi / 1440000;
  //   if (a1 <= 0) { r = 0xC0000001; if (v3 > 0xC0000001) return (unsigned)v3; }
  //   else if (v3 >= 0x3FFFFFFF) return 0x3FFFFFFF;
  //   else return (unsigned)v3;
  const int scaled = static_cast<int>(static_cast<unsigned>(10) *
                                      static_cast<unsigned>(multiplier) *
                                      static_cast<unsigned>(value));
  const std::int64_t v3 = static_cast<std::int64_t>(scaled) * dpi / 1440000;
  if (value <= 0) {
    if (v3 > -1073741823) {
      return static_cast<int>(static_cast<unsigned int>(v3));
    }
    return -1073741823;
  }
  if (v3 >= 0x3FFFFFFF) return 0x3FFFFFFF;
  return static_cast<int>(static_cast<unsigned int>(v3));
}

int get_pixel_value(const UnitValueStorage& value, int multiplier, int dpi) {
  // GetPixelValueT<1,6,0,1> (0x180A508F0): the rounded scaled value, then
  // ConvertToWorkerT<21,8,1,1,1>.
  return convert_to_worker(round_scaled_unit_value(value), multiplier, dpi);
}

int convert_to_worker_points(int value, int dpi) {
  // ConvertToWorkerT<1,8,1,1,1> (0x1802501F8):
  //   v3 = a1 * (__int64)dpi / 72000;
  //   if (a1 <= 0) { r = 0xC0000001; if (v3 > 0xC0000001) return (unsigned)v3; }
  //   else { r = 0x3FFFFFFF; if (v3 < 0x3FFFFFFF) return (unsigned)v3; }
  const std::int64_t v3 = static_cast<std::int64_t>(value) * dpi / 72000;
  if (value <= 0) {
    if (v3 > -1073741823) {
      return static_cast<int>(static_cast<unsigned int>(v3));
    }
    return -1073741823;
  }
  if (v3 >= 0x3FFFFFFF) return 0x3FFFFFFF;
  return static_cast<int>(static_cast<unsigned int>(v3));
}

int get_pixel_value_points(const UnitValueStorage& value, int dpi) {
  // GetPixelValueT<1,7,0,1> (0x180A5095C): identical rounding, then
  // ConvertToWorkerT<7,8,1,1,1>.
  return convert_to_worker_points(round_scaled_unit_value(value), dpi);
}

int find_pseudo_map_index(std::u16string_view name,
                          const char16_t* const* map_names,
                          std::size_t count) {
  // AddPseudoFromPartMap (0x18034E950), the table loop:
  //   for (entry = 0; entry < 0x3F; ++entry, map += 2) {
  //     p = map[0]; remaining = name.length;
  //     while (remaining != 0) {
  //       c = *p; if (!c) break;
  //       t = name[i];
  //       if (t != c && ((c ^ t) != 32 || (c - 65 > 25 && c - 97 > 25)))
  //         goto next;
  //       ++p; --remaining;
  //     }
  //     if (remaining == 0 && *p == 0) break;   // matched
  //   next:;
  //   }
  for (std::size_t entry = 0; entry < count; ++entry) {
    const char16_t* candidate = map_names[entry];
    std::size_t i = 0;
    bool mismatch = false;
    for (; i < name.size(); ++i) {
      const char16_t c = candidate[i];
      if (c == 0) break;
      const char16_t t = name[i];
      if (t != c &&
          ((c ^ t) != 0x20u ||
           ((static_cast<unsigned>(c) - 65u > 25u) &&
            (static_cast<unsigned>(c) - 97u > 25u)))) {
        mismatch = true;
        break;
      }
    }
    if (mismatch) continue;
    if (i == name.size() && candidate[i] == 0) return static_cast<int>(entry);
  }
  return -1;
}

int verify_selector(StyleSelectorPart* selector) {
  // VerifySelector (0x18051C1E0):
  //   flag = selector[+37];
  //   for (group = selector; group; group = group->next_selector) {
  //     saw = false; bad = false; i = 0; part = group;
  //     while (i < 0x40) {
  //       if (flag < 0) {
  //         f = part[+36];
  //         if (f & 0x10) { saw = true;
  //           if (!bad) bad = (part[+32] & 0xFFFF0000) != 0x10000
  //                           || (signed)f < 0 || part[+37] & 1
  //                           || part[+39] & 0x3F || part[+8] || part[+0]
  //                           || part[+40] != -1; }
  //       }
  //       part = part[+16]; ++i; if (!part) break;
  //     }
  //     if (i == 0x40 && part) return E_FAIL;
  //     if (flag < 0 && saw && !bad)
  //       for (p = group; p; p = p[+16]) p[+38] |= 1;
  //   }
  //   return 0;
  if (selector == nullptr) return 0;
  const signed char flag = static_cast<signed char>(selector->flags37);
  for (StyleSelectorPart* group = selector; group != nullptr;
       group = group->next_selector) {
    bool saw = false;
    bool bad = false;
    std::size_t index = 0;
    StyleSelectorPart* part = group;
    while (index < 0x40) {
      if (flag < 0) {
        const unsigned char f36 = part->flags36;
        if ((f36 & 0x10) != 0) {
          saw = true;
          if (!bad) {
            bad = (part->field32 & 0xFFFF0000u) != 0x10000u ||
                  static_cast<signed char>(f36) < 0 ||
                  (part->flags37 & 1) != 0 || (part->flags39 & 0x3F) != 0 ||
                  part->field8 != nullptr || part->field0 != nullptr ||
                  part->field40 != -1;
          }
        }
      }
      part = part->next_part;
      ++index;
      if (part == nullptr) break;
    }
    if (index >= 0x40 && part != nullptr) {
      return static_cast<int>(0x80004005u);
    }
    if (flag < 0 && saw && !bad) {
      for (StyleSelectorPart* p = group; p != nullptr; p = p->next_part) {
        p->flags38 |= 1u;
      }
    }
  }
  return 0;
}

bool is_equal_helper(const UnitValueStorage& value,
                     const UnitValueStorage& other) {
  // IsEqualHelper (0x1804FB4B0):
  //   if (unit != other.unit) return false;
  //   if (!is_float && !other.is_float) return int == other.int;
  //   a = unit ? (is_float ? f : int / float_scale) : NAN;
  //   b = other_unit ? (other.is_float ? f : int / scale) : NAN;
  //   return a == b;
  if (value.unit_type != other.unit_type) return false;
  if (!value.is_float && !other.is_float) {
    return value.int_value == other.int_value;
  }
  const auto internal = [](const UnitValueStorage& v) -> float {
    if (v.unit_type == 0) return std::numeric_limits<float>::quiet_NaN();
    if (v.is_float) return v.float_value;
    const CssUnitInfo* const unit = css_unit_by_type(v.unit_type);
    const float scale = unit != nullptr ? unit->float_scale : 0.0f;
    return scale != 0.0f ? static_cast<float>(v.int_value) / scale : 0.0f;
  };
  return internal(value) == internal(other);
}

int get_value_helper(const UnitValueStorage& value) {
  // GetValueHelper (0x180508F80):
  //   if (this[5] == 0) return *(unsigned int *)this;
  //   v2 = TypeNames[this[4]].float_scale * *(float*)this;
  //   v3 = (int)v2; v4 = fmodf(v2, 1.0); return v4 < 0.5 ? v3 : v3 + 1;
  if (!value.is_float) return value.int_value;
  return round_scaled_unit_value(value);
}

float get_float_value_internal(const UnitValueStorage& value) {
  // GetFloatValueInternal (0x1803DBBB0):
  //   if (!this[4]) return 0.0;
  //   if (this[5] == 1) return *(float*)this;
  //   v3 = TypeNames[this[4]].float_scale;
  //   return v3 != 0.0 ? (float)*(int*)this / v3 : 0.0;
  if (value.unit_type == 0) return 0.0f;
  if (value.is_float) return value.float_value;
  const CssUnitInfo* unit = css_unit_by_type(value.unit_type);
  const float scale = unit != nullptr ? unit->float_scale : 0.0f;
  if (scale != 0.0f) return static_cast<float>(value.int_value) / scale;
  return 0.0f;
}

int convert_float_to(float value, int from_unit, int to_unit,
                     const LengthsToResolveUnitValue& lengths,
                     const CUnitInfoFields& info, float* out) {
  // ConvertFloatTo (0x18053AAD0). Unit ids (TypeNames): 6 em, 7 ex, 8 zzz,
  // 9 px, 16 vh, 17 vw, 18 vmin, 19 vmax, 20 ch, 21 rem.
  const int dpi = info.dpi;            // *(_DWORD *)a5
  const int px_scale = info.field_8;   // *((_DWORD *)a5 + 2)
  const int len[6] = {lengths.field_0,  lengths.field_4,  lengths.field_8,
                     lengths.field_12, lengths.field_16, lengths.field_20};
  const auto invalid_unit = [](int unit) {
    return unit == 0 || (unit > 9 && unit <= 15);
  };
  if (invalid_unit(from_unit) || invalid_unit(to_unit)) return kInvalidArgument;
  if (from_unit == to_unit ||
      (from_unit == 9 && to_unit == 8 && px_scale == dpi)) {
    *out = value;
    return 0;
  }
  double numerator = 1.0;     // v9
  double denominator = 1.0;   // v11
  const double seventy_two = 72.0;  // v10
  int base_from = from_unit;  // a2
  int base_to = to_unit;      // a3
  // Source unit -> base pair (the DLL's first switch).
  switch (from_unit) {
    case 6:  // em
      numerator = static_cast<double>(len[0]);
      break;
    case 7:  // ex -> em
      numerator = static_cast<double>(len[1]);
      base_from = 6;
      break;
    case 8:  // zzz
      numerator = 72.0;
      base_from = 1;
      denominator = static_cast<double>(dpi);
      break;
    case 9:  // px
      numerator = 72.0;
      base_from = 1;
      denominator = static_cast<double>(px_scale);
      break;
    case 16:  // vh
    case 17:  // vw
    case 18:  // vmin
    case 19: {  // vmax
      int length = from_unit == 17 ? len[5] : len[4];
      if (from_unit == 18 && length >= len[5]) length = len[5];
      if (from_unit == 19 && length <= len[5]) length = len[5];
      numerator = static_cast<double>(72 * length);
      base_from = 1;
      denominator = static_cast<double>(
          static_cast<int>(100u * static_cast<unsigned>(dpi)));
      break;
    }
    case 20:  // ch -> em
      numerator = static_cast<double>(len[2]);
      base_from = 6;
      break;
    case 21:  // rem -> em
      numerator = static_cast<double>(len[3]);
      base_from = 6;
      break;
    default:
      break;
  }
  // Target unit -> base pair (the DLL's second switch). The viewport-unit
  // targets jump straight to the BasicConversions step, skipping the
  // base_from == base_to shortcut.
  bool check_equal = true;
  switch (to_unit) {
    case 6:
      denominator *= static_cast<double>(len[0]);
      break;
    case 7:  // ex read as em
      base_to = 6;
      denominator *= static_cast<double>(len[1]);
      break;
    case 8:  // zzz
      base_to = 1;
      denominator *= seventy_two;
      numerator *= static_cast<double>(dpi);
      break;
    case 9:  // px
      base_to = 1;
      denominator *= seventy_two;
      numerator *= static_cast<double>(px_scale);
      break;
    case 16:  // vh
    case 17: {  // vw
      const int length = to_unit == 16 ? len[4] : len[5];
      base_from = 1;
      numerator *= static_cast<double>(72 * length);
      denominator *= static_cast<double>(
          static_cast<int>(100u * static_cast<unsigned>(dpi)));
      check_equal = false;
      break;
    }
    case 18: {  // vmin
      int length = len[4];
      if (length >= len[5]) length = len[5];
      base_from = 1;
      denominator *= static_cast<double>(
          static_cast<int>(100u * static_cast<unsigned>(dpi)));
      numerator *= static_cast<double>(72 * length);
      break;
    }
    case 19: {  // vmax
      int length = len[4];
      if (length <= len[5]) length = len[5];
      base_from = 1;
      numerator *= static_cast<double>(72 * length);
      denominator *= static_cast<double>(
          static_cast<int>(100u * static_cast<unsigned>(dpi)));
      check_equal = false;
      break;
    }
    case 20:  // ch
      base_from = 6;
      numerator *= static_cast<double>(len[2]);
      check_equal = false;
      break;
    case 21:  // rem
      base_from = 6;
      numerator *= static_cast<double>(len[3]);
      check_equal = false;
      break;
    default:
      break;
  }
  // LABEL_23 / LABEL_24.
  if (check_equal && base_from == base_to) {
    *out = static_cast<float>(numerator / denominator *
                              static_cast<double>(value));
    return 0;
  }
  // LABEL_30 / LABEL_31: the pair is scaled by BasicConversions only when both
  // sides are base types 1..6.
  if (base_from <= 0) return kInvalidArgument;
  if (base_from - 1 < 6 && base_to > 0 && base_to - 1 < 6) {
    const CssConversionFactor* factor =
        find_basic_conversion(base_from, base_to);
    if (factor == nullptr) return kInvalidArgument;
    numerator *= static_cast<double>(factor->numerator);
    denominator *= static_cast<double>(factor->denominator);
    *out = static_cast<float>(numerator / denominator *
                              static_cast<double>(value));
    return 0;
  }
  return kInvalidArgument;
}

int get_float_value_in_units(const UnitValueStorage& value, int target_unit,
                             const LengthsToResolveUnitValue& lengths,
                             const CUnitInfoFields& info, float* out) {
  // GetFloatValueInUnits (0x18053AA88):
  //   f = this[4] ? GetFloatValueInternal() : NAN;
  //   return ConvertFloatTo(f, this[4], target, lengths, info, out);
  const float f =
      value.unit_type != 0
          ? get_float_value_internal(value)
          : std::numeric_limits<float>::quiet_NaN();
  return convert_float_to(f, value.unit_type, target_unit, lengths, info, out);
}

bool get_calc_pixel_value_float(const UnitValueStorage& value, float* out) {
  // GetCalcPixelValueFloat (0x1808041E4):
  //   if (this[4] != 23) return 0.0;
  //   return Css3Calc::EvaluateToLayoutFloat(GetValueHelper(this), ...);
  *out = 0.0f;
  if (value.unit_type != 23) return true;
  return false;  // Css3Calc::EvaluateToLayoutFloat (0x18080B7BC) not recovered
}

float layout_float_from_calc(UnitValueStorage result, int clamp_field) {
  // EvaluateToLayoutFloat (0x18080B7BC):
  //   v9 = CalcFromIndex(a1);
  //   EvaluateToLayout(v9, &v15, a2, (int)a4, a5, a6, a7);
  //   v10 = *((_DWORD *)v9 + 4);
  //   if (v17 == 1) ClampFloatToRange(&v15, v10);
  //   else if (v10 != 0x80000000) {
  //     v11 = v10 >> 4;
  //     if (GetValueHelper(&v15) < v11) v15 = v11;
  //   }
  //   return v16 ? GetFloatValueInternal(&v15) : NAN;
  // (v16 is the result's unit type, v17 its is_float flag; the clamp dispatch
  // is exactly CUnitValue::ClampToRange, already ported.)
  clamp_to_range(clamp_field, &result);
  if (result.unit_type != 0) return get_float_value_internal(result);
  return std::numeric_limits<float>::quiet_NaN();
}

bool get_pixels_from_unit_value(const UnitValueStorage& value,
                                const CalcEvalContext& ctx, float* out) {
  // GetPixelsFromUnitValue (0x180155AF4):
  //   v3 = this[4];
  //   if (v3 == 10) return (float)(GetFloatValueInternal() * ctx[24]) / 100.0;
  //   if (v3 > 10) {
  //     if (v3 >= 12) {
  //       if (v3 <= 13) return GetFloatValueInternal();
  //       if (v3 > 15) {
  //         if (v3 <= 21) goto GetFloatValueInUnits(8);
  //         if (v3 == 23) return GetCalcPixelValueFloat(...);
  //       }
  //     }
  //     Fail();
  //   }
  //   if (v3 == 0) Fail();
  //   if (v3 <= 7) goto GetFloatValueInUnits(8);
  //   if (v3 == 8) return is_float ? internal : (float)GetValueHelper();
  //   // px (9): CUnitInfo ? (float)GetPixelValueCore(..., 0, 1, false)
  //   //         : (!IsValueZero -> InvalidArguments) and an uninitialized
  //   //         float is returned.
  *out = 0.0f;
  switch (value.unit_type) {
    case 10: {
      const float internal = get_float_value_internal(value);
      const float product = internal * ctx.percentage;
      *out = static_cast<float>(static_cast<double>(product) / 100.0);
      return true;
    }
    case 12:
    case 13:
      *out = get_float_value_internal(value);
      return true;
    case 8:
      if (value.is_float) {
        *out = get_float_value_internal(value);
      } else {
        *out = static_cast<float>(get_value_helper(value));
      }
      return true;
    case 23:
      return get_calc_pixel_value_float(value, out);
    case 0:
    case 11:
    case 14:
    case 15:
    case 22:
      return false;  // Abandonment::Fail() in the DLL
    case 9: {
      // px: with CUnitInfo, (float)GetPixelValueCore(this, info, 0, 1, false);
      // without, a non-zero value abandons with InvalidArguments and the zero
      // case returns an uninitialized float in the DLL (left unresolved).
      if (!ctx.has_unit_info) return false;
      int pixels = 0;
      if (!get_pixel_value_core(value, ctx.info, 0, 1, false, &pixels))
        return false;
      *out = static_cast<float>(pixels);
      return true;
    }
    default:  // 1..7 and 16..21
      return get_float_value_in_units(value, 8, ctx.lengths, ctx.info, out) >= 0;
  }
}

int evaluate_postfix_stack(std::vector<CalcStackElement>* stack,
                           CalcBinaryOp op, const CalcEvalContext& ctx) {
  // EvaluatePostfixStack (0x18041FF80):
  //   if (!count) return E_FAIL;
  //   for each element: element[+12] = 0;
  //   result = 0;
  //   for (i = 0; i < count && result != 2; ++i)
  //     if (element[i][+0]) {
  //       r = i <= 0 ? -1 : i - element[i-1][+12] - 1;
  //       l = r <= 0 ? -1 : r - element[r-1][+12] - 1;
  //       if (l < 0 || l >= r || r >= i) result = 2;
  //       else {
  //         out_len = i - l + 1;
  //         result = op(&element[l], r - l, &element[r], i - r,
  //                     &element[i], ctx, &consumed);
  //         if (result == 0 && consumed < out_len) {
  //           delete [consumed + l, i);
  //           count += consumed - out_len;
  //           i = l + consumed - 1;
  //         }
  //       }
  //     }
  //   return result != 2 ? 0 : E_FAIL;
  if (stack->empty()) return static_cast<int>(0x80004005u);
  for (CalcStackElement& element : *stack) element.group_length = 0;
  int result = 0;
  for (int i = 0; i < static_cast<int>(stack->size()) && result != 2; ++i) {
    CalcStackElement& element = (*stack)[static_cast<std::size_t>(i)];
    if (element.kind == 0) continue;
    const int right =
        i <= 0 ? -1
               : i - (*stack)[static_cast<std::size_t>(i - 1)].group_length - 1;
    const int left =
        right <= 0
            ? -1
            : right - (*stack)[static_cast<std::size_t>(right - 1)].group_length -
                  1;
    if (left < 0 || left >= right || right >= i) {
      result = 2;
      break;
    }
    const int out_len = i - left + 1;
    // The DLL passes an uninitialized `consumed`; the real callback always
    // writes it, so the port starts at 0.
    std::size_t consumed = 0;
    result = op(&(*stack)[static_cast<std::size_t>(left)],
                static_cast<std::size_t>(right - left),
                &(*stack)[static_cast<std::size_t>(right)],
                static_cast<std::size_t>(i - right), &element, ctx, &consumed);
    if (result == 0 && static_cast<int>(consumed) < out_len) {
      // CImplAry::DeleteMultiple (0x180558088) removes [start, end]
      // inclusive: new_count = count - (end - start + 1).
      stack->erase(
          stack->begin() + (static_cast<std::size_t>(left) + consumed),
          stack->begin() + static_cast<std::size_t>(i) + 1);
      i = left + static_cast<int>(consumed) - 1;
    }
  }
  return result != 2 ? 0 : static_cast<int>(0x80004005u);
}

bool evaluate_binary_op(float left_sum, bool left_is_number, float right_sum,
                        bool right_is_number, int opcode,
                        UnitValueStorage* result) {
  // EvaluateBinaryOp (0x1801559C0):
  //   switch (op[+0]) {
  //     case 2: v = right + left; case 3: v = left - right;
  //     case 4: v = right * left; case 5: v = left / right;
  //     case 6: v = fmodf(left, right); default: Fail();
  //   }
  //   this[+8] = (left is number && right is number) ? 12 : 8;
  //   SetFloatValueHelper(this + 4, v);
  //   *consumed = 1;
  float value = 0.0f;
  switch (opcode) {
    case 2:
      value = right_sum + left_sum;
      break;
    case 3:
      value = left_sum - right_sum;
      break;
    case 4:
      value = right_sum * left_sum;
      break;
    case 5:
      value = left_sum / right_sum;
      break;
    case 6:
      value = std::fmod(left_sum, right_sum);
      break;
    default:
      return false;  // Abandonment::Fail()
  }
  result->unit_type = (left_is_number && right_is_number) ? 12 : 8;
  set_float_value_helper(result, value);
  return true;
}

bool are_close_f(float a, float b) {
  // AreCloseF (0x1803B3010), decoded from the DLL's assembly: with the
  // constants 1e-4f (0x18154AA30) and 0.01f (0x18154AA94),
  //   if (|a| < 1e-4) { if (|b| < 1e-4) return true; }
  //   return max(|a|, |b|) * 0.01f > |a - b|;
  const float abs_a = std::fabs(a);
  const float abs_b = std::fabs(b);
  if (abs_a < 1e-4f && abs_b < 1e-4f) return true;
  return std::max(abs_a, abs_b) * 0.01f > std::fabs(a - b);
}

int simplify_binary_op(CalcStackElement* left, std::size_t left_count,
                       CalcStackElement* right, std::size_t right_count,
                       CalcStackElement* op, const CalcEvalContext& ctx,
                       std::size_t* consumed) {
  // SimplifyBinaryOp (0x18041F8A0), decoded from the DLL's assembly.
  const bool left_is_number = is_calc_stack_group_a_number(left, left_count);
  const bool right_is_number =
      is_calc_stack_group_a_number(right, right_count);
  const int opcode = op->kind;
  if (opcode == 2) {  // add: merge groups of matching number-ness
    if (left_is_number != right_is_number) return 2;
    merge_calc_stack_groups(left, left_count + right_count, consumed);
    return 0;
  }
  if (opcode == 3) {  // subtract: scale the right group by -1, then merge
    if (left_is_number != right_is_number) return 2;
    apply_scalar_to_calc_stack_group(right, right_count, -1.0f, 4);
    merge_calc_stack_groups(left, left_count + right_count, consumed);
    return 0;
  }
  if (opcode == 4) {  // multiply
    float scalar = 0.0f;
    if (right_is_number) {
      // Scale the left group by the right sum.
      if (!get_calc_stack_group_float_sum(right, right_count, ctx, &scalar)) {
        return 2;  // the DLL would use its partial sum
      }
      apply_scalar_to_calc_stack_group(left, left_count, scalar, 4);
      *consumed = left_count;
      return 0;
    }
    if (!left_is_number) return 2;
    // Scale the right group by the left sum, then copy it over the left one.
    if (!get_calc_stack_group_float_sum(left, left_count, ctx, &scalar)) {
      return 2;
    }
    apply_scalar_to_calc_stack_group(right, right_count, scalar, 4);
    *consumed = right_count;
    for (std::size_t i = 0; i < right_count; ++i) {
      left[i].kind = right[i].kind;
      assignment_helper(&left[i].value, right[i].value);
      left[i].group_length = right[i].group_length;
    }
    return 0;
  }
  if (opcode != 5 && opcode != 6) return 2;  // the DLL abandons
  // divide (5) or fmod (6): the right group must be a non-zero number
  if (!right_is_number) return 2;
  float scalar = 0.0f;
  if (!get_calc_stack_group_float_sum(right, right_count, ctx, &scalar)) {
    return 2;
  }
  if (are_close_f(scalar, 0.0f)) return 2;
  apply_scalar_to_calc_stack_group(left, left_count, scalar, opcode);
  *consumed = left_count;
  return 0;
}

int parse_calc_function(CalcSerializerState* calc, CssTokenStreamModel* stream,
                        const CssParseTreatment& treatment) {
  // ParseFunction (0x18041F724):
  //   stream.Skip();
  //   result = ParseAndCreateExpression(stream, treatment, &this[32]);
  //   if (result == 0) return ValidatePostfixExpression(this, treatment);
  //   return result;
  stream->advance();  // vtable+8
  const int result =
      parse_and_create_expression(stream, treatment, &calc->elements);
  if (result == 0) {
    return validate_postfix_expression(&calc->elements, &calc->simplified,
                                       treatment);
  }
  return result;
}

int create_calc(CssTokenStreamModel* stream,
                const CssParseTreatment& treatment, bool is_webkit,
                CalcSerializerState* out) {
  // Create (0x18080B6EC):
  //   p = HeapAlloc(0x80); if (p) calc = Css3Calc(p, is_webkit, treatment[+16]);
  //   result = ParseFunction(calc, stream, treatment);
  //   if (result != 0) delete calc; else *out = calc;
  //   return result;
  // The constructor body is not recovered; only the two fields it is seen to
  // set (the clamp at +16 and the webkit flag) are modelled.
  CalcSerializerState calc;
  calc.clamp = treatment.field16;
  calc.is_webkit = is_webkit;
  const int result = parse_calc_function(&calc, stream, treatment);
  if (result != 0) return result;
  *out = std::move(calc);
  return 0;
}

CalcTextKind calc_text_kind(std::u16string_view text) {
  // Create(text) (0x18041F540):
  //   len = wcslen / a2;
  //   if (len >= 5)  match L"calc("        -> calc;
  //   if (len >= 13) match L"-webkit-calc(" -> webkit;
  //   (each pair: fold the literal char if A-Z, else the text char)
  const auto matches = [](std::u16string_view t, std::u16string_view literal) {
    if (t.size() < literal.size()) return false;
    for (std::size_t i = 0; i < literal.size(); ++i) {
      char16_t a = literal[i];
      char16_t b = t[i];
      if (a == b) continue;
      if (a >= u'A' && a <= u'Z') {
        a = static_cast<char16_t>(a + 32);
      } else if (b >= u'A' && b <= u'Z') {
        b = static_cast<char16_t>(b + 32);
      }
      if (a != b) return false;
    }
    return true;
  };
  if (matches(text, u"calc(")) return CalcTextKind::Calc;
  if (matches(text, u"-webkit-calc(")) return CalcTextKind::WebkitCalc;
  return CalcTextKind::Invalid;
}

int parse_calc_function_text(CalcSerializerState* calc,
                             std::u16string_view text,
                             const CssParseTreatment& treatment) {
  // ParseFunction(text) (0x180420664):
  //   reader.Initialize(text) or return E_INVALIDARG;
  //   while (NextToken() == 41) ;
  //   rc = ParseFunction(this, stream, treatment);
  //   if (rc == 0) {
  //     while (NextToken() == 41) ;
  //     if (stream[+36] != 2) rc = E_INVALIDARG;
  //   }
  //   return rc;
  CssTokenStreamModel stream({});
  if (!initialize_string_reader(&stream, text)) {
    return static_cast<int>(0x80070057u);
  }
  while (stream.next_token() == CssTokenType::Whitespace) {
  }
  const int rc = parse_calc_function(calc, &stream, treatment);
  if (rc != 0) return rc;
  while (stream.next_token() == CssTokenType::Whitespace) {
  }
  if (stream.next_token_state() != 2) return static_cast<int>(0x80070057u);
  return 0;
}

int create_calc_from_text(std::u16string_view text,
                          const CssParseTreatment& treatment,
                          CalcSerializerState* out) {
  // CssFunctionValue::Create(text, len, treatment, out) (0x18041F508):
  //   *out = nullptr; result = Css3Calc::Create(text, len, treatment, &calc);
  //   if (result == 0) *out = calc; return result;
  // Css3Calc::Create(text) (0x18041F540): the name check, then a calc
  // (webkit flag, treatment+16) parsed by ParseFunction(text).
  const CalcTextKind kind = calc_text_kind(text);
  if (kind == CalcTextKind::Invalid) {
    return static_cast<int>(0x80070057u);
  }
  CalcSerializerState calc;
  calc.clamp = treatment.field16;
  calc.is_webkit = kind == CalcTextKind::WebkitCalc;
  const int rc = parse_calc_function_text(&calc, text, treatment);
  if (rc != 0) return rc;
  *out = std::move(calc);
  return 0;
}

int create_css_function_value(std::u16string_view text,
                              const CssParseTreatment& treatment,
                              CalcSerializerState* out) {
  // Create (0x18041F508):
  //   *out = nullptr;
  //   result = Css3Calc::Create(text, len, treatment, &calc);
  //   if (result == 0) *out = calc;
  //   return result;
  *out = CalcSerializerState();
  return create_calc_from_text(text, treatment, out);
}

bool try_consume_css_function_value(CssTokenStreamModel* stream,
                                    std::u16string* buffer,
                                    CalcSerializerState* out,
                                    const CssParseTreatment& treatment,
                                    std::u16string_view source) {
  // TryConsumeCssFunctionValue (0x180832634):
  //   if (buffer.length != 0 || CollectOneComponentIntoBuffer(stream, buffer)) {
  //     return CssFunctionValue::Create(buffer.text ?: L"", buffer.length,
  //                                     treatment, out) == 0;
  //   }
  //   return false;
  if (buffer->empty() &&
      !collect_one_component_into_buffer(stream, buffer, source)) {
    return false;
  }
  return create_css_function_value(*buffer, treatment, out) == 0;
}

bool try_consume_reducible_function_value(CssTokenStreamModel* stream,
                                          std::u16string* buffer,
                                          const CssParseTreatment& treatment,
                                          UnitValueStorage* value,
                                          std::u16string_view source) {
  // TryConsumeReducibleFunctionValue (0x1808327F4):
  //   if (current type != 42) abandon;
  //   ok = TryConsumeCssFunctionValue(stream, buffer, &calc, treatment);
  //   if (ok && calc->ValidatePostfixExpression() == 0 && calc.count == 1)
  //     result = EvaluateToUnitValue(calc, ctx = {}, value);
  //   else result = false;
  //   release calc;
  //   return result;
  if (stream->current_type() != CssTokenType::Function) {
    return false;  // the DLL abandons
  }
  CalcSerializerState calc;
  if (!try_consume_css_function_value(stream, buffer, &calc, treatment,
                                     source)) {
    return false;
  }
  if (validate_postfix_expression(&calc.elements, &calc.simplified, treatment) !=
          0 ||
      calc.elements.size() != 1) {
    return false;
  }
  const CalcEvalContext ctx;
  return evaluate_to_unit_value(calc.elements, ctx, value);
}

int validate_postfix_expression(std::vector<CalcStackElement>* elements,
                                bool* simplified,
                                const CssParseTreatment& treatment) {
  // ValidatePostfixExpression (0x18041F780):
  //   v4 = SimplifyPostfixExpression(this);
  //   if (v4 == 0) {
  //     n = this[11];
  //     if (!IsCalcStackGroupValid(elements, n)) return E_FAIL;
  //     num = IsCalcStackGroupANumber(elements, n);
  //     if ((a2[40] & 1) == 0) {
  //       if ((a2[41] & 1) != 0) goto require_number;
  //       if (num) return v4;
  //     }
  //     if ((a2[41] & 1) == 0) return v4;
  //   require_number:
  //     if (num) return v4;
  //     return E_FAIL;
  //   }
  //   return v4;
  const int result = simplify_postfix_expression(elements, simplified);
  if (result != 0) return result;
  const std::size_t count = elements->size();
  const CalcStackElement* const group = elements->data();
  if (!is_calc_stack_group_valid(group, count)) {
    return static_cast<int>(0x80004005u);
  }
  const bool is_number = is_calc_stack_group_a_number(group, count);
  if ((treatment.flags40 & 1u) == 0) {
    if ((treatment.flags41 & 1u) != 0) {
      return is_number ? result : static_cast<int>(0x80004005u);
    }
    if (is_number) return result;
  }
  if ((treatment.flags41 & 1u) == 0) return result;
  return is_number ? result : static_cast<int>(0x80004005u);
}

void ensure_simplified_and_serialized(CalcSerializerState* calc,
                                      const CUnitInfoFields& info) {
  // EnsureSimplifiedAndSerialized (0x18005E16C), decoded from the DLL's
  // assembly:
  //   if (this[121]) return;
  //   SimplifyPostfixExpression(this);
  //   first = true; CStr::Set(this + 24, L"calc(");
  //   for (i = 0; i < this[11]; ++i)
  //     if (element[i].kind == 0) {
  //       if (!first) CStr::Append(this + 24, L" + ");
  //       v7 = {is_float = 1}; AssignmentHelper(&v7, element[i].value);
  //       if (v7.unit == 8) ConvertToUnitType(&v7, info, 9, 0, 1, 1, 1);
  //       FormatCStrAppend(&v7, this + 24, &LengthNumberPercentageStylesheet,
  //                        true);
  //       first = false;
  //     }
  //   CStr::Append(this + 24, L")"); this[121] = 1;
  if (calc->serialized) return;
  simplify_postfix_expression(&calc->elements, &calc->simplified);
  bool first = true;
  calc->text.Set(u"calc(", 5);
  // SParseAndFormatTreatment::LengthNumberPercentageStylesheet lives at
  // 0x1817025A8, in the zero-filled tail of .data: every field is zero.
  const CssParseTreatment treatment;
  for (std::size_t i = 0; i < calc->elements.size(); ++i) {
    if (calc->elements[i].kind != 0) continue;
    if (!first) calc->text.Append(u" + ");
    UnitValueStorage value;
    value.is_float = true;
    assignment_helper(&value, calc->elements[i].value);
    if (value.unit_type == 8) {
      convert_to_unit_type(&value, info, 9, 0, 1, 1, 1);
    }
    format_cstr_append(&calc->text, value, treatment, nullptr, 0, true);
    first = false;
  }
  calc->text.Append(u")");
  calc->serialized = true;
}

const char16_t* get_calc_string(CalcSerializerState* calc,
                                const CUnitInfoFields* info) {
  // GetString (0x18080B8F0):
  //   EnsureSimplifiedAndSerialized(this, nullptr);
  //   return this[3];
  if (calc->serialized) return calc->text.text();
  if (info == nullptr) {
    // The DLL would dereference the null CUnitInfo for a unit-8 operand;
    // simplify first and report that case instead of crashing.
    simplify_postfix_expression(&calc->elements, &calc->simplified);
    for (const CalcStackElement& element : calc->elements) {
      if (element.kind == 0 && element.value.unit_type == 8) return nullptr;
    }
  }
  const CUnitInfoFields empty;
  ensure_simplified_and_serialized(calc, info != nullptr ? *info : empty);
  return calc->text.text();
}

int get_calc_string_to_buffer(CalcSerializerState* calc,
                              const CUnitInfoFields* info, char16_t* buffer) {
  // GetString(buffer) (0x18080B8B4):
  //   v3 = (*(vtable + 24))(this); return StringCchCopyW(a2, 0x80, v3);
  const char16_t* const text = get_calc_string(calc, info);
  if (text == nullptr) return static_cast<int>(0x80004005u);
  return string_cch_copy_w(buffer, 0x80, text);
}

void handle_number(float value, std::vector<CalcStackElement>* out) {
  // HandleNumber (0x1802DCC90):
  //   v6 = {unit 12, is_float}; SetFloatValueHelper(&v6, value);
  //   v4 = {unit 0, is_float}; AssignmentHelper(&v4, &v6);
  //   out->append({kind 0, value = v4, group_length 0});
  UnitValueStorage typed;
  typed.unit_type = 12;
  typed.is_float = true;
  set_float_value_helper(&typed, value);
  UnitValueStorage assigned;
  assigned.is_float = true;
  assignment_helper(&assigned, typed);
  CalcStackElement element;
  element.kind = 0;
  element.value = assigned;
  out->push_back(element);
}

int handle_unit(std::u16string_view text, const CssParseTreatment& treatment,
                std::vector<CalcStackElement>* out) {
  // HandleUnit (0x180420400):
  //   rc = FromString(&v10, text, len, treatment);
  //   if (rc != 0) return rc;
  //   if (v10.unit != 22) {
  //     v8 = {unit 0, is_float}; AssignmentHelper(&v8, &v10);
  //     out->append({kind 0, value = v8, group_length 0}); return rc;
  //   }
  //   return E_INVALIDARG;
  UnitValueStorage parsed;
  const FromStringResult result =
      from_string(&parsed, text, treatment, treatment.enum_desc);
  if (result != FromStringResult::Ok) {
    return static_cast<int>(0x80070057u);
  }
  if (parsed.unit_type == 22) return static_cast<int>(0x80070057u);
  UnitValueStorage assigned;
  assigned.is_float = true;
  assignment_helper(&assigned, parsed);
  CalcStackElement element;
  element.kind = 0;
  element.value = assigned;
  out->push_back(element);
  return 0;
}

int handle_value(const CssToken& token, std::u16string* buffer,
                 const CssParseTreatment& treatment,
                 std::vector<CalcStackElement>* out) {
  // HandleValue (0x1804202F8):
  //   switch (token[+0]) {
  //     case 2:  GetNumericDouble(); HandleNumber((float)value, out); return 0;
  //     case 37: buffer += token[+24..+32]; buffer += '%'; break;
  //     case 38: buffer += token[+24..+32]; buffer += StringSpan(); break;
  //     default: return E_INVALIDARG;
  //   }
  //   return HandleUnit(buffer.text ?: L"", treatment, out);
  switch (token.type) {
    case CssTokenType::Number:
      handle_number(static_cast<float>(token.get_numeric_double()), out);
      return 0;
    case CssTokenType::Percentage:
      buffer->append(token.number_text);
      buffer->push_back(u'%');
      break;
    case CssTokenType::Dimension:
      buffer->append(token.number_text);
      buffer->append(token.string);  // StringSpan
      break;
    default:
      return static_cast<int>(0x80070057u);
  }
  return handle_unit(*buffer, treatment, out);
}

int handle_possible_unary_op(int op, CssTokenStreamModel* stream,
                             std::u16string* buffer,
                             const CssParseTreatment& treatment,
                             std::vector<int>* op_stack,
                             std::vector<CalcStackElement>* out) {
  // HandlePossibleUnaryOp (0x180420498):
  //   if (stream.Next() == 41) HandleOp(op, op_stack, out);
  //   else HandleValue(stream.Current(), buffer, treatment, out);
  if (stream->advance_and_type() == CssTokenType::Whitespace) {
    handle_op(op, op_stack, out);
    return 0;
  }
  const CssToken* const token = stream->current();
  if (token == nullptr) return static_cast<int>(0x80070057u);
  return handle_value(*token, buffer, treatment, out);
}

int parse_and_create_expression(CssTokenStreamModel* stream,
                                const CssParseTreatment& treatment,
                                std::vector<CalcStackElement>* out) {
  // ParseAndCreateExpression (0x1804200FC):
  //   depth = 1; op_stack = {}; buffer = {};
  //   type = current type;
  //   while (!stream.AtEnd()) {
  //     switch (dispatch(type)) {
  //       ')' : if (--depth == 0) break;
  //             HandleRParen(op_stack, out);
  //       value: rc = HandleValue(current, buffer, treatment, out);
  //       '(' or calc(: ++depth; HandleOp(1, op_stack, out);
  //       '*': HandleOp(4); '/': HandleOp(5); "mod": HandleOp(6);
  //       '+': rc = HandlePossibleUnaryOp(2, ...);
  //       '-': buffer += '-'; rc = HandlePossibleUnaryOp(3, ...);
  //       whitespace: nothing;  default: rc = E_INVALIDARG;
  //     }
  //     if (depth == 0) break;
  //     stream.Next(); buffer.Clear(); type = current type;
  //     if (rc != 0) break;
  //   }
  //   if (rc == 0) { rc = E_INVALIDARG;
  //                  if (type == ')') { PopRemainingOps(op_stack, out); rc = 0; } }
  int depth = 1;
  std::vector<int> op_stack;
  u16string buffer;
  int result = 0;
  CssTokenType type = stream->current_type();
  while (!stream->at_end()) {
    const CalcTokenAction action = calc_token_action(*stream->current());
    bool stop = false;
    switch (action) {
      case CalcTokenAction::CloseGroup:
        if (--depth == 0) {
          stop = true;
        } else {
          handle_rparen(&op_stack, out);
        }
        break;
      case CalcTokenAction::Value:
        result = handle_value(*stream->current(), &buffer, treatment, out);
        break;
      case CalcTokenAction::OpenGroup:
        ++depth;
        handle_op(1, &op_stack, out);
        break;
      case CalcTokenAction::MulOp:
        handle_op(4, &op_stack, out);
        break;
      case CalcTokenAction::DivOp:
        handle_op(5, &op_stack, out);
        break;
      case CalcTokenAction::ModOp:
        handle_op(6, &op_stack, out);
        break;
      case CalcTokenAction::PlusOp:
        result = handle_possible_unary_op(2, stream, &buffer, treatment,
                                         &op_stack, out);
        break;
      case CalcTokenAction::MinusOp:
        buffer.push_back(u'-');
        result = handle_possible_unary_op(3, stream, &buffer, treatment,
                                         &op_stack, out);
        break;
      case CalcTokenAction::Ignore:
        break;
      case CalcTokenAction::Invalid:
        result = static_cast<int>(0x80070057u);
        break;
    }
    if (stop) {
      type = CssTokenType::RParen;
      break;
    }
    stream->advance();
    buffer.clear();
    type = stream->current_type();
    if (result != 0) break;
  }
  if (result == 0) {
    result = static_cast<int>(0x80070057u);
    if (type == CssTokenType::RParen) {
      pop_remaining_ops(&op_stack, out);
      result = 0;
    }
  }
  return result;
}

void handle_op(int op, std::vector<int>* op_stack,
               std::vector<CalcStackElement>* out) {
  // HandleOp (0x180420524):
  //   i = stack.size - 1;
  //   if (stack.size != 0 && op <= stack[i] && op != 1)
  //     while (i > -1) {
  //       o = stack[i]; if (op > o) break;
  //       out->append({kind o}); stack.delete(i); --i;
  //     }
  //   stack.append(op);
  std::size_t i = op_stack->size();
  if (i != 0) {
    --i;
    if (op <= (*op_stack)[i] && op != 1) {
      for (;;) {
        const int top = (*op_stack)[i];
        if (op > top) break;
        CalcStackElement element;
        element.kind = top;
        out->push_back(element);
        op_stack->pop_back();
        if (i == 0) break;
        --i;
      }
    }
  }
  op_stack->push_back(op);
}

void handle_rparen(std::vector<int>* op_stack,
                   std::vector<CalcStackElement>* out) {
  // HandleRParen (0x1802D4788):
  //   i = stack.size - 1;
  //   if (i > -1) do {
  //     o = stack[i]; if (o == 1) break;
  //     out->append({kind o}); stack.delete(i); --i;
  //   } while (i > -1);
  //   stack.delete(i);
  int i = static_cast<int>(op_stack->size()) - 1;
  while (i > -1) {
    const int op = (*op_stack)[i];
    if (op == 1) break;
    CalcStackElement element;
    element.kind = op;
    out->push_back(element);
    op_stack->pop_back();
    --i;
  }
  // The DLL deletes index i unconditionally; a missing '(' (i == -1) is
  // guarded here.
  if (i > -1) op_stack->erase(op_stack->begin() + i);
}

void pop_remaining_ops(std::vector<int>* op_stack,
                       std::vector<CalcStackElement>* out) {
  // PopRemainingOps (0x1804205D8):
  //   for (i = stack.size - 1; i > -1; --i) { out->append({kind stack[i]});
  //                                           stack.delete(i); }
  while (!op_stack->empty()) {
    CalcStackElement element;
    element.kind = op_stack->back();
    out->push_back(element);
    op_stack->pop_back();
  }
}

CalcTokenAction calc_token_action(const CssToken& token) {
  // ParseAndCreateExpression (0x1804200FC), the token dispatch:
  //   12 '*': HandleOp(4);  1 ident: "mod" ? HandleOp(6) : invalid;
  //   2/37/38: HandleValue;  4 '-': append '-', HandlePossibleUnaryOp(3);
  //   5 '+': HandlePossibleUnaryOp(2);  6 '/': HandleOp(5);
  //   17 '(': depth + 1, HandleOp(1);  18 ')': depth - 1, HandleRParen;
  //   41 whitespace: ignored;  42 function: "calc" ? depth + 1, HandleOp(1)
  //   : invalid;  anything else: invalid.
  switch (token.type) {
    case CssTokenType::Star:
      return CalcTokenAction::MulOp;
    case CssTokenType::Ident:
      return token.is_keyword(u"mod") ? CalcTokenAction::ModOp
                                     : CalcTokenAction::Invalid;
    case CssTokenType::Number:
    case CssTokenType::Percentage:
    case CssTokenType::Dimension:
      return CalcTokenAction::Value;
    case CssTokenType::Minus:
      return CalcTokenAction::MinusOp;
    case CssTokenType::Plus:
      return CalcTokenAction::PlusOp;
    case CssTokenType::Slash:
      return CalcTokenAction::DivOp;
    case CssTokenType::LParen:
      return CalcTokenAction::OpenGroup;
    case CssTokenType::RParen:
      return CalcTokenAction::CloseGroup;
    case CssTokenType::Whitespace:
      return CalcTokenAction::Ignore;
    case CssTokenType::Function:
      return token.is_string_equal_to(u"calc") ? CalcTokenAction::OpenGroup
                                              : CalcTokenAction::Invalid;
    default:
      return CalcTokenAction::Invalid;
  }
}

CalcFunctionKind calc_function_kind(const CssTokenStreamModel& stream) {
  // CssFunctionValue::Create (0x180843484):
  //   v7 = current;
  //   v8 = v7->type == 42 && CssToken::IsStringEqualTo(v7, L"calc");
  //   v9 = current;
  //   v10 = v9->type == 42 && CssToken::IsStringEqualTo(v9, L"-webkit-calc");
  //   if (v8 || v10) return Css3Calc::Create(...);
  //   return E_INVALIDARG;
  const CssToken* const token = stream.current();
  if (token != nullptr && token->type == CssTokenType::Function) {
    if (token->is_string_equal_to(u"calc")) return CalcFunctionKind::Calc;
    if (token->is_string_equal_to(u"-webkit-calc")) {
      return CalcFunctionKind::WebkitCalc;
    }
  }
  return CalcFunctionKind::Invalid;
}

int simplify_postfix_expression(std::vector<CalcStackElement>* elements,
                                bool* simplified) {
  // SimplifyPostfixExpression (0x18041FF18):
  //   if (this[+120]) return 0;
  //   ctx = {};
  //   result = EvaluatePostfixStack(&elements, SimplifyBinaryOp, &ctx);
  //   if (result == 0) this[+120] = 1;
  //   return result;
  if (*simplified) return 0;
  const CalcEvalContext ctx;
  const int result =
      evaluate_postfix_stack(elements, simplify_binary_op, ctx);
  if (result == 0) *simplified = true;
  return result;
}

int get_unit_value_type_index(const UnitValueStorage& value) {
  // GetUnitValueTypeIndex (0x18041FCA8), decoded from the DLL's assembly: the
  // switch on the unit type (+4) returns a class index; unlisted types take
  // the abandonment path, reported here as -1.
  switch (value.unit_type) {
    case 1: return 9;
    case 2: return 8;
    case 3: return 6;
    case 4: return 2;
    case 5: return 7;
    case 6: return 3;
    case 7: return 4;
    case 8: return 10;
    case 9: return 10;
    case 10: return 16;
    case 12: return 0;
    case 13: return 0;
    case 16: return 12;
    case 17: return 15;
    case 18: return 14;
    case 19: return 13;
    case 20: return 1;
    case 21: return 11;
    default: return -1;  // the DLL abandons
  }
}

bool compare_calc_stack_elements(const CalcStackElement& left,
                                 const CalcStackElement& right) {
  // CompareCalcStackElements (0x18041FC60):
  //   if (left.kind == 0) {
  //     if (right.kind == 0)
  //       return GetUnitValueTypeIndex(left.value) <
  //              GetUnitValueTypeIndex(right.value);
  //     return true;
  //   }
  //   return false;
  if (left.kind == 0) {
    if (right.kind == 0) {
      return get_unit_value_type_index(left.value) <
             get_unit_value_type_index(right.value);
    }
    return true;
  }
  return false;
}

void merge_calc_stack_groups(CalcStackElement* group, std::size_t count,
                             std::size_t* out_count) {
  // MergeCalcStackGroups (0x18041FA3C):
  //   sort(group, group + count, CompareCalcStackElements);
  //   *out = 0; sum = element[0].unit ? GetFloatValueInternal : NAN;
  //   type = element[0].unit;
  //   for (i = 1; i < count; ++i) {
  //     if (element[i].kind != 0) break;
  //     if (element[i].unit == type) sum += (unit ? value : NAN);
  //     else { store {kind 0, float value sum, unit type}; sum = element[i]
  //            value; type = element[i].unit; }
  //   }
  //   store the final merged operand;
  //   while (*out < 2 * *out - 1) store {kind 2, zero value};
  //   for (i = 0; i < *out; ++i) element[i].group_length = i;
  std::sort(group, group + count, compare_calc_stack_elements);
  *out_count = 0;
  float sum = group[0].value.unit_type != 0
                  ? get_float_value_internal(group[0].value)
                  : std::numeric_limits<float>::quiet_NaN();
  unsigned char type = group[0].value.unit_type;
  for (std::size_t i = 1; i < count; ++i) {
    if (group[i].kind != 0) break;
    if (group[i].value.unit_type == type) {
      sum += group[i].value.unit_type != 0
                 ? get_float_value_internal(group[i].value)
                 : std::numeric_limits<float>::quiet_NaN();
    } else {
      UnitValueStorage merged;
      merged.unit_type = type;
      merged.is_float = true;
      set_float_value_helper(&merged, sum);
      CalcStackElement& slot = group[(*out_count)++];
      slot.kind = 0;
      slot.value = merged;
      slot.group_length = 0;
      sum = group[i].value.unit_type != 0
                ? get_float_value_internal(group[i].value)
                : std::numeric_limits<float>::quiet_NaN();
      type = group[i].value.unit_type;
    }
  }
  UnitValueStorage last;
  last.unit_type = type;
  last.is_float = true;
  set_float_value_helper(&last, sum);
  {
    CalcStackElement& slot = group[(*out_count)++];
    slot.kind = 0;
    slot.value = last;
    slot.group_length = 0;
  }
  const std::size_t target = 2 * *out_count - 1;
  while (*out_count < target) {
    CalcStackElement& slot = group[(*out_count)++];
    slot.kind = 2;
    slot.value = UnitValueStorage{};
    slot.group_length = 0;
  }
  for (std::size_t i = 0; i < *out_count; ++i) {
    group[i].group_length = static_cast<int>(i);
  }
}

void apply_scalar_to_calc_stack_group(CalcStackElement* group,
                                      std::size_t count, float scalar,
                                      int opcode) {
  // ApplyScalarToCalcStackGroup (0x18041F804):
  //   for (i = 0; i < count; ++i) {
  //     if (group[i].kind != 0) continue;
  //     v = group[i].is_float ? GetFloatValueInternal : NAN;
  //     switch (op) { 4: v *= scalar; 5: v /= scalar; 6: v = fmod(v, scalar);
  //                   default: Fail(); }
  //     SetFloatValueHelper(&group[i].value, v);
  //   }
  for (std::size_t i = 0; i < count; ++i) {
    CalcStackElement& element = group[i];
    if (element.kind != 0) continue;
    float v = element.value.is_float
                  ? get_float_value_internal(element.value)
                  : std::numeric_limits<float>::quiet_NaN();
    switch (opcode) {
      case 4:
        v *= scalar;
        break;
      case 5:
        v /= scalar;
        break;
      case 6:
        v = std::fmod(v, scalar);
        break;
      default:
        return;  // the DLL abandons
    }
    set_float_value_helper(&element.value, v);
  }
}

bool is_calc_stack_group_valid(const CalcStackElement* group,
                               std::size_t count) {
  // IsCalcStackGroupValid (0x18041F9D8):
  //   half = count >> 1;
  //   for (i = 0; i <= half; ++i)
  //     if (element[i].group_length != i || element[i].kind != 0) return false;
  //   for (j = half + 1; j < count; ++j)
  //     if (element[j].group_length != j || element[j].kind != 2) return false;
  //   return true;
  if (count == 0) return true;  // the DLL reads element 0 even then
  const std::size_t half = count >> 1;
  for (std::size_t i = 0; i <= half; ++i) {
    if (group[i].group_length != static_cast<int>(i) || group[i].kind != 0) {
      return false;
    }
  }
  for (std::size_t j = half + 1; j < count; ++j) {
    if (group[j].group_length != static_cast<int>(j) || group[j].kind != 2) {
      return false;
    }
  }
  return true;
}

bool is_calc_stack_group_a_number(const CalcStackElement* group,
                                  std::size_t count) {
  // IsCalcStackGroupANumber (0x18041F9AC):
  //   for (each of count elements) if ((unit - 12) > 1) return false;
  //   return true;
  for (std::size_t i = 0; i < count; ++i) {
    const unsigned char unit = group[i].value.unit_type;
    if (!(unit == 12 || unit == 13)) return false;
  }
  return true;
}

bool get_calc_stack_group_float_sum(const CalcStackElement* group,
                                    std::size_t count,
                                    const CalcEvalContext& ctx, float* out) {
  // GetCalcStackGroupFloatSum (0x180155A90):
  //   sum = 0;
  //   for (each of count elements) {
  //     if (element[+0] == 0) sum += GetPixelsFromUnitValue(ctx, element + 4);
  //   }
  //   return sum;
  float sum = 0.0f;
  for (std::size_t i = 0; i < count; ++i) {
    if (group[i].kind != 0) continue;
    float pixels = 0.0f;
    if (!get_pixels_from_unit_value(group[i].value, ctx, &pixels)) return false;
    sum += pixels;
  }
  *out = sum;
  return true;
}

bool evaluate_binary_op_groups(CalcStackElement* left, std::size_t left_count,
                               CalcStackElement* right, std::size_t right_count,
                               CalcStackElement* op, const CalcEvalContext& ctx,
                               std::size_t* consumed) {
  // EvaluateBinaryOp (0x1801559C0):
  //   left_is_number = IsCalcStackGroupANumber(left, left_count);
  //   right_is_number = IsCalcStackGroupANumber(right, right_count);
  //   left_sum = GetCalcStackGroupFloatSum(left, left_count, ctx);
  //   right_sum = GetCalcStackGroupFloatSum(right, right_count, ctx);
  //   switch (op[+0]) { ... } writes into left + 4 / + 8, *consumed = 1;
  const bool left_is_number = is_calc_stack_group_a_number(left, left_count);
  const bool right_is_number = is_calc_stack_group_a_number(right, right_count);
  float left_sum = 0.0f;
  float right_sum = 0.0f;
  if (!get_calc_stack_group_float_sum(left, left_count, ctx, &left_sum))
    return false;
  if (!get_calc_stack_group_float_sum(right, right_count, ctx, &right_sum))
    return false;
  if (!evaluate_binary_op(left_sum, left_is_number, right_sum, right_is_number,
                          op->kind, &left->value)) {
    return false;
  }
  *consumed = 1;
  return true;
}

bool is_value_zero(const UnitValueStorage& value) {
  // IsValueZero (0x18037ABB0):
  //   if (this[5] != 1) return *(int*)this == 0;
  //   return fabsf(*(float*)this) < 0.0001f;
  if (!value.is_float) return value.int_value == 0;
  return std::fabs(value.float_value) < 0.0001f;
}

bool get_pixel_value_core(const UnitValueStorage& value,
                          const CUnitInfoFields& info, int a3, int a4,
                          bool a5, int* out) {
  // GetPixelValueCore (0x180429970):
  //   v10 = rounded stored value; v7 = a3;
  //   if (unit == 9) {
  //     if (100 * info[+8] != info[+0]) return ConvertToWorker(v10, 9, 8, ...);
  //     return clamp(v10);
  //   }
  //   if (unit > 19) return ConvertToWorker(v10, unit, 8, ...);
  //   switch (unit) {
  //     case 0: case 15: return 0;
  //     case 1..7: return ConvertToWorker(v10, unit, 8, ...);
  //     case 8: case 13: case 14: return v10;
  //     case 10: v12 = GetPercentValue(this, v7, true);
  //              if (a5) goto clamp; return SnapLayoutToDocument(info, v12);
  //     case 11: v12 = v7 * v10 / 100; goto clamp;
  //     case 12: v12 = MulDiv(v10, a4 * info[+0], 14400000); goto clamp;
  //     case 16..19: return v7 * GetValueHelper(this) / 10000;
  //   }
  // clamp: negative -> max(v12, -1073741823), else min(v12, 0x3FFFFFFF).
  const int stored =
      value.is_float ? round_scaled_unit_value(value) : value.int_value;
  const auto clamp = [](int v) -> int {
    if (v < 0) return v > -1073741823 ? v : -1073741823;
    return v >= 0x3FFFFFFF ? 0x3FFFFFFF : v;
  };
  if (value.unit_type == 9) {
    if (100 * info.field_8 != info.dpi) {
      *out = convert_to_worker_value(stored, 9, 8, a4, info, 1, 1, a5);
      return true;
    }
    *out = clamp(stored);
    return true;
  }
  if (value.unit_type > 19) {
    *out = convert_to_worker_value(stored, value.unit_type, 8, a4, info, 1, 1,
                                   a5);
    return true;
  }
  switch (value.unit_type) {
    case 0:
    case 15:
      *out = 0;
      return true;
    case 8:
    case 13:
    case 14:
      *out = stored;  // no clamp on this path
      return true;
    case 11:
      *out = clamp(static_cast<int>(static_cast<std::int64_t>(a3) * stored /
                                    100));
      return true;
    case 16:
    case 17:
    case 18:
    case 19:
      *out = static_cast<int>(static_cast<std::int64_t>(a3) *
                              get_value_helper(value) / 10000);
      return true;
    case 10: {
      int v12 = 0;
      if (!get_percent_value(value, a3, true, &v12)) return false;
      *out = a5 ? clamp(v12) : snap_layout_to_document(info, v12);
      return true;
    }
    case 12: {
      // v12 = MulDiv(v10, a4 * DPI, 14400000), then the clamp. The product
      // is 32-bit.
      const int scaled =
          static_cast<int>(static_cast<unsigned>(a4) *
                           static_cast<unsigned>(info.dpi));
      *out = clamp(mul_div(stored, scaled, 14400000));
      return true;
    }
    default:  // 1..7
      *out = convert_to_worker_value(stored, value.unit_type, 8, a4, info, 1, 1,
                                     a5);
      return true;
  }
}

int snap_layout_to_document(const CUnitInfoFields& info, int value) {
  // SnapLayoutToDocument (0x180804444):
  //   if (this[+4] <= 400)
  //     return (this[+64] * (int64)(int)(((this[+144] * (int64)a2)
  //             >> ((uint8)this[+148] - 1)) + 1) >> 1) >> this[+68];
  //   return a2;
  // (the 64-bit shifts mask their count to 6 bits on x86-64)
  if (info.field_4 > 400) return value;
  const std::int64_t shifted =
      (static_cast<std::int64_t>(info.field_144) * value) >>
      ((static_cast<unsigned char>(info.field_148) - 1) & 63);
  const std::int64_t half =
      static_cast<std::int64_t>(static_cast<int>(shifted) + 1) >> 1;
  const std::int64_t scaled =
      static_cast<std::int64_t>(info.layout_doc_unit) * half;
  return static_cast<int>(scaled >> (info.layout_doc_shift & 63));
}

int convert_to_worker_value(int value, int from_unit, int to_unit, int a4,
                            const CUnitInfoFields& info, int a6, int a7,
                            bool a8) {
  // ConvertToWorker (0x1803A9420). The unit scales are the low 16 bits of the
  // TypeNames record's int scale; the products are 32-bit; the final
  // division is 64-bit. The BasicConversions lookups with a -14 index offset
  // are the same table `find_basic_conversion` uses.
  const auto scale16 = [](int unit_type) -> int {
    const CssUnitInfo* unit = css_unit_by_type(unit_type);
    return unit != nullptr
               ? static_cast<int>(static_cast<unsigned short>(unit->scale))
               : 0;
  };
  const auto mul32 = [](int a, int b) -> int {
    return static_cast<int>(static_cast<unsigned>(a) *
                            static_cast<unsigned>(b));
  };
  int v8 = a7;
  std::int64_t v9 = 1;
  int v10 = from_unit;
  const int v11 = to_unit;
  const std::int64_t v12 = value;
  std::int64_t v13 = 1;
  int base_to = to_unit;
  switch (from_unit) {
    case 6:
    case 20:
    case 21:
      v9 = a4;
      v10 = 6;
      break;
    case 7:
      v10 = 6;
      v9 = a4 / 2;
      break;
    case 8: {
      const int v14 = mul32(info.dpi, scale16(8));
      v10 = 1;
      v9 = 72000;
      v13 = v14;
      break;
    }
    case 9: {
      const int v14 = mul32(info.field_8, scale16(9));
      v10 = 1;
      v9 = 72000;
      v13 = v14;
      break;
    }
    case 16:
      v10 = 1;
      v13 = mul32(mul32(100, info.field_8), scale16(16));
      v9 = 72000LL * a7;
      break;
    case 17:
      v10 = 1;
      v13 = mul32(mul32(100, info.field_8), scale16(17));
      v9 = 72000LL * a6;
      break;
    case 18: {
      v10 = 1;
      v13 = mul32(mul32(100, info.field_8), scale16(18));
      const int v22 = a7 >= a6 ? a6 : a7;
      v9 = 72000LL * v22;
      break;
    }
    case 19: {
      v10 = 1;
      v13 = mul32(mul32(100, info.field_8), scale16(19));
      const int v23 = a7 <= a6 ? a6 : a7;
      v9 = 72000LL * v23;
      break;
    }
    default:
      break;
  }
  if (to_unit >= 6) {
    switch (to_unit) {
      case 6:
      case 20:
      case 21:
        base_to = 6;
        v13 *= a4;
        break;
      case 7:
        base_to = 6;
        v13 = v13 * a4 / 2;
        break;
      case 8:
        v9 *= static_cast<std::int64_t>(
            mul32(info.dpi, scale16(to_unit)));
        v13 *= 72000;
        base_to = 1;
        break;
      case 9:
        v9 *= static_cast<std::int64_t>(
            mul32(info.field_8, scale16(to_unit)));
        v13 *= 72000;
        base_to = 1;
        break;
      case 16: {
        v9 *= static_cast<std::int64_t>(
            mul32(mul32(100, info.field_8), scale16(to_unit)));
        const std::int64_t v24 = 72000LL * a7;
        v13 *= v24;
        base_to = 1;
        break;
      }
      case 17: {
        v9 *= static_cast<std::int64_t>(
            mul32(mul32(100, info.field_8), scale16(to_unit)));
        const std::int64_t v24 = 72000LL * a6;
        v13 *= v24;
        base_to = 1;
        break;
      }
      case 18: {
        v9 *= static_cast<std::int64_t>(
            mul32(mul32(100, info.field_8), scale16(to_unit)));
        if (a7 >= a6) v8 = a6;
        const std::int64_t v24 = 72000LL * v8;
        v13 *= v24;
        base_to = 1;
        break;
      }
      case 19: {
        v9 *= static_cast<std::int64_t>(
            mul32(mul32(100, info.field_8), scale16(to_unit)));
        if (a7 <= a6) v8 = a6;
        const std::int64_t v24 = 72000LL * v8;
        v13 *= v24;
        base_to = 1;
        break;
      }
      default:
        break;
    }
  }
  if (v10 != base_to) {
    if (v10 <= 0 || v10 - 1 >= 6 || base_to <= 0 || base_to - 1 >= 6)
      return value;  // (unsigned int)v12
    const CssConversionFactor* factor =
        find_basic_conversion(v10, base_to);
    if (factor == nullptr) return value;
    v9 *= static_cast<std::int64_t>(
        mul32(factor->numerator, scale16(base_to)) / 100);
    v13 *= static_cast<std::int64_t>(
        mul32(factor->denominator, scale16(v10)) / 100);
  }
  int v17 = 0;
  if (v13 != 0) {
    const std::int64_t v15 = v9 * v12;
    if (static_cast<int>(v12) <= 0) {
      if (v11 == 8) {
        const std::int64_t q = v15 / v13;
        v17 = q > -1073741823 ? static_cast<int>(q) : -1073741823;
      } else {
        const std::int64_t q = (v15 - (v13 >> 1)) / v13;
        v17 = q > -1073741823 ? static_cast<int>(q) : -1073741823;
      }
    } else {
      std::int64_t q;
      if (v11 == 8) {
        q = v13 == 1440000 ? v15 / 1440000 : v15 / v13;
      } else {
        const std::int64_t v16 = v15 + (v13 >> 1);
        q = v13 == 9600 ? v16 / 9600 : v16 / v13;
      }
      if (q >= 0x3FFFFFFF) q = 0x3FFFFFFF;
      v17 = static_cast<int>(q);
    }
  }
  if (v11 != 8 || a8) return v17;
  return snap_layout_to_document(info, v17);
}

bool get_percent_value(const UnitValueStorage& value, int basis, bool a3,
                       int* out) {
  // GetPercentValue (0x18023EDB8):
  //   v = GetValueHelper(this); v4 = basis;
  //   if (unit != 10) {
  //     if (a3) return (v4 * v) / 100;   // magic-number signed division
  //     return MulDiv(v4, v, 100);       // not recovered
  //   }
  //   if (!a3) return MulDiv(v4, v, 10000);  // not recovered
  //   return (v4 * v) / 10000;
  const int v = get_value_helper(value);
  const std::int64_t product = static_cast<std::int64_t>(basis) * v;
  if (value.unit_type != 10) {
    if (!a3) {
      *out = mul_div(basis, v, 100);
      return true;
    }
    *out = static_cast<int>(product / 100);
    return true;
  }
  if (!a3) {
    *out = mul_div(basis, v, 10000);
    return true;
  }
  *out = static_cast<int>(product / 10000);
  return true;
}

void set_unit_value(UnitValueStorage* value, int v, int unit_type) {
  // SetValue (0x180441180):
  //   this[4] = unit;
  //   if (this[5]) { v3 = 0; v4 = TypeNames[unit].float_scale;
  //                  if (v4) v3 = (float)v / v4; *(float*)this = v3; }
  //   else *(int*)this = v;
  value->unit_type = static_cast<unsigned char>(unit_type);
  if (value->is_float) {
    const CssUnitInfo* unit = css_unit_by_type(unit_type);
    const float scale = unit != nullptr ? unit->float_scale : 0.0f;
    value->float_value =
        scale != 0.0f ? static_cast<float>(v) / scale : 0.0f;
  } else {
    value->int_value = v;
  }
}

unsigned char set_legacy_shifted_and_masked_value(UnitValueStorage* value,
                                                  int packed) {
  // SetLegacyShiftedAndMaskedValue (0x18053BAEC):
  //   unit = packed & 0xF; shifted = packed >> 4;
  //   was_float = this[5] == 1;
  //   this[4] = unit;
  //   if (was_float) {
  //     f = TypeNames[unit].float_scale;
  //     *(float*)this = f != 0.0 ? (float)shifted / f : 0.0;
  //   } else {
  //     *(int*)this = shifted;
  //   }
  //   return unit;
  const unsigned char unit = static_cast<unsigned char>(packed & 0xF);
  const int shifted = packed >> 4;
  const bool was_float = value->is_float;
  value->unit_type = unit;
  if (was_float) {
    const CssUnitInfo* info = css_unit_by_type(unit);
    const float scale = info != nullptr ? info->float_scale : 0.0f;
    value->float_value = scale != 0.0f ? static_cast<float>(shifted) / scale
                                      : 0.0f;
  } else {
    value->int_value = shifted;
  }
  return unit;
}

bool get_pixel_value(const UnitValueStorage& value, const CUnitInfoFields& info,
                     int a3, int a4, bool a5, int* out) {
  // GetPixelValue (0x180429940):
  //   if (this[4] != 0) return GetPixelValueCore(this, a2, a3, a4, a5);
  //   return 0;
  *out = 0;
  if (value.unit_type == 0) return true;
  return get_pixel_value_core(value, info, a3, a4, a5, out);
}

unsigned char init_from_cpp_serialized_data(UnitValueStorage* value,
                                            int int_value, float float_value,
                                            int unit, int kind) {
  // InitFromCppSerializedData (0x18023C948):
  //   this[4] = a4;
  //   if (a5 == 1) *(float*)this = a3; else if (a5 == 0) *(int*)this = a2;
  //   this[5] = (unsigned char)(a4 - 24) > 5 ? a5 : 0;
  value->unit_type = static_cast<unsigned char>(unit);
  if (kind == 1) {
    value->float_value = float_value;
  } else if (kind == 0) {
    value->int_value = int_value;
  }
  const unsigned char u = static_cast<unsigned char>(unit);
  value->is_float = static_cast<unsigned char>(u - 24) > 5u && kind != 0;
  return static_cast<unsigned char>(kind);
}

void set_from_variant(UnitValueStorage* value, const VariantView& variant) {
  // SetFromVariant (0x18039E0D0):
  //   *(QWORD*)this = 0;
  //   if (a2->vt == 20) *(QWORD*)this = a2->llVal;
  //   else { *(QWORD*)this = 0; this[5] = 0; }
  if (variant.vt == 20) {
    const unsigned long long raw = static_cast<unsigned long long>(
        variant.ll_val);
    value->int_value = static_cast<int>(raw & 0xFFFFFFFFu);
    value->unit_type = static_cast<unsigned char>((raw >> 32) & 0xFF);
    value->is_float = ((raw >> 40) & 1) != 0;
  } else {
    value->int_value = 0;
    value->float_value = 0.0f;
    value->unit_type = 0;
    value->is_float = false;
  }
}

bool is_legal_to_have_no_unit_type_specifier(
    const CssParseTreatment& treatment, const NumericValueParseContext& ctx,
    bool argument) {
  // IsLegalToHaveNoUnitTypeSpecifier (0x1804900BC):
  //   v4 = a2[41]; v5 = 1;
  //   if ((v4 & 4) && v4 >= 0 && a3[12] == 0 && !a4 && !(v4 & 0x19))
  //     v5 = (a2[40] & 1) != 0;
  //   if ((a2[42] & 4) && a4)
  //     return a3[12] ? v5 : 0;
  //   return v5;
  const unsigned char v4 = treatment.flags41;
  bool v5 = true;
  if ((v4 & 4u) != 0 && static_cast<signed char>(v4) >= 0 &&
      ctx.ok == 0 && !argument && (v4 & 0x19u) == 0) {
    v5 = (treatment.flags40 & 1u) != 0;
  }
  if ((treatment.flags42 & 4u) != 0 && argument) {
    return ctx.ok != 0 ? v5 : false;
  }
  return v5;
}


bool is_view_unit(const UnitValueStorage& value) {
  // IsViewUnit (0x1801586F8): return u >= 0x10 && u <= 0x13;
  const unsigned char u = value.unit_type;
  return u >= 0x10u && u <= 0x13u;
}

bool is_percent(const UnitValueStorage& value) {
  // IsPercent (0x1804218B0): return this[4] == 10 && !IsValueZero(this);
  return value.unit_type == 10 && !is_value_zero(value);
}

bool is_null_or_zero(const UnitValueStorage& value) {
  // IsNullOrZero (0x180257A74):
  //   if (this[4] == 0) return 1;
  //   return IsValueZero(this);
  if (value.unit_type == 0) return true;
  return is_value_zero(value);
}

bool is_null_or_enum(const UnitValueStorage& value) {
  // IsNullOrEnum (0x1803DBC50): u = this[4]; return u == 0 || u == 15;
  const unsigned char u = value.unit_type;
  return u == 0 || u == 15;
}

bool is_font_relative_unit(const UnitValueStorage& value) {
  // IsFontRelativeUnit (0x18080424C):
  //   u = this[4]; return (unsigned char)(u - 6) <= 1 || u == 20 || u == 21;
  const unsigned char u = value.unit_type;
  return static_cast<unsigned char>(u - 6) <= 1u || u == 20 || u == 21;
}

bool is_relative_unit(const UnitValueStorage& value) {
  // IsRelativeUnit (0x1801585D8):
  //   if (IsPercent(this)) return 1;
  //   if (IsViewUnit(this)) return 1;
  //   if ((u - 6) <= 1 || u == 20 || u == 21) return 1;
  //   return 0;
  if (is_percent(value)) return true;
  if (is_view_unit(value)) return true;
  return is_font_relative_unit(value);
}

int get_unit_value(const UnitValueStorage& value) {
  // GetUnitValue (0x1807922EC): a thunk to GetValueHelper.
  return get_value_helper(value);
}

int get_percent(const UnitValueStorage& value) {
  // GetPercent (0x1807A7F98): return GetValueHelper(this) / 100;
  return get_value_helper(value) / 100;
}

float get_percent_float(const UnitValueStorage& value) {
  // GetPercentFloat (0x1807A7FC0): return (float)GetValueHelper(this) / 100.0;
  return static_cast<float>(static_cast<double>(get_value_helper(value)) /
                            100.0);
}

void set_points_from_twips(UnitValueStorage* value, int twips) {
  // SetPointsFromTwips (0x180804408):
  //   v3 = MulDiv(nNumber, 1000, 20);
  //   SetValue(this, v3, 1);
  set_unit_value(value, mul_div(twips, 1000, 20), 1);
}

bool is_percent_or_calc_with_percent(const UnitValueStorage& value,
                                     const CssCalcHolderModel* holder) {
  // IsPercentOrCalcWithPercent (0x180226C3C):
  //   if (this[4] == 10 && !IsValueZero(this)) return 1;
  //   if (this[4] == 23) {
  //     v4 = CalcFromIndex(GetValueHelper(this));
  //     stats = 0; GetStats(v4, &stats);
  //     if (stats.byte0) return 1;
  //   }
  //   return 0;
  if (value.unit_type == 10 && !is_value_zero(value)) return true;
  if (value.unit_type == 23 && holder != nullptr) {
    const CalcSerializerState* calc =
        calc_from_index(*holder, get_value_helper(value));
    if (calc != nullptr) {
      CalcStats stats;
      get_calc_stats(calc->elements, &stats);
      return stats.has_percent;
    }
  }
  return false;
}

namespace {
float float_from_bits(unsigned bits) {
  float result;
  std::memcpy(&result, &bits, sizeof(result));
  return result;
}

unsigned float_bits(float value) {
  unsigned bits;
  std::memcpy(&bits, &value, sizeof(bits));
  return bits;
}
}  // namespace

float get_float_value(const UnitValueStorage& value) {
  // GetFloatValue (0x1805B2A4C):
  //   if (this[4] != 0) return GetFloatValueInternal(this);
  //   return *(float*)&1048574;   // 0x000FFFFE
  if (value.unit_type != 0) return get_float_value_internal(value);
  return float_from_bits(1048574u);
}

bool enum_compare(const UnitValueStorage& value, int a2) {
  // EnumCompare (0x1805316D0), from the assembly:
  //   if (this[4] == 15) return GetValueHelper(this) == 0;
  //   return 0;
  // The `J` argument in the mangled name is never read.
  (void)a2;
  if (value.unit_type == 15) return get_value_helper(value) == 0;
  return false;
}

void copy_from(UnitValueStorage* value, const UnitValueStorage& source) {
  // CopyFrom (0x1805187C0), from the assembly:
  //   this[5] = a2[5];
  //   if (this[5] == a2[5]) *(QWORD*)this = *(QWORD*)a2;  // always true
  //   else { this[4] = a2[4]; ... }                        // unreachable
  // The unit type is deliberately not copied on the taken path.
  value->is_float = source.is_float;
  value->int_value = source.int_value;
  value->float_value = source.float_value;
}

void scale_to(UnitValueStorage* value, int unit_type) {
  // ScaleTo (0x180163D50), from the assembly:
  //   u = this[4]; if (!u) return;
  //   if (this[5]) { this[4] = 9; return; }
  //   scale = (unsigned short)TypeNames[u].scale;
  //   if (!scale) { *(DWORD*)this = 0; return; }
  //   SetValue(this, MulDiv(*(DWORD*)this, 100, scale), 9);
  // The target unit argument is never read (the result is always px).
  (void)unit_type;
  if (value->unit_type == 0) return;
  if (value->is_float) {
    value->unit_type = 9;
    return;
  }
  const CssUnitInfo* unit = css_unit_by_type(value->unit_type);
  const unsigned short scale =
      unit != nullptr ? static_cast<unsigned short>(unit->scale) : 0;
  if (scale == 0) {
    value->int_value = 0;
    return;
  }
  set_unit_value(value, mul_div(value->int_value, 100, scale), 9);
}

void scale_pixel_value_by(UnitValueStorage* value, float factor) {
  // ScalePixelValueBy (0x18020E4C0), from the assembly:
  //   if (this[4] != 8) return;
  //   if (this[5]) { if (fabsf(*(float*)this) < 0.0001f) return; }
  //   else if (*(DWORD*)this == 0) return;
  //   if (*(DWORD*)this == 0x3FFFFFFF) return;
  //   if (this[5]) *(float*)this = GetFloatValueInternal(this) * factor;
  //   else *(DWORD*)this = (int)((float)*(DWORD*)this * factor);
  if (value->unit_type != 8) return;
  if (value->is_float) {
    if (std::fabs(value->float_value) < 0.0001f) return;
    if (float_bits(value->float_value) == 0x3FFFFFFFu) return;
    value->float_value = get_float_value_internal(*value) * factor;
  } else {
    if (value->int_value == 0) return;
    if (value->int_value == 0x3FFFFFFF) return;
    value->int_value =
        truncate_float_to_int32(static_cast<float>(value->int_value) * factor);
  }
}

int ensure_long_within_range(const UnitValueStorage& value,
                             const CssParseTreatment& treatment) {
  // EnsureLongWithinRange (0x18054487C):
  //   min = treatment[16]; max = *(INT64*)(treatment + 8);
  //   if (min == INT_MIN && max == 0x7FFFFFFF) return 0;
  //   v = GetValueHelper(this);
  //   if (min != INT_MIN && v < (min >> 4)) return E_INVALIDARG;
  //   if (max != 0x7FFFFFFF && v > ((int)max >> 4)) return E_INVALIDARG;
  //   return 0;
  const int low = treatment.field16;
  const long long high = treatment.field8;
  if (low == static_cast<int>(0x80000000u) && high == 0x7FFFFFFF) return 0;
  const int v = get_value_helper(value);
  if (low != static_cast<int>(0x80000000u) && v < (low >> 4)) {
    return static_cast<int>(0x80070057u);
  }
  if (high != 0x7FFFFFFF && v > (static_cast<int>(high) >> 4)) {
    return static_cast<int>(0x80070057u);
  }
  return 0;
}

int ensure_float_within_range(const UnitValueStorage& value,
                              const CssParseTreatment& treatment) {
  // EnsureFloatWithinRange (0x18055272C):
  //   min = treatment[16]; max = *(INT64*)(treatment + 8);
  //   if (min == INT_MIN && max == 0x7FFFFFFF) return 0;
  //   u = this[4];
  //   f = u ? GetFloatValueInternal(this) : bits(1048574);
  //   v = f * TypeNames[u].float_scale;
  //   if (min != INT_MIN && (float)(min >> 4) > v) return E_INVALIDARG;
  //   if (max != 0x7FFFFFFF && v > (float)((int)max >> 4)) return E_INVALIDARG;
  //   return 0;
  const int low = treatment.field16;
  const long long high = treatment.field8;
  if (low == static_cast<int>(0x80000000u) && high == 0x7FFFFFFF) return 0;
  const float f = value.unit_type != 0 ? get_float_value_internal(value)
                                      : float_from_bits(1048574u);
  const CssUnitInfo* unit = css_unit_by_type(value.unit_type);
  const float v = f * (unit != nullptr ? unit->float_scale : 0.0f);
  if (low != static_cast<int>(0x80000000u) &&
      static_cast<float>(low >> 4) > v) {
    return static_cast<int>(0x80070057u);
  }
  if (high != 0x7FFFFFFF && v > static_cast<float>(static_cast<int>(high) >> 4)) {
    return static_cast<int>(0x80070057u);
  }
  return 0;
}

void scale_for_text_scaling(UnitValueStorage* value, unsigned factor) {
  // ScaleForTextScaling (0x180B7921C), from the assembly:
  //   u = this[4]; if (!u) return;
  //   if (u <= 5 || u == 8 || u == 9) {
  //     v = MulDiv(GetValueHelper(this), factor, 100);
  //     SetValue(this, v, u);
  //   }
  const unsigned char unit = value->unit_type;
  if (unit == 0) return;
  if (unit <= 5 || unit == 8 || unit == 9) {
    const int v =
        mul_div(get_value_helper(*value), static_cast<int>(factor), 100);
    set_unit_value(value, v, unit);
  }
}

int set_float_value_keep_units(UnitValueStorage* value,
                               const CUnitInfoFields& info, float a3,
                               int unit_type, int a5, int a6) {
  // SetFloatValueKeepUnits (0x1808042C0), from the assembly:
  //   v = 0;
  //   if ((unsigned)(unit - 13) > 2)
  //     v = (int)((float)(unsigned short)TypeNames[unit].scale * a3);
  //   u = this[4];
  //   if (unit == u) goto store;
  //   if (!unit || !IsScalerUnit(unit)) return E_INVALIDARG;
  //   if (!u) goto store;
  //   if (IsScalerUnit(u)) {
  //     v = ConvertTo(v, unit, u, info, a6, 1, 1, false); unit = u; goto store;
  //   }
  //   if (unit != 9) v = ConvertToWorker(v, unit, 9, a6, info, 1, 1, false);
  //   unit = 9;
  //   if (u == 10) { t = a5 ? a5 : 1; d = 100 * t;
  //                  r = MulDiv(v, 10000, d); v = d ? r : 0; unit = 10; }
  // store:
  //   SetValue(this, v, unit); return 0;
  int v = 0;
  if (static_cast<unsigned>(unit_type - 13) > 2u) {
    const CssUnitInfo* unit = css_unit_by_type(unit_type);
    const unsigned short scale =
        unit != nullptr ? static_cast<unsigned short>(unit->scale) : 0;
    v = truncate_float_to_int32(static_cast<float>(scale) * a3);
  }
  const unsigned char current = value->unit_type;
  int target = unit_type;
  if (target == current) {
    set_unit_value(value, v, target);
    return 0;
  }
  if (target == 0 || !is_scaler_unit(target)) {
    return static_cast<int>(0x80070057u);
  }
  if (current == 0) {
    set_unit_value(value, v, target);
    return 0;
  }
  if (is_scaler_unit(current)) {
    v = convert_to(v, target, current, info, a6, 1, 1, false);
    set_unit_value(value, v, current);
    return 0;
  }
  if (target != 9) {
    v = convert_to_worker_value(v, target, 9, a6, info, 1, 1, false);
  }
  target = 9;
  if (current == 10) {
    const int t = a5 != 0 ? a5 : 1;
    const int denominator = 100 * t;
    const int r = mul_div(v, 10000, denominator);
    v = denominator != 0 ? r : 0;
    target = 10;
  }
  set_unit_value(value, v, target);
  return 0;
}

bool cs_ni_prefix_equal(const char16_t* s1, int n1, const char16_t* s2,
                        int n2) {
  // _7csnipre (0x180368F90), from the assembly (s1/n1 come from rcx/rdx's
  // shadow slots, s2/n2 from r8/r9): the first n1 code units of s1 are
  // compared with s2, ASCII A-Z folded on both sides:
  //   if (n1 == -1) n1 = wcslen(s1);
  //   if (n2 == -1) n2 = wcslen(s2);
  //   if (n1 > n2) return false;
  //   for (i = 0; i < n1; ++i) {
  //     a = s1[i]; b = s2[i];
  //     if (a >= 'A' && a <= 'Z') a += 0x20;
  //     if (b >= 'A' && b <= 'Z') b += 0x20;
  //     if (a != b) return false;
  //   }
  //   return true;
  const auto length = [](const char16_t* text) {
    std::size_t n = 0;
    while (text[n] != 0) ++n;
    return n;
  };
  if (n1 == -1) n1 = static_cast<int>(length(s1));
  if (n2 == -1) n2 = static_cast<int>(length(s2));
  if (n1 > n2) return false;
  for (int i = 0; i < n1; ++i) {
    char16_t a = s1[i];
    char16_t b = s2[i];
    if (b >= u'A' && b <= u'Z') b = static_cast<char16_t>(b + 0x20);
    if (a >= u'A' && a <= u'Z') a = static_cast<char16_t>(a + 0x20);
    if (a != b) return false;
  }
  return true;
}

namespace {
// IsCharSpaceW (WINHTTP.dll, the import at 0x18147F950): ASCII whitespace
// plus the no-break space (the same recovery as color_value.cpp).
bool is_type_name_space(char16_t wch) {
  return wch == u' ' || (wch >= 0x09 && wch <= 0x0D) || wch == 0x00A0;
}

// TypeNameSearchOrder (0x1816DA190), read from edgehtml.dll: the 18 TypeDesc
// records in search order, with the unit type id (+8) and name length (+0x14).
constexpr TypeDesc kTypeNameSearchOrder[] = {
    {u"px", 9, 2},   {u"%", 10, 1},   {u"pt", 1, 2},   {u"pc", 2, 2},
    {u"in", 3, 2},   {u"cm", 4, 2},   {u"mm", 5, 2},   {u"em", 6, 2},
    {u"ex", 7, 2},   {u"*", 11, 1},   {u"float", 12, 5}, {u"vh", 16, 2},
    {u"vw", 17, 2},  {u"vmin", 18, 4}, {u"vmax", 19, 4}, {u"ch", 20, 2},
    {u"rem", 21, 3}, {u"fr", 22, 2},
};
}  // namespace

int lookup_type_name(u16string_view text, const TypeDesc* table,
                     unsigned count, const CssParseTreatment& treatment,
                     bool allow_prefix, unsigned char* out) {
  // LookupTypeName (0x1804A96D4), from the assembly:
  //   for (i = 0; i < count; ++i) {
  //     desc = table[i]; n = desc[0x14];
  //     if (len < n) continue;
  //     if (!_7csnipre(desc->name, n, text, len)) continue;
  //     if (len > n) {
  //       if (!allow_prefix) break;
  //       if (!IsCharSpaceW(text[n])) continue;
  //       if (!(treatment[0x2A] & 1)) continue;
  //     }
  //     break;
  //   }
  //   if (i == count)
  //     return (treatment[0x29] & 4) || (treatment[0x2A] & 2) ? E_INVALIDARG : 0;
  //   *out = table[i]->type; return 0;
  const int length = static_cast<int>(text.size());
  unsigned i = 0;
  for (; i < count; ++i) {
    const TypeDesc& desc = table[i];
    const int name_length = desc.name_length;
    if (length < name_length) continue;
    if (!cs_ni_prefix_equal(desc.name, name_length, text.data(), length)) {
      continue;
    }
    if (length > name_length) {
      if (!allow_prefix) break;
      if (!is_type_name_space(
              text[static_cast<std::size_t>(name_length)])) {
        continue;
      }
      if ((treatment.flags42 & 1u) == 0) continue;
    }
    break;
  }
  if (i == count) {
    if ((treatment.flags41 & 4u) != 0 || (treatment.flags42 & 2u) != 0) {
      return static_cast<int>(0x80070057u);
    }
    return 0;
  }
  *out = table[i].type;
  return 0;
}

int from_value_and_unit(UnitValueStorage* value, float a1,
                        u16string_view text) {
  // FromValueAndUnit (0x1804A9658), from the assembly:
  //   unsigned char unit = 0;
  //   hr = LookupTypeName(text, len, TypeNameSearchOrder, 18,
  //                       &treatment_1817025A8, true, &unit);
  //   if (hr < 0) return hr;
  //   this[4] = unit;
  //   SetFloatValueHelper(this, a1);
  //   return 0;
  CssParseTreatment treatment;
  treatment.flags41 = 0x4B;
  treatment.flags42 = 0x02;
  unsigned char unit_type = 0;
  const int result = lookup_type_name(
      text, kTypeNameSearchOrder,
      static_cast<unsigned>(std::size(kTypeNameSearchOrder)), treatment, true,
      &unit_type);
  if (result < 0) return result;
  value->unit_type = unit_type;
  set_float_value_helper(value, a1);
  return 0;
}

PixelValueHelperResult pixel_value_helper(const UnitValueStorage& value,
                                          const CUnitInfoFields& info,
                                          const ElementNodeView* element,
                                          int a4, int a5, bool a6, int* out) {
  // PixelValueHelper (0x180804270), from the assembly:
  //   if (this[4] == 0x17)
  //     return GetCalcPixelValue(this, a3, a2, a4, 0, 0, 0);
  //   if (this[4] == 0) return 0;
  //   return GetPixelValueCore(this, a2, a4, a5, false);
  (void)a6;  // never read
  if (value.unit_type == 0x17) {
    (void)element;  // only the unported GetCalcPixelValue would use it
    return PixelValueHelperResult::UnsupportedCalc;
  }
  if (value.unit_type == 0) {
    *out = 0;
    return PixelValueHelperResult::Ok;
  }
  return get_pixel_value_core(value, info, a4, a5, false, out)
             ? PixelValueHelperResult::Ok
             : PixelValueHelperResult::UnsupportedCalc;
}

CalcPixelValueResult get_calc_pixel_value(const UnitValueStorage& value,
                                          const CalcSerializerState& calc,
                                          const ElementNodeView* element,
                                          const CUnitInfoFields* info, int a4,
                                          int* out) {
  // GetCalcPixelValue (0x18025FFD0) -> 0x180260040 -> 0x180260104, decoded
  // from the assembly:
  //   if (this[4] != 23) return 0;
  //   calc = CalcFromIndex(GetValueHelper(this));
  //   result = 0; result.is_float = 0;
  //   ctx = { 0 }; ctx.percentage = (float)a4; ctx.info = a2;
  //   if (element) { GetStats(calc, &stats);
  //                  GetCalcCtxFromNode(element, a6, a7, &ctx, &stats); }
  //   if (calc[0x2C] == 1) {
  //     px = GetPixelsFromUnitValue(&ctx, &calc->elements[0].value);
  //     SetValue(&result, (int)px, 8);
  //   } else if (EvaluateExpression(calc, &ctx, &result) != 0) return error;
  //   ClampToRange(calc[0x10], &result);
  //   return GetValueHelper(&result);
  if (value.unit_type != 23) {
    *out = 0;
    return CalcPixelValueResult::Ok;
  }
  if (element != nullptr) return CalcPixelValueResult::UnsupportedContext;
  CalcEvalContext ctx;
  ctx.percentage = static_cast<float>(a4);
  if (info != nullptr) {
    ctx.info = *info;
    ctx.has_unit_info = true;
  }
  UnitValueStorage result;
  if (calc.elements.size() == 1) {
    float px = 0.0f;
    if (!get_pixels_from_unit_value(calc.elements[0].value, ctx, &px)) {
      return CalcPixelValueResult::UnsupportedContext;
    }
    set_unit_value(&result, truncate_float_to_int32(px), 8);
  } else if (evaluate_expression(calc.elements, ctx, &result) != 0) {
    return CalcPixelValueResult::InvalidExpression;
  }
  clamp_to_range(calc.clamp, &result);
  *out = get_value_helper(result);
  return CalcPixelValueResult::Ok;
}

void assignment_helper(UnitValueStorage* value,
                       const UnitValueStorage& source) {
  // AssignmentHelper (0x180508F30):
  //   v3 = this[5];
  //   if (v3 == a2[5]) *(QWORD*)this = *(QWORD*)a2;
  //   else { this[4] = a2[4];
  //          if (v3 == 1) *(float*)this = GetFloatValueInternal(a2);
  //          else *(int*)this = GetValueHelper(a2); }
  const bool is_float = value->is_float;
  if (is_float == source.is_float) {
    // The DLL copies the eight bytes (int/float overlap, unit, is_float).
    value->int_value = source.int_value;
    value->float_value = source.float_value;
    value->unit_type = source.unit_type;
    value->is_float = source.is_float;
  } else {
    value->unit_type = source.unit_type;
    if (is_float) {
      value->float_value = get_float_value_internal(source);
    } else {
      value->int_value = get_value_helper(source);
    }
  }
}

void set_on_unit_type(CalcStats* stats, int unit_type) {
  // SetOnUnitType (0x18015558C):
  //   10 -> +0; 16 -> +5; 6 -> +1; 7 -> +2;
  //   otherwise: 18/19 -> word at +5 = 257 (vh and vw);
  //              20 -> +3; 21 -> +4; 17 -> +6.
  switch (unit_type) {
    case 10:
      stats->has_percent = true;
      break;
    case 6:
      stats->has_em = true;
      break;
    case 7:
      stats->has_ex = true;
      break;
    case 20:
      stats->has_ch = true;
      break;
    case 21:
      stats->has_rem = true;
      break;
    case 16:
      stats->has_vh = true;
      break;
    case 17:
      stats->has_vw = true;
      break;
    case 18:
    case 19:
      stats->has_vh = true;
      stats->has_vw = true;
      break;
    default:
      break;
  }
}

void get_calc_stats(const std::vector<CalcStackElement>& elements,
                    CalcStats* stats) {
  // GetStats (0x180155540):
  //   for (each of this[+44] elements at this[+32])
  //     if (element[+0] == 0) SetOnUnitType(stats, element[+8]);
  for (const CalcStackElement& element : elements) {
    if (element.kind == 0) set_on_unit_type(stats, element.value.unit_type);
  }
}

bool has_viewport_unit(const std::vector<CalcStackElement>& elements) {
  // HasViewportUnit (0x18080B93C), from the assembly:
  //   stats = {0}; GetStats(this, &stats);
  //   return stats[6] != 0 || stats[5] != 0;   // vw or vh
  CalcStats stats;
  get_calc_stats(elements, &stats);
  return stats.has_vh || stats.has_vw;
}

bool compare_calcs(const CalcSerializerState& left,
                   const CalcSerializerState& right) {
  // Compare (0x1802A1610), from the assembly:
  //   if (left[0x0C] != right[0x0C]) return false;
  //   if (left[0x10] != right[0x10]) return false;
  //   count = left[0x2C];
  //   if (count != right[0x2C]) return false;
  //   return memcmp(left[0x20], right[0x20], 16 * count) == 0;
  if (left.field_0c != right.field_0c) return false;
  if (left.clamp != right.clamp) return false;
  if (left.elements.size() != right.elements.size()) return false;
  for (std::size_t i = 0; i < left.elements.size(); ++i) {
    const CalcStackElement& a = left.elements[i];
    const CalcStackElement& b = right.elements[i];
    if (a.kind != b.kind) return false;
    if (a.group_length != b.group_length) return false;
    if (a.value.unit_type != b.value.unit_type) return false;
    if (a.value.is_float != b.value.is_float) return false;
    if (a.value.is_float) {
      if (float_bits(a.value.float_value) != float_bits(b.value.float_value)) {
        return false;
      }
    } else if (a.value.int_value != b.value.int_value) {
      return false;
    }
  }
  return true;
}

bool are_equal_calcs(const CalcSerializerState* left,
                     const CalcSerializerState* right) {
  // AreEqual (0x180217DF8), from the assembly:
  //   if (left == right) return true;
  //   if (!left || !right) return false;
  //   return Compare(left, right) != 0;
  if (left == right) return true;
  if (left == nullptr || right == nullptr) return false;
  return compare_calcs(*left, *right);
}

void get_string_cstr_append(CStrModel* out, CalcSerializerState* calc) {
  // GetStringCStrAppend (0x18080B910), from the assembly:
  //   text = this->vtable[0x18]();   // Css3Calc::GetString (0x18080B8F0)
  //   return CStr::Append(a2, text);
  out->Append(get_calc_string(calc, nullptr));
}

void buffered_str_free(BufferedStrModel* buffer) {
  // Free (0x180120A64):
  //   p = *this; if (p) { HeapFree(p); *this = null; }
  if (!buffer->data.empty()) buffer->data.clear();
}

void buffered_str_set(BufferedStrModel* buffer, const char16_t* source) {
  // Set (0x18012099C):
  //   Free(this);
  //   length = source ? strlen(source) : 0;   // UInt64_To_UInt32 checked
  //   capacity = 1024; if (length >= 0x400) capacity = length + 1;
  //   block = CheckAllocation(HeapAlloc(2 * capacity));
  //   this->block = block; this->capacity = capacity;
  //   if (source) StringCchCopyW(block, capacity, source); else block[0] = 0;
  buffered_str_free(buffer);
  const unsigned length =
      source != nullptr
          ? static_cast<unsigned>(std::char_traits<char16_t>::length(source))
          : 0u;
  unsigned capacity = 1024;
  if (length >= 0x400u) capacity = length + 1;
  buffer->length = length;
  buffer->capacity = capacity;
  buffer->data.assign(capacity, 0);
  if (source != nullptr) {
    // StringCchCopyW copies the text and its terminator; it always fits here.
    std::char_traits<char16_t>::copy(buffer->data.data(), source,
                                    static_cast<std::size_t>(length) + 1);
  }
}

void quick_append(BufferedStrModel* buffer, const char16_t* source,
                  std::size_t length) {
  // QuickAppend (0x18011C4E0), from the recovered pseudocode:
  //   if (!data) Set(this, null);
  //   if (length > 0xFFFFFFFF || this->length > ~length) ArithmeticOverflow();
  //   if (this->length + length >= this->capacity) {
  //     extra = length > 0x400 ? (unsigned)(length + 1) : 1024;
  //     new_capacity = this->capacity + extra;
  //     block = CheckAllocation(HeapAlloc(2 * new_capacity));
  //     StringCchCopyNW(block, new_capacity, data, this->length);
  //     Free(this); this->capacity = new_capacity; data = block;
  //   }
  //   available = this->capacity - this->length;
  //   ptr = &data[this->length];
  //   if (available && available <= 0x7FFFFFFF && length <= 0x7FFFFFFE) {
  //     for (i = 0; i < length; ++i) {
  //       c = source[i]; if (!c) break;
  //       *ptr++ = c; if (--available == 0) { --ptr; break; }
  //     }
  //   }
  //   *ptr = 0;
  //   this->length += length;
  if (buffer->data.empty()) buffered_str_set(buffer, nullptr);
  if (length > 0xFFFFFFFFu ||
      buffer->length > static_cast<unsigned>(~length)) {
    return;  // the DLL abandons (ArithmeticOverflow)
  }
  if (buffer->length + static_cast<unsigned>(length) >= buffer->capacity) {
    const unsigned extra =
        length > 0x400u ? static_cast<unsigned>(length + 1) : 1024u;
    const unsigned new_capacity = buffer->capacity + extra;
    buffer->data.resize(new_capacity);  // the new block; old text kept
    buffer->capacity = new_capacity;
  }
  unsigned available = buffer->capacity - buffer->length;
  std::size_t index = buffer->length;
  if (available != 0 && available <= 0x7FFFFFFFu && length <= 0x7FFFFFFEu) {
    for (std::size_t i = 0; i < length; ++i) {
      const char16_t c = source[i];
      if (c == 0) break;
      buffer->data[index++] = c;
      if (--available == 0) {
        --index;
        break;
      }
    }
  }
  if (index >= buffer->data.size()) {
    // The DLL writes past the block when length == capacity; the model grows.
    buffer->data.resize(index + 1);
  }
  buffer->data[index] = 0;
  buffer->length += static_cast<unsigned>(length);
}

bool has_transform_list(const FancyFormatView& format) {
  // HasTransformList (0x1803DB970), from the assembly:
  //   list = this[0x870];
  //   if (!list) return false;
  //   return list[0x10] != 0;
  if (format.transform_list == nullptr) return false;
  return format.transform_list->count != 0;
}

bool is_scale3d(const FancyFormatView& format) {
  // IsScale3D (0x18024FD9C), from the assembly:
  //   CUnitValue one;  // zeroed, float 1.0, unit 12, is_float
  //   SetFloatValueHelper(&one, 1.0f);
  //   return !IsEqualHelper(&this[0x3FC], &one);
  UnitValueStorage one;
  one.is_float = true;
  one.unit_type = 12;
  set_float_value_helper(&one, 1.0f);
  return !is_equal_helper(format.scale, one);
}

bool convert_rotate_to_degrees(float* angle, unsigned char unit) {
  // Shared jump tables (0x1806679F8/0x180667A0C and 0x1806586F4/0x180658708):
  //   switch (u) {
  //     case 0: case 24: break;
  //     case 25: case 29: f *= 180.0f; f /= pi; break;
  //     case 26: f *= 200.0f; break;
  //     case 27: f /= 2pi; break;
  //     default: Abandon();     // units 1..23, 28 and > 29
  //   }
  float f = *angle;
  switch (unit) {
    case 0:
    case 24:
      break;
    case 25:
    case 29:
      f = f * 180.0f;
      f = f / 3.14159274f;
      break;
    case 26:
      f = f * 200.0f;
      break;
    case 27:
      f = f / 6.28318548f;
      break;
    default:
      return false;  // the DLL abandons
  }
  *angle = f;
  return true;
}

bool has_rotate(const FancyFormatView& format) {
  // HasRotate (0x1803DBC00):
  //   f = this[0x3CC]; u = this[0x3D0];
  //   <convert_rotate_to_degrees>
  //   return f != 0.0f;
  float f = format.rotate_angle;
  if (!convert_rotate_to_degrees(&f, format.rotate_unit)) return false;
  return f != 0.0f;
}

bool has_scale(const FancyFormatView& format) {
  // HasScale (0x1803DBB20), from the assembly:
  //   CUnitValue one; // zeroed, float 1.0, unit 12, is_float
  //   if (this[0x3F0] != 12) return true;
  //   f = this[0x3F1] == 1 ? *(float*)&this[0x3EC]
  //                       : (float)(int)this[0x3EC] / 10000.0f;
  //   if (f != GetFloatValueInternal(&one)) return true;
  //   if (!IsEqualHelper(&this[0x3F4], &one)) return true;
  //   if (!IsEqualHelper(&this[0x3FC], &one)) return true;
  //   return false;
  UnitValueStorage one;
  one.is_float = true;
  one.unit_type = 12;
  one.float_value = 1.0f;
  if (format.scale_x.unit_type != 12) return true;
  const float f = format.scale_x.is_float
                      ? format.scale_x.float_value
                      : static_cast<float>(format.scale_x.int_value) /
                            10000.0f;
  if (!(f == get_float_value_internal(one))) return true;  // NaN -> true
  if (!is_equal_helper(format.scale_y, one)) return true;
  if (!is_equal_helper(format.scale, one)) return true;
  return false;
}

bool has_translate(const FancyFormatView& format) {
  // HasTranslate (0x18037AD30), from the assembly:
  //   for each component v at +0x3B4/+0x3BC/+0x3C4 (unit +0x3B8.., is_float
  //   +0x3B9..):
  //     if (is_float) { if (!(|f| < 0.0001f)) return true; }  // comiss jbe
  //     else if (i != 0) return true;
  //   return unit_x == 23 || unit_y == 23 || unit_z == 23;
  const auto non_zero = [](const UnitValueStorage& v) {
    if (v.is_float) return !(std::fabs(v.float_value) < 0.0001f);
    return v.int_value != 0;
  };
  if (non_zero(format.translate_x)) return true;
  if (non_zero(format.translate_y)) return true;
  if (non_zero(format.translate_z)) return true;
  return format.translate_x.unit_type == 23 ||
         format.translate_y.unit_type == 23 ||
         format.translate_z.unit_type == 23;
}

bool is_rotate3d(const FancyFormatView& format) {
  // IsRotate3D (0x18024FDE4), from the assembly:
  //   CUnitValue zero;  // zeroed, float 0.0, unit 12, is_float
  //   SetFloatValueHelper(&zero, 0.0f);
  //   if (!IsEqualHelper(&this[0x3D4], &zero)) return true;
  //   if (!IsEqualHelper(&this[0x3DC], &zero)) return true;
  //   return false;
  UnitValueStorage zero;
  zero.is_float = true;
  zero.unit_type = 12;
  set_float_value_helper(&zero, 0.0f);
  return !(is_equal_helper(format.rotate_x, zero) &&
           is_equal_helper(format.rotate_y, zero));
}

bool get_rotate(const FancyFormatView& format, int count,
                UnitValueStorage* out) {
  // GetRotate worker (0x18029A1D0), from the assembly:
  //   if (count != 1) Abandon();
  //   out[0] = *(QWORD*)&this[0x3CC];
  //   out[1] = *(QWORD*)&this[0x3D4];
  //   out[2] = *(QWORD*)&this[0x3DC];
  //   out[3] = *(QWORD*)&this[0x3E4];
  if (count != 1) return false;  // the DLL abandons
  out[0].int_value = static_cast<int>(float_bits(format.rotate_angle));
  out[0].float_value = format.rotate_angle;
  out[0].unit_type = format.rotate_unit;
  out[0].is_float = format.field_3d1 != 0;
  out[1] = format.rotate_x;
  out[2] = format.rotate_y;
  out[3] = format.rotate_z;
  return true;
}

bool get_scale(const FancyFormatView& format, int count,
               UnitValueStorage* out) {
  // GetScale worker (0x18029B650), from the assembly:
  //   if (count != 3) Abandon();
  //   out[0] = *(QWORD*)&this[0x3EC];
  //   out[1] = *(QWORD*)&this[0x3F4];
  //   out[2] = *(QWORD*)&this[0x3FC];
  if (count != 3) return false;  // the DLL abandons
  out[0] = format.scale_x;
  out[1] = format.scale_y;
  out[2] = format.scale;
  return true;
}

bool get_transform_origin(const FancyFormatView& format, int count,
                          UnitValueStorage* out) {
  // GetTransformOrigin worker (0x18029B750), from the assembly:
  //   if (count != 3) Abandon();
  //   out[0] = *(QWORD*)&this[0x31C];
  //   out[1] = *(QWORD*)&this[0x324];
  //   out[2] = *(QWORD*)&this[0x32C];
  if (count != 3) return false;  // the DLL abandons
  out[0] = format.field_31c;
  out[1] = format.field_324;
  out[2] = format.field_32c;
  return true;
}

bool get_perspective_origin(const FancyFormatView& format, int count,
                            UnitValueStorage* out) {
  // GetPerspectiveOrigin worker (0x18029CD60), from the assembly:
  //   if (count != 2) Abandon();
  //   out[0] = *(QWORD*)&this[0x33C];
  //   out[1] = *(QWORD*)&this[0x344];
  if (count != 2) return false;  // the DLL abandons
  out[0] = format.field_33c;
  out[1] = format.field_344;
  return true;
}

bool get_object_position(const FancyFormatView& format, int count,
                         UnitValueStorage* out) {
  // GetObjectPosition worker (0x18029CCF0), from the assembly:
  //   if (count != 2) Abandon();
  //   out[0] = *(QWORD*)&this[0x404];
  //   out[1] = *(QWORD*)&this[0x40C];
  if (count != 2) return false;  // the DLL abandons
  out[0] = format.field_404;
  out[1] = format.field_40c;
  return true;
}

bool has_perspective(const FancyFormatView& format) {
  // HasPerspective (0x180527C60), with the cold path at 0x18077CF74:
  //   u = this[0x338];
  //   if (!u || u == 15) return false;
  //   if (IsValueZero(&this[0x334])) return false;
  //   return true;
  const unsigned char unit = format.perspective.unit_type;
  if (unit == 0 || unit == 15) return false;
  if (is_value_zero(format.perspective)) return false;
  return true;
}

bool has_3d_individual_transform(const FancyFormatView& format) {
  // Has3DIndividualTransform (0x18024FD44), from the assembly:
  //   if (this[0x3C8] == 0x17) return true;
  //   if (!IsValueZero(this + 0x3C4)) return true;
  //   if (IsRotate3D(this)) return true;
  //   if (IsScale3D(this)) return true;
  //   return false;
  if (format.translate_z.unit_type == 0x17) return true;
  if (!is_value_zero(format.translate_z)) return true;
  if (is_rotate3d(format)) return true;
  if (is_scale3d(format)) return true;
  return false;
}

bool has_display_transform2d(const FancyFormatView& format) {
  // HasDisplayTransform2D (0x180030A60), from the assembly:
  //   if (list && list[0x10]) goto common;
  //   if (HasTranslate(this)) goto common;
  //   f = this[0x3CC]; u = this[0x3D0]; <convert_rotate_to_degrees>;
  //   if (f != 0) goto common;
  //   one = {1.0f, unit 12, float};
  //   if (!IsEqualHelper(&this[0x3EC], &one)) goto common;
  //   if (!IsEqualHelper(&this[0x3F4], &one)) goto common;
  //   if (!IsEqualHelper(&this[0x3FC], &one)) goto common;
  //   return false;
  // common:
  //   if (HasTransformList(this) && list[0x18]) return false;
  //   if (Has3DIndividualTransform(this)) return false;
  //   if (this[0x330] && IsValueZero(this + 0x32C)) return false;
  //   return true;
  bool go_common = false;
  if (format.transform_list != nullptr && format.transform_list->count != 0) {
    go_common = true;
  }
  if (!go_common) {
    if (has_translate(format)) {
      go_common = true;
    } else {
      float angle = format.rotate_angle;
      if (!convert_rotate_to_degrees(&angle, format.rotate_unit)) {
        return false;  // the DLL abandons
      }
      if (angle != 0.0f) {
        go_common = true;
      } else {
        UnitValueStorage one;
        one.is_float = true;
        one.unit_type = 12;
        one.float_value = 1.0f;
        if (!is_equal_helper(format.scale_x, one) ||
            !is_equal_helper(format.scale_y, one) ||
            !is_equal_helper(format.scale, one)) {
          go_common = true;
        } else {
          return false;
        }
      }
    }
  }
  if (format.transform_list != nullptr && format.transform_list->field18 != 0) {
    return false;
  }
  if (has_3d_individual_transform(format)) return false;
  if (format.field_330 != 0 && is_value_zero(format.field_32c)) return false;
  return true;
}

bool has_display_transform3d(const FancyFormatView& format) {
  // HasDisplayTransform3D (0x180030BC0), from the assembly:
  //   if (list && list[0x10]) goto common;
  //   if (HasTranslate(this)) goto common;
  //   f = GetConvertedValue(&this[0x3CC], this[0x3D0]);
  //   if (f != 0) goto common;
  //   one = {1.0f, unit 12, float};
  //   if (!IsEqualHelper(&this[0x3EC], &one)) goto common;
  //   if (!IsEqualHelper(&this[0x3F4], &one)) goto common;
  //   if (!IsEqualHelper(&this[0x3FC], &one)) goto common;
  //   return false;
  // common:
  //   if (HasTransformList(this) && list[0x18]) return true;
  //   if (Has3DIndividualTransform(this)) return true;
  //   if (!this[0x330]) return false;
  //   if (IsValueZero(this + 0x32C)) return false;
  //   return true;
  bool go_common = false;
  if (format.transform_list != nullptr && format.transform_list->count != 0) {
    go_common = true;
  }
  if (!go_common) {
    if (has_translate(format)) {
      go_common = true;
    } else {
      float angle = format.rotate_angle;
      if (!convert_rotate_to_degrees(&angle, format.rotate_unit)) {
        return false;  // the DLL abandons
      }
      if (angle != 0.0f) {
        go_common = true;
      } else {
        UnitValueStorage one;
        one.is_float = true;
        one.unit_type = 12;
        one.float_value = 1.0f;
        if (!is_equal_helper(format.scale_x, one) ||
            !is_equal_helper(format.scale_y, one) ||
            !is_equal_helper(format.scale, one)) {
          go_common = true;
        } else {
          return false;
        }
      }
    }
  }
  if (format.transform_list != nullptr && format.transform_list->field18 != 0) {
    return true;
  }
  if (has_3d_individual_transform(format)) return true;
  if (format.field_330 == 0) return false;
  if (is_value_zero(format.field_32c)) return false;
  return true;
}

bool has_transform(const FancyFormatView& format) {
  // HasTransform (0x180375A80), from the assembly:
  //   if (list && list[0x10]) return true;
  //   if (HasTranslate(this)) return true;
  //   if (GetConvertedValue(&this[0x3CC], this[0x3D0]) != 0) return true;
  //   one = {1.0f, unit 12, float};
  //   if (!IsEqualHelper(&this[0x3EC], &one)) return true;
  //   if (!IsEqualHelper(&this[0x3F4], &one)) return true;
  //   if (!IsEqualHelper(&this[0x3FC], &one)) return true;
  //   return false;
  if (format.transform_list != nullptr && format.transform_list->count != 0) {
    return true;
  }
  if (has_translate(format)) return true;
  float angle = format.rotate_angle;
  if (!convert_rotate_to_degrees(&angle, format.rotate_unit)) {
    return false;  // the DLL abandons in GetConvertedValue
  }
  if (angle != 0.0f) return true;
  UnitValueStorage one;
  one.is_float = true;
  one.unit_type = 12;
  one.float_value = 1.0f;
  if (!is_equal_helper(format.scale_x, one)) return true;
  if (!is_equal_helper(format.scale_y, one)) return true;
  if (!is_equal_helper(format.scale, one)) return true;
  return false;
}

int get_opacity(const FancyFormatView& format, float* out) {
  // GetOpacity (0x1801C79B0), fast path:
  //   if (!a2) return E_POINTER;
  //   VARIANT(VT_R4, this[0x414]) = ...
  if (out == nullptr) return static_cast<int>(0x80004003u);
  *out = format.opacity;
  return 0;
}

int get_visibility(const FancyFormatView& format, int* out) {
  // GetVisibility (0x1802ABC00), fast path:
  //   if (!a3) return E_POINTER;
  //   VARIANT(VT_I4, this[3] & 7) = ...
  if (out == nullptr) return static_cast<int>(0x80004003u);
  *out = format.field_3 & 7;
  return 0;
}

void set_opacity(FancyFormatView* format, const float* opacity) {
  // SetOpacity (0x180259E30), from the assembly:
  //   v = *a2;
  //   a = maxss(0.0f, v);          // (0 > v) ? 0 : v, NaN -> v
  //   f = minss(1.0f, a);          // (1 < a) ? 1 : a, NaN -> a
  //   this[0x854] = f;
  //   this[0x169] = (this[0x169] & ~0x40) | (f == 1.0f ? 0 : 0x40);
  const float v = *opacity;
  const float a = (0.0f > v) ? 0.0f : v;
  const float f = (1.0f < a) ? 1.0f : a;
  format->field_854 = f;
  format->field_169 = static_cast<unsigned char>(
      (format->field_169 & 0xBFu) | (f == 1.0f ? 0u : 0x40u));
}

bool is_preserve3d(const FancyFormatView& format) {
  // IsPreserve3D (0x18053B1F4): return this[0x16C] >> 7;
  return ((format.field_16c >> 7) & 1u) != 0;
}

bool is_figure(const FancyFormatView& format) {
  // IsFigure (0x180524860):
  //   b = this[0x173];
  //   if ((b >> 5) == 1) return false;
  //   if (b < 0x20) return false;
  //   return true;
  const unsigned char b = format.field_173;
  if ((b >> 5) == 1) return false;
  if (b < 0x20) return false;
  return true;
}

bool get_page_break_inside_avoid(const FancyFormatView& format) {
  // GetPageBreakInsideAvoid (0x180534AE4): return this[0x173] & 1;
  return (format.field_173 & 1u) != 0;
}

int get_normalized_flex_direction(const FancyFormatView& format) {
  // GetNormalizedFlexDirection (0x18042C0F0):
  //   if (!(this[0x52E] & 4)) return this[0x16B] & 3;
  //   al = this[0x174]; dl = this[0x173];
  //   if ((al & 0x0C) == 0 || (al & 0x0C) == 4) return (dl >> 2) & 1;
  //   return ((dl & 4) | 8) >> 2;
  if ((format.field_52e & 4u) == 0) return format.field_16b & 3;
  const unsigned char al = format.field_174;
  const unsigned char dl = format.field_173;
  if ((al & 0x0Cu) == 0 || (al & 0x0Cu) == 4u) return (dl >> 2) & 1;
  return (static_cast<int>((dl & 4u) | 8u)) >> 2;
}

bool is_ms_legacy_grid_container(const FancyFormatView& format) {
  // IsMsLegacyGridContainer (0x1804897A0):
  //   if ((this[0x419] & 0x1F) != 0x0E) return false;
  //   return (unsigned char)(this[0x4F] - 0x18) <= 1;
  if ((format.field_419 & 0x1Fu) != 0x0Eu) return false;
  return static_cast<unsigned char>(format.field_4f - 0x18) <= 1u;
}

bool is_webkit_compatible_fieldset(const FancyFormatView& format, int tag) {
  // IsWebkitCompatibleFieldset (0x18031AA08):
  //   if (tag != 0x27) return false;
  //   return (this[0x419] & 0x1F) == 1;
  if (tag != 0x27) return false;
  return (format.field_419 & 0x1Fu) == 1u;
}

bool normalized_dominant_baseline(const FancyFormatView& format) {
  // NormalizedDominantBaseline (0x18006D344):
  //   return (this[0x52A] & 2) != 0 && (this[0x418] & 0x1F) != 0;
  return (format.field_52a & 2u) != 0 && (format.field_418 & 0x1Fu) != 0;
}

bool is_border_color_visited(const FancyFormatView& format, int index) {
  // IsBorderColorVisited (0x1801DB248):
  //   return ((1 << a2) & (this[363] >> 4)) == 1 << a2;
  const int mask = 1 << index;
  return (mask & (format.field_16b >> 4)) == mask;
}

namespace {

// The selector shared by the logical-direction getters: with a2 set the
// height applies when a3 is set or the +2 byte has bit 3; otherwise only when
// bit 3 is set and a3 is clear.
bool logical_field_selector(unsigned char field_2, int a2, int a3) {
  bool selected = false;
  if (a2 != 0) {
    selected = a3 != 0 || (field_2 & 8u) != 0;
  } else if ((field_2 & 8u) != 0) {
    selected = a3 == 0;
  }
  return selected;
}

}  // namespace

int logical_width_offset(const FancyFormatView& format, int a2, int a3) {
  // GetLogicalWidth (0x180A45E64): return (char*)this + 8 * v3 + 468;
  return logical_field_selector(format.field_2, a2, a3) ? 0x1DC : 0x1D4;
}

int get_logical_overflow_x(const FancyFormatView& format, int a2, int a3) {
  // GetLogicalOverflowX (0x180B83704): the selector picks this[357] & 7,
  // otherwise (this[357] >> 3) & 7.
  return logical_field_selector(format.field_2, a2, a3)
             ? (format.field_165 & 7)
             : ((format.field_165 >> 3) & 7);
}

int logical_height_offset(const FancyFormatView& format, int a2, int a3) {
  // GetLogicalHeight (0x180A45E24): return (char*)this + 8 * !v3 + 468;
  return logical_field_selector(format.field_2, a2, a3) ? 0x1D4 : 0x1DC;
}

int get_logical_overflow_y(const FancyFormatView& format, int a2, int a3) {
  // GetLogicalOverflowY (0x180B8373C): the selector picks
  // (this[357] >> 3) & 7, otherwise this[357] & 7.
  return logical_field_selector(format.field_2, a2, a3)
             ? ((format.field_165 >> 3) & 7)
             : (format.field_165 & 7);
}

int logical_clip_index(const FancyFormatView& format, int base, int a3,
                       int a4) {
  // GetLogicalClip (0x180A45DDC):
  //   return (char*)this + 8 * ((a2 + v4) & 3) + 612;
  const int selector = logical_field_selector(format.field_2, a3, a4) ? 1 : 0;
  return (base + selector) & 3;
}

void normalize_calc_width_and_height_for_table_parts(FancyFormatView* format) {
  // NormalizeCalcWidthAndHeightForTableParts (0x180298E1C):
  //   v2 = this[0x419] & 0x1F;
  //   if (!((v2 > 1 && v2 != 5 && v2 < 8) ||
  //         (((this[0x418] & 0x1F) - 9) & 0xF7) == 0)) return;
  //   for (field in {+0x534, +0x53C, +0x554, +0x544, +0x55C, +0x54C})
  //     if (field.unit == 23) SetValue(&field, 0, 0);
  const unsigned char display = format->field_419 & 0x1Fu;
  if (!((display > 1 && display != 5 && display < 8) ||
        (((format->field_418 & 0x1Fu) - 9u) & 0xF7u) == 0)) {
    return;
  }
  UnitValueStorage* fields[] = {&format->field_534, &format->field_53c,
                                &format->field_554, &format->field_544,
                                &format->field_55c, &format->field_54c};
  for (UnitValueStorage* field : fields) {
    if (field->unit_type == 23) set_unit_value(field, 0, 0);
  }
}

bool has_background_image(const FancyFormatView& format,
                          const BackgroundImageListView* list) {
  // HasBackgroundImage (0x1804BF880):
  //   atom = this[+0x186]; if (atom == -1) return 0;
  //   images = Deatomize(atom); if (images->count <= 0) return 0;
  //   for (i = 0; i < images->count; ++i)
  //     if (!ImgCtxCookie::IsEmpty(&images->cookies[i])) return 1;
  //   return 0;
  if (format.field_186 == -1) return false;
  if (list == nullptr || list->cookies.empty()) return false;
  for (const unsigned int cookie : list->cookies) {
    if (!is_empty(ImgCtxCookieView{cookie})) return true;
  }
  return false;
}

bool has_background_propagation_blocking_values(
    const FancyFormatView& format, const BackgroundImageListView* list) {
  // HasBackgroundPropagationBlockingValues (0x1804BF850):
  //   if (!HasBackgroundImage(this)) {
  //     v2 = this[7];
  //     if (v2 == -1 || v2 == 8) return false;
  //   }
  //   return true;
  if (has_background_image(format, list)) return true;
  const signed char v2 = static_cast<signed char>(format.field_7);
  return !(v2 == -1 || v2 == 8);
}

bool has_mask_image(const FancyFormatView& format,
                    const BackgroundImageListView* list) {
  // HasMaskImage (0x18004C328):
  //   atom = this[+0x192]; if (atom == -1) return 0;
  //   images = Deatomize(atom); if (images->count <= 0) return 0;
  //   for (i = 0; i < images->count; ++i)
  //     if (!ImgCtxCookie::IsEmpty(&images->cookies[i])) return 1;
  //   return 0;
  if (format.field_192 == -1) return false;
  if (list == nullptr || list->cookies.empty()) return false;
  for (const unsigned int cookie : list->cookies) {
    if (!is_empty(ImgCtxCookieView{cookie})) return true;
  }
  return false;
}

bool should_swap_selection_colors(const CColorValue& color,
                                  std::uint32_t window_text_color,
                                  std::uint32_t highlight_text_color,
                                  unsigned char device_family_byte,
                                  int high_contrast_mode) {
  // ShouldSwapSelectionColors (0x1807A9994):
  //   InitOnceExecuteOnce(...);
  //   if (device_family_byte == 0 && IsDefined(a1) && high_contrast == 0) {
  //     p = GetPureColorRef(a1); c14 = GetSysColor(14); c13 = GetSysColor(13);
  //     return dist2(p, c14) < dist2(p, c13);
  //   }
  //   return false;
  if (device_family_byte != 0 || !color.is_defined() || high_contrast_mode != 0) {
    return false;
  }
  const std::uint32_t ref = color.get_pure_color_ref();
  const auto channel = [](std::uint32_t v, int i) {
    return static_cast<int>((v >> (8 * i)) & 0xFFu);
  };
  int d2_window = 0;
  int d2_highlight = 0;
  for (int i = 0; i < 3; ++i) {
    const int d_window = channel(ref, i) - channel(window_text_color, i);
    const int d_highlight = channel(ref, i) - channel(highlight_text_color, i);
    d2_window += d_window * d_window;
    d2_highlight += d_highlight * d_highlight;
  }
  return d2_window < d2_highlight;
}

bool set_font_style_value(CssComponentValueModel* value,
                          std::uint64_t source) {
  // SetFontStyleValue (0x18031B4A4):
  //   if (this[0] != 0) InvalidArguments();
  //   this[0] = 5; this[+8 word] = 20; this[+16] = *(QWORD*)a2;
  if (value->type != 0) return false;
  value->type = 5;
  value->field_8 = 20;
  value->payload = source;
  return true;
}

bool set_angle_value(CssComponentValueModel* value, std::uint64_t source) {
  // SetAngleValue (0x180810404):
  //   if (this[0] != 0) InvalidArguments();
  //   this[0] = 3; this[+8 word] = 20; this[+16] = *(QWORD*)a2;
  if (value->type != 0) return false;
  value->type = 3;
  value->field_8 = 20;
  value->payload = source;
  return true;
}

bool set_color_value(CssComponentValueModel* value, std::uint64_t source) {
  // SetColorValue (0x1804248C8):
  //   if (this[0] != 0) InvalidArguments();
  //   this[0] = 4; this[+8 word] = 20; this[+16] = *(QWORD*)a2;
  if (value->type != 0) return false;
  value->type = 4;
  value->field_8 = 20;
  value->payload = source;
  return true;
}

namespace {

long long pack_font_style(const CssFontStyleModel& style) {
  long long packed = 0;
  std::memcpy(&packed, &style, sizeof packed);
  return packed;
}

}  // namespace

bool font_style_from_variant(CssFontStyleModel* style,
                             unsigned short variant_type,
                             long long variant_value) {
  // CssFontStyle(const tagVARIANT&) (0x18025F820):
  //   if (a2->vt != 20) InvalidArguments();
  //   *(QWORD*)this = a2->llVal;
  if (variant_type != 20) return false;
  std::memcpy(style, &variant_value, sizeof variant_value);
  return true;
}

bool init_font_style(CssFontStyleModel* style, int font_style, float angle) {
  // CssFontStyle(_styleFontStyle, float) (0x180524A40):
  //   this->angle = a3; this->style = a2;
  //   if (((a2 - 1) & 0xFFFFFFFD) != 0) { if (a2 != 2) AssertionFailed(); }
  //   else if (a2 != 2 && a3 != 0.0) AssertionFailed();
  style->angle = angle;
  style->style = font_style;
  if (((static_cast<unsigned int>(font_style) - 1u) & 0xFFFFFFFDu) != 0) {
    if (font_style != 2) return false;
  } else if (font_style != 2 && angle != 0.0f) {
    return false;
  }
  return true;
}

long long italic_as_variant() {
  // ItalicAsVariant (0x18056D380): ctor(1, 0.0); vt = 20; llVal = packed.
  CssFontStyleModel style;
  init_font_style(&style, 1, 0.0f);
  return pack_font_style(style);
}

long long normal_as_variant() {
  // NormalAsVariant (0x1805706D8): ctor(3, 0.0); vt = 20; llVal = packed.
  CssFontStyleModel style;
  init_font_style(&style, 3, 0.0f);
  return pack_font_style(style);
}

void write_font_style_to_cbuffer(CBufferModel* out,
                                 const CssFontStyleModel& style,
                                 const char16_t* enum_name) {
  // WriteToCBuffer (0x18080BA14):
  //   CBuffer::Append(a2, StringPtrFromEnum(desc, this->style));
  //   if (this->style == 2 && this->angle != 20.0) {
  //     StringCchPrintfW(buf, 0x80, L" %g%s", angle, L"deg");
  //     CBuffer::Append(a2, buf);
  //   }
  out->Append(std::u16string_view(enum_name != nullptr ? enum_name : u""));
  if (style.style == 2 && style.angle != 20.0f) {
    char narrow[128];
    std::snprintf(narrow, sizeof narrow, " %g%s",
                  static_cast<double>(style.angle), "deg");
    std::u16string text;
    for (const char* p = narrow; *p != 0; ++p) {
      text.push_back(static_cast<char16_t>(static_cast<unsigned char>(*p)));
    }
    out->Append(text);
  }
}

namespace {

// The shared Contains* walk: the flag on this node, or the next node's.
bool contains_flag(const StyleSelectorView* selector,
                   bool (*flag)(const StyleSelectorView&)) {
  while (selector != nullptr) {
    if (flag(*selector)) return true;
    selector = selector->next;
  }
  return false;
}

}  // namespace

bool contains_active(const StyleSelectorView* selector) {
  // ContainsActive (0x1803A3200):
  //   if (this[36] & 0x40) return true;
  //   next = this[+16]; return next && ContainsActive(next);
  return contains_flag(selector, [](const StyleSelectorView& node) {
    return (node.field_24 & 0x40u) != 0;
  });
}

bool contains_keyboard_active(const StyleSelectorView* selector) {
  // ContainsKeyboardActive (0x1803A3230): the same with this[37] & 0x40.
  return contains_flag(selector, [](const StyleSelectorView& node) {
    return (node.field_25 & 0x40u) != 0;
  });
}

bool contains_focus(const StyleSelectorView* selector) {
  // ContainsFocus (0x1803A55D0): the same with this[36] & 0x20.
  return contains_flag(selector, [](const StyleSelectorView& node) {
    return (node.field_24 & 0x20u) != 0;
  });
}

bool contains_hover(const StyleSelectorView* selector) {
  // ContainsHover (0x18053F940):
  //   if (this[36] & 0x10) return 1;
  //   next = this[+16]; return next && ContainsHover(next);
  return contains_flag(selector, [](const StyleSelectorView& node) {
    return (node.field_24 & 0x10u) != 0;
  });
}

bool contains_sibling(const StyleSelectorView* selector) {
  // ContainsSibling (0x18054A200):
  //   if ((this[39] & 0xC0) > 0x40) return 1;
  //   next = this[+16]; return next && ContainsSibling(next);
  return contains_flag(selector, [](const StyleSelectorView& node) {
    return (node.field_27 & 0xC0u) > 0x40u;
  });
}

bool contains_link_only_active(const StyleSelectorView* selector) {
  // ContainsLinkOnlyActive (0x1805641B0):
  //   while (this[39] < 0x40 &&
  //          (!(this[36] & 0x40) || (this[+32] & 0xFFFF0000) == 0x20000)) {
  //     this = this[+16];
  //     if (!this) return 1;
  //   }
  //   return 0;
  while (selector != nullptr && selector->field_27 < 0x40u &&
         ((selector->field_24 & 0x40u) == 0 ||
          (selector->field_32 & 0xFFFF0000u) == 0x20000u)) {
    selector = selector->next;
    if (selector == nullptr) return true;
  }
  return false;
}

bool contains_link_only_hover(const StyleSelectorView* selector) {
  // ContainsLinkOnlyHover (0x1805672C4): the same with +36 bit 0x10.
  while (selector != nullptr && selector->field_27 < 0x40u &&
         ((selector->field_24 & 0x10u) == 0 ||
          (selector->field_32 & 0xFFFF0000u) == 0x20000u)) {
    selector = selector->next;
    if (selector == nullptr) return true;
  }
  return false;
}

int check_import_status(const StyleSheetImportView& sheet) {
  // CheckImportStatus (0x18048C488):
  //   while (this[+40] != 1 &&
  //          (__int16)this[+148] == this[+148] >> 16) {
  //     next = this[+72];
  //     if (!next) { SetReadyState(this, 4); return; }
  //     if (next == this) return;
  //     this = next;
  //   }
  const StyleSheetImportView* current = &sheet;
  while (current->field_40 != 1u &&
         static_cast<std::int16_t>(current->field_148) ==
             static_cast<int>(current->field_148) >> 16) {
    const StyleSheetImportView* next = current->next;
    if (next == nullptr) return 4;  // SetReadyState(4)
    if (next == current) return 0;
    current = next;
  }
  return 0;
}

const StyleSelectorView* preceding_parent_requirement(
    const StyleSelectorView* selector) {
  // PrecedingParentRequirement (0x1802611A0):
  //   do { v1 = this[39] >> 6;
  //        this = v1 ? this[+16] : null; } while (this && v1 != 1);
  //   return this;
  int v1 = 0;
  do {
    v1 = selector->field_27 >> 6;
    selector = v1 != 0 ? selector->next : nullptr;
  } while (selector != nullptr && v1 != 1);
  return selector;
}

int get_disabled(unsigned int field_128, std::int16_t* out) {
  // get_disabled (0x1808358D0):
  //   if (!a2) return 0x80004003;
  //   *a2 = -((this[+128] & 1) != 0); return 0;
  if (out == nullptr) return static_cast<int>(0x80004003u);
  *out = static_cast<std::int16_t>(-((field_128 & 1u) != 0));
  return 0;
}

std::u16string get_ie9_type() {
  // get_ie9_type (0x180835AF0):
  //   *a2 = SysAllocString(L"text/css"); return 0;
  return u"text/css";
}

void set_border_spacing(FancyFormatView* format,
                        const UnitValueStorage& horizontal,
                        const UnitValueStorage& vertical) {
  // SetBorderSpacing (0x180552154):
  //   AssignmentHelper(&this[0x30C], a2);
  //   AssignmentHelper(&this[0x314], a3);
  assignment_helper(&format->border_spacing, horizontal);
  assignment_helper(&format->border_spacing_v, vertical);
}

bool set_object_position(FancyFormatView* format, const UnitValueStorage& x,
                         const UnitValueStorage& y, int count) {
  // SetObjectPosition (0x1807AA0E0):
  //   if (a3 != 2) InvalidArguments();
  //   this[0x404] = a2[0]; this[0x40C] = a2[1];
  if (count != 2) return false;
  format->field_404 = x;
  format->field_40c = y;
  return true;
}

bool set_perspective_origin(FancyFormatView* format,
                            const UnitValueStorage& x,
                            const UnitValueStorage& y, int count) {
  // SetPerspectiveOrigin (0x1807AA124):
  //   if (a3 != 2) InvalidArguments();
  //   this[0x33C] = a2[0]; this[0x344] = a2[1];
  if (count != 2) return false;
  format->field_33c = x;
  format->field_344 = y;
  return true;
}

bool set_scale(FancyFormatView* format, const UnitValueStorage& x,
               const UnitValueStorage& y, const UnitValueStorage& z,
               int count) {
  // SetScale (0x1807AA168):
  //   if (a3 != 3) InvalidArguments();
  //   this[0x3EC] = a2[0]; this[0x3F4] = a2[1]; this[0x3FC] = a2[2];
  if (count != 3) return false;
  format->scale_x = x;
  format->scale_y = y;
  format->scale = z;
  return true;
}

char normalize_editability(CharFormatView* format, ElementNodeView* element) {
  // NormalizeEditability (0x18052CAC0):
  //   tag = a2[+122];
  //   if (tag == 61) {
  //     v4 = IsTextAndNotHiddenInternal((a2[+364] >> 4) & 0x1F) &&
  //          !(a2[+368] & 2) && !(this[0] & 0x20);
  //     a2[+464] = this[0x9F] & 3;
  //   } else {
  //     if (tag != 113) return tag;
  //     v4 = !(a2[+284] & 0x20) && !(this[0] & 0x20);
  //     a2[+340] = this[0x9F] & 3;
  //   }
  //   if (v4) { this[0x9F] = (this[0x9F] & 0xFC) | 1; a2[+172] |= 0x20000; }
  //   else { this[0x9F] &= 0xFC; a2[+172] &= ~0x20000; }
  //   return this[0x9F];
  const short tag = static_cast<short>(element->tag_dword120 >> 16);
  bool editable;
  if (tag == 61) {
    editable =
        is_text_and_not_hidden_internal((element->field_364 >> 4) & 0x1Fu) &&
        (element->field_368 & 2u) == 0 && (format->flags_0 & 0x20u) == 0;
    element->field_464 = format->field_9f & 3u;
  } else if (tag == 113) {
    editable = (element->field_284 & 0x20u) == 0 &&
               (format->flags_0 & 0x20u) == 0;
    element->field_340 = format->field_9f & 3u;
  } else {
    return static_cast<char>(tag);
  }
  if (editable) {
    format->field_9f = static_cast<unsigned char>((format->field_9f & 0xFCu) | 1u);
    element->field_172 |= 0x20000u;
  } else {
    format->field_9f &= 0xFCu;
    element->field_172 &= ~0x20000u;
  }
  return static_cast<char>(format->field_9f);
}

int compare_for_background_or_visibility_change(
    const FancyFormatView& format, const FancyFormatView& other,
    unsigned int* descriptor_flags) {
  // CompareForBackgroundOrVisibilityChange (0x1802B5F08):
  //   v4 = CColorValue::operator==(a2+0x668, this+0x668);
  //   if (!v4) goto set;
  //   if (this[0x670] != a2[0x670] || ... || this[0x67E] != a2[0x67E] ||
  //       ((this[3] ^ a2[3]) & 7) != 0) goto set;
  //   return v4;
  // set: *a3 |= 0x13; return v4;
  int result = format.background_color.render_equals(other.background_color) ? 1 : 0;
  if (result == 0) {
    *descriptor_flags |= 0x13u;
    return result;
  }
  const unsigned short words_this[] = {
      format.field_670, format.field_672, format.field_676, format.field_678,
      format.field_67a, format.field_67c, format.field_67e};
  const unsigned short words_other[] = {
      other.field_670, other.field_672, other.field_676, other.field_678,
      other.field_67a, other.field_67c, other.field_67e};
  for (int i = 0; i < 7; ++i) {
    result = words_other[i];
    if (words_this[i] != words_other[i]) {
      *descriptor_flags |= 0x13u;
      return result;
    }
  }
  result = static_cast<unsigned char>(format.field_3) ^
           static_cast<unsigned char>(other.field_3);
  if ((result & 7) != 0) *descriptor_flags |= 0x13u;
  return result;
}

unsigned char compute_should_use_content_edge_for_content_clipping(
    FancyFormatView* format, const ElementNodeView& element, int tag) {
  // ComputeShouldUseContentEdgeForContentClipping (0x180527660):
  //   if (tag < 61) goto set;
  //   if (tag == 61) {
  //     if ((this[0x419] & 0x1F) != 0xB || (a2[+364] & 0x1F0) == 0x50) goto clear;
  //     goto set;
  //   }
  //   if (tag == 101 || tag == 113) goto clear;
  //   if (tag == 216) goto set;
  // set:   this[0x52C] &= ~0x80; r = ((this[0x419] & 0x1F) == 11) << 7;
  //        this[0x52C] |= r; return r;
  // clear: this[0x52C] &= ~0x80; return 0;
  const unsigned char display = format->field_419;
  format->field_52c &= static_cast<unsigned char>(~0x80u);
  if (tag == 61) {
    if ((display & 0x1Fu) != 0x0Bu || (element.field_364 & 0x1F0u) == 0x50u) {
      return 0;
    }
    format->field_52c |= 0x80u;
    return 0x80;
  }
  if (tag == 101 || tag == 113) return 0;
  if (tag == 216) {
    format->field_52c |= 0x80u;
    return 0x80;
  }
  // The DLL's char result is the signed 0x80; a flag byte is modeled.
  const unsigned char result = ((display & 0x1F) == 11) ? 0x80 : 0;
  format->field_52c |= result;
  return result;
}

void get_border_spacing_pair(const FancyFormatView& format,
                             UnitValueStorage* out) {
  // GetBorderSpacingPair (0x180299AE0; the exported 0x180299AA0 forwards to
  // it with count 2):
  //   AssignmentHelper(&out[0], &this[0x30C]);
  //   AssignmentHelper(&out[1],
  //                    this[0x318] ? &this[0x314] : &this[0x30C]);
  assignment_helper(&out[0], format.border_spacing);
  if (format.field_318 != 0) {
    assignment_helper(&out[1], format.border_spacing_v);
  } else {
    assignment_helper(&out[1], format.border_spacing);
  }
}

void set_whitespace(FancyFormatView* format, int value) {
  // SetWhitespace (0x180274184): orb $0x40,0x57(%rcx); ret;
  (void)value;  // never read
  format->field_57 |= 0x40u;
}

bool has_marker(const SvgFormatView& format) {
  // HasMarker (0x18004B57C):
  //   if (this[0x30] != -1) return true;
  //   if (this[0x34] != -1) return true;
  //   if (this[0x38] != -1) return true;
  //   return false;
  if (format.field_30 != -1) return true;
  if (format.field_34 != -1) return true;
  if (format.field_38 != -1) return true;
  return false;
}

float get_inverse_scale_x(const WorldTransformView& transform) {
  // GetInverseScaleX (0x18015D6F8):
  //   if (!(this[8] & 0x40000000)) return 1.0f;
  //   return 1.0f / this[4];
  if ((transform.field_8 & 0x40000000u) == 0) return 1.0f;
  return 1.0f / transform.field_4;
}

float get_inverse_scale_y(const WorldTransformView& transform) {
  // GetInverseScaleY (0x18015D718):
  //   if (!(this[8] & 0x40000000)) return 1.0f;
  //   return 1.0f / this[0];
  if ((transform.field_8 & 0x40000000u) == 0) return 1.0f;
  return 1.0f / transform.field_0;
}

int get_writing_mode(const CharFormatView& format) {
  // GetWritingMode (0x180433EF8), with the cold path at 0x180689208:
  //   if ((this[2] & 0x0C) == 4)
  //     base = (((~this[0x54]) >> 6) & 1) | 2;
  //   else
  //     base = (this[0x54] & 0x40) ? 1 : 0;
  //   if (this[0] & 0x200) base |= 4;
  //   return base;
  int base;
  if ((format.field_2 & 0x0Cu) == 4u) {
    base = static_cast<int>(
               (static_cast<unsigned char>(~format.field_54) >> 6) & 1u) |
           2;
  } else {
    base = (format.field_54 & 0x40u) != 0 ? 1 : 0;
  }
  if ((format.flags_0 & 0x200u) != 0) base |= 4;
  return base;
}

bool is_editable(const CharFormatView& format) {
  // IsEditable (0x1802AF978): return (this[0x9F] & 3) != 0;
  return (format.field_9f & 3u) != 0;
}

int get_font_weight(const CharFormatView& format, float* out) {
  // GetFontWeight (0x1802AF570), fast path:
  //   if (!a3) return E_POINTER;
  //   VARIANT(VT_R4, this->format[0x18]) = ...
  if (out == nullptr) return static_cast<int>(0x80004003u);
  *out = format.field_18;
  return 0;
}

bool has_visited_color(const FormatInfoView& format) {
  // HasVisitedColor (0x180523BB0), from the assembly:
  //   a = this[0x2A8]; if (a[0x9D] & 4) return true;
  //   b = this[0x2B8];
  //   if ((signed char)b[3] < 0) return true;
  //   if ((signed char)b[0x167] < 0) return true;
  //   if (b[0x16B] & 0xF0) return true;
  //   c = this[0x2C0]; al = c[0xB2];
  //   if (al & 0x60) return true;
  //   if ((signed char)al < 0) return true;
  //   return false;
  if ((format.block_a[0x9D] & 0x04u) != 0) return true;
  if (static_cast<signed char>(format.block_b[3]) < 0) return true;
  if (static_cast<signed char>(format.block_b[0x167]) < 0) return true;
  if ((format.block_b[0x16B] & 0xF0u) != 0) return true;
  const unsigned char al = format.block_c[0xB2];
  if ((al & 0x60u) != 0) return true;
  if (static_cast<signed char>(al) < 0) return true;
  return false;
}

int evaluate_expression(const std::vector<CalcStackElement>& elements,
                        const CalcEvalContext& ctx, UnitValueStorage* result) {
  // EvaluateExpression (0x1802601BC):
  //   if (calc[+44] == 1) AssignmentHelper(a4, calc[+32] + 4);
  //   else {
  //     stack = copy of calc[+32] x calc[+44];
  //     rc = EvaluatePostfixStack(&stack, EvaluateBinaryOp, ctx);
  //     if (rc == 0) {
  //       if (stack.size == 1) AssignmentHelper(a4, stack.data + 4);
  //       else rc = E_INVALIDARG;
  //     }
  //   }
  //   return rc;
  if (elements.size() == 1) {
    assignment_helper(result, elements[0].value);
    return 0;
  }
  std::vector<CalcStackElement> stack = elements;
  const auto op = [](CalcStackElement* left, std::size_t left_count,
                     CalcStackElement* right, std::size_t right_count,
                     CalcStackElement* op_element, const CalcEvalContext& op_ctx,
                     std::size_t* consumed) -> int {
    // EvaluateBinaryOp: an unresolved group is an abandonment, mapped to the
    // error result 2.
    return evaluate_binary_op_groups(left, left_count, right, right_count,
                                     op_element, op_ctx, consumed)
               ? 0
               : 2;
  };
  const int rc = evaluate_postfix_stack(&stack, op, ctx);
  if (rc != 0) return rc;
  if (stack.size() != 1) return kInvalidArgument;
  assignment_helper(result, stack[0].value);
  return 0;
}

bool evaluate_to_unit_value(const std::vector<CalcStackElement>& elements,
                            const CalcEvalContext& ctx,
                            UnitValueStorage* result) {
  // EvaluateToUnitValue (0x18080B894):
  //   return EvaluateExpression(this, ctx, a3) == 0;
  return evaluate_expression(elements, ctx, result) == 0;
}

int viewport_unit_in_layout(int unit_type, int width, int height) {
  // ViewportUnitInLayout (0x1802B5C64):
  //   layout->vtable[+256](&width, &height);
  //   switch (unit) {
  //     case 16: return height;   case 17: return width;
  //     case 18: return min(width, height);
  //     case 19: return max(width, height);
  //     default: return 0;
  //   }
  switch (unit_type) {
    case 16:  // vh
      return height;
    case 17:  // vw
      return width;
    case 18:  // vmin
      return width >= height ? height : width;
    case 19:  // vmax
      return width <= height ? height : width;
    default:
      return 0;
  }
}

namespace {
// The HTML font-size table at 0x18154CC10: six entries, in twips. A size of 7
// makes the DLL index one dword past the table (0x18154CC28 = 720, read from
// the DLL), which is modeled as the seventh entry.
constexpr int kHtmlSizeTable[7] = {151, 200, 240, 271, 360, 480, 720};
}  // namespace

bool get_height_in_twips(int flags_2, int height_8, int* out) {
  // GetHeightInTwips (0x180478580):
  //   if ((this[+2] & 0x30) != 0x20) return this[+8];
  //   v4 = ConvertTwipsToHtmlSize(this[+8]);
  //   if (v4 <= 7 && v4 > 1) {
  //     v8 = 1;
  //     if (v4 >= 7) v4 = 7; else if (v4 <= 1) v4 = 1;
  //     if (table[v4 - 1] == this[+8]) {
  //       v9 = v4_orig - 1;
  //       if (v9 >= 7) v9 = 7;
  //       else if (v9 <= v8) return table[v8 - 1];
  //       v8 = v9;
  //       return table[v8 - 1];
  //     }
  //   }
  //   return MulDiv(this[+8], 6 - 1, 6);   // not recovered (Win32 import)
  if ((flags_2 & 0x30) != 0x20) {
    *out = height_8;
    return true;
  }
  const int size = convert_twips_to_html_size(height_8);
  if (size <= 7 && size > 1) {
    int clamped = size;
    if (clamped >= 7) {
      clamped = 7;
    } else if (clamped <= 1) {
      clamped = 1;
    }
    if (kHtmlSizeTable[clamped - 1] == height_8) {
      int v9 = size - 1;
      if (v9 >= 7) {
        v9 = 7;
      } else if (v9 <= 1) {
        *out = kHtmlSizeTable[0];
        return true;
      }
      *out = kHtmlSizeTable[v9 - 1];
      return true;
    }
  }
  *out = mul_div(height_8, 5, 6);  // MulDiv(this[+8], 6 - 1, 6)
  return true;
}

int get_font_height_in_twips(unsigned char unit_type, int flags_2,
                             int height_8,
                             const FontSizeContextValues* context) {
  // GetFontHeightInTwips (0x180158CF0):
  //   unit = value[+4];
  //   if (unit >= 8 && unit < 0x14) return 1;
  //   v6 = unit - 6;
  //   if (v6 == 0) {   // em
  //     ... GetHeightInTwips(this) with this[+2] and this[+8] ...
  //   }
  //   v9 = v6 - 1;
  //   if (v9 != 0) {
  //     if (v9 != 13) return 1;
  //     if (markup) { Init; return GetChWidthInTwips(this, &ctx); }
  //   } else if (markup) { Init; return GetExHeightInTwips(this, &ctx); }
  //   return 0;
  const unsigned int unit = unit_type;
  if (unit >= 8u && unit < 0x14u) return 1;
  if (unit == 6u) {  // em
    int out = 0;
    if (!get_height_in_twips(flags_2, height_8, &out)) return 0;
    return out;
  }
  const unsigned int remaining = unit - 6u - 1u;
  if (remaining != 0) {
    if (remaining != 13u) return 1;
    if (context != nullptr) {
      return ch_width_in_twips(height_8, context->font_height,
                               context->ch_width);
    }
  } else if (context != nullptr) {
    return ex_height_in_twips(height_8, context->font_height,
                              context->ex_height);
  }
  return 0;
}

int convert_twips_to_html_size(int twips) {
  // ConvertTwipsToHtmlSize (0x180321060):
  //   v1 = 0; p = table;
  //   do { if (twips <= *p) break; ++v1; ++p; } while (p < table + 6);
  //   return v1 + 1;
  int index = 0;
  while (index < 6 && twips > kHtmlSizeTable[index]) ++index;
  return index + 1;
}

int mul_div(int number, int numerator, int denominator) {
  // kernelbase!MulDiv (Wine/Proton, x86_64):
  //   if (!denominator) return -1;
  //   if (denominator < 0) { number = -number; denominator = -denominator; }
  //   product = (int64)number * numerator;
  //   half = (denominator + (denominator < 0)) / 2;
  //   adjusted = (numerator ^ number) < 0 ? product - half : product + half;
  //   q = adjusted / denominator;
  //   return q in [-0x7FFFFFFF, 0x7FFFFFFF] ? (int)q : -1;
  if (denominator == 0) return -1;
  if (denominator < 0) {
    number = static_cast<int>(0u - static_cast<unsigned>(number));
    denominator = static_cast<int>(0u - static_cast<unsigned>(denominator));
  }
  const std::int64_t product =
      static_cast<std::int64_t>(number) * numerator;
  const std::int64_t half =
      static_cast<std::int64_t>(denominator +
                               (denominator < 0 ? 1 : 0)) /
      2;
  const std::int64_t adjusted =
      ((numerator ^ number) < 0) ? product - half : product + half;
  const std::int64_t q = adjusted / denominator;
  if (q < -0x7FFFFFFFLL || q > 0x7FFFFFFFLL) return -1;
  return static_cast<int>(q);
}

int ex_height_in_twips(int height, int context_0, int context_1) {
  // GetExHeightInTwips (0x180158DDC):
  //   h = GetHeightInTwips(this); ex = 0;
  //   if (ctx[0] > 0) ex = ctx[0] != 0 ? MulDiv(ctx[1], h, ctx[0]) : 0;
  //   v7 = h / 2; if (ex > 0) v7 = ex;
  //   return 2 * v7;
  int ex = 0;
  if (context_0 > 0) {
    ex = context_0 != 0 ? mul_div(context_1, height, context_0) : 0;
  }
  int v7 = height / 2;
  if (ex > 0) v7 = ex;
  return 2 * v7;
}

int ch_width_in_twips(int height, int context_0, int context_2) {
  // GetChWidthInTwips (0x180158E44):
  //   h = GetHeightInTwips(this); ch = 0;
  //   if (ctx[0] > 0) ch = ctx[0] != 0 ? MulDiv(ctx[2], h, ctx[0]) : 0;
  //   return ch > 0 ? ch : h / 2;
  int ch = 0;
  if (context_0 > 0) {
    ch = context_0 != 0 ? mul_div(context_2, height, context_0) : 0;
  }
  return ch > 0 ? ch : height / 2;
}

namespace {
bool is_space_char(char16_t c) {
  return c == u' ' || static_cast<unsigned>(c) - 9u <= 4u;
}
}  // namespace

StripState determine_strip_state(StripState state, int flags,
                                 const char16_t* position,
                                 std::size_t remaining) {
  // DetermineStripState (0x1804AA138); `flags` (a3) is not read.
  (void)flags;
  const char16_t* const end = position + remaining;
  switch (state) {
    case StripState::Start:
      // The DLL reads *position without a bounds check; the caller only
      // enters with a non-empty buffer.
      if (is_space_char(*position)) return StripState::SkipLeading;
      return StripState::Copy;
    case StripState::SkipLeading:
      if (position == end || *position == 0) return StripState::Done;
      return StripState::Copy;
    case StripState::Copy: {
      if (position == end || *position == 0) return StripState::Done;
      const char16_t* p = position;
      while (p < end && *p != 0) {
        if (!is_space_char(*p)) return StripState::Collapse;
        ++p;
      }
      return StripState::SkipTrailing;
    }
    case StripState::Collapse:
      return StripState::Copy;
    case StripState::SkipTrailing:
      return StripState::Done;
    default:
      return StripState::Start;  // unreachable in the loop
  }
}

bool string_strip_whitespace(char16_t* text, std::size_t* length, int flags) {
  // StringStripWhitespace (0x1804A9FA8):
  //   if (!text || !length || !*length) return false;
  //   n = *length; end = text + n; dst = text; *length = 0;
  //   changed = false; state = 0;
  //   do {
  //     state = DetermineStripState(state, ...);
  //     state 1: skip whitespace, changed = true;
  //     state 2: copy non-whitespace, ++*length;
  //     state 3: collapse a run to one space when found and dst < end,
  //              changed = true;
  //     state 4: skip whitespace, changed = true;
  //   } while (state != 5);
  //   if (*length < n && position && *position == 0) *dst = 0;
  //   return changed;
  if (text == nullptr || length == nullptr) return false;
  const std::size_t n = *length;
  if (n == 0) return false;
  char16_t* position = text;
  char16_t* const end = text + n;
  char16_t* destination = text;
  *length = 0;
  bool changed = false;
  StripState state = StripState::Start;
  do {
    state = determine_strip_state(
        state, flags, position,
        static_cast<std::size_t>(end - position));
    switch (state) {
      case StripState::SkipLeading:
        while (position < end && *position != 0 && is_space_char(*position)) {
          ++position;
        }
        changed = true;
        break;
      case StripState::Copy:
        while (position < end) {
          const char16_t c = *position;
          if (c == 0 || is_space_char(c)) break;
          *destination++ = c;
          ++position;
          ++*length;
        }
        break;
      case StripState::Collapse: {
        bool found = false;
        if (position < end) {
          do {
            if (*position == 0 || !is_space_char(*position)) break;
            ++position;
            found = true;
          } while (position < end);
          if (found && destination < end) {
            *destination++ = u' ';
            ++*length;
            changed = true;
          }
        }
        break;
      }
      case StripState::SkipTrailing:
        while (position < end && *position != 0 && is_space_char(*position)) {
          ++position;
        }
        changed = true;
        break;
      case StripState::Done:
      case StripState::Start:
        break;
    }
  } while (state != StripState::Done);
  if (*length < n && position != nullptr && *position == 0) {
    *destination = 0;
  }
  return changed;
}

bool sz_string_strip_whitespace(char16_t* text, int flags) {
  // SzStringStripWhitespace (0x1804A9F60):
  //   n = text ? wcslen(text) + 1 : 0; length = n;
  //   return StringStripWhitespace(text, &length, flags);
  std::size_t length = 0;
  if (text != nullptr) {
    while (text[length] != 0) ++length;
    ++length;  // the terminator is included
  }
  return string_strip_whitespace(text, &length, flags);
}

int string_cch_copy_w(char16_t* destination, std::size_t size,
                      const char16_t* source) {
  // StringCchCopyW (0x180358110):
  //   result = (size - 1 > 0x7FFFFFFE) ? E_INVALIDARG : 0;
  //   if (result < 0) { if (size == 0) return result; }
  //   else {
  //     while (size) {
  //       c = *source; if (!c) break;
  //       *destination++ = c; ++source;
  //       if (--size == 0) { --destination; result = E_INSUFFICIENT_BUFFER;
  //                          goto terminate; }
  //     }
  //   }
  // terminate: *destination = 0; return result;
  if (size == 0) return kInvalidArgument;
  if (size - 1 > 0x7FFFFFFEull) {
    *destination = 0;
    return kInvalidArgument;
  }
  while (size != 0) {
    const char16_t c = *source;
    if (c == 0) break;
    *destination++ = c;
    ++source;
    if (--size == 0) {
      --destination;
      *destination = 0;
      return static_cast<int>(0x8007007Au);
    }
  }
  *destination = 0;
  return 0;
}

bool is_scaler_unit(int unit_type) {
  // IsScalerUnit (0x1803A9398), from the assembly:
  //   cmp 9: <= -> true; cmp 12: == -> true; cmp 15: <= -> false;
  //   cmp 21: <= -> true; else false.
  return unit_type <= 9 || unit_type == 12 ||
         (unit_type >= 16 && unit_type <= 21);
}

bool convert_to_unit_type(UnitValueStorage* value,
                          const CUnitInfoFields& info, int target_unit,
                          int a5, int a6, int a7, int a8) {
  // ConvertToUnitType (0x1803A9280):
  //   if (this->unit == target) return;
  //   if (this->unit == 0) SetValue(this, 100 * a5, 9);
  //   if (target == 0) { SetValue(this, 0, 0); return; }
  //   from = this->unit;
  //   if (!IsScalerUnit(from) || !IsScalerUnit(target)) { ... branches ... }
  //   else { v16 = ConvertTo(v15, from, target, info, a6, a7, a8, false);
  //          this->unit = target;
  //          float ? this->f = v16 / scale : this->i = v16; }
  if (value->unit_type == target_unit) return true;
  if (value->unit_type == 0) set_unit_value(value, 100 * a5, 9);
  if (target_unit == 0) {
    set_unit_value(value, 0, 0);
    return true;
  }
  const int from = value->unit_type;
  const bool from_scaler = is_scaler_unit(from);
  const bool to_scaler = is_scaler_unit(target_unit);
  if (from_scaler && to_scaler) {
    set_unit_value(value,
                   convert_to(get_value_helper(*value), from, target_unit, info,
                              a6, a7, a8, false),
                   target_unit);
    return true;
  }
  if (from_scaler) {
    // Target is not a scaler unit.
    if (target_unit == 10) {
      set_unit_value(value, 10000, 10);
      return true;
    }
    if (target_unit == 11) {
      set_unit_value(value, 100, 11);
      return true;
    }
    return false;  // Abandonment::Fail()
  }
  if (to_scaler) {
    // The source value is the `a5` argument itself (assembly at
    // 0x18064fa4e: mov %r10d,%ecx with r10d = the first stack argument).
    const int converted =
        target_unit != 8
            ? convert_to_worker_value(a5, 8, target_unit, a6, info, 1, 1, false)
            : a5;
    set_unit_value(value, converted, target_unit);
    return true;
  }
  if (target_unit == 10) {
    set_unit_value(value, mul_div(get_value_helper(*value), 10000, 100), 10);
    return true;
  }
  if (target_unit == 11) {
    set_unit_value(value, mul_div(get_value_helper(*value), 100, 10000), 11);
    return true;
  }
  return false;  // Abandonment::Fail()
}

bool get_float_value_in_doc_pixels(const UnitValueStorage& value,
                                   const LengthsToResolveUnitValue& lengths,
                                   const CUnitInfoFields& info,
                                   float percentage_base, float* out) {
  // GetFloatValueInDocPixels (0x180157878):
  //   switch (this[4]) {
  //     case 10: return (float)(GetFloatValueInternal() * a5) / 100.0;
  //     case 13: return GetFloatValueInternal();
  //     case 23: v17 = 0; ConvertFloatTo(a5, px, zzz, ...);
  //              calc = GetCalcPixelValueFloat(this, ..., v17);
  //              rc = ConvertFloatTo(calc, zzz, px, ..., &v18);
  //     default: rc = GetFloatValueInUnits(this, px, ..., &v18);
  //   }
  //   if (rc >= 0) return v18;
  //   Abandonment::AssertionFailed();
  // (unit type 0 returns 0.0)
  *out = 0.0f;
  switch (value.unit_type) {
    case 0:
      return true;
    case 10: {
      const float internal = get_float_value_internal(value);
      const float product = internal * percentage_base;
      *out = static_cast<float>(static_cast<double>(product) / 100.0);
      return true;
    }
    case 13:
      *out = get_float_value_internal(value);
      return true;
    case 23: {
      float zzz = 0.0f;
      if (convert_float_to(percentage_base, 9, 8, lengths, info, &zzz) < 0)
        return false;
      float calc = 0.0f;
      if (!get_calc_pixel_value_float(value, &calc)) return false;
      return convert_float_to(calc, 8, 9, lengths, info, out) >= 0;
    }
    default:
      return get_float_value_in_units(value, 9, lengths, info, out) >= 0;
  }
}

float global_from_layout_fl(const CUnitInfoFields& info, int value) {
  // GlobalFromLayoutFl (0x18023444C):
  //   v2 = (float)this[48] / (float)(1LL << this[49]);
  //   if (this[224]) a2 = _IntFloor((float)((float)a2 * this[52]) + 0.5);
  //   return (float)a2 * v2;
  const float v2 =
      static_cast<float>(info.layout_unit) /
      static_cast<float>(static_cast<std::int64_t>(1) << info.layout_shift);
  int scaled = value;
  if (info.has_optical_zoom) {
    const float zoomed = static_cast<float>(value) * info.optical_zoom;
    scaled = static_cast<int>(std::floor(static_cast<double>(zoomed) + 0.5));
  }
  return static_cast<float>(scaled) * v2;
}

int apply_optical_zoom(const CUnitInfoFields& info, float value) {
  // ApplyOpticalZoom (0x180234220):
  //   if (this[224]) a2 = a2 * this[52];
  //   return _IntFloor(a2 + 0.5);
  float a2 = value;
  if (info.has_optical_zoom) a2 = a2 * info.optical_zoom;
  return static_cast<int>(std::floor(static_cast<double>(a2) + 0.5));
}

RectF document_from_display(const CUnitInfoFields& info, const RectF& rect) {
  // DocumentFromDisplay (0x18012BE94):
  //   v4 = (float)this[44] / (float)(1LL << this[45]);
  //   ret = { v4*left, v4*top, v4*right, v4*bottom };
  const float v4 =
      static_cast<float>(info.document_unit) /
      static_cast<float>(static_cast<std::int64_t>(1) << info.document_shift);
  RectF result;
  result.left = v4 * rect.left;
  result.top = v4 * rect.top;
  result.right = v4 * rect.right;
  result.bottom = v4 * rect.bottom;
  return result;
}

SizeI layout_from_document(const CUnitInfoFields& info, float width,
                           float height) {
  // LayoutFromDocument (0x1801A5B0C):
  //   v5 = (float)this[16] / (float)(1LL << this[17]);
  //   width  = _IntFloor((float)(v5 * width) + 0.5);
  //   height = _IntFloor(v5 * height + 0.5);
  const float v5 =
      static_cast<float>(info.layout_doc_unit) /
      static_cast<float>(static_cast<std::int64_t>(1) << info.layout_doc_shift);
  SizeI result;
  const float scaled_width = v5 * width;
  result.width =
      static_cast<int>(std::floor(static_cast<double>(scaled_width) + 0.5));
  const float scaled_height = v5 * height;
  result.height =
      static_cast<int>(std::floor(static_cast<double>(scaled_height) + 0.5));
  return result;
}

namespace {
bool css_is_digit(char16_t c) { return c >= u'0' && c <= u'9'; }

void css_skip_spaces(u16string_view text, std::size_t* index) {
  while (*index < text.size() && css_is_space_w(text[*index])) ++(*index);
}

std::size_t css_unit_name_length(const CssUnitInfo* unit) {
  // TypeDesc+20 is the low byte of the flags dword; it equals the UTF-16 name
  // length for every shipped unit (2 for pt/px/in/..., 5 for float, 4 for
  // vmin/vmax, 1 for % and *). The internal "zzz" sentinel (4) is not exposed.
  return std::char_traits<char16_t>::length(unit->name);
}
}  // namespace

const CssUnitInfo* const* css_unit_search_order(unsigned* count) {
  // SearchOptimizedTypeNames (0x1816DA190), in table order.
  static const char16_t* const kNames[18] = {
      u"px", u"%",  u"pt",  u"pc", u"in", u"cm", u"mm", u"em", u"ex",
      u"*",  u"float", u"vh", u"vw", u"vmin", u"vmax", u"ch", u"rem", u"fr"};
  static const CssUnitInfo* order[18];
  static bool ready = false;
  if (!ready) {
    for (int i = 0; i < 18; ++i) order[i] = find_css_unit(kNames[i]);
    ready = true;
  }
  if (count != nullptr) *count = 18;
  return order;
}

int parse_value_and_type(u16string_view text, const CssUnitInfo* const* units,
                         unsigned unit_count,
                         const CssParseTreatment& treatment, bool allow_dot,
                         bool strict, NumericValueParseContext* ctx) {
  // Faithful transliteration of ParseValueAndType (0x18036CBB0); the labels
  // match work/edgehtml.parsevaluetype.pseudocode.txt. Indices are 16-bit in
  // the DLL, so inputs longer than 65535 code units are not modeled.
  const char16_t* const a1 = text.data();
  const std::size_t a2 = text.size();
  char16_t* const buf = ctx->buffer;
  const int capacity = ctx->capacity;
  const unsigned char f41 = treatment.flags41;
  const unsigned char f42 = treatment.flags42;

  int v9 = 0;   // candidate index, then result
  int v12 = 0;
  int v14 = 0;  // scan state: 0 start, 1 after '.', 2 after e/E, 3 exponent, 4 after value
  int v16 = 0;  // buffer length
  int v17 = 0;
  int v27 = 0;
  int v37 = 0;  // ok
  int v59 = 0;  // exponent accumulator
  int v60 = 0;  // saw integer digit
  int v61 = 0;  // negative exponent
  int v62 = 0;  // remaining length after the value
  int v63 = 0;  // saw fractional digit
  int v64 = 0;  // saw sign
  int v65 = 0;  // reached unit matching
  int v67 = 0;  // digits written
  std::size_t v18 = 0;
  const char16_t* v57 = nullptr;
  const char16_t* v23 = nullptr;
  unsigned char v36 = ctx->unit_type;
  const unsigned char v70 = v36;
  bool v26 = false;

  if (a2 == 0) goto LABEL_127;
  for (;;) {
    if (v16 >= capacity) {
      v23 = v57;
      goto LABEL_14;
    }
    switch (v14) {
      case 0: {
        std::size_t v19 = v18;
        if (v18 == 0) {
          const char16_t v24 = a1[0];
          if (v24 == u'-' || v24 == u'+') {
            buf[v16++] = v24;
            ++v17;
            v64 = 1;
            v67 = v17;
            goto LABEL_8;
          }
          v19 = 0;
        }
        if (css_is_digit(a1[v19])) {
          buf[v16++] = a1[v19];
          v17 = v67 + 1;
          v60 = 1;
          ++v67;
          goto LABEL_8;
        }
        if (a1[v19] == u'.') {
          v14 = 1;
          if (allow_dot) buf[v16++] = u'.';
          goto LABEL_8;
        }
        if ((f41 & 4) == 0 || !css_is_space_w(a1[v19])) {
          if (f42 & 1) css_skip_spaces(text, &v18);
          if (v18 >= a2) {
            v14 = 4;
          } else {
            v57 = a1 + v18;
            v62 = static_cast<int>(a2 - v18);
            v14 = ((static_cast<int>(a1[v18]) - 69) & 0xFFDF) != 0 ? 4 : 2;
          }
          goto LABEL_8;
        }
        if (f42 & 1) css_skip_spaces(text, &v18);
        v36 = v70;
        if (v18 != a2) {
          v9 = -2147024809;
          goto LABEL_76;
        }
        goto LABEL_127;
      }
      case 1: {
        const char16_t v39 = a1[v18];
        if (css_is_digit(v39)) {
          buf[v16++] = a1[v18];
          v60 = 1;
          v63 = 1;
          goto LABEL_8;
        }
        const bool v44 = (f41 & 4) != 0;
        if (v44 && v63 == 0) goto LABEL_75;
        if (v44 && css_is_space_w(a1[v18])) {
          if (f42 & 1) css_skip_spaces(text, &v18);
          if (v18 != a2) {
            v37 = 0;
            v9 = -2147024809;
            goto LABEL_51;
          }
          goto LABEL_50;
        }
        if (css_is_space_w(a1[v18])) goto LABEL_66;
        v57 = a1 + v18;
        v62 = static_cast<int>(a2 - v18);
        v14 = ((static_cast<int>(a1[v18]) - 69) & 0xFFDF) != 0 ? 4 : 2;
        goto LABEL_8;
      }
      case 2: {
        const char16_t v46 = a1[v18];
        if (((static_cast<int>(v46) - 43) & 0xFFFD) != 0 && !css_is_digit(v46)) {
          v14 = 4;
          v18 -= 1;  // v18 >= 1: state 2 is entered after consuming a character
          goto LABEL_66;
        }
        if (css_is_digit(v46)) {
          v59 = v46 - u'0';
        } else {
          if (v46 == u'-') v12 = 1;
          v61 = v12;
        }
        v14 = 3;
        v57 = nullptr;
        v62 = 0;
        goto LABEL_8;
      }
      case 3: {
        const char16_t v51 = a1[v18];
        if (css_is_digit(v51)) {
          // v59 = digit + 10 * v59 - '0'; the DLL multiplies in int with no
          // overflow check, so reproduce the 32-bit wrap.
          v59 = static_cast<int>(static_cast<unsigned>(v51) +
                                 10u * static_cast<unsigned>(v59) - 48u);
          goto LABEL_66;
        }
        if ((f42 & 1) != 0 && v18 < a2) css_skip_spaces(text, &v18);
        if (v18 == a2) goto LABEL_50;
        v14 = 4;
        v57 = a1 + v18;
        v62 = static_cast<int>(a2 - v18);
        goto LABEL_40;
      }
      default:
        goto LABEL_40;
    }

  LABEL_66:
    v17 = v67;
    goto LABEL_8;

  LABEL_40:
    if (v18 >= a2) goto LABEL_8;
    if (!css_is_space_w(a1[v18])) goto LABEL_42;
    v26 = strict;
    if (strict) {
      if (f42 & 1) css_skip_spaces(text, &v18);
      if (v18 < a2) goto LABEL_75;
    }
    v23 = v57;
    goto LABEL_16;

  LABEL_42:
    v17 = v67;

  LABEL_8:
    v23 = v57;
    ++v18;
    if (v18 >= a2) goto LABEL_14;
    v12 = v61;
  }

LABEL_14:
  if (v23 == nullptr) goto LABEL_50;
  v26 = strict;

LABEL_16:
  v27 = 0;
  v65 = 1;
  if (unit_count != 0) {
    for (;;) {
      const CssUnitInfo* const unit = units[v9];
      int v29 = v62;
      const int v30 = static_cast<int>(css_unit_name_length(unit));
      if (v62 >= v30) {
        if (v62 == -1) {
          // Unknown remaining length: the DLL falls back to strlen.
          int len = 0;
          while (v57[len] != 0) ++len;
          v29 = len;
        }
        if (v30 <= v29) {
          bool matched = v30 == 0;
          if (!matched) {
            int remaining = v30;
            int k = 0;
            for (;;) {
              char16_t name_char = unit->name[k];
              char16_t text_char = v57[k];
              if (name_char != text_char) {
                // Asymmetric folding: upper-case the name first, else the text.
                if (name_char >= u'A' && name_char <= u'Z') {
                  name_char += 32;
                } else if (text_char >= u'A' && text_char <= u'Z') {
                  text_char += 32;
                }
                if (name_char != text_char) break;
              }
              ++k;
              if (--remaining == 0) {
                matched = true;
                break;
              }
            }
          }
          if (matched) {
            if (v62 <= v30 || !v26) goto LABEL_32;
            if (css_is_space_w(v57[v30]) && (f42 & 1) != 0) goto LABEL_32;
          }
        }
      }
      ++v9;
      if (v9 >= static_cast<int>(unit_count)) goto LABEL_32;
      v23 = v57;
    }
  }

LABEL_32:
  if (v9 == static_cast<int>(unit_count)) {
    if ((f41 & 4) != 0 || (f42 & 2) != 0) v27 = -2147024809;
    v36 = v70;
  } else {
    v36 = static_cast<unsigned char>(units[v9]->type);
  }
  v9 = v27;
  if (v27 >= 0) {
    v37 = 1;
    goto LABEL_36;
  }
  goto LABEL_76;

LABEL_50:
  v37 = 0;

LABEL_51:
  v36 = v70;
  goto LABEL_36;

LABEL_75:
  v37 = 0;
  v9 = -2147024809;
  v36 = v70;
  goto LABEL_36;

LABEL_76:
LABEL_127:
  v37 = 0;

LABEL_36:
  ctx->has_digits = v60;
  ctx->has_sign = v64;
  ctx->neg_exponent = v61;
  ctx->unit_matched = v65;
  ctx->exponent = v59;
  ctx->digit_count = v67;
  ctx->ok = v37;
  ctx->buffer_len = v16;
  ctx->unit_type = v36;
  return v9;
}

void set_legacy_shifted_and_masked_value(int packed, UnitValueStorage* out) {
  // CUnitValue::SetLegacyShiftedAndMaskedValue (0x18053BAEC):
  //   value = packed >> 4 (arithmetic); type = packed & 0xF;
  //   this[4] = type;
  //   if (this[5] == 1)   // value stored as float
  //     *this = (float)value / TypeNames[type].float_scale (0 if scale == 0)
  //   else *this = value;
  const int value = packed >> 4;  // the DLL uses an arithmetic shift
  const unsigned char type = static_cast<unsigned char>(packed & 0xF);
  out->unit_type = type;
  if (out->is_float) {
    const CssUnitInfo* unit = css_unit_by_type(type);
    const float scale = unit != nullptr ? unit->float_scale : 0.0f;
    out->float_value =
        scale != 0.0f ? static_cast<float>(value) / scale : 0.0f;
  } else {
    out->int_value = value;
  }
}

void exponent_shift_float_number(float* value, int shift, int mode) {
  // ExponentShiftFloatNumber (0x180490100):
  //   v3 = *a1;
  //   if (a3) while (v3 != 0) { v4 = a2--; if (v4 <= 0) break; v3 /= 10.0; }
  //   else    while (a2 > 0) { v3 *= 10.0; --a2; }
  //   *a1 = v3;
  // The constants are doubles in the decompiled source, so the arithmetic is
  // done in double and rounded back to float.
  float v3 = *value;
  if (mode != 0) {
    while (v3 != 0.0f) {
      const int v4 = shift--;
      if (v4 <= 0) break;
      v3 = static_cast<float>(v3 / 10.0);
    }
  } else {
    while (shift > 0) {
      v3 = static_cast<float>(v3 * 10.0);
      --shift;
    }
  }
  *value = v3;
}

bool is_legal_to_have_no_unit_type_specifier(const CssParseTreatment& treatment,
                                            int context_ok, bool tiny) {
  // v4 = treatment[41]; v5 = 1;
  // if ((v4 & 4) && v4 >= 0 && ctx[3] == 0 && !a4 && !(v4 & 0x19))
  //   v5 = treatment[40] & 1;
  // if ((treatment[42] & 4) && a4) return ctx[3] ? v5 : 0;
  // return v5;
  const signed char v4 = static_cast<signed char>(treatment.flags41);
  bool v5 = true;
  if ((v4 & 4) != 0 && v4 >= 0 && context_ok == 0 && !tiny && (v4 & 0x19) == 0) {
    v5 = (treatment.flags40 & 1) != 0;
  }
  if ((treatment.flags42 & 4) != 0 && tiny) {
    return context_ok != 0 ? v5 : false;
  }
  return v5;
}

namespace {
// CRT _wtof for the strings the normalized buffer can hold (optional sign,
// digits, optional '.', digits): an ASCII copy converted with strtod, which is
// correctly rounded like the CRT conversion.
double wtof_buffer(const char16_t* text) {
  std::string ascii;
  for (const char16_t* p = text; *p != 0; ++p) {
    ascii.push_back(static_cast<char>(*p));
  }
  return std::strtod(ascii.c_str(), nullptr);
}
}  // namespace

int get_float_string_representation(const NumericValueParseContext& ctx,
                                    const char16_t** string, bool* nonempty) {
  // v3 = capacity; v4 = buffer; *a2 = null; *a3 = false;
  // v5 = (buffer_len >= capacity) ? capacity - 1 : buffer_len;
  // buffer[v5] = 0;
  // skip leading '0's (stopping at the terminator)
  // if (*p) { *a3 = true; *a2 = p; }
  // return 0;
  char16_t* const buffer = ctx.buffer;
  *string = nullptr;
  *nonempty = false;
  const int capacity = ctx.capacity;
  const int index = ctx.buffer_len >= capacity ? capacity - 1 : ctx.buffer_len;
  if (index >= 0) {  // the DLL writes unconditionally; capacity >= 1 in practice
    buffer[index] = 0;
  }
  const char16_t* p = buffer;
  if (p[0] == u'0') {
    do {
      if (p[1] == 0) break;
      ++p;
    } while (*p == u'0');
  }
  if (*p != 0) {
    *nonempty = true;
    *string = p;
  }
  return 0;
}

int convert_float_number(const NumericValueParseContext& ctx, float* out) {
  // value = 0; rc = GetFloatStringRepresentation(ctx, &string, &nonempty);
  // if (rc >= 0 && nonempty) value = (float)_wtof(string);
  // *a2 = value; return rc;
  float value = 0.0f;
  const char16_t* string = nullptr;
  bool nonempty = false;
  const int rc = get_float_string_representation(ctx, &string, &nonempty);
  if (rc >= 0 && nonempty) value = static_cast<float>(wtof_buffer(string));
  *out = value;
  return rc;
}

int set_float_from_string(const CssParseTreatment& treatment, int unit_type,
                          const NumericValueParseContext& ctx,
                          UnitValueStorage* out) {
  float value = 0.0f;
  const char16_t* string = nullptr;
  bool nonempty = false;
  const int rc = get_float_string_representation(ctx, &string, &nonempty);
  if (rc >= 0 && nonempty) value = static_cast<float>(wtof_buffer(string));
  const int v9 = unit_type != 13 ? unit_type : 12;
  if (rc >= 0) {
    if (!(nonempty || v9 == 11)) return -2147024809;
    exponent_shift_float_number(&value, ctx.exponent, ctx.neg_exponent);
    if (!is_legal_to_have_no_unit_type_specifier(
            treatment, ctx.ok, std::fabs(value) < 0.0001f)) {
      return -2147024809;
    }
    out->unit_type = static_cast<unsigned char>(v9);
    // CTypedValue::SetFloatValueHelper (0x18052E450) with the float flag
    // set: the value is stored as a float.
    set_float_value_helper(out, value);
  }
  return rc;
}

void set_float_value_helper(UnitValueStorage* value, float v) {
  // SetFloatValueHelper (0x18052E450):
  //   if (this[5] == 1) { *(float*)this = v; return; }
  //   scaled = v * TypeNames[this[4]].float_scale;
  //   t = cvttss2si(scaled);
  //   eax = t + 1;
  //   if (fmodf(scaled, 1.0f) < 0.5f) eax = t;   // comiss + cmovb
  //   *(int*)this = eax;
  if (value->is_float) {
    value->float_value = v;
    return;
  }
  const CssUnitInfo* unit = css_unit_by_type(value->unit_type);
  const float scale = unit != nullptr ? unit->float_scale : 0.0f;
  const float scaled = v * scale;
  const int truncated = truncate_float_to_int32(scaled);
  const float fraction = std::fmod(scaled, 1.0f);
  // comiss sets CF when fraction < 0.5 or unordered (NaN); cmovb keeps the
  // truncated value then.
  const bool keep_truncated = !(fraction >= 0.5f);
  value->int_value =
      keep_truncated ? truncated
                     : static_cast<int>(static_cast<unsigned>(truncated) + 1u);
}

void clamp_float_to_range(int packed_limit, UnitValueStorage* value) {
  // ClampFloatToRange (0x180803FB0):
  //   if (a2 == 0x80000000) return;
  //   current = unit ? GetFloatValueInternal(this) : NAN;   // float storage
  //   v8 = (float)(a2 >> 4);
  //   if (v8 > current * TypeNames[unit].float_scale)
  //     SetFloatValueHelper(this, v8 / TypeNames[unit].float_scale);
  if (packed_limit == std::numeric_limits<int>::min()) return;
  const CssUnitInfo* unit = css_unit_by_type(value->unit_type);
  const float scale = unit != nullptr ? unit->float_scale : 0.0f;
  const float current = value->unit_type != 0
                            ? value->float_value
                            : std::numeric_limits<float>::quiet_NaN();
  const float target = static_cast<float>(packed_limit >> 4);
  if (target > current * scale) set_float_value_helper(value, target / scale);
}

void clamp_to_range(int packed_limit, UnitValueStorage* value) {
  // ClampToRange (0x180804014):
  //   if (this[5] == 1) ClampFloatToRange(this, a2);
  //   else if (a2 != 0x80000000) {
  //     v3 = a2 >> 4;
  //     if ((int)GetValueHelper(this) < v3) *(int*)this = v3;
  //   }
  // GetValueHelper returns the raw int for int storage (assembly at
  // 0x180508F80), which is the only case that reaches the else branch.
  if (value->is_float) {
    clamp_float_to_range(packed_limit, value);
    return;
  }
  if (packed_limit == std::numeric_limits<int>::min()) return;
  const int v3 = packed_limit >> 4;
  if (value->int_value < v3) value->int_value = v3;
}


const CssAtRule* find_page_rule(const CssStylesheet& sheet) {
  for (const CssAtRule& rule : sheet.at_rules) {
    if (rule.name == u"page" && rule.has_block) return &rule;
  }
  return nullptr;
}

bool page_margin_from_rule(const CssAtRule& page, int property_id,
                           PageMargin* out) {
  if (out == nullptr) return false;
  out->value.clear();
  out->important = false;
  u16string longhand;
  int index = -1;  // 0 top, 1 right, 2 bottom, 3 left
  switch (property_id) {
    case kPageMarginTopId: longhand = u"margin-top"; index = 0; break;
    case kPageMarginRightId: longhand = u"margin-right"; index = 1; break;
    case kPageMarginBottomId: longhand = u"margin-bottom"; index = 2; break;
    case kPageMarginLeftId: longhand = u"margin-left"; index = 3; break;
    default: return false;
  }
  bool found = false;
  for (const CssDeclaration& decl : page.declarations) {
    u16string candidate;
    if (decl.property == longhand) {
      candidate = css_tokens_text(decl.value, 0, decl.value.size());
    } else if (decl.property == u"margin") {
      const std::vector<u16string> parts = split_component_values(decl.value);
      if (parts.empty()) continue;
      switch (parts.size()) {
        case 1: candidate = parts[0]; break;
        case 2: candidate = parts[index % 2]; break;
        case 3: {
          // top, left/right, bottom
          static const int kMap[4] = {0, 1, 2, 1};
          candidate = parts[kMap[index]];
          break;
        }
        default: candidate = parts[index]; break;  // 4+ (extras ignored)
      }
    } else {
      continue;
    }
    if (candidate.empty()) continue;
    // In-block cascade: !important beats normal, otherwise later wins.
    if (!found || !out->important || decl.important) {
      out->value = candidate;
      out->important = decl.important;
      found = true;
    }
  }
  return found;
}

CssStylesheet parse_stylesheet(u16string_view css) {
  CssTokenizer tokenizer;
  std::vector<CssToken> tokens = tokenizer.tokenize(css);
  CssStylesheet sheet;
  parse_stylesheet_range(tokens, 0, tokens.size(), &sheet);
  return sheet;
}

// ---- Media / supports ------------------------------------------------------

bool media_query_matches(const std::vector<CssToken>& prelude,
                         const MediaContext& context) {
  if (prelude.empty()) return true;
  std::size_t start = 0;
  int depth = 0;
  bool any = false;
  bool matched = false;
  for (std::size_t i = 0; i <= prelude.size(); ++i) {
    bool split = (i == prelude.size());
    if (!split) {
      const CssToken& t = prelude[i];
      if (t.type == CssTokenType::EndOfFile) {
        split = true;
      } else if (t.type == CssTokenType::LParen ||
                 t.type == CssTokenType::Function) {
        ++depth;
      } else if (t.type == CssTokenType::RParen) {
        if (depth > 0) --depth;
      } else if (depth == 0 && t.type == CssTokenType::Comma) {
        split = true;
      }
    }
    if (split) {
      // Trim whitespace from the query slice.
      std::size_t b = start, e = i;
      while (b < e && prelude[b].type == CssTokenType::Whitespace) ++b;
      while (e > b && prelude[e - 1].type == CssTokenType::Whitespace) --e;
      if (e > b) {
        any = true;
        if (eval_media_query(prelude, b, e, context)) matched = true;
      }
      start = i + 1;
    }
  }
  return !any ? true : matched;
}

bool supports_query_matches(const std::vector<CssToken>& prelude) {
  // Simple evaluator: scan for ( property : value ) features, combine with
  // and/or, honour a leading "not".
  std::vector<std::size_t> significant;
  for (std::size_t i = 0; i < prelude.size(); ++i) {
    if (prelude[i].type != CssTokenType::Whitespace &&
        prelude[i].type != CssTokenType::EndOfFile) {
      significant.push_back(i);
    }
  }
  if (significant.empty()) return false;
  std::size_t idx = 0;
  bool negate = false;
  if (prelude[significant[idx]].type == CssTokenType::Ident &&
      equals_ci(prelude[significant[idx]].string, u"not")) {
    negate = true;
    ++idx;
  }
  bool result = true;
  bool saw_feature = false;
  bool last_or = false;
  while (idx < significant.size()) {
    const CssToken& t = prelude[significant[idx]];
    if (t.type == CssTokenType::Ident && equals_ci(t.string, u"and")) {
      last_or = false;
      ++idx;
      continue;
    }
    if (t.type == CssTokenType::Ident && equals_ci(t.string, u"or")) {
      last_or = true;
      ++idx;
      continue;
    }
    if (t.type == CssTokenType::LParen) {
      ++idx;
      std::vector<std::size_t> feature;
      int depth = 1;
      while (idx < significant.size()) {
        const CssToken& x = prelude[significant[idx]];
        if (x.type == CssTokenType::LParen) {
          ++depth;
        } else if (x.type == CssTokenType::RParen) {
          --depth;
          if (depth == 0) {
            ++idx;
            break;
          }
        }
        if (depth >= 1) feature.push_back(significant[idx]);
        ++idx;
      }
      bool supported = false;
      if (!feature.empty()) {
        const CssToken& first = prelude[feature[0]];
        if (first.type == CssTokenType::Ident) {
          supported = is_known_supported_property(first.string);
        }
      }
      saw_feature = true;
      if (last_or) {
        result = result || supported;
      } else {
        result = result && supported;
      }
      continue;
    }
    ++idx;
  }
  if (!saw_feature) return false;
  return negate ? !result : result;
}

int convert_to(int value, int from_unit, int to_unit,
               const CUnitInfoFields& info, int a5, int a6, int a7, bool a8) {
  // ConvertTo (0x1803A93C0):
  //   if (from != to) {
  //     if (to != 8 || from != 9 || 100 * info[+8] != info[+0])
  //       return ConvertToWorker(value, from, to, a5, info, a6, a7, a8);
  //     if (value <= 0) { if (value <= -1073741823) return -1073741823; }
  //     else if (value >= 0x3FFFFFFF) return 0x3FFFFFFF;
  //   }
  //   return value;
  if (from_unit != to_unit) {
    if (to_unit != 8 || from_unit != 9 || 100 * info.field_8 != info.dpi) {
      return convert_to_worker_value(value, from_unit, to_unit, a5, info, a6,
                                     a7, a8);
    }
    if (value <= 0) {
      if (value <= -1073741823) return -1073741823;
    } else if (value >= 0x3FFFFFFF) {
      return 0x3FFFFFFF;
    }
  }
  return value;
}
int format_shifted_number(char16_t* buffer, std::size_t capacity,
                          const char16_t* number_text, int decimals,
                          const char16_t* unit, bool append_unit) {
  // FormatShiftedNumber (0x180357980):
  //   text = Format("<0d>", value) into a 0x14 buffer;
  //   n = strlen(text); src = text;
  //   if (text[0] == '-') { buffer[0] = '-'; src = text + 1; --n; out = 1; }
  //   if (n <= decimals) {
  //     if (out < capacity - 1) { buffer[out++] = '0'; buffer[out++] = '.'; }
  //     pad (decimals - n) zeros, then copy the n digits;
  //   } else {
  //     copy n - decimals digits, write '.', then up to `decimals` digits;
  //   }
  //   trim trailing zeros and a trailing '.';
  //   if (!append_unit) terminate;
  //   else if (strlen(unit) < capacity - out) copy the unit; else terminate;
  std::size_t out = 0;
  std::size_t n = 0;
  while (number_text[n] != 0) ++n;
  const char16_t* source = number_text;
  if (n > 0 && number_text[0] == u'-') {
    buffer[0] = u'-';
    source = number_text + 1;
    --n;
    out = 1;
  }
  const std::size_t decimals_unsigned =
      decimals > 0 ? static_cast<std::size_t>(decimals) : 0;
  if (n <= decimals_unsigned) {
    if (out < capacity - 1) {
      buffer[out++] = u'0';
      buffer[out++] = u'.';
    }
    for (std::size_t i = 0; i < decimals_unsigned - n && out < capacity; ++i) {
      buffer[out++] = u'0';
    }
    for (std::size_t j = 0; j < n && out < capacity; ++j) {
      buffer[out++] = *source++;
    }
  } else {
    const std::size_t whole = n - decimals_unsigned;
    for (std::size_t k = 0; k < whole && out < capacity - 1; ++k) {
      buffer[out++] = *source++;
    }
    if (out < capacity) buffer[out++] = u'.';
    for (std::size_t d = 0;
         d < decimals_unsigned && out < capacity; ++d) {
      buffer[out++] = *source++;
    }
  }
  if (out == 0) {  // the DLL would read buffer[-1] here; the port stops
    buffer[0] = 0;
    return 0;
  }
  // Trim: a trailing point is dropped, then trailing zeros.
  std::size_t last = out - 1;
  char16_t c = buffer[last];
  if (c == u'.') {
    --out;
  } else {
    while (c == u'0') {
      last = last - 1;
      --out;
      c = buffer[last];
      if (c == u'.') {
        --out;
        break;
      }
    }
  }
  if (!append_unit) {
    if (out >= capacity) out = capacity - 1;
    buffer[out] = 0;
  } else {
    const std::size_t remaining = capacity - out;
    std::size_t unit_length = 0;
    while (unit[unit_length] != 0) ++unit_length;
    if (unit_length < remaining) {
      string_cch_copy_w(buffer + out, remaining, unit);
    } else {
      if (out >= capacity) out = capacity - 1;
      buffer[out] = 0;
    }
  }
  return 0;
}

int output_put_char(OutputBuffer* out, char16_t c) {
  // OutputStream::Put(wchar) (0x180357EDC):
  //   v2 = this->remaining--;
  //   if (v2 > 0) { *write++ = c; return 0; }
  //   if (!this[+8]) return E_FAIL;
  //   capacity += 128; remaining = 127; write at the old capacity;
  //   *write++ = c; return 0;
  const int available = out->remaining;
  --out->remaining;
  if (available > 0) {
    out->text.push_back(c);
    return 0;
  }
  if (!out->growable) return static_cast<int>(0x80004005u);
  out->capacity += 128;
  out->remaining = 127;  // 128 new slots, one used
  out->text.push_back(c);
  return 0;
}

int format_decimal(const char16_t*& format, OutputBuffer* out,
                   unsigned int argument) {
  // FormatDecimal (0x18051CAA0):
  //   p = *a1; c = *p; is_unsigned = 0; width = 0;
  //   if (c == 'u') { ++p; is_unsigned = 1; c = *p; }
  //   if (c is a digit) { width = c - '0'; *a1 = p + 1; }
  //   buffer = _ultow_s / _ltow_s(argument, base 10);
  //   for (i = width - strlen - 1; i >= 0; --i) Put('0');
  //   for each buffer char: Put(c);
  const char16_t* p = format;
  bool is_unsigned = false;
  int width = 0;
  char16_t c = *p;
  if (c == u'u') {
    ++p;
    is_unsigned = true;
    c = *p;
  }
  if (c >= u'0' && c <= u'9') {
    width = c - u'0';
    p += 1;
  }
  format = p;
  std::string digits =
      is_unsigned ? std::to_string(argument)
                  : std::to_string(static_cast<int>(argument));
  for (int i = width - static_cast<int>(digits.size()) - 1; i >= 0; --i) {
    const int rc = output_put_char(out, u'0');
    if (rc != 0) return rc;
  }
  for (const char d : digits) {
    const int rc = output_put_char(out, static_cast<char16_t>(d));
    if (rc != 0) return rc;
  }
  return 0;
}

int output_put_string(OutputBuffer* out, const char16_t* text) {
  // OutputStream::Put(string) (0x1805229B0):
  //   if (!a2) return E_FAIL;
  //   for each code unit: the Put(wchar) write/grow logic;
  if (text == nullptr) return static_cast<int>(0x80004005u);
  while (*text != 0) {
    const int rc = output_put_char(out, *text++);
    if (rc != 0) return rc;
  }
  return 0;
}

int format_hex(OutputBuffer* out, unsigned int argument) {
  // FormatHex (0x1802ABE10):
  //   _ultow_s(argument, Buffer, 0x21, 16);
  //   for (i = 8 - strlen(Buffer); i > 0; --i) Put('0');
  //   return Put(Buffer);
  char buffer[40] = {};
  std::snprintf(buffer, sizeof(buffer), "%x", argument);
  const int length = static_cast<int>(std::strlen(buffer));
  for (int i = 8 - length; i > 0; --i) {
    const int rc = output_put_char(out, u'0');
    if (rc != 0) return rc;
  }
  for (int i = 0; i < length; ++i) {
    const int rc = output_put_char(out, static_cast<char16_t>(buffer[i]));
    if (rc != 0) return rc;
  }
  return 0;
}

int format_string(OutputBuffer* out, const char16_t* argument) {
  // FormatString (0x180522990):
  //   return Put(a2, *a3 ? *a3 : L"(null)");
  return output_put_string(out, argument != nullptr ? argument : u"(null)");
}

namespace {
// Writes lowercase hex zero-padded to `width` digits.
int put_padded_hex(OutputBuffer* out, unsigned int value, int width) {
  char buffer[40] = {};
  std::snprintf(buffer, sizeof(buffer), "%x", value);
  const int length = static_cast<int>(std::strlen(buffer));
  for (int i = width - length; i > 0; --i) {
    const int rc = output_put_char(out, u'0');
    if (rc != 0) return rc;
  }
  for (int i = 0; i < length; ++i) {
    const int rc = output_put_char(out, static_cast<char16_t>(buffer[i]));
    if (rc != 0) return rc;
  }
  return 0;
}
}  // namespace

int format_color(OutputBuffer* out, unsigned int color) {
  // FormatColor (0x1807F1A30):
  //   Put('#'); _ultow_s(c & 0xFF00 | (uint8)c << 16 | BYTE2(c), buf, 16);
  //   CharLowerW(buf); pad to 6; Put(buf);
  const int rc = output_put_char(out, u'#');
  if (rc != 0) return rc;
  const unsigned int swapped = (color & 0xFF00u) | ((color & 0xFFu) << 16) |
                               ((color >> 16) & 0xFFu);
  return put_padded_hex(out, swapped, 6);
}

int format_pound3(OutputBuffer* out, unsigned int value) {
  // FormatPound3 (0x1807F1C30):
  //   Put('#'); _ultow_s((v & 0xF) << 8 | ((v & 0xF00 | (v >> 12) & 0xF0) >> 4),
  //   buf, 16); CharLowerW(buf); pad to 3; Put(buf);
  const int rc = output_put_char(out, u'#');
  if (rc != 0) return rc;
  const unsigned int packed =
      ((value & 0xFu) << 8) |
      (((value & 0xF00u) | ((value >> 12) & 0xF0u)) >> 4);
  return put_padded_hex(out, packed, 3);
}

int format_plural(const char16_t*& format, OutputBuffer* out, int count) {
  // FormatPlural (0x1807F1B70):
  //   sep = *p; q = p + 1;
  //   if (count == 1) { emit to sep; skip to after the next sep; }
  //   else { skip to the first sep; emit to the next sep; }
  //   p = q;
  const char16_t separator = *format;
  const char16_t* p = format + 1;
  if (count == 1) {
    while (*p != 0) {
      const char16_t c = *p++;
      if (c == separator) break;
      const int rc = output_put_char(out, c);
      if (rc != 0) return rc;
    }
    while (*p != 0) {
      if (*p++ == separator) break;
    }
  } else {
    while (*p != 0) {
      const char16_t c = *p++;
      if (c != separator) continue;
      while (*p != 0) {
        const char16_t d = *p++;
        if (d == separator) break;
        const int rc = output_put_char(out, d);
        if (rc != 0) return rc;
      }
      break;
    }
  }
  format = p;
  return 0;
}

int format_guid(OutputBuffer* out, const Guid& guid) {
  // FormatGuid (0x1807F1B00):
  //   if (StringFromGUID2(*a3, sz, 40) <= 0) AssertionFailed();
  //   return Put(a2, sz);
  char buffer[40] = {};
  const int written = std::snprintf(
      buffer, sizeof(buffer),
      "{%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X}", guid.data1,
      guid.data2, guid.data3, guid.data4[0], guid.data4[1], guid.data4[2],
      guid.data4[3], guid.data4[4], guid.data4[5], guid.data4[6],
      guid.data4[7]);
  if (written <= 0) return static_cast<int>(0x80004005u);  // AssertionFailed
  char16_t text[40] = {};
  for (int i = 0; i < written && i < 39; ++i) {
    text[i] = static_cast<char16_t>(buffer[i]);
  }
  return output_put_string(out, text);
}

int vformat_worker(unsigned flags, OutputBuffer* out,
                   std::u16string_view format, const std::uintptr_t* args) {
  // VFormatWorker (0x180357BE0):
  //   for each char c:
  //     if (c != '<') { Put(c); continue; }
  //     if (format[1] is not a digit) { Put(format[1]); skip two; continue; }
  //     parse one or two digits -> index; type = next char;
  //     switch (type) { 'C' FormatPound3; 'c' FormatColor; 'd' FormatDecimal;
  //                     'g' FormatGuid; 'i' FormatRsrc; 'p' FormatPlural;
  //                     's' FormatString; 'x' FormatHex;
  //                     default: return E_FAIL; }
  //     if (rc) return rc; if (*cursor != '>') return E_FAIL;
  //   for (i = flags & 0xF; i >= 0; --i) Put(0);
  const char16_t* const text = format.data();
  const std::size_t length = format.size();
  std::size_t i = 0;
  while (i < length) {
    const char16_t c = text[i];
    if (c != u'<') {
      const int rc = output_put_char(out, c);
      if (rc != 0) return rc;
      ++i;
      continue;
    }
    const char16_t next = i + 1 < length ? text[i + 1] : 0;
    if (!(next >= u'0' && next <= u'9')) {
      const int rc = output_put_char(out, next);
      if (rc != 0) return rc;
      i += 2;
      continue;
    }
    std::size_t pos = i + 2;
    int index = next - u'0';
    if (pos < length && text[pos] >= u'0' && text[pos] <= u'9') {
      index = (text[pos] - u'0') + 10 * index;
      ++pos;
    }
    if (pos >= length) return static_cast<int>(0x80004005u);
    const char16_t type = text[pos];
    ++pos;
    const std::uintptr_t argument = args[index];
    const char16_t* spec = text + pos;
    int rc = 0;
    switch (type) {
      case u'C':
        rc = format_pound3(out, static_cast<unsigned int>(argument));
        break;
      case u'c':
        rc = format_color(out, static_cast<unsigned int>(argument));
        break;
      case u'd':
        rc = format_decimal(spec, out, static_cast<unsigned int>(argument));
        break;
      case u'p':
        rc = format_plural(spec, out, static_cast<int>(argument));
        break;
      case u's':
        rc = format_string(out, reinterpret_cast<const char16_t*>(argument));
        break;
      case u'x':
        rc = format_hex(out, static_cast<unsigned int>(argument));
        break;
      case u'g':  // FormatGuid: the argument is a const GUID*
        rc = format_guid(out, *reinterpret_cast<const Guid*>(argument));
        break;
      case u'i':  // FormatRsrc: the argument points at {block, id}
        rc = format_rsrc(
            out, *reinterpret_cast<const FormatRsrcArgument*>(argument));
        break;
      default:
        return static_cast<int>(0x80004005u);
    }
    if (rc != 0) return rc;
    if (*spec != u'>') return static_cast<int>(0x80004005u);
    i = static_cast<std::size_t>(spec - text) + 1;
  }
  for (int k = static_cast<int>(flags & 0xFu); k >= 0; --k) {
    const int rc = output_put_char(out, 0);
    if (rc != 0) return rc;
  }
  return 0;
}

int format_rsrc(OutputBuffer* out, const FormatRsrcArgument& argument) {
  // FormatRsrc (0x1807F1D10):
  //   result = LoadStringW(*(HINSTANCE*)a3, *(_DWORD*)(a3 + 8), &len, &text);
  //   if (result == 0) {
  //     for (i = len; --i >= 0;) { result = Put(text[i]); if (result) break; }
  //   }
  //   return result;
  int length = 0;
  const char16_t* text = nullptr;
  const int loaded =
      load_string_from_block(argument.block, argument.id, &length, &text);
  if (loaded != 0) return loaded;
  for (int i = 0; i < length; ++i) {
    const int rc = output_put_char(out, text[i]);
    if (rc != 0) return rc;
  }
  return 0;
}

int format_text(unsigned flags, char16_t* buffer, int capacity,
                std::u16string_view format, const std::uintptr_t* args) {
  // Format (0x180357B80):
  //   stream = {remaining = capacity, growable = 0, write = buffer};
  //   buffer[capacity - 1] = 0;
  //   rc = VFormatWorker(flags, &stream, format, args);
  //   if (rc) OutputStream::Clear(&stream);
  //   return rc;
  // OutputStream::Clear (0x1807F19EC), from the assembly: for a non-growable
  // stream it only writes a terminator at the write position.
  OutputBuffer out;
  out.remaining = capacity;
  out.capacity = capacity;
  out.growable = false;
  if (buffer != nullptr && capacity > 0) buffer[capacity - 1] = 0;
  const int rc = vformat_worker(flags, &out, format, args);
  if (buffer != nullptr && capacity > 0) {
    const std::size_t limit = static_cast<std::size_t>(capacity - 1);
    const std::size_t n = out.text.size() < limit ? out.text.size() : limit;
    for (std::size_t i = 0; i < n; ++i) buffer[i] = out.text[i];
    buffer[n] = 0;
  }
  return rc;
}

int load_string_from_block(const char16_t* block, unsigned int id,
                           int* length, const char16_t** text) {
  // LoadStringW (0x1804A01BC):
  //   Resource = GetResource(hinst, (uint16)((id >> 4) + 1), 6, 0);
  //   if (Resource) {
  //     for (i = id & 0xF; --i >= 0;) Resource += *Resource + 1;
  //     len = *Resource; text = Resource + 1;
  //   } else len = 0, text = 0;
  //   return len ? 0 : E_FAIL;
  const char16_t* p = block;
  int len = 0;
  if (block != nullptr) {
    int index = static_cast<int>(id & 0xFu);
    while (--index >= 0) p += *p + 1;
    len = *p;
    *text = p + 1;
  } else {
    *text = nullptr;
  }
  *length = len;
  return len == 0 ? static_cast<int>(0x80004005u) : 0;
}

bool resource_region_is_valid(unsigned int state, unsigned int protect,
                              std::uint64_t base_address,
                              std::uint64_t region_size,
                              std::uint64_t locked,
                              unsigned int resource_size) {
  // GetResource (0x1804A0248) after LockResource:
  //   (state & MEM_COMMIT) == 0                  -> invalid
  //   (protect & 0x111) != 0                     -> invalid
  //   (protect & 0xEE) == 0                      -> invalid
  //   locked - base < 0                         -> invalid
  //   ULongLongSub(region_size, offset, &r) < 0  -> invalid
  //   r > 0xFFFFFFFF                            -> invalid
  //   resource_size > r                         -> invalid
  if ((state & 0x1000u) == 0) return false;  // MEM_COMMIT
  if ((protect & 0x111u) != 0) return false;  // guard/execute/noaccess
  if ((protect & 0xEEu) == 0) return false;   // nothing readable
  if (locked < base_address) return false;
  const std::uint64_t offset = locked - base_address;
  if (region_size < offset) return false;  // ULongLongSub underflow
  const std::uint64_t remaining = region_size - offset;
  if (remaining > 0xFFFFFFFFull) return false;
  return resource_size <= remaining;
}

int format_float_number(char16_t* buffer, std::size_t capacity, float value,
                        int scale, int decimals, const char16_t* unit,
                        bool append_unit) {
  // FormatFloatNumber (0x18026638C):
  //   if (_finite(v)) { if (v == -0.0) v = 0.0; }
  //   else v = v >= 0.0 ? FLT_MAX : -FLT_MAX;
  //   if (fabs(fmod(v,1)) >= 0.0001 || fabs(v) < 0.0001
  //       || (float)scale * v > 2^31 || < -2^31)
  //     return StringCchPrintfW(buffer, size, append ? L"%g%s" : L"%g", v, unit);
  //   return FormatShiftedNumber(buffer, size, &desc, scale * (int)v, append);
  float v = value;
  if (std::isfinite(v)) {
    if (std::signbit(v) && v == 0.0f) v = 0.0f;
  } else {
    v = v >= 0.0f ? std::numeric_limits<float>::max()
                 : -std::numeric_limits<float>::max();
  }
  const float scaled = static_cast<float>(scale) * v;
  if (std::fabs(std::fmod(v, 1.0f)) >= 0.0001f ||
      std::fabs(v) < 0.0001f || scaled > 2147483648.0f ||
      scaled < -2147483648.0f) {
    // The %g text is ASCII; the unit is UTF-16, so it is appended after.
    char text[64] = {};
    std::snprintf(text, sizeof(text), "%g", static_cast<double>(v));
    char16_t wide[128] = {};
    std::size_t length = 0;
    while (text[length] != 0 && length < 127) {
      wide[length] = static_cast<char16_t>(text[length]);
      ++length;
    }
    if (append_unit) {
      for (std::size_t i = 0; unit[i] != 0 && length < 127; ++i) {
        wide[length++] = unit[i];
      }
    }
    wide[length] = 0;
    return string_cch_copy_w(buffer, capacity, wide);
  }
  // The decimal text of `scale * (int)v`, as Format's "<0d>" would produce.
  const int shifted = scale * static_cast<int>(v);
  char text[64] = {};
  std::snprintf(text, sizeof(text), "%d", shifted);
  char16_t decimal[64] = {};
  int length = 0;
  for (; text[length] != 0 && length < 63; ++length) {
    decimal[length] = static_cast<char16_t>(text[length]);
  }
  decimal[length] = 0;
  return format_shifted_number(buffer, capacity, decimal, decimals, unit,
                               append_unit);
}

void stop_looking_for_doctype(MarkupVersionState* state,
                               bool should_use_quirks) {
  // StopLookingForDoctype (0x1802ED0A0):
  //   if (!this[+29]) { v = this[+25] == 0; this[+29] = 1;
  //                     if (v) this[+24] = ShouldUseQuirksLayoutEmulation(); }
  if (state->bytes[29] != 0) return;
  const bool was_open = state->bytes[25] == 0;
  state->bytes[29] = 1;
  if (was_open) state->bytes[24] = should_use_quirks ? 1 : 0;
}

void set_initial_state(MarkupVersionState* state, bool should_use_quirks) {
  // SetInitialState (0x180568930):
  //   if (!this[+25]) this[+24] = ShouldUseQuirksLayoutEmulation();
  //   this[+26] = 1;
  if (state->bytes[25] == 0) state->bytes[24] = should_use_quirks ? 1 : 0;
  state->bytes[26] = 1;
}

void reset_markup_version(MarkupVersionState* state) {
  // Reset (0x180577750):
  //   *(QWORD*)(this + 8) = 0; *(DWORD*)(this + 16) = 0;
  //   *(WORD*)(this + 40) = 0; this[+22] = 0;
  for (int i = 8; i < 16; ++i) state->bytes[i] = 0;
  for (int i = 16; i < 20; ++i) state->bytes[i] = 0;
  state->bytes[40] = 0;
  state->bytes[41] = 0;
  state->bytes[22] = 0;
}

void finalize_markup_version(MarkupVersionState* state,
                             bool should_use_quirks) {
  // Finalize (0x18033DC90):
  //   if (!this[+25]) this[+24] = ShouldUseQuirksLayoutEmulation();
  if (state->bytes[25] == 0) state->bytes[24] = should_use_quirks ? 1 : 0;
}

void finalize_quirks_emulation(MarkupVersionState* state,
                               bool should_use_quirks) {
  // FinalizeQuirksEmulation (0x180561960):
  //   if (!this[+25]) this[+24] = ShouldUseQuirksLayoutEmulation();
  //   if (this[+24]) this[+28] = 1;
  //   this[+25] = 1;
  if (state->bytes[25] == 0) state->bytes[24] = should_use_quirks ? 1 : 0;
  if (state->bytes[24] != 0) state->bytes[28] = 1;
  state->bytes[25] = 1;
}

void set_parser_quirks_emulation(MarkupVersionState* state,
                                 unsigned char value) {
  // SetParserQuirksEmulation (0x180570790):
  //   if (!this[+25]) this[+30] = a2;
  if (state->bytes[25] == 0) state->bytes[30] = value;
}

bool inherit_mode_for_create_markup(MarkupVersionState* state,
                                    const MarkupVersionState& parent,
                                    bool inherit) {
  // InheritModeForCreateMarkup (0x18053FD50):
  //   if (a3) { if (this[+17]) AssertionFailed();
  //             this[+16] = a2[+24]; this[+17] = 1; }
  if (!inherit) return true;
  if (state->bytes[17] != 0) return false;  // the DLL asserts
  state->bytes[16] = parent.bytes[24];
  state->bytes[17] = 1;
  return true;
}

int get_margin(const TemplatePrinterMargins& margins, MarginSide side,
               int* out) {
  // get_marginTop/Bottom/Left/Right (0x180B08210, 0x180B08150, 0x180B08190,
  // 0x180B081D0):
  //   if (a2) *a2 = this[1315|1317|1314|1316] / 1000;
  //   else return E_POINTER;
  if (out == nullptr) return static_cast<int>(0x80004003u);
  switch (side) {
    case MarginSide::Left:
      *out = margins.left / 1000;
      break;
    case MarginSide::Top:
      *out = margins.top / 1000;
      break;
    case MarginSide::Right:
      *out = margins.right / 1000;
      break;
    case MarginSide::Bottom:
      *out = margins.bottom / 1000;
      break;
  }
  return 0;
}

int put_margin(TemplatePrinterMargins* margins, MarginSide side, int value) {
  // put_marginTop/Bottom/Left/Right (0x180B08B80, 0x180B08AF0, 0x180B08B20,
  // 0x180B08B50):
  //   if (a2 < 0) return E_INVALIDARG;
  //   this[1315|1317|1314|1316] = 1000 * a2;
  if (value < 0) return static_cast<int>(0x80070057u);
  switch (side) {
    case MarginSide::Left:
      margins->left = 1000 * value;
      break;
    case MarginSide::Top:
      margins->top = 1000 * value;
      break;
    case MarginSide::Right:
      margins->right = 1000 * value;
      break;
    case MarginSide::Bottom:
      margins->bottom = 1000 * value;
      break;
  }
  return 0;
}

void CStrModel::Set(const char16_t* source, std::size_t length) {
  // CStr::Set (0x180388EE0):
  //   if (a2 == *this && a3 == Length()) return;
  //   if (a3 > 0x7FFFFFFFFFFFFFF5) ArithmeticOverflow();
  //   realloc/alloc 2 * a3 + 10; header = 2 * a3; copy a3 code units;
  //   terminate at 2 * a3.
  if (source == text() && length == this->length()) return;
  // A null source copies nothing (the DLL copies from an empty static string
  // with a zero count).
  if (source == nullptr) {
    storage_.clear();
    return;
  }
  storage_.assign(source, length);
}

void CStrModel::Append(const char16_t* source) {
  // CStr::Append (0x18041D440):
  //   if (!a2) return;
  //   n = wcslen(a2); if (!n) return;
  //   if (header / 2 > ~n) ArithmeticOverflow();
  //   ReAlloc(this, n + header / 2); copy after the text; header = 2 * (n + old);
  if (source == nullptr) return;
  std::size_t n = 0;
  while (source[n] != 0) ++n;
  if (n == 0) return;
  storage_.append(source, n);
}

void CStrModel::SetLengthNoAlloc(std::size_t length) {
  // SetLengthNoAlloc (0x18040CC28), from the assembly:
  //   if (text) { *(QWORD*)(text - 8) = 2 * length; text[length] = 0; }
  storage_.resize(length);
}

void CStrModel::Set(const char16_t* source) {
  // Set(text) (0x18038B3B0):
  //   len = source ? wcslen(source) : 0;
  //   if (source == text && len == length) return;
  //   _Alloc(len); memcpy(source ?: "", len); terminate;
  if (source == nullptr) {
    storage_.clear();
    return;
  }
  storage_.assign(source);
}

void CStrModel::Free() {
  // _Free (0x180389460):
  //   if (text != 0) { HeapFree(text - 8); text = 0; }
  storage_.clear();
}

void CStrModel::Set(const CStrModel& other) {
  // Set(const CStr&) (0x180334C10):
  //   if (other.text == this.text && other.length == this.length) return;
  //   _Alloc(other.length); memcpy; terminate;
  if (this == &other) return;
  storage_ = other.storage_;
}

void CStrModel::SetBSTR(std::u16string_view source) {
  // SetBSTR (0x18035F700):
  //   len = Source ? SysStringLen(Source) : 0;
  //   if (Source != text || len != length) {
  //     _Alloc(len); if (Source) { memcpy; terminate; } }
  storage_.assign(source.data(), source.size());
}

void CStrModel::Append(const char16_t* source, std::size_t length) {
  // Append(text, length) (0x180368C10):
  //   if (!length) return;
  //   old = length(); realloc to old + length; memcpy; header = 2*(old+length);
  if (length == 0) return;
  if (source == nullptr) return;
  storage_.append(source, length);
}

void CStrModel::ReAlloc(std::size_t size) {
  // ReAlloc(size) (0x180368A10): reallocates the block (2 * size + 10 bytes)
  // and terminates at `size`; the text is unchanged.
  if (size == 0) return;
  storage_.reserve(size);
}

bool CStrModel::EqualsMemcmp(const char16_t* other, std::size_t length) const {
  // EqualsMemcmp (0x180085664), from the assembly:
  //   if (Length() != a2) return false;
  //   return memcmp(*(this), a2, 2 * a2_len) == 0;
  if (this->length() != length) return false;
  if (length == 0) return true;
  return std::memcmp(storage_.c_str(), other, 2 * length) == 0;
}

bool CStrModel::Compare(const char16_t* other) const {
  // Compare (0x180333F1C): return _tcsicmp(a2, *this) == 0;
  const char16_t* text = storage_.c_str();
  while (*other != 0 && ascii_lower_char(*other) == ascii_lower_char(*text)) {
    ++other;
    ++text;
  }
  return ascii_lower_char(*other) == ascii_lower_char(*text);
}

std::u16string_view CStrModel::StringSpan() const {
  // StringSpan (0x18041B61C):
  //   header = *this; length = header ? *(QWORD *)(header - 8) >> 1 : 0;
  //   out = { header, length };
  return std::u16string_view(text(), length());
}

unsigned short CStrModel::ComputeCrc(
    const std::function<char16_t(char16_t)>& char_upper_w) const {
  // ComputeCrc (0x18023E7C4):
  //   v = 0;
  //   for (i = Length(this); i; --i) {
  //     c = (u16)CharUpperW(*p++);
  //     v = (v << 7) ^ (v >> 9) ^ c;
  //   }
  unsigned short v = 0;
  for (const char16_t c : storage_) {
    if (c == 0) break;
    v = static_cast<unsigned short>((v << 7) ^ (v >> 9) ^
                                    static_cast<unsigned short>(char_upper_w(c)));
  }
  return v;
}

std::u16string CStrModel::CopyToWString() const {
  // CopyToWString (0x180808B04): the hidden return buffer is constructed with
  // std::wstring(this->text) when the text is non-null, otherwise as an empty
  // wstring (SSO capacity 7, length 0, first unit 0). The port keeps the text;
  // the SSO fields are a library detail of the wstring model.
  if (storage_.empty()) return std::u16string();
  return storage_;
}

void CStrModel::TakeOwnership(CStrModel* other) {
  // TakeOwnership (0x1802D8174):
  //   _Free(this); this.text = other.text; other.text = 0;
  Free();
  storage_ = std::move(other->storage_);
  other->storage_.clear();
}

void CStrModel::TrimTrailingWhitespace() {
  // TrimTrailingWhitespace (0x1803331BC):
  //   if (!text) return;
  //   for (i = length; i != 0; text[--i] = 0)
  //     if (!IsCharSpaceW(text[i - 1])) break;
  //   header = 2 * i;
  while (!storage_.empty() && css_is_space_w(storage_.back())) {
    storage_.pop_back();
  }
}

void CStrModel::ToLower(std::size_t start, std::size_t count) {
  // _7ToLower (0x180048AE0):
  //   if (start + count > length) InvalidArguments();
  //   _7ToLower(text, start, start + count);   // ASCII A-Z only
  if (start + count > storage_.size()) return;  // the DLL abandons
  for (std::size_t i = start; i < start + count; ++i) {
    if (storage_[i] >= u'A' && storage_[i] <= u'Z') {
      storage_[i] = static_cast<char16_t>(storage_[i] + 0x20);
    }
  }
}

void CBufferModel::GrowBuffer(std::size_t minimum) {
  // GrowBuffer (0x18038A830):
  //   v4 = max(capacity >> 1, minimum);
  //   overflow checks (v4 == SIZE_MAX, capacity > ~(v4 + 1), the sum);
  //   capacity = capacity + v4 + 1;
  std::size_t grow = capacity_ >> 1;
  if (grow < minimum) grow = minimum;
  if (grow == std::numeric_limits<std::size_t>::max()) return;
  const std::size_t extra = grow + 1;
  if (capacity_ > ~extra) return;
  const std::size_t next = capacity_ + extra;
  if (next > 0x7FFFFFFFFFFFFFFFull) return;
  data_.resize(next, 0);
  capacity_ = next;
}

void CBufferModel::Append(std::u16string_view text) {
  // Append (0x180368AD0):
  //   if (length > ~size) overflow;
  //   if (length + size < capacity) goto copy;
  //   grow = max(capacity >> 1, size); overflow checks;
  //   capacity += grow + 1;
  // copy: memcpy(end, text, 2*size); length += size; data[length] = 0;
  const std::size_t n = text.size();
  if (length_ > std::numeric_limits<std::size_t>::max() - n) return;
  if (!(length_ + n < capacity_)) {
    std::size_t grow = capacity_ >> 1;
    if (grow < n) grow = n;
    if (grow == std::numeric_limits<std::size_t>::max()) return;
    const std::size_t extra = grow + 1;
    if (capacity_ > ~extra) return;
    const std::size_t next = capacity_ + extra;
    if (next > 0x7FFFFFFFFFFFFFFFull) return;
    data_.resize(next, 0);
    capacity_ = next;
  }
  if (n > 0x7FFFFFFFFFFFFFFFull) return;
  if (2 * n > 2 * (capacity_ - length_)) return;  // the DLL fails here
  if (data_.size() < length_ + n + 1) data_.resize(length_ + n + 1, 0);
  data_.replace(length_, n, text);
  length_ += n;
  data_[length_] = 0;
}

void CBufferModel::Append(char16_t c) {
  // Append (0x1804317F0):
  //   if (length == -1) overflow; next = length + 1;
  //   if (next >= capacity) GrowBuffer(1);
  //   data[length] = c; length = next; data[length] = 0;
  if (length_ == std::numeric_limits<std::size_t>::max()) return;
  const std::size_t next = length_ + 1;
  if (next >= capacity_) GrowBuffer(1);
  if (data_.size() < next + 1) data_.resize(next + 1, 0);
  data_[length_] = c;
  length_ = next;
  data_[length_] = 0;
}

void CBufferModel::Set(std::u16string_view text) {
  // Set (0x180368E40):
  //   if (size > 0x7FFF...) overflow;
  //   if (size >= capacity) GrowBuffer(size);
  //   memcpy(data, text, 2*size); data[size] = 0; length = size;
  const std::size_t n = text.size();
  if (n > 0x7FFFFFFFFFFFFFFFull) return;
  if (n >= capacity_) GrowBuffer(n);
  if (data_.size() < n + 1) data_.resize(n + 1, 0);
  data_.replace(0, n, text);
  data_[n] = 0;
  length_ = n;
}

void CBufferModel::Clear() {
  // Clear (0x18038E160): end = data; if (data) *data = 0; length = 0;
  if (!data_.empty()) data_[0] = 0;
  length_ = 0;
}

void CBufferModel::Free() {
  // Free (0x1804C1B60): if (data) { HeapFree; the four fields = 0; }
  if (capacity_ == 0) return;
  data_.clear();
  capacity_ = 0;
  length_ = 0;
}

void CBufferModel::SetInitialSize(std::size_t size) {
  // SetInitialSize (0x1805237E0):
  //   if (size != 0 && size <= 0x3FFF... && size > capacity) {
  //     alloc 2*size; data = end = alloc; *alloc = 0; capacity = size; }
  // The old block is not freed and the length is not reset (as in the DLL).
  if (size == 0 || size > 0x3FFFFFFFFFFFFFFFull || size <= capacity_) return;
  data_.assign(size, 0);
  capacity_ = size;
}

void CBufferModel::TrimTrailingWhitespace() {
  // TrimTrailingWhitespace (0x180544FCC):
  //   if (length != 0) {
  //     all = false;
  //     for (i = length - 1; IsCharSpaceW(data[i]); --i) {
  //       data[i] = 0;
  //       if (i == 0) { all = true; break; }
  //     }
  //     length = all ? 0 : i + 1;
  //   }
  if (length_ == 0) return;
  int i = static_cast<int>(length_) - 1;
  bool all = false;
  while (i >= 0 && css_is_space_w(data_[static_cast<std::size_t>(i)])) {
    data_[static_cast<std::size_t>(i)] = 0;
    if (i == 0) {
      all = true;
      break;
    }
    --i;
  }
  length_ = all ? 0 : static_cast<std::size_t>(i + 1);
}

void CBufferModel::ToLower(std::size_t start, std::size_t count) {
  // _7ToLower (0x18011ED5C): when start + count <= length, for each code unit
  // in [start, start + count): 'A'..'Z' get +0x20 (the free _7ToLower at
  // 0x18011EDA4, decoded from the assembly).
  if (start + count > length_) return;  // the DLL abandons
  for (std::size_t i = start; i < start + count; ++i) {
    if (data_[i] >= u'A' && data_[i] <= u'Z') data_[i] = data_[i] + 0x20;
  }
}

void CBufferModel::TransferFrom(CBufferModel* other) {
  // TransferFrom (0x180808DDC):
  //   Free(this); copy the four fields from other; zero other's four fields.
  Free();
  data_ = std::move(other->data_);
  capacity_ = other->capacity_;
  length_ = other->length_;
  other->data_.clear();
  other->capacity_ = 0;
  other->length_ = 0;
}

std::optional<std::u16string> CBufferModel::AllocBSTR() const {
  // AllocBSTR (0x18011C168):
  //   if (!data || !length) return null;
  //   return SysAllocStringLen(data, (UINT)length);
  if (capacity_ == 0 || length_ == 0) return std::nullopt;
  return std::u16string(text());
}

const char16_t* string_ptr_from_enum(const EnumEntry* entries,
                                     std::size_t count, int value) {
  // StringPtrFromEnum (0x1803581F0):
  //   if (!this[+0]) return nullptr;
  //   for (i = 0; i < count; ++i) if (entry[i].value == a2) return entry[i].name;
  //   return nullptr;
  for (std::size_t i = 0; i < count; ++i) {
    if (entries[i].value == value) return entries[i].name;
  }
  return nullptr;
}

int string_ptr_and_length_from_enum(const EnumEntry* entries,
                                    std::size_t count, int value,
                                    const char16_t** out_name,
                                    int* out_length) {
  // StringPtrAndLengthFromEnum (0x180225CCC):
  //   if (!count) return E_INVALIDARG;
  //   for (i = 0; i < count; ++i)
  //     if (entries[i].value == value) {
  //       *out_name = entries[i].name; *out_length = entries[i].length;
  //       return 0;
  //     }
  //   return E_INVALIDARG;
  for (std::size_t i = 0; i < count; ++i) {
    if (entries[i].value == value) {
      *out_name = entries[i].name;
      *out_length = entries[i].length;
      return 0;
    }
  }
  return static_cast<int>(0x80070057u);
}

bool format_buffer_enum(char16_t* buffer, std::size_t capacity,
                        const EnumEntry* entries, std::size_t count,
                        int value) {
  // FormatBuffer unit 15 (0x180357730):
  //   s = StringPtrFromEnum(desc, value); if (!s) InvalidArguments();
  //   rc = StringCchCopyW(buffer, capacity, s);
  //   if (rc) InduceHRESULTAbandonment(rc); return 0;
  const char16_t* const name = string_ptr_from_enum(entries, count, value);
  if (name == nullptr) return false;
  return string_cch_copy_w(buffer, capacity, name) == 0;
}

NumberBuffer assemble_number_buffer(std::u16string text,
                                    std::size_t digit_count,
                                    int unit_length, int exponent,
                                    bool neg_exponent, std::size_t capacity) {
  // NumberFromString (0x18036C520):
  //   if (exponent && !neg_exponent && unit_len + digit_count < len) {
  //     n = min(exponent, len - unit_len - digit_count);
  //     unit_len += n; remaining = exponent - n;
  //   }
  //   pos = capacity - 1;
  //   if ((unsigned)(digit_count + unit_len) < capacity)
  //     pos = unit_len + digit_count;
  //   truncated = (pos >= len || len > capacity)
  //       ? 0 : GetTruncatedDigits(&text[pos], len - pos);
  //   text[pos] = 0;
  //   if (len < pos) fill [len, pos) with '0';
  //   skip leading '0's (keeping one).
  NumberBuffer result;
  const std::size_t length = text.size();
  int remaining = exponent;
  int unit_offset = unit_length;
  if (exponent != 0 && !neg_exponent &&
      unit_length + static_cast<int>(digit_count) <
          static_cast<int>(length)) {
    int absorbed = exponent;
    const int available = static_cast<int>(length) - unit_length -
                          static_cast<int>(digit_count);
    if (available <= exponent) absorbed = available;
    unit_offset += absorbed;
    remaining = exponent - absorbed;
  }
  std::size_t position = capacity - 1;
  const unsigned int target =
      static_cast<unsigned int>(digit_count) +
      static_cast<unsigned int>(unit_offset);
  if (target < capacity) position = digit_count + static_cast<std::size_t>(unit_offset);
  if (position >= length || length > capacity) {
    result.truncated_digits = 0;
  } else {
    result.truncated_digits =
        static_cast<std::size_t>(get_truncated_digits(text.substr(position)));
  }
  text.resize(position);  // text[position] = 0 (truncate or pad)
  for (std::size_t i = length; i < position; ++i) text[i] = u'0';
  std::size_t start = 0;
  if (!text.empty() && text[0] == u'0') {
    while (start + 1 < text.size() && text[start + 1] == u'0') ++start;
  }
  result.digits = text.substr(start);
  result.remaining_exponent = remaining;
  return result;
}

bool should_store_number(int treatment_41, int treatment_40,
                         int treatment_42, bool unit_matched, int mantissa) {
  // NumberFromString (0x18036C520), the final gate:
  //   v37 = treatment[+41]; v38 = true;
  //   if ((v37 & 4) && v37 >= 0 && !unit_matched && mantissa && !(v37 & 0x19))
  //     v38 = (treatment[+40] & 1) != 0;
  //   return v38 && (!(treatment[+42] & 4) || mantissa || unit_matched);
  bool store = true;
  if ((treatment_41 & 4) != 0 && (treatment_41 & 0x80) == 0 && !unit_matched &&
      mantissa != 0 && (treatment_41 & 0x19) == 0) {
    store = (treatment_40 & 1) != 0;
  }
  if ((treatment_42 & 4) != 0 && mantissa == 0 && !unit_matched) store = false;
  return store;
}

ColorConsumeTarget try_consume_color_value_target(int token_kind, int flags) {
  // TryConsumeColorValue (0x18043B5DC):
  //   switch (token[+0]) {
  //     case 1: return TryConsumeColorText(...);
  //     case 2: case 38: if (!(flags & 1)) return false;
  //                      return TryConsumeColorText(...);
  //     case 24: case 57: return TryConsumeColorText(...);
  //     case 42: return TryConsumeColorFunction(...);
  //     default: return false;
  //   }
  switch (token_kind) {
    case 1:
    case 24:
    case 57:
      return ColorConsumeTarget::Text;
    case 2:
    case 38:
      return (flags & 1) != 0 ? ColorConsumeTarget::Text
                             : ColorConsumeTarget::Reject;
    case 42:
      return ColorConsumeTarget::Function;
    default:
      return ColorConsumeTarget::Reject;
  }
}

bool try_consume_color_text(int token_kind, bool has_string_data,
                            u16string_view token_text, int flags,
                            CColorValue* out, bool* consumed) {
  // TryConsumeColorText (0x18043D860):
  //   v5 = 4 * (a2 & 1) + 8;  token = peek();
  //   if (token[+64] & 1) {
  //     if (len > 0xFFFFFFFF) return false;
  //     if (kind == 24 || kind == 57) buffer += '#';
  //     buffer += StringSpan(token);
  //   } else { text = token[+8]; len = token[+16]; }
  //   if (len <= 0x7FFFFFFF && FromHtmlString(text, len, v5) == 0) {
  //     consume(); return true;
  //   }
  //   return false;
  const int parsing_flags = 4 * (flags & 1) + 8;
  u16string text(token_text);
  if (has_string_data) {
    if (text.size() > 0xFFFFFFFFull) return false;
    if (token_kind == 24 || token_kind == 57) {
      text.insert(text.begin(), u'#');
    }
  }
  *consumed = false;
  if (text.size() > 0x7FFFFFFFull) return false;
  // The flags value 8 is ParsingFlags::NoTrim and bit 0 adds HexFallback.
  if (out->from_html_string(u16string_view(text),
                            static_cast<ParsingFlags>(parsing_flags)) != 0)
    return false;
  *consumed = true;
  return true;
}

int unit_value_to_hsl_percent(const UnitValueStorage& value) {
  // UnitValueToHslPercent (0x18030696C):
  //   v2 = MulDiv(GetValueHelper(a1), 10, 100);
  //   v3 = max(v2, 0);
  //   return min(v3, 1000);
  const int v2 = mul_div(get_value_helper(value), 10, 100);
  const int v3 = v2 > 0 ? v2 : 0;
  return v3 < 1000 ? v3 : 1000;
}

unsigned char get_rgb_from_hue(int min, int max, int hue) {
  // GetRGBFromHue (0x180306D94), from the assembly:
  //   if (hue < 0) hue += 360; if (hue >= 360) hue -= 360;
  //   if (6 * hue < 360) channel = min + MulDiv(max - min, 6 * hue, 360);
  //   else if (2 * hue < 360) channel = max;
  //   else if (3 * hue < 720) channel = min + MulDiv(max - min, 6 * (240 - hue), 360);
  //   else channel = min;
  //   return MulDiv(channel, 255, 1000);
  if (hue < 0) hue += 360;
  if (hue >= 360) hue -= 360;
  int channel = min;
  if (6 * hue < 360) {
    channel = min + mul_div(max - min, 6 * hue, 360);
  } else if (2 * hue < 360) {
    channel = max;
  } else if (3 * hue < 720) {
    channel = min + mul_div(max - min, 6 * (240 - hue), 360);
  }
  return static_cast<unsigned char>(mul_div(channel, 255, 1000));
}

void get_rgb_from_hsl(int h, int s, int l, unsigned char* r,
                      unsigned char* g, unsigned char* b) {
  // GetRGBFromHSL (0x180306CE4):
  //   if (s != 0) {
  //     max = l < 500 ? MulDiv(l, s + 1000, 1000) : l + s - MulDiv(l, s, 1000);
  //     min = 2 * l - max;
  //     *r = GetRGBFromHue(min, max, h + 120);
  //     *g = GetRGBFromHue(min, max, h);
  //     *b = GetRGBFromHue(min, max, h - 120);
  //   } else {
  //     v = MulDiv(l, 255, 1000); *r = *g = *b = v;
  //   }
  if (s != 0) {
    const int max = l < 500 ? mul_div(l, s + 1000, 1000)
                           : l + s - mul_div(l, s, 1000);
    const int min = 2 * l - max;
    *r = get_rgb_from_hue(min, max, h + 120);
    *g = get_rgb_from_hue(min, max, h);
    *b = get_rgb_from_hue(min, max, h - 120);
  } else {
    const unsigned char v =
        static_cast<unsigned char>(mul_div(l, 255, 1000));
    *r = v;
    *g = v;
    *b = v;
  }
}

int get_unscaled_unit_value(const UnitValueStorage& value) {
  // GetUnscaledUnitValue (0x180369F80):
  //   if (!this[4]) return 0;
  //   if (this[5] != 1) {
  //     v2 = (uint16)TypeNames[unit].int_scale;
  //     if (!v2) return 0;
  //     return v2 == 10000 ? *(int*)this / 10000 : *(int*)this / v2;
  //   }
  //   v5 = (int)*(float*)this; v6 = fmodf(*(float*)this, 1.0);
  //   return v6 < 0.5 ? v5 : v5 + 1;
  if (value.unit_type == 0) return 0;
  if (!value.is_float) {
    const CssUnitInfo* unit = css_unit_by_type(value.unit_type);
    const int scale =
        unit != nullptr
            ? static_cast<int>(static_cast<unsigned short>(unit->scale))
            : 0;
    if (scale == 0) return 0;
    if (scale == 10000) return value.int_value / 10000;
    return value.int_value / scale;
  }
  const int truncated = truncate_float_to_int32(value.float_value);
  const float fraction = std::fmod(value.float_value, 1.0f);
  return fraction < 0.5f ? truncated : truncated + 1;
}

bool unit_value_to_rgb(const UnitValueStorage& value, unsigned char* out) {
  // UnitValueToRgb (0x180369F40):
  //   v = unit == 10 ? GetPercentValue(a1, 255, 0) : GetUnscaledUnitValue(a1);
  //   return v <= 0 ? 0 : v >= 255 ? 255 : v;
  int v = 0;
  if (value.unit_type == 10) {
    if (!get_percent_value(value, 255, false, &v)) return false;
  } else {
    v = get_unscaled_unit_value(value);
  }
  if (v <= 0) {
    *out = 0;
  } else if (v >= 255) {
    *out = 0xFF;
  } else {
    *out = static_cast<unsigned char>(v);
  }
  return true;
}

UnitValueTextResult unit_value_text_target(u16string_view text,
                                           bool has_enum_desc,
                                           int treatment_40,
                                           int treatment_42) {
  // TryConsumeUnitValueOrReducibleFunction (0x18036A8B0):
  //   if (treatment[+40] & 8) this[5] = 1;
  //   if (treatment[+42] & 1) skip leading spaces;
  //   if (len && ((c - '0') <= 9 || (c - '-') <= 1 || (c - '*') <= 1))
  //     return NumberFromString(...) == 0;
  //   if (desc && EnumFromString(...) == 0) { SetValue(this, v, 15); return true; }
  //   return false;
  UnitValueTextResult result;
  result.float_storage = (treatment_40 & 8) != 0;
  std::size_t start = 0;
  if ((treatment_42 & 1) != 0) {
    while (start < text.size() && css_is_space_w(text[start])) ++start;
  }
  result.trimmed = text.substr(start);
  if (!result.trimmed.empty()) {
    const unsigned int c = static_cast<unsigned>(result.trimmed[0]);
    if (c - 48 <= 9u || c - 45 <= 1u || c - 42 <= 1u) {
      result.target = UnitValueTextTarget::Number;
      return result;
    }
  }
  result.target =
      has_enum_desc ? UnitValueTextTarget::Enum : UnitValueTextTarget::Invalid;
  return result;
}

FromStringResult from_string(UnitValueStorage* value, u16string_view text,
                             const CssParseTreatment& treatment,
                             const EnumDesc* enum_desc) {
  // FromString (0x180369E50):
  //   if (treatment[+40] & 8) this[5] = 1;
  //   if (treatment[+42] & 1) skip leading spaces (bounded by the length);
  //   if (len && first char is digit/sign/'.'/'*'/ '+')
  //     return NumberFromString(this, text, len, treatment);
  //   if (!treatment[+0]
  //       || EnumFromString(desc, text, len, &v, (treatment[+40] & 4) != 0))
  //     return E_INVALIDARG;
  //   SetValue(this, v, 15); return 0;
  if ((treatment.flags40 & 8) != 0) value->is_float = true;
  std::size_t start = 0;
  if ((treatment.flags42 & 1) != 0) {
    while (start < text.size() && css_is_space_w(text[start])) ++start;
  }
  const u16string_view rest = text.substr(start);
  if (!rest.empty()) {
    const unsigned int c = static_cast<unsigned>(rest[0]);
    if (c - 48 <= 9u || c - 45 <= 1u || c - 42 <= 1u) {
      // NumberFromString, with the separately passed enum descriptor.
      CssParseTreatment numeric_treatment = treatment;
      numeric_treatment.enum_desc = enum_desc;
      const int rc = number_from_string(value, rest, numeric_treatment);
      return rc == 0 ? FromStringResult::Ok : FromStringResult::Invalid;
    }
  }
  int parsed = 0;
  if (enum_desc == nullptr ||
      enum_from_string(*enum_desc, rest, &parsed,
                       (treatment.flags40 & 4) != 0) != 0) {
    return FromStringResult::Invalid;
  }
  set_unit_value(value, parsed, 15);
  return FromStringResult::Ok;
}

std::optional<u16string> append_token_to_buffer(const CssToken& token,
                                               u16string_view source) {
  // AppendTokenToBuffer (0x18036D2F0):
  //   1 ident: string text;  2 number: numeric text;
  //   4/5/6/7/12: raw source text;  17: '(';  18: ')';
  //   23 string: '"' text '"';  24/57: '#' text;
  //   30: '[';  31: ']';  37: numeric text + '%';
  //   38 dimension: numeric text + unit;  39 url: "url(" text ")";
  //   42 function: text '(';  default: nothing.
  switch (token.type) {
    case CssTokenType::Ident:
      return token.string;
    case CssTokenType::Number:
      return token.number_text;
    case CssTokenType::Minus:
    case CssTokenType::Plus:
    case CssTokenType::Slash:
    case CssTokenType::Comma:
    case CssTokenType::Star:
      return u16string(source.substr(token.raw_start, token.raw_length));
    case CssTokenType::LParen:
      return u"(";
    case CssTokenType::RParen:
      return u")";
    case CssTokenType::String:
      return u"\"" + token.string + u"\"";
    case CssTokenType::Hash:
    case CssTokenType::HashId:
      return u"#" + token.string;
    case CssTokenType::LBracket:
      return u"[";
    case CssTokenType::RBracket:
      return u"]";
    case CssTokenType::Percentage:
      return token.number_text + u"%";
    case CssTokenType::Dimension:
      return token.number_text + token.string;
    case CssTokenType::Uri:
      return u"url(" + token.string + u")";
    case CssTokenType::Function:
      return token.string + u"(";
    default:
      return std::nullopt;
  }
}


NumberBufferPreparation prepare_number_buffer(NumericValueParseContext* ctx) {
  // NumberFromString's call to GetStringRepresentation with the unit's
  // decimal count.
  const CssUnitInfo* const unit = css_unit_by_type(ctx->unit_type);
  const int decimals = unit != nullptr ? unit->decimals : 0;
  const char16_t* string = nullptr;
  bool nonempty = false;
  int truncated = 0;
  get_string_representation(ctx, static_cast<unsigned short>(decimals), &string,
                            &nonempty, &truncated);
  NumberBufferPreparation result;
  result.truncated_digits = truncated;
  result.remaining_exponent = ctx->exponent;
  std::size_t start = 0;
  if (string != nullptr) {
    start = static_cast<std::size_t>(string - ctx->buffer);
  } else if (ctx->buffer[0] == u'0') {
    // All zeros: the pointer stopped at the last zero.
    while (true) {
      const char16_t next = ctx->buffer[start + 1];
      if (next == 0) break;
      ++start;
      if (next != u'0') break;
    }
  }
  result.digit_start = start;
  return result;
}

int number_from_string_value(UnitValueStorage* out,
                             NumericValueParseContext* ctx,
                             const CssParseTreatment& treatment) {
  // NumberFromString (0x18036C520), LABEL_26 onwards:
  //   if (this[5] == 1) return SetFloatFromString(...);
  //   <prepare the buffer>; <parse the digits>;
  //   if (unit == '*' && value == 0) ...; <round>; <exponent>; <gate+store>
  if (out->is_float) {
    return set_float_from_string(treatment, ctx->unit_type, *ctx, out);
  }
  const NumberBufferPreparation prep = prepare_number_buffer(ctx);
  const char16_t* const digits = ctx->buffer + prep.digit_start;
  const bool has_sign = ctx->has_sign != 0;
  const char16_t first = digits[0];
  int mantissa = 0;
  if (first == 0) {
    if (ctx->unit_type != 11) return static_cast<int>(0x80070057u);
    mantissa = 100;  // LABEL_179
  } else if (!css_parse_integer(u16string_view(digits), &mantissa)) {
    return static_cast<int>(0x80070057u);
  }
  return number_from_string_tail(mantissa, prep.truncated_digits, has_sign,
                                 first, ctx->unit_type,
                                 prep.remaining_exponent,
                                 ctx->neg_exponent != 0, treatment.flags41,
                                 treatment.flags40, treatment.flags42,
                                 ctx->unit_matched != 0, out,
                                 static_cast<int>(0x80070057u));
}

int number_from_string(UnitValueStorage* out, u16string_view text,
                       const CssParseTreatment& treatment) {
  // NumberFromString (0x18036C520), the gate and legacy adjustment decoded
  // from the DLL's assembly (see EVIDENCE):
  //   unit_mask = ((~t41 & 8) | 0x60) >> 3;
  //   rc = ParseValueAndType(text, ..., &ctx); if (rc < 0) return rc;
  //   if (t41 & 0x40 && ctx.unit == mask && ctx.unit_matched) return E_INVAL;
  //   if (t41 & 1) { if (ctx.ok) return E_INVAL;
  //                  if (ctx.digits != ctx.len && !is_float && (t42 & 8))
  //                    return E_INVAL; }
  //   if (!ctx.has_digits && ctx.unit != 11) { enum fallback or E_INVAL; }
  //   <gate>; <legacy adjustment>; <value assembly>
  constexpr int kInvalidArg = static_cast<int>(0x80070057u);
  char16_t buffer[129] = {};
  const int unit_mask = (((~treatment.flags41) & 8) | 0x60) >> 3;
  NumericValueParseContext ctx;
  ctx.buffer = buffer;
  ctx.capacity = 129;
  ctx.unit_type = static_cast<unsigned char>(unit_mask);
  unsigned count = 0;
  const CssUnitInfo* const* const order = css_unit_search_order(&count);
  const int rc = parse_value_and_type(text, order, count, treatment,
                                      out->is_float,
                                      (treatment.flags41 & 0xC) != 0, &ctx);
  if (rc < 0) return rc;
  if ((treatment.flags41 & 0x40) != 0 && ctx.unit_type == unit_mask &&
      ctx.unit_matched != 0) {
    return kInvalidArg;
  }
  if ((treatment.flags41 & 1) != 0) {
    if (ctx.ok != 0) return kInvalidArg;
    if (ctx.digit_count != ctx.buffer_len && !out->is_float &&
        (treatment.flags42 & 8) != 0) {
      return kInvalidArg;
    }
  }
  if (ctx.has_digits == 0 && ctx.unit_type != 11) {
    int enum_value = 0;
    if (treatment.enum_desc != nullptr &&
        lookup_enum_string(treatment.enum_desc, text, &enum_value, treatment) ==
            0) {
      set_unit_value(out, enum_value, 15);
      return 0;
    }
    return kInvalidArg;
  }
  int unit = ctx.unit_type;
  bool value_path = false;
  if (ctx.ok == 0) {
    const bool skip_gate = (treatment.flags42 & 0x10) == 0 &&
                           (treatment.flags41 & 0xC) == 0;
    if (!skip_gate && unit == unit_mask) value_path = true;
  }
  if (!value_path) {
    // A signed value of unit 13 becomes 14, then 14/13 is settled by t40 bit 4.
    if (ctx.has_sign != 0 && unit == 13 && (treatment.flags41 & 0x40) == 0) {
      unit = 14;
    }
    if (unit == 14) {
      unit = (treatment.flags40 & 0x10) != 0 ? 14 : 13;
    }
    bool go_legacy = false;
    bool go_error = false;
    bool go_value = false;
    const bool checked =
        (treatment.flags41 & 8) == 0 && (treatment.flags42 & 0x10) == 0 &&
        (unit == 9 || unit == 21 || unit == 1 || (unit >= 2 && unit <= 8) ||
         unit == 12 || (unit >= 16 && unit <= 20));
    if (checked && static_cast<signed char>(treatment.flags40) >= 0) {
      if (unit == 13) {
        go_legacy = true;
      } else if ((treatment.flags41 & 4) != 0) {
        go_error = true;
      } else {
        go_legacy = true;
      }
    } else if (unit == 10) {
      if ((treatment.flags41 & 2) != 0) go_value = true;
      else if ((treatment.flags41 & 4) != 0) go_error = true;
      else go_legacy = true;
    } else if (unit == 11) {
      if ((treatment.flags41 & 0x20) != 0) go_value = true;
      else if ((treatment.flags41 & 4) != 0) go_error = true;
      else go_legacy = true;
    } else if (unit == 13) {
      if ((treatment.flags40 & 0x10) != 0) go_value = true;
      else go_legacy = true;
    } else {
      go_value = true;
    }
    if (go_error) return kInvalidArg;
    if (go_legacy) {
      UnitValueStorage legacy;
      legacy.is_float = out->is_float;
      set_legacy_shifted_and_masked_value(treatment.legacy_value, &legacy);
      unit = legacy.unit_type;
      if (unit == 0) {
        if ((treatment.flags41 & 4) == 0 ||
            (treatment.flags40 & 0x40) != 0) {
          set_legacy_shifted_and_masked_value(treatment.field24, &legacy);
          unit = legacy.unit_type;
        }
        if (unit == 0) unit = 9;
      }
    }
  }
  ctx.unit_type = static_cast<unsigned char>(unit);
  return number_from_string_value(out, &ctx, treatment);
}

int number_from_string_tail(int mantissa, int truncated_digits, bool has_sign,
                            char16_t first_digit_char, int unit_type,
                            int remaining_exponent, bool neg_exponent,
                            int treatment_41, int treatment_40,
                            int treatment_42, bool unit_matched,
                            UnitValueStorage* out, int error) {
  // NumberFromString (0x18036C520), LABEL_57 to the store:
  //   v35 = v28;
  //   if (TruncatedDigits) { count digits of v28; threshold by class;
  //     if (v57 == 0 || *v18 == '+') { if (v28 != INT_MAX) ++v28; }
  //     else if (v28 != INT_MIN) --v28; }
  //   v16 = 0;
  //   if (v12 == 11 && v28 == 0) v28 = 100;
  //   exponent adjustment;
  //   if (gate) { this[4] = v12; store v28; } else return v27;
  //   return v16;
  const int sign = has_sign ? (first_digit_char == u'-' ? -1 : 1) : 0;
  int value = css_round_truncated(mantissa, truncated_digits, sign);
  if (unit_type == 11 && value == 0) value = 100;
  value = adjust_mantissa(value, remaining_exponent, neg_exponent);
  if (!should_store_number(treatment_41, treatment_40, treatment_42,
                           unit_matched, value)) {
    return error;
  }
  set_unit_value(out, value, unit_type);
  return 0;
}

namespace {
// The "<0d>" decimal text of an integer, into `out`. Returns the length.
std::size_t decimal_text(int number, char16_t* out) {
  char text[16] = {};
  std::snprintf(text, sizeof(text), "%d", number);
  std::size_t length = 0;
  for (; text[length] != 0 && length < 15; ++length) {
    out[length] = static_cast<char16_t>(text[length]);
  }
  out[length] = 0;
  return length;
}
}  // namespace

const CalcSerializerState* calc_from_index(const CssCalcHolderModel& holder,
                                           int index) {
  // CalcFromIndex (0x180260298):
  //   result = Elem(cache, index); if (!result) Fail(); return result;
  if (index < 0 || static_cast<std::size_t>(index) >= holder.elements.size()) {
    return nullptr;  // the DLL abandons
  }
  const std::optional<CalcSerializerState>& element = holder.elements[index];
  return element.has_value() ? &*element : nullptr;
}

const CalcSerializerState* get_calc_from_index(const CssCalcHolderModel& holder,
                                               int index) {
  // GetCalcFromIndex (0x18025FF8C):
  //   if (set.find(index) == set.end()) AssertionFailed();
  //   return CalcFromIndex(index);
  if (holder.live.find(static_cast<long>(index)) == holder.live.end()) {
    return nullptr;  // the DLL asserts
  }
  return calc_from_index(holder, index);
}

FormatBufferResult format_buffer(char16_t* buffer, std::size_t capacity,
                                 const UnitValueStorage& value,
                                 const CssParseTreatment& treatment,
                                 const EnumEntry* enum_entries,
                                 std::size_t enum_count, bool keep_unit,
                                 const CssCalcHolderModel* calc_holder) {
  // FormatBuffer (0x180357730):
  //   v13 = is_float
  //           ? (int)(float_scale * f) + (fmod(float_scale * f, 1) >= .5)
  //           : int value;
  //   switch (unit) { ... }
  if (buffer == nullptr || capacity == 0) return FormatBufferResult::CopyFailed;
  int rounded = value.int_value;
  if (value.is_float) {
    const CssUnitInfo* const unit = css_unit_by_type(value.unit_type);
    const float scaled =
        (unit != nullptr ? unit->float_scale : 0.0f) * value.float_value;
    const int truncated = static_cast<int>(scaled);
    rounded = truncated + (std::fmod(scaled, 1.0f) >= 0.5f ? 1 : 0);
  }
  switch (value.unit_type) {
    case 0:  // *a2 = 0; return 0;
      buffer[0] = 0;
      return FormatBufferResult::Ok;
    case 11: {  // copy "*", then Format the number after it
      if (string_cch_copy_w(buffer, capacity, u"*") != 0) {
        return FormatBufferResult::CopyFailed;
      }
      std::size_t length = 0;
      while (buffer[length] != 0) ++length;
      decimal_text(rounded, buffer + length);
      return FormatBufferResult::Ok;
    }
    case 13:  // Format(buffer, capacity, "<0d>", rounded)
      decimal_text(rounded, buffer);
      return FormatBufferResult::Ok;
    case 14: {  // '+' for a non-negative value, then the number
      std::size_t prefix = 0;
      if (rounded >= 0) {
        buffer[0] = u'+';
        prefix = 1;
      }
      decimal_text(rounded, buffer + prefix);
      return FormatBufferResult::Ok;
    }
    case 15:  // the enum name, copied with the capacity
      return format_buffer_enum(buffer, capacity, enum_entries, enum_count,
                                rounded)
                 ? FormatBufferResult::Ok
                 : FormatBufferResult::NoEnumName;
    case 23: {  // the serialized calc text from the holder
      // CalcFromIndex(GetValueHelper(this)); StringCchCopyW(buffer, cap,
      // calc->text). A missing holder or index abandons in the DLL.
      const int index = get_value_helper(value);
      if (calc_holder == nullptr) return FormatBufferResult::UnsupportedCalc;
      const CalcSerializerState* const calc =
          calc_from_index(*calc_holder, index);
      if (calc == nullptr) return FormatBufferResult::UnsupportedCalc;
      return string_cch_copy_w(buffer, capacity, calc->text.text()) == 0
                 ? FormatBufferResult::Ok
                 : FormatBufferResult::CopyFailed;
    }
    default: {
      // v14 = 1; if (unit is 12 or 13
      //            || (!a5 && treatment[+40] >= 0
      //                && (legacy type == unit || legacy 0 && unit 9)))
      //   v14 = 0;
      bool append_unit = true;
      if (value.unit_type == 12 || value.unit_type == 13) {
        append_unit = false;
      } else if (!keep_unit && (treatment.flags40 & 0x80u) == 0) {
        UnitValueStorage legacy;
        legacy.is_float = value.is_float;
        set_legacy_shifted_and_masked_value(treatment.legacy_value, &legacy);
        if (static_cast<int>(value.unit_type) ==
                static_cast<int>(legacy.unit_type) ||
            (legacy.unit_type == 0 && value.unit_type == 9)) {
          append_unit = false;
        }
      }
      const CssUnitInfo* const unit = css_unit_by_type(value.unit_type);
      if (unit == nullptr) return FormatBufferResult::CopyFailed;
      if (value.is_float) {
        // if (unit != 0) GetFloatValueInternal(this);
        const float internal = get_float_value_internal(value);
        return format_float_number(buffer, capacity, internal, unit->scale,
                                   unit->decimals, unit->name, append_unit) == 0
                   ? FormatBufferResult::Ok
                   : FormatBufferResult::CopyFailed;
      }
      char16_t text[16] = {};
      decimal_text(rounded, text);
      return format_shifted_number(buffer, capacity, text, unit->decimals,
                                   unit->name, append_unit) == 0
                 ? FormatBufferResult::Ok
                 : FormatBufferResult::CopyFailed;
    }
  }
}

FormatBufferResult format_cstr_append(
    CStrModel* out, const UnitValueStorage& value,
    const CssParseTreatment& treatment, const EnumEntry* enum_entries,
    std::size_t enum_count, bool keep_unit,
    const CssCalcHolderModel* calc_holder) {
  // FormatCStrAppend (0x18005E29C):
  //   hr = FormatBuffer(buf, 0x80, treatment, a4);
  //   if (hr < 0) InduceHRESULTAbandonment(hr);
  //   CStr::Append(a2, buf);
  char16_t buffer[128] = {};
  const FormatBufferResult result =
      format_buffer(buffer, 128, value, treatment, enum_entries, enum_count,
                    keep_unit, calc_holder);
  if (result != FormatBufferResult::Ok) return result;
  out->Append(buffer);
  return FormatBufferResult::Ok;
}

FormatBufferResult format_cbuffer_append(
    CBufferModel* out, const UnitValueStorage& value,
    const CssParseTreatment& treatment, const EnumEntry* enum_entries,
    std::size_t enum_count, const CssCalcHolderModel* calc_holder) {
  // FormatCBufferAppend (0x18080412C), from the assembly:
  //   hr = FormatBuffer(this, buf, 0x80, treatment, true);
  //   if (hr < 0) InduceHRESULTAbandonment(hr);
  //   CBuffer::Append(a2, buf);
  char16_t buffer[128] = {};
  const FormatBufferResult result =
      format_buffer(buffer, 128, value, treatment, enum_entries, enum_count,
                    true, calc_holder);
  if (result != FormatBufferResult::Ok) return result;
  out->Append(buffer);
  return FormatBufferResult::Ok;
}

FormatBufferResult format_cbuffered_str_append(
    BufferedStrModel* out, const UnitValueStorage& value,
    const EnumEntry* enum_entries, std::size_t enum_count,
    const CssCalcHolderModel* calc_holder) {
  // FormatCBufferedStrAppend (0x1802F8BE0):
  //   rc = FormatBuffer(this, buf, 0x80, &Unset, true);
  //   if (rc < 0) InduceHRESULTAbandonment(rc);
  //   QuickAppend(a2, buf, wcslen(buf));
  char16_t buffer[128] = {};
  const CssParseTreatment treatment;
  const FormatBufferResult result =
      format_buffer(buffer, 128, value, treatment, enum_entries, enum_count,
                    true, calc_holder);
  if (result != FormatBufferResult::Ok) return result;
  quick_append(out, buffer, std::char_traits<char16_t>::length(buffer));
  return FormatBufferResult::Ok;
}

bool format_bstr(const UnitValueStorage& value,
                 const CssParseTreatment& treatment,
                 const EnumEntry* enum_entries, std::size_t enum_count,
                 bool keep_unit, const CssCalcHolderModel* calc_holder,
                 std::u16string* out) {
  // FormatBSTR (0x1808040BC), from the assembly:
  //   char16_t buf[128];
  //   hr = FormatBuffer(this, buf, 0x80, treatment, keep_unit);
  //   if (hr < 0) InduceHRESULTAbandonment(hr);
  //   bstr = SysAllocString(buf);            // OLEAUT32 ordinal 2
  //   return Abandonment::CheckAllocationUntyped(bstr);
  char16_t buffer[128] = {};
  const FormatBufferResult result =
      format_buffer(buffer, 128, value, treatment, enum_entries, enum_count,
                    keep_unit, calc_holder);
  if (result != FormatBufferResult::Ok) return false;
  *out = std::u16string(buffer);
  return true;
}

int get_precision_type(const TransitionDescriptorView& descriptor) {
  // GetPrecisionType (0x1801551F8):
  //   holder = *(this);
  //   prop = holder[8];
  //   if (!prop) return 0;
  //   return (prop[0x2C] >> 5) & 1;
  const TransitionValueHolderView* holder = descriptor.field_0;
  if (holder == nullptr) return 0;
  const TransitionPropertyView* prop = holder->field_8;
  if (prop == nullptr) return 0;
  return (static_cast<unsigned>(prop->field_2c) >> 5) & 1u;
}

namespace {
// SParseAndFormatTreatment statics, decoded from their startup initializers:
// +8 is INT_MAX and +16 INT_MIN in all three; +24 and +32 are zero.
CssParseTreatment number_percentage_stylesheet() {  // 0x181702668
  CssParseTreatment t;
  t.field16 = std::numeric_limits<int>::min();
  t.flags40 = 3;
  t.flags41 = 0x0E;
  return t;
}
CssParseTreatment number_stylesheet() {  // 0x181702698
  CssParseTreatment t;
  t.field16 = std::numeric_limits<int>::min();
  t.flags40 = 3;
  t.flags41 = 0x0D;  // bit 0: a value with a unit is rejected
  return t;
}
CssParseTreatment percentage_stylesheet() {  // 0x1817026C8
  CssParseTreatment t;
  t.field16 = std::numeric_limits<int>::min();
  t.flags41 = 0x06;
  return t;
}
}  // namespace

bool try_consume_color_function(CssTokenStreamModel* stream, int flags,
                                CColorValue* out) {
  // TryConsumeColorFunction (0x18036A3F0):
  //   name = current; type = rgb 16 / rgba 17 / hsl 18 / hsla 19, or return;
  //   stream.Skip();
  //   hsl/hsla: hue with NumberStylesheet; then sat and light with
  //     PercentageStylesheet whose +42 has bit 2 set; GetRGBFromHSL.
  //   rgb/rgba: three channels with NumberPercentageStylesheet, then
  //     NumberStylesheet (or the percentage one) depending on the first
  //     value's unit; UnitValueToRgb each.
  //   pack r | g << 8 | b << 16 | type << 24;
  //   rgba/hsla: comma, alpha with NumberStylesheet whose +40 has bit 3 set,
  //     clamped to [0, 1].
  //   skip whitespace; require ')'.
  const CssToken* const token = stream->current();
  if (token == nullptr) return false;
  int type = 0;
  if (token->is_string_equal_to(u"rgb")) type = 16;
  else if (token->is_string_equal_to(u"rgba")) type = 17;
  else if (token->is_string_equal_to(u"hsl")) type = 18;
  else if (token->is_string_equal_to(u"hsla")) type = 19;
  else return false;
  stream->advance();  // vtable+8

  u16string buffer;
  UnitValueStorage value;
  unsigned char red = 0;
  unsigned char green = 0;
  unsigned char blue = 0;
  const CssParseTreatment number = number_stylesheet();
  const CssParseTreatment percentage = percentage_stylesheet();
  const CssParseTreatment number_percentage = number_percentage_stylesheet();
  const auto consume = [&](const CssParseTreatment& t) {
    return try_consume_unit_value_or_reducible_function(
               stream, &buffer, t, flags, &value, u"") ==
           UnitValueConsumeResult::Consumed;
  };

  if (type >= 18) {  // hsl / hsla
    if (!consume(number)) return false;
    int hue = get_unscaled_unit_value(value) % 360;
    if (hue < 0) hue += 360;
    if (!try_consume_comma_separator(stream)) return false;
    CssParseTreatment saturated = percentage;
    saturated.flags42 |= 4;
    buffer.clear();
    if (!consume(saturated)) return false;
    const int saturation = unit_value_to_hsl_percent(value);
    if (!try_consume_comma_separator(stream)) return false;
    buffer.clear();
    if (!consume(saturated)) return false;
    const int lightness = unit_value_to_hsl_percent(value);
    unsigned char r = 0;
    unsigned char g = 0;
    unsigned char b = 0;
    get_rgb_from_hsl(hue, saturation, lightness, &r, &g, &b);
    red = r;
    green = g;
    blue = b;
  } else {  // rgb / rgba
    if (!consume(number_percentage)) return false;
    unsigned char channel = 0;
    if (!unit_value_to_rgb(value, &channel)) return false;
    red = channel;
    CssParseTreatment rest = number;
    if (value.unit_type != 12 && value.unit_type != 13) {
      rest = percentage;
      rest.flags42 |= 4;
    }
    if (!try_consume_comma_separator(stream)) return false;
    buffer.clear();
    if (!consume(rest)) return false;
    if (!unit_value_to_rgb(value, &channel)) return false;
    green = channel;
    if (!try_consume_comma_separator(stream)) return false;
    buffer.clear();
    if (!consume(rest)) return false;
    if (!unit_value_to_rgb(value, &channel)) return false;
    blue = channel;
  }
  out->set_raw_data(static_cast<std::uint32_t>(red) |
                    (static_cast<std::uint32_t>(green) << 8) |
                    (static_cast<std::uint32_t>(blue) << 16) |
                    (static_cast<std::uint32_t>(type) << 24));
  if (type == 17 || type == 19) {
    if (!try_consume_comma_separator(stream)) return false;
    CssParseTreatment alpha = number;
    alpha.flags40 |= 8;
    buffer.clear();
    if (!consume(alpha)) return false;
    float f = value.unit_type != 0 ? get_float_value_internal(value)
                                  : std::numeric_limits<float>::quiet_NaN();
    if (f <= 0.0f) {
      f = 0.0f;
    } else if (f >= 1.0f) {
      f = 1.0f;
    }
    out->set_alpha(f);
  }
  if (stream->current_type() == CssTokenType::Whitespace) stream->advance();
  if (stream->current_type() != CssTokenType::RParen) return false;
  stream->advance();
  return true;
}

ColorValueResult try_consume_color_value(CssTokenStreamModel* stream,
                                         int flags, CColorValue* out) {
  // TryConsumeColorValue (0x18043B5DC):
  //   v6 = current token;
  //   if (*v6 == 1) return TryConsumeColorText(...);
  //   if (*v6 == 2 || *v6 == 38) { if (!(flags & 1)) return false; ...text... }
  //   if (*v6 == 24 || *v6 == 57) return TryConsumeColorText(...);
  //   if (*v6 == 42) return TryConsumeColorFunction(...);
  //   return false;
  const CssToken* const token = stream->current();
  const int kind = token != nullptr ? static_cast<int>(token->type) : 0;
  const auto consume_text = [&](int token_kind) {
    bool consumed = false;
    try_consume_color_text(token_kind, token != nullptr && !token->string.empty(),
                           token != nullptr ? token->string : u"", flags, out,
                           &consumed);
    if (!consumed) return ColorValueResult::Rejected;
    stream->advance();  // the DLL's TryConsumeColorText consumes the token
    return ColorValueResult::Consumed;
  };
  switch (kind) {
    case 1:
    case 24:
    case 57:
      return consume_text(kind);
    case 2:
    case 38: {
      if ((flags & 1) == 0) return ColorValueResult::Rejected;
      // The token's full decoded text: the numeric text plus '%' or the unit.
      u16string text = token != nullptr ? token->number_text : u16string();
      if (kind == 38 && token != nullptr) text.append(token->string);
      bool consumed = false;
      try_consume_color_text(kind, false, text, flags, out, &consumed);
      if (!consumed) return ColorValueResult::Rejected;
      stream->advance();
      return ColorValueResult::Consumed;
    }
    case 42:
      return try_consume_color_function(stream, flags, out)
                 ? ColorValueResult::Consumed
                 : ColorValueResult::Rejected;
    default:
      return ColorValueResult::Rejected;
  }
}

UnitValueConsumeResult try_consume_unit_value_or_reducible_function(
    CssTokenStreamModel* stream, u16string* buffer,
    const CssParseTreatment& treatment, int flags, UnitValueStorage* value,
    u16string_view source) {
  // TryConsumeUnitValueOrReducibleFunction (0x18036A8B0):
  //   type = current type;
  //   if (type == 2 || type == 37) {
  //     text/len = token.string;
  //     if (treatment[40] & 8) value->is_float = 1;
  //     if (treatment[42] & 1) skip leading IsCharSpaceW (bounded by len);
  //     if (len && first is digit/sign/'*') {
  //       if (NumberFromString(value, text, len, treatment) == 0) {
  //         advance; return true; }
  //       return false;
  //     }
  //     if (treatment->enum_desc
  //         && EnumFromString(desc, text, len, &v, treatment[40] & 4) == 0) {
  //       SetValue(value, v, 15); advance; return true; }
  //     return false;
  //   }
  //   if (type == 42) return TryConsumeReducibleFunctionValue(...);
  //   return TryConsumeTypedValue<CUnitValue>(...);
  const CssToken* const token = stream->current();
  const int type = token != nullptr ? static_cast<int>(token->type) : 0;
  if (type == 2 || type == 37) {
    // The DLL reads the token's full decoded string, which for a percentage or
    // dimension includes the unit; the port keeps the parts separately.
    u16string text_storage = token->number_text;
    if (type == 37) {
      text_storage.push_back(u'%');
    } else if (type == 38) {
      text_storage.append(token->string);
    }
    if (text_storage.empty()) text_storage = token->string;
    u16string_view text = text_storage;
    if ((treatment.flags40 & 8) != 0) value->is_float = true;
    if ((treatment.flags42 & 1) != 0) {
      std::size_t start = 0;
      while (start < text.size() && css_is_space_w(text[start])) ++start;
      text = text.substr(start);
    }
    if (!text.empty()) {
      const unsigned int c = static_cast<unsigned int>(text[0]);
      if (c - 48u <= 9u || c - 45u <= 1u || c - 42u <= 1u) {
        if (number_from_string(value, text, treatment) == 0) {
          stream->advance();
          return UnitValueConsumeResult::Consumed;
        }
        return UnitValueConsumeResult::Rejected;
      }
    }
    int parsed = 0;
    if (treatment.enum_desc != nullptr &&
        enum_from_string(*treatment.enum_desc, text, &parsed,
                         (treatment.flags40 & 4) != 0) == 0) {
      set_unit_value(value, parsed, 15);
      stream->advance();
      return UnitValueConsumeResult::Consumed;
    }
    return UnitValueConsumeResult::Rejected;
  }
  if (type == 42) {
    if (try_consume_reducible_function_value(stream, buffer, treatment, value,
                                            source)) {
      return UnitValueConsumeResult::Consumed;
    }
    return UnitValueConsumeResult::Rejected;
  }
  return try_consume_typed_unit_value(stream, buffer, treatment, flags, value,
                                     source)
             ? UnitValueConsumeResult::Consumed
             : UnitValueConsumeResult::Rejected;
}

bool try_consume_typed_unit_value(CssTokenStreamModel* stream,
                                  u16string* buffer,
                                  const CssParseTreatment& treatment,
                                  int flags, UnitValueStorage* value,
                                  u16string_view source) {
  // TryConsumeTypedValue<CUnitValue> (0x1802D6554):
  //   if (buffer.length == 0 && !CollectOneComponentIntoBuffer(stream, buffer))
  //     return false;
  //   t = *treatment;
  //   if (flags & 1) t[+41] |= 0x80;
  //   text = buffer.text ? buffer.text : L"";
  //   return FromString(value, text, buffer.length, &t) == 0;
  if (buffer->empty() &&
      !collect_one_component_into_buffer(stream, buffer, source)) {
    return false;
  }
  CssParseTreatment t = treatment;
  if ((flags & 1) != 0) t.flags41 |= 0x80;
  const FromStringResult result =
      from_string(value, u16string_view(*buffer), t, t.enum_desc);
  return result == FromStringResult::Ok;
}

ColorValueResult parse_color_value(CssTokenStreamModel* stream, int flags,
                                   CColorValue* out) {
  // ParseColorValue (0x1800E7044):
  //   reader.Initialize(span);
  //   while (stream.NextToken() == 41) ;
  //   return TryConsumeColorValue(stream, flags, color);
  while (!stream->at_end() &&
         stream->current_type() == CssTokenType::Whitespace) {
    stream->advance();
  }
  return try_consume_color_value(stream, flags, out);
}

bool collect_one_component_into_buffer(CssTokenStreamModel* stream,
                                       u16string* buffer,
                                       u16string_view source) {
  // CollectOneComponentIntoBuffer (0x180369470):
  //   appended = true; depth = 0;
  //   type = stream.current_type();
  //   buffer->clear();
  //   if (type <= 0x26 && bit_test(0x6000000036, type)) {
  //     if (type - 4 <= 1) { flag = true;
  //       if (type == 4) AppendToken(current);
  //       type = stream.advance_and_type(); }
  //     numeric = (type - 37 <= 1) || type == 2;
  //     if (flag && !numeric) goto fail;
  //     AppendToken(current);
  //   } else switch (type) {
  //     case 24: case 57: append '#'; append StringSpan(current); break;
  //     case 39: append "url("; append StringSpan(current); append ')'; break;
  //     case 42:
  //       do {
  //         if (stream.at_end()) break;
  //         tok = stream.current();
  //         if (tok->type == 41) { space = true; stream.skip(); }
  //         else {
  //           if (space) { append ' '; space = false; }
  //           appended = AppendToken(tok);
  //           if (tok->type == 42 || tok->type == 17) ++depth;
  //           else if (tok->type == 18 && --depth == 0) goto done;
  //           stream.advance();
  //         }
  //       } while (appended);
  //       if (depth != 0) goto fail;
  //       break;
  //     default: goto fail;
  //   }
  // done:
  //   if (!stream.at_end()) stream.advance();
  //   return true;
  // fail:
  //   buffer->clear(); return false;
  const auto append_current = [&]() {
    const CssToken* const token = stream->current();
    if (token == nullptr) return false;
    const std::optional<u16string> text = append_token_to_buffer(*token, source);
    if (text.has_value()) buffer->append(*text);
    return true;
  };
  bool appended = true;
  int depth = 0;
  unsigned int type = static_cast<unsigned int>(stream->current_type());
  buffer->clear();
  const bool in_mask = type <= 0x26u && ((0x6000000036ull >> type) & 1u) != 0;
  if (in_mask) {
    bool flag = false;
    if (type - 4u <= 1u) {
      flag = true;
      if (type == 4u) append_current();
      type = static_cast<unsigned int>(stream->advance_and_type());
    }
    const bool numeric = type - 37u <= 1u || type == 2u;
    if (flag && !numeric) {
      buffer->clear();
      return false;
    }
    append_current();
  } else {
    switch (type) {
      case 24:
      case 57:
        buffer->push_back(u'#');
        if (stream->current() != nullptr) {
          buffer->append(string_span(*stream->current(), source));
        }
        break;
      case 39:
        buffer->append(u"url(");
        if (stream->current() != nullptr) {
          buffer->append(string_span(*stream->current(), source));
        }
        buffer->push_back(u')');
        break;
      case 42: {
        bool space = false;
        do {
          if (stream->at_end()) break;
          const CssToken* const token = stream->current();
          if (token->type == CssTokenType::Whitespace) {
            space = true;
            stream->advance();
          } else {
            if (space) {
              buffer->push_back(u' ');
              space = false;
            }
            const std::optional<u16string> text =
                append_token_to_buffer(*token, source);
            appended = text.has_value();
            if (appended) buffer->append(*text);
            const unsigned int token_type = static_cast<unsigned int>(token->type);
            if (token_type == 42u || token_type == 17u) {
              ++depth;
            } else if (token_type == 18u && --depth == 0) {
              if (!stream->at_end()) stream->advance();
              return true;
            }
            stream->advance();
          }
        } while (appended);
        if (depth != 0) {
          buffer->clear();
          return false;
        }
        break;
      }
      default:
        buffer->clear();
        return false;
    }
  }
  if (!stream->at_end()) stream->advance();
  return true;
}

bool try_consume_comma_separator(CssTokenStreamModel* stream) {
  // TryConsumeCommaSeparator (0x180369070):
  //   if (current->type == 41) advance();
  //   if (current->type != 7) return false;
  //   advance(); return true;
  if (stream->current_type() == CssTokenType::Whitespace) stream->advance();
  if (stream->current_type() != CssTokenType::Comma) return false;
  stream->advance();
  return true;
}

void CssTokenStreamModel::buffer_value_tokens(CssTokenizer* tokenizer,
                                            CssTokenType initial_type) {
  // BufferValueTokens (0x18036DF20):
  //   free the old tokens; reset the size;
  //   ensure room for 3;
  //   depth = tokenizer[+132]; NextToken();
  //   while (1) {
  //     type = tokenizer[+48];
  //     if (type == 22) break;
  //     if (type == 8) { if (tokenizer[+132] == depth) break; }
  //     else if (type == 25
  //              || (type == initial_type && tokenizer[+132] == depth - 1))
  //       break;
  //     if (type == 42 && IsStringEqualTo(token, L"var")) stream[+40] = 1;
  //     append a copy of the token; NextToken();
  //   }
  //   append a zeroed EndOfFile token.
  tokens_.clear();
  index_ = 0;
  state_ = 0;
  saw_var_ = false;
  const int depth = static_cast<int>(tokenizer->token_stack().size());
  tokenizer->next_token();
  for (;;) {
    const CssToken& token = tokenizer->current_token();
    const CssTokenType type = token.type;
    if (type == CssTokenType::EndOfFile) break;
    const int current_depth = static_cast<int>(tokenizer->token_stack().size());
    if (type == CssTokenType::Semicolon) {
      if (current_depth == depth) break;
    } else if (type == CssTokenType::Bang ||
               (type == initial_type && current_depth == depth - 1)) {
      break;
    }
    if (type == CssTokenType::Function && token.is_string_equal_to(u"var")) {
      saw_var_ = true;
    }
    CssToken copy;
    copy.copy_from(token);
    tokens_.push_back(copy);
    tokenizer->next_token();
  }
  CssToken eof;
  eof.type = CssTokenType::EndOfFile;
  tokens_.push_back(eof);
}

bool initialize_string_reader(CssTokenStreamModel* stream,
                              std::u16string_view text) {
  // Initialize (0x18042E68C):
  //   len = wcslen(text);
  //   CssTokenizer::Init(this + 80, text, len);
  //   CssValueTokenStream::Init(this, this + 80);
  //   return this[+128] == 22;    // the tokenizer's current token type
  // The buffer ends with an EndOfFile token, so the check is true.
  CssTokenizer tokenizer;
  stream->assign(tokenizer.tokenize(text));
  return stream->last_type() == CssTokenType::EndOfFile;
}

namespace {

// A 128-bit value: two 64-bit lanes, lane 0 low (the SSE2 register order).
using Vec128 = std::array<std::uint64_t, 2>;

// The seeds at 0x1814F9540 and 0x1814F9550 (read from .rdata).
constexpr Vec128 kEHashSeedA = {0x9E3779B97F4A7C15ull, 0xF39CC0605CEDC834ull};
constexpr Vec128 kEHashSeedB = {0x1082276BF3A27251ull, 0xF86C6A11D0C18E95ull};

Vec128 v_load(const unsigned char* data) {
  Vec128 value{};
  std::memcpy(&value[0], data, 8);
  std::memcpy(&value[1], data + 8, 8);
  return value;
}

Vec128 v_add64(Vec128 a, Vec128 b) { return {a[0] + b[0], a[1] + b[1]}; }
Vec128 v_xor(Vec128 a, Vec128 b) { return {a[0] ^ b[0], a[1] ^ b[1]}; }
Vec128 v_slli64(Vec128 a, int shift) {
  return {a[0] << shift, a[1] << shift};
}
Vec128 v_srli64(Vec128 a, int shift) {
  return {a[0] >> shift, a[1] >> shift};
}

unsigned char v_byte(Vec128 a, int index) {
  return static_cast<unsigned char>((a[index / 8] >> (8 * (index % 8))) & 0xFFu);
}

Vec128 v_from_bytes(const std::array<unsigned char, 16>& bytes) {
  Vec128 value{};
  for (int i = 0; i < 16; ++i) {
    value[i / 8] |= static_cast<std::uint64_t>(bytes[i]) << (8 * (i % 8));
  }
  return value;
}

// _mm_unpacklo_epi8(a, b): byte 2k from a, byte 2k+1 from b, k = 0..7.
Vec128 v_unpacklo_epi8(Vec128 a, Vec128 b) {
  std::array<unsigned char, 16> bytes{};
  for (int k = 0; k < 8; ++k) {
    bytes[2 * k] = v_byte(a, k);
    bytes[2 * k + 1] = v_byte(b, k);
  }
  return v_from_bytes(bytes);
}

// _mm_unpackhi_epi8(a, b): the same with the high eight bytes of each.
Vec128 v_unpackhi_epi8(Vec128 a, Vec128 b) {
  std::array<unsigned char, 16> bytes{};
  for (int k = 0; k < 8; ++k) {
    bytes[2 * k] = v_byte(a, 8 + k);
    bytes[2 * k + 1] = v_byte(b, 8 + k);
  }
  return v_from_bytes(bytes);
}

// _mm_unpackhi_epi64(a, b): lane 0 = a lane 1, lane 1 = b lane 1.
Vec128 v_unpackhi_epi64(Vec128 a, Vec128 b) { return {a[1], b[1]}; }

// _mm_srli_si128(a, 4): bytes shifted toward index 0, zero filled.
Vec128 v_srli_si128(Vec128 a, int bytes) {
  std::array<unsigned char, 16> out{};
  for (int i = 0; i + bytes < 16; ++i) out[i] = v_byte(a, i + bytes);
  return v_from_bytes(out);
}

}  // namespace

unsigned int ehash_sse2(const unsigned char* data, std::size_t length) {
  // EHash_SSE2 (0x1804FA980): the SSE2 loop for 32+ bytes (each 32-byte block
  // updates two 128-bit accumulators), then a final avalanche; otherwise the
  // scalar loop h = ((1025 * (h + byte)) >> 6) ^ (1025 * (h + byte)).
  if (length >= 0x20) {
    Vec128 v9 = kEHashSeedA;
    Vec128 v10 = kEHashSeedB;
    std::size_t offset = 0;
    while (true) {
      do {
        const std::size_t v11 = offset;
        const std::size_t v12 = offset + 16;
        offset += 32;
        const Vec128 v13 = v_add64(v_load(data + v11), v9);
        const Vec128 v14 = v_add64(v_load(data + v12), v10);
        const Vec128 v15 = v_unpacklo_epi8(v13, v14);
        const Vec128 v16 = v_unpackhi_epi8(v14, v13);
        const Vec128 v17 = v_add64(v_slli64(v15, 0x13), v15);
        const Vec128 v18 = v_add64(v_slli64(v16, 0x14), v16);
        const Vec128 v19 = v_unpacklo_epi8(v17, v18);
        const Vec128 v20 = v_unpackhi_epi8(v18, v17);
        v9 = v_xor(v_srli64(v19, 0x0B), v20);
        v10 = v_xor(v_srli64(v20, 0x0C), v19);
      } while (offset + 32 <= length);
      if (offset == length) break;
      offset = length - 32;  // the overlapping final window
    }
    const Vec128 v21 = v_xor(v10, v9);
    const Vec128 v22 = v_xor(v_slli64(v21, 3), v21);
    const Vec128 v23 = v_add64(v_srli64(v22, 5), v22);
    const Vec128 v24 = v_xor(v_slli64(v23, 4), v23);
    const Vec128 v25 = v_add64(v_srli64(v24, 0x11), v24);
    const Vec128 v26 = v_xor(v_slli64(v25, 0x19), v25);
    const Vec128 v27 = v_add64(v_srli64(v26, 6), v26);
    const Vec128 v28 = v_add64(v_srli64(v27, 0x21), v27);
    const Vec128 v29 = v_xor(v_slli64(v28, 0x2D), v28);
    const Vec128 v30 = v_add64(v_srli64(v29, 0x0A), v29);
    const Vec128 v31 = v_xor(v_unpackhi_epi64(v30, v30), v30);
    const Vec128 result = v_xor(v_srli_si128(v31, 4), v31);
    return static_cast<unsigned int>(result[0] & 0xFFFFFFFFu);
  }
  unsigned int v5 = 0x9E3779B9u;  // -1640531527
  for (std::size_t i = 0; i < length; ++i) {
    const unsigned int v7 = 1025u * (v5 + data[i]);
    v5 = (v7 >> 6) ^ v7;
  }
  const unsigned int nine = 9u * v5;
  return 32769u * (nine ^ (nine >> 11));
}

unsigned int compute_crc(
    const unsigned char* object, std::size_t size,
    const char16_t* background_string, const unsigned int* transform_crc,
    const char16_t* string_738, const char16_t* string_740,
    const std::function<char16_t(char16_t)>& char_upper_w) {
  // ComputeCrc (0x180439840):
  //   v3 = EHash(this, 0x6A0) ^ EHash(this + 0x748, 0x128);
  //   if (this[+0x6A0]) v3 ^= (u16)fold ^ HIWORD(fold);   // XOR of the units
  //   if (this[+0x870]) v3 ^= CTransformList::ComputeCrc(...);
  //   if (this[+0x738]) v3 ^= h7((v << 7) ^ (v >> 9) ^ CharUpperW(c));
  //   if (this[+0x740]) v3 ^= h7((v >> 9) ^ CharUpperW(c) ^ (v << 7));
  //   return v3 & 0x3FFFFFFF;
  (void)size;  // the span is part of the caller's contract
  unsigned int v3 = ehash_sse2(object, 0x6A0u);
  v3 ^= ehash_sse2(object + 0x748, 0x128u);
  if (background_string != nullptr) {
    unsigned int v19 = 0;
    for (const char16_t* p = background_string; *p != 0; ++p) v19 ^= *p;
    v3 ^= static_cast<unsigned short>(v19) ^
          static_cast<unsigned short>(v19 >> 16);
  }
  if (transform_crc != nullptr) v3 ^= *transform_crc;
  if (string_738 != nullptr) {
    unsigned short v14 = 0;
    for (const char16_t* p = string_738; *p != 0; ++p) {
      const unsigned short v17 =
          static_cast<unsigned short>(char_upper_w(*p));
      v14 = static_cast<unsigned short>((v14 << 7) ^ (v14 >> 9) ^ v17);
    }
    v3 ^= v14;
  }
  if (string_740 != nullptr) {
    unsigned short v4 = 0;
    for (const char16_t* p = string_740; *p != 0; ++p) {
      const unsigned short v12 =
          static_cast<unsigned short>(char_upper_w(*p));
      v4 = static_cast<unsigned short>((v4 >> 9) ^ v12 ^ (v4 << 7));
    }
    v3 ^= v4;
  }
  return v3 & 0x3FFFFFFFu;
}

unsigned int transform_list_compute_crc(const TransformListView& list) {
  // ComputeCrc (0x180157D28):
  //   v = 0;
  //   for (i = 0; i < this[+0x10]; ++i)
  //     v ^= EHash_SSE2(entry[i]->bytes, entry[i]->Size());
  unsigned int v = 0;
  for (const TransformListEntryView& entry : list.entries) {
    v ^= ehash_sse2(entry.data, entry.size);
  }
  return v;
}

}  // namespace edgehtml
