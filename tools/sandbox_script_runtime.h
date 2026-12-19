// SPDX-License-Identifier: MIT
#pragma once

#include "edgehtml/page_script.h"

struct SandboxScriptRuntime {
  edgehtml::PageScript::Evaluate evaluate;
  edgehtml::PageScript::EvaluateModule evaluate_module;
};

// Only linked into msedge-script-content. The supplied loader is the startup
// broker, not a socket, OS binding, or general-purpose JavaScript fetch API.
SandboxScriptRuntime make_sandbox_script_runtime(edgehtml::JsRuntime::HostCall host,
    std::string document_url, edgehtml::PageScript::ExternalScriptLoader load_module);
