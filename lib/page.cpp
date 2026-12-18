// SPDX-License-Identifier: MIT
//
// End-to-end static page rendering pipeline.
#include "edgehtml/page.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>

#include "edgehtml/html_parser.h"

namespace edgehtml {
namespace {

char16_t lower_char(char16_t c) {
  return (c >= u'A' && c <= u'Z') ? static_cast<char16_t>(c + 32) : c;
}

bool contains_word_ci(u16string_view text, u16string_view word) {
  std::size_t i = 0;
  while (i < text.size()) {
    while (i < text.size() &&
           (text[i] == u' ' || text[i] == u'\t' || text[i] == u'\n' ||
            text[i] == u'\r')) {
      ++i;
    }
    std::size_t start = i;
    while (i < text.size() && text[i] != u' ' && text[i] != u'\t' &&
           text[i] != u'\n' && text[i] != u'\r') {
      ++i;
    }
    if (i - start == word.size()) {
      bool match = true;
      for (std::size_t k = 0; k < word.size(); ++k) {
        if (lower_char(text[start + k]) != lower_char(word[k])) {
          match = false;
          break;
        }
      }
      if (match) return true;
    }
  }
  return false;
}

bool read_file_text(const std::string& path, std::string* out) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return false;
  std::ostringstream buffer;
  buffer << in.rdbuf();
  *out = buffer.str();
  return true;
}

void collect_page_styles(Node* node, const PageOptions& options,
                         StyleEngine* engine) {
  if (node->is_element()) {
    if (node->tag_name == u"style") {
      engine->add_stylesheet_text(node->text_content());
    } else if (node->tag_name == u"link" && options.load_local_stylesheets) {
      const u16string* rel = node->get_attribute(u"rel");
      const u16string* href = node->get_attribute(u"href");
      if (rel != nullptr && href != nullptr &&
          contains_word_ci(*rel, u"stylesheet")) {
        std::string path = utf16_to_utf8(*href);
        bool remote = path.rfind("http:", 0) == 0 ||
                      path.rfind("https:", 0) == 0 ||
                      path.rfind("//", 0) == 0 || path.rfind("data:", 0) == 0;
        if (!remote && !path.empty()) {
          if (path[0] != '/') {
            if (!options.base_directory.empty())
              path = options.base_directory + "/" + path;
          }
          std::string css;
          if (read_file_text(path, &css)) {
            engine->add_stylesheet_text(utf8_to_utf16(css));
          }
        }
      }
    }
  }
  for (const auto& child : node->children()) {
    collect_page_styles(child.get(), options, engine);
  }
}

}  // namespace

PageResult render_html_to_page(u16string_view html,
                               const PageOptions& options) {
  PageResult result;
  HtmlParseOptions parse_options;
  parse_options.scripting_enabled = options.scripting_enabled;
  HtmlParser parser;
  result.document = parser.parse(html, parse_options);

  StyleContext style_context;
  style_context.viewport_width = options.viewport_width;
  style_context.viewport_height = options.viewport_height;
  StyleEngine engine(style_context);
  if (result.document) {
    collect_page_styles(result.document.get(), options, &engine);
  }
  engine.compute(result.document.get());

  Viewport viewport;
  viewport.width = options.viewport_width;
  viewport.height = options.viewport_height;
  LayoutEngine layout_engine;
  LayoutResult layout = layout_engine.layout(result.document.get(), engine,
                                              viewport);
  result.content_height = layout.content_height;
  result.layout_root = std::move(layout.root);

  int width = static_cast<int>(std::ceil(options.viewport_width));
  int height = static_cast<int>(std::ceil(options.viewport_height));
  if (options.full_page) {
    int full = static_cast<int>(std::ceil(result.content_height));
    if (full > height) height = full;
  }
  if (width < 1) width = 1;
  if (height < 1) height = 1;
  result.width = width;
  result.height = height;

  Framebuffer framebuffer(width, height);
  RenderOptions render_options;
  render_options.background = options.background;
  render_options.debug_boxes = options.debug_boxes;
  if (result.layout_root) {
    Renderer renderer;
    renderer.render(*result.layout_root, framebuffer, render_options);
  } else {
    framebuffer.clear(options.background);
  }
  result.pixels = framebuffer.pixels();
  return result;
}

}  // namespace edgehtml
