// SPDX-License-Identifier: MIT
#pragma once

#include <chrono>
#include <memory>
#include <string>

#include "edgehtml/dom.h"

namespace edgehtml {

// Minimal, unsandboxed script host for a trusted local document. The document
// must outlive the host. All calls (including event/timer dispatch) are on the
// same thread. Destroy the host on navigation to discard callbacks and timers.
class PageScript {
 public:
  using Clock = std::chrono::steady_clock;

  explicit PageScript(Node& document);
  ~PageScript();
  void run_inline_scripts();
  bool dispatch_click(const Node& target);  // true if preventDefault() was called
  void run_due_timers(Clock::time_point now = Clock::now());
  bool take_dirty();
  const std::string& last_error() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace edgehtml
