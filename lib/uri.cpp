// SPDX-License-Identifier: MIT
#include "edgehtml/uri.h"

#include <algorithm>
#include <cctype>

namespace edgehtml {
namespace {

bool is_scheme_first(char16_t c) {
  return (c >= u'A' && c <= u'Z') || (c >= u'a' && c <= u'z');
}
bool is_scheme_char(char16_t c) {
  return is_scheme_first(c) || (c >= u'0' && c <= u'9') || c == u'+' ||
         c == u'-' || c == u'.';
}

char16_t lower_ascii(char16_t c) {
  if (c >= u'A' && c <= u'Z') return static_cast<char16_t>(c - u'A' + u'a');
  return c;
}

bool is_hierarchical_scheme(const u16string& scheme) {
  return scheme == u"http" || scheme == u"https" || scheme == u"ftp" ||
         scheme == u"file" || scheme == u"ms-appx-web" ||
         scheme == u"ms-browser-extension" || scheme == u"res" ||
         scheme == u"ms-appdata" || scheme == u"ms-local-stream" ||
         scheme == u"shell" || scheme == u"ws" || scheme == u"wss";
}

int hex_digit(char16_t c) {
  if (c >= u'0' && c <= u'9') return c - u'0';
  if (c >= u'a' && c <= u'f') return c - u'a' + 10;
  if (c >= u'A' && c <= u'F') return c - u'A' + 10;
  return -1;
}

}  // namespace

u16string www_form_decode(u16string_view input) {
  // WwwFormUrlDecoder decodes %XX byte sequences as UTF-8 and '+' as space.
  std::string bytes;
  bytes.reserve(input.size());
  auto append_utf8 = [&](std::uint32_t cp) {
    if (cp < 0x80) {
      bytes.push_back(static_cast<char>(cp));
    } else if (cp < 0x800) {
      bytes.push_back(static_cast<char>(0xC0 | (cp >> 6)));
      bytes.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
      bytes.push_back(static_cast<char>(0xE0 | (cp >> 12)));
      bytes.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      bytes.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
  };
  for (std::size_t i = 0; i < input.size(); ++i) {
    char16_t c = input[i];
    if (c == u'+') {
      bytes.push_back(' ');
    } else if (c == u'%' && i + 2 < input.size()) {
      int hi = hex_digit(input[i + 1]);
      int lo = hex_digit(input[i + 2]);
      if (hi >= 0 && lo >= 0) {
        bytes.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
      } else {
        append_utf8(c);
      }
    } else {
      append_utf8(c);
    }
  }
  return utf8_to_utf16(bytes);
}

namespace {

// CreateUriPriv (iertutil 0x180012060) rejects these mutually exclusive flag
// groups with E_INVALIDARG before parsing.
bool create_uri_flags_valid(unsigned int flags) {
  return (flags & 0x110) != 0x110 && (flags & 0xC0) != 0xC0 &&
         (flags & 0x600) != 0x600 && (flags & 0x1800) != 0x1800 &&
         (flags & 0x6000) != 0x6000 && (flags & 0xFC0000) == 0;
}

// PreProcessHTMLURI (iertutil 0x1800327B8): skip leading and trailing code
// units <= 0x20, then drop tab (9), LF (10) and CR (13).
u16string preprocess_html_uri(u16string_view text) {
  std::size_t start = 0;
  std::size_t end = text.size();
  while (start < end && static_cast<unsigned int>(text[start]) <= 0x20) ++start;
  while (end > start && static_cast<unsigned int>(text[end - 1]) <= 0x20) --end;
  u16string out;
  out.reserve(end - start);
  for (std::size_t i = start; i < end; ++i) {
    const char16_t c = text[i];
    if (c == u'\t' || c == u'\n' || c == u'\r') continue;
    out.push_back(c);
  }
  return out;
}

}  // namespace

Uri::Uri(u16string_view text, unsigned int flags) {
  if (!create_uri_flags_valid(flags))
    throw UriFormatError("invalid CreateUri flags");
  if ((flags & 0x1000) == 0) {
    const u16string cleaned = preprocess_html_uri(text);
    parse(cleaned);
  } else {
    parse(text);
  }
  // CUri::Init (0x180011390): an unknown scheme whose name starts with
  // "URL" (case-insensitive, at least 3 chars) under flag 0x2000 is also
  // reported as INET_E_SECURITY_PROBLEM. This is the legacy URL: prefix
  // handling; the URL type constraint treats the code as valid.
  if ((flags & 0x2000) != 0 && scheme_.size() >= 3 &&
      scheme_.compare(0, 3, u"url") == 0) {
    create_uri_result_ = kInetSecurityProblem;
  }
}

void Uri::parse(u16string_view text) {
  if (text.empty()) throw UriFormatError("empty URI");
  std::size_t colon = u16string_view::npos;
  for (std::size_t i = 0; i < text.size(); ++i) {
    char16_t c = text[i];
    if (c == u':') {
      colon = i;
      break;
    }
    if (i == 0 ? !is_scheme_first(c) : !is_scheme_char(c)) break;
  }
  if (colon == u16string_view::npos || colon == 0)
    throw UriFormatError("URI has no scheme");
  scheme_.assign(text.substr(0, colon));
  for (char16_t& c : scheme_) c = lower_ascii(c);

  u16string_view rest = text.substr(colon + 1);
  query_entries_.clear();
  host_.clear();
  path_.clear();
  query_.clear();
  fragment_.clear();

  auto split_fragment = [&](u16string_view& body) {
    std::size_t hash = body.find(u'#');
    if (hash != u16string_view::npos) {
      fragment_.assign(body.substr(hash + 1));
      body = body.substr(0, hash);
    }
  };

  u16string_view body = rest;
  split_fragment(body);

  if (is_hierarchical_scheme(scheme_)) {
    u16string_view authority;
    if (body.size() >= 2 && body[0] == u'/' && body[1] == u'/') {
      u16string_view after = body.substr(2);
      std::size_t slash = after.find(u'/');
      std::size_t qmark = after.find(u'?');
      std::size_t cut = std::min(slash == u16string_view::npos ? after.size() : slash,
                                 qmark == u16string_view::npos ? after.size() : qmark);
      authority = after.substr(0, cut);
      body = after.substr(cut);
    }
    // userinfo@host:port -> host
    std::size_t at = authority.rfind(u'@');
    const bool has_userinfo = at != u16string_view::npos;
    if (has_userinfo) authority = authority.substr(at + 1);
    // CUri::Init (0x180011390) returns INET_E_SECURITY_PROBLEM for HTTP(S)
    // URIs with userinfo under the HTTP username/password feature; the URL
    // type constraint treats that code as valid.
    if (has_userinfo && (scheme_ == u"http" || scheme_ == u"https"))
      create_uri_result_ = kInetSecurityProblem;
    std::size_t port = authority.rfind(u':');
    if (port != u16string_view::npos && authority.find(u']') == u16string_view::npos)
      authority = authority.substr(0, port);
    host_.assign(authority);
    for (char16_t& c : host_) c = lower_ascii(c);
  } else {
    // Opaque scheme: everything after ':' is path, unless the remainder starts
    // with '?' (query-only activation like microsoft-edge:?url=...).
    if (!body.empty() && body[0] == u'?') {
      path_.clear();
    } else {
      std::size_t qmark = body.find(u'?');
      if (qmark != u16string_view::npos) {
        path_.assign(body.substr(0, qmark));
        query_.assign(u"?" + u16string(body.substr(qmark + 1)));
        body = u16string_view();
      } else {
        path_.assign(body);
        body = u16string_view();
      }
    }
  }

  if (is_hierarchical_scheme(scheme_)) {
    std::size_t qmark = body.find(u'?');
    if (qmark != u16string_view::npos) {
      query_.assign(body.substr(qmark));
      path_.assign(body.substr(0, qmark));
    } else {
      path_.assign(body);
    }
  } else if (body.size() > 0 && body[0] == u'?') {
    query_.assign(body);
  }

  // Rebuild canonical absolute URI (scheme and host lower-cased).
  absolute_uri_ = scheme_ + u":";
  if (is_hierarchical_scheme(scheme_) && !host_.empty()) {
    absolute_uri_ += u"//" + host_;
  }
  absolute_uri_ += path_ + query_;
  if (!fragment_.empty() || text.find(u'#') != u16string_view::npos)
    absolute_uri_ += u"#" + fragment_;

  // WwwFormUrlDecoder entries.
  if (!query_.empty() && query_[0] == u'?') {
    u16string_view q = u16string_view(query_).substr(1);
    std::size_t start = 0;
    while (start <= q.size()) {
      std::size_t amp = q.find(u'&', start);
      u16string_view entry = amp == u16string_view::npos
                                 ? q.substr(start)
                                 : q.substr(start, amp - start);
      if (!entry.empty()) {
        std::size_t eq = entry.find(u'=');
        if (eq == u16string_view::npos) {
          query_entries_.emplace_back(www_form_decode(entry), u16string());
        } else {
          query_entries_.emplace_back(www_form_decode(entry.substr(0, eq)),
                                      www_form_decode(entry.substr(eq + 1)));
        }
      }
      if (amp == u16string_view::npos) break;
      start = amp + 1;
    }
  }
}

const u16string& Uri::first_value_by_name(u16string_view name) const {
  for (const auto& entry : query_entries_) {
    if (entry.first == name) return entry.second;
  }
  throw QueryParameterNotFound("query parameter not found");
}

u16string Uri::domain() const {
  // Approximation of urlmon IUri::GetDomain: the registrable domain (public
  // suffix + 1 label). Handles IPv4 literals and common two-label ccTLD
  // suffixes; otherwise the last two labels are used.
  if (host_.empty()) return u16string();
  bool all_digits_and_dots = true;
  for (char16_t c : host_) {
    if (!((c >= u'0' && c <= u'9') || c == u'.')) {
      all_digits_and_dots = false;
      break;
    }
  }
  if (all_digits_and_dots) return host_;

  std::vector<u16string_view> labels;
  std::size_t start = 0;
  while (start <= host_.size()) {
    std::size_t dot = host_.find(u'.', start);
    u16string_view label = dot == u16string::npos
                               ? u16string_view(host_).substr(start)
                               : u16string_view(host_).substr(start, dot - start);
    if (!label.empty()) labels.push_back(label);
    if (dot == u16string::npos) break;
    start = dot + 1;
  }
  if (labels.size() <= 2) return host_;

  static const char16_t* const kTwoLabelSuffixes[] = {
      u"com.cn", u"net.cn", u"org.cn", u"gov.cn", u"com.hk", u"com.tw",
      u"co.uk",  u"org.uk", u"co.jp",  u"ne.jp",  u"or.jp",  u"co.kr",
      u"com.au", u"net.au", u"com.br", u"co.in",  u"com.sg", u"com.mx",
      u"com.ru", u"co.za",  u"com.tr", u"com.ar", u"com.my", u"com.vn",
      u"co.id",  u"co.th",  u"com.ph", u"com.pk", u"com.eg", u"com.sa",
      u"com.ua", u"com.pl", u"com.es", u"com.pt", u"com.gr", u"com.co",
  };
  u16string last_two =
      u16string(labels[labels.size() - 2]) + u"." + u16string(labels.back());
  bool two_label_suffix = false;
  for (const char16_t* suffix : kTwoLabelSuffixes) {
    if (equals_case_insensitive(last_two, suffix)) {
      two_label_suffix = true;
      break;
    }
  }
  if (two_label_suffix && labels.size() >= 3) {
    return u16string(labels[labels.size() - 3]) + u"." + last_two;
  }
  return last_two;
}

int hex_to_word(char16_t c) {
  // HexToWord (0x1801511FC):
  //   if (c - '0' <= 9) return c - '0';
  //   if (c - 'A' <= 5) return c - 55;
  //   if (c - 'a' <= 5) return c - 87;
  //   return 0xFFFF;
  if (c >= u'0' && c <= u'9') return c - u'0';
  if (c >= u'A' && c <= u'F') return c - (u'A' - 10);
  if (c >= u'a' && c <= u'f') return c - (u'a' - 10);
  return 0xFFFF;
}

bool is_percent_encoded_octet(u16string_view text) {
  // IsPercentEncodedOctet (0x180151238):
  //   if (length > 2 && text[0] == '%' && IsHex(text[1]) && IsHex(text[2]))
  //     return true;
  //   return false;
  if (text.size() <= 2 || text[0] != u'%') return false;
  return hex_to_word(text[1]) != 0xFFFF && hex_to_word(text[2]) != 0xFFFF;
}

UriValidationFlags uri_validation_flags(const UriComponentView& component) {
  // ValidateComponents (0x18000F7E0):
  //   kind = scheme_info & 7;
  //   check = 1; other = 1; plain = 1;
  //   if (kind == 2 || kind == 4) check = 0;
  //   reject = check;
  //   if (flags & 2) check = 0;
  //   if (flags & 1) { other = 0; plain = 0; }
  //   if (flags & 4) reject = 0;
  //   if (check || other) <walk the text>;
  const unsigned int kind = component.scheme_info & 7u;
  bool check = true;
  bool other = true;
  bool plain = true;
  if (kind == 2u || kind == 4u) check = false;
  bool reject = check;
  if ((component.flags & 2u) != 0) check = false;
  if ((component.flags & 1u) != 0) {
    other = false;
    plain = false;
  }
  if ((component.flags & 4u) != 0) reject = false;
  UriValidationFlags result;
  result.check_percent = check;
  result.check_plain = plain;
  result.reject_bare_percent = reject;
  result.enter_loop = check || other;
  return result;
}

bool validate_uri_component_text(u16string_view text, int kind,
                                 bool check_percent, bool check_plain,
                                 bool reject_bare_percent) {
  // ValidateComponents (0x18000F7E0), one component walk:
  //   for each code unit c:
  //     if (check_percent && c == '%') {
  //       if (IsPercentEncodedOctetW(p, length)) {
  //         d = 16 * HexToWord(p[1]) + HexToWord(p[2]);
  //         if ((kind != 1 && kind != 2 && kind != 4) || d == 0) return E_INVAL;
  //       } else if (reject_bare_percent) return E_INVAL;
  //     } else if (check_plain) {
  //       if (kind == 1 || kind == 2) { if (c == 0) return E_INVAL; }
  //       else if (kind == 4
  //                && ((c <= 0x3E && (c == 0 || c == 34 || c == 60 || c == 62))
  //                    || c < 0x20)) return E_INVAL;
  //     }
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char16_t c = text[i];
    if (check_percent && c == u'%') {
      if (is_percent_encoded_octet(text.substr(i))) {
        const int high = hex_to_word(text[i + 1]);
        const int low = hex_to_word(text[i + 2]);
        // The decoded value is zero exactly when both digits are zero.
        if ((kind != 1 && kind != 2 && kind != 4) ||
            (high == 0 && low == 0)) {
          return false;
        }
      } else if (reject_bare_percent) {
        return false;
      }
    } else if (check_plain) {
      if (kind == 1 || kind == 2) {
        if (c == 0) return false;
      } else if (kind == 4) {
        if ((c <= 0x3Eu && (c == 0 || c == u'"' || c == u'<' || c == u'>')) ||
            c < 0x20u) {
          return false;
        }
      }
    }
  }
  return true;
}

bool validate_uri_scheme_char(char16_t c, int kind) {
  // ValidateComponents (0x18000F7E0), the scheme walk:
  //   if (kind == 1) {
  //     if ((c > 0x2E || c != '+' && c <= 0x2C)
  //         && (c >= 0x80 || (u8)(c - 'A') > 25 && (u8)(c - 'a') > 25
  //                            && (u8)(c - '0') > 9)) return E_INVAL;
  //   } else if (kind == 2) { if (c == 0) return E_INVAL; }
  //   else if (kind == 4) {
  //     if (c == 0 || c == '"' || c == '<' || c == '>' || c < 0x20)
  //       return E_INVAL;
  //   }
  if (kind == 1) {
    const bool punctuation = c == u'+' || c == u'-' || c == u'.';
    const bool alnum_or_high =
        c >= 0x80 || (c >= u'0' && c <= u'9') || (c >= u'A' && c <= u'Z') ||
        (c >= u'a' && c <= u'z');
    return punctuation || alnum_or_high;
  }
  if (kind == 2) return c != 0;
  if (kind == 4) {
    return !(c == 0 || c == u'"' || c == u'<' || c == u'>' || c < 0x20);
  }
  return true;
}

bool is_wchar_allowed_scheme(char16_t c, int kind) {
  // IsWCHARAllowed (0x180009AD8) with property 12 and the 4th argument true.
  // With allow_special set, kind 4 reduces to `c != 0`, which is what the
  // scheme walk was first modeled with.
  return is_wchar_allowed(12, c, kind, true);
}

bool is_wchar_allowed(int property, char16_t c, int kind, bool allow_special) {
  // IsWCHARAllowed (iertutil 0x180009AD8), from the assembly:
  //   if (kind == 1) {
  //     if (property == 6)
  //       return c && c != '/' && c != '?' && c != '\';   // 0x18003CF1C
  //     if (property == 12)
  //       return <scheme rules>;                          // 0x18003CEE0
  //     return c != 0;
  //   }
  //   if (kind == 2) return c != 0;
  //   if (kind == 4) {
  //     if (!c) return false;
  //     if (c == '"' || c == '<' || c == '>') return allow_special;
  //     if (c >= 0x20) return true;
  //     return allow_special;
  //   }
  //   return false;
  if (kind == 1) {
    if (property == 6) {
      return c != 0 && c != u'/' && c != u'?' && c != u'\\';
    }
    if (property == 12) return validate_uri_scheme_char(c, 1);
    return c != 0;
  }
  if (kind == 2) return c != 0;
  if (kind == 4) {
    if (c == 0) return false;
    if (c == u'"' || c == u'<' || c == u'>') return allow_special;
    if (c >= 0x20) return true;
    return allow_special;
  }
  return false;
}

bool validate_uri_scheme_text(u16string_view text, int kind,
                              bool check_percent, bool check_plain,
                              bool reject_bare_percent) {
  // ValidateComponents (0x18000F7E0), the scheme walk:
  //   for each code unit c:
  //     if (check_percent && c == '%') {
  //       if (IsPercentEncodedOctetW(...)) {
  //         d = 16 * HexToWord(p[1]) + HexToWord(p[2]);
  //         if (!IsWCHARAllowed(SCHEME_NAME, d, kind, true)) return E_INVAL;
  //       } else if (reject_bare_percent) return E_INVAL;
  //     } else if (check_plain) {
  //       <scheme rules>;
  //     }
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char16_t c = text[i];
    if (check_percent && c == u'%') {
      if (is_percent_encoded_octet(text.substr(i))) {
        const int decoded =
            16 * hex_to_word(text[i + 1]) + hex_to_word(text[i + 2]);
        if (!is_wchar_allowed_scheme(static_cast<char16_t>(decoded), kind)) {
          return false;
        }
      } else if (reject_bare_percent) {
        return false;
      }
    } else if (check_plain) {
      if (!validate_uri_scheme_char(c, kind)) return false;
    }
  }
  return true;
}

int uri_property_to_basic_uri_property(int property) {
  // UriPropertyToBasicUriProperty (0x18000C054), decoded from the assembly:
  //   p = property - 5;
  //   if (p == 0) return 6;  if (--p == 0) return 3;
  //   if (--p == 0) return 2; if (--p == 0) return 4;
  //   p -= 2; if (p == 0) return 5;
  //   p -= 2; if (p == 0) return 0;
  //   return p == 2 ? 1 : 0;
  switch (property) {
    case 5: return 6;
    case 6: return 3;
    case 7: return 2;
    case 8: return 4;
    case 10: return 5;
    case 14: return 1;
    default: return 0;
  }
}

int validate_uri_scheme_component(const UriComponentView& component) {
  // ValidateComponents (0x18000F7E0), the scheme pass:
  //   if (!text) skip;
  //   derive the flags;
  //   if (enter) {
  //     if (length != 1) walk;
  //     if (text[0] == '*') ok; else walk;
  //   }
  if (component.text == nullptr) return 0;
  const UriValidationFlags flags = uri_validation_flags(component);
  if (!flags.enter_loop) return 0;
  if (component.length == 1 && component.text[0] == u'*') return 0;
  const u16string_view text(component.text, component.length);
  if (!validate_uri_scheme_text(text,
                               static_cast<int>(component.scheme_info & 7u),
                               flags.check_percent, flags.check_plain,
                               flags.reject_bare_percent)) {
    return static_cast<int>(0x80070057u);
  }
  return 0;
}

}  // namespace edgehtml
