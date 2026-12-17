// SPDX-License-Identifier: MIT
#include "edgehtml/activation_args.h"

#include <algorithm>
#include <cstdlib>
#include <stdexcept>

#include "edgehtml/command_line.h"
#include "edgehtml/policy.h"

namespace edgehtml {
namespace activation_args {
namespace {

// _wtoi: optional whitespace/sign followed by decimal digits; 0 otherwise.
std::int32_t wtoi(u16string_view text) {
  std::size_t i = 0;
  while (i < text.size() && (text[i] == u' ' || text[i] == u'\t' ||
                             text[i] == u'\n' || text[i] == u'\r')) {
    ++i;
  }
  bool negative = false;
  if (i < text.size() && (text[i] == u'+' || text[i] == u'-')) {
    negative = text[i] == u'-';
    ++i;
  }
  std::int64_t value = 0;
  bool any = false;
  while (i < text.size() && text[i] >= u'0' && text[i] <= u'9') {
    any = true;
    value = value * 10 + (text[i] - u'0');
    if (value > 0x7FFFFFFF) value = 0x7FFFFFFF;
    ++i;
  }
  if (!any) return 0;
  return static_cast<std::int32_t>(negative ? -value : value);
}

}  // namespace

u16string create_single_string_for_remaining_args(ParserState* state) {
  // 0x14030e22c CreateSingleStringForRemainingArgs.
  u16string out;
  while (state->index < state->argc) {
    out += (*state->argv)[static_cast<std::size_t>(state->index)];
    ++state->index;
    if (state->index < state->argc) out += u' ';
  }
  return out;
}

u16string extract_single_argument(ParserState* state, u16string_view prefix) {
  // 0x14030e354 ExtractSingleArgument (wcsncmp, case-sensitive prefix).
  if (state->index < state->argc) {
    const u16string& token = (*state->argv)[static_cast<std::size_t>(state->index)];
    if (token.size() >= prefix.size() &&
        token.compare(0, prefix.size(), prefix) == 0) {
      u16string value = token.substr(prefix.size());
      ++state->index;
      return value;
    }
  }
  return u16string();
}

void handle_pinned_site(ParserState* /*state*/) {
  // 0x140051390: three-byte function body (`ret`); the table entry has no
  // observable effect on ParserState.
}

void handle_url(ParserState* state) {
  // 0x14030ea00 HandleUrl.
  if (state->index < state->argc) {
    if (state->mode == ParserMode::Activation) {
      state->results->urls.push_back(create_single_string_for_remaining_args(state));
    } else {
      state->results->urls.push_back(
          (*state->argv)[static_cast<std::size_t>(state->index)]);
      ++state->index;
    }
  }
}

void handle_prelaunch(ParserState* state) {
  // 0x14030e9c0
  if (state->results->type == ActivationType::None)
    state->results->type = ActivationType::Prelaunch;
}

void handle_saved_to_saved_pictures(ParserState* state) {
  // 0x14030e9e0
  if (state->results->type == ActivationType::None)
    state->results->type = ActivationType::SavedToSavedPicturesNotification;
}

void handle_web_notifications_settings(ParserState* state) {
  // 0x14030ec50
  if (state->results->type == ActivationType::None)
    state->results->type = ActivationType::WebsiteNotificationsPermissionManagement;
}

void handle_download_notification(ParserState* state) {
  // 0x14030e6a0
  if (state->results->type == ActivationType::None)
    state->results->type = ActivationType::DownloadNotification;
}

void handle_delete_browsing_history(ParserState* state) {
  // 0x14030e680
  if (state->results->type == ActivationType::None)
    state->results->type = ActivationType::DeleteBrowsingHistory;
}

void handle_jump_list_window(ParserState* state) {
  // 0x14030e8c0
  if (state->results->type == ActivationType::None)
    state->results->type = ActivationType::JumpListWindow;
}

void handle_jump_list_top_site(ParserState* state) {
  // 0x14030e8a0
  if (state->results->type == ActivationType::None)
    state->results->type = ActivationType::JumpListTopSite;
}

void handle_load_extension(ParserState* state) {
  // 0x14030e8e0
  if (state->index < state->argc) {
    state->results->extensions.push_back(
        (*state->argv)[static_cast<std::size_t>(state->index)]);
    ++state->index;
  }
}

void handle_in_private_arg(ParserState* state) {
  // 0x140104a20
  state->results->flags |= kActivationFlagInPrivate;
}

void handle_application_guard_fre(ParserState* state) {
  // 0x140104a10
  state->results->flags |= kActivationFlagApplicationGuardFRE;
}

void handle_vs_debug(ParserState* state) {
  // 0x140104a30
  state->results->flags |= kActivationFlagVsDebug;
}

void handle_content_tile(ParserState* state) {
  // 0x14030e4a0 HandleContentTile.
  if (state->index >= state->argc) return;
  for (;;) {
    const u16string& token = (*state->argv)[static_cast<std::size_t>(state->index)];
    // wcsncmp(token, L"-tbPinSource", 12) == 0 && index < argc - 1
    if (token.size() >= 12 && token.compare(0, 12, u"-tbPinSource") == 0 &&
        state->index < state->argc - 1) {
      state->results->tile_pin_source =
          (*state->argv)[static_cast<std::size_t>(state->index + 1)];
    } else if (token.size() >= 4 && token.compare(0, 4, u"-url") == 0) {
      state->index += 2;
      if (state->index < state->argc) {
        if (state->results->type == ActivationType::None)
          state->results->type = ActivationType::Url;
        state->results->urls.push_back(create_single_string_for_remaining_args(state));
      }
      return;
    }
    ++state->index;
    if (state->index >= state->argc) return;
  }
}

void handle_edp_proxy_port(ParserState* state) {
  // 0x14030e6c0 HandleEdpProxyPort (--devtools-server-port).
  if (state->index < state->argc) {
    state->results->dev_tools_server_port =
        (*state->argv)[static_cast<std::size_t>(state->index)];
    ++state->index;
  }
}

void handle_external_user_input_id(ParserState* state) {
  // 0x14030e760 HandleExternalUserInputId.
  if (state->index < state->argc - 1) {
    const u16string& id_text = (*state->argv)[static_cast<std::size_t>(state->index)];
    const u16string& source =
        (*state->argv)[static_cast<std::size_t>(state->index + 1)];
    state->index += 2;
    auto guid = iid_from_string(id_text);
    if (guid &&
        (wcsicmp(source, u"Edge") == 0 || wcsicmp(source, u"IE") == 0 ||
         wcsicmp(source, u"WdagEdge") == 0)) {
      state->results->external_user_input_id = *guid;
      state->results->external_user_input_id_source = source;
      state->external_user_input_id_valid = true;
    }
  }
}

std::shared_ptr<NotificationActivationContext> parse_web_notification_activation_context(
    ParserState* state) {
  // 0x14030fbf0 ParseWebNotificationActivationContext.
  auto context = std::make_shared<NotificationActivationContext>();
  context->th_id = wtoi(extract_single_argument(state, u"-thID:"));
  context->tab_id = wtoi(extract_single_argument(state, u"-tabID:"));
  context->source = extract_single_argument(state, u"-source:");
  return context;
}

void handle_web_notification(ParserState* state) {
  // 0x14030eb50 HandleWebNotification.
  if (state->results->type == ActivationType::None)
    state->results->type = ActivationType::WebNotification;
  auto context = parse_web_notification_activation_context(state);
  state->results->notification_context = context;
  state->results->urls.push_back(context->source);
}

}  // namespace activation_args

const std::array<ParseHeader, 17>& activation_parser_headers() {
  // 0x140e3a1d0, 17 x 0x70-byte entries (inline wchar_t name[52] + handler).
  static const std::array<ParseHeader, 17> kTable = {{
      {u"-private", &activation_args::handle_in_private_arg},
      {u"DownloadToastArg", &activation_args::handle_download_notification},
      {u"WebsiteNotificationsPermissionManagement",
       &activation_args::handle_web_notifications_settings},
      {u"-ShowApplicationGuardFRE", &activation_args::handle_application_guard_fre},
      {u"-WebNotification", &activation_args::handle_web_notification},
      {u"SavedToSavedPicturesToastArg",
       &activation_args::handle_saved_to_saved_pictures},
      {u"-ExternalUserInputId", &activation_args::handle_external_user_input_id},
      {u"-dbh", &activation_args::handle_delete_browsing_history},
      {u"/dbh", &activation_args::handle_delete_browsing_history},
      {u"-pinnedSite", &activation_args::handle_pinned_site},
      {u"-contentTile", &activation_args::handle_content_tile},
      {u"-url", &activation_args::handle_url},
      {u"/VSDebugAttach", &activation_args::handle_vs_debug},
      {u"-prelaunch", &activation_args::handle_prelaunch},
      {u"--devtools-server-port", &activation_args::handle_edp_proxy_port},
      {u"-jumpList", &activation_args::handle_jump_list_window},
      {u"-topSite", &activation_args::handle_jump_list_top_site},
  }};
  return kTable;
}

const std::array<ParseHeader, 4>& cmdline_parser_headers() {
  // 0x140e6da70, 4 entries.
  static const std::array<ParseHeader, 4> kTable = {{
      {u"--devtools-server-port", &activation_args::handle_edp_proxy_port},
      {u"--url", &activation_args::handle_url},
      {u"--private", &activation_args::handle_in_private_arg},
      {u"--load-extension", &activation_args::handle_load_extension},
  }};
  return kTable;
}

ActivationParseResults parse_arguments(u16string_view command_line,
                                       ParserMode mode,
                                       const ParseOptions& options) {
  // 0x14002d3c0 ActivationArgsParser::ParseArguments.
  ActivationParseResults results;

  // WebRuntime.WebNotificationStatics is consulted only in Activation mode.
  // A successful lookup skips command-line parsing, but the default-URL
  // fallback below still runs (urls stays empty).
  bool skip_parse = false;
  if (mode == ParserMode::Activation) {
    if (options.notification_registry != nullptr) {
      std::shared_ptr<void> payload;
      if (options.notification_registry->try_lookup(command_line, &payload)) {
        if (results.type == ActivationType::None)
          results.type = ActivationType::NotificationStaticsLookup;
        results.notification_payload = std::move(payload);
        skip_parse = true;
      }
    }
  }

  if (!skip_parse && !command_line.empty()) {
    std::vector<u16string> argv = command_line_to_argv(command_line);
    if (!argv.empty()) {
      ParserState state;
      state.mode = mode;
      state.argv = &argv;
      state.results = &results;
      state.index = 0;
      state.argc = static_cast<int>(argv.size());

      const ParseHeader* table = nullptr;
      std::size_t table_size = 0;
      if (mode == ParserMode::Activation) {
        table = activation_parser_headers().data();
        table_size = activation_parser_headers().size();
      } else {
        table = cmdline_parser_headers().data();
        table_size = cmdline_parser_headers().size();
      }

      while (state.index < state.argc) {
        const u16string& token = argv[static_cast<std::size_t>(state.index)];
        bool matched = false;
        for (std::size_t i = 0; i < table_size; ++i) {
          if (wcsicmp(token, table[i].name) == 0) {
            ++state.index;
            table[i].handler(&state);
            matched = true;
            break;
          }
        }
        if (matched) continue;

        if (mode != ParserMode::Activation) {
          if (mode != ParserMode::CommandLine) {
            // wil::details::in1diag3::FailFast_UnexpectedMsg at
            // activationargsparser.cpp:0x1C3 ("Unknown Parser Mode.")
            throw std::logic_error("Unknown Parser Mode.");
          }
          if (state.index < state.argc &&
              (argv[static_cast<std::size_t>(state.index)].empty() ||
               argv[static_cast<std::size_t>(state.index)][0] != u'-')) {
            activation_args::handle_url(&state);
          } else {
            ++state.index;
          }
        } else {
          if (state.external_user_input_id_valid) {
            ++state.index;
          } else {
            // Concatenate the remaining arguments with single spaces into one
            // URL and consume them all.
            u16string joined;
            for (int k = state.index; k < state.argc; ++k) {
              if (k > state.index) joined += u' ';
              joined += argv[static_cast<std::size_t>(k)];
            }
            results.urls.push_back(std::move(joined));
            state.index = state.argc;
          }
        }
      }
    }
  }

  if (results.urls.empty()) {
    results.urls.push_back(options.demo_mode_enabled ? u"about:demo" : u"");
  }
  return results;
}

ActivationParseResults get_activation_arguments(
    u16string_view activation_string, const ParseOptions& options,
    const ActivationArgsPolicyInputs& policy) {
  // 0x14002d0b4 SpartanXAML::ActivationArgs::GetActivationArguments.
  ActivationParseResults results =
      parse_arguments(activation_string, ParserMode::Activation, options);

  if (policy.running_in_private_kiosk) {
    results.flags |= kActivationFlagInPrivate;
  } else if ((results.flags & kActivationFlagInPrivate) != 0 &&
             !policy.in_private_browsing_allowed) {
    results.flags &= ~static_cast<std::uint32_t>(kActivationFlagInPrivate);
  }

  bool in_container = running_in_hvsi_container(
      policy.process_in_isolated_container, policy.run_as_if_in_container_policy);
  bool source_is_wdag_edge =
      wcsicmp(results.external_user_input_id_source, u"WdagEdge") == 0;
  // Clear the external user input id unless exactly one of
  // (running in HVSI container, source == "WdagEdge") is true.
  if (in_container == source_is_wdag_edge) {
    results.external_user_input_id = Guid{};
    results.external_user_input_id_source.clear();
    results.flags &= ~static_cast<std::uint32_t>(kActivationFlagApplicationGuardFRE);
  }
  return results;
}

ActivationParseResults get_command_line_arguments(
    u16string_view command_line, const ParseOptions& options,
    bool running_in_private_kiosk, bool in_private_browsing_allowed) {
  // 0x14030df4c GetCommandLineArguments + 0x14030dffc ValidateInPrivate.
  ActivationParseResults results =
      parse_arguments(command_line, ParserMode::CommandLine, options);
  if (running_in_private_kiosk) {
    results.flags |= kActivationFlagInPrivate;
  } else if ((results.flags & kActivationFlagInPrivate) != 0 &&
             !in_private_browsing_allowed) {
    results.flags &= ~static_cast<std::uint32_t>(kActivationFlagInPrivate);
  }
  return results;
}

}  // namespace edgehtml
