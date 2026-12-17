// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

#include "edgehtml/types.h"

namespace edgehtml {

// SpartanXAML::ParserMode (activationargsparser.cpp).
enum class ParserMode : std::uint32_t {
  Activation = 0,
  CommandLine = 1,
};

// ActivationParseResults::type at offset 0x20.
enum class ActivationType : std::uint32_t {
  None = 0,
  Url = 1,
  WebNotification = 2,
  // Set in ParseArguments (0x14002d3c0) when the activation string is a key
  // in WebRuntime.WebNotificationStatics; the looked-up object is stored at
  // results+0x58.
  NotificationStaticsLookup = 3,
  WebsiteNotificationsPermissionManagement = 4,
  DownloadNotification = 5,
  SavedToSavedPicturesNotification = 6,
  DeleteBrowsingHistory = 7,
  Prelaunch = 8,
  JumpListWindow = 9,
  JumpListTopSite = 10,
};

// ActivationParseResults::flags at offset 0x24 (low byte 0x24).
enum ActivationFlags : std::uint32_t {
  kActivationFlagNone = 0,
  kActivationFlagInPrivate = 1,
  kActivationFlagApplicationGuardFRE = 2,
  kActivationFlagVsDebug = 4,
};

// SpartanXAML::NotificationActivationContext (allocated 0x30 bytes).
struct NotificationActivationContext {
  std::int32_t th_id = 0;  // +0x20, parsed from "-thID:" argument
  std::int32_t tab_id = 0; // +0x24, parsed from "-tabID:" argument
  u16string source;        // +0x28, parsed from "-source:" argument
};

// SpartanXAML::ActivationParseResults (allocated 0x70 bytes).
struct ActivationParseResults {
  ActivationType type = ActivationType::None;  // +0x20
  std::uint32_t flags = 0;                     // +0x24
  std::shared_ptr<NotificationActivationContext> notification_context;  // +0x28
  std::vector<u16string> urls;                 // +0x30
  std::vector<u16string> extensions;           // +0x38
  Guid external_user_input_id{};               // +0x40
  u16string external_user_input_id_source;     // +0x50
  std::shared_ptr<void> notification_payload;  // +0x58
  u16string dev_tools_server_port;             // +0x60
  u16string tile_pin_source;                   // +0x68

  const u16string& first_url() const {
    static const u16string kEmpty;
    return urls.empty() ? kEmpty : urls.front();
  }
};

// ParserState passed to every ParseHeader handler.
struct ParserState {
  ParserMode mode = ParserMode::Activation;      // +0x00
  bool external_user_input_id_valid = false;     // +0x04
  const std::vector<u16string>* argv = nullptr;  // +0x08
  ActivationParseResults* results = nullptr;     // +0x10
  int index = 0;                                 // +0x18
  int argc = 0;                                  // +0x1c
};

// WebRuntime.WebNotificationStatics instance methods used by
// ParseArguments (0x14002d3c0): the first call passes (key, out bool) and,
// when true, the second returns the stored object. Modelled as one lookup.
class NotificationActivationRegistry {
 public:
  virtual ~NotificationActivationRegistry() = default;
  virtual bool try_lookup(u16string_view key,
                          std::shared_ptr<void>* payload) const = 0;
};

struct ParseOptions {
  const NotificationActivationRegistry* notification_registry = nullptr;
  // RetailInfoWrapper::IsDemoModeEnabled()
  bool demo_mode_enabled = false;
};

struct ParseHeader {
  const char16_t* name;
  void (*handler)(ParserState*);
};

// The two tables at 0x140e3a1d0 (17 entries) and 0x140e6da70 (4 entries).
const std::array<ParseHeader, 17>& activation_parser_headers();
const std::array<ParseHeader, 4>& cmdline_parser_headers();

// ActivationArgsParser::ParseArguments (0x14002d3c0).
ActivationParseResults parse_arguments(u16string_view command_line,
                                       ParserMode mode,
                                       const ParseOptions& options = {});

namespace activation_args {

// Individual handlers (exact names/addresses in docs/EVIDENCE.md).
void handle_url(ParserState* state);                              // 0x14030ea00
void handle_prelaunch(ParserState* state);                        // 0x14030e9c0
void handle_saved_to_saved_pictures(ParserState* state);          // 0x14030e9e0
void handle_web_notification(ParserState* state);                 // 0x14030eb50
void handle_web_notifications_settings(ParserState* state);       // 0x14030ec50
void handle_download_notification(ParserState* state);            // 0x14030e6a0
void handle_delete_browsing_history(ParserState* state);          // 0x14030e680
void handle_jump_list_window(ParserState* state);                 // 0x14030e8c0
void handle_jump_list_top_site(ParserState* state);               // 0x14030e8a0
void handle_load_extension(ParserState* state);                   // 0x14030e8e0
void handle_in_private_arg(ParserState* state);                   // 0x140104a20
void handle_application_guard_fre(ParserState* state);            // 0x140104a10
void handle_vs_debug(ParserState* state);                         // 0x140104a30
void handle_content_tile(ParserState* state);                     // 0x14030e4a0
void handle_edp_proxy_port(ParserState* state);                   // 0x14030e6c0
void handle_external_user_input_id(ParserState* state);           // 0x14030e760
void handle_pinned_site(ParserState* state);                      // 0x140051390 (no-op ret)

// Helpers from the same source file.
u16string create_single_string_for_remaining_args(ParserState* state);  // 0x14030e22c
u16string extract_single_argument(ParserState* state, u16string_view prefix);  // 0x14030e354
std::shared_ptr<NotificationActivationContext>
parse_web_notification_activation_context(ParserState* state);  // 0x14030fbf0

}  // namespace activation_args

// SpartanXAML::ActivationArgs::GetActivationArguments (0x14002d0b4).
struct ActivationArgsPolicyInputs {
  bool running_in_private_kiosk = false;
  bool in_private_browsing_allowed = true;
  bool process_in_isolated_container = false;
  bool run_as_if_in_container_policy = false;
};

ActivationParseResults get_activation_arguments(
    u16string_view activation_string, const ParseOptions& options = {},
    const ActivationArgsPolicyInputs& policy = {});

// SpartanXAML::ActivationArgs::GetCommandLineArguments (0x14030df4c) with
// ValidateInPrivate (0x14030dffc).
ActivationParseResults get_command_line_arguments(
    u16string_view command_line, const ParseOptions& options = {},
    bool running_in_private_kiosk = false,
    bool in_private_browsing_allowed = true);

}  // namespace edgehtml
