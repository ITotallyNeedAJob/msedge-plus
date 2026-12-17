// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <map>
#include <optional>

#include "edgehtml/types.h"
#include "edgehtml/uri.h"

namespace edgehtml {

// Inputs of ActivationArgsParser::ParseProtocolArgs (0x14000a258).
// Mirrors Windows.ApplicationModel.Activation.ProtocolActivatedEventArgs:
//   Uri                                    (IProtocolActivatedEventArgs::Uri)
//   CallerPackageFamilyName                (IProtocolActivatedEventArgsWithCallerPackageFamilyNameAndData)
//   Data                                   (map of string -> string values)
struct ProtocolActivatedEventArgs {
  std::optional<Uri> uri;
  u16string caller_package_family_name;
  bool has_caller_package_family_name = false;
  std::map<u16string, u16string> data;
  bool has_data = false;
};

// SpartanXAML::ProtocolActivationArgs (allocated 0x98 bytes; layout comments
// use the byte offsets observed in the decompiled functions).
struct ProtocolActivationArgs {
  enum class Kind : std::uint32_t {
    None = 0,          // 0x14000a258: Uri == nullptr
    Url = 1,           // normal navigation target
    Library = 2,       // library redirection / books path
    FrameRecovery = 3, // valid frameRecoveryId GUID
  };

  Kind kind = Kind::None;                             // +0x20
  bool taskbar_pin = false;                           // +0x24
  bool is_microsoft_edge_scheme = false;              // +0x25
  std::uint32_t is_caller_different_from_package = 0; // +0x28
  u16string caller_package_family_name;               // +0x30
  u16string user_id;                                  // +0x38
  u16string user_name;                                // +0x40
  u16string user_authentication_provider;             // +0x48
  u16string correlation_vector;                       // +0x50
  u16string url;                                      // +0x58
  u16string launch_context1;                          // +0x60
  u16string launch_context2;                          // +0x68
  std::uint32_t launch_context_flags = 0;             // +0x70 (1 = launchContext1, 2 = msedge1)
  Guid correlation_id{};                              // +0x74
  Guid frame_recovery_id{};                           // +0x84
};

struct ProtocolParseEnvironment {
  u16string current_package_family_name;
  bool has_current_package = true;
  // IEConfiguration_GetDWORD(0x1100003B); 6 = Xbox (IsDeviceFamily(6)).
  std::uint32_t device_family = 0;
};

// ActivationArgsParser::StartsWithCaseInsensitive / EqualsCaseInsensitive
// (0x14000adb0 / 0x14000ac24) are exposed through types.h.

// ActivationArgsParser::IsLibraryRedirectionUrl (0x14000ab78):
// host == "share.microsoft.com" (case-insensitive) && path starts with "/book/".
bool is_library_redirection_url(const Uri& uri);

// ActivationArgsParser::GetValidNavigationTarget (0x14000acd8):
// returns the input if it starts (case-insensitive) with https:, http:, read:,
// about:, microsoft-edge:books or file:; otherwise returns "?" + input.
u16string get_valid_navigation_target(u16string_view target);

// ActivationArgsParser::ParseLaunchFlags (0x14000a778).
void parse_launch_flags(const Uri& uri, ProtocolActivationArgs& args);

// ActivationArgsParser::ParsePartnerCampaignInfoFromUriIfAny (0x14030fa80).
void parse_partner_campaign_info_from_uri_if_any(const Uri& uri,
                                                 ProtocolActivationArgs& args);

// ActivationArgsParser::ParseBookRelatedProtocolArgs (0x14030ec64).
void parse_book_related_protocol_args(ProtocolActivationArgs& args,
                                      const ProtocolActivatedEventArgs& event_args);

// ActivationArgsParser::ParseOtherPathProtocolArgs (0x14030f5c4).
void parse_other_path_protocol_args(ProtocolActivationArgs& args,
                                    const ProtocolActivatedEventArgs& event_args);

// ActivationArgsParser::ParseProtocolArgs (0x14000a258).
ProtocolActivationArgs parse_protocol_args(
    const ProtocolActivatedEventArgs& event_args,
    const ProtocolParseEnvironment& environment);

}  // namespace edgehtml
