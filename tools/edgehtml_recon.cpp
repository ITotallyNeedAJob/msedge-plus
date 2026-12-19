// SPDX-License-Identifier: MIT
//
// Small CLI front-end for the reconstructed Edge shell subsystems.
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

#include "browser_window.h"
#include "edgehtml/activation_args.h"
#include "edgehtml/color_value.h"
#include "edgehtml/css_parser.h"
#include "edgehtml/css_tokenizer.h"
#include "edgehtml/dom.h"
#include "edgehtml/html_parser.h"
#include "edgehtml/html_tokenizer.h"
#include "edgehtml/js_runtime.h"
#include "edgehtml/layout.h"
#include "edgehtml/page.h"
#include "edgehtml/policy.h"
#include "edgehtml/render.h"
#include "edgehtml/protocol_args.h"
#include "edgehtml/reader_theme.h"
#include "edgehtml/types.h"
#include "edgehtml/uri.h"
#include "edgehtml/url_utils.h"

using namespace edgehtml;

int cmd_sandbox_render(int argc, char** argv);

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

int cmd_color(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: msedge+ color <css-color> [--lenient]\n";
    return 2;
  }
  ParsingFlags flags = ParsingFlags::None;
  for (int i = 3; i < argc; ++i) {
    if (std::string(argv[i]) == "--lenient") flags = flags | ParsingFlags::Lenient;
  }
  CColorValue c;
  u16string text = to16(argv[2]);
  std::int32_t hr = c.from_html_string(text.data(),
                                       static_cast<int>(text.size()), flags);
  std::cout << "hr: 0x" << std::hex << static_cast<std::uint32_t>(hr) << std::dec
            << "\n";
  if (hr != kColorOk) return 1;
  std::cout << "type: " << static_cast<unsigned>(c.type()) << "\n";
  std::cout << "valid: " << (c.is_valid() ? "true" : "false") << "\n";
  std::cout << "defined: " << (c.is_defined() ? "true" : "false") << "\n";
  std::cout << "pureColorRef: 0x" << std::hex << c.get_pure_color_ref()
            << std::dec << "\n";
  std::cout << "colorRef: 0x" << std::hex << c.get_color_ref() << std::dec
            << "\n";
  float r = 0, g = 0, b = 0, a = 0;
  c.get_color_channels(r, g, b, a);
  std::cout << "rgba: " << r << " " << g << " " << b << " " << a << "\n";
  std::cout << "formatted: \"" << to8(c.format()) << "\"\n";
  return 0;
}

int cmd_tokenize(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: msedge+ tokenize <html> | --file <path> [--state N]\n";
    return 2;
  }
  std::string input;
  int initial_state = 0;
  if (std::string(argv[2]) == "--file" || std::string(argv[2]) == "-f") {
    if (argc < 4) {
      std::cerr << "usage: msedge+ tokenize --file <path>\n";
      return 2;
    }
    std::ifstream in(argv[3], std::ios::binary);
    if (!in) {
      std::cerr << "error: cannot open " << argv[3] << "\n";
      return 1;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    input = buffer.str();
    for (int i = 4; i < argc; ++i) {
      if (std::string(argv[i]) == "--state" && i + 1 < argc) {
        initial_state = std::atoi(argv[++i]);
      }
    }
  } else {
    input = argv[2];
    for (int i = 3; i < argc; ++i) {
      if (std::string(argv[i]) == "--state" && i + 1 < argc) {
        initial_state = std::atoi(argv[++i]);
      }
    }
  }
  CHtml5Tokenizer tokenizer;
  std::vector<HtmlToken> tokens = tokenizer.tokenize(to16(input), initial_state);
  for (const HtmlToken& t : tokens) {
    std::cout << html_token_type_name(t.type) << " \"" << to8(t.data) << "\"";
    if (t.type == HtmlTokenType::StartTag || t.type == HtmlTokenType::EndTag) {
      if (t.self_closing) std::cout << " self-closing";
      if (t.has_qualified_attribute) std::cout << " qualified-attr";
      for (const HtmlAttribute& a : t.attributes) {
        std::cout << " " << to8(a.name) << "=\"" << to8(a.value) << "\"";
      }
    } else if (t.type == HtmlTokenType::DOCTYPE) {
      if (t.force_quirks) std::cout << " force-quirks";
      if (t.has_public_id) std::cout << " public=\"" << to8(t.public_id) << "\"";
      if (t.has_system_id) std::cout << " system=\"" << to8(t.system_id) << "\"";
    }
    std::cout << "\n";
  }
  for (const TokenizerParseError& e : tokenizer.parse_errors()) {
    std::cout << "parse-error " << e.code << " @" << e.offset << "\n";
  }
  return 0;
}

int cmd_css_tokenize(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: msedge+ css-tokenize <css> | --file <path>\n";
    return 2;
  }
  std::string input;
  if (std::string(argv[2]) == "--file" || std::string(argv[2]) == "-f") {
    if (argc < 4) {
      std::cerr << "usage: msedge+ css-tokenize --file <path>\n";
      return 2;
    }
    std::ifstream in(argv[3], std::ios::binary);
    if (!in) {
      std::cerr << "error: cannot open " << argv[3] << "\n";
      return 1;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    input = buffer.str();
  } else {
    input = argv[2];
  }
  CssTokenizer tokenizer;
  std::vector<CssToken> tokens = tokenizer.tokenize(to16(input));
  for (const CssToken& t : tokens) {
    std::cout << css_token_type_name(t.type);
    if (!t.string.empty()) std::cout << " string=\"" << to8(t.string) << "\"";
    if (!t.number_text.empty())
      std::cout << " number=\"" << to8(t.number_text) << "\"";
    if (t.type == CssTokenType::Number ||
        t.type == CssTokenType::Percentage ||
        t.type == CssTokenType::Dimension) {
      std::cout << " value=" << t.get_numeric_double();
    }
    if (t.flags != 0) std::cout << " flags=0x" << std::hex
                                << static_cast<unsigned>(t.flags) << std::dec;
    std::cout << " raw=[" << t.raw_start << "," << t.raw_length << "]"
              << " line=" << t.line_count << "\n";
  }
  return 0;
}

void print_stylesheet(const CssStylesheet& sheet, const std::string& indent) {
  for (std::size_t i = 0; i < sheet.rules.size(); ++i) {
    const CssStyleRule& rule = sheet.rules[i];
    std::cout << indent << "rule " << i << ": \""
              << to8(rule.selectors.to_string()) << "\"\n";
    for (const ComplexSelector& sel : rule.selectors.selectors) {
      std::cout << indent << "  selector \"" << to8(sel.to_string())
                << "\" specificity=" << to8(sel.specificity().to_string())
                << (sel.has_pseudo_element() ? " pseudo-element" : "") << "\n";
    }
    for (const CssDeclaration& decl : rule.declarations) {
      std::cout << indent << "  " << to8(decl.property) << ": \""
                << to8(css_tokens_text(decl.value, 0, decl.value.size()))
                << "\"" << (decl.important ? " !important" : "") << "\n";
    }
  }
  for (std::size_t i = 0; i < sheet.at_rules.size(); ++i) {
    const CssAtRule& at = sheet.at_rules[i];
    std::cout << indent << "@" << to8(at.name) << " \""
              << to8(css_tokens_text(at.prelude, 0, at.prelude.size()))
              << "\"" << (at.has_block ? " { ... }" : ";") << "\n";
    for (const CssDeclaration& decl : at.declarations) {
      std::cout << indent << "  " << to8(decl.property) << ": \""
                << to8(css_tokens_text(decl.value, 0, decl.value.size()))
                << "\"" << (decl.important ? " !important" : "") << "\n";
    }
    if (!at.rules.empty() || !at.at_rules.empty()) {
      CssStylesheet nested;
      nested.rules = at.rules;
      nested.at_rules = at.at_rules;
      print_stylesheet(nested, indent + "  ");
    }
  }
}

int cmd_css_parse(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: msedge+ css-parse <css> | --file <path>\n";
    return 2;
  }
  std::string input;
  if (std::string(argv[2]) == "--file" || std::string(argv[2]) == "-f") {
    if (argc < 4) {
      std::cerr << "usage: msedge+ css-parse --file <path>\n";
      return 2;
    }
    std::ifstream in(argv[3], std::ios::binary);
    if (!in) {
      std::cerr << "error: cannot open " << argv[3] << "\n";
      return 1;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    input = buffer.str();
  } else {
    input = argv[2];
  }
  CssStylesheet sheet = parse_stylesheet(to16(input));
  print_stylesheet(sheet, "");
  return 0;
}

void print_dom_tree(const Node& node, int depth) {
  std::string indent(static_cast<std::size_t>(depth) * 2, ' ');
  switch (node.type()) {
    case NodeType::Document:
      std::cout << indent << "Document quirks="
                << (node.quirks_mode ? "true" : "false") << "\n";
      break;
    case NodeType::DocumentType:
      std::cout << indent << "<!DOCTYPE " << to8(node.doctype_name) << ">";
      if (!node.public_id.empty())
        std::cout << " public=\"" << to8(node.public_id) << "\"";
      if (!node.system_id.empty())
        std::cout << " system=\"" << to8(node.system_id) << "\"";
      std::cout << "\n";
      break;
    case NodeType::Element:
      std::cout << indent << "<" << to8(node.tag_name) << ">";
      for (const DomAttribute& attr : node.attributes) {
        std::cout << " " << to8(attr.name) << "=\"" << to8(attr.value) << "\"";
      }
      std::cout << "\n";
      break;
    case NodeType::Text:
      std::cout << indent << "#text \"" << to8(node.data) << "\"\n";
      break;
    case NodeType::Comment:
      std::cout << indent << "#comment \"" << to8(node.data) << "\"\n";
      break;
  }
  for (const auto& child : node.children()) print_dom_tree(*child, depth + 1);
}

int cmd_parse_html(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: msedge+ parse-html <html> | --file <path> "
                 "[--no-script] [--html] [--errors]\n";
    return 2;
  }
  std::string input;
  bool as_html = false;
  bool show_errors = false;
  HtmlParseOptions options;
  int start = 2;
  if (std::string(argv[2]) == "--file" || std::string(argv[2]) == "-f") {
    if (argc < 4) {
      std::cerr << "usage: msedge+ parse-html --file <path>\n";
      return 2;
    }
    std::ifstream in(argv[3], std::ios::binary);
    if (!in) {
      std::cerr << "error: cannot open " << argv[3] << "\n";
      return 1;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    input = buffer.str();
    start = 4;
  } else {
    input = argv[2];
    start = 3;
  }
  for (int i = start; i < argc; ++i) {
    std::string arg = argv[i];
    if (arg == "--no-script") options.scripting_enabled = false;
    else if (arg == "--html") as_html = true;
    else if (arg == "--errors") show_errors = true;
  }
  HtmlParser parser;
  std::unique_ptr<Node> document = parser.parse(to16(input), options);
  if (as_html) {
    std::cout << to8(document->serialize_html()) << "\n";
  } else {
    print_dom_tree(*document, 0);
  }
  if (show_errors) {
    for (const TokenizerParseError& e : parser.tokenizer_errors()) {
      std::cout << "tokenizer-error " << e.code << " @" << e.offset << "\n";
    }
    for (const u16string& e : parser.tree_errors()) {
      std::cout << "tree-error " << to8(e) << "\n";
    }
  }
  return 0;
}

int cmd_render(int argc, char** argv) {
  if (argc < 3) {
    std::cerr << "usage: msedge+ render <html-file|URL|-> [--out file.png] "
                 "[--width N] [--height N] [--full-page] [--no-script] "
                 "[--debug] [--no-links] [--no-images] [--network] [--ppm] [--dump-layout]\n";
    return 2;
  }
  std::string input;
  std::string input_path;
  const bool remote = is_http_or_https_url(argv[2]);
  if (remote) {
    // Load the document after reading the options below.
  } else if (std::string(argv[2]) == "-") {
    std::ostringstream buffer;
    buffer << std::cin.rdbuf();
    input = buffer.str();
  } else {
    std::ifstream in(argv[2], std::ios::binary);
    if (!in) {
      std::cerr << "error: cannot open " << argv[2] << "\n";
      return 1;
    }
    std::ostringstream buffer;
    buffer << in.rdbuf();
    input = buffer.str();
    input_path = argv[2];
  }
  PageOptions options;
  options.load_local_stylesheets = true;
  if (!input_path.empty()) {
    auto slash = input_path.find_last_of('/');
    options.base_directory = slash == std::string::npos
                                 ? std::string(".")
                                 : input_path.substr(0, std::max<std::size_t>(1, slash));
  }
  std::string out_path = "out.png";
  bool ppm = false;
  bool dump = false;
  for (int i = 3; i < argc; ++i) {
    std::string arg = argv[i];
    if ((arg == "--out" || arg == "-o") && i + 1 < argc) {
      out_path = argv[++i];
    } else if (arg == "--width" && i + 1 < argc) {
      options.viewport_width = std::atof(argv[++i]);
    } else if (arg == "--height" && i + 1 < argc) {
      options.viewport_height = std::atof(argv[++i]);
    } else if (arg == "--full-page") {
      options.full_page = true;
    } else if (arg == "--no-script") {
      options.scripting_enabled = false;
    } else if (arg == "--debug") {
      options.debug_boxes = true;
    } else if (arg == "--no-links") {
      options.load_local_stylesheets = false;
    } else if (arg == "--no-images") {
      options.load_images = false;
    } else if (arg == "--network") {
      options.allow_network = true;
    } else if (arg == "--ppm") {
      ppm = true;
      if (out_path == "out.png") out_path = "out.ppm";
    } else if (arg == "--dump-layout") {
      dump = true;
    }
  }
  ResourceFetcher fetcher;
  PageResult r = remote ? render_url_to_page(argv[2], fetcher, options)
                        : render_html_to_page(decode_text_payload(input, ""), options);
  if (!r.error.empty()) {
    std::cerr << "error: " << r.error << "\n";
    return 1;
  }
  bool ok = ppm ? write_ppm(out_path, r.width, r.height, r.pixels)
                : write_png(out_path, r.width, r.height, r.pixels);
  if (!ok) {
    std::cerr << "error: cannot write " << out_path << "\n";
    return 1;
  }
  std::cout << "rendered " << r.width << "x" << r.height << " -> "
            << out_path << " (content height " << r.content_height << ")\n";
  if (dump && r.layout_root) {
    std::cout << to8(dump_layout(*r.layout_root));
  }
  return 0;
}

}  // namespace

int main(int argc, char** argv) {
#ifdef EDGEHTML_HAVE_DESKTOP
  if (argc < 2) return cmd_browse(argc, argv);
#endif
  if (argc < 2 || std::string(argv[1]) == "--help") {
    std::ostream& help = argc < 2 ? std::cerr : std::cout;
    help << "usage: msedge+ <parse-args|parse-protocol|url-kind|theme|"
                 "service-tab-settings|color|tokenize|css-tokenize|"
                 "css-parse|parse-html|render|sandbox-render|browse|js> ...\n";
    return argc < 2 ? 2 : 0;
  }
  std::string cmd = argv[1];
  if (cmd == "parse-args") return cmd_parse_args(argc, argv);
  if (cmd == "parse-protocol") return cmd_parse_protocol(argc, argv);
  if (cmd == "url-kind") return cmd_url_kind(argc, argv);
  if (cmd == "theme") return cmd_theme(argc, argv);
  if (cmd == "service-tab-settings") return cmd_service_tab_settings(argc, argv);
  if (cmd == "color") return cmd_color(argc, argv);
  if (cmd == "tokenize") return cmd_tokenize(argc, argv);
  if (cmd == "css-tokenize") return cmd_css_tokenize(argc, argv);
  if (cmd == "css-parse") return cmd_css_parse(argc, argv);
  if (cmd == "parse-html") return cmd_parse_html(argc, argv);
  if (cmd == "render") return cmd_render(argc, argv);
  if (cmd == "sandbox-render") return cmd_sandbox_render(argc, argv);
  if (cmd == "browse") return cmd_browse(argc, argv);
  if (cmd == "js") return cmd_js(argc, argv);
  std::cerr << "unknown command: " << cmd << "\n";
  return 2;
}
