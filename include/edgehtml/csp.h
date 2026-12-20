// SPDX-License-Identifier: MIT
//
// Bounded Content-Security-Policy parsing and source matching for the isolated
// document pipeline. This is a portable policy engine, not a reconstruction of
// EdgeHTML's CSP implementation.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace edgehtml {

enum class CspResource {
  Script,
  Style,
  Image,
  Connect,
  Font,
  Media,
  Object,
  Frame,
  FormAction,
};

// Parses one combined Content-Security-Policy header value (policies separated
// by commas) and matches URLs against it. Supported source expressions:
// 'none', 'self', 'unsafe-inline', '*', scheme sources (https:, data:) and host
// sources ([scheme://]host[:port][/path], including *.host). Nonces, hashes,
// 'strict-dynamic', report-only delivery and non-fetch directives are not
// modeled. Every policy in the header must allow a request.
class ContentSecurityPolicy {
 public:
  static constexpr std::size_t kMaxHeaderBytes = 8192;
  static constexpr std::size_t kMaxPolicies = 8;
  static constexpr std::size_t kMaxDirectives = 32;
  static constexpr std::size_t kMaxSources = 64;

  ContentSecurityPolicy() = default;
  ContentSecurityPolicy(std::string document_url, std::string_view header);

  bool empty() const { return policies_.empty(); }
  bool allows(CspResource type, const std::string& url) const;
  // Inline element check. A nonce or a matching sha256 hash authorizes the
  // content; 'unsafe-inline' only counts when no nonce/hash source is present.
  bool allows_inline(CspResource type, std::string_view content = {},
                     std::string_view nonce = {}) const;
  // Inline style="" attribute (style-src-attr -> style-src -> default-src).
  bool allows_style_attribute(std::string_view content) const;

 private:
  struct Source {
    std::string scheme;
    std::string host;
    std::string port;
    std::string path;
    bool wildcard_host = false;
  bool wildcard_port = false;
    bool self = false;
  };
  struct Directive {
    bool none = false;
    bool any = false;
    bool unsafe_inline = false;
    std::vector<Source> sources;
    std::vector<std::string> schemes;  // lower-case with trailing ':'
    std::vector<std::string> nonces;
    std::vector<std::string> hashes;  // base64 sha256 digests
  };
  struct Policy {
    std::vector<std::pair<std::string, Directive>> directives;
  };

  void parse_policy(std::string_view text);
  static void add_source(Directive* directive, const std::string& token);
  const Directive* find(const Policy& policy, CspResource type,
                        bool attribute = false) const;
  bool directive_allows(const Directive& directive,
                        const std::string& url) const;
  static bool directive_allows_inline(const Directive& directive,
                                     std::string_view content,
                                     std::string_view nonce);

  std::vector<Policy> policies_;
  std::string document_origin_;
};

// CORS check for a cross-origin response: a single Access-Control-Allow-Origin
// value must be `*` or exactly the requesting origin.
bool cors_origin_allowed(std::string_view allow_origin,
                         std::string_view origin);

}  // namespace edgehtml
