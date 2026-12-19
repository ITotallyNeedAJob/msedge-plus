// SPDX-License-Identifier: MIT
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace edgehtml {

struct JsEvalResult {
  bool ok = false;
  std::string value;   // completion value converted to string
  std::string output;  // text written by print()/console.log()
  std::string error;   // exception description when ok == false
};

// Owns a ChakraCore runtime and one script context. ChakraCore is the
// JavaScript engine that shipped with the legacy Edge shell; MSEdge+ embeds
// it as a library component. A runtime is single-threaded: use one instance
// per thread.
class JsRuntime {
 public:
  using HostCall = std::function<std::string(const std::vector<std::string>&)>;
  explicit JsRuntime(HostCall host_call = {});
  ~JsRuntime();
  JsRuntime(const JsRuntime&) = delete;
  JsRuntime& operator=(const JsRuntime&) = delete;
  JsRuntime(JsRuntime&&) = delete;
  JsRuntime& operator=(JsRuntime&&) = delete;

  // Evaluates UTF-8 JavaScript source. Scripts can call print(...) and
  // console.log(...); their output is returned in JsEvalResult::output.
  JsEvalResult eval(const std::string& script,
                    const std::string& source_name = "<eval>");

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

}  // namespace edgehtml
