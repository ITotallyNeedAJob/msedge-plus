// SPDX-License-Identifier: MIT
//
// Portable reconstruction of CHtml5Tokenizer from edgehtml.dll
// 11.00.17763.9623 (Windows 10 1809). State indices, the 69-entry state table,
// the 2,125-entry named character reference table and the 32-entry Latin-1
// control mapping are extracted from the shipped PE image; see
// docs/EVIDENCE.md and lib/html_tokenizer_tables.inc.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "edgehtml/types.h"

namespace edgehtml {

// CHtml5Tokenizer::TokenizerState, values 0..68 exactly as stored in
// s_TokenizerStateTable (0x1816eaf70, stride 32 bytes) and dispatched through
// off_1816eaf78.
enum class TokenizerState : int {
  Data = 0,
  CharacterReferenceInDataState = 1,
  RCDATAState = 2,
  CharacterReferenceInRCDATAState = 3,
  RAWTEXTState = 4,
  ScriptDataState = 5,
  PLAINTEXTState = 6,
  TagOpenState = 7,
  EndTagOpenState = 8,
  TagNameState = 9,
  RCDATALessThanSignState = 10,
  RCDATAEndTagOpenState = 11,
  RCDATAEndTagNameState = 12,
  RAWTEXTLessThanSignState = 13,
  RAWTEXTEndTagOpenState = 14,
  RAWTEXTEndTagNameState = 15,
  ScriptDataLessThanSignState = 16,
  ScriptDataEndTagOpenState = 17,
  ScriptDataEndTagNameState = 18,
  ScriptDataEscapeStartState = 19,
  ScriptDataEscapeStartDashState = 20,
  ScriptDataEscapedState = 21,
  ScriptDataEscapedDashState = 22,
  ScriptDataEscapedDashDashState = 23,
  ScriptDataEscapedLessThanSignState = 24,
  ScriptDataEscapedEndTagOpenState = 25,
  ScriptDataEscapedEndTagNameState = 26,
  ScriptDataDoubleEscapeStartState = 27,
  ScriptDataDoubleEscapedState = 28,
  ScriptDataDoubleEscapedDashState = 29,
  ScriptDataDoubleEscapedDashDashState = 30,
  ScriptDataDoubleEscapedLessThanSignState = 31,
  ScriptDataDoubleEscapeEndState = 32,
  BeforeAttributeNameState = 33,
  AttributeNameState = 34,
  AfterAttributeNameState = 35,
  BeforeAttributeValueState = 36,
  AttributeValueDoubleQuotedState = 37,
  AttributeValueSingleQuotedState = 38,
  AttributeValueUnquotedState = 39,
  CharacterReferenceInAttributeValueState = 40,
  AfterAttributeValueQuotedState = 41,
  SelfClosingStartTagState = 42,
  BogusCommentState = 43,
  MarkupDeclarationOpenState = 44,
  CommentStartState = 45,
  CommentStartDashState = 46,
  CommentState = 47,
  CommentEndDashState = 48,
  CommentEndState = 49,
  CommentEndBangState = 50,
  DOCTYPEState = 51,
  BeforeDOCTYPENameState = 52,
  DOCTYPENameState = 53,
  AfterDOCTYPENameState = 54,
  AfterDOCTYPEPublicKeywordState = 55,
  BeforeDOCTYPEPublicIdentifierState = 56,
  DOCTYPEPublicIdentifierDoubleQuotedState = 57,
  DOCTYPEPublicIdentifierSingleQuotedState = 58,
  AfterDOCTYPEPublicIdentifierState = 59,
  BetweenDOCTYPEPublicAndSystemIdentifiersState = 60,
  AfterDOCTYPESystemKeywordState = 61,
  BeforeDOCTYPESystemIdentifierState = 62,
  DOCTYPESystemIdentifierDoubleQuotedState = 63,
  DOCTYPESystemIdentifierSingleQuotedState = 64,
  AfterDOCTYPESystemIdentifierState = 65,
  BogusDOCTYPEState = 66,
  CDataSectionState = 67,
  MSDetectPublicOrSystemKeywordState = 68,
};

enum class HtmlTokenType {
  Character,
  StartTag,
  EndTag,
  Comment,
  DOCTYPE,
  EndOfFile,
};

const char* html_token_type_name(HtmlTokenType type);

struct HtmlAttribute {
  u16string name;
  u16string value;
  // CHtmlTag attr+48 / tag flag 0x200: attribute name contained ':'
  // (AttributeNameState sets the flag on U+003A; FlushAttrName propagates it).
  bool qualified_name = false;
};

// CHtmTag: only the fields AttrFromNameHelper reads - the attribute count at
// +8 and the attribute records at +0x40 (0x38 bytes each; the name pointer at
// +0 and its length at +8).
struct HtmTagAttributeEntry {
  const char16_t* name = nullptr;   // +0
  int length = 0;                  // +8 (the name's length)
  const char16_t* value = nullptr;  // +0x10
  int value_length = 0;            // +0x18
};
struct HtmTagView {
  int field_4 = 0;                            // +4
  unsigned short count = 0;                   // +8
  std::vector<HtmTagAttributeEntry> entries;  // +0x40
};

// CHtmTag::AttrFromNameHelper (0x180365AB0): the first attribute whose length
// equals the name's and whose text matches it case-insensitively, or null
// (also for no attributes or a null name).
const HtmTagAttributeEntry* attr_from_name_helper(const HtmTagView& tag,
                                                 const char16_t* name);

// CHtmTag::ValFromName (0x180C22054): the first matching attribute's value
// (+0x10) and true, or a null output and false.
bool val_from_name(const HtmTagView& tag, const char16_t* name,
                   const char16_t** out);

// CHtmTag::Matches (0x18018EEF4): the dword at +4 must be equal and the
// attribute counts must be equal; then every attribute of `tag` must find a
// distinct, not yet used attribute of `other` with the same name length, the
// same (null-terminated) name, the same value length and - when the value
// length is non-zero - the same value text. A null name or value is compared
// as an empty string (the DLL would dereference it).
bool matches(const HtmTagView& tag, const HtmTagView& other);

// CHtmTag name atomization: the flag word (+0), the tag name (+8), the local
// name (+0x10), the namespace (+0x18) and the atom outputs (the DLL stores the
// local atom at +0x10, the namespace atom at +0x14 and the tag atom at +0x18,
// overwriting the pointers - kept as separate members here).
struct HtmTagAtomizeView {
  static constexpr unsigned short kHasName = 0x100;   // checked by the DLL
  static constexpr unsigned short kHasAtoms = 0x800;  // checked by the DLL
  static constexpr unsigned short kAtomized = 0x900;  // set on success
  unsigned short flags = 0;                 // +0
  const char16_t* name = nullptr;           // +8
  const char16_t* local_name = nullptr;     // +0x10
  const char16_t* namespace_name = nullptr; // +0x18
  const char16_t* field_20 = nullptr;     // +0x20
  int local_atom = -1;                     // +0x10 output
  int namespace_atom = -1;                 // +0x14 output
  int tag_atom = -1;                       // +0x18 output
};

// The DLL's return code from a successful atomization.
constexpr int kAtomizeFromStandardsTagStringsResult = 0x900;

// The DLL abandons on these; the port reports them instead.
enum class AtomizeStatus {
  ok,
  missing_name_flag,  // flag 0x100 clear
  already_atomized,   // flag 0x800 set
};

// CHtmTag::AtomizeFromStandardsTagStrings (0x180C21F6C): the tag name is
// atomized in the tag table, the namespace in the namespace table, and the
// local name in the namespace table (reusing the namespace atom when the two
// pointers are equal). Missing or empty names leave -1. On success the flags
// gain 0x900.
AtomizeStatus atomize_from_standards_tag_strings(
    HtmTagAtomizeView* tag,
    const std::function<int(const char16_t*)>& tag_atoms,
    const std::function<int(const char16_t*)>& namespace_atoms);

// CHtmTag::AtomizeFromStrings (0x180C1C0BC): clears flag 0x800, sets flag
// 0x100, stores the local name at +0x10, the namespace at +0x18 and the third
// string at +0x20, then runs AtomizeFromStandardsTagStrings (the doc is the
// unmodeled atom-table owner).
void atomize_from_strings(
    HtmTagAtomizeView* tag, const char16_t* local_name,
    const char16_t* namespace_name, const char16_t* field_20,
    const std::function<int(const char16_t*)>& tag_atoms,
    const std::function<int(const char16_t*)>& namespace_atoms);

struct HtmlToken {
  HtmlTokenType type = HtmlTokenType::Character;

  // Character: the emitted text span.
  // Comment: the full comment token text ("<!--" + body + "-->") constructed
  // by EmitCommentToken (0x1804f7dc8) for sink slot +32, token type 237.
  // DOCTYPE: doctype name ("name" attribute value).
  // StartTag/EndTag: lowercase tag name.
  u16string data;

  // Attributes for StartTag/EndTag. DOCTYPE attributes are exposed through
  // public_id/system_id below, matching the "name"/"publicId"/"systemId"
  // CHtmTag attributes created by the DOCTYPE states.
  std::vector<HtmlAttribute> attributes;

  bool self_closing = false;   // tag flag bit 1
  bool force_quirks = false;   // tag flag 0x2000 (DOCTYPE)
  bool has_qualified_attribute = false;  // tag flag 0x200 (any ':' attr name)

  // Character sink whitespace flag (sink slot +8, a3 argument).
  bool whitespace = false;

  u16string public_id;
  u16string system_id;
  bool has_public_id = false;
  bool has_system_id = false;
};

struct TokenizerParseError {
  std::uint32_t code = 0;
  std::size_t offset = 0;
};

using HtmlTokenCallback = std::function<void(const HtmlToken&)>;

class CHtml5Tokenizer {
 public:
  CHtml5Tokenizer();
  explicit CHtml5Tokenizer(HtmlTokenCallback callback);

  void set_token_callback(HtmlTokenCallback callback);

  // Tokenizes UTF-16 input starting in `initial_state` (default Data) and
  // emits the final EndOfFile token, mirroring ParseBuffer / EmitEOF.
  //
  // `last_start_tag_name` supplies the parser's "appropriate end tag" (the
  // tree builder in edgehtml.dll provides it out of band). It is relevant when
  // starting directly in RCDATA/RAWTEXT/Script-escaped states; in the normal
  // Data flow it is learned from emitted start-tag tokens.
  std::vector<HtmlToken> tokenize(
      u16string_view input,
      TokenizerState initial_state = TokenizerState::Data);
  std::vector<HtmlToken> tokenize(
      u16string_view input, TokenizerState initial_state,
      u16string_view last_start_tag_name);
  std::vector<HtmlToken> tokenize(u16string_view input, int initial_state);

  // Incremental tokenization used by the tree constructor, which has to
  // change tokenizer state between tokens (RCDATA/RAWTEXT/ScriptData/
  // PLAINTEXT). begin() resets the run; next_token() advances until one token
  // is available and returns false once the stream is exhausted. set_state()
  // and set_last_start_tag_name() are meant to be called between tokens.
  void begin(u16string_view input,
             TokenizerState initial_state = TokenizerState::Data,
             u16string_view last_start_tag_name = {});
  bool next_token(HtmlToken* token);
  void set_state(TokenizerState state) {
    state_ = static_cast<int>(state);
  }
  TokenizerState current_state() const {
    return static_cast<TokenizerState>(state_);
  }
  void set_last_start_tag_name(u16string_view name);

  const std::vector<TokenizerParseError>& parse_errors() const {
    return errors_;
  }
  bool stopped() const { return stopped_; }

  // Small inspection helpers for the extracted binary tables.
  static std::size_t state_table_size();
  static const char* state_name(int state);
  static std::uint32_t state_flags(int state);
  static std::uint64_t state_handler_address(int state);
  static std::uint64_t state_eof_handler_address(int state);
  static std::size_t named_reference_count();
  static std::size_t latin1_control_mapping_count();
  static std::uint16_t latin1_control_mapping(std::size_t index);

 private:
  struct PendingAttribute {
    u16string name;
    u16string value;
    bool qualified_name = false;
  };

  struct PendingTag {
    bool active = false;
    bool is_doctype = false;
    bool end_tag = false;
    bool self_closing = false;
    bool force_quirks = false;
    bool has_qualified_attribute = false;
    u16string name;
    std::vector<PendingAttribute> attributes;
  };

  void reset_run();
  void process_char();
  void emit_token(const HtmlToken& token);
  void parse_error(std::uint32_t code);
  void clear_buffer();

  void run_parse_loop();
  void run_eof_handlers();

  void consume_state_input(char16_t ch);
  void dispatch_char(char16_t ch);

  // Character sink helpers.
  int emit_character_token();
  int push_raw_text(u16string_view span, bool whitespace);
  int handle_whitespace(char16_t ch);
  void accumulate_char(char16_t ch);
  void push_eof_token();

  // Tag / attribute helpers.
  void start_element_token(bool end_tag);
  void create_attribute();
  void flush_attribute_name();
  void set_attribute_name_literal(u16string_view name);
  void flush_attribute_value();
  void start_attribute_value();
  void set_tag_name();
  void create_doctype_tag();
  void discard_current_tag();
  void cleanup_current_tag();
  void emit_element_token();
  void emit_comment_token();
  void emit_doctype_token();
  void emit_empty_doctype_token();

  // Character reference helpers (ConsumeACharacterReference 0x180431080,
  // ValidateNumericCharacterReference 0x180252360).
  void begin_character_reference();
  void begin_attribute_character_reference();
  int consume_character_reference(int cref_state, char16_t ch);
  void emit_character_reference_result(const std::uint32_t (&codepoints)[2],
                                       std::size_t leftover_count,
                                       int cref_state);

  // State handlers.
  void data_state(char16_t ch, int state);
  void rawtext_state(char16_t ch, int state);
  void less_than_sign_state(char16_t ch, int state);
  void end_tag_open_state(char16_t ch, int state);
  void end_tag_name_state(char16_t ch, int state);
  void script_escape_start_state(char16_t ch, int state);
  void script_escaped_state(char16_t ch, int state);
  void script_escaped_dash_dash_state(char16_t ch, int state);
  void script_escaped_less_than_sign_state(char16_t ch, int state);
  void script_double_escape_state(char16_t ch, int state);
  void script_double_escaped_less_than_sign_state(char16_t ch, int state);
  void markup_declaration_open_state(char16_t ch);
  void tag_open_state(char16_t ch);
  void tag_name_state(char16_t ch);
  void before_attribute_name_state(char16_t ch);
  void attribute_name_state(char16_t ch);
  void after_attribute_name_state(char16_t ch);
  void before_attribute_value_state(char16_t ch);
  void attribute_value_quoted_state(char16_t ch, int state);
  void attribute_value_unquoted_state(char16_t ch);
  void after_attribute_value_quoted_state(char16_t ch);
  void self_closing_start_tag_state(char16_t ch);
  void bogus_comment_state(char16_t ch);
  void comment_start_state(char16_t ch);
  void comment_start_dash_state(char16_t ch);
  void comment_state(char16_t ch);
  void comment_end_dash_state(char16_t ch);
  void comment_end_state(char16_t ch);
  void comment_end_bang_state(char16_t ch);
  void doctype_state(char16_t ch);
  void before_doctype_name_state(char16_t ch);
  void doctype_name_state(char16_t ch);
  void after_doctype_name_state(char16_t ch);
  void doctype_keyword_or_identifier_state(char16_t ch, int state);
  void doctype_quoted_identifier_state(char16_t ch, int state);
  void after_doctype_system_identifier_state(char16_t ch);
  void bogus_doctype_state(char16_t ch);
  void cdata_section_state(char16_t ch);
  void ms_detect_public_or_system_keyword_state(char16_t ch);
  void character_reference_state(char16_t ch);

  // EOF handlers.
  void data_eof_handler();
  void character_reference_eof_handler();
  void reconsume_in_script_data_eof_handler();
  void bogus_comment_eof_handler();
  void parse_error_emit_reconsume_eof_handler();
  void parse_error_reconsume_eof_handler();
  void end_tag_name_eof_handler();
  void end_tag_open_eof_handler();
  void less_than_sign_eof_handler();
  void tag_open_eof_handler();
  void flush_attr_value_doctype_eof_handler();
  void emit_token_doctype_eof_handler();
  void empty_doctype_eof_handler();
  void cdata_section_eof_handler();

  HtmlTokenCallback callback_;
  std::vector<HtmlToken> tokens_;
  std::vector<TokenizerParseError> errors_;

  u16string input_;
  std::size_t position_ = 0;
  std::size_t error_offset_ = 0;
  bool stopped_ = false;
  bool pending_cr_ = false;
  bool incremental_ = false;
  bool eof_handlers_run_ = false;
  bool stream_done_ = false;
  std::size_t token_cursor_ = 0;

  int state_ = static_cast<int>(TokenizerState::Data);
  int return_state_ = static_cast<int>(TokenizerState::Data);
  bool reconsume_ = false;
  bool replay_ = false;

  // Shared tokenizer text buffer (CHtml5Tokenizer+88): character text, tag
  // name, attribute name/value, comment body, DOCTYPE name/identifier.
  u16string buffer_;
  // Temporary buffer (CHtml5Tokenizer+120): character-reference scan buffer
  // and end-tag-name matching buffer.
  u16string aux_;
  // CHtml5Tokenizer+38 flag tracks whether the last emitted character token
  // was followed by non-ASCII input; mirrored for state fidelity.
  bool clean_char_continuation_ = true;
  bool token_started_ = false;
  bool attr_value_started_ = false;
  bool attr_name_had_colon_ = false;
  bool last_element_token_ = false;

  // Character reference state (+256 pending codepoint, +260 pending length).
  std::uint32_t pending_reference_codepoint_ = 0;
  std::size_t pending_reference_length_ = 0;

  PendingTag current_tag_;
  std::size_t current_attribute_ = 0;
  PendingAttribute* current_attr();

  u16string last_start_tag_name_;
  bool have_last_start_tag_ = false;
};

}  // namespace edgehtml
