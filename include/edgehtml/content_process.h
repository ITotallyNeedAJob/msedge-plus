// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "edgehtml/net.h"

namespace edgehtml {

struct ContentLink {
  std::uint32_t left, top, right, bottom;  // half-open, in document pixels
  std::string url;
};

struct ContentAnchor {
  std::uint32_t y;
  std::string id;
};

// A checked, immutable-by-convention snapshot after child exit. No DOM or font
// handles cross the process boundary.
struct ContentFrame {
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::uint32_t content_height = 0;
  std::string title;
  std::vector<ContentLink> links;
  std::vector<ContentAnchor> anchors;
  std::vector<std::uint32_t> pixels;
};

bool render_remote_content(const NetResponse& document, ResourceFetcher& broker,
                           int width, int viewport_height, bool load_assets,
                           ContentFrame& frame, std::string& error);

}  // namespace edgehtml
