// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <memory>
#include <optional>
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

// A checked snapshot from an isolated renderer. No DOM or font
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

struct RemoteScriptUpdate {
  std::optional<ContentFrame> frame;
  std::optional<unsigned> next_timer_ms;
  bool default_prevented = false;
};

// One process/DOM per selected remote document. The caller owns the broker
// for the entire lifetime and must serialize calls on its tab worker thread.
class RemoteScriptSession {
 public:
  explicit RemoteScriptSession(ResourceFetcher& broker);
  ~RemoteScriptSession();
  RemoteScriptSession(const RemoteScriptSession&) = delete;
  RemoteScriptSession& operator=(const RemoteScriptSession&) = delete;

  bool start(const NetResponse& document, int width, int height, bool load_assets,
             RemoteScriptUpdate& update, std::string& error);
  bool click(std::uint32_t x, std::uint32_t y, RemoteScriptUpdate& update, std::string& error);
  bool tick(RemoteScriptUpdate& update, std::string& error);
  bool resize(int width, int height, bool load_assets,
              RemoteScriptUpdate& update, std::string& error);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace edgehtml
