// SPDX-License-Identifier: MIT
#pragma once

#include <chrono>
#include <memory>
#include <string>

#include "edgehtml/browser_tab.h"

namespace edgehtml {

// Only immutable pixels and display state cross the thread boundary. Each tab's
// DOM, layout, fetcher and ChakraCore context live on its own worker thread.
struct BrowserPresentation {
  std::string url;
  std::string title;
  std::string status;
  std::shared_ptr<const std::vector<std::uint32_t>> pixels;
  int width = 0;
  int height = 0;
  float scroll_offset = 0;
  std::size_t scroll_revision = 0;
  std::size_t frame_revision = 0;
  bool can_back = false;
  bool can_forward = false;
};

class BrowserWorker {
 public:
  explicit BrowserWorker(BrowserOptions options = {},
                         ResourceFetcher::TransportFn transport = {});
  ~BrowserWorker();

  BrowserWorker(const BrowserWorker&) = delete;
  BrowserWorker& operator=(const BrowserWorker&) = delete;

  void navigate(std::string address);
  void back();
  void forward();
  void reload();
  void stop();
  void click(float x, float y, std::size_t frame_revision);
  void remember_scroll(float offset, std::size_t frame_revision, std::size_t scroll_revision);
  void resize(int width, int height);
  void set_remote_assets(bool enabled);
  bool loading() const;

  // Returns only the newest pending update, if any. Never blocks by default.
  std::shared_ptr<const BrowserPresentation> take_update(
      std::chrono::milliseconds timeout = {});

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace edgehtml
