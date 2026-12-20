// SPDX-License-Identifier: MIT
#pragma once

#include <chrono>
#include <memory>
#include <optional>
#include <string>

#include "edgehtml/dom.h"
#include "edgehtml/js_runtime.h"

namespace edgehtml {

// Minimal script host; its caller controls the process security boundary. The document
// must outlive the host. All calls (including event/timer dispatch) are on the
// same thread. Destroy the host on navigation to discard callbacks and timers.
class PageScript {
 public:
  using Clock = std::chrono::steady_clock;

  using Evaluate = std::function<JsEvalResult(const std::string&, const std::string&)>;
  using RuntimeFactory = std::function<Evaluate(JsRuntime::HostCall)>;
  using CookieGetter = std::function<std::string()>;
  using CookieSetter = std::function<void(std::string_view)>;
  // Returns true when a script may run. `src` is the code for inline elements
  // (or the URL for external ones) and `nonce` is the element's nonce attribute.
  using ScriptPolicy =
      std::function<bool(bool inline_element, std::string_view src,
                         std::string_view nonce)>;
  explicit PageScript(Node& document);  // Trusted local ChakraCore host.
  PageScript(Node& document, const RuntimeFactory& make_runtime);
  ~PageScript();
  // Startup-only classic script snapshot. The loader, if supplied, applies URL,
  // response and process-boundary policy; trusted local mode supplies no loader.
  using ExternalScriptLoader = std::function<std::optional<std::string>(std::string_view)>;
  using EvaluateModule = std::function<JsEvalResult(std::string_view, bool external)>;
  void run_startup_scripts(const ExternalScriptLoader& load_external,
                           const EvaluateModule& evaluate_module);
  void run_classic_scripts(const ExternalScriptLoader& load_external);
  void run_inline_scripts();
  bool dispatch_click(const Node& target);  // true if preventDefault() was called
  bool dispatch_submit(const Node& form);    // true if preventDefault() was called
  void run_due_timers(Clock::time_point now = Clock::now());
  bool take_dirty();
  // document.cookie backing store. Without a getter/setter the bindings
  // return an empty string and ignore assignments (fail closed).
  void set_cookie_access(CookieGetter getter, CookieSetter setter);
  // Content-Security-Policy gate for script elements and inline handlers.
  void set_script_policy(ScriptPolicy policy);
  bool available() const;
  std::optional<std::chrono::milliseconds> timer_delay() const;
  const std::string& last_error() const;

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace edgehtml
