// SPDX-License-Identifier: MIT
//
// End-to-end static page pipeline: HTML parse -> stylesheet collection ->
// cascade -> layout -> software rasterization -> pixel buffer.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "edgehtml/dom.h"
#include "edgehtml/layout.h"
#include "edgehtml/net.h"
#include "edgehtml/render.h"
#include "edgehtml/style.h"
#include "edgehtml/types.h"

namespace edgehtml {

class ContentSecurityPolicy;

struct PageOptions {
  float viewport_width = 1024.0f;
  float viewport_height = 768.0f;
  bool scripting_enabled = true;
  bool load_local_stylesheets = true;  // Linked stylesheets; HTTP(S) also needs allow_network.
  std::string base_directory;
  std::string document_url;  // Overrides base_directory for relative references.
  bool load_images = true;
  bool allow_network = false;
  bool allow_local_resources = true;
  bool full_page = false;
  bool truncate_full_page = false;  // Interactive view may display the first 4096px.
  std::uint32_t background = 0xFFFFFFFFu;
  bool debug_boxes = false;
  // Optional policy for subresources and inline styles in the isolated
  // pipeline. The policy must outlive the paint call.
  const ContentSecurityPolicy* csp = nullptr;
};

struct PageResult {
  std::unique_ptr<Node> document;
  std::unique_ptr<LayoutBox> layout_root;
  int width = 0;
  int height = 0;
  std::vector<std::uint32_t> pixels;  // 0xAARRGGBB
  float content_height = 0.0f;
  std::string error;
};

PageResult render_html_to_page(u16string_view html,
                               const PageOptions& options = PageOptions());

// Reflow and repaint an existing DOM without reparsing or rerunning scripts.
// The caller retains the document and must keep it alive while using layout_root.
PageResult paint_document(Node& document, const PageOptions& options,
                          ResourceFetcher& fetcher);

// Downloads an HTTP(S) document. Subresource HTTP(S) loads remain opt-in
// through PageOptions::allow_network. Remote documents cannot read local files.
PageResult render_url_to_page(const std::string& url, ResourceFetcher& fetcher,
                              const PageOptions& options = PageOptions());

}  // namespace edgehtml
