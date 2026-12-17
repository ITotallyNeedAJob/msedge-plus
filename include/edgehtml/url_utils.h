// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "edgehtml/types.h"

namespace edgehtml {

// UrlUtils::UrlKind values (UrlUtils::GetUrlKind, 0x1408eea64).
enum UrlKind : std::uint32_t {
  kUrlKindNone = 0,
  kUrlKindAboutBlank = 1,
  kUrlKindAboutTabs = 2,
  kUrlKindAboutStart = 4,
  kUrlKindAboutInPrivate = 8,
  kUrlKindAboutDemo = 16,
  kUrlKindAboutHome = 32,
  kUrlKindAboutFlags = 64,
  kUrlKindAboutConfig = 128,
  kUrlKindAboutCompat = 256,
  kUrlKindStartFresh = 512,
  kUrlKindAboutApplicationGuard = 2048,
  kUrlKindErrorPage = 4096,
  kUrlKindBrowserExtension = 0x2000,
  kUrlKindRead = 0x4000,
  kUrlKindFile = 0x8000,
  kUrlKindAboutOfflineTabs = 0x10000,
  kUrlKindAboutCompass = 0x20000,
  kUrlKindAboutNewsfeed = 0x40000,
  kUrlKindAboutMMX = 0x80000,
};

// Service-tab endpoint configuration initialised by
// `anonymous namespace'::InitializeNewTabPageServiceTabSettingsHelper
// (0x1408eecc4).
struct ServiceTabSettings {
  u16string new_tab_page_url;   // qword_140E7A5F0 (NewTabPageUrl)
  u16string start_page_url;     // qword_140E7A5F8 (StartPageUrl)
  u16string mmx_page_url;       // qword_140E7A600 (MMXPageUrl)
  u16string compass_page_url;   // String / qword_140E7A608 (CompassPageUrl)
  u16string allowed_test_domain;  // qword_140E7A618 (AllowedTestDomain)
};

// Source of policy/registry values. SPGetStringAlloc reads the configured
// endpoint; SPGetInHiveValue reads the fallback-hive endpoint.
class ServiceTabSettingsSource {
 public:
  virtual ~ServiceTabSettingsSource() = default;
  virtual std::optional<u16string> get_string(u16string_view /*setting*/) const {
    return std::nullopt;
  }
  virtual std::optional<u16string> get_in_hive_value(
      u16string_view /*setting*/) const {
    return std::nullopt;
  }
};

// Fallback defaults (locale LCID 2052 = zh-CN selects the msn.cn hosts).
ServiceTabSettings default_service_tab_settings(bool chinese_locale);

// `anonymous namespace'::ValidateUrlAsServiceTabEndpoint (0x1408ef554) and
// GetIsInAllowedDomainList (0x1408ee8bc). `domain` is the IUri::GetDomain
// result (e.g. "msn.com" for "www.msn.com").
bool is_in_allowed_domain_list(u16string_view domain, u16string_view allowed_test_domain);
bool validate_url_as_service_tab_endpoint(u16string_view url,
                                          u16string_view allowed_test_domain);

// Reconstructed initialisation order: service endpoint -> fallback hive
// endpoint -> locale default, each validated with ValidateUrlAsServiceTabEndpoint.
ServiceTabSettings initialize_service_tab_settings(
    const ServiceTabSettingsSource& source, bool chinese_locale);

namespace urlutils {

bool string_ends_with(u16string_view value, u16string_view suffix);
bool is_about_application_guard(u16string_view url);
bool is_about_compass(u16string_view url, const ServiceTabSettings& settings);
bool is_about_compat(u16string_view url);
bool is_about_config(u16string_view url);
bool is_about_flags(u16string_view url);
bool is_about_mmx(u16string_view url, const ServiceTabSettings& settings);
bool is_about_offline_tabs(u16string_view url);
bool is_about_start(u16string_view url, const ServiceTabSettings& settings);
bool is_about_tabs(u16string_view url, const ServiceTabSettings& settings);
bool is_start_fresh(u16string_view url);

}  // namespace urlutils

// UrlUtils::GetUrlKind (0x1408eea64).
std::uint32_t get_url_kind(u16string_view url, const ServiceTabSettings& settings);

}  // namespace edgehtml
