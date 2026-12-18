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
#include "edgehtml/render.h"
#include "edgehtml/style.h"
#include "edgehtml/types.h"

namespace edgehtml {

struct PageOptions {
  float viewport_width = 1024.0f;
  float viewport_height = 768.0f;
  bool scripting_enabled = true;
  bool load_local_stylesheets = true;
  std::string base_directory;
  bool full_page = false;
  std::uint32_t background = 0xFFFFFFFFu;
  bool debug_boxes = false;
};

struct PageResult {
  std::unique_ptr<Node> document;
  std::unique_ptr<LayoutBox> layout_root;
  int width = 0;
  int height = 0;
  std::vector<std::uint32_t> pixels;  // 0xAARRGGBB
  float content_height = 0.0f;
};

PageResult render_html_to_page(u16string_view html,
                               const PageOptions& options = PageOptions());

}  // namespace edgehtml
