// SPDX-License-Identifier: MIT
// QuickJS-NG, linked without its OS/stdio helper modules or a JIT.
#include "sandbox_script_runtime.h"

#include <cstring>
#include <stdexcept>
#include <utility>

#include <quickjs.h>
#include <unistd.h>

#include "edgehtml/detail/sandbox_wire.h"

namespace {
constexpr std::size_t kHeapMax = 64u * 1024u * 1024u;
constexpr std::size_t kBridgeStringMax = 2u * 1024u * 1024u;
constexpr unsigned kJobMax = 512;

class QuickRuntime {
 public:
  QuickRuntime(edgehtml::JsRuntime::HostCall host, std::string url,
               edgehtml::PageScript::ExternalScriptLoader load_module, SandboxFetch fetch)
      : host_(std::move(host)), document_url_(std::move(url)),
        load_module_(std::move(load_module)), fetch_(std::move(fetch)) {
    runtime_ = JS_NewRuntime();
    if (!runtime_) throw std::runtime_error("QuickJS runtime initialization failed");
    JS_SetMemoryLimit(runtime_, kHeapMax);
    JS_SetMaxStackSize(runtime_, 512u * 1024u);
    JS_SetModuleLoaderFunc(runtime_, normalize, load, this);
    JS_SetDynamicImportFunc(runtime_, reject_dynamic_import, nullptr);
    ctx_ = JS_NewContext(runtime_);
    if (!ctx_) { JS_FreeRuntime(runtime_); throw std::runtime_error("QuickJS context initialization failed"); }
    JS_SetContextOpaque(ctx_, this);
    auto global = JS_GetGlobalObject(ctx_);
    JS_SetPropertyStr(ctx_, global, "__msedgeHost", JS_NewCFunction(ctx_, host_call, "host", 0));
    JS_SetPropertyStr(ctx_, global, "__msedgeFetch", JS_NewCFunction(ctx_, fetch_call, "fetch", 1));
    JS_SetPropertyStr(ctx_, global, "print", JS_NewCFunction(ctx_, ignore, "print", 0));
    auto console = JS_NewObject(ctx_);
    for (auto* name : {"log", "warn", "error"})
      JS_SetPropertyStr(ctx_, console, name, JS_NewCFunction(ctx_, ignore, name, 0));
    JS_SetPropertyStr(ctx_, global, "console", console);
    JS_FreeValue(ctx_, global);
  }

  ~QuickRuntime() { JS_FreeContext(ctx_); JS_FreeRuntime(runtime_); }

  edgehtml::JsEvalResult eval(const std::string& source, const std::string& name) {
    auto value = JS_Eval(ctx_, source.c_str(), source.size(), name.c_str(), JS_EVAL_TYPE_GLOBAL);
    edgehtml::JsEvalResult result;
    result.ok = !JS_IsException(value);
    if (result.ok) result.value = string(ctx_, value);
    else result.error = exception(ctx_);
    JS_FreeValue(ctx_, value);
    checkpoint();
    return result;
  }

  edgehtml::JsEvalResult module(std::string_view source_or_ref, bool external) {
    edgehtml::JsEvalResult result;
    JSValue promise;
    loading_ = true;
    if (external) {
      // A script element's src is a URL reference, not a module specifier.
      // Resolve first so a plain filename also works for a module entry point.
      const auto url = edgehtml::resolve_url(document_url_, std::string(source_or_ref));
      promise = JS_LoadModule(ctx_, document_url_.c_str(), url.c_str(), JS_UNDEFINED);
    } else {
      const auto name = document_url_.substr(0, document_url_.find('#')) +
                        "#msedge-inline-" + std::to_string(++inline_id_);
      const std::string source(source_or_ref);
      promise = JS_Eval(ctx_, source.c_str(), source.size(), name.c_str(), JS_EVAL_TYPE_MODULE);
    }
    loading_ = false;
    if (JS_IsException(promise)) {
      result.error = exception(ctx_);
      checkpoint();
    } else {
      checkpoint();
      const auto state = JS_PromiseState(ctx_, promise);
      result.ok = state == JS_PROMISE_FULFILLED;
      if (state == JS_PROMISE_REJECTED) {
        auto reason = JS_PromiseResult(ctx_, promise);
        result.error = string(ctx_, reason);
        JS_FreeValue(ctx_, reason);
        JS_PromiseMarkAsHandled(ctx_, promise);
      } else if (!result.ok) {
        result.error = "Asynchronous module completion is not supported";
      }
      JS_FreeValue(ctx_, promise);
    }
    return result;
  }

 private:
  static std::string string(JSContext* ctx, JSValueConst value) {
    size_t size = 0;
    const auto* text = JS_ToCStringLen(ctx, &size, value);
    if (!text) {
      JS_FreeValue(ctx, JS_GetException(ctx));
      return {};
    }
    std::string result;
    if (size <= kBridgeStringMax) result.assign(text, size);
    JS_FreeCString(ctx, text);
    return result;
  }

  static std::string exception(JSContext* ctx) {
    const auto error = JS_GetException(ctx);
    const auto result = string(ctx, error);
    JS_FreeValue(ctx, error);
    return result;
  }

  void checkpoint() {
    // The parent also bounds wall-clock execution, including an individual job.
    for (unsigned jobs = 0; JS_IsJobPending(runtime_); ++jobs) {
      if (jobs == kJobMax) _exit(4);
      JSContext* job_ctx = nullptr;
      if (JS_ExecutePendingJob(runtime_, &job_ctx) < 0 && job_ctx)
        JS_FreeValue(job_ctx, JS_GetException(job_ctx));
    }
  }

  static JSValue ignore(JSContext*, JSValueConst, int, JSValueConst*) { return JS_UNDEFINED; }

  static JSValue host_call(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* self = static_cast<QuickRuntime*>(JS_GetContextOpaque(ctx));
    if (!self || argc > 8) return JS_UNDEFINED;
    try {
      std::vector<std::string> args;
      for (int i = 0; i < argc; ++i) {
        if (!JS_IsString(argv[i])) return JS_UNDEFINED;
        args.push_back(string(ctx, argv[i]));
      }
      auto reply = self->host_(args);
      if (reply.size() > kBridgeStringMax) return JS_UNDEFINED;
      return JS_NewStringLen(ctx, reply.data(), reply.size());
    } catch (...) {
      return JS_ThrowInternalError(ctx, "DOM callback failed");
    }
  }

  static JSValue fetch_call(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    auto* self = static_cast<QuickRuntime*>(JS_GetContextOpaque(ctx));
    if (!self || argc != 1 || !JS_IsString(argv[0]))
      return JS_ThrowTypeError(ctx, "Invalid fetch request");
    try {
      const auto ref = string(ctx, argv[0]);
      if (ref.size() > sandbox_wire::kUrlMax)
        return JS_ThrowTypeError(ctx, "Fetch URL is too long");
      const auto url = edgehtml::resolve_url(self->document_url_, ref);
      if (url.size() > sandbox_wire::kUrlMax || !edgehtml::is_http_or_https_url(url))
        return JS_ThrowTypeError(ctx, "Unsupported fetch URL");
      if (!self->fetch_)
        return JS_ThrowTypeError(ctx, "Network fetch is unavailable");
      auto result = self->fetch_(url);
      if (!result.ok)
        return JS_ThrowTypeError(ctx, "%s",
            result.error.empty() ? "Failed to fetch" : result.error.c_str());
      if (static_cast<std::size_t>(result.status) > 999u ||
          result.url.find('\n') != std::string::npos ||
          result.content_type.find('\n') != std::string::npos)
        return JS_ThrowInternalError(ctx, "Invalid fetch response");
      std::string reply = std::to_string(result.status) + "\n" + result.url + "\n" +
                          result.content_type + "\n" + result.body;
      if (reply.size() > kBridgeStringMax)
        return JS_ThrowRangeError(ctx, "Fetch response is too large");
      return JS_NewStringLen(ctx, reply.data(), reply.size());
    } catch (...) {
      return JS_ThrowInternalError(ctx, "Fetch failed");
    }
  }

  static char* normalize(JSContext* ctx, const char* base, const char* name, void* opaque) {
    auto& self = *static_cast<QuickRuntime*>(opaque);
    try {
      const std::string_view ref(name);
      if (self.loading_ && ref.size() <= sandbox_wire::kUrlMax &&
          (ref.substr(0, 2) == "./" || ref.substr(0, 3) == "../" ||
           (!ref.empty() && ref.front() == '/') || edgehtml::is_http_or_https_url(std::string(ref)))) {
        const auto url = edgehtml::resolve_url(base, std::string(ref));
        if (url.size() <= sandbox_wire::kUrlMax && edgehtml::is_http_or_https_url(url)) {
          auto* copy = js_strdup(ctx, url.c_str());
          if (!copy) JS_ThrowOutOfMemory(ctx);
          return copy;
        }
      }
    } catch (...) { /* Convert allocation/URL errors to a script exception. */ }
    JS_ThrowTypeError(ctx, "Unsupported module specifier");
    return nullptr;
  }

  static JSModuleDef* load(JSContext* ctx, const char* url, void* opaque) {
    auto& self = *static_cast<QuickRuntime*>(opaque);
    if (self.loading_) try {
      if (auto source = self.load_module_(url)) {
        const auto compiled = JS_Eval(ctx, source->c_str(), source->size(), url,
                                      JS_EVAL_TYPE_MODULE | JS_EVAL_FLAG_COMPILE_ONLY);
        if (JS_IsException(compiled)) return nullptr;
        auto* module = static_cast<JSModuleDef*>(JS_VALUE_GET_PTR(compiled));
        JS_FreeValue(ctx, compiled); // The engine's loaded module list owns the module.
        return module;
      }
    } catch (...) { /* Convert allocation/broker errors to a script exception. */ }
    JS_ThrowReferenceError(ctx, "Module source denied or unavailable");
    return nullptr;
  }

  static void reject_dynamic_import(JSContext* ctx, const char*, const char*, JSValue token,
                                    JSValueConst, void*) {
    JS_ThrowTypeError(ctx, "Dynamic import is not supported");
    JS_FinishDynamicImport(ctx, token, JS_EXCEPTION, JS_GetException(ctx));
  }

  edgehtml::JsRuntime::HostCall host_;
  std::string document_url_;
  edgehtml::PageScript::ExternalScriptLoader load_module_;
  SandboxFetch fetch_;
  JSRuntime* runtime_ = nullptr;
  JSContext* ctx_ = nullptr;
  bool loading_ = false;
  unsigned inline_id_ = 0;
};
}  // namespace

SandboxScriptRuntime make_sandbox_script_runtime(edgehtml::JsRuntime::HostCall host,
    std::string url, edgehtml::PageScript::ExternalScriptLoader load_module,
    SandboxFetch fetch) {
  auto runtime = std::make_shared<QuickRuntime>(std::move(host), std::move(url),
                                                std::move(load_module), std::move(fetch));
  return {
    [runtime](const std::string& source, const std::string& name) { return runtime->eval(source, name); },
    [runtime](std::string_view source, bool external) { return runtime->module(source, external); }
  };
}
