// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "edgehtml/types.h"

namespace edgehtml {

// Portable stand-in for Windows.Foundation.Uri / IUriRuntimeClass.
//
// Reconstructed property semantics are the ones consumed by the shell:
//   SchemeName  (IUriRuntimeClass vtable+0x88 helper "SchemeName::get")
//   Path        (vtable+0x68 helper reused as "FamilyName::get" on Uri)
//   Host        (authority host for hierarchical URIs)
//   Query       (including leading '?')
//   QueryParsed (Windows.Foundation.WwwFormUrlDecoder)
//   AbsoluteUri / AbsoluteCanonicalUri
//   ToString    (IUriStringable, used for ms-xbl-3d8b930f fallback)
//
// Unknown/opaque schemes (microsoft-edge:, about:, read:, ms-xbl-3d8b930f:)
// keep everything after the colon as the path, splitting a query only when the
// remainder itself starts with '?' or contains a '?' after the path portion,
// mirroring how the shell inspects Uri.Path vs Uri.Query.
class Uri {
 public:
  // Throws UriFormatError for inputs that WinRT's Uri constructor rejects.
  // flags are the urlmon CreateUri flags: bit 0x1000 disables the HTML URI
  // preprocessing, and mutually exclusive flag groups are rejected like
  // CreateUriPriv does.
  explicit Uri(u16string_view text, unsigned int flags = 0);

  // CreateUri results observed by CUri::Init (iertutil 0x180011390).
  static constexpr int kInvalidArgument = static_cast<int>(0x80070057u);
  static constexpr int kInetInvalidUrl = static_cast<int>(0x800C0002u);
  static constexpr int kInetSecurityProblem = static_cast<int>(0x800C000Eu);
  // 0, or kInetSecurityProblem for an HTTP(S) URI carrying userinfo, which
  // ValidateTypeConstraint treats as valid.
  int create_uri_result() const { return create_uri_result_; }

  const u16string& scheme() const { return scheme_; }
  const u16string& host() const { return host_; }
  // urlmon IUri::GetDomain equivalent (used by GetIsInAllowedDomainList,
  // 0x1408ee8bc, which calls IUri vtable slot 10 = GetDomain).
  u16string domain() const;
  const u16string& path() const { return path_; }
  const u16string& query() const { return query_; }
  const u16string& fragment() const { return fragment_; }
  const u16string& absolute_uri() const { return absolute_uri_; }
  // IUriRuntimeClassWithAbsoluteCanonicalUri::AbsoluteCanonicalUri
  const u16string& absolute_canonical_uri() const { return absolute_uri_; }
  // IUriStringable::ToString
  const u16string& to_string() const { return absolute_uri_; }

  // WwwFormUrlDecoder entries (decoded name/value pairs, in order).
  const std::vector<std::pair<u16string, u16string>>& query_parsed() const {
    return query_entries_;
  }
  // IWwwFormUrlDecoderRuntimeClass::GetFirstValueByName: throws
  // QueryParameterNotFound when no entry has the exact (case-sensitive) name.
  const u16string& first_value_by_name(u16string_view name) const;

  struct UriFormatError : std::runtime_error {
    explicit UriFormatError(const char* what,
                            int result = Uri::kInetInvalidUrl)
        : std::runtime_error(what), create_uri_result(result) {}
    int create_uri_result;
  };
  struct QueryParameterNotFound : std::runtime_error {
    using std::runtime_error::runtime_error;
  };

 private:
  void parse(u16string_view text);

  u16string scheme_;
  u16string host_;
  u16string path_;
  u16string query_;
  u16string fragment_;
  u16string absolute_uri_;
  int create_uri_result_ = 0;
  std::vector<std::pair<u16string, u16string>> query_entries_;
};

// Percent-decoding used by WwwFormUrlDecoder ('+' decodes to space).
u16string www_form_decode(u16string_view input);

// HexToWord (0x1801511FC): the value of a hex digit ('0'-'9', 'A'-'F',
// 'a'-'f'), or 0xFFFF.
int hex_to_word(char16_t c);

// IsPercentEncodedOctet (0x180151238): at least three code units remain, the
// first is '%' and the next two are hex digits.
bool is_percent_encoded_octet(u16string_view text);

// The UriComponents fields CUri::ValidateComponents (0x18000F7E0) reads: the
// scheme-info dword at +56 (its low 3 bits select the scheme rules), the flags
// dword at +64, and the component text at +112 with its length at +120.
struct UriComponentView {
  std::uint32_t scheme_info = 0;   // +56
  std::uint32_t flags = 0;         // +64
  const char16_t* text = nullptr;  // +112
  std::uint32_t length = 0;        // +120
};

// The booleans derived at the start of ValidateComponents.
struct UriValidationFlags {
  bool check_percent = true;       // validate '%' escapes
  bool check_plain = true;         // validate non-'%' code units
  bool reject_bare_percent = true; // a malformed '%' is an error
  bool enter_loop = true;          // the component text is walked
};
UriValidationFlags uri_validation_flags(const UriComponentView& component);

// ValidateComponents' per-component walk (0x18000F7E0) for the components
// after the scheme (host, user name, password, query, path, fragment). `kind`
// is the 3-bit scheme rule: 1/2 reject a NUL, 4 also rejects '"', '<', '>'
// and controls. A '%' escape must be two hex digits; its decoded value must be
// non-zero and the kind must be 1, 2 or 4, while a malformed escape is an
// error only when `reject_bare_percent`. Returns false on a rejection.
bool validate_uri_component_text(u16string_view text, int kind,
                                 bool check_percent, bool check_plain,
                                 bool reject_bare_percent);

// ValidateComponents' scheme walk (0x18000F7E0), the plain-character rules:
// kind 1 allows '+', '-', '.', ASCII alphanumerics and any code unit >= 0x80;
// kinds 2 and 4 reject NUL, kind 4 also '"', '<', '>', and controls below
// 0x20; every other kind accepts anything.
bool validate_uri_scheme_char(char16_t c, int kind);

// IsWCHARAllowed (iertutil 0x180009AD8) for Uri_PROPERTY_SCHEME_NAME with its
// 4th argument true, decoded from the assembly: kind 1 uses the scheme
// character rule, kinds 2 and 4 accept any non-zero code unit, other kinds
// accept nothing.
bool is_wchar_allowed_scheme(char16_t c, int kind);

// IsWCHARAllowed (iertutil 0x180009AD8) for any property, decoded from the
// assembly: kind 1 applies property 6's rule (`c` and not '/', '?' or '\\'),
// property 12's scheme rule, or `c != 0`; kind 2 is `c != 0`; kind 4 rejects
// NUL, '"', '<', '>' and (unless `allow_special`) controls below 0x20; any
// other kind allows nothing.
bool is_wchar_allowed(int property, char16_t c, int kind, bool allow_special);

// ValidateComponents' scheme walk (0x18000F7E0): a '%' escape must be two hex
// digits whose decoded code unit is accepted (a malformed escape errors when
// `reject_bare_percent`); otherwise the plain rule applies when
// `check_plain` is set. Returns false on a rejection.
bool validate_uri_scheme_text(u16string_view text, int kind,
                              bool check_percent, bool check_plain,
                              bool reject_bare_percent);

// UriPropertyToBasicUriProperty (iertutil 0x18000C054): maps a URI property to
// its basic property - 5->6, 6->3, 7->2, 8->4, 10->5, 14->1, otherwise 0.
int uri_property_to_basic_uri_property(int property);

// ValidateComponents (0x18000F7E0), the scheme pass: skip a null text; derive
// the flags; a single '*' is accepted, otherwise the scheme walk validates the
// text. Returns 0 or E_INVALIDARG.
int validate_uri_scheme_component(const UriComponentView& component);

}  // namespace edgehtml
