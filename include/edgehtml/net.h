// SPDX-License-Identifier: MIT
//
// Portable resource loading for MSEdge+: URLMon-inspired URL combination and
// MIME classification, iertutil scheme/MIME tables, and libcurl transport.
// Neither the Windows binding layer nor the WinINet request stack is emulated.
#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "edgehtml/types.h"

namespace edgehtml {

struct ParsedUrl {
  std::string scheme;
  std::string userinfo;
  std::string host;
  std::string port;
  std::string path;
  std::string query;
  std::string fragment;
  bool has_authority = false;
  bool has_query = false;
  bool has_fragment = false;
  bool valid = false;

  std::string authority() const;
  std::string to_string() const;
};

ParsedUrl parse_url(const std::string& url);
std::string resolve_url(const std::string& base_url,
                        const std::string& ref_url);
std::string base_directory_to_file_url(const std::string& dir);
std::string file_url_to_path(const std::string& url);
std::string percent_decode(const std::string& input);

// Reconstructs iertutil!GetPortFromUrlScheme (0x180018f90) using the
// 24-entry scheme table at 0x180082630 (-1 if scheme has no default port).
int default_port_for_scheme(const std::string& scheme);

// Reconstructs iertutil!FastMimeLookupKnownType (0x18002a770) /
// FastMimeGetFileExtension (0x18002a6a0) using the 15-entry table at 0x180134fe0.
std::string fast_mime_file_extension(const std::string& mime_type);
std::string mime_type_from_extension(const std::string& path_or_ext);

// Selected signatures and heuristics from urlmon!CContentAnalyzer::FindMimeFromData /
// CheckBinaryImageHeaders (0x180018fc8) / CheckBinaryHeaders (0x1800191b0) /
// CheckTextHeaders (0x180019460) / SampleData (0x1800189c0).
std::string sniff_mime_from_data(const std::uint8_t* data, std::size_t size,
                                 const std::string& proposed_mime = "",
                                 const std::string& url_hint = "");
std::string sniff_mime_from_data(const std::string& bytes,
                                 const std::string& proposed_mime = "",
                                 const std::string& url_hint = "");

struct DataUri {
  std::string mime_type;   // e.g. "image/png" or "text/plain;charset=US-ASCII"
  std::string media_type;  // lowercase type/subtype without parameters
  std::string charset;
  bool base64 = false;
  std::string data;
  bool valid = false;
};

std::string base64_decode(const std::string& input, bool* ok = nullptr);
DataUri parse_data_uri(const std::string& uri);

struct HttpHeader {
  std::string name;
  std::string value;
};

struct NetRequestOptions {
  std::string method = "GET";
  std::vector<HttpHeader> headers;
  std::string body;
  std::string user_agent =
      "Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 "
      "(KHTML, like Gecko) Chrome/70.0.3538.102 Safari/537.36 Edge/18.18362";
  std::string referer;
  std::string cookie_file;
  bool follow_redirects = true;
  int max_redirects = 10;
  long timeout_ms = 15000;
  long connect_timeout_ms = 10000;
  bool verify_tls = true;
  std::size_t max_bytes = 32u * 1024u * 1024u;
  std::string base_directory;
  bool allow_network = true;
  bool allow_file = true;
  bool use_cache = true;  // Small in-memory cache for file: GETs only.
};

struct NetResponse {
  bool ok = false;
  int status_code = 0;
  std::string final_url;
  std::string content_type;
  std::string sniffed_mime;
  std::string charset;
  std::vector<HttpHeader> headers;
  std::string body;
  std::string error;
  bool from_cache = false;

  std::string header_value(const std::string& name_ci) const;
};

class ResourceFetcher {
 public:
  using TransportFn = std::function<bool(
      const std::string& url, const NetRequestOptions& options, NetResponse* out)>;

  NetResponse fetch(const std::string& url,
                    const NetRequestOptions& options = NetRequestOptions());
  NetResponse fetch_resolved(
      const std::string& base_url, const std::string& ref_url,
      const NetRequestOptions& options = NetRequestOptions());

  void set_cache_enabled(bool enabled) { cache_enabled_ = enabled; }
  bool cache_enabled() const { return cache_enabled_; }
  void clear_cache() { cache_.clear(); }
  std::size_t cache_size() const { return cache_.size(); }

  // Optional custom HTTP/HTTPS transport hook (primarily for offline tests).
  void set_transport(TransportFn fn) { transport_ = std::move(fn); }

  // A non-throwing predicate, checked before each load and during HTTP transfers.
  void set_cancel_check(std::function<bool()> check) { cancelled_ = std::move(check); }
  bool cancelled() const { return cancelled_ && cancelled_(); }

 private:
  std::function<bool()> cancelled_;
  bool cache_enabled_ = true;
  std::unordered_map<std::string, NetResponse> cache_;
  TransportFn transport_;
};

// Extracts charset from a Content-Type header value (lowercased, empty if absent).
std::string parse_charset_from_content_type(const std::string& content_type);

// Recognizes classic JavaScript MIME essences, not module or import-map types.
// Callers must remove Content-Type parameters before testing the essence.
bool is_classic_javascript_mime(std::string_view essence);

// Decodes raw HTML/CSS response bytes to UTF-16 using BOM and Content-Type charset.
u16string decode_text_payload(const std::string& bytes,
                              const std::string& content_type,
                              const std::string& fallback_charset = "");

bool is_http_or_https_url(const std::string& url);

// Canonical scheme/host/effective-port tuple from the HTTP backend's parser.
// Empty for credentials, invalid URLs, unsupported schemes or no HTTP backend.
std::string http_origin_key(const std::string& url);

}  // namespace edgehtml
