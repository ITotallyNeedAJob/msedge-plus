// SPDX-License-Identifier: MIT
#pragma once

#include "edgehtml/page_script.h"

// Only linked into msedge-script-content, never the unsandboxed browser shell.
edgehtml::PageScript::Evaluate make_sandbox_script_runtime(edgehtml::JsRuntime::HostCall host);
