// SPDX-License-Identifier: MIT
//
// End-to-end static page rendering pipeline.
#include "edgehtml/page.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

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

struct PageResources {
  ResourceFetcher& fetcher;
  const PageOptions& options;
  std::string base_url;
  NetRequestOptions request;
  LayoutImages images;
  std::unordered_map<std::string, std::shared_ptr<const DecodedImage>> decoded;
  std::size_t remaining_loads = 64;
  std::size_t remaining_pixels = 16u * 1024u * 1024u;

  PageResources(ResourceFetcher& source, const PageOptions& opts)
      : fetcher(source), options(opts),
        base_url(opts.document_url.empty()
                     ? base_directory_to_file_url(opts.base_directory)
                     : opts.document_url) {
    request.allow_network = opts.allow_network;
    request.allow_file = opts.allow_local_resources && !is_http_or_https_url(opts.document_url);
    request.use_cache = false;
    request.max_bytes = 8u * 1024u * 1024u;
    request.timeout_ms = 5000;
    request.connect_timeout_ms = 3000;
  }

  NetResponse load(const std::string& url) {
    if (remaining_loads == 0 || url.empty() || base_url.empty()) return {};
    --remaining_loads;
    return fetcher.fetch(url, request);
  }

  std::string resource_url(const u16string* attribute) const {
    if (!attribute || attribute->find_first_not_of(u" \t\r\n\f") == u16string::npos)
      return {};
    return resolve_url(base_url, utf16_to_utf8(*attribute));
  }

  void collect(const Node& node, StyleEngine& engine) {
    if (node.is_element() && node.ns == Namespace::HTML) {
      if (node.tag_name == u"template") return;
      if (node.tag_name == u"style") {
        engine.add_stylesheet_text(node.text_content());
      } else if (node.tag_name == u"link" && options.load_local_stylesheets) {
        const auto* rel = node.get_attribute(u"rel");
        if (rel && contains_word_ci(*rel, u"stylesheet")) {
          auto css = load(resource_url(node.get_attribute(u"href")));
          if (css.ok) engine.add_stylesheet_text(decode_text_payload(css.body, css.content_type));
        }
      } else if (node.tag_name == u"img" && options.load_images) {
        auto url = resource_url(node.get_attribute(u"src"));
        auto it = decoded.find(url);
        if (it == decoded.end() && !url.empty() && remaining_loads && remaining_pixels) {
          std::shared_ptr<const DecodedImage> image;
          auto response = load(url);
          if (response.ok) {
            auto candidate = decode_image(response.body);
            if (candidate.valid() && candidate.pixels.size() <= remaining_pixels) {
              remaining_pixels -= candidate.pixels.size();
              image = std::make_shared<const DecodedImage>(std::move(candidate));
            }
          }
          it = decoded.emplace(std::move(url), std::move(image)).first;
        }
        if (it != decoded.end() && it->second) images.emplace(&node, it->second);
      }
    }
    for (const auto& child : node.children()) collect(*child, engine);
  }
};

}  // namespace

PageResult paint_document(Node& document, const PageOptions& options,
                          ResourceFetcher& fetcher) {
  PageResult result;
  constexpr float max_dimension = 4096.0f;
  auto valid_dimension = [](float v) { return v >= 1 && v <= max_dimension; };
  if (!valid_dimension(options.viewport_width) || !valid_dimension(options.viewport_height)) {
    result.error = "viewport dimensions must be between 1 and 4096";
    return result;
  }
  StyleContext style_context;
  style_context.viewport_width = options.viewport_width;
  style_context.viewport_height = options.viewport_height;
  StyleEngine engine(style_context);
  PageResources resources(fetcher, options);
  resources.collect(document, engine);
  engine.compute(&document);

  Viewport viewport;
  viewport.width = options.viewport_width;
  viewport.height = options.viewport_height;
  LayoutEngine layout_engine;
  LayoutResult layout = layout_engine.layout(&document, engine,
                                              viewport, resources.images);
  result.content_height = layout.content_height;
  result.layout_root = std::move(layout.root);

  int width = static_cast<int>(std::ceil(options.viewport_width));
  int height = static_cast<int>(std::ceil(options.viewport_height));
  if (options.full_page) {
    if (!std::isfinite(result.content_height) ||
        (!options.truncate_full_page && result.content_height > max_dimension)) {
      result.error = "full-page height exceeds 4096 pixels";
      return result;
    }
    int full = static_cast<int>(std::ceil(std::clamp(result.content_height,
                                                     0.0f, max_dimension)));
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

namespace {

PageResult render_page(u16string_view html, const PageOptions& options,
                       ResourceFetcher& fetcher) {
  HtmlParseOptions parse_options;
  parse_options.scripting_enabled = options.scripting_enabled;
  HtmlParser parser;
  auto document = parser.parse(html, parse_options);
  auto result = paint_document(*document, options, fetcher);
  result.document = std::move(document);
  return result;
}

}  // namespace

PageResult render_html_to_page(u16string_view html, const PageOptions& options) {
  ResourceFetcher fetcher;
  return render_page(html, options, fetcher);
}

PageResult render_url_to_page(const std::string& url, ResourceFetcher& fetcher,
                              const PageOptions& options) {
  PageResult failed;
  if (!is_http_or_https_url(url)) {
    failed.error = "expected an HTTP(S) document URL";
    return failed;
  }
  NetRequestOptions request;
  request.allow_file = false;
  request.use_cache = false;
  request.max_bytes = 8u * 1024u * 1024u;
  auto response = fetcher.fetch(url, request);
  if (!response.ok || !is_http_or_https_url(response.final_url)) {
    failed.error = response.error.empty() ? "could not load HTTP(S) document" : response.error;
    return failed;
  }
  auto page_options = options;
  page_options.document_url = response.final_url;
  return render_page(decode_text_payload(response.body, response.content_type),
                     page_options, fetcher);
}

}  // namespace edgehtml
