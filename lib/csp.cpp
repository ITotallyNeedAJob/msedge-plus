// SPDX-License-Identifier: MIT
#include "edgehtml/csp.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>

#include "edgehtml/net.h"

namespace edgehtml {
namespace {

bool ascii_space(char c) {
  return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f';
}

std::string lower_ascii(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (char c : text)
    out.push_back(c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c);
  return out;
}

bool all_digits(std::string_view text) {
  return !text.empty() &&
         std::all_of(text.begin(), text.end(),
                     [](char c) { return c >= '0' && c <= '9'; });
}

std::string effective_port(const ParsedUrl& url) {
  if (!url.port.empty()) return url.port;
  return url.scheme == "https" ? "443" : "80";
}

std::uint32_t rotr(std::uint32_t value, int bits) {
  return (value >> bits) | (value << (32 - bits));
}

// Compact SHA-256 for CSP inline-script/style hash sources.
std::array<unsigned char, 32> sha256(std::string_view data) {
  static constexpr std::uint32_t k[64] = {
      0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
      0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3,
      0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786,
      0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
      0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
      0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13,
      0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b,
      0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
      0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
      0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208,
      0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2};
  std::uint32_t h[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                       0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
  std::string padded(data);
  padded.push_back(static_cast<char>(0x80));
  while (padded.size() % 64 != 56) padded.push_back('\0');
  const std::uint64_t bits = static_cast<std::uint64_t>(data.size()) * 8;
  for (int shift = 56; shift >= 0; shift -= 8)
    padded.push_back(static_cast<char>((bits >> shift) & 0xff));
  for (std::size_t offset = 0; offset < padded.size(); offset += 64) {
    std::uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
      const auto* p = reinterpret_cast<const unsigned char*>(padded.data()) +
                      offset + static_cast<std::size_t>(i) * 4;
      w[i] = (static_cast<std::uint32_t>(p[0]) << 24) |
             (static_cast<std::uint32_t>(p[1]) << 16) |
             (static_cast<std::uint32_t>(p[2]) << 8) |
             static_cast<std::uint32_t>(p[3]);
    }
    for (int i = 16; i < 64; ++i) {
      const std::uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^
                               (w[i - 15] >> 3);
      const std::uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^
                              (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    std::uint32_t v[8];
    for (int i = 0; i < 8; ++i) v[i] = h[i];
    for (int i = 0; i < 64; ++i) {
      const std::uint32_t s1 = rotr(v[4], 6) ^ rotr(v[4], 11) ^ rotr(v[4], 25);
      const std::uint32_t ch = (v[4] & v[5]) ^ (~v[4] & v[6]);
      const std::uint32_t t1 = v[7] + s1 + ch + k[i] + w[i];
      const std::uint32_t s0 = rotr(v[0], 2) ^ rotr(v[0], 13) ^ rotr(v[0], 22);
      const std::uint32_t maj = (v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]);
      const std::uint32_t t2 = s0 + maj;
      v[7] = v[6]; v[6] = v[5]; v[5] = v[4]; v[4] = v[3] + t1;
      v[3] = v[2]; v[2] = v[1]; v[1] = v[0]; v[0] = t1 + t2;
    }
    for (int i = 0; i < 8; ++i) h[i] += v[i];
  }
  std::array<unsigned char, 32> out{};
  for (int i = 0; i < 8; ++i)
    for (int j = 0; j < 4; ++j)
      out[static_cast<std::size_t>(i) * 4 + static_cast<std::size_t>(j)] =
          static_cast<unsigned char>((h[i] >> (24 - j * 8)) & 0xff);
  return out;
}

std::string base64(std::string_view bytes) {
  static constexpr char kAlphabet[] =
      "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  for (std::size_t i = 0; i < bytes.size(); i += 3) {
    const auto b0 = static_cast<unsigned char>(bytes[i]);
    const auto b1 = i + 1 < bytes.size() ? static_cast<unsigned char>(bytes[i + 1]) : 0;
    const auto b2 = i + 2 < bytes.size() ? static_cast<unsigned char>(bytes[i + 2]) : 0;
    out.push_back(kAlphabet[b0 >> 2]);
    out.push_back(kAlphabet[((b0 & 3) << 4) | (b1 >> 4)]);
    out.push_back(i + 1 < bytes.size() ? kAlphabet[((b1 & 15) << 2) | (b2 >> 6)] : '=');
    out.push_back(i + 2 < bytes.size() ? kAlphabet[b2 & 63] : '=');
  }
  return out;
}

}  // namespace

ContentSecurityPolicy::ContentSecurityPolicy(std::string document_url,
                                             std::string_view header) {
  document_origin_ = http_origin_key(document_url);
  if (header.size() > kMaxHeaderBytes) header = header.substr(0, kMaxHeaderBytes);
  std::size_t position = 0;
  while (position <= header.size() && policies_.size() < kMaxPolicies) {
    const std::size_t comma = header.find(',', position);
    const std::string_view chunk = header.substr(
        position, comma == std::string_view::npos ? header.size() - position
                                                  : comma - position);
    parse_policy(chunk);
    if (comma == std::string_view::npos) break;
    position = comma + 1;
  }
}

void ContentSecurityPolicy::parse_policy(std::string_view text) {
  Policy policy;
  std::size_t position = 0;
  while (position < text.size() && policy.directives.size() < kMaxDirectives) {
    const std::size_t semicolon = text.find(';', position);
    const std::string_view segment = text.substr(
        position, semicolon == std::string_view::npos ? text.size() - position
                                                     : semicolon - position);
    position = semicolon == std::string_view::npos ? text.size() : semicolon + 1;

    std::size_t i = 0;
    while (i < segment.size() && ascii_space(segment[i])) ++i;
    const std::size_t name_start = i;
    while (i < segment.size() && !ascii_space(segment[i])) ++i;
    if (i == name_start) continue;
    std::string name = lower_ascii(segment.substr(name_start, i - name_start));
    bool duplicate = false;
    for (const auto& existing : policy.directives)
      if (existing.first == name) duplicate = true;
    Directive directive;
    std::size_t source_count = 0;
    while (i < segment.size() && source_count < kMaxSources) {
      while (i < segment.size() && ascii_space(segment[i])) ++i;
      const std::size_t start = i;
      while (i < segment.size() && !ascii_space(segment[i])) ++i;
      if (i == start) break;
      add_source(&directive, std::string(segment.substr(start, i - start)));
      ++source_count;
    }
    if (duplicate) continue;
    // 'none' only counts when it is the sole source expression.
    if (directive.none && (!directive.sources.empty() || directive.any ||
                           !directive.schemes.empty()))
      directive.none = false;
    if (!directive.none && directive.sources.empty() && !directive.any &&
        directive.schemes.empty() && !directive.unsafe_inline &&
        directive.nonces.empty() && directive.hashes.empty())
      continue;
    policy.directives.emplace_back(std::move(name), std::move(directive));
  }
  if (!policy.directives.empty()) policies_.push_back(std::move(policy));
}

namespace {

bool is_host_name_char(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9') || c == '-';
}

// Ported from CContentSecurityPolicyParser::TryAsHostSource
// (edgehtml.dll 0x180058080), keeping its accept/reject rules:
// optional scheme:// (only when the token is longer than 5 characters),
// non-empty host, a leading '*' that must be its own label, no repeated or
// trailing dots, and an optional ':' port of digits or '*'.
bool edge_valid_host_source(std::string_view token) {
  const std::size_t n = token.size();
  std::size_t scheme_len = 0;
  if (n > 5 && ((token[0] >= 'a' && token[0] <= 'z') ||
                (token[0] >= 'A' && token[0] <= 'Z'))) {
    std::size_t i = 1;
    while (i < n) {
      const char c = token[i];
      if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.'))
        break;
      ++i;
    }
    if (i + 3 <= n && token.compare(i, 3, "://") == 0) scheme_len = i + 3;
  }
  const std::size_t remaining = n - scheme_len;
  if (remaining == 0) return false;
  const std::string_view host = token.substr(scheme_len);
  std::size_t len = host[0] == '*' ? 1 : 0;
  while (len < remaining) {
    const char c = host[len];
    if (is_host_name_char(c)) {
      if (len != 0 && host[len - 1] == '*') return false;
      ++len;
    } else if (c == '.') {
      if (len == 0 || host[len - 1] == '.') return false;
      ++len;
    } else {
      break;
    }
  }
  if (len == 0 || host[len - 1] == '.') return false;
  const std::size_t rest = remaining - len;
  std::size_t port_len = 0;
  if (rest != 0 && host[len] == ':') {
    port_len = 1;
    if (rest <= 1) return false;
    std::size_t k = len + 1;
    if (host[k] == '*') {
      port_len = 2;
    } else {
      while (k < remaining && host[k] >= '0' && host[k] <= '9') {
        ++port_len;
        ++k;
      }
      if (port_len < 2) return false;
    }
  }
  if (rest != port_len && host[len + port_len] != '/') return false;
  return true;
}

}  // namespace

void ContentSecurityPolicy::add_source(Directive* directive,
                                       const std::string& token) {
  if (token.empty()) return;
  const std::string lower = lower_ascii(token);
  if (lower == "'none'") {
    directive->none = true;
    return;
  }
  if (lower == "'self'") {
    Source source;
    source.self = true;
    directive->sources.push_back(std::move(source));
    return;
  }
  if (lower == "'unsafe-inline'") {
    directive->unsafe_inline = true;
    return;
  }
  if (lower.rfind("'nonce-", 0) == 0 && lower.back() == '\'' && lower.size() > 8) {
    const std::string nonce = token.substr(7, token.size() - 8);
    if (nonce.size() <= 128) directive->nonces.push_back(nonce);
    return;
  }
  if (lower.rfind("'sha256-", 0) == 0 && lower.back() == '\'' && lower.size() > 10) {
    directive->hashes.push_back(token.substr(8, token.size() - 9));
    return;
  }
  if (lower.size() >= 2 && lower.front() == '\'' && lower.back() == '\'')
    return;  // sha384/sha512/strict-dynamic/unsafe-eval/unsafe-hashes: not modeled
  if (token == "*") {
    directive->any = true;
    return;
  }
  // Scheme source: "<scheme>:".
  if (lower.size() >= 2 && lower.back() == ':') {
    bool valid = true;
    for (std::size_t i = 0; i + 1 < lower.size(); ++i) {
      const char c = lower[i];
      if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '+' ||
            c == '-' || c == '.')) {
        valid = false;
        break;
      }
    }
    if (valid) directive->schemes.push_back(lower);
    return;
  }

  // Host source: [scheme://]host[:port][/path]. EdgeHTML's TryAsHostSource
  // rejects malformed hosts (wildcard not its own label, repeated/trailing
  // dots, bad port) and silently drops the source.
  if (!edge_valid_host_source(token)) return;
  Source source;
  std::string rest = token;
  const std::size_t scheme_end = rest.find("://");
  if (scheme_end != std::string::npos) {
    source.scheme = lower_ascii(rest.substr(0, scheme_end));
    if (source.scheme != "http" && source.scheme != "https") return;
    rest = rest.substr(scheme_end + 3);
  }
  const std::size_t slash = rest.find('/');
  if (slash != std::string::npos) {
    source.path = rest.substr(slash);
    rest.resize(slash);
  }
  if (rest.empty() || rest.find('@') != std::string::npos) return;
  const std::size_t colon = rest.rfind(':');
  if (colon != std::string::npos) {
    const std::string port = rest.substr(colon + 1);
    if (port == "*") {
      // TryAsHostSource: a '*' port is kept as a wildcard source (type 10).
      source.wildcard_port = true;
    } else {
      if (!all_digits(port)) return;
      source.port = port;
    }
    rest.resize(colon);
  }
  if (rest.rfind("*.", 0) == 0) {
    source.wildcard_host = true;
    source.host = lower_ascii(rest.substr(2));
  } else {
    source.host = lower_ascii(rest);
  }
  if (source.host.empty()) return;
  directive->sources.push_back(std::move(source));
}

const ContentSecurityPolicy::Directive* ContentSecurityPolicy::find(
    const Policy& policy, CspResource type, bool attribute) const {
  auto lookup = [&](const char* name) -> const Directive* {
    for (const auto& entry : policy.directives)
      if (entry.first == name) return &entry.second;
    return nullptr;
  };
  switch (type) {
    case CspResource::Script:
      if (const auto* d = lookup("script-src-elem")) return d;
      if (const auto* d = lookup("script-src")) return d;
      break;
    case CspResource::Style:
      if (attribute) {
        if (const auto* d = lookup("style-src-attr")) return d;
        if (const auto* d = lookup("style-src")) return d;
        break;
      }
      if (const auto* d = lookup("style-src-elem")) return d;
      if (const auto* d = lookup("style-src")) return d;
      break;
    case CspResource::Image:
      if (const auto* d = lookup("img-src")) return d;
      break;
    case CspResource::Connect:
      if (const auto* d = lookup("connect-src")) return d;
      break;
    case CspResource::Font:
      if (const auto* d = lookup("font-src")) return d;
      break;
    case CspResource::Media:
      if (const auto* d = lookup("media-src")) return d;
      break;
    case CspResource::Object:
      if (const auto* d = lookup("object-src")) return d;
      break;
    case CspResource::Frame:
      if (const auto* d = lookup("frame-src")) return d;
      if (const auto* d = lookup("child-src")) return d;
      break;
    case CspResource::FormAction:
      // form-action has no default-src fallback (CSP3).
      return lookup("form-action");
  }
  return lookup("default-src");
}

bool ContentSecurityPolicy::directive_allows(const Directive& directive,
                                             const std::string& url) const {
  if (directive.none) return false;
  const ParsedUrl parsed = parse_url(url);
  const std::string scheme = lower_ascii(parsed.scheme);
  if (scheme == "data" || scheme == "blob" || scheme == "filesystem") {
    for (const std::string& allowed : directive.schemes)
      if (allowed == scheme + ":") return true;
    return false;
  }
  if (scheme != "http" && scheme != "https") return false;
  if (directive.any) return true;
  const std::string host = lower_ascii(parsed.host);
  const std::string port = effective_port(parsed);
  const std::string path = parsed.path.empty() ? "/" : parsed.path;
  for (const Source& source : directive.sources) {
    if (source.self) {
      if (!document_origin_.empty() && http_origin_key(url) == document_origin_)
        return true;
      continue;
    }
    if (!source.scheme.empty()) {
      if (source.scheme == "http") {
        if (scheme != "http" && scheme != "https") continue;
      } else if (source.scheme != scheme) {
        continue;
      }
    }
    if (source.wildcard_host) {
      if (host.size() <= source.host.size() ||
          host.compare(host.size() - source.host.size(), source.host.size(),
                       source.host) != 0 ||
          host[host.size() - source.host.size() - 1] != '.')
        continue;
    } else if (host != source.host) {
      continue;
    }
    if (source.wildcard_port) {
      // any port matches
    } else if (!source.port.empty()) {
      if (source.port != port) continue;
    } else if (port != (scheme == "https" ? "443" : "80")) {
      continue;
    }
    if (!source.path.empty()) {
      if (source.path.back() == '/') {
        if (path.rfind(source.path, 0) != 0) continue;
      } else if (path != source.path &&
                 path.rfind(source.path + "/", 0) != 0) {
        continue;
      }
    }
    return true;
  }
  for (const std::string& allowed : directive.schemes) {
    if (allowed == "http:" && (scheme == "http" || scheme == "https"))
      return true;
    if (allowed == "https:" && scheme == "https") return true;
  }
  return false;
}

bool ContentSecurityPolicy::allows(CspResource type,
                                   const std::string& url) const {
  for (const Policy& policy : policies_) {
    const Directive* directive = find(policy, type);
    if (directive == nullptr) continue;  // no applicable directive: allowed
    if (!directive_allows(*directive, url)) return false;
  }
  return true;
}

bool ContentSecurityPolicy::directive_allows_inline(const Directive& directive,
                                                   std::string_view content,
                                                   std::string_view nonce) {
  if (!nonce.empty()) {
    for (const std::string& allowed : directive.nonces)
      if (allowed == nonce) return true;
  }
  if (!content.empty() && !directive.hashes.empty()) {
    const auto digest = sha256(content);
    const std::string encoded = base64(std::string_view(
        reinterpret_cast<const char*>(digest.data()), digest.size()));
    for (const std::string& allowed : directive.hashes)
      if (allowed == encoded) return true;
  }
  // Per CSP, a nonce or hash source makes 'unsafe-inline' ineffective.
  if (directive.unsafe_inline && directive.nonces.empty() &&
      directive.hashes.empty())
    return true;
  return false;
}

bool ContentSecurityPolicy::allows_inline(CspResource type,
                                          std::string_view content,
                                          std::string_view nonce) const {
  for (const Policy& policy : policies_) {
    const Directive* directive = find(policy, type);
    if (directive == nullptr) continue;
    if (!directive_allows_inline(*directive, content, nonce)) return false;
  }
  return true;
}

bool ContentSecurityPolicy::allows_style_attribute(
    std::string_view content) const {
  for (const Policy& policy : policies_) {
    const Directive* directive = find(policy, CspResource::Style, true);
    if (directive == nullptr) continue;
    if (!directive_allows_inline(*directive, content, {})) return false;
  }
  return true;
}

bool cors_origin_allowed(std::string_view allow_origin,
                         std::string_view origin) {
  if (allow_origin == "*") return true;
  return !allow_origin.empty() && !origin.empty() &&
         allow_origin == origin;
}

}  // namespace edgehtml
