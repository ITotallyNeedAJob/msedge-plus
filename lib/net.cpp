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
  auto* headers = static_cast<std::vector<HttpHeader>*>(userdata);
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
    if (match_be_dword_at(data, size, 0, 0x52494646u) &&
        match_be_dword_at(data, size, 8, 0x41564920u)) {
      return "video/avi";
    }
    if (starts_with_bytes(data, size, "MZ")) {
      return "application/x-msdownload";
    }
    if (starts_with_bytes(data, size, "PK")) {
      return "application/x-zip-compressed";
    }
    if (size >= 2 && data[0] == 0x1F && data[1] == 0x8B) {
      return "application/x-gzip-compressed";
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

NetResponse ResourceFetcher::fetch_resolved(const std::string& base_url,
                                            const std::string& ref_url,
                                            const NetRequestOptions& options) {
  std::string target = base_url.empty() ? trim_ascii(ref_url)
                                        : resolve_url(base_url, ref_url);
  return fetch(target, options);
}

NetResponse ResourceFetcher::fetch(const std::string& raw_url,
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
  // Only cache context-free absolute file GETs. HTTP cache semantics (Vary,
  // revalidation, credentials and redirect policies) are not implemented.
  const bool cacheable = cache_enabled_ && options.use_cache &&
                         options.method == "GET" && parsed.scheme == "file";
  if (cacheable) {
    auto it = cache_.find(url);
    if (it != cache_.end() && it->second.body.size() <= options.max_bytes) {
      NetResponse cached = it->second;
      cached.from_cache = true;
      return cached;
    }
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
    if (cacheable && cache_.size() < 16 && resp.body.size() <= 1024 * 1024) {
      cache_[url] = resp;
    }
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
    if (transport_(url, options, &resp)) {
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
  CURL* curl = curl_easy_init();
  if (!curl) {
    resp.error = "curl_easy_init failed";
    return resp;
  }

  CurlWriteCtx write_ctx{&resp.body, options.max_bytes, false};
  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_PROTOCOLS_STR, "http,https");
  curl_easy_setopt(curl, CURLOPT_REDIR_PROTOCOLS_STR, "http,https");
  curl_easy_setopt(curl, CURLOPT_DISALLOW_USERNAME_IN_URL, 1L);
  curl_easy_setopt(curl, CURLOPT_USERAGENT, options.user_agent.c_str());
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION,
                   options.follow_redirects ? 1L : 0L);
  curl_easy_setopt(curl, CURLOPT_MAXREDIRS,
                   static_cast<long>(options.max_redirects));
  curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, options.timeout_ms);
  if (cancelled_) {
    curl_easy_setopt(curl, CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(curl, CURLOPT_XFERINFOFUNCTION, curl_progress_cb);
    curl_easy_setopt(curl, CURLOPT_XFERINFODATA, &cancelled_);
  }
  curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS,
                   options.connect_timeout_ms);
  curl_easy_setopt(curl, CURLOPT_SSL_VERIFYPEER,
                   options.verify_tls ? 1L : 0L);
  curl_easy_setopt(curl, CURLOPT_SSL_VERIFYHOST,
                   options.verify_tls ? 2L : 0L);
  curl_easy_setopt(curl, CURLOPT_ACCEPT_ENCODING, "");
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, curl_write_cb);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &write_ctx);
  curl_easy_setopt(curl, CURLOPT_HEADERFUNCTION, curl_header_cb);
  curl_easy_setopt(curl, CURLOPT_HEADERDATA, &resp.headers);

  if (!options.referer.empty()) {
    curl_easy_setopt(curl, CURLOPT_REFERER, options.referer.c_str());
  }
  if (!options.cookie_file.empty()) {
    curl_easy_setopt(curl, CURLOPT_COOKIEFILE, options.cookie_file.c_str());
    curl_easy_setopt(curl, CURLOPT_COOKIEJAR, options.cookie_file.c_str());
  }
  if (options.method == "HEAD") {
    curl_easy_setopt(curl, CURLOPT_NOBODY, 1L);
  } else if (options.method != "GET") {
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, options.method.c_str());
    if (!options.body.empty()) {
      curl_easy_setopt(curl, CURLOPT_POSTFIELDS, options.body.data());
      curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE,
                       static_cast<long>(options.body.size()));
    }
  }

  struct curl_slist* hdr_list = nullptr;
  for (const HttpHeader& h : options.headers) {
    std::string line = h.name + ": " + h.value;
    hdr_list = curl_slist_append(hdr_list, line.c_str());
  }
  if (hdr_list) {
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, hdr_list);
  }

  CURLcode rc = curl_easy_perform(curl);
  long code = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &code);
  char* eff_url = nullptr;
  curl_easy_getinfo(curl, CURLINFO_EFFECTIVE_URL, &eff_url);
  char* ct = nullptr;
  curl_easy_getinfo(curl, CURLINFO_CONTENT_TYPE, &ct);

  resp.status_code = static_cast<int>(code);
  resp.final_url = eff_url ? std::string(eff_url) : url;
  if (ct) {
    resp.content_type = ct;
    resp.charset = parse_charset_from_content_type(resp.content_type);
  }

  if (hdr_list) curl_slist_free_all(hdr_list);
  curl_easy_cleanup(curl);

  if (rc != CURLE_OK) {
    resp.ok = false;
    if (rc == CURLE_ABORTED_BY_CALLBACK) {
      resp.error = "Loading stopped";
      return resp;
    }
    resp.error = write_ctx.overflow
                     ? "response exceeded max_bytes limit"
                     : std::string(curl_easy_strerror(rc));
    return resp;
  }
  resp.ok = (resp.status_code >= 200 && resp.status_code < 300);
  if (!resp.ok && resp.error.empty()) {
    resp.error = "HTTP status " + std::to_string(resp.status_code);
  }
  resp.sniffed_mime =
      sniff_mime_from_data(resp.body, resp.content_type, resp.final_url);
  return resp;
#else
  resp.final_url = url;
  resp.error = "HTTP/HTTPS networking not enabled (libcurl unavailable)";
  return resp;
#endif
}

}  // namespace edgehtml
