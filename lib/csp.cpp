// SPDX-License-Identifier: MIT
#include "edgehtml/csp.h"

#include <algorithm>
#include <cctype>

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
        directive.schemes.empty() && !directive.unsafe_inline)
      continue;
    policy.directives.emplace_back(std::move(name), std::move(directive));
  }
  if (!policy.directives.empty()) policies_.push_back(std::move(policy));
}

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
  if (lower.size() >= 2 && lower.front() == '\'' && lower.back() == '\'')
    return;  // nonce/hash/strict-dynamic/unsafe-eval: not modeled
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

  // Host source: [scheme://]host[:port][/path].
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
    if (!all_digits(port)) return;
    source.port = port;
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
    const Policy& policy, CspResource type) const {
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
    if (!source.port.empty()) {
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

bool ContentSecurityPolicy::allows_inline(CspResource type) const {
  for (const Policy& policy : policies_) {
    const Directive* directive = find(policy, type);
    if (directive == nullptr) continue;
    if (!directive->unsafe_inline) return false;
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
