// SPDX-License-Identifier: MIT
#include "edgehtml/url_utils.h"

#include <array>

#include "edgehtml/uri.h"

namespace edgehtml {
namespace {

// off_140A60DE0, 11 entries (0x1408ee8bc).
constexpr std::array<u16string_view, 11> kAllowedDomains = {
    u"bing.com",
    u"msn.cn",
    u"msn.com",
    u"appstestwebsite.azurewebsites.net",
    u"bing-exp.com",
    u"working-bing-int.com",
    u"staging-bing-int.com",
    u"bing-int.com",
    u"msn-int.com",
    u"microsoft.com",
    u"passcraperhost.corp.microsoft.com",
};

constexpr u16string_view kMsAppxWebPrefix = u"ms-appx-web://microsoft.microsoftedge";
constexpr u16string_view kApplicationGuardSuffix =
    u"/assets/ApplicationGuard/LearnMore.html";
constexpr u16string_view kOfflineTabsSuffix =
    u"/assets/OfflineTabs/OfflineTabs.html";
constexpr u16string_view kStartFreshSuffix = u"/assets/errorpages/startfresh.html";

bool url_starts_with_endpoint(u16string_view url, const u16string& endpoint) {
  // Faithful to 0x1408ef0fc/0x1408ef24c/0x1408ef32c/0x1408ef3b0:
  //   if (wcslen(url) >= wcslen(endpoint) &&
  //       _wcsnicmp(url, endpoint, wcslen(endpoint)) == 0) return true;
  if (url.size() < endpoint.size()) return false;
  return wcsnicmp(url, endpoint, endpoint.size()) == 0;
}

}  // namespace

ServiceTabSettings default_service_tab_settings(bool chinese_locale) {
  ServiceTabSettings s;
  s.new_tab_page_url = chinese_locale ? u"https://www.msn.cn/spartan/ntp"
                                      : u"https://www.msn.com/spartan/ntp";
  s.start_page_url = chinese_locale ? u"https://www.msn.cn/spartan/dhp"
                                    : u"https://www.msn.com/spartan/dhp";
  s.mmx_page_url = u"https://www.msn.com/spartan/mmx";
  s.compass_page_url = chinese_locale ? u"https://www.msn.cn/compass/ntp"
                                      : u"https://www.msn.com/spartan/ntp";
  s.allowed_test_domain.clear();
  return s;
}

bool is_in_allowed_domain_list(u16string_view domain, u16string_view allowed_test_domain) {
  // 0x1408ee8bc compares the IUri::GetDomain result against the 11 entries
  // at off_140A60DE0, then against AllowedTestDomain when non-empty.
  for (u16string_view allowed : kAllowedDomains) {
    if (wcsicmp(domain, allowed) == 0) return true;
  }
  if (!allowed_test_domain.empty() &&
      wcsicmp(allowed_test_domain, domain) == 0) {
    return true;
  }
  return false;
}

bool validate_url_as_service_tab_endpoint(u16string_view url,
                                          u16string_view allowed_test_domain) {
  // 0x1408ef554: CreateUri(url, 0x100) -> GetScheme == 2 (http) or 11 (https)
  // -> GetHostType != 0 -> GetIsInAllowedDomainList(GetDomain()).
  try {
    Uri uri(url);
    if (uri.scheme() != u"http" && uri.scheme() != u"https") return false;
    if (uri.host().empty()) return false;  // Uri_HOST_UNKNOWN == 0
    return is_in_allowed_domain_list(uri.domain(), allowed_test_domain);
  } catch (const Uri::UriFormatError&) {
    return false;
  }
}

ServiceTabSettings initialize_service_tab_settings(
    const ServiceTabSettingsSource& source, bool chinese_locale) {
  ServiceTabSettings defaults = default_service_tab_settings(chinese_locale);
  ServiceTabSettings out;

  // AllowedTestDomain: SPGetStringAlloc; on failure the empty string is kept.
  auto test_domain = source.get_string(u"NewTabPageUI_AllowedTestDomain");
  out.allowed_test_domain = test_domain.value_or(u16string());

  auto resolve = [&](u16string_view setting, const u16string& fallback) {
    auto configured = source.get_string(setting);
    if (configured &&
        validate_url_as_service_tab_endpoint(*configured, out.allowed_test_domain))
      return *configured;
    auto hive = source.get_in_hive_value(setting);
    if (hive &&
        validate_url_as_service_tab_endpoint(*hive, out.allowed_test_domain))
      return *hive;
    return fallback;
  };

  out.new_tab_page_url =
      resolve(u"NewTabPageUI_NewTabPageUrl", defaults.new_tab_page_url);
  out.start_page_url =
      resolve(u"NewTabPageUI_StartPageUrl", defaults.start_page_url);
  out.mmx_page_url = resolve(u"NewTabPageUI_MMXPageUrl", defaults.mmx_page_url);
  out.compass_page_url =
      resolve(u"NewTabPageUI_CompassPageUrl", defaults.compass_page_url);
  return out;
}

namespace urlutils {

bool string_ends_with(u16string_view value, u16string_view suffix) {
  if (value.size() < suffix.size()) return false;
  return wcsnicmp(value.substr(value.size() - suffix.size()), suffix,
                  suffix.size()) == 0;
}

bool is_about_application_guard(u16string_view url) {
  // 0x1408ef0a0: "about:applicationguard" or ms-appx-web prefix + LearnMore.html
  if (wcsicmp(url, u"about:applicationguard") == 0) return true;
  return wcsnicmp(url, kMsAppxWebPrefix, 37) == 0 &&
         string_ends_with(url, kApplicationGuardSuffix);
}

bool is_about_compass(u16string_view url, const ServiceTabSettings& settings) {
  // 0x1408ef0fc
  if (wcsicmp(url, u"about:compass") == 0) return true;
  return url_starts_with_endpoint(url, settings.compass_page_url);
}

bool is_about_compat(u16string_view url) {
  // 0x1408ef180
  return wcsicmp(url, u"about:compat") == 0 ||
         wcsicmp(url, u"res://edgehtml.dll/compat.htm") == 0;
}

bool is_about_config(u16string_view url) {
  // 0x1408ef1c4 (observed second literal is res://edgehtml.dll/flags.htm)
  return wcsicmp(url, u"about:config") == 0 ||
         wcsicmp(url, u"res://edgehtml.dll/flags.htm") == 0;
}

bool is_about_flags(u16string_view url) {
  // 0x1408ef208
  return wcsicmp(url, u"about:flags") == 0 ||
         wcsicmp(url, u"res://edgehtml.dll/flags.htm") == 0;
}

bool is_about_mmx(u16string_view url, const ServiceTabSettings& settings) {
  // 0x1408ef24c
  if (wcsicmp(url, u"about:mmx") == 0) return true;
  return url_starts_with_endpoint(url, settings.mmx_page_url);
}

bool is_about_offline_tabs(u16string_view url) {
  // 0x1408ef2d0
  if (wcsicmp(url, u"about:offlinetabs") == 0) return true;
  return wcsnicmp(url, kMsAppxWebPrefix, 37) == 0 &&
         string_ends_with(url, kOfflineTabsSuffix);
}

bool is_about_start(u16string_view url, const ServiceTabSettings& settings) {
  // 0x1408ef32c
  if (wcsicmp(url, u"about:start") == 0) return true;
  return url_starts_with_endpoint(url, settings.start_page_url);
}

bool is_about_tabs(u16string_view url, const ServiceTabSettings& settings) {
  // 0x1408ef3b0
  if (wcsicmp(url, u"about:tabs") == 0) return true;
  return url_starts_with_endpoint(url, settings.new_tab_page_url);
}

bool is_start_fresh(u16string_view url) {
  // 0x1408ef434
  return wcsnicmp(url, kMsAppxWebPrefix, 37) == 0 &&
         string_ends_with(url, kStartFreshSuffix);
}

}  // namespace urlutils

std::uint32_t get_url_kind(u16string_view url, const ServiceTabSettings& settings) {
  // 0x1408eea64: exact order of checks as recovered from the pseudocode.
  if (url.empty()) return kUrlKindNone;
  if (wcsicmp(url, u"about:blank") == 0) return kUrlKindAboutBlank;
  if (urlutils::is_about_tabs(url, settings)) return kUrlKindAboutTabs;
  if (urlutils::is_about_offline_tabs(url)) return kUrlKindAboutOfflineTabs;
  if (urlutils::is_about_start(url, settings)) return kUrlKindAboutStart;
  if (urlutils::is_about_mmx(url, settings)) return kUrlKindAboutMMX;
  if (urlutils::is_about_compass(url, settings)) return kUrlKindAboutCompass;
  if (wcsicmp(url, u"about:inprivate") == 0) return kUrlKindAboutInPrivate;
  if (wcsicmp(url, u"about:demo") == 0) return kUrlKindAboutDemo;
  if (wcsicmp(url, u"about:home") == 0) return kUrlKindAboutHome;
  if (urlutils::is_about_flags(url)) return kUrlKindAboutFlags;
  if (urlutils::is_about_config(url)) return kUrlKindAboutConfig;
  if (urlutils::is_start_fresh(url)) return kUrlKindStartFresh;
  if (urlutils::is_about_compat(url)) return kUrlKindAboutCompat;
  if (urlutils::is_about_application_guard(url))
    return kUrlKindAboutApplicationGuard;
  if (wcsnicmp(url, u"ms-appx-web://microsoft.microsoftedge/assets/errorpages/", 56) == 0)
    return kUrlKindErrorPage;
  if (wcsnicmp(url, u"ms-browser-extension://", 23) == 0)
    return kUrlKindBrowserExtension;
  if (wcsnicmp(url, u"read:", 5) == 0) return kUrlKindRead;
  if (wcsnicmp(url, u"file://", 7) == 0) return kUrlKindFile;
  if (wcsnicmp(url, u"about:newsfeed", 14) == 0) return kUrlKindAboutNewsfeed;
  return kUrlKindNone;
}

}  // namespace edgehtml
