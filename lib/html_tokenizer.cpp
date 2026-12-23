// SPDX-License-Identifier: MIT
//
// Portable reconstruction of CHtml5Tokenizer from edgehtml.dll
// 11.00.17763.9623. See docs/EVIDENCE.md for function addresses.
#include "edgehtml/html_tokenizer.h"
#include "edgehtml/css_parser.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

namespace edgehtml {

const HtmTagAttributeEntry* attr_from_name_helper(const HtmTagView& tag,
                                                 const char16_t* name) {
  // AttrFromNameHelper (0x180365AB0):
  //   count = this[8]; if (!count) return null;
  //   if (!name) return null;
  //   len = wcslen(name);
  //   for (entry = this + 0x40; count--; entry += 0x38) {
  //     p = entry[0];
  //     if (!p || entry[8] != len) continue;
  //     if (_7csnipre(p, len, name, len)) return entry;
  //   }
  //   return null;
  if (tag.count == 0) return nullptr;
  if (name == nullptr) return nullptr;
  const std::size_t length = std::char_traits<char16_t>::length(name);
  for (std::size_t i = 0; i < tag.count && i < tag.entries.size(); ++i) {
    const HtmTagAttributeEntry& entry = tag.entries[i];
    if (entry.name == nullptr) continue;
    if (entry.length != static_cast<int>(length)) continue;
    if (cs_ni_prefix_equal(entry.name, entry.length, name,
                           static_cast<int>(length))) {
      return &entry;
    }
  }
  return nullptr;
}

bool val_from_name(const HtmTagView& tag, const char16_t* name,
                   const char16_t** out) {
  // ValFromName (0x180C22054):
  //   entry = AttrFromNameHelper(this, name);
  //   if (entry) { *out = entry[0x10]; return true; }
  //   *out = null; return false;
  const HtmTagAttributeEntry* entry = attr_from_name_helper(tag, name);
  if (entry != nullptr) {
    *out = entry->value;
    return true;
  }
  *out = nullptr;
  return false;
}

namespace {

// The NUL-terminated string comparison the DLL inlines (a manual loop over
// both strings). A null pointer is compared as an empty string.
bool same_z_string(const char16_t* a, const char16_t* b) {
  if (a == nullptr) a = u"";
  if (b == nullptr) b = u"";
  while (*a != 0 && *a == *b) {
    ++a;
    ++b;
  }
  return *a == *b;
}

}  // namespace

bool matches(const HtmTagView& tag, const HtmTagView& other) {
  // Matches (0x18018EEF4):
  //   if (this[+4] != a2[+4]) return 0;
  //   if (this->count != a2->count) return 0;
  //   used = HeapAlloc(count); zero it;
  //   for (i = 0; i < this->count; ++i) {
  //     found = 0;
  //     for (j = 0; j < this->count; ++j) {
  //       if (used[j]) continue;
  //       if (e[i].name_len != o[j].name_len) continue;
  //       if (wcscmp(e[i].name, o[j].name)) continue;
  //       used[j] = 1;
  //       if (e[i].value_len != o[j].value_len) { result = 0; break; }
  //       if (e[i].value_len && wcscmp(e[i].value, o[j].value)) {
  //         result = 0; break;
  //       }
  //       found = 1; break;
  //     }
  //     result &= found; if (!result) break;
  //   }
  //   free(used); return result;
  if (tag.field_4 != other.field_4) return false;
  if (tag.count != other.count) return false;
  std::vector<bool> used(other.count, false);
  for (std::size_t i = 0; i < tag.count; ++i) {
    const HtmTagAttributeEntry& entry = tag.entries[i];
    bool found = false;
    for (std::size_t j = 0; j < other.count; ++j) {
      if (used[j]) continue;
      const HtmTagAttributeEntry& candidate = other.entries[j];
      if (entry.length != candidate.length) continue;
      if (!same_z_string(entry.name, candidate.name)) continue;
      used[j] = true;
      if (entry.value_length != candidate.value_length) break;
      if (entry.value_length != 0 &&
          !same_z_string(entry.value, candidate.value)) {
        break;
      }
      found = true;
      break;
    }
    if (!found) return false;
  }
  return true;
}

AtomizeStatus atomize_from_standards_tag_strings(
    HtmTagAtomizeView* tag,
    const std::function<int(const char16_t*)>& tag_atoms,
    const std::function<int(const char16_t*)>& namespace_atoms) {
  // AtomizeFromStandardsTagStrings (0x180C21F6C):
  //   if (!(flags & 0x100)) AssertionFailed();
  //   if (flags & 0x800) AssertionFailed();
  //   if (name && *name) tag_atom = tag_table.AddNameToAtomTableSlow(name);
  //   if (namespace) namespace_atom = ns_table.AddNameToAtomTableSlow(ns);
  //   if (local) local_atom = (namespace == local)
  //                           ? namespace_atom
  //                           : ns_table.AddNameToAtomTableSlow(local);
  //   local_atom_out = local_atom;
  //   flags |= 0x900;
  //   namespace_atom_out = namespace_atom;
  //   tag_atom_out = tag_atom;
  //   return 0x900;
  if ((tag->flags & HtmTagAtomizeView::kHasName) == 0) {
    return AtomizeStatus::missing_name_flag;
  }
  if ((tag->flags & HtmTagAtomizeView::kHasAtoms) != 0) {
    return AtomizeStatus::already_atomized;
  }
  int tag_atom = -1;
  int namespace_atom = -1;
  int local_atom = -1;
  if (tag->name != nullptr && *tag->name != 0) {
    tag_atom = tag_atoms(tag->name);
  }
  if (tag->namespace_name != nullptr) {
    namespace_atom = namespace_atoms(tag->namespace_name);
  }
  if (tag->local_name != nullptr) {
    if (tag->namespace_name == tag->local_name) {
      local_atom = namespace_atom;
    } else {
      local_atom = namespace_atoms(tag->local_name);
    }
  }
  tag->local_atom = local_atom;
  tag->flags |= HtmTagAtomizeView::kAtomized;
  tag->namespace_atom = namespace_atom;
  tag->tag_atom = tag_atom;
  return AtomizeStatus::ok;
}

void atomize_from_strings(
    HtmTagAtomizeView* tag, const char16_t* local_name,
    const char16_t* namespace_name, const char16_t* field_20,
    const std::function<int(const char16_t*)>& tag_atoms,
    const std::function<int(const char16_t*)>& namespace_atoms) {
  // AtomizeFromStrings (0x180C1C0BC), from the assembly:
  //   flags = (flags & 0xF7FF) | 0x100;
  //   this[+0x10] = a3; this[+0x18] = a4; this[+0x20] = a5;
  //   return AtomizeFromStandardsTagStrings(this, doc);
  tag->flags = static_cast<unsigned short>((tag->flags & 0xF7FFu) | 0x100u);
  tag->local_name = local_name;
  tag->namespace_name = namespace_name;
  tag->field_20 = field_20;
  atomize_from_standards_tag_strings(tag, tag_atoms, namespace_atoms);
}
namespace {

#include "html_tokenizer_tables.inc"

constexpr char16_t kReplacement = 0xFFFD;

int compare_aux_to_entry(u16string_view aux, const NamedReferenceEntry& e) {
  const unsigned char* name = reinterpret_cast<const unsigned char*>(e.name);
  std::size_t n = aux.size();
  std::size_t i = 0;
  for (; i < n; ++i) {
    unsigned char c = name[i];
    if (c == 0) return 1;  // aux longer
    if (aux[i] != static_cast<char16_t>(c))
      return aux[i] < static_cast<char16_t>(c) ? -1 : 1;
  }
  if (name[i] != 0) return -1;  // aux shorter
  return 0;
}

const NamedReferenceEntry* find_named_reference(u16string_view aux) {
  std::size_t lo = 0;
  std::size_t hi = kNamedReferenceCount;
  while (lo < hi) {
    std::size_t mid = lo + (hi - lo) / 2;
    int cmp = compare_aux_to_entry(aux, kNamedReferences[mid]);
    if (cmp == 0) return &kNamedReferences[mid];
    if (cmp < 0) hi = mid;
    else lo = mid + 1;
  }
  return nullptr;
}

bool is_ascii_alpha(char16_t c) {
  return (c >= u'A' && c <= u'Z') || (c >= u'a' && c <= u'z');
}
char16_t ascii_lower(char16_t c) {
  return (c >= u'A' && c <= u'Z') ? static_cast<char16_t>(c + 32) : c;
}
bool is_ascii_digit(char16_t c) { return c >= u'0' && c <= u'9'; }
bool is_ascii_hex(char16_t c) {
  c = ascii_lower(c);
  return (c >= u'a' && c <= u'f') || (c >= u'0' && c <= u'9');
}
bool is_tokenizer_whitespace(char16_t c) {
  return c == 9 || c == 10 || c == 12 || c == 32;
}
bool is_reference_whitespace(std::uint32_t cp) {
  return cp == 9 || cp == 10 || cp == 12 || cp == 13 || cp == 32;
}
std::size_t utf16_encode(std::uint32_t cp, char16_t out[2]) {
  if (cp >= 0x10000u) {
    std::uint32_t v = cp - 0x10000u;
    out[0] = static_cast<char16_t>(0xD800u + (v >> 10));
    out[1] = static_cast<char16_t>(0xDC00u + (v & 0x3FFu));
    return 2;
  }
  out[0] = static_cast<char16_t>(cp);
  return 1;
}
std::uint32_t parse_uint_digits(u16string_view s, std::size_t start, std::uint32_t base) {
  std::uint32_t value = 0;
  for (std::size_t i = start; i < s.size(); ++i) {
    char16_t c = s[i];
    std::uint32_t digit = 0;
    if (c >= u'0' && c <= u'9') digit = static_cast<std::uint32_t>(c - u'0');
    else if (c >= u'a' && c <= u'f') digit = static_cast<std::uint32_t>(c - u'a' + 10);
    else if (c >= u'A' && c <= u'F') digit = static_cast<std::uint32_t>(c - u'A' + 10);
    else break;
    if (digit >= base) break;
    std::uint64_t next = static_cast<std::uint64_t>(value) * base + digit;
    if (next > 0xFFFFFFFFull) return 0xFFFFFFFFu;
    value = static_cast<std::uint32_t>(next);
  }
  return value;
}

std::uint32_t validate_numeric_character_reference(std::uint32_t cp, int& error) {
  error = 0;
  if (cp >= 0x80u && cp <= 0x9Fu) {
    cp = kLatin1Mapping[cp - 0x80u];
    error = 1;
  } else if (cp == 0u || (cp >= 0xD800u && cp <= 0xDFFFu) || cp > 0x10FFFFu) {
    cp = kReplacement;
    error = 1;
  }
  if (cp <= 0x1Fu && ((0xFFFFE1FEu >> cp) & 1u) != 0u) error = 1;
  if ((cp >= 0x7Fu && cp <= 0x9Fu) || (cp >= 0xFDD0u && cp <= 0xFDEFu) ||
      ((cp & 0xFFFEu) == 0xFFFEu)) {
    error = 1;
  }
  return cp;
}

bool equals_ascii_ci(u16string_view s, const char* lit) {
  std::size_t i = 0;
  for (; i < s.size() && lit[i] != '\0'; ++i) {
    if (ascii_lower(s[i]) != static_cast<char16_t>(lit[i])) return false;
  }
  return i == s.size() && lit[i] == '\0';
}

}  // namespace

const char* html_token_type_name(HtmlTokenType type) {
  switch (type) {
    case HtmlTokenType::Character: return "Character";
    case HtmlTokenType::StartTag: return "StartTag";
    case HtmlTokenType::EndTag: return "EndTag";
    case HtmlTokenType::Comment: return "Comment";
    case HtmlTokenType::DOCTYPE: return "DOCTYPE";
    case HtmlTokenType::EndOfFile: return "EndOfFile";
  }
  return "Unknown";
}

CHtml5Tokenizer::CHtml5Tokenizer() = default;
CHtml5Tokenizer::CHtml5Tokenizer(HtmlTokenCallback callback)
    : callback_(std::move(callback)) {}

void CHtml5Tokenizer::set_token_callback(HtmlTokenCallback callback) {
  callback_ = std::move(callback);
}

std::size_t CHtml5Tokenizer::state_table_size() { return kStateTableCount; }
const char* CHtml5Tokenizer::state_name(int state) {
  if (state < 0 || static_cast<std::size_t>(state) >= kStateTableCount) return "";
  return kStateTable[state].name;
}
std::uint32_t CHtml5Tokenizer::state_flags(int state) {
  if (state < 0 || static_cast<std::size_t>(state) >= kStateTableCount) return 0;
  return kStateTable[state].flags;
}
std::uint64_t CHtml5Tokenizer::state_handler_address(int state) {
  if (state < 0 || static_cast<std::size_t>(state) >= kStateTableCount) return 0;
  return kStateTable[state].handler_va;
}
std::uint64_t CHtml5Tokenizer::state_eof_handler_address(int state) {
  if (state < 0 || static_cast<std::size_t>(state) >= kStateTableCount) return 0;
  return kStateTable[state].eof_handler_va;
}
std::size_t CHtml5Tokenizer::named_reference_count() { return kNamedReferenceCount; }
std::size_t CHtml5Tokenizer::latin1_control_mapping_count() { return 32; }
std::uint16_t CHtml5Tokenizer::latin1_control_mapping(std::size_t index) {
  if (index >= 32) return 0;
  return kLatin1Mapping[index];
}

CHtml5Tokenizer::PendingAttribute* CHtml5Tokenizer::current_attr() {
  if (!current_tag_.active || current_tag_.attributes.empty()) return nullptr;
  if (current_attribute_ >= current_tag_.attributes.size()) return nullptr;
  return &current_tag_.attributes[current_attribute_];
}

void CHtml5Tokenizer::reset_run() {
  tokens_.clear();
  errors_.clear();
  input_.clear();
  position_ = 0;
  error_offset_ = 0;
  stopped_ = false;
  pending_cr_ = false;
  state_ = static_cast<int>(TokenizerState::Data);
  return_state_ = static_cast<int>(TokenizerState::Data);
  reconsume_ = false;
  replay_ = false;
  buffer_.clear();
  aux_.clear();
  clean_char_continuation_ = true;
  token_started_ = false;
  attr_value_started_ = false;
  attr_name_had_colon_ = false;
  last_element_token_ = false;
  pending_reference_codepoint_ = 0;
  pending_reference_length_ = 0;
  current_tag_ = PendingTag{};
  current_attribute_ = 0;
  last_start_tag_name_.clear();
  have_last_start_tag_ = false;
  incremental_ = false;
  eof_handlers_run_ = false;
  stream_done_ = false;
  token_cursor_ = 0;
}

void CHtml5Tokenizer::emit_token(const HtmlToken& token) {
  tokens_.push_back(token);
  if (callback_) callback_(token);
}

void CHtml5Tokenizer::parse_error(std::uint32_t code) {
  errors_.push_back(TokenizerParseError{code, position_});
}

void CHtml5Tokenizer::clear_buffer() { buffer_.clear(); }

std::vector<HtmlToken> CHtml5Tokenizer::tokenize(u16string_view input,
                                                 TokenizerState initial_state) {
  reset_run();
  state_ = static_cast<int>(initial_state);
  input_.assign(input.begin(), input.end());
  run_parse_loop();
  return tokens_;
}

std::vector<HtmlToken> CHtml5Tokenizer::tokenize(
    u16string_view input, TokenizerState initial_state,
    u16string_view last_start_tag_name) {
  reset_run();
  state_ = static_cast<int>(initial_state);
  last_start_tag_name_.assign(last_start_tag_name.begin(),
                              last_start_tag_name.end());
  have_last_start_tag_ = true;
  last_element_token_ = true;
  input_.assign(input.begin(), input.end());
  run_parse_loop();
  return tokens_;
}

std::vector<HtmlToken> CHtml5Tokenizer::tokenize(u16string_view input,
                                                 int initial_state) {
  if (initial_state < 0 ||
      static_cast<std::size_t>(initial_state) >= kStateTableCount) {
    initial_state = static_cast<int>(TokenizerState::Data);
  }
  return tokenize(input, static_cast<TokenizerState>(initial_state));
}

void CHtml5Tokenizer::process_char() {
  char16_t ch = input_[position_];
  if (!reconsume_) {
    if (ch == u'\n' && pending_cr_) {
      pending_cr_ = false;
      ++position_;
      return;
    }
    pending_cr_ = (ch == u'\r');
  }
  if (ch == 0xFDEFu) ch = kReplacement;
  if (ch == u'\r') ch = u'\n';
  reconsume_ = false;
  error_offset_ = position_;
  dispatch_char(ch);
  if (!reconsume_) ++position_;
}

void CHtml5Tokenizer::run_parse_loop() {
  while (position_ < input_.size() && !stopped_) {
    process_char();
  }
  if (stopped_) {
    stopped_ = false;
    return;
  }
  if ((state_flags(state_) & 1u) != 0) emit_character_token();
  run_eof_handlers();
}

void CHtml5Tokenizer::begin(u16string_view input,
                            TokenizerState initial_state,
                            u16string_view last_start_tag_name) {
  reset_run();
  incremental_ = true;
  state_ = static_cast<int>(initial_state);
  if (!last_start_tag_name.empty()) {
    last_start_tag_name_.assign(last_start_tag_name.begin(),
                                last_start_tag_name.end());
    have_last_start_tag_ = true;
    last_element_token_ = true;
  }
  input_.assign(input.begin(), input.end());
}

void CHtml5Tokenizer::set_last_start_tag_name(u16string_view name) {
  last_start_tag_name_.assign(name.begin(), name.end());
  have_last_start_tag_ = true;
  last_element_token_ = true;
}

bool CHtml5Tokenizer::next_token(HtmlToken* token) {
  if (!incremental_ || token == nullptr) return false;
  while (token_cursor_ >= tokens_.size()) {
    if (stream_done_) return false;
    if (position_ < input_.size() && !stopped_) {
      process_char();
      continue;
    }
    if (!eof_handlers_run_) {
      stopped_ = false;
      if ((state_flags(state_) & 1u) != 0) emit_character_token();
      run_eof_handlers();
      eof_handlers_run_ = true;
    }
    stream_done_ = true;
    break;
  }
  if (token_cursor_ < tokens_.size()) {
    *token = tokens_[token_cursor_++];
    return true;
  }
  return false;
}

void CHtml5Tokenizer::dispatch_char(char16_t ch) {
  switch (static_cast<TokenizerState>(state_)) {
    case TokenizerState::Data:
    case TokenizerState::RCDATAState: data_state(ch, state_); break;
    case TokenizerState::CharacterReferenceInDataState:
    case TokenizerState::CharacterReferenceInRCDATAState:
    case TokenizerState::CharacterReferenceInAttributeValueState:
      character_reference_state(ch); break;
    case TokenizerState::RAWTEXTState:
    case TokenizerState::ScriptDataState:
    case TokenizerState::PLAINTEXTState: rawtext_state(ch, state_); break;
    case TokenizerState::TagOpenState: tag_open_state(ch); break;
    case TokenizerState::EndTagOpenState:
    case TokenizerState::RCDATAEndTagOpenState:
    case TokenizerState::RAWTEXTEndTagOpenState:
    case TokenizerState::ScriptDataEndTagOpenState:
    case TokenizerState::ScriptDataEscapedEndTagOpenState:
      end_tag_open_state(ch, state_); break;
    case TokenizerState::TagNameState: tag_name_state(ch); break;
    case TokenizerState::RCDATALessThanSignState:
    case TokenizerState::RAWTEXTLessThanSignState:
    case TokenizerState::ScriptDataLessThanSignState:
      less_than_sign_state(ch, state_); break;
    case TokenizerState::RCDATAEndTagNameState:
    case TokenizerState::RAWTEXTEndTagNameState:
    case TokenizerState::ScriptDataEndTagNameState:
    case TokenizerState::ScriptDataEscapedEndTagNameState:
      end_tag_name_state(ch, state_); break;
    case TokenizerState::ScriptDataEscapeStartState:
    case TokenizerState::ScriptDataEscapeStartDashState:
      script_escape_start_state(ch, state_); break;
    case TokenizerState::ScriptDataEscapedState:
    case TokenizerState::ScriptDataEscapedDashState:
    case TokenizerState::ScriptDataDoubleEscapedState:
    case TokenizerState::ScriptDataDoubleEscapedDashState:
      script_escaped_state(ch, state_); break;
    case TokenizerState::ScriptDataEscapedDashDashState:
    case TokenizerState::ScriptDataDoubleEscapedDashDashState:
      script_escaped_dash_dash_state(ch, state_); break;
    case TokenizerState::ScriptDataEscapedLessThanSignState:
      script_escaped_less_than_sign_state(ch, state_); break;
    case TokenizerState::ScriptDataDoubleEscapeStartState:
    case TokenizerState::ScriptDataDoubleEscapeEndState:
      script_double_escape_state(ch, state_); break;
    case TokenizerState::ScriptDataDoubleEscapedLessThanSignState:
      script_double_escaped_less_than_sign_state(ch, state_); break;
    case TokenizerState::BeforeAttributeNameState: before_attribute_name_state(ch); break;
    case TokenizerState::AttributeNameState: attribute_name_state(ch); break;
    case TokenizerState::AfterAttributeNameState: after_attribute_name_state(ch); break;
    case TokenizerState::BeforeAttributeValueState: before_attribute_value_state(ch); break;
    case TokenizerState::AttributeValueDoubleQuotedState:
    case TokenizerState::AttributeValueSingleQuotedState:
      attribute_value_quoted_state(ch, state_); break;
    case TokenizerState::AttributeValueUnquotedState: attribute_value_unquoted_state(ch); break;
    case TokenizerState::AfterAttributeValueQuotedState: after_attribute_value_quoted_state(ch); break;
    case TokenizerState::SelfClosingStartTagState: self_closing_start_tag_state(ch); break;
    case TokenizerState::BogusCommentState: bogus_comment_state(ch); break;
    case TokenizerState::MarkupDeclarationOpenState: markup_declaration_open_state(ch); break;
    case TokenizerState::CommentStartState: comment_start_state(ch); break;
    case TokenizerState::CommentStartDashState: comment_start_dash_state(ch); break;
    case TokenizerState::CommentState: comment_state(ch); break;
    case TokenizerState::CommentEndDashState: comment_end_dash_state(ch); break;
    case TokenizerState::CommentEndState: comment_end_state(ch); break;
    case TokenizerState::CommentEndBangState: comment_end_bang_state(ch); break;
    case TokenizerState::DOCTYPEState: doctype_state(ch); break;
    case TokenizerState::BeforeDOCTYPENameState: before_doctype_name_state(ch); break;
    case TokenizerState::DOCTYPENameState: doctype_name_state(ch); break;
    case TokenizerState::AfterDOCTYPENameState: after_doctype_name_state(ch); break;
    case TokenizerState::AfterDOCTYPEPublicKeywordState:
    case TokenizerState::BeforeDOCTYPEPublicIdentifierState:
    case TokenizerState::AfterDOCTYPEPublicIdentifierState:
    case TokenizerState::BetweenDOCTYPEPublicAndSystemIdentifiersState:
    case TokenizerState::AfterDOCTYPESystemKeywordState:
    case TokenizerState::BeforeDOCTYPESystemIdentifierState:
      doctype_keyword_or_identifier_state(ch, state_); break;
    case TokenizerState::DOCTYPEPublicIdentifierDoubleQuotedState:
    case TokenizerState::DOCTYPEPublicIdentifierSingleQuotedState:
    case TokenizerState::DOCTYPESystemIdentifierDoubleQuotedState:
    case TokenizerState::DOCTYPESystemIdentifierSingleQuotedState:
      doctype_quoted_identifier_state(ch, state_); break;
    case TokenizerState::AfterDOCTYPESystemIdentifierState:
      after_doctype_system_identifier_state(ch); break;
    case TokenizerState::BogusDOCTYPEState: bogus_doctype_state(ch); break;
    case TokenizerState::CDataSectionState: cdata_section_state(ch); break;
    case TokenizerState::MSDetectPublicOrSystemKeywordState:
      ms_detect_public_or_system_keyword_state(ch); break;
  }
}

// ---- Character sink helpers ------------------------------------------------

int CHtml5Tokenizer::emit_character_token() {
  token_started_ = false;
  if (!buffer_.empty()) {
    HtmlToken token;
    token.type = HtmlTokenType::Character;
    token.data = buffer_;
    token.whitespace = false;
    emit_token(token);
    buffer_.clear();
  }
  clean_char_continuation_ = true;
  return 0;
}

int CHtml5Tokenizer::push_raw_text(u16string_view span, bool whitespace) {
  HtmlToken token;
  token.type = HtmlTokenType::Character;
  token.data.assign(span.begin(), span.end());
  token.whitespace = whitespace;
  emit_token(token);
  return 0;
}

int CHtml5Tokenizer::handle_whitespace(char16_t ch) {
  if (buffer_.empty()) {
    emit_character_token();
    char16_t one = ch;
    push_raw_text(u16string_view(&one, 1), true);
  } else {
    accumulate_char(ch);
  }
  return 0;
}

void CHtml5Tokenizer::accumulate_char(char16_t ch) {
  buffer_.push_back(ch);
  if (clean_char_continuation_ && ch > 0x7F) clean_char_continuation_ = false;
}

void CHtml5Tokenizer::push_eof_token() {
  HtmlToken token;
  token.type = HtmlTokenType::EndOfFile;
  emit_token(token);
}

// ---- Tag / attribute helpers ----------------------------------------------

void CHtml5Tokenizer::start_element_token(bool end_tag) {
  current_tag_ = PendingTag{};
  current_tag_.active = true;
  current_tag_.is_doctype = false;
  current_tag_.end_tag = end_tag;
  current_attribute_ = 0;
  token_started_ = true;
  attr_value_started_ = false;
  attr_name_had_colon_ = false;
}

void CHtml5Tokenizer::create_attribute() {
  PendingAttribute attr;
  current_tag_.attributes.push_back(attr);
  current_attribute_ = current_tag_.attributes.size() - 1;
  attr_value_started_ = false;
}

void CHtml5Tokenizer::flush_attribute_name() {
  PendingAttribute* attr = current_attr();
  if (attr != nullptr) {
    attr->name = buffer_;
    attr->qualified_name = attr_name_had_colon_;
    if (attr_name_had_colon_) current_tag_.has_qualified_attribute = true;
  }
  buffer_.clear();
  attr_name_had_colon_ = false;
}

void CHtml5Tokenizer::set_attribute_name_literal(u16string_view name) {
  PendingAttribute* attr = current_attr();
  if (attr != nullptr) {
    attr->name.assign(name.begin(), name.end());
    if (attr_name_had_colon_) {
      attr->qualified_name = true;
      current_tag_.has_qualified_attribute = true;
    }
  }
}

void CHtml5Tokenizer::flush_attribute_value() {
  PendingAttribute* attr = current_attr();
  if (attr != nullptr) attr->value = buffer_;
  buffer_.clear();
  attr_value_started_ = false;
}

void CHtml5Tokenizer::start_attribute_value() { attr_value_started_ = true; }

void CHtml5Tokenizer::set_tag_name() {
  current_tag_.name = buffer_;
  buffer_.clear();
}

void CHtml5Tokenizer::create_doctype_tag() {
  current_tag_ = PendingTag{};
  current_tag_.active = true;
  current_tag_.is_doctype = true;
  current_tag_.end_tag = false;
  current_attribute_ = 0;
  token_started_ = true;
  attr_value_started_ = false;
  attr_name_had_colon_ = false;
}

void CHtml5Tokenizer::discard_current_tag() {
  current_tag_ = PendingTag{};
  current_attribute_ = 0;
}

void CHtml5Tokenizer::cleanup_current_tag() { discard_current_tag(); }

void CHtml5Tokenizer::emit_element_token() {
  if (!current_tag_.active) return;
  if (current_tag_.end_tag && !current_tag_.attributes.empty()) {
    parse_error(1421);
  }
  HtmlToken token;
  token.type = current_tag_.end_tag ? HtmlTokenType::EndTag : HtmlTokenType::StartTag;
  token.data = current_tag_.name;
  for (const PendingAttribute& a : current_tag_.attributes) {
    HtmlAttribute out;
    out.name = a.name;
    out.value = a.value;
    out.qualified_name = a.qualified_name;
    token.attributes.push_back(std::move(out));
  }
  token.self_closing = current_tag_.self_closing;
  token.has_qualified_attribute = current_tag_.has_qualified_attribute;
  if (!current_tag_.end_tag) {
    last_start_tag_name_ = token.data;
    have_last_start_tag_ = true;
  }
  emit_token(token);
  discard_current_tag();
  last_element_token_ = true;
}

void CHtml5Tokenizer::emit_comment_token() {
  HtmlToken token;
  token.type = HtmlTokenType::Comment;
  token.data.reserve(buffer_.size() + 7);
  token.data.append(u"<!--");
  token.data.append(buffer_);
  token.data.append(u"-->");
  buffer_.clear();
  emit_token(token);
}

void CHtml5Tokenizer::emit_doctype_token() {
  HtmlToken token;
  token.type = HtmlTokenType::DOCTYPE;
  token.force_quirks = current_tag_.force_quirks;
  for (const PendingAttribute& a : current_tag_.attributes) {
    if (a.name == u"name" && token.data.empty()) {
      token.data = a.value;
    } else if (a.name == u"publicId") {
      token.public_id = a.value;
      token.has_public_id = true;
    } else if (a.name == u"systemId") {
      token.system_id = a.value;
      token.has_system_id = true;
    }
  }
  emit_token(token);
  token_started_ = false;
  cleanup_current_tag();
}

void CHtml5Tokenizer::emit_empty_doctype_token() {
  create_doctype_tag();
  current_tag_.force_quirks = true;
  current_tag_.attributes.clear();
  current_tag_.name.clear();
  emit_doctype_token();
}

// ---- Character reference helpers ------------------------------------------

void CHtml5Tokenizer::begin_character_reference() {
  emit_character_token();
  aux_.clear();
  return_state_ = state_;
  state_ = (state_ == static_cast<int>(TokenizerState::Data)) ? 1 : 3;
}

void CHtml5Tokenizer::begin_attribute_character_reference() {
  aux_.clear();
  return_state_ = state_;
  state_ = 40;
}

void CHtml5Tokenizer::emit_character_reference_result(
    const std::uint32_t (&codepoints)[2], std::size_t leftover_count,
    int cref_state) {
  for (int i = 0; i < 2; ++i) {
    std::uint32_t cp = codepoints[i];
    if (cp == 0) break;
    char16_t units[2];
    std::size_t n = utf16_encode(cp, units);
    if (cref_state == 40) {
      buffer_.append(units, units + n);
    } else {
      push_raw_text(u16string_view(units, n), is_reference_whitespace(cp));
    }
  }
  if (codepoints[0] == 0) buffer_.push_back(u'&');
  if (leftover_count != 0 && leftover_count <= aux_.size()) {
    std::size_t start = aux_.size() - leftover_count;
    buffer_.append(aux_, start, leftover_count);
  }
}

void CHtml5Tokenizer::character_reference_state(char16_t ch) {
  int cref_state = state_;
  int result = consume_character_reference(cref_state, ch);
  if (result == 0) {
    int prev = return_state_;
    return_state_ = state_;
    state_ = prev;
  }
}

int CHtml5Tokenizer::consume_character_reference(int cref_state, char16_t ch) {
  int result = 1;
  std::uint32_t cps[2] = {0u, 0u};
  std::size_t leftover = 0;
  clean_char_continuation_ = false;
  char16_t lower = ascii_lower(ch);

  if (aux_.empty()) {
    char16_t expected = u'&';
    int prev = return_state_;
    if (prev == 37) expected = u'"';
    else if (prev == 38) expected = u'\'';
    else if (prev == 39) expected = u'>';
    if (ch == expected) ch = u'&';
    if (ch == 9 || ch == 10 || ch == 12 || ch == 32 || ch == u'&' || ch == u'<') {
      reconsume_ = true;
      cps[0] = cps[1] = 0;
      emit_character_reference_result(cps, 0, cref_state);
      return 0;
    }
    aux_.push_back(ch);
    return 1;
  }

  if (aux_[0] == u'#') {
    if (aux_.size() == 1) {
      if (!is_ascii_digit(ch) && lower != u'x') {
        parse_error(1400);
        leftover = aux_.size();
        reconsume_ = true;
        cps[0] = cps[1] = 0;
        emit_character_reference_result(cps, leftover, cref_state);
        return 0;
      }
      aux_.push_back(ch);
      return 1;
    }

    bool hex = (aux_[1] == u'x' || aux_[1] == u'X');
    if (!is_ascii_digit(ch)) {
      if (hex && !is_ascii_hex(ch)) {
        if (aux_.size() == 2) {
          parse_error(1401);
          leftover = aux_.size();
          reconsume_ = true;
          cps[0] = cps[1] = 0;
          emit_character_reference_result(cps, leftover, cref_state);
          return 0;
        }
      } else if (!hex) {
        goto numeric_finish;
      } else {
        aux_.push_back(ch);
        return 1;
      }
    } else {
      aux_.push_back(ch);
      return 1;
    }
  numeric_finish:
    if (ch != u';') {
      parse_error(1402);
      reconsume_ = true;
    }
    {
      bool hex = (aux_.size() >= 2 && (aux_[1] == u'x' || aux_[1] == u'X'));
      std::size_t start = hex ? 2 : 1;
      std::uint32_t cp = parse_uint_digits(aux_, start, hex ? 16u : 10u);
      int verr = 0;
      cp = validate_numeric_character_reference(cp, verr);
      if (verr == 1) parse_error(1403);
      cps[0] = cp;
      cps[1] = 0;
      emit_character_reference_result(cps, 0, cref_state);
      return 0;
    }
  }

  bool alnum = (lower >= u'a' && lower <= u'z') || (lower >= u'0' && lower <= u'9');
  if (!alnum || aux_.size() >= 31) {
    result = 1;
    const NamedReferenceEntry* match = find_named_reference(aux_);
    int rejected = 1;
    if (match != nullptr) {
      if (ch == u';' || !match->requires_semicolon) {
        rejected = 0;
        cps[0] = match->codepoint1;
        cps[1] = match->codepoint2;
        result = 0;
      }
    }
    if (rejected == 0 && cref_state == 40 && ch == u'=') {
      result = 1;
      rejected = 1;
      cps[0] = cps[1] = 0;
    }
    std::size_t pending_len = pending_reference_length_;
    if (pending_len != 0) {
      if (rejected == 1) {
        if (cref_state == 40) {
          if (ch == u';') parse_error(1404);
        } else {
          ch = 32;
          cps[0] = pending_reference_codepoint_;
          cps[1] = 0;
          leftover = aux_.size() - pending_len;
          reconsume_ = true;
          result = 0;
        }
      }
    } else {
      if (result == 1) {
        if (ch == u';') parse_error(1404);
      }
    }
    pending_reference_length_ = 0;
    if (ch != u';') {
      if (cref_state != 40) parse_error(1402);
      reconsume_ = true;
    }
    if (result == 0) {
      emit_character_reference_result(cps, leftover, cref_state);
      return 0;
    }
    leftover = aux_.size();
    reconsume_ = true;
    cps[0] = cps[1] = 0;
    emit_character_reference_result(cps, leftover, cref_state);
    return 0;
  }

  if (aux_.size() <= 6) {
    const NamedReferenceEntry* match = find_named_reference(aux_);
    if (match != nullptr && !match->requires_semicolon) {
      pending_reference_codepoint_ = match->codepoint1;
      pending_reference_length_ = aux_.size();
    }
  }
  aux_.push_back(ch);
  return 1;
}

// ---- Core and tag state handlers ------------------------------------------

void CHtml5Tokenizer::data_state(char16_t ch, int state) {
  if (ch == 0) {
    parse_error(1405);
    emit_character_token();
    char16_t out = (state == 2) ? kReplacement : 0;
    push_raw_text(u16string_view(&out, 1), false);
    return;
  }
  if (is_tokenizer_whitespace(ch)) {
    handle_whitespace(ch);
    return;
  }
  if (ch == u'&') {
    emit_character_token();
    aux_.clear();
    return_state_ = state;
    state_ = (state == 0) ? 1 : 3;
    return;
  }
  if (ch == u'<') {
    emit_character_token();
    return_state_ = state;
    state_ = (state == 0) ? 7 : 10;
    return;
  }
  accumulate_char(ch);
}

void CHtml5Tokenizer::rawtext_state(char16_t ch, int state) {
  if (ch == 0) {
    parse_error(1405);
    accumulate_char(kReplacement);
    return;
  }
  if (is_tokenizer_whitespace(ch)) {
    handle_whitespace(ch);
    return;
  }
  if (ch == u'<' && (state == 4 || state == 5)) {
    emit_character_token();
    return_state_ = state;
    state_ = (state == 4) ? 13 : 16;
    return;
  }
  accumulate_char(ch);
}

void CHtml5Tokenizer::tag_open_state(char16_t ch) {
  int old = state_;
  if (ch == u'/') {
    return_state_ = old;
    state_ = 8;
    return;
  }
  if (ch == u'!') {
    return_state_ = old;
    state_ = 44;
    return;
  }
  if (ch == u'?') {
    parse_error(1406);
    return_state_ = old;
    state_ = 43;
    reconsume_ = true;
    return;
  }
  if (is_ascii_alpha(ch)) {
    start_element_token(false);
    buffer_.push_back(ascii_lower(ch));
    return_state_ = old;
    state_ = 9;
    return;
  }
  parse_error(1407);
  push_raw_text(u"<", false);
  return_state_ = old;
  state_ = 0;
  reconsume_ = true;
}

void CHtml5Tokenizer::end_tag_open_state(char16_t ch, int state) {
  if (state == 8) {
    if (ch == u'>') {
      parse_error(1408);
      return_state_ = state;
      state_ = 0;
      return;
    }
    if (is_ascii_alpha(ch)) {
      start_element_token(true);
      buffer_.push_back(ascii_lower(ch));
      return_state_ = state;
      state_ = 9;
      return;
    }
    parse_error(1407);
    return_state_ = state;
    state_ = 43;
    reconsume_ = true;
    return;
  }
  if (is_ascii_alpha(ch)) {
    start_element_token(true);
    buffer_.push_back(ascii_lower(ch));
    aux_.push_back(ch);
    return_state_ = state;
    state_ = (state == 11) ? 12 : (state == 14) ? 15 : (state == 17) ? 18 : 26;
    return;
  }
  push_raw_text(u"</", false);
  reconsume_ = true;
  return_state_ = state;
  state_ = (state == 11) ? 2 : (state == 14) ? 4 : (state == 17) ? 5 : 21;
}

void CHtml5Tokenizer::tag_name_state(char16_t ch) {
  if (ch == 0) {
    parse_error(1405);
    buffer_.push_back(kReplacement);
    return;
  }
  if (is_tokenizer_whitespace(ch)) {
    return_state_ = state_;
    state_ = 33;
    set_tag_name();
    return;
  }
  if (ch == u'/') {
    return_state_ = state_;
    state_ = 42;
    set_tag_name();
    return;
  }
  if (ch == u'>') {
    return_state_ = state_;
    state_ = 0;
    set_tag_name();
    emit_element_token();
    return;
  }
  buffer_.push_back(ascii_lower(ch));
}

void CHtml5Tokenizer::less_than_sign_state(char16_t ch, int state) {
  if (ch == u'!' && state == 16) {
    push_raw_text(u"<!", false);
    return_state_ = state;
    state_ = 19;
    return;
  }
  if (ch == u'/') {
    aux_.clear();
    return_state_ = state;
    state_ = (state == 10) ? 11 : (state == 13) ? 14 : 17;
    return;
  }
  push_raw_text(u"<", false);
  reconsume_ = true;
  return_state_ = state;
  state_ = (state == 10) ? 2 : (state == 13) ? 4 : 5;
}

void CHtml5Tokenizer::end_tag_name_state(char16_t ch, int state) {
  if (is_ascii_alpha(ch)) {
    buffer_.push_back(ascii_lower(ch));
    aux_.push_back(ch);
    return;
  }
  bool appropriate = have_last_start_tag_ && last_element_token_ &&
                     buffer_ == last_start_tag_name_;
  if (appropriate) {
    if (is_tokenizer_whitespace(ch)) {
      set_tag_name();
      return_state_ = state;
      state_ = 33;
      return;
    }
    if (ch == u'/') {
      set_tag_name();
      return_state_ = state;
      state_ = 42;
      return;
    }
    if (ch == u'>') {
      set_tag_name();
      return_state_ = state;
      state_ = 0;
      emit_element_token();
      return;
    }
  }
  push_raw_text(u"</", false);
  push_raw_text(aux_, false);
  aux_.clear();
  buffer_.clear();
  discard_current_tag();
  reconsume_ = true;
  return_state_ = state;
  state_ = (state == 12) ? 2 : (state == 15) ? 4 : (state == 18) ? 5 : 21;
}

void CHtml5Tokenizer::script_escape_start_state(char16_t ch, int state) {
  if (ch == u'-') {
    push_raw_text(u"-", false);
    return_state_ = state;
    state_ = (state == 19) ? 20 : 23;
    return;
  }
  reconsume_ = true;
  return_state_ = state;
  state_ = 5;
}

void CHtml5Tokenizer::script_escaped_state(char16_t ch, int state) {
  if (ch == 0) {
    parse_error(1405);
    accumulate_char(kReplacement);
    if (state == 22) state_ = 21;
    else if (state == 29) state_ = 28;
    return;
  }
  if (is_tokenizer_whitespace(ch)) {
    handle_whitespace(ch);
    if (state == 22) state_ = 21;
    else if (state == 29) state_ = 28;
    return;
  }
  if (ch <= 8) {
    accumulate_char(ch);
    if (state == 22) state_ = 21;
    else if (state == 29) state_ = 28;
    return;
  }
  if (ch == u'-') {
    emit_character_token();
    push_raw_text(u"-", false);
    int old = state;
    return_state_ = old;
    if (old == 21) state_ = 22;
    else if (old == 22) state_ = 23;
    else if (old == 28) state_ = 29;
    else state_ = 30;
    return;
  }
  if (ch == u'<') {
    emit_character_token();
    int old = state;
    return_state_ = old;
    if (old == 21 || old == 22) {
      state_ = 24;
    } else {
      push_raw_text(u"<", false);
      state_ = 31;
    }
    return;
  }
  accumulate_char(ch);
  if (state == 22) state_ = 21;
  else if (state == 29) state_ = 28;
}

void CHtml5Tokenizer::script_escaped_dash_dash_state(char16_t ch, int state) {
  int old = state;
  if (ch == 0) {
    parse_error(1405);
    accumulate_char(kReplacement);
    return_state_ = old;
    state_ = (old == 23) ? 21 : 28;
    return;
  }
  if (is_tokenizer_whitespace(ch)) {
    handle_whitespace(ch);
    return_state_ = old;
    state_ = (old == 23) ? 21 : 28;
    return;
  }
  if (ch == u'-') {
    push_raw_text(u"-", false);
    return;
  }
  if (ch == u'<') {
    return_state_ = old;
    if (old == 23) {
      state_ = 24;
    } else {
      push_raw_text(u"<", false);
      state_ = 31;
    }
    return;
  }
  if (ch == u'>') {
    push_raw_text(u">", false);
    return_state_ = old;
    state_ = 5;
    return;
  }
  accumulate_char(ch);
  return_state_ = old;
  state_ = (old == 23) ? 21 : 28;
}

void CHtml5Tokenizer::script_escaped_less_than_sign_state(char16_t ch, int state) {
  char16_t lower = ascii_lower(ch);
  if (lower == u'/') {
    aux_.clear();
    return_state_ = state;
    state_ = 25;
    return;
  }
  if (lower >= u'a' && lower <= u'z') {
    aux_.clear();
    push_raw_text(u"<", false);
    buffer_.push_back(ch);
    aux_.push_back(lower);
    return_state_ = state;
    state_ = 27;
    return;
  }
  push_raw_text(u"<", false);
  reconsume_ = true;
  return_state_ = state;
  state_ = 21;
}

void CHtml5Tokenizer::script_double_escape_state(char16_t ch, int state) {
  int old = state;
  char16_t lower = ascii_lower(ch);
  if (is_tokenizer_whitespace(ch)) {
    bool match = equals_ascii_ci(aux_, "script");
    int target = match ? ((old == 27) ? 28 : 21) : ((old == 27) ? 21 : 28);
    return_state_ = old;
    state_ = target;
    handle_whitespace(ch);
    return;
  }
  if (ch == u'/' || ch == u'>') {
    bool match = equals_ascii_ci(aux_, "script");
    int target = match ? ((old == 27) ? 28 : 21) : ((old == 27) ? 21 : 28);
    return_state_ = old;
    state_ = target;
    aux_.push_back(ch);
    return;
  }
  if (lower >= u'a' && lower <= u'z') {
    buffer_.push_back(ch);
    aux_.push_back(lower);
    return;
  }
  return_state_ = old;
  reconsume_ = true;
  state_ = (old == 27) ? 21 : 28;
}

void CHtml5Tokenizer::script_double_escaped_less_than_sign_state(char16_t ch, int state) {
  if (ch == u'/') {
    aux_.clear();
    push_raw_text(u"/", false);
    return_state_ = state;
    state_ = 32;
    return;
  }
  reconsume_ = true;
  return_state_ = state;
  state_ = 28;
}

void CHtml5Tokenizer::markup_declaration_open_state(char16_t ch) {
  std::size_t len = buffer_.size();
  char16_t probe = (len != 0) ? buffer_[0] : ch;
  int kind = 0;
  if (probe == u'-' && len < 2) kind = 3;
  else if (probe == u'[' && len < 7) kind = 2;
  else if ((probe == u'D' || probe == u'd') && len < 7) kind = 1;

  auto error = [&]() {
    parse_error(1412);
    return_state_ = state_;
    state_ = 43;
    reconsume_ = true;
  };

  if (len == 0) {
    if (kind == 0) {
      error();
      return;
    }
    buffer_.push_back(ch);
    return;
  }

  if (kind == 1) {
    static const char16_t upper[] = u"DOCTYPE";
    static const char16_t lower[] = u"doctype";
    if (len >= 7 || (ch != upper[len] && ch != lower[len])) {
      error();
      return;
    }
    if (len == 6) {
      buffer_.clear();
      return_state_ = state_;
      state_ = 51;
      return;
    }
    buffer_.push_back(ch);
    return;
  }
  if (kind == 2) {
    static const char16_t cdata[] = u"[CDATA[";
    if (len >= 7 || ch != cdata[len]) {
      error();
      return;
    }
    if (len == 6) {
      buffer_.clear();
      return_state_ = state_;
      state_ = 67;
      return;
    }
    buffer_.push_back(ch);
    return;
  }
  if (kind == 3) {
    if (ch != u'-') {
      error();
      return;
    }
    if (len == 1) {
      buffer_.clear();
      return_state_ = state_;
      state_ = 45;
      return;
    }
    buffer_.push_back(ch);
    return;
  }
  error();
}

// ---- Attribute state handlers ---------------------------------------------

void CHtml5Tokenizer::before_attribute_name_state(char16_t ch) {
  if (is_tokenizer_whitespace(ch)) return;
  if (ch == 0) {
    parse_error(1405);
    ch = kReplacement;
  } else if (ch == u'"' || ch == u'\'' || ch == u'<' || ch == u'=') {
    parse_error(1409);
  } else if (ch == u'/') {
    return_state_ = state_;
    state_ = 42;
    return;
  } else if (ch == u'>') {
    return_state_ = state_;
    state_ = 0;
    emit_element_token();
    return;
  }
  create_attribute();
  buffer_.push_back(ascii_lower(ch));
  return_state_ = state_;
  state_ = 34;
}

void CHtml5Tokenizer::attribute_name_state(char16_t ch) {
  if (ch == 0) {
    parse_error(1405);
    buffer_.push_back(kReplacement);
    return;
  }
  if (is_tokenizer_whitespace(ch)) {
    return_state_ = state_;
    state_ = 35;
    flush_attribute_name();
    return;
  }
  if (ch == u'"' || ch == u'\'' || ch == u'<') {
    parse_error(1409);
    buffer_.push_back(ascii_lower(ch));
    return;
  }
  if (ch == u'/') {
    return_state_ = state_;
    state_ = 42;
    flush_attribute_name();
    return;
  }
  if (ch == u'=') {
    return_state_ = state_;
    state_ = 36;
    flush_attribute_name();
    return;
  }
  if (ch == u'>') {
    return_state_ = state_;
    state_ = 0;
    flush_attribute_name();
    emit_element_token();
    return;
  }
  if (ch == u':') attr_name_had_colon_ = true;
  buffer_.push_back(ascii_lower(ch));
}

void CHtml5Tokenizer::after_attribute_name_state(char16_t ch) {
  if (ch == 0) {
    parse_error(1405);
    ch = kReplacement;
  } else if (is_tokenizer_whitespace(ch)) {
    return;
  } else if (ch == u'"' || ch == u'\'' || ch == u'<') {
    parse_error(1409);
  } else if (ch == u'/') {
    return_state_ = state_;
    state_ = 42;
    return;
  } else if (ch == u'=') {
    return_state_ = state_;
    state_ = 36;
    return;
  } else if (ch == u'>') {
    return_state_ = state_;
    state_ = 0;
    emit_element_token();
    return;
  }
  create_attribute();
  buffer_.push_back(ascii_lower(ch));
  return_state_ = state_;
  state_ = 34;
}

void CHtml5Tokenizer::before_attribute_value_state(char16_t ch) {
  if (ch == 0) {
    parse_error(1405);
    ch = kReplacement;
  } else if (is_tokenizer_whitespace(ch)) {
    return;
  } else if (ch == u'"') {
    return_state_ = state_;
    state_ = 37;
    return;
  } else if (ch == u'\'') {
    return_state_ = state_;
    state_ = 38;
    return;
  } else if (ch == u'&') {
    return_state_ = state_;
    state_ = 39;
    start_attribute_value();
    reconsume_ = true;
    return;
  } else if (ch == u'<' || ch == u'=' || ch == u'`') {
    parse_error(1410);
  } else if (ch == u'>') {
    parse_error(1410);
    return_state_ = state_;
    state_ = 0;
    emit_element_token();
    return;
  }
  start_attribute_value();
  buffer_.push_back(ch);
  return_state_ = state_;
  state_ = 39;
}

void CHtml5Tokenizer::attribute_value_quoted_state(char16_t ch, int state) {
  if ((state == 37 && ch == u'"') || (state == 38 && ch == u'\'')) {
    flush_attribute_value();
    return_state_ = state;
    state_ = 41;
    attr_value_started_ = false;
    return;
  }
  if (ch == u'&') {
    aux_.clear();
    return_state_ = state;
    state_ = 40;
    return;
  }
  if (ch == 0) ch = kReplacement;
  attr_value_started_ = true;
  buffer_.push_back(ch);
}

void CHtml5Tokenizer::attribute_value_unquoted_state(char16_t ch) {
  if (ch == 0) {
    parse_error(1405);
    buffer_.push_back(kReplacement);
    return;
  }
  if (is_tokenizer_whitespace(ch)) {
    flush_attribute_value();
    return_state_ = state_;
    state_ = 33;
    return;
  }
  if (ch == u'"' || ch == u'\'' || ch == u'<' || ch == u'=' || ch == u'`') {
    parse_error(1410);
    buffer_.push_back(ch);
    return;
  }
  if (ch == u'&') {
    aux_.clear();
    return_state_ = state_;
    state_ = 40;
    return;
  }
  if (ch == u'>') {
    return_state_ = state_;
    state_ = 0;
    flush_attribute_value();
    emit_element_token();
    return;
  }
  buffer_.push_back(ch);
}

void CHtml5Tokenizer::after_attribute_value_quoted_state(char16_t ch) {
  if (is_tokenizer_whitespace(ch)) {
    return_state_ = state_;
    state_ = 33;
    return;
  }
  if (ch == u'/') {
    return_state_ = state_;
    state_ = 42;
    return;
  }
  if (ch == u'>') {
    return_state_ = state_;
    state_ = 0;
    emit_element_token();
    return;
  }
  parse_error(1423);
  return_state_ = state_;
  reconsume_ = true;
  state_ = 33;
}

void CHtml5Tokenizer::self_closing_start_tag_state(char16_t ch) {
  if (ch == u'>') {
    current_tag_.self_closing = true;
    return_state_ = state_;
    state_ = 0;
    emit_element_token();
    return;
  }
  parse_error(1422);
  return_state_ = state_;
  state_ = 33;
  reconsume_ = true;
}

void CHtml5Tokenizer::bogus_comment_state(char16_t ch) {
  char16_t out = (ch == 0) ? kReplacement : ch;
  if (ch == u'>') {
    return_state_ = state_;
    state_ = 0;
    emit_comment_token();
    return;
  }
  buffer_.push_back(out);
}

// ---- Comment state handlers -----------------------------------------------

void CHtml5Tokenizer::comment_start_state(char16_t ch) {
  int old = state_;
  if (ch == 0) {
    parse_error(1405);
    buffer_.push_back(kReplacement);
    return_state_ = old;
    state_ = 47;
    return;
  }
  if (ch == u'-') {
    return_state_ = old;
    state_ = 46;
    return;
  }
  if (ch == u'>') {
    parse_error(1413);
    emit_comment_token();
    return_state_ = old;
    state_ = 0;
    return;
  }
  buffer_.push_back(ch);
  return_state_ = old;
  state_ = 47;
}

void CHtml5Tokenizer::comment_start_dash_state(char16_t ch) {
  int old = state_;
  if (ch == u'-') {
    return_state_ = old;
    state_ = 49;
    return;
  }
  if (ch == u'>') {
    parse_error(1413);
    return_state_ = old;
    state_ = 0;
    emit_comment_token();
    return;
  }
  char16_t out = ch;
  if (ch == 0) {
    parse_error(1405);
    out = kReplacement;
  }
  buffer_.push_back(u'-');
  buffer_.push_back(out);
  return_state_ = old;
  state_ = 47;
}

void CHtml5Tokenizer::comment_state(char16_t ch) {
  if (ch == u'-') {
    return_state_ = state_;
    state_ = 48;
    return;
  }
  buffer_.push_back((ch == 0) ? kReplacement : ch);
}

void CHtml5Tokenizer::comment_end_dash_state(char16_t ch) {
  int old = state_;
  if (ch == u'-') {
    return_state_ = old;
    state_ = 49;
    return;
  }
  char16_t out = ch;
  if (ch == 0) {
    parse_error(1405);
    out = kReplacement;
  }
  buffer_.push_back(u'-');
  buffer_.push_back(out);
  return_state_ = old;
  state_ = 47;
}

void CHtml5Tokenizer::comment_end_state(char16_t ch) {
  int old = state_;
  if (ch == 0) {
    parse_error(1405);
    buffer_.push_back(u'-');
    buffer_.push_back(u'-');
    buffer_.push_back(kReplacement);
    return_state_ = old;
    state_ = 47;
    return;
  }
  if (ch == u'!') {
    parse_error(1414);
    return_state_ = old;
    state_ = 50;
    return;
  }
  if (ch == u'-') {
    parse_error(1415);
    buffer_.push_back(u'-');
    return;
  }
  if (ch == u'>') {
    return_state_ = old;
    state_ = 0;
    emit_comment_token();
    return;
  }
  parse_error(1416);
  buffer_.push_back(u'-');
  buffer_.push_back(u'-');
  buffer_.push_back(ch);
  return_state_ = old;
  state_ = 47;
}

void CHtml5Tokenizer::comment_end_bang_state(char16_t ch) {
  int old = state_;
  if (ch == 0) {
    parse_error(1416);
    buffer_.push_back(u'-');
    buffer_.push_back(u'-');
    buffer_.push_back(u'!');
    buffer_.push_back(kReplacement);
    return_state_ = old;
    state_ = 47;
    return;
  }
  if (ch == u'-') {
    buffer_.push_back(u'-');
    buffer_.push_back(u'-');
    buffer_.push_back(u'!');
    return_state_ = old;
    state_ = 48;
    return;
  }
  if (ch == u'>') {
    return_state_ = old;
    state_ = 0;
    emit_comment_token();
    return;
  }
  parse_error(1416);
  buffer_.push_back(u'-');
  buffer_.push_back(u'-');
  buffer_.push_back(u'!');
  buffer_.push_back(ch);
  return_state_ = old;
  state_ = 47;
}

// ---- DOCTYPE and CDATA state handlers -------------------------------------

void CHtml5Tokenizer::doctype_state(char16_t ch) {
  if (!is_tokenizer_whitespace(ch)) {
    parse_error(1418);
    reconsume_ = true;
  }
  return_state_ = state_;
  state_ = 52;
}

void CHtml5Tokenizer::before_doctype_name_state(char16_t ch) {
  if (is_tokenizer_whitespace(ch)) return;
  if (ch == u'>') {
    parse_error(1418);
    return_state_ = state_;
    state_ = 0;
    emit_empty_doctype_token();
    return;
  }
  if (ch == 0) {
    parse_error(1405);
    ch = kReplacement;
  }
  return_state_ = state_;
  state_ = 53;
  create_doctype_tag();
  create_attribute();
  set_attribute_name_literal(u"name");
  buffer_.push_back(ascii_lower(ch));
}

void CHtml5Tokenizer::doctype_name_state(char16_t ch) {
  if (ch == 0) {
    parse_error(1405);
    buffer_.push_back(kReplacement);
    return;
  }
  if (is_tokenizer_whitespace(ch)) {
    return_state_ = state_;
    state_ = 54;
    flush_attribute_value();
    return;
  }
  if (ch == u'>') {
    return_state_ = state_;
    state_ = 0;
    flush_attribute_value();
    emit_doctype_token();
    return;
  }
  buffer_.push_back(ascii_lower(ch));
}

void CHtml5Tokenizer::after_doctype_name_state(char16_t ch) {
  if (is_tokenizer_whitespace(ch)) return;
  if (ch == u'>') {
    return_state_ = state_;
    state_ = 0;
    emit_doctype_token();
    return;
  }
  return_state_ = state_;
  state_ = 68;
  reconsume_ = true;
}

void CHtml5Tokenizer::doctype_keyword_or_identifier_state(char16_t ch, int state) {
  bool v6 = (state == 55 || state == 59 || state == 61);
  bool v7 = (state == 55 || state == 56);
  if (is_tokenizer_whitespace(ch)) {
    if (v6) {
      return_state_ = state;
      if (state == 59) state_ = 60;
      else if (state == 55 || state == 56) state_ = 56;
      else state_ = 62;
    }
    return;
  }
  if (ch == u'"' || ch == u'\'') {
    if (v6) parse_error(1420);
    int target = (ch == u'"') ? (v7 ? 57 : 63) : (v7 ? 58 : 64);
    return_state_ = state;
    state_ = target;
    create_attribute();
    set_attribute_name_literal(v7 ? u"publicId" : u"systemId");
    return;
  }
  if (ch == u'>') {
    if (!(state == 59 || state == 60)) {
      parse_error(1418);
      current_tag_.force_quirks = true;
    }
    return_state_ = state;
    state_ = 0;
    emit_doctype_token();
    return;
  }
  parse_error(1418);
  current_tag_.force_quirks = true;
  clear_buffer();
  return_state_ = state;
  state_ = 66;
}

void CHtml5Tokenizer::doctype_quoted_identifier_state(char16_t ch, int state) {
  bool doubleq = (state == 57 || state == 63);
  if ((doubleq && ch == u'"') || (!doubleq && ch == u'\'')) {
    return_state_ = state;
    state_ = (state == 57 || state == 58) ? 59 : 65;
    flush_attribute_value();
    return;
  }
  if (ch == u'>') {
    parse_error(1418);
    return_state_ = state;
    state_ = 0;
    flush_attribute_value();
    emit_doctype_token();
    return;
  }
  if (ch == 0) {
    parse_error(1405);
    ch = kReplacement;
  }
  buffer_.push_back(ch);
}

void CHtml5Tokenizer::after_doctype_system_identifier_state(char16_t ch) {
  if (is_tokenizer_whitespace(ch)) return;
  if (ch == u'>') {
    return_state_ = state_;
    state_ = 0;
    emit_doctype_token();
    return;
  }
  parse_error(1418);
  clear_buffer();
  return_state_ = state_;
  state_ = 66;
}

void CHtml5Tokenizer::bogus_doctype_state(char16_t ch) {
  if (ch == u'>') {
    return_state_ = state_;
    state_ = 0;
    emit_doctype_token();
  }
}

void CHtml5Tokenizer::ms_detect_public_or_system_keyword_state(char16_t ch) {
  std::size_t len = buffer_.size();
  char16_t probe = (len != 0) ? buffer_[0] : ch;
  int kind = 0;
  if ((probe == u'P' || probe == u'p') && len < 6) kind = 1;
  else if ((probe == u'S' || probe == u's') && len < 6) kind = 2;
  auto fail = [&]() {
    parse_error(1419);
    current_tag_.force_quirks = true;
    clear_buffer();
    return_state_ = state_;
    state_ = 66;
  };
  if (len == 0) {
    if (kind == 0) {
      fail();
      return;
    }
    buffer_.push_back(ch);
    return;
  }
  if (kind == 1) {
    static const char16_t upper[] = u"PUBLIC";
    static const char16_t lower[] = u"public";
    if (len >= 6 || (ch != upper[len] && ch != lower[len])) {
      fail();
      return;
    }
    if (len == 5) {
      clear_buffer();
      return_state_ = state_;
      state_ = 55;
      return;
    }
    buffer_.push_back(ch);
    return;
  }
  if (kind == 2) {
    static const char16_t upper[] = u"SYSTEM";
    static const char16_t lower[] = u"system";
    if (len >= 6 || (ch != upper[len] && ch != lower[len])) {
      fail();
      return;
    }
    if (len == 5) {
      clear_buffer();
      return_state_ = state_;
      state_ = 61;
      return;
    }
    buffer_.push_back(ch);
    return;
  }
  fail();
}

void CHtml5Tokenizer::cdata_section_state(char16_t ch) {
  if (ch == 0) {
    emit_character_token();
    char16_t out = 0;
    push_raw_text(u16string_view(&out, 1), false);
    return;
  }
  if (ch == u']') {
    bool exactly_one = (buffer_.size() == 1 && buffer_[0] == u']');
    if (!exactly_one) emit_character_token();
    accumulate_char(u']');
    return;
  }
  if (ch == u'>') {
    bool terminator = (buffer_.size() == 2 && buffer_[0] == u']' && buffer_[1] == u']');
    if (terminator) {
      buffer_.clear();
      return_state_ = state_;
      state_ = 0;
    } else {
      accumulate_char(u'>');
    }
    emit_character_token();
    return;
  }
  accumulate_char(ch);
}

// ---- EOF handlers ---------------------------------------------------------

void CHtml5Tokenizer::data_eof_handler() {
  emit_character_token();
  push_eof_token();
}

void CHtml5Tokenizer::character_reference_eof_handler() {
  int result = consume_character_reference(state_, u'&');
  (void)result;
  int prev = return_state_;
  reconsume_ = true;
  return_state_ = state_;
  state_ = prev;
}

void CHtml5Tokenizer::reconsume_in_script_data_eof_handler() {
  return_state_ = state_;
  reconsume_ = true;
  state_ = 5;
}

void CHtml5Tokenizer::bogus_comment_eof_handler() {
  parse_error(1411);
  emit_comment_token();
  int old = state_;
  state_ = 0;
  return_state_ = old;
  reconsume_ = true;
}

void CHtml5Tokenizer::parse_error_emit_reconsume_eof_handler() {
  parse_error(1411);
  int old = state_;
  state_ = 0;
  return_state_ = old;
  reconsume_ = true;
}

void CHtml5Tokenizer::parse_error_reconsume_eof_handler() {
  parse_error(1411);
  clear_buffer();
  int old = state_;
  state_ = 0;
  return_state_ = old;
  reconsume_ = true;
}

void CHtml5Tokenizer::end_tag_name_eof_handler() {
  push_raw_text(u"</", false);
  push_raw_text(aux_, false);
  clear_buffer();
  int old = state_;
  reconsume_ = true;
  int target = (old == 12) ? 2 : (old == 15) ? 4 : (old == 18) ? 5 : 21;
  return_state_ = old;
  state_ = target;
}

void CHtml5Tokenizer::end_tag_open_eof_handler() {
  int old = state_;
  if (old == 8) {
    parse_error(1411);
    state_ = 0;
    return_state_ = old;
    reconsume_ = true;
    push_raw_text(u"</", false);
    return;
  }
  push_raw_text(u"</", false);
  reconsume_ = true;
  int target = (old == 11) ? 2 : (old == 14) ? 4 : (old == 17) ? 5 : 21;
  return_state_ = old;
  state_ = target;
}

void CHtml5Tokenizer::less_than_sign_eof_handler() {
  push_raw_text(u"<", false);
  int old = state_;
  reconsume_ = true;
  int target = (old == 10) ? 2 : (old == 13) ? 4 : (old == 16) ? 5 : 21;
  return_state_ = old;
  state_ = target;
}

void CHtml5Tokenizer::tag_open_eof_handler() {
  parse_error(1411);
  int old = state_;
  state_ = 0;
  return_state_ = old;
  reconsume_ = true;
  push_raw_text(u"<", false);
}

void CHtml5Tokenizer::flush_attr_value_doctype_eof_handler() {
  parse_error(1411);
  current_tag_.force_quirks = true;
  flush_attribute_value();
  emit_doctype_token();
  int old = state_;
  state_ = 0;
  return_state_ = old;
  reconsume_ = true;
}

void CHtml5Tokenizer::emit_token_doctype_eof_handler() {
  parse_error(1411);
  current_tag_.force_quirks = true;
  emit_doctype_token();
  clear_buffer();
  int old = state_;
  state_ = 0;
  return_state_ = old;
  reconsume_ = true;
}

void CHtml5Tokenizer::empty_doctype_eof_handler() {
  parse_error(1411);
  emit_empty_doctype_token();
  clear_buffer();
  int old = state_;
  state_ = 0;
  return_state_ = old;
  reconsume_ = true;
}

void CHtml5Tokenizer::cdata_section_eof_handler() {
  emit_character_token();
  int old = state_;
  state_ = 0;
  return_state_ = old;
  reconsume_ = true;
}

void CHtml5Tokenizer::run_eof_handlers() {
  while (true) {
    reconsume_ = false;
    switch (state_) {
      case 0:
      case 2:
      case 4:
      case 5:
      case 6:
        data_eof_handler();
        break;
      case 1:
      case 3:
      case 40:
        character_reference_eof_handler();
        break;
      case 7:
        tag_open_eof_handler();
        break;
      case 8:
      case 11:
      case 14:
      case 17:
      case 25:
        end_tag_open_eof_handler();
        break;
      case 9:
      case 22:
      case 23:
      case 29:
      case 30:
      case 31:
      case 33:
      case 34:
      case 35:
      case 36:
      case 37:
      case 38:
      case 39:
      case 41:
      case 42:
        parse_error_reconsume_eof_handler();
        break;
      case 10:
      case 13:
      case 16:
      case 24:
        less_than_sign_eof_handler();
        break;
      case 12:
      case 15:
      case 18:
      case 26:
        end_tag_name_eof_handler();
        break;
      case 19:
      case 20:
        reconsume_in_script_data_eof_handler();
        break;
      case 21:
      case 27:
      case 28:
      case 32:
        parse_error_emit_reconsume_eof_handler();
        break;
      case 43:
      case 44:
      case 45:
      case 46:
      case 47:
      case 48:
      case 49:
      case 50:
        bogus_comment_eof_handler();
        break;
      case 51:
      case 52:
        empty_doctype_eof_handler();
        break;
      case 53:
        flush_attr_value_doctype_eof_handler();
        break;
      case 54:
      case 55:
      case 56:
      case 57:
      case 58:
      case 59:
      case 60:
      case 61:
      case 62:
      case 63:
      case 64:
      case 65:
      case 66:
      case 68:
        emit_token_doctype_eof_handler();
        break;
      case 67:
        cdata_section_eof_handler();
        break;
      default:
        parse_error_reconsume_eof_handler();
        break;
    }
    if (!reconsume_) break;
  }
}

}  // namespace edgehtml
