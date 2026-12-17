// SPDX-License-Identifier: MIT
#include "edgehtml/protocol_args.h"

#include <algorithm>

#include "edgehtml/policy.h"

namespace edgehtml {
namespace {

// Query access modelled on IWwwFormUrlDecoderRuntimeClass::GetFirstValueByName
// wrapped in try/catch (Platform::Exception) as in the original.
std::optional<u16string> try_first_value(const Uri& uri, u16string_view name) {
  try {
    return uri.first_value_by_name(name);
  } catch (const Uri::QueryParameterNotFound&) {
    return std::nullopt;
  }
}

bool is_xbox(std::uint32_t device_family) {
  return is_device_family(DeviceFamilyType::Xbox, device_family);
}

}  // namespace

bool is_library_redirection_url(const Uri& uri) {
  // 0x14000ab78
  if (!equals_case_insensitive(uri.host(), u"share.microsoft.com")) return false;
  return starts_with_case_insensitive(uri.path(), u"/book/");
}

u16string get_valid_navigation_target(u16string_view target) {
  // 0x14000acd8
  if (starts_with_case_insensitive(target, u"https:")) return u16string(target);
  if (starts_with_case_insensitive(target, u"http:")) return u16string(target);
  if (starts_with_case_insensitive(target, u"read:")) return u16string(target);
  if (starts_with_case_insensitive(target, u"about:")) return u16string(target);
  if (starts_with_case_insensitive(target, u"microsoft-edge:books"))
    return u16string(target);
  if (starts_with_case_insensitive(target, u"file:")) return u16string(target);
  return concat(u"?", target);
}

void parse_launch_flags(const Uri& uri, ProtocolActivationArgs& args) {
  // 0x14000a778 ParseLaunchFlags. Each query field is read inside its own
  // try/catch because GetFirstValueByName throws when the field is absent.
  if (try_first_value(uri, u"taskbarPin")) {
    args.taskbar_pin = true;
  }
  if (auto value = try_first_value(uri, u"url")) {
    args.url = get_valid_navigation_target(*value);
    try {
      args.kind = ProtocolActivationArgs::Kind::Url;
      Uri target(args.url);
      if (is_library_redirection_url(target))
        args.kind = ProtocolActivationArgs::Kind::Library;
    } catch (const Uri::UriFormatError&) {
      // Platform::COMException caught in the original; kind stays Url.
    }
  }
  if (auto value = try_first_value(uri, u"launchContext1")) {
    args.launch_context1 = *value;
    args.launch_context_flags = 1;
  }
  if (auto value = try_first_value(uri, u"launchContext2")) {
    args.launch_context2 = *value;
  }
  if (auto value = try_first_value(uri, u"frameRecoveryId")) {
    if (auto guid = iid_from_string(*value)) {
      args.frame_recovery_id = *guid;
      args.kind = ProtocolActivationArgs::Kind::FrameRecovery;
    }
  }
}

void parse_partner_campaign_info_from_uri_if_any(const Uri& uri,
                                                 ProtocolActivationArgs& args) {
  // 0x14030fa80
  try {
    args.launch_context1 = uri.first_value_by_name(u"msedge1");
    args.launch_context_flags = 2;
    args.launch_context2 = uri.first_value_by_name(u"msedge2");
  } catch (const Uri::QueryParameterNotFound&) {
    // A single try/catch covers both reads: if msedge1 exists but msedge2 is
    // missing, launch_context1 and flags stay set.
  }
}

void parse_book_related_protocol_args(ProtocolActivationArgs& args,
                                      const ProtocolActivatedEventArgs& event_args) {
  // 0x14030ec64 ParseBookRelatedProtocolArgs.
  if (event_args.uri) args.url = event_args.uri->absolute_canonical_uri();
  args.kind = ProtocolActivationArgs::Kind::Library;

  // Store-provided book activation data.
  // Platform::String::Equals is a case-sensitive ordinal comparison in the
  // original (0x14030ec64).
  if (event_args.caller_package_family_name ==
          u"Microsoft.WindowsStore_8wekyb3d8bbwe" &&
      event_args.has_data) {
    auto lookup = [&](u16string_view key) -> std::optional<u16string> {
      auto it = event_args.data.find(u16string(key));
      if (it == event_args.data.end()) return std::nullopt;
      return it->second;
    };
    if (auto v = lookup(u"UserId")) args.user_id = *v;
    if (auto v = lookup(u"UserName")) args.user_name = *v;
    if (auto v = lookup(u"UserAuthenticationProvider"))
      args.user_authentication_provider = *v;
    if (auto v = lookup(u"CorrelationVector")) args.correlation_vector = *v;
  }
}

void parse_other_path_protocol_args(ProtocolActivationArgs& args,
                                    const ProtocolActivatedEventArgs& event_args) {
  // 0x14030f5c4 ParseOtherPathProtocolArgs.
  u16string absolute = event_args.uri ? event_args.uri->absolute_uri() : u16string();
  u16string target = absolute.size() > 15 ? absolute.substr(15) : u16string();
  if (starts_with_case_insensitive(target, u"about:")) {
    if (event_args.uri && !event_args.uri->query_parsed().empty()) {
      if (auto cid = try_first_value(*event_args.uri, u"correlationId")) {
        if (auto guid = iid_from_string(*cid)) args.correlation_id = *guid;
      }
      target = event_args.uri->path();
    }
  }
  args.kind = ProtocolActivationArgs::Kind::Url;
  args.url = get_valid_navigation_target(target);
  if (event_args.uri) {
    try {
      Uri parsed(target);
      if (is_library_redirection_url(parsed)) {
        args.kind = ProtocolActivationArgs::Kind::Library;
        args.url = parsed.absolute_uri();
      }
    } catch (const Uri::UriFormatError&) {
      // Platform::COMException caught; kind/url from above remain.
    }
  }
}

ProtocolActivationArgs parse_protocol_args(
    const ProtocolActivatedEventArgs& event_args,
    const ProtocolParseEnvironment& environment) {
  // 0x14000a258 ActivationArgsParser::ParseProtocolArgs.
  ProtocolActivationArgs args;
  args.caller_package_family_name = event_args.caller_package_family_name;

  // v13: caller package family name differs from the current package family
  // name (1 when Package.Current / Id is unavailable). The original uses
  // Platform::String::Equals (case-sensitive ordinal equality).
  if (!environment.has_current_package) {
    args.is_caller_different_from_package = 1;
  } else {
    args.is_caller_different_from_package =
        (event_args.caller_package_family_name ==
         environment.current_package_family_name)
            ? 0u
            : 1u;
  }

  if (!event_args.uri) {
    args.kind = ProtocolActivationArgs::Kind::None;
    args.url.clear();
    return args;
  }
  const Uri& uri = *event_args.uri;

  if (equals_case_insensitive(uri.scheme(), u"microsoft-edge")) {
    args.is_microsoft_edge_scheme = true;
    bool parse_flags = false;
    if (uri.path().empty()) {
      parse_flags = uri.query().size() > 1;
    }
    if (parse_flags) {
      parse_launch_flags(uri, args);
    } else if (!uri.path().empty()) {
      if (equals_case_insensitive(uri.path(), u"books") ||
          starts_with_case_insensitive(uri.path(), u"books:")) {
        parse_book_related_protocol_args(args, event_args);
      } else {
        parse_other_path_protocol_args(args, event_args);
      }
    }

    // LABEL_38: partner campaign data is parsed only for the microsoft-edge
    // scheme, only when the result is a plain URL and launchContext1 was not
    // already populated by ParseLaunchFlags.
    if (args.kind == ProtocolActivationArgs::Kind::Url &&
        args.launch_context_flags != 1) {
      parse_partner_campaign_info_from_uri_if_any(uri, args);
    }
    return args;
  }

  if (is_library_redirection_url(uri)) {
    args.kind = ProtocolActivationArgs::Kind::Library;
    args.url = uri.absolute_canonical_uri();
    return args;
  }

  const bool is_xbl_scheme = equals_case_insensitive(uri.scheme(), u"ms-xbl-3d8b930f");
  args.kind = ProtocolActivationArgs::Kind::Url;
  if (!is_xbl_scheme) {
    args.url = uri.to_string();
    return args;
  }

  args.url.clear();
  if (is_xbox(environment.device_family)) {
    // 0x1401dc090..0x1401dc33b (cold block of 0x14000a258):
    //   s = Uri.AbsoluteUri; if len(s) > 18:
    //     sub = s.substr(18);
    //     if sub.size() > 11 && _wcsnicmp(sub, L"restricted-", 11) == 0:
    //       rest = sub.substr(11);
    //       pos = rest.find('/');
    //       if pos != npos:
    //         schemePart = rest.substr(0, pos);
    //         hostPart = rest.substr(pos + 1);
    //         if (schemePart == "http" || schemePart == "https") && hostPart non-empty:
    //           args.url = schemePart + "://" + hostPart;
    const u16string& absolute = uri.absolute_uri();
    if (absolute.size() > 18) {
      u16string sub = absolute.substr(18);
      if (sub.size() > 11 && wcsnicmp(sub, u"restricted-", 11) == 0) {
        u16string rest = sub.substr(11);
        std::size_t slash = rest.find(u'/');
        if (slash != u16string::npos) {
          u16string scheme_part = rest.substr(0, slash);
          u16string host_part = rest.substr(slash + 1);
          if ((equals_case_insensitive(scheme_part, u"http") ||
               equals_case_insensitive(scheme_part, u"https")) &&
              !host_part.empty()) {
            args.url = scheme_part + u"://" + host_part;
          }
        }
      }
    }
  }
  return args;
}

}  // namespace edgehtml
