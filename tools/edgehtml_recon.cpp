// SPDX-License-Identifier: MIT
//
// Small CLI front-end for the reconstructed Edge shell subsystems.
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "edgehtml/activation_args.h"
#include "edgehtml/js_runtime.h"
#include "edgehtml/policy.h"
#include "edgehtml/protocol_args.h"
#include "edgehtml/reader_theme.h"
#include "edgehtml/types.h"
#include "edgehtml/uri.h"
#include "edgehtml/url_utils.h"

using namespace edgehtml;

namespace {

std::string to8(u16string_view s) { return utf16_to_utf8(s); }
u16string to16(const std::string& s) { return utf8_to_utf16(s); }

void print_u16_array(const char* name, const std::vector<u16string>& values) {
  std::cout << "  " << name << ": [";
  for (std::size_t i = 0; i < values.size(); ++i) {
    if (i) std::cout << ", ";
    std::cout << "\"" << to8(values[i]) << "\"";
  }
  std::cout << "]\n";
}

int cmd_parse_args(int argc, char** argv) {
  if (argc < 4) {
    std::cerr << "usage: edgehtml-recon parse-args <activation|cmdline> <string>\n";
    return 2;
  }
  ParserMode mode = std::string(argv[2]) == "cmdline" ? ParserMode::CommandLine
                                                      : ParserMode::Activation;
  u16string input = to16(argv[3]);
  ActivationParseResults r;
  if (mode == ParserMode::Activation) {
    r = get_activation_arguments(input);
  } else {
    r = get_command_line_arguments(input);
  }
  std::cout << "type: " << static_cast<std::uint32_t>(r.type) << "\n";
  std::cout << "flags: " << r.flags << "\n";
  print_u16_array("urls", r.urls);
  print_u16_array("extensions", r.extensions);
  std::cout << "devToolsServerPort: \"" << to8(r.dev_tools_server_port) << "\"\n";
  std::cout << "tilePinSource: \"" << to8(r.tile_pin_source) << "\"\n";
  std::cout << "externalUserInputIdSource: \""
            << to8(r.external_user_input_id_source) << "\"\n";
  if (r.notification_context) {
    std::cout << "notificationContext: {thID: "
              << r.notification_context->th_id
              << ", tabID: " << r.notification_context->tab_id
              << ", source: \"" << to8(r.notification_context->source) << "\"}\n";
  }
  return 0;
}

int cmd_parse_protocol(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: edgehtml-recon parse-protocol <uri> [--pfn <pfn>] "
                 "[--device-family N]\n";
    return 2;
  }
  ProtocolActivatedEventArgs e;
  try {
    e.uri = Uri(to16(argv[2]));
  } catch (const Uri::UriFormatError&) {
    std::cout << "uri: invalid\n";
    return 1;
  }
  ProtocolParseEnvironment env;
  for (int i = 3; i < argc; ++i) {
    std::string arg = argv[i];
    if (arg == "--pfn" && i + 1 < argc) {
      e.caller_package_family_name = to16(argv[++i]);
      e.has_caller_package_family_name = true;
    } else if (arg == "--device-family" && i + 1 < argc) {
      env.device_family = static_cast<std::uint32_t>(std::strtoul(argv[++i], nullptr, 10));
    } else if (arg == "--store-data" && i + 1 < argc) {
      // key=value
      std::string kv = argv[++i];
      auto eq = kv.find('=');
      if (eq != std::string::npos) {
        e.data[to16(kv.substr(0, eq))] = to16(kv.substr(eq + 1));
        e.has_data = true;
      }
    }
  }
  ProtocolActivationArgs a = parse_protocol_args(e, env);
  std::cout << "kind: " << static_cast<std::uint32_t>(a.kind) << "\n";
  std::cout << "url: \"" << to8(a.url) << "\"\n";
  std::cout << "isMicrosoftEdgeScheme: " << (a.is_microsoft_edge_scheme ? "true" : "false") << "\n";
  std::cout << "taskbarPin: " << (a.taskbar_pin ? "true" : "false") << "\n";
  std::cout << "isCallerDifferentFromPackage: " << a.is_caller_different_from_package << "\n";
  std::cout << "launchContext1: \"" << to8(a.launch_context1) << "\"\n";
  std::cout << "launchContext2: \"" << to8(a.launch_context2) << "\"\n";
  std::cout << "launchContextFlags: " << a.launch_context_flags << "\n";
  std::cout << "userId: \"" << to8(a.user_id) << "\"\n";
  std::cout << "userName: \"" << to8(a.user_name) << "\"\n";
  std::cout << "userAuthenticationProvider: \"" << to8(a.user_authentication_provider) << "\"\n";
  std::cout << "correlationVector: \"" << to8(a.correlation_vector) << "\"\n";
  return 0;
}

int cmd_url_kind(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: edgehtml-recon url-kind <url> [--zh]\n";
    return 2;
  }
  bool zh = argc > 3 && std::string(argv[3]) == "--zh";
  ServiceTabSettings settings = default_service_tab_settings(zh);
  std::uint32_t kind = get_url_kind(to16(argv[2]), settings);
  std::cout << kind << " (0x" << std::hex << kind << std::dec << ")\n";
  return 0;
}

int cmd_theme(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: edgehtml-recon theme <1..22>\n";
    return 2;
  }
  int theme = std::atoi(argv[2]);
  try {
    auto keys = reader_theme::theme_to_resource_keys(theme);
    std::cout << "nameKey: \"" << to8(keys.name_key) << "\"\n";
    std::cout << "tooltipKey: \"" << to8(keys.tooltip_key) << "\"\n";
  } catch (const std::logic_error& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
  }
  return 0;
}

int cmd_service_tab_settings(int argc, char** argv) {
  bool zh = argc > 2 && std::string(argv[2]) == "--zh";
  ServiceTabSettings s = default_service_tab_settings(zh);
  std::cout << "newTabPageUrl: \"" << to8(s.new_tab_page_url) << "\"\n";
  std::cout << "startPageUrl: \"" << to8(s.start_page_url) << "\"\n";
  std::cout << "mmxPageUrl: \"" << to8(s.mmx_page_url) << "\"\n";
  std::cout << "compassPageUrl: \"" << to8(s.compass_page_url) << "\"\n";
  std::cout << "allowedTestDomain: \"" << to8(s.allowed_test_domain) << "\"\n";
  return 0;
}

int cmd_js(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: msedge+ js <script> | -e <script> | --file <path>\n";
    return 2;
  }
  std::string script;
  std::string source_name = "<eval>";
  std::string mode = argv[2];
  if (mode == "--file" || mode == "-f") {
    if (argc < 4) {
      std::cerr << "usage: msedge+ js --file <path>\n";
      return 2;
    }
    source_name = argv[3];
    std::ifstream in(argv[3], std::ios::binary);
    if (!in) {
      std::cerr << "error: cannot open " << argv[3] << "\n";
      return 1;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    script = buffer.str();
  } else if (mode == "-e" || mode == "--eval") {
    if (argc < 4) {
      std::cerr << "usage: msedge+ js -e <script>\n";
      return 2;
    }
    script = argv[3];
  } else {
    script = argv[2];
  }
  JsRuntime runtime;
  JsEvalResult r = runtime.eval(script, source_name);
  if (!r.output.empty()) std::cout << r.output;
  if (!r.ok) {
    std::cerr << "error: " << r.error << "\n";
    return 1;
  }
  if (!r.value.empty() && r.value != "undefined") std::cout << r.value << "\n";
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) {
    std::cerr << "usage: msedge+ <parse-args|parse-protocol|url-kind|theme|"
                 "service-tab-settings|js> ...\n";
    return 2;
  }
  std::string cmd = argv[1];
  if (cmd == "parse-args") return cmd_parse_args(argc, argv);
  if (cmd == "parse-protocol") return cmd_parse_protocol(argc, argv);
  if (cmd == "url-kind") return cmd_url_kind(argc, argv);
  if (cmd == "theme") return cmd_theme(argc, argv);
  if (cmd == "service-tab-settings") return cmd_service_tab_settings(argc, argv);
  if (cmd == "js") return cmd_js(argc, argv);
  std::cerr << "unknown command: " << cmd << "\n";
  return 2;
}
