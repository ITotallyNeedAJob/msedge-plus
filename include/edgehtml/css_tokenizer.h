// SPDX-License-Identifier: MIT
//
// Portable reconstruction of CssTokenizer and CssToken from edgehtml.dll
// 11.00.17763.9623 (Windows 10 1809). Token type values, state layout,
// escape/URL/number handling and the token stack are taken from the
// decompiled functions listed in docs/EVIDENCE.md.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "edgehtml/types.h"

namespace edgehtml {

// CssToken::TOKEN_TYPE numeric values observed in the decompiled handlers.
// Values not listed here are unused/reserved in the shipped binary.
enum class CssTokenType : std::uint32_t {
  Unknown = 0,
  Ident = 1,
  Number = 2,
  Minus = 4,
  Plus = 5,
  Slash = 6,
  Comma = 7,
  Semicolon = 8,
  Dot = 9,
  Colon = 10,
  Equals = 11,
  Star = 12,
  Comment = 14,       // skipped by NextToken (0x18036f550)
  LParen = 17,
  RParen = 18,
  LBrace = 19,
  RBrace = 20,
  EndOfFile = 22,
  String = 23,
  Hash = 24,          // '#' followed only by identifier chars (e.g. #123)
  Bang = 25,
  CDO = 26,           // <!--
  CDC = 27,           // -->
  Greater = 28,
  Tilde = 29,
  LBracket = 30,
  RBracket = 31,
  Includes = 32,      // ~=
  DashMatch = 33,     // |=
  PrefixMatch = 34,   // ^=
  SuffixMatch = 35,   // $=
  SubstringMatch = 36,// *=
  Percentage = 37,
  Dimension = 38,
  Uri = 39,
  BadStringOrUri = 40,
  Whitespace = 41,
  Function = 42,
  Delim = 43,
  AtImport = 45,
  AtPage = 46,
  AtMedia = 47,
  AtFontFace = 48,
  AtCharset = 49,
  AtNamespace = 50,
  AtKeyframes = 51,
  AtViewport = 52,
  AtList = 53,
  AtUnknown = 54,
  AtSupports = 55,
  HashId = 57,        // '#' followed by would-start-identifier
  Pipe = 58,
};

const char* css_token_type_name(CssTokenType type);

// Reconstructed CssToken. Layout in edgehtml.dll (CssTokenizer+48):
//   +0 type, +8/+16 raw source span, +24/+32 numeric text span,
//   +40/+48 string content span, +56 CBuffer*, +64 flags
// Flags: 0x1 string used escapes, 0x2 number saw '.', 0x4 number saw exponent,
//        0x8 string already buffered.
struct CssToken {
  CssTokenType type = CssTokenType::Delim;

  // Decoded token string content: identifier/function name, hash name,
  // quoted string or URL contents, or the unit of a dimension token.
  u16string string;

  // Numeric text for Number/Percentage/Dimension tokens (the part scanned by
  // CssTokenizer::HandleDigit, e.g. "12.5e3"; excludes '%' and unit).
  u16string number_text;

  // Raw source span in the tokenizer input: token_start_ .. read_index_-2.
  std::uint32_t raw_start = 0;
  std::uint32_t raw_length = 0;

  // Per-token flags byte at token+64.
  std::uint8_t flags = 0;

  // 1-based/0-based line bookkeeping captured from the tokenizer at emission.
  std::uint32_t line_count = 0;
  std::uint32_t line_start = 0;

  bool is_escaped() const { return (flags & 1u) != 0; }
  // EnsureStringBuffered (0x1802C4914): with bit 0 set and bit 3 clear, the
  // string content is moved into a buffer and bit 3 is set. The port's token
  // already holds its decoded string, so only the flag changes.
  void ensure_string_buffered();
  // CopyFrom (0x180370500): copies the token; flag bits 0, 1, 2 and 3 come
  // from the source, the remaining bits stay.
  void copy_from(const CssToken& other);
  bool is_keyword(u16string_view literal) const;
  bool is_function(u16string_view name) const;
  bool is_string_equal_to(u16string_view literal) const;


  // CssToken::GetNumericDouble (0x180431c48): wcstod over the numeric text.
  double get_numeric_double() const;
  // CssToken::GetNumericInteger (0x1804aba8c): wcstoul base 10, or
  // GetNumericDouble when the exponent flag (0x4) is set.
  std::uint32_t get_numeric_integer() const;

  // CssToken::NestingDepthChange (0x180832910).
  int nesting_depth_change() const;
};

// CssToken::StringSpan (0x180438060): the token's decoded string when it has
// one (the DLL buffers it and returns the buffer text and length), otherwise
// its raw source span at +40/+48. `source` is the tokenizer input.
std::u16string_view string_span(const CssToken& token,
                                std::u16string_view source);


class CssTokenizer {
 public:
  CssTokenizer();

  // CssTokenizer::Init (0x18033a4e0 / 0x1804300cc).
  void init(u16string_view input);

  // CssTokenizer::NextToken (0x18036f550). Comments (type 14) are consumed
  // internally and never returned. When the input is exhausted, pending
  // closing tokens from the token stack are returned before EndOfFile.
  CssTokenType next_token();

  // CssTokenizer::NextNonSpaceToken (0x180832a30).
  CssTokenType next_non_space_token();

  // CssTokenizer::CurrentToken (0x180575fc0).
  const CssToken& current_token() const { return token_; }

  // CssTokenizer::IsAtEndOfTokenStream (0x180832a20).
  bool is_at_end_of_token_stream() const {
    return token_.type == CssTokenType::EndOfFile;
  }

  // CssTokenizer::IsKeyword (0x18042f49c): token type <= 1 and content equal
  // to the literal, case-insensitive.
  bool is_keyword(const char16_t* literal) const;
  bool is_keyword(u16string_view literal) const;

  // CssTokenizer::IsEndMediaQueryToken (0x18042ed44) and
  // IsEndMediaListToken (0x18042ed6c). The byte at tokenizer+144 defaults to
  // 0 (set by Init) and is exposed through set_stop_at_block().
  bool is_end_media_query_token() const;
  bool is_end_media_list_token() const;
  void set_stop_at_block(bool value) { stop_at_block_ = value; }
  bool stop_at_block() const { return stop_at_block_; }

  // CssTokenizer::IsEndOfDeclarationToken (0x18041bc68): ';', '}', EOF.
  static bool is_end_of_declaration_token(CssTokenType type);

  // Character predicates from CssTokenizer.
  static bool is_space(char16_t c);            // 0x180370050
  static bool is_identifier_char(char16_t c);  // 0x18036fe80
  static bool is_ident_first_char(char16_t c); // 0x18036fed0

  // Convenience helper: tokenizes until the EndOfFile token and returns every
  // emitted token (including the EndOfFile token).
  std::vector<CssToken> tokenize(u16string_view input);

  // Inspection helpers.
  std::uint32_t line_count() const { return line_count_; }
  std::uint32_t line_start() const { return line_start_; }
  std::size_t token_stack_depth() const { return token_stack_.size(); }
  const std::vector<std::uint32_t>& token_stack() const { return token_stack_; }

 private:
  char16_t next_char();              // 0x180367ca0
  char16_t next_char_line_count();   // 0x18050dc50
  char16_t peek_next_char(int offset) const;  // 0x18052d0d0
  char16_t peek_next_current_char() const;    // 0x180832a54
  void eat_whitespace();             // 0x18055cda8

  bool is_unicode(std::uint32_t& out); // 0x180275b64
  bool handle_escape();                // 0x180275a08
  CssTokenType handle_ident();         // 0x18036f490
  CssTokenType handle_digit();         // 0x18036f200
  CssTokenType handle_hyphen();        // 0x18052d070
  CssTokenType handle_string(char16_t quote); // 0x18050db60
  CssTokenType handle_uri();           // 0x18036ff10
  CssTokenType handle_forward_slash(); // 0x180251640
  CssTokenType handle_left_bracket();  // 0x1808329bc
  CssTokenType handle_at();            // 0x18043ffa0
  void fall_back_from_uri_to_function(std::uint32_t saved_read,
                                      std::uint32_t saved_line_count,
                                      std::uint32_t saved_line_start);

  void push_token_stack(CssTokenType type);           // 0x1805405f0
  CssTokenType verify_pop_token_stack(CssTokenType expected); // 0x180543498

  CssTokenType finish(CssTokenType type);
  bool append_ident_tail();  // shared ident scan loop used by HandleIdent

  u16string input_;
  std::uint32_t len_ = 0;
  std::uint32_t token_start_ = 0;  // +20 (index of current token's first char)
  std::uint32_t read_index_ = 0;   // +24 (index of next unread char)
  std::uint32_t line_start_ = 0;   // +28
  std::uint32_t line_count_ = 0;   // +32
  char16_t cur_ = 0;               // +36

  CssToken token_;                 // +48
  std::vector<std::uint32_t> token_stack_;  // +120
  bool stop_at_block_ = false;     // +144
};

}  // namespace edgehtml
