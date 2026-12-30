// SPDX-License-Identifier: MIT
//
// Unit tests for the reconstructed Edge shell subsystems. Every expectation is
// derived from the decompiled functions cited in docs/EVIDENCE.md.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <future>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <fstream>
#include <string>
#include <vector>

#include "edgehtml/activation_args.h"
#include "edgehtml/browser_tab.h"
#include "edgehtml/browser_worker.h"
#include "edgehtml/color_value.h"
#include "edgehtml/atom_table.h"
#include <cstring>
#include "edgehtml/css_parser.h"
#include "edgehtml/csp.h"
#include "edgehtml/font.h"
#include "edgehtml/layout.h"
#include "edgehtml/page.h"
#include "edgehtml/render.h"
#include "edgehtml/style.h"
#include "edgehtml/css_tokenizer.h"
#include "edgehtml/dom.h"
#include "edgehtml/detail/sandbox_wire.h"
#include "edgehtml/edgeiso_policy.h"
#include "edgehtml/form.h"
#include "edgehtml/command_line.h"
#include "edgehtml/html_parser.h"
#include "edgehtml/html_tokenizer.h"
#include "edgehtml/markup_version.h"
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

  // CreateUri preprocesses HTML URIs (PreProcessHTMLURI, 0x1800327B8):
  // leading/trailing controls and spaces are trimmed and tab/LF/CR removed.
  Uri ws(u"  \thttp://example.com/a b\r\n  ");
  CHECK_EQ_U16(ws.scheme(), u"http");
  CHECK_EQ_U16(ws.host(), u"example.com");
  CHECK_EQ_U16(ws.path(), u"/a b");
  // Bit 0x1000 disables the preprocessing.
  bool raw_threw = false;
  try {
    Uri raw(u" http://example.com ", 0x1000);
  } catch (const Uri::UriFormatError&) {
    raw_threw = true;
  }
  CHECK(raw_threw);
  // Mutually exclusive flag groups are rejected (CreateUriPriv).
  bool flags_threw = false;
  try {
    Uri bad(u"http://example.com", 0x110);
  } catch (const Uri::UriFormatError&) {
    flags_threw = true;
  }
  CHECK(flags_threw);
  Uri valid_flags(u"http://example.com", 0x3002B80);
  CHECK_EQ_U16(valid_flags.host(), u"example.com");
  // CUri::Init reports INET_E_SECURITY_PROBLEM for HTTP(S) with userinfo;
  // the URL type constraint treats it as valid. Other schemes are not.
  Uri userinfo(u"http://user:secret@example.com/path");
  CHECK_EQ_U16(userinfo.host(), u"example.com");
  CHECK(userinfo.create_uri_result() == Uri::kInetSecurityProblem);
  Uri userinfo_https(u"https://user@example.com/");
  CHECK(userinfo_https.create_uri_result() == Uri::kInetSecurityProblem);
  Uri userinfo_ftp(u"ftp://user:secret@example.com/");
  CHECK(userinfo_ftp.create_uri_result() == 0);
  Uri plain(u"https://example.com/");
  CHECK(plain.create_uri_result() == 0);
  // The legacy URL: prefix under flag 0x2000 is the second security-problem
  // branch; without the flag it is an ordinary opaque URI.
  Uri url_prefix(u"URL:http://example.com/", 0x2000);
  CHECK(url_prefix.create_uri_result() == Uri::kInetSecurityProblem);
  Uri url_prefix_no_flag(u"URL:http://example.com/");
  CHECK(url_prefix_no_flag.create_uri_result() == 0);
  Uri other_opaque(u"foo:bar", 0x2000);
  CHECK(other_opaque.create_uri_result() == 0);
  // A rejected URI carries INET_E_INVALID_URL (remapped to E_INVALIDARG).
  int rejected_code = 0;
  try {
    Uri rejected(u"not a uri");
  } catch (const Uri::UriFormatError& error) {
    rejected_code = error.create_uri_result;
  }
  CHECK(rejected_code == Uri::kInetInvalidUrl);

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


void test_css_parser() {
  // ---- Selector parsing ----
  SelectorList list;
  CHECK(parse_selector_list(
      u"div > p.note#intro[data-x^=\"foo\"]:not(.hidden)::before, a:hover",
      &list));
  CHECK(list.selectors.size() == 2);
  const ComplexSelector& first = list.selectors[0];
  CHECK(first.parts.size() == 2);
  CHECK(first.parts[0].combinator == SelectorCombinator::None);
  CHECK(first.parts[0].compound.has_type);
  CHECK_EQ_U16(first.parts[0].compound.type_name, u"div");
  CHECK(first.parts[1].combinator == SelectorCombinator::Child);
  const CompoundSelector& comp = first.parts[1].compound;
  CHECK(comp.has_type && comp.type_name == u"p");
  CHECK_EQ_U16(comp.id, u"intro");
  CHECK(comp.classes.size() == 1 && comp.classes[0] == u"note");
  CHECK(comp.attributes.size() == 1);
  CHECK_EQ_U16(comp.attributes[0].name, u"data-x");
  CHECK(comp.attributes[0].op == AttributeOperator::Prefix);
  CHECK_EQ_U16(comp.attributes[0].value, u"foo");
  CHECK(!comp.attributes[0].case_insensitive);
  CHECK(comp.pseudo_classes.size() == 1);
  CHECK(comp.pseudo_classes[0].kind == PseudoClassKind::Not);
  CHECK(comp.pseudo_classes[0].selectors &&
        comp.pseudo_classes[0].selectors->selectors.size() == 1);
  CHECK_EQ_U16(comp.pseudo_element, u"before");
  CHECK(first.has_pseudo_element());
  CHECK(first.specificity() == (Specificity{1, 3, 3}));
  CHECK_EQ_U16(first.to_string(),
               u"div > p#intro.note[data-x^=\"foo\"]:not(.hidden)::before");
  CHECK(list.selectors[1].specificity() == (Specificity{0, 1, 1}));
  CHECK(list.selectors[1].parts[0].compound.pseudo_classes[0].kind ==
        PseudoClassKind::Hover);

  // EdgeHTML attribute-value grammar (HandleAttributeSelector 0x180437890):
  // only a string or identifier, and no i/s case flag.
  SelectorList edge_attrs;
  CHECK(parse_selector_list(u"[a=b]", &edge_attrs));
  CHECK(parse_selector_list(u"[a=\"b\"]", &edge_attrs));
  // Namespace-qualified attribute selectors.
  SelectorList ns_attrs;
  CHECK(parse_selector_list(u"[xlink|href]", &ns_attrs));
  CHECK(parse_selector_list(u"[*|href]", &ns_attrs));
  CHECK(parse_selector_list(u"[|href]", &ns_attrs));
  CHECK_EQ_U16(ns_attrs.selectors[0]
                   .parts[0]
                   .compound.attributes[0]
                   .namespace_prefix,
               u"");
  CHECK(parse_selector_list(u"[xlink|href]", &ns_attrs));
  CHECK_EQ_U16(ns_attrs.selectors[0]
                   .parts[0]
                   .compound.attributes[0]
                   .namespace_prefix,
               u"xlink");
  CHECK_EQ_U16(ns_attrs.selectors[0].to_string(), u"[xlink|href]");
  CHECK(!parse_selector_list(u"[a=b i]", &edge_attrs));
  CHECK(!parse_selector_list(u"[a=b s]", &edge_attrs));
  CHECK(!parse_selector_list(u"[a=123]", &edge_attrs));
  CHECK(!parse_selector_list(u"[a=#x]", &edge_attrs));
  CHECK(!parse_selector_list(u"[a=1px]", &edge_attrs));

  // Combinators: descendant, child, adjacent and general sibling.
  ComplexSelector sel;
  CHECK(parse_complex_selector(u"ul li + li ~ span", &sel));
  CHECK(sel.parts.size() == 4);
  CHECK(sel.parts[1].combinator == SelectorCombinator::Descendant);
  CHECK(sel.parts[2].combinator == SelectorCombinator::AdjacentSibling);
  CHECK(sel.parts[3].combinator == SelectorCombinator::GeneralSibling);

  // Attribute operators and namespace prefixes.
  CHECK(parse_selector_list(u"[a][b=c][d~=e][f|=g][h^=i][j$=k][l*=m]", &list));
  CHECK(list.selectors.size() == 1);
  const auto& attrs = list.selectors[0].parts[0].compound.attributes;
  CHECK(attrs.size() == 7);
  CHECK(attrs[0].op == AttributeOperator::Exists);
  CHECK(attrs[1].op == AttributeOperator::Equals);
  CHECK(attrs[2].op == AttributeOperator::Includes);
  CHECK(attrs[3].op == AttributeOperator::DashMatch);
  CHECK(attrs[4].op == AttributeOperator::Prefix);
  CHECK(attrs[5].op == AttributeOperator::Suffix);
  CHECK(attrs[6].op == AttributeOperator::Substring);

  // A namespace prefix must be declared in the namespace context
  // (LookupNamespaceAtomAndURI returns false otherwise).
  // SVG element names are canonicalized and foreignObject is an HTML
  // integration point.
  auto svg_tags_doc = parse_html(
      u"<svg><linearGradient id=lg></linearGradient>"
      u"<foreignObject><div id=fo>x</div></foreignObject></svg>");
  Node* lg = svg_tags_doc->get_element_by_id(u"lg");
  CHECK(lg != nullptr && lg->tag_name == u"linearGradient");
  CHECK(lg->ns == Namespace::SVG);
  CHECK(svg_tags_doc->query_selector(u"linearGradient") == lg);
  CHECK(svg_tags_doc->query_selector(u"lineargradient") == nullptr);
  Node* fo = svg_tags_doc->get_element_by_id(u"fo");
  CHECK(fo != nullptr && fo->ns == Namespace::HTML && fo->tag_name == u"div");
  Node* fo_parent = fo->parent();
  CHECK(fo_parent != nullptr && fo_parent->tag_name == u"foreignObject" &&
        fo_parent->ns == Namespace::SVG);
  // MathML integration points: mtext/mi/... accept HTML children except
  // mglyph/malignmark, and annotation-xml depends on its encoding.
  auto math_ip_doc = parse_html(
      u"<math><mtext><div id=md></div></mtext>"
      u"<mi><mglyph id=mg /></mi>"
      u"<annotation-xml encoding='text/html'><div id=ad></div></annotation-xml>"
      u"<annotation-xml encoding='application/xml'><div id=bd></div>"
      u"</annotation-xml></math>");
  CHECK(math_ip_doc->get_element_by_id(u"md")->ns == Namespace::HTML);
  CHECK(math_ip_doc->get_element_by_id(u"mg")->ns == Namespace::MathML);
  CHECK(math_ip_doc->get_element_by_id(u"ad")->ns == Namespace::HTML);
  CHECK(math_ip_doc->get_element_by_id(u"bd")->ns == Namespace::MathML);
  // CloseHeader for </head> in body (0x18018D1D0): pops until head or
  // h2..h6 has been popped, which in body collapses the stack to the root.
  {
    auto head_doc = parse_html(u"<html><body><p id=a>x</head><p id=b>y");
    Node* b = head_doc->get_element_by_id(u"b");
    CHECK(b != nullptr && b->parent() != nullptr &&
          b->parent()->tag_name == u"html");
  }
  // VerifySelector (0x18051C1E0) rejects more than 64 parts per selector.
  {
    u16string selector64 = u"div";
    u16string selector65 = u"div";
    for (int i = 0; i < 63; ++i) selector64 += u" div";
    for (int i = 0; i < 64; ++i) selector65 += u" div";
    SelectorList many;
    CHECK(parse_selector_list(selector64, &many));
    CHECK(many.selectors.size() == 1 && many.selectors[0].parts.size() == 64);
    CHECK(!parse_selector_list(selector65, &many));
  }
  // :-xpath-any() is gated by the legacy XPath flag
  // (HandleXPathAnySelectorPart 0x180843CDC) and takes a comma-separated list
  // of simple selectors.
  {
    SelectorParseOptions xpath_options;
    SelectorList any_list;
    CHECK(!parse_selector_list(u":-xpath-any(div)", &any_list));
    xpath_options.legacy_xpath_any = true;
    CHECK(parse_selector_list(u":-xpath-any(div, .x)", &any_list, nullptr,
                              xpath_options));
    CHECK(any_list.selectors.size() == 1 &&
          any_list.selectors[0].parts[0].compound.pseudo_classes.size() == 1);
    CHECK(parse_selector_list(u":-xpath-any()", &any_list, nullptr,
                              xpath_options));
    CHECK(!parse_selector_list(u":-xpath-any(div > p)", &any_list, nullptr,
                               xpath_options));
    // A trailing comma is accepted (the loop skips it and sees ')').
    CHECK(parse_selector_list(u":-xpath-any(div,)", &any_list, nullptr,
                              xpath_options));
    auto any_doc = parse_html(u"<div id=d></div><p id=p class=x></p>");
    SelectorList any_sel;
    CHECK(parse_selector_list(u":-xpath-any(div, .x)", &any_sel, nullptr,
                              xpath_options));
    CHECK(matches_selector_list(any_sel, *any_doc->get_element_by_id(u"d")));
    CHECK(matches_selector_list(any_sel, *any_doc->get_element_by_id(u"p")));
    CHECK(!matches_selector_list(any_sel, *any_doc->query_selector(u"html")));
    CHECK(parse_selector_list(u":-xpath-any()", &any_sel, nullptr,
                              xpath_options) &&
          !matches_selector_list(any_sel, *any_doc->get_element_by_id(u"d")));
  }
  NamespaceContext svg_ns;
  svg_ns.prefixes.emplace_back(u"svg", u"http://www.w3.org/2000/svg");
  CHECK(!parse_complex_selector(u"svg|rect", &sel));
  CHECK(parse_complex_selector(u"svg|rect", &sel, &svg_ns));
  CHECK(sel.parts[0].compound.has_type &&
        sel.parts[0].compound.type_name == u"rect");
  CHECK(sel.parts[0].compound.namespace_kind == 3);
  CHECK_EQ_U16(sel.parts[0].compound.namespace_uri,
               u"http://www.w3.org/2000/svg");
  CHECK(parse_complex_selector(u"*|*", &sel));
  CHECK(!sel.parts[0].compound.has_type);
  CHECK(parse_complex_selector(u"*", &sel));

  // Pseudo-classes and pseudo-elements.
  CHECK(parse_selector_list(
      u"p:first-child:last-of-type:nth-child(2n+1):not(.a)",
      &list));
  const auto& pcs = list.selectors[0].parts[0].compound.pseudo_classes;
  CHECK(pcs.size() == 4);
  CHECK(pcs[0].kind == PseudoClassKind::FirstChild);
  CHECK(pcs[1].kind == PseudoClassKind::LastOfType);
  CHECK(pcs[2].kind == PseudoClassKind::NthChild && pcs[2].nth_a == 2 &&
        pcs[2].nth_b == 1);
  CHECK(pcs[3].kind == PseudoClassKind::Not && pcs[3].selectors &&
        pcs[3].selectors->selectors.size() == 1);
  CHECK(list.selectors[0].specificity() == (Specificity{0, 4, 1}));

  CHECK(parse_selector_list(u"p:before, q::after", &list));
  // After a pseudo-element only :hover, :active and :checked are allowed
  // (HandleSimpleSelectorSequenceAfterPseudoElement 0x1804E05B0).
  SelectorList pe_seq;
  CHECK(parse_selector_list(u"a::before:hover", &pe_seq));
  CHECK(parse_selector_list(u"a:before:checked", &pe_seq));
  CHECK(!parse_selector_list(u"a::before:focus", &pe_seq));
  CHECK(!parse_selector_list(u"a::before::after", &pe_seq));
  CHECK_EQ_U16(list.selectors[0].parts[0].compound.pseudo_element, u"before");
  CHECK_EQ_U16(list.selectors[1].parts[0].compound.pseudo_element, u"after");

  // Invalid selectors are rejected.
  CHECK(!parse_selector_list(u"", &list));
  CHECK(!parse_selector_list(u"div >", &list));
  CHECK(!parse_selector_list(u"div,", &list));
  CHECK(!parse_selector_list(u".", &list));
  CHECK(!parse_selector_list(u"div::", &list));
  CHECK(!parse_selector_list(u"a:nth-child(foo)", &list));
  // EdgeHTML 1809 does not recognize these pseudo-classes at all.
  // AddPseudoFromPartMap (off_1812B1760, 63 entries) is the exact set of
  // accepted ident pseudos, and "::" requires a pseudo-element entry.
  CHECK(parse_selector_list(u"a:hover", &list));
  CHECK(parse_selector_list(u"a:indeterminate", &list));
  CHECK(parse_selector_list(u"a:in-range", &list));
  CHECK(parse_selector_list(u"a:-ms-keyboard-active", &list));
  CHECK(parse_selector_list(u"a:selection", &list));
  CHECK_EQ_U16(list.selectors[0].parts[0].compound.pseudo_element, u"selection");
  CHECK(parse_selector_list(u"a:-ms-input-placeholder", &list));
  CHECK_EQ_U16(list.selectors[0].parts[0].compound.pseudo_element,
               u"-ms-input-placeholder");
  CHECK(parse_selector_list(u"a:-webkit-meter-bar", &list));
  CHECK(parse_selector_list(u"a:first-child", &list));
  CHECK(!parse_selector_list(u"a:foo", &list));
  CHECK(!parse_selector_list(u"a::foo", &list));
  CHECK(!parse_selector_list(u"a:foo(bar)", &list));
  CHECK(!parse_selector_list(u"a::hover", &list));
  CHECK(!parse_selector_list(u"a::nth-child(2n)", &list));
  // Function-form pseudos: only lang/-ms-lang, not and the nth-* family.
  CHECK(parse_selector_list(u"a:nth-child(2n)", &list));
  CHECK(parse_selector_list(u"a:nth-last-of-type(2n)", &list));
  CHECK(!parse_selector_list(u"a:nth-child", &list));
  CHECK(!parse_selector_list(u"a:lang", &list));
  CHECK(!parse_selector_list(u"a:target-within", &list));
  CHECK(!parse_selector_list(u":is(a)", &list));
  CHECK(!parse_selector_list(u":where(a)", &list));
  CHECK(!parse_selector_list(u":has(a)", &list));
  CHECK(!parse_selector_list(u"a:focus-within", &list));
  // EdgeHTML rejects whitespace before 'n' and leading whitespace.
  CHECK(parse_selector_list(u"a:nth-child(2n+1)", &list));
  CHECK(!parse_selector_list(u"a:nth-child(2 n)", &list));
  CHECK(!parse_selector_list(u"a:nth-child( 2n)", &list));
  CHECK(parse_selector_list(u"a:nth-child(odd )", &list));
  // :not() takes one simple selector in EdgeHTML (HandlePseudoSelector).
  CHECK(parse_selector_list(u":not(.a)", &list));
  CHECK(!parse_selector_list(u":not(a, b)", &list));
  CHECK(!parse_selector_list(u":not(a b)", &list));

  // nth expressions.
  int a = 0, b = 0;
  CHECK(parse_nth_expression(u"odd", &a, &b) && a == 2 && b == 1);
  CHECK(parse_nth_expression(u"EVEN", &a, &b) && a == 2 && b == 0);
  CHECK(parse_nth_expression(u"2n+1", &a, &b) && a == 2 && b == 1);
  CHECK(parse_nth_expression(u"3", &a, &b) && a == 0 && b == 3);
  CHECK(parse_nth_expression(u"-n+3", &a, &b) && a == -1 && b == 3);
  CHECK(parse_nth_expression(u"n", &a, &b) && a == 1 && b == 0);
  // EdgeHTML normalizes a negative offset for a > 0 (LoadParam tail).
  CHECK(parse_nth_expression(u"2n - 1", &a, &b) && a == 2 && b == 1);
  CHECK(parse_nth_expression(u"+3n+2", &a, &b) && a == 3 && b == 2);
  CHECK(!parse_nth_expression(u"abc", &a, &b));
  CHECK(!parse_nth_expression(u"2n+", &a, &b));
  CHECK(!parse_nth_expression(u"", &a, &b));
  // LoadParam divergences: whitespace is only legal after 'n'.
  CHECK(!parse_nth_expression(u"2 n", &a, &b));
  CHECK(!parse_nth_expression(u"+ 2n", &a, &b));
  CHECK(!parse_nth_expression(u" 2n", &a, &b));
  CHECK(!parse_nth_expression(u"5 ", &a, &b));
  CHECK(!parse_nth_expression(u"odd ", &a, &b));
  CHECK(parse_nth_expression(u"2n+ 1", &a, &b) && a == 2 && b == 1);
  // Out-of-range integers clamp instead of failing.
  CHECK(parse_nth_expression(u"2147483648", &a, &b) && a == 0 &&
        b == 2147483647);
  CHECK(parse_nth_expression(u"-2147483649", &a, &b) && a == 0 &&
        b == (-2147483647 - 1));

  CHECK(is_nth_match(2, 1, 1));
  CHECK(!is_nth_match(2, 1, 2));
  CHECK(is_nth_match(2, 1, 3));
  CHECK(is_nth_match(-1, 3, 1));
  CHECK(is_nth_match(-1, 3, 3));
  CHECK(!is_nth_match(-1, 3, 4));
  CHECK(is_nth_match(0, 2, 2));
  CHECK(!is_nth_match(0, 2, 1));

  // ---- Declaration parsing ----
  auto decls = parse_declarations(
      u"COLOR: red; margin: 0 auto !important; --x: 1; bad; "
      u"width: calc(100% - 10px); background: url(a.png) no-repeat;");
  CHECK(decls.size() == 5);
  CHECK_EQ_U16(decls[0].property, u"color");
  CHECK_EQ_U16(css_tokens_text(decls[0].value, 0, decls[0].value.size()),
               u"red");
  CHECK(!decls[0].important);
  CHECK_EQ_U16(decls[1].property, u"margin");
  CHECK_EQ_U16(css_tokens_text(decls[1].value, 0, decls[1].value.size()),
               u"0 auto");
  CHECK(decls[1].important);
  CHECK_EQ_U16(decls[2].property, u"--x");
  CHECK_EQ_U16(decls[3].property, u"width");
  CHECK_EQ_U16(css_tokens_text(decls[3].value, 0, decls[3].value.size()),
               u"calc(100% - 10px)");
  CHECK_EQ_U16(decls[4].property, u"background");
  CHECK_EQ_U16(css_tokens_text(decls[4].value, 0, decls[4].value.size()),
               u"url(a.png) no-repeat");

  // EdgeHTML declaration quirks: ParseOneDeclaration (0x18036D7A0) needs a
  // single identifier property token; ParseOneValueCore (0x18036E0F0) stops
  // at the first Bang and discards the declaration unless it is exactly a
  // trailing !important.
  CHECK(parse_declarations(u"co lor: red").empty());
  CHECK(parse_declarations(u"color : red").size() == 1);
  CHECK(parse_declarations(u"color: red !important x").empty());
  CHECK(parse_declarations(u"color: red !foo").empty());
  CHECK(parse_declarations(u"color: rgb(1 ! 2)").empty());
  auto bang_ok = parse_declarations(u"color: red!important");
  CHECK(bang_ok.size() == 1 && bang_ok[0].important);
  auto bang_spaced = parse_declarations(u"color: red ! important");
  CHECK(bang_spaced.size() == 1 && bang_spaced[0].important);

  // @keyframes selector lists, ported from ParseKeyframeSelector
  // (0x18041BDD0): from/to are case-insensitive, percentages divide by 100,
  // a minus applies to the next value, commas must separate values.
  CssStylesheet kf = parse_stylesheet(
      u"@keyframes fade { from { opacity: 0 } 50%, TO { opacity: .5 } "
      u"-10% { opacity: 1 } }");
  CHECK(kf.at_rules.size() == 1);
  CHECK(kf.at_rules[0].keyframes.size() == 3);
  CHECK(kf.at_rules[0].keyframes[0].selectors.size() == 1 &&
        kf.at_rules[0].keyframes[0].selectors[0] == 0.0f);
  CHECK(kf.at_rules[0].keyframes[1].selectors.size() == 2 &&
        kf.at_rules[0].keyframes[1].selectors[0] > 0.499f &&
        kf.at_rules[0].keyframes[1].selectors[0] < 0.501f &&
        kf.at_rules[0].keyframes[1].selectors[1] == 1.0f);
  CHECK(kf.at_rules[0].keyframes[2].selectors.size() == 1 &&
        kf.at_rules[0].keyframes[2].selectors[0] < -0.099f &&
        kf.at_rules[0].keyframes[2].selectors[0] > -0.101f);
  CHECK(kf.at_rules[0].keyframes[0].declarations.size() == 1);
  // Rejected lists: trailing comma, plain number, unknown keyword.
  CssStylesheet kf_bad = parse_stylesheet(
      u"@keyframes x { from, { } 50 { } nope { } }");
  CHECK(kf_bad.at_rules.size() == 1);
  CHECK(kf_bad.at_rules[0].keyframes.empty());

  // ---- Stylesheet / at-rules ----
  CssStylesheet sheet = parse_stylesheet(
      u"body { color: red; } .bad > { color: blue; } "
      u"@media screen and (min-width: 600px) { body { font-size: 16px; } } "
      u"@import url(foo.css); "
      u"@font-face { font-family: X; src: url(x.woff); } "
      u"@supports (display: flex) { .a { display: flex; } }");
  CHECK(sheet.rules.size() == 1);
  CHECK(sheet.rules[0].selectors.selectors.size() == 1);
  CHECK(sheet.rules[0].declarations.size() == 1);
  CHECK(sheet.at_rules.size() == 4);
  CHECK_EQ_U16(sheet.at_rules[0].name, u"media");
  CHECK_EQ_U16(css_tokens_text(sheet.at_rules[0].prelude, 0,
                               sheet.at_rules[0].prelude.size()),
               u"screen and (min-width: 600px)");
  CHECK(sheet.at_rules[0].rules.size() == 1);
  CHECK_EQ_U16(sheet.at_rules[0].rules[0].declarations[0].property,
               u"font-size");
  CHECK_EQ_U16(sheet.at_rules[1].name, u"import");
  CHECK(!sheet.at_rules[1].has_block);
  CHECK_EQ_U16(sheet.at_rules[2].name, u"font-face");
  CHECK(sheet.at_rules[2].declarations.size() == 2);
  CHECK_EQ_U16(sheet.at_rules[3].name, u"supports");
  CHECK(sheet.at_rules[3].rules.size() == 1);

  // ---- Media / supports queries ----
  auto prelude_of = [](const CssAtRule& at) { return at.prelude; };
  MediaContext ctx;
  ctx.width = 1024;
  ctx.height = 768;
  CHECK(media_query_matches(prelude_of(sheet.at_rules[0]), ctx));
  MediaContext small;
  small.width = 500;
  small.height = 800;
  CHECK(!media_query_matches(prelude_of(sheet.at_rules[0]), small));
  CssTokenizer mt;
  auto mq = [&](u16string_view text, const MediaContext& c) {
    return media_query_matches(mt.tokenize(text), c);
  };
  CHECK(mq(u"screen", ctx));
  CHECK(!mq(u"print", ctx));
  CHECK(mq(u"print", MediaContext{1024, 768, true}));
  CHECK(mq(u"not print", ctx));
  CHECK(mq(u"print, screen", ctx));
  CHECK(mq(u"(max-width: 500px)", small));
  CHECK(!mq(u"(max-width: 500px)", ctx));
  CHECK(mq(u"(min-height: 700px) and (max-height: 800px)", ctx));
  CHECK(mq(u"(orientation: portrait)", small));
  CHECK(!mq(u"(orientation: portrait)", ctx));
  CHECK(mq(u"only screen and (min-width: 600px)", ctx));
  CHECK(!mq(u"tv", ctx));

  CHECK(supports_query_matches(mt.tokenize(u"(display: flex)")));
  CHECK(!supports_query_matches(
      mt.tokenize(u"(display: flex) and (not-a-prop: 1)")));
  CHECK(supports_query_matches(
      mt.tokenize(u"(display: grid) or (not-a-prop: 1)")));
  CHECK(supports_query_matches(mt.tokenize(u"not (not-a-prop: 1)")));
  CHECK(!supports_query_matches(mt.tokenize(u"(not-a-prop: 1)")));

  // ---- Selector matching on a DOM tree ----
  auto doc = Node::make_document();
  auto html = Node::make_element(u"html");
  auto body = Node::make_element(u"body");
  auto div = Node::make_element(u"div");
  div->set_attribute(u"id", u"main");
  div->set_attribute(u"class", u"container wide");
  auto p1 = Node::make_element(u"p");
  p1->set_attribute(u"class", u"first");
  p1->append_child(Node::make_text(u"a"));
  auto p2 = Node::make_element(u"p");
  p2->append_child(Node::make_text(u"b"));
  auto span = Node::make_element(u"span");
  auto link = Node::make_element(u"a");
  link->set_attribute(u"href", u"https://example.com/x.png");
  link->set_attribute(u"lang", u"en-US");
  link->set_attribute(u"data", u"foo bar");
  Node* html_p = doc->append_child(std::move(html));
  Node* body_p = html_p->append_child(std::move(body));
  Node* div_p = body_p->append_child(std::move(div));
  Node* p1_p = div_p->append_child(std::move(p1));
  Node* p2_p = div_p->append_child(std::move(p2));
  Node* span_p = div_p->append_child(std::move(span));
  Node* link_p = div_p->append_child(std::move(link));

  auto matches = [&](u16string_view text, Node* el) {
    SelectorList sl;
    if (!parse_selector_list(text, &sl)) return false;
    return matches_selector_list(sl, *el);
  };
  auto matches_ns = [&](u16string_view text, Node* el,
                        const NamespaceContext& ns) {
    SelectorList sl;
    if (!parse_selector_list(text, &sl, &ns)) return false;
    return matches_selector_list(sl, *el);
  };
  CHECK(matches(u"html", html_p));
  CHECK(matches(u":root", html_p));
  CHECK(!matches(u":root", body_p));
  CHECK(matches(u"html:root > body", body_p));
  CHECK(matches(u"div > p", p1_p));
  CHECK(matches(u"div p", p2_p));
  CHECK(!matches(u"div > span + p", p1_p));
  CHECK(matches(u"p:first-child", p1_p));
  CHECK(!matches(u"p:first-child", p2_p));
  CHECK(matches(u"p:nth-child(2)", p2_p));
  CHECK(matches(u"p:nth-child(odd)", p1_p));
  CHECK(!matches(u"p:nth-child(odd)", p2_p));
  CHECK(matches(u"span:nth-last-child(2)", span_p));
  CHECK(matches(u"p + p", p2_p));
  CHECK(matches(u"p ~ span", span_p));
  CHECK(matches(u"p ~ a", link_p));
  CHECK(!matches(u"span + p", p2_p));
  CHECK(matches(u"#main", div_p));
  CHECK(matches(u".container.wide", div_p));
  CHECK(matches(u"body :not(.first)", p2_p));
  CHECK(!matches(u"body :not(.first)", p1_p));
  CHECK(matches(u"a:not(div)", link_p));
  CHECK(matches(u"div#main", div_p));
  CHECK(matches(u"p:first-of-type", p1_p));
  CHECK(matches(u"p:last-of-type", p2_p));
  CHECK(!matches(u"p:only-of-type", p1_p));
  CHECK(matches(u"span:empty", span_p));
  CHECK(!matches(u"p:empty", p2_p));
  CHECK(matches(u"a:link", link_p));
  CHECK(!matches(u"a:visited", link_p));
  CHECK(matches(u"a[href^=\"https\"]", link_p));
  CHECK(matches(u"a[href$=\".png\"]", link_p));
  CHECK(matches(u"a[href*=\"example\"]", link_p));
  CHECK(matches(u"a[lang|=en]", link_p));
  CHECK(matches(u"a[data~=bar]", link_p));
  CHECK(matches(u"a[data=\"foo bar\"]", link_p));
  // EdgeHTML 1809 has no Selectors 4 case flag, so "i" makes it invalid.
  CHECK(!matches(u"a[data=\"FOO BAR\" i]", link_p));
  CHECK(!matches(u"a[data=\"FOO BAR\"]", link_p));
  CHECK(matches(u"a[DATA]", link_p));
  // Namespace-qualified attribute selectors.
  auto ns_doc = parse_html(u"<a id=lnk href='/x' xlink:href='/y'></a>");
  Node* ns_a = ns_doc->get_element_by_id(u"lnk");
  CHECK(ns_a != nullptr);
  CHECK(matches(u"a[href]", ns_a));
  CHECK(matches(u"a[*|href]", ns_a));
  CHECK(matches(u"a[|href]", ns_a));
  CHECK(matches(u"a[xlink|href]", ns_a));
  CHECK(matches(u"a[xlink|href='/y']", ns_a));
  CHECK(!matches(u"a[other|href]", ns_a));
  // Namespace prefixes are case-sensitive (atom-table lookup).
  CHECK(!matches(u"a[XLINK|href]", ns_a));
  // Foreign attributes carry their namespace URI, and [ns|attr] resolves the
  // prefix through @namespace to compare against it.
  auto foreign_doc = parse_html(
      u"<svg><a id=fa xlink:href='/y' xml:lang='en'></a></svg>");
  Node* fa = foreign_doc->get_element_by_id(u"fa");
  CHECK(fa != nullptr);
  const DomAttribute* xlink_attr = nullptr;
  for (const DomAttribute& da : fa->attributes) {
    if (da.name == u"xlink:href") xlink_attr = &da;
  }
  CHECK(xlink_attr != nullptr &&
        xlink_attr->namespace_uri == u"http://www.w3.org/1999/xlink");
  // getAttributeNS (ie9_getAttributeNodeNSInternal 0x1800D96B8): namespace
  // URI plus local name; the empty URI selects unprefixed attributes.
  CHECK(fa->get_attribute_ns(u"http://www.w3.org/1999/xlink", u"href") !=
        nullptr);
  CHECK(*fa->get_attribute_ns(u"http://www.w3.org/1999/xlink", u"href") ==
        u"/y");
  CHECK(fa->get_attribute_ns(u"", u"href") == nullptr);
  CHECK(fa->has_attribute_ns(u"http://www.w3.org/XML/1998/namespace",
                            u"lang"));
  CHECK(!fa->has_attribute_ns(u"", u"lang"));
  // A colon in an HTML attribute name is not a namespace.
  CHECK(ns_a->get_attribute_ns(u"", u"href") != nullptr);
  CHECK(ns_a->get_attribute_ns(u"http://www.w3.org/1999/xlink", u"href") ==
        nullptr);
  // HTML local names are lowercased before the comparison.
  auto case_doc = parse_html(u"<div id=cd DATA-X=1></div>");
  Node* cd = case_doc->get_element_by_id(u"cd");
  CHECK(cd != nullptr && cd->get_attribute_ns(u"", u"DATA-X") != nullptr &&
        *cd->get_attribute_ns(u"", u"DATA-X") == u"1");
  // setAttributeNS / removeAttributeNS (0x1800487C4 / 0x180047268): keyed by
  // (namespace URI, local name), with a prefix carried in the qualified name.
  auto ns_mut = parse_html(u"<svg><a id=nm></a></svg>");
  Node* nm = ns_mut->get_element_by_id(u"nm");
  CHECK(nm != nullptr);
  const u16string xlink_uri = u"http://www.w3.org/1999/xlink";
  CHECK(nm->set_attribute_ns(xlink_uri, u"xlink:href", u"/1"));
  CHECK(nm->get_attribute(u"xlink:href") != nullptr &&
        *nm->get_attribute(u"xlink:href") == u"/1");
  CHECK(nm->get_attribute_ns(xlink_uri, u"href") != nullptr &&
        *nm->get_attribute_ns(xlink_uri, u"href") == u"/1");
  // Setting the same (namespace, local) updates in place.
  CHECK(nm->set_attribute_ns(xlink_uri, u"xlink:href", u"/2"));
  CHECK(*nm->get_attribute_ns(xlink_uri, u"href") == u"/2");
  CHECK(nm->set_attribute_ns(xlink_uri, u"xlink:title", u"t"));
  CHECK(nm->get_attribute_ns(xlink_uri, u"href") != nullptr);
  CHECK(nm->remove_attribute_ns(xlink_uri, u"href"));
  CHECK(nm->get_attribute_ns(xlink_uri, u"href") == nullptr);
  CHECK(!nm->remove_attribute_ns(xlink_uri, u"href"));
  // The empty namespace is a valid key.
  CHECK(nm->set_attribute_ns(u"", u"href", u"/3"));
  CHECK(nm->get_attribute_ns(u"", u"href") != nullptr);
  // A prefix without a namespace is rejected.
  CHECK(!nm->set_attribute_ns(u"", u"xlink:href", u"/4"));
  // Attribute-name case: case-sensitive for SVG (IsCaseSensitiveForAttributes
  // in CAttributeSelectorPart::Match 0x18033CBF0), folded for HTML.
  auto svg_case_doc = parse_html(u"<svg viewBox='0 0 1 1'></svg>");
  Node* svg_case = svg_case_doc->query_selector(u"svg");
  CHECK(svg_case != nullptr);
  CHECK(matches(u"svg[viewBox]", svg_case));
  CHECK(!matches(u"svg[viewbox]", svg_case));
  // Type selectors are case-sensitive for foreign elements, folded for HTML.
  CHECK(!matches(u"SVG", svg_case));
  CHECK(matches(u"svg", svg_case));
  Node* html_case = html_p;
  CHECK(matches(u"DIV", html_case) == matches(u"div", html_case));
  SelectorList case_list;
  CHECK(parse_selector_list(u"[viewBox]", &case_list));
  CHECK_EQ_U16(case_list.to_string(), u"[viewBox]");
  NamespaceContext xlink_ns;
  xlink_ns.prefixes.emplace_back(u"xlink", u"http://www.w3.org/1999/xlink");
  xlink_ns.prefixes.emplace_back(u"xml", u"http://www.w3.org/XML/1998/namespace");
  CHECK(matches_ns(u"a[xlink|href]", fa, xlink_ns));
  CHECK(matches_ns(u"a[xml|lang]", fa, xlink_ns));
  NamespaceContext wrong_ns;
  wrong_ns.prefixes.emplace_back(u"xlink", u"http://example.com/other");
  CHECK(!matches_ns(u"a[xlink|href]", fa, wrong_ns));
  // Without a context the prefix is still compared literally.
  CHECK(matches(u"a[xlink|href]", fa));
  CHECK(matches(u"a:lang(en)", link_p));
  CHECK(matches(u"a:-ms-lang(en)", link_p));
  CHECK(!matches(u"a:-ms-lang(fr)", link_p));
  CHECK(!matches(u"a:lang(fr)", link_p));
  // EdgeHTML keeps a comma-separated :lang() range list, and rejects a
  // duplicate :lang() in one compound selector (HandleLangPseudoSelector).
  CHECK(matches(u"a:lang(fr, en)", link_p));
  CHECK(!matches(u"a:lang(fr, de)", link_p));
  // :read-write / :read-only (MatchReadWriteOrReadOnlySelector 0x18084E30C):
  // an input that is not read-only eligible (e.g. checkbox) matches neither.
  auto rw_doc = parse_html(
      u"<input id=rw1><input id=rw2 readonly><input id=rw3 type=checkbox>"
      u"<textarea id=rw4 readonly></textarea>"
      u"<div id=rw5 contenteditable=true></div><div id=rw6></div>"
      u"<input id=rw7 type=password><input id=rw8 type=hidden>"
      u"<input id=rw9 type=date><input id=rw10 disabled>");
  Node* rw1 = rw_doc->get_element_by_id(u"rw1");
  Node* rw2 = rw_doc->get_element_by_id(u"rw2");
  Node* rw3 = rw_doc->get_element_by_id(u"rw3");
  Node* rw4 = rw_doc->get_element_by_id(u"rw4");
  Node* rw5 = rw_doc->get_element_by_id(u"rw5");
  Node* rw6 = rw_doc->get_element_by_id(u"rw6");
  CHECK(matches(u":read-write", rw1));
  CHECK(matches(u":read-only", rw2));
  CHECK(!matches(u":read-write", rw2));
  CHECK(!matches(u":read-write", rw3));
  CHECK(!matches(u":read-only", rw3));
  CHECK(matches(u":read-only", rw4));
  CHECK(matches(u":read-write", rw5));
  CHECK(matches(u":read-only", rw6));
  // IsReadOnlyEligible (0x180087554): IsTextAndNotHiddenInternal (mask
  // 0x1F1040) admits password/text/url/email/number/tel/search, and
  // IsDateTimeControl admits the date-time types.
  CHECK(matches(u":read-write", rw_doc->get_element_by_id(u"rw7")));
  CHECK(!matches(u":read-write", rw_doc->get_element_by_id(u"rw8")));
  CHECK(!matches(u":read-only", rw_doc->get_element_by_id(u"rw8")));
  CHECK(matches(u":read-write", rw_doc->get_element_by_id(u"rw9")));
  CHECK(!matches(u":read-write", rw_doc->get_element_by_id(u"rw10")));
  // A disabled control of an eligible type is not writable, so :read-only.
  CHECK(matches(u":read-only", rw_doc->get_element_by_id(u"rw10")));
  // contenteditable is inherited from ancestors
  // (ContentEditabilityFromAttribute 0x180476AD4).
  auto ce_doc = parse_html(
      u"<div contenteditable=true><span id=ce1></span></div>"
      u"<div contenteditable=false><span id=ce2></span></div>"
      u"<div contenteditable=true>"
      u"<span id=ce3 contenteditable=false></span></div>");
  Node* ce1 = ce_doc->get_element_by_id(u"ce1");
  Node* ce2 = ce_doc->get_element_by_id(u"ce2");
  Node* ce3 = ce_doc->get_element_by_id(u"ce3");
  CHECK(matches(u":read-write", ce1));
  CHECK(matches(u":read-only", ce2));
  CHECK(matches(u":read-only", ce3));
  // :required / :optional (CSite::MatchRequiredOrOptionalSelector
  // 0x1808C6030): only input, select and textarea participate.
  auto req_doc = parse_html(
      u"<input id=q1 required><input id=q2>"
      u"<select id=q3 required></select><textarea id=q4></textarea>"
      u"<div id=q5 required></div>");
  Node* q1 = req_doc->get_element_by_id(u"q1");
  Node* q2 = req_doc->get_element_by_id(u"q2");
  Node* q3 = req_doc->get_element_by_id(u"q3");
  Node* q4 = req_doc->get_element_by_id(u"q4");
  Node* q5 = req_doc->get_element_by_id(u"q5");
  CHECK(matches(u":required", q1));
  CHECK(!matches(u":optional", q1));
  CHECK(matches(u":optional", q2));
  CHECK(matches(u":required", q3));
  CHECK(matches(u":optional", q4));
  CHECK(!matches(u":required", q5));
  CHECK(!matches(u":optional", q5));
  // :valid / :invalid (CSite::MatchValidOrInvalidSelector 0x1808C6090):
  // only validation candidates match; required+empty is the ported
  // constraint.
  auto val_doc = parse_html(
      u"<input id=v1 required><input id=v2 required value=x><input id=v3>"
      u"<input id=v4 type=button required><input id=v5 disabled required>"
      u"<input id=v6 type=hidden required><div id=v7 required></div>"
      u"<input type=submit required><input type=reset required>"
      u"<input type=image required>"
      u"<button id=v12>Plain</button><button id=v13 type=button>x</button>"
      u"<button id=v14 type=reset>x</button>"
      u"<input id=v15 readonly required>"
      u"<input id=v16 type=checkbox readonly required>");
  Node* v1 = val_doc->get_element_by_id(u"v1");
  Node* v2 = val_doc->get_element_by_id(u"v2");
  Node* v3 = val_doc->get_element_by_id(u"v3");
  Node* v4 = val_doc->get_element_by_id(u"v4");
  Node* v5 = val_doc->get_element_by_id(u"v5");
  Node* v6 = val_doc->get_element_by_id(u"v6");
  Node* v7 = val_doc->get_element_by_id(u"v7");
  CHECK(matches(u":invalid", v1));
  CHECK(!matches(u":valid", v1));
  CHECK(matches(u":valid", v2));
  CHECK(matches(u":valid", v3));
  CHECK(!matches(u":valid", v4));
  CHECK(!matches(u":invalid", v4));
  // IsValidationCandidate (0x1802611D0) excludes (type << 4) 0x10/0x40/0x80
  // = button/hidden/reset; submit and image stay candidates.
  Node* v8 = val_doc->query_selector(u"input[type=submit]");
  Node* v9 = val_doc->query_selector(u"input[type=reset]");
  Node* v10 = val_doc->query_selector(u"input[type=image]");
  // submit and image are candidates but their capability mask is 0, so no
  // value-missing bit is set and they are valid (§177).
  CHECK(matches(u":valid", v8));
  CHECK(!matches(u":invalid", v8));
  CHECK(!matches(u":valid", v9));
  CHECK(!matches(u":invalid", v9));
  CHECK(matches(u":valid", v10));
  CHECK(!matches(u":invalid", v10));
  // A button element is a candidate unless type=button/reset (§182).
  CHECK(matches(u":valid", val_doc->get_element_by_id(u"v12")));
  CHECK(!matches(u":valid", val_doc->get_element_by_id(u"v13")));
  CHECK(!matches(u":invalid", val_doc->get_element_by_id(u"v13")));
  CHECK(!matches(u":valid", val_doc->get_element_by_id(u"v14")));
  CHECK(!matches(u":invalid", val_doc->get_element_by_id(u"v14")));
  // A read-only input is barred (§183).
  CHECK(!matches(u":valid", val_doc->get_element_by_id(u"v15")));
  CHECK(!matches(u":invalid", val_doc->get_element_by_id(u"v15")));
  CHECK(validity_state(*val_doc->get_element_by_id(u"v15")).barred);
  // read-only only bars eligible types: a checkbox stays a candidate (§184).
  CHECK(!validity_state(*val_doc->get_element_by_id(u"v16")).barred);
  CHECK(matches(u":invalid", val_doc->get_element_by_id(u"v16")));
  CHECK(!matches(u":valid", v5));
  CHECK(!matches(u":invalid", v5));
  CHECK(!matches(u":valid", v6));
  CHECK(!matches(u":valid", v7));
  CHECK(!matches(u":invalid", v7));
  // GetValueForValidation (0x180085F00) reports "Checked" for checked
  // checkbox/radio, and GetMinLength (0x180BC1D80) drives the too-short bit.
  auto more_val = parse_html(
      u"<input id=w1 type=checkbox required>"
      u"<input id=w2 type=checkbox required checked>"
      u"<input id=w3 minlength=3 value=ab>"
      u"<input id=w4 minlength=3 value=abc>");
  Node* w1 = more_val->get_element_by_id(u"w1");
  Node* w2 = more_val->get_element_by_id(u"w2");
  Node* w3 = more_val->get_element_by_id(u"w3");
  Node* w4 = more_val->get_element_by_id(u"w4");
  CHECK(matches(u":invalid", w1));
  CHECK(matches(u":valid", w2));
  CHECK(matches(u":invalid", w3));
  CHECK(matches(u":valid", w4));
  // pattern (DoValidation vtable slot 400): anchored, ignored when invalid,
  // text-like types only. std::regex approximates Edge's regex engine.
  auto pat_doc = parse_html(
      u"<input id=x1 value=abc pattern='[0-9]+'>"
      u"<input id=x2 value=123 pattern='[0-9]+'>"
      u"<input id=x3 value=12a pattern='[0-9]+'>"
      u"<input id=x4 value=abc pattern='['>"
      u"<input id=x5 type=number value=12 pattern='[a-z]+'>"
      u"<input id=x6 value=abc pattern='[0-9]+' disabled>");
  Node* x1 = pat_doc->get_element_by_id(u"x1");
  Node* x2 = pat_doc->get_element_by_id(u"x2");
  Node* x3 = pat_doc->get_element_by_id(u"x3");
  Node* x4 = pat_doc->get_element_by_id(u"x4");
  Node* x5 = pat_doc->get_element_by_id(u"x5");
  Node* x6 = pat_doc->get_element_by_id(u"x6");
  CHECK(matches(u":invalid", x1));
  CHECK(matches(u":valid", x2));
  CHECK(matches(u":invalid", x3));
  CHECK(matches(u":valid", x4));
  CHECK(matches(u":valid", x5));
  CHECK(!matches(u":valid", x6));
  CHECK(!matches(u":invalid", x6));
  // ValidatePatternConstraint (0x180085E40): with `multiple`, each
  // comma-separated token is trimmed and checked on its own; empty tokens are
  // skipped.
  auto multi_pat = parse_html(
      u"<input id=y1 type=email multiple value='a@b.com, c@d.com'"
      u" pattern='[a-z@.]+'>"
      u"<input id=y2 type=email multiple value='a@b.com, c@d.com'"
      u" pattern='.*,.*'>"
      u"<input id=y3 type=email multiple value='a@b.com,, c@d.com'"
      u" pattern='[a-z@.]+'>"
      u"<input id=y4 type=email multiple value=' a@b.com , c@d.com '"
      u" pattern='[a-z@.]+'>"
      // `multiple` on a type that does not support it (text): the value is
      // checked whole, so the comma makes it fail even though each token
      // would match on its own.
      u"<input id=y5 type=text multiple value='a,b' pattern='a|b'>");
  Node* y1 = multi_pat->get_element_by_id(u"y1");
  Node* y2 = multi_pat->get_element_by_id(u"y2");
  Node* y3 = multi_pat->get_element_by_id(u"y3");
  Node* y4 = multi_pat->get_element_by_id(u"y4");
  Node* y5 = multi_pat->get_element_by_id(u"y5");
  CHECK(matches(u":valid", y1));
  CHECK(matches(u":invalid", y2));
  CHECK(matches(u":valid", y3));
  CHECK(matches(u":valid", y4));
  CHECK(matches(u":invalid", y5));
  // Radio groups (TraverseGroup 0x180BC6830 + callback 0x180BC1670): a named
  // radio is "Checked" when any same-name radio in the document is checked.
  auto radio_doc = parse_html(
      u"<input id=rg1 type=radio name=g required>"
      u"<input id=rg2 type=radio name=G checked>"
      u"<input id=rg3 type=radio name=k required>"
      u"<input id=rg4 type=radio name=k>"
      u"<input id=rg5 type=radio required>"
      u"<input id=rg6 type=radio required checked>");
  CHECK(matches(u":valid", radio_doc->get_element_by_id(u"rg1")));
  CHECK(matches(u":valid", radio_doc->get_element_by_id(u"rg2")));
  CHECK(matches(u":invalid", radio_doc->get_element_by_id(u"rg3")));
  CHECK(matches(u":valid", radio_doc->get_element_by_id(u"rg4")));
  CHECK(matches(u":invalid", radio_doc->get_element_by_id(u"rg5")));
  CHECK(matches(u":valid", radio_doc->get_element_by_id(u"rg6")));
  // Form-scoped radio groups (FormTraverseGroup 0x180E7639C): a radio with a
  // form owner only groups with controls owned by the same form.
  auto form_radio_doc = parse_html(
      u"<form id=f1><input id=fg1 type=radio name=g required></form>"
      u"<form id=f2><input id=fg2 type=radio name=g required checked></form>"
      u"<form id=f3></form>"
      u"<input id=fg3 type=radio name=h required form=f3>"
      u"<input id=fg4 type=radio name=h checked>");
  CHECK(matches(u":invalid", form_radio_doc->get_element_by_id(u"fg1")));
  CHECK(matches(u":valid", form_radio_doc->get_element_by_id(u"fg2")));
  CHECK(matches(u":invalid", form_radio_doc->get_element_by_id(u"fg3")));
  CHECK(matches(u":valid", form_radio_doc->get_element_by_id(u"fg4")));
  // URL type constraint (ValidateTypeConstraint 0x1802E08A0 -> CreateUri):
  // relative or schemeless values are invalid, absolute URIs are valid.
  auto url_val = parse_html(
      u"<input id=u1 type=url value='http://example.com/'>"
      u"<input id=u2 type=url value='abc'>"
      u"<input id=u3 type=url value='about:blank'>"
      u"<input id=u4 type=url value=''>"
      u"<input id=u5 type=url value='http://user:secret@example.com/'>"
      u"<input id=u6 type=url value='URL:http://example.com/'>"
      u"<input id=u7 type=text value='abc'>");
  CHECK(matches(u":valid", url_val->get_element_by_id(u"u1")));
  CHECK(matches(u":invalid", url_val->get_element_by_id(u"u2")));
  CHECK(matches(u":valid", url_val->get_element_by_id(u"u3")));
  CHECK(matches(u":valid", url_val->get_element_by_id(u"u4")));
  // HTTP(S) userinfo makes CUri::Init return INET_E_SECURITY_PROBLEM, which
  // the constraint treats as valid.
  CHECK(matches(u":valid", url_val->get_element_by_id(u"u5")));
  // The legacy URL: prefix also yields INET_E_SECURITY_PROBLEM (valid).
  CHECK(matches(u":valid", url_val->get_element_by_id(u"u6")));
  // The mask bit 0x2 gates the type constraint: text has no type check.
  CHECK(matches(u":valid", url_val->get_element_by_id(u"u7")));
  CHECK(!validity_state(*url_val->get_element_by_id(u"u7")).type_mismatch);
  // Numeric constraints (ValidateNumericConstraints 0x1800D2900).
  auto num_doc = parse_html(
      u"<input id=n1 type=number min=5 value=3>"
      u"<input id=n2 type=number min=5 value=7>"
      u"<input id=n3 type=number max=5 value=7>"
      u"<input id=n4 type=number step=2 value=3>"
      u"<input id=n5 type=number step=2 value=4>"
      u"<input id=n6 type=range value=150>"
      u"<input id=n7 type=range value=50>"
      u"<input id=n8 type=number step=any value=3.7>"
      u"<input id=n9 type=number value=abc>"
      u"<input id=n10 type=number min=' 5' value=3>"
      u"<input id=n11 type=number step='2 ' value=3>");
  Node* n1 = num_doc->get_element_by_id(u"n1");
  Node* n2 = num_doc->get_element_by_id(u"n2");
  Node* n3 = num_doc->get_element_by_id(u"n3");
  Node* n4 = num_doc->get_element_by_id(u"n4");
  Node* n5 = num_doc->get_element_by_id(u"n5");
  Node* n6 = num_doc->get_element_by_id(u"n6");
  Node* n7 = num_doc->get_element_by_id(u"n7");
  Node* n8 = num_doc->get_element_by_id(u"n8");
  Node* n9 = num_doc->get_element_by_id(u"n9");
  CHECK(matches(u":invalid", n1));
  CHECK(matches(u":valid", n2));
  CHECK(matches(u":invalid", n3));
  CHECK(matches(u":invalid", n4));
  CHECK(matches(u":valid", n5));
  CHECK(matches(u":invalid", n6));
  CHECK(matches(u":valid", n7));
  CHECK(matches(u":valid", n8));
  CHECK(matches(u":invalid", n9));
  // The helpers parse min/max/step non-strictly (§181): a padded attribute is
  // ignored, so these are not constrained.
  CHECK(matches(u":valid", num_doc->get_element_by_id(u"n10")));
  CHECK(matches(u":valid", num_doc->get_element_by_id(u"n11")));
  // Email type mismatch (ValidateEmail 0x1802E099C): note that a dotless
  // domain is accepted by EdgeHTML.
  auto email_doc = parse_html(
      u"<input id=m1 type=email value=a@b.com>"
      u"<input id=m2 type=email value=a@b>"
      u"<input id=m3 type=email value=@b>"
      u"<input id=m4 type=email value=\"a b@c\">"
      u"<input id=m5 type=email multiple value=\"a@b, c@d\">"
      u"<input id=m6 type=email multiple value=\"a@b, bad\">");
  Node* m1 = email_doc->get_element_by_id(u"m1");
  Node* m2 = email_doc->get_element_by_id(u"m2");
  Node* m3 = email_doc->get_element_by_id(u"m3");
  Node* m4 = email_doc->get_element_by_id(u"m4");
  Node* m5 = email_doc->get_element_by_id(u"m5");
  Node* m6 = email_doc->get_element_by_id(u"m6");
  CHECK(matches(u":valid", m1));
  CHECK(matches(u":valid", m2));
  CHECK(matches(u":invalid", m3));
  CHECK(matches(u":invalid", m4));
  CHECK(matches(u":valid", m5));
  CHECK(matches(u":invalid", m6));

  // ValidityState reasons (CSite::MatchValidOrInvalidSelector 0x1808C6090):
  // each ported constraint sets its own bit, and a barred control has none.
  auto reasons_doc = parse_html(
      u"<input id=z1 required>"
      u"<input id=z2 minlength=3 value=ab>"
      u"<input id=z3 value=abc pattern='[0-9]+'>"
      u"<input id=z4 type=number value=abc>"
      u"<input id=z5 type=number min=5 value=1>"
      u"<input id=z6 type=number max=5 value=9>"
      u"<input id=z7 type=number min=0 step=2 value=3>"
      u"<input id=z8 type=url value='abc'>"
      u"<input id=z9 type=email value=@b>"
      u"<input id=z10 value=x>"
      u"<input id=z11 disabled required>"
      u"<input id=z12 type=date minlength=20 value=2020-01-01>"
      u"<input id=z13 type=checkbox minlength=20 checked value=ab>");
  const auto reason = [&](const char16_t* id) {
    return validity_state(*reasons_doc->get_element_by_id(id));
  };
  ValidityState z = reason(u"z1");
  CHECK(z.value_missing && !z.valid());
  CHECK(matches(u":invalid", reasons_doc->get_element_by_id(u"z1")));
  z = reason(u"z2");
  CHECK(z.too_short && !z.value_missing && !z.valid());
  z = reason(u"z3");
  CHECK(z.pattern_mismatch && !z.valid());
  z = reason(u"z4");
  CHECK(z.bad_input && !z.valid());
  z = reason(u"z5");
  CHECK(z.range_underflow && !z.range_overflow && !z.valid());
  z = reason(u"z6");
  CHECK(z.range_overflow && !z.range_underflow && !z.valid());
  z = reason(u"z7");
  CHECK(z.step_mismatch && !z.valid());
  z = reason(u"z8");
  CHECK(z.type_mismatch && !z.valid());
  z = reason(u"z9");
  CHECK(z.type_mismatch && !z.valid());
  z = reason(u"z10");
  CHECK(z.valid() && !z.barred);
  z = reason(u"z11");
  CHECK(z.barred && z.valid());
  CHECK(!matches(u":valid", reasons_doc->get_element_by_id(u"z11")));
  CHECK(!matches(u":invalid", reasons_doc->get_element_by_id(u"z11")));
  // A custom error is one more bit and drives validationMessage.
  Node* z10 = reasons_doc->get_element_by_id(u"z10");
  z10->set_custom_validity(u"bad value");
  z = validity_state(*z10);
  CHECK(z.custom_error && !z.valid());
  CHECK(z10->validation_message() == u"bad value");
  z10->set_custom_validity(u"");
  CHECK(validity_state(*z10).valid());
  CHECK(z10->validation_message().empty());
  // Error bits for the same controls (§164): the EdgeHTML WORD layout.
  CHECK(reason(u"z1").error_bits() == kValidityValueMissing);
  CHECK(reason(u"z2").error_bits() == kValidityTooShort);
  CHECK(reason(u"z3").error_bits() == kValidityPatternMismatch);
  CHECK(reason(u"z4").error_bits() == kValidityBadInput);
  CHECK(reason(u"z5").error_bits() == kValidityRangeUnderflow);
  CHECK(reason(u"z6").error_bits() == kValidityRangeOverflow);
  CHECK(reason(u"z7").error_bits() == kValidityStepMismatch);
  CHECK(reason(u"z8").error_bits() == kValidityTypeMismatch);
  CHECK(reason(u"z9").error_bits() == kValidityTypeMismatch);
  CHECK(reason(u"z10").error_bits() == 0);
  CHECK(reason(u"z11").error_bits() == 0);
  // Required is gated by mask bit 0x1: text has it, image does not.
  CHECK(reason(u"z1").value_missing);
  CHECK(!validity_state(*reasons_doc->get_element_by_id(u"z11")).value_missing);
  // The 0x200 gate follows the capability mask: date inputs support it,
  // checkbox does not.
  CHECK(reason(u"z12").too_short);
  CHECK(reason(u"z13").valid());
  // CSite::IsValueValid (0x180086B20): barred controls are valid, even though
  // :valid/:invalid match neither of them.
  CHECK(reason(u"z10").is_value_valid());
  CHECK(reason(u"z11").is_value_valid());
  CHECK(!reason(u"z1").is_value_valid());
  // Bit 0x8 (tooLong) has no producer in the recovered validation path.
  CHECK(!reason(u"z10").too_long);
  // The htmlInput enum (s_propdescCInputtype's table at 0x181165980) and the
  // CInput::GetSupportedValidationContraints (0x18026FB20) masks.
  CHECK(input_type_id(u"text") == kInputTypeText);
  CHECK(input_type_id(u"TEXT") == kInputTypeText);
  CHECK(input_type_id(u"datetime-local") == kInputTypeDatetimeLocal);
  CHECK(input_type_id(u"color") == kInputTypeColor);
  CHECK(input_type_id(u"tel") == kInputTypeTel);
  CHECK(input_type_id(u"") == 0);
  CHECK(input_type_id(u"bogus") == 0);
  CHECK(supported_validation_constraints(kInputTypeText) == 0x20D);
  CHECK(supported_validation_constraints(kInputTypePassword) == 0x20D);
  CHECK(supported_validation_constraints(kInputTypeUrl) == 0x20F);
  CHECK(supported_validation_constraints(kInputTypeEmail) == 0x20F);
  CHECK(supported_validation_constraints(kInputTypeNumber) == 0x171);
  CHECK(supported_validation_constraints(kInputTypeRange) == 0x71);
  CHECK(supported_validation_constraints(kInputTypeCheckbox) == 0x1);
  CHECK(supported_validation_constraints(kInputTypeFile) == 0x1);
  CHECK(supported_validation_constraints(kInputTypeRadio) == 0x1);
  CHECK(supported_validation_constraints(kInputTypeHidden) == 0);
  CHECK(supported_validation_constraints(kInputTypeButton) == 0);
  CHECK(supported_validation_constraints(kInputTypeDate) == 0x20D);
  for (const char16_t* t : {u"text", u"search", u"url", u"tel", u"email", u"password"})
    CHECK((supported_validation_constraints(input_type_id(t)) & 0x4) != 0);
  CHECK((supported_validation_constraints(kInputTypeNumber) & 0x4) == 0);
  // CTemplatePrinter::DecimalWCHARToFixed (0x180B0276C): leading spaces,
  // optional fraction padded to five digits, trailing text ignored, no sign.
  CHECK(decimal_wchar_to_fixed(u"12") == 1200000);
  CHECK(decimal_wchar_to_fixed(u"12.5") == 1250000);
  CHECK(decimal_wchar_to_fixed(u"  7.25") == 725000);
  CHECK(decimal_wchar_to_fixed(u".5") == 50000);
  CHECK(decimal_wchar_to_fixed(u"12.") == 1200000);
  CHECK(decimal_wchar_to_fixed(u"1.234567") == 123456);
  CHECK(decimal_wchar_to_fixed(u"5x") == 500000);
  CHECK(decimal_wchar_to_fixed(u"abc") == 0);
  CHECK(decimal_wchar_to_fixed(u"-5") == 0);
  CHECK(decimal_wchar_to_fixed(u"") == 0);
  CHECK(decimal_wchar_to_fixed(u"   ") == 0);
  // CInput::IsValidNumber (0x1800D30E8): surrounding spaces are allowed in
  // strict mode and the normalized text is trimmed.
  {
    double number = 0.0;
    u16string normalized;
    CHECK(is_valid_number(u"12", true, &number, &normalized) && number == 12.0);
    CHECK_EQ_U16(normalized, u"12");
    CHECK(is_valid_number(u" 12 ", true, &number, &normalized) && number == 12.0);
    CHECK_EQ_U16(normalized, u"12");
    CHECK(is_valid_number(u"1e3", true, &number) && number == 1000.0);
    CHECK(!is_valid_number(u"12x", true, &number));
    CHECK(!is_valid_number(u"x12", true, &number));
    CHECK(!is_valid_number(u"", true, &number));
    CHECK(!is_valid_number(u"12 ", false, &number));  // non-strict
    CHECK(is_valid_number(u"12 ", true, &number));
    CHECK(!is_valid_number(u"1e999", true, &number));  // infinite
    CHECK(is_valid_number(u"  7.5  ", true, &number, &normalized) &&
          number == 7.5);
    CHECK_EQ_U16(normalized, u"7.5");
  }
  // CInput::SanitizeEmailValue (0x1802DD94C).
  {
    u16string email_value = u" a@b , c@d ";
    sanitize_email_value(email_value, true);
    CHECK_EQ_U16(email_value, u"a@b,c@d");
    email_value = u" a@b  c ";
    sanitize_email_value(email_value, false);
    CHECK_EQ_U16(email_value, u"a@b  c");
    email_value = u"a , b";
    sanitize_email_value(email_value, false);
    CHECK_EQ_U16(email_value, u"a , b");
    email_value = u"a \t, b";
    sanitize_email_value(email_value, true);
    CHECK_EQ_U16(email_value, u"a,b");
    email_value = u"   ";
    sanitize_email_value(email_value, true);
    CHECK(email_value.empty());
  }
  // InputDateTimeState::_GetStepBase: min, else value, else Unix epoch.
  CHECK(kDateTimeUnixEpochTicks == 0x19DB1DED53E8000LL);
  CHECK(datetime_step_base(true, 42, true, 7) == 42);
  CHECK(datetime_step_base(true, 42, false, 0) == 42);
  CHECK(datetime_step_base(false, 0, true, 7) == 7);
  CHECK(datetime_step_base(false, 0, false, 0) == kDateTimeUnixEpochTicks);
  // The default base aligns with a one-day step.
  CHECK((kDateTimeUnixEpochTicks - kDateTimeUnixEpochTicks) % 864000000000LL == 0);
  // InputDateTimeState::ValidateNumericConstraints: 0x10 under, 0x20 over,
  // 0x40 step mismatch; range tests are independent and step 0 disables.
  CHECK(datetime_numeric_error_bits(5, true, 10, false, 0, 0, 0) == 0x10);
  CHECK(datetime_numeric_error_bits(5, false, 0, true, 3, 0, 0) == 0x20);
  CHECK(datetime_numeric_error_bits(5, true, 10, true, 3, 0, 0) == 0x30);
  CHECK(datetime_numeric_error_bits(10, true, 10, true, 10, 0, 0) == 0);
  CHECK(datetime_numeric_error_bits(7, false, 0, false, 0, 5, 0) == 0x40);
  CHECK(datetime_numeric_error_bits(10, false, 0, false, 0, 5, 0) == 0);
  CHECK(datetime_numeric_error_bits(3, false, 0, false, 0, 5, 1) == 0x40);
  CHECK(datetime_numeric_error_bits(7, false, 0, false, 0, 0, 0) == 0);
  // FILETIME scale: Unix epoch + two days aligns with a one-day step.
  constexpr std::int64_t epoch = 116444736000000000;  // 0x19DB1DED53E8000
  constexpr std::int64_t day = 864000000000;
  CHECK(datetime_numeric_error_bits(epoch + 2 * day, false, 0, false, 0,
                                    day, epoch) == 0);
  CHECK(datetime_numeric_error_bits(epoch + 2 * day + 36000000000LL, false,
                                    0, false, 0, day, epoch) == 0x40);
  // Shipped CSS unit table (CTypedValue::TypeNames 0x1812B1B50).
  CHECK(find_css_unit(u"in") != nullptr && find_css_unit(u"in")->type == 3);
  CHECK(find_css_unit(u"IN") != nullptr && find_css_unit(u"IN")->scale == 1000);
  CHECK(find_css_unit(u"px")->type == 9 && find_css_unit(u"px")->scale == 100);
  CHECK(find_css_unit(u"mm")->type == 5 && find_css_unit(u"mm")->scale == 100);
  CHECK(find_css_unit(u"cm")->scale == 1000);
  CHECK(find_css_unit(u"pt")->scale == 1000);
  CHECK(find_css_unit(u"fr")->scale == 10000);
  CHECK(find_css_unit(u"turn")->type == 27);
  CHECK(find_css_unit(u"ms")->type == 30);
  CHECK(find_css_unit(u"s")->type == 31);
  CHECK(find_css_unit(u"zzz") == nullptr);
  CHECK(find_css_unit(u"") == nullptr);
  // NumberFromString digit accumulation saturates at 32 bits.
  {
    unsigned v = 0;
    for (unsigned d : {4u, 2u, 9u, 4u, 9u, 6u, 7u, 2u, 9u}) CHECK(!css_accumulate_digit(&v, d));
    CHECK(v == 429496729u);  // 0x19999999
    CHECK(!css_accumulate_digit(&v, 5u));
    CHECK(v == 4294967295u);
    v = 429496729u;
    CHECK(css_accumulate_digit(&v, 6u));
    CHECK(v == 429496729u);
    v = 429496730u;
    CHECK(css_accumulate_digit(&v, 0u));
    unsigned w = 0;
    for (unsigned d : {1u, 2u, 3u}) CHECK(!css_accumulate_digit(&w, d));
    CHECK(w == 123u);
  }
  // CUnitValue::NumberFromString integer path (0x18036C520): sign, saturating
  // digits, alpha rejection, sign-aware clamp to INT_MIN/INT_MAX.
  {
    int v = 12345;
    CHECK(css_parse_integer(u"42", &v) && v == 42);
    CHECK(css_parse_integer(u"  \t-7", &v) && v == -7);
    CHECK(css_parse_integer(u"+5", &v) && v == 5);
    CHECK(css_parse_integer(u"00042", &v) && v == 42);
    CHECK(css_parse_integer(u"42 ", &v) && v == 42);
    CHECK(css_parse_integer(u"0", &v) && v == 0);
    v = 12345;
    CHECK(!css_parse_integer(u"", &v) && v == 12345);
    CHECK(!css_parse_integer(u"-", &v));
    CHECK(!css_parse_integer(u"abc", &v));
    CHECK(!css_parse_integer(u"12px", &v));  // alpha glued to digits
    CHECK(css_parse_integer(u"2147483647", &v) && v == 2147483647);
    CHECK(css_parse_integer(u"2147483648", &v) && v == 2147483647);
    CHECK(css_parse_integer(u"4294967295", &v) && v == 2147483647);
    CHECK(css_parse_integer(u"4294967296", &v) && v == 2147483647);  // overflow
    CHECK(css_parse_integer(u"-2147483648", &v) && v == (-2147483647 - 1));
    CHECK(css_parse_integer(u"-2147483649", &v) && v == (-2147483647 - 1));
    CHECK(css_parse_integer(u"-4294967296", &v) && v == (-2147483647 - 1));
  }
  // ParseValueAndType (0x18036CBB0): value scan into a caller buffer, then
  // unit matching over SearchOptimizedTypeNames order.
  {
    unsigned count = 0;
    const CssUnitInfo* const* order = css_unit_search_order(&count);
    CHECK(count == 18);
    CHECK(order[0]->type == 9);    // px first
    CHECK(order[1]->type == 10);   // %
    CHECK(order[17]->type == 22);  // fr last
    char16_t buffer[129] = {};
    CssParseTreatment tr;
    auto parse = [&](u16string_view text, bool allow_dot, bool strict,
                     NumericValueParseContext* ctx) {
      *ctx = NumericValueParseContext();
      ctx->buffer = buffer;
      ctx->capacity = 129;
      return parse_value_and_type(text, order, count, tr, allow_dot, strict,
                                  ctx);
    };
    NumericValueParseContext ctx;
    CHECK(parse(u"12px", true, true, &ctx) == 0);
    CHECK(ctx.has_digits == 1 && ctx.unit_matched == 1 && ctx.unit_type == 9);
    CHECK(ctx.digit_count == 2 && ctx.buffer_len == 2 && ctx.ok == 1);
    CHECK(buffer[0] == u'1' && buffer[1] == u'2');
    // Case folding matches PX to px.
    CHECK(parse(u"12PX", true, true, &ctx) == 0 && ctx.unit_type == 9);
    // '.' copied only with allow_dot; the fraction digit sets has_digits.
    CHECK(parse(u".5em", true, true, &ctx) == 0);
    CHECK(ctx.unit_type == 6 && ctx.digit_count == 0 && ctx.buffer_len == 2);
    CHECK(parse(u".5em", false, true, &ctx) == 0);
    CHECK(ctx.buffer_len == 1 && buffer[0] == u'5');
    // Exponent scan: e/E starts state 2, sign sets neg_exponent.
    CHECK(parse(u"1e3", true, true, &ctx) == 0);
    CHECK(ctx.exponent == 3 && ctx.neg_exponent == 0 && ctx.unit_matched == 0);
    CHECK(parse(u"1e-3", true, true, &ctx) == 0);
    CHECK(ctx.exponent == 3 && ctx.neg_exponent == 1);
    CHECK(parse(u"1e+3", true, true, &ctx) == 0 && ctx.neg_exponent == 0);
    // No unit text: ok stays 0 but the call succeeds.
    CHECK(parse(u"12", true, true, &ctx) == 0);
    CHECK(ctx.has_digits == 1 && ctx.unit_matched == 0 && ctx.ok == 0);
    // A space breaks adjacency: matching still runs on " px", finds nothing,
    // and succeeds with no unit type (unit_matched means "reached matching").
    CHECK(parse(u"12 px", true, true, &ctx) == 0);
    CHECK(ctx.unit_matched == 1 && ctx.unit_type == 0 && ctx.ok == 1);
    // A unit without digits still matches (NumberFromString relies on it).
    CHECK(parse(u"%", true, true, &ctx) == 0);
    CHECK(ctx.has_digits == 0 && ctx.unit_type == 10 && ctx.unit_matched == 1);
    // Trailing space after a unit: strict mode errors unless treatment
    // flag 42&1 lets it skip spaces; non-strict matches the unit directly.
    CHECK(parse(u"12px ", true, true, &ctx) == static_cast<int>(0x80070057u));
    CHECK(parse(u"12px ", true, false, &ctx) == 0 && ctx.unit_type == 9);
    tr.flags42 = 1;
    CHECK(parse(u"12px ", true, true, &ctx) == 0 && ctx.unit_type == 9);
    tr.flags42 = 0;
    // A unit prefix followed by a letter does not match: no unit type.
    CHECK(parse(u"12pxx", true, true, &ctx) == 0);
    CHECK(ctx.unit_matched == 1 && ctx.unit_type == 0);
    // '.' with a non-digit after it errors when treatment 41&4 set.
    tr.flags41 = 4;
    CHECK(parse(u"12.x", true, true, &ctx) == static_cast<int>(0x80070057u));
    CHECK(parse(u"1. ", true, true, &ctx) == static_cast<int>(0x80070057u));
    tr.flags41 = 0;
    // unit_type is in/out: an unmatched unit leaves the incoming value.
    ctx = NumericValueParseContext();
    ctx.buffer = buffer;
    ctx.capacity = 129;
    ctx.unit_type = 7;
    CHECK(parse_value_and_type(u"12", order, count, tr, true, true, &ctx) == 0);
    CHECK(ctx.unit_type == 7);
    // Buffer capacity stops the scan.
    ctx = NumericValueParseContext();
    ctx.buffer = buffer;
    ctx.capacity = 2;
    CHECK(parse_value_and_type(u"12345", order, count, tr, true, true, &ctx) == 0);
    CHECK(ctx.buffer_len == 2 && ctx.digit_count == 2);
  }
  // CUnitValue::SetLegacyShiftedAndMaskedValue (0x18053BAEC): the low nibble
  // is the unit type, packed >> 4 (arithmetic) the value; float storage
  // divides by the TypeNames float scale, int storage ignores it.
  {
    UnitValueStorage storage;
    set_legacy_shifted_and_masked_value(0x25, &storage);  // 2, type 5 (mm)
    CHECK(storage.unit_type == 5 && storage.int_value == 2);
    storage.is_float = true;
    set_legacy_shifted_and_masked_value(0x25, &storage);
    CHECK(storage.float_value == 0.02f);  // 2 / 100
    set_legacy_shifted_and_masked_value(0x33, &storage);  // 3, type 3 (in)
    CHECK(storage.float_value == 0.003f);  // 3 / 1000
    set_legacy_shifted_and_masked_value(0x10, &storage);  // 1, type 0 (null)
    CHECK(storage.float_value == 0.0f);  // scale 0 -> 0
    set_legacy_shifted_and_masked_value(0x78, &storage);  // 7, type 8 (zzz)
    CHECK(storage.float_value == 7.0f);  // scale 1
    // Negative packed: arithmetic shift keeps the sign, type is the low
    // nibble: -156 = 0xFFFFFF64 -> value -10, type 4 (cm).
    set_legacy_shifted_and_masked_value(-156, &storage);
    CHECK(storage.unit_type == 4 && storage.float_value == -0.01f);
    storage.is_float = false;
    set_legacy_shifted_and_masked_value(-156, &storage);
    CHECK(storage.int_value == -10);
    // TypeNames is indexed by type id.
    CHECK(css_unit_by_type(8) != nullptr && css_unit_by_type(8)->float_scale == 1.0f);
    CHECK(css_unit_by_type(3)->scale == 1000 && css_unit_by_type(3)->float_scale == 1000.0f);
    CHECK(css_unit_by_type(32) == nullptr && css_unit_by_type(-1) == nullptr);
    CHECK(find_css_unit(u"null") != nullptr && find_css_unit(u"null")->type == 0);
  }
  // ExponentShiftFloatNumber (0x180490100): mode 0 multiplies by 10,
  // mode 1 divides by 10 up to `shift` times and stops at zero.
  {
    float v = 2.0f;
    exponent_shift_float_number(&v, 3, 0);
    CHECK(v == 2000.0f);
    v = 2000.0f;
    exponent_shift_float_number(&v, 3, 1);
    CHECK(v == 2.0f);
    v = 1.5f;
    exponent_shift_float_number(&v, 1, 0);
    CHECK(v == 15.0f);
    v = 1.0f;
    exponent_shift_float_number(&v, 1, 1);
    CHECK(v == 0.1f);
    v = 5.0f;
    exponent_shift_float_number(&v, 0, 0);  // zero shift
    CHECK(v == 5.0f);
    v = 5.0f;
    exponent_shift_float_number(&v, 0, 1);  // first iteration breaks
    CHECK(v == 5.0f);
    v = 0.0f;
    exponent_shift_float_number(&v, 4, 1);  // zero never divides
    CHECK(v == 0.0f);
    v = 3.0f;
    exponent_shift_float_number(&v, -2, 0);  // negative shift does nothing
    CHECK(v == 3.0f);
  }
  // IsLegalToHaveNoUnitTypeSpecifier (0x1804900BC).
  {
    CssParseTreatment tr;
    CHECK(is_legal_to_have_no_unit_type_specifier(tr, 0, false));
    tr.flags41 = 4;
    CHECK(!is_legal_to_have_no_unit_type_specifier(tr, 0, false));  // flags40 bit 0 clear
    tr.flags40 = 1;
    CHECK(is_legal_to_have_no_unit_type_specifier(tr, 0, false));
    CHECK(is_legal_to_have_no_unit_type_specifier(tr, 1, false));  // ctx ok
    CHECK(is_legal_to_have_no_unit_type_specifier(tr, 0, true));   // tiny value
    tr.flags41 = 0x1D;  // v4 & 0x19 != 0
    CHECK(is_legal_to_have_no_unit_type_specifier(tr, 0, false));
    tr.flags41 = 0x84;  // negative signed char
    CHECK(is_legal_to_have_no_unit_type_specifier(tr, 0, false));
    tr.flags41 = 0;
    tr.flags42 = 4;
    CHECK(!is_legal_to_have_no_unit_type_specifier(tr, 0, true));
    CHECK(is_legal_to_have_no_unit_type_specifier(tr, 1, true));
    CHECK(is_legal_to_have_no_unit_type_specifier(tr, 0, false));
  }
  // GetFloatStringRepresentation (0x180490178), ConvertFloatNumber
  // (0x180490124) and SetFloatFromString (0x18048FFF0).
  {
    char16_t buffer[16] = {u'0', u'0', u'1', u'2', u'3'};
    NumericValueParseContext ctx;
    ctx.buffer = buffer;
    ctx.capacity = 16;
    ctx.buffer_len = 5;
    const char16_t* string = nullptr;
    bool nonempty = false;
    CHECK(get_float_string_representation(ctx, &string, &nonempty) == 0);
    CHECK(nonempty && string == buffer + 2);  // two leading zeros skipped
    float value = -1.0f;
    CHECK(convert_float_number(ctx, &value) == 0 && value == 123.0f);
    // buffer_len beyond capacity terminates at capacity - 1.
    char16_t short_buffer[4] = {u'1', u'2', u'3', u'4'};
    ctx.buffer = short_buffer;
    ctx.capacity = 2;
    ctx.buffer_len = 4;
    CHECK(convert_float_number(ctx, &value) == 0 && value == 1.0f);
    // All zeroes: the pointer lands on the last '0' and stays nonempty.
    char16_t zeros[4] = {u'0', u'0', u'0', 0};
    ctx.buffer = zeros;
    ctx.capacity = 4;
    ctx.buffer_len = 3;
    CHECK(get_float_string_representation(ctx, &string, &nonempty) == 0);
    CHECK(nonempty && string == zeros + 2);
    CHECK(convert_float_number(ctx, &value) == 0 && value == 0.0f);
    // Empty buffer -> 0.0f.
    char16_t empty[4] = {0};
    ctx.buffer = empty;
    ctx.buffer_len = 0;
    CHECK(convert_float_number(ctx, &value) == 0 && value == 0.0f);
    // SetFloatFromString: unit stored, value shifted by the exponent.
    char16_t digits[16] = {u'1', u'2'};
    ctx.buffer = digits;
    ctx.buffer_len = 2;
    ctx.exponent = 0;
    ctx.neg_exponent = 0;
    ctx.ok = 0;
    CssParseTreatment tr;
    UnitValueStorage storage;
    storage.is_float = true;
    CHECK(set_float_from_string(tr, 9, ctx, &storage) == 0);
    CHECK(storage.unit_type == 9 && storage.float_value == 12.0f);
    CHECK(set_float_from_string(tr, 13, ctx, &storage) == 0);  // 13 -> 12
    CHECK(storage.unit_type == 12);
    ctx.exponent = 2;
    CHECK(set_float_from_string(tr, 9, ctx, &storage) == 0);
    CHECK(storage.float_value == 1200.0f);
    ctx.exponent = 0;
    // '*' (11) is allowed even with an empty value.
    ctx.buffer = empty;
    ctx.buffer_len = 0;
    CHECK(set_float_from_string(tr, 11, ctx, &storage) == 0);
    CHECK(storage.unit_type == 11 && storage.float_value == 0.0f);
    // An empty value with a normal unit is rejected.
    CHECK(set_float_from_string(tr, 9, ctx, &storage) == static_cast<int>(0x80070057u));
    // Treatment 41&4 with ctx.ok == 0 rejects a non-tiny value unless 40&1.
    ctx.buffer = digits;
    ctx.buffer_len = 2;
    tr.flags41 = 4;
    CHECK(set_float_from_string(tr, 9, ctx, &storage) == static_cast<int>(0x80070057u));
    tr.flags40 = 1;
    CHECK(set_float_from_string(tr, 9, ctx, &storage) == 0);
  }
  // CUnitValue::ClampToRange (0x180804014) and ClampFloatToRange
  // (0x180803FB0).
  {
    const int kIntMin = static_cast<int>(0x80000000u);
    UnitValueStorage v;
    v.int_value = 1;
    clamp_to_range(0x25, &v);  // limit 2
    CHECK(v.int_value == 2);
    clamp_to_range(0x25, &v);  // strict less-than: 2 < 2 is false
    CHECK(v.int_value == 2);
    v.int_value = 5;
    clamp_to_range(0x25, &v);
    CHECK(v.int_value == 5);
    v.int_value = -20;
    clamp_to_range(-156, &v);  // -156 >> 4 == -10
    CHECK(v.int_value == -10);
    v.int_value = 7;
    clamp_to_range(kIntMin, &v);
    CHECK(v.int_value == 7);  // INT_MIN limit ignored
    // Float storage: unit 24 (rad, scale 1) keeps the arithmetic exact.
    UnitValueStorage f;
    f.is_float = true;
    f.unit_type = 24;
    f.float_value = 1.5f;
    clamp_to_range(0x25, &f);  // 2.0 > 1.5 -> 2.0
    CHECK(f.float_value == 2.0f);
    clamp_to_range(0x25, &f);  // 2.0 > 2.0 false
    CHECK(f.float_value == 2.0f);
    f.float_value = 0.015625f;  // 1/64, exact
    f.unit_type = 5;           // mm, scale 100 -> 1.5625 exactly
    clamp_to_range(0x25, &f);   // 2.0 > 1.5625 -> 2.0 / 100
    CHECK(f.float_value == 0.02f);
    f.float_value = 3.0f;
    clamp_to_range(0x25, &f);  // 2.0 > 300.0 false
    CHECK(f.float_value == 3.0f);
    f.float_value = 1.0f;
    clamp_to_range(kIntMin, &f);
    CHECK(f.float_value == 1.0f);
    // Unit type 0 compares against NaN, so nothing is stored.
    f.unit_type = 0;
    f.float_value = -100.0f;
    clamp_to_range(0x25, &f);
    CHECK(f.float_value == -100.0f);
  }
  // CTypedValue::SetFloatValueHelper (0x18052E450): float storage stores
  // directly; int storage rounds value * float_scale half-up via fmodf.
  {
    const int kIntMin = static_cast<int>(0x80000000u);
    UnitValueStorage v;
    v.is_float = true;
    v.unit_type = 5;
    set_float_value_helper(&v, 0.123f);
    CHECK(v.float_value == 0.123f);
    v.is_float = false;
    v.unit_type = 5;  // mm, scale 100
    set_float_value_helper(&v, 0.015625f);  // 1.5625 -> 2 (exact)
    CHECK(v.int_value == 2);
    set_float_value_helper(&v, 0.0125f);  // 1.25 -> 1
    CHECK(v.int_value == 1);
    v.unit_type = 24;  // rad, scale 1
    set_float_value_helper(&v, 2.5f);  // exact half rounds up
    CHECK(v.int_value == 3);
    set_float_value_helper(&v, -2.5f);  // frac -0.5 keeps the truncation
    CHECK(v.int_value == -2);
    set_float_value_helper(&v, -2.7f);  // frac -0.7 keeps -2
    CHECK(v.int_value == -2);
    set_float_value_helper(&v, 3e9f);  // cvttss2si overflow -> INT_MIN
    CHECK(v.int_value == kIntMin);
    set_float_value_helper(&v, std::numeric_limits<float>::quiet_NaN());
    CHECK(v.int_value == kIntMin);
  }
  // GetTruncatedDigits (0x180294EC4): 0 when the first dropped digit is
  // below '5', else 1 + min(carry run, 4).
  {
    CHECK(get_truncated_digits(u"") == 0);
    CHECK(get_truncated_digits(u"4999") == 0);
    CHECK(get_truncated_digits(u"5") == 1);
    CHECK(get_truncated_digits(u"50") == 1);
    CHECK(get_truncated_digits(u"8") == 1);
    CHECK(get_truncated_digits(u"84") == 1);   // 8 followed by < 5
    CHECK(get_truncated_digits(u"85") == 2);   // 8 followed by >= 5 carries
    CHECK(get_truncated_digits(u"9") == 2);
    CHECK(get_truncated_digits(u"99") == 3);
    CHECK(get_truncated_digits(u"999") == 4);
    CHECK(get_truncated_digits(u"9999") == 5);
    CHECK(get_truncated_digits(u"99999") == 5);
    CHECK(get_truncated_digits(u"99984") == 4);
    CHECK(get_truncated_digits(u"99985") == 5);
  }
  // NumberFromString rounding tail (0x18036CAC1): digit-count thresholds per
  // truncated class, then a saturating step away from zero.
  {
    const int kIntMax = 2147483647;
    const int kIntMin = (-2147483647 - 1);
    CHECK(css_round_truncated(1234567, 0, 0) == 1234567);  // class 0: no round
    CHECK(css_round_truncated(123456, 1, 0) == 123456);    // 6 digits < 7
    CHECK(css_round_truncated(1234567, 1, 0) == 1234568);  // 7 digits
    CHECK(css_round_truncated(12345, 2, 0) == 12345);      // 5 < 6
    CHECK(css_round_truncated(123456, 2, 0) == 123457);
    CHECK(css_round_truncated(1234, 3, 0) == 1234);        // 4 < 5
    CHECK(css_round_truncated(12345, 3, 0) == 12346);
    CHECK(css_round_truncated(123, 4, 0) == 123);          // 3 < 4
    CHECK(css_round_truncated(1234, 4, 0) == 1235);
    CHECK(css_round_truncated(7, 5, 0) == 8);              // always rounds
    CHECK(css_round_truncated(0, 5, 0) == 1);              // quirk: 0 -> 1
    CHECK(css_round_truncated(-1234567, 1, -1) == -1234567);  // digit count is 0
    CHECK(css_round_truncated(-5, 5, -1) == -6);           // '-' decrements
    CHECK(css_round_truncated(-5, 5, +1) == -4);           // '+' increments
    CHECK(css_round_truncated(-5, 5, 0) == -4);            // no sign increments
    CHECK(css_round_truncated(kIntMax, 5, 0) == kIntMax);  // saturates
    CHECK(css_round_truncated(kIntMin, 5, -1) == kIntMin);
  }
  // GetStringRepresentation (0x18030411C): terminate at the unit-adjusted
  // end, classify the truncated tail, pad and skip leading zeros.
  {
    char16_t buffer[16] = {u'1', u'2', u'3'};
    NumericValueParseContext ctx;
    ctx.buffer = buffer;
    ctx.capacity = 16;
    ctx.buffer_len = 3;
    ctx.digit_count = 2;
    ctx.exponent = 0;
    ctx.neg_exponent = 0;
    const char16_t* string = nullptr;
    bool nonempty = false;
    int truncated = -1;
    CHECK(get_string_representation(&ctx, 0, &string, &nonempty, &truncated) == 0);
    CHECK(nonempty && string == buffer);
    CHECK(buffer[2] == 0 && truncated == 0);  // '3' < '5'
    // Unit length moves the truncation point and classifies the tail.
    buffer[0] = u'1'; buffer[1] = u'2'; buffer[2] = u'3';
    buffer[3] = u'4'; buffer[4] = u'5';
    ctx.buffer_len = 5;
    ctx.digit_count = 2;
    CHECK(get_string_representation(&ctx, 2, &string, &nonempty, &truncated) == 0);
    CHECK(truncated == 1 && buffer[4] == 0);  // tail "5"
    // A positive exponent consumes chars and reduces the context exponent.
    buffer[0] = u'1'; buffer[1] = u'2'; buffer[2] = u'3';
    ctx.buffer_len = 3;
    ctx.digit_count = 2;
    ctx.exponent = 1;
    CHECK(get_string_representation(&ctx, 0, &string, &nonempty, &truncated) == 0);
    CHECK(ctx.exponent == 0 && nonempty);
    ctx.exponent = 5;  // only one char of room: the rest stays
    CHECK(get_string_representation(&ctx, 0, &string, &nonempty, &truncated) == 0);
    CHECK(ctx.exponent == 4);
    // Padding: digit_count past the written length fills with '0'.
    buffer[0] = u'1'; buffer[1] = u'2'; buffer[2] = 0;
    ctx.buffer_len = 2;
    ctx.digit_count = 3;
    ctx.exponent = 0;
    CHECK(get_string_representation(&ctx, 0, &string, &nonempty, &truncated) == 0);
    CHECK(buffer[2] == u'0' && buffer[3] == 0 && nonempty);
    // All zeros: the pointer lands on the last '0' and stays non-empty.
    buffer[0] = u'0'; buffer[1] = u'0'; buffer[2] = 0;
    ctx.buffer_len = 2;
    ctx.digit_count = 2;
    CHECK(get_string_representation(&ctx, 0, &string, &nonempty, &truncated) == 0);
    CHECK(nonempty && string == buffer + 1);
    // Leading zeros are skipped to the first non-zero char.
    buffer[0] = u'0'; buffer[1] = u'0'; buffer[2] = u'1'; buffer[3] = u'2';
    ctx.buffer_len = 4;
    ctx.digit_count = 4;
    CHECK(get_string_representation(&ctx, 0, &string, &nonempty, &truncated) == 0);
    CHECK(nonempty && string == buffer + 2);
    // Capacity clamp: the index becomes capacity - 1 and no tail is read.
    buffer[0] = u'1'; buffer[1] = u'2'; buffer[2] = u'3'; buffer[3] = u'4';
    ctx.capacity = 3;
    ctx.buffer_len = 4;
    ctx.digit_count = 4;
    CHECK(get_string_representation(&ctx, 0, &string, &nonempty, &truncated) == 0);
    CHECK(buffer[2] == 0 && truncated == 0);
  }
  // LookupEnumString length rule (0x18025CBB4): null is 0, else up to the
  // terminating zero.
  {
    CHECK(enum_lookup_length(nullptr) == 0);
    CHECK(enum_lookup_length(u"") == 0);
    CHECK(enum_lookup_length(u"auto") == 4);
    const char16_t embedded[5] = {u'a', u'b', 0, u'c', 0};
    CHECK(enum_lookup_length(embedded) == 2);
  }
  // ENUMDESC::EnumFromString (0x180368840) and _wcsMatches (0x18028E9E0).
  {
    EnumDesc desc;
    desc.entries = {{u"auto", 4, 1}, {u"none", 4, 2}, {u"auto", 4, 3}};
    int out = 42;
    // The last record wins: the search runs backwards.
    CHECK(enum_from_string(desc, u"auto", &out, false) == 0 && out == 3);
    CHECK(enum_from_string(desc, u"none", &out, false) == 0 && out == 2);
    CHECK(enum_from_string(desc, u"NONE", &out, false) == 0 && out == 2);
    // The exact path is case-sensitive.
    CHECK(enum_from_string(desc, u"NONE", &out, true) == static_cast<int>(0x80070057u));
    CHECK(enum_from_string(desc, u"none", &out, true) == 0 && out == 2);
    out = 42;
    CHECK(enum_from_string(desc, u"other", &out, false) == static_cast<int>(0x80070057u));
    CHECK(out == 42);  // untouched on failure
    // A stored -1 length only resolves after the raw length comparison.
    EnumDesc dash;
    dash.entries = {{u"abc", -1, 7}};
    CHECK(enum_from_string(dash, u"abc", &out, false) == static_cast<int>(0x80070057u));
    CHECK(wcs_matches(u"abc", u"abc", 3));
    CHECK(!wcs_matches(u"abc", u"abd", 3));
    CHECK(!wcs_matches(u"abc", u"ABC", 3));
    CHECK(!wcs_matches(u"abc", u"abc", 2));
  }
  // ttol_with_error (0x18046FD9C): signed decimal with saturation.
  {
    int out = 42;
    CHECK(ttol_with_error(u"0", &out) == 0 && out == 0);
    CHECK(ttol_with_error(u"123", &out) == 0 && out == 123);
    CHECK(ttol_with_error(u"-45", &out) == 0 && out == -45);
    CHECK(ttol_with_error(u"+7", &out) == 0 && out == 7);
    CHECK(ttol_with_error(u"  -8", &out) == 0 && out == -8);
    CHECK(ttol_with_error(u"12 ", &out) == 0 && out == 12);  // space after digits
    CHECK(ttol_with_error(u"", &out) == static_cast<int>(0x80070057u) && out == 0);
    CHECK(ttol_with_error(u"12abc", &out) == static_cast<int>(0x80070057u));
    CHECK(ttol_with_error(u"abc", &out) == static_cast<int>(0x80070057u));
    CHECK(ttol_with_error(u"2147483647", &out) == 0 && out == 2147483647);
    CHECK(ttol_with_error(u"2147483648", &out) == 0 && out == 2147483647);
    CHECK(ttol_with_error(u"4294967295", &out) == 0 && out == 2147483647);
    CHECK(ttol_with_error(u"999999999999", &out) == 0 && out == 2147483647);
    CHECK(ttol_with_error(u"-2147483648", &out) == 0 && out == (-2147483647 - 1));
    CHECK(ttol_with_error(u"-4294967295", &out) == 0 && out == (-2147483647 - 1));
  }
  // LookupEnumString (0x1803587B8): null descriptor, enum match and the
  // decimal fallback under treatment flag 40&2.
  {
    EnumDesc desc;
    desc.entries = {{u"auto", 4, 1}};
    CssParseTreatment tr;
    int out = 42;
    CHECK(lookup_enum_string(nullptr, u"auto", &out, tr) ==
          static_cast<int>(0x80070057u));
    CHECK(lookup_enum_string(&desc, u"auto", &out, tr) == 0 && out == 1);
    CHECK(lookup_enum_string(&desc, u"42", &out, tr) ==
          static_cast<int>(0x80070057u));
    tr.flags40 = 2;
    CHECK(lookup_enum_string(&desc, u"42", &out, tr) == 0 && out == 42);
    tr.flags40 = 4;  // exact matching
    CHECK(lookup_enum_string(&desc, u"AUTO", &out, tr) ==
          static_cast<int>(0x80070057u));
    CHECK(lookup_enum_string(&desc, u"auto", &out, tr) == 0 && out == 1);
  }
  // @page margin text -> thousandths of an inch through the ported CUnitValue
  // machinery (absolute units only).
  {
    int thousandths = -1;
    CHECK(css_length_to_thousandths(u"1in", &thousandths) && thousandths == 1000);
    CHECK(css_length_to_thousandths(u"0.5in", &thousandths) && thousandths == 500);
    CHECK(css_length_to_thousandths(u"2cm", &thousandths) && thousandths == 787);
    CHECK(css_length_to_thousandths(u"25.4mm", &thousandths) && thousandths == 1000);
    CHECK(css_length_to_thousandths(u"72pt", &thousandths) && thousandths == 1000);
    CHECK(css_length_to_thousandths(u"6pc", &thousandths) && thousandths == 1000);
    CHECK(css_length_to_thousandths(u"1e3pt", &thousandths) && thousandths == 13889);
    CHECK(!css_length_to_thousandths(u"10px", &thousandths));
    CHECK(!css_length_to_thousandths(u"1em", &thousandths));
    CHECK(!css_length_to_thousandths(u"auto", &thousandths));
    CHECK(!css_length_to_thousandths(u"", &thousandths));
    CHECK(!css_length_to_thousandths(u"1", &thousandths));
    const CssStylesheet sheet = parse_stylesheet(u"@page { margin: 2cm; }");
    const CssAtRule* page = find_page_rule(sheet);
    PageMargin m;
    CHECK(page != nullptr && page_margin_from_rule(*page, kPageMarginTopId, &m));
    CHECK(page_margin_thousandths(m, &thousandths) && thousandths == 787);
  }
  // CUnitValue::BasicConversions (0x18154CC60): mined int-pair conversion
  // table for the base unit types 1..6.
  {
    const CssConversionFactor* f = find_basic_conversion(3, 1);  // in -> pt
    CHECK(f != nullptr && f->numerator == 72 && f->denominator == 1);
    f = find_basic_conversion(3, 4);  // in -> cm
    CHECK(f != nullptr && f->numerator == 254 && f->denominator == 100);
    f = find_basic_conversion(4, 3);  // cm -> in
    CHECK(f != nullptr && f->numerator == 100 && f->denominator == 254);
    f = find_basic_conversion(6, 3);  // em reference (1/1440 in) -> in
    CHECK(f != nullptr && f->numerator == 1 && f->denominator == 1440);
    CHECK(find_basic_conversion(0, 1) == nullptr);
    CHECK(find_basic_conversion(1, 7) == nullptr);
    CHECK(apply_basic_conversion(1.0, 3, 1) == 72.0);
    CHECK(apply_basic_conversion(72.0, 1, 3) == 1.0);
    CHECK(apply_basic_conversion(1.0, 3, 2) == 6.0);
    CHECK(apply_basic_conversion(1.0, 4, 5) == 10.0);
    CHECK(apply_basic_conversion(1.0, 2, 3) == 0.16666666666666666);  // 12/72
  }
  // ConvertToWorkerT<21,8,1,1,1> (0x18021C500) and GetPixelValueT<1,6,0,1>
  // (0x180A508F0): pixels from the 1/1440-inch reference units and the DPI.
  {
    // 144000 reference-hundredths = 1 inch -> 96 px at 96 DPI.
    CHECK(convert_to_worker(144000, 1, 96) == 96);
    CHECK(convert_to_worker(72000, 1, 96) == 48);
    CHECK(convert_to_worker(72000, 2, 96) == 96);   // multiplier doubles
    CHECK(convert_to_worker(-1, 1, 96) == 0);       // <= 0 path, v3 > clamp
    CHECK(convert_to_worker(200000000, 1, 800000) == 0x3FFFFFFF);
    CHECK(convert_to_worker(-200000000, 1, 800000) == -1073741823);
    UnitValueStorage v;
    v.is_float = true;
    v.unit_type = 6;  // em, float scale 100
    v.float_value = 1440.0f;  // 1440 reference units = 1 inch
    CHECK(get_pixel_value(v, 1, 96) == 96);
    // Half-up rounding: 2.5 rounds to 3, 2.4 to 2.
    v.unit_type = 8;  // zzz, scale 1
    v.float_value = 2.5f;
    CHECK(get_pixel_value(v, 144000, 96) == 288);
    v.float_value = 2.4f;
    CHECK(get_pixel_value(v, 144000, 96) == 192);
    // ConvertToWorkerT<1,8,1,1,1> and GetPixelValueT<1,7,0,1>: the value is in
    // thousandths of a point (1 inch = 72000).
    CHECK(convert_to_worker_points(72000, 96) == 96);
    CHECK(convert_to_worker_points(36000, 96) == 48);
    CHECK(convert_to_worker_points(72000, 144) == 144);
    CHECK(convert_to_worker_points(-1, 96) == 0);
    CHECK(convert_to_worker_points(200000000, 800000) == 0x3FFFFFFF);
    CHECK(convert_to_worker_points(-200000000, 800000) == -1073741823);
    UnitValueStorage p;
    p.is_float = true;
    p.unit_type = 1;  // pt, float scale 1000
    p.float_value = 72.0f;  // one inch
    CHECK(get_pixel_value_points(p, 96) == 96);
    p.float_value = 36.0f;
    CHECK(get_pixel_value_points(p, 96) == 48);
  }
  // CUnitInfo::GlobalFromLayoutFl (0x18023444C) and ApplyOpticalZoom
  // (0x180234220) from the §208 dump.
  {
    CUnitInfoFields info;
    info.layout_unit = 96;
    CHECK(global_from_layout_fl(info, 1) == 96.0f);
    info.layout_unit = 192;
    info.layout_shift = 1;
    CHECK(global_from_layout_fl(info, 2) == 192.0f);  // (192 / 2) * 2
    info.layout_unit = 96;
    info.layout_shift = 0;
    info.has_optical_zoom = true;
    info.optical_zoom = 2.0f;
    CHECK(global_from_layout_fl(info, 1) == 192.0f);  // floor(2.5) = 2
    info.optical_zoom = 1.5f;
    CHECK(global_from_layout_fl(info, 3) == 480.0f);  // floor(5.0) = 5
    info.has_optical_zoom = false;
    CHECK(global_from_layout_fl(info, -1) == -96.0f);
    CHECK(apply_optical_zoom(info, 1.4f) == 1);   // floor(1.9)
    CHECK(apply_optical_zoom(info, 1.5f) == 2);   // floor(2.0)
    CHECK(apply_optical_zoom(info, -1.6f) == -2); // floor(-1.1)
    info.has_optical_zoom = true;
    info.optical_zoom = 2.0f;
    CHECK(apply_optical_zoom(info, 1.4f) == 3);   // floor(3.3)
    info.optical_zoom = 0.5f;
    CHECK(apply_optical_zoom(info, 3.0f) == 2);   // floor(2.0)
  }
  // CUnitInfo::DocumentFromDisplay (0x18012BE94) and LayoutFromDocument
  // (0x1801A5B0C).
  {
    CUnitInfoFields info;
    info.document_unit = 96;
    RectF rect;
    rect.left = 1.0f; rect.top = 2.0f; rect.right = 3.0f; rect.bottom = 4.0f;
    const RectF scaled = document_from_display(info, rect);
    CHECK(scaled.left == 96.0f && scaled.top == 192.0f);
    CHECK(scaled.right == 288.0f && scaled.bottom == 384.0f);
    info.document_unit = 192;
    info.document_shift = 1;  // 192 / 2 = 96
    const RectF scaled2 = document_from_display(info, rect);
    CHECK(scaled2.left == 96.0f && scaled2.bottom == 384.0f);
    info.document_unit = 0;
    info.document_shift = 0;
    const RectF zero = document_from_display(info, rect);
    CHECK(zero.left == 0.0f && zero.bottom == 0.0f);
    info.layout_doc_unit = 96;
    SizeI size = layout_from_document(info, 1.0f, 2.0f);
    CHECK(size.width == 96 && size.height == 192);
    size = layout_from_document(info, 1.5f, 2.5f);  // exact halves
    CHECK(size.width == 144 && size.height == 240);
    size = layout_from_document(info, 1.006f, 1.005f);  // 97 vs 96
    CHECK(size.width == 97 && size.height == 96);
    size = layout_from_document(info, -1.4f, -2.4f);  // floor(x + 0.5)
    CHECK(size.width == -134 && size.height == -230);
  }
  // CDOMMutationEvent::get_relatedNode (0x18108A130): a null out-parameter is
  // E_INVALIDARG; an unset related node yields null.
  {
    Event event(u"DOMAttrModified");
    Node* node = nullptr;
    CHECK(get_related_node(event, &node) == 0 && node == nullptr);
    CHECK(get_related_node(event, nullptr) == static_cast<int>(0x80070057u));
    CHECK(!event.mutation_flag_216);
  }
  // CTypedValue::GetValueHelper (0x180508F80) and GetFloatValueInternal
  // (0x1803DBBB0): both storage forms.
  {
    UnitValueStorage v;
    v.int_value = 42;
    CHECK(get_value_helper(v) == 42);          // int storage: raw
    CHECK(get_float_value_internal(v) == 0.0f);  // unit type 0 -> 0
    v.unit_type = 8;  // zzz, scale 1
    CHECK(get_float_value_internal(v) == 42.0f);
    v.unit_type = 5;  // mm, scale 100
    v.int_value = 250;
    CHECK(get_float_value_internal(v) == 2.5f);
    v.is_float = true;
    v.float_value = 0.015625f;  // 1.5625 -> 2 (half-up)
    CHECK(get_value_helper(v) == 2);
    CHECK(get_float_value_internal(v) == 0.015625f);
    v.unit_type = 24;  // rad, scale 1
    v.float_value = 2.5f;
    CHECK(get_value_helper(v) == 3);
    v.float_value = 2.4f;
    CHECK(get_value_helper(v) == 2);
    v.unit_type = 0;  // unit type 0 short-circuits even for float storage
    CHECK(get_float_value_internal(v) == 0.0f);
  }
  // GetFloatValueInDocPixels (0x180157878) with the complete default branch.
  {
    LengthsToResolveUnitValue lengths;
    CUnitInfoFields info;
    info.dpi = 96;
    info.field_8 = 96;
    UnitValueStorage v;
    float out = -1.0f;
    CHECK(get_float_value_in_doc_pixels(v, lengths, info, 100.0f, &out) &&
          out == 0.0f);
    v.is_float = true;
    v.unit_type = 10;  // %
    v.float_value = 0.5f;
    CHECK(get_float_value_in_doc_pixels(v, lengths, info, 200.0f, &out) &&
          out == 1.0f);
    v.unit_type = 13;
    v.float_value = 7.5f;
    CHECK(get_float_value_in_doc_pixels(v, lengths, info, 200.0f, &out) &&
          out == 7.5f);
    v.unit_type = 9;  // px -> px is the identity
    v.float_value = 12.5f;
    CHECK(get_float_value_in_doc_pixels(v, lengths, info, 100.0f, &out) &&
          out == 12.5f);
    v.unit_type = 3;  // in, float storage: internal 2 -> 2in -> 144pt -> 192px
    v.float_value = 2.0f;
    CHECK(get_float_value_in_doc_pixels(v, lengths, info, 100.0f, &out) &&
          out == 192.0f);
    v.unit_type = 23;  // calc: stops at Css3Calc::EvaluateToLayoutFloat
    CHECK(!get_float_value_in_doc_pixels(v, lengths, info, 100.0f, &out));
  }
  // ConvertFloatTo (0x18053AAD0): identity, rejection, base-unit pairs and
  // the px/relative-unit paths.
  {
    LengthsToResolveUnitValue lengths;
    CUnitInfoFields info;
    info.dpi = 96;
    info.field_8 = 96;
    float out = -1.0f;
    CHECK(convert_float_to(3.5f, 3, 3, lengths, info, &out) == 0 &&
          out == 3.5f);
    CHECK(convert_float_to(3.5f, 10, 3, lengths, info, &out) != 0);
    CHECK(convert_float_to(3.5f, 3, 0, lengths, info, &out) != 0);
    CHECK(convert_float_to(3.5f, 15, 3, lengths, info, &out) != 0);
    CHECK(convert_float_to(1.0f, 3, 1, lengths, info, &out) == 0 &&
          out == 72.0f);  // in -> pt
    CHECK(convert_float_to(72.0f, 1, 3, lengths, info, &out) == 0 &&
          out == 1.0f);  // pt -> in
    CHECK(convert_float_to(1.0f, 3, 4, lengths, info, &out) == 0 &&
          out == 2.54f);  // in -> cm (254 / 100)
    CHECK(convert_float_to(96.0f, 9, 1, lengths, info, &out) == 0 &&
          out == 72.0f);  // 96px -> 72pt at 96 DPI
    CHECK(convert_float_to(1.0f, 3, 9, lengths, info, &out) == 0 &&
          out == 96.0f);  // 1in -> 96px
    CHECK(convert_float_to(5.0f, 8, 9, lengths, info, &out) == 0 &&
          out == 5.0f);  // zzz -> px when field_8 == dpi
    info.field_8 = 192;  // px scale differs: no identity
    CHECK(convert_float_to(5.0f, 8, 9, lengths, info, &out) == 0 &&
          out == 10.0f);  // 72*192 / (96*72) * 5
    info.field_8 = 96;
    lengths.field_0 = 16;  // em reads +0
    CHECK(convert_float_to(1.0f, 6, 3, lengths, info, &out) == 0 &&
          out == static_cast<float>(16.0 / 1440.0));  // em -> in
    lengths.field_4 = 8;  // ex reads +4, mapped to em
    CHECK(convert_float_to(1.0f, 7, 3, lengths, info, &out) == 0 &&
          out == static_cast<float>(8.0 / 1440.0));
    lengths.field_8 = 30;  // ch reads +8
    CHECK(convert_float_to(1.0f, 20, 6, lengths, info, &out) == 0 &&
          out == static_cast<float>(30.0 / 16.0));  // ch -> em divides by +0
    lengths.field_12 = 45;  // rem reads +12
    CHECK(convert_float_to(1.0f, 21, 3, lengths, info, &out) == 0 &&
          out == static_cast<float>(45.0 / 1440.0));
    lengths.field_16 = 108000;  // vh in hundredths: 1080px
    lengths.field_20 = 192000;  // vw in hundredths: 1920px
    CHECK(convert_float_to(1.0f, 16, 9, lengths, info, &out) == 0 &&
          out == 1080.0f);  // 72*108000 / (100*96) then px scaling
    CHECK(convert_float_to(1.0f, 18, 1, lengths, info, &out) == 0 &&
          out == 810.0f);  // vmin -> pt: 72*108000 / (100*96)
    CHECK(convert_float_to(1.0f, 1, 18, lengths, info, &out) != 0);

    // The vmin target keeps the equality check (LABEL_23): from vmin the
    // bases match (1 == 1) before the BasicConversions gate.
    CHECK(convert_float_to(1.0f, 18, 18, lengths, info, &out) == 0 &&
          out == 1.0f);  // identity shortcut
    // A viewport target from pt: base_from becomes 1 but base_to stays 16,
    // so the BasicConversions gate rejects it (recovered quirk).
    CHECK(convert_float_to(1.0f, 1, 16, lengths, info, &out) != 0);
    // ch/rem targets: the DLL reaches LABEL_31 with base_to = 20/21 and
    // returns E_INVALIDARG.
    CHECK(convert_float_to(1.0f, 3, 20, lengths, info, &out) != 0);
    CHECK(convert_float_to(1.0f, 3, 21, lengths, info, &out) != 0);
  }
  // GetFloatValueInUnits (0x18053AA88): NAN for unit type 0, else the
  // internal float converted.
  {
    LengthsToResolveUnitValue lengths;
    CUnitInfoFields info;
    info.dpi = 96;
    info.field_8 = 96;
    UnitValueStorage v;
    float out = -1.0f;
    CHECK(get_float_value_in_units(v, 1, lengths, info, &out) != 0);  // NAN
    v.is_float = true;
    v.unit_type = 9;
    v.float_value = 96.0f;
    CHECK(get_float_value_in_units(v, 1, lengths, info, &out) == 0 &&
          out == 72.0f);
  }
  // GetCalcPixelValueFloat (0x1808041E4): 0 for every unit but 23.
  {
    UnitValueStorage v;
    float out = -1.0f;
    CHECK(get_calc_pixel_value_float(v, &out) && out == 0.0f);
    v.unit_type = 3;
    v.is_float = true;
    v.float_value = 5.0f;
    CHECK(get_calc_pixel_value_float(v, &out) && out == 0.0f);
    v.unit_type = 23;  // needs Css3Calc::EvaluateToLayoutFloat
    CHECK(!get_calc_pixel_value_float(v, &out));
  }
  // EvaluateToLayoutFloat (0x18080B7BC) post-processing.
  {
    UnitValueStorage result;
    result.is_float = true;
    result.unit_type = 9;  // px, float scale 100
    result.float_value = 1.0f;
    CHECK(layout_float_from_calc(result, 0x50) == 1.0f);  // 5 <= 100
    result.float_value = 0.01f;  // scaled 1 -> raised to 5 / 100
    CHECK(layout_float_from_calc(result, 0x50) == 0.05f);
    result.float_value = 0.01f;
    CHECK(layout_float_from_calc(result, std::numeric_limits<int>::min()) ==
          0.01f);  // 0x80000000 limit is ignored
    UnitValueStorage int_result;
    int_result.unit_type = 8;  // zzz, scale 1
    int_result.int_value = 2;
    CHECK(layout_float_from_calc(int_result, 0x50) == 5.0f);  // raised to 5
    CHECK(layout_float_from_calc(int_result, 0x20) == 2.0f);  // 2 >= 2
    UnitValueStorage no_unit;
    CHECK(std::isnan(layout_float_from_calc(no_unit, 0x50)));  // unit 0 -> NAN
  }
  // GetPixelsFromUnitValue (0x180155AF4), recovered dispatcher.
  {
    CalcEvalContext ctx;
    ctx.info.dpi = 96;
    ctx.info.field_8 = 96;
    ctx.percentage = 200.0f;
    UnitValueStorage v;
    float out = -1.0f;
    v.is_float = true;
    v.unit_type = 10;  // %
    v.float_value = 0.5f;
    CHECK(get_pixels_from_unit_value(v, ctx, &out) && out == 1.0f);
    v.unit_type = 12;
    v.float_value = 3.25f;
    CHECK(get_pixels_from_unit_value(v, ctx, &out) && out == 3.25f);
    v.is_float = false;
    v.unit_type = 13;  // scale 1
    v.int_value = 7;
    CHECK(get_pixels_from_unit_value(v, ctx, &out) && out == 7.0f);
    v.unit_type = 8;  // zzz: int storage rounds through GetValueHelper
    v.int_value = 42;
    CHECK(get_pixels_from_unit_value(v, ctx, &out) && out == 42.0f);
    v.is_float = true;
    v.float_value = 2.5f;
    CHECK(get_pixels_from_unit_value(v, ctx, &out) && out == 2.5f);
    v.unit_type = 3;  // in -> zzz: 96 at 96 DPI
    v.float_value = 1.0f;
    CHECK(get_pixels_from_unit_value(v, ctx, &out) && out == 96.0f);
    ctx.lengths.field_16 = 108000;  // vh -> zzz: 1080 px
    v.unit_type = 16;
    CHECK(get_pixels_from_unit_value(v, ctx, &out) && out == 1080.0f);
    v.unit_type = 9;  // px: needs GetPixelValueCore / IsValueZero
    CHECK(!get_pixels_from_unit_value(v, ctx, &out));
    v.unit_type = 23;  // calc: needs the layout evaluation
    CHECK(!get_pixels_from_unit_value(v, ctx, &out));
    for (const int failing : {0, 11, 14, 15, 22}) {  // abandon in the DLL
      v.unit_type = static_cast<unsigned char>(failing);
      CHECK(!get_pixels_from_unit_value(v, ctx, &out));
    }
  }
  // EvaluatePostfixStack (0x18041FF80) and EvaluateBinaryOp (0x1801559C0).
  {
    CalcEvalContext ctx;
    std::vector<CalcStackElement> stack;
    auto stub = [](CalcStackElement* left, std::size_t left_count,
                   CalcStackElement* right, std::size_t right_count,
                   CalcStackElement*, const CalcEvalContext&,
                   std::size_t* consumed) -> int {
      left->value.unit_type = 12;
      left->value.is_float = true;
      left->value.float_value = static_cast<float>(left_count + right_count);
      *consumed = 1;
      return 0;
    };
    CHECK(evaluate_postfix_stack(&stack, stub, ctx) ==
          static_cast<int>(0x80004005u));  // empty stack
    stack.push_back(CalcStackElement{});
    stack.push_back(CalcStackElement{});
    CalcStackElement op_element;
    op_element.kind = 1;  // operator
    stack.push_back(op_element);
    CHECK(evaluate_postfix_stack(&stack, stub, ctx) == 0);
    CHECK(stack.size() == 1 && stack[0].value.float_value == 2.0f);

    stack.clear();
    stack.push_back(op_element);  // operator with no operands
    CHECK(evaluate_postfix_stack(&stack, stub, ctx) ==
          static_cast<int>(0x80004005u));

    auto one = [](CalcStackElement*, std::size_t, CalcStackElement*,
                  std::size_t, CalcStackElement*, const CalcEvalContext&,
                  std::size_t*) -> int { return 1; };
    stack.clear();
    stack.push_back(CalcStackElement{});
    stack.push_back(CalcStackElement{});
    stack.push_back(op_element);
    CHECK(evaluate_postfix_stack(&stack, one, ctx) == 0);  // only 2 fails

    auto two = [](CalcStackElement*, std::size_t, CalcStackElement*,
                  std::size_t, CalcStackElement*, const CalcEvalContext&,
                  std::size_t*) -> int { return 2; };
    stack.clear();
    stack.push_back(CalcStackElement{});
    stack.push_back(CalcStackElement{});
    stack.push_back(op_element);
    CHECK(evaluate_postfix_stack(&stack, two, ctx) ==
          static_cast<int>(0x80004005u));

    UnitValueStorage result;
    result.is_float = true;
    CHECK(evaluate_binary_op(2.5f, true, 1.5f, true, 2, &result) &&
          result.float_value == 4.0f && result.unit_type == 12);
    CHECK(evaluate_binary_op(5.0f, true, 2.0f, true, 3, &result) &&
          result.float_value == 3.0f);
    CHECK(evaluate_binary_op(3.0f, true, 2.0f, true, 4, &result) &&
          result.float_value == 6.0f);
    CHECK(evaluate_binary_op(6.0f, true, 3.0f, true, 5, &result) &&
          result.float_value == 2.0f);
    CHECK(evaluate_binary_op(5.5f, true, 2.0f, true, 6, &result) &&
          result.float_value == 1.5f);
    CHECK(evaluate_binary_op(1.0f, false, 2.0f, true, 2, &result) &&
          result.unit_type == 8);  // a non-number group forces zzz
    CHECK(!evaluate_binary_op(1.0f, true, 2.0f, true, 7, &result));
    UnitValueStorage int_result;
    CHECK(evaluate_binary_op(2.0f, true, 2.0f, true, 2, &int_result) &&
          int_result.unit_type == 12 && int_result.int_value == 40000);
  }
  // IsCalcStackGroupANumber (0x18041F9AC),
  // GetCalcStackGroupFloatSum (0x180155A90) and the full binary op.
  {
    CalcEvalContext ctx;
    ctx.info.dpi = 96;
    ctx.info.field_8 = 96;
    std::vector<CalcStackElement> group(2);
    CHECK(is_calc_stack_group_a_number(group.data(), 0));  // empty is a number
    group[0].value.unit_type = 12;
    group[1].value.unit_type = 13;
    CHECK(is_calc_stack_group_a_number(group.data(), 2));
    group[1].value.unit_type = 8;
    CHECK(!is_calc_stack_group_a_number(group.data(), 2));

    group[0].value.is_float = true;
    group[0].value.float_value = 2.5f;
    group[1].value.is_float = true;
    group[1].value.float_value = 1.5f;
    group[1].value.unit_type = 12;
    float sum = -1.0f;
    CHECK(get_calc_stack_group_float_sum(group.data(), 2, ctx, &sum) &&
          sum == 4.0f);
    group[0].kind = 1;  // operator elements are skipped
    CHECK(get_calc_stack_group_float_sum(group.data(), 2, ctx, &sum) &&
          sum == 1.5f);
    CHECK(get_calc_stack_group_float_sum(group.data(), 0, ctx, &sum) &&
          sum == 0.0f);
    group[0].kind = 0;
    group[1].value.unit_type = 9;  // px: unresolved dispatcher branch
    CHECK(!get_calc_stack_group_float_sum(group.data(), 2, ctx, &sum));

    std::vector<CalcStackElement> left(1);
    std::vector<CalcStackElement> right(1);
    CalcStackElement op_element;
    op_element.kind = 2;  // add
    left[0].value.is_float = true;
    left[0].value.float_value = 2.5f;
    left[0].value.unit_type = 12;
    right[0].value.is_float = true;
    right[0].value.float_value = 1.5f;
    right[0].value.unit_type = 12;
    std::size_t consumed = 0;
    CHECK(evaluate_binary_op_groups(left.data(), 1, right.data(), 1,
                                    &op_element, ctx, &consumed) &&
          consumed == 1 && left[0].value.float_value == 4.0f &&
          left[0].value.unit_type == 12);
    left[0].value.unit_type = 8;  // non-number left group
    left[0].value.is_float = false;
    left[0].value.int_value = 42;
    op_element.kind = 4;  // multiply
    CHECK(evaluate_binary_op_groups(left.data(), 1, right.data(), 1,
                                    &op_element, ctx, &consumed) &&
          left[0].value.int_value == 63 &&  // int storage at unit 8 (scale 1)
          left[0].value.unit_type == 8);
    op_element.kind = 7;  // unknown opcode
    CHECK(!evaluate_binary_op_groups(left.data(), 1, right.data(), 1,
                                     &op_element, ctx, &consumed));

    // End to end through the postfix stack.
    auto real_op = [](CalcStackElement* left_elem, std::size_t left_count,
                      CalcStackElement* right_elem, std::size_t right_count,
                      CalcStackElement* op, const CalcEvalContext& op_ctx,
                      std::size_t* op_consumed) -> int {
      return evaluate_binary_op_groups(left_elem, left_count, right_elem,
                                       right_count, op, op_ctx, op_consumed)
                 ? 0
                 : 2;
    };
    std::vector<CalcStackElement> stack;
    CalcStackElement a;
    a.value.is_float = true;
    a.value.float_value = 2.5f;
    a.value.unit_type = 12;
    CalcStackElement b;
    b.value.is_float = true;
    b.value.float_value = 1.5f;
    b.value.unit_type = 12;
    CalcStackElement add;
    add.kind = 2;
    stack = {a, b, add};
    CHECK(evaluate_postfix_stack(&stack, real_op, ctx) == 0);
    CHECK(stack.size() == 1 && stack[0].value.float_value == 4.0f &&
          stack[0].value.unit_type == 12);
  }
  // IsValueZero (0x18037ABB0) and GetPixelValueCore (0x180429970).
  {
    UnitValueStorage v;
    CHECK(is_value_zero(v));  // int 0
    v.int_value = 5;
    CHECK(!is_value_zero(v));
    v.is_float = true;
    v.float_value = 0.00005f;
    CHECK(is_value_zero(v));  // |x| < 0.0001
    v.float_value = -0.00005f;
    CHECK(is_value_zero(v));  // sign masked
    v.float_value = 0.0002f;
    CHECK(!is_value_zero(v));

    CUnitInfoFields info;
    info.dpi = 100;
    info.field_8 = 1;  // 100 * 1 == 100: the px shortcut
    int out = -1;
    UnitValueStorage px;
    px.is_float = true;
    px.unit_type = 9;
    px.float_value = 0.5f;  // scale 100 -> 50
    CHECK(get_pixel_value_core(px, info, 0, 1, false, &out) && out == 50);
    px.float_value = 2.0e7f;  // 2e9 >= 0x3FFFFFFF
    CHECK(get_pixel_value_core(px, info, 0, 1, false, &out) &&
          out == 0x3FFFFFFF);
    info.field_8 = 96;
    info.dpi = 96;  // 100 * 96 != 96 -> ConvertToWorker
    CHECK(get_pixel_value_core(px, info, 0, 1, true, &out) &&
          out == 20000000);  // 2e9 / 100

    UnitValueStorage u;
    u.unit_type = 0;
    CHECK(get_pixel_value_core(u, info, 0, 1, false, &out) && out == 0);
    u.unit_type = 15;
    CHECK(get_pixel_value_core(u, info, 0, 1, false, &out) && out == 0);
    u.unit_type = 8;
    u.int_value = 42;
    CHECK(get_pixel_value_core(u, info, 0, 1, false, &out) && out == 42);
    u.unit_type = 14;
    u.int_value = -3;  // no clamp on the 8/13/14 path
    CHECK(get_pixel_value_core(u, info, 0, 1, false, &out) && out == -3);
    u.unit_type = 11;  // a3 * value / 100, then the clamp
    u.int_value = 200;
    CHECK(get_pixel_value_core(u, info, 50, 1, false, &out) && out == 100);
    u.int_value = -200;
    CHECK(get_pixel_value_core(u, info, 50, 1, false, &out) && out == -100);
    u.unit_type = 16;  // a3 * GetValueHelper / 10000
    u.int_value = 5;
    CHECK(get_pixel_value_core(u, info, 10000, 1, false, &out) && out == 5);
    u.unit_type = 3;  // ConvertToWorker
    CHECK(get_pixel_value_core(u, info, 0, 1, false, &out) && out == 0);
    u.unit_type = 10;  // GetPercentValue then SnapLayoutToDocument
    CHECK(get_pixel_value_core(u, info, 0, 1, false, &out) && out == 0);
    u.unit_type = 12;  // MulDiv(v10, a4 * DPI, 14400000), clamped
    u.int_value = 1000000;
    CHECK(get_pixel_value_core(u, info, 0, 1, false, &out) && out == 7);
  }
  // ConvertToWorker (0x1803A9420), SnapLayoutToDocument (0x180804444) and
  // GetPercentValue (0x18023EDB8).
  {
    CUnitInfoFields info;
    info.dpi = 96;
    info.field_8 = 96;
    // px -> zzz and back at 96 DPI: 100px -> 1, 1 -> 100.
    CHECK(convert_to_worker_value(100, 9, 8, 1, info, 0, 0, true) == 1);
    CHECK(convert_to_worker_value(1, 8, 9, 1, info, 0, 0, true) == 100);
    // em -> pt with a 16-unit em: 16 / 20 * 10 = 8.
    CHECK(convert_to_worker_value(1, 6, 1, 16, info, 0, 0, true) == 8);
    // A zero denominator yields 0.
    CUnitInfoFields zero_dpi;
    CHECK(convert_to_worker_value(5, 8, 8, 1, zero_dpi, 0, 0, true) == 0);
    // In -> zzz truncates to 0 for 1in at 96 DPI.
    CHECK(convert_to_worker_value(1, 3, 8, 1, info, 0, 0, true) == 0);
    // The final snap runs only for target 8 without a8.
    CUnitInfoFields snap;
    snap.dpi = 96;
    snap.field_8 = 96;
    snap.field_4 = 401;  // above the threshold: no snap
    CHECK(convert_to_worker_value(100, 9, 8, 1, snap, 0, 0, false) == 1);
    CHECK(convert_to_worker_value(100, 9, 8, 1, info, 0, 0, false) ==
          0);  // default fields snap to 0
    CHECK(convert_to_worker_value(100, 9, 8, 1, info, 0, 0, true) == 1);

    CHECK(snap_layout_to_document(snap, 1234) == 1234);
    CUnitInfoFields s;
    s.field_144 = 1;
    s.field_148 = 1;
    s.layout_doc_unit = 2;
    CHECK(snap_layout_to_document(s, 5) == 6);  // 2 * ((5 + 1) >> 1)
    s.field_148 = 2;
    CHECK(snap_layout_to_document(s, 5) == 2);  // 2 * ((5 >> 1) + 1 >> 1)
    s.field_148 = 1;
    CHECK(snap_layout_to_document(s, -5) == -4);  // arithmetic shift
    s.layout_doc_shift = 1;
    CHECK(snap_layout_to_document(s, 5) == 3);  // 6 >> 1

    UnitValueStorage v;
    v.unit_type = 8;  // zzz, scale 1
    v.int_value = 250;
    int percent = -1;
    CHECK(get_percent_value(v, 40, true, &percent) && percent == 100);
    v.int_value = -250;
    CHECK(get_percent_value(v, 40, true, &percent) && percent == -100);
    v.is_float = true;
    v.unit_type = 10;  // %: scale 100 -> helper 50
    v.float_value = 0.5f;
    CHECK(get_percent_value(v, 200, true, &percent) && percent == 1);
    CHECK(get_percent_value(v, 200, false, &percent) && percent == 1);
  }
  // SetValue (0x180441180) and AssignmentHelper (0x180508F30).
  {
    UnitValueStorage v;
    set_unit_value(&v, 42, 8);
    CHECK(v.unit_type == 8 && v.int_value == 42);
    v.is_float = true;
    set_unit_value(&v, 50, 9);  // px, scale 100
    CHECK(v.unit_type == 9 && v.float_value == 0.5f);
    set_unit_value(&v, 50, 0);  // scale 0 -> 0.0
    CHECK(v.unit_type == 0 && v.float_value == 0.0f);

    UnitValueStorage dest;
    UnitValueStorage src;
    dest.int_value = 7;
    src.int_value = 9;
    src.unit_type = 8;
    assignment_helper(&dest, src);  // same storage: byte copy
    CHECK(dest.int_value == 9 && dest.unit_type == 8);
    UnitValueStorage float_src;
    float_src.is_float = true;
    float_src.unit_type = 9;
    float_src.float_value = 2.5f;
    dest.int_value = 0;
    dest.unit_type = 0;
    assignment_helper(&dest, float_src);  // int destination: GetValueHelper
    CHECK(dest.unit_type == 9 && dest.int_value == 250);
    UnitValueStorage float_dest;
    float_dest.is_float = true;
    UnitValueStorage int_src;
    int_src.int_value = 42;
    int_src.unit_type = 8;
    assignment_helper(&float_dest, int_src);  // float destination
    CHECK(float_dest.unit_type == 8 && float_dest.float_value == 42.0f);
  }
  // SetOnUnitType (0x18015558C) and GetStats (0x180155540).
  {
    CalcStats stats;
    set_on_unit_type(&stats, 10);
    set_on_unit_type(&stats, 6);
    set_on_unit_type(&stats, 7);
    set_on_unit_type(&stats, 20);
    set_on_unit_type(&stats, 21);
    set_on_unit_type(&stats, 16);
    CHECK(stats.has_percent && stats.has_em && stats.has_ex && stats.has_ch &&
          stats.has_rem && stats.has_vh && !stats.has_vw);
    CalcStats both;
    set_on_unit_type(&both, 18);  // vmin sets vh and vw
    CHECK(both.has_vh && both.has_vw);
    CalcStats none;
    set_on_unit_type(&none, 3);
    CHECK(!none.has_percent && !none.has_em && !none.has_vh);

    std::vector<CalcStackElement> elements(3);
    elements[0].value.unit_type = 6;  // em operand
    elements[1].kind = 1;             // operator: ignored
    elements[1].value.unit_type = 10;
    elements[2].value.unit_type = 18;  // vmin operand
    CalcStats from_elements;
    get_calc_stats(elements, &from_elements);
    CHECK(from_elements.has_em && from_elements.has_vh &&
          from_elements.has_vw && !from_elements.has_percent);
  }
  // ViewportUnitInLayout (0x1802B5C64) and GetHeightInTwips (0x180478580).
  {
    CHECK(viewport_unit_in_layout(16, 800, 600) == 600);  // vh
    CHECK(viewport_unit_in_layout(17, 800, 600) == 800);  // vw
    CHECK(viewport_unit_in_layout(18, 800, 600) == 600);  // vmin
    CHECK(viewport_unit_in_layout(18, 500, 600) == 500);
    CHECK(viewport_unit_in_layout(19, 800, 600) == 800);  // vmax
    CHECK(viewport_unit_in_layout(19, 500, 600) == 600);
    CHECK(viewport_unit_in_layout(10, 800, 600) == 0);

    int height = -1;
    CHECK(get_height_in_twips(0x10, 240, &height) && height == 240);
    CHECK(get_height_in_twips(0x00, 120, &height) && height == 120);
    // The HTML size path (flags 0x20 set): the table entry matching the
    // height selects its neighbour.
    CHECK(get_height_in_twips(0x20, 240, &height) && height == 200);
    CHECK(get_height_in_twips(0x20, 200, &height) && height == 151);
    CHECK(get_height_in_twips(0x20, 720, &height) && height == 480);
    CHECK(get_height_in_twips(0x20, 152, &height) && height == 127);  // MulDiv
    CHECK(get_height_in_twips(0x20, 151, &height) && height == 126);  // MulDiv
  }
  // ConvertTwipsToHtmlSize (0x180321060) against the size table.
  {
    CHECK(convert_twips_to_html_size(0) == 1);
    CHECK(convert_twips_to_html_size(151) == 1);
    CHECK(convert_twips_to_html_size(152) == 2);
    CHECK(convert_twips_to_html_size(200) == 2);
    CHECK(convert_twips_to_html_size(201) == 3);
    CHECK(convert_twips_to_html_size(271) == 4);
    CHECK(convert_twips_to_html_size(272) == 5);
    CHECK(convert_twips_to_html_size(360) == 5);
    CHECK(convert_twips_to_html_size(361) == 6);
    CHECK(convert_twips_to_html_size(480) == 6);
    CHECK(convert_twips_to_html_size(481) == 7);
    CHECK(convert_twips_to_html_size(10000) == 7);
    CHECK(convert_twips_to_html_size(-5) == 1);
  }
  // MulDiv (kernelbase import), GetExHeightInTwips (0x180158DDC) and
  // GetChWidthInTwips (0x180158E44).
  {
    CHECK(mul_div(10, 10, 4) == 25);
    CHECK(mul_div(1, 1, 2) == 1);    // 0.5 rounds away from zero
    CHECK(mul_div(-1, 1, 2) == -1);  // -0.5 likewise
    CHECK(mul_div(1, 1, 3) == 0);    // 0.33
    CHECK(mul_div(2, 1, 3) == 1);    // 0.67
    CHECK(mul_div(10, 10, -4) == -25);  // negative denominator
    CHECK(mul_div(1, 1, 0) == -1);      // zero denominator
    CHECK(mul_div(0x7FFFFFFF, 0x7FFFFFFF, 1) == -1);  // overflow

    CHECK(ex_height_in_twips(100, 200, 50) == 50);  // 2 * 25
    CHECK(ex_height_in_twips(100, 0, 50) == 100);   // 2 * (100 / 2)
    CHECK(ex_height_in_twips(100, 200, 1) == 2);    // MulDiv rounds 0.5 up
    CHECK(ch_width_in_twips(100, 200, 50) == 25);
    CHECK(ch_width_in_twips(100, 200, 0) == 50);  // falls back to height / 2
  }
  // EvaluateExpression (0x1802601BC) over the opcode array.
  {
    CalcEvalContext ctx;
    ctx.info.dpi = 96;
    ctx.info.field_8 = 96;
    UnitValueStorage result;
    CalcStackElement single;
    single.value.is_float = true;
    single.value.unit_type = 9;
    single.value.float_value = 2.5f;
    CHECK(evaluate_expression({single}, ctx, &result) == 0 &&
          result.unit_type == 9 && result.int_value == 250);

    CalcStackElement a;
    a.value.is_float = true;
    a.value.unit_type = 12;
    a.value.float_value = 2.5f;
    CalcStackElement b;
    b.value.is_float = true;
    b.value.unit_type = 12;
    b.value.float_value = 1.5f;
    CalcStackElement add;
    add.kind = 2;
    CHECK(evaluate_expression({a, b, add}, ctx, &result) == 0 &&
          result.unit_type == 12 && result.int_value == 40000);

    CalcStackElement op_only;
    op_only.kind = 2;
    // A one-element array is assigned as-is, even if it is an operator.
    CHECK(evaluate_expression({op_only}, ctx, &result) == 0 &&
          result.unit_type == 0 && result.int_value == 0);
    CHECK(evaluate_expression({a, b}, ctx, &result) ==
          static_cast<int>(0x80070057u));  // two results left
    CHECK(evaluate_expression({}, ctx, &result) ==
          static_cast<int>(0x80004005u));  // empty stack
  }
  // EvaluateToUnitValue (0x18080B894): EvaluateExpression == 0.
  {
    CalcEvalContext ctx;
    ctx.info.dpi = 96;
    ctx.info.field_8 = 96;
    UnitValueStorage result;
    CalcStackElement a;
    a.value.is_float = true;
    a.value.unit_type = 12;
    a.value.float_value = 2.5f;
    CalcStackElement b = a;
    b.value.float_value = 1.5f;
    CalcStackElement add;
    add.kind = 2;
    CHECK(evaluate_to_unit_value({a, b, add}, ctx, &result));
    CHECK(evaluate_to_unit_value({a}, ctx, &result));
    CHECK(!evaluate_to_unit_value({a, b}, ctx, &result));  // not a single value
    CHECK(!evaluate_to_unit_value({}, ctx, &result));      // empty
  }
  // AppendTokenToBuffer (0x18036D2F0).
  {
    CssToken t;
    t.type = CssTokenType::Ident;
    t.string = u"abc";
    CHECK(append_token_to_buffer(t, u"") == u"abc");
    t = CssToken{};
    t.type = CssTokenType::Number;
    t.number_text = u"12.5";
    CHECK(append_token_to_buffer(t, u"") == u"12.5");
    t = CssToken{};
    t.type = CssTokenType::Minus;
    t.raw_start = 2;
    t.raw_length = 1;
    CHECK(append_token_to_buffer(t, u"  -  ") == u"-");
    t = CssToken{};
    t.type = CssTokenType::String;
    t.string = u"x y";
    CHECK(append_token_to_buffer(t, u"") == u"\"x y\"");
    t = CssToken{};
    t.type = CssTokenType::HashId;
    t.string = u"id";
    CHECK(append_token_to_buffer(t, u"") == u"#id");
    t = CssToken{};
    t.type = CssTokenType::Percentage;
    t.number_text = u"50";
    CHECK(append_token_to_buffer(t, u"") == u"50%");
    t = CssToken{};
    t.type = CssTokenType::Dimension;
    t.number_text = u"2";
    t.string = u"cm";
    CHECK(append_token_to_buffer(t, u"") == u"2cm");
    t = CssToken{};
    t.type = CssTokenType::Uri;
    t.string = u"a.png";
    CHECK(append_token_to_buffer(t, u"") == u"url(a.png)");
    t = CssToken{};
    t.type = CssTokenType::Function;
    t.string = u"rgb";
    CHECK(append_token_to_buffer(t, u"") == u"rgb(");
    t = CssToken{};
    t.type = CssTokenType::LBracket;
    CHECK(append_token_to_buffer(t, u"") == u"[");
    t.type = CssTokenType::Delim;
    CHECK(!append_token_to_buffer(t, u"").has_value());
  }
  // CUnitValue::FormatBuffer (0x180357730).
  {
    char16_t buf[32];
    UnitValueStorage v;
    CssParseTreatment tr;
    // Unit 0: an empty text.
    CHECK(format_buffer(buf, 32, v, tr, nullptr, 0, false) ==
          FormatBufferResult::Ok);
    CHECK(u16string(buf).empty());
    // Unit 11: '*' prefix.
    v.unit_type = 11;
    v.int_value = 150;
    CHECK(format_buffer(buf, 32, v, tr, nullptr, 0, false) ==
          FormatBufferResult::Ok);
    CHECK(u16string(buf) == u"*150");
    // Unit 13: the plain decimal.
    v.unit_type = 13;
    v.int_value = -42;
    CHECK(format_buffer(buf, 32, v, tr, nullptr, 0, false) ==
          FormatBufferResult::Ok);
    CHECK(u16string(buf) == u"-42");
    // Unit 14: '+' for a non-negative value.
    v.unit_type = 14;
    v.int_value = 7;
    CHECK(format_buffer(buf, 32, v, tr, nullptr, 0, false) ==
          FormatBufferResult::Ok);
    CHECK(u16string(buf) == u"+7");
    v.int_value = -5;
    CHECK(format_buffer(buf, 32, v, tr, nullptr, 0, false) ==
          FormatBufferResult::Ok);
    CHECK(u16string(buf) == u"-5");
    // Unit 15: the enum name, or the reported failure.
    EnumEntry entries[] = {{u"red", 7}};
    v.unit_type = 15;
    v.int_value = 7;
    CHECK(format_buffer(buf, 32, v, tr, entries, 1, false) ==
          FormatBufferResult::Ok);
    CHECK(u16string(buf) == u"red");
    v.int_value = 8;
    CHECK(format_buffer(buf, 32, v, tr, entries, 1, false) ==
          FormatBufferResult::NoEnumName);
    // Unit 23: the calc holder is not modeled.
    v.unit_type = 23;
    CHECK(format_buffer(buf, 32, v, tr, nullptr, 0, false) ==
          FormatBufferResult::UnsupportedCalc);
    // px: 150 -> "1.5" without the unit (legacy type 0 matches px),
    // "1.5px" when the unit is kept.
    v = UnitValueStorage{};
    v.unit_type = 9;
    v.int_value = 150;
    CHECK(format_buffer(buf, 32, v, tr, nullptr, 0, false) ==
          FormatBufferResult::Ok);
    CHECK(u16string(buf) == u"1.5");
    CHECK(format_buffer(buf, 32, v, tr, nullptr, 0, true) ==
          FormatBufferResult::Ok);
    CHECK(u16string(buf) == u"1.5px");
    // A legacy type equal to the unit also suppresses the name.
    tr.legacy_value = (12 << 4) | 9;
    CHECK(format_buffer(buf, 32, v, tr, nullptr, 0, false) ==
          FormatBufferResult::Ok);
    CHECK(u16string(buf) == u"1.5");
    // Treatment+40 bit 7 skips that legacy check.
    tr.flags40 = 0x80;
    CHECK(format_buffer(buf, 32, v, tr, nullptr, 0, false) ==
          FormatBufferResult::Ok);
    CHECK(u16string(buf) == u"1.5px");
    tr.flags40 = 0;
    tr.legacy_value = 0;
    // A float value goes through FormatFloatNumber.
    v.is_float = true;
    v.float_value = 1.5f;
    CHECK(format_buffer(buf, 32, v, tr, nullptr, 0, false) ==
          FormatBufferResult::Ok);
    CHECK(u16string(buf) == u"1.5");
    CHECK(format_buffer(buf, 32, v, tr, nullptr, 0, true) ==
          FormatBufferResult::Ok);
    CHECK(u16string(buf) == u"1.5px");
  }
  // EnsureSimplifiedAndSerialized (0x18005E16C).
  {
    CalcSerializerState calc;
    CalcStackElement a;
    a.kind = 0;
    a.value.unit_type = 9;  // px
    a.value.is_float = true;
    a.value.float_value = 1.5f;
    CalcStackElement b = a;
    b.value.float_value = 2.5f;
    CalcStackElement add;
    add.kind = 2;
    calc.elements = {a, b, add};
    CUnitInfoFields info;
    ensure_simplified_and_serialized(&calc, info);
    CHECK(u16string(calc.text.text()) == u"calc(4px)");
    CHECK(calc.serialized);
    // A second call is a no-op.
    ensure_simplified_and_serialized(&calc, info);
    CHECK(u16string(calc.text.text()) == u"calc(4px)");
    // Two operands are joined by " + ", sorted by type index (em before px).
    CalcSerializerState pair;
    CalcStackElement px;
    px.kind = 0;
    px.value.unit_type = 9;
    px.value.is_float = true;
    px.value.float_value = 1.0f;
    CalcStackElement em;
    em.kind = 0;
    em.value.unit_type = 6;
    em.value.is_float = true;
    em.value.float_value = 2.0f;
    CalcStackElement op;
    op.kind = 2;
    pair.elements = {px, em, op};
    ensure_simplified_and_serialized(&pair, info);
    CHECK(u16string(pair.text.text()) == u"calc(2em + 1px)");
  }
  // The text Create's name check (0x18041F540).
  {
    CHECK(calc_text_kind(u"calc(2)") == CalcTextKind::Calc);
    CHECK(calc_text_kind(u"CALC(2)") == CalcTextKind::Calc);
    CHECK(calc_text_kind(u"-webkit-calc(2)") == CalcTextKind::WebkitCalc);
    CHECK(calc_text_kind(u"-WEBKIT-CALC(2)") == CalcTextKind::WebkitCalc);
    CHECK(calc_text_kind(u"calc") == CalcTextKind::Invalid);  // too short
    CHECK(calc_text_kind(u"rgb(1)") == CalcTextKind::Invalid);
    CHECK(calc_text_kind(u"") == CalcTextKind::Invalid);
  }
  // CssFunctionValue::Create(text) (0x18041F508).
  {
    CssParseTreatment treatment;
    CalcSerializerState calc;
    CHECK(create_css_function_value(u"calc(2)", treatment, &calc) == 0);
    CHECK(calc.elements.size() == 1 &&
          calc.elements[0].value.float_value == 2.0f);
    // A failure clears the output.
    CalcSerializerState untouched;
    untouched.clamp = 9;
    CHECK(create_css_function_value(u"red", treatment, &untouched) ==
          static_cast<int>(0x80070057u));
    CHECK(untouched.clamp == 0);
  }
  // parse_calc_function_text (0x180420664).
  {
    CssParseTreatment treatment;
    CalcSerializerState calc;
    CHECK(parse_calc_function_text(&calc, u"calc(2)", treatment) == 0);
    CHECK(calc.elements.size() == 1 &&
          calc.elements[0].value.float_value == 2.0f);
    CalcSerializerState folded;
    CHECK(parse_calc_function_text(&folded, u"calc(2 + 3)", treatment) == 0);
    CHECK(folded.elements.size() == 1 &&
          folded.elements[0].value.float_value == 5.0f);
    // A trailing token leaves the stream short of its last token.
    CalcSerializerState trailing;
    CHECK(parse_calc_function_text(&trailing, u"calc(2) red", treatment) ==
          static_cast<int>(0x80070057u));
    // Leading whitespace is skipped by the reader loop.
    CalcSerializerState spaced;
    CHECK(parse_calc_function_text(&spaced, u"  calc(2)", treatment) == 0);
  }
  // create_calc_from_text (the text form of CssFunctionValue::Create).
  {
    CssParseTreatment treatment;
    CalcSerializerState calc;
    CHECK(create_calc_from_text(u"calc(2)", treatment, &calc) == 0);
    CHECK(calc.elements.size() == 1 &&
          calc.elements[0].value.float_value == 2.0f);
    CalcSerializerState folded;
    CHECK(create_calc_from_text(u"calc(2 + 3)", treatment, &folded) == 0);
    CHECK(folded.elements.size() == 1 &&
          folded.elements[0].value.float_value == 5.0f);
    // Not a calc function, or an unbalanced one.
    CalcSerializerState untouched;
    untouched.clamp = 7;
    CHECK(create_calc_from_text(u"red", treatment, &untouched) ==
          static_cast<int>(0x80070057u));
    CHECK(untouched.clamp == 7);
    // The tokenizer closes an unclosed function at end of input, so
    // "calc(2" parses; a dangling operator does not.
    CHECK(create_calc_from_text(u"calc(2", treatment, &untouched) == 0);
    // Trailing tokens (after the function) are rejected; trailing whitespace
    // is skipped.
    untouched = CalcSerializerState();
    untouched.clamp = 7;
    CHECK(create_calc_from_text(u"calc(2) red", treatment, &untouched) ==
          static_cast<int>(0x80070057u));
    CHECK(untouched.clamp == 7);
    CHECK(create_calc_from_text(u"calc(2)  ", treatment, &untouched) == 0);
    untouched = CalcSerializerState();
    untouched.clamp = 7;
    CHECK(create_calc_from_text(u"calc(2 +)", treatment, &untouched) ==
          static_cast<int>(0x80070057u));
  }
  // CStr::Set(text) (0x18038B3B0).
  {
    CStrModel text;
    text.Set(u"hello");
    CHECK(u16string(text.text()) == u"hello" && text.length() == 5);
    text.Set(static_cast<const char16_t*>(nullptr));
    CHECK(text.length() == 0);
  }
  // The rest of the CStr methods.
  {
    CStrModel text;
    text.Set(u"abcdef", 6);
    text.Append(u"XY", 2);
    CHECK(u16string(text.text()) == u"abcdefXY");
    text.Append(u"ignored", 0);  // a zero length appends nothing
    CHECK(u16string(text.text()) == u"abcdefXY");
    text.Set(u"ab  ", 4);
    text.TrimTrailingWhitespace();
    CHECK(u16string(text.text()) == u"ab" && text.length() == 2);
    text.Set(u"AB", 2);
    text.ToLower(0, 2);
    CHECK(u16string(text.text()) == u"ab");
    text.ToLower(0, 3);  // beyond the length: unchanged
    CHECK(u16string(text.text()) == u"ab");
    text.SetBSTR(u"hello");
    CHECK(u16string(text.text()) == u"hello");
    text.ReAlloc(8);
    CHECK(u16string(text.text()) == u"hello");
    CStrModel copy;
    copy.Set(text);
    CHECK(u16string(copy.text()) == u"hello");
    CStrModel taken;
    taken.Set(u"yz", 2);
    copy.TakeOwnership(&taken);
    CHECK(u16string(copy.text()) == u"yz");
    CHECK(taken.length() == 0);
    copy.Free();
    CHECK(copy.length() == 0 && u16string(copy.text()).empty());
  }
  // CStr::SetLengthNoAlloc (0x18040CC28).
  {
    CStrModel text;
    text.Set(u"abcdef", 6);
    text.SetLengthNoAlloc(3);
    CHECK(text.length() == 3 && u16string(text.text()) == u"abc");
    text.SetLengthNoAlloc(0);
    CHECK(text.length() == 0 && u16string(text.text()).empty());
  }
  // ValidateComponents' scheme pass (0x18000F7E0).
  {
    UriComponentView component;
    component.text = u"http";
    component.length = 4;
    component.scheme_info = 1;  // the scheme character rules
    CHECK(validate_uri_scheme_component(component) == 0);
    // A bad character.
    component.text = u"ht%tp";
    component.length = 5;
    CHECK(validate_uri_scheme_component(component) ==
          static_cast<int>(0x80070057u));
    // A single '*' is special-cased.
    component.text = u"*";
    component.length = 1;
    CHECK(validate_uri_scheme_component(component) == 0);
    // A null text is skipped.
    component.text = nullptr;
    CHECK(validate_uri_scheme_component(component) == 0);
    // A non-'*' single character is walked.
    component.text = u"%";
    component.length = 1;
    CHECK(validate_uri_scheme_component(component) != 0);
  }
  // UriPropertyToBasicUriProperty (iertutil 0x18000C054).
  {
    CHECK(uri_property_to_basic_uri_property(5) == 6);
    CHECK(uri_property_to_basic_uri_property(6) == 3);
    CHECK(uri_property_to_basic_uri_property(7) == 2);
    CHECK(uri_property_to_basic_uri_property(8) == 4);
    CHECK(uri_property_to_basic_uri_property(10) == 5);
    CHECK(uri_property_to_basic_uri_property(12) == 0);
    CHECK(uri_property_to_basic_uri_property(14) == 1);
    CHECK(uri_property_to_basic_uri_property(9) == 0);
    CHECK(uri_property_to_basic_uri_property(0) == 0);
  }
  // IsWCHARAllowed for every property (iertutil 0x180009AD8).
  {
    // Kind 1.
    CHECK(is_wchar_allowed(6, u'a', 1, true));
    CHECK(!is_wchar_allowed(6, u'/', 1, true));
    CHECK(!is_wchar_allowed(6, u'?', 1, true));
    CHECK(!is_wchar_allowed(6, u'\\', 1, true));
    CHECK(!is_wchar_allowed(6, 0, 1, true));
    CHECK(is_wchar_allowed(12, u'a', 1, true));
    CHECK(is_wchar_allowed(12, u'+', 1, true));
    CHECK(!is_wchar_allowed(12, u'%', 1, true));
    CHECK(is_wchar_allowed(7, u'x', 1, true));
    CHECK(!is_wchar_allowed(7, 0, 1, true));
    // Kind 2.
    CHECK(is_wchar_allowed(0, u'x', 2, false));
    CHECK(!is_wchar_allowed(0, 0, 2, false));
    // Kind 4.
    CHECK(!is_wchar_allowed(0, 0, 4, true));
    CHECK(!is_wchar_allowed(0, u'"', 4, false));
    CHECK(is_wchar_allowed(0, u'"', 4, true));
    CHECK(!is_wchar_allowed(0, u'<', 4, false));
    CHECK(!is_wchar_allowed(0, u'>', 4, false));
    CHECK(is_wchar_allowed(0, u'a', 4, false));
    CHECK(!is_wchar_allowed(0, 0x1F, 4, false));
    CHECK(is_wchar_allowed(0, 0x1F, 4, true));
    // Other kinds.
    CHECK(!is_wchar_allowed(0, u'a', 3, true));
    CHECK(!is_wchar_allowed(0, u'a', 0, true));
    CHECK(!is_wchar_allowed(0, u'a', 5, true));
  }
  // ValidateComponents' scheme walk (0x18000F7E0).
  {
    CHECK(validate_uri_scheme_text(u"abc", 1, true, true, true));
    CHECK(validate_uri_scheme_text(u"%41", 1, true, true, true));  // 'A'
    CHECK(!validate_uri_scheme_text(u"%00", 1, true, true, true));
    CHECK(!validate_uri_scheme_text(u"%20", 1, true, true, true));  // ' '
    CHECK(!validate_uri_scheme_text(u"%zz", 1, true, true, true));
    CHECK(validate_uri_scheme_text(u"%zz", 1, true, true, false));
    // Kinds 2 and 4 accept any non-zero decoded unit.
    CHECK(!validate_uri_scheme_text(u"%00", 2, true, true, true));
    CHECK(validate_uri_scheme_text(u"%41", 2, true, true, true));
    CHECK(!validate_uri_scheme_text(u"%00", 4, true, true, true));
    CHECK(validate_uri_scheme_text(u"a", 4, true, true, true));
    // Kind 0 has no plain rule, but its percent path accepts nothing.
    CHECK(validate_uri_scheme_text(u"a", 0, true, true, true));
    CHECK(!validate_uri_scheme_text(u"%41", 0, true, true, true));
  }
  // ValidateComponents' scheme rules (0x18000F7E0).
  {
    CHECK(validate_uri_scheme_char(u'a', 1));
    CHECK(validate_uri_scheme_char(u'Z', 1));
    CHECK(validate_uri_scheme_char(u'0', 1));
    CHECK(validate_uri_scheme_char(u'+', 1));
    CHECK(validate_uri_scheme_char(u'-', 1));
    CHECK(validate_uri_scheme_char(u'.', 1));
    CHECK(validate_uri_scheme_char(0x80, 1));
    CHECK(!validate_uri_scheme_char(u'%', 1));
    CHECK(!validate_uri_scheme_char(u' ', 1));
    CHECK(!validate_uri_scheme_char(u',', 1));
    CHECK(!validate_uri_scheme_char(0, 2));
    CHECK(validate_uri_scheme_char(u'a', 2));
    CHECK(!validate_uri_scheme_char(u'"', 4));
    CHECK(!validate_uri_scheme_char(0x1F, 4));
    CHECK(validate_uri_scheme_char(u'a', 4));
    CHECK(validate_uri_scheme_char(0, 0));  // no rule for other kinds
  }
  // ValidateComponents' component walk (0x18000F7E0).
  {
    CHECK(validate_uri_component_text(u"abc", 0, true, true, true));
    CHECK(validate_uri_component_text(u"%41", 1, true, true, true));
    CHECK(!validate_uri_component_text(u"%00", 1, true, true, true));
    CHECK(!validate_uri_component_text(u"%41", 0, true, true, true));
    CHECK(!validate_uri_component_text(u"%zz", 1, true, true, true));
    CHECK(validate_uri_component_text(u"%zz", 1, true, true, false));
    const std::u16string with_nul(u"a\0b", 3);
    CHECK(!validate_uri_component_text(with_nul, 1, true, true, true));
    CHECK(validate_uri_component_text(with_nul, 0, true, true, true));
    CHECK(!validate_uri_component_text(u"a\"b", 4, true, true, true));
    CHECK(validate_uri_component_text(u"a b", 4, true, true, true));
    CHECK(!validate_uri_component_text(std::u16string(1, 0x1F), 4, true,
                                       true, true));
    CHECK(validate_uri_component_text(u"a?b", 4, true, true, true));
  }
  // ValidateComponents' first stage (0x18000F7E0).
  {
    UriComponentView component;  // scheme kind 0, flags 0
    UriValidationFlags f = uri_validation_flags(component);
    CHECK(f.check_percent && f.check_plain && f.reject_bare_percent &&
          f.enter_loop);
    component.scheme_info = 2;  // a kind without percent checking
    f = uri_validation_flags(component);
    CHECK(!f.check_percent && !f.reject_bare_percent);
    CHECK(f.enter_loop);  // the other flag still enters the loop
    component.scheme_info = 0;
    component.flags = 2;  // clears the percent check only
    f = uri_validation_flags(component);
    CHECK(!f.check_percent && f.reject_bare_percent);
    component.flags = 1;  // clears the plain check and the other flag
    f = uri_validation_flags(component);
    CHECK(f.check_percent && !f.check_plain && f.enter_loop);
    component.flags = 4;  // a malformed '%' is tolerated
    f = uri_validation_flags(component);
    CHECK(!f.reject_bare_percent);
  }
  // HexToWord (0x1801511FC) and IsPercentEncodedOctet (0x180151238).
  {
    CHECK(hex_to_word(u'0') == 0);
    CHECK(hex_to_word(u'9') == 9);
    CHECK(hex_to_word(u'A') == 10);
    CHECK(hex_to_word(u'F') == 15);
    CHECK(hex_to_word(u'a') == 10);
    CHECK(hex_to_word(u'f') == 15);
    CHECK(hex_to_word(u'g') == 0xFFFF);
    CHECK(is_percent_encoded_octet(u"%41"));
    CHECK(is_percent_encoded_octet(u"%41x"));
    CHECK(!is_percent_encoded_octet(u"%4"));
    CHECK(!is_percent_encoded_octet(u"%4G"));
    CHECK(!is_percent_encoded_octet(u"abc"));
  }
  // VFormatWorker (0x180357BE0).
  {
    const auto with_nul = [](const char16_t* text) {
      return std::u16string(text) + char16_t(0);
    };
    const auto fresh = [] {
      OutputBuffer o;
      o.remaining = 128;
      o.capacity = 128;
      return o;
    };
    OutputBuffer out = fresh();
    const std::uintptr_t args[2] = {
        reinterpret_cast<std::uintptr_t>(u"hi"), 255};
    CHECK(vformat_worker(0, &out, u"<0s>", args) == 0);
    CHECK(out.text == with_nul(u"hi"));
    out = fresh();
    CHECK(vformat_worker(0, &out, u"a<1x>b", args) == 0);
    CHECK(out.text == with_nul(u"a000000ffb"));  // hex is padded to 8
    out = fresh();
    CHECK(vformat_worker(0, &out, u"<0d>", args) == 0);
    CHECK(!out.text.empty());
    // '<' before a non-digit copies the following character.
    out = fresh();
    CHECK(vformat_worker(0, &out, u"<x", args) == 0);
    CHECK(out.text == with_nul(u"x"));
    // An unknown specifier or a missing '>' fails.
    out = fresh();
    CHECK(vformat_worker(0, &out, u"<0q>", args) == static_cast<int>(0x80004005u));
    out = fresh();
    CHECK(vformat_worker(0, &out, u"<0s", args) == static_cast<int>(0x80004005u));
    // The guid argument is a pointer to the GUID.
    Guid guid;
    guid.data1 = 0x1234;
    guid.data2 = 0x5678;
    const std::uintptr_t guid_args[1] = {
        reinterpret_cast<std::uintptr_t>(&guid)};
    out = fresh();
    CHECK(vformat_worker(0, &out, u"<0g>", guid_args) == 0);
    OutputBuffer direct = fresh();
    CHECK(format_guid(&direct, guid) == 0);
    CHECK(out.text == direct.text + char16_t(0));
    // The resource specifier loads the id-th string of the block.
    const char16_t block[] = {2, u'h', u'i', 3, u'y', u'e', u's', 0};
    FormatRsrcArgument rsrc;
    rsrc.block = block;
    rsrc.id = 1;
    const std::uintptr_t rsrc_args[1] = {
        reinterpret_cast<std::uintptr_t>(&rsrc)};
    out = fresh();
    CHECK(vformat_worker(0, &out, u"<0i>", rsrc_args) == 0);
    CHECK(out.text == with_nul(u"yes"));
    rsrc.id = 0;
    out = fresh();
    CHECK(vformat_worker(0, &out, u"<0i>", rsrc_args) == 0);
    CHECK(out.text == with_nul(u"hi"));
    // A two-digit index selects that argument.
    const std::uintptr_t many[13] = {};
    out = fresh();
    CHECK(vformat_worker(0, &out, u"<12s>", many) == 0);
  }
  // Format (0x180357B80).
  {
    const std::uintptr_t args[1] = {reinterpret_cast<std::uintptr_t>(u"hi")};
    char16_t buffer[32] = {};
    CHECK(format_text(0, buffer, 32, u"<0s>", args) == 0);
    CHECK(u16string(buffer) == u"hi");
    // A plain overlong text fails once the capacity is used up; the partial
    // text is kept and terminated.
    char16_t small[4] = {};
    CHECK(format_text(0, small, 4, u"abcdef", args) != 0);
    CHECK(u16string(small) == u"abc");
  }
  // TryConsumeColorFunction (0x18036A3F0).
  {
    auto tok = [](CssTokenType type, const char16_t* number = u"",
                  const char16_t* text = u"") {
      CssToken t;
      t.type = type;
      t.number_text = number;
      t.string = text;
      return t;
    };
    const CssToken fn = tok(CssTokenType::Function, u"", u"hsl");
    const CssToken zero;
    CssToken zero_number = tok(CssTokenType::Number, u"0");
    CssToken hundred = tok(CssTokenType::Percentage, u"100");
    CssToken fifty = tok(CssTokenType::Percentage, u"50");
    CssToken comma = tok(CssTokenType::Comma);
    CssToken close = tok(CssTokenType::RParen);
    CColorValue color;
    CssTokenStreamModel hsl({fn, zero_number, comma, hundred, comma, fifty,
                             close});
    CHECK(try_consume_color_function(&hsl, 0, &color));
    CHECK(color.type() == ColorType::Hsl);
    CHECK(((color.raw_data() >> 0) & 0xFF) == 255);   // red
    CHECK(((color.raw_data() >> 8) & 0xFF) == 0);     // green
    CHECK(((color.raw_data() >> 16) & 0xFF) == 0);    // blue
    // A 120-degree hue is green.
    CssToken hue120 = tok(CssTokenType::Number, u"120");
    CssTokenStreamModel green({fn, hue120, comma, hundred, comma, fifty,
                               close});
    CHECK(try_consume_color_function(&green, 0, &color));
    CHECK(((color.raw_data() >> 0) & 0xFF) == 0);
    CHECK(((color.raw_data() >> 8) & 0xFF) == 255);
    // hsla takes a clamped alpha.
    const CssToken hsla_fn = tok(CssTokenType::Function, u"", u"hsla");
    CssToken half;
    half.type = CssTokenType::Number;
    half.number_text = u"0.5";
    CssTokenStreamModel hsla({hsla_fn, zero_number, comma, hundred, comma,
                              fifty, comma, half, close});
    CHECK(try_consume_color_function(&hsla, 0, &color));
    CHECK(color.type() == ColorType::Hsla);
    CHECK(color.alpha() == 0.5f);
    // A non-color function, and a missing ')', are rejected.
    const CssToken other = tok(CssTokenType::Function, u"", u"foo");
    CssTokenStreamModel bad_fn({other, close});
    CHECK(!try_consume_color_function(&bad_fn, 0, &color));
    CssTokenStreamModel unclosed({fn, zero_number, comma, hundred, comma,
                                  fifty});
    CHECK(!try_consume_color_function(&unclosed, 0, &color));
  }
  // CBuffer (0x180368AD0 and friends).
  {
    CBufferModel buffer;
    CHECK(buffer.text().empty() && buffer.length() == 0);
    buffer.Append(u"ab");  // grows to 0 + max(0, 2) + 1 = 3
    CHECK(buffer.capacity() == 3);
    buffer.Append(u'c');   // 3 + max(1, 1) + 1 = 5
    CHECK(buffer.capacity() == 5);
    CHECK(buffer.text() == u"abc" && buffer.length() == 3);
    buffer.Set(u"hello");  // 5 + max(2, 5) + 1 = 11
    CHECK(buffer.capacity() == 11 && buffer.text() == u"hello");
    buffer.Set(u"a");      // fits: no growth
    CHECK(buffer.capacity() == 11 && buffer.text() == u"a");
    buffer.Set(u"ab  ");
    buffer.TrimTrailingWhitespace();
    CHECK(buffer.text() == u"ab" && buffer.length() == 2);
    buffer.Set(u"AB");
    buffer.ToLower(0, 2);
    CHECK(buffer.text() == u"ab");
    buffer.ToLower(0, 3);  // beyond the length: unchanged
    CHECK(buffer.text() == u"ab");
    CHECK(buffer.AllocBSTR().has_value() && *buffer.AllocBSTR() == u"ab");
    buffer.Clear();
    CHECK(buffer.length() == 0 && buffer.text().empty());
    CHECK(!buffer.AllocBSTR().has_value());
    // TransferFrom moves the content and zeroes the other.
    CBufferModel other;
    other.Append(u"xy");
    buffer.TransferFrom(&other);
    CHECK(buffer.text() == u"xy");
    CHECK(other.length() == 0 && other.capacity() == 0);
    // SetInitialSize allocates an empty block of that capacity.
    CBufferModel fresh;
    fresh.SetInitialSize(15);
    CHECK(fresh.capacity() == 15 && fresh.length() == 0);
    fresh.Free();
    CHECK(fresh.capacity() == 0);
  }
  // FormatBuffer's unit 23 through a calc holder.
  {
    char16_t buf[32];
    UnitValueStorage v;
    v.unit_type = 23;
    v.int_value = 1;  // holder index
    CssParseTreatment tr;
    CssCalcHolderModel holder;
    holder.elements.resize(2);
    holder.elements[0] = CalcSerializerState();
    holder.elements[0]->text.Set(u"calc(1px)", 9);
    holder.elements[1] = CalcSerializerState();
    holder.elements[1]->text.Set(u"calc(2px)", 9);
    holder.live.insert(0);
    holder.live.insert(1);
    CHECK(format_buffer(buf, 32, v, tr, nullptr, 0, false, &holder) ==
          FormatBufferResult::Ok);
    CHECK(u16string(buf) == u"calc(2px)");
    // An index out of range is reported.
    v.int_value = 2;
    CHECK(format_buffer(buf, 32, v, tr, nullptr, 0, false, &holder) ==
          FormatBufferResult::UnsupportedCalc);
    // A cached null element is also reported.
    holder.elements[1].reset();
    v.int_value = 1;
    CHECK(format_buffer(buf, 32, v, tr, nullptr, 0, false, &holder) ==
          FormatBufferResult::UnsupportedCalc);
    holder.elements[1] = CalcSerializerState();
    holder.elements[1]->text.Set(u"calc(2px)", 9);
    // Without a holder it stays unsupported.
    v.int_value = 0;
    CHECK(format_buffer(buf, 32, v, tr, nullptr, 0, false) ==
          FormatBufferResult::UnsupportedCalc);
    // FormatCStrAppend forwards the holder.
    CStrModel out;
    v.int_value = 1;
    CHECK(format_cstr_append(&out, v, tr, nullptr, 0, false, &holder) ==
          FormatBufferResult::Ok);
    CHECK(u16string(out.text()) == u"calc(2px)");
    // GetCalcFromIndex requires a live index.
    CHECK(get_calc_from_index(holder, 1) != nullptr);
    holder.live.erase(1);
    CHECK(get_calc_from_index(holder, 1) == nullptr);
    CHECK(calc_from_index(holder, 1) != nullptr);  // the cache still has it
  }
  // Css3Calc::GetString (0x18080B8F0 and 0x18080B8B4).
  {
    CalcSerializerState calc;
    CalcStackElement a;
    a.kind = 0;
    a.value.unit_type = 9;
    a.value.is_float = true;
    a.value.float_value = 1.5f;
    CalcStackElement b = a;
    b.value.float_value = 2.5f;
    CalcStackElement add;
    add.kind = 2;
    calc.elements = {a, b, add};
    CUnitInfoFields info;
    CHECK(u16string(get_calc_string(&calc, &info)) == u"calc(4px)");
    CHECK(u16string(get_calc_string(&calc, &info)) == u"calc(4px)");  // cached
    char16_t buffer[128] = {};
    CHECK(get_calc_string_to_buffer(&calc, &info, buffer) == 0);
    CHECK(u16string(buffer) == u"calc(4px)");
    // A unit-8 operand with no CUnitInfo is reported, not dereferenced.
    CalcSerializerState zzz;
    CalcStackElement z;
    z.kind = 0;
    z.value.unit_type = 8;
    z.value.is_float = true;
    z.value.float_value = 1.0f;
    zzz.elements = {z};
    CHECK(get_calc_string(&zzz, nullptr) == nullptr);
    char16_t small[128] = {};
    CHECK(get_calc_string_to_buffer(&zzz, nullptr, small) ==
          static_cast<int>(0x80004005u));
    // With an info supplied the conversion runs.
    CHECK(get_calc_string(&zzz, &info) != nullptr);
  }
  // NumberFromString (0x18036C520), the whole path with the gate and the
  // legacy unit adjustment.
  {
    CssParseTreatment tr;
    UnitValueStorage out;
    // A zero treatment falls back to px through the legacy block.
    CHECK(number_from_string(&out, u"12px", tr) == 0);
    CHECK(out.unit_type == 9 && out.int_value == 1200);
    // A legacy value keeps the parsed unit.
    tr.legacy_value = 6;  // em
    CHECK(number_from_string(&out, u"12em", tr) == 0);
    CHECK(out.unit_type == 6 && out.int_value == 1200);
    tr.legacy_value = 10;  // %
    CHECK(number_from_string(&out, u"50%", tr) == 0);
    CHECK(out.unit_type == 10 && out.int_value == 5000);
    // The enum fallback for text with no digits.
    EnumDesc desc;
    desc.entries.push_back(EnumDescEntry{u"red", 3, 7});
    tr = CssParseTreatment{};
    tr.enum_desc = &desc;
    CHECK(number_from_string(&out, u"red", tr) == 0);
    CHECK(out.unit_type == 15 && out.int_value == 7);
    // treatment+41 bit 2 makes a dispatched unit an error.
    tr = CssParseTreatment{};
    tr.flags41 = 4;
    CHECK(number_from_string(&out, u"50%", tr) ==
          static_cast<int>(0x80070057u));
    // A negative treatment byte 40 takes the quirks dispatch, keeping px.
    tr = CssParseTreatment{};
    tr.flags40 = 0x80;
    CHECK(number_from_string(&out, u"12px", tr) == 0);
    CHECK(out.unit_type == 9 && out.int_value == 1200);
    // A float-stored value.
    tr = CssParseTreatment{};
    UnitValueStorage fout;
    fout.is_float = true;
    CHECK(number_from_string(&fout, u"12px", tr) == 0);
    CHECK(fout.unit_type == 9 && fout.float_value == 12.0f);
  }
  // NumberFromString's value assembly (0x18036C520).
  {
    const CssUnitInfo* const* order = nullptr;
    unsigned count = 0;
    order = css_unit_search_order(&count);
    CssParseTreatment treatment;
    char16_t buffer[129];
    auto run = [&](const char16_t* text, bool is_float, UnitValueStorage* out) {
      NumericValueParseContext ctx;
      for (int i = 0; i < 129; ++i) buffer[i] = 0;
      ctx.buffer = buffer;
      ctx.capacity = 129;
      const int rc = parse_value_and_type(text, order, count, treatment,
                                          is_float, false, &ctx);
      if (rc < 0) return rc;
      *out = UnitValueStorage{};
      out->is_float = is_float;
      return number_from_string_value(out, &ctx, treatment);
    };
    UnitValueStorage out;
    CHECK(run(u"12px", false, &out) == 0);
    CHECK(out.unit_type == 9 && out.int_value == 1200);
    CHECK(run(u"50%", false, &out) == 0);
    CHECK(out.unit_type == 10 && out.int_value == 5000);
    CHECK(run(u"-5px", false, &out) == 0);
    CHECK(out.unit_type == 9 && out.int_value == -500);
    CHECK(run(u"0px", false, &out) == 0);
    CHECK(out.unit_type == 9 && out.int_value == 0);
    // The float path goes to SetFloatFromString.
    CHECK(run(u"12px", true, &out) == 0);
    CHECK(out.unit_type == 9 && out.float_value == 12.0f);
    // A '.' is only in the buffer for a float value; an int scan stops there,
    // so "1.5em" keeps the integer part scaled (150).
    CHECK(run(u"1.5em", false, &out) == 0);
    CHECK(out.unit_type == 6 && out.int_value == 150);
  }
  // GetStringRepresentation (0x18030411C).
  {
    char16_t buffer[129];
    NumericValueParseContext ctx;
    auto setup = [&](const char16_t* text, int digit_count, int buffer_len,
                     int exponent, int neg, int unit) {
      for (int i = 0; i < 129; ++i) buffer[i] = 0;
      std::size_t n = 0;
      while (text[n] != 0 && n < 128) { buffer[n] = text[n]; ++n; }
      ctx = NumericValueParseContext();
      ctx.buffer = buffer;
      ctx.capacity = 129;
      ctx.unit_type = static_cast<unsigned char>(unit);
      ctx.digit_count = digit_count;
      ctx.buffer_len = buffer_len;
      ctx.exponent = exponent;
      ctx.neg_exponent = neg;
    };
    const char16_t* string = nullptr;
    bool nonempty = false;
    int truncated = 0;
    setup(u"123", 3, 3, 0, 0, 9);
    CHECK(get_string_representation(&ctx, 2, &string, &nonempty, &truncated) == 0);
    CHECK(nonempty && u16string(string) == u"12300");
    CHECK(truncated == 0);
    setup(u"125967", 2, 6, 0, 0, 9);
    CHECK(get_string_representation(&ctx, 2, &string, &nonempty, &truncated) == 0);
    CHECK(truncated == 1);
    CHECK(nonempty && u16string(string) == u"1259");
    setup(u"123456", 2, 6, 3, 0, 9);
    CHECK(get_string_representation(&ctx, 2, &string, &nonempty, &truncated) == 0);
    CHECK(ctx.exponent == 1);  // the adjustment is written back
    setup(u"000", 3, 3, 0, 0, 0);
    CHECK(get_string_representation(&ctx, 0, &string, &nonempty, &truncated) == 0);
    // The zero-skip stops on the last '0', which is still non-empty.
    CHECK(nonempty && u16string(string) == u"0");
  }
  // NumberFromString's buffer preparation (0x18036C520).
  {
    auto run = [](int unit, int digit_count, int buffer_len, int exponent,
                  int neg_exponent, const char16_t* text,
                  NumericValueParseContext* ctx) {
      for (int i = 0; i < 129; ++i) ctx->buffer[i] = 0;
      std::size_t n = 0;
      while (text[n] != 0 && n < 128) { ctx->buffer[n] = text[n]; ++n; }
      ctx->capacity = 129;
      ctx->unit_type = static_cast<unsigned char>(unit);
      ctx->digit_count = digit_count;
      ctx->buffer_len = buffer_len;
      ctx->exponent = exponent;
      ctx->neg_exponent = neg_exponent;
      return prepare_number_buffer(ctx);
    };
    char16_t buffer[129];
    NumericValueParseContext ctx;
    ctx.buffer = buffer;
    // px (2 decimals), 3 digits: the index is 5 and the buffer is zero-padded.
    NumberBufferPreparation r = run(9, 3, 3, 0, 0, u"123", &ctx);
    CHECK(r.truncated_digits == 0);
    CHECK(r.remaining_exponent == 0);
    CHECK(r.digit_start == 0);
    CHECK(u16string(ctx.buffer) == u"12300");
    // A positive exponent extends the decimals and leaves the rest.
    r = run(9, 2, 6, 3, 0, u"123456", &ctx);
    CHECK(r.remaining_exponent == 1);
    CHECK(u16string(ctx.buffer) == u"123456");
    // A negative exponent is not applied here.
    r = run(9, 2, 6, 3, 1, u"123456", &ctx);
    CHECK(r.remaining_exponent == 3);
    // Truncated digits are counted from the index.
    r = run(9, 2, 6, 0, 0, u"125967", &ctx);
    CHECK(r.truncated_digits == 1);
    CHECK(u16string(ctx.buffer) == u"1259");
    // Leading zeros are skipped down to one.
    r = run(0, 4, 4, 0, 0, u"0005", &ctx);
    CHECK(r.digit_start == 3);
    CHECK(ctx.buffer[r.digit_start] == u'5');
    r = run(0, 3, 3, 0, 0, u"000", &ctx);
    CHECK(ctx.buffer[r.digit_start] == u'0');
  }
  // TryConsumeTypedValue<CUnitValue> (0x1802D6554).
  {
    EnumDesc desc;
    desc.entries.push_back(EnumDescEntry{u"red", 3, 7});
    desc.entries.push_back(EnumDescEntry{u"blue", 4, 9});
    CssParseTreatment treatment;
    treatment.enum_desc = &desc;
    UnitValueStorage value;
    // A pre-filled buffer skips collection and parses as an enum ident.
    u16string buffer = u"red";
    CssTokenStreamModel empty_stream({});
    CHECK(try_consume_typed_unit_value(&empty_stream, &buffer, treatment, 0,
                                      &value, u""));
    CHECK(value.unit_type == 15 && value.int_value == 7);
    // An empty buffer collects the stream's ident first.
    CssToken ident;
    ident.type = CssTokenType::Ident;
    ident.string = u"blue";
    CssTokenStreamModel stream({ident});
    u16string empty;
    UnitValueStorage value2;
    CHECK(try_consume_typed_unit_value(&stream, &empty, treatment, 0, &value2,
                                      u""));
    CHECK(value2.unit_type == 15 && value2.int_value == 9);
    // A numeric token now goes through the ported NumberFromString.
    CssToken number;
    number.type = CssTokenType::Number;
    number.number_text = u"12";
    CssTokenStreamModel num_stream({number});
    u16string num_buffer;
    UnitValueStorage value3;
    CHECK(try_consume_typed_unit_value(&num_stream, &num_buffer, treatment, 0,
                                      &value3, u""));
    CHECK(value3.unit_type == 9 && value3.int_value == 1200);
    // A delimiter cannot be collected.
    CssToken delim;
    delim.type = CssTokenType::Delim;
    CssTokenStreamModel delim_stream({delim});
    u16string delim_buffer;
    CHECK(!try_consume_typed_unit_value(&delim_stream, &delim_buffer, treatment,
                                       0, &value3, u""));
  }
  // TryConsumeReducibleFunctionValue (0x1808327F4).
  {
    auto tok = [](CssTokenType type, const char16_t* text = u"") {
      CssToken t;
      t.type = type;
      t.string = text;
      return t;
    };
    CssParseTreatment treatment;
    UnitValueStorage value;
    // calc(2) reduces to the single value 2.
    CssToken fn = tok(CssTokenType::Function, u"calc");
    CssToken number;
    number.type = CssTokenType::Number;
    number.number_text = u"2";
    CssToken close;
    close.type = CssTokenType::RParen;
    CssTokenStreamModel stream({fn, number, close});
    u16string buffer;
    CHECK(try_consume_reducible_function_value(&stream, &buffer, treatment,
                                              &value, u"calc(2)"));
    // assignment_helper into the default int-typed value: round(2 * 10000).
    CHECK(value.unit_type == 12 && value.int_value == 20000);
    // A non-calc function is rejected.
    CssToken rgb = tok(CssTokenType::Function, u"rgb");
    CssTokenStreamModel rgb_stream({rgb, number, close});
    u16string rgb_buffer;
    CHECK(!try_consume_reducible_function_value(&rgb_stream, &rgb_buffer,
                                                treatment, &value, u"rgb(2)"));
    // A dangling operator is rejected by validation.
    CssToken plus;
    plus.type = CssTokenType::Plus;
    plus.raw_start = 6;  // 'calc(2+)': the '+' is at index 6
    plus.raw_length = 1;
    CssTokenStreamModel bad({fn, number, plus, close});
    u16string bad_buffer;
    CHECK(collect_one_component_into_buffer(&bad, &bad_buffer, u"calc(2+)"));
    CHECK(bad_buffer == u"calc(2+)");
    CalcSerializerState diag;
    CHECK(create_calc_from_text(u"calc(2+)", treatment, &diag) ==
          static_cast<int>(0x80070057u));
    CHECK(!try_consume_reducible_function_value(&bad, &bad_buffer, treatment,
                                                &value, u"calc(2+)"));
    // A non-function token is rejected.
    CssTokenStreamModel ident({tok(CssTokenType::Ident, u"calc")});
    u16string ident_buffer;
    CHECK(!try_consume_reducible_function_value(&ident, &ident_buffer,
                                                treatment, &value, u""));
  }
  // TryConsumeUnitValueOrReducibleFunction (0x18036A8B0).
  {
    EnumDesc desc;
    desc.entries.push_back(EnumDescEntry{u"red", 3, 7});
    CssParseTreatment treatment;
    treatment.enum_desc = &desc;
    // An ident goes to the typed-value path.
    CssToken ident;
    ident.type = CssTokenType::Ident;
    ident.string = u"red";
    CssTokenStreamModel ident_stream({ident});
    u16string buffer;
    UnitValueStorage value;
    CHECK(try_consume_unit_value_or_reducible_function(
              &ident_stream, &buffer, treatment, 0, &value, u"") ==
          UnitValueConsumeResult::Consumed);
    CHECK(value.unit_type == 15 && value.int_value == 7);
    // A percentage's full text carries the '%', so a non-numeric one does
    // not match the enum descriptor ("red%").
    CssToken percentage;
    percentage.type = CssTokenType::Percentage;
    percentage.number_text = u"red";
    CssTokenStreamModel pct_stream({percentage});
    u16string pct_buffer;
    UnitValueStorage pct_value;
    CHECK(try_consume_unit_value_or_reducible_function(
              &pct_stream, &pct_buffer, treatment, 0, &pct_value, u"") ==
          UnitValueConsumeResult::Rejected);
    // A numeric text goes through NumberFromString, and treatment+40 bit 3
    // sets the float flag first.
    CssToken number;
    number.type = CssTokenType::Number;
    number.number_text = u"12";
    CssTokenStreamModel num_stream({number});
    u16string num_buffer;
    UnitValueStorage num_value;
    treatment.flags40 = 8;
    CHECK(try_consume_unit_value_or_reducible_function(
              &num_stream, &num_buffer, treatment, 0, &num_value, u"") ==
          UnitValueConsumeResult::Consumed);
    CHECK(num_value.is_float);
    CHECK(num_value.float_value == 12.0f);
    treatment.flags40 = 0;
    // An int value is scaled by the unit: 12 with the legacy default px.
    CssToken number2;
    number2.type = CssTokenType::Number;
    number2.number_text = u"12";
    CssTokenStreamModel num_stream2({number2});
    u16string num_buffer2;
    UnitValueStorage num_value2;
    CHECK(try_consume_unit_value_or_reducible_function(
              &num_stream2, &num_buffer2, treatment, 0, &num_value2, u"") ==
          UnitValueConsumeResult::Consumed);
    CHECK(num_value2.unit_type == 9 && num_value2.int_value == 1200);
    // An unbalanced function fails to collect and is rejected.
    CssToken fn;
    fn.type = CssTokenType::Function;
    fn.string = u"rgb";
    CssTokenStreamModel fn_stream({fn});
    u16string fn_buffer;
    CHECK(try_consume_unit_value_or_reducible_function(
              &fn_stream, &fn_buffer, treatment, 0, &num_value, u"") ==
          UnitValueConsumeResult::Rejected);
    // A delimiter is rejected.
    CssToken delim;
    delim.type = CssTokenType::Delim;
    CssTokenStreamModel delim_stream({delim});
    u16string delim_buffer;
    CHECK(try_consume_unit_value_or_reducible_function(
              &delim_stream, &delim_buffer, treatment, 0, &num_value, u"") ==
          UnitValueConsumeResult::Rejected);
  }
  // CssToken::StringSpan (0x180438060).
  {
    CssToken t;
    t.string = u"abc";
    CHECK(string_span(t, u"") == u"abc");  // the decoded string wins
    CssToken raw;
    raw.raw_start = 1;
    raw.raw_length = 3;
    CHECK(string_span(raw, u"xyz12") == u"yz1");  // the raw source span
    CHECK(string_span(raw, u"x").empty());        // out of range
  }
  // ParseColorValue (0x1800E7044) and TryConsumeColorValue (0x18043B5DC).
  {
    auto tok = [](CssTokenType type) {
      CssToken t;
      t.type = type;
      return t;
    };
    CColorValue color;
    // Leading whitespace is skipped, then the ident is consumed.
    CssToken ws = tok(CssTokenType::Whitespace);
    CssToken ident = tok(CssTokenType::Ident);
    ident.string = u"red";
    CssTokenStreamModel stream({ws, ident});
    CHECK(parse_color_value(&stream, 0, &color) == ColorValueResult::Consumed);
    CHECK(stream.at_end());
    // A hash and a hash id are text colors.
    CssToken hash = tok(CssTokenType::Hash);
    hash.string = u"ff0000";
    CssTokenStreamModel hash_stream({hash});
    CHECK(parse_color_value(&hash_stream, 0, &color) ==
          ColorValueResult::Consumed);
    CssToken hash_id = tok(CssTokenType::HashId);
    hash_id.string = u"00ff00";
    CssTokenStreamModel id_stream({hash_id});
    CHECK(parse_color_value(&id_stream, 0, &color) ==
          ColorValueResult::Consumed);
    // A number needs flags bit 0.
    CssToken number = tok(CssTokenType::Number);
    number.number_text = u"12";
    CssTokenStreamModel num_stream({number});
    CHECK(parse_color_value(&num_stream, 0, &color) ==
          ColorValueResult::Rejected);
    CHECK(!num_stream.at_end());  // not consumed
    CHECK(parse_color_value(&num_stream, 1, &color) !=
          ColorValueResult::Consumed ||
          num_stream.at_end());
    // A color function is consumed.
    CssToken fn = tok(CssTokenType::Function);
    fn.string = u"rgb";
    CssToken zero = tok(CssTokenType::Number);
    zero.number_text = u"0";
    CssToken comma = tok(CssTokenType::Comma);
    CssToken close = tok(CssTokenType::RParen);
    CssTokenStreamModel fn_stream({fn, zero, comma, zero, comma, zero, close});
    CHECK(parse_color_value(&fn_stream, 0, &color) ==
          ColorValueResult::Consumed);
    CHECK(color.type() == ColorType::Rgb);
    CHECK(color.raw_data() == 0x10000000u);  // black, type 16
    // A non-calc function is rejected, and so is a delimiter.
    CssToken other = tok(CssTokenType::Function);
    other.string = u"foo";
    CssTokenStreamModel other_stream({other, close});
    CHECK(parse_color_value(&other_stream, 0, &color) ==
          ColorValueResult::Rejected);
    CssTokenStreamModel delim_stream({tok(CssTokenType::Delim)});
    CHECK(parse_color_value(&delim_stream, 0, &color) ==
          ColorValueResult::Rejected);
  }
  // BufferValueTokens (0x18036DF20).
  {
    auto buffer = [](const char16_t* input, CssTokenType initial) {
      CssTokenizer tokenizer;
      tokenizer.init(input);
      CssTokenStreamModel stream({});
      stream.buffer_value_tokens(&tokenizer, initial);
      return stream;
    };
    // A ';' at the same depth ends the buffer (it is not included).
    CssTokenStreamModel semi = buffer(u"a;b", CssTokenType::RParen);
    CHECK(semi.tokens().size() == 2);  // a, EOF
    CHECK(semi.tokens()[0].type == CssTokenType::Ident);
    CHECK(semi.last_type() == CssTokenType::EndOfFile);
    // '!' ends it too.
    CssTokenStreamModel bang = buffer(u"a!b", CssTokenType::RParen);
    CHECK(bang.tokens().size() == 2);
    // A plain run keeps every token and appends EndOfFile.
    CssTokenStreamModel plain = buffer(u"abc", CssTokenType::RParen);
    CHECK(plain.tokens().size() == 2);  // the ident and the EOF
    CHECK(plain.tokens()[0].string == u"abc");
    // A var function is recorded.
    CssTokenStreamModel var = buffer(u"var(--x)", CssTokenType::RParen);
    CHECK(var.saw_var_function());
    CssTokenStreamModel novar = buffer(u"rgb(1)", CssTokenType::RParen);
    CHECK(!novar.saw_var_function());
    // The initial type ends the buffer at one less depth.
    CssTokenStreamModel grouped = buffer(u"(a)b", CssTokenType::RParen);
    CHECK(grouped.tokens().size() >= 2);
  }
  // CssValueStringReader::Initialize (0x18042E68C).
  {
    CssTokenStreamModel stream({});
    CHECK(initialize_string_reader(&stream, u"calc(2)"));
    CHECK(stream.current_type() == CssTokenType::Function);
    CHECK(initialize_string_reader(&stream, u""));  // the empty text also ends
    CHECK(stream.current_type() == CssTokenType::EndOfFile);
  }
  // TryConsumeCommaSeparator (0x180369070).
  {
    auto tok = [](CssTokenType type) {
      CssToken t;
      t.type = type;
      return t;
    };
    CssTokenStreamModel direct({tok(CssTokenType::Comma),
                                tok(CssTokenType::Number)});
    CHECK(try_consume_comma_separator(&direct));
    CHECK(direct.current_type() == CssTokenType::Number);
    CssTokenStreamModel spaced({tok(CssTokenType::Whitespace),
                                tok(CssTokenType::Comma)});
    CHECK(try_consume_comma_separator(&spaced));
    CssTokenStreamModel none({tok(CssTokenType::Number)});
    CHECK(!try_consume_comma_separator(&none));
    CssTokenStreamModel space_then_number({tok(CssTokenType::Whitespace),
                                           tok(CssTokenType::Number)});
    CHECK(!try_consume_comma_separator(&space_then_number));
    CssTokenStreamModel empty({});
    CHECK(!try_consume_comma_separator(&empty));
  }
  // CollectOneComponentIntoBuffer (0x180369470).
  {
    auto tok = [](CssTokenType type) {
      CssToken t;
      t.type = type;
      return t;
    };
    u16string buffer;
    // A number.
    {
      CssToken t = tok(CssTokenType::Number);
      t.number_text = u"12";
      CssTokenStreamModel stream({t});
      CHECK(collect_one_component_into_buffer(&stream, &buffer, u""));
      CHECK(buffer == u"12");
    }
    // Minus is kept, plus is dropped; both require a following number.
    {
      CssToken minus = tok(CssTokenType::Minus);
      minus.raw_start = 0;
      minus.raw_length = 1;
      CssToken number = tok(CssTokenType::Number);
      number.number_text = u"5";
      CssTokenStreamModel stream({minus, number});
      CHECK(collect_one_component_into_buffer(&stream, &buffer, u"-5"));
      CHECK(buffer == u"-5");
    }
    {
      CssToken plus = tok(CssTokenType::Plus);
      CssToken number = tok(CssTokenType::Number);
      number.number_text = u"5";
      CssTokenStreamModel stream({plus, number});
      CHECK(collect_one_component_into_buffer(&stream, &buffer, u""));
      CHECK(buffer == u"5");
    }
    {
      CssToken minus = tok(CssTokenType::Minus);
      minus.raw_start = 0;
      minus.raw_length = 1;
      CssToken ident = tok(CssTokenType::Ident);
      ident.string = u"x";
      CssTokenStreamModel stream({minus, ident});
      buffer = u"stale";
      CHECK(!collect_one_component_into_buffer(&stream, &buffer, u"-"));
      CHECK(buffer.empty());
    }
    // Hash and hash id.
    {
      CssToken hash = tok(CssTokenType::Hash);
      hash.string = u"abc";
      CssTokenStreamModel stream({hash});
      CHECK(collect_one_component_into_buffer(&stream, &buffer, u""));
      CHECK(buffer == u"#abc");
      CssToken id = tok(CssTokenType::HashId);
      id.string = u"id";
      CssTokenStreamModel stream2({id});
      CHECK(collect_one_component_into_buffer(&stream2, &buffer, u""));
      CHECK(buffer == u"#id");
    }
    // A url.
    {
      CssToken url = tok(CssTokenType::Uri);
      url.string = u"a.png";
      CssTokenStreamModel stream({url});
      CHECK(collect_one_component_into_buffer(&stream, &buffer, u""));
      CHECK(buffer == u"url(a.png)");
    }
    // A function with a whitespace and a nested paren: rgb(1, 2).
    {
      CssToken fn = tok(CssTokenType::Function);
      fn.string = u"rgb";
      CssToken one = tok(CssTokenType::Number);
      one.number_text = u"1";
      CssToken comma = tok(CssTokenType::Comma);
      comma.raw_start = 5;
      comma.raw_length = 1;
      CssToken ws = tok(CssTokenType::Whitespace);
      CssToken two = tok(CssTokenType::Number);
      two.number_text = u"2";
      CssToken close = tok(CssTokenType::RParen);
      CssTokenStreamModel stream({fn, one, comma, ws, two, close});
      CHECK(collect_one_component_into_buffer(&stream, &buffer, u"rgb(1, 2)"));
      CHECK(buffer == u"rgb(1, 2)");
    }
    // An unbalanced function fails and clears the buffer.
    {
      CssToken fn = tok(CssTokenType::Function);
      fn.string = u"rgb";
      CssToken one = tok(CssTokenType::Number);
      one.number_text = u"1";
      CssTokenStreamModel stream({fn, one});
      buffer = u"stale";
      CHECK(!collect_one_component_into_buffer(&stream, &buffer, u""));
      CHECK(buffer.empty());
    }
    // A delimiter is not a component.
    {
      CssTokenStreamModel stream({tok(CssTokenType::Delim)});
      CHECK(!collect_one_component_into_buffer(&stream, &buffer, u""));
    }
  }
  // AddPseudoFromPartMap's table lookup (0x18034E950).
  {
    const char16_t* names[3] = {u"first", u"dEf", u"last"};
    CHECK(find_pseudo_map_index(u"FIRST", names, 3) == 0);
    CHECK(find_pseudo_map_index(u"Def", names, 3) == 1);  // case-folded
    CHECK(find_pseudo_map_index(u"last", names, 3) == 2);
    CHECK(find_pseudo_map_index(u"missing", names, 3) == -1);
    // A prefix or a longer name does not match.
    CHECK(find_pseudo_map_index(u"fir", names, 3) == -1);
    CHECK(find_pseudo_map_index(u"firstx", names, 3) == -1);
    // The fold is accepted only when the table name's code unit is a letter:
    // '@' (0x40) vs '`' (0x60) differs by 0x20 but '@' is not a letter.
    const char16_t* punct[1] = {u"@"};
    CHECK(find_pseudo_map_index(u"`", punct, 1) == -1);
    const char16_t* letter[1] = {u"a"};
    CHECK(find_pseudo_map_index(u"A", letter, 1) == 0);
  }
  // CBase::FindPropDescForName (0x18034A320), the aggregate search.
  {
    const void* names[3] = {u"pd", u"foo", nullptr};
    VTableDescView target;
    target.hash = hash_string_ci(u"foo", 0);
    target.data = names;
    target.flags = 1u << 26;  // name from data[1], owner-1 descriptor data[0]
    const VTableDescView* buckets[2] = {nullptr, nullptr};
    buckets[target.hash % 2] = &target;
    AssocArrayVTableModel table;
    table.entries = buckets;
    table.bucket_count = 2;
    const AssocArrayVTableModel* aggregate[2] = {&table, nullptr};
    CHECK(find_prop_desc_in_aggregate_ci(aggregate, u"foo") == &target);
    CHECK(find_prop_desc_in_aggregate_ci(aggregate, u"FOO") == &target);  // Ci
    CHECK(find_prop_desc_in_aggregate_ci(aggregate, u"bar") == nullptr);
    // Without the owner-1 flag there is no property descriptor.
    VTableDescView no_owner = target;
    no_owner.flags = 1u << 27;
    buckets[target.hash % 2] = &no_owner;
    CHECK(find_prop_desc_in_aggregate_ci(aggregate, u"foo") == nullptr);
  }
  // CPtrBagVTableAggregate::GetCs (0x18034E170).
  {
    // A descriptor that names "foo" for owner 0 and is OM version 1.
    const void* names[3] = {u"pd", u"foo", nullptr};
    VTableDescView target;
    target.hash = 5;
    target.data = names;
    target.flags = (1u << 27) | (1u << 20);
    // A first table without the name, then one with it.
    const VTableDescView* buckets0[2] = {nullptr, nullptr};
    AssocArrayVTableModel table0;
    table0.entries = buckets0;
    table0.bucket_count = 2;
    const VTableDescView* buckets1[2] = {nullptr, &target};
    AssocArrayVTableModel table1;
    table1.entries = buckets1;
    table1.bucket_count = 2;
    const AssocArrayVTableModel* aggregate[3] = {&table0, &table1, nullptr};
    unsigned index = 99;
    CHECK(get_cs(aggregate, u"foo", 5, 0, 1, &index) == &target);
    CHECK(index == 1);
    // Owner 1 has no descriptor (bit 26 is clear), so nothing is found.
    index = 99;
    CHECK(get_cs(aggregate, u"foo", 5, 1, 1, &index) == nullptr);
    // The lookup is case-sensitive.
    CHECK(get_cs(aggregate, u"FOO", 5, 0, 1, &index) == nullptr);
  }
  // CssToken::CopyFrom (0x180370500) and EnsureStringBuffered (0x1802C4914).
  {
    CssToken source;
    source.type = CssTokenType::Ident;
    source.string = u"abc";
    source.number_text = u"12";
    source.raw_start = 2;
    source.raw_length = 3;
    source.flags = 0x0B;  // bits 0, 1 and 3
    CssToken target;
    target.flags = 0x10;  // a bit that must be kept
    target.copy_from(source);
    CHECK(target.type == CssTokenType::Ident);
    CHECK(target.string == u"abc" && target.number_text == u"12");
    CHECK(target.raw_start == 2 && target.raw_length == 3);
    CHECK(target.flags == 0x1B);  // 0x10 kept, 0x0B merged
    // EnsureStringBuffered only changes the flag in the port.
    CssToken token;
    token.ensure_string_buffered();  // bit 0 clear: nothing
    CHECK(token.flags == 0);
    token.flags = 1u;
    token.ensure_string_buffered();
    CHECK(token.flags == 9u);
    token.ensure_string_buffered();
    CHECK(token.flags == 9u);
  }
  // _wcsnzequal (0x18034A6E0), _7csnziequal (0x18034B2A0) and
  // CAssocArrayVTable::AssocFromString (0x18034E218).
  {
    CHECK(names_equal_exact(u"abc", u"abc"));
    CHECK(!names_equal_exact(u"abcd", u"abc"));  // the candidate is shorter
    CHECK(!names_equal_exact(u"abc", u"abcd"));  // and longer
    CHECK(!names_equal_exact(u"abc", u"abd"));
    CHECK(names_equal_ci(u"AbC", u"aBc"));
    CHECK(!names_equal_ci(u"a_c", u"a1c"));  // not a case pair
    // A hash table of 4 buckets; hash 5 starts at index 1 with step 1.
    const void* first_names[3] = {nullptr, u"other", nullptr};
    VTableDescView first;
    first.hash = 6;  // same probe chain, different hash
    first.data = first_names;
    first.flags = 1u << 27;  // VTableDescToString reads names[1]
    const void* target_names[3] = {nullptr, u"foo", nullptr};
    VTableDescView target;
    target.hash = 5;
    target.data = target_names;
    target.flags = 1u << 27;
    // Probe order from index 1 with step 1: 1, 0, 3, 2.
    const VTableDescView* buckets[4] = {&target, &first, nullptr, nullptr};
    AssocArrayVTableModel table;
    table.entries = buckets;
    table.bucket_count = 4;
    table.mask = 0;
    CHECK(assoc_from_string(table, u"foo", 5, false) == &target);
    CHECK(assoc_from_string(table, u"bar", 5, false) == nullptr);
    CHECK(assoc_from_string(table, u"FOO", 5, true) == &target);
    CHECK(assoc_from_string(table, u"FOO", 5, false) == nullptr);
  }
  // CPtrBagVTable::CIterator Start/Next (0x1804DFA84/0x1804DF958) and
  // CPtrBagVTableAggregate::CIterator Item/Next (0x1801FDE7C/0x1804DF8FC).
  {
    PtrBagEntryView e0;
    e0.descriptor = u"entry0";
    e0.counts = (7u << 12) | 3u;
    const PtrBagEntryView* entries[4096] = {};
    entries[0] = &e0;
    PtrBagVTableModel bag;
    bag.entries = entries;
    bag.owner0_start = 0;
    bag.owner1_start = 0;
    PtrBagIterator inner;
    ptr_bag_iterator_start(&inner, 0, &bag);
    CHECK(inner.index == 0);
    ptr_bag_iterator_next(&inner);
    CHECK(inner.index == 7);  // owner 0 reads the high bits
    inner.index = 0;
    inner.owner = 1;
    ptr_bag_iterator_next(&inner);
    CHECK(inner.index == 3);  // owner 1 reads the low bits
    bag.owner1_start = 5;
    ptr_bag_iterator_start(&inner, 1, &bag);
    CHECK(inner.index == 5);
    // Item reads the inner iterator's bag entry.
    const PtrBagVTableModel* aggregate[2] = {&bag, nullptr};
    PtrBagAggregateIterator outer;
    outer.aggregate = aggregate;
    outer.inner.bag = &bag;
    outer.inner.index = 0;
    CHECK(ptr_bag_aggregate_iterator_item(outer) == u"entry0");
    outer.aggregate = nullptr;
    CHECK(ptr_bag_aggregate_iterator_item(outer) == nullptr);
    // Next moves to the next bag once the inner index hits the 4095 sentinel.
    PtrBagEntryView sentinel;
    sentinel.counts = 0xFFFu << 12;  // owner 0 stays at 4095
    entries[4095] = &sentinel;
    PtrBagVTableModel bag2;
    bag2.entries = entries;
    bag2.owner0_start = 3;
    const PtrBagVTableModel* aggregate2[3] = {&bag, &bag2, nullptr};
    PtrBagAggregateIterator outer2;
    outer2.aggregate = aggregate2;
    outer2.inner.bag = &bag;
    outer2.inner.index = 4095;
    outer2.owner = 0;
    ptr_bag_aggregate_iterator_next(&outer2);
    CHECK(outer2.aggregate_index == 1);
    CHECK(outer2.inner.index == 3);
  }
  // VTABLEDESC::FastGetPropDesc (0x1804DF9D8).
  {
    const void* inner[2] = {u"zero", u"one"};
    const void* names[1] = {u"first"};
    VTableDescView desc;
    desc.data = names;
    CHECK(fast_get_prop_desc(desc, 0) == names[0]);
    const void* outer[1] = {inner};  // data[0] points at the inner array
    desc.data = outer;
    desc.flags = 1u << 28;
    CHECK(fast_get_prop_desc(desc, 0) == inner[0]);
    CHECK(fast_get_prop_desc(desc, 1) == inner[1]);
  }
  // CPtrBagVTable::VTableDescToOMVersionedDesc (0x18034A530).
  {
    VTableDescView c;
    c.flags = 5u << 20;  // version 5
    VTableDescView b;
    b.flags = 3u << 20;  // version 3
    b.next = &c;
    VTableDescView a;
    a.flags = 1u << 20;  // version 1
    a.next = &b;
    CHECK(vtable_desc_to_om_versioned_desc(&a, 3) == &b);
    CHECK(vtable_desc_to_om_versioned_desc(&a, 4) == &b);
    CHECK(vtable_desc_to_om_versioned_desc(&a, 0) == &a);  // 0 means 1
    CHECK(vtable_desc_to_om_versioned_desc(&a, 2) == &a);
    CHECK(vtable_desc_to_om_versioned_desc(&a, 6) == &c);
    VTableDescView none;  // version 0 returns it unchanged
    CHECK(vtable_desc_to_om_versioned_desc(&none, 3) == &none);
    CHECK(vtable_desc_to_om_versioned_desc(nullptr, 3) == nullptr);
  }
  // VTABLEDESC::SlowGetPropDesc (0x18034A740).
  {
    const void* inner[2] = {u"zero", u"one"};
    const void* names[3] = {u"first", nullptr, nullptr};
    VTableDescView desc;
    desc.data = names;
    CHECK(slow_get_prop_desc(desc, 0) == nullptr);  // no flag
    desc.flags = 1u << 27;
    CHECK(slow_get_prop_desc(desc, 0) == names[0]);
    CHECK(slow_get_prop_desc(desc, 1) == nullptr);
    desc.flags = 1u << 26;
    CHECK(slow_get_prop_desc(desc, 0) == nullptr);
    CHECK(slow_get_prop_desc(desc, 1) == names[0]);
    // Bit 28 indirects: owner 0 is the first inner entry, owner 1 the second.
    const void* outer[1] = {inner};
    desc.data = outer;
    desc.flags = 1u << 28;
    CHECK(slow_get_prop_desc(desc, 0) == inner[0]);
    CHECK(slow_get_prop_desc(desc, 1) == inner[1]);
    CHECK(slow_get_prop_desc(desc, 2) == nullptr);
  }
  // GetFontHeightInTwips (0x180158CF0).
  {
    FontSizeContextValues context;
    context.font_height = 16;
    context.ex_height = 8;
    context.ch_width = 4;
    // Units 8..19 are 1.
    CHECK(get_font_height_in_twips(9, 0, 100, nullptr) == 1);
    CHECK(get_font_height_in_twips(19, 0, 100, nullptr) == 1);
    // em: the HTML size table path for an html-sized height.
    CHECK(get_font_height_in_twips(6, 0x20, 240, nullptr) == 200);
    // em without the html-size flags is the raw height.
    CHECK(get_font_height_in_twips(6, 0, 240, nullptr) == 240);
    // ex and ch use the context.
    CHECK(get_font_height_in_twips(7, 0, 32, &context) == 32);
    CHECK(get_font_height_in_twips(20, 0, 32, &context) == 8);
    CHECK(get_font_height_in_twips(7, 0, 32, nullptr) == 0);
    CHECK(get_font_height_in_twips(20, 0, 32, nullptr) == 0);
    // Other units are 1.
    CHECK(get_font_height_in_twips(21, 0, 100, nullptr) == 1);
    CHECK(get_font_height_in_twips(14, 0, 100, nullptr) == 1);
  }
  // find_root_font_element (0x180158A60) and element_table_flag.
  {
    CHECK(element_table_flag(35));   // asserted special
    CHECK(element_table_flag(91));
    CHECK(element_table_flag(237));
    CHECK(!element_table_flag(18));
    ElementNodeView root;
    ElementNodeView n1;
    ElementNodeView n2;
    ElementNodeView n3;
    root.field144 = &n1;
    n1.field64 = &n2;
    n2.flags84 = 2;  // the first loop stops here (bit 1)
    n2.field64 = &n3;
    n3.flags84 = 1;  // has children: the second loop stops here
    n2.tag_dword120 = 35u << 16;  // a special tag: skip to the next sibling
    n3.tag_dword120 = 18u << 16;  // not special
    CHECK(find_root_font_element(&root) == &n3);
    // If every sibling is special the root is returned.
    n3.tag_dword120 = 35u << 16;
    CHECK(find_root_font_element(&root) == &root);
    // No first child: the root.
    ElementNodeView empty_root;
    CHECK(find_root_font_element(&empty_root) == &empty_root);
  }
  // GetNextSibling (0x18045B810) and element_node_parent.
  {
    ElementNodeView a;
    ElementNodeView b;
    a.field64 = &b;
    CHECK(get_next_sibling(&a) == &b);
    // A sibling flagged at +84 bit 1 is returned directly.
    b.flags84 = 2;
    CHECK(get_next_sibling(&a) == &b);
    // No sibling: climb to the parent's sibling.
    ElementNodeView leaf;
    ElementNodeView parent;
    ElementNodeView uncle;
    leaf.field48 = &parent;
    parent.field64 = &uncle;
    CHECK(get_next_sibling(&leaf) == &uncle);
    // A root-marked parent ends the walk.
    ElementNodeView root_marked;
    root_marked.flags84 = 0x4000001;
    ElementNodeView leaf2;
    leaf2.field48 = &root_marked;
    CHECK(get_next_sibling(&leaf2) == nullptr);
    CHECK(element_node_parent(&root_marked) == nullptr);
    CHECK(element_node_parent(&leaf) == &parent);
    CHECK(element_node_parent(nullptr) == nullptr);
  }
  // GetNextPreorderNode (0x1803C0ED0).
  {
    ElementNodeView root;
    ElementNodeView a;
    ElementNodeView b;
    ElementNodeView c;
    root.flags84 = 0x4000001;
    root.field144 = &a;
    a.flags84 = 0x4000001;
    a.field48 = &root;
    a.field64 = &b;
    a.field144 = &c;
    b.field48 = &root;
    c.field48 = &a;
    CHECK(get_next_preorder_node(&root, nullptr) == &root);
    CHECK(get_next_preorder_node(&root, &root) == &a);   // first child
    CHECK(get_next_preorder_node(&root, &a) == &c);      // its first child
    CHECK(get_next_preorder_node(&root, &c) == &b);      // up to a's sibling
    CHECK(get_next_preorder_node(&root, &b) == nullptr);  // end
  }
  // effective_element_node and GetRootFontHeightInTwips' early defaults
  // (0x180158A60).
  {
    ElementNodeView outer;
    ElementNodeView redirect;
    outer.field48 = &redirect;
    CHECK(&effective_element_node(outer) == &outer);  // flags special: itself
    outer.flags84 = 0;
    CHECK(&effective_element_node(outer) == &outer);  // +48 null
    outer.field40 = &redirect;
    CHECK(&effective_element_node(outer) == &redirect);
    // The 240 defaults.
    CHECK(root_font_height_early(redirect).value() == 240);  // no +84 bit 2
    redirect.flags84 = 4;
    CHECK(root_font_height_early(redirect).value() == 240);  // no markup
    ElementNodeView markup;
    redirect.field40 = &markup;
    CHECK(!root_font_height_early(redirect).has_value());
  }
  // GetCharFormatDirect's index and cache lookup (0x180377670).
  {
    ElementNodeView node;
    CHECK(!char_format_index(node).has_value());  // nothing computed yet
    node.tag_dword120 = 0x2000;
    CHECK(!char_format_index(node).has_value());  // the word is zero
    node.word126 = 7;
    CHECK(char_format_index(node).value() == 7);
    node.tag_dword120 = 0;
    CHECK(!char_format_index(node).has_value());
    // The cache: 200 entries over two 128-entry blocks of 24-byte records.
    std::vector<unsigned char> block0(128 * 24, 0);
    std::vector<unsigned char> block1(128 * 24, 0);
    const void* sentinel0 = u"format0";
    const void* sentinel1 = u"format1";
    *reinterpret_cast<const void**>(&block0[24 * 5]) = sentinel0;
    *reinterpret_cast<const void**>(&block1[24 * 2]) = sentinel1;
    const void* blocks[2] = {block0.data(), block1.data()};
    CharFormatCacheView cache;
    cache.count = 200;
    cache.blocks = blocks;
    CHECK(char_format_at(cache, 5) == sentinel0);
    CHECK(char_format_at(cache, 130) == sentinel1);  // block 1, entry 2
    CHECK(char_format_at(cache, 200) == nullptr);    // out of range
    CHECK(char_format_at(cache, -1) == nullptr);
  }
  // AreAllFormatsValid (0x180459BE0).
  {
    ElementNodeView node;
    node.tag_dword120 = 0x7000;
    node.word124 = 1;
    node.word126 = 1;
    node.word130 = 1;
    CHECK(are_all_formats_valid(node));
    node.word126 = 0;
    CHECK(!are_all_formats_valid(node));
    node.word126 = 1;
    node.tag_dword120 = 0x3000;  // 0x4000 missing
    CHECK(!are_all_formats_valid(node));
    node.tag_dword120 = 0x7000;
    node.word130 = 0;
    CHECK(!are_all_formats_valid(node));
  }
  // IsQuirksBodyElement (0x180450150) and IsQuirksZeroTopBottomChildMargins
  // (0x1804536F0).
  {
    ElementNodeView body;
    body.tag_dword120 = 0x12u << 16;
    body.quirks_mode = true;
    CHECK(is_quirks_body_element(body));
    body.quirks_mode = false;
    CHECK(!is_quirks_body_element(body));
    body.tag_dword120 = 0x11u << 16;
    body.quirks_mode = true;
    CHECK(!is_quirks_body_element(body));
    // The margins helper: flag +84 bit 2, the +40 markup in quirks mode.
    ElementNodeView markup;
    markup.quirks_mode = true;
    ElementNodeView node;
    node.flags84 = 4;
    node.field40 = &markup;
    node.tag_dword120 = 18u << 16;
    CHECK(is_quirks_zero_top_bottom_child_margins(node));
    node.tag_dword120 = 112u << 16;
    CHECK(is_quirks_zero_top_bottom_child_margins(node));
    node.tag_dword120 = 115u << 16;
    CHECK(is_quirks_zero_top_bottom_child_margins(node));
    node.tag_dword120 = 113u << 16;  // >= 112 but not one of the three
    CHECK(!is_quirks_zero_top_bottom_child_margins(node));
    node.tag_dword120 = 19u << 16;
    CHECK(!is_quirks_zero_top_bottom_child_margins(node));
    markup.quirks_mode = false;
    CHECK(!is_quirks_zero_top_bottom_child_margins(node));
    // A +48 pointer is followed when the +84 flags are not the special pair.
    markup.quirks_mode = true;
    ElementNodeView redirect;
    redirect.flags84 = 4;
    redirect.field40 = &markup;
    ElementNodeView outer;
    outer.flags84 = 0;
    outer.field48 = &markup;   // non-null: the +40 pointer is followed
    outer.field40 = &redirect;
    outer.tag_dword120 = 18u << 16;
    CHECK(is_quirks_zero_top_bottom_child_margins(outer));
  }
  // IsTextAndNotHiddenInternal (0x1800897D0), IsDateTimeControl
  // (0x180089410) and IsReadOnlyEligible (0x180087554).
  {
    CHECK(is_text_and_not_hidden_internal(12));   // text
    CHECK(is_text_and_not_hidden_internal(6));
    CHECK(is_text_and_not_hidden_internal(20));
    CHECK(!is_text_and_not_hidden_internal(1));
    CHECK(!is_text_and_not_hidden_internal(21));  // above 0x14
    CHECK(is_date_time_control(0x150));
    CHECK(is_date_time_control(0x190));
    CHECK(is_date_time_control(0x2F150));  // other bits ignored
    CHECK(!is_date_time_control(0x140));
    CHECK(!is_date_time_control(0x1A0));
    CHECK(is_read_only_eligible(12u << 4));  // a text type
    CHECK(is_read_only_eligible(0x150));     // a date/time control
    CHECK(!is_read_only_eligible(9u << 4));  // neither
  }
  // VTableDescToString (0x18034A580).
  {
    const void* names[3] = {nullptr, u"second", u"third"};
    VTableDescView desc;
    desc.data = names;
    CHECK(vtable_desc_to_string(desc) == nullptr);  // no flag
    desc.flags = 1u << 27;  // prefers the third
    CHECK(u16string(vtable_desc_to_string(desc)) == u"third");
    const void* no_third[3] = {nullptr, u"second", nullptr};
    desc.data = no_third;
    CHECK(u16string(vtable_desc_to_string(desc)) == u"second");
    desc.flags = 1u << 26;  // prefers the second
    CHECK(u16string(vtable_desc_to_string(desc)) == u"second");
    const void* no_second[3] = {nullptr, nullptr, u"third"};
    desc.data = no_second;
    CHECK(u16string(vtable_desc_to_string(desc)) == u"third");
    // Bit 28 indirects the array once.
    const void* inner[3] = {nullptr, u"inner", u"deep"};
    const void* outer[3] = {inner, nullptr, nullptr};
    desc.data = outer;
    desc.flags = 1u << 28;
    CHECK(vtable_desc_to_string(desc) == nullptr);
    desc.flags = (1u << 28) | (1u << 27);
    CHECK(u16string(vtable_desc_to_string(desc)) == u"deep");
  }
  // CHtmTag::AtomizeFromStrings (0x180C1C0BC).
  {
    HtmTagAtomizeView tag;
    tag.name = u"div";
    tag.flags = HtmTagAtomizeView::kHasAtoms;  // 0x800 is cleared first
    int tag_calls = 0;
    auto tag_atoms = [&tag_calls](const char16_t*) {
      ++tag_calls;
      return 11;
    };
    auto ns_atoms = [](const char16_t* name) {
      return name == u16string(u"http://www.w3.org/1999/xhtml") ? 21 : 98;
    };
    atomize_from_strings(&tag, u"span", u"http://www.w3.org/1999/xhtml", u"x",
                         tag_atoms, ns_atoms);
    CHECK(tag.flags == (HtmTagAtomizeView::kHasName |
                        HtmTagAtomizeView::kAtomized));  // 0x900
    CHECK(tag.local_name == u"span");
    CHECK(tag.namespace_name == u"http://www.w3.org/1999/xhtml");
    CHECK(tag.field_20 == u"x");
    CHECK(tag.tag_atom == 11 && tag.namespace_atom == 21 &&
          tag.local_atom == 98);
    CHECK(tag_calls == 1);
  }
  // CHtmTag::Matches (0x18018EEF4).
  {
    HtmTagView tag;
    HtmTagView other;
    CHECK(edgehtml::matches(tag, other));  // empty tags match
    tag.field_4 = 1;
    CHECK(!edgehtml::matches(tag, other));  // the +4 dword differs
    other.field_4 = 1;
    tag.count = 2;
    tag.entries = {{u"id", 2, u"a", 1}, {u"href", 4, u"https://x/", 9}};
    CHECK(!edgehtml::matches(tag, other));  // counts differ
    other.count = 2;
    other.entries = {{u"href", 4, u"https://x/", 9}, {u"id", 2, u"a", 1}};
    CHECK(edgehtml::matches(tag, other));  // order does not matter
    other.entries[0].value_length = 8;  // same name, other value length
    CHECK(!edgehtml::matches(tag, other));
    other.entries[0].value_length = 9;
    other.entries[0].value = u"https://y/";  // same length, other text
    CHECK(!edgehtml::matches(tag, other));
    other.entries[0].value = u"https://x/";
    other.entries[1].length = 3;  // name length differs
    CHECK(!edgehtml::matches(tag, other));
    other.entries[1].length = 2;
    other.entries[1].name = u"idx";  // same length, other name
    CHECK(!edgehtml::matches(tag, other));
    other.entries[1].name = u"id";
    // A zero value length matches regardless of the value pointer - but only
    // when both sides have zero.
    HtmTagView zeroed;
    zeroed.count = 1;
    zeroed.entries = {{u"a", 1, nullptr, 0}};
    HtmTagView zeroed2;
    zeroed2.count = 1;
    zeroed2.entries = {{u"a", 1, u"ignored", 0}};
    CHECK(edgehtml::matches(zeroed, zeroed2));
    CHECK(edgehtml::matches(tag, other));  // fully restored
    // One attribute of other cannot serve two attributes of tag.
    HtmTagView dup;
    dup.count = 2;
    dup.entries = {{u"a", 1, u"", 0}, {u"a", 1, u"", 0}};
    HtmTagView single;
    single.count = 1;
    single.entries = {{u"a", 1, u"", 0}};
    CHECK(!edgehtml::matches(dup, single));
    single.entries.push_back({u"a", 1, u"", 0});
    single.count = 2;
    CHECK(edgehtml::matches(dup, single));
  }
  // CHtmTag::ValFromName (0x180C22054).
  {
    HtmTagView tag;
    tag.count = 2;
    tag.entries = {{u"id", 2, u"x"}, {u"href", 4, u"https://a/"}};
    const char16_t* out = u"sentinel";
    CHECK(val_from_name(tag, u"HREF", &out));
    CHECK(u16string(out) == u"https://a/");
    CHECK(!val_from_name(tag, u"class", &out));
    CHECK(out == nullptr);  // cleared when not found
  }
  // CHtmTag::AttrFromNameHelper (0x180365AB0).
  {
    HtmTagView tag;
    CHECK(attr_from_name_helper(tag, u"href") == nullptr);  // no attributes
    tag.count = 2;
    tag.entries = {{u"id", 2}, {u"href", 4}};
    CHECK(attr_from_name_helper(tag, nullptr) == nullptr);
    const HtmTagAttributeEntry* found =
        attr_from_name_helper(tag, u"HREF");  // case-insensitive
    CHECK(found != nullptr && u16string(found->name) == u"href");
    found = attr_from_name_helper(tag, u"id");
    CHECK(found != nullptr && u16string(found->name) == u"id");
    CHECK(attr_from_name_helper(tag, u"hre") == nullptr);  // length differs
    CHECK(attr_from_name_helper(tag, u"class") == nullptr);
    tag.entries[1].name = nullptr;  // a null name is skipped
    CHECK(attr_from_name_helper(tag, u"href") == nullptr);
  }
  // CWebGLRenderingContextBase::IsUniformInCurrentProgram (0x1800E45F0).
  {
    WebGLRenderingContextView context;
    WebGLUniformLocationView location;
    CHECK(is_uniform_in_current_program(context, location) ==
          static_cast<int>(0x80046027u));  // no current program
    WebGLProgramView program;
    context.current_program = &program;
    CHECK(is_uniform_in_current_program(context, location) == 0);  // all zero
    location.field_58 = 1;
    CHECK(is_uniform_in_current_program(context, location) ==
          static_cast<int>(0x8004602Bu));
    location.field_58 = 0;
    location.field_5c = 1;
    CHECK(is_uniform_in_current_program(context, location) ==
          static_cast<int>(0x8004602Bu));
    location.field_5c = 0;
    program.field_30 = 7;
    program.field_58 = 8;
    location.field_58 = 7;
    location.field_5c = 8;
    CHECK(is_uniform_in_current_program(context, location) == 0);
  }
  // GetInternalStorageDispidForTransformPropertyDesc (0x180152D00).
  {
    CHECK(get_internal_storage_dispid_for_transform_property_desc(u"transform") ==
          static_cast<int>(0x80011537u));
    CHECK(get_internal_storage_dispid_for_transform_property_desc(
              u"gradientTransform") == 0x41D);
    CHECK(get_internal_storage_dispid_for_transform_property_desc(
              u"patternTransform") == 0x41F);
    CHECK(get_internal_storage_dispid_for_transform_property_desc(u"TRANSFORM") ==
          static_cast<int>(0x80011537u));
    CHECK(get_internal_storage_dispid_for_transform_property_desc(u"opacity") ==
          -1);
  }
  // Tree::ANode::Parent (0x1803A4C30).
  {
    ElementNodeView node;
    ElementNodeView other;
    node.field48 = &other;
    CHECK(parent(node) == &other);
    node.flags84 = 0x4000000;  // masked value 0
    CHECK(parent(node) == &other);
    node.flags84 = 0x4000001;  // the special flags -> null
    CHECK(parent(node) == nullptr);
    node.flags84 = 0x4000003;
    CHECK(parent(node) == nullptr);
  }
  // get_compatMode (0x180573FA0).
  {
    Node document(NodeType::Document);
    u16string mode;
    CHECK(get_compat_mode(document, &mode) == 0 && mode == u"CSS1Compat");
    document.quirks_mode = true;
    CHECK(get_compat_mode(document, &mode) == 0 && mode == u"BackCompat");
    CHECK(get_compat_mode(document, nullptr) ==
          static_cast<int>(0x80004003u));  // E_POINTER
  }
  // CFancyFormat::HasVisitedColor (0x180523BB0).
  {
    unsigned char block_a[0xA0] = {};
    unsigned char block_b[0x170] = {};
    unsigned char block_c[0xB4] = {};
    FormatInfoView format;
    format.block_a = block_a;
    format.block_b = block_b;
    format.block_c = block_c;
    CHECK(!has_visited_color(format));
    block_a[0x9D] = 0x04;
    CHECK(has_visited_color(format));
    block_a[0x9D] = 0;
    block_b[3] = 0x80;
    CHECK(has_visited_color(format));
    block_b[3] = 0;
    block_b[0x167] = 0xFF;
    CHECK(has_visited_color(format));
    block_b[0x167] = 0;
    block_b[0x16B] = 0x10;
    CHECK(has_visited_color(format));
    block_b[0x16B] = 0x0F;  // only the high nibble matters
    CHECK(!has_visited_color(format));
    block_b[0x16B] = 0;
    block_c[0xB2] = 0x20;
    CHECK(has_visited_color(format));
    block_c[0xB2] = 0x80;  // the sign bit
    CHECK(has_visited_color(format));
    block_c[0xB2] = 0x1F;
    CHECK(!has_visited_color(format));
  }
  // CCharFormat::GetFontWeight (0x1802AF570).
  {
    CharFormatView format;
    format.field_18 = 700.0f;
    float out = -1.0f;
    CHECK(get_font_weight(format, &out) == 0 && out == 700.0f);
    CHECK(get_font_weight(format, nullptr) == static_cast<int>(0x80004003u));
  }
  // CCharFormat::IsEditable (0x1802AF978).
  {
    CharFormatView format;
    CHECK(!is_editable(format));
    format.field_9f = 0x01;
    CHECK(is_editable(format));
    format.field_9f = 0x02;
    CHECK(is_editable(format));
    format.field_9f = 0x03;
    CHECK(is_editable(format));
    format.field_9f = 0xFC;  // only the low two bits matter
    CHECK(!is_editable(format));
  }
  // CCharFormat::GetWritingMode (0x180433EF8).
  {
    CharFormatView format;
    CHECK(get_writing_mode(format) == 0);
    format.field_54 = 0x40;
    CHECK(get_writing_mode(format) == 1);
    format.flags_0 = 0x200;
    CHECK(get_writing_mode(format) == 5);
    format.field_2 = 0x04;  // the cold path: (~0x40 >> 6) & 1 = 0, | 2
    CHECK(get_writing_mode(format) == 6);
    format.field_54 = 0x00;  // (~0 >> 6) & 1 = 1, | 2 = 3
    CHECK(get_writing_mode(format) == 7);
    format.flags_0 = 0;
    CHECK(get_writing_mode(format) == 3);
    format.field_2 = 0x08;  // (0x08 & 0x0C) != 4 -> the fast path
    CHECK(get_writing_mode(format) == 0);
  }
  // CWorldTransform::GetInverseScaleX/Y (0x18015D6F8/0x18015D718).
  {
    WorldTransformView transform;
    transform.field_0 = 4.0f;
    transform.field_4 = 2.0f;
    CHECK(get_inverse_scale_x(transform) == 1.0f);  // flag clear
    CHECK(get_inverse_scale_y(transform) == 1.0f);
    transform.field_8 = 0x40000000;
    CHECK(get_inverse_scale_x(transform) == 0.5f);
    CHECK(get_inverse_scale_y(transform) == 0.25f);
    transform.field_8 = 0x80000000;  // another bit
    CHECK(get_inverse_scale_x(transform) == 1.0f);
  }
  // CSvgFormat::HasMarker (0x18004B57C).
  {
    SvgFormatView format;
    CHECK(!has_marker(format));  // all -1
    format.field_34 = 0;
    CHECK(has_marker(format));
    format = SvgFormatView{};
    format.field_38 = 7;
    CHECK(has_marker(format));
    format.field_38 = -1;
    format.field_30 = 3;
    CHECK(has_marker(format));
  }
  // CFancyFormat::SetWhitespace (0x180274184).
  {
    FancyFormatView format;
    set_whitespace(&format, 0);
    CHECK(format.field_57 == 0x40);
    set_whitespace(&format, 5);  // the argument is ignored
    CHECK(format.field_57 == 0x40);
    format.field_57 = 0x80;
    set_whitespace(&format, 1);
    CHECK(format.field_57 == 0xC0);
  }
  // CFancyFormat::GetBorderSpacingPair worker (0x180299AE0).
  {
    FancyFormatView format;
    format.border_spacing.unit_type = 9;
    format.border_spacing.int_value = 50;
    format.border_spacing_v.unit_type = 9;
    format.border_spacing_v.int_value = 70;
    UnitValueStorage pair[2];
    get_border_spacing_pair(format, pair);
    CHECK(pair[0].int_value == 50 && pair[1].int_value == 50);
    format.field_318 = 1;
    get_border_spacing_pair(format, pair);
    CHECK(pair[0].int_value == 50 && pair[1].int_value == 70);
  }
  // CFancyFormat::IsWebkitCompatibleFieldset (0x18031AA08).
  {
    FancyFormatView format;
    CHECK(!is_webkit_compatible_fieldset(format, 0x27));  // field 0
    format.field_419 = 0x01;
    CHECK(is_webkit_compatible_fieldset(format, 0x27));
    CHECK(!is_webkit_compatible_fieldset(format, 0x26));  // not fieldset
    format.field_419 = 0x21;  // the low 5 bits are 1
    CHECK(is_webkit_compatible_fieldset(format, 0x27));
    format.field_419 = 0x0E;
    CHECK(!is_webkit_compatible_fieldset(format, 0x27));
  }
  // CFancyFormat::IsMsLegacyGridContainer (0x1804897A0).
  {
    FancyFormatView format;
    CHECK(!is_ms_legacy_grid_container(format));  // display 0
    format.field_419 = 0x0E;
    CHECK(!is_ms_legacy_grid_container(format));  // +0x4F below 0x18
    format.field_4f = 0x18;
    CHECK(is_ms_legacy_grid_container(format));
    format.field_4f = 0x19;
    CHECK(is_ms_legacy_grid_container(format));
    format.field_4f = 0x1A;
    CHECK(!is_ms_legacy_grid_container(format));
    format.field_4f = 0x17;  // 0xFF after the unsigned subtraction
    CHECK(!is_ms_legacy_grid_container(format));
    format.field_4f = 0x18;
    format.field_419 = 0x2E;  // the low 5 bits are 0x0E
    CHECK(is_ms_legacy_grid_container(format));
    format.field_419 = 0x0F;
    CHECK(!is_ms_legacy_grid_container(format));
  }
  // CFancyFormat::HasMaskImage (0x18004C328).
  {
    FancyFormatView format;  // the atom is -1
    BackgroundImageListView list;
    list.cookies = {1};
    CHECK(!has_mask_image(format, &list));
    format.field_192 = 5;
    CHECK(!has_mask_image(format, nullptr));
    BackgroundImageListView empty;
    CHECK(!has_mask_image(format, &empty));
    BackgroundImageListView only_empty;
    only_empty.cookies = {0, 2};
    CHECK(!has_mask_image(format, &only_empty));
    BackgroundImageListView one;
    one.cookies = {0, 1};
    CHECK(has_mask_image(format, &one));
  }
  // CAtomTable::GetAtomFromName (0x18036B450), array form.
  {
    AtomTableModel table;
    table.names = {u"div", u"span", u"P"};
    const auto add = [&table](const char16_t* name) {
      const std::size_t length = std::char_traits<char16_t>::length(name);
      table.entries.push_back(
          {static_cast<unsigned>(table.entries.size()),
           4u * hash_string_ci_detect(u16string_view(name, length)),
           static_cast<unsigned>(length), name});
    };
    add(u"div");
    add(u"span");
    add(u"P");
    int position = -1;
    // Below six entries: exact and case-insensitive matching.
    CHECK(get_atom_from_name(&table, u"div", 3, &position, true, false) == 0);
    CHECK(position == 0);
    CHECK(get_atom_from_name(&table, u"SPAN", 4, &position, false, false) == 0);
    CHECK(position == 1);
    // The case-insensitive search starts after *position - and does not wrap.
    position = 1;
    CHECK(get_atom_from_name(&table, u"div", 3, &position, false, false) ==
          static_cast<int>(0x80020003u));
    CHECK(position == 1);  // untouched on a miss
    position = -1;
    CHECK(get_atom_from_name(&table, u"SPAN", 4, &position, true, false) ==
          static_cast<int>(0x80020003u));  // case-sensitive: no match
    CHECK(get_atom_from_name(&table, u"divx", 4, &position, true, false) ==
          static_cast<int>(0x80020003u));  // the length must match
    // A miss with the a6 flag still caches the hash.
    table.last_hash = 0;
    CHECK(get_atom_from_name(&table, u"x", 1, &position, true, true) ==
          static_cast<int>(0x80020003u));
    CHECK(table.last_hash == 4u * hash_string_ci_detect(u"x"));
    // Six or more entries: the hash fast path.
    add(u"e0");
    add(u"e1");
    add(u"e2");
    CHECK(table.count() == 6);
    position = -1;
    table.last_hash = 0;
    CHECK(get_atom_from_name(&table, u"div", 3, &position, true, false) == 0);
    CHECK(position == 0);
    CHECK(table.last_hash == table.entries[0].hash);
    // The hash folds case but the comparison is exact.
    position = -1;
    CHECK(get_atom_from_name(&table, u"DIV", 3, &position, true, false) ==
          static_cast<int>(0x80020003u));
    position = -1;
    CHECK(get_atom_from_name(&table, u"DIV", 3, &position, false, false) == 0);
    CHECK(position == 0);
    position = -1;
    CHECK(get_atom_from_name(&table, u"nope", 4, &position, true, false) ==
          static_cast<int>(0x80020003u));
    CHECK(position == -1);
    CHECK(table.last_hash == 4u * hash_string_ci_detect(u"nope"));
  }
  // CAtomTable::Free/FreeArray (0x1801529A4/0x180152A04) and
  // CHashAtomTable::Free (0x18023C370).
  {
    AtomTableModel table;
    table.names = {u"div"};
    table.entries = {{0, 0x11, 3, table.names[0].c_str()}};
    table.last_hash = 0x11;
    atom_table_free(&table);
    CHECK(table.entries.empty() && table.names.empty());
    CHECK(table.last_hash == 0);
    HashAtomTableModel hash;
    hash.entries.resize(4);
    hash.entries[1] = {0x11, 0};
    hash.lists = {{{u"div"}}};
    hash.used = 1;
    hash.collisions = 2;
    hash.capacity_limit = 3;
    hash.mask = 3;
    hash.extra = 7;
    hash_atom_table_free(&hash);
    CHECK(hash.entries.empty() && hash.lists.empty());
    CHECK(hash.used == 0 && hash.collisions == 0);
    CHECK(hash.capacity_limit == 0 && hash.mask == 0 && hash.extra == 0);
  }
  // CAtomTable::ConvertToHash (0x18053EA88).
  {
    AtomTableModel table;
    table.names = {u"div", u"span"};
    table.entries = {{0, 0x11, 3, table.names[0].c_str()},
                     {1, 0x22, 4, table.names[1].c_str()}};
    HashAtomTableModel hash;
    std::vector<unsigned int> added;
    convert_to_hash(&table, &hash, [&added](HashAtomTableModel&,
                                        const AtomEntryView& entry) {
      added.push_back(entry.hash);
    });
    CHECK(added == std::vector<unsigned int>({0x11u, 0x22u}));
    CHECK(table.entries.empty());  // deleted afterwards
    // A zero hash stops before its add (the DLL asserts).
    AtomTableModel bad;
    bad.entries = {{0, 0x33, 1, u"a"}, {1, 0, 1, u"b"}};
    added.clear();
    convert_to_hash(&bad, &hash, [&added](HashAtomTableModel&,
                                         const AtomEntryView& entry) {
      added.push_back(entry.hash);
    });
    CHECK(added == std::vector<unsigned int>({0x33u}));
    CHECK(bad.entries.size() == 2);  // the array was not deleted
  }
  // CHtPvPvBaseT::Grow (0x180519E8C).
  {
    HashAtomTableModel table;
    table.entries.resize(8);
    table.mask = 7;
    table.entries[4] = {4, 0};
    hash_grow(&table);
    // The first prime above 8 is 37.
    CHECK(table.entries.size() == 37);
    CHECK(table.capacity_limit == 29u);  // 8 * 37 / 10
    CHECK(table.mask == 31u);            // the highest power of two below 37
    CHECK(table.extra == 0u);            // 37 is the first prime
    CHECK(table.entries[4].key == 4 && table.entries[4].list == 0);
    // Growing from 37 picks 59 and sets +20 to 40% of 37.
    hash_grow(&table);
    CHECK(table.entries.size() == 59);
    CHECK(table.capacity_limit == 47u);  // 8 * 59 / 10
    CHECK(table.extra == 14u);           // 4 * 37 / 10
    CHECK(table.entries[4].key == 4);
    // A one-slot table starts from entry 0.
    HashAtomTableModel tiny;
    tiny.entries.resize(1);
    tiny.entries[0] = {0xABCD, 3};
    hash_grow(&tiny);
    CHECK(tiny.entries.size() == 37);
    CHECK(!(tiny.entries[0].key == 0xABCD && tiny.entries[0].list == 3));
  }
  // CHtPvPvBaseT::Rehash (the shared template, dumped from 0x1801DE1C0).
  {
    HashAtomTableModel table;
    table.entries.resize(8);
    table.mask = 7;
    table.collisions = 5;
    // Key 5 is 4 with the collision bit; key 12 is plain.
    table.entries[4] = {5, 0};
    table.entries[1] = {12, 1};
    table.entries[7] = {1, 2};  // the empty marker with a stale value
    hash_rehash(&table, 16);
    CHECK(table.entries.size() == 16);
    CHECK(table.collisions == 0);
    // The markers are cleared and the entries sit at their new positions.
    CHECK(table.entries[4].key == 4 && table.entries[4].list == 0);
    CHECK(table.entries[12].key == 12 && table.entries[12].list == 1);
    CHECK(table.entries[7].key == 0 && table.entries[7].list == -1);
    CHECK(table.entries[1].key == 0 && table.entries[1].list == -1);
    for (std::size_t i = 0; i < table.entries.size(); ++i) {
      if (i != 4 && i != 12) {
        CHECK(table.entries[i].key == 0);
      }
    }
  }
  // CHtPvPvBaseT::Insert (0x180337CA0) and FindEntrySlow (0x180337260).
  {
    HashAtomTableModel table;
    CHECK(hash_insert(&table, 4, 0) == HashInsertStatus::NeedsGrow);  // no array
    table.entries.resize(8);
    table.capacity_limit = 6;
    table.mask = 7;
    table.lists = {{{u"div", u"span"}}};
    CHECK(hash_insert(&table, 4, 0) == HashInsertStatus::Ok);
    CHECK(table.used == 1 && table.collisions == 0);
    CHECK(table.entries[4].key == 4 && table.entries[4].list == 0);
    // A colliding key marks the occupied slot and probes
    // (step = (7 & (12 >> 2)) + 1 = 4, so slot 0).
    CHECK(hash_insert(&table, 12, 0) == HashInsertStatus::Ok);
    CHECK((table.entries[4].key & 1) != 0);  // the slot is marked
    CHECK(table.entries[0].key == 12);
    CHECK(table.used == 2);
    // The threshold: collisions + used == 2 + ... reaches the limit.
    table.collisions = 4;
    table.used = 2;
    CHECK(hash_insert(&table, 20, 0) == HashInsertStatus::NeedsGrow);
    table.collisions = 0;
    table.used = 2;
    CHECK(hash_insert(&table, 20, 0) == HashInsertStatus::Ok);
    // FindEntrySlow: key 12 is found through the probe starting at the marked
    // slot 4.
    const HashTableEntryModel* found =
        find_entry_slow(table, 12, reinterpret_cast<std::uintptr_t>(u"div"));
    CHECK(found != nullptr && found->key == 12);
    // A key with a matching slot but a different name finds nothing.
    CHECK(find_entry_slow(table, 12, reinterpret_cast<std::uintptr_t>(u"span")) ==
          nullptr);
    CHECK(find_entry_slow(table, 0, 0) == nullptr);  // a zero key
    CHECK(find_entry_slow(table, 5, 0) == nullptr);  // an empty slot
  }
  // CHashAtomTable::CompareIt (0x180369FF0).
  {
    const char16_t* stored = u"div";
    const auto key = [](const char16_t* text, bool exact) {
      return reinterpret_cast<std::uintptr_t>(text) | (exact ? 1u : 0u);
    };
    // The exact comparison with a single entry.
    CHECK(compare_it(stored, key(u"div", true), 1));
    CHECK(!compare_it(stored, key(u"DIV", true), 1));
    CHECK(!compare_it(stored, key(u"di", true), 1));
    // The exact flag needs a single entry; otherwise the case-insensitive
    // comparison is used.
    CHECK(compare_it(stored, key(u"DIV", true), 2));
    CHECK(compare_it(stored, key(u"Div", false), 1));
    CHECK(!compare_it(stored, key(u"span", false), 1));
    CHECK(!compare_it(stored, key(u"di", false), 1));
  }
  // HashStringCiDetectW (0x180420FD8) and the array-form
  // CAtomTable::AddNameToAtomTableSlow/Fast (0x180336E88/0x180337878).
  {
    CHECK(hash_string_ci_detect(u"") == 1u);  // a zero result becomes 1
    CHECK(hash_string_ci_detect(u"aB") == hash_string_ci(u"aB"));
    CHECK(hash_string_ci_detect(u"aB") == hash_string_ci_detect(u"Ab"));
    CHECK(hash_string_ci_detect(u"abc", 7) == hash_string_ci(u"abc", 7));
    // The first non-ASCII unit restarts with the whole text and the seed.
    CHECK(hash_string_ci_detect(u"a\u00e9b", 5) == hash_string_ci(u"a\u00e9b", 5));

    AtomTableModel table;
    unsigned int out = 99;
    CHECK(add_name_to_atom_table(&table, u"div", &out) == AtomAddStatus::Ok);
    CHECK(out == 0 && table.count() == 1);
    CHECK(table.entries[0].hash == 4u * hash_string_ci_detect(u"div"));
    CHECK(table.last_hash == table.entries[0].hash);
    // The same name returns the existing index.
    CHECK(add_name_to_atom_table(&table, u"div", &out) == AtomAddStatus::Ok);
    CHECK(out == 0 && table.count() == 1);
    // The name comparison is case-sensitive even though the hash folds case.
    CHECK(add_name_to_atom_table(&table, u"DIV", &out) == AtomAddStatus::Ok);
    CHECK(out == 1 && table.count() == 2);
    // The ported lookup sees the stored names.
    const char16_t* name = nullptr;
    CHECK(get_name_from_atom(table, 1, &name) == 0);
    CHECK(u16string(name) == u"DIV");
    // At 20 entries the DLL converts to the hash form.
    for (int i = 0; i < 18; ++i) {
      const std::u16string unique = u"t" + std::u16string(1, static_cast<char16_t>(u'0' + i));
      CHECK(add_name_to_atom_table(&table, unique.c_str(), &out) ==
            AtomAddStatus::Ok);
    }
    CHECK(table.count() == 20);
    CHECK(add_name_to_atom_table(&table, u"new", &out) ==
          AtomAddStatus::ConvertedToHash);
  }
  // CAtomTable::GetNameFromAtom (0x180437F40).
  {
    AtomTableModel table;
    const char16_t* out = u"sentinel";
    CHECK(get_name_from_atom(table, 0, &out) == static_cast<int>(0x80020003u));
    CHECK(u16string(out) == u"sentinel");  // untouched when out of range
    table.entries = {{7, 0x99, 3, u"div"}, {9, 0x42, 5, u"span"}};
    CHECK(table.count() == 2);
    CHECK(get_name_from_atom(table, 0, &out) == 0);
    CHECK(u16string(out) == u"div");
    CHECK(get_name_from_atom(table, 1, &out) == 0);
    CHECK(u16string(out) == u"span");
    CHECK(get_name_from_atom(table, 2, &out) == static_cast<int>(0x80020003u));
  }
  // CColorValue::SetFromOleColor (0x1807F5170).
  {
    CColorValue color(0xAB123456u, 0.5f);
    CHECK(color.set_from_ole_color(0x00123456) == 0);
    CHECK(color.raw_data() == 0x00123456u);  // the type byte is cleared
    CHECK(color.alpha() == 0.5f);            // alpha is untouched
    // A negative value is a system color index: byte 1 kept, byte 2 = 0xFF,
    // the type 13.
    CColorValue system(0xAB123456u, 1.0f);
    CHECK(system.set_from_ole_color(-1) == 13);
    CHECK(system.raw_data() == 0x0DFF34FFu);
    CHECK(system.type() == ColorType::SystemIndex);
  }
  // CColorValue::GetIntoPARGB (0x1807F50B4).
  {
    const CColorValue opaque(0x00010203u, 1.0f);  // pure ref B=1, G=2, R=3
    const std::uint32_t p = opaque.get_pure_color_ref();
    const std::uint32_t r = p & 0xFFu, g = (p >> 8) & 0xFFu, b = (p >> 16) & 0xFFu;
    // Alpha 1 premultiplies to the plain ARGB value.
    CHECK(opaque.get_into_pargb() == ((255u << 24) | (r << 16) | (g << 8) | b));
    // Alpha 0.5 halves every channel (truncated) and gives A = 127.
    const CColorValue half(0x00010203u, 0.5f);
    CHECK(half.get_into_pargb() ==
          ((127u << 24) | (static_cast<std::uint32_t>(static_cast<int>(r * 0.5f)) << 16) |
           (static_cast<std::uint32_t>(static_cast<int>(g * 0.5f)) << 8) |
           static_cast<std::uint32_t>(static_cast<int>(b * 0.5f))));
    // Alpha is clamped to [0, 1].
    CHECK(CColorValue(0x00010203u, 2.0f).get_into_pargb() ==
          opaque.get_into_pargb());
    CHECK(CColorValue(0x00010203u, -1.0f).get_into_pargb() == 0u);
  }
  // CColorValue::HasAlpha (0x180068E50), IsVisible (0x180429E50),
  // IsOpaque (0x18042868C), GetIntoRGB (0x18005FFC4), GetIntoABGR (0x1807F5060)
  // and GetHSL (0x1807F4FFC).
  {
    const auto make = [](unsigned int type_byte, float alpha) {
      return CColorValue(type_byte << 24, alpha);
    };
    // HasAlpha: only types 1, 17 and 19.
    CHECK(!make(0, 1.0f).has_alpha());
    CHECK(!make(4, 1.0f).has_alpha());
    CHECK(make(1, 1.0f).has_alpha());
    CHECK(!make(11, 1.0f).has_alpha());
    CHECK(!make(18, 1.0f).has_alpha());
    CHECK(make(17, 1.0f).has_alpha());
    CHECK(make(19, 1.0f).has_alpha());
    CHECK(!make(20, 1.0f).has_alpha());
    // IsVisible: Invalid and 8/14/20 are hidden; alpha-bearing types need
    // alpha >= 0.003 unless they have no alpha.
    CHECK(!make(255, 1.0f).is_visible());
    CHECK(!make(8, 1.0f).is_visible());
    CHECK(!make(14, 1.0f).is_visible());
    CHECK(!make(20, 1.0f).is_visible());
    CHECK(make(0, 0.0f).is_visible());
    CHECK(make(7, 0.0f).is_visible());
    CHECK(!make(1, 0.001f).is_visible());
    CHECK(make(1, 0.5f).is_visible());
    CHECK(!make(17, 0.001f).is_visible());
    CHECK(make(17, 0.5f).is_visible());
    CHECK(!make(19, 0.001f).is_visible());
    // IsOpaque: not CurrentColor, visible and alpha exactly 1.
    CHECK(!make(10, 1.0f).is_opaque());
    CHECK(!make(8, 1.0f).is_opaque());
    CHECK(make(0, 1.0f).is_opaque());
    CHECK(!make(0, 0.5f).is_opaque());
    // GetIntoRGB: 0 for Transparent, otherwise the rearranged pure ref.
    CHECK(make(8, 1.0f).get_into_rgb() == 0u);
    for (const unsigned int type_byte : {0u, 1u, 16u, 19u}) {
      const CColorValue color = make(type_byte, 1.0f);
      const std::uint32_t p = color.get_pure_color_ref();
      CHECK(color.get_into_rgb() ==
            ((p & 0xFF00u) | ((p & 0xFFu) << 16) | ((p >> 16) & 0xFFu)));
    }
    // GetIntoABGR: 0 for Transparent, otherwise the pure ref plus alpha 255.
    CHECK(make(8, 1.0f).get_into_abgr() == 0u);
    {
      const CColorValue color = make(0, 0.5f);
      CHECK(color.get_into_abgr() ==
            color.get_pure_color_ref() +
                (static_cast<std::uint32_t>(127) << 24));
    }
    // GetHSL: Transparent is HSL of black; otherwise of the pure ref.
    int h = -1, sat = -1, l = -1;
    make(8, 1.0f).get_hsl(h, sat, l);
    int eh = -1, es = -1, el = -1;
    CColorValue::get_hsl_from_rgb(0, 0, 0, eh, es, el);
    CHECK(h == eh && sat == es && l == el);
    const CColorValue color = make(16, 1.0f);
    color.get_hsl(h, sat, l);
    const std::uint32_t p = color.get_pure_color_ref();
    CColorValue::get_hsl_from_rgb(static_cast<int>(p & 0xFFu),
                                  static_cast<int>((p >> 8) & 0xFFu),
                                  static_cast<int>((p >> 16) & 0xFFu), eh, es,
                                  el);
    CHECK(h == eh && sat == es && l == el);
  }
  // STextPosition::MoveToNode (0x1803A1E80).
  {
    ElementNodeView node;
    node.flags84 = 2;  // skips the parent walk
    std::uint32_t length = 7;
    node.field_104 = &length;
    std::vector<ElementNodeView> filtered;
    auto apply_filter = [&filtered](const ElementNodeView& n) {
      filtered.push_back(n);
      return true;
    };
    int moved = 0;
    auto move_next = [&moved](TextPositionView*) { ++moved; };
    TextPositionView position;
    move_to_node(&position, &node, 4, apply_filter, move_next);
    CHECK(filtered.empty());  // flag 2 skips the walk
    CHECK(position.node == &node);
    CHECK(position.end == 7);   // through the +104 pointer
    CHECK(position.offset == 7);  // adjacency 4 keeps the end
    CHECK(moved == 0);
    move_to_node(&position, &node, 1, apply_filter, move_next);
    CHECK(position.offset == -1);  // adjacency 1
    move_to_node(&position, &node, 2, apply_filter, move_next);
    CHECK(position.offset == -1);  // adjacency 2
    CHECK(moved == 1);            // and it runs the follow-up
    // The +156 dword with the 0x2000000 flag pattern.
    node.flags84 = 0x2000000;
    node.field_156 = 42;
    move_to_node(&position, &node, 4, apply_filter, move_next);
    CHECK(position.end == 42);
    // Flag bit 0 zeroes the end.
    node.flags84 = 0x2000000 | 1;
    move_to_node(&position, &node, 4, apply_filter, move_next);
    CHECK(position.end == 0 && position.offset == 0);
    // Without flag 2 the parent walk runs while the filter applies.
    ElementNodeView root;
    ElementNodeView mid;
    mid.field48 = &root;
    mid.field40 = &root;
    mid.flags84 = 0;
    mid.field_104 = &length;
    filtered.clear();
    move_to_node(&position, &mid, 4, apply_filter, move_next);
    CHECK(filtered.size() == 1);  // root; stops when parent(root) is null
  }
  // STextPosition::MoveToNextPosition (0x1803A1D60 / 0x18079820C).
  {
    ElementNodeView root;
    root.flags84 = 0x4000001u;
    ElementNodeView child;
    child.flags84 = 1u;
    child.field48 = &root;
    ElementNodeView sib;
    sib.flags84 = 1u;
    sib.field48 = &root;
    child.field64 = &sib;
    root.field144 = &child;

    const ElementNodeView* moved_node = nullptr;
    int moved_adj = 0;
    auto record_move = [&](TextPositionView*, const ElementNodeView* n, int a) {
      moved_node = n;
      moved_adj = a;
    };
    auto no_lookaside = [](const ElementNodeView&) -> const ElementNodeView* {
      return nullptr;
    };
    // 0 <= offset < end increments offset.
    TextPositionView pos{&root, 1, 3};
    move_to_next_position(&pos, no_lookaside, no_lookaside, record_move);
    CHECK(pos.offset == 2 && moved_node == nullptr);
    // offset == -1 on text node moves to 0.
    ElementNodeView text;
    text.flags84 = 0;
    pos = {&text, -1, 5};
    move_to_next_position(&pos, no_lookaside, no_lookaside, record_move);
    CHECK(pos.offset == 0);
    // offset == -1 on element enters first child with adjacency 1.
    pos = {&root, -1, 0};
    move_to_next_position(&pos, no_lookaside, no_lookaside, record_move);
    CHECK(moved_node == &child && moved_adj == 1);
    // cross_document + flag 0x1000000 consults lookaside slot 6.
    ElementNodeView look;
    root.flags84 |= 0x1000000u;
    moved_node = nullptr;
    pos = {&root, -1, 0};
    move_to_next_position(
        &pos, true,
        [&](const ElementNodeView&) -> const ElementNodeView* { return &look; },
        no_lookaside, record_move);
    CHECK(moved_node == &look && moved_adj == 1);
    // offset == -1 on childless element sets offset = end.
    pos = {&sib, -1, 2};
    move_to_next_position(&pos, no_lookaside, no_lookaside, record_move);
    CHECK(pos.offset == 2);
    // offset == end moves to next sibling (+0x40) with adjacency 1.
    moved_node = nullptr;
    pos = {&child, 0, 0};
    move_to_next_position(&pos, no_lookaside, no_lookaside, record_move);
    CHECK(moved_node == &sib && moved_adj == 1);
    // offset == end without sibling moves to parent (+0x48) with adjacency 4.
    moved_node = nullptr;
    pos = {&sib, 0, 0};
    move_to_next_position(&pos, no_lookaside, no_lookaside, record_move);
    CHECK(moved_node == &root && moved_adj == 4);
    // Markup root with tag 0x5D0000 and no parent sets offset = 1.
    root.tag_dword120 = 0x5D0000u;
    pos = {&root, 0, 0};
    move_to_next_position(&pos, no_lookaside, no_lookaside, record_move);
    CHECK(pos.offset == 1 && pos.node == &root);
    // Otherwise no parent clears to null position.
    root.tag_dword120 = 0;
    pos = {&root, 0, 0};
    move_to_next_position(&pos, no_lookaside, no_lookaside, record_move);
    CHECK(pos.node == nullptr && pos.offset == 0 && pos.end == 0);
  }
  // STextPosition::GetNodeAfter (0x18048BFB0),
  // MoveToPreviousPosition (0x18039DF50 / 0x180B9D350) and
  // IsBeforeCharacterWithContinuation (0x18011D030).
  {
    ElementNodeView n;
    TextPositionView gp;
    gp.node = &n;
    gp.offset = -1; gp.end = 5;
    CHECK(get_node_after(gp) == &n);
    gp.offset = 0;
    CHECK(get_node_after(gp) == nullptr);
    gp.offset = 4;
    CHECK(get_node_after(gp) == nullptr);
    gp.offset = 5;
    CHECK(get_node_after(gp) == &n);
    gp.offset = 6;
    CHECK(get_node_after(gp) == nullptr);

    const ElementNodeView* moved_node = nullptr;
    int moved_adj = -1;
    int move_calls = 0;
    auto move_to_node_fn = [&](TextPositionView* pos, const ElementNodeView* node, int adj) {
      ++move_calls;
      moved_node = node;
      moved_adj = adj;
      pos->node = node;
    };
    const ElementNodeView* sib = nullptr;
    const ElementNodeView* lookaside = nullptr;
    const ElementNodeView* cross_parent = nullptr;
    int look_calls = 0, cross_calls = 0, prev_sib_calls = 0;
    auto get_prev_sib = [&](const ElementNodeView&) { ++prev_sib_calls; return sib; };
    auto get_look = [&](const ElementNodeView&) { ++look_calls; return lookaside; };
    auto get_cross = [&](const ElementNodeView&) { ++cross_calls; return cross_parent; };

    // Inside [0, end).
    TextPositionView pos;
    ElementNodeView text;
    text.flags84 = 0;
    pos.node = &text; pos.offset = 3; pos.end = 5;
    move_to_previous_position(&pos, false, get_prev_sib, get_look, get_cross, move_to_node_fn);
    CHECK(pos.offset == 2 && move_calls == 0);
    pos.offset = 0;
    move_to_previous_position(&pos, false, get_prev_sib, get_look, get_cross, move_to_node_fn);
    CHECK(pos.offset == -1 && move_calls == 0);

    // At end of a text node (+84 bit 0 clear): end - 1.
    pos.offset = 5;
    move_to_previous_position(&pos, false, get_prev_sib, get_look, get_cross, move_to_node_fn);
    CHECK(pos.offset == 4 && move_calls == 0);

    // At end of an element: the +144 child's +56 link with adjacency 4.
    ElementNodeView elem;
    elem.flags84 = 1;
    ElementNodeView child;
    ElementNodeView last;
    elem.field144 = &child;
    child.field56 = &last;
    pos.node = &elem; pos.offset = 5; pos.end = 5;
    move_to_previous_position(&pos, false, get_prev_sib, get_look, get_cross, move_to_node_fn);
    CHECK(move_calls == 1 && moved_node == &last && moved_adj == 4 && pos.node == &last);
    // Element end without a child: offset -1.
    pos.node = &elem; pos.offset = 5; pos.end = 5;
    elem.field144 = nullptr;
    move_to_previous_position(&pos, false, get_prev_sib, get_look, get_cross, move_to_node_fn);
    CHECK(pos.offset == -1 && move_calls == 1);
    // Cross-document with flag 0x1000000 uses lookaside slot 6.
    elem.flags84 = 1 | 0x1000000;
    ElementNodeView looked;
    lookaside = &looked;
    pos.node = &elem; pos.offset = 5; pos.end = 5;
    move_to_previous_position(&pos, true, get_prev_sib, get_look, get_cross, move_to_node_fn);
    CHECK(look_calls == 1 && move_calls == 2 && moved_node == &looked && moved_adj == 4);
    elem.flags84 = 1;

    // offset == -1: previous sibling wins with adjacency 4.
    ElementNodeView prev_node;
    pos.node = &text; pos.offset = -1; pos.end = 5;
    sib = &prev_node;
    move_to_previous_position(&pos, false, get_prev_sib, get_look, get_cross, move_to_node_fn);
    CHECK(prev_sib_calls == 1 && move_calls == 3 && moved_node == &prev_node && moved_adj == 4);

    // No sibling: Parent (field48) with adjacency 1.
    ElementNodeView parent_node;
    text.field48 = &parent_node;
    sib = nullptr;
    pos.node = &text; pos.offset = -1; pos.end = 5;
    move_to_previous_position(&pos, false, get_prev_sib, get_look, get_cross, move_to_node_fn);
    CHECK(cross_calls == 0 && move_calls == 4 && moved_node == &parent_node && moved_adj == 1);

    // Cross-document parent callback.
    ElementNodeView cp;
    text.field48 = nullptr;
    cross_parent = &cp;
    pos.node = &text; pos.offset = -1; pos.end = 5;
    move_to_previous_position(&pos, true, get_prev_sib, get_look, get_cross, move_to_node_fn);
    CHECK(cross_calls == 1 && move_calls == 5 && moved_node == &cp && moved_adj == 1);

    // Neither sibling nor parent: Null (all zeros).
    cross_parent = nullptr;
    sib = nullptr;
    pos.node = &text; pos.offset = -1; pos.end = 5;
    move_to_previous_position(&pos, true, get_prev_sib, get_look, get_cross, move_to_node_fn);
    CHECK(pos.node == nullptr && pos.offset == 0 && pos.end == 0 && move_calls == 5);

    // Unexpected offset (e.g. -2) resets to 0.
    pos.node = &text; pos.offset = -2; pos.end = 5;
    move_to_previous_position(&pos, false, get_prev_sib, get_look, get_cross, move_to_node_fn);
    CHECK(pos.offset == 0 && move_calls == 5);

    // No-argument wrapper forwards cross_document = false.
    ElementNodeView swap_parent;
    text.field48 = &swap_parent;
    pos.node = &text; pos.offset = -1; pos.end = 5;
    move_to_previous_position(&pos, get_prev_sib, get_look, get_cross, move_to_node_fn);
    CHECK(move_calls == 6 && moved_node == &swap_parent && moved_adj == 1);
  }
  {
    // IsBeforeCharacterWithContinuation.
    ElementNodeView node;
    node.flags84 = 0;
    TextPositionView base;
    base.node = &node; base.offset = 0; base.end = 5;

    std::uint32_t ch = 13, ch2 = 10;
    int count = 1;
    int uni_calls = 0, move_calls = 0, combining_calls = 0, vs_calls = 0;
    int char_after_calls = 0, ws_calls = 0;
    bool combining = false, vs = false, ws = false, next_before = true;
    std::uint16_t after_char = 0x41;
    auto get_uni = [&](const TextPositionView&, std::uint32_t* out_ch, int* out_count) {
      *out_ch = (uni_calls == 0) ? ch : ch2;
      ++uni_calls;
      *out_count = count;
    };
    auto move_next = [&](TextPositionView* pos) {
      ++move_calls;
      pos->offset = next_before ? 2 : -1;
    };
    auto is_comb = [&](std::uint32_t) { ++combining_calls; return combining; };
    auto is_vs = [&](std::uint32_t) { ++vs_calls; return vs; };
    auto get_char_after = [&](const TextPositionView&) { ++char_after_calls; return after_char; };
    auto is_ws = [&](std::uint16_t) { ++ws_calls; return ws; };
    auto run = [&]() {
      return is_before_character_with_continuation(base, get_uni, move_next,
          is_comb, is_vs, get_char_after, is_ws);
    };

    // Not before a character: false, no calls.
    TextPositionView not_before = base;
    not_before.offset = -1;
    CHECK(!is_before_character_with_continuation(not_before, get_uni, move_next,
          is_comb, is_vs, get_char_after, is_ws));
    CHECK(uni_calls == 0 && move_calls == 0);

    // CR LF pair -> true.
    CHECK(run());
    CHECK(uni_calls == 2 && move_calls == 1 && combining_calls == 0);

    // count > 1 -> true immediately.
    uni_calls = 0; move_calls = 0; count = 2;
    CHECK(run());
    CHECK(uni_calls == 1 && move_calls == 0);
    count = 1;

    // Next position not before a character -> false.
    uni_calls = 0; move_calls = 0; next_before = false;
    CHECK(!run());
    CHECK(uni_calls == 1 && move_calls == 1);
    next_before = true;

    // Combining mark -> !IsWhiteSpace(GetCharacterAfter).
    ch = 0; ch2 = 0x0301; combining = true; after_char = 0x41; ws = false;
    uni_calls = 0; combining_calls = 0; vs_calls = 0; char_after_calls = 0; ws_calls = 0;
    CHECK(run());
    CHECK(combining_calls == 1 && vs_calls == 0 && char_after_calls == 1 && ws_calls == 1);
    uni_calls = 0; char_after_calls = 0; ws_calls = 0; ws = true;
    CHECK(!run());
    CHECK(char_after_calls == 1 && ws_calls == 1);
    combining = false; ws = false;

    // Variation selector.
    vs = true; ch2 = 0xFE0F; uni_calls = 0; char_after_calls = 0;
    CHECK(run());
    CHECK(char_after_calls == 1);
    vs = false;

    // 0x20D0..0x20FF range boundaries.
    char_after_calls = 0; ch2 = 0x20D0; uni_calls = 0;
    CHECK(run());
    ch2 = 0x20FF; uni_calls = 0;
    CHECK(run());
    CHECK(char_after_calls == 2);
    ch2 = 0x20CF; uni_calls = 0;
    CHECK(!run());
    ch2 = 0x2100; uni_calls = 0;
    CHECK(!run());

    // 0x200C..0x200D (ZWNJ/ZWJ).
    char_after_calls = 0; ch2 = 0x200C; uni_calls = 0;
    CHECK(run());
    ch2 = 0x200D; uni_calls = 0;
    CHECK(run());
    CHECK(char_after_calls == 2);
    ch2 = 0x200E; uni_calls = 0;
    CHECK(!run());

    // Beyond BMP: combining check skipped, variation selector still called.
    ch2 = 0x1F600; vs = false; combining_calls = 0; vs_calls = 0; uni_calls = 0;
    CHECK(!run());
    CHECK(combining_calls == 0 && vs_calls == 1);
  }
  // STextPosition/TextNode helpers from batch36:
  // TextLength (0x18038E690), IsBeforeElementEdge (0x18048BC98),
  // IsBeforeElementEnd (0x18039EBC0), IsBeforeElementBegin (0x18011CB74),
  // IsAfterCharacter (0x18011EE8C), MoveToTextNode (0x18008681C),
  // GetNodeBefore (0x180086864), IsAfterCharacterWithContinuation
  // (0x18011EE4C) and IsBeforeRootElementEnd (0x180121890).
  {
    ElementNodeView text;
    std::uint32_t length = 9;
    text.field_104 = &length;
    CHECK(text_length(text) == 9);
    text.flags84 = 0x2000000;
    text.field_156 = 13;
    CHECK(text_length(text) == 13);

    ElementNodeView elem;
    elem.flags84 = 1;
    TextPositionView p;
    p.node = &elem;
    p.offset = 0;
    p.end = 0;
    CHECK(is_before_element_edge(p));
    p.offset = 1;
    CHECK(!is_before_element_edge(p));
    p.offset = -1;
    CHECK(is_before_element_edge(p));
    elem.flags84 = 0;
    CHECK(!is_before_element_edge(p));

    elem.flags84 = 1;
    p.offset = -1;
    p.end = -1;
    CHECK(is_before_element_end(p));
    CHECK(is_before_element_begin(p));
    p.end = 0;
    CHECK(!is_before_element_end(p));
    CHECK(is_before_element_begin(p));  // begin only needs offset -1 and the edge
    p.offset = 0;
    p.end = 0;
    CHECK(is_before_element_end(p));   // offset 0 == end 0
    CHECK(!is_before_element_begin(p));
    p.offset = 1;
    p.end = 1;
    CHECK(!is_before_element_end(p));  // offset > 0

    ElementNodeView text2;
    text2.flags84 = 0;
    text2.field_104 = &length;  // 9
    TextPositionView q;
    q.node = &text2;
    q.offset = 0;
    q.end = 5;
    CHECK(!is_after_character(q));
    q.offset = 5;
    CHECK(is_after_character(q));
    q.offset = 6;
    CHECK(!is_after_character(q));
    q.offset = 3;
    text2.flags84 = 1;
    CHECK(!is_after_character(q));
    text2.flags84 = 0;

    // MoveToTextNode: callback invoked and fields assigned.
    int non_generated_calls = 0;
    TextPositionView moved;
    move_to_text_node(&moved, &text2, 4,
                      [&non_generated_calls](const ElementNodeView&) {
                        ++non_generated_calls;
                      });
    CHECK(non_generated_calls == 1);
    CHECK(moved.node == &text2 && moved.offset == 4 && moved.end == 9);

    // GetNodeBefore: null after moving before the start, else GetNodeAfter.
    int prev_calls = 0;
    bool clear_node = true;
    auto move_prev = [&prev_calls, &clear_node](TextPositionView* pos, bool) {
      ++prev_calls;
      if (clear_node) pos->node = nullptr;
    };
    ElementNodeView after_node;
    TextPositionView seen;
    auto get_after = [&after_node, &seen](const TextPositionView& pos) {
      seen = pos;
      return &after_node;
    };
    CHECK(get_node_before(moved, move_prev, get_after) == nullptr);
    CHECK(prev_calls == 1);
    clear_node = false;
    CHECK(get_node_before(moved, move_prev, get_after) == &after_node);
    CHECK(prev_calls == 2);
    CHECK(seen.offset == 4 && seen.node == &text2);

    // IsAfterCharacterWithContinuation: after-character gate, then prev+check.
    int prev2_calls = 0;
    auto move_prev2 = [&prev2_calls](TextPositionView* pos, bool) {
      ++prev2_calls;
      pos->offset = 2;
    };
    bool continuation = true;
    TextPositionView cont_seen;
    auto check_cont = [&continuation, &cont_seen](const TextPositionView& pos) {
      cont_seen = pos;
      return continuation;
    };
    TextPositionView at_start;
    at_start.node = &text2;
    at_start.offset = 0;
    at_start.end = 5;
    CHECK(!is_after_character_with_continuation(at_start, move_prev2, check_cont));
    CHECK(prev2_calls == 0);
    CHECK(is_after_character_with_continuation(moved, move_prev2, check_cont));
    CHECK(prev2_calls == 1 && cont_seen.offset == 2);
    continuation = false;
    CHECK(!is_after_character_with_continuation(moved, move_prev2, check_cont));
    CHECK(prev2_calls == 2);

    // IsBeforeRootElementEnd: gate then the +120 high word 0x005D.
    ElementNodeView root_end;
    root_end.tag_dword120 = 0x005D1234u;
    int after_calls = 0;
    auto get_after_root = [&after_calls, &root_end](const TextPositionView&) {
      ++after_calls;
      return &root_end;
    };
    CHECK(!is_before_root_element_end(moved, get_after_root));  // not at edge
    CHECK(after_calls == 0);
    TextPositionView at_end;
    at_end.node = &elem;  // flags84 = 1
    at_end.offset = -1;
    at_end.end = -1;
    CHECK(is_before_root_element_end(at_end, get_after_root));
    CHECK(after_calls == 1);
    root_end.tag_dword120 = 0x005E1234u;
    CHECK(!is_before_root_element_end(at_end, get_after_root));
    CHECK(after_calls == 2);
  }
  // STextPosition::IsBeforeCharacter (0x18048C2D0) and IsBeforeTextNodeEdge
  // (0x18048C2A8).
  {
    ElementNodeView node;  // +84 is 0
    TextPositionView position;
    position.node = &node;
    position.offset = -1;
    CHECK(!is_before_character(position));
    position.offset = 0;
    position.end = 5;
    CHECK(is_before_character(position));
    position.offset = 4;
    CHECK(is_before_character(position));
    position.offset = 5;
    CHECK(!is_before_character(position));  // the end is exclusive
    // At the node edge (not before a character) the node flag decides.
    CHECK(is_before_text_node_edge(position));
    node.flags84 = 1;
    CHECK(!is_before_text_node_edge(position));
    node.flags84 = 0;
    position.offset = 2;  // before a character: always false
    CHECK(!is_before_text_node_edge(position));
  }
  // TreeReader::CompareInSameTree (0x18048D590).
  {
    ElementNodeView node_a;
    ElementNodeView node_b;
    CHECK(compare_in_same_tree(&node_a, &node_a) == 0);  // the same node
    ElementNodeView root;
    root.flags84 = 0x4000001;
    node_a.field48 = &root;
    node_b.field48 = &root;
    // The same parent and both order indices zero: the children are numbered
    // from 0x7FFFFFFF in +0x40 steps, so the first is "before" the second.
    root.field144 = &node_a;
    node_a.field64 = &node_b;
    CHECK(compare_in_same_tree(&node_a, &node_b) == 1);
    CHECK(node_a.field_80 == 0x7FFFFFFFu);
    CHECK(node_b.field_80 == 0x7FFFFFFFu + 256);
    CHECK(compare_in_same_tree(&node_b, &node_a) == 2);
    // Non-zero indices are compared directly.
    node_a.field_80 = 10;
    node_b.field_80 = 20;
    CHECK(compare_in_same_tree(&node_a, &node_b) == 1);
    CHECK(compare_in_same_tree(&node_b, &node_a) == 2);
  }
  // Tree::ANode::Parent (0x1803A4C30), TreeReader::SubordinateDepth
  // (0x18027ACB4), SubordinateAncestor (0x180289114) and AreInSameTree
  // (0x18048D36C).
  {
    ElementNodeView grand;
    grand.flags84 = 0x4000001;  // markup root: no parent
    ElementNodeView master;
    master.flags84 = 0x4000001 | 0x4000000;  // a root that has a master
    master.field48 = &grand;
    master.field40 = &grand;
    ElementNodeView mid;
    mid.field48 = &master;
    mid.field40 = &master;
    ElementNodeView leaf;
    leaf.field48 = &mid;
    leaf.field40 = &mid;
    CHECK(parent(grand) == nullptr);
    CHECK(parent(leaf) == &mid);
    // Depth counts the node plus each master step taken from its root:
    // mid -> root master -> master -> grand, and grand has no master.
    CHECK(subordinate_depth(mid) == 2);
    CHECK(subordinate_depth(leaf) == 1);  // its root is mid, with no bit
    CHECK(subordinate_ancestor(mid, 0) == &mid);
    CHECK(subordinate_ancestor(mid, 1) == &grand);
    CHECK(subordinate_ancestor(mid, 3) == nullptr);  // the chain ends
    // Same tree: with a parent, the +40 link represents the node.
    ElementNodeView root_a;
    root_a.flags84 = 0x4000001;
    ElementNodeView root_b;
    root_b.flags84 = 0x4000001;
    ElementNodeView child_a1;
    child_a1.field48 = &root_a;
    child_a1.field40 = &root_a;
    ElementNodeView child_a2;
    child_a2.field48 = &root_a;
    child_a2.field40 = &root_a;
    ElementNodeView child_b;
    child_b.field48 = &root_b;
    child_b.field40 = &root_b;
    CHECK(are_in_same_tree(child_a1, child_a2));  // the same +40
    CHECK(!are_in_same_tree(child_a1, child_b));
    CHECK(!are_in_same_tree(root_a, root_b));  // no parent: the nodes differ
  }
  // Tree::ANode::RootNode (0x180355820) and SubordinateMaster (0x1803D6C60).
  {
    ElementNodeView master;
    ElementNodeView node;
    node.flags84 = 0x4000000;
    node.field48 = &master;
    node.field40 = &master;
    // Without the markup pattern but with a +48 link, +40 is the root.
    CHECK(&root_node(node) == &master);
    // The markup pattern makes it its own root.
    node.flags84 |= 0x4000001;
    CHECK(&root_node(node) == &node);
    // Without the +48 link it is also its own root.
    node.flags84 = 0;
    node.field48 = nullptr;
    CHECK(&root_node(node) == &node);
    node.field48 = &master;
    CHECK(subordinate_master(node) == nullptr);  // bit 0x4000000 is clear
    node.flags84 = 0x4000000;
    CHECK(subordinate_master(node) == &master);
  }
  // Tree::ANode::IsInMarkup (0x18045E170), ANode::Markup (0x18045E200) and
  // ElementNode::Element (0x18045E1A0).
  {
    ElementNodeView inner;
    inner.flags84 = 0x4000001;  // the markup pattern: no redirect
    CHECK(!is_in_markup(inner));
    inner.flags84 |= 4;
    CHECK(is_in_markup(inner));
    CHECK(markup(inner) == reinterpret_cast<const void*>(inner.field40));
    // A non-markup node with a +48 link is redirected to +40.
    ElementNodeView link;
    link.flags84 = 4;
    ElementNodeView outer;
    outer.flags84 = 0;
    outer.field48 = &link;
    outer.field40 = &inner;
    CHECK(is_in_markup(outer));  // inner has bit 2 and the pattern
    // Without the +48 link there is no redirect.
    outer.field48 = nullptr;
    CHECK(!is_in_markup(outer));
    CHECK(markup(outer) == nullptr);

    ElementNodeView element_node;
    element_node.flags84 = 2;
    CHECK(&element(element_node) == &element_node);
    element_node.flags84 = 0;
    CHECK(&element(element_node) == &element_node);  // +0xD8 is 0
    ElementNodeView selected;
    element_node.field_216 = 0x4000;
    element_node.field_328 = &selected;
    CHECK(&element(element_node) == &selected);
  }
  // CONTENT_POSITION::Compare (0x18048E1BC) and
  // CMarkupPointer::IsPositioned (0x180B989E0).
  {
    // The position comparison wins when non-zero.
    CHECK(compare_content_position(1, 1, 2, 0, -5) == -5);
    CHECK(compare_content_position(1, 1, 2, 0, 0) == -1);  // flag set first
    CHECK(compare_content_position(1, 0, 2, 1, 0) == 1);   // flag clear first
    CHECK(compare_content_position(7, 1, 2, 1, 0) == 5);   // the int difference
    int out = -1;
    CHECK(is_positioned_api(true, &out) == 0);
    CHECK(out == 1);
    CHECK(is_positioned_api(false, &out) == 0);
    CHECK(out == 0);
    CHECK(is_positioned_api(true, nullptr) == static_cast<int>(0x80070057u));
  }
  // CStyleSelector ContainsHover (0x18053F940), ContainsSibling
  // (0x18054A200), ContainsLinkOnlyActive (0x1805641B0),
  // ContainsLinkOnlyHover (0x1805672C4) and CStyleSheet::CheckImportStatus
  // (0x18048C488).
  {
    StyleSelectorView second;
    StyleSelectorView first;
    first.next = &second;
    second.field_24 = 0x10;  // hover on the second node
    CHECK(contains_hover(&first));
    second.field_24 = 0;
    CHECK(!contains_hover(&first));
    second.field_27 = 0x80;  // sibling: the high bits are 2
    CHECK(contains_sibling(&first));
    second.field_27 = 0x40;  // 1 is not above 0x40
    CHECK(!contains_sibling(&first));

    // Link-only walks while the condition holds and is true only when the
    // chain ends inside it.
    StyleSelectorView a;
    a.field_27 = 0x40;  // the first node fails the size test
    CHECK(!contains_link_only_active(&a));
    a.field_27 = 0;
    a.field_24 = 0x40;  // flag set but the high word is not 2
    CHECK(!contains_link_only_active(&a));
    a.field_32 = 0x00020000;
    CHECK(contains_link_only_active(&a));  // the chain ends: true
    a.field_24 = 0;  // flag clear: the walk continues and the chain ends
    CHECK(contains_link_only_active(&a));
    StyleSelectorView b;
    b.field_24 = 0x10;
    b.field_32 = 0x00020000;
    CHECK(contains_link_only_hover(&b));
    b.field_32 = 0;
    CHECK(!contains_link_only_hover(&b));

    // CheckImportStatus.
    StyleSheetImportView sheet;
    CHECK(check_import_status(sheet) == 4);  // no next: ready state 4
    StyleSheetImportView tail;
    tail.field_40 = 1;  // stops the walk
    StyleSheetImportView root;
    root.next = &tail;
    CHECK(check_import_status(root) == 0);
    StyleSheetImportView self;
    self.next = &self;
    CHECK(check_import_status(self) == 0);  // a self reference stops
    StyleSheetImportView mismatch;
    mismatch.field_148 = 0x00010002;  // the words differ
    CHECK(check_import_status(mismatch) == 0);
  }
  // CStyleSelector ContainsActive/ContainsKeyboardActive/ContainsFocus
  // (0x1803A3200/0x1803A3230/0x1803A55D0), PrecedingParentRequirement
  // (0x1802611A0) and CStyleSheet get_disabled/get_ie9_type
  // (0x1808358D0/0x180835AF0).
  {
    StyleSelectorView tail;
    StyleSelectorView middle;
    StyleSelectorView head;
    tail.field_24 = 0x40;  // active
    middle.next = &tail;
    head.next = &middle;
    CHECK(contains_active(&head));
    CHECK(!contains_keyboard_active(&head));
    CHECK(!contains_focus(&head));
    tail.field_24 = 0x20;  // focus instead
    CHECK(!contains_active(&head));
    CHECK(contains_focus(&head));
    middle.field_25 = 0x40;  // keyboard active on the middle node
    CHECK(contains_keyboard_active(&head));

    // PrecedingParentRequirement: walk while the +39 high bits are non-zero,
    // stop after a node whose value was 1.
    StyleSelectorView a, b, c;
    a.field_27 = 2 << 6;  // 2: keep walking
    a.next = &b;
    b.field_27 = 1 << 6;  // 1: stop after moving
    b.next = &c;
    CHECK(preceding_parent_requirement(&a) == &c);
    StyleSelectorView d, e;
    d.field_27 = 2 << 6;
    d.next = &e;
    e.field_27 = 0;  // 0: null
    CHECK(preceding_parent_requirement(&d) == nullptr);
    StyleSelectorView f;
    f.field_27 = 1 << 6;
    CHECK(preceding_parent_requirement(&f) == nullptr);  // next is null

    std::int16_t disabled = 0;
    CHECK(get_disabled(0, &disabled) == 0);
    CHECK(disabled == 0);
    CHECK(get_disabled(1, &disabled) == 0);
    CHECK(disabled == -1);  // VARIANT_TRUE
    CHECK(get_disabled(1, nullptr) == static_cast<int>(0x80004003u));
    CHECK(get_ie9_type() == u16string(u"text/css"));
  }
  // CssFontStyle (0x18025F820, 0x180524A40, 0x18056D380, 0x1805706D8,
  // 0x18080BA14).
  {
    CssFontStyleModel style;
    // Only VT_LLONG is accepted, and its eight bytes are {style, angle}.
    CHECK(!font_style_from_variant(&style, 3, 0));
    long long packed = 0;
    const CssFontStyleModel source{2, 30.0f};
    std::memcpy(&packed, &source, sizeof packed);
    CHECK(font_style_from_variant(&style, 20, packed));
    CHECK(style.style == 2 && style.angle == 30.0f);

    // Valid combinations: style 1 or 3 with a zero angle, or style 2.
    CHECK(init_font_style(&style, 1, 0.0f));
    CHECK(!init_font_style(&style, 1, 5.0f));
    CHECK(init_font_style(&style, 2, 5.0f));
    CHECK(init_font_style(&style, 3, 0.0f));
    CHECK(!init_font_style(&style, 3, 5.0f));
    CHECK(!init_font_style(&style, 0, 0.0f));

    const long long italic = italic_as_variant();
    const long long normal = normal_as_variant();
    CssFontStyleModel decoded;
    std::memcpy(&decoded, &italic, sizeof italic);
    CHECK(decoded.style == 1 && decoded.angle == 0.0f);
    std::memcpy(&decoded, &normal, sizeof normal);
    CHECK(decoded.style == 3 && decoded.angle == 0.0f);

    CBufferModel buffer;
    write_font_style_to_cbuffer(&buffer, CssFontStyleModel{1, 0.0f}, u"italic");
    CHECK(u16string(buffer.text()) == u"italic");
    CBufferModel oblique;
    write_font_style_to_cbuffer(&oblique, CssFontStyleModel{2, 30.0f}, u"oblique");
    CHECK(u16string(oblique.text()) == u"oblique 30deg");
    CBufferModel default_gap;
    write_font_style_to_cbuffer(&default_gap, CssFontStyleModel{2, 20.0f},
                                u"oblique");
    CHECK(u16string(default_gap.text()) == u"oblique");  // angle 20 is omitted
  }
  // CssComponentValue::SetColorValue (0x1804248C8) and the CFancyFormat
  // setters SetBorderSpacing (0x180552154), SetObjectPosition (0x1807AA0E0),
  // SetPerspectiveOrigin (0x1807AA124) and SetScale (0x1807AA168).
  {
    CssComponentValueModel value;
    CHECK(set_color_value(&value, 0xABCDull));
    CHECK(value.type == 4 && value.field_8 == 20 && value.payload == 0xABCDull);
    CHECK(!set_color_value(&value, 0));

    FancyFormatView format;
    UnitValueStorage h;
    h.int_value = 3;
    h.unit_type = 9;
    UnitValueStorage v;
    v.int_value = 4;
    v.unit_type = 10;
    set_border_spacing(&format, h, v);
    CHECK(format.border_spacing.unit_type == 9 && format.border_spacing.int_value == 3);
    CHECK(format.border_spacing_v.unit_type == 10 && format.border_spacing_v.int_value == 4);

    CHECK(set_object_position(&format, h, v, 2));
    CHECK(format.field_404.unit_type == 9 && format.field_40c.unit_type == 10);
    CHECK(!set_object_position(&format, h, v, 1));  // the count must be 2
    CHECK(set_perspective_origin(&format, v, h, 2));
    CHECK(format.field_33c.unit_type == 10 && format.field_344.unit_type == 9);
    CHECK(!set_perspective_origin(&format, v, h, 3));
    CHECK(set_scale(&format, h, v, h, 3));
    CHECK(format.scale_x.unit_type == 9 && format.scale_y.unit_type == 10 &&
          format.scale.unit_type == 9);
    CHECK(!set_scale(&format, h, v, h, 2));
  }
  // CssComponentValue::SetFontStyleValue (0x18031B4A4) and
  // SetAngleValue (0x180810404).
  {
    CssComponentValueModel value;
    CHECK(set_font_style_value(&value, 0x1122334455667788ull));
    CHECK(value.type == 5 && value.field_8 == 20);
    CHECK(value.payload == 0x1122334455667788ull);
    CHECK(!set_font_style_value(&value, 0));  // the type is not 0 any more
    CssComponentValueModel angle;
    CHECK(set_angle_value(&angle, 0x99));
    CHECK(angle.type == 3 && angle.field_8 == 20 && angle.payload == 0x99);
    CHECK(!set_angle_value(&angle, 0));
  }
  // CMarkup::GetSandboxFlags (0x1804947A8).
  {
    unsigned int out = 99;
    CHECK(get_sandbox_flags(0, 0, &out) == 0u);
    CHECK(out == 0u);  // not gated: only the bool
    CHECK(get_sandbox_flags(0x100, 0, &out) == 5u);  // 1 | 4 (even byte)
    CHECK(out == 5u);
    CHECK(get_sandbox_flags(0x100, 1, &out) == 1u);  // odd byte: no 4
    CHECK(out == 1u);
    // The 0x300 case adds ((0x200 | 0) >> 5) == 0x10.
    CHECK(get_sandbox_flags(0x300, 0, &out) == 5u);
    CHECK(out == 0x15u);
    // Bit 20 reaches 0x20000 after >> 3: 0x20000 >> 5 >> 5 == 0x80.
    CHECK(get_sandbox_flags(0x100 | 0x100000, 0, &out) == 5u);
    CHECK(out == 0x85u);
  }
  // CCharFormat::ShouldSwapSelectionColors (0x1807A9994).
  {
    const CColorValue color(0x00000000u, 1.0f);  // pure black
    CHECK(!should_swap_selection_colors(color, 0x00FFFFFFu, 0x00000000u, 0, 0));
    CHECK(should_swap_selection_colors(color, 0x00000000u, 0x00FFFFFFu, 0, 0));
    // The device-family byte and the high-contrast mode both disable it.
    CHECK(!should_swap_selection_colors(color, 0, 0xFFFFFF, 1, 0));
    CHECK(!should_swap_selection_colors(color, 0, 0xFFFFFF, 0, 1));
    // An undefined color (TransparentExplicit) disables it.
    const CColorValue undefined(20u << 24, 1.0f);
    CHECK(!should_swap_selection_colors(undefined, 0, 0xFFFFFF, 0, 0));
  }
  // CCharFormat::NormalizeEditability (0x18052CAC0).
  {
    CharFormatView format;
    ElementNodeView element;
    format.field_9f = 0x0A;  // low bits 2
    element.tag_dword120 = 61u << 16;
    element.field_364 = 6u << 4;  // input type 6: text-like
    element.field_172 = 0;
    CHECK(normalize_editability(&format, &element) == 9);
    CHECK(format.field_9f == 0x09);  // (0x0A & 0xFC) | 1
    CHECK(element.field_464 == 2);   // the old low bits
    CHECK((element.field_172 & 0x20000u) != 0);

    format.field_9f = 0x0A;
    element.field_368 = 2;  // not editable
    element.field_172 = 0x20000u;
    CHECK(normalize_editability(&format, &element) == 8);
    CHECK(format.field_9f == 0x08);  // 0x0A & 0xFC
    CHECK((element.field_172 & 0x20000u) == 0);

    format.field_9f = 0x0A;
    format.flags_0 = 0x20;  // the format's own flag blocks it
    element.field_368 = 0;
    CHECK(normalize_editability(&format, &element) == 8);

    // Tag 113 (a textarea) uses +284 and writes +340.
    format.flags_0 = 0;
    format.field_9f = 0x03;
    element.tag_dword120 = 113u << 16;
    element.field_284 = 0;
    CHECK(normalize_editability(&format, &element) == 1);
    CHECK(element.field_340 == 3);
    element.field_284 = 0x20;  // readonly
    CHECK(normalize_editability(&format, &element) == 0);

    // Any other tag is returned unchanged.
    format.field_9f = 0x0A;
    element.tag_dword120 = 7u << 16;
    CHECK(normalize_editability(&format, &element) == 7);
    CHECK(format.field_9f == 0x0A);
  }
  // CFancyFormat::HasBackgroundImage (0x1804BF880) and
  // HasBackgroundPropagationBlockingValues (0x1804BF850).
  {
    FancyFormatView format;  // the atom is -1
    BackgroundImageListView list;
    list.cookies = {1};
    CHECK(!has_background_image(format, &list));  // no atom: the list is unused
    format.field_186 = 5;
    CHECK(!has_background_image(format, nullptr));
    BackgroundImageListView empty;
    CHECK(!has_background_image(format, &empty));
    // IsEmpty is counterintuitive: cookie 1 is non-empty, 0 and 2 are empty.
    BackgroundImageListView zero;
    zero.cookies = {0};
    CHECK(!has_background_image(format, &zero));
    BackgroundImageListView two;
    two.cookies = {0, 2};
    CHECK(!has_background_image(format, &two));
    BackgroundImageListView one;
    one.cookies = {0, 1};
    CHECK(has_background_image(format, &one));

    FancyFormatView no_image;  // atom -1
    no_image.field_7 = 0;
    CHECK(has_background_propagation_blocking_values(no_image, nullptr));
    no_image.field_7 = 8;
    CHECK(!has_background_propagation_blocking_values(no_image, nullptr));
    no_image.field_7 = 0xFF;  // -1
    CHECK(!has_background_propagation_blocking_values(no_image, nullptr));
    no_image.field_7 = 0;
    no_image.field_186 = 5;
    CHECK(has_background_propagation_blocking_values(no_image, &one));
  }
  // CColorValue::RenderEquals (0x180043D58) and
  // CFancyFormat::CompareForBackgroundOrVisibilityChange (0x1802B5F08).
  {
    const CColorValue a(0x00FF0000u, 1.0f);
    const CColorValue b(0x00FF0000u, 1.0f);
    const CColorValue other_alpha(0x00FF0000u, 0.5f);
    const CColorValue other_color(0x0000FF00u, 1.0f);
    CHECK(a.render_equals(b));
    CHECK(!a.render_equals(other_alpha));
    CHECK(!a.render_equals(other_color));

    FancyFormatView format;
    FancyFormatView same;
    unsigned int flags = 0;
    CHECK(compare_for_background_or_visibility_change(format, same, &flags) ==
          0);
    CHECK(flags == 0);
    format.background_color = a;
    same.background_color = other_alpha;
    CHECK(compare_for_background_or_visibility_change(format, same, &flags) ==
          0);
    CHECK(flags == 0x13u);  // the colors differ
    same.background_color = a;
    format.field_676 = 0x1234;
    compare_for_background_or_visibility_change(format, same, &flags);
    CHECK(flags == 0x13u);  // a differing word sets the flag
    same.field_676 = 0x1234;
    format.field_3 = 0x09;
    same.field_3 = 0x0E;
    CHECK(compare_for_background_or_visibility_change(format, same, &flags) ==
          0x07);
    CHECK(flags == 0x13u);  // the low 3 bits differ (9 ^ 14 == 7)
    flags = 0;
    same.field_3 = 0x19;  // 9 ^ 0x19 == 0x10: the low 3 bits agree
    CHECK(compare_for_background_or_visibility_change(format, same, &flags) ==
          0x10);
    CHECK(flags == 0);
  }
  // CTransformList::ComputeCrc (0x180157D28) and CStr::ComputeCrc (0x18023E7C4).
  {
    TransformListView list;
    CHECK(transform_list_compute_crc(list) == 0u);  // no entries
    const unsigned char a[] = {1, 2, 3};
    const unsigned char b[] = {4, 5, 6, 7};
    list.entries = {{a, sizeof a}, {b, sizeof b}};
    CHECK(transform_list_compute_crc(list) ==
          (ehash_sse2(a, sizeof a) ^ ehash_sse2(b, sizeof b)));

    const auto ascii_upper = [](char16_t c) -> char16_t {
      return (c >= u'a' && c <= u'z') ? static_cast<char16_t>(c - 32) : c;
    };
    CStrModel text;
    text.Set(u"aB");
    CHECK(text.ComputeCrc(ascii_upper) ==
          ((((0u << 7) ^ (0u >> 9) ^ u'A') << 7) ^
           ((((0u << 7) ^ (0u >> 9) ^ u'A')) >> 9) ^ u'B'));
    CHECK(text.ComputeCrc(ascii_upper) == 0x20C2);
    CStrModel empty;
    CHECK(empty.ComputeCrc(ascii_upper) == 0);
  }
  // CFancyFormat::ComputeCrc (0x180439840): the composition over EHash_SSE2.
  {
    std::vector<unsigned char> object(0x870);
    for (std::size_t i = 0; i < object.size(); ++i) {
      object[i] = static_cast<unsigned char>(i * 7 + 1);
    }
    const unsigned int h1 = ehash_sse2(object.data(), 0x6A0);
    const unsigned int h2 = ehash_sse2(object.data() + 0x748, 0x128);
    const auto ascii_upper = [](char16_t c) -> char16_t {
      return (c >= u'a' && c <= u'z') ? static_cast<char16_t>(c - 32) : c;
    };
    // No optional components: just the two digests, masked.
    CHECK(compute_crc(object.data(), object.size(), nullptr, nullptr, nullptr,
                      nullptr, ascii_upper) ==
          ((h1 ^ h2) & 0x3FFFFFFFu));
    // The +0x6A0 string is folded with a plain XOR of its units.
    CHECK(compute_crc(object.data(), object.size(), u"AB", nullptr, nullptr,
                      nullptr, ascii_upper) ==
          ((h1 ^ h2 ^ (u'A' ^ u'B')) & 0x3FFFFFFFu));
    // The transform CRC is XORed directly.
    const unsigned int transform = 0x1234;
    CHECK(compute_crc(object.data(), object.size(), nullptr, &transform,
                      nullptr, nullptr, ascii_upper) ==
          ((h1 ^ h2 ^ transform) & 0x3FFFFFFFu));
    // The +0x738/+0x740 strings are uppercased and folded.
    CHECK(compute_crc(object.data(), object.size(), nullptr, nullptr, u"a",
                      u"b", ascii_upper) ==
          ((h1 ^ h2 ^ u'A' ^ u'B') & 0x3FFFFFFFu));
    // Everything together.
    CHECK(compute_crc(object.data(), object.size(), u"AB", &transform, u"a",
                      u"b", ascii_upper) ==
          ((h1 ^ h2 ^ (u'A' ^ u'B') ^ transform ^ u'A' ^ u'B') &
           0x3FFFFFFFu));
    CHECK(compute_crc(object.data(), object.size(), u"AB", &transform, u"a",
                      u"b", ascii_upper) <= 0x3FFFFFFFu);
  }
  // EHash_SSE2 (0x1804FA980): the 128-bit lane emulation was cross-checked
  // against the real SSE2 intrinsics for every length 0..200; these values
  // come from that verified implementation.
  {
    const unsigned char zeros[100] = {};
    CHECK(ehash_sse2(zeros, 0) == 0xECD739E9u);
    CHECK(ehash_sse2(zeros, 5) == 0x8AADDDD6u);
    CHECK(ehash_sse2(zeros, 31) == 0x842B3EC9u);
    CHECK(ehash_sse2(zeros, 32) == 0x821AF825u);
    CHECK(ehash_sse2(zeros, 40) == 0x4DFB3C7Cu);
    CHECK(ehash_sse2(zeros, 96) == 0x88F41DD5u);
    unsigned char seq[100];
    for (int i = 0; i < 100; ++i) seq[i] = static_cast<unsigned char>(i);
    CHECK(ehash_sse2(seq, 32) == 0x884DD2B8u);
    CHECK(ehash_sse2(seq, 33) == 0x87514A36u);
    CHECK(ehash_sse2(seq, 100) == 0x4E976211u);
  }
  // ImgCtxCookie::IsEmpty (0x18042A8E0).
  {
    ImgCtxCookieView cookie;
    CHECK(is_empty(cookie));  // 0
    // Following the branches exactly (the name is counterintuitive): a
    // non-zero low byte is empty unless it is 1, and a zero low byte is empty
    // only below 0x100.
    cookie.field_0 = 1;
    CHECK(!is_empty(cookie));
    cookie.field_0 = 2;
    CHECK(is_empty(cookie));
    cookie.field_0 = 0xFF;
    CHECK(is_empty(cookie));
    cookie.field_0 = 0x100;
    CHECK(!is_empty(cookie));
    cookie.field_0 = 0x1FF;
    CHECK(is_empty(cookie));
  }
  // CFancyFormat::ComputeShouldUseContentEdgeForContentClipping (0x180527660).
  {
    FancyFormatView format;
    ElementNodeView element;
    format.field_419 = 11;
    format.field_52c = 0x80;
    CHECK(compute_should_use_content_edge_for_content_clipping(&format,
                                                               element, 5) ==
          0x80);
    CHECK((format.field_52c & 0x80) != 0);
    format.field_419 = 5;
    CHECK(compute_should_use_content_edge_for_content_clipping(&format,
                                                               element, 0) ==
          0);
    CHECK((format.field_52c & 0x80) == 0);
    // Tag 61 needs display 11 and +364 low bits other than 0x50.
    format.field_419 = 11;
    element.field_364 = 0;
    CHECK(compute_should_use_content_edge_for_content_clipping(&format,
                                                               element, 61) ==
          0x80);
    element.field_364 = 0x50;
    CHECK(compute_should_use_content_edge_for_content_clipping(&format,
                                                               element, 61) ==
          0);
    // Tags 101 and 113 never set it; 216 always does.
    format.field_419 = 11;
    CHECK(compute_should_use_content_edge_for_content_clipping(&format,
                                                               element, 101) ==
          0);
    CHECK(compute_should_use_content_edge_for_content_clipping(&format,
                                                               element, 113) ==
          0);
    format.field_419 = 3;
    CHECK(compute_should_use_content_edge_for_content_clipping(&format,
                                                               element, 216) ==
          0x80);
  }
  // CFancyFormat::NormalizeCalcWidthAndHeightForTableParts (0x180298E1C).
  {
    FancyFormatView format;
    format.field_534.unit_type = 23;
    format.field_544.unit_type = 23;
    format.field_419 = 2;  // a table display
    normalize_calc_width_and_height_for_table_parts(&format);
    CHECK(format.field_534.unit_type == 0 && format.field_544.unit_type == 0);

    FancyFormatView untouched;
    untouched.field_534.int_value = 7;
    untouched.field_534.unit_type = 23;
    untouched.field_419 = 0;  // no table display
    untouched.field_418 = 0;
    normalize_calc_width_and_height_for_table_parts(&untouched);
    CHECK(untouched.field_534.unit_type == 23);
    CHECK(untouched.field_534.int_value == 7);

    // The second condition: +0x418 low 5 bits 9 or 17.
    FancyFormatView second;
    second.field_534.unit_type = 23;
    second.field_418 = 17;
    normalize_calc_width_and_height_for_table_parts(&second);
    CHECK(second.field_534.unit_type == 0);
    FancyFormatView not_calc;
    not_calc.field_534.unit_type = 9;  // only calc units are reset
    not_calc.field_419 = 3;
    normalize_calc_width_and_height_for_table_parts(&not_calc);
    CHECK(not_calc.field_534.unit_type == 9);
  }
  // CFancyFormat::GetLogicalWidth (0x180A45E64) and
  // GetLogicalOverflowX (0x180B83704).
  {
    FancyFormatView format;
    // The +2 byte bit 3 selects the height when the arguments agree.
    CHECK(logical_width_offset(format, 0, 0) == 0x1D4);
    CHECK(logical_width_offset(format, 1, 1) == 0x1DC);
    CHECK(logical_width_offset(format, 1, 0) == 0x1D4);
    format.field_2 = 8;
    CHECK(logical_width_offset(format, 1, 0) == 0x1DC);
    CHECK(logical_width_offset(format, 0, 0) == 0x1DC);
    CHECK(logical_width_offset(format, 0, 1) == 0x1D4);
    format.field_165 = 0x1E;  // low 3 bits 6, bits 3..5 3
    CHECK(get_logical_overflow_x(format, 1, 1) == 6);
    CHECK(get_logical_overflow_x(format, 0, 1) == 3);
    CHECK(get_logical_overflow_x(format, 0, 0) == 6);
    // The height is the complement of the width.
    CHECK(logical_height_offset(format, 0, 0) == 0x1D4);
    CHECK(logical_height_offset(format, 0, 1) == 0x1DC);
    CHECK(logical_height_offset(format, 1, 1) == 0x1D4);
    // The overflow Y nibble is the inverse of X.
    CHECK(get_logical_overflow_y(format, 0, 0) == 3);
    CHECK(get_logical_overflow_y(format, 0, 1) == 6);
    CHECK(get_logical_overflow_y(format, 1, 1) == 3);
    // The clip index wraps modulo 4.
    CHECK(logical_clip_index(format, 0, 1, 1) == 1);
    CHECK(logical_clip_index(format, 3, 1, 1) == 0);
    CHECK(logical_clip_index(format, 3, 0, 1) == 3);
    CHECK(logical_clip_index(format, 0, 0, 0) == 1);
    CHECK(logical_clip_index(format, 2, 0, 0) == 3);
  }
  // CFancyFormat::NormalizedDominantBaseline (0x18006D344),
  // IsBorderColorVisited (0x1801DB248) and
  // CUnitValue::GetFloatValueInDocPixels (0x180157878).
  {
    FancyFormatView format;
    CHECK(!normalized_dominant_baseline(format));
    format.field_52a = 2;
    CHECK(!normalized_dominant_baseline(format));  // the +0x418 byte is 0
    format.field_418 = 0x20;
    CHECK(!normalized_dominant_baseline(format));  // outside the low 5 bits
    format.field_418 = 0x1F;
    CHECK(normalized_dominant_baseline(format));
    format.field_52a = 1;
    CHECK(!normalized_dominant_baseline(format));  // bit 1 required

    format.field_16b = 0x30;  // bits 4 and 5 of the nibble
    CHECK(is_border_color_visited(format, 0));
    CHECK(is_border_color_visited(format, 1));
    CHECK(!is_border_color_visited(format, 2));
    format.field_16b = 0x0F;  // the low nibble is not read
    CHECK(!is_border_color_visited(format, 0));

    LengthsToResolveUnitValue lengths;
    CUnitInfoFields info;
    float out = 123.0f;
    UnitValueStorage nul;
    CHECK(get_float_value_in_doc_pixels(nul, lengths, info, 50.0f, &out));
    CHECK(out == 0.0f);
    UnitValueStorage percent;
    percent.int_value = 50;  // 0.5 as a float value
    percent.unit_type = 10;
    CHECK(get_float_value_in_doc_pixels(percent, lengths, info, 200.0f, &out));
    CHECK(out == 1.0f);
    UnitValueStorage as_float;
    as_float.float_value = 2.5f;
    as_float.unit_type = 13;
    as_float.is_float = true;
    CHECK(get_float_value_in_doc_pixels(as_float, lengths, info, 7.0f, &out));
    CHECK(out == 2.5f);
    UnitValueStorage px;
    px.int_value = 7;
    px.unit_type = 9;
    CHECK(get_float_value_in_doc_pixels(px, lengths, info, 0.0f, &out));
    // The internal float value of 7 px is 7 / 100 (the px storage scale).
    CHECK(out == 0.07f);
    UnitValueStorage calc;
    calc.int_value = 1;
    calc.unit_type = 23;
    CHECK(!get_float_value_in_doc_pixels(calc, lengths, info, 10.0f, &out));
    CHECK(out == 0.0f);  // cleared before the switch
  }
  // CRect::CalculateSubtractionRectangles (0x180516060).
  {
    IntRect out[4];
    const IntRect rect{0, 0, 10, 10};
    // An intersection strictly inside: four strips.
    CHECK(calculate_subtraction_rectangles(rect, IntRect{2, 2, 8, 8}, out) ==
          4);
    CHECK(out[0].left == 0 && out[0].top == 0 && out[0].right == 10 &&
          out[0].bottom == 2);
    CHECK(out[1].left == 0 && out[1].top == 2 && out[1].right == 2 &&
          out[1].bottom == 8);
    CHECK(out[2].left == 8 && out[2].top == 2 && out[2].right == 10 &&
          out[2].bottom == 8);
    CHECK(out[3].left == 0 && out[3].top == 8 && out[3].right == 10 &&
          out[3].bottom == 10);
    // No intersection: the whole rect.
    CHECK(calculate_subtraction_rectangles(rect, IntRect{20, 20, 30, 30},
                                          out) == 1);
    CHECK(out[0].left == 0 && out[0].right == 10 && out[0].bottom == 10);
    // The other rect covers this one: nothing.
    CHECK(calculate_subtraction_rectangles(rect, IntRect{-5, -5, 15, 15},
                                          out) == 0);
    // A partial overlap from the top-left: only the right and bottom strips.
    CHECK(calculate_subtraction_rectangles(rect, IntRect{0, 0, 5, 5}, out) ==
          2);
    CHECK(out[0].left == 5 && out[0].top == 0 && out[0].right == 10 &&
          out[0].bottom == 5);
    CHECK(out[1].left == 0 && out[1].top == 5 && out[1].right == 10 &&
          out[1].bottom == 10);
    // A partial overlap at the bottom-right corner: the top and left strips.
    CHECK(calculate_subtraction_rectangles(rect, IntRect{5, 5, 15, 15}, out) ==
          2);
    CHECK(out[0].left == 0 && out[0].top == 0 && out[0].right == 10 &&
          out[0].bottom == 5);
    CHECK(out[1].left == 0 && out[1].top == 5 && out[1].right == 5 &&
          out[1].bottom == 10);
  }
  // CRect::CalcScrollDelta (0x1802AD468).
  {
    IntPoint delta{-1, -1};
    // The range is to the right: only the horizontal delta.
    CHECK(calc_scroll_delta(IntRect{0, 0, 100, 100}, IntRect{500, 0, 600, 100},
                            &delta, 3, 3));
    CHECK(delta.x == 500 && delta.y == 0);
    // Identical rects: no delta.
    delta = IntPoint{-1, -1};
    CHECK(!calc_scroll_delta(IntRect{0, 0, 100, 100},
                             IntRect{0, 0, 100, 100}, &delta, 3, 3));
    CHECK(delta.x == 0 && delta.y == 0);
    // The range below: only the vertical delta.
    CHECK(calc_scroll_delta(IntRect{0, 0, 100, 100}, IntRect{0, 500, 100, 600},
                            &delta, 3, 3));
    CHECK(delta.x == 0 && delta.y == 500);
    // The range inside the rect: the early-out zeroes both deltas.
    delta = IntPoint{-1, -1};
    CHECK(!calc_scroll_delta(IntRect{0, 0, 100, 100},
                             IntRect{10, 10, 50, 50}, &delta, 3, 3));
    CHECK(delta.x == 0 && delta.y == 0);
    // Both sizes are 1000+ in the intersection with the 0x100 pins: return
    // false with both deltas zeroed.
    delta = IntPoint{-1, -1};
    CHECK(!calc_scroll_delta(IntRect{0, 0, 2000, 2000},
                             IntRect{0, 0, 2000, 2000}, &delta, 0x103,
                             0x103));
    CHECK(delta.x == 0 && delta.y == 0);
    // Pin 5: the average-based branch.
    CHECK(calc_scroll_delta(IntRect{0, 0, 100, 100}, IntRect{200, 0, 300, 100},
                            &delta, 5, 5));
    CHECK(delta.x == 200 && delta.y == 0);
    // Pin 4: the delta is raised to a third of the rect's extent.
    CHECK(calc_scroll_delta(IntRect{0, 0, 90, 90}, IntRect{0, 10, 300, 300},
                            &delta, 4, 4));
    CHECK(delta.x == 0);
    CHECK(delta.y == 30);  // 10 was below 90 / 3
    CHECK(calc_scroll_delta(IntRect{0, 0, 90, 90}, IntRect{0, -5, 300, 300},
                            &delta, 4, 4));
    CHECK(delta.y == -30);  // -5 was above -(90 / 3)
  }
  // CRect::IntersectRect (0x1803B5560) and Union (0x180A5D89C).
  {
    IntRect r{2, 3, 20, 30};
    CHECK(intersect_rect(&r, IntRect{10, 10, 40, 40}));
    CHECK(r.left == 10 && r.top == 10 && r.right == 20 && r.bottom == 30);
    IntRect touching{0, 0, 10, 10};
    CHECK(!intersect_rect(&touching, IntRect{10, 10, 20, 20}));
    CHECK(touching.left == 0 && touching.top == 0 &&
          touching.right == 0 && touching.bottom == 0);  // zeroed
    IntRect inner{4, 4, 6, 6};
    CHECK(intersect_rect(&inner, IntRect{0, 0, 10, 10}));
    CHECK(inner.left == 4 && inner.right == 6);  // unchanged
    IntRect disjoint{0, 0, 10, 10};
    CHECK(!intersect_rect(&disjoint, IntRect{20, 20, 30, 30}));

    IntRect u{2, 3, 20, 30};
    union_rect(&u, IntRect{10, 10, 40, 40});
    CHECK(u.left == 2 && u.top == 3 && u.right == 40 && u.bottom == 40);
    IntRect u2{-5, -5, 5, 5};
    union_rect(&u2, IntRect{0, 0, 10, 10});
    CHECK(u2.left == -5 && u2.top == -5 && u2.right == 10 && u2.bottom == 10);
    IntRect u3{0, 0, 10, 10};
    union_rect(&u3, IntRect{4, 4, 6, 6});  // a contained rect changes nothing
    CHECK(u3.left == 0 && u3.top == 0 && u3.right == 10 && u3.bottom == 10);
  }
  // CRect::RestrictRange (0x18004EF68), InflateRectRestrictRange (0x180CCB7AC)
  // and OffsetRectRestrictRange (0x180CCBEEC).
  {
    IntRect r{0, 1, 2, 3};
    restrict_range(&r);
    CHECK(r.left == 0 && r.top == 1 && r.right == 2 && r.bottom == 3);
    IntRect extreme{-0x7FFFFFFF, 0x7FFFFFFF, -1073741825, 1073741825};
    restrict_range(&extreme);
    CHECK(extreme.left == -1073741824);
    CHECK(extreme.top == 0x3FFFFFFF);
    CHECK(extreme.right == -1073741824);
    CHECK(extreme.bottom == 0x3FFFFFFF);

    IntRect inflated{100, 200, 300, 400};
    inflate_rect_restrict_range(&inflated, 10, 20);
    CHECK(inflated.left == 90 && inflated.top == 180);
    CHECK(inflated.right == 310 && inflated.bottom == 420);
    IntRect clipped{0x3FFFFFF0, -0x3FFFFFF0, 0x3FFFFFF0, -0x3FFFFFF0};
    inflate_rect_restrict_range(&clipped, 100, 100);
    CHECK(clipped.left == 0x3FFFFFF0 - 100);        // left -= 100 stays under max
    CHECK(clipped.right == 0x3FFFFFFF);             // right += 100 clamps
    CHECK(clipped.top == -1073741824);              // top -= 100 clamps
    CHECK(clipped.bottom == -0x3FFFFFF0 + 100);

    IntRect moved{0, 0, 10, 10};
    offset_rect_restrict_range(&moved, 5, -7);
    CHECK(moved.left == 5 && moved.right == 15);
    CHECK(moved.top == -7 && moved.bottom == 3);
    IntRect over{0x3FFFFFF0, 0x3FFFFFF0, 0x3FFFFFF0, 0x3FFFFFF0};
    offset_rect_restrict_range(&over, 1000, 1000);
    CHECK(over.left == 0x3FFFFFFF && over.bottom == 0x3FFFFFFF);
  }
  // CRect::StraightenRect (0x18052A140).
  {
    IntRect r{0, 0, 10, 20};
    straighten_rect(&r);
    CHECK(r.left == 0 && r.right == 10 && r.top == 0 && r.bottom == 20);
    IntRect inverted{20, 30, 10, 5};
    straighten_rect(&inverted);
    CHECK(inverted.left == 10 && inverted.right == 20);
    CHECK(inverted.top == 5 && inverted.bottom == 30);
    IntRect half{9, 0, 3, 10};  // only x is inverted
    straighten_rect(&half);
    CHECK(half.left == 3 && half.right == 9);
    CHECK(half.top == 0 && half.bottom == 10);
  }
  // CRect::Area (0x1803B0514), IsRectEmpty (0x1803B5ED0),
  // IsNear (0x1803AF400), SetMaxSize (0x180870930) and CanContain (0x180AD21B0).
  {
    CHECK(rect_area(IntRect{0, 0, 3, 4}) == 12u);
    CHECK(rect_area(IntRect{0, 0, 0, 4}) == 0u);   // zero width
    CHECK(rect_area(IntRect{0, 0, 3, 0}) == 0u);   // zero height
    CHECK(rect_area(IntRect{5, 5, 2, 9}) == 0u);   // inverted width
    CHECK(rect_area(IntRect{0, 0, 0x10000, 0x10000}) == 0u);  // 32-bit wrap

    CHECK(is_rect_empty(IntRect{0, 0, 0, 5}));
    CHECK(is_rect_empty(IntRect{0, 0, 5, 0}));
    CHECK(!is_rect_empty(IntRect{0, 0, 5, 5}));

    const IntRect base{10, 10, 20, 20};
    CHECK(is_near(base, IntRect{10, 10, 20, 20}, 0, 0));
    CHECK(is_near(base, IntRect{8, 12, 18, 18}, 2, 2));
    CHECK(!is_near(base, IntRect{8, 10, 20, 20}, 1, 2));  // x edge 2 apart
    CHECK(!is_near(base, IntRect{10, 8, 20, 20}, 2, 1));  // y edge 2 apart
    CHECK(is_near(base, IntRect{10, 10, 22, 22}, 2, 2));

    IntRect maxed{10, 20, 30, 60};
    set_max_size(&maxed, 5, 100);  // width 20 -> 5, height 40 kept
    CHECK(maxed.left == 10 && maxed.right == 15);
    CHECK(maxed.top == 20 && maxed.bottom == 60);
    set_max_size(&maxed, 100, 7);  // width kept, height -> 7
    CHECK(maxed.right == 15 && maxed.bottom == 27);

    CHECK(can_contain(IntRect{0, 0, 10, 10}, IntRect{0, 0, 10, 10}));
    CHECK(can_contain(IntRect{0, 0, 10, 10}, IntRect{5, 5, 8, 8}));
    CHECK(!can_contain(IntRect{0, 0, 10, 10}, IntRect{0, 0, 11, 5}));
    CHECK(!can_contain(IntRect{0, 0, 10, 10}, IntRect{0, 0, 5, 11}));
  }
  // CRect::IntersectRectFast (0x180126C50) and FastContains (0x180223D10).
  {
    IntRect r{2, 3, 20, 30};
    CHECK(intersect_rect_fast(&r, IntRect{10, 10, 40, 40}));
    CHECK(r.left == 10 && r.top == 10 && r.right == 20 && r.bottom == 30);
    IntRect no_overlap{0, 0, 5, 5};
    CHECK(!intersect_rect_fast(&no_overlap, IntRect{10, 20, 30, 40}));
    // The whole rect is zeroed on failure, on both axes.
    CHECK(no_overlap.left == 0 && no_overlap.top == 0 &&
          no_overlap.right == 0 && no_overlap.bottom == 0);
    IntRect touching{0, 0, 10, 10};
    CHECK(!intersect_rect_fast(&touching, IntRect{10, 10, 20, 20}));
    IntRect inside{4, 4, 6, 6};
    CHECK(intersect_rect_fast(&inside, IntRect{0, 0, 10, 10}));
    CHECK(inside.left == 4 && inside.right == 6);  // unchanged

    const IntRect outer{0, 0, 10, 10};
    CHECK(fast_contains(outer, IntRect{0, 0, 10, 10}));  // equal edges pass
    CHECK(fast_contains(outer, IntRect{2, 2, 8, 8}));
    CHECK(fast_contains(outer, IntRect{}));  // the zero rect is inside
    CHECK(!fast_contains(outer, IntRect{-1, 0, 5, 5}));
    CHECK(!fast_contains(outer, IntRect{0, -1, 5, 5}));
    CHECK(!fast_contains(outer, IntRect{0, 0, 11, 5}));
    CHECK(!fast_contains(outer, IntRect{0, 0, 5, 11}));
  }
  // CRect::ExtendTo (0x18012D43C), IsRectStraight (0x18019FD10),
  // Size (0x180209554) and ClipTo (0x18023514C).
  {
    IntRect r{0, 0, 10, 10};
    extend_to(&r, IntPoint{5, 5});   // inside: unchanged
    CHECK(r.left == 0 && r.top == 0 && r.right == 10 && r.bottom == 10);
    extend_to(&r, IntPoint{-5, 20});  // left and bottom grow
    CHECK(r.left == -5 && r.top == 0 && r.right == 10 && r.bottom == 20);
    extend_to(&r, IntPoint{30, -7});  // right and top grow
    CHECK(r.left == -5 && r.top == -7 && r.right == 30 && r.bottom == 20);

    CHECK(is_rect_straight(IntRect{0, 0, 0, 0}));  // equal edges are straight
    CHECK(is_rect_straight(IntRect{1, 5, 5, 9}));
    CHECK(!is_rect_straight(IntRect{5, 5, 1, 9}));  // left > right
    CHECK(!is_rect_straight(IntRect{0, 9, 9, 5}));

    CHECK(rect_size(IntRect{10, 20, 30, 45}, 0) == 20u);  // width
    CHECK(rect_size(IntRect{10, 20, 30, 45}, 1) == 25u);  // height
    CHECK(rect_size(IntRect{30, 45, 10, 20}, 0) ==
          static_cast<unsigned>(-20));  // unsigned wrap-around

    IntRect inner{2, 3, 20, 30};
    CHECK(clip_to(&inner, IntRect{0, 0, 10, 10}));
    CHECK(inner.left == 2 && inner.top == 3 && inner.right == 10 &&
          inner.bottom == 10);
    IntRect unchanged{2, 3, 8, 9};
    CHECK(!clip_to(&unchanged, IntRect{10, 10, 20, 20}));  // no overlap
    CHECK(unchanged.left == 2 && unchanged.right == 8);     // untouched
    IntRect empty_self{5, 5, 5, 9};  // right == left: not strictly non-empty
    CHECK(!clip_to(&empty_self, IntRect{0, 0, 10, 10}));
    IntRect empty_clip{0, 0, 10, 10};
    CHECK(!clip_to(&empty_clip, IntRect{5, 5, 5, 9}));
  }
  // CRect::IsClear (0x180065458), FastIntersects (0x18006B0C0) and
  // Contains (0x180127D3C).
  {
    IntRect empty;
    CHECK(is_clear(empty));
    IntRect r{10, 20, 30, 40};
    CHECK(!is_clear(r));
    r.bottom = 0;  // any non-zero edge clears it
    CHECK(!is_clear(r));

    IntRect a{0, 0, 10, 10};
    CHECK(fast_intersects(a, IntRect{5, 5, 15, 15}));
    CHECK(!fast_intersects(a, IntRect{10, 0, 20, 10}));  // touching edges
    CHECK(!fast_intersects(a, IntRect{0, 10, 10, 20}));
    CHECK(!fast_intersects(a, IntRect{11, 0, 20, 10}));
    CHECK(!fast_intersects(a, IntRect{-20, -20, 0, 10}));  // right > left fails
    CHECK(fast_intersects(IntRect{0, 0, 10, 10}, IntRect{-5, -5, 5, 5}));

    CHECK(contains(a, IntPoint{0, 0}));    // the top-left corner is inside
    CHECK(contains(a, IntPoint{9, 9}));
    CHECK(!contains(a, IntPoint{10, 5}));  // right/bottom are exclusive
    CHECK(!contains(a, IntPoint{5, 10}));
    CHECK(!contains(a, IntPoint{-1, 5}));
    CHECK(!contains(a, IntPoint{5, -1}));
  }
  // CRect::SafeAddOffsets (0x180066350).
  {
    IntRect rect;
    rect.right = 100;
    rect.bottom = 100;
    IntRect offsets;
    offsets.left = 10;
    offsets.top = 20;
    offsets.right = 5;
    offsets.bottom = 5;
    safe_add_offsets(&rect, offsets);
    CHECK(rect.left == 10 && rect.top == 20 && rect.right == 95 &&
          rect.bottom == 95);
    // left == right -> both right and bottom are zeroed.
    rect = IntRect{};
    rect.right = 10;
    rect.bottom = 10;
    offsets = IntRect{};
    offsets.left = 10;
    safe_add_offsets(&rect, offsets);
    CHECK(rect.left == 10 && rect.right == 0 && rect.bottom == 0);
    // top == bottom -> zeroed too.
    rect = IntRect{};
    rect.right = 100;
    offsets = IntRect{};
    offsets.bottom = 1;
    safe_add_offsets(&rect, offsets);
    CHECK(rect.right == 0 && rect.bottom == 0);
  }
  // CFancyFormat::GetNormalizedFlexDirection (0x18042C0F0).
  {
    FancyFormatView format;
    format.field_16b = 0x05;
    CHECK(get_normalized_flex_direction(format) == 1);  // low two bits
    format.field_52e = 0x04;
    format.field_173 = 0x04;
    CHECK(get_normalized_flex_direction(format) == 1);  // origin 0
    format.field_174 = 0x08;  // bits 2-3 = 8 -> the third branch
    CHECK(get_normalized_flex_direction(format) == 3);
    format.field_173 = 0x00;
    CHECK(get_normalized_flex_direction(format) == 2);
    format.field_174 = 0x04;  // bits 2-3 = 4 -> the second branch
    format.field_173 = 0x08;
    CHECK(get_normalized_flex_direction(format) == 0);
  }
  // CFancyFormat::GetPageBreakInsideAvoid (0x180534AE4).
  {
    FancyFormatView format;
    CHECK(!get_page_break_inside_avoid(format));
    format.field_173 = 0x01;
    CHECK(get_page_break_inside_avoid(format));
    format.field_173 = 0xFE;  // only bit 0 matters
    CHECK(!get_page_break_inside_avoid(format));
    format.field_173 = 0xFF;
    CHECK(get_page_break_inside_avoid(format));
  }
  // CFancyFormat::IsPreserve3D (0x18053B1F4) and IsFigure (0x180524860).
  {
    FancyFormatView format;
    CHECK(!is_preserve3d(format));
    format.field_16c = 0x80;
    CHECK(is_preserve3d(format));
    format.field_16c = 0x7F;
    CHECK(!is_preserve3d(format));
    format.field_16c = 0xFF;
    CHECK(is_preserve3d(format));

    CHECK(!is_figure(format));  // 0 < 0x20
    format.field_173 = 0x1F;
    CHECK(!is_figure(format));
    format.field_173 = 0x20;  // >> 5 == 1
    CHECK(!is_figure(format));
    format.field_173 = 0x3F;
    CHECK(!is_figure(format));
    format.field_173 = 0x40;
    CHECK(is_figure(format));
    format.field_173 = 0x80;
    CHECK(is_figure(format));
  }
  // CFancyFormat::SetOpacity (0x180259E30).
  {
    FancyFormatView format;
    float in = 0.5f;
    set_opacity(&format, &in);
    CHECK(format.field_854 == 0.5f && (format.field_169 & 0x40));
    in = 1.0f;
    set_opacity(&format, &in);
    CHECK(format.field_854 == 1.0f && !(format.field_169 & 0x40));
    format.field_169 = 0xC0;  // other bits are kept
    in = 2.0f;
    set_opacity(&format, &in);
    CHECK(format.field_854 == 1.0f && format.field_169 == 0x80);
    in = -1.0f;
    set_opacity(&format, &in);
    CHECK(format.field_854 == 0.0f && (format.field_169 & 0x40));
    in = std::nanf("");
    set_opacity(&format, &in);
    CHECK(std::isnan(format.field_854) && (format.field_169 & 0x40));
  }
  // CFancyFormat::GetVisibility (0x1802ABC00).
  {
    FancyFormatView format;
    int out = -1;
    format.field_3 = 0x0B;
    CHECK(get_visibility(format, &out) == 0 && out == 3);
    format.field_3 = 0xF8;
    CHECK(get_visibility(format, &out) == 0 && out == 0);
    CHECK(get_visibility(format, nullptr) == static_cast<int>(0x80004003u));
  }
  // CFancyFormat::GetOpacity (0x1801C79B0).
  {
    FancyFormatView format;
    format.opacity = 0.25f;
    float out = -1.0f;
    CHECK(get_opacity(format, &out) == 0 && out == 0.25f);
    CHECK(get_opacity(format, nullptr) == static_cast<int>(0x80004003u));
  }
  // CFancyFormat::HasTransform (0x180375A80).
  {
    FancyFormatView format;
    auto make_one = [] {
      UnitValueStorage v;
      v.is_float = true;
      v.unit_type = 12;
      v.float_value = 1.0f;
      return v;
    };
    format.scale_x = make_one();
    format.scale_y = make_one();
    format.scale = make_one();
    format.rotate_x.unit_type = 12;
    format.rotate_y.unit_type = 12;
    format.translate_z.unit_type = 12;
    CHECK(!has_transform(format));  // identity
    TransformListView list;
    list.count = 2;
    format.transform_list = &list;
    CHECK(has_transform(format));
    format.transform_list = nullptr;
    format.translate_x.int_value = 5;
    CHECK(has_transform(format));
    format.translate_x.int_value = 0;
    format.rotate_angle = 45.0f;  // unit 0 keeps the value
    CHECK(has_transform(format));
    format.rotate_angle = 0.0f;
    format.scale_x.float_value = 2.0f;
    CHECK(has_transform(format));
    format.scale_x = make_one();
    format.rotate_unit = 9;  // GetConvertedValue abandons; the port reports false
    format.rotate_angle = 1.0f;
    CHECK(!has_transform(format));
  }
  // CFancyFormat::HasDisplayTransform3D (0x180030BC0).
  {
    FancyFormatView format;
    auto make_one = [] {
      UnitValueStorage v;
      v.is_float = true;
      v.unit_type = 12;
      v.float_value = 1.0f;
      return v;
    };
    format.scale_x = make_one();
    format.scale_y = make_one();
    format.scale = make_one();
    format.rotate_x.unit_type = 12;
    format.rotate_y.unit_type = 12;
    format.translate_z.unit_type = 12;
    CHECK(!has_display_transform3d(format));  // identity
    format.translate_x.int_value = 5;  // a 2D transform is not 3D
    CHECK(!has_display_transform3d(format));
    format.translate_x.int_value = 0;
    format.rotate_angle = 45.0f;
    CHECK(!has_display_transform3d(format));
    format.rotate_angle = 0.0f;
    // A transform list with +0x18 set is 3D.
    TransformListView list;
    list.count = 2;
    format.transform_list = &list;
    CHECK(!has_display_transform3d(format));
    list.field18 = 1;
    CHECK(has_display_transform3d(format));
    // A 3D individual transform (z translate) is 3D.
    format.transform_list = nullptr;
    format.translate_z.int_value = 3;
    CHECK(has_display_transform3d(format));
    format.translate_z.int_value = 0;
    // +0x330 needs a non-zero +0x32C value - but only once the body has
    // fallen through to the common tail (a 2D translate does that).
    format.translate_x.int_value = 5;
    format.field_330 = 1;
    CHECK(!has_display_transform3d(format));
    format.field_32c.int_value = 2;
    CHECK(has_display_transform3d(format));
  }
  // CFancyFormat::HasDisplayTransform2D (0x180030A60).
  {
    FancyFormatView format;
    // The all-identity format.
    auto make_one = [] {
      UnitValueStorage v;
      v.is_float = true;
      v.unit_type = 12;
      v.float_value = 1.0f;
      return v;
    };
    format.scale_x = make_one();
    format.scale_y = make_one();
    format.scale = make_one();
    format.rotate_x.unit_type = 12;
    format.rotate_y.unit_type = 12;
    format.translate_z.unit_type = 12;
    CHECK(!has_display_transform2d(format));
    format.translate_x.int_value = 5;  // a translate -> common -> true
    CHECK(has_display_transform2d(format));
    format.translate_x.int_value = 0;
    format.rotate_angle = 45.0f;  // unit 0 keeps the value
    CHECK(has_display_transform2d(format));
    format.rotate_angle = 0.0f;
    format.scale_x.float_value = 2.0f;
    CHECK(has_display_transform2d(format));
    format.scale_x = make_one();
    // A non-empty transform list goes straight to common.
    TransformListView list;
    list.count = 2;
    format.transform_list = &list;
    CHECK(has_display_transform2d(format));
    list.field18 = 1;
    CHECK(!has_display_transform2d(format));
    // +0x330 with a zero value at +0x32C suppresses the transform.
    format.transform_list = nullptr;
    format.field_330 = 1;
    format.translate_x.int_value = 5;
    CHECK(!has_display_transform2d(format));
    format.field_32c.int_value = 3;
    CHECK(has_display_transform2d(format));
  }
  // CFancyFormat::Has3DIndividualTransform (0x18024FD44).
  {
    FancyFormatView format;
    CHECK(has_3d_individual_transform(format));  // rotate/scale default differ
    // The all-identity format.
    format.translate_z.unit_type = 12;
    format.rotate_x.unit_type = 12;
    format.rotate_y.unit_type = 12;
    format.scale_x.is_float = true;
    format.scale_x.unit_type = 12;
    format.scale_x.float_value = 1.0f;
    format.scale_y.is_float = true;
    format.scale_y.unit_type = 12;
    format.scale_y.float_value = 1.0f;
    format.scale.is_float = true;
    format.scale.unit_type = 12;
    format.scale.float_value = 1.0f;
    CHECK(!has_3d_individual_transform(format));
    format.translate_z.unit_type = 23;  // calc z translate
    CHECK(has_3d_individual_transform(format));
    format.translate_z.unit_type = 12;
    format.translate_z.int_value = 5;  // non-zero z translate
    CHECK(has_3d_individual_transform(format));
    format.translate_z.int_value = 0;
    format.rotate_x.is_float = true;
    format.rotate_x.float_value = 30.0f;  // rotate x is a unit-12 float now
    CHECK(has_3d_individual_transform(format));
    format.rotate_x.float_value = 0.0f;
    format.scale.float_value = 2.0f;  // the z scale IsScale3D reads is not 1
    CHECK(has_3d_individual_transform(format));
  }
  // CFancyFormat::HasPerspective (0x180527C60).
  {
    FancyFormatView format;
    CHECK(!has_perspective(format));  // unit 0
    format.perspective.unit_type = 15;  // enum
    CHECK(!has_perspective(format));
    format.perspective.unit_type = 9;
    CHECK(!has_perspective(format));  // zero value
    format.perspective.int_value = 5;
    CHECK(has_perspective(format));
    format.perspective.is_float = true;
    format.perspective.float_value = 0.00005f;  // |x| < 0.0001
    CHECK(!has_perspective(format));
    format.perspective.float_value = 0.5f;
    CHECK(has_perspective(format));
  }
  // CFancyFormat::IsRotate3D (0x18024FDE4).
  {
    FancyFormatView format;
    CHECK(is_rotate3d(format));  // unit 0 is not equal to the unit-12 zero
    format.rotate_x.unit_type = 12;
    format.rotate_y.unit_type = 12;
    CHECK(!is_rotate3d(format));  // both zero values
    format.rotate_x.is_float = true;
    format.rotate_x.float_value = 45.0f;
    CHECK(is_rotate3d(format));
    format.rotate_x.float_value = 0.0f;
    CHECK(!is_rotate3d(format));
    format.rotate_y.int_value = 1;
    CHECK(is_rotate3d(format));
    format.rotate_y.int_value = 0;
    format.rotate_y.unit_type = 8;  // a different unit is never equal
    CHECK(is_rotate3d(format));
  }
  // CFancyFormat::HasTranslate (0x18037AD30).
  {
    FancyFormatView format;
    CHECK(!has_translate(format));  // all zero
    format.translate_x.is_float = true;
    format.translate_x.float_value = 0.00005f;  // below the threshold
    CHECK(!has_translate(format));
    format.translate_x.float_value = 0.5f;
    CHECK(has_translate(format));
    format.translate_x.float_value = std::nanf("");
    CHECK(has_translate(format));  // unordered compares like the DLL
    format = FancyFormatView{};
    format.translate_y.int_value = 3;
    CHECK(has_translate(format));
    format = FancyFormatView{};
    format.translate_z.unit_type = 23;  // calc, even with a zero value
    CHECK(has_translate(format));
    format.translate_z.unit_type = 9;
    CHECK(!has_translate(format));
  }
  // CFancyFormat::HasScale (0x1803DBB20).
  {
    FancyFormatView format;
    CHECK(has_scale(format));  // unit 0 is not 12
    const auto make_one = [] {
      UnitValueStorage v;
      v.is_float = true;
      v.unit_type = 12;
      v.float_value = 1.0f;
      return v;
    };
    format.scale_x = make_one();
    CHECK(has_scale(format));  // y and z still zero
    format.scale_y = make_one();
    format.scale = make_one();
    CHECK(!has_scale(format));  // all identity
    format.scale_x.float_value = 2.0f;
    CHECK(has_scale(format));
    format.scale_x.float_value = 1.0f;
    format.scale_x.is_float = false;
    format.scale_x.int_value = 10000;  // 10000 / 10000 == 1.0
    CHECK(!has_scale(format));
    format.scale_y.float_value = 0.5f;
    CHECK(has_scale(format));
  }
  // CFancyFormat::HasRotate (0x1803DBC00).
  {
    FancyFormatView format;
    CHECK(!has_rotate(format));  // unit 0, zero angle
    format.rotate_angle = 1.0f;
    CHECK(has_rotate(format));  // unit 0, no conversion
    format.rotate_unit = 24;    // rad
    CHECK(has_rotate(format));
    format.rotate_unit = 25;  // deg: 1 * 180 / pi
    CHECK(has_rotate(format));
    format.rotate_angle = 0.0f;
    CHECK(!has_rotate(format));
    format.rotate_unit = 26;  // grad: 0.5 * 200
    format.rotate_angle = 0.5f;
    CHECK(has_rotate(format));
    format.rotate_unit = 27;  // turn: 2pi / 2pi
    format.rotate_angle = 6.28318548f;
    CHECK(has_rotate(format));
    format.rotate_angle = 0.0f;
    CHECK(!has_rotate(format));
    format.rotate_angle = 1.0f;
    format.rotate_unit = 9;  // the DLL abandons here
    CHECK(!has_rotate(format));
    format.rotate_unit = 30;
    CHECK(!has_rotate(format));
  }
  // CFancyFormat::IsScale3D (0x18024FD9C).
  {
    FancyFormatView format;
    format.scale.is_float = true;
    format.scale.unit_type = 12;
    format.scale.float_value = 1.0f;
    CHECK(!is_scale3d(format));  // exactly one
    format.scale.float_value = 2.0f;
    CHECK(is_scale3d(format));
    format.scale.float_value = 1.0f;
    format.scale.unit_type = 8;
    CHECK(is_scale3d(format));  // a different unit is never equal
  }
  // CFancyFormat::HasTransformList (0x1803DB970).
  {
    FancyFormatView format;
    CHECK(!has_transform_list(format));  // no list
    TransformListView list;
    format.transform_list = &list;
    CHECK(!has_transform_list(format));  // empty list
    list.count = 2;
    CHECK(has_transform_list(format));
  }
  // CFancyFormat::GetObjectPosition worker (0x18029CCF0).
  {
    FancyFormatView format;
    format.field_404.int_value = 4;
    format.field_40c.int_value = 5;
    UnitValueStorage out[2];
    CHECK(get_object_position(format, 2, out));
    CHECK(out[0].int_value == 4 && out[1].int_value == 5);
    out[0].unit_type = 0;
    CHECK(!get_object_position(format, 1, out));  // the DLL abandons
    CHECK(out[0].unit_type == 0);                  // untouched
  }
  // CFancyFormat::GetPerspectiveOrigin worker (0x18029CD60).
  {
    FancyFormatView format;
    format.field_33c.int_value = 7;
    format.field_344.int_value = 8;
    UnitValueStorage out[2];
    CHECK(get_perspective_origin(format, 2, out));
    CHECK(out[0].int_value == 7 && out[1].int_value == 8);
    out[0].unit_type = 0;
    CHECK(!get_perspective_origin(format, 3, out));  // the DLL abandons
    CHECK(out[0].unit_type == 0);                     // untouched
  }
  // CFancyFormat::GetTransformOrigin worker (0x18029B750).
  {
    FancyFormatView format;
    format.field_31c.int_value = 10;
    format.field_324.int_value = 20;
    format.field_32c.int_value = 30;
    UnitValueStorage out[3];
    CHECK(get_transform_origin(format, 3, out));
    CHECK(out[0].int_value == 10 && out[1].int_value == 20 &&
          out[2].int_value == 30);
    out[0].unit_type = 0;
    CHECK(!get_transform_origin(format, 2, out));  // the DLL abandons
    CHECK(out[0].unit_type == 0);                   // untouched
  }
  // CFancyFormat::GetScale worker (0x18029B650).
  {
    FancyFormatView format;
    format.scale_x.unit_type = 9;
    format.scale_x.int_value = 1;
    format.scale_y.unit_type = 12;
    format.scale_y.int_value = 2;
    format.scale.unit_type = 22;
    format.scale.int_value = 3;
    UnitValueStorage out[3];
    CHECK(get_scale(format, 3, out));
    CHECK(out[0].int_value == 1 && out[1].int_value == 2 &&
          out[2].int_value == 3);
    out[0].unit_type = 0;
    CHECK(!get_scale(format, 1, out));  // the DLL abandons
    CHECK(out[0].unit_type == 0);       // untouched
  }
  // CFancyFormat::GetRotate worker (0x18029A1D0).
  {
    FancyFormatView format;
    format.rotate_angle = 45.0f;
    format.rotate_unit = 25;
    format.rotate_x.unit_type = 12;
    format.rotate_y.unit_type = 13;
    format.rotate_z.unit_type = 14;
    UnitValueStorage out[4];
    CHECK(get_rotate(format, 1, out));
    CHECK(out[0].float_value == 45.0f && out[0].unit_type == 25);
    CHECK(out[1].unit_type == 12 && out[2].unit_type == 13 &&
          out[3].unit_type == 14);
    format.field_3d1 = 1;
    CHECK(get_rotate(format, 1, out));
    CHECK(out[0].is_float);
    out[0].unit_type = 0;
    CHECK(!get_rotate(format, 2, out));  // the DLL abandons
    CHECK(out[0].unit_type == 0);        // untouched
  }
  // CTransitionDescriptor::GetPrecisionType (0x1801551F8).
  {
    TransitionDescriptorView descriptor;
    CHECK(get_precision_type(descriptor) == 0);  // no holder
    TransitionValueHolderView holder;
    descriptor.field_0 = &holder;
    CHECK(get_precision_type(descriptor) == 0);  // no property
    TransitionPropertyView prop;
    holder.field_8 = &prop;
    CHECK(get_precision_type(descriptor) == 0);
    prop.field_2c = 0x20;
    CHECK(get_precision_type(descriptor) == 1);
    prop.field_2c = 0xDF;  // bit 5 clear
    CHECK(get_precision_type(descriptor) == 0);
    prop.field_2c = -1;
    CHECK(get_precision_type(descriptor) == 1);
  }
  // CUnitValue::FormatBSTR (0x1808040BC).
  {
    UnitValueStorage value;
    value.unit_type = 9;
    value.int_value = 250;
    CssParseTreatment treatment;
    std::u16string out;
    CHECK(format_bstr(value, treatment, nullptr, 0, true, nullptr, &out));
    CHECK(out == u"2.5px");
    value.unit_type = 0;
    CHECK(format_bstr(value, treatment, nullptr, 0, true, nullptr, &out));
    CHECK(out.empty());
    value.unit_type = 23;  // calc without a holder
    CHECK(!format_bstr(value, treatment, nullptr, 0, true, nullptr, &out));
    CHECK(out.empty());  // untouched on failure
  }
  // Css3Calc::Compare (0x1802A1610) and AreEqual (0x180217DF8).
  {
    CalcSerializerState a;
    CalcStackElement e;
    e.value.unit_type = 9;
    e.value.int_value = 250;
    e.kind = 0;
    e.group_length = 1;
    a.elements = {e};
    a.clamp = 3;
    CalcSerializerState b = a;
    CHECK(compare_calcs(a, b));
    b.clamp = 4;
    CHECK(!compare_calcs(a, b));
    b = a;
    b.field_0c = 1;
    CHECK(!compare_calcs(a, b));
    b = a;
    b.elements.push_back(e);
    CHECK(!compare_calcs(a, b));
    b = a;
    b.elements[0].value.int_value = 251;
    CHECK(!compare_calcs(a, b));
    b = a;
    b.elements[0].group_length = 2;
    CHECK(!compare_calcs(a, b));
    b = a;
    b.elements[0].value.is_float = true;
    b.elements[0].value.float_value = 1.0f;
    a.elements[0].value.is_float = true;
    a.elements[0].value.float_value = 1.0f;
    CHECK(compare_calcs(a, b));  // identical float bits
    b.elements[0].value.float_value = 1.5f;
    CHECK(!compare_calcs(a, b));
    CHECK(are_equal_calcs(&a, &a));
    CHECK(!are_equal_calcs(&a, nullptr));
    CHECK(!are_equal_calcs(nullptr, nullptr) == false);  // both null are equal
    CalcSerializerState c = a;
    CHECK(are_equal_calcs(&a, &c));
  }
  // CHtmTag::AtomizeFromStandardsTagStrings (0x180C21F6C).
  {
    HtmTagAtomizeView tag;
    int tag_calls = 0;
    int ns_calls = 0;
    auto tag_atoms = [&](const char16_t* name) {
      ++tag_calls;
      return name == u16string(u"div") ? 11 : 99;
    };
    auto ns_atoms = [&](const char16_t* name) {
      ++ns_calls;
      return name == u16string(u"http://www.w3.org/1999/xhtml") ? 21 : 98;
    };
    // The flag checks come first and change nothing.
    CHECK(atomize_from_standards_tag_strings(&tag, tag_atoms, ns_atoms) ==
          AtomizeStatus::missing_name_flag);
    CHECK(tag.flags == 0 && tag.tag_atom == -1);
    // The name flag is checked first, so 0x800 alone still reports it.
    tag.flags = HtmTagAtomizeView::kHasAtoms;
    CHECK(atomize_from_standards_tag_strings(&tag, tag_atoms, ns_atoms) ==
          AtomizeStatus::missing_name_flag);
    tag.flags = HtmTagAtomizeView::kHasName | HtmTagAtomizeView::kHasAtoms;
    CHECK(atomize_from_standards_tag_strings(&tag, tag_atoms, ns_atoms) ==
          AtomizeStatus::already_atomized);
    CHECK(tag.flags ==
          (HtmTagAtomizeView::kHasName | HtmTagAtomizeView::kHasAtoms));

    // A null tag name (and an empty one) leaves the tag atom at -1.
    HtmTagAtomizeView named;
    named.flags = HtmTagAtomizeView::kHasName;
    named.name = u"";
    CHECK(atomize_from_standards_tag_strings(&named, tag_atoms, ns_atoms) ==
          AtomizeStatus::ok);
    CHECK(named.tag_atom == -1);
    CHECK(named.flags == (HtmTagAtomizeView::kHasName |
                          HtmTagAtomizeView::kAtomized));

    // Tag name, namespace and a distinct local name: three lookups.
    HtmTagAtomizeView full;
    full.flags = HtmTagAtomizeView::kHasName;
    full.name = u"div";
    full.namespace_name = u"http://www.w3.org/1999/xhtml";
    full.local_name = u"span";
    tag_calls = ns_calls = 0;
    CHECK(atomize_from_standards_tag_strings(&full, tag_atoms, ns_atoms) ==
          AtomizeStatus::ok);
    CHECK(full.tag_atom == 11 && full.namespace_atom == 21 &&
          full.local_atom == 98);
    CHECK(tag_calls == 1 && ns_calls == 2);

    // The same pointer for namespace and local name reuses the namespace atom.
    const char16_t* shared = u"http://www.w3.org/1999/xhtml";
    HtmTagAtomizeView same;
    same.flags = HtmTagAtomizeView::kHasName;
    same.name = u"div";
    same.namespace_name = shared;
    same.local_name = shared;
    tag_calls = ns_calls = 0;
    CHECK(atomize_from_standards_tag_strings(&same, tag_atoms, ns_atoms) ==
          AtomizeStatus::ok);
    CHECK(same.namespace_atom == 21 && same.local_atom == 21);
    CHECK(ns_calls == 1);

    // A null namespace still atomizes the local name.
    HtmTagAtomizeView local_only;
    local_only.flags = HtmTagAtomizeView::kHasName;
    local_only.local_name = u"span";
    CHECK(atomize_from_standards_tag_strings(&local_only, tag_atoms, ns_atoms) ==
          AtomizeStatus::ok);
    CHECK(local_only.namespace_atom == -1 && local_only.local_atom == 98);
  }
  // CUnitValue::GetPixelValue (0x180429940),
  // InitFromCppSerializedData (0x18023C948) and SetFromVariant (0x18039E0D0).
  {
    CUnitInfoFields info;
    int out = 99;
    UnitValueStorage zero;  // unit 0
    CHECK(get_pixel_value(zero, info, 0, 0, false, &out));
    CHECK(out == 0);
    UnitValueStorage raw;
    raw.int_value = 13;
    raw.unit_type = 8;
    CHECK(get_pixel_value(raw, info, 0, 0, false, &out));
    CHECK(out == 13);  // units 8/13/14 return the stored value

    UnitValueStorage value;
    CHECK(init_from_cpp_serialized_data(&value, 42, 1.5f, 10, 0) == 0);
    CHECK(value.unit_type == 10 && value.int_value == 42);
    CHECK(!value.is_float);
    CHECK(init_from_cpp_serialized_data(&value, 42, 1.5f, 10, 1) == 1);
    CHECK(value.float_value == 1.5f && value.is_float);
    // Units 24..29 clear the float flag.
    CHECK(init_from_cpp_serialized_data(&value, 0, 2.0f, 24, 1) == 1);
    CHECK(value.unit_type == 24 && !value.is_float);
    CHECK(value.float_value == 2.0f);
    CHECK(init_from_cpp_serialized_data(&value, 7, 2.0f, 30, 1) == 1);
    CHECK(value.is_float);

    VariantView variant;
    variant.vt = 20;  // VT_LLONG
    // Bytes: value 0x2A, unit 9, float flag 1.
    variant.ll_val = 0x000001090000002ALL;
    UnitValueStorage from_variant;
    set_from_variant(&from_variant, variant);
    CHECK(from_variant.int_value == 42);
    CHECK(from_variant.unit_type == 9);
    CHECK(from_variant.is_float);
    variant.vt = 3;  // VT_I4: everything is zeroed
    variant.ll_val = 0x000001090000002ALL;
    set_from_variant(&from_variant, variant);
    CHECK(from_variant.int_value == 0 && from_variant.unit_type == 0);
    CHECK(!from_variant.is_float);
  }
  // CUnitValue::SetLegacyShiftedAndMaskedValue (0x18053BAEC) and
  // IsLegalToHaveNoUnitTypeSpecifier (0x1804900BC).
  {
    UnitValueStorage value;
    value.int_value = 0;
    CHECK(set_legacy_shifted_and_masked_value(&value, (5 << 4) | 9) == 9);
    CHECK(value.unit_type == 9 && value.int_value == 5);
    UnitValueStorage as_float;
    as_float.is_float = true;
    CHECK(set_legacy_shifted_and_masked_value(&as_float, (100 << 4) | 9) == 9);
    // Unit 9 has the float scale 100: 100 / 100 == 1.
    CHECK(as_float.float_value == 1.0f);
    // The unit is masked to the low nibble: 40 & 0xF is unit 8 (scale 1),
    // and 40 also raises the shifted value ((1600 + 40) >> 4 == 102).
    CHECK(set_legacy_shifted_and_masked_value(&as_float, (100 << 4) | 40) == 8);
    CHECK(as_float.float_value == 102.0f);
    // Unit 0 has no float scale: the value is 0.
    CHECK(set_legacy_shifted_and_masked_value(&as_float, (100 << 4) | 0) == 0);
    CHECK(as_float.float_value == 0.0f);
    // The sign is kept by the arithmetic shift.
    UnitValueStorage negative;
    CHECK(set_legacy_shifted_and_masked_value(&negative, (-16 << 4) | 2) == 2);
    CHECK(negative.int_value == -16);

    CssParseTreatment treatment;
    NumericValueParseContext ctx;
    CHECK(is_legal_to_have_no_unit_type_specifier(treatment, ctx, false));
    treatment.flags41 = 4;  // demands a unit with no digits and no sign
    CHECK(!is_legal_to_have_no_unit_type_specifier(treatment, ctx, false));
    treatment.flags40 = 1;
    CHECK(is_legal_to_have_no_unit_type_specifier(treatment, ctx, false));
    ctx.ok = 1;  // digits present: no demand
    CHECK(is_legal_to_have_no_unit_type_specifier(treatment, ctx, false));
    ctx.ok = 0;
    treatment.flags42 = 4;  // an argument with no digits is rejected
    CHECK(!is_legal_to_have_no_unit_type_specifier(treatment, ctx, true));
    ctx.ok = 1;
    CHECK(is_legal_to_have_no_unit_type_specifier(treatment, ctx, true));
    treatment.flags41 = 0x84;  // the sign bit set: the demand does not apply
    ctx.ok = 0;
    CHECK(is_legal_to_have_no_unit_type_specifier(treatment, ctx, false));
  }
  // CUnitValue::ScaleTo (0x180163D50) and IsNullOrZero (0x180257A74).
  {
    UnitValueStorage value;
    value.int_value = 50;
    value.unit_type = 0;  // a zero unit is ignored
    scale_to(&value, 8);
    CHECK(value.int_value == 50 && value.unit_type == 0);
    // A float value only changes its unit.
    UnitValueStorage as_float;
    as_float.float_value = 1.5f;
    as_float.unit_type = 6;
    as_float.is_float = true;
    scale_to(&as_float, 8);
    CHECK(as_float.unit_type == 9 && as_float.is_float);
    CHECK(as_float.float_value == 1.5f);
    // Unit 10 (%) has scale 100: the value is unchanged, the unit becomes 9.
    UnitValueStorage percent;
    percent.int_value = 42;
    percent.unit_type = 10;
    scale_to(&percent, 16);
    CHECK(percent.int_value == 42 && percent.unit_type == 9);
    // Unit 13 has scale 1: MulDiv(7, 100, 1) == 700.
    UnitValueStorage scale_one;
    scale_one.int_value = 7;
    scale_one.unit_type = 13;
    scale_to(&scale_one, 0);
    CHECK(scale_one.int_value == 700 && scale_one.unit_type == 9);
    // An out-of-range unit has no TypeNames record: the value is zeroed.
    UnitValueStorage unknown;
    unknown.int_value = 5;
    unknown.unit_type = 40;
    scale_to(&unknown, 8);
    CHECK(unknown.int_value == 0 && unknown.unit_type == 40);

    UnitValueStorage nul;
    CHECK(is_null_or_zero(nul));  // unit 0
    UnitValueStorage zero;
    zero.unit_type = 10;  // a non-zero unit with a zero value
    CHECK(is_null_or_zero(zero));
    UnitValueStorage nonzero;
    nonzero.int_value = 1;
    nonzero.unit_type = 10;
    CHECK(!is_null_or_zero(nonzero));
  }
  // CBufferedStr::Set (0x18012099C) and Free (0x180120A64).
  {
    BufferedStrModel buffer;
    buffered_str_set(&buffer, u"hello");
    CHECK(buffer.length == 5 && buffer.capacity == 1024);
    CHECK(u16string(buffer.data.c_str()) == u"hello");
    CHECK(buffer.data.size() == 1024);
    buffered_str_set(&buffer, nullptr);  // frees, then an empty text
    CHECK(buffer.length == 0 && buffer.capacity == 1024);
    CHECK(u16string(buffer.data.c_str()) == u"");
    // A long source gets length + 1 units of capacity.
    const std::u16string long_source(1024, u'x');
    buffered_str_set(&buffer, long_source.c_str());
    CHECK(buffer.length == 1024 && buffer.capacity == 1025);
    CHECK(u16string(buffer.data.c_str()) == long_source);
    const unsigned capacity = buffer.capacity;
    buffered_str_free(&buffer);
    CHECK(buffer.data.empty());        // the pointer is nulled
    CHECK(buffer.capacity == capacity);  // capacity and length are untouched
    CHECK(buffer.length == 1024);
    buffered_str_free(&buffer);  // a null block is a no-op
    CHECK(buffer.data.empty());
    // A 1023-unit source keeps the 1024 capacity.
    buffered_str_set(&buffer, std::u16string(1023, u'y').c_str());
    CHECK(buffer.capacity == 1024 && buffer.length == 1023);
  }
  // CBufferedStr::QuickAppend (0x18011C4E0).
  {
    BufferedStrModel buffer;
    quick_append(&buffer, u"abc", 3);
    CHECK(buffer.capacity == 1024 && buffer.length == 3);
    CHECK(u16string(buffer.data.c_str()) == u"abc");
    quick_append(&buffer, u"de", 2);  // no growth
    CHECK(buffer.capacity == 1024 && buffer.length == 5);
    CHECK(u16string(buffer.data.c_str()) == u"abcde");
    // A NUL stops the copy, but the whole length is still added.
    quick_append(&buffer, u"x\0y", 3);
    CHECK(buffer.length == 8);
    CHECK(u16string(buffer.data.c_str()) == u"abcdex");
    // A large append grows by length + 1.
    BufferedStrModel big;
    quick_append(&big, u"a", 1);
    const std::u16string source(1025, u'z');
    quick_append(&big, source.c_str(), source.size());
    CHECK(big.capacity == 1024 + 1026);
    CHECK(big.length == 1026);
  }
  // Css3Calc::GetStringCStrAppend (0x18080B910).
  {
    CalcSerializerState calc;
    CalcStackElement e;
    e.value.unit_type = 9;
    e.value.int_value = 250;
    calc.elements = {e};
    CStrModel text;
    get_string_cstr_append(&text, &calc);
    CHECK(u16string(text.text()) == u"calc(2.5px)");
    get_string_cstr_append(&text, &calc);
    CHECK(u16string(text.text()) == u"calc(2.5px)calc(2.5px)");  // appended
    // A unit-8 operand has no CUnitInfo here; the DLL would dereference null,
    // the port's GetString returns null and Append ignores it.
    CalcSerializerState zzz;
    CalcStackElement z;
    z.value.unit_type = 8;
    z.value.is_float = true;
    z.value.float_value = 1.0f;
    zzz.elements = {z};
    CStrModel text2;
    get_string_cstr_append(&text2, &zzz);
    CHECK(u16string(text2.text()).empty());
  }
  // ENUMDESC::StringPtrAndLengthFromEnum (0x180225CCC) and
  // Css3Calc::HasViewportUnit (0x18080B93C).
  {
    const EnumEntry entries[] = {
        {u"a", 1, 1}, {u"bb", 2, 2}, {u"ccc", 3, 3}};
    const char16_t* name = nullptr;
    int length = -1;
    CHECK(string_ptr_and_length_from_enum(entries, 3, 2, &name, &length) == 0);
    CHECK(u16string(name) == u"bb" && length == 2);
    name = nullptr;
    length = -1;
    CHECK(string_ptr_and_length_from_enum(entries, 3, 4, &name, &length) ==
          static_cast<int>(0x80070057u));
    CHECK(name == nullptr && length == -1);  // untouched
    CHECK(string_ptr_and_length_from_enum(entries, 0, 1, &name, &length) ==
          static_cast<int>(0x80070057u));

    CHECK(!has_viewport_unit({}));
    CalcStackElement vh;
    vh.value.unit_type = 16;
    CHECK(has_viewport_unit({vh}));
    CalcStackElement vw;
    vw.value.unit_type = 17;
    CHECK(has_viewport_unit({vw}));
    CalcStackElement px;
    px.value.unit_type = 9;
    CHECK(!has_viewport_unit({px}));
    CHECK(has_viewport_unit({px, vw}));
  }
  // CStr::Compare (0x180333F1C) and StringSpan (0x18041B61C).
  {
    CStrModel text;
    text.Set(u"HeLLo");
    CHECK(text.Compare(u"hello"));
    CHECK(text.Compare(u"HELLO"));
    CHECK(!text.Compare(u"hell"));
    CHECK(!text.Compare(u"helloo"));
    CHECK(!text.Compare(u"hellp"));
    const std::u16string_view span = text.StringSpan();
    CHECK(span.data() == text.text() && span.size() == 5);
    CStrModel empty;
    CHECK(empty.StringSpan().size() == 0);
    CHECK(empty.Compare(u""));
  }
  // CStr::EqualsMemcmp (0x180085664) and CStr::CopyToWString (0x180808B04).
  {
    CStrModel text;
    text.Set(u"abc");
    CHECK(text.EqualsMemcmp(u"abc", 3));
    CHECK(!text.EqualsMemcmp(u"abd", 3));
    CHECK(!text.EqualsMemcmp(u"ab", 2));  // length mismatch
    CHECK(!text.EqualsMemcmp(u"abcd", 4));
    CHECK(text.CopyToWString() == u"abc");
    CStrModel empty;
    CHECK(empty.EqualsMemcmp(nullptr, 0));
    CHECK(empty.CopyToWString().empty());
  }
  // IsTemporaryDISPID (0x18033A0F8): the fixed values and the 0x8001177D
  // range are temporary; ordinary DISPIDs are not.
  {
    CHECK(is_temporary_dispid(-2147411920));
    CHECK(is_temporary_dispid(-2147412003));
    CHECK(is_temporary_dispid(-2147411873));
    CHECK(is_temporary_dispid(-2147411872));
    CHECK(is_temporary_dispid(-2147411853));
    CHECK(is_temporary_dispid(-2147412099));  // 0x8001177D
    CHECK(is_temporary_dispid(-2147412098));
    CHECK(!is_temporary_dispid(0));
    CHECK(!is_temporary_dispid(1));
    CHECK(!is_temporary_dispid(125));
    CHECK(!is_temporary_dispid(0x1234));
    // Every temporary DISPID is in the internal 0x8001xxxx space.
    CHECK(is_internal_dispid(-2147412099));
  }
  // IsEmptyOrIsValidNumber (0x1800D30B0) and SanitizeEmailValue
  // (0x1802DD94C).
  {
    u16string normalized = u"stale";
    CHECK(is_empty_or_valid_number(u"", false, &normalized));
    CHECK(normalized.empty());
    CHECK(is_empty_or_valid_number(u"1.5", false, &normalized));
    CHECK(normalized == u"1.5");
    CHECK(!is_empty_or_valid_number(u"abc", false, &normalized));
    u16string text = u"  a  b  ";
    CHECK(sanitize_email_value(&text, false) == 4);
    CHECK(text == u"a  b");  // the run stays as spaces; the ends are dropped
    text = u"a , b";
    sanitize_email_value(&text, false);
    CHECK(text == u"a , b");
    text = u"a , b";
    sanitize_email_value(&text, true);
    CHECK(text == u"a,b");
    text = u"\t\n a";
    CHECK(sanitize_email_value(&text, false) == 1);
    CHECK(text == u"a");
    text = u"\t\r\n";
    CHECK(sanitize_email_value(&text, false) == 0);
    CHECK(text.empty());
  }
  // Css3Calc::Create (0x18080B6EC) and ParseFunction (0x18041F724).
  {
    auto tok = [](CssTokenType type, const char16_t* number = u"",
                  const char16_t* text = u"") {
      CssToken t;
      t.type = type;
      t.number_text = number;
      t.string = text;
      return t;
    };
    CssParseTreatment treatment;
    CalcSerializerState calc;
    // calc(2): the function token is skipped, then 2 is parsed and validated.
    CssTokenStreamModel simple({tok(CssTokenType::Function, u"", u"calc"),
                                tok(CssTokenType::Number, u"2"),
                                tok(CssTokenType::RParen)});
    CHECK(create_calc(&simple, treatment, false, &calc) == 0);
    CHECK(calc.elements.size() == 1 && calc.elements[0].value.float_value == 2.0f);
    CHECK(calc.simplified);
    // calc(2 + 3) simplifies to 5.
    CssTokenStreamModel sum({tok(CssTokenType::Function, u"", u"calc"),
                             tok(CssTokenType::Number, u"2"),
                             tok(CssTokenType::Whitespace),
                             tok(CssTokenType::Plus),
                             tok(CssTokenType::Whitespace),
                             tok(CssTokenType::Number, u"3"),
                             tok(CssTokenType::RParen)});
    CalcSerializerState folded;
    CHECK(create_calc(&sum, treatment, true, &folded) == 0);
    CHECK(folded.is_webkit);
    CHECK(folded.elements.size() == 1 &&
          folded.elements[0].value.float_value == 5.0f);
    // A dangling operator fails validation (E_FAIL) and leaves the output
    // untouched.
    CssTokenStreamModel bad({tok(CssTokenType::Function, u"", u"calc"),
                             tok(CssTokenType::Number, u"2"),
                             tok(CssTokenType::Whitespace),
                             tok(CssTokenType::Plus),
                             tok(CssTokenType::Whitespace),
                             tok(CssTokenType::RParen)});
    CalcSerializerState untouched;
    untouched.clamp = 42;
    CHECK(create_calc(&bad, treatment, false, &untouched) ==
          static_cast<int>(0x80004005u));
    CHECK(untouched.clamp == 42);
    // treatment+41 bit 0 makes the number parse reject an `ok` value.
    treatment.flags41 = 1;
    CssTokenStreamModel px({tok(CssTokenType::Function, u"", u"calc"),
                            tok(CssTokenType::Dimension, u"2", u"px"),
                            tok(CssTokenType::RParen)});
    CalcSerializerState rejected;
    CHECK(create_calc(&px, treatment, false, &rejected) ==
          static_cast<int>(0x80070057u));
    treatment.flags41 = 0;
  }
  // HandleNumber (0x1802DCC90), HandleUnit (0x180420400), HandleValue
  // (0x1804202F8), HandlePossibleUnaryOp (0x180420498) and
  // ParseAndCreateExpression (0x1804200FC).
  {
    auto tok = [](CssTokenType type, const char16_t* number = u"",
                  const char16_t* text = u"") {
      CssToken t;
      t.type = type;
      t.number_text = number;
      t.string = text;
      return t;
    };
    std::vector<CalcStackElement> out;
    handle_number(2.5f, &out);
    CHECK(out.size() == 1 && out[0].kind == 0);
    CHECK(out[0].value.unit_type == 12 && out[0].value.float_value == 2.5f);
    // A percentage goes through FromString into a unit-10 element.
    out.clear();
    u16string buffer;
    CssParseTreatment treatment;
    treatment.legacy_value = 10;  // keeps '%' (a zero treatment defaults to px)
    CHECK(handle_value(tok(CssTokenType::Percentage, u"50"), &buffer,
                       treatment, &out) == 0);
    CHECK(out.size() == 1 && out[0].value.unit_type == 10 &&
          out[0].value.float_value == 50.0f);
    treatment.legacy_value = 0;
    // 'fr' is rejected.
    out.clear();
    buffer.clear();
    CHECK(handle_value(tok(CssTokenType::Dimension, u"1", u"fr"), &buffer,
                       treatment, &out) == static_cast<int>(0x80070057u));
    // 2 + 3 builds the postfix expression.
    out.clear();
    CssTokenStreamModel sum({tok(CssTokenType::Number, u"2"),
                             tok(CssTokenType::Whitespace),
                             tok(CssTokenType::Plus),
                             tok(CssTokenType::Whitespace),
                             tok(CssTokenType::Number, u"3"),
                             tok(CssTokenType::RParen)});
    CHECK(parse_and_create_expression(&sum, treatment, &out) == 0);
    CHECK(out.size() == 3);
    CHECK(out[0].value.float_value == 2.0f);
    CHECK(out[1].value.float_value == 3.0f);
    CHECK(out[2].kind == 2);  // add
    // A nested paren group.
    out.clear();
    CssTokenStreamModel nested({tok(CssTokenType::LParen),
                                tok(CssTokenType::Number, u"2"),
                                tok(CssTokenType::RParen),
                                tok(CssTokenType::RParen)});
    CHECK(parse_and_create_expression(&nested, treatment, &out) == 0);
    CHECK(out.size() == 1 && out[0].value.float_value == 2.0f);
    // A nested calc function is another group.
    out.clear();
    CssTokenStreamModel calc({tok(CssTokenType::Function, u"", u"calc"),
                              tok(CssTokenType::Number, u"2"),
                              tok(CssTokenType::RParen),
                              tok(CssTokenType::RParen)});
    CHECK(parse_and_create_expression(&calc, treatment, &out) == 0);
    CHECK(out.size() == 1 && out[0].value.float_value == 2.0f);
    // A dimension carries its unit.
    out.clear();
    CssTokenStreamModel px({tok(CssTokenType::Dimension, u"12", u"px"),
                            tok(CssTokenType::RParen)});
    CHECK(parse_and_create_expression(&px, treatment, &out) == 0);
    CHECK(out.size() == 1 && out[0].value.unit_type == 9 &&
          out[0].value.float_value == 12.0f);
    // A missing closing paren fails.
    out.clear();
    CssTokenStreamModel open({tok(CssTokenType::Number, u"2"),
                              tok(CssTokenType::Plus),
                              tok(CssTokenType::Number, u"3")});
    CHECK(parse_and_create_expression(&open, treatment, &out) ==
          static_cast<int>(0x80070057u));
    // An unexpected token fails.
    out.clear();
    CssTokenStreamModel bad({tok(CssTokenType::Comma),
                             tok(CssTokenType::RParen)});
    CHECK(parse_and_create_expression(&bad, treatment, &out) ==
          static_cast<int>(0x80070057u));
  }
  // HandleOp (0x180420524), HandleRParen (0x1802D4788) and PopRemainingOps
  // (0x1804205D8).
  {
    std::vector<int> stack;
    std::vector<CalcStackElement> out;
    handle_op(1, &stack, &out);  // opening '('
    CHECK(stack == std::vector<int>{1});
    handle_op(4, &stack, &out);  // '*' above '('
    handle_op(5, &stack, &out);  // '/' binds like '*'
    CHECK((stack == std::vector<int>{1, 4, 5}));
    CHECK(out.empty());
    handle_op(3, &stack, &out);  // '-' pops '/' and '*', not '('
    CHECK((stack == std::vector<int>{1, 3}));
    CHECK(out.size() == 2 && out[0].kind == 5 && out[1].kind == 4);
    // A ')' pops the rest of the group and removes the '('.
    out.clear();
    handle_rparen(&stack, &out);
    CHECK(stack.empty());
    CHECK(out.size() == 1 && out[0].kind == 3);  // the '(' is removed
    // PopRemainingOps drains whatever is left.
    stack = {1, 4};
    out.clear();
    pop_remaining_ops(&stack, &out);
    CHECK(stack.empty());
    CHECK(out.size() == 2 && out[0].kind == 4 && out[1].kind == 1);
  }
  // ParseAndCreateExpression's token dispatch (0x1804200FC).
  {
    auto tok = [](CssTokenType type, const char16_t* text = u"") {
      CssToken t;
      t.type = type;
      t.string = text;
      return t;
    };
    CHECK(calc_token_action(tok(CssTokenType::Number)) == CalcTokenAction::Value);
    CHECK(calc_token_action(tok(CssTokenType::Percentage)) == CalcTokenAction::Value);
    CHECK(calc_token_action(tok(CssTokenType::Dimension)) == CalcTokenAction::Value);
    CHECK(calc_token_action(tok(CssTokenType::Star)) == CalcTokenAction::MulOp);
    CHECK(calc_token_action(tok(CssTokenType::Slash)) == CalcTokenAction::DivOp);
    CHECK(calc_token_action(tok(CssTokenType::Plus)) == CalcTokenAction::PlusOp);
    CHECK(calc_token_action(tok(CssTokenType::Minus)) == CalcTokenAction::MinusOp);
    CHECK(calc_token_action(tok(CssTokenType::Ident, u"mod")) == CalcTokenAction::ModOp);
    CHECK(calc_token_action(tok(CssTokenType::Ident, u"add")) == CalcTokenAction::Invalid);
    CHECK(calc_token_action(tok(CssTokenType::LParen)) == CalcTokenAction::OpenGroup);
    CHECK(calc_token_action(tok(CssTokenType::RParen)) == CalcTokenAction::CloseGroup);
    CHECK(calc_token_action(tok(CssTokenType::Whitespace)) == CalcTokenAction::Ignore);
    CHECK(calc_token_action(tok(CssTokenType::Function, u"calc")) == CalcTokenAction::OpenGroup);
    CHECK(calc_token_action(tok(CssTokenType::Function, u"rgb")) == CalcTokenAction::Invalid);
    CHECK(calc_token_action(tok(CssTokenType::Comma)) == CalcTokenAction::Invalid);
  }
  // VerifySelector (0x18051C1E0).
  {
    // Without the +37 bit 7 nothing is inspected or changed.
    StyleSelectorPart plain;
    plain.flags38 = 0;
    CHECK(verify_selector(&plain) == 0);
    CHECK(plain.flags38 == 0);
    // A clean XPath part marks the group.
    StyleSelectorPart xpath;
    xpath.flags37 = 0x80;
    xpath.field32 = 0x10000;
    xpath.flags36 = 0x10;
    xpath.field40 = -1;
    CHECK(verify_selector(&xpath) == 0);
    CHECK((xpath.flags38 & 1) != 0);
    // A dirty part (field40 not -1) does not.
    StyleSelectorPart dirty;
    dirty.flags37 = 0x80;
    dirty.field32 = 0x10000;
    dirty.flags36 = 0x10;
    dirty.field40 = 0;
    CHECK(verify_selector(&dirty) == 0);
    CHECK(dirty.flags38 == 0);
    // More than 64 parts in one group is E_FAIL.
    std::vector<StyleSelectorPart> long_group(65);
    long_group[0].flags37 = 0;
    for (std::size_t i = 0; i + 1 < long_group.size(); ++i) {
      long_group[i].next_part = &long_group[i + 1];
    }
    CHECK(verify_selector(&long_group[0]) == static_cast<int>(0x80004005u));
  }
  // CssFunctionValue::Create's name check (0x180843484).
  {
    auto fn = [](CssTokenType type, const char16_t* name) {
      CssToken t;
      t.type = type;
      t.string = name;
      return t;
    };
    CssTokenStreamModel calc({fn(CssTokenType::Function, u"calc")});
    CHECK(calc_function_kind(calc) == CalcFunctionKind::Calc);
    CssTokenStreamModel upper({fn(CssTokenType::Function, u"CALC")});
    CHECK(calc_function_kind(upper) == CalcFunctionKind::Calc);
    CssTokenStreamModel webkit({fn(CssTokenType::Function, u"-webkit-calc")});
    CHECK(calc_function_kind(webkit) == CalcFunctionKind::WebkitCalc);
    CssTokenStreamModel rgb({fn(CssTokenType::Function, u"rgb")});
    CHECK(calc_function_kind(rgb) == CalcFunctionKind::Invalid);
    // The token must be a function, not just the text.
    CssTokenStreamModel ident({fn(CssTokenType::Ident, u"calc")});
    CHECK(calc_function_kind(ident) == CalcFunctionKind::Invalid);
    CssTokenStreamModel empty({});
    CHECK(calc_function_kind(empty) == CalcFunctionKind::Invalid);
  }
  // ValidatePostfixExpression (0x18041F780).
  {
    auto number = [](float f) {
      CalcStackElement e;
      e.kind = 0;
      e.value.unit_type = 12;
      e.value.is_float = true;
      e.value.float_value = f;
      return e;
    };
    CalcStackElement add;
    add.kind = 2;
    CssParseTreatment treatment;
    bool simplified = false;
    std::vector<CalcStackElement> stack = {number(2.0f), number(3.0f), add};
    CHECK(validate_postfix_expression(&stack, &simplified, treatment) == 0);
    // treatment+41 bit 0 requires a numeric group.
    std::vector<CalcStackElement> px = {number(2.0f)};
    px[0].value.unit_type = 9;  // px is not a "number"
    simplified = false;
    treatment.flags41 = 1;
    CHECK(validate_postfix_expression(&px, &simplified, treatment) ==
          static_cast<int>(0x80004005u));
    treatment.flags40 = 1;
    simplified = false;
    CHECK(validate_postfix_expression(&px, &simplified, treatment) ==
          static_cast<int>(0x80004005u));
    treatment.flags40 = 0;
    treatment.flags41 = 0;
    simplified = false;
    CHECK(validate_postfix_expression(&px, &simplified, treatment) == 0);
    // An invalid postfix shape comes back from the simplifier as E_FAIL.
    std::vector<CalcStackElement> bad = {add};
    simplified = false;
    CHECK(validate_postfix_expression(&bad, &simplified, treatment) ==
          static_cast<int>(0x80004005u));
  }
  // IsCalcStackGroupValid (0x18041F9D8).
  {
    CalcStackElement valid[3];
    valid[0].kind = 0;
    valid[0].group_length = 0;
    valid[1].kind = 0;
    valid[1].group_length = 1;
    valid[2].kind = 2;
    valid[2].group_length = 2;
    CHECK(is_calc_stack_group_valid(valid, 3));
    CHECK(is_calc_stack_group_valid(valid, 1));  // only element 0 checked
    valid[2].kind = 0;                            // the tail must be operators
    CHECK(!is_calc_stack_group_valid(valid, 3));
    valid[2].kind = 2;
    valid[1].group_length = 5;  // group length must match the index
    CHECK(!is_calc_stack_group_valid(valid, 3));
    valid[1].group_length = 1;
    valid[0].kind = 2;  // the head must be operands
    CHECK(!is_calc_stack_group_valid(valid, 3));
    // A two-operand group is valid (both are in the "first half").
    CalcStackElement two[2];
    two[0].kind = 0;
    two[0].group_length = 0;
    two[1].kind = 0;
    two[1].group_length = 1;
    CHECK(is_calc_stack_group_valid(two, 2));
  }
  // IsEqualHelper (0x1804FB4B0).
  {
    UnitValueStorage a;
    a.unit_type = 9;
    a.int_value = 150;
    UnitValueStorage b = a;
    CHECK(is_equal_helper(a, b));
    b.int_value = 151;
    CHECK(!is_equal_helper(a, b));
    b = a;
    b.unit_type = 6;  // different unit
    CHECK(!is_equal_helper(a, b));
    // A float and an int of the same unit compare by their internal float.
    UnitValueStorage f;
    f.unit_type = 9;
    f.is_float = true;
    f.float_value = 1.5f;
    CHECK(is_equal_helper(a, f));  // 150 / 100 == 1.5
    f.float_value = 1.6f;
    CHECK(!is_equal_helper(a, f));
    // Unit 0 with a float storage is NaN on both sides: never equal.
    UnitValueStorage z1, z2;
    z1.is_float = true;
    z2.is_float = true;
    CHECK(!is_equal_helper(z1, z2));
    z1.is_float = false;
    z2.is_float = false;
    z1.int_value = 5;
    z2.int_value = 5;
    CHECK(is_equal_helper(z1, z2));
  }
  // AreCloseF (0x1803B3010).
  {
    CHECK(are_close_f(0.0f, 0.0f));          // both tiny
    CHECK(are_close_f(0.00001f, 0.00002f));  // both tiny
    CHECK(are_close_f(1.0f, 1.005f));        // 1.005 * 0.01 > 0.005
    CHECK(are_close_f(100.0f, 101.0f));      // 1.01 > 1
    CHECK(!are_close_f(100.0f, 103.0f));     // 1.03 < 3
    CHECK(!are_close_f(0.0f, 1.0f));         // 0.01 < 1
  }
  // SimplifyBinaryOp (0x18041F8A0).
  {
    auto make = [](int unit, float f) {
      CalcStackElement e;
      e.kind = 0;
      e.value.unit_type = unit;
      e.value.is_float = true;
      e.value.float_value = f;
      return e;
    };
    auto op = [](int code) {
      CalcStackElement e;
      e.kind = code;
      return e;
    };
    CalcEvalContext ctx;
    std::size_t consumed = 0;
    // add: 2 + 3 -> 5
    CalcStackElement pair[2] = {make(12, 2.0f), make(12, 3.0f)};
    CalcStackElement add = op(2);
    CHECK(simplify_binary_op(&pair[0], 1, &pair[1], 1, &add, ctx, &consumed) ==
          0);
    CHECK(consumed == 1);
    CHECK(pair[0].value.float_value == 5.0f);
    // add with mismatched number-ness is left alone.
    CalcStackElement mixed[2] = {make(12, 2.0f), make(9, 3.0f)};
    consumed = 0;
    CHECK(simplify_binary_op(&mixed[0], 1, &mixed[1], 1, &add, ctx, &consumed) ==
          2);
    // subtract: 2 - 3 -> -1 (the right group is negated first).
    CalcStackElement diff[2] = {make(12, 2.0f), make(12, 3.0f)};
    CalcStackElement sub = op(3);
    CHECK(simplify_binary_op(&diff[0], 1, &diff[1], 1, &sub, ctx, &consumed) ==
          0);
    CHECK(diff[0].value.float_value == -1.0f);
    // multiply with a numeric right group scales the left.
    CalcStackElement mul_right[2] = {make(9, 2.0f), make(12, 3.0f)};
    CalcStackElement mul = op(4);
    CHECK(simplify_binary_op(&mul_right[0], 1, &mul_right[1], 1, &mul, ctx,
                             &consumed) == 0);
    CHECK(consumed == 1);
    CHECK(mul_right[0].value.float_value == 6.0f);
    // multiply with a numeric left group scales and copies the right.
    CalcStackElement mul_left[2] = {make(12, 3.0f), make(9, 2.0f)};
    CHECK(simplify_binary_op(&mul_left[0], 1, &mul_left[1], 1, &mul, ctx,
                             &consumed) == 0);
    CHECK(consumed == 1);
    CHECK(mul_left[0].value.unit_type == 9);
    CHECK(mul_left[0].value.float_value == 6.0f);
    // divide: the left group is divided by the right sum.
    CalcStackElement div[2] = {make(9, 6.0f), make(12, 3.0f)};
    CalcStackElement divide = op(5);
    CHECK(simplify_binary_op(&div[0], 1, &div[1], 1, &divide, ctx, &consumed) ==
          0);
    CHECK(div[0].value.float_value == 2.0f);
    // divide by zero is left alone.
    CalcStackElement div0[2] = {make(9, 6.0f), make(12, 0.0f)};
    CHECK(simplify_binary_op(&div0[0], 1, &div0[1], 1, &divide, ctx, &consumed) ==
          2);
    // fmod: 7 % 3 -> 1.
    CalcStackElement mod[2] = {make(9, 7.0f), make(12, 3.0f)};
    CalcStackElement fmod_op = op(6);
    CHECK(simplify_binary_op(&mod[0], 1, &mod[1], 1, &fmod_op, ctx, &consumed) ==
          0);
    CHECK(mod[0].value.float_value == 1.0f);
    // an unknown opcode is left alone (the DLL abandons).
    CalcStackElement bad[2] = {make(9, 7.0f), make(12, 3.0f)};
    CalcStackElement unknown = op(9);
    CHECK(simplify_binary_op(&bad[0], 1, &bad[1], 1, &unknown, ctx, &consumed) ==
          2);
  }
  // SimplifyPostfixExpression (0x18041FF18).
  {
    std::vector<CalcStackElement> stack(3);
    stack[0].kind = 0;
    stack[0].value.unit_type = 12;
    stack[0].value.is_float = true;
    stack[0].value.float_value = 2.0f;
    stack[1] = stack[0];
    stack[1].value.float_value = 3.0f;
    stack[2].kind = 2;  // add
    bool simplified = false;
    CHECK(simplify_postfix_expression(&stack, &simplified) == 0);
    CHECK(simplified);
    CHECK(stack.size() == 1);
    CHECK(stack[0].value.float_value == 5.0f);
    // Already simplified: an immediate success, leaving the stack alone.
    CHECK(simplify_postfix_expression(&stack, &simplified) == 0);
    CHECK(stack.size() == 1);
  }
  // GetUnitValueTypeIndex (0x18041FCA8) and CompareCalcStackElements
  // (0x18041FC60).
  {
    UnitValueStorage v;
    v.unit_type = 9;  // px
    CHECK(get_unit_value_type_index(v) == 10);
    v.unit_type = 6;  // em
    CHECK(get_unit_value_type_index(v) == 3);
    v.unit_type = 10;  // %
    CHECK(get_unit_value_type_index(v) == 16);
    v.unit_type = 4;  // cm
    CHECK(get_unit_value_type_index(v) == 2);
    v.unit_type = 25;  // deg: no index
    CHECK(get_unit_value_type_index(v) == -1);
    CalcStackElement em, px, op;
    em.kind = 0;
    em.value.unit_type = 6;
    px.kind = 0;
    px.value.unit_type = 9;
    op.kind = 2;
    CHECK(compare_calc_stack_elements(em, px));
    CHECK(!compare_calc_stack_elements(px, em));
    CHECK(compare_calc_stack_elements(em, op));   // an operand sorts first
    CHECK(!compare_calc_stack_elements(op, em));
    CHECK(!compare_calc_stack_elements(op, op));
  }
  // MergeCalcStackGroups (0x18041FA3C).
  {
    CalcStackElement group[4];
    group[0].kind = 0;
    group[0].value.unit_type = 9;  // px
    group[0].value.is_float = true;
    group[0].value.float_value = 1.0f;
    group[1].kind = 0;
    group[1].value.unit_type = 6;  // em
    group[1].value.is_float = true;
    group[1].value.float_value = 3.0f;
    group[2].kind = 0;
    group[2].value.unit_type = 9;  // px
    group[2].value.is_float = true;
    group[2].value.float_value = 2.0f;
    group[3].kind = 0;
    group[3].value.unit_type = 15;  // a type with no index
    std::size_t out_count = 0;
    merge_calc_stack_groups(group, 3, &out_count);
    CHECK(out_count == 3);  // two merged operands padded to 2*2-1
    CHECK(group[0].value.unit_type == 6 && group[0].value.float_value == 3.0f);
    CHECK(group[1].value.unit_type == 9 && group[1].value.float_value == 3.0f);
    CHECK(group[2].kind == 2);
    CHECK(group[0].group_length == 0);
    CHECK(group[1].group_length == 1);
    CHECK(group[2].group_length == 2);
  }
  // ApplyScalarToCalcStackGroup (0x18041F804).
  {
    CalcStackElement group[3];
    group[0].kind = 0;
    group[0].value.unit_type = 12;
    group[0].value.is_float = true;
    group[0].value.float_value = 2.0f;
    group[1].kind = 2;  // an operator element is skipped
    group[1].value.unit_type = 12;
    group[1].value.is_float = true;
    group[1].value.float_value = 100.0f;
    group[2].kind = 0;
    group[2].value.unit_type = 12;
    group[2].value.is_float = true;
    group[2].value.float_value = 4.0f;
    apply_scalar_to_calc_stack_group(group, 3, 3.0f, 4);  // multiply
    CHECK(group[0].value.float_value == 6.0f);
    CHECK(group[1].value.float_value == 100.0f);
    CHECK(group[2].value.float_value == 12.0f);
    apply_scalar_to_calc_stack_group(group, 3, 4.0f, 5);  // divide
    CHECK(group[0].value.float_value == 1.5f);
    CHECK(group[2].value.float_value == 3.0f);
    apply_scalar_to_calc_stack_group(group, 3, 2.0f, 6);  // fmod
    CHECK(group[0].value.float_value == 1.5f);
    CHECK(group[2].value.float_value == 1.0f);
    apply_scalar_to_calc_stack_group(group, 3, 2.0f, 9);  // unknown op
    CHECK(group[0].value.float_value == 1.5f);            // unchanged
  }
  // CUnitValue::FormatCStrAppend (0x18005E29C): FormatBuffer, then append.
  {
    CStrModel text;
    UnitValueStorage value;
    value.unit_type = 9;
    value.int_value = 250;
    CssParseTreatment treatment;
    CHECK(format_cstr_append(&text, value, treatment, nullptr, 0, true) ==
          FormatBufferResult::Ok);
    CHECK(u16string(text.text()) == u"2.5px");
    CHECK(format_cstr_append(&text, value, treatment, nullptr, 0, true) ==
          FormatBufferResult::Ok);
    CHECK(u16string(text.text()) == u"2.5px2.5px");  // appended
    value.unit_type = 23;
    CHECK(format_cstr_append(&text, value, treatment, nullptr, 0, true) ==
          FormatBufferResult::UnsupportedCalc);
    CHECK(u16string(text.text()) == u"2.5px2.5px");  // unchanged on failure
  }

  // CUnitValue::FormatCBufferAppend (0x18080412C): FormatBuffer with
  // keep_unit, then CBuffer::Append.
  {
    CBufferModel buffer;
    UnitValueStorage value;
    value.unit_type = 9;
    value.int_value = 250;
    CssParseTreatment treatment;
    CHECK(format_cbuffer_append(&buffer, value, treatment, nullptr, 0) ==
          FormatBufferResult::Ok);
    CHECK(u16string(buffer.text()) == u"2.5px");
    CHECK(format_cbuffer_append(&buffer, value, treatment, nullptr, 0) ==
          FormatBufferResult::Ok);
    CHECK(u16string(buffer.text()) == u"2.5px2.5px");  // appended
    value.unit_type = 23;
    CHECK(format_cbuffer_append(&buffer, value, treatment, nullptr, 0) ==
          FormatBufferResult::UnsupportedCalc);
    CHECK(u16string(buffer.text()) == u"2.5px2.5px");  // unchanged on failure
  }
  // CUnitValue::FormatCBufferedStrAppend (0x1802F8BE0).
  {
    BufferedStrModel buffer;
    UnitValueStorage value;
    value.unit_type = 9;
    value.int_value = 250;
    CHECK(format_cbuffered_str_append(&buffer, value, nullptr, 0) ==
          FormatBufferResult::Ok);
    CHECK(u16string(buffer.data.c_str()) == u"2.5px");
    CHECK(format_cbuffered_str_append(&buffer, value, nullptr, 0) ==
          FormatBufferResult::Ok);
    CHECK(u16string(buffer.data.c_str()) == u"2.5px2.5px");  // appended
    value.unit_type = 23;
    CHECK(format_cbuffered_str_append(&buffer, value, nullptr, 0) ==
          FormatBufferResult::UnsupportedCalc);
    CHECK(u16string(buffer.data.c_str()) == u"2.5px2.5px");  // unchanged
  }
  // DetermineStripState (0x1804AA138), StringStripWhitespace (0x1804A9FA8)
  // and SzStringStripWhitespace (0x1804A9F60).
  {
    CHECK(determine_strip_state(StripState::Start, 0, u" ", 1) ==
          StripState::SkipLeading);
    CHECK(determine_strip_state(StripState::Start, 0, u"\t", 1) ==
          StripState::SkipLeading);
    CHECK(determine_strip_state(StripState::Start, 0, u"x", 1) ==
          StripState::Copy);
    CHECK(determine_strip_state(StripState::SkipLeading, 0, u"", 0) ==
          StripState::Done);
    CHECK(determine_strip_state(StripState::SkipLeading, 0, u"x", 1) ==
          StripState::Copy);
    CHECK(determine_strip_state(StripState::Copy, 0, u"x y", 3) ==
          StripState::Collapse);
    CHECK(determine_strip_state(StripState::Copy, 0, u"  ", 2) ==
          StripState::SkipTrailing);
    CHECK(determine_strip_state(StripState::Copy, 0, u"", 0) ==
          StripState::Done);
    CHECK(determine_strip_state(StripState::Collapse, 0, u"x", 1) ==
          StripState::Copy);
    CHECK(determine_strip_state(StripState::SkipTrailing, 0, u"x", 1) ==
          StripState::Done);

    char16_t buffer[16] = u"  a  b  ";
    std::size_t length = 9;  // includes the terminator
    CHECK(string_strip_whitespace(buffer, &length, 0));
    CHECK(length == 3 && u16string(buffer) == u"a b");

    char16_t plain[8] = u"abc";
    length = 4;
    CHECK(!string_strip_whitespace(plain, &length, 0));  // nothing changed
    CHECK(length == 3 && u16string(plain) == u"abc");

    char16_t spaces[8] = u"   ";
    length = 4;
    CHECK(string_strip_whitespace(spaces, &length, 0));
    CHECK(length == 0 && spaces[0] == 0);

    char16_t interior[8] = u"a  b";
    length = 5;
    CHECK(string_strip_whitespace(interior, &length, 0));
    CHECK(length == 3 && u16string(interior) == u"a b");

    CHECK(!string_strip_whitespace(nullptr, &length, 0));
    char16_t zero[2] = u"x";
    length = 0;
    CHECK(!string_strip_whitespace(zero, &length, 0));

    char16_t wrapped[8] = u"  x  ";
    CHECK(sz_string_strip_whitespace(wrapped, 0));
    CHECK(u16string(wrapped) == u"x");
  }
  // StringCchCopyW (0x180358110), used by Css3Calc::GetString at 0x80.
  {
    char16_t buffer[8] = {};
    CHECK(string_cch_copy_w(buffer, 8, u"ab") == 0);
    CHECK(u16string(buffer) == u"ab");
    CHECK(string_cch_copy_w(buffer, 4, u"abc") == 0);  // exactly fits
    CHECK(u16string(buffer) == u"abc");
    CHECK(string_cch_copy_w(buffer, 4, u"abcd") ==
          static_cast<int>(0x8007007Au));
    CHECK(u16string(buffer) == u"abc");  // truncated, still terminated
    CHECK(string_cch_copy_w(buffer, 1, u"x") == static_cast<int>(0x8007007Au));
    CHECK(buffer[0] == 0);
    buffer[0] = u'X';
    CHECK(string_cch_copy_w(buffer, 0, u"x") == static_cast<int>(0x80070057u));
    CHECK(buffer[0] == u'X');  // a zero capacity writes nothing
  }
  // IsScalerUnit (0x1803A9398), ConvertToUnitType (0x1803A9280) and
  // ConvertTo (0x1803A93C0).
  {
    CHECK(is_scaler_unit(0) && is_scaler_unit(9) && is_scaler_unit(12));
    CHECK(is_scaler_unit(16) && is_scaler_unit(21));
    CHECK(!is_scaler_unit(10) && !is_scaler_unit(11) &&
          !is_scaler_unit(13) && !is_scaler_unit(22) && !is_scaler_unit(31));

    // IsViewUnit (0x1801586F8), IsValueZero (0x18037ABB0), IsPercent
    // (0x1804218B0), IsNullOrZero (0x180257A74), IsNullOrEnum (0x1803DBC50),
    // IsFontRelativeUnit (0x18080424C), IsRelativeUnit (0x1801585D8),
    // GetUnitValue (0x1807922EC), GetPercent (0x1807A7F98), GetPercentFloat
    // (0x1807A7FC0) and SetPointsFromTwips (0x180804408).
    {
      UnitValueStorage v;
      v.unit_type = 16;
      CHECK(is_view_unit(v));
      v.unit_type = 19;
      CHECK(is_view_unit(v));
      v.unit_type = 15;
      CHECK(!is_view_unit(v));
      v.unit_type = 20;
      CHECK(!is_view_unit(v));

      v = UnitValueStorage{};
      CHECK(is_value_zero(v));
      v.int_value = 5;
      CHECK(!is_value_zero(v));
      v.is_float = true;
      v.float_value = 0.00005f;
      CHECK(is_value_zero(v));
      v.float_value = 0.5f;
      CHECK(!is_value_zero(v));

      v = UnitValueStorage{};
      v.unit_type = 10;
      v.int_value = 5;
      CHECK(is_percent(v));
      v.int_value = 0;
      CHECK(!is_percent(v));
      v.unit_type = 9;
      v.int_value = 5;
      CHECK(!is_percent(v));

      v = UnitValueStorage{};
      CHECK(is_null_or_zero(v));
      v.unit_type = 9;
      CHECK(is_null_or_zero(v));
      v.int_value = 3;
      CHECK(!is_null_or_zero(v));

      v = UnitValueStorage{};
      CHECK(is_null_or_enum(v));
      v.unit_type = 15;
      CHECK(is_null_or_enum(v));
      v.unit_type = 9;
      CHECK(!is_null_or_enum(v));

      v = UnitValueStorage{};
      for (int u : {6, 7, 20, 21}) {
        v.unit_type = static_cast<unsigned char>(u);
        CHECK(is_font_relative_unit(v));
      }
      v.unit_type = 8;
      CHECK(!is_font_relative_unit(v));
      v.unit_type = 19;
      CHECK(!is_font_relative_unit(v));

      v = UnitValueStorage{};
      v.unit_type = 10;
      v.int_value = 5;
      CHECK(is_relative_unit(v));
      v.unit_type = 16;
      CHECK(is_relative_unit(v));
      v.unit_type = 6;
      CHECK(is_relative_unit(v));
      v.unit_type = 1;
      v.int_value = 5;
      CHECK(!is_relative_unit(v));

      v = UnitValueStorage{};
      v.int_value = 42;
      CHECK(get_unit_value(v) == 42);
      v.int_value = 250;
      CHECK(get_percent(v) == 2);
      CHECK(get_percent_float(v) == 2.5f);
      v.int_value = -250;
      CHECK(get_percent(v) == -2);  // truncated toward zero

      v = UnitValueStorage{};
      set_points_from_twips(&v, 20);
      CHECK(v.unit_type == 1 && v.int_value == 1000);
      set_points_from_twips(&v, 10);
      CHECK(v.int_value == 500);
      set_points_from_twips(&v, 15);  // rounds half up: 750
      CHECK(v.int_value == 750);

      v = UnitValueStorage{};
      v.unit_type = 10;
      v.int_value = 5;
      CHECK(is_percent_or_calc_with_percent(v, nullptr));
      v.unit_type = 23;
      v.int_value = 0;
      CHECK(!is_percent_or_calc_with_percent(v, nullptr));
      CssCalcHolderModel holder;
      holder.elements.emplace_back(CalcSerializerState{});
      CalcStackElement element;
      element.kind = 0;
      element.value.unit_type = 10;
      holder.elements[0]->elements.push_back(element);
      CHECK(is_percent_or_calc_with_percent(v, &holder));
      element.value.unit_type = 8;
      holder.elements[0]->elements[0] = element;
      CHECK(!is_percent_or_calc_with_percent(v, &holder));
      v.int_value = 5;  // index 5 is not cached -> false, not an abandon
      CHECK(!is_percent_or_calc_with_percent(v, &holder));
    }

    // GetFloatValue (0x1805B2A4C), EnumCompare (0x1805316D0), CopyFrom
    // (0x1805187C0), ScaleTo (0x180163D50), ScalePixelValueBy (0x18020E4C0),
    // EnsureLongWithinRange (0x18054487C) and EnsureFloatWithinRange
    // (0x18055272C).
    {
      UnitValueStorage v;
      CHECK(get_float_value(v) > 0.0f && get_float_value(v) < 1e-38f);
      v.unit_type = 9;
      v.is_float = true;
      v.float_value = 1.5f;
      CHECK(get_float_value(v) == get_float_value_internal(v));

      v = UnitValueStorage{};
      v.unit_type = 15;
      CHECK(enum_compare(v, 0));
      CHECK(enum_compare(v, 77));  // the argument is never read
      v.int_value = 3;
      CHECK(!enum_compare(v, 0));
      v.unit_type = 9;
      v.int_value = 0;
      CHECK(!enum_compare(v, 0));

      UnitValueStorage dest;
      dest.unit_type = 8;
      dest.int_value = 7;
      UnitValueStorage src;
      src.unit_type = 3;
      src.is_float = true;
      src.float_value = 2.5f;
      copy_from(&dest, src);
      CHECK(dest.is_float && dest.float_value == 2.5f);
      CHECK(dest.unit_type == 8);  // the unit type is not copied
      src.is_float = false;
      src.int_value = 11;
      copy_from(&dest, src);
      CHECK(!dest.is_float && dest.int_value == 11);

      v = UnitValueStorage{};
      scale_to(&v, 9);
      CHECK(v.unit_type == 0 && v.int_value == 0);
      v.unit_type = 8;  // "zzz", integer scale 1
      v.int_value = 3;
      scale_to(&v, 9);
      CHECK(v.unit_type == 9 && v.int_value == 300);
      v.unit_type = 9;  // px, integer scale 100
      v.int_value = 50;
      scale_to(&v, 9);
      CHECK(v.unit_type == 9 && v.int_value == 50);
      v.unit_type = 8;
      v.is_float = true;
      v.float_value = 1.25f;
      scale_to(&v, 1);
      CHECK(v.unit_type == 9 && v.float_value == 1.25f);

      v = UnitValueStorage{};
      v.unit_type = 8;
      v.int_value = 100;
      scale_pixel_value_by(&v, 0.5f);
      CHECK(v.int_value == 50);
      v.int_value = 0;
      scale_pixel_value_by(&v, 0.5f);
      CHECK(v.int_value == 0);
      v.int_value = 0x3FFFFFFF;
      scale_pixel_value_by(&v, 0.5f);
      CHECK(v.int_value == 0x3FFFFFFF);
      v.unit_type = 9;
      v.int_value = 100;
      scale_pixel_value_by(&v, 0.5f);
      CHECK(v.int_value == 100);
      v.unit_type = 8;
      v.is_float = true;
      v.float_value = 2.0f;
      scale_pixel_value_by(&v, 0.5f);
      CHECK(v.float_value == 1.0f);
      v.float_value = 0.00005f;
      scale_pixel_value_by(&v, 0.5f);
      CHECK(v.float_value == 0.00005f);  // below the 0.0001 threshold

      v = UnitValueStorage{};
      v.int_value = 150;
      CssParseTreatment tr;
      CHECK(ensure_long_within_range(v, tr) == 0);  // both unbounded
      tr.field16 = 100 << 4;
      tr.field8 = 200 << 4;
      CHECK(ensure_long_within_range(v, tr) == 0);
      v.int_value = 99;
      CHECK(ensure_long_within_range(v, tr) == static_cast<int>(0x80070057u));
      v.int_value = 201;
      CHECK(ensure_long_within_range(v, tr) == static_cast<int>(0x80070057u));
      tr.field16 = static_cast<int>(0x80000000u);
      tr.field8 = 0x7FFFFFFF;
      v.int_value = 999999;
      CHECK(ensure_long_within_range(v, tr) == 0);

      v = UnitValueStorage{};
      v.unit_type = 9;  // px, float scale 100
      v.is_float = true;
      v.float_value = 1.5f;  // 150 in px
      CssParseTreatment ftr;
      CHECK(ensure_float_within_range(v, ftr) == 0);
      ftr.field16 = 100 << 4;
      ftr.field8 = 200 << 4;
      CHECK(ensure_float_within_range(v, ftr) == 0);
      ftr.field16 = 160 << 4;
      CHECK(ensure_float_within_range(v, ftr) ==
            static_cast<int>(0x80070057u));
      ftr.field16 = 0;
      ftr.field8 = 140 << 4;
      CHECK(ensure_float_within_range(v, ftr) ==
            static_cast<int>(0x80070057u));
    }

    // ScaleForTextScaling (0x180B7921C).
    {
      UnitValueStorage v;
      v.int_value = 7;
      scale_for_text_scaling(&v, 200);
      CHECK(v.int_value == 7);  // unit 0 untouched
      v.unit_type = 9;         // px
      v.int_value = 50;
      scale_for_text_scaling(&v, 200);
      CHECK(v.unit_type == 9 && v.int_value == 100);
      v.unit_type = 8;  // "zzz", integer scale 1
      v.int_value = 3;
      scale_for_text_scaling(&v, 50);
      CHECK(v.unit_type == 8 && v.int_value == 2);  // MulDiv rounds half up
      v.unit_type = 10;  // percent is not scaled
      v.int_value = 50;
      scale_for_text_scaling(&v, 200);
      CHECK(v.int_value == 50);
      v.unit_type = 6;  // em is not scaled
      scale_for_text_scaling(&v, 200);
      CHECK(v.int_value == 50);
      v.unit_type = 9;
      v.is_float = true;
      v.float_value = 0.5f;  // GetValueHelper -> 50
      scale_for_text_scaling(&v, 200);
      CHECK(v.float_value == 1.0f);  // 100 stored back as px
    }

    // SetFloatValueKeepUnits (0x1808042C0).
    {
      CUnitInfoFields info;
      info.dpi = 96;
      info.field_8 = 96;
      UnitValueStorage v;
      v.unit_type = 9;
      CHECK(set_float_value_keep_units(&v, info, 1.5f, 9, 0, 0) == 0);
      CHECK(v.unit_type == 9 && v.int_value == 150);
      // Units 13..15 skip the scale lookup, so the value is 0.
      v = UnitValueStorage{};
      v.unit_type = 13;
      CHECK(set_float_value_keep_units(&v, info, 1.5f, 13, 0, 0) == 0);
      CHECK(v.unit_type == 13 && v.int_value == 0);
      // A zero or non-scaler target is rejected.
      v = UnitValueStorage{};
      v.unit_type = 9;
      CHECK(set_float_value_keep_units(&v, info, 1.0f, 0, 0, 0) ==
            static_cast<int>(0x80070057u));
      CHECK(set_float_value_keep_units(&v, info, 1.0f, 10, 0, 0) ==
            static_cast<int>(0x80070057u));
      CHECK(set_float_value_keep_units(&v, info, 1.0f, 13, 0, 0) ==
            static_cast<int>(0x80070057u));
      // A current unit of 0 stores the scaled value with the target.
      v = UnitValueStorage{};
      CHECK(set_float_value_keep_units(&v, info, 1.5f, 9, 0, 0) == 0);
      CHECK(v.unit_type == 9 && v.int_value == 150);
      // Percent current: MulDiv(v, 10000, 100 * (a5 or 1)), unit kept at 10.
      v = UnitValueStorage{};
      v.unit_type = 10;
      v.int_value = 2;
      CHECK(set_float_value_keep_units(&v, info, 1.0f, 9, 0, 0) == 0);
      CHECK(v.unit_type == 10 && v.int_value == 10000);
      v = UnitValueStorage{};
      v.unit_type = 10;
      v.int_value = 2;
      CHECK(set_float_value_keep_units(&v, info, 1.0f, 9, 2, 0) == 0);
      CHECK(v.unit_type == 10 && v.int_value == 5000);
      // Two scaler units go through ConvertTo and keep the current unit.
      v = UnitValueStorage{};
      v.unit_type = 12;
      const int converted = convert_to(100, 9, 12, info, 0, 1, 1, false);
      CHECK(set_float_value_keep_units(&v, info, 1.0f, 9, 0, 0) == 0);
      CHECK(v.int_value == converted);
      CHECK(v.unit_type == 12);
    }

    // _7csnipre (0x180368F90): case-insensitive prefix compare.
    {
      CHECK(cs_ni_prefix_equal(u"px", 2, u"PX", 2));
      CHECK(cs_ni_prefix_equal(u"px", 2, u"pxx", 3));  // s1 is a prefix
      CHECK(!cs_ni_prefix_equal(u"pxx", 3, u"px", 2));  // n1 > n2
      CHECK(!cs_ni_prefix_equal(u"abc", -1, u"AB", -1));
      CHECK(!cs_ni_prefix_equal(u"abc", -1, u"ab", 2));
      CHECK(cs_ni_prefix_equal(u"a", -1, u"ab", -1));
      CHECK(cs_ni_prefix_equal(u"", -1, u"", -1));
      CHECK(cs_ni_prefix_equal(u"[x]", 3, u"[X]", 3));
      CHECK(!cs_ni_prefix_equal(u"1", 1, u"@", 1));
      CHECK(!cs_ni_prefix_equal(u"a'b", 3, u"A`B", 3));  // ' vs `
    }

    // LookupTypeName (0x1804A96D4) and FromValueAndUnit (0x1804A9658).
    {
      const TypeDesc table[] = {
          {u"px", 9, 2}, {u"em", 6, 2}, {u"float", 12, 5}};
      unsigned char out = 0xFF;
      CssParseTreatment tr;
      CHECK(lookup_type_name(u"px", table, 3, tr, true, &out) == 0 &&
            out == 9);
      CHECK(lookup_type_name(u"PX", table, 3, tr, true, &out) == 0 &&
            out == 9);  // case-insensitive
      CHECK(lookup_type_name(u"em", table, 3, tr, true, &out) == 0 &&
            out == 6);
      // A prefix with a trailing space needs treatment+0x2A bit 0.
      out = 0xFF;
      CHECK(lookup_type_name(u"px ", table, 3, tr, true, &out) == 0 &&
            out == 0xFF);  // no match, no error flags -> out untouched
      tr.flags42 = 1;
      CHECK(lookup_type_name(u"px ", table, 3, tr, true, &out) == 0 &&
            out == 9);
      // A prefix is accepted unconditionally when allow_prefix is false.
      out = 0xFF;
      tr.flags42 = 0;
      CHECK(lookup_type_name(u"pxx", table, 3, tr, false, &out) == 0 &&
            out == 9);
      // No match with the error flags set -> E_INVALIDARG.
      tr.flags41 = 0x04;
      CHECK(lookup_type_name(u"zz", table, 3, tr, true, &out) ==
            static_cast<int>(0x80070057u));
      tr.flags41 = 0;
      tr.flags42 = 0x02;
      CHECK(lookup_type_name(u"zz", table, 3, tr, true, &out) ==
            static_cast<int>(0x80070057u));
      tr.flags42 = 0;

      UnitValueStorage v;
      v.unit_type = 9;
      CHECK(from_value_and_unit(&v, 12.0f, u"px") == 0);
      CHECK(v.unit_type == 9 && v.int_value == 1200);
      v = UnitValueStorage{};
      CHECK(from_value_and_unit(&v, 1.5f, u"fr") == 0);
      CHECK(v.unit_type == 22 && v.int_value == 15000);  // fr scale 10000
      v.unit_type = 9;
      v.int_value = 7;
      CHECK(from_value_and_unit(&v, 1.0f, u"bogus") ==
            static_cast<int>(0x80070057u));
      CHECK(v.unit_type == 9 && v.int_value == 7);  // unchanged
    }

    // PixelValueHelper (0x180804270).
    {
      CUnitInfoFields info;
      info.dpi = 100;
      info.field_8 = 1;  // 100 * 1 == 100: the px shortcut
      int out = -1;
      UnitValueStorage v;
      CHECK(pixel_value_helper(v, info, nullptr, 0, 1, true, &out) ==
            PixelValueHelperResult::Ok);
      CHECK(out == 0);  // unit 0
      v.unit_type = 9;
      v.int_value = 50;
      CHECK(pixel_value_helper(v, info, nullptr, 0, 1, false, &out) ==
            PixelValueHelperResult::Ok);
      CHECK(out == 50);  // px
      v.unit_type = 8;
      v.int_value = 42;
      CHECK(pixel_value_helper(v, info, nullptr, 0, 1, false, &out) ==
            PixelValueHelperResult::Ok);
      CHECK(out == 42);
      // The calc branch needs GetCalcPixelValue, which is not recovered.
      v = UnitValueStorage{};
      v.unit_type = 23;
      out = -1;
      CHECK(pixel_value_helper(v, info, nullptr, 0, 1, false, &out) ==
            PixelValueHelperResult::UnsupportedCalc);
      CHECK(out == -1);  // untouched
    }

    // GetCalcPixelValue (0x18025FFD0).
    {
      CUnitInfoFields info;
      info.dpi = 100;
      info.field_8 = 1;
      int out = -1;
      UnitValueStorage v;
      v.unit_type = 9;
      CalcSerializerState calc;
      CHECK(get_calc_pixel_value(v, calc, nullptr, &info, 0, &out) ==
            CalcPixelValueResult::Ok);
      CHECK(out == 0);  // not a calc -> 0
      v.unit_type = 23;
      // An empty calc is an invalid expression.
      CHECK(get_calc_pixel_value(v, calc, nullptr, &info, 0, &out) ==
            CalcPixelValueResult::InvalidExpression);
      // A one-element calc goes through GetPixelsFromUnitValue; px without a
      // CUnitInfo is one of its unresolved branches.
      CalcStackElement single;
      single.value.unit_type = 9;
      single.value.int_value = 100;
      calc.elements = {single};
      CHECK(get_calc_pixel_value(v, calc, nullptr, nullptr, 0, &out) ==
            CalcPixelValueResult::UnsupportedContext);
      CHECK(get_calc_pixel_value(v, calc, nullptr, &info, 0, &out) ==
            CalcPixelValueResult::Ok);
      CHECK(out == 100);
      // The calc's +16 limit raises a smaller result.
      calc.clamp = 200 << 4;
      CHECK(get_calc_pixel_value(v, calc, nullptr, &info, 0, &out) ==
            CalcPixelValueResult::Ok);
      CHECK(out == 200);
      // A multi-element calc is evaluated as a postfix stack.
      CalcStackElement a;
      a.value.is_float = true;
      a.value.unit_type = 12;
      a.value.float_value = 2.5f;
      CalcStackElement b;
      b.value.is_float = true;
      b.value.unit_type = 12;
      b.value.float_value = 1.5f;
      CalcStackElement add;
      add.kind = 2;
      calc.elements = {a, b, add};
      calc.clamp = 0;
      CHECK(get_calc_pixel_value(v, calc, nullptr, &info, 0, &out) ==
            CalcPixelValueResult::Ok);
      CHECK(out == 40000);
    }

    CUnitInfoFields info;
    info.dpi = 96;
    info.field_8 = 96;
    UnitValueStorage v;
    v.unit_type = 3;
    v.int_value = 7;
    CHECK(convert_to_unit_type(&v, info, 3, 0, 0, 0, 0));  // equal: no-op
    CHECK(v.unit_type == 3 && v.int_value == 7);
    CHECK(convert_to_unit_type(&v, info, 0, 0, 0, 0, 0));  // target 0
    CHECK(v.unit_type == 0 && v.int_value == 0);
    v.unit_type = 0;
    CHECK(convert_to_unit_type(&v, info, 0, 0, 0, 0, 0));  // 0 -> 0 no-op
    CHECK(v.unit_type == 0);

    UnitValueStorage px;
    // From unit 0: initialized to 100 * a5 px, then the both-scaler path.
    CHECK(convert_to_unit_type(&px, info, 3, 2, 0, 0, 0));
    CHECK(px.unit_type == 3 && px.int_value == 21);  // 200px -> 21pt
    px = UnitValueStorage{};
    px.unit_type = 9;
    CHECK(convert_to_unit_type(&px, info, 10, 0, 0, 0, 0));  // scaler -> %
    CHECK(px.unit_type == 10 && px.int_value == 10000);
    px.unit_type = 9;
    CHECK(convert_to_unit_type(&px, info, 11, 0, 0, 0, 0));  // scaler -> *
    CHECK(px.unit_type == 11 && px.int_value == 100);
    px.unit_type = 9;
    CHECK(!convert_to_unit_type(&px, info, 22, 0, 0, 0, 0));  // Fail

    UnitValueStorage non_scaler;
    non_scaler.is_float = true;
    non_scaler.unit_type = 22;  // fr, scale 10000
    non_scaler.float_value = 1.0f;  // helper 10000
    CHECK(convert_to_unit_type(&non_scaler, info, 10, 0, 0, 0, 0));
    // Float storage is kept: 1000000 / scale(100) = 10000.
    CHECK(non_scaler.unit_type == 10 && non_scaler.float_value == 10000.0f);
    non_scaler.is_float = true;
    non_scaler.unit_type = 22;
    non_scaler.float_value = 1.0f;
    CHECK(convert_to_unit_type(&non_scaler, info, 11, 0, 0, 0, 0));
    CHECK(non_scaler.unit_type == 11 && non_scaler.float_value == 1.0f);
    // Non-scaler to a scaler unit converts the a5 argument.
    UnitValueStorage source;
    source.unit_type = 22;
    CHECK(convert_to_unit_type(&source, info, 8, 300, 0, 0, 0));
    CHECK(source.unit_type == 8 && source.int_value == 300);
    source.unit_type = 22;
    CHECK(convert_to_unit_type(&source, info, 9, 300, 0, 0, 0));
    CHECK(source.unit_type == 9 && source.int_value == 30000);
    CHECK(convert_to_unit_type(&source, info, 3, 300, 0, 0, 0));
    CHECK(source.unit_type == 3 && source.int_value == 3125);
    source.unit_type = 22;
    CHECK(convert_to_unit_type(&source, info, 10, 0, 0, 0, 0));
    CHECK(source.unit_type == 10 && source.int_value == 312500);

    // ConvertTo: equal units, the px -> zzz shortcut and its clamp.
    CHECK(convert_to(5, 3, 3, info, 0, 0, 0, false) == 5);
    CHECK(convert_to(100, 9, 8, info, 1, 0, 0, true) == 1);  // 100 * 96 != 96
    CUnitInfoFields equal_scale;
    equal_scale.dpi = 100;
    equal_scale.field_8 = 1;  // 100 * 1 == 100
    CHECK(convert_to(50, 9, 8, equal_scale, 0, 0, 0, true) == 50);
    CHECK(convert_to(2000000000, 9, 8, equal_scale, 0, 0, 0, true) ==
          0x3FFFFFFF);
    CHECK(convert_to(-2000000000, 9, 8, equal_scale, 0, 0, 0, true) ==
          -1073741823);
    CHECK(convert_to(-1, 9, 8, equal_scale, 0, 0, 0, true) == -1);
  }
  // FormatShiftedNumber (0x180357980) with the "<0d>" decimal text supplied.
  {
    char16_t buf[16] = {};
    CHECK(format_shifted_number(buf, 16, u"21", 2, u"", false) == 0);
    CHECK(u16string(buf) == u"0.21");
    CHECK(format_shifted_number(buf, 16, u"21", 1, u"", false) == 0);
    CHECK(u16string(buf) == u"2.1");
    CHECK(format_shifted_number(buf, 16, u"-5", 1, u"", false) == 0);
    CHECK(u16string(buf) == u"-0.5");
    CHECK(format_shifted_number(buf, 16, u"100", 2, u"", false) == 0);
    CHECK(u16string(buf) == u"1");  // trailing zeros and point trimmed
    CHECK(format_shifted_number(buf, 16, u"5", 0, u"", false) == 0);
    CHECK(u16string(buf) == u"5");
    CHECK(format_shifted_number(buf, 16, u"5", 1, u"px", true) == 0);
    CHECK(u16string(buf) == u"0.5px");
    CHECK(format_shifted_number(buf, 16, u"100", 2, u"px", true) == 0);
    CHECK(u16string(buf) == u"1px");
    CHECK(format_shifted_number(buf, 3, u"12345", 0, u"", false) == 0);
    CHECK(u16string(buf) == u"12");  // capacity-bounded
  }
  // OutputStream::Put (0x180357EDC) and FormatDecimal (0x18051CAA0).
  {
    OutputBuffer out;
    out.remaining = 8;
    out.capacity = 8;
    CHECK(output_put_char(&out, u'a') == 0);
    CHECK(out.text == u"a" && out.remaining == 7);
    out.remaining = 0;
    CHECK(output_put_char(&out, u'b') == static_cast<int>(0x80004005u));
    CHECK(out.text == u"a");
    out.growable = true;
    CHECK(output_put_char(&out, u'b') == 0);
    CHECK(out.text == u"ab" && out.capacity == 136 && out.remaining == 127);

    OutputBuffer dec;
    dec.remaining = 32;
    dec.capacity = 32;
    const char16_t* format = u">";  // the text after the kind letter
    CHECK(format_decimal(format, &dec, 21) == 0);
    CHECK(dec.text == u"21" && *format == u'>');
    dec.text.clear();
    dec.remaining = 32;
    format = u"5>";
    CHECK(format_decimal(format, &dec, 42) == 0);
    CHECK(dec.text == u"00042" && *format == u'>');
    dec.text.clear();
    dec.remaining = 32;
    format = u"3>";
    CHECK(format_decimal(format, &dec, static_cast<unsigned>(-5)) == 0);
    CHECK(dec.text == u"0-5");  // the zero pad precedes the sign
    dec.text.clear();
    dec.remaining = 32;
    format = u"u3>";
    CHECK(format_decimal(format, &dec, 0xFFFFFFFFu) == 0);
    CHECK(dec.text == u"4294967295");
  }
  // OutputStream::Put(string) (0x1805229B0), FormatHex (0x1802ABE10) and
  // FormatString (0x180522990).
  {
    OutputBuffer out;
    out.remaining = 4;
    out.capacity = 4;
    CHECK(output_put_string(&out, u"ab") == 0 && out.text == u"ab");
    CHECK(output_put_string(&out, nullptr) == static_cast<int>(0x80004005u));
    out.remaining = 1;
    CHECK(output_put_string(&out, u"xy") == static_cast<int>(0x80004005u));

    OutputBuffer hex;
    hex.remaining = 32;
    hex.capacity = 32;
    CHECK(format_hex(&hex, 0x1A2Bu) == 0);
    CHECK(hex.text == u"00001a2b");
    hex.text.clear();
    CHECK(format_hex(&hex, 0) == 0);
    CHECK(hex.text == u"00000000");
    hex.text.clear();
    CHECK(format_hex(&hex, 0xFFFFFFFFu) == 0);
    CHECK(hex.text == u"ffffffff");  // already eight digits

    OutputBuffer str;
    str.remaining = 16;
    str.capacity = 16;
    CHECK(format_string(&str, u"hi") == 0 && str.text == u"hi");
    str.text.clear();
    CHECK(format_string(&str, nullptr) == 0 && str.text == u"(null)");
  }
  // FormatColor (0x1807F1A30), FormatPound3 (0x1807F1C30) and FormatPlural
  // (0x1807F1B70).
  {
    OutputBuffer out;
    out.remaining = 32;
    out.capacity = 32;
    CHECK(format_color(&out, 0x332211u) == 0 && out.text == u"#112233");
    out.text.clear();
    CHECK(format_color(&out, 0x123456u) == 0 && out.text == u"#563412");
    out.text.clear();
    CHECK(format_color(&out, 0x0000FFu) == 0 && out.text == u"#ff0000");
    out.text.clear();
    CHECK(format_pound3(&out, 0x123456u) == 0 && out.text == u"#642");
    out.text.clear();
    CHECK(format_pound3(&out, 0x000000u) == 0 && out.text == u"#000");

    OutputBuffer plural;
    plural.remaining = 16;
    plural.capacity = 16;
    const char16_t* format = u"/one/two";
    CHECK(format_plural(format, &plural, 1) == 0);
    CHECK(plural.text == u"one");
    plural.text.clear();
    format = u"/one/two";
    CHECK(format_plural(format, &plural, 2) == 0);
    CHECK(plural.text == u"two" && *format == 0);
  }
  // FormatGuid (0x1807F1B00).
  {
    OutputBuffer out;
    out.remaining = 64;
    out.capacity = 64;
    Guid guid;
    guid.data1 = 0x6BA7B810u;
    guid.data2 = 0x9DAD;
    guid.data3 = 0x11D1;
    const unsigned char tail[8] = {0x80, 0xB4, 0x00, 0xC0, 0x4F, 0xC3, 0x22, 0x60};
    for (int i = 0; i < 8; ++i) guid.data4[i] = tail[i];
    CHECK(format_guid(&out, guid) == 0);
    CHECK(out.text == u"{6BA7B810-9DAD-11D1-80B4-00C04FC32260}");
  }
  // The LoadStringW helper (0x1804A01BC) over an RT_STRING block.
  {
    const char16_t block[] = {1, u'a', 2, u'x', u'y', 0, 0};
    int length = -1;
    const char16_t* text = nullptr;
    CHECK(load_string_from_block(block, 0, &length, &text) == 0);
    CHECK(length == 1 && u16string(text, 1) == u"a");
    CHECK(load_string_from_block(block, 1, &length, &text) == 0);
    CHECK(length == 2 && u16string(text, 2) == u"xy");
    CHECK(load_string_from_block(block, 2, &length, &text) != 0);  // empty
    CHECK(length == 0);
    CHECK(load_string_from_block(nullptr, 0, &length, &text) != 0);
    CHECK(length == 0 && text == nullptr);
  }
  // GetResource's locked-resource validation (0x1804A0248).
  {
    CHECK(resource_region_is_valid(0x1000, 0x02, 0x1000, 0x10000, 0x2000, 0x100));
    CHECK(!resource_region_is_valid(0x0000, 0x02, 0x1000, 0x10000, 0x2000, 0x100));
    CHECK(!resource_region_is_valid(0x1000, 0x01, 0x1000, 0x10000, 0x2000, 0x100));
    CHECK(!resource_region_is_valid(0x1000, 0x100, 0x1000, 0x10000, 0x2000, 0x100));
    CHECK(!resource_region_is_valid(0x1000, 0x00, 0x1000, 0x10000, 0x2000, 0x100));
    CHECK(!resource_region_is_valid(0x1000, 0x02, 0x3000, 0x10000, 0x2000, 0x100));
    CHECK(!resource_region_is_valid(0x1000, 0x02, 0x1000, 0x1000, 0x2000, 0x100));
    CHECK(!resource_region_is_valid(0x1000, 0x02, 0x1000, 0x10000, 0x2000, 0x10000));
    CHECK(!resource_region_is_valid(0x1000, 0x02, 0, 0x100000000ull, 0, 1));
  }
  // FormatFloatNumber (0x18026638C): the %g path and the shifted path.
  {
    char16_t buf[32] = {};
    CHECK(format_float_number(buf, 32, 1.5f, 100, 2, u"", false) == 0);
    CHECK(u16string(buf) == u"1.5");
    CHECK(format_float_number(buf, 32, 0.5f, 100, 2, u"px", true) == 0);
    CHECK(u16string(buf) == u"0.5px");
    CHECK(format_float_number(buf, 32, 2.0f, 100, 2, u"", false) == 0);
    CHECK(u16string(buf) == u"2");  // 200 shifted by 2, trimmed
    CHECK(format_float_number(buf, 32, 1.0f, 100, 1, u"px", true) == 0);
    CHECK(u16string(buf) == u"10px");  // 100 shifted by 1, unit appended
    CHECK(format_float_number(buf, 32, 1.0e6f, 65535, 0, u"", false) == 0);
    CHECK(u16string(buf) == u"1e+06");  // scaled out of int range -> %g
  }
  // NumberFromString's exponent adjustment (0x18036C520).
  {
    CHECK(adjust_mantissa(12345, 2, true) == 123);   // two divisions
    CHECK(adjust_mantissa(5, 2, false) == 500);      // two multiplications
    CHECK(adjust_mantissa(214748364, 2, false) == 0x7FFFFFFF);  // saturates
    CHECK(adjust_mantissa(214748365, 1, false) == 0x7FFFFFFF);  // breaks first
    CHECK(adjust_mantissa(100, 5, true) == 0);        // stops at zero
    CHECK(adjust_mantissa(7, 0, false) == 7);
  }
  // The CMarkupVersion mode state machine (saved quirks dump).
  {
    MarkupVersionState state;
    stop_looking_for_doctype(&state, true);
    CHECK(state.bytes[29] == 1 && state.bytes[24] == 1);
    stop_looking_for_doctype(&state, false);  // +29 set: no change
    CHECK(state.bytes[24] == 1);

    MarkupVersionState finalized;
    finalized.bytes[25] = 1;
    stop_looking_for_doctype(&finalized, false);
    CHECK(finalized.bytes[29] == 1 && finalized.bytes[24] == 0);

    MarkupVersionState initial;
    set_initial_state(&initial, false);
    CHECK(initial.bytes[24] == 0 && initial.bytes[26] == 1);
    MarkupVersionState initial_finalized;
    initial_finalized.bytes[24] = 1;
    initial_finalized.bytes[25] = 1;
    set_initial_state(&initial_finalized, false);
    CHECK(initial_finalized.bytes[24] == 1 && initial_finalized.bytes[26] == 1);

    MarkupVersionState reset;
    for (unsigned char& b : reset.bytes) b = 1;
    reset_markup_version(&reset);
    for (int i = 8; i < 20; ++i) CHECK(reset.bytes[i] == 0);
    CHECK(reset.bytes[22] == 0 && reset.bytes[40] == 0 && reset.bytes[41] == 0);
    CHECK(reset.bytes[24] == 1);  // untouched

    MarkupVersionState fin;
    finalize_markup_version(&fin, true);
    CHECK(fin.bytes[24] == 1 && fin.bytes[25] == 0);
    finalize_quirks_emulation(&fin, true);
    CHECK(fin.bytes[24] == 1 && fin.bytes[28] == 1 && fin.bytes[25] == 1);
    MarkupVersionState fin2;
    finalize_quirks_emulation(&fin2, false);
    CHECK(fin2.bytes[24] == 0 && fin2.bytes[28] == 0 && fin2.bytes[25] == 1);

    MarkupVersionState parser;
    set_parser_quirks_emulation(&parser, 7);
    CHECK(parser.bytes[30] == 7);
    parser.bytes[25] = 1;
    set_parser_quirks_emulation(&parser, 9);
    CHECK(parser.bytes[30] == 7);

    MarkupVersionState child;
    MarkupVersionState parent;
    parent.bytes[24] = 1;
    CHECK(inherit_mode_for_create_markup(&child, parent, false));
    CHECK(child.bytes[16] == 0 && child.bytes[17] == 0);
    CHECK(inherit_mode_for_create_markup(&child, parent, true));
    CHECK(child.bytes[16] == 1 && child.bytes[17] == 1);
    CHECK(!inherit_mode_for_create_markup(&child, parent, true));  // asserts
  }
  // CTemplatePrinter margin accessors (0x180B08150..0x180B08B80).
  {
    TemplatePrinterMargins margins;
    int out = -1;
    CHECK(get_margin(margins, MarginSide::Top, &out) == 0 && out == 0);
    CHECK(put_margin(&margins, MarginSide::Top, 5) == 0);
    CHECK(margins.top == 5000);
    CHECK(get_margin(margins, MarginSide::Top, &out) == 0 && out == 5);
    CHECK(put_margin(&margins, MarginSide::Left, 2) == 0);
    CHECK(put_margin(&margins, MarginSide::Right, 3) == 0);
    CHECK(put_margin(&margins, MarginSide::Bottom, 4) == 0);
    CHECK(get_margin(margins, MarginSide::Left, &out) == 0 && out == 2);
    CHECK(get_margin(margins, MarginSide::Right, &out) == 0 && out == 3);
    CHECK(get_margin(margins, MarginSide::Bottom, &out) == 0 && out == 4);
    margins.top = 5999;  // integer division
    CHECK(get_margin(margins, MarginSide::Top, &out) == 0 && out == 5);
    CHECK(put_margin(&margins, MarginSide::Top, -1) ==
          static_cast<int>(0x80070057u));
    CHECK(margins.top == 5999);
    CHECK(get_margin(margins, MarginSide::Top, nullptr) ==
          static_cast<int>(0x80004003u));
  }
  // CStr Set/Append (0x180388EE0, 0x18041D440).
  {
    CStrModel str;
    CHECK(str.length() == 0);
    str.Set(u"abc", 3);
    CHECK(u16string(str.text()) == u"abc" && str.length() == 3);
    str.Set(str.text(), 3);  // same pointer and length: no-op
    CHECK(u16string(str.text()) == u"abc");
    str.Set(u"xy", 2);
    CHECK(u16string(str.text()) == u"xy" && str.length() == 2);
    str.Append(u"zw");
    CHECK(u16string(str.text()) == u"xyzw" && str.length() == 4);
    str.Append(nullptr);  // ignored
    str.Append(u"");      // ignored
    CHECK(u16string(str.text()) == u"xyzw");
    str.Set(nullptr, 3);  // a null source copies nothing
    CHECK(str.length() == 0);
  }
  // ENUMDESC::StringPtrFromEnum (0x1803581F0) and FormatBuffer's unit-15 path.
  {
    const EnumEntry entries[] = {{u"red", 1}, {u"blue", 2}};
    CHECK(u16string(string_ptr_from_enum(entries, 2, 1)) == u"red");
    CHECK(u16string(string_ptr_from_enum(entries, 2, 2)) == u"blue");
    CHECK(string_ptr_from_enum(entries, 2, 3) == nullptr);
    CHECK(string_ptr_from_enum(entries, 0, 1) == nullptr);  // empty
    char16_t buffer[8] = {};
    CHECK(format_buffer_enum(buffer, 8, entries, 2, 2));
    CHECK(u16string(buffer) == u"blue");
    CHECK(!format_buffer_enum(buffer, 8, entries, 2, 9));  // no name
    CHECK(!format_buffer_enum(buffer, 2, entries, 2, 1));  // copy truncated
    CHECK(u16string(buffer) == u"r");
  }
  // TryConsumeColorValue's dispatch (0x18043B5DC).
  {
    CHECK(try_consume_color_value_target(1, 0) == ColorConsumeTarget::Text);
    CHECK(try_consume_color_value_target(24, 0) == ColorConsumeTarget::Text);
    CHECK(try_consume_color_value_target(57, 0) == ColorConsumeTarget::Text);
    CHECK(try_consume_color_value_target(42, 0) ==
          ColorConsumeTarget::Function);
    CHECK(try_consume_color_value_target(2, 0) == ColorConsumeTarget::Reject);
    CHECK(try_consume_color_value_target(2, 1) == ColorConsumeTarget::Text);
    CHECK(try_consume_color_value_target(38, 0) ==
          ColorConsumeTarget::Reject);
    CHECK(try_consume_color_value_target(38, 1) == ColorConsumeTarget::Text);
    CHECK(try_consume_color_value_target(7, 1) == ColorConsumeTarget::Reject);
  }
  // TryConsumeColorText (0x18043D860), the text assembly and parse.
  {
    CColorValue color;
    bool consumed = false;
    CHECK(try_consume_color_text(1, true, u"red", 0, &color, &consumed) &&
          consumed);
    CHECK(try_consume_color_text(24, true, u"ff0000", 0, &color, &consumed) &&
          consumed);  // '#' prepended
    CHECK(try_consume_color_text(57, true, u"00ff00", 1, &color, &consumed) &&
          consumed);
    CHECK(!try_consume_color_text(2, true, u"12", 0, &color, &consumed) &&
          !consumed);
    CHECK(!try_consume_color_text(1, true, u"notacolor", 0, &color,
                                  &consumed) &&
          !consumed);
  }
  // UnitValueToHslPercent (0x18030696C), GetRGBFromHue (0x180306D94),
  // GetRGBFromHSL (0x180306CE4) and UnitValueToRgb (0x180369F40).
  {
    UnitValueStorage v;
    v.unit_type = 8;
    v.int_value = 250;
    CHECK(unit_value_to_hsl_percent(v) == 25);
    v.int_value = -50;  // MulDiv rounds to -5, then clamps to 0
    CHECK(unit_value_to_hsl_percent(v) == 0);
    v.int_value = 20000;  // 2000 -> clamped
    CHECK(unit_value_to_hsl_percent(v) == 1000);

    CHECK(get_rgb_from_hue(0, 1000, 0) == 0);
    CHECK(get_rgb_from_hue(0, 1000, 60) == 255);
    CHECK(get_rgb_from_hue(0, 1000, 120) == 255);
    CHECK(get_rgb_from_hue(0, 1000, 180) == 255);
    CHECK(get_rgb_from_hue(0, 1000, 240) == 0);
    CHECK(get_rgb_from_hue(0, 1000, -120) == 0);   // normalized to 240
    CHECK(get_rgb_from_hue(0, 1000, 400) == 170);  // normalized to 40

    unsigned char r = 0, g = 0, b = 0;
    get_rgb_from_hsl(0, 0, 500, &r, &g, &b);  // gray
    CHECK(r == 128 && g == 128 && b == 128);
    get_rgb_from_hsl(0, 1000, 500, &r, &g, &b);  // pure red
    CHECK(r == 255 && g == 0 && b == 0);

    UnitValueStorage pct;
    pct.is_float = true;
    pct.unit_type = 10;  // %
    pct.float_value = 50.0f;  // helper 5000
    unsigned char channel = 0;
    CHECK(unit_value_to_rgb(pct, &channel) && channel == 128);
    pct.float_value = 100.0f;  // helper 10000 -> clamped to 255
    CHECK(unit_value_to_rgb(pct, &channel) && channel == 255);
    pct.unit_type = 9;  // px: the unscaled value, round(100.0) = 100
    CHECK(unit_value_to_rgb(pct, &channel) && channel == 100);

    UnitValueStorage u;
    CHECK(get_unscaled_unit_value(u) == 0);  // unit type 0
    u.unit_type = 9;  // px, int scale 100
    u.int_value = 250;
    CHECK(get_unscaled_unit_value(u) == 2);
    u.is_float = true;
    u.float_value = 2.5f;  // rounds half-up
    CHECK(get_unscaled_unit_value(u) == 3);
    u.float_value = 2.4f;
    CHECK(get_unscaled_unit_value(u) == 2);
    u.unit_type = 12;  // int scale 10000
    u.is_float = false;
    u.int_value = 25000;
    CHECK(get_unscaled_unit_value(u) == 2);
    u.unit_type = 8;  // zzz, scale 1
    u.int_value = 42;
    CHECK(get_unscaled_unit_value(u) == 42);
  }
  // TryConsumeUnitValueOrReducibleFunction's decision (0x18036A8B0).
  {
    UnitValueTextResult r = unit_value_text_target(u"123", true, 0, 0);
    CHECK(r.target == UnitValueTextTarget::Number);
    r = unit_value_text_target(u"-5", true, 0, 0);
    CHECK(r.target == UnitValueTextTarget::Number);
    r = unit_value_text_target(u".5", true, 0, 0);
    CHECK(r.target == UnitValueTextTarget::Number);
    r = unit_value_text_target(u"*2", true, 0, 0);
    CHECK(r.target == UnitValueTextTarget::Number);
    r = unit_value_text_target(u" 12", true, 0, 1);  // skip bit set
    CHECK(r.target == UnitValueTextTarget::Number && r.trimmed == u"12");
    r = unit_value_text_target(u" 12", true, 8, 0);  // no skip: enum path
    CHECK(r.target == UnitValueTextTarget::Enum && r.float_storage);
    r = unit_value_text_target(u"red", true, 0, 0);
    CHECK(r.target == UnitValueTextTarget::Enum);
    r = unit_value_text_target(u"red", false, 0, 0);  // no descriptor
    CHECK(r.target == UnitValueTextTarget::Invalid);
    r = unit_value_text_target(u"", true, 0, 0);
    CHECK(r.target == UnitValueTextTarget::Enum);
  }
  // CUnitValue::FromString (0x180369E50).
  {
    EnumDesc desc;
    desc.entries.push_back(EnumDescEntry{u"red", 3, 7});
    desc.entries.push_back(EnumDescEntry{u"blue", 4, 9});
    CssParseTreatment treatment;
    UnitValueStorage value;
    CHECK(from_string(&value, u"blue", treatment, &desc) ==
          FromStringResult::Ok);
    CHECK(value.unit_type == 15 && value.int_value == 9);
    UnitValueStorage numeric;
    CHECK(from_string(&numeric, u"123", treatment, &desc) ==
          FromStringResult::Ok);
    CHECK(numeric.unit_type == 9 && numeric.int_value == 12300);
    treatment.flags40 = 8;  // sets the float flag before the numeric path
    CHECK(from_string(&numeric, u"-5", treatment, &desc) ==
          FromStringResult::Ok);
    CHECK(numeric.is_float && numeric.float_value == -5.0f);
    treatment.flags40 = 0;
    treatment.flags42 = 1;
    UnitValueStorage trimmed;
    CHECK(from_string(&trimmed, u" red", treatment, &desc) ==
          FromStringResult::Ok);
    treatment.flags42 = 0;
    UnitValueStorage untrimmed;
    CHECK(from_string(&untrimmed, u" red", treatment, &desc) ==
          FromStringResult::Invalid);
    UnitValueStorage no_desc;
    CHECK(from_string(&no_desc, u"red", treatment, nullptr) ==
          FromStringResult::Invalid);
  }
  // NumberFromString's digit-buffer assembly (0x18036C520).
  {
    // "12.5px" with 2 integer digits and a 2-char unit at capacity 129: the
    // text is terminated where the unit starts.
    NumberBuffer b = assemble_number_buffer(u"12.5px", 2, 2, 0, false, 129);
    // The dropped "px" starts above '5', so it classifies as 1.
    CHECK(b.digits == u"12.5" && b.truncated_digits == 1 &&
          b.remaining_exponent == 0);
    // A positive exponent extends the digits over the unit text.
    b = assemble_number_buffer(u"1.5e", 1, 1, 2, false, 129);
    CHECK(b.digits == u"1.5e" && b.remaining_exponent == 0);
    // The exponent is clamped to what the text allows.
    b = assemble_number_buffer(u"1.5e", 1, 1, 5, false, 129);
    CHECK(b.digits == u"1.5e" && b.remaining_exponent == 3);
    // A negative exponent is left to the mantissa adjustment; the truncated
    // "5e" classifies as 1.
    b = assemble_number_buffer(u"1.5e", 1, 1, 2, true, 129);
    CHECK(b.digits == u"1." && b.truncated_digits == 1 &&
          b.remaining_exponent == 2);
    // Leading zeros are skipped but one is kept; the dropped "5" is class 1.
    b = assemble_number_buffer(u"000.5", 3, 1, 0, false, 129);
    CHECK(b.digits == u"0." && b.truncated_digits == 1);
    // A short text is zero-padded up to the position.
    b = assemble_number_buffer(u"1", 1, 1, 0, false, 4);
    CHECK(b.digits == u"10" && b.truncated_digits == 0);
  }
  // NumberFromString's storage gate (0x18036C520).
  {
    CHECK(should_store_number(0, 0, 0, false, 5));
    CHECK(!should_store_number(4, 0, 0, false, 5));  // vetoed without +40 bit 0
    CHECK(should_store_number(4, 1, 0, false, 5));
    CHECK(should_store_number(4, 0, 0, true, 5));    // a unit lifts the veto
    CHECK(should_store_number(4, 0, 0, false, 0));   // a zero value too
    CHECK(should_store_number(0x84, 0, 0, false, 5));  // negative byte
    CHECK(should_store_number(4 | 0x19, 0, 0, false, 5));
    CHECK(!should_store_number(0, 0, 4, false, 0));  // zero without a unit
    CHECK(should_store_number(0, 0, 4, true, 0));
    CHECK(should_store_number(0, 0, 4, false, 3));
  }
  // NumberFromString's tail (0x18036C520).
  {
    UnitValueStorage out;
    CHECK(number_from_string_tail(5, 0, false, 0, 12, 0, false, 0, 0, 0,
                                  false, &out, static_cast<int>(0x80070057u)) == 0);
    CHECK(out.unit_type == 12 && out.int_value == 5);
    CHECK(number_from_string_tail(5, 5, false, 0, 12, 0, false, 0, 0, 0,
                                  false, &out, 0) == 0);
    CHECK(out.int_value == 6);  // class 5 always rounds
    CHECK(number_from_string_tail(1234567, 1, false, 0, 12, 0, false, 0, 0, 0,
                                  false, &out, 0) == 0);
    CHECK(out.int_value == 1234568);  // 7 digits meet class 1
    CHECK(number_from_string_tail(123456, 1, false, 0, 12, 0, false, 0, 0, 0,
                                  false, &out, 0) == 0);
    CHECK(out.int_value == 123456);  // 6 digits do not
    CHECK(number_from_string_tail(5, 5, true, u'-', 12, 0, false, 0, 0, 0,
                                  false, &out, 0) == 0);
    CHECK(out.int_value == 4);  // '-' decrements
    CHECK(number_from_string_tail(0, 0, false, 0, 11, 0, false, 0, 0, 0,
                                  false, &out, 0) == 0);
    CHECK(out.unit_type == 11 && out.int_value == 100);  // zero '%'
    CHECK(number_from_string_tail(5, 0, false, 0, 12, 2, false, 0, 0, 0,
                                  false, &out, 0) == 0);
    CHECK(out.int_value == 500);  // exponent applied
    CHECK(number_from_string_tail(500, 0, false, 0, 12, 2, true, 0, 0, 0,
                                  false, &out, 0) == 0);
    CHECK(out.int_value == 5);  // negative exponent divides
    UnitValueStorage untouched;
    CHECK(number_from_string_tail(5, 0, false, 0, 12, 0, false, 4, 0, 0,
                                  false, &untouched,
                                  static_cast<int>(0x80070057u)) ==
          static_cast<int>(0x80070057u));  // storage gate vetoes
    CHECK(untouched.unit_type == 0);
  }
  // @page page box: GetPageMarginFromRule (0x180B031A4) looks a margin up by
  // internal property id (0x800113AD..B0 = top/right/bottom/left) and receives
  // a value plus a separate !important flag.
  {
    const CssStylesheet sheet = parse_stylesheet(
        u"@page { margin: 1in 2in; margin-left: 5in !important; }");
    const CssAtRule* page = find_page_rule(sheet);
    CHECK(page != nullptr);
    PageMargin m;
    CHECK(page_margin_from_rule(*page, kPageMarginTopId, &m));
    CHECK(m.value == u"1in" && !m.important);
    CHECK(page_margin_from_rule(*page, kPageMarginRightId, &m));
    CHECK(m.value == u"2in" && !m.important);
    CHECK(page_margin_from_rule(*page, kPageMarginBottomId, &m));
    CHECK(m.value == u"1in" && !m.important);
    CHECK(page_margin_from_rule(*page, kPageMarginLeftId, &m));
    CHECK(m.value == u"5in" && m.important);
    CHECK(!page_margin_from_rule(*page, 0x1234, &m));
  }
  {
    // Three- and four-value shorthands, and the in-block cascade: a later
    // normal declaration does not override an earlier !important one.
    const CssStylesheet sheet = parse_stylesheet(
        u"@page { margin: 1in 2in 3in; margin-top: 9in !important;"
        u" margin-top: 4in; }");
    const CssAtRule* page = find_page_rule(sheet);
    CHECK(page != nullptr);
    PageMargin m;
    CHECK(page_margin_from_rule(*page, kPageMarginTopId, &m));
    CHECK(m.value == u"9in" && m.important);
    CHECK(page_margin_from_rule(*page, kPageMarginRightId, &m));
    CHECK(m.value == u"2in");
    CHECK(page_margin_from_rule(*page, kPageMarginBottomId, &m));
    CHECK(m.value == u"3in");
    CHECK(page_margin_from_rule(*page, kPageMarginLeftId, &m));
    CHECK(m.value == u"2in");
  }
  CHECK(find_page_rule(parse_stylesheet(u"body { margin: 0; }")) == nullptr);
  // CCharPreprocess::StripWhiteSpace: IsCharSpaceW = CRT isspace in the C
  // locale (0x09..0x0D and 0x20, including the vertical tab).
  CHECK(strip_char_space_w(u"\va@b.com\v") == u"a@b.com");
  CHECK(strip_char_space_w(u" \t\r\n\f\v x \v") == u"x");
  CHECK(strip_char_space_w(u"\v\v") == u"");
  CHECK(strip_char_space_w(u"") == u"");
  CHECK(strip_char_space_w(u"none") == u"none");
  // NBSP is not a space in the C locale.
  CHECK(strip_char_space_w(u"\u00a0x\u00a0") == u"\u00a0x\u00a0");
  // CTemplatePrinter margin getters: stored thousandths / 1000.
  CHECK(print_margin_inches(2540) == 2);
  CHECK(print_margin_inches(1000) == 1);
  CHECK(print_margin_inches(999) == 0);
  CHECK(print_margin_inches(0) == 0);
  CHECK(print_margin_inches(-1500) == -1);
  // CTemplatePrinter margin setters: 1000 * inches, negative rejected.
  {
    int stored = -1;
    CHECK(print_margin_thousandths(0, &stored) && stored == 0);
    CHECK(print_margin_thousandths(1, &stored) && stored == 1000);
    CHECK(print_margin_thousandths(2, &stored) && stored == 2000);
    CHECK(!print_margin_thousandths(-1, &stored) && stored == 2000);
    // Round trip through the getter for representable values.
    for (int inches : {0, 1, 7, 1234}) {
      CHECK(print_margin_thousandths(inches, &stored));
      CHECK(print_margin_inches(stored) == inches);
    }
    // No overflow check in the DLL: 1000 * 2147484 wraps to a negative int.
    CHECK(print_margin_thousandths(2147484, &stored));
    CHECK(stored == -2147483296);
  }
  // CTemplatePrinter page extents divide by 10, truncating toward zero.
  CHECK(print_page_extent(11000) == 1100);
  CHECK(print_page_extent(999) == 99);
  CHECK(print_page_extent(0) == 0);
  CHECK(print_page_extent(-15) == -1);
  CHECK(print_page_extent(-5) == 0);
  // get_orientation: landscape only when width > height (equal -> portrait).
  CHECK(print_is_landscape(11000, 8500));
  CHECK(!print_is_landscape(8500, 11000));
  CHECK(!print_is_landscape(8500, 8500));
  // get_resolution: signed minimum of the two stored dwords.
  CHECK(print_resolution(600, 800) == 600);
  CHECK(print_resolution(800, 600) == 600);
  CHECK(print_resolution(7, 7) == 7);
  CHECK(print_resolution(-5, 3) == -5);
  // CSite::ValidateMaxLength (0x1808C65B0) truth table: error for a
  // negative length or one below a present companion limit.
  CHECK(max_length_attribute_error(-1, 5));
  CHECK(max_length_attribute_error(0, -1) == false);
  CHECK(max_length_attribute_error(4, 5));
  CHECK(max_length_attribute_error(5, 5) == false);
  CHECK(max_length_attribute_error(6, 5) == false);
  CHECK(max_length_attribute_error(0, 0) == false);
  // tooLong is in the model but no maxlength constraint is recovered yet.
  CHECK(!reason(u"z10").too_long);
  SelectorList lang_list;
  CHECK(!parse_selector_list(u"a:lang(en):lang(fr)", &lang_list));


  SelectorList pe_list;
  CHECK(parse_selector_list(u"p::before", &pe_list));
  CHECK(!matches_selector(pe_list.selectors[0], *p1_p));
  CHECK(matches_pseudo_element(pe_list.selectors[0], *p1_p, u"before"));
  CHECK(!matches_pseudo_element(pe_list.selectors[0], *p1_p, u"after"));

  CHECK(div_p->query_selector_all(u"p").size() == 2);
  CHECK(body_p->query_selector(u"div > span") == span_p);
  CHECK(body_p->query_selector(u".missing") == nullptr);
  CHECK(doc->get_element_by_id(u"main") == div_p);
  CHECK(doc->get_elements_by_tag_name(u"p").size() == 2);
  CHECK(doc->get_elements_by_tag_name(u"*").size() == 7);
  CHECK_EQ_U16(div_p->serialize_html(),
               u"<div id=\"main\" class=\"container wide\"><p class=\"first\">a</p>"
               u"<p>b</p><span></span><a href=\"https://example.com/x.png\" "
               u"lang=\"en-US\" data=\"foo bar\"></a></div>");
}

void test_html_parser() {
  auto doc = parse_html(
      u"<!DOCTYPE html><html><head><title>Hi &amp; bye</title></head>"
      u"<body><p class=x>Hello <b>world</b><p>Second</p>"
      u"<table><tr><td>1<td>2</table></body></html>");
  CHECK(doc->is_document());
  CHECK(!doc->quirks_mode);
  Node* html = doc->document_element();
  CHECK(html != nullptr && html->tag_name == u"html");
  CHECK(doc->head_element() != nullptr);
  CHECK(doc->body_element() != nullptr);
  Node* title = doc->query_selector(u"title");
  CHECK(title != nullptr && title->text_content() == u"Hi & bye");
  auto ps = doc->query_selector_all(u"p");
  CHECK(ps.size() == 2);
  CHECK(ps[0]->get_attribute(u"class") != nullptr &&
        *ps[0]->get_attribute(u"class") == u"x");
  CHECK(ps[0]->text_content() == u"Hello world");
  CHECK(ps[1]->text_content() == u"Second");
  // GetTextContent (0x180140800) skips comments when concatenating children,
  // while a comment node's own textContent is still its data.
  auto comment_doc = parse_html(u"<p>a<!--c-->b</p>");
  Node* comment_p = comment_doc->query_selector(u"p");
  CHECK(comment_p != nullptr && comment_p->text_content() == u"ab");
  CHECK(comment_p->children().size() == 3);
  CHECK(comment_p->children()[1]->is_comment() &&
        comment_p->children()[1]->text_content() == u"c");
  // SetTextContent (0x180115CB0) only creates a text node for non-empty text.
  auto tc_doc = parse_html(u"<div id=t><b>x</b></div>");
  Node* tc = tc_doc->get_element_by_id(u"t");
  CHECK(tc != nullptr);
  tc->set_text_content(u"hello");
  CHECK(tc->children().size() == 1 && tc->text_content() == u"hello");
  tc->set_text_content(u"");
  CHECK(tc->children().empty());
  CHECK(tc->text_content().empty());
  // Attribute names are case-insensitive on HTML elements but exact on
  // foreign elements (GetAttributeNode 0x1800D9554 / GetAttributeNodeNSLegacy
  // 0x1800D95E0).
  auto attr_doc = parse_html(u"<div ID=main></div><svg data-x=1></svg>");
  Node* html_el = attr_doc->query_selector(u"div");
  CHECK(html_el != nullptr && html_el->get_attribute(u"id") != nullptr);
  Node* svg_el = attr_doc->query_selector(u"svg");
  CHECK(svg_el != nullptr && svg_el->get_attribute(u"data-x") != nullptr);
  CHECK(svg_el != nullptr && svg_el->get_attribute(u"DATA-X") == nullptr);
  CHECK(svg_el != nullptr && !svg_el->remove_attribute(u"DATA-X"));
  CHECK(svg_el != nullptr && svg_el->remove_attribute(u"data-x"));
  // Foreign attribute names are restored to their canonical camelCase form.
  auto svg_attr_doc = parse_html(
      u"<svg viewBox='0 0 1 1' preserveAspectRatio='xMidYMid'></svg>");
  Node* svg_attr = svg_attr_doc->query_selector(u"svg");
  CHECK(svg_attr != nullptr && svg_attr->get_attribute(u"viewBox") != nullptr);
  CHECK(svg_attr != nullptr &&
        svg_attr->get_attribute(u"preserveAspectRatio") != nullptr);
  CHECK(svg_attr != nullptr && svg_attr->get_attribute(u"viewbox") == nullptr);
  auto cells = doc->query_selector_all(u"table td");
  CHECK(cells.size() == 2);
  CHECK(cells[0]->text_content() == u"1");
  CHECK(cells[1]->text_content() == u"2");
  CHECK(doc->query_selector(u"table > tbody > tr > td") != nullptr);
  CHECK_EQ_U16(
      doc->serialize_html(),
      u"<!DOCTYPE html><html><head><title>Hi &amp; bye</title></head><body>"
      u"<p class=\"x\">Hello <b>world</b></p><p>Second</p><table><tbody><tr>"
      u"<td>1</td><td>2</td></tr></tbody></table></body></html>");

  // Implicit document structure and quirks mode without doctype.
  auto empty = parse_html(u"");
  CHECK(empty->document_element() != nullptr);
  CHECK(empty->head_element() != nullptr);
  CHECK(empty->body_element() != nullptr);
  CHECK(empty->quirks_mode);
  CHECK_EQ_U16(empty->serialize_html(),
               u"<html><head></head><body></body></html>");

  // DOCTYPE quirks handling.
  auto standards = parse_html(u"<!doctype html><p>x");
  CHECK(!standards->quirks_mode);
  auto quirky = parse_html(u"<!doctype foo><p>x");
  CHECK(quirky->quirks_mode);
  CHECK_EQ_U16(quirky->serialize_html(),
               u"<!DOCTYPE foo><html><head></head><body><p>x</p></body></html>");
  auto legacy = parse_html(
      u"<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01 Transitional//EN\">");
  // EdgeHTML: only "DTD HTML 4.0" + http:// counts as almost-standards, so
  // HTML 4.01 Transitional without a system identifier is quirks.
  CHECK(legacy->quirks_mode);
  auto legacy_quirks = parse_html(
      u"<!DOCTYPE HTML PUBLIC \"-//W3O//DTD W3 HTML Strict 3.0//EN//\">");
  CHECK(legacy_quirks->quirks_mode);
  auto almost_standards = parse_html(
      u"<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0 Transitional//EN\" "
      u"\"http://www.w3.org/TR/REC-html40/loose.dtd\">");
  CHECK(!almost_standards->quirks_mode);
  auto xhtml_almost = parse_html(
      u"<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.0 Transitional//EN\">");
  CHECK(!xhtml_almost->quirks_mode);
  auto ietf_quirks = parse_html(
      u"<!DOCTYPE HTML PUBLIC \"-//IETF//DTD HTML 3.2//EN\">");
  CHECK(ietf_quirks->quirks_mode);

  // CMarkupVersion DOCTYPE classification, ported from edgehtml.dll:
  // s_IsStandardsDoctypeDeclaration (0x1804D7E20).
  CHECK(is_standards_doctype(u"<!DOCTYPE html>"));
  CHECK(is_standards_doctype(
      u"<!doctype HTML PUBLIC \"-//W3C//DTD HTML 4.01//EN\">"));
  CHECK(is_standards_doctype(
      u"<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.0 Strict//EN\">"));
  CHECK(!is_standards_doctype(
      u"<!DOCTYPE html PUBLIC \"-//W3C//DTD HTML 4.01 Transitional//EN\">"));
  CHECK(!is_standards_doctype(
      u"<!DOCTYPE html PUBLIC \"-//W3C//DTD HTML 4.01 Frameset//EN\">"));
  CHECK(!is_standards_doctype(
      u"<!DOCTYPE html PUBLIC \"-//IETF//DTD HTML 2.0//EN\">"));
  CHECK(!is_standards_doctype(u"<html>"));
  CHECK(is_standards_doctype(u"<!DOCTYPE"));
  CHECK(!is_standards_doctype(u"<!DOCTYP"));
  // EdgeHTML divergence from the WHATWG algorithm: any text containing
  // "DTD HTML 4." without Transitional/Frameset is accepted as standards.
  CHECK(is_standards_doctype(u"<!DOCTYPE html PUBLIC \"x DTD HTML 4.01//EN\">"));

  // s_IsAlmostStandardsDoctypeDeclaration (0x1804D7D98).
  CHECK(is_almost_standards_doctype(
      u"<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.0 Transitional//EN\" "
      u"\"http://www.w3.org/TR/REC-html40/loose.dtd\">"));
  CHECK(is_almost_standards_doctype(
      u"<!DOCTYPE html PUBLIC \"-//W3C//DTD XHTML 1.0 Transitional//EN\">"));
  CHECK(!is_almost_standards_doctype(
      u"<!DOCTYPE HTML PUBLIC \"-//W3C//DTD HTML 4.01 Transitional//EN\">"));
  CHECK(!is_almost_standards_doctype(u"<!DOCTYPE html>"));

  // Quirky PUBLIC identifiers: three explicit IDs plus the 54-entry prefix
  // table at off_1812B43E8 (HandleDoctypeToken 0x18041C460).
  CHECK(is_quirky_public_id(u"-//W3O//DTD W3 HTML Strict 3.0//EN//"));
  CHECK(is_quirky_public_id(u"HTML"));
  CHECK(is_quirky_public_id(u"-//W3C//DTD HTML 4.0 Transitional//EN"));
  CHECK(is_quirky_public_id(u"-//IETF//DTD HTML 3.2//EN"));
  CHECK(is_quirky_public_id(u"-//Microsoft//DTD Internet Explorer 3.0 HTML//"));
  CHECK(!is_quirky_public_id(u"-//W3C//DTD HTML 4.01 Transitional//EN"));
  CHECK(!is_quirky_public_id(u"-//W3C//DTD XHTML 1.0 Transitional//EN"));
  CHECK(!is_quirky_public_id(u"-//IETF//DTD HTML"));
  CHECK(!is_quirky_public_id(u""));
  CHECK(is_quirky_system_id(
      u"http://www.ibm.com/data/dtd/v11/ibmxhtml1-transitional.dtd"));
  CHECK(!is_quirky_system_id(u"http://www.w3.org/TR/html4/strict.dtd"));

  // Optional end tags and implied elements.
  auto list = parse_html(u"<ul><li>a<li>b</ul>");
  CHECK_EQ_U16(list->serialize_html(),
               u"<html><head></head><body><ul><li>a</li><li>b</li></ul></body></html>");
  auto para = parse_html(u"<p>a<div>b</div>c");
  CHECK_EQ_U16(para->serialize_html(),
               u"<html><head></head><body><p>a</p><div>b</div>c</body></html>");
  auto dl = parse_html(u"<dl><dt>a<dd>b<dt>c</dl>");
  CHECK_EQ_U16(dl->serialize_html(),
               u"<html><head></head><body><dl><dt>a</dt><dd>b</dd><dt>c</dt></dl></body></html>");

  // Adoption agency and formatting element reconstruction.
  auto fmt = parse_html(u"<div><b>bold<i>it</b>tail</i></div>");
  CHECK_EQ_U16(fmt->serialize_html(),
               u"<html><head></head><body><div><b>bold<i>it</i></b><i>tail</i></div></body></html>");
  auto recon = parse_html(u"<p><b>a</p><p>b</p>");
  CHECK_EQ_U16(recon->serialize_html(),
               u"<html><head></head><body><p><b>a</b></p><p><b>b</b></p></body></html>");
  auto nested = parse_html(u"<b>a<p>b</p>c");
  CHECK_EQ_U16(nested->serialize_html(),
               u"<html><head></head><body><b>a<p>b</p>c</b></body></html>");
  auto nobr = parse_html(u"<nobr>a<nobr>b");
  CHECK(nobr->query_selector(u"nobr nobr") == nullptr);
  CHECK(nobr->query_selector_all(u"nobr").size() == 2);

  // EdgeHTML keeps nested <a> and <form> elements (StartAnchor 0x18018E610,
  // HandleStartForm 0x18018AE60) instead of applying the spec's removal.
  auto nested_a = parse_html(u"<a href=one><a href=two>x");
  auto anchors = nested_a->query_selector_all(u"a");
  CHECK(anchors.size() == 2);
  CHECK(anchors[1]->parent() == anchors[0]);
  auto nested_form = parse_html(u"<form id=one><form id=two>");
  auto forms = nested_form->query_selector_all(u"form");
  CHECK(forms.size() == 2);
  CHECK(forms[1]->parent() == forms[0]);
  // EndFormToken (0x18018EF50): the non-template branch pops the current
  // node, not the form, so a stray </form> closes the innermost element and
  // leaves the form open.
  auto form_pop = parse_html(u"<form><div>x</form>y");
  CHECK_EQ_U16(
      form_pop->serialize_html(),
      u"<html><head></head><body><form><div>x</div>y</form></body></html>");

  // EndFormToken (0x18018EF50) template branch: implied end tags, a parse
  // error when the current node is not the form, then pop until the form.
  {
    HtmlParser form_template_parser;
    auto ft_doc = form_template_parser.parse(
        u"<template><form><span>x</form></template>");
    CHECK(ft_doc->query_selector(u"span") != nullptr);
    CHECK(!form_template_parser.tree_errors().empty());

    HtmlParser form_template_ok;
    form_template_ok.parse(u"<template><form></form></template>");
    CHECK(form_template_ok.tree_errors().empty());
  }

  // Duplicate <html>/<body> start tags merge only missing attributes and
  // report errors (MergeAttrsForHtml/MergeAttrsForBody
  // 0x180C45650/0x180C45590); a nested <button> reports one too
  // (StartButton 0x180246EE0).
  {
    HtmlParser dup_parser;
    auto dup_doc = dup_parser.parse(
        u"<html lang=en><body class=a><p>x</p></body></html>"
        u"<html lang=fr class=b><body class=c id=bb>y");
    Node* dup_html = dup_doc->document_element();
    CHECK(dup_html != nullptr);
    CHECK(dup_html->get_attribute(u"lang") != nullptr &&
          *dup_html->get_attribute(u"lang") == u"en");
    CHECK(dup_html->get_attribute(u"class") != nullptr);
    Node* dup_body = dup_doc->query_selector(u"body");
    CHECK(dup_body != nullptr);
    CHECK(dup_body->get_attribute(u"class") != nullptr &&
          *dup_body->get_attribute(u"class") == u"a");
    CHECK(dup_body->get_attribute(u"id") != nullptr);
    CHECK(dup_parser.tree_errors().size() >= 2);
  }
  {
    HtmlParser btn_parser;
    btn_parser.parse(u"<button><button>x");
    CHECK(!btn_parser.tree_errors().empty());
  }

  // HandleCharacterToken (0x1804FB550) reports a leading NUL and drops it.
  {
    HtmlParser nul_parser;
    u16string nul_input = u"<p>a";
    nul_input.push_back(0);
    nul_input += u"b";
    auto nul_doc = nul_parser.parse(nul_input);
    CHECK(!nul_parser.tree_errors().empty());
    Node* nul_p = nul_doc->query_selector(u"p");
    CHECK(nul_p != nullptr);
    CHECK_EQ_U16(nul_p != nullptr ? nul_p->text_content() : u16string(), u"ab");
  }

  // CloseUpToTargetWithScope (0x1804C13D0) records an error for an
  // out-of-scope block end tag.
  {
    HtmlParser scope_parser;
    auto scope_doc = scope_parser.parse(u"<span>x</div>y");
    CHECK(scope_doc->query_selector(u"span") != nullptr);
    CHECK(!scope_parser.tree_errors().empty());
  }

  // EndBrToken (0x18031EF60) records a parse error, then inserts <br>.
  {
    HtmlParser br_parser;
    auto br_doc = br_parser.parse(u"<p>a</br>b");
    CHECK(br_doc->query_selector(u"br") != nullptr);
    CHECK(!br_parser.tree_errors().empty());
  }

  // Rawtext, RCDATA and script data state switching.
  auto raw = parse_html(
      u"<style>a > b { color: red; }</style>"
      u"<script>if (a < b) x = \"</scr\" + \"ipt>\";</script>");
  Node* style = raw->query_selector(u"style");
  CHECK(style != nullptr && style->text_content() == u"a > b { color: red; }");
  Node* script = raw->query_selector(u"script");
  CHECK(script != nullptr &&
        script->text_content() == u"if (a < b) x = \"</scr\" + \"ipt>\";");
  auto ta = parse_html(u"<textarea>&amp;<b></textarea>");
  Node* textarea = ta->query_selector(u"textarea");
  CHECK(textarea != nullptr && textarea->text_content() == u"&<b>");
  CHECK_EQ_U16(ta->serialize_html(),
               u"<html><head></head><body><textarea>&amp;&lt;b&gt;</textarea></body></html>");
  auto ta2 = parse_html(u"<textarea>\nline</textarea>");
  CHECK(ta2->query_selector(u"textarea")->text_content() == u"line");
  auto pre = parse_html(u"<pre>\nfoo</pre>");
  Node* pre_el = pre->query_selector(u"pre");
  CHECK(pre_el != nullptr && pre_el->text_content() == u"foo");
  auto listing = parse_html(u"<listing>\nfoo</listing>");
  CHECK(listing->query_selector(u"listing")->text_content() == u"foo");
  auto plain = parse_html(u"<plaintext><b>not a tag</b>");
  Node* plain_el = plain->query_selector(u"plaintext");
  CHECK(plain_el != nullptr && plain_el->text_content() == u"<b>not a tag</b>");
  CHECK(plain->query_selector(u"b") == nullptr);

  // Comments (normal and bogus).
  auto comments = parse_html(u"<!-- c --><?xml?>");
  CHECK(comments->children().size() >= 3);
  CHECK(comments->children()[0]->is_comment() &&
        comments->children()[0]->data == u" c ");
  CHECK(comments->children()[1]->is_comment() &&
        comments->children()[1]->data == u"?xml?");
  CHECK(comments->children()[2]->is_element() &&
        comments->children()[2]->tag_name == u"html");

  // Table foster parenting and implicit tbody/tr.
  auto table = parse_html(u"<table>foo<tr><td>x</td></tr></table>");
  Node* table_el = table->query_selector(u"table");
  Node* tbody = table->body_element();
  CHECK(table_el != nullptr && table_el->parent() == tbody);
  CHECK(tbody->children().size() == 2);
  CHECK(tbody->children()[0]->is_text() && tbody->children()[0]->data == u"foo");
  CHECK(tbody->children()[1].get() == table_el);
  CHECK(table->query_selector(u"table > tbody > tr > td") != nullptr);

  // <select> option handling.
  auto select = parse_html(u"<select><option>a<option>b</select>");
  CHECK_EQ_U16(select->serialize_html(),
               u"<html><head></head><body><select><option>a</option><option>b</option></select></body></html>");

  // Scripting flag affects <noscript>.
  auto nos_on = parse_html(u"<head><noscript><b>x</b></noscript></head>");
  Node* nos = nos_on->query_selector(u"noscript");
  CHECK(nos != nullptr && nos->children().size() == 1 &&
        nos->children()[0]->is_text());
  HtmlParseOptions no_script;
  no_script.scripting_enabled = false;
  auto nos_off =
      parse_html(u"<body><noscript><b>x</b></noscript></body>", no_script);
  Node* nos_el = nos_off->query_selector(u"noscript");
  CHECK(nos_el != nullptr && nos_el->children().size() == 1 &&
        nos_el->children()[0]->is_element());
  CHECK(nos_off->query_selector(u"noscript b") != nullptr);
  auto head_nos = parse_html(
      u"<head><noscript><meta charset=utf-8></noscript></head><body>x</body>",
      no_script);
  CHECK(head_nos->query_selector(u"noscript meta") != nullptr);

  // Duplicate <html>/<body> attributes merge onto the existing elements.
  auto merged = parse_html(u"<html lang=en><body class=a><body id=b>");
  Node* mhtml = merged->document_element();
  CHECK(mhtml->get_attribute(u"lang") != nullptr &&
        *mhtml->get_attribute(u"lang") == u"en");
  Node* mbody = merged->body_element();
  CHECK(mbody->get_attribute(u"class") != nullptr &&
        *mbody->get_attribute(u"class") == u"a");
  CHECK(mbody->get_attribute(u"id") != nullptr &&
        *mbody->get_attribute(u"id") == u"b");

  // <template> contents are kept in the tree.
  auto tpl = parse_html(u"<body><template><p>x</p></template></body>");
  Node* tmpl = tpl->query_selector(u"template");
  CHECK(tmpl != nullptr && tmpl->query_selector(u"p") != nullptr);

  // SVG foreign namespace inheritance.
  auto svg = parse_html(u"<svg><circle r=1/><rect/></svg>");
  Node* circle = svg->query_selector(u"circle");
  CHECK(circle != nullptr && circle->ns == Namespace::SVG);
  CHECK(svg->query_selector(u"rect") != nullptr);
  CHECK(svg->query_selector(u"rect")->ns == Namespace::SVG);
  CHECK(svg->query_selector(u"svg") != nullptr &&
        svg->query_selector(u"svg")->ns == Namespace::SVG);

  // ---- Incremental tokenizer API used by the tree constructor ----
  CHtml5Tokenizer inc;
  inc.begin(u"<title>&amp;<b></title><p>x");
  std::vector<HtmlToken> toks;
  HtmlToken tok;
  while (inc.next_token(&tok)) {
    toks.push_back(tok);
    if (tok.type == HtmlTokenType::StartTag && tok.data == u"title") {
      inc.set_state(TokenizerState::RCDATAState);
    }
  }
  CHECK(!toks.empty() && toks[0].type == HtmlTokenType::StartTag &&
        toks[0].data == u"title");
  u16string title_text;
  bool saw_title_end = false;
  bool saw_p = false;
  for (const HtmlToken& t : toks) {
    if (t.type == HtmlTokenType::Character && !saw_title_end)
      title_text += t.data;
    if (t.type == HtmlTokenType::EndTag && t.data == u"title")
      saw_title_end = true;
    if (t.type == HtmlTokenType::StartTag && t.data == u"p") saw_p = true;
  }
  CHECK_EQ_U16(title_text, u"&<b>");
  CHECK(saw_title_end);
  CHECK(saw_p);
  CHECK(toks.back().type == HtmlTokenType::EndOfFile);

  CHtml5Tokenizer inc2;
  inc2.begin(u"<p>hello</p>");
  std::vector<HtmlToken> t2;
  while (inc2.next_token(&tok)) t2.push_back(tok);
  CHtml5Tokenizer batch;
  auto bt = batch.tokenize(u"<p>hello</p>");
  CHECK(t2.size() == bt.size());
  for (std::size_t i = 0; i < t2.size() && i < bt.size(); ++i) {
    CHECK(t2[i].type == bt[i].type);
    CHECK_EQ_U16(t2[i].data, bt[i].data);
  }
}


bool near(float a, float b) { return std::fabs(a - b) < 0.02f; }

void test_style_cascade() {
  auto doc = parse_html(
      u"<!doctype html><html><head><style>"
      u"body { color: #112233; font-size: 20px; }"
      u"p { color: red; margin: 4px 8px; }"
      u".x { color: blue !important; }"
      u"#p1 { color: green; }"
      u"</style></head><body><p id=p1 class=x>hi</p><p>two</p></body></html>");
  StyleContext ctx;
  ctx.viewport_width = 800;
  ctx.viewport_height = 600;
  StyleEngine engine(ctx);
  Node* style_el = doc->query_selector(u"style");
  CHECK(style_el != nullptr);
  engine.add_stylesheet_text(style_el->text_content());
  engine.compute(doc.get());

  Node* p1 = doc->get_element_by_id(u"p1");
  Node* p2 = doc->query_selector_all(u"p")[1];
  const ComputedStyle* s1 = engine.style_for(p1);
  const ComputedStyle* s2 = engine.style_for(p2);
  CHECK(s1 != nullptr && s2 != nullptr);
  // .x { color: blue !important } beats #p1 { color: green }.
  CHECK(near(s1->color.r, 0.0f) && near(s1->color.g, 0.0f) &&
        near(s1->color.b, 1.0f));
  // p { color: red }.
  CHECK(near(s2->color.r, 1.0f) && near(s2->color.g, 0.0f) &&
        near(s2->color.b, 0.0f));
  // Inherited font-size 20px from body.
  CHECK(near(s1->font_size, 20.0f));
  CHECK(s1->margin[0].unit == Length::Unit::Px &&
        near(s1->margin[0].value, 4.0f));
  CHECK(s1->margin[1].unit == Length::Unit::Px &&
        near(s1->margin[1].value, 8.0f));
  CHECK(s1->margin[2].unit == Length::Unit::Px &&
        near(s1->margin[2].value, 4.0f));
  CHECK(s1->margin[3].unit == Length::Unit::Px &&
        near(s1->margin[3].value, 8.0f));
  const ComputedStyle* body = engine.style_for(doc->body_element());
  CHECK(body != nullptr && near(body->margin[0].value, 8.0f));
  CHECK(near(body->color.r, 0x11 / 255.0f) &&
        near(body->color.g, 0x22 / 255.0f) &&
        near(body->color.b, 0x33 / 255.0f));

  // CSS custom properties and var() substitution (EdgeHTML defers property
  // validation for values containing var(), ParseOneValueCore 0x18036E0F0).
  {
    auto var_doc = parse_html(
        u"<div id=v style=\"--c: rgb(0, 128, 0); color: var(--c)\"></div>");
    StyleEngine var_engine(ctx);
    var_engine.compute(var_doc.get());
    const ComputedStyle* vs =
        var_engine.style_for(var_doc->get_element_by_id(u"v"));
    CHECK(vs != nullptr && near(vs->color.g, 128 / 255.0f));
  }
  {
    auto var_doc = parse_html(
        u"<div style=\"--c: #0000ff\">"
        u"<span id=v style=\"color: var(--c)\"></span></div>");
    StyleEngine var_engine(ctx);
    var_engine.compute(var_doc.get());
    const ComputedStyle* vs =
        var_engine.style_for(var_doc->get_element_by_id(u"v"));
    CHECK(vs != nullptr && near(vs->color.b, 1.0f));
  }
  {
    auto var_doc = parse_html(
        u"<div id=v style=\"color: var(--missing, #ff0000)\"></div>");
    StyleEngine var_engine(ctx);
    var_engine.compute(var_doc.get());
    const ComputedStyle* vs =
        var_engine.style_for(var_doc->get_element_by_id(u"v"));
    CHECK(vs != nullptr && near(vs->color.r, 1.0f));
  }
  {
    auto var_doc = parse_html(
        u"<div id=v style=\"--a: var(--b); --b: var(--a); "
        u"color: var(--a)\"></div>");
    StyleEngine var_engine(ctx);
    var_engine.compute(var_doc.get());
    CHECK(var_engine.style_for(var_doc->get_element_by_id(u"v")) != nullptr);
  }
  // CSS-wide keywords: unset inherits for inherited properties and resets
  // non-inherited ones; initial always resets
  // (ParseValueFromCharactersNative 0x18036BBA0).
  {
    auto kw_doc = parse_html(
        u"<div style='color:#123456'>"
        u"<span id=k1 style='color:blue;color:unset'></span>"
        u"<span id=k2 style='color:blue;color:initial'></span>"
        u"<span id=k3 style='display:block;display:unset'></span></div>");
    StyleEngine kw_engine(ctx);
    kw_engine.compute(kw_doc.get());
    const ComputedStyle* k1 =
        kw_engine.style_for(kw_doc->get_element_by_id(u"k1"));
    const ComputedStyle* k2 =
        kw_engine.style_for(kw_doc->get_element_by_id(u"k2"));
    const ComputedStyle* k3 =
        kw_engine.style_for(kw_doc->get_element_by_id(u"k3"));
    CHECK(k1 != nullptr && near(k1->color.r, 0x12 / 255.0f));
    CHECK(k2 != nullptr && near(k2->color.r, 0.0f) &&
          near(k2->color.g, 0.0f));
    CHECK(k3 != nullptr && k3->display == Display::Inline);
  }
  // TryConsumeColorFunction (0x18036A3F0): legacy comma syntax only.
  {
    auto color_doc = parse_html(
        u"<div id=c1 style='color: rgb(10, 20, 30)'></div>"
        u"<div id=c2 style='color: rgb(10 20 30)'></div>"
        u"<div id=c3 style='color: rgb(10, 20, 30 / 50%)'></div>"
        u"<div id=c4 style='color: hsl(120deg, 100%, 50%)'></div>"
        u"<div id=c5 style='color: rgb(10, 20, 30, 0.5)'></div>"
        u"<div id=c6 style='color: rgba(10, 20, 30, 0.5)'></div>");
    StyleEngine color_engine(ctx);
    color_engine.compute(color_doc.get());
    const ComputedStyle* c1 =
        color_engine.style_for(color_doc->get_element_by_id(u"c1"));
    const ComputedStyle* c2 =
        color_engine.style_for(color_doc->get_element_by_id(u"c2"));
    const ComputedStyle* c3 =
        color_engine.style_for(color_doc->get_element_by_id(u"c3"));
    const ComputedStyle* c4 =
        color_engine.style_for(color_doc->get_element_by_id(u"c4"));
    const ComputedStyle* c5 =
        color_engine.style_for(color_doc->get_element_by_id(u"c5"));
    const ComputedStyle* c6 =
        color_engine.style_for(color_doc->get_element_by_id(u"c6"));
    CHECK(c1 != nullptr && near(c1->color.g, 20 / 255.0f));
    CHECK(c2 != nullptr && near(c2->color.g, 0.0f));
    CHECK(c3 != nullptr && near(c3->color.g, 0.0f));
    CHECK(c4 != nullptr && near(c4->color.g, 0.0f));
    CHECK(c5 != nullptr && near(c5->color.g, 0.0f));
    CHECK(c6 != nullptr && near(c6->color.g, 20 / 255.0f) &&
          near(c6->color.a, 0.5f));
  }

  // Inline style vs !important vs specificity.
  auto doc2 = parse_html(
      u"<html><head><style>"
      u"div { color: red; width: 100px !important; }"
      u".c { width: 200px; }"
      u"</style></head><body>"
      u"<div id=d class=c style=\"color: purple; width: 50%\">x</div>"
      u"</body></html>");
  StyleEngine engine2(ctx);
  engine2.add_stylesheet_text(doc2->query_selector(u"style")->text_content());
  engine2.compute(doc2.get());
  Node* d = doc2->get_element_by_id(u"d");
  const ComputedStyle* ds = engine2.style_for(d);
  CHECK(ds != nullptr);
  CHECK(near(ds->color.r, 0.50196f) && near(ds->color.b, 0.50196f));  // purple
  // Author !important beats inline normal width.
  CHECK(ds->width.unit == Length::Unit::Px && near(ds->width.value, 100.0f));

  // @namespace: the default namespace applies to unprefixed type selectors,
  // prefixes resolve through the context, and *| / | select any / no
  // namespace. A late @namespace is ignored.
  auto ns_doc = parse_html(
      u"<html><head><style>"
      u"@namespace svg url(http://www.w3.org/2000/svg);"
      u"@namespace url(http://www.w3.org/1999/xhtml);"
      u"svg|a { color: red; }"
      u"a { color: green; }"
      u"*|a { background-color: blue; }"
      u"|a { padding-left: 7px; }"
      u"</style></head><body><a id=ha href=x>h</a>"
      u"<svg><a id=sa></a></svg></body></html>");
  StyleEngine ns_engine(ctx);
  ns_engine.add_stylesheet_text(
      ns_doc->query_selector(u"style")->text_content());
  ns_engine.compute(ns_doc.get());
  const ComputedStyle* ha =
      ns_engine.style_for(ns_doc->get_element_by_id(u"ha"));
  const ComputedStyle* sa =
      ns_engine.style_for(ns_doc->get_element_by_id(u"sa"));
  CHECK(ha != nullptr && sa != nullptr);
  // HTML <a> takes the default (XHTML) namespace rule, SVG <a> the svg| rule.
  CHECK(near(ha->color.g, 128 / 255.0f) && near(ha->color.r, 0.0f));
  CHECK(near(sa->color.r, 1.0f) && near(sa->color.g, 0.0f));
  // *|a matches both namespaces.
  CHECK(near(ha->background_color.b, 1.0f));
  CHECK(near(sa->background_color.b, 1.0f));
  // |a matches no element in an HTML document.
  CHECK(near(ha->padding[3].value, 0.0f));
  // A namespace declaration after a style rule has no effect.
  auto late_ns_doc = parse_html(
      u"<html><head><style>p { color: green; }"
      u"@namespace late url(http://www.w3.org/2000/svg);"
      u"late|p { color: red; }</style></head><body><p id=lp>x</p></body></html>");
  StyleEngine late_engine(ctx);
  late_engine.add_stylesheet_text(
      late_ns_doc->query_selector(u"style")->text_content());
  late_engine.compute(late_ns_doc.get());
  const ComputedStyle* lp =
      late_engine.style_for(late_ns_doc->get_element_by_id(u"lp"));
  CHECK(lp != nullptr && near(lp->color.g, 128 / 255.0f) &&
        near(lp->color.r, 0.0f));

  // calc() expressions (Css3Calc 0x18080B6EC, precedence from HandleOp
  // 0x180420524). Mixed-unit expressions are not supported yet.
  auto calc_doc = parse_html(
      u"<html><head><style>"
      u"#k1 { width: calc(10px + 5px); }"
      u"#k2 { width: calc(2 * 3px); }"
      u"#k3 { width: calc(100px / 4); }"
      u"#k4 { width: calc(10px + 2 * 3px); }"
      u"#k5 { width: calc((10px + 2px) * 2); }"
      u"#k6 { width: calc(10px - 3px); }"
      u"#k7 { width: calc(10px mod 4px); }"
      u"#k8 { width: calc(10px + calc(2px * 2)); }"
      u"#k9 { width: calc(-5px + 10px); }"
      u"#k10 { width: calc(1em + 2em); }"
      u"#k11 { width: calc(100% - 20px); }"
      u"#k12 { width: calc(10px + -5px); }"
      u"#k13 { width: 3em; }"
      u"#k14 { width: calc(1em + 2px); }"
      u"#k15 { width: calc(1em + 2px + 50%); }"
      u"#k16 { width: calc((1em + 2px) * 2); }"
      u"#k17 { width: calc(1em + 2px + 3vw); }"
      u"#k18 { width: calc(1em + 2px + 3vw + 50%); }"
      u"#k19 { width: calc(10px + 2em mod 3); }"
      u"#k20 { width: calc(10px / 4); }"
      u"#k21 { width: calc(10px / 2px); }"
      u"#k22 { width: calc(10px mod 0); }"
      u"#k23 { width: calc(100% + 2); }"
      u"#k24 { width: calc(10px / 0.00005); }"
      u"#k25 { width: calc(100% / 4); }"
      u"#k26 { width: calc(10px / 0.001); }"
      u"</style></head><body>"
      u"<div id=k1></div><div id=k2></div><div id=k3></div><div id=k4></div>"
      u"<div id=k5></div><div id=k6></div><div id=k7></div><div id=k8></div>"
      u"<div id=k9></div><div id=k10></div><div id=k11></div>"
      u"<div id=k12></div><div id=k13></div><div id=k14></div>"
      u"<div id=k15></div><div id=k16></div><div id=k17></div>"
      u"<div id=k18></div><div id=k19></div><div id=k20></div>"
      u"<div id=k21></div><div id=k22></div><div id=k23></div>"
      u"<div id=k24></div><div id=k25></div><div id=k26></div></body></html>");
  StyleEngine calc_engine(ctx);
  calc_engine.add_stylesheet_text(
      calc_doc->query_selector(u"style")->text_content());
  calc_engine.compute(calc_doc.get());
  auto calc_width = [&](const char16_t* id) -> const Length* {
    const ComputedStyle* cs =
        calc_engine.style_for(calc_doc->get_element_by_id(id));
    return cs != nullptr ? &cs->width : nullptr;
  };
  CHECK(calc_width(u"k1") != nullptr &&
        calc_width(u"k1")->unit == Length::Unit::Px &&
        near(calc_width(u"k1")->value, 15.0f));
  CHECK(calc_width(u"k2") != nullptr && near(calc_width(u"k2")->value, 6.0f));
  CHECK(calc_width(u"k3") != nullptr && near(calc_width(u"k3")->value, 25.0f));
  CHECK(calc_width(u"k4") != nullptr && near(calc_width(u"k4")->value, 16.0f));
  CHECK(calc_width(u"k5") != nullptr && near(calc_width(u"k5")->value, 24.0f));
  CHECK(calc_width(u"k6") != nullptr && near(calc_width(u"k6")->value, 7.0f));
  // A dimension group is not a number operand, so "10px mod 4px" fails.
  CHECK(calc_width(u"k7") == nullptr ||
        calc_width(u"k7")->unit == Length::Unit::Auto);
  CHECK(calc_width(u"k8") != nullptr && near(calc_width(u"k8")->value, 14.0f));
  CHECK(calc_width(u"k9") != nullptr && near(calc_width(u"k9")->value, 5.0f));
  // em resolves against the font size at computed-value time, so compare
  // against a plain 3em declaration instead of a unit.
  CHECK(calc_width(u"k10") != nullptr);
  CHECK(calc_width(u"k13") != nullptr);
  CHECK(calc_width(u"k10")->unit == calc_width(u"k13")->unit);
  CHECK(near(calc_width(u"k10")->value, calc_width(u"k13")->value));
  // Mixed units are kept as a primary unit plus a percent component.
  CHECK(calc_width(u"k11") != nullptr);
  CHECK(calc_width(u"k11")->unit == Length::Unit::Px);
  CHECK(near(calc_width(u"k11")->value, -20.0f));
  CHECK(near(calc_width(u"k11")->percent_value(), 100.0f));
  CHECK_EQ_U16(calc_width(u"k11")->to_string(), u"calc(-20px + 100%)");
  CHECK(calc_width(u"k12") != nullptr && near(calc_width(u"k12")->value, 5.0f));
  // Two absolute units: em resolves against the font size at computed-value
  // time, so the components collapse to px (1em = 16px).
  CHECK(calc_width(u"k14") != nullptr &&
        calc_width(u"k14")->unit == Length::Unit::Px &&
        near(calc_width(u"k14")->value, 18.0f) &&
        calc_width(u"k14")->extra_terms.empty());
  // A percentage component prevents that collapse, so both units stay.
  CHECK(calc_width(u"k15") != nullptr &&
        calc_width(u"k15")->unit == Length::Unit::Em &&
        near(calc_width(u"k15")->value, 1.0f) &&
        calc_width(u"k15")->extra_terms.size() == 2 &&
        calc_width(u"k15")->extra_terms[0].unit == Length::Unit::Px &&
        near(calc_width(u"k15")->extra_terms[0].value, 2.0f) &&
        calc_width(u"k15")->extra_terms[1].unit == Length::Unit::Percent &&
        near(calc_width(u"k15")->percent_value(), 50.0f));
  CHECK_EQ_U16(calc_width(u"k15")->to_string(), u"calc(1em + 2px + 50%)");
  CHECK(calc_width(u"k16") != nullptr && near(calc_width(u"k16")->value, 36.0f));
  // A third absolute unit is kept: all absolute terms collapse to px at
  // computed-value time (1em = 16px, 3vw = 24px at 800px).
  CHECK(calc_width(u"k17") != nullptr &&
        calc_width(u"k17")->unit == Length::Unit::Px &&
        near(calc_width(u"k17")->value, 42.0f) &&
        calc_width(u"k17")->extra_terms.empty());

  // Four components are kept, including a percentage.
  CHECK(calc_width(u"k18") != nullptr &&
        calc_width(u"k18")->unit == Length::Unit::Em &&
        calc_width(u"k18")->extra_terms.size() == 3 &&
        calc_width(u"k18")->extra_terms[0].unit == Length::Unit::Px &&
        calc_width(u"k18")->extra_terms[1].unit == Length::Unit::Vw &&
        calc_width(u"k18")->extra_terms[2].unit == Length::Unit::Percent);
  CHECK_EQ_U16(calc_width(u"k18")->to_string(),
               u"calc(1em + 2px + 3vw + 50%)");

  // 'mod' and '/' scale every entry of the left group by a numeric right
  // operand (SimplifyBinaryOp); group/group division and a zero divisor fail.
  // mod binds tighter than '+': (2em mod 3) is 2em, then 10px + 2em = 42px.
  CHECK(calc_width(u"k19") != nullptr &&
        calc_width(u"k19")->unit == Length::Unit::Px &&
        near(calc_width(u"k19")->value, 42.0f));
  CHECK(calc_width(u"k20") != nullptr &&
        calc_width(u"k20")->unit == Length::Unit::Px &&
        near(calc_width(u"k20")->value, 2.5f));
  CHECK(calc_width(u"k21") == nullptr ||
        calc_width(u"k21")->unit == Length::Unit::Auto);
  CHECK(calc_width(u"k22") == nullptr ||
        calc_width(u"k22")->unit == Length::Unit::Auto);
  // A number cannot merge with a percentage group (types 12/13 vs 9).
  CHECK(calc_width(u"k23") == nullptr ||
        calc_width(u"k23")->unit == Length::Unit::Auto);
  // AreCloseF (0x1803B3010): 5e-5 is close to zero, 1e-3 is not.
  CHECK(calc_width(u"k24") == nullptr ||
        calc_width(u"k24")->unit == Length::Unit::Auto);
  CHECK(calc_width(u"k25") != nullptr &&
        calc_width(u"k25")->unit == Length::Unit::Percent &&
        near(calc_width(u"k25")->value, 25.0f));
  CHECK(calc_width(u"k26") != nullptr &&
        calc_width(u"k26")->unit == Length::Unit::Px &&
        near(calc_width(u"k26")->value, 10000.0f));

  // Mixed-unit calc() resolves against the containing block in layout.
  auto calc_layout_doc = parse_html(
      u"<html><head><style>"
      u"#box { width: 300px; } #inner { width: calc(100% - 20px); }"
      u"#inner2 { width: calc(100% - 20px + 2em); }"
      u"</style></head><body>"
      u"<div id=box><div id=inner></div><div id=inner2></div></div></body></html>");
  StyleEngine cl_engine(ctx);
  cl_engine.add_stylesheet_text(
      calc_layout_doc->query_selector(u"style")->text_content());
  cl_engine.compute(calc_layout_doc.get());
  LayoutEngine cl_layout;
  LayoutResult cl_result =
      cl_layout.layout(calc_layout_doc.get(), cl_engine, Viewport{800, 600});
  CHECK(cl_result.root != nullptr);
  const LayoutBox* inner_box = nullptr;
  Node* inner_node = calc_layout_doc->get_element_by_id(u"inner");
  std::function<void(const LayoutBox*)> find_inner = [&](const LayoutBox* b) {
    if (b == nullptr || inner_box != nullptr) return;
    if (b->node == inner_node) {
      inner_box = b;
      return;
    }
    for (const auto& c : b->children) find_inner(c.get());
  };
  find_inner(cl_result.root.get());
  CHECK(inner_box != nullptr);
  CHECK(near(inner_box->content_box.w, 280.0f));
  // Three components resolve through the same sum: 300 - 20 + 2em (32) = 312.
  const LayoutBox* inner2_box = nullptr;
  Node* inner2_node = calc_layout_doc->get_element_by_id(u"inner2");
  std::function<void(const LayoutBox*)> find_inner2 = [&](const LayoutBox* b) {
    if (b == nullptr || inner2_box != nullptr) return;
    if (b->node == inner2_node) {
      inner2_box = b;
      return;
    }
    for (const auto& c : b->children) find_inner2(c.get());
  };
  find_inner2(cl_result.root.get());
  CHECK(inner2_box != nullptr);
  CHECK(near(inner2_box->content_box.w, 312.0f));

  // Shorthands, units, colors and font shorthand.
  auto doc3 = parse_html(
      u"<html><head><style>"
      u".a { font: italic bold 20px/1.5 Arial, sans-serif; margin: 1em 2em; "
      u"padding: 10px 5%; border: 2px solid #ff0000; }"
      u".b { color: rgb(255, 128, 0); background-color: rgba(0, 0, 255, 0.5); }"
      u".c { color: hsl(120, 100%, 50%); width: 50vw; height: 25vh; }"
      u".d { color: rebeccapurple; flex: 1 0 auto; }"
      u"</style></head><body>"
      u"<div class=a></div><div class=b></div><div class=c></div>"
      u"<div class=d></div></body></html>");
  StyleEngine engine3(ctx);
  engine3.add_stylesheet_text(doc3->query_selector(u"style")->text_content());
  engine3.compute(doc3.get());
  Node* a = doc3->query_selector(u".a");
  const ComputedStyle* as = engine3.style_for(a);
  CHECK(as != nullptr);
  CHECK(near(as->font_size, 20.0f));
  CHECK(as->font_weight == 700);
  CHECK(as->font_style == FontStyle::Italic);
  CHECK(near(as->line_height, 30.0f));
  CHECK(as->font_family == u"Arial, sans-serif");
  CHECK(near(as->margin[0].value, 20.0f) && near(as->margin[1].value, 40.0f));
  CHECK(near(as->padding[0].value, 10.0f));
  CHECK(as->padding[1].unit == Length::Unit::Percent &&
        near(as->padding[1].value, 5.0f));
  CHECK(as->border_style[0] == BorderStyle::Solid);
  CHECK(near(as->border_width[0].value, 2.0f));
  CHECK(near(as->border_color[0].r, 1.0f) &&
        near(as->border_color[0].g, 0.0f));
  const ComputedStyle* bs = engine3.style_for(doc3->query_selector(u".b"));
  CHECK(bs != nullptr && near(bs->color.r, 1.0f) &&
        near(bs->color.g, 128.0f / 255.0f) && near(bs->color.b, 0.0f));
  CHECK(near(bs->background_color.b, 1.0f) &&
        near(bs->background_color.a, 0.5f));
  const ComputedStyle* cs = engine3.style_for(doc3->query_selector(u".c"));
  CHECK(cs != nullptr && near(cs->color.g, 1.0f) && near(cs->color.r, 0.0f));
  // 50vw / 25vh resolve against the 800x600 viewport context.
  CHECK(cs->width.unit == Length::Unit::Px && near(cs->width.value, 400.0f));
  CHECK(cs->height.unit == Length::Unit::Px && near(cs->height.value, 150.0f));
  const ComputedStyle* dss = engine3.style_for(doc3->query_selector(u".d"));
  CHECK(dss != nullptr);
  CHECK(near(dss->color.r, 102.0f / 255.0f) &&
        near(dss->color.g, 51.0f / 255.0f) &&
        near(dss->color.b, 153.0f / 255.0f));
  CHECK(near(dss->flex_grow, 1.0f) && near(dss->flex_shrink, 0.0f) &&
        dss->flex_basis.is_auto());

  // Media query filtering and inheritance.
  auto doc4 = parse_html(
      u"<html><head><style>"
      u"body { color: red; font-size: 10px; }"
      u"@media (min-width: 600px) { body { color: blue; } }"
      u"</style></head><body><p>x</p></body></html>");
  StyleEngine wide(ctx);
  wide.add_stylesheet_text(doc4->query_selector(u"style")->text_content());
  wide.compute(doc4.get());
  const ComputedStyle* wb = wide.style_for(doc4->body_element());
  CHECK(wb != nullptr && near(wb->color.b, 1.0f));
  CHECK(near(wb->font_size, 10.0f));
  const ComputedStyle* wp = wide.style_for(doc4->query_selector(u"p"));
  CHECK(wp != nullptr && near(wp->font_size, 10.0f) &&
        near(wp->color.b, 1.0f));
  StyleContext narrow_ctx;
  narrow_ctx.viewport_width = 400;
  StyleEngine narrow(narrow_ctx);
  narrow.add_stylesheet_text(doc4->query_selector(u"style")->text_content());
  narrow.compute(doc4.get());
  const ComputedStyle* nb = narrow.style_for(doc4->body_element());
  CHECK(nb != nullptr && near(nb->color.r, 1.0f) && near(nb->color.b, 0.0f));

  // Background image longhands and shorthand.
  auto doc5 = parse_html(
      u"<html><head><style>"
      u"#a { background-image: url(\"a.png\"); background-repeat: no-repeat;"
      u"     background-position: right bottom; background-size: cover; }"
      u"#b { background: #123456 url(b.png) repeat-x left center / 50% 20px; }"
      u"#c { background: none; }"
      u"</style></head><body><div id=a></div><div id=b></div><div id=c></div>"
      u"</body></html>");
  StyleEngine bg_engine(ctx);
  bg_engine.add_stylesheet_text(doc5->query_selector(u"style")->text_content());
  bg_engine.compute(doc5.get());
  const ComputedStyle* abg = bg_engine.style_for(doc5->get_element_by_id(u"a"));
  CHECK(abg != nullptr);
  CHECK(abg->background_image_url == u"a.png");
  CHECK(!abg->background_repeat_x && !abg->background_repeat_y);
  CHECK(abg->background_position_x.unit == Length::Unit::Percent &&
        near(abg->background_position_x.value, 100.0f));
  CHECK(abg->background_position_y.unit == Length::Unit::Percent &&
        near(abg->background_position_y.value, 100.0f));
  CHECK(abg->background_size == BackgroundSize::Cover);
  const ComputedStyle* bbg = bg_engine.style_for(doc5->get_element_by_id(u"b"));
  CHECK(bbg != nullptr);
  CHECK(bbg->background_image_url == u"b.png");
  CHECK(bbg->background_repeat_x && !bbg->background_repeat_y);
  CHECK(near(bbg->background_color.r, 0x12 / 255.0f) &&
        near(bbg->background_color.g, 0x34 / 255.0f) &&
        near(bbg->background_color.b, 0x56 / 255.0f));
  CHECK(bbg->background_position_x.unit == Length::Unit::Percent &&
        near(bbg->background_position_x.value, 0.0f));
  CHECK(bbg->background_position_y.unit == Length::Unit::Percent &&
        near(bbg->background_position_y.value, 50.0f));
  CHECK(bbg->background_size == BackgroundSize::Explicit);
  CHECK(bbg->background_size_width.unit == Length::Unit::Percent &&
        near(bbg->background_size_width.value, 50.0f));
  CHECK(bbg->background_size_height.unit == Length::Unit::Px &&
        near(bbg->background_size_height.value, 20.0f));
  const ComputedStyle* cbg = bg_engine.style_for(doc5->get_element_by_id(u"c"));
  CHECK(cbg != nullptr);
  CHECK(cbg->background_image_url.empty());
  CHECK(cbg->background_repeat_x && cbg->background_repeat_y);
  CHECK(near(cbg->background_color.a, 0.0f));

  // Grid tracks: fr, fixed, percentage, auto, repeat() and gap.
  auto doc6 = parse_html(
      u"<html><head><style>"
      u"#g { display: grid; gap: 10px;"
      u"     grid-template-columns: 1fr 200px 25% auto;"
      u"     grid-template-rows: repeat(2, 50px) auto; grid-auto-rows: 7px; }"
      u"</style></head><body><div id=g></div></body></html>");
  StyleEngine grid_engine(ctx);
  grid_engine.add_stylesheet_text(doc6->query_selector(u"style")->text_content());
  grid_engine.compute(doc6.get());
  const ComputedStyle* gs = grid_engine.style_for(doc6->get_element_by_id(u"g"));
  CHECK(gs != nullptr && gs->display == Display::Grid);
  CHECK(gs->grid_template_columns.size() == 4);
  CHECK(gs->grid_template_columns[0].kind == GridTrack::Kind::Fr &&
        near(gs->grid_template_columns[0].fr, 1.0f));
  CHECK(gs->grid_template_columns[1].kind == GridTrack::Kind::Fixed &&
        gs->grid_template_columns[1].size.unit == Length::Unit::Px &&
        near(gs->grid_template_columns[1].size.value, 200.0f));
  CHECK(gs->grid_template_columns[2].kind == GridTrack::Kind::Fixed &&
        gs->grid_template_columns[2].size.is_percent() &&
        near(gs->grid_template_columns[2].size.value, 25.0f));
  CHECK(gs->grid_template_columns[3].kind == GridTrack::Kind::Auto);
  CHECK(gs->grid_template_rows.size() == 3);
  CHECK(gs->grid_template_rows[0].size.unit == Length::Unit::Px &&
        near(gs->grid_template_rows[0].size.value, 50.0f));
  CHECK(gs->grid_template_rows[2].kind == GridTrack::Kind::Auto);
  CHECK(gs->grid_auto_rows.unit == Length::Unit::Px &&
        near(gs->grid_auto_rows.value, 7.0f));
  CHECK(gs->gap.unit == Length::Unit::Px && near(gs->gap.value, 10.0f));

  // Explicit grid placement: lines, negative lines, spans and longhands.
  auto doc7 = parse_html(
      u"<html><head><style>"
      u"#p { display: grid; grid-column: 2 / span 3; grid-row: -1 / 3; }"
      u"#q { grid-column-start: 2; grid-column-end: 4; grid-row: span 2; }"
      u"</style></head><body><div id=p></div><div id=q></div></body></html>");
  StyleEngine place_engine(ctx);
  place_engine.add_stylesheet_text(doc7->query_selector(u"style")->text_content());
  place_engine.compute(doc7.get());
  const ComputedStyle* ps = place_engine.style_for(doc7->get_element_by_id(u"p"));
  CHECK(ps != nullptr);
  CHECK(ps->grid_column.start == 2 && ps->grid_column.span == 3);
  CHECK(ps->grid_row.start == -1 && ps->grid_row.end == 3);
  const ComputedStyle* qs = place_engine.style_for(doc7->get_element_by_id(u"q"));
  CHECK(qs != nullptr);
  CHECK(qs->grid_column.start == 2 && qs->grid_column.end == 4);
  CHECK(qs->grid_row.span == 2);

  // Named grid lines and template areas.
  auto doc8 = parse_html(
      u"<html><head><style>"
      u"#n { display: grid;"
      u"     grid-template-columns: [main-start] 1fr [content-start] 2fr [main-end];"
      u"     grid-template-rows: [top] 10px [bottom];"
      u"     grid-template-areas: \"head head\" \"side main\";"
      u"     grid-column: main-start / main-end;"
      u"     grid-row: top / bottom; }"
      u"#m { grid-area: main; }"
      u"</style></head><body><div id=n></div><div id=m></div></body></html>");
  StyleEngine named_engine(ctx);
  named_engine.add_stylesheet_text(doc8->query_selector(u"style")->text_content());
  named_engine.compute(doc8.get());
  const ComputedStyle* ns = named_engine.style_for(doc8->get_element_by_id(u"n"));
  CHECK(ns != nullptr);
  CHECK(ns->grid_template_columns.size() == 2);
  CHECK(ns->grid_column_line_names.size() == 3);
  CHECK(ns->grid_column_line_names[0].size() == 1 &&
        ns->grid_column_line_names[0][0] == u"main-start");
  CHECK(ns->grid_column_line_names[1].size() == 1 &&
        ns->grid_column_line_names[1][0] == u"content-start");
  CHECK(ns->grid_column_line_names[2].size() == 1 &&
        ns->grid_column_line_names[2][0] == u"main-end");
  CHECK(ns->grid_template_areas.size() == 2 &&
        ns->grid_template_areas[0].size() == 2);
  CHECK(ns->grid_template_areas[0][0] == u"head" &&
        ns->grid_template_areas[0][1] == u"head");
  CHECK(ns->grid_template_areas[1][0] == u"side" &&
        ns->grid_template_areas[1][1] == u"main");
  CHECK(ns->grid_column.start_name == u"main-start" &&
        ns->grid_column.end_name == u"main-end");
  CHECK(ns->grid_row.start_name == u"top" &&
        ns->grid_row.end_name == u"bottom");
  const ComputedStyle* ms = named_engine.style_for(doc8->get_element_by_id(u"m"));
  CHECK(ms != nullptr && ms->grid_area_name == u"main");

  // Font metrics sanity.
  CHECK(near(font_char_advance(u'A', 16.0f), 9.6f));
  CHECK(near(font_text_width(u"abcd", 16.0f), 38.4f));
  CHECK(near(font_ascent(16.0f), 12.8f));
  CHECK(font5x7_glyph(u'A')[1] != 0);
}

void test_system_font_rendering() {
  // The DLL's identity-transform branch rounds Y as floor(y + 0.5).
  CHECK(snap_text_baseline(12.49f) == 12.0f);
  CHECK(snap_text_baseline(12.5f) == 13.0f);
  CHECK(snap_text_baseline(-1.5f) == -1.0f);
  const FontSpec sans{u"DejaVu Sans, sans-serif", 24.0f, 400, false};
#ifdef EDGEHTML_HAVE_SYSTEM_FONTS
  const FontSpec mono{u"DejaVu Sans Mono, monospace", 24.0f, 400, false};
  CHECK(measure_text(u"WWW", sans).advance > measure_text(u"iii", sans).advance);
  CHECK(near(measure_text(u"WWW", mono).advance, measure_text(u"iii", mono).advance));
  CHECK(near(measure_text(u"A\u0301", sans).advance, measure_text(u"A", sans).advance));
  CHECK(measure_text(u"AV", sans).advance <
        measure_text(u"A", sans).advance + measure_text(u"V", sans).advance);
  const FontSpec italic{u"DejaVu Sans", 24.0f, 700, true};
  auto paint = [](const FontSpec& face) {
    Framebuffer fb(64, 64);
    fb.clear(0xffffffffu);
    fb.push_clip(2, 5, 24, 30);
    fb.draw_text(u"Éé", 1.25f, 30.4f, face, 0, 0, 0, 1);
    fb.pop_clip();
    return fb.pixels();
  };
  const auto normal = paint(sans);
  CHECK(paint(italic) != normal);
  CHECK(std::any_of(normal.begin(), normal.end(), [](std::uint32_t p) {
    return p != 0xffffffffu && p != 0xff000000u;
  }));
  bool outside_clip = false;
  for (int y = 0; y < 64; ++y) for (int x = 0; x < 64; ++x) {
    if (x < 2 || x >= 26 || y < 5 || y >= 35)
      outside_clip |= normal[y * 64 + x] != 0xffffffffu;
  }
  CHECK(!outside_clip);

  PageOptions options;
  options.viewport_width = 280;
  options.viewport_height = 100;
  const auto page = render_html_to_page(
      u"<style>body{font:24px 'DejaVu Sans',sans-serif} </style><a href='#'>AV</a>", options);
  std::function<const LineFragment*(const LayoutBox&)> find_text = [&](const LayoutBox& b) -> const LineFragment* {
    for (const auto& line : b.lines)
      for (const auto& fragment : line.fragments) if (fragment.text == u"AV") return &fragment;
    for (const auto& child : b.children) if (auto* fragment = find_text(*child)) return fragment;
    return nullptr;
  };
  const auto* fragment = page.layout_root ? find_text(*page.layout_root) : nullptr;
  CHECK(fragment && near(fragment->width, measure_text(u"AV", sans).advance));
#endif
  set_system_fonts_enabled_for_thread(false);
  CHECK(near(measure_text(u"iiii", sans).advance, font_text_width(u"iiii", 24)));
  CHECK(!rasterize_text(u"A", sans, [](const GlyphMask&) {}));
  set_system_fonts_enabled_for_thread(true);
}

void test_layout_engine() {
  auto doc = parse_html(
      u"<!doctype html><html><head><style>"
      u"body { margin: 0; }"
      u".a { width: 100px; height: 50px; padding: 5px; border: 2px solid #000; "
      u"margin: 10px; box-sizing: content-box; background: #ff0000; }"
      u".b { width: 50%; height: 20px; background: #00ff00; }"
      u".ib { display: inline-block; width: 40px; height: 20px; background: #0000ff; }"
      u"</style></head><body>"
      u"<div class=a></div><div class=b></div>"
      u"<div><span class=ib></span><span class=ib></span></div>"
      u"</body></html>");
  StyleContext sctx;
  sctx.viewport_width = 800;
  sctx.viewport_height = 600;
  StyleEngine engine(sctx);
  engine.add_stylesheet_text(doc->query_selector(u"style")->text_content());
  engine.compute(doc.get());
  LayoutEngine le;
  Viewport vp{800, 600};
  LayoutResult lr = le.layout(doc.get(), engine, vp);
  CHECK(lr.root != nullptr);
  CHECK(lr.root->border_box.w == 800.0f);
  std::function<const LayoutBox*(const LayoutBox*, const Node*)> find_box =
      [&](const LayoutBox* box, const Node* node) -> const LayoutBox* {
    if (box == nullptr) return nullptr;
    if (box->node == node) return box;
    for (const auto& c : box->children) {
      if (const LayoutBox* f = find_box(c.get(), node)) return f;
    }
    return nullptr;
  };
  Node* a = doc->query_selector(u".a");
  const LayoutBox* ab = find_box(lr.root.get(), a);
  CHECK(ab != nullptr);
  CHECK(near(ab->border_box.x, 10.0f) && near(ab->border_box.y, 10.0f));

  // ApplyQuirksBodyMinHeightSizing (0x1802E76D8): in quirks mode the body
  // content box fills the viewport minus its vertical margins.
  auto quirks_doc = parse_html(u"<body><p>x</p></body>");
  CHECK(quirks_doc->quirks_mode);
  StyleEngine qengine(sctx);
  qengine.compute(quirks_doc.get());
  LayoutEngine qle;
  Viewport qvp{800, 600, true};
  LayoutResult qlr = qle.layout(quirks_doc.get(), qengine, qvp);
  const LayoutBox* qbody =
      find_box(qlr.root.get(), quirks_doc->body_element());
  CHECK(qbody != nullptr);
  CHECK(near(qbody->content_box.h, 600.0f - 16.0f));
  Viewport svp{800, 600, false};
  LayoutResult slr = qle.layout(quirks_doc.get(), qengine, svp);
  const LayoutBox* sbody =
      find_box(slr.root.get(), quirks_doc->body_element());
  CHECK(sbody != nullptr && sbody->content_box.h < 100.0f);

  // content_height covers scrollable overflow from out-of-flow boxes.
  auto overflow_doc = parse_html(
      u"<div style='position:absolute;top:500px;height:400px'></div>");
  StyleEngine oengine(sctx);
  oengine.compute(overflow_doc.get());
  LayoutEngine ole;
  Viewport ovp{800, 600};
  LayoutResult olr = ole.layout(overflow_doc.get(), oengine, ovp);
  CHECK(olr.content_height >= 900.0f);
  CHECK(near(ab->border_box.w, 114.0f) && near(ab->border_box.h, 64.0f));
  CHECK(near(ab->content_box.x, 17.0f) && near(ab->content_box.y, 17.0f));
  CHECK(near(ab->content_box.w, 100.0f) && near(ab->content_box.h, 50.0f));
  CHECK(near(ab->border[0], 2.0f) && near(ab->padding[0], 5.0f) &&
        near(ab->margin[0], 10.0f));
  Node* b = doc->query_selector(u".b");
  const LayoutBox* bb = find_box(lr.root.get(), b);
  CHECK(bb != nullptr);
  CHECK(near(bb->border_box.x, 0.0f) && near(bb->border_box.y, 84.0f));
  CHECK(near(bb->border_box.w, 400.0f) && near(bb->border_box.h, 20.0f));
  auto ibs = doc->query_selector_all(u".ib");
  CHECK(ibs.size() == 2);
  const LayoutBox* ib0 = find_box(lr.root.get(), ibs[0]);
  const LayoutBox* ib1 = find_box(lr.root.get(), ibs[1]);
  CHECK(ib0 != nullptr && ib1 != nullptr);
  CHECK(near(ib0->border_box.x, 0.0f) && near(ib0->border_box.y, 104.0f));
  CHECK(near(ib0->border_box.w, 40.0f) && near(ib0->border_box.h, 20.0f));
  CHECK(near(ib1->border_box.x, 40.0f) && near(ib1->border_box.y, 104.0f));
  CHECK(!dump_layout(*lr.root).empty());

  // Text line wrapping and inline formatting.
  auto tdoc = parse_html(
      u"<html><head><style>body{margin:0;font-size:16px}"
      u".wrap{width:100px}</style></head><body>"
      u"<div class=wrap>hello world foo bar</div>"
      u"<p>plain <b>bold</b> <i>ital</i></p></body></html>");
  StyleEngine tengine(sctx);
  tengine.add_stylesheet_text(tdoc->query_selector(u"style")->text_content());
  tengine.compute(tdoc.get());
  LayoutResult tlr = le.layout(tdoc.get(), tengine, vp);
  const LayoutBox* wrap_box =
      find_box(tlr.root.get(), tdoc->query_selector(u".wrap"));
  CHECK(wrap_box != nullptr);
  CHECK(wrap_box->lines.size() >= 2);
  CHECK(!wrap_box->lines.empty() &&
        !wrap_box->lines[0].fragments.empty());
  if (!wrap_box->lines.empty() && !wrap_box->lines[0].fragments.empty()) {
    const LineFragment& f = wrap_box->lines[0].fragments[0];
    CHECK(f.kind == LineFragment::Kind::Text && f.text == u"hello");
    CHECK(f.width > 0.0f && f.baseline > f.y);
  }
  const LayoutBox* pbox =
      find_box(tlr.root.get(), tdoc->query_selector(u"p"));
  CHECK(pbox != nullptr && !pbox->lines.empty());
  bool saw_bold = false, saw_italic = false;
  for (const LineBox& line : pbox->lines) {
    for (const LineFragment& f : line.fragments) {
      if (f.kind != LineFragment::Kind::Text || f.style == nullptr) continue;
      if (f.text == u"bold" && f.style->is_bold()) saw_bold = true;
      if (f.text == u"ital" && f.style->is_italic()) saw_italic = true;
    }
  }
  CHECK(saw_bold && saw_italic);

  // Table layout.
  auto tabledoc = parse_html(
      u"<html><head><style>body{margin:0}"
      u"table{width:300px} td{padding:4px;border:1px solid #000}</style>"
      u"</head><body><table><tr><td>Alpha</td><td>Beta</td></tr>"
      u"<tr><td>Gamma</td><td>Delta</td></tr></table></body></html>");
  StyleEngine te2(sctx);
  te2.add_stylesheet_text(tabledoc->query_selector(u"style")->text_content());
  te2.compute(tabledoc.get());
  LayoutResult tlr2 = le.layout(tabledoc.get(), te2, vp);
  const LayoutBox* tbl =
      find_box(tlr2.root.get(), tabledoc->query_selector(u"table"));
  CHECK(tbl != nullptr && tbl->type == BoxType::Table);
  CHECK(near(tbl->border_box.w, 300.0f));
  auto cells = tabledoc->query_selector_all(u"td");
  CHECK(cells.size() == 4);
  const LayoutBox* c0 = find_box(tlr2.root.get(), cells[0]);
  const LayoutBox* c1 = find_box(tlr2.root.get(), cells[1]);
  const LayoutBox* c2 = find_box(tlr2.root.get(), cells[2]);
  CHECK(c0 != nullptr && c1 != nullptr && c2 != nullptr);
  CHECK(c0->border_box.w > 0.0f && c0->border_box.h > 0.0f);
  CHECK(c1->border_box.x >= c0->border_box.right() - 0.01f);
  CHECK(c2->border_box.y >= c0->border_box.bottom() - 0.01f);
  CHECK(near(c0->border_box.h, c1->border_box.h));

  // Flex row with gap and growth.
  auto flexdoc = parse_html(
      u"<html><head><style>body{margin:0}"
      u".f{display:flex;gap:10px;width:300px}"
      u".f .x{width:50px;height:20px}"
      u".f .g{flex:1;height:20px}</style></head><body>"
      u"<div class=f><div class=x></div><div class=g></div></div>"
      u"</body></html>");
  StyleEngine fe(sctx);
  fe.add_stylesheet_text(flexdoc->query_selector(u"style")->text_content());
  fe.compute(flexdoc.get());
  LayoutResult flr = le.layout(flexdoc.get(), fe, vp);
  const LayoutBox* fx = find_box(flr.root.get(), flexdoc->query_selector(u".x"));
  const LayoutBox* fg = find_box(flr.root.get(), flexdoc->query_selector(u".g"));
  CHECK(fx != nullptr && fg != nullptr);
  CHECK(near(fx->border_box.x, 0.0f) && near(fx->border_box.w, 50.0f));
  CHECK(near(fg->border_box.x, 60.0f) && near(fg->border_box.w, 240.0f));
  CHECK(near(fx->border_box.h, 20.0f) && near(fg->border_box.h, 20.0f));

  // Absolute positioning and relative offset.
  auto absdoc = parse_html(
      u"<html><head><style>body{margin:0}"
      u".rel{position:relative;width:200px;height:100px;left:5px;top:7px}"
      u".abs{position:absolute;right:0;bottom:0;width:20px;height:10px}"
      u"</style></head><body><div class=rel><div class=abs></div></div>"
      u"</body></html>");
  StyleEngine ae(sctx);
  ae.add_stylesheet_text(absdoc->query_selector(u"style")->text_content());
  ae.compute(absdoc.get());
  LayoutResult alr = le.layout(absdoc.get(), ae, vp);
  const LayoutBox* relb =
      find_box(alr.root.get(), absdoc->query_selector(u".rel"));
  const LayoutBox* absb =
      find_box(alr.root.get(), absdoc->query_selector(u".abs"));
  CHECK(relb != nullptr && absb != nullptr);
  CHECK(near(relb->border_box.x, 5.0f) && near(relb->border_box.y, 7.0f));
  // Containing block is the relative box's padding box (5,7 200x100).
  CHECK(near(absb->border_box.x, 5.0f + 200.0f - 20.0f));
  CHECK(near(absb->border_box.y, 7.0f + 100.0f - 10.0f));

  // Floats: left float occupies space before following block content.
  auto floatdoc = parse_html(
      u"<html><head><style>body{margin:0}"
      u".fl{float:left;width:120px;height:60px}"
      u".after{height:20px}</style></head><body>"
      u"<div class=fl></div><div class=after></div></body></html>");
  StyleEngine fle(sctx);
  fle.add_stylesheet_text(floatdoc->query_selector(u"style")->text_content());
  fle.compute(floatdoc.get());
  LayoutResult fllr = le.layout(floatdoc.get(), fle, vp);
  const LayoutBox* flb =
      find_box(fllr.root.get(), floatdoc->query_selector(u".fl"));
  const LayoutBox* afb =
      find_box(fllr.root.get(), floatdoc->query_selector(u".after"));
  CHECK(flb != nullptr && afb != nullptr);
  CHECK(near(flb->border_box.x, 0.0f) && near(flb->border_box.y, 0.0f));
  CHECK(near(afb->border_box.y, 60.0f));
}

void test_renderer_and_page() {
  PageOptions options;
  options.viewport_width = 100;
  options.viewport_height = 50;
  options.load_local_stylesheets = false;
  auto result = render_html_to_page(
      u"<html><head><style>body{margin:0;background:#ffffff}"
      u".box{width:50px;height:20px;background:#ff0000}"
      u".bd{width:20px;height:10px;border:2px solid #0000ff}</style></head>"
      u"<body><div class=box></div><div class=bd></div></body></html>",
      options);
  CHECK(result.width == 100 && result.height == 50);
  CHECK(result.pixels.size() == 5000);
  CHECK(result.pixels[10 * 100 + 10] == 0xFFFF0000u);
  CHECK(result.pixels[40 * 100 + 80] == 0xFFFFFFFFu);
  // Border box: red background not set; blue border at top-left of .bd.
  // .bd starts at y=20, x=0: border pixels at (0,20) and interior at (5,25).
  CHECK(result.pixels[20 * 100 + 0] == 0xFF0000FFu);
  CHECK(result.pixels[25 * 100 + 5] == 0xFFFFFFFFu);
  CHECK(result.pixels[32 * 100 + 0] == 0xFF0000FFu);

  // CSS Grid: fixed + flexible columns, gaps and an implicit second row.
  auto grid = render_html_to_page(
      u"<html><head><style>body{margin:0}"
      u"#g{display:grid;grid-template-columns:40px 1fr;gap:10px;width:90px}"
      u"#g div{height:10px}"
      u".r{background:#ff0000}.g{background:#00ff00}.b{background:#0000ff}"
      u"</style></head><body><div id=g>"
      u"<div class=r></div><div class=g></div><div class=b></div>"
      u"</div></body></html>",
      options);
  CHECK(grid.pixels[5 * 100 + 10] == 0xFFFF0000u);   // row 0, column 0
  CHECK(grid.pixels[5 * 100 + 55] == 0xFF00FF00u);   // row 0, column 1
  CHECK(grid.pixels[25 * 100 + 10] == 0xFF0000FFu);  // row 1, column 0
  CHECK(grid.pixels[5 * 100 + 45] == 0xFFFFFFFFu);   // column gap
  CHECK(grid.pixels[15 * 100 + 10] == 0xFFFFFFFFu);  // row gap

  // Explicit grid placement: line numbers, spans and occupied-cell skipping.
  auto placed = render_html_to_page(
      u"<html><head><style>body{margin:0}"
      u"#g{display:grid;grid-template-columns:20px 20px 20px;width:60px}"
      u"#g div{height:10px}"
      u".a{grid-column:2;background:#ff0000}"
      u".b{grid-column:span 2;background:#00ff00}"
      u".c{grid-row:1;grid-column:1;background:#0000ff}"
      u"</style></head><body><div id=g>"
      u"<div class=a></div><div class=b></div><div class=c></div>"
      u"</div></body></html>",
      options);
  CHECK(placed.pixels[5 * 100 + 25] == 0xFFFF0000u);   // .a at column 2
  CHECK(placed.pixels[15 * 100 + 5] == 0xFF00FF00u);   // .b spans columns 1-2 on row 2
  CHECK(placed.pixels[15 * 100 + 25] == 0xFF00FF00u);
  CHECK(placed.pixels[5 * 100 + 5] == 0xFF0000FFu);    // .c explicitly row 1, column 1
  CHECK(placed.pixels[5 * 100 + 45] == 0xFFFFFFFFu);   // untouched third column

  // Named template areas: each item fills its whole area rectangle.
  auto areas = render_html_to_page(
      u"<html><head><style>body{margin:0}"
      u"#g{display:grid;grid-template-columns:30px 30px;"
      u"grid-template-rows:10px 10px;grid-template-areas:\"head head\" \"side main\"}"
      u"#g div{height:10px}"
      u".h{grid-area:head;background:#ff0000}"
      u".s{grid-area:side;background:#00ff00}"
      u".m{grid-area:main;background:#0000ff}"
      u"</style></head><body><div id=g>"
      u"<div class=m></div><div class=h></div><div class=s></div>"
      u"</div></body></html>",
      options);
  CHECK(areas.pixels[5 * 100 + 5] == 0xFFFF0000u);    // head spans both columns
  CHECK(areas.pixels[5 * 100 + 35] == 0xFFFF0000u);
  CHECK(areas.pixels[15 * 100 + 5] == 0xFF00FF00u);   // side
  CHECK(areas.pixels[15 * 100 + 35] == 0xFF0000FFu);  // main

  // Named lines: grid-column: mid/right selects the second track.
  auto lines = render_html_to_page(
      u"<html><head><style>body{margin:0}"
      u"#g{display:grid;grid-template-columns:[left] 10px [mid] 20px [right];width:30px}"
      u"#g div{height:10px;background:#ff0000}"
      u".x{grid-column:mid/right}"
      u"</style></head><body><div id=g><div class=x></div></div></body></html>",
      options);
  CHECK(lines.pixels[5 * 100 + 15] == 0xFFFF0000u);
  CHECK(lines.pixels[5 * 100 + 5] == 0xFFFFFFFFu);

  // Canvas background propagation from body.
  auto bg = render_html_to_page(
      u"<html><head><style>body{margin:8px;background:#00ff00}"
      u"</style></head><body><p style=\"margin:0\">x</p></body></html>",
      options);
  CHECK(bg.pixels[0] == 0xFF00FF00u);
  CHECK(bg.pixels[49 * 100 + 99] == 0xFF00FF00u);

  // Text rasterization produces dark pixels on white.
  auto txt = render_html_to_page(
      u"<html><head><style>body{margin:4px;background:#ffffff;color:#000000}"
      u"</style></head><body>HELLO</body></html>",
      options);
  int dark = 0;
  for (std::uint32_t px : txt.pixels) {
    int r = static_cast<int>((px >> 16) & 0xFF);
    if (r < 128) ++dark;
  }
  CHECK(dark > 20);

  // Full-page height grows with content.
  PageOptions tall = options;
  tall.viewport_height = 40;
  tall.full_page = true;
  auto tall_result = render_html_to_page(
      u"<html><head><style>body{margin:0}"
      u"div{height:30px}</style></head><body>"
      u"<div></div><div></div><div></div></body></html>",
      tall);
  CHECK(tall_result.content_height >= 90.0f);
  CHECK(tall_result.height >= 90);
  CHECK(tall_result.pixels.size() ==
        static_cast<std::size_t>(tall_result.width) *
            static_cast<std::size_t>(tall_result.height));

  // PNG and PPM writers.
  std::vector<std::uint32_t> pixels = {0xFFFF0000u, 0xFF00FF00u,
                                       0xFF0000FFu, 0xFFFFFFFFu};
  CHECK(write_png("/tmp/edgehtml_test.png", 2, 2, pixels));
  {
    std::ifstream in("/tmp/edgehtml_test.png", std::ios::binary);
    CHECK(static_cast<bool>(in));
    std::string bytes((std::istreambuf_iterator<char>(in)),
                      std::istreambuf_iterator<char>());
    CHECK(bytes.size() > 40);
    const unsigned char sig[8] = {0x89, 0x50, 0x4E, 0x47,
                                  0x0D, 0x0A, 0x1A, 0x0A};
    bool sig_ok = bytes.size() >= 8;
    for (int i = 0; i < 8 && sig_ok; ++i)
      sig_ok = static_cast<unsigned char>(bytes[i]) == sig[i];
    CHECK(sig_ok);
    CHECK(bytes[12] == 'I' && bytes[13] == 'H' && bytes[14] == 'D' &&
          bytes[15] == 'R');
    // IHDR width/height big-endian at offsets 16..23.
    auto be32 = [&](std::size_t off) {
      return (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[off])) << 24) |
             (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[off + 1])) << 16) |
             (static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[off + 2])) << 8) |
             static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[off + 3]));
    };
    CHECK(be32(16) == 2 && be32(20) == 2);
    CHECK(bytes.find("IEND") != std::string::npos);
  }
  std::remove("/tmp/edgehtml_test.png");
  CHECK(write_ppm("/tmp/edgehtml_test.ppm", 2, 2, pixels));
  {
    std::ifstream in("/tmp/edgehtml_test.ppm", std::ios::binary);
    CHECK(static_cast<bool>(in));
    std::string header;
    std::getline(in, header);
    CHECK(header == "P6");
  }
  std::remove("/tmp/edgehtml_test.ppm");

  // Local stylesheet loading through <link rel=stylesheet>.
  {
    std::ofstream css("/tmp/edgehtml_link_test.css", std::ios::binary);
    css << "body { background: #0000ff; margin: 0; }\n";
    css.close();
    PageOptions linked = options;
    linked.load_local_stylesheets = true;
    linked.base_directory = "/tmp";
    auto link_result = render_html_to_page(
        u"<html><head><link rel=\"stylesheet\" href=\"edgehtml_link_test.css\">"
        u"</head><body>hi</body></html>",
        linked);
    CHECK(link_result.pixels[0] == 0xFF0000FFu);
    std::remove("/tmp/edgehtml_link_test.css");
  }
  {
    std::ofstream child("/tmp/edgehtml_import_child.css", std::ios::binary);
    child << "body { background: #0000ff; }\n";
    child.close();
    std::ofstream main("/tmp/edgehtml_import_main.css", std::ios::binary);
    main << "@import \"edgehtml_import_child.css\";\n"
            "body { margin: 0; }\n";
    main.close();
    PageOptions imported = options;
    imported.base_directory = "/tmp";
    imported.load_local_stylesheets = true;
    auto import_result = render_html_to_page(
        u"<html><head><link rel=\"stylesheet\" href=\"edgehtml_import_main.css\">"
        u"</head><body>hi</body></html>",
        imported);
    CHECK(!import_result.pixels.empty() && import_result.pixels[0] == 0xFF0000FFu);
    std::remove("/tmp/edgehtml_import_main.css");
    std::remove("/tmp/edgehtml_import_child.css");
  }
}

void test_page_resources() {
  const std::string ppm = "P3\n2 1\n255\n255 0 0  0 255 0\n";
  auto image = decode_image(ppm);
  CHECK(image.valid() && image.width == 2 && image.height == 1);
  CHECK(image.pixels == (std::vector<std::uint32_t>{0xFFFF0000u, 0xFF00FF00u}));
  CHECK(!decode_image("not an image").valid());
  CHECK(!decode_image("P6\n2 1\n255\n").valid());
  {
    const char* path = "edgehtml resource # test.ppm";
    std::ofstream file(path, std::ios::binary);
    file << ppm;
    file.close();
    CHECK(decode_image_file(path).valid());
    PageOptions local;
    local.viewport_width = local.viewport_height = 16;
    const auto markup = u"<img src='edgehtml%20resource%20%23%20test.ppm'>";
    auto loaded = render_html_to_page(markup, local);
    CHECK(std::count(loaded.pixels.begin(), loaded.pixels.end(), 0xFFFF0000u) == 1);
    local.load_images = false;
    auto disabled = render_html_to_page(markup, local);
    CHECK(std::count(disabled.pixels.begin(), disabled.pixels.end(), 0xFFFF0000u) == 0);
    std::remove(path);
  }
  // CSS background images: tiling, no-repeat, position, size and the
  // load_images switch.
  {
    const char* path = "edgehtml_bg_test.ppm";
    std::ofstream file(path, std::ios::binary);
    file << "P3\n2 1\n255\n255 0 0  0 255 0\n";
    file.close();
    PageOptions bg;
    bg.viewport_width = 8;
    bg.viewport_height = 4;
    auto render_bg = [&](const char* css) {
      return render_html_to_page(
          u"<html><head><style>body{margin:0}div{width:8px;height:4px;"
          u"background-color:#0000ff;" +
              utf8_to_utf16(css) + u"}</style></head><body><div></div></body></html>",
          bg);
    };
    auto repeated = render_bg("background-image:url(edgehtml_bg_test.ppm);");
    CHECK(repeated.width == 8 && repeated.height == 4);
    CHECK(repeated.pixels[0] == 0xFFFF0000u);
    CHECK(repeated.pixels[1] == 0xFF00FF00u);
    CHECK(repeated.pixels[2] == 0xFFFF0000u);
    CHECK(repeated.pixels[3] == 0xFF00FF00u);

    auto positioned = render_bg(
        "background-image:url(edgehtml_bg_test.ppm);background-repeat:no-repeat;"
        "background-position:right top;");
    CHECK(positioned.pixels[0] == 0xFF0000FFu);
    // 2x1 image anchored at the top-right corner.
    CHECK(positioned.pixels[0 * 8 + 6] == 0xFFFF0000u);
    CHECK(positioned.pixels[0 * 8 + 7] == 0xFF00FF00u);
    CHECK(positioned.pixels[1 * 8 + 6] == 0xFF0000FFu);

    auto covered = render_bg(
        "background-image:url(edgehtml_bg_test.ppm);background-repeat:no-repeat;"
        "background-size:cover;");
    // Cover stretches 2x1 to 8x4; last column samples the green half.
    CHECK(covered.pixels[0] == 0xFFFF0000u);
    CHECK(covered.pixels[3 * 8 + 7] == 0xFF00FF00u);

    auto explicit_size = render_bg(
        "background-image:url(edgehtml_bg_test.ppm);background-repeat:no-repeat;"
        "background-size:4px;");
    // Width 4px, height keeps the 2:1 aspect (2px), so row 3 is background.
    CHECK(explicit_size.pixels[0 * 8 + 3] == 0xFF00FF00u);
    CHECK(explicit_size.pixels[3 * 8 + 0] == 0xFF0000FFu);

    bg.load_images = false;
    auto disabled_bg = render_bg("background-image:url(edgehtml_bg_test.ppm);");
    CHECK(disabled_bg.pixels[0] == 0xFF0000FFu);
    std::remove(path);
  }
  auto gif = decode_image(base64_decode("R0lGODlhAQABAIAAAAAAAP///yH5BAEAAAAALAAAAAABAAEAAAIBRAA7"));
  CHECK(gif.valid() && gif.format == ImageFormat::Gif && gif.has_alpha);
  CHECK(gif.valid() && gif.pixels[0] == 0u);

  std::string bmp(58, '\0');
  bmp[0] = 'B'; bmp[1] = 'M'; bmp[2] = 58; bmp[10] = 54;
  bmp[14] = 40; bmp[18] = 1; bmp[22] = 1; bmp[26] = 1; bmp[28] = 24;
  bmp[56] = static_cast<char>(255);
  auto bitmap = decode_image(bmp);
  CHECK(bitmap.valid() && bitmap.pixels[0] == 0xFFFF0000u);
  CHECK(sniff_mime_from_data(bmp) == "image/bmp");

  CHECK(sniff_mime_from_data(std::string("RIFF\0\0\0\0WAVE", 12)) == "audio/wav");
  CHECK(sniff_mime_from_data(std::string(".snd")) == "audio/basic");
  std::string aiff = "FORM";
  aiff.append(4, '\0');
  aiff += "AIFF";
  CHECK(sniff_mime_from_data(aiff) == "audio/x-aiff");
  CHECK(sniff_mime_from_data(std::string("\x00\x00\x01\xB3", 4)) == "video/mpeg");
  CHECK(sniff_mime_from_data(std::string("\xCA\xFE\xBA\xBE", 4)) == "application/java");
  CHECK(sniff_mime_from_data(std::string("\x1F\x9D", 2)) == "application/x-compressed");
  CHECK(sniff_mime_from_data(std::string("\x1F\x8B", 2)) == "application/x-gzip-compressed");
  CHECK(sniff_mime_from_data(std::string("MThd")) == "audio/mid");

  std::string icon(70, '\0');
  icon[2] = 1; icon[4] = 1; icon[6] = 1; icon[7] = 1;
  icon[10] = 1; icon[12] = 32; icon[14] = 48; icon[18] = 22;
  icon[22] = 40; icon[26] = 1; icon[30] = 2; icon[34] = 1; icon[36] = 32;
  icon[64] = static_cast<char>(255); icon[65] = static_cast<char>(128);
  auto ico = decode_image(icon);
  CHECK(ico.valid() && ico.has_alpha && ico.pixels[0] == 0x80FF0000u);
  {
    std::string truecolor = icon;
    truecolor[54] = 1;  // biClrUsed must not shift a truecolor ICO pixel array.
    auto decoded = decode_image(truecolor);
    CHECK(decoded.valid() && !decoded.pixels.empty() &&
          decoded.pixels[0] == 0x80FF0000u);
  }
  icon[65] = 0; icon[66] = static_cast<char>(128);
  ico = decode_image(icon);
  CHECK(ico.valid() && ico.has_alpha && (ico.pixels[0] >> 24) == 0u);

  {
    constexpr std::uint32_t bytes_in_res = 1128;
    std::string repaired(22 + bytes_in_res, '\0');
    auto put16 = [&](std::size_t offset, std::uint16_t value) {
      repaired[offset] = static_cast<char>(value & 0xFFu);
      repaired[offset + 1] = static_cast<char>(value >> 8);
    };
    auto put32 = [&](std::size_t offset, std::uint32_t value) {
      for (int i = 0; i < 4; ++i)
        repaired[offset + i] = static_cast<char>((value >> (i * 8)) & 0xFFu);
    };
    repaired[2] = 1;
    put16(4, 1);
    repaired[6] = 16;
    repaired[7] = 16;
    put16(10, 1);
    put16(12, 32);
    put32(14, bytes_in_res);
    put32(18, 22);
    put32(22, 40);
    put32(26, 65536);
    put32(30, 32);
    put16(34, 1);
    put16(36, 0);
    for (int i = 0; i < 16 * 16; ++i) {
      repaired[62 + i * 4 + 2] = static_cast<char>(255);
      repaired[62 + i * 4 + 3] = static_cast<char>(255);
    }
    auto repaired_image = decode_image(repaired);
    CHECK(repaired_image.valid());
    CHECK(repaired_image.width == 16 && repaired_image.height == 16);
    CHECK(!repaired_image.pixels.empty() && repaired_image.pixels[0] == 0xFFFF0000u);
  }

#ifdef EDGEHTML_HAVE_LIBPNG
  const std::string rgba_png = base64_decode(
      "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGP4z8DQAAAEgQGALFXOsAAAAABJRU5ErkJggg==");
  auto png = decode_image(rgba_png);
  CHECK(png.valid() && png.has_alpha && png.width == 1 && png.height == 1);
  CHECK(png.valid() && png.pixels[0] == 0x80FF0000u);
  CHECK(!decode_image(rgba_png.substr(0, 44)).valid());
  auto alpha_page = render_html_to_page(
      u"<style>body{margin:0;background:#0000ff}</style><img src='data:image/png;base64," +
          utf8_to_utf16("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR4nGP4z8DQAAAEgQGALFXOsAAAAABJRU5ErkJggg==") + u"'>");
  CHECK(!alpha_page.pixels.empty() && alpha_page.pixels[0] == 0xFF80007Fu);
#endif

  CHECK(default_port_for_scheme("HTTPS") == 443);
  CHECK(fast_mime_file_extension("IMAGE/PNG; something") == ".png");
  CHECK(resolve_url("https://example.test/a/page?q", "../asset.png") ==
        "https://example.test/asset.png");
  CHECK(file_url_to_path(base_directory_to_file_url("relative # directory")).find(
        "/relative # directory/") != std::string::npos);
  CHECK(parse_data_uri("data:;base64,YQ==#anchor").data == "a");
  CHECK(!parse_data_uri("data:;base64,YQ==junk").valid);

  ResourceFetcher fetcher;
  NetRequestOptions limited;
  limited.max_bytes = 1;
  CHECK(!fetcher.fetch("data:,two", limited).ok);
  CHECK(!fetcher.fetch("file://other-host/ignored").ok);
  CHECK(!fetcher.fetch("ftp://example.test/ignored").ok);

  std::vector<std::string> requests;
  fetcher.set_transport([&](const std::string& url, const NetRequestOptions& opts,
                            NetResponse* out) {
    CHECK(!opts.allow_file);
    requests.push_back(url);
    out->ok = true;
    if (url == "https://example.test/entry") {
      out->final_url = "https://example.test/sub/page.html";
      out->content_type = "text/html; charset=utf-8";
      out->body = "<link rel=stylesheet href='page.css'><img src='pic.ppm'>"
                  "<img src='pic.ppm'><img src='file:///not-an-allowed-resource'>";
    } else if (url == "https://example.test/sub/page.css") {
      out->body = "body{margin:0;background:#0000ff} img{width:8px}";
    } else if (url == "https://example.test/sub/pic.ppm") {
      out->body = ppm;
    } else {
      out->ok = false;
    }
    return true;
  });
  PageOptions options;
  options.viewport_width = options.viewport_height = 32;
  auto offline = render_url_to_page("https://example.test/entry", fetcher, options);
  CHECK(offline.error.empty() && requests.size() == 1);
  options.allow_network = true;
  requests.clear();
  auto online = render_url_to_page("https://example.test/entry", fetcher, options);
  CHECK(online.error.empty() && requests.size() == 3);
  CHECK(std::find(online.pixels.begin(), online.pixels.end(), 0xFFFF0000u) != online.pixels.end());
  CHECK(std::find(online.pixels.begin(), online.pixels.end(), 0xFF00FF00u) != online.pixels.end());
  CHECK(std::find(online.pixels.begin(), online.pixels.end(), 0xFF0000FFu) != online.pixels.end());
  CHECK(online.layout_root && dump_layout(*online.layout_root).find(u"8.00x4.00") != u16string::npos);

  ResourceFetcher import_fetcher;
  std::vector<std::string> import_requests;
  import_fetcher.set_transport([&](const std::string& url,
                                   const NetRequestOptions&,
                                   NetResponse* out) {
    import_requests.push_back(url);
    out->ok = true;
    out->final_url = url;
    out->content_type = url == "https://example.test/root/entry"
                            ? "text/html"
                            : "text/css";
    if (url == "https://example.test/root/entry") {
      out->body = "<html><head><link rel=stylesheet href='css/main.css'></head>"
                  "<body>imported</body></html>";
    } else if (url == "https://example.test/root/css/main.css") {
      out->body = "@import \"nested/child.css\";"
                  "@import \"print.css\" print;"
                  "body { margin: 0; }";
    } else if (url == "https://example.test/root/css/nested/child.css") {
      out->body = "@import \"../main.css\";"
                  "body { background: #0000ff; }";
    } else {
      out->ok = false;
    }
    return true;
  });
  PageOptions import_options;
  import_options.viewport_width = import_options.viewport_height = 16;
  import_options.allow_network = true;
  import_options.load_images = false;
  auto imported = render_url_to_page("https://example.test/root/entry",
                                     import_fetcher, import_options);
  CHECK(imported.error.empty());
  CHECK(import_requests.size() == 3);
  CHECK(std::find(import_requests.begin(), import_requests.end(),
                  "https://example.test/root/css/print.css") ==
        import_requests.end());
  CHECK(!imported.pixels.empty() && imported.pixels[0] == 0xFF0000FFu);

  auto embedded = render_html_to_page(
      u"<style>body{margin:0}</style><img src='data:,P3%201%201%20255%20255%200%200'>",
      options);
  CHECK(std::find(embedded.pixels.begin(), embedded.pixels.end(), 0xFFFF0000u) != embedded.pixels.end());
}

bool click_text(BrowserTab& tab, const LayoutBox& box, u16string_view text) {
  for (const auto& line : box.lines) for (const auto& f : line.fragments) {
    if (f.text == text) return tab.click(f.x + f.width / 2, f.y + f.height / 2);
  }
  for (const auto& child : box.children) if (click_text(tab, *child, text)) return true;
  return false;
}

bool click_box(BrowserTab& tab, const LayoutBox& box, const Node& target) {
  if (box.node == &target && box.border_box.w > 0 && box.border_box.h > 0) {
    return tab.click(box.border_box.x + box.border_box.w / 2,
                     box.border_box.y + box.border_box.h / 2);
  }
  for (const auto& child : box.children) if (click_box(tab, *child, target)) return true;
  return false;
}

void test_form_submission() {
  CHECK(form_urlencode(u"hello world") == "hello+world");
  CHECK(form_urlencode(u"a+b&c=d*e~f") == "a%2Bb%26c%3Dd*e%7Ef");
  CHECK(form_urlencode(u"line1\nline2\r\nline3") == "line1%0D%0Aline2%0D%0Aline3");
  CHECK(form_urlencode(u"h\u00e9") == "h%C3%A9");

  HtmlParser parser;
  auto doc = parser.parse(
      u"<form id=f action='/submit' method=post>"
      u"<input name=a value=x>"
      u"<input type=hidden name=h value=1>"
      u"<input id=c type=checkbox name=c checked>"
      u"<input type=checkbox name=u>"
      u"<input type=radio name=r value=r1 checked>"
      u"<input type=radio name=r value=r2>"
      u"<textarea id=t name=t>line1\nline2</textarea>"
      u"<select id=s name=s><option value=o1>One</option><option value=o2 selected>Two</option></select>"
      u"<select name=m multiple><option selected>a</option><option selected value=b>B</option></select>"
      u"<select name=mn multiple><option>n1</option></select>"
      u"<input disabled name=dis value=no>"
      u"<fieldset disabled><legend><input name=legend value=yes></legend>"
      u"<input name=fs value=no></fieldset>"
      u"<button id=go type=submit name=go value=send>Send</button>"
      u"<input id=pic type=image name=pic>"
      u"<button type=reset name=reset value=no>Reset</button>"
      u"<input type=button name=btn value=no>"
      u"<input type=file name=upload>"
      u"</form>"
      u"<form id=g action='/search?old=1#frag' method=get>"
      u"<input name=q value='a b'><button id=gob>Go</button></form>"
      u"<form id=f2 action='/base' method=get><input name=x value=1>"
      u"<button id=ov type=submit formaction='/over?keep=0' formmethod=post name=s value=1>Over</button></form>"
      u"<form id=bad action='https://other.test/steal' method=post>"
      u"<input name=secret value=1><button id=badb>Bad</button></form>"
      u"<form id=multipart action='/upload' method=post enctype='multipart/form-data'>"
      u"<input name=x value=1><button>Multi</button></form>");
  const std::string document_url = "https://example.test/form/page";
  Node* form = doc->get_element_by_id(u"f");
  Node* go = doc->get_element_by_id(u"go");
  CHECK(form && go && is_submit_control(*go) && form_owner(*go, *doc) == form);
  CHECK(form_control_value(*doc->get_element_by_id(u"t")) == u"line1\nline2");
  CHECK(form_control_value(*doc->get_element_by_id(u"s")) == u"o2");
  CHECK(form_control_value(*doc->query_selector(u"select[name=mn]")).empty());
  CHECK(form_control_value(*doc->get_element_by_id(u"c")) == u"on");

  std::string error;
  auto post = build_form_submission(*doc, *form, go, document_url);
  CHECK(!post.valid && post.error.find("File uploads") != std::string::npos);
  // A file input with a name blocks submission until file selection exists.
  Node* upload = doc->query_selector(u"input[name=upload]");
  CHECK(upload != nullptr);
  CHECK(upload && upload->remove_attribute(u"name"));
  post = build_form_submission(*doc, *form, go, document_url);
  CHECK(post.valid);
  CHECK(post.method == "POST" && post.url == "https://example.test/submit");
  CHECK(post.body == "a=x&h=1&c=on&r=r1&t=line1%0D%0Aline2&s=o2&m=a&m=b"
                     "&legend=yes&go=send");
  CHECK(validate_form_submission(post, document_url, &error));
  auto without = build_form_submission(*doc, *form, nullptr, document_url);
  CHECK(without.valid && without.body == "a=x&h=1&c=on&r=r1&t=line1%0D%0Aline2&s=o2&m=a&m=b&legend=yes");
  auto image = build_form_submission(*doc, *form, doc->get_element_by_id(u"pic"), document_url, 7, 9);
  CHECK(image.valid && image.body.find("pic.x=7&pic.y=9") != std::string::npos);

  Node* get_form = doc->get_element_by_id(u"g");
  auto get = build_form_submission(*doc, *get_form, doc->get_element_by_id(u"gob"), document_url);
  CHECK(get.valid && get.method == "GET" && get.body.empty());
  CHECK(get.url == "https://example.test/search?q=a+b#frag");
  CHECK(validate_form_submission(get, document_url));

  Node* override_form = doc->get_element_by_id(u"f2");
  auto over = build_form_submission(*doc, *override_form, doc->get_element_by_id(u"ov"), document_url);
  CHECK(over.valid && over.method == "POST" && over.url == "https://example.test/over?keep=0" &&
        over.body == "x=1&s=1");

  Node* bad_form = doc->get_element_by_id(u"bad");
  auto bad = build_form_submission(*doc, *bad_form, doc->get_element_by_id(u"badb"), document_url);
  CHECK(bad.valid && !validate_form_submission(bad, document_url, &error) &&
        error.find("Cross-origin") != std::string::npos);
  Node* multipart = doc->get_element_by_id(u"multipart");
  auto multi = build_form_submission(*doc, *multipart, nullptr, document_url);
  CHECK(multi.valid && multi.method == "POST" &&
        multi.url == "https://example.test/upload");
  const std::string multipart_prefix = "multipart/form-data; boundary=";
  CHECK(multi.content_type.rfind(multipart_prefix, 0) == 0);
  const std::string boundary = multi.content_type.substr(multipart_prefix.size());
  CHECK(!boundary.empty());
  CHECK(multi.body.find("--" + boundary +
                        "\r\nContent-Disposition: form-data; name=\"x\"\r\n\r\n1\r\n") !=
        std::string::npos);
  const std::string closing = "--" + boundary + "--\r\n";
  CHECK(multi.body.size() >= closing.size() &&
        multi.body.compare(multi.body.size() - closing.size(), closing.size(),
                           closing) == 0);
  CHECK(validate_form_submission(multi, document_url));
  const std::string multipart_wire = sandbox_wire::encode_form_submission(multi);
  CHECK(!multipart_wire.empty());
  FormSubmission multipart_decoded;
  CHECK(sandbox_wire::decode_form_submission(multipart_wire, multipart_decoded));
  CHECK(multipart_decoded.content_type == multi.content_type &&
        multipart_decoded.body == multi.body);
  {
    // Full isolated-helper chain for a multipart form on a loopback origin.
    auto loop_doc = parser.parse(
        u"<form id=f action=/sub/form-multipart method=post enctype=multipart/form-data>"
        u"<input name=m value=1><button id=mb>Go</button></form>");
    const std::string loop_url = "http://127.0.0.1:8080/sub/form-start";
    auto loop_sub = build_form_submission(
        *loop_doc, *loop_doc->get_element_by_id(u"f"),
        loop_doc->get_element_by_id(u"mb"), loop_url);
    CHECK(loop_sub.valid);
    CHECK(validate_form_submission(loop_sub, loop_url, &error));
    const std::string packet = sandbox_wire::encode_form_submission(loop_sub);
    CHECK(!packet.empty());
    FormSubmission round_trip;
    CHECK(sandbox_wire::decode_form_submission(packet, round_trip));
    CHECK(validate_form_submission(round_trip, loop_url, &error));
  }
  multipart->set_attribute(u"enctype", u"text/plain");
  auto plain = build_form_submission(*doc, *multipart, nullptr, document_url);
  CHECK(plain.valid && plain.content_type == "text/plain" &&
        plain.body == "x=1\r\n");
  CHECK(validate_form_submission(plain, document_url));
  // GET always serializes URL-encoded entries, whatever the enctype.
  multipart->set_attribute(u"method", u"get");
  auto multi_get = build_form_submission(*doc, *multipart, nullptr, document_url);
  CHECK(multi_get.valid &&
        multi_get.url == "https://example.test/upload?x=1" &&
        multi_get.content_type == "application/x-www-form-urlencoded");
  multipart->set_attribute(u"method", u"dialog");
  multipart->set_attribute(u"enctype", u"application/x-www-form-urlencoded");
  CHECK(!build_form_submission(*doc, *multipart, nullptr, document_url).valid);

  FormSubmission invalid = post;
  invalid.content_type = "application/json";
  CHECK(!validate_form_submission(invalid, document_url, &error));
  invalid = multi;
  invalid.content_type = "multipart/form-data; boundary=wrong";
  CHECK(!validate_form_submission(invalid, document_url, &error));
  invalid = plain;
  invalid.content_type = "text/plain\r\nX-Evil: 1";
  CHECK(!validate_form_submission(invalid, document_url, &error));
  invalid = post;
  invalid.url = "https://user@example.test/submit";
  CHECK(!validate_form_submission(invalid, document_url, &error));
  invalid = post;
  invalid.body = "a=%ZZ";
  CHECK(!validate_form_submission(invalid, document_url, &error));
  invalid = post;
  invalid.body = std::string(kFormBodyMax + 1, 'a');
  CHECK(!validate_form_submission(invalid, document_url, &error));
  invalid = post;
  invalid.body.clear();
  for (std::size_t i = 0; i <= kFormFieldMax; ++i)
    invalid.body += (i ? "&a=" : "a=");
  CHECK(!validate_form_submission(invalid, document_url, &error));
  CHECK(!valid_form_urlencoded("a=%2"));

  FormSubmission local;
  local.valid = true;
  local.method = "GET";
  local.url = "file:///tmp/page.html?q=1";
  local.content_type = "application/x-www-form-urlencoded";
  CHECK(validate_form_submission(local, "file:///tmp/page.html"));
  local.url = "file:///tmp/other.html";
  CHECK(!validate_form_submission(local, "file:///tmp/page.html"));
  local.url = "file:///tmp/page.html";
  local.method = "POST";
  CHECK(!validate_form_submission(local, "file:///tmp/page.html"));
  local.method = "GET";
  CHECK(!validate_form_submission(local, "file://remote.test/tmp/page.html"));

  // Native same-origin GET and POST form navigation through BrowserTab.
  struct SeenRequest {
    std::string url, method, body, content_type;
  };
  std::vector<SeenRequest> seen;
  BrowserTab tab;
  tab.resize(420, 320);
  const auto transport = [&](const std::string& url, const NetRequestOptions& options,
                             NetResponse* out) {
    std::string content_type;
    for (const auto& h : options.headers)
      if (h.name == "Content-Type") content_type = h.value;
    seen.push_back({url, options.method, options.body, content_type});
    out->ok = true;
    out->final_url = url;
    out->content_type = "text/html; charset=utf-8";
    if (url == "https://example.test/form") {
      out->body =
          "<title>Form page</title>"
          "<form action='/result' method='get'><input name=q value='hello world'>"
          "<input type=checkbox name=c checked><button id=get type=submit>GoGet</button></form>"
          "<form action='/post' method='post'><textarea name=t>x&amp;y</textarea>"
          "<input name=n value=one><button id=post name=b value=go>GoPost</button></form>"
          "<form action='https://other.test/steal' method='post'><button id=bad>Bad</button></form>"
          "<form action='/post' method='post' enctype='multipart/form-data'>"
          "<button id=multi>Multi</button></form>";
    } else if (url.rfind("https://example.test/result?", 0) == 0) {
      out->body = "<title>GET result</title><p id=done>Got</p>";
    } else if (url == "https://example.test/post" && options.method == "POST") {
      out->body = "<title>POST result</title><p id=done>Posted</p>";
    } else {
      out->body = "<title>Unexpected</title>";
    }
    return true;
  };
  tab.fetcher().set_transport(transport);
  CHECK(tab.navigate("https://example.test/form"));
  auto* get_button = tab.document()->get_element_by_id(u"get");
  CHECK(get_button && tab.frame().layout_root && click_box(tab, *tab.frame().layout_root, *get_button));
  CHECK(seen.size() == 2 && seen.back().method == "GET" && seen.back().body.empty());
  CHECK(seen.back().url == "https://example.test/result?q=hello+world&c=on");
  CHECK(tab.url() == "https://example.test/result?q=hello+world&c=on" && tab.title() == "GET result");
  CHECK(tab.can_back());
  CHECK(tab.back() && tab.title() == "Form page");
  auto* post_button = tab.document()->get_element_by_id(u"post");
  CHECK(post_button && tab.frame().layout_root && click_box(tab, *tab.frame().layout_root, *post_button));
  CHECK(seen.size() == 4 && seen.back().method == "POST");
  CHECK(seen.back().url == "https://example.test/post");
  CHECK(seen.back().body == "t=x%26y&n=one&b=go");
  CHECK(seen.back().content_type == "application/x-www-form-urlencoded");
  CHECK(tab.url() == "https://example.test/post" && tab.title() == "POST result");
  CHECK(tab.back() && tab.title() == "Form page");
  // form-action CSP blocks the submission before any navigation
  // (CFormElement::DoSubmit 0x1801AB474).
  {
    ContentSecurityPolicy form_csp("https://example.test/form",
                                   "form-action 'none'");
    BrowserOptions csp_options;
    csp_options.csp = &form_csp;
    BrowserTab csp_tab(csp_options);
    csp_tab.resize(420, 320);
    csp_tab.fetcher().set_transport(transport);
    CHECK(csp_tab.navigate("https://example.test/form"));
    auto* csp_get = csp_tab.document()->get_element_by_id(u"get");
    const std::string before_url = csp_tab.url();
    const std::size_t before_seen = seen.size();
    CHECK(csp_get && csp_tab.frame().layout_root &&
          click_box(csp_tab, *csp_tab.frame().layout_root, *csp_get));
    CHECK(csp_tab.url() == before_url);
    CHECK(seen.size() == before_seen);
    CHECK(csp_tab.error() == "Blocked by Content Security Policy: form-action");
  }
  const auto requests_before_bad = seen.size();
  auto* bad_button = tab.document()->get_element_by_id(u"bad");
  CHECK(bad_button && tab.frame().layout_root && click_box(tab, *tab.frame().layout_root, *bad_button));
  CHECK(seen.size() == requests_before_bad && tab.url() == "https://example.test/form");
  CHECK(tab.error().find("Cross-origin") != std::string::npos);
  auto* multi_button = tab.document()->get_element_by_id(u"multi");
  CHECK(multi_button && tab.frame().layout_root && click_box(tab, *tab.frame().layout_root, *multi_button));
  CHECK(seen.size() == requests_before_bad + 1);
  CHECK(seen.back().method == "POST" &&
        seen.back().content_type.rfind("multipart/form-data; boundary=", 0) == 0);
  CHECK(!seen.back().body.empty() && seen.back().body.rfind("--", 0) == 0);

#ifdef EDGEHTML_HAVE_CHAKRA
  auto script_doc = parser.parse(
      u"<form id=f><input id=i name=i value=old><input id=c type=checkbox name=c>"
      u"<select id=s name=s><option value=a>A</option><option value=b>B</option></select>"
      u"<textarea id=t name=t>old</textarea></form>"
      u"<script>"
      u"document.getElementById('i').value='new';"
      u"document.getElementById('c').checked=true;"
      u"document.getElementById('s').value='b';"
      u"document.getElementById('t').value='next';"
      u"document.title=document.getElementById('c').form.id;"
      u"</script>");
  PageScript script_host(*script_doc);
  script_host.run_inline_scripts();
  CHECK(script_host.last_error().empty());
  CHECK(form_control_value(*script_doc->get_element_by_id(u"i")) == u"new");
  CHECK(form_control_value(*script_doc->get_element_by_id(u"c")) == u"on");
  CHECK(script_doc->get_element_by_id(u"c")->has_attribute(u"checked"));
  CHECK(form_control_value(*script_doc->get_element_by_id(u"s")) == u"b");
  CHECK(form_control_value(*script_doc->get_element_by_id(u"t")) == u"next");
  auto* script_form = script_doc->get_element_by_id(u"f");
  auto script_submit = build_form_submission(*script_doc, *script_form, nullptr,
                                             "https://example.test/form");
  CHECK(script_submit.valid &&
        script_submit.url == "https://example.test/form?i=new&c=on&s=b&t=next");
#endif
  // CFormElement::DoSubmit (0x1801AB474): submit validates the controls
  // unless novalidate / formnovalidate.
  auto val_doc = parser.parse(
      u"<form id=f1><input id=a1 required><input id=a2 value=x></form>"
      u"<form id=f2 novalidate><input id=b1 required></form>"
      u"<form id=f3><input id=c1 required><button id=c2 formnovalidate>go</button></form>"
      u"<form id=f4><input id=d1 required disabled></form>"
      u"<form id=f5><input id=e1 required value=y></form>");
  Node* vf1 = val_doc->get_element_by_id(u"f1");
  Node* vf2 = val_doc->get_element_by_id(u"f2");
  Node* vf3 = val_doc->get_element_by_id(u"f3");
  Node* vf4 = val_doc->get_element_by_id(u"f4");
  Node* vf5 = val_doc->get_element_by_id(u"f5");
  CHECK(!form_validation_passes(*val_doc, *vf1, val_doc->get_element_by_id(u"a2")));
  CHECK(form_validation_passes(*val_doc, *vf1, nullptr));
  CHECK(form_validation_passes(*val_doc, *vf2, val_doc->get_element_by_id(u"b1")));
  CHECK(form_validation_passes(*val_doc, *vf3, val_doc->get_element_by_id(u"c2")));
  CHECK(form_validation_passes(*val_doc, *vf4, val_doc->get_element_by_id(u"d1")));
  CHECK(form_validation_passes(*val_doc, *vf5, val_doc->get_element_by_id(u"e1")));
#ifdef EDGEHTML_HAVE_CHAKRA
  // CElement::Fire_onsubmit: a canceled submit event stops submission.
  {
    auto sub_doc = parser.parse(
        u"<form id=sf onsubmit='return false'><input name=a value=1></form>"
        u"<form id=sf2 onsubmit='return true'><input name=b value=2></form>"
        u"<form id=sf3><input name=c value=3></form>"
        u"<script>document.getElementById('sf3').addEventListener('submit',"
        u" function (e) { e.preventDefault(); });</script>");
    PageScript sub_host(*sub_doc);
    sub_host.run_inline_scripts();
    CHECK(sub_host.last_error().empty());
    CHECK(sub_host.dispatch_submit(*sub_doc->get_element_by_id(u"sf")));
    CHECK(!sub_host.dispatch_submit(*sub_doc->get_element_by_id(u"sf2")));
    CHECK(sub_host.dispatch_submit(*sub_doc->get_element_by_id(u"sf3")));
  }
#endif
}

void test_cookie_session() {
  CookieJar jar;
  CHECK(jar.size() == 0);
  CHECK(jar.cookie_header("https://example.test/").empty());

  // document.cookie: HttpOnly cookies are hidden and cannot be created or
  // overwritten from script; path/domain/secure scoping matches the jar.
  {
    CookieJar script_jar;
    script_jar.store("https://example.test/app/page", "srv=1; Path=/; HttpOnly");
    script_jar.set_script_cookie("https://example.test/app/page", "js=2; Path=/app");
    CHECK(script_jar.script_cookie_header("https://example.test/app/page") == "js=2");
    CHECK(script_jar.cookie_header("https://example.test/app/page") == "js=2; srv=1");
    CHECK(script_jar.script_cookie_header("https://example.test/other").empty());
    script_jar.set_script_cookie("https://example.test/app/page",
                                 "srv=evil; Path=/; HttpOnly");
    CHECK(script_jar.cookie_header("https://example.test/").find("srv=1") !=
          std::string::npos);
    script_jar.set_script_cookie("https://example.test/app/page",
                                 "x=1; Domain=other.test");
    CHECK(script_jar.script_cookie_header("https://example.test/app/page").find("x=1") ==
          std::string::npos);
    script_jar.set_script_cookie("https://example.test/app/page",
                                 "sec=1; Secure; Path=/");
    CHECK(script_jar.script_cookie_header("https://example.test/app/page").find("sec=1") !=
          std::string::npos);
    CHECK(script_jar.script_cookie_header("http://example.test/app/page").find("sec=1") ==
          std::string::npos);
    script_jar.set_script_cookie("file:///tmp/page.html", "file=1");
    CHECK(script_jar.script_cookie_header("file:///tmp/page.html").empty());
  }

  jar.store("https://example.test/a/b/page",
            "session=abc; Path=/; HttpOnly; Secure");
  CHECK(jar.size() == 1);
  CHECK(jar.cookie_header("https://example.test/") == "session=abc");
  CHECK(jar.cookie_header("http://example.test/").empty());
  CHECK(jar.cookie_header("https://sub.example.test/").empty());
  CHECK(jar.cookie_header("https://other.test/").empty());

  jar.clear();
  jar.store("https://example.test/a/b/page", "p=1");
  CHECK(jar.cookie_header("https://example.test/a/b/c") == "p=1");
  CHECK(jar.cookie_header("https://example.test/a/b") == "p=1");
  CHECK(jar.cookie_header("https://example.test/a/bc").empty());
  CHECK(jar.cookie_header("https://example.test/a").empty());

  jar.clear();
  jar.store("https://www.example.test/", "dom=2; Domain=.example.test; Path=/");
  CHECK(jar.cookie_header("https://api.example.test/x") == "dom=2");
  CHECK(jar.cookie_header("https://example.test/x") == "dom=2");
  CHECK(jar.cookie_header("https://badexample.test/x").empty());
  CHECK(jar.cookie_header("https://example.test.evil/x").empty());
  const auto domain_rejections = jar.size();
  jar.store("https://example.test/", "bad=1; Domain=other.test; Path=/");
  jar.store("https://example.test/", "tld=1; Domain=test; Path=/");
  jar.store("https://127.0.0.1/", "ipbad=1; Domain=0.1; Path=/");
  CHECK(jar.size() == domain_rejections);
  jar.store("http://127.0.0.1:8080/a", "ip=ok; HttpOnly");
  CHECK(jar.cookie_header("http://127.0.0.1:9000/a/b") == "ip=ok");
  CHECK(jar.cookie_header("http://127.0.0.2/a").empty());

  jar.clear();
  jar.store("https://example.test/x/y/z", "a=1; Path=/");
  jar.store("https://example.test/x/y/z", "b=2; Path=/x");
  jar.store("https://example.test/x/y/z", "c=3; Path=/x/y");
  CHECK(jar.cookie_header("https://example.test/x/y/w") == "c=3; b=2; a=1");
  jar.store("https://example.test/x/y/z", "a=9; Path=/");
  CHECK(jar.cookie_header("https://example.test/x/y/w") == "c=3; b=2; a=9");
  jar.store("https://example.test/x/y/z", "b=3; Path=/x");
  CHECK(jar.cookie_header("https://example.test/x/y/w") == "c=3; b=3; a=9");

  jar.clear();
  jar.store("https://example.test/", "x=1; Path=/");
  jar.store("https://example.test/", "x=; Path=/; Max-Age=0");
  CHECK(jar.size() == 0);
  jar.store("https://example.test/", "y=1; Path=/");
  jar.store("https://example.test/",
            "y=; Path=/; Expires=Thu, 01 Jan 1970 00:00:00 GMT");
  CHECK(jar.size() == 0);
  jar.store("https://example.test/",
            "z=1; Path=/; Expires=Wed, 21 Oct 2099 07:28:00 GMT");
  CHECK(jar.cookie_header("https://example.test/") == "z=1");
  jar.store("https://example.test/",
            "z=2; Path=/; Max-Age=0; Expires=Wed, 21 Oct 2099 07:28:00 GMT");
  CHECK(jar.size() == 0);
  jar.store("https://example.test/", "m=1; Path=/; Max-Age=bogus");
  CHECK(jar.cookie_header("https://example.test/") == "m=1");
  jar.store("https://example.test/",
            "far=1; Path=/; Expires=Fri, 31 Dec 9999 23:59:59 GMT");
  CHECK(jar.cookie_header("https://example.test/").find("far=1") !=
        std::string::npos);
  jar.store("https://example.test/", "neg=1; Path=/; Max-Age=-1");
  CHECK(jar.cookie_header("https://example.test/").find("neg=") ==
        std::string::npos);
  jar.store("https://example.test/", "empty=; Path=/");
  CHECK(jar.cookie_header("https://example.test/").find("empty=") !=
        std::string::npos);

  jar.clear();
  jar.store("https://example.test/dir/page",
            "k=v; pAtH=relative; SeCuRe");
  CHECK(jar.cookie_header("https://example.test/dir/x") == "k=v");
  CHECK(jar.cookie_header("https://example.test/other").empty());
  CHECK(jar.cookie_header("http://example.test/dir/x").empty());

  jar.clear();
  std::string ctrl = "ctrl=1";
  ctrl.push_back('\x7f');
  std::string utf = "utf=caf";
  utf.push_back(static_cast<char>(0xc3));
  utf.push_back(static_cast<char>(0xa9));
  jar.store("https://example.test/", "bad=1\r\nInjected: yes");
  jar.store("https://example.test/", "bad name=1");
  jar.store("https://example.test/", "=value");
  jar.store("https://example.test/", "novalue");
  jar.store("https://example.test/", ctrl);
  jar.store("https://example.test/", utf);
  jar.store("https://example.test/",
            std::string("big=") + std::string(5000, 'a'));
  jar.store("file:///tmp/x", "file=1");
  jar.store("https://user@example.test/", "cred=1");
  CHECK(jar.size() == 0);
  CHECK(jar.cookie_header("https://example.test/").empty());

  jar.clear();
  for (int i = 0; i < 300; ++i) {
    jar.store("https://example.test/",
              "c" + std::to_string(i) + "=v; Path=/");
  }
  CHECK(jar.size() == CookieJar::kMaxCookies);
  const std::string capped_header = jar.cookie_header("https://example.test/");
  CHECK(capped_header.find("c0=") == std::string::npos);
  CHECK(capped_header.find("c299=v") != std::string::npos);
  CHECK(capped_header.size() <= CookieJar::kMaxHeaderBytes);
  CHECK(jar.total_bytes() <= CookieJar::kMaxTotalBytes);

  jar.clear();
  const std::string large(3900, 'a');
  for (int i = 0; i < 20; ++i) {
    jar.store("https://example.test/",
              "l" + std::to_string(i) + "=" + large + "; Path=/");
  }
  CHECK(jar.size() < 20);
  CHECK(jar.total_bytes() <= CookieJar::kMaxTotalBytes);
  CHECK(jar.cookie_header("https://example.test/").size() <=
        CookieJar::kMaxHeaderBytes);
  jar.store("https://example.test/new", "fresh=1; Path=/new");
  CHECK(jar.size() <= CookieJar::kMaxCookies);
  const auto fresh_header = jar.cookie_header("https://example.test/new/x");
  CHECK(fresh_header == "fresh=1" || fresh_header.rfind("fresh=1; ", 0) == 0);
  CHECK(jar.total_bytes() <= CookieJar::kMaxTotalBytes);

  ResourceFetcher fetcher;
  std::vector<std::string> sent_cookies;
  fetcher.set_transport([&](const std::string& url, const NetRequestOptions& options,
                            NetResponse* out) {
    std::string cookie;
    for (const auto& h : options.headers)
      if (h.name == "Cookie") cookie = h.value;
    sent_cookies.push_back(cookie);
    out->ok = true;
    out->final_url = url;
    out->content_type = "text/html; charset=utf-8";
    if (url == "https://example.test/login") {
      out->headers.push_back({"Set-Cookie", "sid=abc; Path=/; HttpOnly"});
      out->headers.push_back({"Set-Cookie", "sec=no; Path=/; Secure"});
      out->headers.push_back({"Set-Cookie", "bad=1; Domain=evil.test; Path=/"});
      out->body = "login";
    } else if (url == "https://example.test/set") {
      out->headers.push_back({"Set-Cookie", "cred=1; Path=/"});
      out->body = "set";
    } else {
      out->body = url;
    }
    return true;
  });
  auto response = fetcher.fetch("https://example.test/login");
  CHECK(response.ok && response.body == "login");
  CHECK(fetcher.cookies().size() == 2);
  CHECK(sent_cookies.size() == 1 && sent_cookies.back().empty());
  response = fetcher.fetch("https://example.test/page");
  CHECK(response.ok && sent_cookies.back() == "sid=abc; sec=no");
  response = fetcher.fetch("http://example.test/page");
  CHECK(response.ok && sent_cookies.back() == "sid=abc");
  response = fetcher.fetch("https://other.test/");
  CHECK(response.ok && sent_cookies.back().empty());
  NetRequestOptions explicit_cookie;
  explicit_cookie.headers.push_back({"Cookie", "manual=1"});
  response = fetcher.fetch("https://example.test/page", explicit_cookie);
  CHECK(response.ok && sent_cookies.back() == "manual=1; sid=abc; sec=no");
  NetRequestOptions credentialless;
  credentialless.allow_cookies = false;
  credentialless.headers.push_back({"Cookie", "manual=1"});
  response = fetcher.fetch("https://example.test/page", credentialless);
  CHECK(response.ok && sent_cookies.back().empty());
  response = fetcher.fetch("https://example.test/set", credentialless);
  CHECK(response.ok && fetcher.cookies().size() == 2);
  CHECK(fetcher.cookies().cookie_header("https://example.test/").find("cred=") ==
        std::string::npos);

  auto shared = std::make_shared<CookieJar>();
  shared->store("https://example.test/", "shared=1; Path=/");
  BrowserOptions options;
  options.cookie_jar = shared;
  BrowserTab tab(options);
  CHECK(tab.fetcher().cookie_jar() == shared);
  CHECK(shared->cookie_header("https://example.test/") == "shared=1");
  BrowserTab private_tab;
  CHECK(private_tab.fetcher().cookie_jar() != nullptr);
  CHECK(private_tab.fetcher().cookie_jar() != shared);
}

void test_resource_cache() {
  ResourceFetcher fetcher;
  int requests = 0;
  bool saw_conditional = false;
  fetcher.set_transport([&](const std::string& url, const NetRequestOptions& options,
                            NetResponse* out) {
    ++requests;
    out->final_url = url;
    out->content_type = "text/plain";
    std::string etag;
    for (const auto& header : options.headers)
      if (header.name == "If-None-Match") etag = header.value;
    out->headers = {{"Cache-Control", "max-age=60"}, {"ETag", "\"v1\""}};
    if (!etag.empty()) {
      saw_conditional = true;
      out->status_code = 304;
      return true;
    }
    out->ok = true;
    out->status_code = 200;
    out->body = "cached-body";
    return true;
  });
  const std::string url = "https://cache.test/item";
  auto first = fetcher.fetch(url);
  CHECK(first.ok && !first.from_cache && requests == 1);
  auto second = fetcher.fetch(url);
  CHECK(second.ok && second.from_cache && second.body == "cached-body" && requests == 1);
  NetRequestOptions reload;
  reload.force_revalidation = true;
  auto third = fetcher.fetch(url, reload);
  CHECK(third.ok && third.from_cache && third.body == "cached-body" &&
        requests == 2 && saw_conditional);
  auto fourth = fetcher.fetch(url);
  CHECK(fourth.ok && fourth.from_cache && requests == 2);

  ResourceFetcher no_cache_fetcher;
  int no_cache_requests = 0;
  no_cache_fetcher.set_transport([&](const std::string& url,
                                     const NetRequestOptions& options,
                                     NetResponse* out) {
    ++no_cache_requests;
    out->final_url = url;
    out->headers = {{"Cache-Control", "no-cache"}, {"ETag", "\"v1\""}};
    bool conditional = false;
    for (const auto& header : options.headers)
      if (header.name == "If-None-Match") conditional = true;
    if (conditional) {
      out->status_code = 304;
    } else {
      out->ok = true;
      out->status_code = 200;
      out->body = "revalidated";
    }
    return true;
  });
  auto no_cache_first = no_cache_fetcher.fetch("https://cache.test/no-cache");
  auto no_cache_second = no_cache_fetcher.fetch("https://cache.test/no-cache");
  auto no_cache_third = no_cache_fetcher.fetch("https://cache.test/no-cache");
  CHECK(no_cache_first.ok && no_cache_second.ok && no_cache_third.ok);
  CHECK(no_cache_second.from_cache && no_cache_third.from_cache);
  CHECK(no_cache_requests == 3);

  ResourceFetcher vary_fetcher;
  int vary_requests = 0;
  vary_fetcher.set_transport([&](const std::string& url,
                                 const NetRequestOptions& options,
                                 NetResponse* out) {
    ++vary_requests;
    std::string accept;
    for (const auto& header : options.headers)
      if (header.name == "Accept") accept = header.value;
    out->ok = true;
    out->status_code = 200;
    out->final_url = url;
    out->body = accept;
    out->headers = {{"Cache-Control", "max-age=60"}, {"Vary", "Accept"}};
    return true;
  });
  NetRequestOptions plain;
  plain.headers.push_back({"Accept", "text/plain"});
  NetRequestOptions json;
  json.headers.push_back({"Accept", "application/json"});
  auto plain_first = vary_fetcher.fetch("https://cache.test/vary", plain);
  auto json_first = vary_fetcher.fetch("https://cache.test/vary", json);
  auto plain_second = vary_fetcher.fetch("https://cache.test/vary", plain);
  CHECK(plain_first.body == "text/plain" && json_first.body == "application/json");
  CHECK(plain_second.from_cache && plain_second.body == "text/plain");
  CHECK(vary_requests == 2);

  ResourceFetcher credential_fetcher;
  int credential_requests = 0;
  credential_fetcher.set_transport([&](const std::string& url,
                                       const NetRequestOptions& options,
                                       NetResponse* out) {
    ++credential_requests;
    std::string cookie;
    for (const auto& header : options.headers)
      if (header.name == "Cookie") cookie = header.value;
    out->ok = true;
    out->status_code = 200;
    out->final_url = url;
    out->body = cookie;
    out->headers = {{"Cache-Control", "max-age=60"}};
    return true;
  });
  NetRequestOptions cookie_a;
  cookie_a.headers.push_back({"Cookie", "a=1"});
  NetRequestOptions cookie_b;
  cookie_b.headers.push_back({"Cookie", "b=2"});
  auto credential_a = credential_fetcher.fetch("https://cache.test/private", cookie_a);
  auto credential_b = credential_fetcher.fetch("https://cache.test/private", cookie_b);
  auto credential_a_again = credential_fetcher.fetch("https://cache.test/private", cookie_a);
  CHECK(credential_a.body == "a=1" && credential_b.body == "b=2");
  CHECK(credential_a_again.from_cache && credential_a_again.body == "a=1");
  CHECK(credential_requests == 2);

  ResourceFetcher tls_fetcher;
  int tls_requests = 0;
  tls_fetcher.set_transport([&](const std::string& url,
                               const NetRequestOptions& options,
                               NetResponse* out) {
    ++tls_requests;
    out->ok = true;
    out->status_code = 200;
    out->final_url = url;
    out->body = options.verify_tls ? "verified" : "unverified";
    out->headers = {{"Cache-Control", "max-age=60"}};
    return true;
  });
  NetRequestOptions insecure;
  insecure.verify_tls = false;
  CHECK(tls_fetcher.fetch("https://cache.test/tls", insecure).body == "unverified");
  CHECK(tls_fetcher.fetch("https://cache.test/tls").body == "verified");
  CHECK(tls_fetcher.fetch("https://cache.test/tls", insecure).body == "unverified");
  CHECK(tls_requests == 2);

  ResourceFetcher redirect_fetcher;
  int redirect_requests = 0;
  redirect_fetcher.set_transport([&](const std::string&,
                                     const NetRequestOptions&,
                                     NetResponse* out) {
    ++redirect_requests;
    out->ok = true;
    out->status_code = 200;
    out->final_url = "https://other.test/final";
    out->body = "cross-origin";
    out->headers = {{"Cache-Control", "max-age=60"}};
    return true;
  });
  auto redirect_first = redirect_fetcher.fetch("https://cache.test/redirect");
  auto redirect_second = redirect_fetcher.fetch("https://cache.test/redirect");
  CHECK(!redirect_first.from_cache && !redirect_second.from_cache);
  CHECK(redirect_requests == 2);

  ResourceFetcher bounded_fetcher;
  int bounded_requests = 0;
  bounded_fetcher.set_transport([&](const std::string& url,
                                    const NetRequestOptions&,
                                    NetResponse* out) {
    ++bounded_requests;
    out->ok = true;
    out->status_code = 200;
    out->final_url = url;
    out->body = url;
    out->headers = {{"Cache-Control", "max-age=60"}};
    return true;
  });
  for (int i = 0; i < 40; ++i)
    bounded_fetcher.fetch("https://cache.test/bounded/" + std::to_string(i));
  CHECK(bounded_fetcher.cache_size() == ResourceFetcher::kCacheMaxEntries);
  const int before_oldest = bounded_requests;
  bounded_fetcher.fetch("https://cache.test/bounded/0");
  CHECK(bounded_requests == before_oldest + 1);
}

void test_browser_navigation() {
  BrowserTab tab;
  tab.resize(300, 150);
  std::vector<std::string> requests;
  tab.fetcher().set_transport([&](const std::string& url, const NetRequestOptions& options,
                                  NetResponse* out) {
    CHECK(!options.allow_file);
    requests.push_back(url);
    out->ok = true;
    if (url == "https://example.test/start") {
      out->final_url = "https://example.test/sub/page";
      out->body = "<a href='next'><span>Next</span></a> <a href='file:///blocked'>Local</a>"
                  " <a href='#below'>Jump</a><div style='height:210px'></div><p id='below'>Below</p>"
                  "<noscript id='fallback'>NoJS</noscript>"
                  "<script>document.body.textContent = 'Should not run';</script>";
    } else if (url == "https://example.test/sub/next") {
      out->body = "<h1 id='other'>Next document</h1>";
    } else if (url == "https://example.test/sub/page") {
      out->body = "<a href='next'>Next</a><p id='returned'>Returned</p>";
    } else {
      out->ok = false;
      out->error = "not found";
    }
    return true;
  });
  CHECK(tab.navigate("https://example.test/start"));
  CHECK(tab.url() == "https://example.test/sub/page");
  CHECK(tab.document()->get_element_by_id(u"fallback") != nullptr);
  CHECK(tab.frame().height > 150 && tab.frame().width == 300);
  CHECK(tab.frame().layout_root && !click_text(tab, *tab.frame().layout_root, u"Local"));
  CHECK(tab.frame().layout_root && click_text(tab, *tab.frame().layout_root, u"Jump"));
  CHECK(tab.url() == "https://example.test/sub/page#below" && tab.fragment_offset() >= 210);
  CHECK(requests.size() == 1);  // fragment navigation didn't reload
  CHECK(tab.frame().layout_root && click_text(tab, *tab.frame().layout_root, u"Next"));
  CHECK(tab.document()->get_element_by_id(u"other") != nullptr);
  CHECK(tab.back() && tab.can_forward());
  CHECK(tab.document()->get_element_by_id(u"returned") != nullptr);
  CHECK(tab.forward() && !tab.can_forward());
  CHECK(!tab.navigate("https://example.test/missing"));
  CHECK(tab.url() == "https://example.test/sub/next" && !tab.error().empty());
}

void test_browser_cache() {
  BrowserTab tab;
  int requests = 0;
  bool saw_conditional = false;
  const std::string url = "https://cache.test/document";
  tab.fetcher().set_transport([&](const std::string& request_url,
                                  const NetRequestOptions& options,
                                  NetResponse* out) {
    ++requests;
    out->final_url = request_url;
    out->content_type = "text/html";
    out->headers = {{"Cache-Control", "max-age=60"}, {"ETag", "\"v1\""}};
    for (const auto& header : options.headers)
      if (header.name == "If-None-Match") saw_conditional = true;
    if (saw_conditional) {
      out->status_code = 304;
      return true;
    }
    out->ok = true;
    out->status_code = 200;
    out->body = "<html><body>cached</body></html>";
    return true;
  });
  CHECK(tab.navigate(url));
  CHECK(tab.navigate(url));
  CHECK(requests == 1);
  CHECK(tab.reload());
  CHECK(requests == 2 && saw_conditional);
  CHECK(tab.navigate(url));
  CHECK(requests == 2);
}

void test_browser_app_worker() {
  using namespace std::chrono_literals;
  CHECK(normalize_browser_address(" example.test/a?b#c ") == "https://example.test/a?b#c");
  CHECK(normalize_browser_address("example.test:444") == "https://example.test:444");
  CHECK(normalize_browser_address("example.test:65536").empty());
  CHECK(normalize_browser_address("search for browsers").empty());
  CHECK(normalize_browser_address("javascript:alert(1)").empty());
  CHECK(normalize_browser_address("//example.test").empty());
  CHECK(normalize_browser_address("http://localhost:8000/") == "http://localhost:8000/");

  std::promise<void> entered;
  auto running = entered.get_future();
  std::promise<void> release;
  auto unblock = release.get_future();
  BrowserWorker slow({}, [&](const std::string&, const NetRequestOptions&, NetResponse* out) {
    entered.set_value();
    unblock.wait_for(5s);  // Test failure must not leave the worker stuck indefinitely.
    out->error = "cancelled test transfer";
    return false;
  });
  auto blank = slow.take_update(2s);
  CHECK(blank && blank->title == "New Tab");
  slow.navigate("slow.test");
  CHECK(running.wait_for(2s) == std::future_status::ready);
  CHECK(slow.loading());

  int visits = 0;
  BrowserWorker fast({}, [&](const std::string&, const NetRequestOptions&, NetResponse* out) {
    out->ok = true;
    out->body = "<title>Visit " + std::to_string(++visits) + "</title><p>Rendered</p>";
    return true;
  });
  CHECK(fast.take_update(2s) != nullptr);
  fast.navigate("fast.test");
  auto first = fast.take_update(2s);
  CHECK(first && first->url == "https://fast.test" && first->title == "Visit 1");
  CHECK(first && first->pixels && !first->pixels->empty());
  CHECK(first && first->can_back);
  fast.reload();
  auto reload = fast.take_update(2s);
  CHECK(reload && reload->title == "Visit 2" && first && reload->url == first->url);
  CHECK(reload && first && reload->scroll_revision == first->scroll_revision);
  CHECK(reload && first && reload->frame_revision > first->frame_revision);
  fast.back();
  auto back = fast.take_update(2s);
  CHECK(back && back->url == "about:blank" && !back->can_back && back->can_forward);
  slow.stop();
  release.set_value();
  auto stopped = slow.take_update(2s);
  CHECK(stopped && stopped->url == "about:blank" && stopped->status == "Loading stopped");
  CHECK(!slow.loading());

  ResourceFetcher fetcher;
  fetcher.set_cancel_check([] { return true; });
  CHECK(fetcher.fetch("data:,unused").error == "Loading stopped");
}

void test_content_frame_validation() {
  using namespace sandbox_wire;
  const auto command = encode_words<2>({1, kNoTimer});
  std::array<std::uint32_t, 2> words{};
  CHECK(decode_words({command.data(), command.size()}, words));
  CHECK(words[0] == 1 && words[1] == kNoTimer);
  CHECK(!decode_words({command.data(), command.size() - 1}, words));
  ContentFrame source;
  source.width = 320;
  source.height = 640;
  source.content_height = 640;
  source.title = "Remote page";
  source.links.push_back({0, 5, 100, 20, "https://example.test/next"});
  source.forms.push_back({2, 24, 120, 48, "POST", "https://example.test/submit", "q=a+b&n=1"});
  source.anchors.push_back({610, "below"});
  auto wire = encode_frame(source);
  ContentFrame output;
  CHECK(decode_frame(wire, output));
  CHECK(output.width == 320 && output.height == 640 && output.title == "Remote page");
  CHECK(output.links.size() == 1 && output.links.front().url == source.links.front().url);
  CHECK(output.forms.size() == 1 && output.forms.front().method == "POST" &&
        output.forms.front().url == "https://example.test/submit" &&
        output.forms.front().body == "q=a+b&n=1" &&
        output.forms.front().left == 2 && output.forms.front().bottom == 48);
  CHECK(output.anchors.size() == 1 && output.anchors.front().y == 610);
  CHECK(!decode_frame(wire.substr(0, wire.size() - 1), output));
  CHECK(!decode_frame(wire + "!", output));
  CHECK(output.title == "Remote page");  // Partial or malformed replies do not overwrite it.
  source.width = kDimensionMax + 1;
  CHECK(!decode_frame(encode_frame(source), output));
  source.width = 320;
  source.links.front().right = 321;
  CHECK(!decode_frame(encode_frame(source), output));
  source.links.front().right = 100;
  source.links.front().url = "file:///not-allowed";
  CHECK(!decode_frame(encode_frame(source), output));
  source.links.front().url = "https://user@example.test/";
  CHECK(!decode_frame(encode_frame(source), output));
  source.links.front().url = "https://example.test/";
  source.anchors.front().y = 640;
  CHECK(!decode_frame(encode_frame(source), output));
  source.anchors.front().y = 610;
  source.forms.front().url = "https://user@example.test/submit";
  CHECK(!decode_frame(encode_frame(source), output));
  source.forms.front().url = "https://example.test/submit";
  wire = encode_frame(source);
  wire[16] = '\xc0'; // Invalid UTF-8 lead byte in title data.
  CHECK(!decode_frame(wire, output));

  FormSubmission submission;
  submission.valid = true;
  submission.method = "POST";
  submission.url = "https://example.test/submit";
  submission.body = "q=a+b";
  submission.content_type = "application/x-www-form-urlencoded";
  const auto form_wire = encode_form_submission(submission);
  FormSubmission decoded;
  CHECK(!form_wire.empty() && decode_form_submission(form_wire, decoded));
  CHECK(decoded.valid && decoded.method == "POST" &&
        decoded.url == submission.url && decoded.body == submission.body);
  CHECK(!decode_form_submission(form_wire.substr(0, form_wire.size() - 1), decoded));
  CHECK(!decode_form_submission(form_wire + "!", decoded));
  auto bad_form_wire = form_wire;
  bad_form_wire.back() = '%';
  CHECK(!decode_form_submission(bad_form_wire, decoded));
  auto unsupported = submission;
  unsupported.method = "PUT";
  CHECK(encode_form_submission(unsupported).empty());
  unsupported = submission;
  unsupported.method = "GET";
  CHECK(encode_form_submission(unsupported).empty());
}

void test_broker_origin() {
#ifdef EDGEHTML_HAVE_LIBCURL
  const auto origin = http_origin_key("https://EXAMPLE.test/path");
  CHECK(origin == "https://example.test:443");
  CHECK(http_origin_key("https://example.test:443/css?x=1#fragment") == origin);
  CHECK(http_origin_key("https://example.test:444/") != origin);
  CHECK(http_origin_key("http://example.test:443/") != origin);
  CHECK(http_origin_key("https://example.test.other.test/") != origin);
  CHECK(http_origin_key("https://example.test@other.test/").empty());
  CHECK(http_origin_key("https://@example.test/").empty());
  CHECK(http_origin_key("https://example.test\\@other.test/").empty());
  CHECK(http_origin_key("https://example.test/\nnot-a-url").empty());
  CHECK(http_origin_key(std::string("https://example.test/\0x", 23)).empty());
  CHECK(http_origin_key("file:///etc/passwd").empty());
  CHECK(http_origin_key("https://[::1]:8443/a") == "https://[::1]:8443");
#else
  CHECK(http_origin_key("https://example.test/").empty());
#endif
}

void test_edgeiso_policy() {
  CHECK(edgeiso_process_attributes(0).count == 0);
  CHECK(edgeiso_process_attributes(0, 1, 0).count == 0);
  const auto flags = edgeiso_process_attributes(0x108F, 3, 5);
  CHECK(flags.count == 4);
  CHECK(flags.entries[0].id == 0x2000E && flags.entries[0].size == 4 && flags.entries[0].first == 1);
  CHECK(flags.entries[1].id == 0x2000F && flags.entries[1].size == 4 && flags.entries[1].first == 1);
  CHECK(flags.entries[2].id == 0x20010 && flags.entries[2].size == 8 && flags.entries[2].first == 0x500000003ULL);
  CHECK(flags.entries[3].id == 0x20007 && flags.entries[3].size == 16);
  CHECK(flags.entries[3].first == 0x110300000111305ULL && flags.entries[3].second == 0x10000);
  CHECK(edgeiso_process_attributes(0x8000).entries[0].first == 1118981);
}

void test_page_scripts() {
#ifdef EDGEHTML_HAVE_CHAKRA
  const std::string trusted = "edgehtml trusted # script test.html";
  const std::string other = "edgehtml untrusted script test.html";
  auto fixture = R"HTML(<a href="#unused" id="button"><b>Clickme</b></a>
      <p id="result">initial</p><p id="timer">waiting</p>
      <input id="validity" value="x"><p id="vresult">-</p><p id="v2">-</p>
      <input id="evt" value="a"><p id="evtresult">-</p><p id="native">-</p>
      <input id="vshort" minlength="5" value="ab"><input id="vmiss" required>
      <input id="vbarred" required disabled><p id="vbits">-</p>
      <button id="replaced" onclick="this.textContent = 'Changed';">Change</button>
      <a id="stay" href="https://example.test/should-not-load">Stay</a>
      <script>
      const result = document.querySelector('#result');
      const cancelled = setTimeout(() => result.textContent = 'wrong', 10);
      clearTimeout(cancelled);
      document.addEventListener('DOMContentLoaded', () => result.textContent = 'ready');
      document.getElementById('button').addEventListener('click', e => {
        e.preventDefault();
        result.textContent = e.target.tagName + ' clicked';
        result.setAttribute('class', 'clicked');
        const id = setInterval(() => {
          document.getElementById('timer').textContent = 'done';
          document.getElementById('evtresult').textContent = evtLog.join(',');
          clearInterval(id);
        }, 20);
      });
      document.getElementById('stay').onclick = e => { e.preventDefault(); };
      const vfield = document.getElementById('validity');
      vfield.setCustomValidity('bad value');
      document.getElementById('vresult').textContent =
        vfield.validity.customError + '|' + vfield.validity.valid + '|' + vfield.validationMessage;
      vfield.setCustomValidity('');
      document.getElementById('v2').textContent =
        vfield.validity.customError + '|' + vfield.validity.valid + '|' + vfield.validationMessage;
      const vs = document.getElementById('vshort'), vm = document.getElementById('vmiss');
      document.getElementById('vbits').textContent =
        vs.validity.tooShort + '|' + vs.validity.tooLong + '|' +
        vm.validity.valueMissing + '|' + vs.validity.valid + '|' +
        document.getElementById('vbarred').validity.valid;
      const evtField = document.getElementById('evt');
      const evtLog = [];
      evtField.addEventListener('DOMAttrModified', e => {
        evtLog.push(e.attrName + ':' + e.attrChange + ':' + e.prevValue + '>' + e.newValue);
        if (e.attrName === 'data-native')
          document.getElementById('native').textContent = e.newValue;
      });
      evtField.setAttribute('value', 'b');
      evtField.removeAttribute('value');
      evtField.setAttributeNS('urn:x', 'p:q', '1');
      evtField.removeAttributeNS('urn:x', 'q');
      document.getElementById('evtresult').textContent = evtLog.join(',');
      </script>)HTML";
  std::ofstream(trusted) << fixture;
  std::ofstream(other) << fixture;
  BrowserOptions options;
  options.trusted_script_file = trusted;
  BrowserTab tab(options);
  tab.resize(300, 150);
  CHECK(tab.navigate(trusted));
  CHECK(tab.script_error().empty());
  const auto read = [&](const char16_t* id) {
    const auto* node = tab.document()->get_element_by_id(id);
    return node ? node->text_content() : u16string{};
  };
  CHECK(read(u"result") == u"ready");
  CHECK_EQ_U16(read(u"vresult"), u"true|false|bad value");
  CHECK_EQ_U16(read(u"v2"), u"false|true|");
  CHECK_EQ_U16(read(u"vbits"), u"true|false|true|false|true");
  CHECK_EQ_U16(read(u"evtresult"),
               u"value:1:a>b,value:3:b>,q:2:>1,q:3:1>");
  CHECK(tab.frame().layout_root && click_text(tab, *tab.frame().layout_root, u"Clickme"));
  CHECK(read(u"result") == u"B clicked");
  CHECK(tab.url().find('#') == std::string::npos);
  CHECK(tab.document()->query_selector(u".clicked") != nullptr);
  CHECK(tab.frame().layout_root && dump_layout(*tab.frame().layout_root).find(u"clicked") != u16string::npos);
  // Native-originated attribute mutation: the registered dispatcher delivers
  // it into the page listener synchronously, before any tick.
  Node* evt = tab.document()->get_element_by_id(u"evt");
  CHECK(evt != nullptr);
  evt->set_attribute(u"data-native", u"n1");
  CHECK(read(u"native") == u"n1");
  CHECK(tab.tick(PageScript::Clock::now() + std::chrono::seconds(1)));
  CHECK(read(u"timer") == u"done");
  CHECK_EQ_U16(read(u"evtresult"),
               u"value:1:a>b,value:3:b>,q:2:>1,q:3:1>,data-native:2:>n1");
  CHECK(!tab.tick(PageScript::Clock::now() + std::chrono::seconds(2)));
  const auto* button = tab.document()->get_element_by_id(u"replaced");
  CHECK(button && tab.frame().layout_root && click_box(tab, *tab.frame().layout_root, *button));
  CHECK(read(u"replaced") == u"Changed");
  const auto url = tab.url();
  click_text(tab, *tab.frame().layout_root, u"Stay");
  CHECK(tab.url() == url && tab.error().empty());
  CHECK(tab.navigate(other) && read(u"result") == u"initial");
  CHECK(tab.navigate(trusted) && read(u"result") == u"ready");
  std::remove(trusted.c_str());
  std::remove(other.c_str());

  // document.cookie uses the supplied jar access; without it the bindings
  // fail closed (empty read, ignored write).
  {
    HtmlParser cookie_parser;
    auto cookie_doc = cookie_parser.parse(
        u"<p id=out>old</p><p id=second>x</p><script>"
        u"document.cookie = 'alpha=1; path=/';"
        u"document.getElementById('out').textContent = document.cookie;"
        u"</script><script>"
        u"document.cookie = 'beta=2';"
        u"document.getElementById('second').textContent = document.cookie;"
        u"</script>");
    PageScript cookie_host(*cookie_doc);
    CookieJar script_jar;
    script_jar.store("https://example.test/dir/page", "http=only; Path=/; HttpOnly");
    const std::string cookie_url = "https://example.test/dir/page";
    cookie_host.set_cookie_access(
        [&] { return script_jar.script_cookie_header(cookie_url); },
        [&](std::string_view value) {
          script_jar.set_script_cookie(cookie_url, std::string(value));
        });
    cookie_host.run_inline_scripts();
    CHECK(cookie_doc->get_element_by_id(u"out")->text_content() == u"alpha=1");
    CHECK(cookie_doc->get_element_by_id(u"second")->text_content() ==
          u"beta=2; alpha=1");
    CHECK(script_jar.cookie_header(cookie_url) ==
          "beta=2; http=only; alpha=1");
    auto closed_doc = cookie_parser.parse(
        u"<p id=closed>old</p><script>"
        u"document.cookie = 'ignored=1';"
        u"document.getElementById('closed').textContent = '[' + document.cookie + ']';"
        u"</script>");
    PageScript closed_host(*closed_doc);
    closed_host.run_inline_scripts();
    CHECK(closed_doc->get_element_by_id(u"closed")->text_content() == u"[]");
  }

  // DOM mutation bindings: title setter, createElement, insertion/removal,
  // classList, querySelectorAll and custom event dispatch.
  {
    HtmlParser dom_parser;
    auto dom_doc = dom_parser.parse(
        u"<title>old</title><p id=out>start</p><div id=box></div>"
        u"<script>"
        u"document.title = 'new title';"
        u"var span = document.createElement('span');"
        u"span.setAttribute('id', 'made');"
        u"span.textContent = 'hello';"
        u"span.classList.add('a');"
        u"span.classList.add('b');"
        u"span.classList.toggle('a');"
        u"document.getElementById('box').appendChild(span);"
        u"var first = document.createElement('i');"
        u"document.getElementById('box').insertBefore(first, span);"
        u"var all = document.querySelectorAll('i, span');"
        u"var fired = 0;"
        u"span.addEventListener('custom', function () { fired = 1; });"
        u"span.dispatchEvent('custom');"
        u"document.getElementById('box').removeChild(first);"
        u"first.textContent = 'detached';"
        u"var cycle = document.getElementById('box').appendChild(document.getElementById('box'));"
        u"document.getElementById('out').textContent ="
        u"  document.title + '|' + all.length + '|' + fired + '|' +"
        u"  span.classList.contains('b') + '|' + (cycle === null) + '|' + first.textContent;"
        u"</script>");
    PageScript dom_host(*dom_doc);
    dom_host.run_inline_scripts();
    CHECK(dom_doc->query_selector(u"title")->text_content() == u"new title");
    const Node* made = dom_doc->get_element_by_id(u"made");
    CHECK(made != nullptr && made->text_content() == u"hello");
    CHECK(dom_doc->get_element_by_id(u"out")->text_content() ==
          u"new title|2|1|true|true|detached");
    const Node* dom_box = dom_doc->get_element_by_id(u"box");
    CHECK(dom_box != nullptr && dom_box->element_children().size() == 1 &&
          dom_box->element_children()[0] == made);
    CHECK(dom_doc->query_selector(u"i") == nullptr);
  }

  HtmlParser parser;
  auto doc = parser.parse(u"<p id=out>old</p><script>while (true) {}</script>"
                          u"<script>document.getElementById('out').textContent = 'after';</script>");
  PageScript host(*doc);
  host.run_inline_scripts();
  CHECK(host.last_error().find("execution budget") != std::string::npos);
  CHECK(doc->get_element_by_id(u"out")->text_content() == u"after");
#endif
}

}  // namespace

void test_csp() {
  const std::string document = "https://example.test/app/page";
  ContentSecurityPolicy empty;
  CHECK(empty.empty());
  CHECK(empty.allows(CspResource::Script, "https://other.test/x.js"));
  CHECK(empty.allows_inline(CspResource::Script));

  ContentSecurityPolicy policy(
      document,
      "default-src 'self'; script-src 'self' https://cdn.test; "
      "img-src * data:; style-src 'unsafe-inline' https://styles.test");
  CHECK(!policy.empty());
  CHECK(policy.allows(CspResource::Script, "https://example.test/app.js"));
  CHECK(policy.allows(CspResource::Script, "https://cdn.test/lib.js"));
  CHECK(!policy.allows(CspResource::Script, "https://evil.test/x.js"));
  CHECK(policy.allows(CspResource::Image, "https://any.test/x.png"));
  CHECK(policy.allows(CspResource::Image, "data:image/png;base64,AAAA"));
  CHECK(!policy.allows(CspResource::Connect, "https://cdn.test/api"));
  CHECK(policy.allows(CspResource::Connect, "https://example.test/api"));
  CHECK(policy.allows_inline(CspResource::Style));
  CHECK(!policy.allows_inline(CspResource::Script));

  // form-action (CMarkup::CheckPolicyOnMarkupContext directive 0x4000):
  // no default-src fallback.
  ContentSecurityPolicy form_policy(
      document, "form-action 'self' https://pay.test; default-src 'none'");
  CHECK(form_policy.allows(CspResource::FormAction,
                           "https://example.test/search"));
  CHECK(form_policy.allows(CspResource::FormAction, "https://pay.test/x"));
  CHECK(!form_policy.allows(CspResource::FormAction, "https://other.test/x"));
  ContentSecurityPolicy no_form(document, "default-src 'none'");
  CHECK(no_form.allows(CspResource::FormAction, "https://other.test/x"));
  ContentSecurityPolicy hosts(
      document, "img-src *.cdn.test http://127.0.0.1:8080/assets/");
  CHECK(hosts.allows(CspResource::Image, "https://a.cdn.test/x.png"));
  CHECK(!hosts.allows(CspResource::Image, "https://cdn.test/x.png"));
  CHECK(hosts.allows(CspResource::Image, "http://127.0.0.1:8080/assets/a.png"));
  CHECK(!hosts.allows(CspResource::Image, "http://127.0.0.1:9090/assets/a.png"));
  CHECK(!hosts.allows(CspResource::Image, "http://127.0.0.1:8080/other/a.png"));
  // TryAsHostSource (0x180058080): a wildcard must be its own label, dots
  // cannot repeat or end the host, and a port must be digits or '*'.
  ContentSecurityPolicy host_quirks(
      document,
      "img-src https://good.test *example.test trailing.test. double..test "
      "port.test:abc");
  CHECK(host_quirks.allows(CspResource::Image, "https://good.test/x.png"));
  CHECK(!host_quirks.allows(CspResource::Image, "https://example.test/x.png"));
  CHECK(!host_quirks.allows(CspResource::Image, "https://trailing.test/x.png"));
  CHECK(!host_quirks.allows(CspResource::Image, "https://double.test/x.png"));
  CHECK(!host_quirks.allows(CspResource::Image, "https://port.test/x.png"));
  // A '*' port matches any port but the path is still enforced.
  ContentSecurityPolicy wildcard_port(
      document, "img-src http://127.0.0.1:*/assets/");
  CHECK(wildcard_port.allows(CspResource::Image,
                             "http://127.0.0.1:8080/assets/a.png"));
  CHECK(wildcard_port.allows(CspResource::Image,
                             "http://127.0.0.1:9090/assets/a.png"));
  CHECK(!wildcard_port.allows(CspResource::Image,
                              "http://127.0.0.1:8080/other/a.png"));

  // Every policy in a combined header must allow the request.
  ContentSecurityPolicy both(document, "img-src * , img-src https://only.test");
  CHECK(both.allows(CspResource::Image, "https://only.test/a.png"));
  CHECK(!both.allows(CspResource::Image, "https://other.test/a.png"));

  ContentSecurityPolicy none(document, "SCRIPT-SRC 'none'");
  CHECK(!none.allows(CspResource::Script, "https://example.test/a.js"));
  CHECK(none.allows(CspResource::Image, "https://example.test/a.png"));

  // Nonces and sha256 hashes authorize inline content; 'unsafe-inline' is
  // ignored once a nonce/hash source exists.
  ContentSecurityPolicy nonce_policy(
      document,
      "script-src 'nonce-abc' 'sha256-ungWv48Bz+pBQUDeXa4iI7ADYaOWF3qctBD/YfIAFa0='");
  CHECK(nonce_policy.allows_inline(CspResource::Script, "abcd", "abc"));
  CHECK(nonce_policy.allows_inline(CspResource::Script, "abc"));
  CHECK(!nonce_policy.allows_inline(CspResource::Script, "abd"));
  CHECK(nonce_policy.allows_inline(CspResource::Script, "abc", "wrong"));
  CHECK(!nonce_policy.allows_inline(CspResource::Script, "zzz", "wrong"));
  ContentSecurityPolicy mixed(document, "script-src 'unsafe-inline' 'nonce-x'");
  CHECK(!mixed.allows_inline(CspResource::Script, "anything"));
  CHECK(mixed.allows_inline(CspResource::Script, "anything", "x"));
  ContentSecurityPolicy unsafe(document, "script-src 'unsafe-inline'");
  CHECK(unsafe.allows_inline(CspResource::Script, "anything"));

  // style="" attributes follow style-src-attr -> style-src -> default-src.
  ContentSecurityPolicy attr_allowed(document, "style-src 'unsafe-inline'");
  CHECK(attr_allowed.allows_style_attribute("color:red"));
  ContentSecurityPolicy attr_blocked(document, "style-src 'nonce-x'");
  CHECK(!attr_blocked.allows_style_attribute("color:red"));
  ContentSecurityPolicy attr_chain(
      document, "style-src-attr 'unsafe-inline'; style-src 'none'");
  CHECK(attr_chain.allows_style_attribute("color:red"));

  CHECK(cors_origin_allowed("*", "https://example.test"));
  CHECK(cors_origin_allowed("https://example.test", "https://example.test"));
  CHECK(!cors_origin_allowed("https://other.test", "https://example.test"));
  CHECK(!cors_origin_allowed("https://example.test, https://other.test",
                             "https://example.test"));
  CHECK(!cors_origin_allowed("", "https://example.test"));
}

void test_mutation_observers() {
  auto doc = parse_html(u"<div id=host><p id=a class=old>x</p></div>");
  Node* host = doc->query_selector(u"#host");
  Node* para = doc->query_selector(u"#a");
  CHECK(host != nullptr && para != nullptr);

  {
    // Direct attribute record with the old value captured before the write
    // (CDOMNode::QueueMutationRecord in ie9_removeAttributeNSInternal).
    MutationObserver observer;
    MutationObserverInit init;
    init.attributes = true;
    init.attribute_old_value = true;
    observer.observe(para, init);
    para->set_attribute(u"class", u"new");
    auto records = observer.take_records();
    CHECK(records.size() == 1);
    CHECK(records[0].type == u"attributes");
    CHECK(records[0].target == para);
    CHECK_EQ_U16(records[0].attribute_name, u"class");
    CHECK(records[0].has_old_value && records[0].old_value == u"old");
    // Old values are only attached when requested.
    MutationObserver no_old;
    MutationObserverInit init2;
    init2.attributes = true;
    no_old.observe(para, init2);
    para->set_attribute(u"class", u"third");
    auto records2 = no_old.take_records();
    CHECK(records2.size() == 1 && !records2[0].has_old_value);
  }

  {
    // attributeFilter limits which attributes are reported.
    MutationObserver observer;
    MutationObserverInit init;
    init.attributes = true;
    init.attribute_filter.push_back(u"id");
    observer.observe(para, init);
    para->set_attribute(u"class", u"x");
    CHECK(observer.take_records().empty());
    para->set_attribute(u"id", u"b");
    auto records = observer.take_records();
    CHECK(records.size() == 1);
    CHECK_EQ_U16(records[0].attribute_name, u"id");
  }

  {
    // subtree observes descendants of the registered node.
    MutationObserver observer;
    MutationObserverInit init;
    init.attributes = true;
    init.subtree = true;
    observer.observe(host, init);
    para->set_attribute(u"title", u"t");
    auto records = observer.take_records();
    CHECK(records.size() == 1 && records[0].target == para);
    CHECK_EQ_U16(records[0].attribute_name, u"title");
  }

  {
    // childList records carry added/removed nodes and sibling positions.
    MutationObserver observer;
    MutationObserverInit init;
    init.child_list = true;
    observer.observe(host, init);
    auto extra = Node::make_element(u"span");
    Node* extra_raw = host->append_child(std::move(extra));
    auto records = observer.take_records();
    CHECK(records.size() == 1);
    CHECK(records[0].type == u"childList");
    CHECK(records[0].added_nodes.size() == 1 &&
          records[0].added_nodes[0] == extra_raw);
    CHECK(records[0].previous_sibling == para);
    CHECK(records[0].next_sibling == nullptr);
    std::unique_ptr<Node> removed = host->remove_child(extra_raw);
    CHECK(removed != nullptr);
    records = observer.take_records();
    CHECK(records.size() == 1);
    CHECK(records[0].removed_nodes.size() == 1 &&
          records[0].removed_nodes[0] == removed.get());
    CHECK(records[0].previous_sibling == para);
    CHECK(records[0].next_sibling == nullptr);
  }

  {
    // characterData with its old value.
    Node* text = para->children()[0].get();
    CHECK(text->is_text());
    MutationObserver observer;
    MutationObserverInit init;
    init.character_data = true;
    init.character_data_old_value = true;
    observer.observe(text, init);
    text->set_data(u"changed");
    auto records = observer.take_records();
    CHECK(records.size() == 1 && records[0].type == u"characterData");
    CHECK(records[0].has_old_value && records[0].old_value == u"x");
    CHECK_EQ_U16(text->data, u"changed");
  }

  {
    // Namespaced attributes report the local name and the namespace URI.
    MutationObserver observer;
    MutationObserverInit init;
    init.attributes = true;
    observer.observe(para, init);
    CHECK(para->set_attribute_ns(u"http://www.w3.org/1999/xlink",
                                 u"xlink:href", u"/y"));
    auto records = observer.take_records();
    CHECK(records.size() == 1);
    CHECK_EQ_U16(records[0].attribute_name, u"href");
    CHECK_EQ_U16(records[0].attribute_namespace,
                 u"http://www.w3.org/1999/xlink");
    para->remove_attribute_ns(u"http://www.w3.org/1999/xlink", u"href");
    CHECK(observer.take_records().size() == 1);
  }

  {
    // disconnect drops registrations and pending records.
    MutationObserver observer;
    MutationObserverInit init;
    init.attributes = true;
    observer.observe(para, init);
    para->set_attribute(u"data-x", u"1");
    observer.disconnect();
    CHECK(observer.take_records().empty());
    para->set_attribute(u"data-x", u"2");
    CHECK(observer.take_records().empty());
  }

  {
    // Removed subtrees keep reporting until delivery (transient observers).
    MutationObserver observer;
    MutationObserverInit init;
    init.child_list = true;
    init.subtree = true;
    init.attributes = true;
    init.attribute_old_value = true;
    observer.observe(host, init);
    std::unique_ptr<Node> detached = host->remove_child(para);
    CHECK(detached != nullptr);
    para->set_attribute(u"class", u"after-removal");
    auto records = observer.take_records();
    CHECK(records.size() == 2);
    CHECK(records[0].type == u"childList");
    CHECK(records[1].type == u"attributes");
    CHECK(records[1].has_old_value && records[1].old_value == u"x");
    para->set_attribute(u"class", u"after-take");
    CHECK(observer.take_records().empty());
    host->append_child(std::move(detached));
  }

  {
    // Delivery invokes the callback once with all pending records.
    int calls = 0;
    std::size_t delivered = 0;
    MutationObserver observer([&](MutationObserver&, const std::vector<MutationRecord>& records) {
      ++calls;
      delivered += records.size();
    });
    MutationObserverInit init;
    init.attributes = true;
    observer.observe(para, init);
    para->set_attribute(u"a", u"1");
    para->set_attribute(u"b", u"2");
    deliver_mutation_records();
    CHECK(calls == 1 && delivered == 2);
    deliver_mutation_records();
    CHECK(calls == 1);
  }
}

void test_custom_validity() {
  auto doc = parse_html(u"<form><input id=i value=x><input id=r required></form>");
  Node* input = doc->query_selector(u"#i");
  Node* required = doc->query_selector(u"#r");
  CHECK(input != nullptr && required != nullptr);
  CHECK(input->matches(u":valid"));
  CHECK(!input->matches(u":invalid"));
  CHECK(!input->custom_error());
  CHECK(input->validation_message().empty());
  input->set_custom_validity(u"nope");
  CHECK(input->custom_error());
  CHECK_EQ_U16(input->validation_message(), u"nope");
  CHECK(!input->matches(u":valid"));
  CHECK(input->matches(u":invalid"));
  // Clearing the message clears the validity bit.
  input->set_custom_validity(u"");
  CHECK(!input->custom_error());
  CHECK(input->validation_message().empty());
  CHECK(input->matches(u":valid"));
  // A value-missing error is independent of the custom error.
  CHECK(required->matches(u":invalid"));
  required->set_custom_validity(u"also");
  CHECK(required->matches(u":invalid"));
  required->set_custom_validity(u"");
  CHECK(required->matches(u":invalid"));
}

void test_dom_events() {
  auto doc = parse_html(u"<div id=outer><input id=field value=x></div>");
  Node* outer = doc->query_selector(u"#outer");
  Node* field = doc->query_selector(u"#field");
  CHECK(outer != nullptr && field != nullptr);

  std::vector<u16string> order;
  int change = 0;
  u16string name, previous, current, namespace_uri;
  Node* seen_target = nullptr;
  Node* seen_current = nullptr;
  const auto bubble_id = outer->add_event_listener(
      u"DOMAttrModified", [&](Event& event) {
        order.push_back(u"outer-bubble");
        change = event.attr_change;
        name = event.attribute_name;
        previous = event.prev_value;
        current = event.new_value;
        namespace_uri = event.attribute_namespace;
        seen_target = event.target;
        seen_current = event.current_target;
      });
  const auto capture_id = outer->add_event_listener(
      u"DOMAttrModified",
      [&](Event&) { order.push_back(u"outer-capture"); }, true);
  field->add_event_listener(u"DOMAttrModified",
                            [&](Event&) { order.push_back(u"target"); });

  // Modification: capture, target, then bubble.
  field->set_attribute(u"value", u"y");
  CHECK(order.size() == 3);
  CHECK(order[0] == u"outer-capture" && order[1] == u"target" &&
        order[2] == u"outer-bubble");
  CHECK(change == AttrModification);
  CHECK_EQ_U16(name, u"value");
  CHECK_EQ_U16(previous, u"x");
  CHECK_EQ_U16(current, u"y");
  CHECK(seen_target == field && seen_current == outer);

  // Addition and removal carry empty previous/new values respectively.
  field->set_attribute(u"title", u"t");
  CHECK(change == AttrAddition && previous.empty() && current == u"t");
  field->remove_attribute(u"title");
  CHECK(change == AttrRemoval && previous == u"t" && current.empty());

  // Namespaced attributes keep the qualified name and the namespace URI.
  CHECK(field->set_attribute_ns(u"http://www.w3.org/1999/xlink",
                                u"xlink:href", u"/y"));
  CHECK(change == AttrAddition);
  // MutationEvent.attrName is the local name; the namespace is separate.
  CHECK_EQ_U16(name, u"href");
  CHECK_EQ_U16(namespace_uri, u"http://www.w3.org/1999/xlink");

  // remove_event_listener by handle.
  CHECK(outer->remove_event_listener(u"DOMAttrModified", bubble_id));
  CHECK(outer->remove_event_listener(u"DOMAttrModified", capture_id));
  CHECK(!outer->remove_event_listener(u"DOMAttrModified", bubble_id));
  order.clear();
  field->set_attribute(u"a", u"b");
  CHECK(order.size() == 1 && order[0] == u"target");

  // stopPropagation() at the target still runs target listeners but stops
  // bubbling.
  field->add_event_listener(u"DOMAttrModified",
                            [&](Event& event) { event.stop_propagation(); });
  outer->add_event_listener(u"DOMAttrModified",
                            [&](Event&) { order.push_back(u"outer-again"); });
  order.clear();
  field->set_attribute(u"c", u"d");
  CHECK(order.size() == 1 && order[0] == u"target");

  // A non-bubbling event stays at the target; a cancelable one reports
  // preventDefault() through the return value.
  bool outer_saw_custom = false;
  outer->add_event_listener(u"custom", [&](Event&) { outer_saw_custom = true; });
  bool target_saw_custom = false;
  field->add_event_listener(u"custom", [&](Event& event) {
    target_saw_custom = true;
    event.prevent_default();
  });
  Event custom(u"custom", false, true);
  CHECK(!field->dispatch_event(custom));
  CHECK(target_saw_custom && !outer_saw_custom);
  CHECK(custom.default_prevented && custom.phase == EventPhase::None);

  // Script bridge queue: collected only while enabled, in mutation order,
  // with the values the DOM actually had.
  auto queued_doc = parse_html(u"<div id=q><input id=qi value=a></div>");
  Node* qinput = queued_doc->query_selector(u"#qi");
  CHECK(qinput != nullptr);
  qinput->set_attribute(u"data-off", u"off");
  CHECK(qinput->take_attr_mutations().empty());
  qinput->set_attr_mutation_collection(true);
  qinput->set_attribute(u"value", u"b");
  qinput->set_attribute(u"title", u"t");
  qinput->remove_attribute(u"title");
  auto queue = qinput->take_attr_mutations();
  CHECK(queue.size() == 3);
  CHECK(queue[0].target == qinput && queue[0].attr_change == AttrModification);
  CHECK_EQ_U16(queue[0].name, u"value");
  CHECK_EQ_U16(queue[0].prev_value, u"a");
  CHECK_EQ_U16(queue[0].new_value, u"b");
  CHECK(queue[1].attr_change == AttrAddition && queue[1].prev_value.empty());
  CHECK_EQ_U16(queue[1].new_value, u"t");
  CHECK(queue[2].attr_change == AttrRemoval);
  CHECK_EQ_U16(queue[2].prev_value, u"t");
  CHECK(queue[2].new_value.empty());
  CHECK(qinput->take_attr_mutations().empty());
  // Disabling drops undelivered events; later mutations are not collected.
  qinput->set_attribute(u"title", u"u");
  qinput->set_attr_mutation_collection(false);
  CHECK(qinput->take_attr_mutations().empty());
  qinput->set_attribute(u"title", u"v");
  CHECK(qinput->take_attr_mutations().empty());

  // A registered dispatcher can deliver synchronously; when it declines, the
  // mutation stays queued for the next boundary.
  std::vector<u16string> delivered;
  qinput->set_attr_mutation_dispatch([&](const DomAttrMutation& m) {
    if (m.name == u"sync") {
      delivered.push_back(m.new_value);
      return true;
    }
    return false;
  });
  qinput->set_attr_mutation_collection(true);
  qinput->set_attribute(u"sync", u"s1");
  CHECK(delivered.size() == 1 && delivered[0] == u"s1");
  CHECK(qinput->take_attr_mutations().empty());
  qinput->set_attribute(u"queued", u"q1");
  auto queued = qinput->take_attr_mutations();
  CHECK(queued.size() == 1 && queued[0].name == u"queued");
  // Disabling clears the dispatcher as well as the queue.
  qinput->set_attr_mutation_collection(false);
  qinput->set_attribute(u"sync", u"s2");
  CHECK(delivered.size() == 1);
}

void test_property_descriptors() {
  // HashStringCi (0x1803501C0): (c & 0xDF) + rotate-right 7 per code unit.
  CHECK(hash_string_ci(u"") == 0);
  CHECK(hash_string_ci(u"a") == 0x41);
  // 'a': rot(0,7)=0 -> 0x41; 'b': rot(0x41,7)=0x82000000 -> 0x82000042.
  CHECK(hash_string_ci(u"ab") == 0x82000042);
  CHECK(hash_string_ci(u"VALUE") == hash_string_ci(u"value"));
  CHECK(hash_string_ci(u"ab", 1) != hash_string_ci(u"ab", 0));
  CHECK(hash_string_ci(u"value") != hash_string_ci(u"other"));

  // GetPropDescAndDispIDFromNodeNameNS splits at the first ':'.
  CHECK_EQ_U16(property_lookup_name(u"href"), u"href");
  CHECK_EQ_U16(property_lookup_name(u"xlink:href"), u"href");
  CHECK_EQ_U16(property_lookup_name(u"a:b:c"), u"b:c");
  CHECK_EQ_U16(property_lookup_name(u":empty"), u"empty");

  // The table lookup is case-insensitive unless the element's attribute mode
  // is case-sensitive.
  PropertyDescriptorTable table;
  table.add(PropertyDescriptor{u"value", 100, true});
  table.add(PropertyDescriptor{u"checked", 101, true});
  CHECK(table.size() == 2);
  const PropertyDescriptor* found = table.find(u"VALUE");
  CHECK(found != nullptr && found->dispid == 100 && found->html_owner);
  CHECK(table.find(u"VALUE", true) == nullptr);
  CHECK(table.find(u"value", true) != nullptr);
  CHECK(table.find(u"missing") == nullptr);

  // GetPropDescAndDispIDFromNodeNameNS decision rules.
  PropertyDescriptorTable dom_table;
  dom_table.add(PropertyDescriptor{u"href", 100, true});
  dom_table.add(PropertyDescriptor{u"value", 200, true});
  int expando = 5000;
  DomPropertyLookup plain =
      resolve_dom_property(u"href", false, false, false, dom_table, &expando);
  CHECK(plain.descriptor != nullptr && plain.dispid == 100 && !plain.expando);
  CHECK(expando == 5000);
  // A prefix hides the descriptor but keeps its DISPID.
  DomPropertyLookup prefixed = resolve_dom_property(
      u"xlink:href", false, false, false, dom_table, &expando);
  CHECK(prefixed.descriptor == nullptr && prefixed.dispid == 100 &&
        !prefixed.expando);
  // An explicit namespace argument does the same.
  DomPropertyLookup ns = resolve_dom_property(u"href", false, false, true,
                                              dom_table, &expando);
  CHECK(ns.descriptor == nullptr && ns.dispid == 100 && !ns.expando);
  // Unknown names allocate an expando DISPID.
  DomPropertyLookup unknown = resolve_dom_property(u"data-x", false, false,
                                                   false, dom_table, &expando);
  CHECK(unknown.descriptor == nullptr && unknown.expando &&
        unknown.dispid == 5000);
  CHECK(expando == 5001);
  // Case-sensitive XHTML rejects an uppercase spelling before lookup.
  DomPropertyLookup upper = resolve_dom_property(u"VALUE", true, true, false,
                                                 dom_table, &expando);
  CHECK(upper.descriptor == nullptr && upper.expando && upper.dispid == 5001);
  DomPropertyLookup lower = resolve_dom_property(u"value", true, true, false,
                                                 dom_table, &expando);
  CHECK(lower.descriptor != nullptr && lower.dispid == 200 && !lower.expando);
  // The uppercase rule does not apply outside that path.
  DomPropertyLookup upper_ci = resolve_dom_property(u"VALUE", false, true,
                                                    false, dom_table, &expando);
  CHECK(upper_ci.descriptor != nullptr && upper_ci.dispid == 200);

  // Real subset extracted from edgehtml.i64: CInput::s_classdescText.
  const PropertyDescriptorTable& inputs = html_input_text_property_table();
  CHECK(inputs.size() == 251);
  CHECK(inputs.find(u"type") != nullptr && inputs.find(u"type")->dispid == 2000);
  CHECK(inputs.find(u"checked")->dispid == 2008);
  CHECK(inputs.find(u"indeterminate")->dispid == 2007);
  CHECK(inputs.find(u"readonly")->dispid == 2005);  // case-insensitive
  CHECK(inputs.find(u"readOnly", true) != nullptr);
  CHECK(inputs.find(u"readonly", true) == nullptr);
  CHECK(inputs.find(u"nonexistent") == nullptr);
  // The 0x8001xxxx interface group: 0x80010000 | a low 16-bit interface index.
  CHECK(inputs.find(u"id")->dispid == static_cast<int>(0x800103EAu));
  CHECK(inputs.find(u"class")->dispid == static_cast<int>(0x800103E9u));
  CHECK(inputs.find(u"style")->dispid == static_cast<int>(0x800103EBu));
  CHECK(inputs.find(u"tabindex")->dispid == static_cast<int>(0x8001000Fu));
  CHECK(inputs.find(u"title")->dispid == static_cast<int>(0x80010045u));
  CHECK(inputs.find(u"disabled")->dispid == static_cast<int>(0x8001004Cu));
  CHECK(inputs.find(u"onclick")->dispid == static_cast<int>(0x80011778u));
  // Internal DISPID group (GetInternalNextDispID 0x1807F685C) and the
  // identifier-table split (AddElementToIdentifierTableByDispid 0x1805425B8).
  CHECK(is_internal_dispid(kIdDispId));
  CHECK(is_internal_dispid(kNameDispId));
  CHECK(is_internal_dispid(static_cast<int>(0x80011778u)));
  CHECK(!is_internal_dispid(2000));
  CHECK(!is_internal_dispid(-1));
  CHECK(identifier_kind_for_dispid(kIdDispId) == IdentifierKind::Id);
  CHECK(identifier_kind_for_dispid(kNameDispId) == IdentifierKind::Name);
  CHECK(identifier_kind_for_dispid(static_cast<int>(0x80011778u)) ==
        IdentifierKind::Unique);
  CHECK(is_internal_dispid(inputs.find(u"id")->dispid));
  int input_expando = 9000;
  DomPropertyLookup input_type = resolve_dom_property(
      u"type", false, false, false, inputs, &input_expando);
  CHECK(input_type.descriptor != nullptr && input_type.dispid == 2000);
  DomPropertyLookup upper_type = resolve_dom_property(
      u"TYPE", true, true, false, inputs, &input_expando);
  CHECK(upper_type.descriptor == nullptr && upper_type.expando &&
        upper_type.dispid == 9000);

  // Real subset for CTextArea: the IHTMLTextAreaElement block plus shared
  // input/form entries.
  const PropertyDescriptorTable& textarea = html_textarea_property_table();
  CHECK(textarea.size() == 11);
  CHECK(textarea.find(u"rows")->dispid == 7001);
  CHECK(textarea.find(u"cols")->dispid == 7002);
  CHECK(textarea.find(u"wrap")->dispid == 7003);
  CHECK(textarea.find(u"readonly")->dispid == 7004);
  CHECK(textarea.find(u"maxlength")->dispid == 2003);
  CHECK(textarea.find(u"placeholder")->dispid == 2034);
  CHECK(textarea.find(u"minlength")->dispid == 2044);
  CHECK(textarea.find(u"ROWS") != nullptr);
  CHECK(textarea.find(u"ROWS", true) == nullptr);
  int textarea_expando = 9500;
  DomPropertyLookup textarea_rows = resolve_dom_property(
      u"rows", false, false, false, textarea, &textarea_expando);
  CHECK(textarea_rows.descriptor != nullptr && textarea_rows.dispid == 7001);

  // Real subset for CButton: shared by the tag, submit and reset class
  // descriptors.
  const PropertyDescriptorTable& button = html_button_property_table();
  CHECK(button.size() == 8);
  CHECK(button.find(u"type")->dispid == 2000);
  CHECK(button.find(u"formaction")->dispid == 2036);
  CHECK(button.find(u"formenctype")->dispid == 2037);
  CHECK(button.find(u"formmethod")->dispid == 2038);
  CHECK(button.find(u"formnovalidate")->dispid == 2039);
  CHECK(button.find(u"formtarget")->dispid == 2040);
  CHECK(button.find(u"FORMACTION") != nullptr);
  CHECK(button.find(u"FORMACTION", true) == nullptr);
  int button_expando = 9600;
  DomPropertyLookup button_type = resolve_dom_property(
      u"type", false, false, false, button, &button_expando);
  CHECK(button_type.descriptor != nullptr && button_type.dispid == 2000);

  // Real subset for CAnchorElement.
  const PropertyDescriptorTable& anchor = html_anchor_property_table();
  CHECK(anchor.size() == 23);
  CHECK(anchor.find(u"href") != nullptr && anchor.find(u"href")->dispid == 0);
  CHECK(anchor.find(u"target")->dispid == 1003);
  CHECK(anchor.find(u"rel")->dispid == 1005);
  CHECK(anchor.find(u"Methods")->dispid == 1008);
  CHECK(anchor.find(u"charset")->dispid == 1023);
  CHECK(anchor.find(u"hreflang")->dispid == 1025);
  CHECK(anchor.find(u"download")->dispid == 1028);
  CHECK(anchor.find(u"ping")->dispid == 1029);
  // Owner-0-only entries (VTABLEDESC::SlowGetPropDesc owner enum 0).
  CHECK(anchor.find(u"host")->dispid == 1012);
  CHECK(anchor.find(u"pathname")->dispid == 1014);
  CHECK(anchor.find(u"hash")->dispid == 1018);
  // Property names keep their canonical case; lookup is case-insensitive.
  CHECK(anchor.find(u"methods") != nullptr);
  CHECK(anchor.find(u"methods", true) == nullptr);
  // Real subset for CImgElement.
  const PropertyDescriptorTable& image = html_image_property_table();
  CHECK(image.size() == 30);
  CHECK(image.find(u"alt")->dispid == 1002);
  CHECK(image.find(u"src")->dispid == 1003);
  CHECK(image.find(u"loop")->dispid == 1011);
  CHECK(image.find(u"start")->dispid == 1013);
  CHECK(image.find(u"crossorigin")->dispid == 1160);
  CHECK(image.find(u"srcset")->dispid == 1161);
  CHECK(image.find(u"sizes")->dispid == 1162);
  CHECK(image.find(u"ismap")->dispid == 2002);
  CHECK(image.find(u"usemap")->dispid == 2008);
  CHECK(image.find(u"longdesc")->dispid == 2019);
  CHECK(image.find(u"ismap", true) == nullptr);
  CHECK(image.find(u"isMap", true) != nullptr);
  CHECK(image.find(u"complete")->dispid == 1010);
  CHECK(image.find(u"msPlayToDisabled")->dispid == 1157);
  CHECK(image.find(u"href")->dispid == 2016);
  int anchor_expando = 9700;
  DomPropertyLookup anchor_target = resolve_dom_property(
      u"target", false, false, false, anchor, &anchor_expando);
  CHECK(anchor_target.descriptor != nullptr && anchor_target.dispid == 1003);

  // Real subset for CLinkElement.
  const PropertyDescriptorTable& link = html_link_property_table();
  CHECK(link.size() == 12);
  CHECK(link.find(u"href")->dispid == 1005);
  CHECK(link.find(u"rel")->dispid == 1006);
  CHECK(link.find(u"rev")->dispid == 1007);
  CHECK(link.find(u"type")->dispid == 1008);
  CHECK(link.find(u"media")->dispid == 1016);
  CHECK(link.find(u"target")->dispid == 1017);
  CHECK(link.find(u"charset")->dispid == 1018);
  CHECK(link.find(u"hreflang")->dispid == 1019);
  CHECK(link.find(u"integrity")->dispid == 1020);
  CHECK(link.find(u"crossorigin")->dispid == 1021);
  CHECK(link.find(u"as")->dispid == 1022);
  CHECK(link.find(u"HREF") != nullptr);
  CHECK(link.find(u"HREF", true) == nullptr);
  int link_expando = 9800;
  DomPropertyLookup link_href = resolve_dom_property(
      u"href", false, false, false, link, &link_expando);
  CHECK(link_href.descriptor != nullptr && link_href.dispid == 1005);
  // Unlike the anchor class, the link class's href has a real interface DISPID.
  CHECK(anchor.find(u"href")->dispid == 0);

  // Real subset for CFormElement.
  const PropertyDescriptorTable& form = html_form_property_table();
  CHECK(form.size() == 18);
  CHECK(form.find(u"action")->dispid == 1001);
  CHECK(form.find(u"encType")->dispid == 1003);
  CHECK(form.find(u"method")->dispid == 1004);
  CHECK(form.find(u"target")->dispid == 1006);
  CHECK(form.find(u"accept-charset")->dispid == 1011);
  CHECK(form.find(u"novalidate")->dispid == 1015);
  CHECK(form.find(u"elements")->dispid == 1005);
  CHECK(form.find(u"submit")->dispid == 1009);
  CHECK(form.find(u"length")->dispid == 1500);
  CHECK(form.find(u"enctype") != nullptr);
  CHECK(form.find(u"enctype", true) == nullptr);
  int form_expando = 9900;
  DomPropertyLookup form_method = resolve_dom_property(
      u"method", false, false, false, form, &form_expando);
  CHECK(form_method.descriptor != nullptr && form_method.dispid == 1004);

  // Real subset for COptionElement.
  const PropertyDescriptorTable& option = html_option_property_table();
  CHECK(option.size() == 7);
  CHECK(option.find(u"selected")->dispid == 1001);
  CHECK(option.find(u"value")->dispid == 1002);
  CHECK(option.find(u"label")->dispid == 1007);
  CHECK(option.find(u"SELECTED") != nullptr);
  CHECK(option.find(u"SELECTED", true) == nullptr);

  // Real subset for CScriptElement.
  const PropertyDescriptorTable& script = html_script_property_table();
  CHECK(script.size() == 12);
  CHECK(script.find(u"src")->dispid == 1001);
  CHECK(script.find(u"for")->dispid == 1004);
  CHECK(script.find(u"event")->dispid == 1005);
  CHECK(script.find(u"defer")->dispid == 1007);
  CHECK(script.find(u"type")->dispid == 1009);
  CHECK(script.find(u"charset")->dispid == 1010);
  CHECK(script.find(u"async")->dispid == 1012);
  CHECK(script.find(u"crossorigin")->dispid == 1013);
  CHECK(script.find(u"integrity")->dispid == 1014);
  CHECK(script.find(u"nomodule")->dispid == 1015);
  CHECK(script.find(u"NO_MODULE") == nullptr);  // 'nomodule', not a variant
  CHECK(script.find(u"noModule") != nullptr);
  int script_expando = 9950;
  DomPropertyLookup script_src = resolve_dom_property(
      u"src", false, false, false, script, &script_expando);
  CHECK(script_src.descriptor != nullptr && script_src.dispid == 1001);

  // Real subset for CTable.
  const PropertyDescriptorTable& tbl = html_table_property_table();
  CHECK(tbl.size() == 28);
  CHECK(tbl.find(u"cols")->dispid == 1001);
  CHECK(tbl.find(u"border")->dispid == 1002);
  CHECK(tbl.find(u"rules")->dispid == 1003);
  CHECK(tbl.find(u"frame")->dispid == 1004);
  CHECK(tbl.find(u"cellSpacing")->dispid == 1005);
  CHECK(tbl.find(u"cellPadding")->dispid == 1006);
  CHECK(tbl.find(u"dataPageSize")->dispid == 1017);
  CHECK(tbl.find(u"summary")->dispid == 1039);
  CHECK(tbl.find(u"rows")->dispid == 1016);
  CHECK(tbl.find(u"caption")->dispid == 1025);
  CHECK(tbl.find(u"cells")->dispid == 1037);
  CHECK(tbl.find(u"cellspacing") != nullptr);
  CHECK(tbl.find(u"cellspacing", true) == nullptr);

  // Real subset for CHTML5AttributeSelectorCI: the contiguous 1001..1046 block.
  const PropertyDescriptorTable& sel = html5_attribute_selector_property_table();
  CHECK(sel.size() == 46);
  CHECK(sel.find(u"accept")->dispid == 1001);
  CHECK(sel.find(u"checked")->dispid == 1008);
  CHECK(sel.find(u"http-equiv")->dispid == 1022);
  CHECK(sel.find(u"multiple")->dispid == 1028);
  CHECK(sel.find(u"selected")->dispid == 1039);
  CHECK(sel.find(u"type")->dispid == 1043);
  CHECK(sel.find(u"vlink")->dispid == 1046);
  CHECK(sel.find(u"ACCEPT") != nullptr);
  CHECK(sel.find(u"ACCEPT", true) == nullptr);
  int sel_expando = 9990;
  DomPropertyLookup sel_type = resolve_dom_property(
      u"type", false, false, false, sel, &sel_expando);
  CHECK(sel_type.descriptor != nullptr && sel_type.dispid == 1043);

  // Real subset for CSelectElement (owner-0 VTABLEDESC entries).
  const PropertyDescriptorTable& select = html_select_property_table();
  CHECK(select.size() == 12);
  CHECK(select.find(u"size")->dispid == 1002);
  CHECK(select.find(u"multiple")->dispid == 1003);
  CHECK(select.find(u"options")->dispid == 1005);
  CHECK(select.find(u"selectedIndex")->dispid == 1010);
  CHECK(select.find(u"value")->dispid == 1011);
  CHECK(select.find(u"type")->dispid == 1012);
  CHECK(select.find(u"length")->dispid == 1500);
  CHECK(select.find(u"add")->dispid == 1503);
  CHECK(select.find(u"remove")->dispid == 1504);
  CHECK(select.find(u"namedItem")->dispid == 1506);
  CHECK(select.find(u"SELECTEDINDEX") != nullptr);
  CHECK(select.find(u"SELECTEDINDEX", true) == nullptr);
  int select_expando = 9995;
  DomPropertyLookup select_index = resolve_dom_property(
      u"selectedIndex", false, false, false, select, &select_expando);
  CHECK(select_index.descriptor != nullptr && select_index.dispid == 1010);

  // Real subset for CDocument.
  const PropertyDescriptorTable& document = html_document_property_table();
  CHECK(document.size() == 87);
  CHECK(document.find(u"Script")->dispid == 1001);
  CHECK(document.find(u"all")->dispid == 1003);
  CHECK(document.find(u"body")->dispid == 1004);
  CHECK(document.find(u"title")->dispid == 1012);
  CHECK(document.find(u"URL")->dispid == 1025);
  CHECK(document.find(u"cookie")->dispid == 1030);
  CHECK(document.find(u"write")->dispid == 1054);
  CHECK(document.find(u"getElementById")->dispid == 1088);
  CHECK(document.find(u"documentElement")->dispid == 1075);
  CHECK(document.find(u"documentMode")->dispid == 1104);
  CHECK(document.find(u"GETELEMENTBYID") != nullptr);
  CHECK(document.find(u"GETELEMENTBYID", true) == nullptr);
  int document_expando = 9997;
  DomPropertyLookup document_cookie = resolve_dom_property(
      u"cookie", false, false, false, document, &document_expando);
  CHECK(document_cookie.descriptor != nullptr && document_cookie.dispid == 1030);

  // Real subset for CSVGSVGElement.
  const PropertyDescriptorTable& svg = svg_svg_element_property_table();
  CHECK(svg.size() == 60);
  CHECK(svg.find(u"className")->dispid == 1001);
  CHECK(svg.find(u"getBBox")->dispid == 1004);
  CHECK(svg.find(u"viewBox")->dispid == 1021);
  CHECK(svg.find(u"preserveAspectRatio")->dispid == 1023);
  // An alias pair shares one DISPID.
  CHECK(svg.find(u"base")->dispid == 1032);
  CHECK(svg.find(u"xmlbase")->dispid == 1032);
  CHECK(svg.find(u"width")->dispid == 1055);
  CHECK(svg.find(u"currentScale")->dispid == 1068);
  CHECK(svg.find(u"getElementById")->dispid == 1092);
  CHECK(svg.find(u"VIEWBOX") != nullptr);
  CHECK(svg.find(u"VIEWBOX", true) == nullptr);
  int svg_expando = 9999;
  DomPropertyLookup svg_viewbox = resolve_dom_property(
      u"viewBox", false, false, false, svg, &svg_expando);
  CHECK(svg_viewbox.descriptor != nullptr && svg_viewbox.dispid == 1021);

  // Real subsets for CSVGPathElement and CSVGTextElement.
  const PropertyDescriptorTable& svg_path = svg_path_property_table();
  CHECK(svg_path.size() == 44);
  CHECK(svg_path.find(u"transform")->dispid == 1008);
  CHECK(svg_path.find(u"d")->dispid == 1051);
  CHECK(svg_path.find(u"pathSegList")->dispid == 1052);
  CHECK(svg_path.find(u"createSVGPathSegMovetoAbs")->dispid == 1055);
  CHECK(svg_path.find(u"getTotalLength")->dispid == 1073);
  CHECK(svg_path.find(u"animatedNormalizedPathSegList")->dispid == 1078);
  const PropertyDescriptorTable& svg_text = svg_text_property_table();
  CHECK(svg_text.size() == 36);
  CHECK(svg_text.find(u"getBBox")->dispid == 1004);
  CHECK(svg_text.find(u"textLength")->dispid == 1052);
  CHECK(svg_text.find(u"getComputedTextLength")->dispid == 1055);
  CHECK(svg_text.find(u"x")->dispid == 1070);
  CHECK(svg_text.find(u"rotate")->dispid == 1078);
  // The two tables share their base block but not their specific members.
  CHECK(svg_path.find(u"getTotalLength")->dispid !=
        svg_text.find(u"getComputedTextLength")->dispid);
  CHECK(svg_path.find(u"GETBBOX") != nullptr);
  CHECK(svg_path.find(u"GETBBOX", true) == nullptr);

  // Real subsets for CVideoElement and CAudioElement.
  const PropertyDescriptorTable& video = media_video_property_table();
  CHECK(video.size() == 35);
  CHECK(video.find(u"error")->dispid == 1000);
  CHECK(video.find(u"src")->dispid == 1001);
  CHECK(video.find(u"currentTime")->dispid == 1010);
  CHECK(video.find(u"play")->dispid == 1021);
  CHECK(video.find(u"volume")->dispid == 1024);
  // Alias pairs share one DISPID.
  CHECK(video.find(u"msPlayToDisabled")->dispid == 1033);
  CHECK(video.find(u"x-ms-playtodisabled")->dispid == 1033);
  CHECK(video.find(u"videoWidth")->dispid == 1050);
  CHECK(video.find(u"poster")->dispid == 1052);
  const PropertyDescriptorTable& audio = media_audio_property_table();
  CHECK(audio.size() == 32);
  CHECK(audio.find(u"src")->dispid == 1001);
  CHECK(audio.find(u"play")->dispid == 1021);
  // Audio lacks the video-only members.
  CHECK(audio.find(u"poster") == nullptr);
  CHECK(audio.find(u"videoWidth") == nullptr);
  CHECK(audio.find(u"VIDEOHEIGHT") == nullptr);
  CHECK(video.find(u"VIDEOHEIGHT") != nullptr);

  // Real subsets for the range classes.
  const PropertyDescriptorTable& text_range = text_range_property_table();
  CHECK(text_range.size() == 37);
  CHECK(text_range.find(u"moveToElementText")->dispid == 1001);
  CHECK(text_range.find(u"text")->dispid == 1004);
  CHECK(text_range.find(u"select")->dispid == 1024);
  CHECK(text_range.find(u"execCommand")->dispid == 1033);
  CHECK(text_range.find(u"getBoundingClientRect")->dispid == 1042);
  CHECK(text_range.find(u"collapse")->dispid == 1013);
  const PropertyDescriptorTable& dom_range = dom_range_property_table();
  CHECK(dom_range.size() == 24);
  CHECK(dom_range.find(u"startContainer")->dispid == 1001);
  CHECK(dom_range.find(u"collapsed")->dispid == 1005);
  CHECK(dom_range.find(u"cloneRange")->dispid == 1022);
  CHECK(dom_range.find(u"toString")->dispid == 1023);
  CHECK(dom_range.find(u"TEXTRANGE") == nullptr);
  CHECK(text_range.find(u"TEXTRANGE") == nullptr);
  CHECK(text_range.find(u"TEXT") != nullptr);
  CHECK(text_range.find(u"TEXT", true) == nullptr);

  // Real subsets for the printing helper classes.
  const PropertyDescriptorTable& print_manager = print_manager_property_table();
  CHECK(print_manager.size() == 59);
  CHECK(print_manager.find(u"startDoc")->dispid == 1);
  CHECK(print_manager.find(u"printPage")->dispid == 4);
  CHECK(print_manager.find(u"showPrintDialog")->dispid == 6);
  CHECK(print_manager.find(u"currentPage")->dispid == 15);
  CHECK(print_manager.find(u"copies")->dispid == 19);
  CHECK(print_manager.find(u"startPrint")->dispid == 501);
  CHECK(print_manager.find(u"drawPreviewPage")->dispid == 502);
  CHECK(print_manager.find(u"percentScale")->dispid == 509);
  const PropertyDescriptorTable& template_printer = template_printer_property_table();
  CHECK(template_printer.size() == 50);
  CHECK(template_printer.find(u"startDoc")->dispid == 1);
  CHECK(template_printer.find(u"selection")->dispid == 13);
  // The manager adds the preview/print-task members; the base has none.
  CHECK(template_printer.find(u"startPrint") == nullptr);
  CHECK(template_printer.find(u"drawPreviewPage") == nullptr);
  CHECK(template_printer.find(u"STARTPRINT") == nullptr);
  CHECK(print_manager.find(u"STARTPRINT") != nullptr);

  // Real subsets for four more SVG element classes.
  const PropertyDescriptorTable& tspan = svg_tspan_property_table();
  CHECK(tspan.size() == 29);
  CHECK(tspan.find(u"className")->dispid == 1001);
  CHECK(tspan.find(u"base")->dispid == 1032);
  CHECK(tspan.find(u"textLength")->dispid == 1052);
  CHECK(tspan.find(u"x")->dispid == 1070);
  CHECK(tspan.find(u"rotate")->dispid == 1078);
  CHECK(tspan.find(u"getBBox") == nullptr);
  const PropertyDescriptorTable& text_path = svg_text_path_property_table();
  CHECK(text_path.size() == 28);
  CHECK(text_path.find(u"className")->dispid == 1001);
  CHECK(text_path.find(u"href")->dispid == 1026);
  CHECK(text_path.find(u"selectSubString")->dispid == 1062);
  CHECK(text_path.find(u"startOffset")->dispid == 1070);
  CHECK(text_path.find(u"spacing")->dispid == 1074);
  const PropertyDescriptorTable& svg_rect = svg_rect_property_table();
  CHECK(svg_rect.size() == 26);
  CHECK(svg_rect.find(u"getBBox")->dispid == 1004);
  CHECK(svg_rect.find(u"width")->dispid == 1055);
  CHECK(svg_rect.find(u"rx")->dispid == 1059);
  CHECK(svg_rect.find(u"ry")->dispid == 1061);
  const PropertyDescriptorTable& svg_line = svg_line_property_table();
  CHECK(svg_line.size() == 24);
  CHECK(svg_line.find(u"getBBox")->dispid == 1004);
  CHECK(svg_line.find(u"x1")->dispid == 1051);
  CHECK(svg_line.find(u"y2")->dispid == 1057);
  // The classes share the base SVG block where they have it.
  CHECK(tspan.find(u"base")->dispid == svg_path.find(u"base")->dispid);
  CHECK(svg_rect.find(u"getBBox")->dispid == svg_path.find(u"getBBox")->dispid);
  CHECK(svg_rect.find(u"RX") != nullptr);
  CHECK(svg_rect.find(u"RX", true) == nullptr);

  // Real subsets for four more SVG element classes.
  const PropertyDescriptorTable& convolve = svg_fe_convolve_matrix_property_table();
  CHECK(convolve.size() == 24);
  CHECK(convolve.find(u"base")->dispid == 1032);
  CHECK(convolve.find(u"orderX_Property")->dispid == 1057);
  CHECK(convolve.find(u"preserveAlpha")->dispid == 1069);
  const PropertyDescriptorTable& text_content = svg_text_content_property_table();
  CHECK(text_content.size() == 24);
  CHECK(text_content.find(u"className")->dispid == 1001);
  CHECK(text_content.find(u"focusable")->dispid == 1035);
  CHECK(text_content.find(u"selectSubString")->dispid == 1062);
  const PropertyDescriptorTable& svg_image = svg_image_property_table();
  CHECK(svg_image.size() == 23);
  CHECK(svg_image.find(u"nearestViewportElement")->dispid == 1002);
  CHECK(svg_image.find(u"viewBox")->dispid == 1021);
  CHECK(svg_image.find(u"height")->dispid == 1056);
  const PropertyDescriptorTable& svg_pattern = svg_pattern_property_table();
  CHECK(svg_pattern.size() == 23);
  CHECK(svg_pattern.find(u"className")->dispid == 1001);
  CHECK(svg_pattern.find(u"base")->dispid == 1032);
  CHECK(svg_pattern.find(u"height")->dispid == 1062);
  CHECK(svg_pattern.find(u"HEIGHT") != nullptr);
  CHECK(svg_pattern.find(u"HEIGHT", true) == nullptr);

  // Real subsets for seven DOM event classes.
  {
    const PropertyDescriptorTable& e = svg_zoom_event_property_table();
    CHECK(e.size() == 23);
    CHECK(e.find(u"newTranslate")->dispid == 1280);
    CHECK(e.find(u"bubbles")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = dom_text_event_property_table();
    CHECK(e.size() == 22);
    CHECK(e.find(u"locale")->dispid == 1129);
    CHECK(e.find(u"bubbles")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = dom_composition_event_property_table();
    CHECK(e.size() == 21);
    CHECK(e.find(u"locale")->dispid == 1178);
    CHECK(e.find(u"bubbles")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = dom_mutation_event_property_table();
    CHECK(e.size() == 21);
    CHECK(e.find(u"initMutationEvent")->dispid == 1231);
    CHECK(e.find(u"bubbles")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = dom_storage_event_property_table();
    CHECK(e.size() == 21);
    CHECK(e.find(u"initStorageEvent")->dispid == 1356);
    CHECK(e.find(u"bubbles")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = dom_focus_event_property_table();
    CHECK(e.size() == 20);
    CHECK(e.find(u"initFocusEvent")->dispid == 1252);
    CHECK(e.find(u"bubbles")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = dom_ms_manipulation_event_property_table();
    CHECK(e.size() == 21);
    CHECK(e.find(u"initMSManipulationEvent")->dispid == 1528);
    CHECK(e.find(u"bubbles")->dispid == 1001);
  }

  // Real subsets for six more classes.
  {
    const PropertyDescriptorTable& e = svg_use_property_table();
    CHECK(e.size() == 23);
    CHECK(e.find(u"nearestViewportElement")->dispid == 1002);
    CHECK(e.find(u"href")->dispid == 1026);
    CHECK(e.find(u"animatedInstanceRoot")->dispid == 1060);
  }
  {
    const PropertyDescriptorTable& e = ms_performance_timing_property_table();
    CHECK(e.size() == 22);
    CHECK(e.find(u"navigationStart")->dispid == 1000);
    CHECK(e.find(u"responseStart")->dispid == 1011);
    CHECK(e.find(u"toString")->dispid == 1021);
  }
  {
    const PropertyDescriptorTable& e = svg_a_property_table();
    CHECK(e.size() == 22);
    CHECK(e.find(u"className")->dispid == 1001);
    CHECK(e.find(u"hasExtension")->dispid == 1016);
    CHECK(e.find(u"target")->dispid == 1051);
  }
  {
    const PropertyDescriptorTable& e = attribute_property_table();
    CHECK(e.size() == 21);
    CHECK(e.find(u"nodeName")->dispid == 1000);
    CHECK(e.find(u"lastChild")->dispid == 1010);
    CHECK(e.find(u"cloneNode")->dispid == 1020);
  }
  {
    const PropertyDescriptorTable& e = svg_clip_path_property_table();
    CHECK(e.size() == 21);
    CHECK(e.find(u"className")->dispid == 1001);
    CHECK(e.find(u"systemLanguage")->dispid == 1014);
    CHECK(e.find(u"clipPathUnits")->dispid == 1050);
  }
  {
    const PropertyDescriptorTable& e = svg_marker_property_table();
    CHECK(e.size() == 21);
    CHECK(e.find(u"className")->dispid == 1001);
    CHECK(e.find(u"focusable")->dispid == 1035);
    CHECK(e.find(u"setOrientToAngle")->dispid == 1064);
  }

  // Real subsets for eight SVG element classes.
  {
    const PropertyDescriptorTable& e = svg_defs_property_table();
    CHECK(e.size() == 20);
    CHECK(e.find(u"className")->dispid == 1001);
    CHECK(e.find(u"systemLanguage")->dispid == 1014);
    CHECK(e.find(u"focusable")->dispid == 1035);
  }
  {
    const PropertyDescriptorTable& e = svg_ellipse_property_table();
    CHECK(e.size() == 20);
    CHECK(e.find(u"nearestViewportElement")->dispid == 1002);
    CHECK(e.find(u"hasExtension")->dispid == 1016);
    CHECK(e.find(u"ry")->dispid == 1057);
  }
  {
    const PropertyDescriptorTable& e = svg_foreign_object_property_table();
    CHECK(e.size() == 20);
    CHECK(e.find(u"nearestViewportElement")->dispid == 1002);
    CHECK(e.find(u"hasExtension")->dispid == 1016);
    CHECK(e.find(u"height")->dispid == 1053);
  }
  {
    const PropertyDescriptorTable& e = svg_g_property_table();
    CHECK(e.size() == 20);
    CHECK(e.find(u"className")->dispid == 1001);
    CHECK(e.find(u"systemLanguage")->dispid == 1014);
    CHECK(e.find(u"focusable")->dispid == 1035);
  }
  {
    const PropertyDescriptorTable& e = svg_switch_property_table();
    CHECK(e.size() == 20);
    CHECK(e.find(u"className")->dispid == 1001);
    CHECK(e.find(u"systemLanguage")->dispid == 1014);
    CHECK(e.find(u"focusable")->dispid == 1035);
  }
  {
    const PropertyDescriptorTable& e = svg_circle_property_table();
    CHECK(e.size() == 19);
    CHECK(e.find(u"nearestViewportElement")->dispid == 1002);
    CHECK(e.find(u"systemLanguage")->dispid == 1014);
    CHECK(e.find(u"r")->dispid == 1055);
  }
  {
    const PropertyDescriptorTable& e = svg_filter_property_table();
    CHECK(e.size() == 19);
    CHECK(e.find(u"className")->dispid == 1001);
    CHECK(e.find(u"focusable")->dispid == 1035);
    CHECK(e.find(u"filterResY_Property")->dispid == 1058);
  }
  {
    const PropertyDescriptorTable& e = svg_mask_property_table();
    CHECK(e.size() == 19);
    CHECK(e.find(u"className")->dispid == 1001);
    CHECK(e.find(u"xmlbase")->dispid == 1032);
    CHECK(e.find(u"height")->dispid == 1060);
  }

  // Real subsets for eight more SVG element classes.
  {
    const PropertyDescriptorTable& e = svg_linear_gradient_property_table();
    CHECK(e.size() == 15);
    CHECK(e.find(u"className")->dispid == 1001);
    CHECK(e.find(u"focusable")->dispid == 1035);
    CHECK(e.find(u"y2")->dispid == 1076);
  }
  {
    const PropertyDescriptorTable& e = svg_radial_gradient_property_table();
    CHECK(e.size() == 16);
    CHECK(e.find(u"className")->dispid == 1001);
    CHECK(e.find(u"gradientUnits")->dispid == 1050);
    CHECK(e.find(u"fy")->dispid == 1078);
  }
  {
    const PropertyDescriptorTable& e = svg_matrix_property_table();
    CHECK(e.size() == 17);
    CHECK(e.find(u"a")->dispid == 1000);
    CHECK(e.find(u"translate")->dispid == 1008);
    CHECK(e.find(u"skewY")->dispid == 1016);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_blend_property_table();
    CHECK(e.size() == 13);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"y")->dispid == 1051);
    CHECK(e.find(u"mode")->dispid == 1057);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_color_matrix_property_table();
    CHECK(e.size() == 13);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"y")->dispid == 1051);
    CHECK(e.find(u"values")->dispid == 1057);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_image_property_table();
    CHECK(e.size() == 13);
    CHECK(e.find(u"externalResourcesRequired")->dispid == 1019);
    CHECK(e.find(u"viewportElement")->dispid == 1034);
    CHECK(e.find(u"result")->dispid == 1054);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_offset_property_table();
    CHECK(e.size() == 13);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"y")->dispid == 1051);
    CHECK(e.find(u"dy")->dispid == 1057);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_spot_light_property_table();
    CHECK(e.size() == 13);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"y")->dispid == 1051);
    CHECK(e.find(u"limitingConeAngle")->dispid == 1057);
  }

  // Real subsets for eight more SVG classes.
  {
    const PropertyDescriptorTable& e = svg_element_property_table();
    CHECK(e.size() == 5);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"ownerSVGElement")->dispid == 1033);
    CHECK(e.find(u"focusable")->dispid == 1035);
  }
  {
    const PropertyDescriptorTable& e = svg_style_element_property_table();
    CHECK(e.size() == 9);
    CHECK(e.find(u"xmllang")->dispid == 1017);
    CHECK(e.find(u"ownerSVGElement")->dispid == 1033);
    CHECK(e.find(u"media")->dispid == 1052);
  }
  {
    const PropertyDescriptorTable& e = svg_symbol_element_property_table();
    CHECK(e.size() == 11);
    CHECK(e.find(u"className")->dispid == 1001);
    CHECK(e.find(u"preserveAspectRatio")->dispid == 1023);
    CHECK(e.find(u"focusable")->dispid == 1035);
  }
  {
    const PropertyDescriptorTable& e = svg_view_element_property_table();
    CHECK(e.size() == 10);
    CHECK(e.find(u"externalResourcesRequired")->dispid == 1019);
    CHECK(e.find(u"xmlbase")->dispid == 1032);
    CHECK(e.find(u"viewTarget")->dispid == 1051);
  }
  {
    const PropertyDescriptorTable& e = svg_gradient_element_property_table();
    CHECK(e.size() == 11);
    CHECK(e.find(u"className")->dispid == 1001);
    CHECK(e.find(u"ownerSVGElement")->dispid == 1033);
    CHECK(e.find(u"spreadMethod")->dispid == 1054);
  }
  {
    const PropertyDescriptorTable& e = svg_title_element_property_table();
    CHECK(e.size() == 8);
    CHECK(e.find(u"className")->dispid == 1001);
    CHECK(e.find(u"xmlbase")->dispid == 1032);
    CHECK(e.find(u"focusable")->dispid == 1035);
  }
  {
    const PropertyDescriptorTable& e = svg_script_element_property_table();
    CHECK(e.size() == 8);
    CHECK(e.find(u"externalResourcesRequired")->dispid == 1019);
    CHECK(e.find(u"ownerSVGElement")->dispid == 1033);
    CHECK(e.find(u"type")->dispid == 1051);
  }
  {
    const PropertyDescriptorTable& e = svg_desc_element_property_table();
    CHECK(e.size() == 8);
    CHECK(e.find(u"className")->dispid == 1001);
    CHECK(e.find(u"xmlbase")->dispid == 1032);
    CHECK(e.find(u"focusable")->dispid == 1035);
  }

  // Real subsets for eight more SVG filter classes.
  {
    const PropertyDescriptorTable& e = svg_fe_composite_property_table();
    CHECK(e.size() == 17);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"height")->dispid == 1053);
    CHECK(e.find(u"k4")->dispid == 1061);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_specular_lighting_property_table();
    CHECK(e.size() == 17);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"height")->dispid == 1053);
    CHECK(e.find(u"kernelUnitLengthY_Property")->dispid == 1061);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_turbulence_property_table();
    CHECK(e.size() == 17);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"height")->dispid == 1053);
    CHECK(e.find(u"type")->dispid == 1061);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_diffuse_lighting_property_table();
    CHECK(e.size() == 16);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"height")->dispid == 1053);
    CHECK(e.find(u"kernelUnitLengthY_Property")->dispid == 1060);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_displacement_map_property_table();
    CHECK(e.size() == 15);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"width")->dispid == 1052);
    CHECK(e.find(u"yChannelSelector")->dispid == 1059);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_morphology_property_table();
    CHECK(e.size() == 15);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"width")->dispid == 1052);
    CHECK(e.find(u"radiusY_Property")->dispid == 1059);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_gaussian_blur_property_table();
    CHECK(e.size() == 14);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"width")->dispid == 1052);
    CHECK(e.find(u"stdDeviationY_Property")->dispid == 1058);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_component_transfer_property_table();
    CHECK(e.size() == 11);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"x")->dispid == 1050);
    CHECK(e.find(u"in")->dispid == 1055);
  }

  // Real subsets for eight SVG list/path-segment classes.
  {
    const PropertyDescriptorTable& e = svg_number_list_property_table();
    CHECK(e.size() == 8);
    CHECK(e.find(u"numberOfItems")->dispid == 1000);
    CHECK(e.find(u"insertItemBefore")->dispid == 1004);
    CHECK(e.find(u"appendItem")->dispid == 1007);
  }
  {
    const PropertyDescriptorTable& e = svg_point_list_property_table();
    CHECK(e.size() == 8);
    CHECK(e.find(u"numberOfItems")->dispid == 1000);
    CHECK(e.find(u"insertItemBefore")->dispid == 1004);
    CHECK(e.find(u"appendItem")->dispid == 1007);
  }
  {
    const PropertyDescriptorTable& e = svg_length_list_property_table();
    CHECK(e.size() == 8);
    CHECK(e.find(u"numberOfItems")->dispid == 1000);
    CHECK(e.find(u"insertItemBefore")->dispid == 1004);
    CHECK(e.find(u"appendItem")->dispid == 1007);
  }
  {
    const PropertyDescriptorTable& e = svg_string_list_property_table();
    CHECK(e.size() == 8);
    CHECK(e.find(u"numberOfItems")->dispid == 1000);
    CHECK(e.find(u"insertItemBefore")->dispid == 1004);
    CHECK(e.find(u"appendItem")->dispid == 1007);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_list_property_table();
    CHECK(e.size() == 8);
    CHECK(e.find(u"numberOfItems")->dispid == 1000);
    CHECK(e.find(u"insertItemBefore")->dispid == 1004);
    CHECK(e.find(u"appendItem")->dispid == 1007);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_arc_abs_property_table();
    CHECK(e.size() == 9);
    CHECK(e.find(u"pathSegType")->dispid == 1000);
    CHECK(e.find(u"r1")->dispid == 1022);
    CHECK(e.find(u"sweepFlag")->dispid == 1026);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_arc_rel_property_table();
    CHECK(e.size() == 9);
    CHECK(e.find(u"pathSegType")->dispid == 1000);
    CHECK(e.find(u"r1")->dispid == 1022);
    CHECK(e.find(u"sweepFlag")->dispid == 1026);
  }
  {
    const PropertyDescriptorTable& e = svg_element_instance_property_table();
    CHECK(e.size() == 8);
    CHECK(e.find(u"correspondingElement")->dispid == 1000);
    CHECK(e.find(u"firstChild")->dispid == 1004);
    CHECK(e.find(u"nextSibling")->dispid == 1007);
  }

  // Real subsets for the navigator and seven more path-segment classes.
  {
    const PropertyDescriptorTable& e = navigator_property_table();
    CHECK(e.size() == 20);
    CHECK(e.find(u"appCodeName")->dispid == 1);
    CHECK(e.find(u"toString")->dispid == 11);
    CHECK(e.find(u"userProfile")->dispid == 20);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_curveto_cubic_abs_property_table();
    CHECK(e.size() == 8);
    CHECK(e.find(u"pathSegType")->dispid == 1000);
    CHECK(e.find(u"x1")->dispid == 1022);
    CHECK(e.find(u"y2")->dispid == 1025);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_curveto_cubic_rel_property_table();
    CHECK(e.size() == 8);
    CHECK(e.find(u"pathSegType")->dispid == 1000);
    CHECK(e.find(u"x1")->dispid == 1022);
    CHECK(e.find(u"y2")->dispid == 1025);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_curveto_quadratic_abs_property_table();
    CHECK(e.size() == 6);
    CHECK(e.find(u"pathSegType")->dispid == 1000);
    CHECK(e.find(u"y")->dispid == 1021);
    CHECK(e.find(u"y1")->dispid == 1023);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_curveto_quadratic_rel_property_table();
    CHECK(e.size() == 6);
    CHECK(e.find(u"pathSegType")->dispid == 1000);
    CHECK(e.find(u"y")->dispid == 1021);
    CHECK(e.find(u"y1")->dispid == 1023);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_lineto_abs_property_table();
    CHECK(e.size() == 4);
    CHECK(e.find(u"pathSegType")->dispid == 1000);
    CHECK(e.find(u"x")->dispid == 1020);
    CHECK(e.find(u"y")->dispid == 1021);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_lineto_rel_property_table();
    CHECK(e.size() == 4);
    CHECK(e.find(u"pathSegType")->dispid == 1000);
    CHECK(e.find(u"x")->dispid == 1020);
    CHECK(e.find(u"y")->dispid == 1021);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_moveto_abs_property_table();
    CHECK(e.size() == 4);
    CHECK(e.find(u"pathSegType")->dispid == 1000);
    CHECK(e.find(u"x")->dispid == 1020);
    CHECK(e.find(u"y")->dispid == 1021);
  }

  // Real subsets for eight further classes.
  {
    const PropertyDescriptorTable& e = options_holder_property_table();
    CHECK(e.size() == 19);
    CHECK(e.find(u"document")->dispid == 1503);
    CHECK(e.find(u"findText")->dispid == 1512);
    CHECK(e.find(u"secureConnectionInfo")->dispid == 1521);
  }
  {
    const PropertyDescriptorTable& e = stylesheet_property_table();
    CHECK(e.size() == 19);
    CHECK(e.find(u"title")->dispid == 1001);
    CHECK(e.find(u"addRule")->dispid == 1010);
    CHECK(e.find(u"isPrefAlternate")->dispid == 1152);
  }
  {
    const PropertyDescriptorTable& e = html_selection_property_table();
    CHECK(e.size() == 16);
    CHECK(e.find(u"anchorNode")->dispid == 1001);
    CHECK(e.find(u"selectAllChildren")->dispid == 1009);
    CHECK(e.find(u"toString")->dispid == 1016);
  }
  {
    const PropertyDescriptorTable& e = area_element_property_table();
    CHECK(e.size() == 15);
    CHECK(e.find(u"shape")->dispid == 1001);
    CHECK(e.find(u"pathname")->dispid == 1009);
    CHECK(e.find(u"ping")->dispid == 1018);
  }
  {
    const PropertyDescriptorTable& e = html_dialog_property_table();
    CHECK(e.size() == 15);
    CHECK(e.find(u"dialogArguments")->dispid == 25000);
    CHECK(e.find(u"minimize")->dispid == 25008);
    CHECK(e.find(u"unadorned")->dispid == 25016);
  }
  {
    const PropertyDescriptorTable& e = screen_property_table();
    CHECK(e.size() == 14);
    CHECK(e.find(u"colorDepth")->dispid == 1001);
    CHECK(e.find(u"fontSmoothingEnabled")->dispid == 1008);
    CHECK(e.find(u"systemYDPI")->dispid == 1014);
  }
  {
    const PropertyDescriptorTable& e = location_property_table();
    CHECK(e.size() == 11);
    CHECK(e.find(u"protocol")->dispid == 1);
    CHECK(e.find(u"search")->dispid == 6);
    CHECK(e.find(u"toString")->dispid == 11);
  }
  {
    const PropertyDescriptorTable& e = marquee_property_table();
    CHECK(e.size() == 10);
    CHECK(e.find(u"scrollDelay")->dispid == 6000);
    CHECK(e.find(u"vspace")->dispid == 6005);
    CHECK(e.find(u"stop")->dispid == 6011);
  }

  // Real subsets for eight more classes.
  {
    const PropertyDescriptorTable& e = table_cell_property_table();
    CHECK(e.size() == 9);
    CHECK(e.find(u"rowSpan")->dispid == 2001);
    CHECK(e.find(u"axis")->dispid == 2005);
    CHECK(e.find(u"scope")->dispid == 2009);
  }
  {
    const PropertyDescriptorTable& e = text_node_property_table();
    CHECK(e.size() == 9);
    CHECK(e.find(u"data")->dispid == 1000);
    CHECK(e.find(u"substringData")->dispid == 1004);
    CHECK(e.find(u"replaceData")->dispid == 1008);
  }
  {
    const PropertyDescriptorTable& e = comment_element_property_table();
    CHECK(e.size() == 9);
    CHECK(e.find(u"text")->dispid == 1001);
    CHECK(e.find(u"substringData")->dispid == 1005);
    CHECK(e.find(u"replaceData")->dispid == 1009);
  }
  {
    const PropertyDescriptorTable& e = ops_profile_property_table();
    CHECK(e.size() == 9);
    CHECK(e.find(u"addRequest")->dispid == 1);
    CHECK(e.find(u"setAttribute")->dispid == 5);
    CHECK(e.find(u"doWriteRequest")->dispid == 9);
  }
  {
    const PropertyDescriptorTable& e = table_row_property_table();
    CHECK(e.size() == 7);
    CHECK(e.find(u"rowIndex")->dispid == 1000);
    CHECK(e.find(u"insertCell")->dispid == 1003);
    CHECK(e.find(u"chOff")->dispid == 1010);
  }
  {
    const PropertyDescriptorTable& e = storage_property_table();
    CHECK(e.size() == 7);
    CHECK(e.find(u"length")->dispid == 1001);
    CHECK(e.find(u"setItem")->dispid == 1004);
    CHECK(e.find(u"clear")->dispid == 1007);
  }
  {
    const PropertyDescriptorTable& e = rules_applied_collection_property_table();
    CHECK(e.size() == 7);
    CHECK(e.find(u"length")->dispid == 1001);
    CHECK(e.find(u"propertyCount")->dispid == 1004);
    CHECK(e.find(u"propertyInheritedTraceLength")->dispid == 1007);
  }
  {
    const PropertyDescriptorTable& e = traversal_node_iterator_property_table();
    CHECK(e.size() == 7);
    CHECK(e.find(u"root")->dispid == 1000);
    CHECK(e.find(u"expandEntityReferences")->dispid == 1003);
    CHECK(e.find(u"detach")->dispid == 1012);
  }

  // Real subsets for eight smaller classes.
  {
    const PropertyDescriptorTable& e = data_transfer_property_table();
    CHECK(e.size() == 5);
    CHECK(e.find(u"setData")->dispid == 1001);
    CHECK(e.find(u"clearData")->dispid == 1003);
    CHECK(e.find(u"effectAllowed")->dispid == 1005);
  }
  {
    const PropertyDescriptorTable& e = element_collection_property_table();
    CHECK(e.size() == 5);
    CHECK(e.find(u"length")->dispid == 1500);
    CHECK(e.find(u"tags")->dispid == 1502);
    CHECK(e.find(u"namedItem")->dispid == 1506);
  }
  {
    const PropertyDescriptorTable& e = track_element_property_table();
    CHECK(e.size() == 5);
    CHECK(e.find(u"kind")->dispid == 1000);
    CHECK(e.find(u"srclang")->dispid == 1002);
    CHECK(e.find(u"default")->dispid == 1004);
  }
  {
    const PropertyDescriptorTable& e = om_rect_property_table();
    CHECK(e.size() == 4);
    CHECK(e.find(u"left")->dispid == 1001);
    CHECK(e.find(u"right")->dispid == 1003);
    CHECK(e.find(u"bottom")->dispid == 1004);
  }
  {
    const PropertyDescriptorTable& e = om_history_property_table();
    CHECK(e.size() == 4);
    CHECK(e.find(u"length")->dispid == 1);
    CHECK(e.find(u"forward")->dispid == 3);
    CHECK(e.find(u"go")->dispid == 4);
  }
  {
    const PropertyDescriptorTable& e = param_element_property_table();
    CHECK(e.size() == 4);
    CHECK(e.find(u"name")->dispid == 1001);
    CHECK(e.find(u"type")->dispid == 1003);
    CHECK(e.find(u"valueType")->dispid == 1004);
  }
  {
    const PropertyDescriptorTable& e = span_element_property_table();
    CHECK(e.size() == 3);
    CHECK(e.find(u"nofocusrect")->dispid == 1000);
    CHECK(e.find(u"cite")->dispid == 1001);
    CHECK(e.find(u"dateTime")->dispid == 1002);
  }
  {
    const PropertyDescriptorTable& e = style_element_property_table();
    CHECK(e.size() == 3);
    CHECK(e.find(u"type")->dispid == 1002);
    CHECK(e.find(u"styleSheet")->dispid == 1004);
    CHECK(e.find(u"media")->dispid == 1006);
  }

  // Real subsets for eight more classes.
  {
    const PropertyDescriptorTable& e = body_element_property_table();
    CHECK(e.size() == 6);
    CHECK(e.find(u"link")->dispid == 2010);
    CHECK(e.find(u"createTextRange")->dispid == 2013);
    CHECK(e.find(u"marginHeight")->dispid == 2015);
  }
  {
    const PropertyDescriptorTable& e = meta_element_property_table();
    CHECK(e.size() == 6);
    CHECK(e.find(u"http-equiv")->dispid == 1001);
    CHECK(e.find(u"url")->dispid == 1003);
    CHECK(e.find(u"scheme")->dispid == 1020);
  }
  {
    const PropertyDescriptorTable& e = document_type_property_table();
    CHECK(e.size() == 6);
    CHECK(e.find(u"name")->dispid == 1000);
    CHECK(e.find(u"publicId")->dispid == 1003);
    CHECK(e.find(u"internalSubset")->dispid == 1005);
  }
  {
    const PropertyDescriptorTable& e = frame_set_site_property_table();
    CHECK(e.size() == 6);
    CHECK(e.find(u"rows")->dispid == 1000);
    CHECK(e.find(u"borderColor")->dispid == 1003);
    CHECK(e.find(u"frameSpacing")->dispid == 1005);
  }
  {
    const PropertyDescriptorTable& e = source_element_property_table();
    CHECK(e.size() == 6);
    CHECK(e.find(u"src")->dispid == 1000);
    CHECK(e.find(u"msKeySystem")->dispid == 1003);
    CHECK(e.find(u"sizes")->dispid == 1005);
  }
  {
    const PropertyDescriptorTable& e = table_section_property_table();
    CHECK(e.size() == 6);
    CHECK(e.find(u"rows")->dispid == 1000);
    CHECK(e.find(u"moveRow")->dispid == 1003);
    CHECK(e.find(u"chOff")->dispid == 1005);
  }
  {
    const PropertyDescriptorTable& e = selection_object_property_table();
    CHECK(e.size() == 6);
    CHECK(e.find(u"createRange")->dispid == 1001);
    CHECK(e.find(u"type")->dispid == 1004);
    CHECK(e.find(u"typeDetail")->dispid == 1006);
  }
  {
    const PropertyDescriptorTable& e = rules_applied_property_table();
    CHECK(e.size() == 6);
    CHECK(e.find(u"element")->dispid == 1001);
    CHECK(e.find(u"propertyIsInline")->dispid == 1004);
    CHECK(e.find(u"hasInheritableProperty")->dispid == 1006);
  }

  // Real subsets for eight more classes.
  {
    const PropertyDescriptorTable& e = html_popup_property_table();
    CHECK(e.size() == 4);
    CHECK(e.find(u"show")->dispid == 27001);
    CHECK(e.find(u"document")->dispid == 27003);
    CHECK(e.find(u"isOpen")->dispid == 27004);
  }
  {
    const PropertyDescriptorTable& e = html_stylesheet_rules_applied_collection_property_table();
    CHECK(e.size() == 4);
    CHECK(e.find(u"length")->dispid == 1001);
    CHECK(e.find(u"propertyAppliedTrace")->dispid == 1004);
    CHECK(e.find(u"propertyAppliedTraceLength")->dispid == 1005);
  }
  {
    const PropertyDescriptorTable& e = web_geolocation_property_table();
    CHECK(e.size() == 3);
    CHECK(e.find(u"getCurrentPosition")->dispid == 1001);
    CHECK(e.find(u"watchPosition")->dispid == 1002);
    CHECK(e.find(u"clearWatch")->dispid == 1003);
  }
  {
    const PropertyDescriptorTable& e = time_ranges_property_table();
    CHECK(e.size() == 3);
    CHECK(e.find(u"length")->dispid == 1000);
    CHECK(e.find(u"start")->dispid == 1001);
    CHECK(e.find(u"end")->dispid == 1002);
  }
  {
    const PropertyDescriptorTable& e = ms_performance_property_table();
    CHECK(e.size() == 3);
    CHECK(e.find(u"navigation")->dispid == 1000);
    CHECK(e.find(u"timing")->dispid == 1001);
    CHECK(e.find(u"toString")->dispid == 1002);
  }
  {
    const PropertyDescriptorTable& e = ms_performance_navigation_property_table();
    CHECK(e.size() == 3);
    CHECK(e.find(u"type")->dispid == 1000);
    CHECK(e.find(u"redirectCount")->dispid == 1001);
    CHECK(e.find(u"toString")->dispid == 1002);
  }
  {
    const PropertyDescriptorTable& e = label_element_property_table();
    CHECK(e.size() == 3);
    CHECK(e.find(u"for")->dispid == 1000);
    CHECK(e.find(u"htmlFor")->dispid == 1000);
    CHECK(e.find(u"form")->dispid == 1002);
  }
  {
    const PropertyDescriptorTable& e = table_col_property_table();
    CHECK(e.size() == 3);
    CHECK(e.find(u"span")->dispid == 1001);
    CHECK(e.find(u"ch")->dispid == 1002);
    CHECK(e.find(u"chOff")->dispid == 1003);
  }

  // Real subsets for eight more classes.
  {
    const PropertyDescriptorTable& e = base_element_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"href")->dispid == 1003);
    CHECK(e.find(u"target")->dispid == 1004);
    CHECK(e.find(u"target")->dispid == 1004);
  }
  {
    const PropertyDescriptorTable& e = generic_element_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"recordset")->dispid == 1001);
    CHECK(e.find(u"namedRecordset")->dispid == 1002);
    CHECK(e.find(u"namedRecordset")->dispid == 1002);
  }
  {
    const PropertyDescriptorTable& e = block_element_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"cite")->dispid == 1001);
    CHECK(e.find(u"width")->dispid == 1002);
    CHECK(e.find(u"width")->dispid == 1002);
  }
  {
    const PropertyDescriptorTable& e = header_element_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"cite")->dispid == 1001);
    CHECK(e.find(u"width")->dispid == 1002);
    CHECK(e.find(u"width")->dispid == 1002);
  }
  {
    const PropertyDescriptorTable& e = o_list_element_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"compact")->dispid == 1001);
    CHECK(e.find(u"start")->dispid == 1003);
    CHECK(e.find(u"start")->dispid == 1003);
  }
  {
    const PropertyDescriptorTable& e = para_element_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"cite")->dispid == 1001);
    CHECK(e.find(u"width")->dispid == 1002);
    CHECK(e.find(u"width")->dispid == 1002);
  }
  {
    const PropertyDescriptorTable& e = phrase_element_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"cite")->dispid == 1001);
    CHECK(e.find(u"dateTime")->dispid == 1002);
    CHECK(e.find(u"dateTime")->dispid == 1002);
  }
  {
    const PropertyDescriptorTable& e = processing_instruction_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"target")->dispid == 1000);
    CHECK(e.find(u"data")->dispid == 1001);
    CHECK(e.find(u"data")->dispid == 1001);
  }

  // Real subsets for eight more classes.
  {
    const PropertyDescriptorTable& e = dom_progress_event_property_table();
    CHECK(e.size() == 19);
    CHECK(e.find(u"bubbles")->dispid == 1001);
    CHECK(e.find(u"preventDefault")->dispid == 1010);
    CHECK(e.find(u"initProgressEvent")->dispid == 1554);
  }
  {
    const PropertyDescriptorTable& e = svg_polyline_property_table();
    CHECK(e.size() == 18);
    CHECK(e.find(u"nearestViewportElement")->dispid == 1002);
    CHECK(e.find(u"systemLanguage")->dispid == 1014);
    CHECK(e.find(u"animatedPoints")->dispid == 1052);
  }
  {
    const PropertyDescriptorTable& e = svg_polygon_property_table();
    CHECK(e.size() == 18);
    CHECK(e.find(u"nearestViewportElement")->dispid == 1002);
    CHECK(e.find(u"systemLanguage")->dispid == 1014);
    CHECK(e.find(u"animatedPoints")->dispid == 1052);
  }
  {
    const PropertyDescriptorTable& e = dom_ui_event_property_table();
    CHECK(e.size() == 18);
    CHECK(e.find(u"bubbles")->dispid == 1001);
    CHECK(e.find(u"preventDefault")->dispid == 1010);
    CHECK(e.find(u"initUIEvent")->dispid == 1028);
  }
  {
    const PropertyDescriptorTable& e = dom_ms_transition_event_property_table();
    CHECK(e.size() == 18);
    CHECK(e.find(u"bubbles")->dispid == 1001);
    CHECK(e.find(u"preventDefault")->dispid == 1010);
    CHECK(e.find(u"initMSTransitionEvent")->dispid == 1478);
  }
  {
    const PropertyDescriptorTable& e = dom_ms_animation_event_property_table();
    CHECK(e.size() == 18);
    CHECK(e.find(u"bubbles")->dispid == 1001);
    CHECK(e.find(u"preventDefault")->dispid == 1010);
    CHECK(e.find(u"initMSAnimationEvent")->dispid == 1503);
  }
  {
    const PropertyDescriptorTable& e = dom_site_mode_event_property_table();
    CHECK(e.size() == 17);
    CHECK(e.find(u"bubbles")->dispid == 1001);
    CHECK(e.find(u"initEvent")->dispid == 1009);
    CHECK(e.find(u"actionURL")->dispid == 1302);
  }
  {
    const PropertyDescriptorTable& e = dom_custom_event_property_table();
    CHECK(e.size() == 17);
    CHECK(e.find(u"bubbles")->dispid == 1001);
    CHECK(e.find(u"initEvent")->dispid == 1009);
    CHECK(e.find(u"initCustomEvent")->dispid == 1202);
  }

  // Real subsets for eight more classes.
  {
    const PropertyDescriptorTable& e = dom_close_event_property_table();
    CHECK(e.size() == 17);
    CHECK(e.find(u"bubbles")->dispid == 1001);
    CHECK(e.find(u"initEvent")->dispid == 1009);
    CHECK(e.find(u"initCloseEvent")->dispid == 1529);
  }
  {
    const PropertyDescriptorTable& e = dom_before_unload_event_property_table();
    CHECK(e.size() == 16);
    CHECK(e.find(u"bubbles")->dispid == 1001);
    CHECK(e.find(u"initEvent")->dispid == 1009);
    CHECK(e.find(u"returnValue")->dispid == 1376);
  }
  {
    const PropertyDescriptorTable& e = dom_event_property_table();
    CHECK(e.size() == 15);
    CHECK(e.find(u"bubbles")->dispid == 1001);
    CHECK(e.find(u"type")->dispid == 1008);
    CHECK(e.find(u"srcElement")->dispid == 1015);
  }
  {
    const PropertyDescriptorTable& e = traversal_tree_walker_property_table();
    CHECK(e.size() == 12);
    CHECK(e.find(u"root")->dispid == 1000);
    CHECK(e.find(u"firstChild")->dispid == 1022);
    CHECK(e.find(u"nextNode")->dispid == 1027);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_func_r_property_table();
    CHECK(e.size() == 12);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"tableValues")->dispid == 1051);
    CHECK(e.find(u"offset")->dispid == 1057);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_func_g_property_table();
    CHECK(e.size() == 12);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"tableValues")->dispid == 1051);
    CHECK(e.find(u"offset")->dispid == 1057);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_func_b_property_table();
    CHECK(e.size() == 12);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"tableValues")->dispid == 1051);
    CHECK(e.find(u"offset")->dispid == 1057);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_func_a_property_table();
    CHECK(e.size() == 12);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"tableValues")->dispid == 1051);
    CHECK(e.find(u"offset")->dispid == 1057);
  }

  // Real subsets for eight more classes.
  {
    const PropertyDescriptorTable& e = svg_fe_tile_property_table();
    CHECK(e.size() == 11);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"x")->dispid == 1050);
    CHECK(e.find(u"in")->dispid == 1055);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_merge_property_table();
    CHECK(e.size() == 10);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"x")->dispid == 1050);
    CHECK(e.find(u"result")->dispid == 1054);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_flood_property_table();
    CHECK(e.size() == 10);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"x")->dispid == 1050);
    CHECK(e.find(u"result")->dispid == 1054);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_point_light_property_table();
    CHECK(e.size() == 8);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"focusable")->dispid == 1035);
    CHECK(e.find(u"z")->dispid == 1052);
  }
  {
    const PropertyDescriptorTable& e = svg_stop_element_property_table();
    CHECK(e.size() == 7);
    CHECK(e.find(u"className")->dispid == 1001);
    CHECK(e.find(u"ownerSVGElement")->dispid == 1033);
    CHECK(e.find(u"offset")->dispid == 1050);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_distant_light_property_table();
    CHECK(e.size() == 7);
    CHECK(e.find(u"base")->dispid == 1032);
    CHECK(e.find(u"viewportElement")->dispid == 1034);
    CHECK(e.find(u"elevation")->dispid == 1051);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_curveto_cubic_smooth_rel_property_table();
    CHECK(e.size() == 6);
    CHECK(e.find(u"pathSegType")->dispid == 1000);
    CHECK(e.find(u"y")->dispid == 1021);
    CHECK(e.find(u"y2")->dispid == 1023);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_curveto_cubic_smooth_abs_property_table();
    CHECK(e.size() == 6);
    CHECK(e.find(u"pathSegType")->dispid == 1000);
    CHECK(e.find(u"y")->dispid == 1021);
    CHECK(e.find(u"y2")->dispid == 1023);
  }

  // Real subsets for twelve more classes.
  {
    const PropertyDescriptorTable& e = svg_length_property_table();
    CHECK(e.size() == 6);
    CHECK(e.find(u"convertToSpecifiedUnits")->dispid == 1005);
  }
  {
    const PropertyDescriptorTable& e = svg_fe_merge_node_property_table();
    CHECK(e.size() == 6);
    CHECK(e.find(u"in")->dispid == 1050);
  }
  {
    const PropertyDescriptorTable& e = svg_angle_property_table();
    CHECK(e.size() == 6);
    CHECK(e.find(u"convertToSpecifiedUnits")->dispid == 1005);
  }
  {
    const PropertyDescriptorTable& e = areas_collection_property_table();
    CHECK(e.size() == 6);
    CHECK(e.find(u"namedItem")->dispid == 1506);
  }
  {
    const PropertyDescriptorTable& e = svg_metadata_element_property_table();
    CHECK(e.size() == 5);
    CHECK(e.find(u"focusable")->dispid == 1035);
  }
  {
    const PropertyDescriptorTable& e = svg_rect_object_property_table();
    CHECK(e.size() == 4);
    CHECK(e.find(u"height")->dispid == 1003);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_moveto_rel_property_table();
    CHECK(e.size() == 4);
    CHECK(e.find(u"y")->dispid == 1021);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_curveto_quadratic_smooth_rel_property_table();
    CHECK(e.size() == 4);
    CHECK(e.find(u"y")->dispid == 1021);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_curveto_quadratic_smooth_abs_property_table();
    CHECK(e.size() == 4);
    CHECK(e.find(u"y")->dispid == 1021);
  }
  {
    const PropertyDescriptorTable& e = attr_collectionator_property_table();
    CHECK(e.size() == 4);
    CHECK(e.find(u"removeNamedItem")->dispid == 1503);
  }
  {
    const PropertyDescriptorTable& e = svg_point_property_table();
    CHECK(e.size() == 3);
    CHECK(e.find(u"matrixTransform")->dispid == 1002);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_lineto_vertical_rel_property_table();
    CHECK(e.size() == 3);
    CHECK(e.find(u"y")->dispid == 1020);
  }

  // Real subsets for twelve more classes.
  {
    const PropertyDescriptorTable& e = web_geoposition_error_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"message")->dispid == 1002);
  }
  {
    const PropertyDescriptorTable& e = web_geoposition_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"timestamp")->dispid == 1002);
  }
  {
    const PropertyDescriptorTable& e = stylesheet_rule_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"readOnly")->dispid == 1002);
  }
  {
    const PropertyDescriptorTable& e = stylesheet_page_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"pseudoClass")->dispid == 1002);
  }
  {
    const PropertyDescriptorTable& e = svg_preserve_aspect_ratio_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"meetOrSlice")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_close_path_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"pathSegTypeAsLetter")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"pathSegTypeAsLetter")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = svg_element_instance_list_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"item")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = svg_animated_transform_list_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"animVal")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = svg_animated_string_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"animVal")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = svg_animated_rect_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"animVal")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = svg_animated_preserve_aspect_ratio_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"animVal")->dispid == 1001);
  }

  // Real subsets for twelve more classes.
  {
    const PropertyDescriptorTable& e = svg_animated_number_list_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"animVal")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = svg_animated_number_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"animVal")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = svg_animated_length_list_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"animVal")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = svg_animated_length_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"animVal")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = svg_animated_integer_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"animVal")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = svg_animated_enumeration_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"animVal")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = svg_animated_boolean_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"animVal")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = svg_animated_angle_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"animVal")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = progress_element_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"position")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = font_size_options_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"forFont")->dispid == 1503);
  }
  {
    const PropertyDescriptorTable& e = dom_exception_property_table();
    CHECK(e.size() == 2);
    CHECK(e.find(u"message")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = u_list_element_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"compact")->dispid == 1001);
  }

  // Real subsets for twelve more classes.
  {
    const PropertyDescriptorTable& e = svg_path_seg_lineto_vertical_abs_property_table();
    CHECK(e.size() == 3);
    CHECK(e.find(u"y")->dispid == 1020);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_lineto_horizontal_rel_property_table();
    CHECK(e.size() == 3);
    CHECK(e.find(u"x")->dispid == 1020);
  }
  {
    const PropertyDescriptorTable& e = svg_path_seg_lineto_horizontal_abs_property_table();
    CHECK(e.size() == 3);
    CHECK(e.find(u"x")->dispid == 1020);
  }
  {
    const PropertyDescriptorTable& e = dom_implementation_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"hasFeature")->dispid == 1000);
  }
  {
    const PropertyDescriptorTable& e = dom_parser_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"parseFromString")->dispid == 1000);
  }
  {
    const PropertyDescriptorTable& e = dom_xml_serializer_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"serializeToString")->dispid == 1000);
  }
  {
    const PropertyDescriptorTable& e = dom_children_collection_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"length")->dispid == 1500);
  }
  {
    const PropertyDescriptorTable& e = static_node_list_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"length")->dispid == 1500);
  }
  {
    const PropertyDescriptorTable& e = stylesheet_array_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"length")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = stylesheet_page_array_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"length")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = stylesheet_rule_array_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"length")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = om_rect_collection_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"length")->dispid == 1500);
  }

  // Real subsets for the last eleven classdescs.
  {
    const PropertyDescriptorTable& e = svg_number_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"value")->dispid == 1000);
  }
  {
    const PropertyDescriptorTable& e = map_element_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"areas")->dispid == 1002);
  }
  {
    const PropertyDescriptorTable& e = ms_html_web_view_element_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"src")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = list_element_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"compact")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = li_element_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"value")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = html_element_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"version")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = head_element_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"profile")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = hr_element_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"noShade")->dispid == 1001);
  }
  {
    const PropertyDescriptorTable& e = font_name_options_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"length")->dispid == 1501);
  }
  {
    const PropertyDescriptorTable& e = div_element_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"nofocusrect")->dispid == 1000);
  }
  {
    const PropertyDescriptorTable& e = d_list_element_property_table();
    CHECK(e.size() == 1);
    CHECK(e.find(u"compact")->dispid == 1001);
  }

  // Every CInput variant classdesc (Btn, Checkbox, File, Hidden, Image,
  // Password, Range, Reset, Submit and Text) resolves this same 38-entry set,
  // and all of it is in the shipped input table (§159).
  const std::pair<const char16_t*, int> input_variant_entries[] = {
      {u"type", 2000},
      {u"status", 2001},
      {u"size", 2002},
      {u"maxLength", 2003},
      {u"select", 2004},
      {u"readOnly", 2005},
      {u"createTextRange", 2006},
      {u"indeterminate", 2007},
      {u"checked", 2008},
      {u"defaultChecked", 2008},
      {u"alt", 2010},
      {u"src", 2011},
      {u"border", 2012},
      {u"vspace", 2013},
      {u"hspace", 2014},
      {u"lowsrc", 2015},
      {u"vrml", 2016},
      {u"dynsrc", 2017},
      {u"complete", 2018},
      {u"loop", 2019},
      {u"start", 2020},
      {u"cache", 2021},
      {u"accept", 2022},
      {u"useMap", 2023},
      {u"min", 2028},
      {u"max", 2029},
      {u"step", 2030},
      {u"placeholder", 2034},
      {u"pattern", 2035},
      {u"formaction", 2036},
      {u"formenctype", 2037},
      {u"formmethod", 2038},
      {u"formnovalidate", 2039},
      {u"formtarget", 2040},
      {u"list", 2041},
      {u"multiple", 2042},
      {u"webkitdirectory", 2043},
      {u"minLength", 2044}};
  for (const auto& entry : input_variant_entries)
    CHECK(inputs.find(entry.first) != nullptr &&
          inputs.find(entry.first)->dispid == entry.second);
  // The three CButton classdescs resolve these 8 entries.
  const std::pair<const char16_t*, int> button_variant_entries[] = {
      {u"type", 2000}, {u"formaction", 2036}, {u"formenctype", 2037},
      {u"formmethod", 2038}, {u"formnovalidate", 2039}, {u"formtarget", 2040},
      {u"status", 8001}, {u"createTextRange", 8002}};
  for (const auto& entry : button_variant_entries)
    CHECK(button.find(entry.first) != nullptr &&
          button.find(entry.first)->dispid == entry.second);

  // Real subset for CWindow / COmWindowProxy (identical tables).
  const PropertyDescriptorTable& window = window_property_table();
  CHECK(window.size() == 58);
  CHECK(window.find(u"history")->dispid == 2);
  CHECK(window.find(u"location")->dispid == 14);
  CHECK(window.find(u"length")->dispid == 1001);
  CHECK(window.find(u"setTimeout")->dispid == 1103);
  CHECK(window.find(u"document")->dispid == 1151);
  CHECK(window.find(u"screen")->dispid == 1156);
  CHECK(window.find(u"postMessage")->dispid == 1196);
  CHECK(window.find(u"performance")->dispid == 1203);
  CHECK(window.find(u"SETTIMEOUT") != nullptr);
  CHECK(window.find(u"SETTIMEOUT", true) == nullptr);
  int window_expando = 9998;
  DomPropertyLookup window_location = resolve_dom_property(
      u"location", false, false, false, window, &window_expando);
  CHECK(window_location.descriptor != nullptr && window_location.dispid == 14);

  // Real subset for CEventObj.
  const PropertyDescriptorTable& evt = event_object_property_table();
  CHECK(evt.size() == 51);
  CHECK(evt.find(u"srcElement")->dispid == 1001);
  CHECK(evt.find(u"altKey")->dispid == 1002);
  CHECK(evt.find(u"keyCode")->dispid == 1011);
  CHECK(evt.find(u"type")->dispid == 1013);
  CHECK(evt.find(u"clientX")->dispid == 1020);
  CHECK(evt.find(u"wheelDelta")->dispid == 1051);
  CHECK(evt.find(u"url")->dispid == 1052);
  CHECK(evt.find(u"origin")->dispid == 1053);
  CHECK(evt.find(u"buttonID")->dispid == 1057);
  CHECK(evt.find(u"SRCELEMENT") != nullptr);
  CHECK(evt.find(u"SRCELEMENT", true) == nullptr);
  int evt_expando = 9996;
  DomPropertyLookup evt_key = resolve_dom_property(
      u"keyCode", false, false, false, evt, &evt_expando);
  CHECK(evt_key.descriptor != nullptr && evt_key.dispid == 1011);

  // Real subset for CDOMWheelEvent (shared DOM Event+MouseEvent block).
  const PropertyDescriptorTable& wheel = wheel_event_property_table();
  CHECK(wheel.size() == 47);
  CHECK(wheel.find(u"bubbles")->dispid == 1001);
  CHECK(wheel.find(u"target")->dispid == 1006);
  CHECK(wheel.find(u"preventDefault")->dispid == 1010);
  CHECK(wheel.find(u"srcElement")->dispid == 1015);
  CHECK(wheel.find(u"clientX")->dispid == 1053);
  CHECK(wheel.find(u"metaKey")->dispid == 1058);
  CHECK(wheel.find(u"relatedTarget")->dispid == 1060);
  CHECK(wheel.find(u"which")->dispid == 1074);
  CHECK(wheel.find(u"deltaX")->dispid == 1101);
  CHECK(wheel.find(u"initWheelEvent")->dispid == 1105);
  CHECK(wheel.find(u"DELTAY") != nullptr);
  CHECK(wheel.find(u"DELTAY", true) == nullptr);
  int wheel_expando = 9994;
  DomPropertyLookup wheel_delta = resolve_dom_property(
      u"deltaY", false, false, false, wheel, &wheel_expando);
  CHECK(wheel_delta.descriptor != nullptr && wheel_delta.dispid == 1102);

  // Real subset for CDOMDragEvent: the shared block plus the drag members.
  const PropertyDescriptorTable& drag = drag_event_property_table();
  CHECK(drag.size() == 44);
  CHECK(drag.find(u"target")->dispid == 1006);
  CHECK(drag.find(u"which")->dispid == 1074);
  CHECK(drag.find(u"dataTransfer")->dispid == 1401);
  CHECK(drag.find(u"initDragEvent")->dispid == 1402);
  // The shared part matches the wheel table exactly.
  for (const char16_t* name : {u"bubbles", u"preventDefault", u"clientX",
                               u"relatedTarget", u"which"})
    CHECK(drag.find(name)->dispid == wheel.find(name)->dispid);
  CHECK(drag.find(u"DATATRANSFER") != nullptr);
  CHECK(drag.find(u"DATATRANSFER", true) == nullptr);

  // Real subset for CDOMMouseEvent: the shared block, nothing else.
  const PropertyDescriptorTable& mouse = mouse_event_property_table();
  CHECK(mouse.size() == 42);
  for (const char16_t* name : {u"bubbles", u"preventDefault", u"clientX",
                               u"relatedTarget", u"which"})
    CHECK(mouse.find(name)->dispid == wheel.find(name)->dispid);
  CHECK(mouse.find(u"deltaX") == nullptr);
  CHECK(mouse.find(u"dataTransfer") == nullptr);
  CHECK(mouse.find(u"MOUSEMOVE") == nullptr);

  // Real subset for CDOMKeyboardEvent.
  const PropertyDescriptorTable& keyboard = keyboard_event_property_table();
  CHECK(keyboard.size() == 32);
  CHECK(keyboard.find(u"bubbles")->dispid == 1001);
  CHECK(keyboard.find(u"srcElement")->dispid == 1015);
  CHECK(keyboard.find(u"view")->dispid == 1026);
  CHECK(keyboard.find(u"key")->dispid == 1151);
  CHECK(keyboard.find(u"ctrlKey")->dispid == 1153);
  CHECK(keyboard.find(u"getModifierState")->dispid == 1158);
  CHECK(keyboard.find(u"initKeyboardEvent")->dispid == 1159);
  CHECK(keyboard.find(u"keyCode")->dispid == 1160);
  CHECK(keyboard.find(u"charCode")->dispid == 1161);
  CHECK(keyboard.find(u"locale")->dispid == 1164);
  // Mouse-only members are not part of this class.
  CHECK(keyboard.find(u"clientX") == nullptr);
  CHECK(keyboard.find(u"KEYCODE") != nullptr);
  CHECK(keyboard.find(u"KEYCODE", true) == nullptr);
}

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
  test_css_parser();
  test_html_parser();
  test_mutation_observers();
  test_custom_validity();
  test_dom_events();
  test_property_descriptors();
  test_style_cascade();
  test_system_font_rendering();
  test_layout_engine();
  test_renderer_and_page();
  test_page_resources();
  test_browser_navigation();
  test_browser_cache();
  test_form_submission();
  test_cookie_session();
  test_csp();
  test_resource_cache();
  test_browser_app_worker();
  test_content_frame_validation();
  test_broker_origin();
  test_edgeiso_policy();
  test_page_scripts();
  test_js_runtime();

  std::cout << (g_checks - g_failures) << "/" << g_checks << " checks passed\n";
  return g_failures == 0 ? 0 : 1;
}
