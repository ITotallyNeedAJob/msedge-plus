// SPDX-License-Identifier: MIT
//
// Portable networking, RFC 3986 URL resolution, MIME sniffing (urlmon),
// scheme-port / FastMime tables (iertutil), data: URI decoding, and libcurl
// HTTP/HTTPS resource fetching.
#include "edgehtml/net.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <sstream>

#ifdef EDGEHTML_HAVE_LIBCURL
#include <curl/curl.h>
#endif

namespace edgehtml {
namespace {

std::string lower_ascii_str(const std::string& s) {
  std::string out = s;
  for (char& c : out) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return out;
}

bool ieq_ascii(const std::string& a, const std::string& b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    char ca = (a[i] >= 'A' && a[i] <= 'Z') ? static_cast<char>(a[i] + 32)
                                           : a[i];
    char cb = (b[i] >= 'A' && b[i] <= 'Z') ? static_cast<char>(b[i] + 32)
                                           : b[i];
    if (ca != cb) return false;
  }
  return true;
}

bool istarts_with_bytes(const std::uint8_t* data, std::size_t size,
                        const char* prefix) {
  std::size_t n = std::strlen(prefix);
  if (size < n) return false;
  for (std::size_t i = 0; i < n; ++i) {
    char a = static_cast<char>(data[i]);
    char b = prefix[i];
    if (a >= 'A' && a <= 'Z') a = static_cast<char>(a + 32);
    if (b >= 'A' && b <= 'Z') b = static_cast<char>(b + 32);
    if (a != b) return false;
  }
  return true;
}

bool starts_with_bytes(const std::uint8_t* data, std::size_t size,
                       const char* prefix) {
  std::size_t n = std::strlen(prefix);
  if (size < n) return false;
  return std::memcmp(data, prefix, n) == 0;
}

bool match_be_dword_at(const std::uint8_t* data, std::size_t size,
                       std::size_t offset, std::uint32_t expected) {
  if (offset + 4 > size) return false;
  std::uint32_t got = (static_cast<std::uint32_t>(data[offset]) << 24) |
                      (static_cast<std::uint32_t>(data[offset + 1]) << 16) |
                      (static_cast<std::uint32_t>(data[offset + 2]) << 8) |
                      static_cast<std::uint32_t>(data[offset + 3]);
  return got == expected;
}

std::string trim_ascii(const std::string& s) {
  std::size_t i = 0, j = s.size();
  while (i < j && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n'))
    ++i;
  while (j > i &&
         (s[j - 1] == ' ' || s[j - 1] == '\t' || s[j - 1] == '\r' ||
          s[j - 1] == '\n')) {
    --j;
  }
  return s.substr(i, j - i);
}

int hex_val(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool is_scheme_first_char(char c) {
  return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z');
}

bool is_scheme_char_ascii(char c) {
  return is_scheme_first_char(c) || (c >= '0' && c <= '9') || c == '+' ||
         c == '-' || c == '.';
}

// RFC 3986 section 5.2.4 remove_dot_segments.
std::string remove_dot_segments(const std::string& input) {
  std::string in = input;
  std::string out;
  while (!in.empty()) {
    if (in.rfind("../", 0) == 0) {
      in.erase(0, 3);
    } else if (in.rfind("./", 0) == 0) {
      in.erase(0, 2);
    } else if (in.rfind("/./", 0) == 0) {
      in.replace(0, 3, "/");
    } else if (in == "/.") {
      in = "/";
    } else if (in.rfind("/../", 0) == 0) {
      in.replace(0, 4, "/");
      auto slash = out.find_last_of('/');
      if (slash != std::string::npos) out.resize(slash);
      else out.clear();
    } else if (in == "/..") {
      in = "/";
      auto slash = out.find_last_of('/');
      if (slash != std::string::npos) out.resize(slash);
      else out.clear();
    } else if (in == "." || in == "..") {
      in.clear();
    } else {
      std::size_t pos = 0;
      if (in[0] == '/') pos = 1;
      auto next_slash = in.find('/', pos);
      if (next_slash == std::string::npos) {
        out += in;
        in.clear();
      } else {
        out.append(in, 0, next_slash);
        in.erase(0, next_slash);
      }
    }
  }
  return out;
}

std::string merge_paths(const ParsedUrl& base, const std::string& rel_path) {
  if (base.has_authority && base.path.empty()) {
    return "/" + rel_path;
  }
  auto slash = base.path.find_last_of('/');
  if (slash == std::string::npos) {
    return rel_path;
  }
  return base.path.substr(0, slash + 1) + rel_path;
}

void split_authority(const std::string& auth, ParsedUrl* out) {
  std::string hostport = auth;
  auto at = auth.rfind('@');
  if (at != std::string::npos) {
    out->userinfo = auth.substr(0, at);
    hostport = auth.substr(at + 1);
  }
  if (!hostport.empty() && hostport[0] == '[') {
    auto close_br = hostport.find(']');
    if (close_br != std::string::npos) {
      out->host = lower_ascii_str(hostport.substr(0, close_br + 1));
      if (close_br + 1 < hostport.size() && hostport[close_br + 1] == ':') {
        out->port = hostport.substr(close_br + 2);
      }
      return;
    }
  }
  auto colon = hostport.rfind(':');
  if (colon != std::string::npos) {
    bool digits = true;
    for (std::size_t i = colon + 1; i < hostport.size(); ++i) {
      if (hostport[i] < '0' || hostport[i] > '9') {
        digits = false;
        break;
      }
    }
    if (digits) {
      out->host = lower_ascii_str(hostport.substr(0, colon));
      out->port = hostport.substr(colon + 1);
      return;
    }
  }
  out->host = lower_ascii_str(hostport);
}

struct SchemePortEntry {
  const char* scheme;
  int port;
};

// Recovered from iertutil.dll @ 0x180082630 (24 entries, GetPortFromUrlScheme).
constexpr SchemePortEntry kSchemePortTable[] = {
    {"ftp", 21},    {"http", 80},   {"gopher", 70}, {"nntp", 119},
    {"telnet", 23}, {"wais", 210},  {"https", 443},
};

struct FastMimeEntry {
  const char* mime;
  const char* ext;
};

// Recovered from iertutil.dll @ 0x180134FE0 (15 entries).
constexpr FastMimeEntry kFastMimeTable[] = {
    {"image/gif", ".gif"},
    {"image/jpeg", ".jpg"},
    {"image/png", ".png"},
    {"application/x-javascript", ".js"},
    {"application/javascript", ".js"},
    {"text/javascript", ".js"},
    {"text/html", ".htm"},
    {"text/css", ".css"},
    {"text/xml", ".xml"},
    {"text/plain", ".txt"},
    {"application/x-shockwave-flash", ".swf"},
    {"image/x-icon", ".ico"},
    {"application/xml", ".xml"},
    {"application/json", ".json"},
    {"application/zip", ".zip"},
};

#ifdef EDGEHTML_HAVE_LIBCURL
std::once_flag g_curl_init_once;

void ensure_curl_init() {
  std::call_once(g_curl_init_once, []() { curl_global_init(CURL_GLOBAL_DEFAULT); });
}

struct CurlWriteCtx {
  std::string* body;
  std::size_t max_bytes;
  bool overflow = false;
};

// A server controls both header size and count; keep them bounded before they
// reach NetResponse or the resource cache.
constexpr std::size_t kMaxResponseHeaderBytes = 128u * 1024u;
constexpr std::size_t kMaxResponseHeaderCount = 256;

struct CurlHeaderCtx {
  std::vector<HttpHeader>* headers;
  std::size_t bytes = 0;
  std::size_t count = 0;
  bool overflow = false;
};

int curl_progress_cb(void* data, curl_off_t, curl_off_t, curl_off_t, curl_off_t) {
  const auto& cancelled = *static_cast<const std::function<bool()>*>(data);
  return cancelled() ? 1 : 0;
}

std::size_t curl_write_cb(char* ptr, std::size_t size, std::size_t nmemb,
                          void* userdata) {
  auto* ctx = static_cast<CurlWriteCtx*>(userdata);
  std::size_t total = size * nmemb;
  if (ctx->body->size() + total > ctx->max_bytes) {
    ctx->overflow = true;
    return 0;
  }
  ctx->body->append(ptr, total);
  return total;
}

std::size_t curl_header_cb(char* buffer, std::size_t size, std::size_t nitems,
                           void* userdata) {
  std::size_t total = size * nitems;
  auto* ctx = static_cast<CurlHeaderCtx*>(userdata);
  if (ctx->overflow) return 0;
  if (total > kMaxResponseHeaderBytes ||
      ctx->bytes > kMaxResponseHeaderBytes - total) {
    ctx->overflow = true;
    return 0;
  }
  ctx->bytes += total;
  auto* headers = ctx->headers;
  std::string line(buffer, total);
  while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
    line.pop_back();
  if (line.rfind("HTTP/", 0) == 0) {
    // New response header block (e.g. after a redirect).
    headers->clear();
    return total;
  }
  auto colon = line.find(':');
  if (colon != std::string::npos) {
    if (ctx->count >= kMaxResponseHeaderCount) {
      ctx->overflow = true;
      return 0;
    }
    ++ctx->count;
    headers->push_back(HttpHeader{trim_ascii(line.substr(0, colon)),
                                  trim_ascii(line.substr(colon + 1))});
  }
  return total;
}
#endif

}  // namespace

std::string ParsedUrl::authority() const {
  std::string out;
  if (!userinfo.empty()) out += userinfo + "@";
  out += host;
  if (!port.empty()) out += ":" + port;
  return out;
}

std::string ParsedUrl::to_string() const {
  std::string out;
  if (!scheme.empty()) out += scheme + ":";
  if (has_authority) out += "//" + authority();
  out += path;
  if (has_query) out += "?" + query;
  if (has_fragment) out += "#" + fragment;
  return out;
}

std::string percent_decode(const std::string& input) {
  std::string out;
  out.reserve(input.size());
  for (std::size_t i = 0; i < input.size(); ++i) {
    if (input[i] == '%' && i + 2 < input.size()) {
      int hi = hex_val(input[i + 1]);
      int lo = hex_val(input[i + 2]);
      if (hi >= 0 && lo >= 0) {
        out.push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
        continue;
      }
    }
    out.push_back(input[i]);
  }
  return out;
}

ParsedUrl parse_url(const std::string& raw) {
  ParsedUrl out;
  std::string s = trim_ascii(raw);
  if (s.empty()) return out;

  std::size_t pos = 0;
  // Detect scheme: alpha *( alpha / digit / "+" / "-" / "." ) ":"
  std::size_t colon = std::string::npos;
  if (is_scheme_first_char(s[0])) {
    for (std::size_t i = 1; i < s.size(); ++i) {
      if (s[i] == ':') {
        colon = i;
        break;
      }
      if (!is_scheme_char_ascii(s[i])) break;
    }
  }
  if (colon != std::string::npos) {
    out.scheme = lower_ascii_str(s.substr(0, colon));
    pos = colon + 1;
  }

  // Fragment.
  std::size_t end = s.size();
  auto hash = s.find('#', pos);
  if (hash != std::string::npos) {
    out.has_fragment = true;
    out.fragment = s.substr(hash + 1);
    end = hash;
  }

  // Query.
  auto qmark = s.find('?', pos);
  if (qmark != std::string::npos && qmark < end) {
    out.has_query = true;
    out.query = s.substr(qmark + 1, end - (qmark + 1));
    end = qmark;
  }

  // Authority.
  if (pos + 1 < end && s[pos] == '/' && s[pos + 1] == '/') {
    out.has_authority = true;
    std::size_t auth_start = pos + 2;
    auto slash = s.find('/', auth_start);
    std::size_t auth_end =
        (slash != std::string::npos && slash < end) ? slash : end;
    split_authority(s.substr(auth_start, auth_end - auth_start), &out);
    pos = auth_end;
  }

  out.path = s.substr(pos, end - pos);
  out.valid = !out.scheme.empty() || out.has_authority || !out.path.empty() ||
              out.has_query || out.has_fragment;
  return out;
}

std::string resolve_url(const std::string& base_url,
                        const std::string& ref_url) {
  std::string ref_trim = trim_ascii(ref_url);
  if (ref_trim.empty()) return base_url;

  ParsedUrl R = parse_url(ref_trim);
  if (!R.scheme.empty()) {
    if (R.has_authority || R.scheme == "http" || R.scheme == "https" ||
        R.scheme == "file" || R.scheme == "ftp") {
      R.path = remove_dot_segments(R.path);
    }
    return R.to_string();
  }

  ParsedUrl B = parse_url(base_url);
  if (B.scheme.empty() && !B.has_authority) {
    // Filesystem-style base path fallback.
    if (!ref_trim.empty() && ref_trim[0] == '/') return ref_trim;
    if (base_url.empty()) return ref_trim;
    if (base_url.back() == '/') return base_url + ref_trim;
    return base_url + "/" + ref_trim;
  }

  ParsedUrl T;
  T.scheme = B.scheme;
  if (R.has_authority) {
    T.has_authority = true;
    T.userinfo = R.userinfo;
    T.host = R.host;
    T.port = R.port;
    T.path = remove_dot_segments(R.path);
    T.has_query = R.has_query;
    T.query = R.query;
  } else {
    T.has_authority = B.has_authority;
    T.userinfo = B.userinfo;
    T.host = B.host;
    T.port = B.port;
    if (R.path.empty()) {
      T.path = B.path;
      if (R.has_query) {
        T.has_query = true;
        T.query = R.query;
      } else {
        T.has_query = B.has_query;
        T.query = B.query;
      }
    } else {
      if (R.path[0] == '/') {
        T.path = remove_dot_segments(R.path);
      } else {
        T.path = remove_dot_segments(merge_paths(B, R.path));
      }
      T.has_query = R.has_query;
      T.query = R.query;
    }
  }
  T.has_fragment = R.has_fragment;
  T.fragment = R.fragment;
  return T.to_string();
}

std::string base_directory_to_file_url(const std::string& dir) {
  if (dir.rfind("file://", 0) == 0)
    return dir.back() == '/' ? dir : dir + '/';
  std::error_code ec;
  auto path = std::filesystem::absolute(dir.empty() ? "." : dir, ec);
  if (ec) return {};
  std::string encoded = "file://";
  constexpr char hex[] = "0123456789ABCDEF";
  for (unsigned char c : path.lexically_normal().generic_u8string()) {
    if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') ||
        (c >= 'A' && c <= 'Z') || c == '/' || c == ':' || c == '-' ||
        c == '_' || c == '.' || c == '~') {
      encoded += static_cast<char>(c);
    } else {
      encoded += '%';
      encoded += hex[c >> 4];
      encoded += hex[c & 15];
    }
  }
  if (encoded.back() != '/') encoded += '/';
  return encoded;
}

std::string file_url_to_path(const std::string& url) {
  ParsedUrl u = parse_url(url);
  if (u.scheme == "file") {
    return percent_decode(u.path);
  }
  return url;
}

int default_port_for_scheme(const std::string& scheme) {
  std::string low = lower_ascii_str(scheme);
  for (const auto& entry : kSchemePortTable) {
    if (low == entry.scheme) return entry.port;
  }
  return -1;
}

std::string fast_mime_file_extension(const std::string& mime_type) {
  std::string core = mime_type;
  auto semi = core.find(';');
  if (semi != std::string::npos) core.resize(semi);
  core = lower_ascii_str(trim_ascii(core));
  for (const auto& entry : kFastMimeTable) {
    if (core == entry.mime) return entry.ext;
  }
  return "";
}

std::string mime_type_from_extension(const std::string& path_or_ext) {
  std::string clean = path_or_ext;
  auto q = clean.find_first_of("?#");
  if (q != std::string::npos) clean.resize(q);
  auto dot = clean.find_last_of('.');
  std::string ext =
      lower_ascii_str(dot != std::string::npos ? clean.substr(dot) : clean);
  if (ext == ".html" || ext == ".htm") return "text/html";
  if (ext == ".css") return "text/css";
  if (ext == ".js" || ext == ".mjs") return "application/javascript";
  if (ext == ".json") return "application/json";
  if (ext == ".xml" || ext == ".xhtml") return "text/xml";
  if (ext == ".svg") return "image/svg+xml";
  if (ext == ".png") return "image/png";
  if (ext == ".jpg" || ext == ".jpeg") return "image/jpeg";
  if (ext == ".gif") return "image/gif";
  if (ext == ".webp") return "image/webp";
  if (ext == ".bmp") return "image/bmp";
  if (ext == ".ico" || ext == ".cur") return "image/x-icon";
  if (ext == ".txt") return "text/plain";
  if (ext == ".pdf") return "application/pdf";
  return "";
}

std::string sniff_mime_from_data(const std::uint8_t* data, std::size_t size,
                                 const std::string& proposed_mime,
                                 const std::string& url_hint) {
  // Reconstructs urlmon!CContentAnalyzer::CheckBinaryImageHeaders (0x180018fc8),
  // CheckBinaryHeaders (0x1800191b0), CheckTextHeaders (0x180019460), and
  // SampleData (0x1800189c0).
  if (data != nullptr && size > 0) {
    // 1. CheckBinaryImageHeaders
    if (istarts_with_bytes(data, size, "GIF87") ||
        istarts_with_bytes(data, size, "GIF89")) {
      return "image/gif";
    }
    if (size >= 2 && data[0] == 0xFF && data[1] == 0xD8) {
      return "image/jpeg";
    }
    // IsBMP (0x180019400): len >= 14, "BM", reserved1==0, reserved2==0
    if (size >= 14 && data[0] == 'B' && data[1] == 'M' &&
        data[6] == 0 && data[7] == 0 && data[8] == 0 && data[9] == 0) {
      return "image/bmp";
    }
    if (size >= 4 && data[0] == 0x49 && data[1] == 0x49 && data[2] == 0xBC &&
        data[3] <= 1) {
      return "image/vnd.ms-photo";
    }
    if (starts_with_bytes(data, size, "DDS ")) {
      return "image/vnd.ms-dds";
    }
    if (match_be_dword_at(data, size, 0, 0x4D4D002Au) ||
        match_be_dword_at(data, size, 0, 0x49492A00u)) {
      return "image/tiff";
    }
    if (size >= 8 && data[0] == 0x89 && data[1] == 'P' && data[2] == 'N' &&
        data[3] == 'G' && data[4] == 0x0D && data[5] == 0x0A &&
        data[6] == 0x1A && data[7] == 0x0A) {
      return "image/png";
    }
    if (match_be_dword_at(data, size, 0, 0x01000000u) &&
        match_be_dword_at(data, size, 0x28, 0x20454D46u)) {
      return "image/x-emf";
    }
    if (match_be_dword_at(data, size, 0, 0xD7CDC69Au)) {
      return "image/x-wmf";
    }
    if (match_be_dword_at(data, size, 0, 0x00000100u)) {
      return "image/x-icon";
    }
    if (match_be_dword_at(data, size, 0, 0x52494646u) &&
        match_be_dword_at(data, size, 8, 0x57454250u)) {
      return "image/webp";
    }
    if (match_be_dword_at(data, size, 4, 0x66747970u) &&
        (match_be_dword_at(data, size, 8, 0x68656963u) ||
         match_be_dword_at(data, size, 8, 0x68656978u))) {
      return "image/heic";
    }

    // 2. CheckBinaryHeaders
    if (match_be_dword_at(data, size, 0, 0x52494646u) &&
        match_be_dword_at(data, size, 8, 0x57415645u)) {
      return "audio/wav";
    }
    if (match_be_dword_at(data, size, 0, 0x2E736400u) ||
        match_be_dword_at(data, size, 0, 0x2E736E64u) ||
        match_be_dword_at(data, size, 0, 0x64732E00u) ||
        match_be_dword_at(data, size, 0, 0x646E732Eu)) {
      return "audio/basic";
    }
    if (starts_with_bytes(data, size, "MZ")) {
      return "application/x-msdownload";
    }
    if (match_be_dword_at(data, size, 0, 0x4D524F46u) ||
        (match_be_dword_at(data, size, 0, 0x464F524Du) &&
         (match_be_dword_at(data, size, 8, 0x41494646u) ||
          match_be_dword_at(data, size, 8, 0x41494643u)))) {
      return "audio/x-aiff";
    }
    if (match_be_dword_at(data, size, 0, 0x52494646u) &&
        match_be_dword_at(data, size, 8, 0x41564920u)) {
      return "video/avi";
    }
    if (match_be_dword_at(data, size, 0, 0x000001B3u) ||
        match_be_dword_at(data, size, 0, 0x000001BAu)) {
      return "video/mpeg";
    }
    if (match_be_dword_at(data, size, 0, 0xCAFEBABEu)) {
      return "application/java";
    }
    if (starts_with_bytes(data, size, "PK")) {
      return "application/x-zip-compressed";
    }
    if (size >= 2 && data[0] == 0x1F && data[1] == 0x9D) {
      return "application/x-compressed";
    }
    if (size >= 2 && data[0] == 0x1F && data[1] == 0x8B) {
      return "application/x-gzip-compressed";
    }
    if (starts_with_bytes(data, size, "MThd")) {
      return "audio/mid";
    }
    if (starts_with_bytes(data, size, "%PDF")) {
      return "application/pdf";
    }

    // 3. CheckTextHeaders + SampleData (HTML / XML / text vs octet-stream)
    if (starts_with_bytes(data, size, "%!")) return "application/postscript";
    if (starts_with_bytes(data, size, "{\\rtf")) return "text/richtext";
    if (starts_with_bytes(data, size, "#EXTM3U"))
      return "application/vnd.apple.mpegurl";

    std::size_t sample_len = std::min<std::size_t>(size, 512u);
    bool looks_binary = false;
    bool found_html = false;
    bool found_xml = false;
    for (std::size_t i = 0; i < sample_len; ++i) {
      std::uint8_t c = data[i];
      if (c < 0x09 || (c >= 0x0E && c <= 0x1F && c != 0x1B)) {
        looks_binary = true;
      }
      if (c == '<' && i + 1 < sample_len) {
        const std::uint8_t* tag = data + i + 1;
        std::size_t rem = sample_len - (i + 1);
        if (istarts_with_bytes(tag, rem, "?XML")) {
          found_xml = true;
        } else if (istarts_with_bytes(tag, rem, "!DOCTYPE HTML") ||
                   istarts_with_bytes(tag, rem, "HTML") ||
                   istarts_with_bytes(tag, rem, "HEAD") ||
                   istarts_with_bytes(tag, rem, "TITLE") ||
                   istarts_with_bytes(tag, rem, "BODY") ||
                   istarts_with_bytes(tag, rem, "SCRIPT") ||
                   istarts_with_bytes(tag, rem, "A HREF") ||
                   istarts_with_bytes(tag, rem, "PRE") ||
                   istarts_with_bytes(tag, rem, "IMG") ||
                   istarts_with_bytes(tag, rem, "PLAINTEXT") ||
                   istarts_with_bytes(tag, rem, "TABLE")) {
          found_html = true;
        }
      }
    }
    if (proposed_mime.empty() ||
        ieq_ascii(proposed_mime, "application/octet-stream") ||
        ieq_ascii(proposed_mime, "text/plain")) {
      if (found_html) return "text/html";
      if (found_xml) return "text/xml";
    }
    if (!proposed_mime.empty()) return proposed_mime;
    if (!url_hint.empty()) {
      std::string by_ext = mime_type_from_extension(url_hint);
      if (!by_ext.empty()) return by_ext;
    }
    return looks_binary ? "application/octet-stream" : "text/plain";
  }

  if (!proposed_mime.empty()) return proposed_mime;
  if (!url_hint.empty()) {
    std::string by_ext = mime_type_from_extension(url_hint);
    if (!by_ext.empty()) return by_ext;
  }
  return "application/octet-stream";
}

std::string sniff_mime_from_data(const std::string& bytes,
                                 const std::string& proposed_mime,
                                 const std::string& url_hint) {
  return sniff_mime_from_data(
      reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size(),
      proposed_mime, url_hint);
}

std::string base64_decode(const std::string& input, bool* ok) {
  static const int kDec[256] = {
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,62,-1,62,-1,63,
      52,53,54,55,56,57,58,59,60,61,-1,-1,-1,-1,-1,-1,
      -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9,10,11,12,13,14,
      15,16,17,18,19,20,21,22,23,24,25,-1,-1,-1,-1,63,
      -1,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,
      41,42,43,44,45,46,47,48,49,50,51,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,
      -1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1,-1};
  std::string out;
  out.reserve((input.size() * 3) / 4);
  std::uint32_t acc = 0;
  int bits = 0;
  bool valid = true;
  unsigned padding = 0;
  for (unsigned char c : input) {
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f') continue;
    if (c == '=' && padding < 2) {
      ++padding;
      continue;
    }
    int val = kDec[c];
    if (val < 0 || padding != 0) {
      valid = false;
      break;
    }
    acc = (acc << 6) | static_cast<std::uint32_t>(val);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push_back(static_cast<char>((acc >> bits) & 0xFFu));
    }
  }
  valid = valid && bits != 6 &&
          (padding == 0 || (bits == 2 && padding == 1) || (bits == 4 && padding == 2));
  if (ok) *ok = valid;
  return valid ? out : std::string{};
}

DataUri parse_data_uri(const std::string& uri) {
  DataUri out;
  if (uri.size() < 5 || !ieq_ascii(uri.substr(0, 5), "data:")) {
    return out;
  }
  const auto end = uri.find('#', 5);
  auto comma = uri.find(',', 5);
  if (comma == std::string::npos || comma > end) return out;
  std::string meta = uri.substr(5, comma - 5);
  std::string payload = uri.substr(comma + 1, end == std::string::npos
                                               ? end : end - comma - 1);

  if (meta.empty()) {
    out.mime_type = "text/plain;charset=US-ASCII";
    out.media_type = "text/plain";
    out.charset = "us-ascii";
  } else {
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= meta.size()) {
      auto semi = meta.find(';', start);
      if (semi == std::string::npos) {
        parts.push_back(trim_ascii(meta.substr(start)));
        break;
      }
      parts.push_back(trim_ascii(meta.substr(start, semi - start)));
      start = semi + 1;
    }
    std::size_t idx = 0;
    if (!parts.empty() && parts[0].find('/') != std::string::npos) {
      out.media_type = lower_ascii_str(parts[0]);
      out.mime_type = parts[0];
      idx = 1;
    } else {
      out.media_type = "text/plain";
      out.mime_type = "text/plain";
    }
    for (; idx < parts.size(); ++idx) {
      if (ieq_ascii(parts[idx], "base64")) {
        out.base64 = true;
      } else if (!parts[idx].empty()) {
        out.mime_type += ";" + parts[idx];
        std::string low = lower_ascii_str(parts[idx]);
        if (low.rfind("charset=", 0) == 0) {
          out.charset = low.substr(8);
        }
      }
    }
  }

  if (out.base64) {
    bool ok = false;
    out.data = base64_decode(percent_decode(payload), &ok);
    out.valid = ok;
  } else {
    out.data = percent_decode(payload);
    out.valid = true;
  }
  return out;
}

std::string NetResponse::header_value(const std::string& name_ci) const {
  for (const HttpHeader& h : headers) {
    if (ieq_ascii(h.name, name_ci)) return h.value;
  }
  return "";
}

namespace {

bool cookie_printable(std::string_view text) {
  for (unsigned char c : text) {
    if (c < 0x20 || c >= 0x7f) return false;
  }
  return true;
}

bool cookie_token(std::string_view text) {
  if (text.empty()) return false;
  for (unsigned char c : text) {
    if (c <= 0x20 || c >= 0x7f) return false;
    switch (c) {
      case '(': case ')': case '<': case '>': case '@': case ',': case ';':
      case ':': case '\\': case '"': case '/': case '[': case ']': case '?':
      case '=': case '{': case '}':
        return false;
      default:
        break;
    }
  }
  return true;
}

bool cookie_ascii_alnum(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
         (c >= '0' && c <= '9');
}

bool cookie_ip_host(const std::string& host) {
  if (host.size() >= 2 && host.front() == '[' && host.back() == ']') return true;
  if (host.find(':') != std::string::npos) return true;
  bool dot = false;
  for (char c : host) {
    if (c == '.') {
      dot = true;
    } else if (c < '0' || c > '9') {
      return false;
    }
  }
  return dot;
}

bool cookie_domain_text(const std::string& domain) {
  if (domain.empty() || domain.size() > 253 || domain.front() == '.' ||
      domain.back() == '.' || domain.find("..") != std::string::npos) {
    return false;
  }
  std::size_t label_start = 0;
  for (std::size_t i = 0; i <= domain.size(); ++i) {
    if (i == domain.size() || domain[i] == '.') {
      if (i == label_start || domain[label_start] == '-' || domain[i - 1] == '-')
        return false;
      label_start = i + 1;
    } else if (!cookie_ascii_alnum(domain[i]) && domain[i] != '-') {
      return false;
    }
  }
  return true;
}

bool cookie_domain_match(std::string_view host, std::string_view domain,
                         bool host_only) {
  if (host_only) return host == domain;
  if (host == domain) return true;
  if (cookie_ip_host(std::string(host))) return false;
  return host.size() > domain.size() &&
         host[host.size() - domain.size() - 1] == '.' &&
         host.substr(host.size() - domain.size()) == domain;
}

std::string default_cookie_path(const std::string& request_path) {
  if (request_path.empty() || request_path.front() != '/') return "/";
  auto slash = request_path.rfind('/');
  if (slash == std::string::npos || slash == 0) return "/";
  return request_path.substr(0, slash);
}

bool cookie_path_match(std::string_view request_path, std::string_view cookie_path) {
  if (request_path.empty() || request_path.front() != '/') request_path = "/";
  if (cookie_path.empty() || cookie_path.front() != '/') return false;
  if (request_path.size() < cookie_path.size()) return false;
  if (request_path.substr(0, cookie_path.size()) != cookie_path) return false;
  if (request_path.size() == cookie_path.size()) return true;
  return cookie_path.back() == '/' ||
         request_path[cookie_path.size()] == '/';
}

bool parse_unsigned_text(std::string_view text, std::uint64_t limit,
                         std::uint64_t& out) {
  if (text.empty()) return false;
  std::uint64_t value = 0;
  for (unsigned char c : text) {
    if (c < '0' || c > '9') return false;
    value = value * 10 + (c - '0');
    if (value > limit) return false;
  }
  out = value;
  return true;
}

constexpr std::int64_t kCookieMaxLifetimeSeconds = 400LL * 24 * 60 * 60;

bool parse_cookie_max_age(const std::string& raw, std::int64_t& seconds) {
  if (raw.empty() || raw.size() > 24) return false;
  bool negative = raw.front() == '-';
  std::string_view digits = negative ? std::string_view(raw).substr(1)
                                     : std::string_view(raw);
  if (digits.empty()) return false;
  std::uint64_t magnitude = 0;
  if (!parse_unsigned_text(digits, 1000000000000ULL, magnitude)) return false;
  if (negative) {
    seconds = magnitude == 0 ? 0 : -static_cast<std::int64_t>(
        std::min<std::uint64_t>(magnitude, 1000000000ULL));
  } else {
    seconds = static_cast<std::int64_t>(magnitude);
  }
  return true;
}

std::int64_t days_from_civil(int year, unsigned month, unsigned day) {
  year -= month <= 2;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(year - era * 400);
  const unsigned mp = static_cast<unsigned>(
      static_cast<int>(month) + (month > 2 ? -3 : 9));
  const unsigned doy = (153 * mp + 2) / 5 + day - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return static_cast<std::int64_t>(era) * 146097 +
         static_cast<std::int64_t>(doe) - 719468;
}

bool parse_cookie_http_date(const std::string& raw, std::int64_t& out_seconds) {
  std::string cleaned;
  cleaned.reserve(raw.size());
  for (char c : raw) cleaned.push_back(c == ',' ? ' ' : c);
  std::vector<std::string> tokens;
  std::size_t pos = 0;
  while (pos < cleaned.size()) {
    while (pos < cleaned.size() && (cleaned[pos] == ' ' || cleaned[pos] == '\t')) ++pos;
    if (pos >= cleaned.size()) break;
    auto next = cleaned.find_first_of(" \t", pos);
    if (next == std::string::npos) next = cleaned.size();
    tokens.push_back(cleaned.substr(pos, next - pos));
    pos = next;
  }
  if (tokens.size() < 5 || tokens.size() > 6) return false;
  std::size_t time_index = tokens.size();
  for (std::size_t i = 0; i < tokens.size(); ++i) {
    if (tokens[i].find(':') != std::string::npos) {
      time_index = i;
      break;
    }
  }
  if (time_index != 4) return false;
  if (tokens.size() == 6 && !ieq_ascii(tokens[5], "GMT")) return false;
  const std::string& day_text = tokens[1];
  const std::string& month_text = tokens[2];
  const std::string& year_text = tokens[3];
  const std::string& time_text = tokens[4];
  std::uint64_t day = 0, year = 0;
  if (!parse_unsigned_text(day_text, 31, day) || day == 0 ||
      !parse_unsigned_text(year_text, 9999, year) || year < 1601) return false;
  static const char* kMonths[] = {"jan", "feb", "mar", "apr", "may", "jun",
                                  "jul", "aug", "sep", "oct", "nov", "dec"};
  unsigned month = 0;
  if (month_text.size() != 3) return false;
  for (unsigned i = 0; i < 12; ++i) {
    if (ieq_ascii(month_text, kMonths[i])) { month = i + 1; break; }
  }
  if (month == 0) return false;
  const auto c1 = time_text.find(':');
  const auto c2 = c1 == std::string::npos ? c1 : time_text.find(':', c1 + 1);
  if (c1 == std::string::npos || c2 == std::string::npos ||
      time_text.find(':', c2 + 1) != std::string::npos) return false;
  std::uint64_t hour = 0, minute = 0, second = 0;
  if (!parse_unsigned_text(time_text.substr(0, c1), 23, hour) ||
      !parse_unsigned_text(time_text.substr(c1 + 1, c2 - c1 - 1), 59, minute) ||
      !parse_unsigned_text(time_text.substr(c2 + 1), 60, second)) return false;
  const std::int64_t days = days_from_civil(static_cast<int>(year), month,
                                            static_cast<unsigned>(day));
  const std::int64_t total = days * 86400 +
      static_cast<std::int64_t>(hour * 3600 + minute * 60 + second);
  out_seconds = total;
  return true;
}

void append_cookie_to_headers(std::vector<HttpHeader>& headers,
                              const CookieJar& jar, const std::string& url) {
  const std::string cookie = jar.cookie_header(url);
  if (cookie.empty()) return;
  for (auto& header : headers) {
    if (ieq_ascii(header.name, "Cookie")) {
      const std::size_t separator = header.value.empty() ? 0 : 2;
      if (header.value.size() + separator + cookie.size() <=
          CookieJar::kMaxHeaderBytes) {
        if (separator) header.value += "; ";
        header.value += cookie;
      }
      return;
    }
  }
  headers.push_back(HttpHeader{"Cookie", cookie});
}

void store_response_cookies(CookieJar& jar, const std::string& request_url,
                            const std::vector<HttpHeader>& headers) {
  for (const auto& header : headers) {
    if (ieq_ascii(header.name, "Set-Cookie"))
      jar.store(request_url, header.value);
  }
}

void erase_request_header(std::vector<HttpHeader>& headers, const char* name) {
  headers.erase(std::remove_if(headers.begin(), headers.end(),
                               [&](const HttpHeader& h) { return ieq_ascii(h.name, name); }),
                headers.end());
}

}  // namespace

void CookieJar::store(const std::string& request_url,
                      const std::string& set_cookie, bool from_script) {
  if (set_cookie.size() > 8192 || !cookie_printable(set_cookie)) return;
  ParsedUrl url = parse_url(request_url);
  if ((url.scheme != "http" && url.scheme != "https") || !url.has_authority ||
      url.host.empty() || !url.userinfo.empty()) return;
  const std::string request_host = lower_ascii_str(url.host);
  const std::string request_path = url.path.empty() ? "/" : url.path;

  const auto first_semicolon = set_cookie.find(';');
  const std::string pair = trim_ascii(set_cookie.substr(0, first_semicolon));
  const auto equals = pair.find('=');
  if (equals == std::string::npos) return;
  const std::string name = trim_ascii(pair.substr(0, equals));
  const std::string value = trim_ascii(pair.substr(equals + 1));
  if (!cookie_token(name) || !cookie_printable(value) ||
      name.size() + value.size() > kMaxCookieBytes) return;

  std::string domain = request_host;
  bool host_only = true;
  std::string path = default_cookie_path(request_path);
  bool secure = false;
  bool http_only = false;
  bool max_age_valid = false;
  std::int64_t max_age = 0;
  bool expires_valid = false;
  std::int64_t expires_seconds = 0;

  std::size_t pos = first_semicolon == std::string::npos ? set_cookie.size()
                                                        : first_semicolon + 1;
  while (pos < set_cookie.size()) {
    auto next = set_cookie.find(';', pos);
    if (next == std::string::npos) next = set_cookie.size();
    const std::string segment = trim_ascii(set_cookie.substr(pos, next - pos));
    pos = next + 1;
    if (segment.empty()) continue;
    const auto eq = segment.find('=');
    const std::string attr_name =
        lower_ascii_str(trim_ascii(segment.substr(0, eq)));
    const std::string attr_value =
        eq == std::string::npos ? std::string{} : trim_ascii(segment.substr(eq + 1));
    if (!cookie_token(attr_name)) continue;
    if (attr_name == "domain") {
      if (attr_value.empty()) continue;
      std::string candidate = lower_ascii_str(attr_value);
      if (!candidate.empty() && candidate.front() == '.') candidate.erase(0, 1);
      if (!cookie_domain_text(candidate)) return;
      if (cookie_ip_host(request_host)) {
        if (candidate != request_host) return;
      } else {
        // Require a multi-label domain and suffix match. This rejects Domain=com
        // and unrelated domains; a full public-suffix list is not implemented.
        if (candidate.find('.') == std::string::npos ||
            !cookie_domain_match(request_host, candidate, false)) return;
      }
      domain = std::move(candidate);
      host_only = false;
    } else if (attr_name == "path") {
      if (attr_value.size() <= 1024 && !attr_value.empty() &&
          attr_value.front() == '/' && cookie_printable(attr_value)) {
        path = attr_value;
      }
    } else if (attr_name == "secure") {
      secure = true;
    } else if (attr_name == "httponly") {
      // document.cookie assignments cannot create HttpOnly cookies.
      if (!from_script) http_only = true;
    } else if (attr_name == "max-age") {
      std::int64_t parsed = 0;
      if (parse_cookie_max_age(attr_value, parsed)) {
        max_age_valid = true;
        max_age = parsed;
      }
    } else if (attr_name == "expires") {
      std::int64_t parsed = 0;
      if (parse_cookie_http_date(attr_value, parsed)) {
        expires_valid = true;
        expires_seconds = parsed;
      }
    }
  }

  const auto now = std::chrono::system_clock::now();
  const std::int64_t now_seconds =
      std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch())
          .count();
  bool expired = false;
  bool has_expiry = false;
  std::chrono::system_clock::time_point expires_at;
  if (max_age_valid) {
    if (max_age <= 0) {
      expired = true;
    } else {
      has_expiry = true;
      expires_at = now + std::chrono::seconds(
          std::min(max_age, kCookieMaxLifetimeSeconds));
    }
  } else if (expires_valid) {
    has_expiry = true;
    if (expires_seconds <= now_seconds) {
      expired = true;
    } else {
      const std::int64_t clamped =
          std::min(expires_seconds, now_seconds + kCookieMaxLifetimeSeconds);
      expires_at = now + std::chrono::seconds(clamped - now_seconds);
    }
  }

  Entry entry;
  entry.name = name;
  entry.value = value;
  entry.domain = domain;
  entry.path = path;
  entry.host_only = host_only;
  entry.secure = secure;
  entry.http_only = http_only;
  entry.has_expiry = has_expiry;
  entry.expires = expires_at;

  std::lock_guard<std::mutex> lock(mutex_);
  entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                [&](const Entry& e) {
                                  return e.has_expiry && e.expires <= now;
                                }),
                 entries_.end());
  auto existing = std::find_if(entries_.begin(), entries_.end(), [&](const Entry& e) {
    return e.name == entry.name && e.domain == entry.domain && e.path == entry.path;
  });
  if (expired) {
    if (existing != entries_.end()) entries_.erase(existing);
    return;
  }
  if (existing != entries_.end()) {
    // A script-created cookie may not replace an HttpOnly one.
    if (from_script && existing->http_only) return;
    entry.sequence = existing->sequence;
    entries_.erase(existing);
  } else {
    entry.sequence = next_sequence_++;
  }
  auto entry_bytes_of = [](const Entry& e) {
    return e.name.size() + e.value.size() + e.domain.size() + e.path.size();
  };
  const std::size_t entry_bytes = entry_bytes_of(entry);
  std::size_t total = 0;
  for (const auto& e : entries_) total += entry_bytes_of(e);
  while (!entries_.empty() &&
         (entries_.size() >= kMaxCookies || total + entry_bytes > kMaxTotalBytes)) {
    auto oldest = std::min_element(entries_.begin(), entries_.end(),
                                   [](const Entry& a, const Entry& b) {
                                     return a.sequence < b.sequence;
                                   });
    if (oldest == entries_.end()) break;
    total -= entry_bytes_of(*oldest);
    entries_.erase(oldest);
  }
  if (entries_.size() >= kMaxCookies || total + entry_bytes > kMaxTotalBytes)
    return;
  entries_.push_back(std::move(entry));
}

std::string CookieJar::cookie_header(const std::string& request_url) const {
  return header_for(request_url, false);
}

std::string CookieJar::script_cookie_header(
    const std::string& document_url) const {
  return header_for(document_url, true);
}

void CookieJar::set_script_cookie(const std::string& document_url,
                                 const std::string& cookie) {
  store(document_url, cookie, true);
}

std::string CookieJar::header_for(const std::string& request_url,
                                 bool script_visible) const {
  ParsedUrl url = parse_url(request_url);
  if ((url.scheme != "http" && url.scheme != "https") || !url.has_authority ||
      url.host.empty() || !url.userinfo.empty()) return {};
  const std::string host = lower_ascii_str(url.host);
  const std::string request_path = url.path.empty() ? "/" : url.path;
  const bool secure_channel = url.scheme == "https";
  const auto now = std::chrono::system_clock::now();
  std::vector<const Entry*> matches;
  std::lock_guard<std::mutex> lock(mutex_);
  for (const auto& entry : entries_) {
    if (entry.has_expiry && entry.expires <= now) continue;
    if (script_visible && entry.http_only) continue;
    if (entry.secure && !secure_channel) continue;
    if (!cookie_domain_match(host, entry.domain, entry.host_only)) continue;
    if (!cookie_path_match(request_path, entry.path)) continue;
    matches.push_back(&entry);
  }
  std::sort(matches.begin(), matches.end(), [](const Entry* a, const Entry* b) {
    if (a->path.size() != b->path.size()) return a->path.size() > b->path.size();
    return a->sequence < b->sequence;
  });
  std::string out;
  for (const Entry* entry : matches) {
    const std::size_t extra = (out.empty() ? 0 : 2) + entry->name.size() + 1 +
                              entry->value.size();
    if (out.size() + extra > kMaxHeaderBytes) break;
    if (!out.empty()) out += "; ";
    out += entry->name;
    out += '=';
    out += entry->value;
  }
  return out;
}

std::size_t CookieJar::size() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return entries_.size();
}

std::size_t CookieJar::total_bytes() const {
  std::lock_guard<std::mutex> lock(mutex_);
  std::size_t total = 0;
  for (const auto& entry : entries_)
    total += entry.name.size() + entry.value.size() + entry.domain.size() +
             entry.path.size();
  return total;
}

void CookieJar::clear() {
  std::lock_guard<std::mutex> lock(mutex_);
  entries_.clear();
  next_sequence_ = 0;
}

bool is_classic_javascript_mime(std::string_view essence) {
  if (essence.size() > 32) return false;
  auto type = lower_ascii_str(std::string(essence));
  return type == "text/javascript" || type == "application/javascript" ||
         type == "text/ecmascript" || type == "application/ecmascript" ||
         type == "application/x-javascript" || type == "text/x-javascript" ||
         type == "application/x-ecmascript" || type == "text/x-ecmascript" ||
         type == "text/jscript" || type == "text/livescript" ||
         (type.size() == sizeof("text/javascript1.0") - 1 &&
          type.compare(0, type.size() - 1, "text/javascript1.") == 0 &&
          type.back() >= '0' && type.back() <= '5');
}

std::string parse_charset_from_content_type(const std::string& content_type) {
  std::string low = lower_ascii_str(content_type);
  auto pos = low.find("charset=");
  if (pos == std::string::npos) return "";
  pos += 8;
  while (pos < low.size() && (low[pos] == ' ' || low[pos] == '"' || low[pos] == '\''))
    ++pos;
  std::size_t end = pos;
  while (end < low.size() && low[end] != ';' && low[end] != '"' &&
         low[end] != '\'' && low[end] != ' ') {
    ++end;
  }
  return low.substr(pos, end - pos);
}

u16string decode_text_payload(const std::string& bytes,
                              const std::string& content_type,
                              const std::string& fallback_charset) {
  if (bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xEF &&
      static_cast<unsigned char>(bytes[1]) == 0xBB &&
      static_cast<unsigned char>(bytes[2]) == 0xBF) {
    return utf8_to_utf16(bytes.substr(3));
  }
  if (bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0xFF &&
      static_cast<unsigned char>(bytes[1]) == 0xFE) {
    u16string out;
    out.reserve((bytes.size() - 2) / 2);
    for (std::size_t i = 2; i + 1 < bytes.size(); i += 2) {
      char16_t ch = static_cast<char16_t>(
          static_cast<unsigned char>(bytes[i]) |
          (static_cast<unsigned char>(bytes[i + 1]) << 8));
      out.push_back(ch);
    }
    return out;
  }
  if (bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0xFE &&
      static_cast<unsigned char>(bytes[1]) == 0xFF) {
    u16string out;
    out.reserve((bytes.size() - 2) / 2);
    for (std::size_t i = 2; i + 1 < bytes.size(); i += 2) {
      char16_t ch = static_cast<char16_t>(
          (static_cast<unsigned char>(bytes[i]) << 8) |
          static_cast<unsigned char>(bytes[i + 1]));
      out.push_back(ch);
    }
    return out;
  }
  std::string cs = parse_charset_from_content_type(content_type);
  if (cs.empty()) cs = lower_ascii_str(fallback_charset);
  if (cs == "iso-8859-1" || cs == "latin1" || cs == "latin-1" ||
      cs == "windows-1252" || cs == "cp1252") {
    // Windows-1252 0x80..0x9F table (aligned with HTML5 encoding sniffing).
    static const char16_t kWin1252[32] = {
        0x20AC, 0x0081, 0x201A, 0x0192, 0x201E, 0x2026, 0x2020, 0x2021,
        0x02C6, 0x2030, 0x0160, 0x2039, 0x0152, 0x008D, 0x017D, 0x008F,
        0x0090, 0x2018, 0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014,
        0x02DC, 0x2122, 0x0161, 0x203A, 0x0153, 0x009D, 0x017E, 0x0178,
    };
    u16string out;
    out.reserve(bytes.size());
    for (unsigned char b : bytes) {
      if (b >= 0x80 && b <= 0x9F && cs != "iso-8859-1") {
        out.push_back(kWin1252[b - 0x80]);
      } else {
        out.push_back(static_cast<char16_t>(b));
      }
    }
    return out;
  }
  return utf8_to_utf16(bytes);
}

bool is_http_or_https_url(const std::string& url) {
  ParsedUrl u = parse_url(url);
  return u.scheme == "http" || u.scheme == "https";
}

std::string http_origin_key(const std::string& url) {
#ifdef EDGEHTML_HAVE_LIBCURL
  if (url.empty() || url.size() > 8192 || std::any_of(url.begin(), url.end(), [](unsigned char c) {
        return c <= 0x20 || c == 0x7f || c == '\\';
      })) return {};
  ensure_curl_init();
  std::unique_ptr<CURLU, decltype(&curl_url_cleanup)> parsed(curl_url(), curl_url_cleanup);
  if (!parsed || curl_url_set(parsed.get(), CURLUPART_URL, url.c_str(), CURLU_DISALLOW_USER) != CURLUE_OK)
    return {};
  auto part = [&](CURLUPart field, unsigned flags = 0) {
    char* value = nullptr;
    if (curl_url_get(parsed.get(), field, &value, flags) != CURLUE_OK) return std::string{};
    std::unique_ptr<char, decltype(&curl_free)> owned(value, curl_free);
    return std::string(value);
  };
  auto scheme = lower_ascii_str(part(CURLUPART_SCHEME));
  if (scheme != "http" && scheme != "https") return {};
  if (!part(CURLUPART_ZONEID).empty()) return {};
  auto host = lower_ascii_str(part(CURLUPART_HOST));
  auto port = part(CURLUPART_PORT, CURLU_DEFAULT_PORT);
  if (host.empty() || port.empty()) return {};
  return scheme + "://" + host + ":" + port;
#else
  (void)url;
  return {};
#endif
}

namespace {

struct ResourceCachePolicy {
  bool no_store = false;
  bool no_cache = false;
  bool vary_star = false;
  std::chrono::milliseconds freshness{0};
};

std::string combined_header_value(const std::vector<HttpHeader>& headers,
                                  const std::string& name_ci) {
  std::string value;
  for (const auto& header : headers) {
    if (!ieq_ascii(header.name, name_ci)) continue;
    if (!value.empty()) value += ", ";
    value += header.value;
  }
  return value;
}

bool has_header_value(const std::vector<HttpHeader>& headers,
                      const std::string& name_ci) {
  for (const auto& header : headers)
    if (ieq_ascii(header.name, name_ci)) return true;
  return false;
}

ResourceCachePolicy resource_cache_policy(const NetResponse& response) {
  ResourceCachePolicy policy;
  bool has_max_age = false;
  const std::string directives =
      combined_header_value(response.headers, "Cache-Control");
  std::size_t start = 0;
  while (start <= directives.size()) {
    std::size_t end = directives.find(',', start);
    if (end == std::string::npos) end = directives.size();
    std::string item = lower_ascii_str(trim_ascii(directives.substr(start, end - start)));
    const auto equals = item.find('=');
    const std::string name = trim_ascii(item.substr(0, equals));
    std::string value = equals == std::string::npos
                            ? std::string{}
                            : trim_ascii(item.substr(equals + 1));
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"')
      value = value.substr(1, value.size() - 2);
    if (name == "no-store") {
      policy.no_store = true;
    } else if (name == "no-cache") {
      policy.no_cache = true;
    } else if (name == "max-age" || name == "s-maxage") {
      std::uint64_t seconds = 0;
      if (parse_unsigned_text(value, 315360000ULL, seconds)) {
        policy.freshness = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::seconds(static_cast<std::int64_t>(seconds)));
        has_max_age = true;
      }
    }
    if (end == directives.size()) break;
    start = end + 1;
  }
  if (!has_max_age && !policy.no_cache) {
    std::int64_t expires_seconds = 0;
    if (parse_cookie_http_date(response.header_value("Expires"), expires_seconds)) {
      const auto now_seconds =
          std::chrono::duration_cast<std::chrono::seconds>(
              std::chrono::system_clock::now().time_since_epoch())
              .count();
      const std::int64_t seconds = std::max<std::int64_t>(0, expires_seconds - now_seconds);
      policy.freshness = std::chrono::duration_cast<std::chrono::milliseconds>(
          std::chrono::seconds(seconds));
    }
  }
  if (policy.no_cache) policy.freshness = std::chrono::milliseconds(0);
  const std::string vary = lower_ascii_str(
      combined_header_value(response.headers, "Vary"));
  for (std::size_t pos = 0; pos <= vary.size();) {
    auto end = vary.find(',', pos);
    if (end == std::string::npos) end = vary.size();
    if (trim_ascii(vary.substr(pos, end - pos)) == "*") policy.vary_star = true;
    if (end == vary.size()) break;
    pos = end + 1;
  }
  return policy;
}

std::vector<std::pair<std::string, std::string>> resource_cache_vary(
    const std::vector<HttpHeader>& response_headers,
    const std::vector<HttpHeader>& request_headers) {
  std::vector<std::pair<std::string, std::string>> out;
  const std::string vary = lower_ascii_str(
      combined_header_value(response_headers, "Vary"));
  std::size_t start = 0;
  while (start <= vary.size()) {
    auto end = vary.find(',', start);
    if (end == std::string::npos) end = vary.size();
    const std::string name = trim_ascii(vary.substr(start, end - start));
    if (!name.empty() && name != "*")
      out.emplace_back(name, combined_header_value(request_headers, name));
    if (end == vary.size()) break;
    start = end + 1;
  }
  return out;
}

void append_resource_cache_key_field(std::string& key, std::string_view value) {
  key += std::to_string(value.size());
  key.push_back(':');
  key.append(value.data(), value.size());
  key.push_back(';');
}

std::string make_resource_cache_key(const std::string& url,
                                    const NetRequestOptions& options,
                                    const std::vector<HttpHeader>& headers,
                                    bool file) {
  std::string key;
  append_resource_cache_key_field(key, url);
  append_resource_cache_key_field(key, file ? "file" : "http");
  if (file) {
    append_resource_cache_key_field(key, options.base_directory);
    return key;
  }
  append_resource_cache_key_field(key, options.method);
  append_resource_cache_key_field(key, options.user_agent);
  append_resource_cache_key_field(key, options.referer);
  append_resource_cache_key_field(key, options.allow_cookies ? options.cookie_file : "");
  append_resource_cache_key_field(key, options.allow_cookies ? "cookies" : "anonymous");
  append_resource_cache_key_field(key, options.follow_redirects ? "redirects" : "no-redirects");
  append_resource_cache_key_field(key, options.verify_tls ? "verify-tls" : "no-verify-tls");
  for (const auto& header : headers) {
    append_resource_cache_key_field(key, lower_ascii_str(header.name));
    append_resource_cache_key_field(key, header.value);
  }
  return key;
}

std::string resource_origin_key(const std::string& url) {
  const ParsedUrl parsed = parse_url(url);
  if ((parsed.scheme != "http" && parsed.scheme != "https") ||
      !parsed.has_authority || parsed.host.empty() || !parsed.userinfo.empty())
    return {};
  const std::string port = parsed.port.empty()
                               ? (parsed.scheme == "https" ? "443" : "80")
                               : parsed.port;
  return parsed.scheme + "://" + lower_ascii_str(parsed.host) + ":" + port;
}

void set_resource_request_header(std::vector<HttpHeader>& headers,
                                 const char* name, const std::string& value) {
  erase_request_header(headers, name);
  if (!value.empty()) headers.push_back(HttpHeader{name, value});
}

}  // namespace

void ResourceFetcher::cache_put(std::string key, CacheEntry entry) {
  std::size_t bytes = entry.response.body.size();
  for (const auto& header : entry.response.headers) {
    const std::size_t extra = header.name.size() + header.value.size();
    if (extra > kCacheMaxEntryBytes || bytes > kCacheMaxEntryBytes - extra) {
      bytes = kCacheMaxEntryBytes + 1;
      break;
    }
    bytes += extra;
  }
  entry.bytes = bytes;
  if (entry.bytes > kCacheMaxEntryBytes || entry.bytes > kCacheMaxTotalBytes) {
    cache_.erase(key);
    return;
  }
  entry.last_used = ++cache_sequence_;
  std::size_t total_bytes = 0;
  for (const auto& item : cache_) {
    if (item.first != key) total_bytes += item.second.bytes;
  }
  cache_.erase(key);
  while (!cache_.empty() &&
         (cache_.size() >= kCacheMaxEntries ||
          total_bytes + entry.bytes > kCacheMaxTotalBytes)) {
    auto victim = std::min_element(
        cache_.begin(), cache_.end(), [](const auto& a, const auto& b) {
          return a.second.last_used < b.second.last_used;
        });
    total_bytes -= victim->second.bytes;
    cache_.erase(victim);
  }
  if (cache_.size() >= kCacheMaxEntries ||
      total_bytes + entry.bytes > kCacheMaxTotalBytes)
    return;
  cache_.emplace(std::move(key), std::move(entry));
}

NetResponse ResourceFetcher::fetch(const std::string& raw_url,
                                   const NetRequestOptions& options) {
  if (cancelled_ && cancelled_()) {
    NetResponse response;
    response.error = "Loading stopped";
    return response;
  }
  const std::string url = trim_ascii(raw_url);
  const ParsedUrl parsed = parse_url(url);
  const bool is_http = parsed.scheme == "http" || parsed.scheme == "https";
  const bool is_file = parsed.scheme == "file" || parsed.scheme.empty();
  bool cacheable = cache_enabled_ && options.use_cache && options.method == "GET" &&
                   options.body.empty() && (is_http || is_file);
  if (cacheable) {
    if (is_http) {
      if (!options.allow_network || !parsed.has_authority || parsed.host.empty() ||
          !parsed.userinfo.empty())
        cacheable = false;
    } else if (!options.allow_file) {
      cacheable = false;
    }
  }

  std::string cache_key;
  std::vector<HttpHeader> cache_headers;
  auto existing = cache_.end();
  if (cacheable) {
    cache_headers = options.headers;
    if (is_http) {
      if (options.allow_cookies)
        append_cookie_to_headers(cache_headers, *cookies_, url);
      else
        erase_request_header(cache_headers, "Cookie");
    } else {
      cache_headers.clear();
    }
    cache_key = make_resource_cache_key(url, options, cache_headers, is_file);
    existing = cache_.find(cache_key);
    if (existing != cache_.end() && !options.force_revalidation &&
        existing->second.response.body.size() <= options.max_bytes) {
      const auto now = std::chrono::steady_clock::now();
      const bool fresh = existing->second.file ||
          (!existing->second.no_cache &&
           now - existing->second.stored_at < existing->second.freshness);
      if (fresh) {
        existing->second.last_used = ++cache_sequence_;
        NetResponse cached = existing->second.response;
        cached.from_cache = true;
        return cached;
      }
    }
  }

  NetRequestOptions effective = options;
  if (cacheable && is_http && existing != cache_.end() &&
      existing->second.has_validator) {
    set_resource_request_header(effective.headers, "If-None-Match",
                                existing->second.etag);
    set_resource_request_header(effective.headers, "If-Modified-Since",
                                existing->second.last_modified);
  }
  NetResponse response = fetch_uncached(url, effective);
  if (!cacheable) return response;

  const bool cross_origin_response = is_http &&
      !resource_origin_key(url).empty() &&
      resource_origin_key(url) != resource_origin_key(response.final_url);
  if (cross_origin_response) {
    cache_.erase(cache_key);
    return response;
  }
  const ResourceCachePolicy policy = resource_cache_policy(response);
  if (is_http && response.status_code == 304 && existing != cache_.end()) {
    CacheEntry updated = existing->second;
    NetResponse merged = updated.response;
    for (const auto& header : response.headers) {
      merged.headers.erase(
          std::remove_if(merged.headers.begin(), merged.headers.end(),
                         [&](const HttpHeader& old) {
                           return ieq_ascii(old.name, header.name);
                         }),
          merged.headers.end());
      merged.headers.push_back(header);
    }
    if (!response.final_url.empty()) merged.final_url = response.final_url;
    if (!response.content_type.empty()) merged.content_type = response.content_type;
    if (!response.charset.empty()) merged.charset = response.charset;
    merged.status_code = 200;
    merged.ok = true;
    merged.error.clear();
    merged.from_cache = true;
    if (merged.sniffed_mime.empty())
      merged.sniffed_mime = sniff_mime_from_data(
          merged.body, merged.content_type, merged.final_url);
    const ResourceCachePolicy merged_policy = resource_cache_policy(merged);
    updated.response = std::move(merged);
    updated.stored_at = std::chrono::steady_clock::now();
    updated.no_cache = merged_policy.no_cache;
    updated.freshness = merged_policy.freshness;
    updated.etag = updated.response.header_value("ETag");
    updated.last_modified = updated.response.header_value("Last-Modified");
    updated.has_validator = !updated.etag.empty() || !updated.last_modified.empty();
    updated.vary = resource_cache_vary(updated.response.headers, cache_headers);
    updated.bytes = updated.response.body.size();
    NetResponse result = updated.response;
    if (merged_policy.no_store || merged_policy.vary_star)
      cache_.erase(cache_key);
    else
      cache_put(cache_key, std::move(updated));
    return result;
  }

  if (policy.no_store || policy.vary_star) {
    if (is_http) cache_.erase(cache_key);
    return response;
  }
  const bool successful = response.ok &&
      (response.status_code == 0 ||
       (response.status_code >= 200 && response.status_code < 300));
  const bool private_set_cookie = is_http && options.allow_cookies &&
      has_header_value(response.headers, "Set-Cookie");
  if (!successful) return response;
  if (private_set_cookie) {
    cache_.erase(cache_key);
    return response;
  }

  CacheEntry entry;
  entry.response = response;
  entry.response.from_cache = false;
  entry.file = is_file;
  entry.stored_at = std::chrono::steady_clock::now();
  entry.freshness = is_file ? std::chrono::milliseconds(0) : policy.freshness;
  entry.no_cache = !is_file && policy.no_cache;
  entry.etag = response.header_value("ETag");
  entry.last_modified = response.header_value("Last-Modified");
  entry.has_validator = !entry.etag.empty() || !entry.last_modified.empty();
  entry.vary = is_file ? std::vector<std::pair<std::string, std::string>>{}
                       : resource_cache_vary(response.headers, cache_headers);
  entry.bytes = response.body.size();
  cache_put(std::move(cache_key), std::move(entry));
  return response;
}

NetResponse ResourceFetcher::fetch_resolved(const std::string& base_url,
                                            const std::string& ref_url,
                                            const NetRequestOptions& options) {
  std::string target = base_url.empty() ? trim_ascii(ref_url)
                                        : resolve_url(base_url, ref_url);
  return fetch(target, options);
}

NetResponse ResourceFetcher::fetch_uncached(const std::string& raw_url,
                                            const NetRequestOptions& options) {
  NetResponse resp;
  if (cancelled_ && cancelled_()) {
    resp.error = "Loading stopped";
    return resp;
  }
  std::string url = trim_ascii(raw_url);
  if (url.empty()) {
    resp.error = "empty URL";
    return resp;
  }

  if (url.find('\0') != std::string::npos) {
    resp.error = "invalid URL";
    return resp;
  }

  // data: URI
  if (url.size() >= 5 && ieq_ascii(url.substr(0, 5), "data:")) {
    DataUri d = parse_data_uri(url);
    resp.final_url = url;
    if (!d.valid) {
      resp.status_code = 400;
      resp.error = "invalid data URI";
      return resp;
    }
    if (d.data.size() > options.max_bytes) {
      resp.error = "data URI exceeds max_bytes limit";
      return resp;
    }
    resp.ok = true;
    resp.status_code = 200;
    resp.content_type = d.mime_type;
    resp.charset = d.charset;
    resp.body = std::move(d.data);
    resp.sniffed_mime = sniff_mime_from_data(resp.body, d.media_type);
    return resp;
  }

  ParsedUrl parsed = parse_url(url);
  bool is_http = parsed.scheme == "http" || parsed.scheme == "https";
  bool is_file = parsed.scheme == "file" || parsed.scheme.empty();

  resp.final_url = url;
  if ((is_file && !options.allow_file) || (is_http && !options.allow_network)) {
    resp.error = is_file ? "local file access disabled" : "network access disabled";
    return resp;
  }
  if (is_file) {
    resp.final_url = url;
    if (parsed.has_authority && !parsed.host.empty() && parsed.host != "localhost") {
      resp.error = "non-local file authority";
      return resp;
    }
    std::string path =
        parsed.scheme == "file" ? file_url_to_path(url) : url;
    if (!path.empty() && path[0] != '/' && !options.base_directory.empty()) {
      if (options.base_directory.back() == '/')
        path = options.base_directory + path;
      else
        path = options.base_directory + "/" + path;
    }
    std::error_code ec;
    if (path.find('\0') != std::string::npos ||
        !std::filesystem::is_regular_file(path, ec)) {
      resp.error = "not a local regular file";
      return resp;
    }
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) {
      resp.status_code = 404;
      resp.error = "cannot open file: " + path;
      return resp;
    }
    std::streamsize sz = in.tellg();
    if (sz < 0) sz = 0;
    if (static_cast<std::size_t>(sz) > options.max_bytes) {
      resp.error = "file exceeds max_bytes limit";
      return resp;
    }
    in.seekg(0, std::ios::beg);
    resp.body.resize(static_cast<std::size_t>(sz));
    if (sz > 0 && !in.read(&resp.body[0], sz)) {
      resp.body.clear();
      resp.error = "cannot read file: " + path;
      return resp;
    }
    resp.ok = true;
    resp.status_code = 200;
    resp.content_type = mime_type_from_extension(path);
    resp.sniffed_mime =
        sniff_mime_from_data(resp.body, resp.content_type, path);
    if (resp.content_type.empty()) resp.content_type = resp.sniffed_mime;
    return resp;
  }

  if (!is_http) {
    resp.final_url = url;
    resp.error = "unsupported URL scheme: " + parsed.scheme;
    return resp;
  }

  if (!parsed.has_authority || parsed.host.empty() || !parsed.userinfo.empty()) {
    resp.error = "invalid HTTP authority or unsupported URL credentials";
    return resp;
  }

  if (transport_) {
    NetRequestOptions effective = options;
    if (options.allow_cookies) {
      append_cookie_to_headers(effective.headers, *cookies_, url);
    } else {
      erase_request_header(effective.headers, "Cookie");
    }
    if (transport_(url, effective, &resp)) {
      if (options.allow_cookies)
        store_response_cookies(*cookies_, url, resp.headers);
      if (resp.final_url.empty()) resp.final_url = url;
      if (resp.charset.empty() && !resp.content_type.empty()) {
        resp.charset = parse_charset_from_content_type(resp.content_type);
      }
      if (resp.sniffed_mime.empty()) {
        resp.sniffed_mime =
            sniff_mime_from_data(resp.body, resp.content_type, resp.final_url);
      }
      if (resp.body.size() > options.max_bytes) {
        resp.body.clear();
        resp.ok = false;
        resp.error = "response exceeded max_bytes limit";
      }
      return resp;
    }
    if (resp.error.empty()) resp.error = "custom transport failed";
    return resp;
  }

#ifdef EDGEHTML_HAVE_LIBCURL
  ensure_curl_init();
  using SteadyClock = std::chrono::steady_clock;
  const bool has_deadline = options.timeout_ms > 0;
  const auto deadline = SteadyClock::now() +
      std::chrono::milliseconds(has_deadline ? options.timeout_ms : 0);
  const int max_redirects = std::max(0, options.max_redirects);
  std::string current_url = url;
  std::string current_method = options.method;
  std::string current_body = options.body;
  std::vector<HttpHeader> current_headers = options.headers;
  if (!options.allow_cookies) erase_request_header(current_headers, "Cookie");
  std::string current_referer = options.referer;
  int redirects_followed = 0;

  for (;;) {
    if (cancelled_ && cancelled_()) {
      resp.error = "Loading stopped";
      return resp;
    }
    long hop_timeout_ms = 0;
    if (has_deadline) {
      const auto remaining = std::chrono::duration_cast<std::chrono::milliseconds>(
          deadline - SteadyClock::now()).count();
      if (remaining <= 0) {
        resp.error = "Operation timed out";
        return resp;
      }
      hop_timeout_ms = static_cast<long>(
          std::min<long long>(remaining, 2147483647LL));
    }
    CURL* curl = curl_easy_init();
    if (!curl) {
      resp.error = "curl_easy_init failed";
      return resp;
    }
    NetResponse hop;
    CurlWriteCtx write_ctx{&hop.body, options.max_bytes, false};
    CurlHeaderCtx header_ctx{&hop.headers};
    curl_easy_setopt(curl, CURLOPT_URL, current_url.c_str());
    curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
    curl_easy_setopt(curl, CURLOPT_DISALLOW_USERNAME_IN_URL, 1L);
    curl_easy_setopt(curl, CURLOPT_USERAGENT, options.user_agent.c_str());
    // Redirects are handled per hop below so cookies follow each response's
    // origin/path rules and cookies/authorization/referrer clear across origins.
    curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 0L);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, hop_timeout_ms);
    if (cancelled_) {
      curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
      curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, curl_progress_cb);
      curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &cancelled_);
    }
    long connect_timeout = options.connect_timeout_ms;
    if (has_deadline && (connect_timeout <= 0 || connect_timeout > hop_timeout_ms))
      connect_timeout = hop_timeout_ms;
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, connect_timeout);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER,
                     options.verify_tls ? 1L : 0L);
    curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST,
                     options.verify_tls ? 2L : 0L);
    curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write_cb);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &write_ctx);
    curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, curl_header_cb);
    curl_easy_setopt(curl, CURLOPT_HEADERDATA, &header_ctx);
    if (!current_referer.empty()) {
      curl_easy_setopt(curl, CURLOPT_REFERER, current_referer.c_str());
    }
    if (options.allow_cookies && !options.cookie_file.empty()) {
      curl_easy_setopt(curl, CURLOPT_COOKIEFILE, options.cookie_file.c_str());
      curl_easy_setopt(curl, CURLOPT_COOKIEJAR, options.cookie_file.c_str());
    }
    if (current_method == "HEAD") {
      curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
    } else if (current_method != "GET") {
      curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, current_method.c_str());
      if (!current_body.empty()) {
        curl_easy_setopt(curl, CURLOPT_POSTFIELDS, current_body.data());
        curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE,
                         static_cast<long>(current_body.size()));
      }
    }
    std::vector<HttpHeader> hop_headers = current_headers;
    if (options.allow_cookies)
      append_cookie_to_headers(hop_headers, *cookies_, current_url);
    struct curl_slist* hdr_list = nullptr;
    for (const HttpHeader& h : hop_headers) {
      std::string line = h.name + ": " + h.value;
      hdr_list = curl_slist_append(hdr_list, line.c_str());
    }
    if (hdr_list) curl_easy_setopt(curl, CURLOPT_HTTPHEADER, hdr_list);

    CURLcode rc = curl_easy_perform(curl);
    long code = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
    char* eff_url = nullptr;
    curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &eff_url);
    char* ct = nullptr;
    curl_easy_getinfo(curl, CURLINFO_CONTENT_TYPE, &ct);
    hop.status_code = static_cast<int>(code);
    std::string effective = eff_url ? std::string(eff_url) : current_url;
    const auto current_hash = current_url.find('#');
    if (current_hash != std::string::npos && effective.find('#') == std::string::npos)
      effective += current_url.substr(current_hash);
    hop.final_url = std::move(effective);
    if (ct) {
      hop.content_type = ct;
      hop.charset = parse_charset_from_content_type(hop.content_type);
    }
    if (hdr_list) curl_slist_free_all(hdr_list);
    curl_easy_cleanup(curl);
    if (options.allow_cookies && hop.status_code > 0)
      store_response_cookies(*cookies_, current_url, hop.headers);

    auto adopt = [&] {
      resp.status_code = hop.status_code;
      resp.final_url = hop.final_url;
      resp.content_type = hop.content_type;
      resp.charset = hop.charset;
      resp.headers = std::move(hop.headers);
      resp.body = std::move(hop.body);
    };

    if (rc != CURLE_OK) {
      adopt();
      resp.ok = false;
      if (rc == CURLE_ABORTED_BY_CALLBACK) {
        resp.error = "Loading stopped";
        return resp;
      }
      if (header_ctx.overflow) {
        resp.error = "response headers exceeded limit";
      } else {
        resp.error = write_ctx.overflow
                         ? "response exceeded max_bytes limit"
                         : std::string(curl_easy_strerror(rc));
      }
      return resp;
    }

    const bool redirect_status =
        hop.status_code == 301 || hop.status_code == 302 || hop.status_code == 303 ||
        hop.status_code == 307 || hop.status_code == 308;
    const std::string location =
        redirect_status ? hop.header_value("Location") : std::string{};
    if (!options.follow_redirects || !redirect_status || location.empty()) {
      adopt();
      resp.ok = (resp.status_code >= 200 && resp.status_code < 300);
      if (!resp.ok) resp.error = "HTTP status " + std::to_string(resp.status_code);
      resp.sniffed_mime =
          sniff_mime_from_data(resp.body, resp.content_type, resp.final_url);
      return resp;
    }
    if (redirects_followed >= max_redirects) {
      adopt();
      resp.ok = false;
      resp.error = "Maximum redirects exceeded";
      return resp;
    }
    const std::string trimmed_location = trim_ascii(location);
    const bool clean_location =
        !trimmed_location.empty() &&
        std::none_of(trimmed_location.begin(), trimmed_location.end(),
                     [](unsigned char c) {
                       return c <= 0x20 || c >= 0x7f || c == '\\';
                     });
    std::string next_url;
    if (clean_location) next_url = resolve_url(current_url, trimmed_location);
    ParsedUrl next_parsed = parse_url(next_url);
    if (!clean_location || next_url.empty() || next_url.size() > 8192 ||
        next_url.find('\0') != std::string::npos ||
        (next_parsed.scheme != "http" && next_parsed.scheme != "https") ||
        !next_parsed.has_authority || next_parsed.host.empty() ||
        !next_parsed.userinfo.empty()) {
      adopt();
      resp.ok = false;
      resp.error = "Unsupported or unsafe redirect target";
      return resp;
    }

    if ((hop.status_code == 303 && current_method != "HEAD") ||
        ((hop.status_code == 301 || hop.status_code == 302) &&
         current_method == "POST")) {
      current_method = "GET";
      current_body.clear();
      erase_request_header(current_headers, "Content-Type");
      erase_request_header(current_headers, "Content-Length");
    }
    if (http_origin_key(current_url) != http_origin_key(next_url)) {
      current_referer.clear();
      erase_request_header(current_headers, "Cookie");
      erase_request_header(current_headers, "Authorization");
      erase_request_header(current_headers, "If-None-Match");
      erase_request_header(current_headers, "If-Modified-Since");
    }
    current_url = std::move(next_url);
    ++redirects_followed;
  }
#else
  resp.final_url = url;
  resp.error = "HTTP/HTTPS networking not enabled (libcurl unavailable)";
  return resp;
#endif
}

}  // namespace edgehtml
