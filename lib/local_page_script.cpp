// SPDX-License-Identifier: MIT
#include "edgehtml/page_script.h"

#include <utility>

namespace edgehtml {

PageScript::PageScript(Node& document)
    : PageScript(document, [](JsRuntime::HostCall bridge) -> Evaluate {
        auto runtime = std::make_shared<JsRuntime>(std::move(bridge));
        return [runtime](const std::string& script, const std::string& name) {
          return runtime->eval(script, name);
        };
      }) {}

}  // namespace edgehtml
