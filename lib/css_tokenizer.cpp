// SPDX-License-Identifier: MIT
//
// Portable reconstruction of CssTokenizer / CssToken from edgehtml.dll
// 11.00.17763.9623. Function addresses are documented in docs/EVIDENCE.md.
#include "edgehtml/css_tokenizer.h"

#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <limits>
#include <string>

namespace edgehtml {
namespace {

bool ascii_ieq(char16_t a, char16_t b) {
  if (a >= u'A' && a <= u'Z') a = static_cast<char16_t>(a + 32);
  if (b >= u'A' && b <= u'Z') b = static_cast<char16_t>(b + 32);
  return a == b;
}

bool equals_ci(u16string_view a, u16string_view b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (!ascii_ieq(a[i], b[i])) return false;
  }
  return true;
}

bool equals_ci(u16string_view a, const char16_t* b) {
  std::size_t n = 0;
  while (b[n] != 0) ++n;
  return a.size() == n && equals_ci(a, u16string_view(b, n));
}

std::string narrow_ascii(u16string_view s) {
  std::string out;
  out.reserve(s.size());
  for (char16_t c : s) out.push_back(c < 0x80 ? static_cast<char>(c) : '?');
  return out;
}

bool is_digit(char16_t c) { return c >= u'0' && c <= u'9'; }
bool is_hex_digit(char16_t c) {
  return is_digit(c) || (c >= u'a' && c <= u'f') || (c >= u'A' && c <= u'F');
}
int hex_value(char16_t c) {
  if (c >= u'0' && c <= u'9') return c - u'0';
  if (c >= u'a' && c <= u'f') return c - u'a' + 10;
  if (c >= u'A' && c <= u'F') return c - u'A' + 10;
  return 0;
}

}  // namespace

const char* css_token_type_name(CssTokenType type) {
  switch (type) {
    case CssTokenType::Unknown: return "Unknown";
    case CssTokenType::Ident: return "Ident";
    case CssTokenType::Number: return "Number";
    case CssTokenType::Minus: return "Minus";
    case CssTokenType::Plus: return "Plus";
    case CssTokenType::Slash: return "Slash";
    case CssTokenType::Comma: return "Comma";
    case CssTokenType::Semicolon: return "Semicolon";
    case CssTokenType::Dot: return "Dot";
    case CssTokenType::Colon: return "Colon";
    case CssTokenType::Equals: return "Equals";
    case CssTokenType::Star: return "Star";
    case CssTokenType::Comment: return "Comment";
    case CssTokenType::LParen: return "LParen";
    case CssTokenType::RParen: return "RParen";
    case CssTokenType::LBrace: return "LBrace";
    case CssTokenType::RBrace: return "RBrace";
    case CssTokenType::EndOfFile: return "EndOfFile";
    case CssTokenType::String: return "String";
    case CssTokenType::Hash: return "Hash";
    case CssTokenType::Bang: return "Bang";
    case CssTokenType::CDO: return "CDO";
    case CssTokenType::CDC: return "CDC";
    case CssTokenType::Greater: return "Greater";
    case CssTokenType::Tilde: return "Tilde";
    case CssTokenType::LBracket: return "LBracket";
    case CssTokenType::RBracket: return "RBracket";
    case CssTokenType::Includes: return "Includes";
    case CssTokenType::DashMatch: return "DashMatch";
    case CssTokenType::PrefixMatch: return "PrefixMatch";
    case CssTokenType::SuffixMatch: return "SuffixMatch";
    case CssTokenType::SubstringMatch: return "SubstringMatch";
    case CssTokenType::Percentage: return "Percentage";
    case CssTokenType::Dimension: return "Dimension";
    case CssTokenType::Uri: return "Uri";
    case CssTokenType::BadStringOrUri: return "BadStringOrUri";
    case CssTokenType::Whitespace: return "Whitespace";
    case CssTokenType::Function: return "Function";
    case CssTokenType::Delim: return "Delim";
    case CssTokenType::AtImport: return "AtImport";
    case CssTokenType::AtPage: return "AtPage";
    case CssTokenType::AtMedia: return "AtMedia";
    case CssTokenType::AtFontFace: return "AtFontFace";
    case CssTokenType::AtCharset: return "AtCharset";
    case CssTokenType::AtNamespace: return "AtNamespace";
    case CssTokenType::AtKeyframes: return "AtKeyframes";
    case CssTokenType::AtViewport: return "AtViewport";
    case CssTokenType::AtList: return "AtList";
    case CssTokenType::AtUnknown: return "AtUnknown";
    case CssTokenType::AtSupports: return "AtSupports";
    case CssTokenType::HashId: return "HashId";
    case CssTokenType::Pipe: return "Pipe";
  }
  return "Unknown";
}

// ---- CssToken -------------------------------------------------------------

bool CssToken::is_string_equal_to(u16string_view literal) const {
  return equals_ci(string, literal);
}

bool CssToken::is_keyword(u16string_view literal) const {
  return static_cast<std::uint32_t>(type) <= 1u && is_string_equal_to(literal);
}

bool CssToken::is_function(u16string_view name) const {
  return type == CssTokenType::Function && is_string_equal_to(name);
}

double CssToken::get_numeric_double() const {
  if (number_text.empty()) return 0.0;
  std::string s = narrow_ascii(number_text);
  return std::strtod(s.c_str(), nullptr);
}

std::uint32_t CssToken::get_numeric_integer() const {
  if (number_text.empty()) return 0;
  if ((flags & 4u) != 0) {
    return static_cast<std::uint32_t>(get_numeric_double());
  }
  std::string s = narrow_ascii(number_text);
  return static_cast<std::uint32_t>(std::strtoul(s.c_str(), nullptr, 10));
}

int CssToken::nesting_depth_change() const {
  switch (type) {
    case CssTokenType::LParen:
    case CssTokenType::LBrace:
    case CssTokenType::LBracket:
    case CssTokenType::Function:
      return 1;
    case CssTokenType::RParen:
    case CssTokenType::RBrace:
    case CssTokenType::RBracket:
      return -1;
    default:
      return 0;
  }
}

// ---- CssTokenizer ---------------------------------------------------------

CssTokenizer::CssTokenizer() = default;

bool CssTokenizer::is_space(char16_t c) {
  // 0x100003600 bitset for c <= 0x20: 0x09, 0x0A, 0x0C, 0x0D, 0x20.
  return c == 0x09 || c == 0x0A || c == 0x0C || c == 0x0D || c == 0x20;
}

bool CssTokenizer::is_identifier_char(char16_t c) {
  return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') ||
         (c >= u'0' && c <= u'9') || c >= 0x80 || c == u'-' || c == u'_';
}

bool CssTokenizer::is_ident_first_char(char16_t c) {
  // 0x3FFFFFF4BFFFFFF over (c - 'A') <= 0x39: A-Z, '\\', '_', a-z.
  return (c >= u'A' && c <= u'Z') || c == u'\\' || c == u'_' ||
         (c >= u'a' && c <= u'z') || c >= 0x80;
}

bool CssTokenizer::is_end_of_declaration_token(CssTokenType type) {
  // 0x500100 bits: 8 (';'), 20 ('}'), 22 (EOF).
  return type == CssTokenType::Semicolon || type == CssTokenType::RBrace ||
         type == CssTokenType::EndOfFile;
}

void CssTokenizer::init(u16string_view input) {
  input_.assign(input.begin(), input.end());
  len_ = static_cast<std::uint32_t>(input_.size());
  token_ = CssToken{};
  token_.type = CssTokenType::Delim;
  token_stack_.clear();
  stop_at_block_ = false;

  token_start_ = 0;
  read_index_ = 0;
  line_start_ = 0;
  line_count_ = 0;
  cur_ = 0;

  if (read_index_ < len_) {
    cur_ = input_[read_index_];
    read_index_ = 1;
  }
}

char16_t CssTokenizer::next_char() {
  std::uint32_t v1 = read_index_;
  std::uint32_t v2 = len_;
  if (v1 >= v2) {
    if (cur_ != 0) {
      read_index_ = v2 + 1;
      cur_ = 0;
      return 0;
    }
    return 0;
  }
  cur_ = input_[v1];
  read_index_ = v1 + 1;
  return cur_;
}

char16_t CssTokenizer::next_char_line_count() {
  std::uint32_t v1 = read_index_;
  std::uint32_t v2 = len_;
  char16_t result = cur_;
  if (v1 < v2) {
    if (cur_ <= 0x0Du) {
      if (cur_ == 10 || cur_ == 12) {
        ++line_count_;
        line_start_ = v1;
      } else if (cur_ == 13) {
        char16_t v4 = input_[v1];
        read_index_ = v1 + 1;
        cur_ = v4;
        if (v4 != 10) {
          ++line_count_;
          line_start_ = v1;
        }
        return v4;
      }
    }
    char16_t v4 = input_[v1];
    cur_ = v4;
    read_index_ = v1 + 1;
    return v4;
  }
  if (cur_ != 0) {
    read_index_ = v2 + 1;
    cur_ = 0;
    return 0;
  }
  return result;
}

char16_t CssTokenizer::peek_next_char(int offset) const {
  std::uint32_t v2 = read_index_;
  if (static_cast<std::uint32_t>(static_cast<int>(v2) + offset) >= len_)
    return 0;
  return input_[v2 + offset];
}

char16_t CssTokenizer::peek_next_current_char() const {
  if (token_start_ >= len_) return 0;
  return input_[token_start_];
}

void CssTokenizer::eat_whitespace() {
  while (is_space(cur_)) next_char_line_count();
}

void CssTokenizer::push_token_stack(CssTokenType type) {
  token_stack_.push_back(static_cast<std::uint32_t>(type));
}

CssTokenType CssTokenizer::verify_pop_token_stack(CssTokenType expected) {
  if (token_stack_.empty()) return expected;
  if (token_stack_.back() == static_cast<std::uint32_t>(expected)) {
    token_stack_.pop_back();
    return expected;
  }
  return CssTokenType::Delim;
}

CssTokenType CssTokenizer::finish(CssTokenType type) {
  token_.type = type;
  token_.raw_start = token_start_;
  token_.raw_length = read_index_ - token_start_ - 1u;
  token_.line_count = line_count_;
  token_.line_start = line_start_;
  return type;
}

bool CssTokenizer::is_unicode(std::uint32_t& out) {
  std::uint32_t start = read_index_;
  std::uint32_t count = 0;
  while (count < 6) {
    char16_t c = peek_next_char(0);
    if (!is_hex_digit(c)) break;
    next_char();
    ++count;
  }
  if (count == 0) return false;
  std::uint32_t value = 0;
  for (std::uint32_t i = 0; i < count && start + i < len_; ++i) {
    value = value * 16u + static_cast<std::uint32_t>(hex_value(input_[start + i]));
  }
  if (value > 0x10FFFFu) value = 0xFFFDu;
  out = value;

  char16_t c = peek_next_char(0);
  if (c == 13) {
    next_char();
    if (peek_next_char(0) == 10) next_char_line_count();
  } else if (is_space(c)) {
    next_char();
  }
  return true;
}

bool CssTokenizer::handle_escape() {
  char16_t p = peek_next_char(0);
  if (p == 10 || p == 12 || p == 13) return false;

  token_.flags |= 1u;  // escaped string content (CBuffer used in original)
  std::uint32_t cp = 0;
  if (!is_unicode(cp)) {
    next_char();
    token_.string.push_back(cur_);
  } else if (cp > 0xFFFFu) {
    token_.string.push_back(static_cast<char16_t>(0xD800u + ((cp - 0x10000u) >> 10)));
    token_.string.push_back(static_cast<char16_t>(0xDC00u + (cp & 0x3FFu)));
  } else {
    token_.string.push_back(static_cast<char16_t>(cp));
  }
  return true;
}

bool CssTokenizer::append_ident_tail() {
  // Shared identifier scan loop from HandleIdent / NextToken / HandleDigit.
  while (true) {
    char16_t c = next_char_line_count();
    if (c == u'\\') {
      if (!handle_escape()) return false;
      continue;
    }
    if (!is_identifier_char(c)) return true;
    token_.string.push_back(c);
  }
}

CssTokenType CssTokenizer::handle_ident() {
  token_.string.clear();
  if (cur_ != u'\\') {
    token_.string.push_back(cur_);
  } else {
    if (!handle_escape()) return CssTokenType::Delim;
  }
  if (!append_ident_tail()) return CssTokenType::Ident;
  return CssTokenType::Ident;
}

CssTokenType CssTokenizer::handle_hyphen() {
  char16_t Char = peek_next_char(0);
  if (Char == u'-' && peek_next_char(1) == u'>') {
    next_char();
    next_char();
    next_char();
    return CssTokenType::CDC;
  }
  if (!is_ident_first_char(Char) && Char != u'-') {
    next_char();
    return CssTokenType::Minus;
  }
  CssTokenType result = handle_ident();
  if (result != CssTokenType::Ident) {
    next_char();
    return CssTokenType::Minus;
  }
  return result;
}

CssTokenType CssTokenizer::handle_string(char16_t quote) {
  token_.string.clear();
  // cur_ is the opening quote; loop advances to the first content character.
  while (true) {
    next_char_line_count();
    if (cur_ == quote || cur_ == 0) break;
    if (cur_ == u'\\') {
      if (!handle_escape()) {
        // Invalid escape: backslash followed by a newline is a line
        // continuation. Consume the newline and keep scanning.
        next_char();
        if (cur_ == 13 && peek_next_char(0) == 10) next_char_line_count();
        continue;
      }
      continue;
    }
    if (cur_ == 10 || cur_ == 12 || cur_ == 13) {
      return CssTokenType::BadStringOrUri;
    }
    token_.string.push_back(cur_);
  }
  next_char_line_count();
  return CssTokenType::String;
}

CssTokenType CssTokenizer::handle_forward_slash() {
  next_char();
  if (cur_ != u'*') return CssTokenType::Slash;
  while (next_char_line_count() != 0) {
    if (cur_ == u'*' && peek_next_char(0) == u'/') {
      next_char();
      next_char();
      return CssTokenType::Comment;
    }
  }
  return CssTokenType::Comment;
}

CssTokenType CssTokenizer::handle_left_bracket() {
  next_char();
  if (cur_ != u'!' || peek_next_char(0) != u'-' ||
      peek_next_char(1) != u'-') {
    return CssTokenType::Delim;
  }
  next_char();
  next_char();
  next_char();
  return CssTokenType::CDO;
}

CssTokenType CssTokenizer::handle_at() {
  next_char();
  if (cur_ != u'-' || !is_ident_first_char(peek_next_char(0))) {
    if (!is_ident_first_char(cur_)) return CssTokenType::Delim;
  }
  if (handle_ident() != CssTokenType::Ident) return CssTokenType::Delim;

  if (equals_ci(token_.string, u"page")) return CssTokenType::AtPage;
  if (equals_ci(token_.string, u"import")) return CssTokenType::AtImport;
  if (equals_ci(token_.string, u"media")) return CssTokenType::AtMedia;
  if (equals_ci(token_.string, u"font-face")) return CssTokenType::AtFontFace;
  if (equals_ci(token_.string, u"charset")) return CssTokenType::AtCharset;
  if (equals_ci(token_.string, u"keyframes") ||
      equals_ci(token_.string, u"-webkit-keyframes"))
    return CssTokenType::AtKeyframes;
  if (equals_ci(token_.string, u"namespace")) return CssTokenType::AtNamespace;
  if (equals_ci(token_.string, u"-ms-viewport")) return CssTokenType::AtViewport;
  if (equals_ci(token_.string, u"list")) return CssTokenType::AtList;
  return equals_ci(token_.string, u"supports") ? CssTokenType::AtSupports
                                               : CssTokenType::AtUnknown;
}

void CssTokenizer::fall_back_from_uri_to_function(std::uint32_t saved_read,
                                                  std::uint32_t saved_line_count,
                                                  std::uint32_t saved_line_start) {
  line_count_ = saved_line_count;
  line_start_ = saved_line_start;
  std::uint32_t v4 = len_;
  if (saved_read >= v4) {
    if (cur_ == 0) return;
    read_index_ = v4 + 1;
    cur_ = 0;
  } else {
    read_index_ = saved_read;
    cur_ = input_[saved_read - 1];
  }
}

CssTokenType CssTokenizer::handle_uri() {
  std::uint32_t saved_read = read_index_;
  std::uint32_t saved_line_count = line_count_;
  std::uint32_t saved_line_start = line_start_;

  eat_whitespace();
  char16_t v5 = cur_;
  if (v5 == u'\'' || v5 == u'"') {
    if (handle_string(v5) != CssTokenType::String) {
      fall_back_from_uri_to_function(saved_read, saved_line_count,
                                     saved_line_start);
      return CssTokenType::Function;
    }
    eat_whitespace();
    if (cur_ != u')' && cur_ != 0) {
      fall_back_from_uri_to_function(saved_read, saved_line_count,
                                     saved_line_start);
      return CssTokenType::Function;
    }
    next_char();
    return CssTokenType::Uri;
  }

  token_.string.clear();
  if (v5 != 0) {
    while (true) {
      if (v5 == u')' || is_space(v5)) break;
      bool bad = (v5 == 127) ||
                 (v5 <= 0x28 && ((0x184FFFFC9FFull >> v5) & 1ull) != 0);
      if (bad) goto bad_url;
      if (v5 == u'\\') {
        bool ok = handle_escape();
        next_char();
        if (!ok) goto bad_url;
        v5 = cur_;
        if (v5 == 0) break;
        continue;
      }
      token_.string.push_back(v5);
      next_char();
      v5 = cur_;
      if (v5 == 0) break;
    }
  }
  eat_whitespace();
  if (cur_ == u')' || cur_ == 0) {
    next_char();
    return CssTokenType::Uri;
  }

bad_url:
  while (cur_ != 0) {
    if (cur_ == u')') {
      next_char();
      return CssTokenType::BadStringOrUri;
    }
    if (cur_ == u'\\') {
      handle_escape();
      next_char();
    } else if (cur_ == 13 && peek_next_char(0) == 10) {
      next_char_line_count();
    } else {
      next_char_line_count();
    }
  }
  return CssTokenType::BadStringOrUri;
}

CssTokenType CssTokenizer::handle_digit() {
  token_.flags &= static_cast<std::uint8_t>(0xF9u);  // clear dot/exp bits
  std::uint32_t num_start = read_index_ ? read_index_ - 1u : 0u;
  std::uint32_t num_len = 0;
  token_.string.clear();

  auto commit_number = [&]() {
    if (num_len > 0 && num_start <= len_) {
      std::uint32_t n = num_len;
      if (num_start + n > len_) n = len_ - num_start;
      token_.number_text.assign(input_, num_start, n);
    } else {
      token_.number_text.clear();
    }
  };

  if (cur_ == u'.') {
    num_len = 1;
    // Read the character after '.' (direct bounds read, no line counting).
    if (read_index_ >= len_) {
      cur_ = 0;
      read_index_ = len_ + 1;
    } else {
      cur_ = input_[read_index_];
      ++read_index_;
    }
    if (!is_digit(cur_)) {
      num_len = 0;
      commit_number();
      return CssTokenType::Dot;
    }
    token_.flags |= 2u;
  }

  while (true) {
    if (is_digit(cur_)) {
      ++num_len;
      next_char();
      continue;
    }
    if (cur_ == u'%') {
      next_char();
      commit_number();
      return CssTokenType::Percentage;
    }
    if ((token_.flags & 4u) == 0 && (cur_ == u'e' || cur_ == u'E')) {
      char16_t p0 = peek_next_char(0);
      if (is_digit(p0)) {
        token_.flags |= 4u;
        next_char();
        ++num_len;
        continue;
      }
      if ((p0 == u'+' || p0 == u'-') && is_digit(peek_next_char(1))) {
        token_.flags |= 4u;
        next_char();
        next_char();
        num_len += 2;
        continue;
      }
      CssTokenType id = handle_ident();
      if (id == CssTokenType::Ident) {
        commit_number();
        return CssTokenType::Dimension;
      }
      next_char();
      continue;
    }
    if (is_ident_first_char(cur_)) {
      token_.string.clear();
      if (cur_ != u'\\') {
        token_.string.push_back(cur_);
      } else if (!handle_escape()) {
        commit_number();
        return CssTokenType::Number;
      }
      while (true) {
        char16_t c = next_char_line_count();
        if (c == u'\\') {
          if (!handle_escape()) {
            commit_number();
            return CssTokenType::Dimension;
          }
          continue;
        }
        if (!is_identifier_char(c)) break;
        token_.string.push_back(c);
      }
      commit_number();
      return CssTokenType::Dimension;
    }
    if (cur_ == u'.' && (token_.flags & 2u) == 0 && is_digit(peek_next_char(0))) {
      token_.flags |= 2u;
      ++num_len;
      next_char();
      continue;
    }
    commit_number();
    return CssTokenType::Number;
  }
}

CssTokenType CssTokenizer::next_token() {
  while (true) {
    std::uint32_t v3 = read_index_;
    token_start_ = v3 ? v3 - 1u : 0u;
    token_ = CssToken{};
    token_.type = CssTokenType::Delim;

    if (cur_ == 0) {
      if (token_stack_.empty()) {
        return finish(CssTokenType::EndOfFile);
      }
      CssTokenType type = static_cast<CssTokenType>(token_stack_.back());
      token_stack_.pop_back();
      return finish(type);
    }

    if (is_ident_first_char(cur_)) {
      token_.string.clear();
      if (cur_ != u'\\') {
        token_.string.push_back(cur_);
      } else if (!handle_escape()) {
        next_char();
        return finish(CssTokenType::Delim);
      }
      bool ok = true;
      while (true) {
        char16_t c = next_char_line_count();
        if (c == u'\\') {
          if (!handle_escape()) {
            ok = false;
            break;
          }
          continue;
        }
        if (!is_identifier_char(c)) break;
        token_.string.push_back(c);
      }
      (void)ok;
      if (cur_ == u'(') {
        next_char();
        if (equals_ci(token_.string, u"URL")) {
          token_.flags &= static_cast<std::uint8_t>(0xF6u);
          token_.string.clear();
          token_.number_text.clear();
          CssTokenType r = handle_uri();
          if (r == CssTokenType::Function) {
            push_token_stack(CssTokenType::RParen);
            return finish(CssTokenType::Function);
          }
          return finish(r);
        }
        push_token_stack(CssTokenType::RParen);
        return finish(CssTokenType::Function);
      }
      return finish(CssTokenType::Ident);
    }

    if (is_digit(cur_)) {
      CssTokenType t = handle_digit();
      if (t == CssTokenType::Comment) continue;
      return finish(t);
    }

    switch (cur_) {
      case 0x09:
      case 0x0A:
      case 0x0C:
      case 0x0D:
      case 0x20: {
        while (is_space(cur_)) next_char_line_count();
        return finish(CssTokenType::Whitespace);
      }
      case u'!':
        next_char();
        return finish(CssTokenType::Bang);
      case u'"':
      case u'\'': {
        CssTokenType t = handle_string(cur_);
        if (t == CssTokenType::Comment) continue;
        return finish(t);
      }
      case u'#': {
        next_char();
        char16_t v1 = cur_;
        bool ident_start = false;
        if (v1 == u'-') {
          char16_t p = peek_next_char(0);
          ident_start = is_ident_first_char(p) || p == u'-';
        } else {
          ident_start = is_ident_first_char(v1);
        }
        CssTokenType t = CssTokenType::Delim;
        if (ident_start && handle_ident() == CssTokenType::Ident) {
          t = CssTokenType::HashId;
        } else if (is_identifier_char(cur_) &&
                   handle_ident() == CssTokenType::Ident) {
          t = CssTokenType::Hash;
        }
        return finish(t);
      }
      case u'$':
        next_char();
        if (cur_ != u'=') return finish(CssTokenType::Delim);
        next_char();
        return finish(CssTokenType::SuffixMatch);
      case u'(':
        next_char();
        push_token_stack(CssTokenType::RParen);
        return finish(CssTokenType::LParen);
      case u')': {
        next_char();
        CssTokenType t = CssTokenType::Delim;
        if (token_stack_.empty()) {
          t = CssTokenType::RParen;
        } else if (token_stack_.back() ==
                   static_cast<std::uint32_t>(CssTokenType::RParen)) {
          t = CssTokenType::RParen;
          token_stack_.pop_back();
        }
        return finish(t);
      }
      case u'*': {
        next_char();
        char16_t r9 = cur_;
        if (r9 == u'=') next_char();
        return finish(r9 == u'=' ? CssTokenType::SubstringMatch
                                 : CssTokenType::Star);
      }
      case u'+':
        next_char();
        return finish(CssTokenType::Plus);
      case u',':
        next_char();
        return finish(CssTokenType::Comma);
      case u'-': {
        CssTokenType t = handle_hyphen();
        if (t != CssTokenType::Ident) return finish(t);
        if (cur_ == u'(') {
          next_char();
          push_token_stack(CssTokenType::RParen);
          return finish(CssTokenType::Function);
        }
        return finish(CssTokenType::Ident);
      }
      case u'.': {
        CssTokenType t = handle_digit();
        if (t == CssTokenType::Comment) continue;
        return finish(t);
      }
      case u'/': {
        CssTokenType t = handle_forward_slash();
        if (t == CssTokenType::Comment) continue;
        return finish(t);
      }
      case u':':
        next_char();
        return finish(CssTokenType::Colon);
      case u';':
        next_char();
        return finish(CssTokenType::Semicolon);
      case u'<': {
        CssTokenType t = handle_left_bracket();
        if (t == CssTokenType::Comment) continue;
        return finish(t);
      }
      case u'=':
        next_char();
        return finish(CssTokenType::Equals);
      case u'>':
        next_char();
        return finish(CssTokenType::Greater);
      case u'@': {
        CssTokenType t = handle_at();
        if (t == CssTokenType::Comment) continue;
        return finish(t);
      }
      case u'[':
        next_char();
        push_token_stack(CssTokenType::RBracket);
        return finish(CssTokenType::LBracket);
      case u']':
        next_char();
        return finish(verify_pop_token_stack(CssTokenType::RBracket));
      case u'^':
        next_char();
        if (cur_ != u'=') return finish(CssTokenType::Delim);
        next_char();
        return finish(CssTokenType::PrefixMatch);
      case u'{':
        next_char();
        push_token_stack(CssTokenType::RBrace);
        return finish(CssTokenType::LBrace);
      case u'|': {
        next_char();
        char16_t r9 = cur_;
        if (r9 == u'=') next_char();
        return finish(r9 == u'=' ? CssTokenType::DashMatch
                                 : CssTokenType::Pipe);
      }
      case u'}': {
        next_char();
        CssTokenType t = CssTokenType::Delim;
        if (token_stack_.empty()) {
          t = CssTokenType::RBrace;
        } else if (token_stack_.back() ==
                   static_cast<std::uint32_t>(CssTokenType::RBrace)) {
          t = CssTokenType::RBrace;
          token_stack_.pop_back();
        }
        return finish(t);
      }
      case u'~': {
        next_char();
        char16_t r9 = cur_;
        if (r9 == u'=') next_char();
        return finish(r9 == u'=' ? CssTokenType::Includes
                                 : CssTokenType::Tilde);
      }
      default:
        next_char();
        return finish(CssTokenType::Delim);
    }
  }
}

CssTokenType CssTokenizer::next_non_space_token() {
  CssTokenType result;
  do {
    result = next_token();
  } while (result == CssTokenType::Whitespace);
  return result;
}

bool CssTokenizer::is_keyword(const char16_t* literal) const {
  if (static_cast<std::uint32_t>(token_.type) > 1u) return false;
  std::uint32_t v3 = read_index_ - token_start_;
  std::uint32_t v5 = v3 - 1u;
  std::size_t lit_len = 0;
  while (literal[lit_len] != 0) ++lit_len;
  if (lit_len != v5) return false;
  for (std::uint32_t i = 0; i < v5; ++i) {
    char16_t c = (token_start_ + i < len_) ? input_[token_start_ + i] : 0;
    if (!ascii_ieq(c, literal[i])) return false;
  }
  return true;
}

bool CssTokenizer::is_keyword(u16string_view literal) const {
  if (static_cast<std::uint32_t>(token_.type) > 1u) return false;
  std::uint32_t v3 = read_index_ - token_start_;
  std::uint32_t v5 = v3 - 1u;
  if (literal.size() != v5) return false;
  for (std::uint32_t i = 0; i < v5; ++i) {
    char16_t c = (token_start_ + i < len_) ? input_[token_start_ + i] : 0;
    if (!ascii_ieq(c, literal[i])) return false;
  }
  return true;
}

bool CssTokenizer::is_end_media_list_token() const {
  std::uint32_t v1 = static_cast<std::uint32_t>(token_.type);
  if (!stop_at_block_) return v1 == static_cast<std::uint32_t>(CssTokenType::EndOfFile);
  if (v1 <= 0x16u) {
    // 0x480100 bits: 8 (';'), 19 ('{'), 22 (EOF).
    const std::uint32_t mask = 4718848u;
    return ((mask >> v1) & 1u) != 0u;
  }
  return false;
}

bool CssTokenizer::is_end_media_query_token() const {
  if (token_.type == CssTokenType::Comma) return true;
  return is_end_media_list_token();
}

std::vector<CssToken> CssTokenizer::tokenize(u16string_view input) {
  init(input);
  std::vector<CssToken> out;
  while (true) {
    CssTokenType t = next_token();
    out.push_back(token_);
    if (t == CssTokenType::EndOfFile) break;
  }
  return out;
}

void CssToken::ensure_string_buffered() {
  // EnsureStringBuffered (0x1802C4914):
  //   if (!(flags & 1)) InvalidArguments();
  //   if (flags & 8) return;
  //   if (length(+48) > 0) {
  //     buffer = buffer ?: new CBuffer(length + 1);
  //     buffer.Append(text(+40), length); length = 0;
  //   }
  //   flags |= 8;
  if ((flags & 1u) == 0) return;  // the DLL abandons
  if ((flags & 8u) != 0) return;
  flags |= 8u;
}

void CssToken::copy_from(const CssToken& other) {
  // CopyFrom (0x180370500):
  //   type = other.type;
  //   flags bits 0, 1, 2 and 3 = the other's, the rest kept;
  //   the spans and length copied;
  //   if (other's buffer has a length) deep-copy it.
  const std::uint8_t kept = flags & 0xF0u;
  type = other.type;
  string = other.string;
  number_text = other.number_text;
  raw_start = other.raw_start;
  raw_length = other.raw_length;
  line_count = other.line_count;
  line_start = other.line_start;
  flags = static_cast<std::uint8_t>(kept | (other.flags & 0x0Fu));
}

std::u16string_view string_span(const CssToken& token,
                                std::u16string_view source) {
  // StringSpan (0x180438060):
  //   if (token[+64] & 1) { EnsureStringBuffered(token);
  //                        return {token[+56]->text, token[+56]->length}; }
  //   return {token[+40], token[+48]};
  // The port's token always holds its decoded string, so a non-empty one
  // stands for the buffered case.
  if (!token.string.empty()) return token.string;
  if (token.raw_start <= source.size() &&
      token.raw_length <= source.size() - token.raw_start) {
    return source.substr(token.raw_start, token.raw_length);
  }
  return {};
}

}  // namespace edgehtml
