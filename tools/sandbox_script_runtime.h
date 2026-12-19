// SPDX-License-Identifier: MIT
#pragma once

#include <functional>
#include <string>
#include <string_view>

#include "edgehtml/page_script.h"

struct SandboxFetchResult {
  bool ok = false;
  int status = 0;
  std::string url;
  std::string content_type;
  std::string body;
  std::string error;
};

// Only linked into msedge-script-content. The supplied loaders perform bounded
// startup and fetch exchanges over the parent's broker channel; they are not a
// socket, OS binding, or unrestricted JavaScript network API.
struct SandboxScriptRuntime {
  edgehtml::PageScript::Evaluate evaluate;
  edgehtml::PageScript::EvaluateModule evaluate_module;
};

using SandboxFetch = std::function<SandboxFetchResult(std::string_view)>;
SandboxScriptRuntime make_sandbox_script_runtime(edgehtml::JsRuntime::HostCall host,
    std::string document_url, edgehtml::PageScript::ExternalScriptLoader load_module,
    SandboxFetch fetch = {});
