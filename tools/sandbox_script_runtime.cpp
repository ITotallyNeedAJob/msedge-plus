// SPDX-License-Identifier: MIT
// Duktape is an interpreter-only Linux backend. ChakraCore's pinned prebuilt
// interpreter-only configuration fails standalone and is not used here.
#include "sandbox_script_runtime.h"

#include <cstddef>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <string_view>
#include <utility>

#include <duktape.h>
#include <unistd.h>

namespace {
constexpr std::size_t kHeapMax = 64u * 1024u * 1024u;
constexpr std::size_t kBridgeStringMax = 2u * 1024u * 1024u;

struct alignas(std::max_align_t) Allocation { std::size_t size; };

std::string utf8(const char* input, std::size_t size) {
  // Duktape uses CESU-8 for UTF-16 surrogate pairs.
  return edgehtml::utf16_to_utf8(edgehtml::utf8_to_utf16({input, size}));
}

std::string cesu8(std::string_view input) {
  std::string result;
  for (const auto c : edgehtml::utf8_to_utf16(input)) {
    if (c < 0x80) result.push_back(static_cast<char>(c));
    else if (c < 0x800) {
      result.push_back(static_cast<char>(0xc0 | (c >> 6)));
      result.push_back(static_cast<char>(0x80 | (c & 0x3f)));
    } else {
      result.push_back(static_cast<char>(0xe0 | (c >> 12)));
      result.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3f)));
      result.push_back(static_cast<char>(0x80 | (c & 0x3f)));
    }
  }
  return result;
}

class DuktapeRuntime {
 public:
  explicit DuktapeRuntime(edgehtml::JsRuntime::HostCall host) : host_(std::move(host)) {
    context_ = duk_create_heap(allocate, reallocate, release, this, fatal);
    if (!context_) throw std::runtime_error("Duktape heap initialization failed");
    duk_push_heap_stash(context_);
    duk_push_pointer(context_, this);
    duk_put_prop_string(context_, -2, "runtime");
    duk_pop(context_);
    duk_push_c_function(context_, host_call, DUK_VARARGS);
    duk_put_global_string(context_, "__msedgeHost");
    // Do not write web console data to the renderer's IPC stdout.
    duk_push_c_function(context_, ignore, DUK_VARARGS);
    duk_put_global_string(context_, "print");
    duk_push_object(context_);
    for (auto* name : {"log", "warn", "error"}) {
      duk_push_c_function(context_, ignore, DUK_VARARGS);
      duk_put_prop_string(context_, -2, name);
    }
    duk_put_global_string(context_, "console");
    // The embedder has no optional Duktape internal bindings to offer pages.
    duk_push_global_object(context_);
    duk_del_prop_string(context_, -1, "Duktape");
    duk_pop(context_);
  }

  ~DuktapeRuntime() { duk_destroy_heap(context_); }

  edgehtml::JsEvalResult eval(const std::string& source, const std::string&) {
    edgehtml::JsEvalResult result;
    result.ok = duk_peval_lstring(context_, source.data(), source.size()) == DUK_EXEC_SUCCESS;
    duk_size_t size = 0;
    const char* text = duk_safe_to_lstring(context_, -1, &size);
    if (text && size <= kBridgeStringMax)
      (result.ok ? result.value : result.error) = utf8(text, size);
    duk_pop(context_);
    return result;
  }

 private:
  static void* allocate(void* self, duk_size_t size) {
    return reallocate(self, nullptr, size);
  }

  static void* reallocate(void* opaque, void* ptr, duk_size_t size) {
    auto& self = *static_cast<DuktapeRuntime*>(opaque);
    auto* allocation = ptr ? static_cast<Allocation*>(ptr) - 1 : nullptr;
    const auto old = allocation ? allocation->size : 0;
    if (size == 0) {
      self.heap_bytes_ -= old;
      std::free(allocation);
      return nullptr;
    }
    const auto retained = self.heap_bytes_ - old;
    if (size > kHeapMax - retained || sizeof(Allocation) > kHeapMax - retained - size) return nullptr;
    auto* resized = static_cast<Allocation*>(std::realloc(allocation, size + sizeof(Allocation)));
    if (!resized) return nullptr;
    resized->size = size + sizeof(Allocation);
    self.heap_bytes_ = retained + resized->size;
    return resized + 1;
  }

  static void release(void* self, void* ptr) { reallocate(self, ptr, 0); }
  static void fatal(void*, const char*) { _exit(4); }
  static duk_ret_t ignore(duk_context*) { return 0; }

  static duk_ret_t host_call(duk_context* ctx) {
    const auto count = duk_get_top(ctx);
    if (count > 8) return 0;
    duk_push_heap_stash(ctx);
    duk_get_prop_string(ctx, -1, "runtime");
    auto* self = static_cast<DuktapeRuntime*>(duk_get_pointer(ctx, -1));
    duk_pop_2(ctx);
    if (!self) return 0;
    // Finish destruction of C++ temporaries before calling a Duktape operation
    // that can longjmp on allocation failure.
    try {
      std::vector<std::string> args;
      for (duk_idx_t i = 0; i < count; ++i) {
        duk_size_t size = 0;
        const auto* text = duk_get_lstring(ctx, i, &size);
        if (!text || size > kBridgeStringMax) return 0;
        args.push_back(utf8(text, size));
      }
      self->reply_ = cesu8(self->host_(args));
      if (self->reply_.size() > kBridgeStringMax) return 0;
    } catch (...) {
      return 0;
    }
    duk_push_lstring(ctx, self->reply_.data(), self->reply_.size());
    return 1;
  }

  edgehtml::JsRuntime::HostCall host_;
  std::size_t heap_bytes_ = 0;
  duk_context* context_ = nullptr;
  std::string reply_;
};
}  // namespace

edgehtml::PageScript::Evaluate make_sandbox_script_runtime(edgehtml::JsRuntime::HostCall host) {
  auto runtime = std::make_shared<DuktapeRuntime>(std::move(host));
  return [runtime](const std::string& source, const std::string& name) {
    return runtime->eval(source, name);
  };
}
