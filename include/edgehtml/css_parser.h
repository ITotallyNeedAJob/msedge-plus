// SPDX-License-Identifier: MIT
//
// Portable CSS selector, declaration and stylesheet parser built on top of
// the reconstructed CssTokenizer. Covers the selector grammar used by
// EdgeHTML's CSS engine (type/universal, class, id, attribute selectors,
// structural and functional pseudo-classes, pseudo-elements, combinators),
// declaration blocks with !important, and stylesheet/at-rule structure.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <memory>
#include <string>
#include <vector>

#include "edgehtml/color_value.h"
#include "edgehtml/css_tokenizer.h"
#include "edgehtml/types.h"

namespace edgehtml {

class Node;

enum class SelectorCombinator {
  None,
  Descendant,        // whitespace
  Child,             // >
  AdjacentSibling,   // +
  GeneralSibling,    // ~
};

enum class AttributeOperator {
  Exists,
  Equals,        // =
  Includes,      // ~=
  DashMatch,     // |=
  Prefix,        // ^=
  Suffix,        // $=
  Substring,     // *=
};

struct Specificity {
  int ids = 0;
  int classes = 0;  // classes, attributes, pseudo-classes
  int types = 0;    // type selectors, pseudo-elements

  friend bool operator==(const Specificity& a, const Specificity& b) {
    return a.ids == b.ids && a.classes == b.classes && a.types == b.types;
  }
  friend bool operator!=(const Specificity& a, const Specificity& b) {
    return !(a == b);
  }
  friend bool operator<(const Specificity& a, const Specificity& b) {
    if (a.ids != b.ids) return a.ids < b.ids;
    if (a.classes != b.classes) return a.classes < b.classes;
    return a.types < b.types;
  }
  friend bool operator>(const Specificity& a, const Specificity& b) {
    return b < a;
  }
  friend bool operator<=(const Specificity& a, const Specificity& b) {
    return !(b < a);
  }
  friend bool operator>=(const Specificity& a, const Specificity& b) {
    return !(a < b);
  }
  u16string to_string() const;
};

enum class PseudoClassKind {
  Root,
  FirstChild,
  LastChild,
  OnlyChild,
  Empty,
  NthChild,
  NthLastChild,
  NthOfType,
  NthLastOfType,
  FirstOfType,
  LastOfType,
  OnlyOfType,
  Not,
  Is,
  Where,
  Has,
  Link,
  Visited,
  Hover,
  Active,
  Focus,
  FocusWithin,
  FocusVisible,
  Target,
  Checked,
  Disabled,
  Enabled,
  AnyLink,
  Lang,
  ReadWrite,
  ReadOnly,
  Required,
  Optional,
  Valid,
  Invalid,
  Unknown,
};

struct SelectorList;

struct PseudoClass {
  PseudoClassKind kind = PseudoClassKind::Unknown;
  u16string name;      // lowercased pseudo-class name as written
  u16string argument;  // raw argument text (lang, unknown)
  int nth_a = 0;       // :nth-*(an+b)
  int nth_b = 0;
  std::shared_ptr<SelectorList> selectors;  // :not / :is / :where / :has
};

struct AttributeSelector {
  u16string name;
  AttributeOperator op = AttributeOperator::Exists;
  u16string value;
  bool case_insensitive = false;
  // Attribute namespace: 0 = none, 1 = any (*|), 2 = no namespace (|),
  // 3 = a specific prefix (ns|).
  int namespace_kind = 0;
  u16string namespace_prefix;
  // Resolved namespace URI when a @namespace context declared the prefix.
  u16string namespace_uri;
};

// Namespace declarations from @namespace rules (CSS Namespaces).
struct NamespaceContext {
  u16string default_uri;
  std::vector<std::pair<u16string, u16string>> prefixes;  // prefix -> URI

  const u16string* lookup(const u16string& prefix) const {
    for (const auto& entry : prefixes) {
      if (entry.first == prefix) return &entry.second;
    }
    return nullptr;
  }
};

struct CompoundSelector {
  bool has_type = false;
  u16string type_name;  // lowercased type selector; empty with has_type=false is universal
  // Namespace component of the type selector: 0 = none written, 1 = any
  // (*|), 2 = no namespace (|), 3 = a specific prefix (ns|). namespace_uri
  // holds the resolved URI (or the default namespace for kind 0).
  int namespace_kind = 0;
  u16string namespace_prefix;
  u16string namespace_uri;
  u16string id;
  std::vector<u16string> classes;
  std::vector<AttributeSelector> attributes;
  std::vector<PseudoClass> pseudo_classes;
  u16string pseudo_element;  // lowercased (before, after, first-line, ...)

  Specificity specificity() const;
  u16string to_string() const;
};

struct SelectorPart {
  CompoundSelector compound;
  // Combinator between the previous part and this part. The first part has
  // SelectorCombinator::None.
  SelectorCombinator combinator = SelectorCombinator::None;
};

struct ComplexSelector {
  // Parts in source order (leftmost first). For `div > p span`, parts are
  // [div(None), p(Child), span(Descendant)].
  std::vector<SelectorPart> parts;

  Specificity specificity() const;
  bool has_pseudo_element() const;
  u16string to_string() const;
};

struct SelectorList {
  std::vector<ComplexSelector> selectors;

  u16string to_string() const;
  bool empty() const { return selectors.empty(); }
};

// ---- Parsing ---------------------------------------------------------------

struct SelectorParseOptions {
  // HandlePseudoSelector (0x18034E2F0) accepts :-xpath-any() only when the
  // parser's legacy XPath flag (this+74) is set.
  bool legacy_xpath_any = false;
};

// Parses a selector list from CSS text. When a namespace context is given,
// @namespace-style prefixes and the default namespace are resolved.
bool parse_selector_list(
    u16string_view text, SelectorList* out,
    const NamespaceContext* namespaces = nullptr,
    const SelectorParseOptions& options = SelectorParseOptions());
bool parse_complex_selector(
    u16string_view text, ComplexSelector* out,
    const NamespaceContext* namespaces = nullptr,
    const SelectorParseOptions& options = SelectorParseOptions());

// Parses a selector list from an existing token slice [begin, end).
bool parse_selector_list_tokens(
    const std::vector<CssToken>& tokens, std::size_t begin, std::size_t end,
    SelectorList* out, const NamespaceContext* namespaces = nullptr,
    const SelectorParseOptions& options = SelectorParseOptions());

// Parses `an+b` / `odd` / `even` syntax.
bool parse_nth_expression(u16string_view text, int* a, int* b);

// ---- Matching --------------------------------------------------------------

bool is_nth_match(int a, int b, int index_one_based);
bool matches_compound(const CompoundSelector& compound, const Node& element);
bool matches_selector(const ComplexSelector& selector, const Node& element);
bool matches_selector_list(const SelectorList& list, const Node& element);
// Matches a selector with a pseudo-element (e.g. "p::before") against an
// element, checking the compound selector and the pseudo-element name.
bool matches_pseudo_element(const ComplexSelector& selector,
                            const Node& element, u16string_view pseudo_name);

// ---- Declarations ----------------------------------------------------------

struct CssDeclaration {
  u16string property;  // lowercased unless custom property (--*)
  std::vector<CssToken> value;  // trimmed value tokens (may include internal whitespace)
  bool important = false;
};

bool parse_declaration_list(const std::vector<CssToken>& tokens,
                            std::size_t begin, std::size_t end,
                            std::vector<CssDeclaration>* out);
std::vector<CssDeclaration> parse_declarations(u16string_view css);

// Reconstructs text from a token slice (whitespace -> single space, strings
// without quotes, identifiers/functions/numbers with their content).
u16string css_tokens_text(const std::vector<CssToken>& tokens,
                          std::size_t begin, std::size_t end);

// ---- Stylesheets -----------------------------------------------------------

struct CssStyleRule {
  SelectorList selectors;
  std::vector<CssDeclaration> declarations;
};

struct CssKeyframeRule {
  // Normalized keyframe selectors: 0.0 = from, 1.0 = to, percentages / 100.
  std::vector<float> selectors;
  std::vector<CssDeclaration> declarations;
};

struct CssAtRule {
  u16string name;  // lowercased, without '@'
  std::vector<CssToken> prelude;
  bool has_block = false;
  std::vector<CssToken> block;          // raw tokens inside { ... }
  std::vector<CssStyleRule> rules;      // nested rules (@media/@supports/...)
  std::vector<CssAtRule> at_rules;      // nested at-rules
  std::vector<CssDeclaration> declarations;  // @font-face/@page/@viewport
  std::vector<CssKeyframeRule> keyframes;    // @keyframes
};

struct CssStylesheet {
  std::vector<CssStyleRule> rules;
  std::vector<CssAtRule> at_rules;
  NamespaceContext namespaces;
};

CssStylesheet parse_stylesheet(u16string_view css);

// Internal CSS property ids that CTemplatePrinter::getPageMargin*Important
// passes to the page-rule lookup (0x180B07B60 bottom, 0x180B07BC0 left,
// 0x180B07C20 right, 0x180B07C80 top; each passes index 0).
constexpr int kPageMarginTopId = static_cast<int>(0x800113ADu);
constexpr int kPageMarginRightId = static_cast<int>(0x800113AEu);
constexpr int kPageMarginBottomId = static_cast<int>(0x800113AFu);
constexpr int kPageMarginLeftId = static_cast<int>(0x800113B0u);

// One margin as returned by IHTMLStyleSheetPagePrivate, the interface
// CTemplatePrinter::GetPageMarginFromRule (0x180B031A4) queries: the value
// text plus the separate !important flag (`short*` out-parameter).
struct PageMargin {
  u16string value;
  bool important = false;
};

// Minimal @page page box. Edge cascades every matching @page rule (including
// :first/:left/:right selectors); this model selects the first top-level
// @page block, a recorded limit.
// CTypedValue::TypeNames (0x1812B1B50): shipped CSS unit table (24-byte
// records: UTF-16 name, UNITVALUETYPE id, storage scale). The "zzz" record
// (type 8) is an internal sentinel for "no unit" and is not exposed.
struct CssUnitInfo {
  const char16_t* name;  // may be null or empty for internal records
  int type;             // UNITVALUETYPE (record index)
  int scale;            // integer storage scale
  float float_scale;    // the same factor as a float
  int decimals;         // fractional digit count (FormatShiftedNumber reads
                        // the high word of record+8, i.e. desc+10)
};
// Exact unit-name lookup (ASCII case-insensitive, as CSS units are). The
// internal "zzz" sentinel is never matched: it is absent from
// SearchOptimizedTypeNames.
const CssUnitInfo* find_css_unit(u16string_view name);
// TypeNames record by UNITVALUETYPE id (0..31), or null when out of range.
const CssUnitInfo* css_unit_by_type(int type);

// CUnitValue::NumberFromString (0x18036C520) digit accumulation. The value is
// kept while below 0x19999999, or equal to it with a digit of at most 5;
// otherwise the overflow flag is set and the value is left unchanged.
bool css_accumulate_digit(unsigned* value, unsigned digit);

// CUnitValue::NumberFromString (0x18036C520), integer path: skips an
// IsCharSpaceW prefix, takes at most one +/- sign, then accumulates digits
// with css_accumulate_digit. A missing digit run or an alphabetic character
// right after the digits rejects the text. Overflow and out-of-range values
// clamp by sign to INT_MIN/INT_MAX (a negative value is accepted down to
// 0x80000000). The fractional-digit rounding path is not ported.
bool css_parse_integer(u16string_view text, int* out);

// GetTruncatedDigits (0x180294EC4): classifies the dropped tail of a number.
// Returns 0 when the text is empty or starts below '5' (no rounding), else
// 1 + min(carry count, 4), where the carry count is the run of leading '9's
// (a leading '8' followed by '5'..'9' counts as one more). The values feed
// NumberFromString's rounding thresholds.
int get_truncated_digits(u16string_view text);

// NumberFromString rounding tail (0x18036CAC1): once the dropped tail is
// classified, the value is rounded away from zero only when the decimal digit
// count of the (already signed) value reaches the class threshold (7/6/5/4
// digits for classes 1..4, always for 5), saturating at INT_MIN/INT_MAX.
// `sign` is 0 (no sign), +1 ('+') or -1 ('-'): the value is increased unless
// the buffer starts with '-'.
int css_round_truncated(int value, int truncated_digits, int sign);

// NumberFromString's exponent adjustment (0x18036C520): with `divide` the
// mantissa is divided by 10 once per exponent digit (stopping at 0);
// otherwise it is multiplied by 10 up to `exponent` times, saturating at
// INT_MAX as soon as the mantissa exceeds 214748364.
int adjust_mantissa(int mantissa, int exponent, bool divide);

// The digit buffer NumberFromString builds before rounding.
struct NumberBuffer {
  std::u16string digits;             // after skipping leading zeros
  std::size_t truncated_digits = 0;  // GetTruncatedDigits class, 0 if none
  int remaining_exponent = 0;        // the exponent not absorbed by the text
};

// NumberFromString's digit-buffer assembly (0x18036C520): the unit name
// starts at `digit_count + unit_length`, plus the positive exponent clamped
// to the text left after it, bounded by `capacity - 1`. The truncated digits
// are classified from that position (0 when it lies outside the text), the
// text is terminated there, a shorter text is zero-padded up to it, and
// leading zeros are skipped (keeping one).
NumberBuffer assemble_number_buffer(std::u16string text,
                                    std::size_t digit_count,
                                    int unit_length, int exponent,
                                    bool neg_exponent, std::size_t capacity);

// NumberFromString's storage gate (0x18036C520): the treatment byte at +41
// can veto storing a non-zero value without a unit (when bit 2 is set, the
// byte is positive and bits 0x19 are clear) unless the byte at +40 has bit 0;
// a treatment byte at +42 with bit 2 set also vetoes a zero value without a
// unit.
bool should_store_number(int treatment_41, int treatment_40,
                         int treatment_42, bool unit_matched, int mantissa);


// CMarkupVersion's mode state, kept as raw bytes with the DLL's offsets:
// +16 inherited mode, +17 inherited flag, +22, +24 quirks mode, +25 finalized,
// +26, +28 quirks emulation, +29 stopped looking for a doctype, +30 parser
// quirks emulation, +40 a word cleared by Reset.
struct MarkupVersionState {
  unsigned char bytes[48] = {};
};

// CMarkupVersion::StopLookingForDoctype (0x1802ED0A0): once (+29 unset),
// marks (+29) and, if not finalized (+25), sets the quirks mode (+24) from
// the layout-emulation decision (passed in).
void stop_looking_for_doctype(MarkupVersionState* state, bool should_use_quirks);

// CMarkupVersion::SetInitialState (0x180568930): if not finalized, sets the
// quirks mode from the decision, then marks (+26).
void set_initial_state(MarkupVersionState* state, bool should_use_quirks);

// CMarkupVersion::Reset (0x180577750): clears the qword at +8, the dword at
// +16, the byte at +22 and the word at +40.
void reset_markup_version(MarkupVersionState* state);

// CMarkupVersion::Finalize (0x18033DC90): if not finalized, sets the quirks
// mode from the decision.
void finalize_markup_version(MarkupVersionState* state, bool should_use_quirks);

// CMarkupVersion::FinalizeQuirksEmulation (0x180561960): the Finalize step,
// then (+28) when quirks mode is set, and marks finalized (+25).
void finalize_quirks_emulation(MarkupVersionState* state,
                               bool should_use_quirks);

// CMarkupVersion::SetParserQuirksEmulation (0x180570790): stores (+30) while
// not finalized.
void set_parser_quirks_emulation(MarkupVersionState* state, unsigned char value);

// CMarkupVersion::InheritModeForCreateMarkup (0x18053FD50): when asked and
// nothing was inherited yet (+17), copies the parent's quirks mode (+24) into
// (+16) and marks (+17). Returns false where the DLL's assertion would fire
// (already inherited).
bool inherit_mode_for_create_markup(MarkupVersionState* state,
                                    const MarkupVersionState& parent,
                                    bool inherit);

// CTemplatePrinter's four page margins, stored in thousandths of an inch (the
// DLL keeps them at dword offsets 5256 left, 5260 top, 5264 right, 5268
// bottom).
struct TemplatePrinterMargins {
  int left = 0;
  int top = 0;
  int right = 0;
  int bottom = 0;
};
enum class MarginSide { Left, Top, Right, Bottom };

// get_marginTop/Bottom/Left/Right (0x180B08210, 0x180B08150, 0x180B08190,
// 0x180B081D0): the stored thousandths / 1000 into `out`; E_POINTER
// (0x80004003) for a null out.
int get_margin(const TemplatePrinterMargins& margins, MarginSide side,
               int* out);

// put_marginTop/Bottom/Left/Right (0x180B08B80, 0x180B08AF0, 0x180B08B20,
// 0x180B08B50): a negative value is E_INVALIDARG (0x80070057), otherwise
// 1000 * value is stored.
int put_margin(TemplatePrinterMargins* margins, MarginSide side, int value);

// CStr: the DLL's heap string. The text pointer is preceded by an 8-byte
// header holding the length in bytes; Set is a no-op when the source is the
// current text with the same length, and Append ignores null or empty text.
// The port keeps the text in a u16string and reproduces the observable
// behavior.
class CStrModel {
 public:
  const char16_t* text() const { return storage_.c_str(); }
  std::size_t length() const { return storage_.size(); }

  // CStr::Set(text, length) (0x180388EE0): replaces the text (no-op for the
  // same pointer and length) and terminates it.
  void Set(const char16_t* source, std::size_t length);

  // CStr::Append(text) (0x18041D440): appends the null-terminated text when
  // it is non-null and non-empty.
  void Append(const char16_t* source);

  // CStr::SetLengthNoAlloc(length) (0x18040CC28): sets the header to twice the
  // length and terminates, without reallocating. The model resizes (it also
  // grows where the DLL would write past the allocation).
  void SetLengthNoAlloc(std::size_t length);

  // CStr::Set(text) (0x18038B3B0): replaces the text with the null-terminated
  // source (empty when null).
  void Set(const char16_t* source);
  // CStr::_Free (0x180389460): releases the text.
  void Free();
  // CStr::Set(const CStr&) (0x180334C10): copies the other's text.
  void Set(const CStrModel& other);
  // CStr::SetBSTR (0x18035F700): takes the BSTR's content.
  void SetBSTR(std::u16string_view source);
  // CStr::Append(text, length) (0x180368C10): appends exactly `length` units.
  void Append(const char16_t* source, std::size_t length);
  // CStr::ReAlloc(size) (0x180368A10): reserves room; the text is unchanged.
  void ReAlloc(std::size_t size);
  // CStr::EqualsMemcmp(other, length) (0x180085664): true when the length
  // matches and the code units equal `other` (a memcmp over 2 * length bytes).
  bool EqualsMemcmp(const char16_t* other, std::size_t length) const;
  // CStr::Compare (0x180333F1C): case-insensitive equality with the
  // NUL-terminated `other` (_tcsicmp(other, text) == 0). Only ASCII is folded.
  bool Compare(const char16_t* other) const;
  // CStr::StringSpan (0x18041B61C): the text pointer and its length, which the
  // DLL reads from the 64-bit header word before the text (header >> 1).
  std::u16string_view StringSpan() const;
  // CStr::ComputeCrc (0x18023E7C4): the fold
  // (v << 7) ^ (v >> 9) ^ CharUpperW(c) over every unit. CharUpperW is a Win32
  // import, passed in.
  unsigned short ComputeCrc(
      const std::function<char16_t(char16_t)>& char_upper_w) const;
  // CStr::CopyToWString (0x180808B04): the text as a std::wstring (an empty
  // default-constructed one when the text is null), modeled as u16string.
  std::u16string CopyToWString() const;
  // CStr::TakeOwnership(other) (0x1802D8174): frees this text and takes the
  // other's, leaving the other empty.
  void TakeOwnership(CStrModel* other);
  // CStr::TrimTrailingWhitespace (0x1803331BC): drops trailing IsCharSpaceW.
  void TrimTrailingWhitespace();
  // CStr::_7ToLower (0x180048AE0): ASCII A-Z become a-z in [start, start+count)
  // when it lies within the text.
  void ToLower(std::size_t start, std::size_t count);

 private:
  std::u16string storage_;
};

// CBuffer, the DLL's growable UTF-16 buffer: the data at +0, the end pointer
// at +8, the capacity at +16 and the length at +24. The heap block is modelled
// by a u16string of `capacity` code units and the logical text is its first
// `length` code units.
class CBufferModel {
 public:
  // Append (0x180368AD0 / 0x18041B59C / 0x1804317F0): grows geometrically when
  // length + size is not below the capacity, then copies and terminates.
  void Append(std::u16string_view text);
  void Append(char16_t c);
  // Set (0x180368E40): grows when size is at least the capacity, then copies.
  void Set(std::u16string_view text);
  // Clear (0x18038E160): empties the text, keeping the block.
  void Clear();
  // Free (0x1804C1B60): releases the block and zeroes the fields.
  void Free();
  // SetInitialSize (0x1805237E0): when larger than the capacity, replaces the
  // block with an empty one of that capacity (the old block is not freed and
  // the length is not reset, as in the DLL).
  void SetInitialSize(std::size_t size);
  // TrimTrailingWhitespace (0x180544FCC): zeroes and drops trailing
  // IsCharSpaceW code units.
  void TrimTrailingWhitespace();
  // _7ToLower (0x18011ED5C): for [start, start+count) within the length,
  // ASCII A-Z become a-z.
  void ToLower(std::size_t start, std::size_t count);
  // TransferFrom (0x180808DDC): frees this block, takes the other's fields
  // and zeroes the other.
  void TransferFrom(CBufferModel* other);
  // AllocBSTR (0x18011C168): a copy of the text, or null when empty.
  std::optional<std::u16string> AllocBSTR() const;

  std::u16string_view text() const {
    return std::u16string_view(data_).substr(0, length_);
  }
  std::size_t length() const { return length_; }
  std::size_t capacity() const { return capacity_; }

 private:
  // GrowBuffer (0x18038A830): capacity += max(capacity / 2, minimum) + 1.
  void GrowBuffer(std::size_t minimum);

  std::u16string data_;
  std::size_t capacity_ = 0;
  std::size_t length_ = 0;
};

// One 24-byte ENUMDESC entry: the name pointer (qword +0) and the value
// (dword +16).
struct EnumEntry {
  const char16_t* name = nullptr;
  int value = 0;
  // The DLL's record also holds the name length between them (+8, value at
  // +16); it is kept last here so existing entry lists stay valid.
  int length = 0;
};

// ENUMDESC::StringPtrFromEnum (0x1803581F0): the name of the first entry
// whose value matches, or null (also for an empty descriptor).
const char16_t* string_ptr_from_enum(const EnumEntry* entries,
                                     std::size_t count, int value);

// ENUMDESC::StringPtrAndLengthFromEnum (0x180225CCC): for the first entry
// whose value matches, stores its name and length. Returns 0, or E_INVALIDARG
// for an empty descriptor or no match (the outputs are then untouched).
int string_ptr_and_length_from_enum(const EnumEntry* entries,
                                    std::size_t count, int value,
                                    const char16_t** out_name,
                                    int* out_length);

// CUnitValue::FormatBuffer (0x180357730), unit 15: the enum string for the
// value, copied into the buffer with its capacity. Returns false when the
// value has no name or the copy fails (the DLL abandons in both cases).
bool format_buffer_enum(char16_t* buffer, std::size_t capacity,
                        const EnumEntry* entries, std::size_t count,
                        int value);

// CssValueParsingHelpers::TryConsumeColorValue (0x18043B5DC), the recovered
// dispatch on the current token kind: ident (1), hash (24) and kind 57 go to
// the text parser, function (42) to the function parser, and number (2) or
// dimension (38) only when flag bit 0 is set; anything else is rejected.
enum class ColorConsumeTarget { Text, Function, Reject };
ColorConsumeTarget try_consume_color_value_target(int token_kind, int flags);

// CssValueParsingHelpers::AppendTokenToBuffer (0x18036D2F0): the text a token
// appends to the value buffer - the decoded string for ident/hash/string/url,
// the numeric text for number/percentage/dimension (plus '%' or the unit),
// the raw source text for the delimiter tokens, brackets and parentheses, and
// '(' after a function name. `source` is the tokenizer input the raw spans
// index into. Returns nullopt for kinds that append nothing.
std::optional<u16string> append_token_to_buffer(const CssToken& token,
                                               u16string_view source);

// A minimal ICssTokenStream over the repo's tokens. The DLL's four vtable
// slots used by CollectOneComponentIntoBuffer are: current token, advance,
// skip and at-end; advance and skip both move the cursor past the current
// token (the distinction is not observable there).
class CssTokenStreamModel {
 public:
  explicit CssTokenStreamModel(std::vector<CssToken> tokens)
      : tokens_(std::move(tokens)) {}
  bool at_end() const { return index_ >= tokens_.size(); }
  const CssToken* current() const {
    return at_end() ? nullptr : &tokens_[index_];
  }
  CssTokenType current_type() const {
    const CssToken* const token = current();
    return token != nullptr ? token->type : CssTokenType::EndOfFile;
  }
  CssTokenType advance_and_type() {
    advance();
    return current_type();
  }
  void advance() {
    if (!at_end()) ++index_;
  }
  // CssValueTokenStream::NextToken (0x18036D200): a state machine over the
  // tokens. State 0 (+36) returns the first token without advancing (or enters
  // state 2 when there is at most one); state 1 advances and enters state 2 at
  // the last token; state 2 keeps returning the last token.
  CssTokenType next_token() {
    if (state_ == 0) {
      state_ = tokens_.size() <= 1 ? 2 : 1;
    } else if (state_ == 1) {
      if (index_ + 1 < tokens_.size()) ++index_;
      if (index_ + 1 >= tokens_.size()) state_ = 2;
    }
    return current_type();
  }
  int next_token_state() const { return state_; }
  // CssValueTokenStream::BufferValueTokens (0x18036DF20): refill the stream
  // from the tokenizer, stopping at EndOfFile, a ';' at the same block depth,
  // '!', or `initial_type` at one less depth, recording a "var" function, and
  // appending an EndOfFile token. The block depth is the tokenizer's token
  // stack size.
  void buffer_value_tokens(CssTokenizer* tokenizer, CssTokenType initial_type);
  bool saw_var_function() const { return saw_var_; }
  // Replaces the tokens (used by the string reader) and reports the last one.
  void assign(std::vector<CssToken> tokens) {
    tokens_ = std::move(tokens);
    index_ = 0;
    state_ = 0;
  }
  CssTokenType last_type() const {
    return tokens_.empty() ? CssTokenType::EndOfFile : tokens_.back().type;
  }
  const std::vector<CssToken>& tokens() const { return tokens_; }

 private:
  std::vector<CssToken> tokens_;
  std::size_t index_ = 0;
  int state_ = 0;  // +36
  bool saw_var_ = false;  // +40
};

// CssValueParsingHelpers::CollectOneComponentIntoBuffer (0x180369470): reads
// one component value into `buffer`. A number/percentage/dimension is
// appended (a leading '-' kept, a leading '+' dropped, and either must be
// followed by a numeric token); a hash gets '#' plus its text, a url becomes
// url(...), and a function collects to its matching ')' with a single space
// after skipped whitespace; anything else clears the buffer and fails. The
// stream is advanced once at the end when not at its end. `source` is the
// tokenizer input the raw token spans index into.
bool collect_one_component_into_buffer(CssTokenStreamModel* stream,
                                       u16string* buffer,
                                       u16string_view source);

// CssValueParsingHelpers::TryConsumeCommaSeparator (0x180369070), decoded
// from the DLL's assembly: skip the current token when it is whitespace, then
// consume and accept a comma.
bool try_consume_comma_separator(CssTokenStreamModel* stream);

// CssValueStringReader::Initialize (0x18042E68C): tokenizes the text into the
// stream. It returns whether the tokenizer's current token is EndOfFile
// (type 22) - after buffering the token vector always ends with EndOfFile, so
// it is true for any text.
bool initialize_string_reader(CssTokenStreamModel* stream,
                              std::u16string_view text);

// CssValueParsingHelpers::TryConsumeColorValue (0x18043B5DC) result. The
// function-token path (TryConsumeColorFunction) and the numeric text mapping
// are not modeled yet and are reported.
enum class ColorValueResult {
  Consumed,  // parsed as a color and the token consumed
  Rejected,  // not a color (the token is left in place)
};
// CssValueParsingHelpers::TryConsumeColorValue (0x18043B5DC): ident, hash and
// hash id go to TryConsumeColorText; number and dimension only with `flags`
// bit 0; function would go to TryConsumeColorFunction. On success the current
// token is consumed. `has_string_data` is the port's stand-in for the DLL's
// token flag (non-empty decoded text).
ColorValueResult try_consume_color_value(CssTokenStreamModel* stream,
                                         int flags, CColorValue* out);

// CssValueParsingHelpers::TryConsumeColorFunction (0x18036A3F0): for an
// rgb/rgba/hsl/hsla function, consume its three channels (hsl through
// GetRGBFromHSL) and, for rgba/hsla, a clamped alpha, then require the closing
// ')'. The treatments are the decoded SParseAndFormatTreatment statics. A
// channel that UnitValueToRgb cannot resolve rejects the function.
bool try_consume_color_function(CssTokenStreamModel* stream, int flags,
                                CColorValue* out);

// CssValueParser (helper) ParseColorValue (0x1800E7044): initializes the
// reader over the text, skips whitespace tokens, then dispatches to
// TryConsumeColorValue.
ColorValueResult parse_color_value(CssTokenStreamModel* stream, int flags,
                                   CColorValue* out);

// CssValueParsingHelpers::TryConsumeColorText (0x18043D860): the text is the
// token's string span when it has string data (with '#' prepended for hash
// (24) and kind 57 tokens), otherwise the token text; the color is parsed
// with ParsingFlags 4 * (bit 0) + 8 and the token is consumed on success.
bool try_consume_color_text(int token_kind, bool has_string_data,
                            u16string_view token_text, int flags,
                            CColorValue* out, bool* consumed);


// SearchOptimizedTypeNames (0x1816DA190): the order ParseValueAndType tries
// unit names in - px % pt pc in cm mm em ex * float vh vw vmin vmax ch rem fr.
const CssUnitInfo* const* css_unit_search_order(unsigned* count);

// Raw SParseAndFormatTreatment bytes read by ParseValueAndType. The function
// only tests flags41 & 4, flags42 & 1 and flags42 & 2; their meaning is not
// decoded yet, so callers pass the same bits the DLL would.
struct EnumDesc;
struct CssParseTreatment {
  const EnumDesc* enum_desc = nullptr;  // +0 (FromString's enum descriptor)
  long long field8 = 0x7FFFFFFF;  // +8 (the Ensure*WithinRange upper bound,
                                 //     shifted; 0x7FFFFFFF means unbounded)
  int field16 = 0;          // +16 (the calc clamp passed to the constructor)
  int field24 = 0;           // +24 (a second legacy value)
  int legacy_value = 0;      // +32 (read by FormatBuffer's legacy check)
  unsigned char flags40 = 0;
  unsigned char flags41 = 0;
  unsigned char flags42 = 0;
};

// SNumericValueParseContext (offsets from the DLL's layout).
struct NumericValueParseContext {
  int has_digits = 0;    // +0
  int has_sign = 0;      // +4
  int neg_exponent = 0;  // +8
  int ok = 0;            // +12
  int unit_matched = 0;  // +16
  int exponent = 0;      // +20
  int digit_count = 0;   // +24
  int buffer_len = 0;    // +28
  char16_t* buffer = nullptr;   // +32 caller-owned normalized value buffer
  int capacity = 0;            // +40
  unsigned char unit_type = 0;  // +44, in/out (UNITVALUETYPE)
};

// ParseValueAndType (0x18036CBB0): scans the numeric value into ctx->buffer,
// then matches the remaining text against `units` (in search order). Returns
// 0 on success or E_INVALIDARG (0x80070057).
int parse_value_and_type(u16string_view text, const CssUnitInfo* const* units,
                         unsigned unit_count,
                         const CssParseTreatment& treatment, bool allow_dot,
                         bool strict, NumericValueParseContext* ctx);

// CUnitValue storage (the DLL object is 8 bytes): the value at +0 is either
// an int or a float (flag at +5), with the unit type byte at +4.
struct UnitValueStorage {
  int int_value = 0;            // +0 when !is_float
  float float_value = 0.0f;      // +0 when is_float
  unsigned char unit_type = 0;  // +4
  bool is_float = false;        // +5
};

// UnitValueToHslPercent (0x18030696C): GetValueHelper / 10, clamped to
// [0, 1000].
int unit_value_to_hsl_percent(const UnitValueStorage& value);

// GetRGBFromHue (0x180306D94): the hue channel (in 0..1000) scaled to a byte
// with MulDiv(channel, 255, 1000), the hue normalized to [0, 360).
unsigned char get_rgb_from_hue(int min, int max, int hue);

// GetRGBFromHSL (0x180306CE4): channel bounds from the saturation and
// lightness (0..1000), then the hue offsets 120, 0, -120; zero saturation
// gives a gray from the lightness.
void get_rgb_from_hsl(int h, int s, int l, unsigned char* r,
                      unsigned char* g, unsigned char* b);

// GetUnscaledUnitValue (0x180369F80): 0 for unit type 0 and for a zero 16-bit
// integer scale; int storage is divided by that scale; float storage is
// truncated and rounded half-up without scaling.
int get_unscaled_unit_value(const UnitValueStorage& value);
int get_unscaled_unit_value(const UnitValueStorage& value);

// CUnitValue::IsViewUnit (0x1801586F8): the unit type is 16..19.
bool is_view_unit(const UnitValueStorage& value);

// CUnitValue::IsPercent (0x1804218B0): unit 10 with a non-zero value.
bool is_percent(const UnitValueStorage& value);

// CUnitValue::IsNullOrZero (0x180257A74): unit 0 or a zero value.
bool is_null_or_zero(const UnitValueStorage& value);

// CUnitValue::IsNullOrEnum (0x1803DBC50): the unit type is 0 or 15.
bool is_null_or_enum(const UnitValueStorage& value);

// CUnitValue::IsFontRelativeUnit (0x18080424C): unit 6, 7, 20 or 21.
bool is_font_relative_unit(const UnitValueStorage& value);

// CUnitValue::IsRelativeUnit (0x1801585D8): percent, a view unit, or a
// font-relative unit.
bool is_relative_unit(const UnitValueStorage& value);

// CUnitValue::GetUnitValue (0x1807922EC): a thunk to GetValueHelper.
int get_unit_value(const UnitValueStorage& value);

// CUnitValue::GetPercent (0x1807A7F98): GetValueHelper / 100 (integer).
int get_percent(const UnitValueStorage& value);

// CUnitValue::GetPercentFloat (0x1807A7FC0): (float)GetValueHelper / 100.0.
float get_percent_float(const UnitValueStorage& value);

// CUnitValue::SetPointsFromTwips (0x180804408): MulDiv(twips, 1000, 20)
// stored as unit 1 (points).
void set_points_from_twips(UnitValueStorage* value, int twips);

// CUnitValue::IsPercentOrCalcWithPercent (0x180226C3C): unit 10 with a
// non-zero value, or a calc (unit 23) whose stats include a percent. The DLL
// abandons when the calc index is not cached; the port returns false there.
bool is_percent_or_calc_with_percent(const UnitValueStorage& value,
                                     const struct CssCalcHolderModel* holder);

// CUnitValue::GetFloatValue (0x1805B2A4C): GetFloatValueInternal for a typed
// value; a null unit returns the float with bits 1048574 (a tiny denormal).
float get_float_value(const UnitValueStorage& value);

// CUnitValue::EnumCompare (0x1805316D0): unit 15 and a zero value. The
// assembly never reads the second argument.
bool enum_compare(const UnitValueStorage& value, int a2);

// CUnitValue::CopyFrom (0x1805187C0): copies the is_float flag and the eight
// value bytes (never the unit type). The DLL's conversion branch is
// unreachable: its compare is against the value just stored.
void copy_from(UnitValueStorage* value, const UnitValueStorage& source);

// CUnitValue::ScaleTo (0x180163D50): unit 0 does nothing; float storage just
// becomes unit 9; int storage becomes MulDiv(value, 100, TypeNames[u].scale)
// as unit 9, or 0 when that scale is 0. The target unit argument is unused.
void scale_to(UnitValueStorage* value, int unit_type);

// CUnitValue::ScalePixelValueBy (0x18020E4C0): only unit 8 moves; zero and
// 0x3FFFFFFF raw values are left alone, otherwise the stored value is
// multiplied by `factor` (float storage through GetFloatValueInternal).
void scale_pixel_value_by(UnitValueStorage* value, float factor);

// CUnitValue::EnsureLongWithinRange (0x18054487C): the value must lie in
// [field16 >> 4, (int)field8 >> 4] (INT_MIN / 0x7FFFFFFF are unbounded).
// Returns 0 or E_INVALIDARG.
int ensure_long_within_range(const UnitValueStorage& value,
                             const CssParseTreatment& treatment);

// CUnitValue::EnsureFloatWithinRange (0x18055272C): the same bounds against
// GetFloatValueInternal * TypeNames[u].float_scale (a null unit starts from
// the bits-1048574 float). Returns 0 or E_INVALIDARG.
int ensure_float_within_range(const UnitValueStorage& value,
                              const CssParseTreatment& treatment);

// CUnitValue::ScaleForTextScaling (0x180B7921C): for units 1..5, 8 and 9 the
// value becomes MulDiv(GetValueHelper(), factor, 100) stored with the same
// unit; every other unit (including 0) is left alone.
void scale_for_text_scaling(UnitValueStorage* value, unsigned factor);

struct CUnitInfoFields;

// CUnitValue::SetFloatValueKeepUnits (0x1808042C0): stores `a3` scaled by the
// target unit's integer scale (0 for units 13..15) as the value, keeping the
// given unit when it equals the current one. A target that is not a scaler
// unit (or 0) is E_INVALIDARG unless it equals the current unit; a percent
// current unit is then re-scaled by MulDiv(v, 10000, 100 * (a5 or 1)).
int set_float_value_keep_units(UnitValueStorage* value,
                               const CUnitInfoFields& info, float a3,
                               int unit_type, int a5, int a6);

// _7csnipre (0x180368F90): ASCII case-insensitive prefix compare. A length of
// -1 means "up to the null terminator". True when the first n2 code units of
// s1 equal s2 (A-Z folded on both sides) and n2 <= n1.
bool cs_ni_prefix_equal(const char16_t* s1, int n1, const char16_t* s2,
                        int n2);

// CTypedValue::TypeDesc: the unit name (+0), the unit type id (+8) and the
// name length (+0x14).
struct TypeDesc {
  const char16_t* name;
  unsigned char type;
  unsigned char name_length;
};

// CTypedValue::LookupTypeName (0x1804A96D4): finds the first table entry whose
// name matches `text` case-insensitively - exactly, or as a prefix followed by
// a space (a prefix is accepted unconditionally when `allow_prefix` is false,
// and otherwise only for a space with treatment+0x2A bit 0 set). On success
// stores the entry's unit type in `out`. Returns 0, or E_INVALIDARG when
// nothing matched and treatment+0x29 bit 4 or +0x2A bit 1 is set. The DLL
// takes an array of TypeDesc pointers; the port takes the records.
int lookup_type_name(u16string_view text, const TypeDesc* table,
                     unsigned count, const CssParseTreatment& treatment,
                     bool allow_prefix, unsigned char* out);

// CUnitValue::FromValueAndUnit (0x1804A9658): looks the unit text up in the
// 18-record search-order table (0x1816DA190: px, %, pt, pc, in, cm, mm, em,
// ex, *, float, vh, vw, vmin, vmax, ch, rem, fr) with the static treatment at
// 0x1817025A8 (+0x29 = 0x4B, +0x2A = 0x02), stores the found unit type and
// then the float value. Returns the lookup result (0 or E_INVALIDARG).
int from_value_and_unit(UnitValueStorage* value, float a1,
                        u16string_view text);

struct ElementNodeView;
struct CalcSerializerState;

// CUnitValue::PixelValueHelper (0x180804270) result. The calc branch (unit
// 23) calls GetCalcPixelValue, which is not recovered yet.
enum class PixelValueHelperResult { Ok, UnsupportedCalc };

// CUnitValue::PixelValueHelper (0x180804270): unit 23 defers to
// GetCalcPixelValue (unsupported here); unit 0 gives 0; every other unit is
// GetPixelValueCore(this, info, a4, a5, false). `element` and a6 are unused on
// the recovered paths.
PixelValueHelperResult pixel_value_helper(const UnitValueStorage& value,
                                          const CUnitInfoFields& info,
                                          const ElementNodeView* element,
                                          int a4, int a5, bool a6, int* out);

// CUnitValue::GetCalcPixelValue (0x18025FFD0) result.
enum class CalcPixelValueResult {
  Ok,
  UnsupportedContext,  // the element context (GetCalcCtxFromNode) is needed
  InvalidExpression,   // EvaluateExpression failed
};

// CUnitValue::GetCalcPixelValue (0x18025FFD0), through 0x180260040 and
// 0x180260104: a non-calc unit gives 0. Otherwise the calc is evaluated with
// a context whose lengths are zero, whose percentage is `a4` and whose
// CUnitInfo is `info` (when non-null); a one-element calc takes
// GetPixelsFromUnitValue of its value as unit 8 instead, and the result is
// clamped to the calc's +16 limit and returned through GetValueHelper. An
// element node would need GetCalcCtxFromNode and is reported instead.
CalcPixelValueResult get_calc_pixel_value(const UnitValueStorage& value,
                                          const CalcSerializerState& calc,
                                          const ElementNodeView* element,
                                          const CUnitInfoFields* info, int a4,
                                          int* out);

// AddPseudoFromPartMap's table lookup (0x18034E950): the index of the first
// table name that equals `name` as a whole, ASCII case-insensitively (a fold
// by 0x20 is accepted only when the table name's code unit is a letter), or
// -1 when none matches or the count is reached.
int find_pseudo_map_index(std::u16string_view name,
                          const char16_t* const* map_names,
                          std::size_t count);

// A CStyleSelector part as VerifySelector reads it: the two pointer words at
// +0/+8, the part chain at +16, the selector chain at +24, a dword at +32 and
// the flag bytes at +36/+37/+38/+39, plus a dword at +40.
struct StyleSelectorPart {
  const void* field0 = nullptr;            // +0
  const void* field8 = nullptr;            // +8
  StyleSelectorPart* next_part = nullptr;  // +16
  StyleSelectorPart* next_selector = nullptr;  // +24
  std::uint32_t field32 = 0;               // +32
  unsigned char flags36 = 0;               // +36
  unsigned char flags37 = 0;               // +37
  unsigned char flags38 = 0;               // +38
  unsigned char flags39 = 0;               // +39
  int field40 = -1;                        // +40
};

// CssSelectorParser::VerifySelector (0x18051C1E0): when the selector's +37 bit
// 7 is set, walks each group's part chain (at most 64 parts) and, for parts
// with +36 bit 4, checks that the part is a "clean" XPath part; marks the whole
// group (+38 bit 0) when it is. Returns 0 or E_FAIL when a group has more than
// 64 parts.
int verify_selector(StyleSelectorPart* selector);

// NumberFromString's buffer preparation (0x18036C520), after
// ParseValueAndType: the unit's decimal count is adjusted by a positive
// remaining exponent that fits, the truncation index and its digit count are
// computed, the buffer is terminated and zero-padded, and the offset of the
// first significant digit is reported.
struct NumberBufferPreparation {
  int truncated_digits = 0;    // v53
  int remaining_exponent = 0;  // v54
  std::size_t digit_start = 0; // v18 - buffer
};
NumberBufferPreparation prepare_number_buffer(NumericValueParseContext* ctx);

// NumberFromString's value assembly (0x18036C520) at LABEL_26, after the
// gate and legacy unit adjustment: a float value goes to
// SetFloatFromString; otherwise the buffer is prepared, its significant
// digits parsed into a saturated int (css_parse_integer), and the tail
// rounds, applies the exponent and stores the value. An empty digit run is
// only valid for unit '*' (then the value is 100). Returns 0 or an HRESULT.
int number_from_string_value(UnitValueStorage* out,
                             NumericValueParseContext* ctx,
                             const CssParseTreatment& treatment);

// CUnitValue::NumberFromString (0x18036C520): parses the numeric text with
// parse_value_and_type (the global unit search order), applies the recovered
// validation, the unit gate and the legacy unit adjustment, then the value
// assembly. Returns 0 or an HRESULT.
int number_from_string(UnitValueStorage* out, u16string_view text,
                       const CssParseTreatment& treatment);

// CssValueParsingHelpers::TryConsumeTypedValue<CUnitValue> (0x1802D6554):
// collects one component into an empty buffer, copies the treatment (setting
// its +41 bit 7 when `flags` bit 0 is set), and returns whether FromString
// succeeds. A numeric token reports FromString's Number result and is
// rejected (the full NumberFromString is not ported).
bool try_consume_typed_unit_value(CssTokenStreamModel* stream,
                                  u16string* buffer,
                                  const CssParseTreatment& treatment,
                                  int flags, UnitValueStorage* value,
                                  u16string_view source);

// CssValueParsingHelpers::TryConsumeUnitValueOrReducibleFunction
// (0x18036A8B0) result.
enum class UnitValueConsumeResult {
  Consumed,
  Rejected,
};
// CssValueParsingHelpers::TryConsumeUnitValueOrReducibleFunction
// (0x18036A8B0): for a number or percentage token it sets the float flag from
// treatment+40 bit 3, trims leading spaces when treatment+42 bit 0 is set,
// tries NumberFromString for numeric text (reported unsupported here) and
// otherwise the enum descriptor (storing unit 15); a function token is
// reported (TryConsumeReducibleFunctionValue); anything else goes to
// try_consume_typed_unit_value. On success the token is consumed.
UnitValueConsumeResult try_consume_unit_value_or_reducible_function(
    CssTokenStreamModel* stream, u16string* buffer,
    const CssParseTreatment& treatment, int flags, UnitValueStorage* value,
    u16string_view source);

struct CalcSerializerState;

// CCssCalcHolder: the per-thread calc cache (an indexable element store) and
// the set of live indices at +8.
struct CssCalcHolderModel {
  std::vector<std::optional<CalcSerializerState>> elements;
  std::set<long> live;  // +8
};

// CCssCalcHolder::CalcFromIndex (0x180260298): the cached calc at `index`, or
// null (the DLL abandons).
const CalcSerializerState* calc_from_index(const CssCalcHolderModel& holder,
                                           int index);

// CCssCalcHolder::GetCalcFromIndex (0x18025FF8C): the index must be live (the
// DLL asserts), then the cache is consulted.
const CalcSerializerState* get_calc_from_index(const CssCalcHolderModel& holder,
                                               int index);

// CUnitValue::FormatBuffer (0x180357730) result. The DLL returns an HRESULT
// and abandons on failures; the port reports them instead.
enum class FormatBufferResult {
  Ok,
  NoEnumName,       // unit 15 value without a name (the DLL abandons)
  UnsupportedCalc,  // unit 23 needs the CCssCalcHolder, not modeled
  CopyFailed,       // a bounded copy failed (the DLL abandons)
};
// CUnitValue::FormatBuffer (0x180357730): the value's rounded integer is
// formatted by unit type - 0 gives an empty text; 11 prefixes '*'; 13 is the
// plain decimal; 14 adds '+' for non-negative values; 15 is the enum name;
// 23 is the calc string. Every other type formats through the TypeNames
// record: the value is scaled, FormatFloatNumber is used for a float value
// and FormatShiftedNumber otherwise, appending the unit name unless the type
// or the treatment's legacy value says not to (`keep_unit` skips that check).
FormatBufferResult format_buffer(char16_t* buffer, std::size_t capacity,
                                 const UnitValueStorage& value,
                                 const CssParseTreatment& treatment,
                                 const EnumEntry* enum_entries,
                                 std::size_t enum_count, bool keep_unit,
                                 const CssCalcHolderModel* calc_holder = nullptr);

// CUnitValue::FormatCStrAppend (0x18005E29C): FormatBuffer into a
// 128-code-unit buffer and append the text to `out` with CStr::Append. The
// DLL abandons on a negative result; the port returns it and appends nothing.
FormatBufferResult format_cstr_append(
    CStrModel* out, const UnitValueStorage& value,
    const CssParseTreatment& treatment, const EnumEntry* enum_entries,
    std::size_t enum_count, bool keep_unit,
    const CssCalcHolderModel* calc_holder = nullptr);

// CUnitValue::FormatCBufferAppend (0x18080412C): FormatBuffer into a
// 128-code-unit buffer with keep_unit set, then CBuffer::Append. The DLL
// abandons on a negative result; the port returns it and appends nothing.
FormatBufferResult format_cbuffer_append(
    CBufferModel* out, const UnitValueStorage& value,
    const CssParseTreatment& treatment, const EnumEntry* enum_entries,
    std::size_t enum_count,
    const CssCalcHolderModel* calc_holder = nullptr);

// CUnitValue::FormatBSTR (0x1808040BC): FormatBuffer into a 128-code-unit
// buffer with keep_unit, then SysAllocString of the text (OLEAUT32 ordinal 2,
// the delay import at 0x18184D138) checked by
// Abandonment::CheckAllocationUntyped. The port returns the text in `out` and
// reports only a FormatBuffer failure; the allocation and its OOM
// abandonment are not modeled.
bool format_bstr(const UnitValueStorage& value,
                 const CssParseTreatment& treatment,
                 const EnumEntry* enum_entries, std::size_t enum_count,
                 bool keep_unit,
                 const CssCalcHolderModel* calc_holder, std::u16string* out);

// CTransitionDescriptor: only the observed fields. The descriptor's +0 points
// to a holder whose +8 points to the property record.
struct TransitionPropertyView {
  int field_2c = 0;  // +0x2C
};
struct TransitionValueHolderView {
  const TransitionPropertyView* field_8 = nullptr;  // +8
};
struct TransitionDescriptorView {
  const TransitionValueHolderView* field_0 = nullptr;  // +0
};

// CTransitionDescriptor::GetPrecisionType (0x1801551F8): 0 when the +8
// pointer is null, otherwise bit 5 of its +0x2C dword.
int get_precision_type(const TransitionDescriptorView& descriptor);
// NumberFromString's tail (0x18036C520), composing the ported pieces: the
// mantissa is rounded by css_round_truncated (the sign from `has_sign` and
// the first digit character), a zero '%' value becomes 100, the remaining
// exponent is applied with adjust_mantissa, the storage gate decides and the
// value is stored with set_unit_value. Returns 0 on success or `error`.
int number_from_string_tail(int mantissa, int truncated_digits, bool has_sign,
                            char16_t first_digit_char, int unit_type,
                            int remaining_exponent, bool neg_exponent,
                            int treatment_41, int treatment_40,
                            int treatment_42, bool unit_matched,
                            UnitValueStorage* out, int error);

// UnitValueToRgb (0x180369F40): for '%' the percent value with basis 255,
// otherwise the unscaled value, clamped to 0..255.
bool unit_value_to_rgb(const UnitValueStorage& value, unsigned char* out);

// TryConsumeUnitValueOrReducibleFunction (0x18036A8B0), the recovered decision
// for number (2) and percentage (37) tokens: the text is numeric when, after
// an optional leading-space skip (treatment+42 bit 0), it starts with a
// digit, '+', '-', '.', '*' or '+'; otherwise the enum path applies when a
// descriptor is present. A numeric start never falls back to the enum path.
enum class UnitValueTextTarget { Number, Enum, Invalid };
struct UnitValueTextResult {
  UnitValueTextTarget target = UnitValueTextTarget::Invalid;
  u16string_view trimmed;     // text after the optional leading-space skip
  bool float_storage = false;  // treatment[+40] bit 3 sets the value's flag
};
UnitValueTextResult unit_value_text_target(u16string_view text,
                                           bool has_enum_desc,
                                           int treatment_40,
                                           int treatment_42);

// CUnitValue::SetLegacyShiftedAndMaskedValue (0x18053BAEC): the low nibble of
// `packed` is the unit type and `packed >> 4` (arithmetic) the value. A float
// value is divided by the TypeNames record's float scale (0 when the scale is
// 0); an integer value ignores the scale. `is_float` is only read.
void set_legacy_shifted_and_masked_value(int packed, UnitValueStorage* out);

// ExponentShiftFloatNumber (0x180490100): scale `*value` by powers of ten.
// mode != 0 divides by 10 up to `shift` times (stopping at 0); mode == 0
// multiplies by 10 `shift` times (a negative shift does nothing).
void exponent_shift_float_number(float* value, int shift, int mode);

// CUnitValue::IsLegalToHaveNoUnitTypeSpecifier (0x1804900BC): whether a
// unit-less value is acceptable. `context_ok` is SNumericValueParseContext
// field +12 (the ok flag) and `tiny` is whether |value| < 0.0001.
bool is_legal_to_have_no_unit_type_specifier(const CssParseTreatment& treatment,
                                            int context_ok, bool tiny);

// GetFloatStringRepresentation (0x180490178): terminates the normalized
// buffer at min(buffer_len, capacity - 1), skips leading '0's and returns the
// first non-zero character (nonempty false when the buffer is all zeroes).
int get_float_string_representation(const NumericValueParseContext& ctx,
                                    const char16_t** string, bool* nonempty);

// ConvertFloatNumber (0x180490124): the buffer text as a float. The CRT
// _wtof is modeled with strtod over the buffer grammar.
int convert_float_number(const NumericValueParseContext& ctx, float* out);

// GetStringRepresentation (0x18030411C): rebuilds the number text for a unit
// of `unit_length` characters. A positive exponent with room consumes
// trailing characters (reducing ctx.exponent), the truncation point is
// classified into `truncated_digits`, the buffer is terminated (padded with
// '0' when it must grow), leading zeros are skipped and the first non-zero
// character is returned. Mutates ctx.exponent.
int get_string_representation(NumericValueParseContext* ctx,
                              unsigned unit_length, const char16_t** string,
                              bool* nonempty, int* truncated_digits);

// LookupEnumString (0x18025CBB4) length rule: a null text counts as length 0,
// otherwise the length up to the terminating zero. The lookup itself
// (0x1803587B8) needs ENUMDESC::EnumFromString and ttol_with_error, which are
// not recovered yet.
std::size_t enum_lookup_length(const char16_t* text);

// One ENUMDESC record: name at +0, stored length at +8 (-1 = up to the
// terminator) and the value written on a match.
struct EnumDescEntry {
  const char16_t* name;
  int length;
  int value;
};

// ENUMDESC: a count followed by records; the DLL searches from the last
// record backwards.
struct EnumDesc {
  std::vector<EnumDescEntry> entries;
};

// _wcsMatches (0x18028E9E0): equal lengths, then a case-sensitive compare.
bool wcs_matches(u16string_view text, const char16_t* name, int name_length);

// ENUMDESC::EnumFromString (0x180368840): searches the records from the last
// one. `exact` selects the _wcsMatches path; otherwise the raw lengths must
// be equal and the text is compared case-insensitively (folding the text
// character first, then the name one). Returns 0 with *out set, or
// E_INVALIDARG (0x80070057).
int enum_from_string(const EnumDesc& desc, u16string_view text, int* out,
                     bool exact);

// CUnitValue::FromString (0x180369E50): treatment+40 bit 3 sets the value's
// float flag; treatment+42 bit 0 skips leading whitespace; text starting with
// a digit, '+', '-', '.', '*' or '+' goes to NumberFromString (not ported as
// a whole, reported as Number); otherwise the enum descriptor must parse it,
// storing a unit-15 value.
enum class FromStringResult { Ok, Number, Invalid };
FromStringResult from_string(UnitValueStorage* value, u16string_view text,
                             const CssParseTreatment& treatment,
                             const EnumDesc* enum_desc);

// ttol_with_error (0x18046FD9C): signed decimal parse with saturation -
// optional IsCharSpaceW prefix, one sign, saturating digits, an alphabetic
// character after the digits is an error, and the result clamps by sign to
// INT_MIN/INT_MAX. A single "0" is accepted directly; empty text is invalid.
int ttol_with_error(u16string_view text, int* out);

// LookupEnumString (0x1803587B8): a null descriptor yields E_INVALIDARG;
// otherwise the enum is searched and, when that fails with E_INVALIDARG and
// treatment flag 40&2 is set, the text is parsed as a decimal number.
int lookup_enum_string(const EnumDesc* desc, u16string_view text, int* out,
                       const CssParseTreatment& treatment);

// CUnitValue::SetFloatFromString (0x18048FFF0): only reached when the object
// stores floats. Applies the exponent shift and stores the value and the unit
// type (12 when `unit_type` is 13) when the value has a unit or is legal
// without one; otherwise returns E_INVALIDARG (0x80070057).
int set_float_from_string(const CssParseTreatment& treatment, int unit_type,
                          const NumericValueParseContext& ctx,
                          UnitValueStorage* out);

// CUnitValue::ClampToRange (0x180804014): raises the stored value to
// `packed_limit >> 4` (arithmetic, unit-scaled) when it is strictly smaller;
// a limit of INT_MIN (0x80000000) is ignored. Float storage is routed to
// clamp_float_to_range.
void clamp_to_range(int packed_limit, UnitValueStorage* value);

// CUnitValue::ClampFloatToRange (0x180803FB0): compares the value, scaled by
// the unit's float scale, against the limit and stores limit / scale when the
// limit is strictly larger. A zero unit type makes the comparison a NaN test,
// so nothing is stored.
void clamp_float_to_range(int packed_limit, UnitValueStorage* value);

// CTypedValue::SetFloatValueHelper (0x18052E450): float storage takes the
// value as-is; int storage stores the truncation of value * float_scale,
// increased by one when its fractional part is >= 0.5 (fmodf, compared with
// 0.5f; NaN keeps the truncated value).
void set_float_value_helper(UnitValueStorage* value, float v);

const CssAtRule* find_page_rule(const CssStylesheet& sheet);

// Looks a margin up in an @page block by internal property id, expanding the
// `margin` shorthand (1-4 values) and applying the in-block cascade
// (!important wins, otherwise the later declaration wins).
bool page_margin_from_rule(const CssAtRule& page, int property_id,
                           PageMargin* out);

// Interprets an @page margin value as a CSS length and converts it to
// thousandths of an inch using the ported CUnitValue parse, exponent shift,
// mined BasicConversions table and storage rounding. Only the absolute base
// units (pt, pc, in, cm, mm) are resolved; px and relative units need
// CUnitInfo (device DPI, font metrics), which is not recovered.
bool css_length_to_thousandths(u16string_view text, int* thousandths);

// Same for a margin returned by page_margin_from_rule.
bool page_margin_thousandths(const PageMargin& margin, int* thousandths);

// CUnitValue::BasicConversions (0x18154CC60): exact integer conversion
// factors between the base unit types (1 pt, 2 pc, 3 in, 4 cm, 5 mm, 6 the
// 1/1440-inch reference used for font-relative units), mined from the DLL.
struct CssConversionFactor {
  int numerator;
  int denominator;
};
// The factor converting `from_type` to `to_type` (both 1..6), or null.
const CssConversionFactor* find_basic_conversion(int from_type, int to_type);

// value * numerator / denominator in double, as ConvertFloatTo computes it.
double apply_basic_conversion(double value, int from_type, int to_type);

// CUnitValue::ConvertToWorkerT<21,8,1,1,1> (0x18021C500): pixels from a value
// in hundredths of the 1/1440-inch reference unit, a multiplier and the DPI
// (CUnitInfo field 0). The `10 * multiplier * value` product wraps in 32
// bits, then the 64-bit multiply by the DPI and divide by 1440000 happen, and
// the result is clamped to 0x3FFFFFFF above and -1073741823 below.
int convert_to_worker(int value, int multiplier, int dpi);

// CUnitValue::GetPixelValueT<1,6,0,1> (0x180A508F0): the stored float times
// the unit record's float scale, rounded half-up, converted to pixels.
int get_pixel_value(const UnitValueStorage& value, int multiplier, int dpi);

// CUnitValue::ConvertToWorkerT<1,8,1,1,1> (0x1802501F8): pixels from a value
// in thousandths of a point (1 inch = 72000): value * dpi / 72000, clamped
// like convert_to_worker.
int convert_to_worker_points(int value, int dpi);

// CUnitValue::GetPixelValueT<1,7,0,1> (0x180A5095C): same rounding as
// get_pixel_value, converted with convert_to_worker_points.
int get_pixel_value_points(const UnitValueStorage& value, int dpi);

// CTypedValue::GetValueHelper (0x180508F80): int storage returns the raw int;
// float storage returns the stored float times the unit's float scale,
// rounded half-up.
int get_value_helper(const UnitValueStorage& value);

// CTypedValue::IsEqualHelper (0x1804FB4B0): different units are never equal;
// two non-float values compare their ints; otherwise both are compared by
// their internal float, where unit 0 is NaN (so two such values differ).
bool is_equal_helper(const UnitValueStorage& value,
                     const UnitValueStorage& other);

// CTypedValue::GetFloatValueInternal (0x1803DBBB0): 0 for unit type 0; the raw
// float for float storage; otherwise int value / unit float scale (0 when the
// scale is 0).
float get_float_value_internal(const UnitValueStorage& value);

// The CUnitInfo fields recovered so far (offsets from the DLL layout).
struct CUnitInfoFields {
  int dpi = 0;              // +0, device DPI (ConvertFloatTo, ConvertToWorker)
  int field_8 = 0;          // +8, the px scale in ConvertFloatTo (meaning not
                            //     established; compared with +0 for px->zzz)
  int field_4 = 0;          // +4, SnapLayoutToDocument threshold (<= 400)
  int field_144 = 0;        // +144, SnapLayoutToDocument multiplier
  int field_148 = 0;        // +148, SnapLayoutToDocument shift + 1
  int layout_unit = 0;       // +192, divided by 2^layout_shift
  int layout_shift = 0;      // +196
  float optical_zoom = 1.0f;  // +208
  bool has_optical_zoom = false;  // +224
  int document_unit = 0;     // +176 (DocumentFromDisplay)
  int document_shift = 0;    // +180
  int layout_doc_unit = 0;   // +64 (LayoutFromDocument)
  int layout_doc_shift = 0;  // +68
};

// SLengthsToResolveUnitValue: six int32 fields at offsets 0..20. Which field
// each relative unit reads is recovered from ConvertFloatTo (em +0, ex +4,
// ch +8, rem +12, vh +16, vw +20; vmin/vmax clamp between +16 and +20). The
// fields' physical meanings and scales are not established, so they keep
// offset names.
struct LengthsToResolveUnitValue {
  int field_0 = 0;   // +0
  int field_4 = 0;   // +4
  int field_8 = 0;   // +8
  int field_12 = 0;  // +12
  int field_16 = 0;  // +16
  int field_20 = 0;  // +20
};

// CUnitValue::ConvertFloatTo (0x18053AAD0): converts `value` between unit
// types. Rejects unit types 0 and 10..15 with E_INVALIDARG. Each unit becomes
// a numerator/denominator pair over the internal base types (font-relative
// units from `lengths`, px and the 100%-related units from CUnitInfo), then
// the BasicConversions table scales the pair. The result is the double
// quotient times the value, stored back as a float.
int convert_float_to(float value, int from_unit, int to_unit,
                     const LengthsToResolveUnitValue& lengths,
                     const CUnitInfoFields& info, float* out);

// CUnitValue::GetFloatValueInUnits (0x18053AA88): the internal float value
// (NAN for unit type 0) converted to `target_unit` with convert_float_to.
int get_float_value_in_units(const UnitValueStorage& value, int target_unit,
                             const LengthsToResolveUnitValue& lengths,
                             const CUnitInfoFields& info, float* out);

// CUnitValue::GetCalcPixelValueFloat (0x1808041E4): 0 for any unit but 23;
// for 23 it evaluates the calc expression (Css3Calc::EvaluateToLayoutFloat,
// 0x18080B7BC, not recovered), so it returns false for 23.
bool get_calc_pixel_value_float(const UnitValueStorage& value, float* out);

// Css3Calc::EvaluateToLayoutFloat (0x18080B7BC), the post-processing after
// the layout evaluation: the calc's clamp field (+16) is applied with
// clamp_to_range, then the internal float of the result is returned, or NAN
// when its unit type is 0. The evaluation itself
// (Css3Calc::EvaluateToLayout, 0x180260104, and CCssCalcHolder::CalcFromIndex,
// 0x180260298) is not recovered, so the evaluated CUnitValue is passed in.
float layout_float_from_calc(UnitValueStorage result, int clamp_field);

// The SCalcEvalCtx fields GetPixelsFromUnitValue reads: the six length fields
// (+0..+20, the same layout as SLengthsToResolveUnitValue), the percentage
// float (+24), the CUnitInfo pointer (+32) and the element node (+40, not
// modeled).
struct CalcEvalContext {
  LengthsToResolveUnitValue lengths;  // +0
  float percentage = 0.0f;            // +24
  CUnitInfoFields info;               // +32 (the CUnitInfo pointed to)
  bool has_unit_info = false;         // whether +32 was non-null
};

// CssCalcExpressionHelpers::GetPixelsFromUnitValue (0x180155AF4), dispatching
// on the unit type: '%' (10) scales by the percentage, 12/13 return the
// internal float, 8 rounds int storage, 1..7 and 16..21 convert to unit 8,
// and 23 defers to get_calc_pixel_value_float. Unit types 0, 11, 14, 15 and
// 22 abandon in the DLL. The px branch (9) goes through get_pixel_value_core
// when a CUnitInfo is present. Returns false for the branches still
// unresolved (px without info, px with a scale mismatch, calc and the
// abandoning unit types).
bool get_pixels_from_unit_value(const UnitValueStorage& value,
                                const CalcEvalContext& ctx, float* out);

// A 16-byte SCalcExprStackElement: the kind dword (+0, nonzero marks an
// operator), the CUnitValue at +4 (unit byte +8, is_float +9) and the group
// length at +12.
struct CalcStackElement {
  int kind = 0;            // +0
  UnitValueStorage value;  // +4
  int group_length = 0;    // +12
};

// Css3Calc serialization state: the element array (+32), the text at +24 and
// the simplified (+120) / serialized (+121) flags.
struct CalcSerializerState {
  std::vector<CalcStackElement> elements;
  CStrModel text;
  bool simplified = false;
  bool serialized = false;
  int clamp = 0;          // +16, read by EvaluateToLayoutFloat
  bool is_webkit = false;  // the Create flag (stored by the constructor)
  unsigned char field_0c = 0;  // +0x0C, compared by Css3Calc::Compare
};

// The binary-op callback: the left and right operand groups, the operator
// element, the context, and how many stack elements the result consumed.
using CalcBinaryOp = int (*)(CalcStackElement* left, std::size_t left_count,
                             CalcStackElement* right, std::size_t right_count,
                             CalcStackElement* op, const CalcEvalContext& ctx,
                             std::size_t* consumed);

// Css3Calc::EvaluatePostfixStack (0x18041FF80): clears every element's +12
// group length, then for each operator computes the right group start as
// `i - element[i-1].group_length - 1` and the left one from the right start,
// calls the callback, and when the result is shorter erases the consumed
// elements. An empty stack or a malformed expression (a bad group boundary or
// a callback result of 2) returns E_FAIL; every other callback result returns
// success.
int evaluate_postfix_stack(std::vector<CalcStackElement>* stack,
                           CalcBinaryOp op, const CalcEvalContext& ctx);

// CssCalcExpressionHelpers::EvaluateBinaryOp (0x1801559C0), the recovered
// arithmetic: the opcode (2 add, 3 subtract, 4 multiply, 5 divide, 6 fmod;
// others abandon) combines the left and right group float sums, the result
// unit type is 12 when both groups are numbers and 8 otherwise, and the value
// is stored with SetFloatValueHelper. Returns false for an unknown opcode.
bool evaluate_binary_op(float left_sum, bool left_is_number, float right_sum,
                        bool right_is_number, int opcode,
                        UnitValueStorage* result);

// CssCalcExpressionHelpers::IsCalcStackGroupANumber (0x18041F9AC): true when
// every element of the group has unit type 12 or 13 (an empty group counts).
// CssCalcExpressionHelpers::IsCalcStackGroupValid (0x18041F9D8): the first
// half (indices 0..count/2) must be operand elements with group length equal
// to the index, and the rest operator elements likewise. An empty group is
// reported valid (the DLL still reads element 0 there).
bool is_calc_stack_group_valid(const CalcStackElement* group,
                               std::size_t count);

bool is_calc_stack_group_a_number(const CalcStackElement* group,
                                  std::size_t count);

// CssCalcExpressionHelpers::GetCalcStackGroupFloatSum (0x180155A90): the sum
// of GetPixelsFromUnitValue over the operand elements (kind +0 == 0) of the
// group. Returns false when one of them is unresolved.
bool get_calc_stack_group_float_sum(const CalcStackElement* group,
                                    std::size_t count,
                                    const CalcEvalContext& ctx, float* out);

// CssCalcExpressionHelpers::ApplyScalarToCalcStackGroup (0x18041F804): for
// every operand element (kind +0 == 0) of the group, takes its float value
// (NaN when it is not stored as a float), applies `scalar` with the opcode
// (4 multiply, 5 divide, 6 fmod; any other abandons) and stores the result
// with SetFloatValueHelper.
void apply_scalar_to_calc_stack_group(CalcStackElement* group,
                                      std::size_t count, float scalar,
                                      int opcode);

// CssCalcExpressionHelpers::GetUnitValueTypeIndex (0x18041FCA8): a unit-type
// class index used to order calc operands. The DLL abandons for a unit with no
// index; the port returns -1.
int get_unit_value_type_index(const UnitValueStorage& value);

// CssCalcExpressionHelpers::CompareCalcStackElements (0x18041FC60): an
// operand (kind 0) sorts before a non-operand, and two operands compare by
// get_unit_value_type_index.
bool compare_calc_stack_elements(const CalcStackElement& left,
                                 const CalcStackElement& right);

// CssCalcExpressionHelpers::MergeCalcStackGroups (0x18041FA3C): sorts the
// group, folds adjacent operands of the same unit type by summing their float
// values, writes the merged operands to the front, pads with kind-2 elements
// until the count is 2*n-1 (a postfix expression), and sets each element's
// group length to its index. `out_count` receives the final count.
void merge_calc_stack_groups(CalcStackElement* group, std::size_t count,
                             std::size_t* out_count);

// AreCloseF (0x1803B3010): true when both magnitudes are below 1e-4, or when
// max(|a|,|b|) * 0.01 exceeds |a-b|.
bool are_close_f(float a, float b);

// CssCalcExpressionHelpers::SimplifyBinaryOp (0x18041F8A0): the
// EvaluatePostfixStack callback that folds one operator. Add merges the two
// groups when their number-ness matches; subtract first scales the right group
// by -1; multiply scales the non-number group by the number group's sum (and
// copies the right group over the left when the left is the number); divide
// and fmod require a non-zero number on the right and scale the left group.
// Returns 0 when folded (with `consumed` set), 2 to leave it, and abandons for
// an unknown opcode (reported as 2).
int simplify_binary_op(CalcStackElement* left, std::size_t left_count,
                       CalcStackElement* right, std::size_t right_count,
                       CalcStackElement* op, const CalcEvalContext& ctx,
                       std::size_t* consumed);

// Css3Calc::SimplifyPostfixExpression (0x18041FF18): no-op when already
// simplified, otherwise EvaluatePostfixStack with simplify_binary_op and a
// zeroed context, setting `simplified` on success.
int simplify_postfix_expression(std::vector<CalcStackElement>* elements,
                                bool* simplified);

// CssFunctionValue::Create (0x180843484)'s name check: the current token must
// be a function named calc or -webkit-calc (case-insensitively). The resulting
// Css3Calc::Create is not modeled.
enum class CalcFunctionKind { Calc, WebkitCalc, Invalid };
CalcFunctionKind calc_function_kind(const CssTokenStreamModel& stream);

// The per-token decision of CssCalcExpressionHelpers::ParseAndCreateExpression
// (0x1804200FC).
enum class CalcTokenAction {
  Value,       // number, percentage, dimension (HandleValue)
  OpenGroup,   // '(' or calc( (depth + 1, HandleOp(1))
  CloseGroup,  // ')' (depth - 1, HandleRParen)
  MulOp,       // '*' (HandleOp(4))
  DivOp,       // '/' (HandleOp(5))
  ModOp,       // ident "mod" (HandleOp(6))
  PlusOp,      // '+' (HandlePossibleUnaryOp(2))
  MinusOp,     // '-' (a '-' is appended, HandlePossibleUnaryOp(3))
  Ignore,      // whitespace
  Invalid,     // E_INVALIDARG
};
CalcTokenAction calc_token_action(const CssToken& token);

// CssCalcExpressionHelpers::HandleOp (0x180420524): pops every operator at
// least as binding as `op` (never past an opening 1) from the operator stack
// into the output as kind-only elements, then pushes `op`.
void handle_op(int op, std::vector<int>* op_stack,
               std::vector<CalcStackElement>* out);
// CssCalcExpressionHelpers::HandleRParen (0x1802D4788): pops operators into
// the output until the opening 1, then removes it.
void handle_rparen(std::vector<int>* op_stack,
                   std::vector<CalcStackElement>* out);
// CssCalcExpressionHelpers::PopRemainingOps (0x1804205D8): pops the whole
// operator stack into the output.
void pop_remaining_ops(std::vector<int>* op_stack,
                       std::vector<CalcStackElement>* out);

// CssCalcExpressionHelpers::HandleNumber (0x1802DCC90): appends a float-typed
// element (unit 12) holding the value.
void handle_number(float value, std::vector<CalcStackElement>* out);
// CssCalcExpressionHelpers::HandleUnit (0x180420400): parses the text with
// FromString; unit 22 (fr) is E_INVALIDARG; otherwise the value is appended.
// Returns 0 or an HRESULT.
int handle_unit(std::u16string_view text, const CssParseTreatment& treatment,
                std::vector<CalcStackElement>* out);
// CssCalcExpressionHelpers::HandleValue (0x1804202F8): a number token appends
// its numeric value; a percentage appends its text plus '%' and a dimension
// its text plus the unit span, both then going to handle_unit; anything else
// is E_INVALIDARG.
int handle_value(const CssToken& token, std::u16string* buffer,
                 const CssParseTreatment& treatment,
                 std::vector<CalcStackElement>* out);
// CssCalcExpressionHelpers::HandlePossibleUnaryOp (0x180420498): advances the
// stream; if that lands on whitespace it is a binary op (handle_op), otherwise
// the current token is a value.
int handle_possible_unary_op(int op, CssTokenStreamModel* stream,
                             std::u16string* buffer,
                             const CssParseTreatment& treatment,
                             std::vector<int>* op_stack,
                             std::vector<CalcStackElement>* out);
// CssCalcExpressionHelpers::ParseAndCreateExpression (0x1804200FC): the
// infix-to-postfix loop over the stream (starting inside one group, so the
// caller has consumed the function token). Returns 0 when the expression ends
// on the closing ')'.
int parse_and_create_expression(CssTokenStreamModel* stream,
                                const CssParseTreatment& treatment,
                                std::vector<CalcStackElement>* out);

// Css3Calc::ValidatePostfixExpression (0x18041F780): simplifies, requires a
// valid postfix shape (E_FAIL otherwise), and when treatment+41 bit 0 is set
// also requires the whole group to be a number. Returns 0, the simplify error,
// or E_FAIL (0x80004005).
int validate_postfix_expression(std::vector<CalcStackElement>* elements,
                                bool* simplified,
                                const CssParseTreatment& treatment);

// Css3Calc::ParseFunction (0x18041F724): skip the function token, parse the
// expression into the element array, then validate it.
int parse_calc_function(CalcSerializerState* calc, CssTokenStreamModel* stream,
                        const CssParseTreatment& treatment);

// Css3Calc::Create (0x18080B6EC): make a calc with the clamp from
// treatment+16 and the webkit flag, parse it, and store it in `out` only on
// success (the DLL deletes it otherwise). Returns 0 or the parse error.
int create_calc(CssTokenStreamModel* stream,
                const CssParseTreatment& treatment, bool is_webkit,
                CalcSerializerState* out);

// CssFunctionValue::Create (0x18041F508) over the text form. Css3Calc::Create
// (text) (0x18041F540) is a bespoke text scanner; the port reaches the same
// parser through the CSS tokenizer and create_calc instead - an
// equivalent-behaviour reconstruction, not a transliteration. The text must
// start with a calc/-webkit-calc function. `out` is untouched on failure.
int create_calc_from_text(std::u16string_view text,
                          const CssParseTreatment& treatment,
                          CalcSerializerState* out);

// Css3Calc::ParseFunction(text) (0x180420664): initialize the string reader,
// skip whitespace tokens, parse the function, then skip whitespace and require
// the stream's NextToken state to be 2 (at its last token).
int parse_calc_function_text(CalcSerializerState* calc,
                             std::u16string_view text,
                             const CssParseTreatment& treatment);

// CssFunctionValue::Create(text, len, treatment, out) (0x18041F508): clear the
// output, then create the text calc and store it only on success.
int create_css_function_value(std::u16string_view text,
                              const CssParseTreatment& treatment,
                              CalcSerializerState* out);

// CssValueParsingHelpers::TryConsumeCssFunctionValue (0x180832634): collect
// one component into an empty buffer, then create the function value from its
// text.
bool try_consume_css_function_value(CssTokenStreamModel* stream,
                                    std::u16string* buffer,
                                    CalcSerializerState* out,
                                    const CssParseTreatment& treatment,
                                    std::u16string_view source);

// CssValueParsingHelpers::TryConsumeReducibleFunctionValue (0x1808327F4):
// for a function token, consume it, require a valid postfix expression of one
// element and evaluate it to a unit value. A non-function token abandons in
// the DLL and returns false here.
bool try_consume_reducible_function_value(CssTokenStreamModel* stream,
                                          std::u16string* buffer,
                                          const CssParseTreatment& treatment,
                                          UnitValueStorage* value,
                                          std::u16string_view source);

// Css3Calc::Create(text) name check (0x18041F540): the text starts with
// L"calc(" (Calc) or L"-webkit-calc(" (WebkitCalc), compared ASCII
// case-insensitively - a differing pair is folded on the literal side first,
// then on the text side. Invalid otherwise.
enum class CalcTextKind { Calc, WebkitCalc, Invalid };
CalcTextKind calc_text_kind(std::u16string_view text);

// Css3Calc::EnsureSimplifiedAndSerialized (0x18005E16C): once, simplifies the
// element array, then builds "calc(" + operands joined by " + " + ")" in the
// text. Each operand is assigned from its element as a float value, a unit-8
// value is converted to px with `info` (target 9, arguments 0,1,1,1), and it is
// formatted with FormatCStrAppend and the LengthNumberPercentageStylesheet
// treatment (all zero fields), keeping the unit name.
void ensure_simplified_and_serialized(CalcSerializerState* calc,
                                      const CUnitInfoFields& info);

// Css3Calc::GetString (0x18080B8F0): EnsureSimplifiedAndSerialized with no
// CUnitInfo, then the serialized text. The DLL passes null and would
// dereference it for a unit-8 operand; the port returns null for that case
// (after simplifying) instead of crashing, and takes `info` when supplied.
const char16_t* get_calc_string(CalcSerializerState* calc,
                                const CUnitInfoFields* info);

// Css3Calc::GetString (0x18080B8B4): copies the string into `buffer` with
// StringCchCopyW and a fixed 128-code-unit capacity. Returns its result, or
// E_FAIL when get_calc_string reports the null-info case.
int get_calc_string_to_buffer(CalcSerializerState* calc,
                              const CUnitInfoFields* info, char16_t* buffer);

// CssCalcExpressionHelpers::EvaluateBinaryOp (0x1801559C0) with its real
// inputs: both group number tests and sums, then evaluate_binary_op into the
// left element's value, consuming one element. Returns false when a sum is
// unresolved or the opcode is unknown (the DLL abandons there).
bool evaluate_binary_op_groups(CalcStackElement* left, std::size_t left_count,
                               CalcStackElement* right, std::size_t right_count,
                               CalcStackElement* op, const CalcEvalContext& ctx,
                               std::size_t* consumed);

// CUnitValue::IsValueZero (0x18037ABB0): int storage compares with 0; float
// storage compares |value| (sign bit masked) with 0.0001f.
bool is_value_zero(const UnitValueStorage& value);

// CUnitValue::GetPixelValueCore (0x180429970). The stored value is rounded
// first (round_scaled_unit_value). Unit 9 clamps when
// 100 * CUnitInfo+8 == +0 and otherwise goes through convert_to_worker_value,
// as do units 1..7 and > 19; 0/15 give 0; 8/13/14 the rounded value; 11 is
// `a3 * value / 100` (clamped); 10 goes through get_percent_value and
// snap_layout_to_document; 12 is `mul_div(value, a4 * DPI, 14400000)`
// (clamped); 16..19 are `a3 * GetValueHelper / 10000`.
bool get_pixel_value_core(const UnitValueStorage& value,
                          const CUnitInfoFields& info, int a3, int a4,
                          bool a5, int* out);

// CUnitInfo::SnapLayoutToDocument (0x180804444): when CUnitInfo+4 <= 400, the
// value is scaled by +144 shifted by (+148 - 1), halved, multiplied by +64 and
// shifted by +68; otherwise it is returned unchanged.
int snap_layout_to_document(const CUnitInfoFields& info, int value);

// CUnitValue::ConvertToWorker (0x1803A9420): converts a stored value from one
// unit type to another using the unit record scales, the BasicConversions
// pairs and CUnitInfo (the viewport lengths are a6/a7, a4 is the em size, and
// a8 suppresses the final layout->document snap). Fully recovered.
int convert_to_worker_value(int value, int from_unit, int to_unit, int a4,
                            const CUnitInfoFields& info, int a6, int a7,
                            bool a8);

// CUnitValue::GetPercentValue (0x18023EDB8): with `a3` set the value is
// scaled by `basis` over 100 (over 10000 for '%') in 64-bit arithmetic;
// otherwise mul_div is used with the same divisors.
bool get_percent_value(const UnitValueStorage& value, int basis, bool a3,
                       int* out);

// CUnitValue::SetValue (0x180441180): sets the unit type; float storage
// stores `v / float_scale` (0 when the scale is 0), int storage the raw `v`.
void set_unit_value(UnitValueStorage* value, int v, int unit_type);

// CUnitValue::SetLegacyShiftedAndMaskedValue (0x18053BAEC): the unit is the
// low nibble of `packed` and the value its high bits; float storage divides by
// the unit's float scale (0 when the scale is 0), int storage keeps the shift.
// Returns the unit.
unsigned char set_legacy_shifted_and_masked_value(UnitValueStorage* value,
                                                  int packed);

// CUnitValue::GetPixelValue (0x180429940): unit 0 is 0, every other unit is
// GetPixelValueCore. False only when the core fails (an unresolvable %).
bool get_pixel_value(const UnitValueStorage& value, const CUnitInfoFields& info,
                     int a3, int a4, bool a5, int* out);

// CTypedValue::InitFromCppSerializedData (0x18023C948): stores the unit, the
// value (kind 0: int, kind 1: float, otherwise nothing) and the float flag,
// which is `kind` except for units 24..29, where it is cleared. Returns kind.
unsigned char init_from_cpp_serialized_data(UnitValueStorage* value,
                                            int int_value, float float_value,
                                            int unit, int kind);

// A minimal VARIANT: the type at +0 and the eight value bytes at +8.
struct VariantView {
  unsigned short vt = 0;  // +0
  long long ll_val = 0;   // +8
};

// CTypedValue::SetFromVariant (0x18039E0D0): for VT_LLONG (20) the eight value
// bytes are copied into the typed value - so the unit byte and the float flag
// come from bytes 4..5 of the value - otherwise they are zeroed. The model
// keeps int_value for the 4 value bytes (float_value shares them in the DLL).
void set_from_variant(UnitValueStorage* value, const VariantView& variant);

// CUnitValue::IsLegalToHaveNoUnitTypeSpecifier (0x1804900BC): a unit-less
// value is legal unless the treatment's +41 flags (bit 2, no other bits, the
// sign bit clear) and a context with no digits and no sign demand a unit
// (then the +40 bit 0 decides); the +42 flag 4 rejects it for a non-zero
// argument when the context has no digits.
bool is_legal_to_have_no_unit_type_specifier(
    const CssParseTreatment& treatment, const NumericValueParseContext& ctx,
    bool argument);

// CTypedValue::AssignmentHelper (0x180508F30): when both sides share the
// storage kind the eight value bytes are copied; otherwise the unit type
// comes from the source and the value is converted to the destination's
// storage kind (GetFloatValueInternal / GetValueHelper).
void assignment_helper(UnitValueStorage* value,
                       const UnitValueStorage& source);

// SCalcStats: one flag per unit kind the calc expression uses (bytes +0..+6
// in the DLL: %, em, ex, ch, rem, vh, vw).
struct CalcStats {
  bool has_percent = false;  // +0
  bool has_em = false;       // +1
  bool has_ex = false;       // +2
  bool has_ch = false;       // +3
  bool has_rem = false;      // +4
  bool has_vh = false;       // +5
  bool has_vw = false;       // +6
};

// SCalcStats::SetOnUnitType (0x18015558C): sets the flag for the unit type;
// vmin/vmax set both the vh and vw flags, anything else sets nothing.
void set_on_unit_type(CalcStats* stats, int unit_type);

// Css3Calc::GetStats (0x180155540): for every operand element (kind +0 == 0)
// of the calc's opcode array, records its unit type in the stats. The stats
// are not cleared first.
void get_calc_stats(const std::vector<CalcStackElement>& elements,
                    CalcStats* stats);

// Css3Calc::HasViewportUnit (0x18080B93C): the stats of the elements include
// a vh or vw operand.
bool has_viewport_unit(const std::vector<CalcStackElement>& elements);

// Css3Calc::Compare (0x1802A1610): equal when the +0x0C byte, the +0x10 clamp
// and the operand count match and every element is identical (the DLL memcmps
// the 16-byte elements; the port compares the fields, so struct padding is
// not compared). Returns true for equal.
bool compare_calcs(const CalcSerializerState& left,
                   const CalcSerializerState& right);

// Css3Calc::AreEqual (0x180217DF8): pointer equality, otherwise both non-null
// and Compare saying equal.
bool are_equal_calcs(const CalcSerializerState* left,
                     const CalcSerializerState* right);

// Css3Calc::GetStringCStrAppend (0x18080B910): GetString() (the virtual at
// vtable+0x18, dispatched through the CFG guard) appended to a CStr.
void get_string_cstr_append(CStrModel* out, CalcSerializerState* calc);

// CBufferedStr: the UTF-16 block (+0), the capacity (+8) and the length
// (+0xC).
struct BufferedStrModel {
  std::u16string data;
  unsigned capacity = 0;  // +8
  unsigned length = 0;    // +0xC
};

// CBufferedStr::Free (0x180120A64): when the block (+0) is non-null it is
// freed and the pointer nulled; the capacity and length are untouched. The
// model uses an empty `data` for the null pointer.
void buffered_str_free(BufferedStrModel* buffer);

// CBufferedStr::Set (0x18012099C): frees the block, then sets the length to the
// source's (0 for null), the capacity to 1024 (or length + 1 when the length is
// at least 0x400), allocates that many units and copies the source with
// StringCchCopyW (an empty text for a null source). An empty `data` stands for
// the null pointer.
void buffered_str_set(BufferedStrModel* buffer, const char16_t* source);

// CBufferedStr::QuickAppend (0x18011C4E0): a null block is first initialized
// (Set with a null source); then it rejects an overflow, grows the
// block (by 1024, or a3 + 1 when larger) when length + a3 does not fit,
// copies up to a3 code units from the source stopping at a NUL or when the
// block fills (the terminator then overwrites the last copied unit), and
// finally adds the whole a3 to the length - even when fewer were copied.
// The DLL can write one unit past the block and can leave length above the
// capacity; the model grows instead of overflowing (documented deviation).
void quick_append(BufferedStrModel* buffer, const char16_t* source,
                  std::size_t length);

// CUnitValue::FormatCBufferedStrAppend (0x1802F8BE0): FormatBuffer into a
// 128-code-unit buffer with keep_unit set and the static Unset treatment (the
// treatment argument of the DLL function is never forwarded; Unset lies in the
// uninitialized data tail, so a default-constructed treatment stands in for
// it), then CBufferedStr::QuickAppend of the text. The DLL abandons on a
// negative result; the port returns it and appends nothing.
FormatBufferResult format_cbuffered_str_append(
    BufferedStrModel* out, const UnitValueStorage& value,
    const EnumEntry* enum_entries, std::size_t enum_count,
    const CssCalcHolderModel* calc_holder = nullptr);

// The transform list object's observed field: the element count at +0x10.
struct TransformListEntryView {
  const unsigned char* data = nullptr;
  std::size_t size = 0;  // CTransformListEntry::Size (unported)
};
struct TransformListView {
  std::vector<TransformListEntryView> entries;  // +8 (entry pointers)
  int count = 0;              // +0x10
  unsigned char field18 = 0;  // +0x18
};

// CTransformList::ComputeCrc (0x180157D28): the XOR of EHash_SSE2 over every
// entry's bytes (the sizes come from the unported CTransformListEntry::Size,
// so they are part of the views).
unsigned int transform_list_compute_crc(const TransformListView& list);

// CFancyFormat: only the observed fields. The transform list pointer is at
// +0x870.
struct FancyFormatView {
  const TransformListView* transform_list = nullptr;  // +0x870
  UnitValueStorage scale;                             // +0x3FC
  UnitValueStorage scale_x;                           // +0x3EC
  UnitValueStorage scale_y;                           // +0x3F4
  UnitValueStorage translate_x;                       // +0x3B4
  UnitValueStorage translate_y;                       // +0x3BC
  UnitValueStorage translate_z;                       // +0x3C4
  float rotate_angle = 0.0f;                           // +0x3CC
  unsigned char rotate_unit = 0;                      // +0x3D0
  UnitValueStorage rotate_x;                          // +0x3D4
  UnitValueStorage rotate_y;                          // +0x3DC
  UnitValueStorage rotate_z;                          // +0x3E4
  unsigned char field_3d1 = 0;                        // +0x3D1
  UnitValueStorage perspective;                       // +0x334
  UnitValueStorage field_33c;                         // +0x33C
  UnitValueStorage field_344;                         // +0x344
  UnitValueStorage field_32c;                         // +0x32C
  UnitValueStorage field_31c;                         // +0x31C
  UnitValueStorage field_324;                         // +0x324
  unsigned char field_330 = 0;                        // +0x330
  unsigned char field_16c = 0;                        // +0x16C
  unsigned char field_173 = 0;                        // +0x173
  unsigned char field_419 = 0;                        // +0x419
  unsigned char field_4f = 0;                         // +0x4F
  unsigned char field_16b = 0;                        // +0x16B
  unsigned char field_174 = 0;                        // +0x174
  unsigned char field_52e = 0;                        // +0x52E
  unsigned char field_52a = 0;                        // +0x52A
  unsigned char field_52c = 0;                        // +0x52C
  short field_186 = -1;                              // +0x186 (an atom, -1 for none)
  short field_192 = -1;                              // +0x192 (an atom, -1 for none)
  CColorValue background_color;                      // +0x668
  unsigned short field_670 = 0;                       // +0x670
  unsigned short field_672 = 0;                       // +0x672
  unsigned short field_676 = 0;                       // +0x676
  unsigned short field_678 = 0;                       // +0x678
  unsigned short field_67a = 0;                       // +0x67A
  unsigned short field_67c = 0;                       // +0x67C
  unsigned short field_67e = 0;                       // +0x67E
  unsigned char field_418 = 0;                        // +0x418
  UnitValueStorage border_spacing;                   // +0x30C
  UnitValueStorage border_spacing_v;                 // +0x314
  unsigned char field_318 = 0;                       // +0x318
  unsigned char field_57 = 0;                        // +0x57
  UnitValueStorage field_404;                        // +0x404
  UnitValueStorage field_534;                        // +0x534
  UnitValueStorage field_53c;                        // +0x53C
  UnitValueStorage field_544;                        // +0x544
  UnitValueStorage field_54c;                        // +0x54C
  UnitValueStorage field_554;                        // +0x554
  UnitValueStorage field_55c;                        // +0x55C
  UnitValueStorage field_40c;                        // +0x40C
  float opacity = 0.0f;                              // +0x414
  unsigned char field_2 = 0;                          // +2
  unsigned char field_7 = 0;                          // +7
  unsigned char field_3 = 0;                          // +3
  float field_854 = 0.0f;                             // +0x854
  unsigned char field_169 = 0;                        // +0x169
  unsigned char field_165 = 0;                        // +0x165
};

// CFancyFormat::HasTransformList (0x1803DB970): the transform list exists and
// its count is non-zero.
bool has_transform_list(const FancyFormatView& format);

// CFancyFormat::IsScale3D (0x18024FD9C): true when the +0x3FC value is not
// equal to a 1.0 float value of unit 12.
bool is_scale3d(const FancyFormatView& format);

// CFancyFormat::HasRotate (0x1803DBC00): the angle at +0x3CC converted to
// degrees by its unit at +0x3D0 (units 0/24 none, 25/29 deg, 26 grad, 27 turn)
// and compared with zero. Every other unit abandons in the DLL; the port
// returns false for them.
bool has_rotate(const FancyFormatView& format);

// CFancyFormat::HasScale (0x1803DBB20): true unless the x scale is a unit-12
// value equal to 1.0 and the y and z scales equal the same 1.0 unit-12 value.
// An integer x scale is divided by 10000.0 first.
bool has_scale(const FancyFormatView& format);

// CFancyFormat::HasTranslate (0x18037AD30): true when any translate component
// is non-zero (float storage: |value| >= 0.0001, NaN included; int storage:
// != 0) or any component's unit is 23 (calc).
bool has_translate(const FancyFormatView& format);

// CFancyFormat::IsRotate3D (0x18024FDE4): true unless both the +0x3D4 and
// +0x3DC values equal a 0.0 float value of unit 12.
bool is_rotate3d(const FancyFormatView& format);

// CFancyFormat::GetRotate worker (0x18029A1D0; the exported 0x18029A190
// forwards to it with count 1): copies the 8-byte values at +0x3CC, +0x3D4,
// +0x3DC and +0x3E4 into out[0..3]. Any count other than 1 abandons in the DLL;
// the port reports false and writes nothing.
bool get_rotate(const FancyFormatView& format, int count,
                UnitValueStorage* out);

// CFancyFormat::GetScale worker (0x18029B650; the exported 0x18029B610
// forwards with count 3): copies +0x3EC, +0x3F4 and +0x3FC into out[0..2].
// Any other count abandons in the DLL; the port reports false.
bool get_scale(const FancyFormatView& format, int count,
               UnitValueStorage* out);

// CFancyFormat::GetTransformOrigin worker (0x18029B750; the exported
// 0x18029B710 forwards with count 3): copies +0x31C, +0x324 and +0x32C into
// out[0..2]. Any other count abandons in the DLL; the port reports false.
bool get_transform_origin(const FancyFormatView& format, int count,
                          UnitValueStorage* out);

// CFancyFormat::GetPerspectiveOrigin worker (0x18029CD60; the exported
// 0x18029CD20 forwards with count 2): copies +0x33C and +0x344 into out[0..1].
// Any other count abandons in the DLL; the port reports false.
bool get_perspective_origin(const FancyFormatView& format, int count,
                            UnitValueStorage* out);

// CFancyFormat::GetObjectPosition worker (0x18029CCF0; the exported
// 0x18029CCB0 forwards with count 2): copies +0x404 and +0x40C into out[0..1].
// Any other count abandons in the DLL; the port reports false.
bool get_object_position(const FancyFormatView& format, int count,
                         UnitValueStorage* out);

// CFancyFormat::HasPerspective (0x180527C60): false for unit 0 or 15, false
// when the +0x334 value is zero, true otherwise.
bool has_perspective(const FancyFormatView& format);

// CFancyFormat::Has3DIndividualTransform (0x18024FD44): true when the z
// translate unit is 23, the z translate is non-zero, or IsRotate3D or
// IsScale3D holds.
bool has_3d_individual_transform(const FancyFormatView& format);

// The rotate-unit conversion shared by HasRotate (0x1803DBC00) and
// HasDisplayTransform2D (0x180030A60): 0/24 keep the value, 25/29 (deg)
// multiply by 180 and divide by pi, 26 (grad) multiplies by 200, 27 (turn)
// divides by 2pi. False for the units that abandon in the DLL.
bool convert_rotate_to_degrees(float* angle, unsigned char unit);

// CFancyFormat::HasDisplayTransform2D (0x180030A60): true when a transform is
// present - a non-empty transform list, a non-zero translate, a non-zero
// angle, a scale differing from 1, or the +0x32C value when +0x330 is set -
// unless the transform list's +0x18 byte is set or a 3D individual transform
// exists.
bool has_display_transform2d(const FancyFormatView& format);

// CFancyFormat::HasDisplayTransform3D (0x180030BC0): the same body checks as
// HasDisplayTransform2D (list, translate, converted rotate, unit-12 scales),
// but the common tail returns true for a transform list whose +0x18 byte is
// set or a 3D individual transform, and otherwise only for a set +0x330 with a
// non-zero +0x32C value.
bool has_display_transform3d(const FancyFormatView& format);

// CFancyFormat::HasTransform (0x180375A80): true for a non-empty transform
// list, a translate, a non-zero converted rotate angle, or a scale other than
// 1.0 unit 12; false otherwise.
bool has_transform(const FancyFormatView& format);

// CFancyFormat::GetOpacity (0x1801C79B0): E_POINTER for a null output,
// otherwise the +0x414 float. The DLL writes it as a VT_R4 VARIANT, modeled
// here as a float out; the override-format path (0x1801C7A1C) is not ported.
int get_opacity(const FancyFormatView& format, float* out);

// CFancyFormat::GetVisibility (0x1802ABC00): E_POINTER for a null output,
// otherwise (+3 & 7). The VARIANT is modeled as an int out; the override
// format path (0x1801C7A1C) is not ported.
int get_visibility(const FancyFormatView& format, int* out);

// CFancyFormat::SetOpacity (0x180259E30): clamps the float to [0, 1] with the
// SSE maxss/minss semantics (NaN propagates), stores it at +0x854, and sets bit
// 6 of +0x169 unless the result is exactly 1.0.
void set_opacity(FancyFormatView* format, const float* opacity);

// CFancyFormat::IsPreserve3D (0x18053B1F4): bit 7 of the +0x16C byte.
bool is_preserve3d(const FancyFormatView& format);

// CFancyFormat::IsFigure (0x180524860): false when (+0x173 >> 5) is 1 or the
// byte is below 0x20, true otherwise.
bool is_figure(const FancyFormatView& format);

// CFancyFormat::GetPageBreakInsideAvoid (0x180534AE4): bit 0 of +0x173.
bool get_page_break_inside_avoid(const FancyFormatView& format);

// CFancyFormat::GetNormalizedFlexDirection (0x18042C0F0): without bit 2 of
// +0x52E the low two bits of +0x16B; otherwise, when the +0x174 bits 2-3 are
// 0 or 4, bit 2 of +0x173, else ((+0x173 & 4) | 8) >> 2.
int get_normalized_flex_direction(const FancyFormatView& format);

// CFancyFormat::IsMsLegacyGridContainer (0x1804897A0): (+0x419 & 0x1F) is
// 0x0E and the unsigned (+0x4F - 0x18) is at most 1.
bool is_ms_legacy_grid_container(const FancyFormatView& format);

// CFancyFormat::IsWebkitCompatibleFieldset (0x18031AA08): the tag is 0x27
// (fieldset) and (+0x419 & 0x1F) is 1.
bool is_webkit_compatible_fieldset(const FancyFormatView& format, int tag);

// CFancyFormat::NormalizedDominantBaseline (0x18006D344): true when the
// +0x52A byte has bit 1 and the low 5 bits of the +0x418 byte are non-zero.
bool normalized_dominant_baseline(const FancyFormatView& format);

// CFancyFormat::IsBorderColorVisited (0x1801DB248): bit `index` is set in the
// high nibble of the +0x16B byte: (1 << index) & (byte >> 4).
bool is_border_color_visited(const FancyFormatView& format, int index);

// CFancyFormat::GetLogicalWidth (0x180A45E64): returns the offset (+0x1D4 for
// the width, +0x1DC for the height) selected by
//   a2 != 0: a3 != 0 || (format+2 & 8)
//   a2 == 0: (format+2 & 8) && a3 == 0
int logical_width_offset(const FancyFormatView& format, int a2, int a3);

// CFancyFormat::GetLogicalOverflowX (0x180B83704): the same selector picks the
// low three bits of +0x165 (bits 3..5 when not selected).
int get_logical_overflow_x(const FancyFormatView& format, int a2, int a3);

// CFancyFormat::GetLogicalHeight (0x180A45E24): the complement of
// GetLogicalWidth - +0x1DC when the selector holds, +0x1D4 otherwise.
int logical_height_offset(const FancyFormatView& format, int a2, int a3);

// CFancyFormat::GetLogicalOverflowY (0x180B8373C): the inverse of
// GetLogicalOverflowX - bits 3..5 of +0x165 when the selector holds, the low
// three bits otherwise.
int get_logical_overflow_y(const FancyFormatView& format, int a2, int a3);

// CFancyFormat::GetLogicalClip (0x180A45DDC): the clip field index
// (base + selector) & 3; the field is at +0x264 plus 8 * index.
int logical_clip_index(const FancyFormatView& format, int base, int a3,
                       int a4);

// CBackgroundImage: the deatomized background image list. The DLL has the
// count at +0 and one image cookie dword per entry from +8; the model keeps the
// cookies in a vector (so its size is the count).
struct BackgroundImageListView {
  std::vector<unsigned int> cookies;  // the entries from +8
};

// CFancyFormat::HasBackgroundImage (0x1804BF880): false when the +0x186 atom is
// -1 (no list) or the list has no entry; otherwise true when any cookie is not
// ImgCtxCookie::IsEmpty. The atom deatomization is unported, so the list is
// passed in (null stands for an empty one).
bool has_background_image(const FancyFormatView& format,
                          const BackgroundImageListView* list);

// CFancyFormat::HasBackgroundPropagationBlockingValues (0x1804BF850): true
// when there is a background image, or the +7 byte is neither -1 nor 8.
bool has_background_propagation_blocking_values(
    const FancyFormatView& format, const BackgroundImageListView* list);

// CFancyFormat::HasMaskImage (0x18004C328): the same scan as
// HasBackgroundImage over the +0x192 atom's list: false for no atom or no
// entry, otherwise true when any cookie is not IsEmpty.
bool has_mask_image(const FancyFormatView& format,
                    const BackgroundImageListView* list);

// CFancyFormat::CompareForBackgroundOrVisibilityChange (0x1802B5F08): when the
// +0x668 colors are not RenderEquals, any of the seven +0x670..+0x67E words
// differ, or the +3 bytes differ in their low 3 bits, the descriptor flags
// gain 0x13. Returns the last compared value (the DLL's char result mixes a
// stale upper byte into the final xor; the port returns only the xor).
int compare_for_background_or_visibility_change(
    const FancyFormatView& format, const FancyFormatView& other,
    unsigned int* descriptor_flags);

// CFancyFormat::ComputeShouldUseContentEdgeForContentClipping (0x180527660):
// clears the +0x52C flag 0x80, then sets it and returns 0x80 when the display
// (+0x419 low 5 bits) is 11 - except for tag 61, which only sets it when the
// display is 11 and the element's +0x16C low bits are not 0x50, and tags 101
// and 113, which never set it; tag 216 always sets it.
unsigned char compute_should_use_content_edge_for_content_clipping(
    FancyFormatView* format, const ElementNodeView& element, int tag);

// CFancyFormat::NormalizeCalcWidthAndHeightForTableParts (0x180298E1C): when
// the display (+0x419 low 5 bits) is 2..4, 6 or 7, or the +0x418 low 5 bits
// are one of the table displays that give 9 or 17 after subtracting 9 and
// masking 0xF7, every calc unit (23) at +0x534, +0x53C, +0x554, +0x544,
// +0x55C and +0x54C is reset to unit 0 value 0.
void normalize_calc_width_and_height_for_table_parts(FancyFormatView* format);

// CFancyFormat::GetBorderSpacingPair worker (0x180299AE0): out[0] is the value
// at +0x30C; out[1] is the value at +0x314 when the +0x318 byte is non-zero,
// otherwise the +0x30C value again. Both are stored with AssignmentHelper.
void get_border_spacing_pair(const FancyFormatView& format,
                             UnitValueStorage* out);

// CFancyFormat::SetWhitespace (0x180274184): sets bit 0x40 of +0x57. The
// value argument is never read.
void set_whitespace(FancyFormatView* format, int value);

// CSvgFormat: only the observed fields - three ints at +0x30, +0x34, +0x38
// (the marker references, -1 for none).
struct SvgFormatView {
  int field_30 = -1;  // +0x30
  int field_34 = -1;  // +0x34
  int field_38 = -1;  // +0x38
};

// CSvgFormat::HasMarker (0x18004B57C): false only when all three are -1.
bool has_marker(const SvgFormatView& format);

// CWorldTransform: only the observed fields - the two floats and the flags
// dword.
struct WorldTransformView {
  float field_0 = 0.0f;     // +0
  float field_4 = 0.0f;     // +4
  unsigned int field_8 = 0; // +8
};

// CWorldTransform::GetInverseScaleX (0x18015D6F8): 1.0 / (+4) when bit 30 of
// +8 is set, otherwise 1.0.
float get_inverse_scale_x(const WorldTransformView& transform);

// CWorldTransform::GetInverseScaleY (0x18015D718): the same with +0.
float get_inverse_scale_y(const WorldTransformView& transform);

// CCharFormat: only the observed fields - the flags word at +0, the byte at
// +2 and the flags byte at +0x54.
struct CharFormatView {
  unsigned short flags_0 = 0;   // +0
  unsigned char field_2 = 0;    // +2
  unsigned char field_54 = 0;   // +0x54
  unsigned char field_9f = 0;   // +0x9F
  float field_18 = 0.0f;        // +0x18 (reached through the +8 pointer)
};

// CCharFormat::ShouldSwapSelectionColors (0x1807A9994): with the device-family
// byte 0, a defined color and no high-contrast mode, returns true when the pure
// color ref's squared RGB distance to GetSysColor(14) (window text) is smaller
// than to GetSysColor(13) (highlight text); false otherwise. The environment
// globals and GetSysColor are parameters here.
bool should_swap_selection_colors(const CColorValue& color,
                                  std::uint32_t window_text_color,
                                  std::uint32_t highlight_text_color,
                                  unsigned char device_family_byte,
                                  int high_contrast_mode);

// CssComponentValue: the type at +0, a word at +8 and an eight-byte payload
// at +16 (the DLL reads the payload as a VARIANT from +8).
struct CssComponentValueModel {
  int type = 0;               // +0
  unsigned short field_8 = 0;  // +8
  std::uint64_t payload = 0;   // +16
};

// CssComponentValue::SetFontStyleValue (0x18031B4A4) and SetAngleValue
// (0x180810404): the type must be 0 (the DLL abandons otherwise - the port
// returns false); it becomes 5 (font style) or 3 (angle), the word +8 becomes
// 20 and the payload is the source's first eight bytes. True on success.
bool set_font_style_value(CssComponentValueModel* value, std::uint64_t source);
bool set_angle_value(CssComponentValueModel* value, std::uint64_t source);
// CssComponentValue::SetColorValue (0x1804248C8): as the angle setter with
// the type 4. True on success.
bool set_color_value(CssComponentValueModel* value, std::uint64_t source);

// CssFontStyle: the style enum at +0 (_styleFontStyle) and the angle at +4.
struct CssFontStyleModel {
  int style = 0;      // +0
  float angle = 0.0f; // +4
};

// CStyleSelector: only the observed fields - the flags bytes at +36, +37 and
// +39 and the chain's continuation at +16.
struct StyleSelectorView {
  unsigned char field_24 = 0;              // +36
  unsigned char field_25 = 0;              // +37
  unsigned char field_27 = 0;              // +39
  unsigned int field_32 = 0;               // +32
  const StyleSelectorView* next = nullptr; // +16
};

// CStyleSelector::ContainsActive (0x1803A3200): true when this node's +36
// byte has 0x40 or a following node's does.
bool contains_active(const StyleSelectorView* selector);
// CStyleSelector::ContainsKeyboardActive (0x1803A3230): the same for +37.
bool contains_keyboard_active(const StyleSelectorView* selector);
// CStyleSelector::ContainsFocus (0x1803A55D0): the same for +36 bit 0x20.
bool contains_focus(const StyleSelectorView* selector);

// CStyleSelector::ContainsHover (0x18053F940): the same for +36 bit 0x10.
bool contains_hover(const StyleSelectorView* selector);

// CStyleSelector::ContainsSibling (0x18054A200): true when the +39 high 2
// bits are 2 or 3 (strictly above 0x40) on this node or a following one.
bool contains_sibling(const StyleSelectorView* selector);

// CStyleSelector::ContainsLinkOnlyActive (0x1805641B0) and
// ContainsLinkOnlyHover (0x1805672C4): walks while +39 is below 0x40 and
// either the +36 flag (0x40 / 0x10) is clear or the +32 high word is 0x2;
// true when the chain ends inside that walk, false when a node fails it.
bool contains_link_only_active(const StyleSelectorView* selector);
bool contains_link_only_hover(const StyleSelectorView* selector);

// CStyleSheet import chain: the observed fields - the dword at +40, the dword
// at +148 and the next pointer at +72.
struct StyleSheetImportView {
  unsigned int field_40 = 0;                  // +40
  unsigned int field_148 = 0;                 // +148
  const StyleSheetImportView* next = nullptr; // +72
};

// CStyleSheet::CheckImportStatus (0x18048C488): walks the chain while +40 is
// not 1 and the low word of +148 (sign-extended) equals its high word; a null
// next yields ready state 4 (the DLL calls SetReadyState), a self reference
// stops. Returns 4 or 0.
int check_import_status(const StyleSheetImportView& sheet);

// CStyleSelector::PrecedingParentRequirement (0x1802611A0): advances through
// the chain while the high 2 bits of +39 are non-zero, returning the node
// reached from a node whose value was 1; null when the chain ends or a value
// is 0.
const StyleSelectorView* preceding_parent_requirement(
    const StyleSelectorView* selector);

// CStyleSheet::get_disabled (0x1808358D0): E_POINTER (0x80004003) for a null
// output; otherwise VARIANT_TRUE (-1) when the +128 bit 0 is set, else 0.
int get_disabled(unsigned int field_128, std::int16_t* out);

// CStyleSheet::get_ie9_type (0x180835AF0): the BSTR "text/css" (the BSTR
// allocation is not modeled).
std::u16string get_ie9_type();

// CssFontStyle::CssFontStyle(const tagVARIANT&) (0x18025F820): only VT_LLONG
// (20) is accepted - its eight bytes are the two fields. False otherwise (the
// DLL abandons).
bool font_style_from_variant(CssFontStyleModel* style,
                             unsigned short variant_type,
                             long long variant_value);

// CssFontStyle::CssFontStyle(_styleFontStyle, float) (0x180524A40): stores
// both. Only style 1 or 3 with a zero angle, or style 2, are valid (the DLL
// asserts otherwise - false here).
bool init_font_style(CssFontStyleModel* style, int font_style, float angle);

// CssFontStyle::ItalicAsVariant (0x18056D380) and NormalAsVariant
// (0x1805706D8): the eight-byte VT_LLONG payload of style 1 / 3 with a zero
// angle.
long long italic_as_variant();
long long normal_as_variant();

// CssFontStyle::WriteToCBuffer (0x18080BA14): appends the style's enum name
// (the descriptor table is unported, so the name is passed in), then " %gdeg"
// for an oblique (style 2) angle other than 20.
void write_font_style_to_cbuffer(CBufferModel* out,
                                 const CssFontStyleModel& style,
                                 const char16_t* enum_name);

// CFancyFormat::SetBorderSpacing (0x180552154): AssignmentHelper into the
// +0x30C and +0x314 values.
void set_border_spacing(FancyFormatView* format,
                        const UnitValueStorage& horizontal,
                        const UnitValueStorage& vertical);

// CFancyFormat::SetObjectPosition (0x1807AA0E0), SetPerspectiveOrigin
// (0x1807AA124) and SetScale (0x1807AA168): the count must be 2 (3 for the
// scale) - the DLL abandons otherwise and the port returns false. The values
// are copied into +0x404/+0x40C, +0x33C/+0x344 and +0x3EC/+0x3F4/+0x3FC.
bool set_object_position(FancyFormatView* format, const UnitValueStorage& x,
                         const UnitValueStorage& y, int count);
bool set_perspective_origin(FancyFormatView* format,
                            const UnitValueStorage& x,
                            const UnitValueStorage& y, int count);
bool set_scale(FancyFormatView* format, const UnitValueStorage& x,
               const UnitValueStorage& y, const UnitValueStorage& z,
               int count);

// CCharFormat::NormalizeEditability (0x18052CAC0): for tag 61 (an input) the
// element's +464 dword and for tag 113 (a textarea) its +340 dword receive
// the low two bits of the format's +0x9F byte, and those bits become 1
// (keeping the upper six) when the control is editable - a text-like,
// non-hidden input (tag 61) or a non-readonly textarea (tag 113) with the
// format's +0 flag 0x20 clear - and the element's +172 dword gains 0x20000;
// otherwise the bits are cleared and 0x20000 is removed. Any other tag is
// returned unchanged. Returns the new low byte (the tag for other tags).
char normalize_editability(CharFormatView* format, ElementNodeView* element);

// CCharFormat::GetWritingMode (0x180433EF8): when (+2 & 0x0C) is 4 the base is
// `((~+0x54) >> 6 & 1) | 2`, otherwise `(+0x54 & 0x40) ? 1 : 0`; +0 bit 0x200
// then adds 4.
int get_writing_mode(const CharFormatView& format);

// CCharFormat::IsEditable (0x1802AF978): the low two bits of +0x9F are set.
bool is_editable(const CharFormatView& format);

// CCharFormat::GetFontWeight (0x1802AF570): the float at (+8)+0x18, written as
// a VT_R4 VARIANT; modeled as a float out with E_POINTER for a null output.
int get_font_weight(const CharFormatView& format, float* out);

// CFormatInfo: only the observed fields - three format blocks reached at
// +0x2A8, +0x2B8 and +0x2C0 (the DLL dereferences them without a null check).
// The bytes read are documented at the accessor.
struct FormatInfoView {
  const unsigned char* block_a = nullptr;  // +0x2A8
  const unsigned char* block_b = nullptr;  // +0x2B8
  const unsigned char* block_c = nullptr;  // +0x2C0
};

// CFancyFormat::HasVisitedColor (0x180523BB0): true when block_a[0x9D] has
// bit 2, block_b[3] or block_b[0x167] is negative as a signed byte,
// block_b[0x16B] has any of bits 4..7, or block_c[0xB2] has bit 5, bit 6 or
// bit 7 (the sign test covers the last).
bool has_visited_color(const FormatInfoView& format);

// Css3Calc::EvaluateExpression (0x1802601BC): a one-element calc assigns its
// stored value; otherwise the opcode array is copied and evaluated as a
// postfix stack with the binary-op callback, and a one-element result is
// assigned. Returns 0 on success, E_INVALIDARG when the result is not a
// single value, or the stack evaluator's error.
int evaluate_expression(const std::vector<CalcStackElement>& elements,
                        const CalcEvalContext& ctx, UnitValueStorage* result);

// Css3Calc::EvaluateToUnitValue (0x18080B894): true when
// evaluate_expression succeeds.
bool evaluate_to_unit_value(const std::vector<CalcStackElement>& elements,
                            const CalcEvalContext& ctx,
                            UnitValueStorage* result);

// Tree::ElementNode::ViewportUnitInLayout (0x1802B5C64), the recovered
// selection: vh (16) is the layout height, vw (17) the width, vmin (18) and
// vmax (19) their minimum/maximum, anything else 0. The layout width/height
// query itself (a CMarkup document-layout vtable call) is not modeled, so
// the pair is passed in.
int viewport_unit_in_layout(int unit_type, int width, int height);

// CCharFormat::GetHeightInTwips (0x180478580), the recovered paths: when
// bits 0x30 of the flags at +2 are not 0x20 the height at +8 is returned;
// otherwise the HTML size (convert_twips_to_html_size) is clamped to 1..7
// and, when the size table entry equals the height, the neighbouring table
// value is returned; the fallback is mul_div(height, 5, 6).
bool get_height_in_twips(int flags_2, int height_8, int* out);

// ConvertTwipsToHtmlSize (0x180321060): the HTML font size (1..7) for a twip
// height - the first index of the size table {151, 200, 240, 271, 360, 480}
// whose entry is >= the height, plus one, or 7 past the last entry.
int convert_twips_to_html_size(int twips);

// MulDiv (imported by edgehtml.dll at 0x18147f428): the 64-bit product of
// `number` and `numerator` divided by `denominator`, rounded half away from
// zero, -1 when the denominator is 0 or the result is outside
// [-0x7FFFFFFF, 0x7FFFFFFF]. The rounding was read from Wine's kernelbase
// (Proton), since the DLL only imports it.
int mul_div(int number, int numerator, int denominator);

// CCharFormat::GetExHeightInTwips (0x180158DDC): ex = MulDiv(ctx[1], height,
// ctx[0]) when ctx[0] > 0, and twice the larger of ex and height / 2.
int ex_height_in_twips(int height, int context_0, int context_1);

// The values SFontSizeContext::Init fills from the font cache (its body needs
// CMarkup and CFontCache and is not portable): the font height at +0, the ex
// height at +4 and the ch width at +8.
struct FontSizeContextValues {
  int font_height = 0;  // +0
  int ex_height = 0;    // +4
  int ch_width = 0;     // +8
};

// CCharFormat::GetFontHeightInTwips (0x180158CF0): 1 for units 8..19; em goes
// through get_height_in_twips (flags at +2, height at +8); ex (7) and ch (20)
// use the font-size context through ex_height_in_twips/ch_width_in_twips when
// one is supplied; other units return 1, and a missing context 0.
int get_font_height_in_twips(unsigned char unit_type, int flags_2,
                             int height_8,
                             const FontSizeContextValues* context);

// CCharFormat::GetChWidthInTwips (0x180158E44): MulDiv(ctx[2], height,
// ctx[0]) when positive, else height / 2.
int ch_width_in_twips(int height, int context_0, int context_2);

// The StripState values of the whitespace state machine (0 start, 1 skip
// leading, 2 copy, 3 collapse an interior run, 4 skip trailing, 5 done).
enum class StripState {
  Start = 0,
  SkipLeading = 1,
  Copy = 2,
  Collapse = 3,
  SkipTrailing = 4,
  Done = 5,
};

// DetermineStripState (0x1804AA138): one step of the state machine at
// `position` with `remaining` code units. The flags argument is not read by
// the body.
StripState determine_strip_state(StripState state, int flags,
                                 const char16_t* position,
                                 std::size_t remaining);

// StringStripWhitespace (0x1804A9FA8): strips leading and trailing
// whitespace and collapses interior runs to one space, in place. `*length`
// is updated and the return says whether anything changed.
bool string_strip_whitespace(char16_t* text, std::size_t* length, int flags);

// SzStringStripWhitespace (0x1804A9F60): the null-terminated wrapper - the
// length passed on includes the terminator.
bool sz_string_strip_whitespace(char16_t* text, int flags);

// StringCchCopyW (0x180358110): copies `source` into `destination` while the
// remaining capacity is non-zero and stops at the source null. Always
// null-terminates. Returns 0 on success, STRSAFE_E_INSUFFICIENT_BUFFER
// (0x8007007A) after truncating, and E_INVALIDARG (0x80070057) for a zero or
// oversized capacity (a zero capacity writes nothing, an oversized one writes
// only the null). Css3Calc::GetString calls it with a fixed capacity of 0x80.
int string_cch_copy_w(char16_t* destination, std::size_t size,
                      const char16_t* source);

// CUnitValue::IsScalerUnit (0x1803A9398, from the assembly): unit <= 9,
// unit 12, or units 16..21.
bool is_scaler_unit(int unit_type);

// CUnitValue::ConvertToUnitType (0x1803A9280), the recovered paths: an equal
// unit is a no-op; unit 0 is first set to `100 * a5` px; a target of 0 stores
// 0; from a scaler unit to '%' (10) or '*' (11) stores 10000 or 100; from a
// non-scaler to '%'/'*' converts with MulDiv; both scaler units go through
// convert_to; a non-scaler to a scaler unit converts the `a5` argument.
// Returns false only where the DLL abandons.
bool convert_to_unit_type(UnitValueStorage* value,
                          const CUnitInfoFields& info, int target_unit,
                          int a5, int a6, int a7, int a8);

// CUnitValue::ConvertTo (0x1803A93C0): equal units return the value; px ->
// zzz (8) with 100 * CUnitInfo+8 == +0 clamps to [-1073741823, 0x3FFFFFFF]
// instead of converting; everything else is convert_to_worker_value.
int convert_to(int value, int from_unit, int to_unit,
               const CUnitInfoFields& info, int a5, int a6, int a7, bool a8);

// FormatFloatNumber (0x18026638C): the value is normalized (non-finite to
// +/-FLT_MAX), then printed with %g when it has four or more fractional
// digits, is below 0.0001 in magnitude, or the scaled value leaves the int
// range; otherwise format_shifted_number is used with `scale * (int)value`.
// The %g text comes from the platform CRT (see EVIDENCE for the MSVC
// difference) and is capacity-checked like StringCchPrintfW.
int format_float_number(char16_t* buffer, std::size_t capacity, float value,
                        int scale, int decimals, const char16_t* unit,
                        bool append_unit);

// FormatShiftedNumber (0x180357980): places the decimal point in the decimal
// text of a value (the "<0d>" output of Format) using `decimals` from the
// type descriptor, trims trailing zeros and a trailing point, then either
// appends `unit` or terminates the string. `capacity` bounds every write.
// Returns 0.
int format_shifted_number(char16_t* buffer, std::size_t capacity,
                          const char16_t* number_text, int decimals,
                          const char16_t* unit, bool append_unit);

// A text sink with the OutputStream layout observed in the DLL: `remaining`
// free slots (+0), the total `capacity` (+4), whether it may grow (+8) and
// the accumulated text (written through the +16 pointer into the +24 buffer).
struct OutputBuffer {
  int remaining = 0;
  int capacity = 0;
  bool growable = false;
  std::u16string text;
};

// OutputStream::Put(wchar) (0x180357EDC): writes one code unit, growing the
// buffer by 128 when full and allowed, E_FAIL otherwise.
int output_put_char(OutputBuffer* out, char16_t c);

// FormatDecimal (0x18051CAA0): an optional 'u' selects the unsigned form and
// an optional single digit is the zero-pad width; the argument is then
// written in base 10. `format` advances past the consumed characters.
int format_decimal(const char16_t*& format, OutputBuffer* out,
                   unsigned int argument);

// OutputStream::Put(string) (0x1805229B0): writes a null-terminated string
// through output_put_char; E_FAIL for a null pointer or a full non-growable
// buffer.
int output_put_string(OutputBuffer* out, const char16_t* text);

// FormatHex (0x1802ABE10): the argument as unsigned lowercase hex,
// zero-padded to 8 digits.
int format_hex(OutputBuffer* out, unsigned int argument);

// FormatString (0x180522990): the argument string, or "(null)" for a null
// pointer.
int format_string(OutputBuffer* out, const char16_t* argument);

// FormatColor (0x1807F1A30): '#' then the 24-bit color with its red and blue
// bytes swapped, as lowercase hex padded to 6 digits.
int format_color(OutputBuffer* out, unsigned int color);

// FormatPound3 (0x1807F1C30): '#' then the packed 12-bit form as lowercase
// hex padded to 3 digits.
int format_pound3(OutputBuffer* out, unsigned int value);

// FormatPlural (0x1807F1B70): the remaining format text starts with a
// separator; for a count of 1 the text up to the next separator is emitted,
// otherwise the text after it. The pointer advances past the used part.
int format_plural(const char16_t*& format, OutputBuffer* out, int count);


// FormatGuid (0x1807F1B00): StringFromGUID2 into a 40-code-unit buffer, then
// the stream. StringFromGUID2 is an ole32 import, so the port follows its
// documented form {XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX} (uppercase hex).
int format_guid(OutputBuffer* out, const Guid& guid);

// VFormatWorker (0x180357BE0): walks the format text. '<' followed by one or
// two digits selects a qword argument and a handler keyed by the next
// character ('C' pound3, 'c' color, 'd' decimal, 'p' plural, 's' string,
// 'x' hex; 'g' guid and 'i' resource are reported unsupported), requiring a
// closing '>'; any other character is copied. '<' before a non-digit copies
// the following character. `args` is the qword argument array (the DLL copies
// ten from the varargs list unless flags bit 6 is set). Finally
// (flags & 0xF) + 1 zero code units are written.
int vformat_worker(unsigned flags, OutputBuffer* out,
                   std::u16string_view format, const std::uintptr_t* args);

// The %i argument: the RT_STRING block at +0 (in place of the HINSTANCE,
// which is not modeled) and the string id at +8.
struct FormatRsrcArgument {
  const char16_t* block = nullptr;  // +0
  unsigned int id = 0;             // +8
};

// FormatRsrc (0x1807F1D10): load the argument's resource string with
// load_string_from_block and write it code unit by code unit. Returns the
// load or write error.
int format_rsrc(OutputBuffer* out, const FormatRsrcArgument& argument);

// Format (0x180357B80): sets up a non-growable OutputStream over the caller's
// buffer (remaining = capacity), terminates the last slot, runs VFormatWorker
// and, on error, clears the stream (which only terminates it at the write
// position). The written text is copied back into the buffer, bounded by the
// capacity. Returns the worker's result.
int format_text(unsigned flags, char16_t* buffer, int capacity,
                std::u16string_view format, const std::uintptr_t* args);

// The LoadStringW helper (0x1804A01BC): selects the (id & 0xF)-th
// length-prefixed string of the RT_STRING block ((id >> 4) + 1 - the block is
// fetched by GetResource, which is not modeled and is passed in). Returns the
// string length and text, E_FAIL when the block is missing or the string
// empty.
int load_string_from_block(const char16_t* block, unsigned int id,
                           int* length, const char16_t** text);

// GetResource's validation of the locked resource memory (0x1804A0248): the
// region must be committed, readable (not guarded, executable-only or
// inaccessible), must contain the locked pointer, and the resource size must
// fit the remainder (which itself must be at most 0xFFFFFFFF). The Win32
// lookup and VirtualQuery are passed in.
bool resource_region_is_valid(unsigned int state, unsigned int protect,
                              std::uint64_t base_address,
                              std::uint64_t region_size,
                              std::uint64_t locked,
                              unsigned int resource_size);

// CUnitValue::GetFloatValueInDocPixels (0x180157878): unit type 0 yields 0,
// '%' (10) yields the internal float times `percentage_base` over 100, 13
// yields the internal float, and every other unit goes through
// GetFloatValueInUnits to px. Unit 23 (calc) additionally needs the calc
// evaluation, so it returns false.
bool get_float_value_in_doc_pixels(const UnitValueStorage& value,
                                   const LengthsToResolveUnitValue& lengths,
                                   const CUnitInfoFields& info,
                                   float percentage_base, float* out);

// CUnitInfo::GlobalFromLayoutFl (0x18023444C): value * (layout_unit /
// 2^layout_shift), with the value first zoomed and floored (x + 0.5) when the
// optical zoom flag is set.
float global_from_layout_fl(const CUnitInfoFields& info, int value);

// CUnitInfo::ApplyOpticalZoom (0x180234220): zoom applied when set, then
// floor(x + 0.5) as an int.
int apply_optical_zoom(const CUnitInfoFields& info, float value);

// A D2D_RECT_F.
struct RectF {
  float left = 0.0f;
  float top = 0.0f;
  float right = 0.0f;
  float bottom = 0.0f;
};

// CUnitInfo::DocumentFromDisplay (0x18012BE94): each rect field times
// document_unit / 2^document_shift.
RectF document_from_display(const CUnitInfoFields& info, const RectF& rect);

// CUnitInfo::LayoutFromDocument (0x1801A5B0C): floor(size * layout_doc_unit /
// 2^layout_doc_shift + 0.5) as integers (the DLL bit-casts the ints into the
// float D2D_SIZE_F fields).
struct SizeI {
  int width = 0;
  int height = 0;
};
SizeI layout_from_document(const CUnitInfoFields& info, float width,
                           float height);

struct MediaContext {
  float width = 1024.0f;
  float height = 768.0f;
  bool print = false;
};

// Evaluates a media query list against a simple viewport context
// (all/screen/print, min-width, max-width, min-height, max-height, not/and).
bool media_query_matches(const std::vector<CssToken>& prelude,
                         const MediaContext& context);
// Evaluates @supports conditions for the properties understood by the
// reconstructed style engine.
bool supports_query_matches(const std::vector<CssToken>& prelude);

// CFancyFormat::ComputeCrc (0x180439840): the EHash_SSE2 digest of the first
// 0x6A0 bytes XOR the digest of the 0x128 bytes at +0x748, then XOR the folded
// (+0x6A0) string (all units), the transform list CRC and the folded,
// CharUpperW-uppercased +0x738 and +0x740 strings; masked to 0x3FFFFFFF.
// The object layout is only partly modeled, so the caller passes its bytes
// (at least 0x870), the resolved strings (null for an absent one), the
// transform CRC (null when the +0x870 pointer is null) and the uppercase
// function (CharUpperW is a Win32 import).
unsigned int compute_crc(
    const unsigned char* object, std::size_t size,
    const char16_t* background_string, const unsigned int* transform_crc,
    const char16_t* string_738, const char16_t* string_740,
    const std::function<char16_t(char16_t)>& char_upper_w);

// EHash_SSE2 (0x1804FA980): a 32/64-bit-lane hash of the bytes. For 32 or
// more bytes the SSE2 loop is emulated exactly (64-bit lane adds, shifts and
// XORs, byte interleaves); shorter inputs use the scalar multiply-xor loop.
// The two 128-bit seed constants are read from the DLL's .rdata.
unsigned int ehash_sse2(const unsigned char* data, std::size_t length);

}  // namespace edgehtml
