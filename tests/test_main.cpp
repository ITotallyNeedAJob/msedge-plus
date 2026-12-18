// SPDX-License-Identifier: MIT
//
// Unit tests for the reconstructed Edge shell subsystems. Every expectation is
// derived from the decompiled functions cited in docs/EVIDENCE.md.
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "edgehtml/activation_args.h"
#include "edgehtml/color_value.h"
#include "edgehtml/css_tokenizer.h"
#include "edgehtml/command_line.h"
#include "edgehtml/html_tokenizer.h"
#include "edgehtml/js_runtime.h"
#include "edgehtml/policy.h"
#include "edgehtml/protocol_args.h"
#include "edgehtml/reader_theme.h"
#include "edgehtml/types.h"
#include "edgehtml/uri.h"
#include "edgehtml/url_utils.h"

using namespace edgehtml;

namespace {

int g_failures = 0;
int g_checks = 0;

std::string u8(u16string_view s) { return utf16_to_utf8(s); }

#define CHECK(cond)                                                        \
  do {                                                                     \
    ++g_checks;                                                            \
    if (!(cond)) {                                                         \
      ++g_failures;                                                        \
      std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << ": " #cond    \
                << "\n";                                                   \
    }                                                                      \
  } while (0)

#define CHECK_EQ_U16(actual, expected)                                     \
  do {                                                                     \
    ++g_checks;                                                            \
    u16string _a = (actual);                                               \
    u16string _e = (expected);                                             \
    if (_a != _e) {                                                        \
      ++g_failures;                                                        \
      std::cerr << "FAIL " << __FILE__ << ":" << __LINE__ << ": " #actual  \
                << " == \"" << u8(_e) << "\" (got \"" << u8(_a) << "\")\n"; \
    }                                                                      \
  } while (0)

void test_guid_and_strings() {
  auto g1 = iid_from_string(u"{12345678-9abc-def0-1234-56789abcdef0}");
  CHECK(g1.has_value());
  CHECK(g1->data1 == 0x12345678u);
  CHECK(g1->data2 == 0x9abc);
  CHECK(g1->data3 == 0xdef0);
  CHECK(g1->data4[0] == 0x12 && g1->data4[7] == 0xf0);
  CHECK(iid_from_string(u"12345678-9abc-def0-1234-56789abcdef0").has_value());
  CHECK(!iid_from_string(u"").has_value());
  CHECK(!iid_from_string(u"{12345678-9abc-def0-1234-56789abcdef}").has_value());
  CHECK(!iid_from_string(u"{1234567z-9abc-def0-1234-56789abcdef0}").has_value());

  CHECK(equals_case_insensitive(u"Microsoft-Edge", u"microsoft-edge"));
  CHECK(starts_with_case_insensitive(u"HTTPS://example", u"https:"));
  CHECK(!starts_with_case_insensitive(u"http:", u"https:"));
  CHECK(ends_with_case_insensitive(u"/assets/errorpages/startfresh.html",
                                   u"/assets/errorpages/startfresh.html"));
  CHECK(wcsicmp(u"abc", u"ABD") < 0);
  CHECK(wcsnicmp(u"abcXYZ", u"ABC", 3) == 0);
}

void test_command_line_tokenizer() {
  auto a = command_line_to_argv(u"");
  CHECK(a.empty());
  auto b = command_line_to_argv(u"  --url   \"https://example.com/a b\"  --private ");
  CHECK(b.size() == 3);
  CHECK_EQ_U16(b[0], u"--url");
  CHECK_EQ_U16(b[1], u"https://example.com/a b");
  CHECK_EQ_U16(b[2], u"--private");

  auto c = command_line_to_argv(u"a\\\\\\\"b");
  CHECK(c.size() == 1);
  CHECK_EQ_U16(c[0], u"a\\\"b");

  auto d = command_line_to_argv(u"\"\"");
  CHECK(d.size() == 1);
  CHECK_EQ_U16(d[0], u"");
}

class FakeRegistry : public NotificationActivationRegistry {
 public:
  u16string key;
  bool try_lookup(u16string_view k, std::shared_ptr<void>* payload) const override {
    if (k != key) return false;
    *payload = std::make_shared<int>(42);
    return true;
  }
};

void test_activation_parse_arguments() {
  // Empty activation string -> default URL "".
  auto r = parse_arguments(u"", ParserMode::Activation);
  CHECK(r.type == ActivationType::None);
  CHECK(r.urls.size() == 1 && r.urls[0].empty());

  ParseOptions demo;
  demo.demo_mode_enabled = true;
  r = parse_arguments(u"", ParserMode::Activation, demo);
  CHECK(r.urls.size() == 1);
  CHECK_EQ_U16(r.urls[0], u"about:demo");

  // Simple type-setting switches.
  r = parse_arguments(u"-private", ParserMode::Activation);
  CHECK(r.flags == kActivationFlagInPrivate);
  CHECK_EQ_U16(r.urls[0], u"");

  r = parse_arguments(u"-prelaunch", ParserMode::Activation);
  CHECK(r.type == ActivationType::Prelaunch);
  r = parse_arguments(u"DownloadToastArg", ParserMode::Activation);
  CHECK(r.type == ActivationType::DownloadNotification);
  r = parse_arguments(u"WebsiteNotificationsPermissionManagement",
                      ParserMode::Activation);
  CHECK(r.type == ActivationType::WebsiteNotificationsPermissionManagement);
  r = parse_arguments(u"SavedToSavedPicturesToastArg", ParserMode::Activation);
  CHECK(r.type == ActivationType::SavedToSavedPicturesNotification);
  r = parse_arguments(u"-dbh", ParserMode::Activation);
  CHECK(r.type == ActivationType::DeleteBrowsingHistory);
  r = parse_arguments(u"/dbh", ParserMode::Activation);
  CHECK(r.type == ActivationType::DeleteBrowsingHistory);
  r = parse_arguments(u"-jumpList", ParserMode::Activation);
  CHECK(r.type == ActivationType::JumpListWindow);
  r = parse_arguments(u"-topSite", ParserMode::Activation);
  CHECK(r.type == ActivationType::JumpListTopSite);
  r = parse_arguments(u"-ShowApplicationGuardFRE", ParserMode::Activation);
  CHECK(r.flags == kActivationFlagApplicationGuardFRE);
  r = parse_arguments(u"/VSDebugAttach", ParserMode::Activation);
  CHECK(r.flags == kActivationFlagVsDebug);
  r = parse_arguments(u"-pinnedSite", ParserMode::Activation);
  CHECK(r.flags == 0 && r.type == ActivationType::None);

  // -url joins the remaining arguments with spaces.
  r = parse_arguments(u"-url https://example.com/a b c", ParserMode::Activation);
  CHECK(r.urls.size() == 1);
  CHECK_EQ_U16(r.urls[0], u"https://example.com/a b c");

  // --devtools-server-port consumes the next argument.
  r = parse_arguments(u"--devtools-server-port 9222", ParserMode::Activation);
  CHECK_EQ_U16(r.dev_tools_server_port, u"9222");

  // -WebNotification context extraction.
  r = parse_arguments(
      u"-WebNotification -thID:17 -tabID:42 -source:https://example.com/n",
      ParserMode::Activation);
  CHECK(r.type == ActivationType::WebNotification);
  CHECK(r.notification_context != nullptr);
  CHECK(r.notification_context->th_id == 17);
  CHECK(r.notification_context->tab_id == 42);
  CHECK_EQ_U16(r.notification_context->source, u"https://example.com/n");
  CHECK(r.urls.size() == 1);
  CHECK_EQ_U16(r.urls[0], u"https://example.com/n");

  // -ExternalUserInputId consumes guid + source and sets the skip flag.
  const u16string guid_text = u"{12345678-9abc-def0-1234-56789abcdef0}";
  r = parse_arguments(u"-ExternalUserInputId " + guid_text + u" Edge extra",
                      ParserMode::Activation);
  CHECK(r.external_user_input_id == *iid_from_string(guid_text));
  CHECK_EQ_U16(r.external_user_input_id_source, u"Edge");
  // "extra" is skipped because the state flag is set; urls gets default "".
  CHECK(r.urls.size() == 1 && r.urls[0].empty());

  r = parse_arguments(u"-ExternalUserInputId " + guid_text + u" Bogus extra",
                      ParserMode::Activation);
  CHECK(r.external_user_input_id.is_null());
  // Invalid source: flag not set, so "extra" becomes the joined URL.
  CHECK(r.urls.size() == 1);
  CHECK_EQ_U16(r.urls[0], u"extra");

  // -contentTile: -tbPinSource <value>, then -url skips two tokens and joins rest.
  r = parse_arguments(
      u"-contentTile -tbPinSource https://pin -url ignored https://example.com",
      ParserMode::Activation);
  CHECK_EQ_U16(r.tile_pin_source, u"https://pin");
  CHECK(r.type == ActivationType::Url);
  CHECK(r.urls.size() == 1);
  CHECK_EQ_U16(r.urls[0], u"https://example.com");

  // Registry hit (mode 0 only): type 3 + payload, default URL still appended.
  // The lookup key is the full activation string.
  FakeRegistry registry;
  registry.key = u"notif-key";
  ParseOptions with_registry;
  with_registry.notification_registry = &registry;
  r = parse_arguments(u"notif-key", ParserMode::Activation, with_registry);
  CHECK(r.type == ActivationType::NotificationStaticsLookup);
  CHECK(r.notification_payload != nullptr);
  CHECK(r.flags == 0);  // parsing skipped
  CHECK(r.urls.size() == 1 && r.urls[0].empty());
  r = parse_arguments(u"notif-key -private", ParserMode::Activation, with_registry);
  CHECK(r.type == ActivationType::None);  // full string is not a key
  // In activation mode the first unmatched token consumes the rest as URL.
  CHECK(r.flags == 0);
  CHECK(r.urls.size() == 1);
  CHECK_EQ_U16(r.urls[0], u"notif-key -private");

  // Registry is not consulted in CommandLine mode.
  r = parse_arguments(u"notif-key", ParserMode::CommandLine, with_registry);
  CHECK(r.type == ActivationType::None);
  CHECK(r.urls.size() == 1);
  CHECK_EQ_U16(r.urls[0], u"notif-key");
}

void test_cmdline_parse_arguments() {
  auto r = parse_arguments(u"--private", ParserMode::CommandLine);
  CHECK(r.flags == kActivationFlagInPrivate);

  r = parse_arguments(u"--url https://example.com/x --load-extension C:\\ext",
                      ParserMode::CommandLine);
  CHECK(r.urls.size() == 1);
  CHECK_EQ_U16(r.urls[0], u"https://example.com/x");
  CHECK(r.extensions.size() == 1);
  CHECK_EQ_U16(r.extensions[0], u"C:\\ext");

  r = parse_arguments(u"https://a.example https://b.example --private",
                      ParserMode::CommandLine);
  CHECK(r.urls.size() == 2);
  CHECK_EQ_U16(r.urls[0], u"https://a.example");
  CHECK_EQ_U16(r.urls[1], u"https://b.example");
  CHECK(r.flags == kActivationFlagInPrivate);

  // Unknown dash switches are skipped; no URL -> default "".
  r = parse_arguments(u"-unknown -also-unknown", ParserMode::CommandLine);
  CHECK(r.urls.size() == 1 && r.urls[0].empty());

  r = parse_arguments(u"--devtools-server-port 9222", ParserMode::CommandLine);
  CHECK_EQ_U16(r.dev_tools_server_port, u"9222");
}

void test_get_activation_arguments_policy() {
  ParseOptions opt;
  ActivationArgsPolicyInputs policy;
  // InPrivate disallowed clears the -private flag.
  auto r = get_activation_arguments(u"-private", opt, policy);
  CHECK(r.flags == kActivationFlagInPrivate);
  policy.in_private_browsing_allowed = false;
  r = get_activation_arguments(u"-private", opt, policy);
  CHECK(r.flags == 0);
  // Private kiosk forces the flag regardless.
  policy.running_in_private_kiosk = true;
  r = get_activation_arguments(u"", opt, policy);
  CHECK(r.flags == kActivationFlagInPrivate);

  // External user input id is cleared only when
  // (in HVSI container) == (source == "WdagEdge").
  const u16string g = u"{12345678-9abc-def0-1234-56789abcdef0}";
  ActivationArgsPolicyInputs p2;
  // container=false, source=WdagEdge -> preserved.
  r = get_activation_arguments(u"-ExternalUserInputId " + g + u" WdagEdge", opt, p2);
  CHECK(r.external_user_input_id == *iid_from_string(g));
  CHECK_EQ_U16(r.external_user_input_id_source, u"WdagEdge");

  // container=false, source=Edge -> cleared.
  r = get_activation_arguments(u"-ExternalUserInputId " + g + u" Edge", opt, p2);
  CHECK(r.external_user_input_id.is_null());
  CHECK(r.external_user_input_id_source.empty());

  // container=true, source=WdagEdge -> both true -> cleared.
  p2.process_in_isolated_container = true;
  r = get_activation_arguments(u"-ExternalUserInputId " + g + u" WdagEdge", opt, p2);
  CHECK(r.external_user_input_id.is_null());

  // container=true, source=Edge -> preserved.
  r = get_activation_arguments(u"-ExternalUserInputId " + g + u" Edge", opt, p2);
  CHECK(r.external_user_input_id == *iid_from_string(g));
  CHECK_EQ_U16(r.external_user_input_id_source, u"Edge");

  // Policy override RunAsIfInContainer also makes RunningInHvsiContainer true.
  p2.process_in_isolated_container = false;
  p2.run_as_if_in_container_policy = true;
  r = get_activation_arguments(u"-ExternalUserInputId " + g + u" WdagEdge", opt, p2);
  CHECK(r.external_user_input_id.is_null());
  r = get_activation_arguments(u"-ExternalUserInputId " + g + u" Edge", opt, p2);
  CHECK(r.external_user_input_id == *iid_from_string(g));

  // GetCommandLineArguments + ValidateInPrivate.
  auto c = get_command_line_arguments(u"--private", opt, false, false);
  CHECK(c.flags == 0);
  c = get_command_line_arguments(u"--private", opt, true, false);
  CHECK(c.flags == kActivationFlagInPrivate);
}

void test_uri() {
  Uri u(u"HTTPS://Share.Microsoft.COM/book/abc?x=1&y=hello+world");
  CHECK_EQ_U16(u.scheme(), u"https");
  CHECK_EQ_U16(u.host(), u"share.microsoft.com");
  CHECK_EQ_U16(u.path(), u"/book/abc");
  CHECK_EQ_U16(u.query(), u"?x=1&y=hello+world");
  CHECK_EQ_U16(u.first_value_by_name(u"y"), u"hello world");
  bool threw = false;
  try {
    (void)u.first_value_by_name(u"missing");
  } catch (const Uri::QueryParameterNotFound&) {
    threw = true;
  }
  CHECK(threw);

  Uri m(u"microsoft-edge:?url=https%3A%2F%2Fexample.com&launchContext1=abc");
  CHECK_EQ_U16(m.scheme(), u"microsoft-edge");
  CHECK(m.path().empty());
  CHECK_EQ_U16(m.first_value_by_name(u"url"), u"https://example.com");
  CHECK_EQ_U16(m.first_value_by_name(u"launchContext1"), u"abc");

  Uri o(u"microsoft-edge:about:flags?correlationId=abc");
  CHECK_EQ_U16(o.path(), u"about:flags");
  CHECK_EQ_U16(o.first_value_by_name(u"correlationId"), u"abc");
}

void test_protocol_args() {
  ProtocolParseEnvironment env;
  env.current_package_family_name = u"Microsoft.MicrosoftEdge_8wekyb3d8bbwe";
  env.device_family = 1;  // desktop

  // No Uri.
  ProtocolActivatedEventArgs empty_args;
  auto a = parse_protocol_args(empty_args, env);
  CHECK(a.kind == ProtocolActivationArgs::Kind::None);
  CHECK(a.url.empty());

  // Plain https URL.
  ProtocolActivatedEventArgs e;
  e.uri = Uri(u"https://example.com/path");
  e.caller_package_family_name = u"Other.App_123";
  e.has_caller_package_family_name = true;
  a = parse_protocol_args(e, env);
  CHECK(a.kind == ProtocolActivationArgs::Kind::Url);
  CHECK_EQ_U16(a.url, u"https://example.com/path");
  CHECK(a.is_caller_different_from_package == 1);
  CHECK(!a.is_microsoft_edge_scheme);

  // Same package family name -> 0; no current package -> 1.
  e.caller_package_family_name = env.current_package_family_name;
  a = parse_protocol_args(e, env);
  CHECK(a.is_caller_different_from_package == 0);
  ProtocolParseEnvironment no_pkg;
  no_pkg.has_current_package = false;
  a = parse_protocol_args(e, no_pkg);
  CHECK(a.is_caller_different_from_package == 1);

  // Library redirection URL (host + /book/ prefix).
  ProtocolActivatedEventArgs lib;
  lib.uri = Uri(u"https://share.microsoft.com/book/12345");
  a = parse_protocol_args(lib, env);
  CHECK(a.kind == ProtocolActivationArgs::Kind::Library);
  CHECK_EQ_U16(a.url, u"https://share.microsoft.com/book/12345");
  ProtocolActivatedEventArgs notlib;
  notlib.uri = Uri(u"https://share.microsoft.com/books/12345");
  a = parse_protocol_args(notlib, env);
  CHECK(a.kind == ProtocolActivationArgs::Kind::Url);

  // microsoft-edge:https://... -> other path.
  ProtocolActivatedEventArgs me1;
  me1.uri = Uri(u"microsoft-edge:https://example.com/page");
  a = parse_protocol_args(me1, env);
  CHECK(a.is_microsoft_edge_scheme);
  CHECK(a.kind == ProtocolActivationArgs::Kind::Url);
  CHECK_EQ_U16(a.url, u"https://example.com/page");

  // microsoft-edge:about:flags?correlationId=... -> other path, correlationId.
  ProtocolActivatedEventArgs me2;
  const u16string cid = u"{12345678-9abc-def0-1234-56789abcdef0}";
  me2.uri = Uri(u"microsoft-edge:about:flags?correlationId=" + cid);
  a = parse_protocol_args(me2, env);
  CHECK(a.kind == ProtocolActivationArgs::Kind::Url);
  CHECK_EQ_U16(a.url, u"about:flags");
  CHECK(a.correlation_id == *iid_from_string(cid));

  // microsoft-edge:?url=...&launchContext1=... -> ParseLaunchFlags.
  ProtocolActivatedEventArgs me3;
  me3.uri = Uri(u"microsoft-edge:?url=https%3A%2F%2Fexample.com%2Fx&launchContext1=ctx1&taskbarPin");
  a = parse_protocol_args(me3, env);
  CHECK(a.kind == ProtocolActivationArgs::Kind::Url);
  CHECK_EQ_U16(a.url, u"https://example.com/x");
  CHECK_EQ_U16(a.launch_context1, u"ctx1");
  CHECK(a.launch_context_flags == 1);
  CHECK(a.taskbar_pin);

  // Launch flag url without scheme prefix -> "?" + value, Uri parse fails.
  ProtocolActivatedEventArgs me4;
  me4.uri = Uri(u"microsoft-edge:?url=search+terms");
  a = parse_protocol_args(me4, env);
  CHECK(a.kind == ProtocolActivationArgs::Kind::Url);
  CHECK_EQ_U16(a.url, u"?search terms");

  // Launch flag url that is a library URL -> kind Library.
  ProtocolActivatedEventArgs me5;
  me5.uri = Uri(u"microsoft-edge:?url=https%3A%2F%2Fshare.microsoft.com%2Fbook%2F9");
  a = parse_protocol_args(me5, env);
  CHECK(a.kind == ProtocolActivationArgs::Kind::Library);

  // frameRecoveryId -> kind 3 (wins over url).
  ProtocolActivatedEventArgs me6;
  me6.uri = Uri(u"microsoft-edge:?url=https%3A%2F%2Fexample.com&frameRecoveryId=" + cid);
  a = parse_protocol_args(me6, env);
  CHECK(a.kind == ProtocolActivationArgs::Kind::FrameRecovery);
  CHECK(a.frame_recovery_id == *iid_from_string(cid));
  CHECK_EQ_U16(a.url, u"https://example.com");

  // Partner campaign msedge1/msedge2 on a plain microsoft-edge path.
  ProtocolActivatedEventArgs me7;
  me7.uri = Uri(u"microsoft-edge:about:flags?msedge1=m1&msedge2=m2");
  a = parse_protocol_args(me7, env);
  CHECK(a.kind == ProtocolActivationArgs::Kind::Url);
  CHECK_EQ_U16(a.url, u"about:flags");
  CHECK_EQ_U16(a.launch_context1, u"m1");
  CHECK_EQ_U16(a.launch_context2, u"m2");
  CHECK(a.launch_context_flags == 2);

  // Books-related protocol args.
  ProtocolActivatedEventArgs books;
  books.uri = Uri(u"microsoft-edge:books");
  books.caller_package_family_name = u"Microsoft.WindowsStore_8wekyb3d8bbwe";
  books.has_caller_package_family_name = true;
  books.has_data = true;
  books.data[u"UserId"] = u"user-1";
  books.data[u"UserName"] = u"Alice";
  books.data[u"UserAuthenticationProvider"] = u"MSA";
  books.data[u"CorrelationVector"] = u"cv-1";
  a = parse_protocol_args(books, env);
  CHECK(a.kind == ProtocolActivationArgs::Kind::Library);
  CHECK_EQ_U16(a.url, u"microsoft-edge:books");
  CHECK_EQ_U16(a.user_id, u"user-1");
  CHECK_EQ_U16(a.user_name, u"Alice");
  CHECK_EQ_U16(a.user_authentication_provider, u"MSA");
  CHECK_EQ_U16(a.correlation_vector, u"cv-1");

  // Books path without Store caller -> fields stay empty.
  books.caller_package_family_name = u"Other.App";
  a = parse_protocol_args(books, env);
  CHECK(a.kind == ProtocolActivationArgs::Kind::Library);
  CHECK(a.user_id.empty());

  ProtocolActivatedEventArgs books2;
  books2.uri = Uri(u"microsoft-edge:books:abc");
  a = parse_protocol_args(books2, env);
  CHECK(a.kind == ProtocolActivationArgs::Kind::Library);

  // ms-xbl-3d8b930f: Xbox restricted URL reconstruction.
  ProtocolActivatedEventArgs xbl;
  xbl.uri = Uri(u"ms-xbl-3d8b930f://restricted-https/example.com/path");
  a = parse_protocol_args(xbl, env);
  CHECK(a.kind == ProtocolActivationArgs::Kind::Url);
  CHECK(a.url.empty());

  ProtocolParseEnvironment xbox_env = env;
  xbox_env.device_family = 6;
  a = parse_protocol_args(xbl, xbox_env);
  CHECK_EQ_U16(a.url, u"https://example.com/path");

  ProtocolActivatedEventArgs xbl_http;
  xbl_http.uri = Uri(u"ms-xbl-3d8b930f://restricted-http/example.org");
  a = parse_protocol_args(xbl_http, xbox_env);
  CHECK_EQ_U16(a.url, u"http://example.org");

  ProtocolActivatedEventArgs xbl_bad;
  xbl_bad.uri = Uri(u"ms-xbl-3d8b930f://restricted-ftp/example.org");
  a = parse_protocol_args(xbl_bad, xbox_env);
  CHECK(a.url.empty());

  // GetValidNavigationTarget prefixes.
  CHECK_EQ_U16(get_valid_navigation_target(u"https://x"), u"https://x");
  CHECK_EQ_U16(get_valid_navigation_target(u"HTTP://x"), u"HTTP://x");
  CHECK_EQ_U16(get_valid_navigation_target(u"read:abc"), u"read:abc");
  CHECK_EQ_U16(get_valid_navigation_target(u"about:flags"), u"about:flags");
  CHECK_EQ_U16(get_valid_navigation_target(u"microsoft-edge:books:x"),
               u"microsoft-edge:books:x");
  CHECK_EQ_U16(get_valid_navigation_target(u"file:///c:/x"), u"file:///c:/x");
  CHECK_EQ_U16(get_valid_navigation_target(u"hello world"), u"?hello world");
}

void test_url_utils() {
  const ServiceTabSettings en = default_service_tab_settings(false);
  const ServiceTabSettings zh = default_service_tab_settings(true);
  CHECK_EQ_U16(en.new_tab_page_url, u"https://www.msn.com/spartan/ntp");
  CHECK_EQ_U16(en.start_page_url, u"https://www.msn.com/spartan/dhp");
  CHECK_EQ_U16(en.mmx_page_url, u"https://www.msn.com/spartan/mmx");
  CHECK_EQ_U16(en.compass_page_url, u"https://www.msn.com/spartan/ntp");
  CHECK_EQ_U16(zh.new_tab_page_url, u"https://www.msn.cn/spartan/ntp");
  CHECK_EQ_U16(zh.start_page_url, u"https://www.msn.cn/spartan/dhp");
  CHECK_EQ_U16(zh.compass_page_url, u"https://www.msn.cn/compass/ntp");

  CHECK(get_url_kind(u"about:blank", en) == kUrlKindAboutBlank);
  CHECK(get_url_kind(u"about:tabs", en) == kUrlKindAboutTabs);
  CHECK(get_url_kind(u"about:offlinetabs", en) == kUrlKindAboutOfflineTabs);
  CHECK(get_url_kind(u"about:start", en) == kUrlKindAboutStart);
  CHECK(get_url_kind(u"about:mmx", en) == kUrlKindAboutMMX);
  CHECK(get_url_kind(u"about:compass", en) == kUrlKindAboutCompass);
  CHECK(get_url_kind(u"about:inprivate", en) == kUrlKindAboutInPrivate);
  CHECK(get_url_kind(u"about:demo", en) == kUrlKindAboutDemo);
  CHECK(get_url_kind(u"about:home", en) == kUrlKindAboutHome);
  CHECK(get_url_kind(u"about:flags", en) == kUrlKindAboutFlags);
  CHECK(get_url_kind(u"about:config", en) == kUrlKindAboutConfig);
  CHECK(get_url_kind(u"res://edgehtml.dll/flags.htm", en) == kUrlKindAboutFlags);
  CHECK(get_url_kind(u"res://edgehtml.dll/compat.htm", en) == kUrlKindAboutCompat);
  CHECK(get_url_kind(u"about:compat", en) == kUrlKindAboutCompat);
  CHECK(get_url_kind(
            u"ms-appx-web://microsoft.microsoftedge/assets/errorpages/startfresh.html",
            en) == kUrlKindStartFresh);
  CHECK(get_url_kind(u"about:applicationguard", en) == kUrlKindAboutApplicationGuard);
  CHECK(get_url_kind(
            u"ms-appx-web://microsoft.microsoftedge/assets/ApplicationGuard/LearnMore.html",
            en) == kUrlKindAboutApplicationGuard);
  CHECK(get_url_kind(
            u"ms-appx-web://microsoft.microsoftedge/assets/errorpages/dns.html",
            en) == kUrlKindErrorPage);
  CHECK(get_url_kind(u"ms-browser-extension://abc/x", en) == kUrlKindBrowserExtension);
  CHECK(get_url_kind(u"read:xyz", en) == kUrlKindRead);
  CHECK(get_url_kind(u"file:///c:/x", en) == kUrlKindFile);
  CHECK(get_url_kind(u"about:newsfeed", en) == kUrlKindAboutNewsfeed);
  CHECK(get_url_kind(u"https://example.com", en) == kUrlKindNone);
  CHECK(get_url_kind(u"", en) == kUrlKindNone);

  // Endpoint prefix matching for tabs/start/mmx/compass.
  CHECK(get_url_kind(u"https://www.msn.com/spartan/ntp?x=1", en) == kUrlKindAboutTabs);
  CHECK(get_url_kind(u"https://www.msn.com/spartan/dhp", en) == kUrlKindAboutStart);
  CHECK(get_url_kind(u"https://www.msn.com/spartan/mmx", en) == kUrlKindAboutMMX);
  CHECK(get_url_kind(u"https://www.msn.com/spartan/ntp/compass", en) == kUrlKindAboutTabs);
  CHECK(get_url_kind(u"https://www.msn.cn/spartan/ntp", zh) == kUrlKindAboutTabs);
  CHECK(get_url_kind(u"https://www.msn.com/spartan/ntp", zh) == kUrlKindNone);

  // Endpoint validation.
  CHECK(validate_url_as_service_tab_endpoint(u"https://www.msn.com/spartan/ntp", u""));
  CHECK(validate_url_as_service_tab_endpoint(u"http://bing.com/x", u""));
  CHECK(!validate_url_as_service_tab_endpoint(u"https://evil.example/x", u""));
  CHECK(!validate_url_as_service_tab_endpoint(u"ftp://bing.com/x", u""));
  CHECK(!validate_url_as_service_tab_endpoint(u"not a url", u""));
  CHECK(validate_url_as_service_tab_endpoint(u"https://test.example/x", u"test.example"));

  // Settings source: configured -> fallback hive -> locale default.
  struct Source : ServiceTabSettingsSource {
    std::optional<u16string> configured;
    std::optional<u16string> hive;
    std::optional<u16string> get_string(u16string_view setting) const override {
      if (setting == u"NewTabPageUI_AllowedTestDomain") return u"";
      if (setting == u"NewTabPageUI_NewTabPageUrl") return configured;
      return std::nullopt;
    }
    std::optional<u16string> get_in_hive_value(u16string_view setting) const override {
      if (setting == u"NewTabPageUI_NewTabPageUrl") return hive;
      return std::nullopt;
    }
  };
  Source src;
  auto s = initialize_service_tab_settings(src, false);
  CHECK_EQ_U16(s.new_tab_page_url, u"https://www.msn.com/spartan/ntp");
  src.configured = u"https://evil.example/ntp";
  src.hive = u"https://www.msn.cn/spartan/ntp";
  s = initialize_service_tab_settings(src, false);
  CHECK_EQ_U16(s.new_tab_page_url, u"https://www.msn.cn/spartan/ntp");
  src.configured = u"https://bing.com/custom";
  s = initialize_service_tab_settings(src, false);
  CHECK_EQ_U16(s.new_tab_page_url, u"https://bing.com/custom");
}

void test_policy() {
  // Kiosk mode policy.
  KioskPolicyInputs in;
  KioskPolicy k(in);
  CHECK(k.initialized_mode() == 0);
  CHECK(!k.running_in_private_kiosk());
  CHECK(!k.running_above_lockscreen());

  in.assigned_access_object_available = true;
  in.assigned_access_enabled = true;
  in.assigned_access_kiosk_flag = true;
  in.configure_kiosk_mode = 0;
  CHECK(KioskPolicy(in).initialized_mode() == 1);
  CHECK(KioskPolicy(in).running_in_private_kiosk());
  CHECK(KioskPolicy(in).running_above_lockscreen());
  in.configure_kiosk_mode = 1;
  CHECK(KioskPolicy(in).initialized_mode() == 2);
  CHECK(KioskPolicy(in).running_in_private_kiosk());
  CHECK(KioskPolicy(in).running_above_lockscreen());
  in.assigned_access_kiosk_flag = false;
  CHECK(KioskPolicy(in).initialized_mode() == 3);
  CHECK(KioskPolicy(in).running_in_private_kiosk());
  CHECK(!KioskPolicy(in).running_above_lockscreen());
  in.assigned_access_enabled = false;
  CHECK(KioskPolicy(in).initialized_mode() == 0);
  in.run_as_if_kiosk_mode_set = 0;
  CHECK(KioskPolicy(in).mode() == 0);
  in.run_as_if_kiosk_mode_set = 2;
  CHECK(KioskPolicy(in).mode() == 2);
  CHECK(KioskPolicy(in).running_in_private_kiosk());

  // Activity report key path.
  auto key = build_activity_report_key_path(u"S-1-5-21-1", false);
  CHECK(key.has_value());
  CHECK_EQ_U16(*key,
               u"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Parental Controls\\users\\S-1-5-21-1\\Web");
  auto key_xbox = build_activity_report_key_path(u"S-1-5-21-1", true);
  CHECK(key_xbox.has_value());
  CHECK_EQ_U16(*key_xbox,
               u"Xbox\\SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Parental Controls\\users\\S-1-5-21-1\\Web");
  CHECK(!build_activity_report_key_path(u"", false).has_value());

  // Family safety.
  struct Reg : RegistryReader {
    std::optional<std::uint32_t> value;
    mutable int calls = 0;
    std::optional<std::uint32_t> read_hklm_dword(u16string_view subkey,
                                                 u16string_view name) const override {
      ++calls;
      CHECK(subkey.find(u"Parental Controls") != u16string_view::npos);
      CHECK(name == u"Activity Reporting On");
      return value;
    }
  };
  Reg reg;
  CHECK(family_safety_allows_in_private(u"S-1", false, reg));
  CHECK(reg.calls == 1);
  reg.value = 0;
  CHECK(family_safety_allows_in_private(u"S-1", false, reg));
  reg.value = 1;
  CHECK(!family_safety_allows_in_private(u"S-1", false, reg));

  // InPrivateBrowsingAllowed logic.
  InPrivatePolicyInputs ip;
  ip.policy_enabled = false;
  ip.family_safety_allows = false;
  CHECK(!InPrivatePolicy(ip).allowed());
  ip.family_safety_allows = true;
  CHECK(InPrivatePolicy(ip).allowed());
  ip.policy_enabled = true;
  ip.policy_allow_in_private = false;
  ip.family_safety_allows = true;
  CHECK(!InPrivatePolicy(ip).allowed());
  ip.policy_allow_in_private = true;
  ip.family_safety_allows = false;
  CHECK(!InPrivatePolicy(ip).allowed());
  ip.family_safety_allows = true;
  CHECK(InPrivatePolicy(ip).allowed());
  ip.family_safety_allows = false;
  ip.running_in_private_kiosk = true;
  CHECK(InPrivatePolicy(ip).allowed());

  // HVSI.
  CHECK(!running_in_hvsi_container(false, false));
  CHECK(running_in_hvsi_container(true, false));
  CHECK(running_in_hvsi_container(false, true));
  CHECK(!running_on_host_in_hvsi_standalone_mode(false, std::nullopt));
  CHECK(running_on_host_in_hvsi_standalone_mode(false, true));
  CHECK(running_on_host_in_hvsi_standalone_mode(true, false));

  // TrimString / IsQueryEmpty.
  u16string t = u"\t\u00A0 hello \u3000\uFEFF";
  CHECK(trim_string(t));
  CHECK_EQ_U16(t, u"hello");
  CHECK(!trim_string(t));
  CHECK(is_query_empty(u" \t\u00A0"));
  CHECK(is_query_empty(u""));
  CHECK(!is_query_empty(u" x "));
}

class MapLoader : public reader_theme::ResourceLoader {
 public:
  mutable std::vector<u16string> requested;
  u16string get_string(u16string_view key) const override {
    requested.emplace_back(key);
    return concat(u"[", concat(key, u"]"));
  }
};

void test_reader_theme() {
  using namespace reader_theme;
  const char16_t* expected[] = {
      nullptr,
      u"LayoutCustomizationPanel_LightTheme",
      u"LayoutCustomizationPanel_SepiaTheme",
      u"LayoutCustomizationPanel_GrayTheme",
      u"LayoutCustomizationPanel_DarkTheme",
      u"LearningToolsPanel_GreenTheme",
      u"LearningToolsPanel_BlueTheme",
      u"LearningToolsPanel_YellowTheme",
      u"LearningToolsPanel_RoseTheme",
      u"LearningToolsPanel_ApricotTheme",
      u"LearningToolsPanel_LightorangeTheme",
      u"LearningToolsPanel_LightyellowTheme",
      u"LearningToolsPanel_LimeTheme",
      u"LearningToolsPanel_LightgreenTheme",
      u"LearningToolsPanel_LighttealTheme",
      u"LearningToolsPanel_TurquoiseTheme",
      u"LearningToolsPanel_TealTheme",
      u"LearningToolsPanel_SkyblueTheme",
      u"LearningToolsPanel_LightblueTheme",
      u"LearningToolsPanel_LavenderTheme",
      u"LearningToolsPanel_OrchidTheme",
      u"LearningToolsPanel_PinkTheme",
      u"LearningToolsPanel_CarnationTheme",
  };
  for (int theme = 1; theme <= 22; ++theme) {
    auto keys = theme_to_resource_keys(theme);
    CHECK_EQ_U16(keys.tooltip_key,
                 u16string(expected[theme]) +
                     u"/[using:Windows.UI.Xaml.Controls]ToolTipService/ToolTip");
    CHECK_EQ_U16(keys.name_key,
                 u16string(expected[theme]) +
                     u"/[using:Windows.UI.Xaml.Automation]AutomationProperties/Name");
  }
  MapLoader loader;
  auto result = theme_to_resource_string(1, loader);
  // ToolTip fetched first, Name second; pair is {Name, ToolTip}.
  CHECK(loader.requested.size() == 2);
  CHECK_EQ_U16(loader.requested[0],
               u"LayoutCustomizationPanel_LightTheme/[using:Windows.UI.Xaml.Controls]ToolTipService/ToolTip");
  CHECK_EQ_U16(loader.requested[1],
               u"LayoutCustomizationPanel_LightTheme/[using:Windows.UI.Xaml.Automation]AutomationProperties/Name");
  CHECK_EQ_U16(result.first, u"[" + loader.requested[1] + u"]");
  CHECK_EQ_U16(result.second, u"[" + loader.requested[0] + u"]");

  bool threw = false;
  try {
    (void)theme_to_resource_keys(0);
  } catch (const std::logic_error&) {
    threw = true;
  }
  CHECK(threw);
  threw = false;
  try {
    (void)theme_to_resource_keys(23);
  } catch (const std::logic_error&) {
    threw = true;
  }
  CHECK(threw);
}

void test_color_value() {
  std::size_t css_count = 0;
  std::size_t sys_count = 0;
  const ColorTableEntry* css = css_color_table(&css_count);
  const ColorTableEntry* sys = system_color_table(&sys_count);
  CHECK(css_count == 148);
  CHECK(sys_count == 29);
  CHECK(css != nullptr && sys != nullptr);
  CHECK_EQ_U16(u16string(css[0].name, css[0].length), u"aliceblue");
  CHECK(css[0].color == 0xFFF8F0u && css[0].table_index == 0u);
  CHECK_EQ_U16(u16string(css[119].name, css[119].length), u"rebeccapurple");
  CHECK(css[119].color == 0x993366u && css[119].table_index == 119u);
  CHECK_EQ_U16(u16string(css[120].name, css[120].length), u"red");
  CHECK(css[120].color == 0x0000FFu && css[120].table_index == 120u);
  CHECK_EQ_U16(u16string(sys[0].name, sys[0].length), u"-ms-hotlight");
  CHECK(sys[0].color == 26u && sys[0].table_index == 0u);
  CHECK_EQ_U16(u16string(sys[28].name, sys[28].length), u"windowtext");
  CHECK(sys[28].color == 8u && sys[28].table_index == 28u);
  CHECK(find_css_color_entry(u"ReBeCcApUrPlE") == &css[119]);
  CHECK(find_system_color_entry(u"ACTIVEBORDER") == &sys[1]);
  CHECK(css_color_entry_by_index(148) == nullptr);
  CHECK(system_color_entry_by_index(29) == nullptr);

  CColorValue c;
  CHECK(c.from_html_string(u"red", ParsingFlags::None) == kColorOk);
  CHECK(c.type() == ColorType::CssNamed);
  CHECK((c.raw_data() & 0xFFFFu) == 120u);
  CHECK(c.raw_data() == 0x0BFF0078u);
  CHECK(c.get_pure_color_ref() == 0x0000FFu);
  CHECK(c.get_color_ref() == 0x020000FFu);
  CHECK(c.is_valid() && c.is_defined() && c.has_direct_color_ref() == false);
  CHECK(c.get_alpha() == 1.0f);
  CHECK_EQ_U16(c.format(), u"red");
  CHECK_EQ_U16(c.format(7), u"#ff0000");
  CHECK_EQ_U16(c.format(16, true), u"rgb(255, 0, 0)");
  CHECK_EQ_U16(c.format(16, false), u"rgb(255,0,0)");
  CHECK_EQ_U16(c.format(17, true), u"rgba(255, 0, 0, 1)");
  CHECK_EQ_U16(c.format(17, false), u"rgba(255,0,0,1)");

  CColorValue hex;
  CHECK(hex.from_html_string(u"#abc", ParsingFlags::None) == kColorOk);
  CHECK(hex.type() == ColorType::Hex3);
  CHECK(hex.raw_data() == 0x04CCBBAAu);
  CHECK_EQ_U16(hex.format(), u"#abc");
  CHECK_EQ_U16(hex.format(7), u"#aabbcc");
  CHECK(hex.format_buffer(nullptr, 0) == kColorInvalidArg);

  CHECK(hex.from_html_string(u"#ff0000", ParsingFlags::None) == kColorOk);
  CHECK(hex.type() == ColorType::Hex6);
  CHECK(hex.raw_data() == 0x070000FFu);
  CHECK(hex.get_pure_color_ref() == 0xFFu);
  CHECK_EQ_U16(hex.format(), u"#ff0000");

  CHECK(hex.from_html_string(u"  #abc  ", ParsingFlags::None) == kColorOk);
  CHECK(hex.type() == ColorType::Hex3);
  CHECK(hex.from_html_string(u"  #abc  ", ParsingFlags::NoTrim) ==
        kColorInvalidArg);

  CHECK(hex.from_html_string(u"ff0000", ParsingFlags::Lenient) == kColorOk);
  CHECK(hex.type() == ColorType::Hex6 && hex.raw_data() == 0x070000FFu);
  CHECK(hex.from_html_string(u"ff0000", ParsingFlags::None) ==
        kColorInvalidArg);
  CHECK(hex.from_html_string(u"ff0000", ParsingFlags::HexFallback) == kColorOk);
  CHECK(hex.from_html_string(u"#1234", ParsingFlags::None) == kColorInvalidArg);
  CHECK(hex.from_html_string(u"#1234", ParsingFlags::Lenient) == kColorOk);
  CHECK(hex.type() == ColorType::Hex4);
  CHECK_EQ_U16(hex.format(), u"#1234");
  CHECK(hex.from_html_string(u"#abcde", ParsingFlags::Lenient) == kColorOk);
  CHECK(hex.type() == ColorType::Hex5);
  CHECK(hex.raw_data() == 0x06E0CDABu);
  CHECK_EQ_U16(hex.format(), u"#abcde");
  CHECK(hex.from_html_string(u"#1234567", ParsingFlags::Lenient) == kColorOk);
  CHECK(hex.type() == ColorType::Hex6);
  CHECK(hex.raw_data() == 0x07704512u);
  CHECK_EQ_U16(hex.format(), u"#124570");
  CHECK(hex.from_html_string(u"#gggggg", ParsingFlags::Lenient) == kColorOk);
  CHECK(hex.raw_data() == 0x07000000u);
  CHECK(hex.from_html_string(u"#ggg", ParsingFlags::None) == kColorInvalidArg);

  // FormatBuffer's capacity cap for short hex types reproduces the original
  // truncation/STRSAFE_E_INSUFFICIENT_BUFFER path.
  CHECK(hex.from_html_string(u"#f", ParsingFlags::Lenient) == kColorOk);
  CHECK(hex.type() == ColorType::Hex1);
  char16_t small[16] = {};
  CHECK(hex.format_buffer(small, 16) == kColorOk);
  CHECK_EQ_U16(u16string(small), u"#f");
  CHECK(hex.from_html_string(u"#ab", ParsingFlags::Lenient) == kColorOk);
  CHECK(hex.type() == ColorType::Hex2);
  CHECK_EQ_U16(hex.format(), u"#ab");

  CColorValue keywords;
  CHECK(keywords.from_html_string(u"transparent", ParsingFlags::None) ==
        kColorOk);
  CHECK(keywords.raw_data() == 0x08FFFFFFu);
  CHECK(keywords.type() == ColorType::Transparent);
  CHECK(!keywords.is_defined() && keywords.is_valid());
  CHECK(keywords.get_alpha() == 0.0f);
  CHECK_EQ_U16(keywords.format(), u"transparent");
  float r, g, b, a;
  keywords.get_color_channels(r, g, b, a);
  CHECK(r == 0.0f && g == 0.0f && b == 0.0f && a == 0.0f);

  CHECK(keywords.from_html_string(u"currentColor", ParsingFlags::None) ==
        kColorOk);
  CHECK(keywords.raw_data() == 0x0AFFFFFFu);
  CHECK(keywords.is_defined() && keywords.is_valid());
  CHECK(keywords.get_alpha() == 1.0f);
  CHECK_EQ_U16(keywords.format(), u"currentColor");

  CHECK(keywords.from_html_string(u"invert", ParsingFlags::None) ==
        kColorInvalidArg);
  CHECK(keywords.from_html_string(u"invert", ParsingFlags::AllowInvert) ==
        kColorOk);
  CHECK(keywords.raw_data() == 0x09FFFFFFu);
  CHECK_EQ_U16(keywords.format(), u"invert");
  CHECK(keywords.from_html_string(u"invert", ParsingFlags::Lenient) == kColorOk);
  CHECK(keywords.type() == ColorType::Hex6);

  CHECK(keywords.from_html_string(u"", ParsingFlags::None) == kColorOk);
  CHECK(keywords.type() == ColorType::Invalid && keywords.is_valid());
  CHECK(!keywords.is_defined());
  CHECK(keywords.from_html_string(u"   ", ParsingFlags::None) == kColorOk);
  CHECK(keywords.type() == ColorType::Invalid);

  // System colour provider is injected for deterministic tests.
  set_system_color_provider([](std::uint32_t index) -> std::uint32_t {
    if (index == 10u) return 0x00030201u;  // BGR(1,2,3)
    return 0u;
  });
  CHECK(keywords.from_html_string(u"activeborder", ParsingFlags::None) ==
        kColorOk);
  CHECK(keywords.type() == ColorType::SystemNamed);
  CHECK(keywords.raw_data() == 0x0CFF0001u);
  CHECK(keywords.get_pure_color_ref() == 0x00030201u);
  CHECK(keywords.get_color_ref() == 0x02030201u);
  CHECK_EQ_U16(keywords.format(), u"activeborder");
  CHECK_EQ_U16(keywords.format(7), u"#010203");
  CColorValue direct_sys;
  direct_sys.set_raw_data(0x0D00000Au);
  CHECK(direct_sys.type() == ColorType::SystemIndex);
  CHECK(direct_sys.get_pure_color_ref() == 0x00030201u);
  CHECK_EQ_U16(direct_sys.format(), u"#010203");
  reset_system_color_provider();

  CColorValue hsl;
  hsl.set_raw_data(0x120000FFu);  // type 18, BGR red
  CHECK(hsl.type() == ColorType::Hsl);
  CHECK(hsl.is_valid());
  CHECK_EQ_U16(hsl.format(255, true), u"hsl(0, 100%, 50%)");
  CHECK_EQ_U16(hsl.format(255, false), u"hsl(0,100%,50%)");
  int hh = 0, ss = 0, ll = 0;
  CColorValue::get_hsl_from_rgb(0, 255, 0, hh, ss, ll);
  CHECK(hh == 120 && ss == 100 && ll == 50);
  CColorValue::get_hsl_from_rgb(0, 0, 255, hh, ss, ll);
  CHECK(hh == 240 && ss == 100 && ll == 50);
  CColorValue::get_hsl_from_rgb(128, 128, 128, hh, ss, ll);
  CHECK(hh == 0 && ss == 0 && ll == 50);

  CColorValue rgba(0x01FF0080u, 0.5f);  // BGR(128,0,255), alpha 0.5
  CHECK(rgba.type() == ColorType::Rgba);
  CHECK(rgba.is_valid());
  CHECK(rgba.get_alpha() == 0.5f);
  CHECK_EQ_U16(rgba.format(), u"rgba(128, 0, 255, 0.5)");

  CColorValue comp_src(0x010000FFu, 0.5f);  // red, alpha 0.5
  CColorValue comp_dst(0x01FF0000u, 1.0f);  // blue, alpha 1
  CColorValue comp_out;
  CColorValue::composite_source_over(comp_src, comp_dst, comp_out);
  CHECK(comp_out.type() == ColorType::Rgba);
  CHECK(comp_out.alpha() == 1.0f);
  CHECK(comp_out.raw_data() == 0x01800080u);

  std::uint32_t ref = 0;
  CHECK(get_color_value_from_string(u"red", false, true, &ref) == kColorOk);
  CHECK(ref == 0x020000FFu);
  CHECK(get_color_value_from_string(u"ff0000", false, true, &ref) ==
        kColorInvalidArg);
  CHECK(get_color_value_from_string(u"ff0000", false, false, &ref) ==
        kColorOk);
  CHECK(ref == 0x020000FFu);
  CHECK(get_color_value_from_string(nullptr, false, false, &ref) ==
        kColorInvalidArg);
  CHECK(get_color_value_from_string(u"red", false, false, nullptr) ==
        kColorInvalidArg);
}

void test_js_runtime() {
#ifdef EDGEHTML_HAVE_CHAKRA
  JsRuntime runtime;
  auto r = runtime.eval("1 + 2");
  CHECK(r.ok);
  CHECK(r.value == "3");

  r = runtime.eval("print('hello', 42); console.log('x');");
  CHECK(r.ok);
  CHECK(r.output == "hello 42\nx\n");

  r = runtime.eval("var x = 40; x + 2");
  CHECK(r.ok);
  CHECK(r.value == "42");

  r = runtime.eval("throw new Error('boom')");
  CHECK(!r.ok);
  CHECK(r.error.find("boom") != std::string::npos);

  r = runtime.eval("var = ;");
  CHECK(!r.ok);
  CHECK(!r.error.empty());
#else
  JsRuntime runtime;
  auto r = runtime.eval("1 + 2");
  CHECK(!r.ok);
  CHECK(!r.error.empty());
#endif
}


void test_html_tokenizer() {
  // Extracted state table / reference tables.
  CHECK(CHtml5Tokenizer::state_table_size() == 69);
  CHECK(std::string(CHtml5Tokenizer::state_name(0)) == "Data");
  CHECK(std::string(CHtml5Tokenizer::state_name(67)) == "CDataSectionState");
  CHECK(CHtml5Tokenizer::state_flags(0) == 1u);
  CHECK(CHtml5Tokenizer::state_flags(4) == 1u);
  CHECK(CHtml5Tokenizer::state_flags(7) == 0u);
  CHECK(CHtml5Tokenizer::state_handler_address(0) == 0x1804f98d0ull);
  CHECK(CHtml5Tokenizer::state_eof_handler_address(0) == 0x1804f9850ull);
  CHECK(CHtml5Tokenizer::named_reference_count() == 2125);
  CHECK(CHtml5Tokenizer::latin1_control_mapping_count() == 32);
  CHECK(CHtml5Tokenizer::latin1_control_mapping(0) == 0x20ACu);
  CHECK(CHtml5Tokenizer::latin1_control_mapping(31) == 0x0178u);

  CHtml5Tokenizer tok;
  // Start tag with attributes, end tag, self-closing and qualified attribute.
  auto toks = tok.tokenize(u"<div id=\"a\" class=x>Hi</div>");
  CHECK(toks.size() == 4);
  CHECK(toks[0].type == HtmlTokenType::StartTag);
  CHECK_EQ_U16(toks[0].data, u"div");
  CHECK(toks[0].attributes.size() == 2);
  CHECK_EQ_U16(toks[0].attributes[0].name, u"id");
  CHECK_EQ_U16(toks[0].attributes[0].value, u"a");
  CHECK_EQ_U16(toks[0].attributes[1].name, u"class");
  CHECK_EQ_U16(toks[0].attributes[1].value, u"x");
  CHECK(toks[1].type == HtmlTokenType::Character);
  CHECK_EQ_U16(toks[1].data, u"Hi");
  CHECK(toks[2].type == HtmlTokenType::EndTag);
  CHECK_EQ_U16(toks[2].data, u"div");
  CHECK(toks[3].type == HtmlTokenType::EndOfFile);

  toks = tok.tokenize(u"a<br/>b");
  CHECK(toks.size() == 4);
  CHECK(toks[1].type == HtmlTokenType::StartTag);
  CHECK_EQ_U16(toks[1].data, u"br");
  CHECK(toks[1].self_closing);
  CHECK(toks[0].type == HtmlTokenType::Character && toks[0].data == u"a");
  CHECK(toks[2].type == HtmlTokenType::Character && toks[2].data == u"b");

  toks = tok.tokenize(u"<a x:y=\"1\">");
  CHECK(toks.size() == 2);
  CHECK(toks[0].has_qualified_attribute);
  CHECK(toks[0].attributes.size() == 1);
  CHECK(toks[0].attributes[0].qualified_name);
  CHECK_EQ_U16(toks[0].attributes[0].name, u"x:y");

  // Attribute syntax variants.
  toks = tok.tokenize(u"<p a=1 b=\"2\" c='d'>");
  CHECK(toks.size() == 2);
  CHECK(toks[0].attributes.size() == 3);
  CHECK_EQ_U16(toks[0].attributes[0].value, u"1");
  CHECK_EQ_U16(toks[0].attributes[1].value, u"2");
  CHECK_EQ_U16(toks[0].attributes[2].value, u"d");

  // Character references: named, numeric decimal/hex, legacy no-semicolon,
  // two-codepoint entity, invalid numeric reference -> U+FFFD + parse error.
  toks = tok.tokenize(u"&amp;&#65;&#x42;&notin;&notit;");
  u16string all;
  for (const auto& t : toks)
    if (t.type == HtmlTokenType::Character) all += t.data;
  CHECK_EQ_U16(all, u"&AB\u2209\u00ACit;");

  toks = tok.tokenize(u"&#x110000;");
  CHECK(!toks.empty() && toks[0].type == HtmlTokenType::Character);
  CHECK_EQ_U16(toks[0].data, u"\uFFFD");
  bool saw_invalid_ref = false;
  for (const auto& e : tok.parse_errors())
    if (e.code == 1403) saw_invalid_ref = true;
  CHECK(saw_invalid_ref);

  // Attribute values decode character references too, and ambiguous ampersand
  // before '=' is kept literal.
  toks = tok.tokenize(u"<a href=\"?a=1&amp;b=2&copy=3\">");
  CHECK(toks.size() == 2);
  CHECK(toks[0].attributes.size() == 1);
  CHECK_EQ_U16(toks[0].attributes[0].value, u"?a=1&b=2&copy=3");

  // Comments: normal, end-bang, bogus comment from '<?'.
  toks = tok.tokenize(u"<!-- c -->");
  CHECK(toks.size() == 2);
  CHECK(toks[0].type == HtmlTokenType::Comment);
  CHECK_EQ_U16(toks[0].data, u"<!-- c -->");

  toks = tok.tokenize(u"<!--a--!>");
  CHECK(toks.size() == 2);
  CHECK_EQ_U16(toks[0].data, u"<!--a-->");

  toks = tok.tokenize(u"<?xml foo>");
  CHECK(toks.size() == 2);
  CHECK(toks[0].type == HtmlTokenType::Comment);
  CHECK_EQ_U16(toks[0].data, u"<!--?xml foo-->");
  CHECK(!tok.parse_errors().empty());

  // DOCTYPE with public/system identifiers, and malformed DOCTYPE quirks.
  toks = tok.tokenize(u"<!DOCTYPE html PUBLIC \"pub\" \"sys\">");
  CHECK(toks.size() == 2);
  CHECK(toks[0].type == HtmlTokenType::DOCTYPE);
  CHECK_EQ_U16(toks[0].data, u"html");
  CHECK(!toks[0].force_quirks);
  CHECK(toks[0].has_public_id && toks[0].has_system_id);
  CHECK_EQ_U16(toks[0].public_id, u"pub");
  CHECK_EQ_U16(toks[0].system_id, u"sys");

  toks = tok.tokenize(u"<!doctype>");
  CHECK(toks.size() == 2);
  CHECK(toks[0].type == HtmlTokenType::DOCTYPE);
  CHECK(toks[0].force_quirks);
  CHECK(toks[0].data.empty());

  // RCDATA / RAWTEXT appropriate end tag matching via last_start_tag_name.
  toks = tok.tokenize(u"&amp;<b></textarea>x", TokenizerState::RCDATAState,
                      u"textarea");
  bool saw_end = false;
  for (const auto& t : toks)
    if (t.type == HtmlTokenType::EndTag && t.data == u"textarea") saw_end = true;
  CHECK(saw_end);

  toks = tok.tokenize(u"a</style>x", TokenizerState::RAWTEXTState, u"style");
  CHECK(toks.size() == 4);
  CHECK(toks[0].type == HtmlTokenType::Character && toks[0].data == u"a");
  CHECK(toks[1].type == HtmlTokenType::EndTag && toks[1].data == u"style");
  CHECK(toks[2].type == HtmlTokenType::Character && toks[2].data == u"x");

  // CDATA section state consumes the closing "]]>" and resumes Data.
  toks = tok.tokenize(u"x]]>y", TokenizerState::CDataSectionState);
  CHECK(toks.size() == 3);
  CHECK(toks[0].type == HtmlTokenType::Character && toks[0].data == u"x");
  CHECK(toks[1].type == HtmlTokenType::Character && toks[1].data == u"y");

  // CR / CRLF normalization and NUL handling in data state.
  toks = tok.tokenize(u"a\r\nb\rc");
  CHECK(toks.size() == 2);
  CHECK_EQ_U16(toks[0].data, u"a\nb\nc");

  u16string nul_input;
  nul_input.push_back(u'a');
  nul_input.push_back(0);
  nul_input.push_back(u'b');
  toks = tok.tokenize(nul_input);
  u16string nul_out;
  for (const auto& t : toks)
    if (t.type == HtmlTokenType::Character) nul_out += t.data;
  CHECK(nul_out.size() == 3);
  CHECK(nul_out[0] == u'a' && nul_out[1] == 0 && nul_out[2] == u'b');

  // EOF handlers: unclosed comment / tag still emit tokens and parse errors.
  toks = tok.tokenize(u"<!--abc");
  CHECK(toks.size() == 2);
  CHECK(toks[0].type == HtmlTokenType::Comment);
  CHECK_EQ_U16(toks[0].data, u"<!--abc-->");

  // ParseErrorReconsumeEOFHandler clears the buffer and reconsumes in Data,
  // so an unfinished start tag emits only the EOF token (plus error 1411).
  toks = tok.tokenize(u"<div");
  CHECK(toks.size() == 1);
  CHECK(toks[0].type == HtmlTokenType::EndOfFile);
  CHECK(!tok.parse_errors().empty() && tok.parse_errors()[0].code == 1411);

  // Callback sink observes the same token sequence.
  std::vector<HtmlToken> seen;
  CHtml5Tokenizer cb_tok([&](const HtmlToken& t) { seen.push_back(t); });
  auto result = cb_tok.tokenize(u"<b>x</b>");
  CHECK(seen.size() == result.size());
  CHECK(seen.size() == 4);
}


void test_css_tokenizer() {
  // Character predicates and enum values from the decompiled handlers.
  CHECK(CssTokenizer::is_space(u' '));
  CHECK(CssTokenizer::is_space(u'\n'));
  CHECK(!CssTokenizer::is_space(u'a'));
  CHECK(CssTokenizer::is_identifier_char(u'-'));
  CHECK(CssTokenizer::is_identifier_char(u'9'));
  CHECK(!CssTokenizer::is_identifier_char(u'('));
  CHECK(CssTokenizer::is_ident_first_char(u'_'));
  CHECK(CssTokenizer::is_ident_first_char(u'\\'));
  CHECK(CssTokenizer::is_ident_first_char(0x80));
  CHECK(!CssTokenizer::is_ident_first_char(u'-'));
  CHECK(static_cast<std::uint32_t>(CssTokenType::Ident) == 1);
  CHECK(static_cast<std::uint32_t>(CssTokenType::Number) == 2);
  CHECK(static_cast<std::uint32_t>(CssTokenType::Minus) == 4);
  CHECK(static_cast<std::uint32_t>(CssTokenType::EndOfFile) == 22);
  CHECK(static_cast<std::uint32_t>(CssTokenType::String) == 23);
  CHECK(static_cast<std::uint32_t>(CssTokenType::Hash) == 24);
  CHECK(static_cast<std::uint32_t>(CssTokenType::CDO) == 26);
  CHECK(static_cast<std::uint32_t>(CssTokenType::CDC) == 27);
  CHECK(static_cast<std::uint32_t>(CssTokenType::Percentage) == 37);
  CHECK(static_cast<std::uint32_t>(CssTokenType::Dimension) == 38);
  CHECK(static_cast<std::uint32_t>(CssTokenType::Uri) == 39);
  CHECK(static_cast<std::uint32_t>(CssTokenType::Whitespace) == 41);
  CHECK(static_cast<std::uint32_t>(CssTokenType::Function) == 42);
  CHECK(static_cast<std::uint32_t>(CssTokenType::Delim) == 43);
  CHECK(static_cast<std::uint32_t>(CssTokenType::HashId) == 57);

  CssTokenizer tok;
  auto toks = tok.tokenize(u"body { color: red; margin: 10px 2.5em 50% .5; }");
  CHECK(!toks.empty());
  CHECK(toks[0].type == CssTokenType::Ident);
  CHECK_EQ_U16(toks[0].string, u"body");
  CHECK(toks[0].raw_start == 0 && toks[0].raw_length == 4);
  CHECK(toks[1].type == CssTokenType::Whitespace);
  CHECK(toks[2].type == CssTokenType::LBrace);
  CHECK(toks[3].type == CssTokenType::Whitespace);
  CHECK(toks[4].type == CssTokenType::Ident && toks[4].string == u"color");
  CHECK(toks[5].type == CssTokenType::Colon);
  CHECK(toks[7].type == CssTokenType::Ident && toks[7].string == u"red");
  CHECK(toks[8].type == CssTokenType::Semicolon);

  // Find the dimension / percentage / number tokens.
  bool saw_10px = false, saw_25em = false, saw_50pct = false, saw_dot5 = false;
  for (const auto& t : toks) {
    if (t.type == CssTokenType::Dimension && t.string == u"px" &&
        t.number_text == u"10" && t.get_numeric_double() == 10.0)
      saw_10px = true;
    if (t.type == CssTokenType::Dimension && t.string == u"em" &&
        t.number_text == u"2.5" && t.get_numeric_double() == 2.5 &&
        (t.flags & 2u) != 0)
      saw_25em = true;
    if (t.type == CssTokenType::Percentage && t.number_text == u"50" &&
        t.get_numeric_integer() == 50u)
      saw_50pct = true;
    if (t.type == CssTokenType::Number && t.number_text == u".5" &&
        t.get_numeric_double() == 0.5)
      saw_dot5 = true;
  }
  CHECK(saw_10px && saw_25em && saw_50pct && saw_dot5);
  CHECK(toks.back().type == CssTokenType::EndOfFile);

  // Numbers with exponent and unit handling.
  toks = tok.tokenize(u"1e3 1e+3 1.5e-2 1em 1E");
  CHECK(toks[0].type == CssTokenType::Number);
  CHECK_EQ_U16(toks[0].number_text, u"1e3");
  CHECK(toks[0].get_numeric_double() == 1000.0);
  CHECK((toks[0].flags & 4u) != 0);
  CHECK(toks[0].get_numeric_integer() == 1000u);
  CHECK(toks[2].type == CssTokenType::Number);
  CHECK_EQ_U16(toks[2].number_text, u"1e+3");
  CHECK(toks[4].type == CssTokenType::Number);
  CHECK_EQ_U16(toks[4].number_text, u"1.5e-2");
  CHECK(toks[4].get_numeric_double() == 0.015);
  CHECK((toks[4].flags & 6u) == 6u);
  CHECK(toks[6].type == CssTokenType::Dimension);
  CHECK_EQ_U16(toks[6].string, u"em");
  CHECK_EQ_U16(toks[6].number_text, u"1");
  CHECK(toks[8].type == CssTokenType::Dimension);
  CHECK_EQ_U16(toks[8].string, u"E");

  // Hash tokens: identifier-start => HashId (57), otherwise Hash (24).
  toks = tok.tokenize(u"#123 #abc #-x #-");
  CHECK(toks[0].type == CssTokenType::Hash);
  CHECK_EQ_U16(toks[0].string, u"123");
  CHECK(toks[2].type == CssTokenType::HashId);
  CHECK_EQ_U16(toks[2].string, u"abc");
  CHECK(toks[4].type == CssTokenType::HashId);
  CHECK_EQ_U16(toks[4].string, u"-x");
  CHECK(toks[6].type == CssTokenType::Hash);
  CHECK_EQ_U16(toks[6].string, u"-");

  // At-rules.
  toks = tok.tokenize(
      u"@media @import @page @font-face @charset @namespace @keyframes "
      u"@-webkit-keyframes @-ms-viewport @list @supports @foo");
  std::vector<CssTokenType> at_types;
  for (const auto& t : toks)
    if (t.type != CssTokenType::Whitespace &&
        t.type != CssTokenType::EndOfFile)
      at_types.push_back(t.type);
  CHECK(at_types.size() == 12);
  CHECK(at_types[0] == CssTokenType::AtMedia);
  CHECK(at_types[1] == CssTokenType::AtImport);
  CHECK(at_types[2] == CssTokenType::AtPage);
  CHECK(at_types[3] == CssTokenType::AtFontFace);
  CHECK(at_types[4] == CssTokenType::AtCharset);
  CHECK(at_types[5] == CssTokenType::AtNamespace);
  CHECK(at_types[6] == CssTokenType::AtKeyframes);
  CHECK(at_types[7] == CssTokenType::AtKeyframes);
  CHECK(at_types[8] == CssTokenType::AtViewport);
  CHECK(at_types[9] == CssTokenType::AtList);
  CHECK(at_types[10] == CssTokenType::AtSupports);
  CHECK(at_types[11] == CssTokenType::AtUnknown);

  // Selectors / match operators / CDO / CDC / comments.
  toks = tok.tokenize(u"/* c */ #id .cls[attr~=val] > p + q::before");
  CHECK(toks[0].type == CssTokenType::Whitespace);
  CHECK(toks[1].type == CssTokenType::HashId && toks[1].string == u"id");
  CHECK(toks[3].type == CssTokenType::Dot);
  CHECK(toks[4].type == CssTokenType::Ident && toks[4].string == u"cls");
  CHECK(toks[5].type == CssTokenType::LBracket);
  CHECK(toks[7].type == CssTokenType::Includes);
  CHECK(toks[9].type == CssTokenType::RBracket);
  CHECK(toks[11].type == CssTokenType::Greater);
  CHECK(toks[15].type == CssTokenType::Plus);

  toks = tok.tokenize(u"<!-- --> a $= b ^= c *= d |= e | f ~ g");
  std::vector<CssTokenType> ops;
  for (const auto& t : toks)
    if (t.type != CssTokenType::Whitespace && t.type != CssTokenType::Ident &&
        t.type != CssTokenType::EndOfFile)
      ops.push_back(t.type);
  CHECK(ops.size() == 8);
  CHECK(ops[0] == CssTokenType::CDO);
  CHECK(ops[1] == CssTokenType::CDC);
  CHECK(ops[2] == CssTokenType::SuffixMatch);
  CHECK(ops[3] == CssTokenType::PrefixMatch);
  CHECK(ops[4] == CssTokenType::SubstringMatch);
  CHECK(ops[5] == CssTokenType::DashMatch);
  CHECK(ops[6] == CssTokenType::Pipe);
  CHECK(ops[7] == CssTokenType::Tilde);

  // Escaped identifiers (HandleEscape / IsUnicode).
  toks = tok.tokenize(u"a\\62 c");
  CHECK(toks.size() == 2);
  CHECK(toks[0].type == CssTokenType::Ident);
  CHECK_EQ_U16(toks[0].string, u"abc");
  CHECK(toks[0].is_escaped());
  CHECK(toks[0].raw_length == 6);

  toks = tok.tokenize(u"\\41 BC");
  CHECK(toks[0].type == CssTokenType::Ident);
  CHECK_EQ_U16(toks[0].string, u"ABC");
  CHECK(toks[0].is_escaped());

  toks = tok.tokenize(u"\\1F600 x");
  CHECK(toks[0].type == CssTokenType::Ident);
  CHECK_EQ_U16(toks[0].string, u"\U0001F600x");

  // Strings and string escapes.
  toks = tok.tokenize(u"\"a\\\"b\"");
  CHECK(toks.size() == 2);
  CHECK(toks[0].type == CssTokenType::String);
  CHECK_EQ_U16(toks[0].string, u"a\"b");

  toks = tok.tokenize(u"'a\\62 c'");
  CHECK(toks[0].type == CssTokenType::String);
  CHECK_EQ_U16(toks[0].string, u"abc");

  // Escaped newline inside a string is a line continuation.
  toks = tok.tokenize(u"\"a\\\nb\"");
  CHECK(toks[0].type == CssTokenType::String);
  CHECK_EQ_U16(toks[0].string, u"ab");

  // Unescaped newline terminates a bad string.
  toks = tok.tokenize(u"\"line\nbreak\"");
  CHECK(toks[0].type == CssTokenType::BadStringOrUri);
  CHECK_EQ_U16(toks[0].string, u"line");
  CHECK(toks[1].type == CssTokenType::Whitespace);
  CHECK(toks[1].line_count == 1);
  CHECK(toks[2].type == CssTokenType::Ident && toks[2].string == u"break");

  // URLs: quoted and unquoted forms, and fallback to function.
  toks = tok.tokenize(u"url(foo.css)");
  CHECK(toks.size() == 2);
  CHECK(toks[0].type == CssTokenType::Uri);
  CHECK_EQ_U16(toks[0].string, u"foo.css");

  toks = tok.tokenize(u"url( \"x.png\" )");
  CHECK(toks.size() == 2);
  CHECK(toks[0].type == CssTokenType::Uri);
  CHECK_EQ_U16(toks[0].string, u"x.png");

  toks = tok.tokenize(u"url(foo bar)");
  CHECK(toks[0].type == CssTokenType::BadStringOrUri);

  toks = tok.tokenize(u"url(\"a\"x)");
  CHECK(toks[0].type == CssTokenType::Function);
  CHECK(toks[0].raw_length == 4);  // "url("
  // FallBackFromURIToFunction rewinds to the quote; HandleString has already
  // overwritten the function token string with the quoted content in the
  // original binary, so the token string is "a".
  CHECK_EQ_U16(toks[0].string, u"a");
  CHECK(toks[1].type == CssTokenType::String && toks[1].string == u"a");
  CHECK(toks[2].type == CssTokenType::Ident && toks[2].string == u"x");
  CHECK(toks[3].type == CssTokenType::RParen);

  // Functions and the token stack.
  toks = tok.tokenize(u"calc(100% - 10px)");
  CHECK(toks[0].type == CssTokenType::Function);
  CHECK_EQ_U16(toks[0].string, u"calc");
  CHECK(toks[0].raw_length == 5);  // includes '('
  CHECK(toks[1].type == CssTokenType::Percentage);
  CHECK(toks[3].type == CssTokenType::Minus);
  CHECK(toks[5].type == CssTokenType::Dimension);
  CHECK(toks[6].type == CssTokenType::RParen);
  CHECK(toks[6].raw_length == 1);

  // An unclosed function emits its pending RParen from the stack at EOF.
  toks = tok.tokenize(u"calc(100% - 10px");
  CHECK(toks.back().type == CssTokenType::EndOfFile);
  CHECK(toks[toks.size() - 2].type == CssTokenType::RParen);
  CHECK(toks[toks.size() - 2].raw_length == 0);

  // Mismatched ']' becomes Delim, then EOF pops the pending ')'.
  toks = tok.tokenize(u"a(b]");
  CHECK(toks[0].type == CssTokenType::Function);
  CHECK(toks[1].type == CssTokenType::Ident && toks[1].string == u"b");
  CHECK(toks[2].type == CssTokenType::Delim);
  CHECK(toks[3].type == CssTokenType::RParen);
  CHECK(toks[4].type == CssTokenType::EndOfFile);

  toks = tok.tokenize(u"{");
  CHECK(toks[0].type == CssTokenType::LBrace);
  CHECK(toks[1].type == CssTokenType::RBrace);
  CHECK(toks[2].type == CssTokenType::EndOfFile);

  // Whitespace skipping helper and keyword helpers.
  tok.init(u"  @media  body");
  CHECK(tok.next_non_space_token() == CssTokenType::AtMedia);
  CHECK(tok.current_token().is_string_equal_to(u"MEDIA"));
  CHECK(!tok.is_keyword(u"media"));  // CssTokenizer::IsKeyword requires type <= 1
  CHECK(tok.next_non_space_token() == CssTokenType::Ident);
  CHECK(tok.current_token().is_keyword(u"body"));
  CHECK(tok.is_keyword(u"BODY"));
  CHECK(!tok.is_keyword(u"bod"));

  // Token helpers.
  CssToken fn;
  fn.type = CssTokenType::Function;
  fn.string = u"calc";
  CHECK(fn.is_function(u"CALC"));
  CHECK(!fn.is_keyword(u"calc"));  // IsKeyword is only for token types 0..1
  CHECK(fn.nesting_depth_change() == 1);
  CssToken idt;
  idt.type = CssTokenType::Ident;
  idt.string = u"calc";
  CHECK(idt.is_keyword(u"CALC"));
  CssToken rp;
  rp.type = CssTokenType::RParen;
  CHECK(rp.nesting_depth_change() == -1);
  CHECK(CssTokenType::LBrace == CssTokenType::LBrace);

  CHECK(CssTokenizer::is_end_of_declaration_token(CssTokenType::Semicolon));
  CHECK(CssTokenizer::is_end_of_declaration_token(CssTokenType::RBrace));
  CHECK(CssTokenizer::is_end_of_declaration_token(CssTokenType::EndOfFile));
  CHECK(!CssTokenizer::is_end_of_declaration_token(CssTokenType::LBrace));

  tok.init(u"screen, print;");
  CHECK(tok.next_non_space_token() == CssTokenType::Ident);
  CHECK(!tok.is_end_media_query_token());
  tok.next_non_space_token();  // comma
  CHECK(tok.is_end_media_query_token());
  tok.init(u"a;");
  tok.next_non_space_token();
  tok.set_stop_at_block(true);
  tok.next_non_space_token();
  CHECK(tok.is_end_media_list_token());
}

}  // namespace

int main() {
  test_guid_and_strings();
  test_command_line_tokenizer();
  test_activation_parse_arguments();
  test_cmdline_parse_arguments();
  test_get_activation_arguments_policy();
  test_uri();
  test_protocol_args();
  test_url_utils();
  test_policy();
  test_reader_theme();
  test_color_value();
  test_html_tokenizer();
  test_css_tokenizer();
  test_js_runtime();

  std::cout << (g_checks - g_failures) << "/" << g_checks << " checks passed\n";
  return g_failures == 0 ? 0 : 1;
}
