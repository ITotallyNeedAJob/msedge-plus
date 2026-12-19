// SPDX-License-Identifier: MIT
//
// End-to-end static page rendering pipeline.
#include "edgehtml/page.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

#include "edgehtml/csp.h"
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

struct CssImport {
  std::string url;
  std::vector<CssToken> media;
};

bool parse_css_import(const CssAtRule& rule, CssImport* out) {
  if (rule.name != u"import") return false;
  std::size_t i = 0;
  auto skip_space = [&]() {
    while (i < rule.prelude.size() &&
           (rule.prelude[i].type == CssTokenType::Whitespace ||
            rule.prelude[i].type == CssTokenType::EndOfFile)) {
      ++i;
    }
  };
  skip_space();
  if (i >= rule.prelude.size()) return false;
  const CssToken* token = &rule.prelude[i++];
  if (token->type == CssTokenType::String ||
      token->type == CssTokenType::Uri) {
    out->url = utf16_to_utf8(token->string);
  } else if (token->is_function(u"url")) {
    skip_space();
    if (i >= rule.prelude.size()) return false;
    const CssToken& value = rule.prelude[i++];
    if (value.type != CssTokenType::String &&
        value.type != CssTokenType::Uri &&
        value.type != CssTokenType::Ident)
      return false;
    out->url = utf16_to_utf8(value.string);
    skip_space();
    if (i >= rule.prelude.size() ||
        rule.prelude[i].type != CssTokenType::RParen)
      return false;
    ++i;
  } else {
    return false;
  }
  if (out->url.empty()) return false;
  out->media.assign(rule.prelude.begin() + static_cast<std::ptrdiff_t>(i),
                    rule.prelude.end());
  return true;
}

struct PageResources {
  ResourceFetcher& fetcher;
  const PageOptions& options;
  std::string base_url;
  NetRequestOptions request;
  LayoutImages images;
  std::unordered_map<std::string, std::shared_ptr<const DecodedImage>> decoded;
  std::unordered_set<std::string> active_stylesheets;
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

  // Shared bounded decode cache for <img> and CSS background images.
  std::shared_ptr<const DecodedImage> load_image(const std::string& url) {
    if (url.empty()) return nullptr;
    auto it = decoded.find(url);
    if (it != decoded.end()) return it->second;
    std::shared_ptr<const DecodedImage> image;
    if (remaining_loads && remaining_pixels) {
      auto response = load(url);
      if (response.ok) {
        auto candidate = decode_image(response.body);
        if (candidate.valid() && candidate.pixels.size() <= remaining_pixels) {
          remaining_pixels -= candidate.pixels.size();
          image = std::make_shared<const DecodedImage>(std::move(candidate));
        }
      }
    }
    decoded.emplace(url, image);
    return image;
  }

  std::string resource_url(const u16string* attribute) const {
    if (!attribute || attribute->find_first_not_of(u" \t\r\n\f") == u16string::npos)
      return {};
    return resolve_url(base_url, utf16_to_utf8(*attribute));
  }

  void add_stylesheet_text(const u16string& text, const std::string& sheet_url,
                           StyleEngine& engine) {
    const bool track_url = !sheet_url.empty();
    if (track_url && !active_stylesheets.insert(sheet_url).second) return;

    CssStylesheet sheet = parse_stylesheet(text);
    CssStylesheet kept;
    kept.rules = std::move(sheet.rules);
    MediaContext media;
    media.width = options.viewport_width;
    media.height = options.viewport_height;
    media.print = false;
    for (auto& at : sheet.at_rules) {
      if (at.name != u"import") {
        kept.at_rules.push_back(std::move(at));
        continue;
      }
      CssImport import;
      if (!parse_css_import(at, &import) ||
          !media_query_matches(import.media, media))
        continue;
      const std::string url = resolve_url(sheet_url, import.url);
      if (url.empty() || active_stylesheets.count(url) != 0) continue;
      if (options.csp != nullptr &&
          !options.csp->allows(CspResource::Style, url)) continue;
      NetResponse response = load(url);
      if (!response.ok) continue;
      const std::string final_url =
          response.final_url.empty() ? url : response.final_url;
      add_stylesheet_text(
          decode_text_payload(response.body, response.content_type), final_url,
          engine);
    }
    engine.add_stylesheet(std::move(kept));
    if (track_url) active_stylesheets.erase(sheet_url);
  }

  void collect(const Node& node, StyleEngine& engine) {
    if (node.is_element() && node.ns == Namespace::HTML) {
      if (node.tag_name == u"template") return;
      if (node.tag_name == u"style") {
        const u16string* nonce_attr = node.get_attribute(u"nonce");
        const std::string nonce =
            nonce_attr ? utf16_to_utf8(*nonce_attr) : std::string{};
        if (options.csp == nullptr ||
            options.csp->allows_inline(CspResource::Style,
                                      utf16_to_utf8(node.text_content()), nonce))
          add_stylesheet_text(node.text_content(), base_url, engine);
      } else if (node.tag_name == u"link" && options.load_local_stylesheets) {
        const auto* rel = node.get_attribute(u"rel");
        if (rel && contains_word_ci(*rel, u"stylesheet")) {
          const std::string url = resource_url(node.get_attribute(u"href"));
          if (options.csp == nullptr ||
              options.csp->allows(CspResource::Style, url)) {
            auto css = load(url);
            if (css.ok) {
              const std::string final_url =
                  css.final_url.empty() ? url : css.final_url;
              add_stylesheet_text(
                  decode_text_payload(css.body, css.content_type), final_url,
                  engine);
            }
          }
        }
      } else if (node.tag_name == u"img" && options.load_images) {
        auto url = resource_url(node.get_attribute(u"src"));
        if (options.csp == nullptr ||
            options.csp->allows(CspResource::Image, url)) {
          auto image = load_image(url);
          if (image) images.emplace(&node, image);
        }
      }
    }
    for (const auto& child : node.children()) collect(*child, engine);
  }

  // Background-image URLs only exist after the cascade, so this runs after
  // StyleEngine::compute. The decoded images are attached to layout boxes by
  // node pointer once layout has produced them.
  void collect_background_images(const Node& node, StyleEngine& engine,
                                 LayoutImages& out) {
    if (!options.load_images) return;
    if (node.is_element() && node.ns == Namespace::HTML) {
      const ComputedStyle* style = engine.style_for(&node);
      if (style != nullptr && style->display != Display::None &&
          !style->background_image_url.empty()) {
        const std::string url =
            resolve_url(base_url, utf16_to_utf8(style->background_image_url));
        if (options.csp == nullptr ||
            options.csp->allows(CspResource::Image, url)) {
          auto image = load_image(url);
          if (image) out.emplace(&node, image);
        }
      }
    }
    for (const auto& child : node.children())
      collect_background_images(*child, engine, out);
  }
};

}  // namespace

PageResult paint_document(Node& document, const PageOptions& options,
                          ResourceFetcher& fetcher) {
  PageResult result;
  constexpr float max_viewport_dimension = 4096.0f;
  // Full-page rendering may exceed the viewport cap; the framebuffer is
  // width x height x 4 bytes, so 32768 px at 1024 wide is 128 MiB.
  constexpr float max_full_page_height = 32768.0f;
  auto valid_dimension = [](float v) {
    return v >= 1 && v <= max_viewport_dimension;
  };
  if (!valid_dimension(options.viewport_width) || !valid_dimension(options.viewport_height)) {
    result.error = "viewport dimensions must be between 1 and 4096";
    return result;
  }
  StyleContext style_context;
  style_context.viewport_width = options.viewport_width;
  style_context.viewport_height = options.viewport_height;
  style_context.csp = options.csp;
  StyleEngine engine(style_context);
  PageResources resources(fetcher, options);
  resources.collect(document, engine);
  engine.compute(&document);
  LayoutImages backgrounds;
  resources.collect_background_images(document, engine, backgrounds);

  Viewport viewport;
  viewport.width = options.viewport_width;
  viewport.height = options.viewport_height;
  viewport.quirks = document.quirks_mode;
  LayoutEngine layout_engine;
  LayoutResult layout = layout_engine.layout(&document, engine,
                                              viewport, resources.images);
  if (layout.root && !backgrounds.empty()) {
    auto attach = [&](LayoutBox& box, auto&& self) -> void {
      auto it = backgrounds.find(box.node);
      if (it != backgrounds.end()) box.background_image = it->second;
      for (auto& child : box.children) self(*child, self);
    };
    attach(*layout.root, attach);
  }
  result.content_height = layout.content_height;
  result.layout_root = std::move(layout.root);

  int width = static_cast<int>(std::ceil(options.viewport_width));
  int height = static_cast<int>(std::ceil(options.viewport_height));
  if (options.full_page) {
    if (!std::isfinite(result.content_height) ||
        (!options.truncate_full_page &&
         result.content_height > max_full_page_height)) {
      result.error = "full-page height exceeds 32768 pixels";
      return result;
    }
    int full = static_cast<int>(std::ceil(std::clamp(
        result.content_height, 0.0f, max_full_page_height)));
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
