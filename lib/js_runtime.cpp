// SPDX-License-Identifier: MIT
//
// ChakraCore embedding layer for MSEdge+. The legacy Edge shell executed page
// scripts in Chakra (the same engine ChakraCore was open-sourced from); this
// wraps the stable JsRT C API and exposes print()/console.log() to scripts.
#include "edgehtml/js_runtime.h"

#include <cstring>
#include <stdexcept>
#include <string>
#include <utility>

#ifdef EDGEHTML_HAVE_CHAKRA
#include <ChakraCore.h>
#endif

namespace edgehtml {

#ifdef EDGEHTML_HAVE_CHAKRA
namespace {

std::string error_code_string(JsErrorCode code) {
  return "ChakraCore error " + std::to_string(static_cast<unsigned>(code));
}

bool copy_js_string(JsValueRef value, std::string* out) {
  JsValueRef string_value = JS_INVALID_REFERENCE;
  if (JsConvertValueToString(value, &string_value) != JsNoError) return false;
  size_t length = 0;
  if (JsCopyString(string_value, nullptr, 0, &length) != JsNoError) return false;
  std::string buffer(length + 1, '\0');
  size_t written = 0;
  if (JsCopyString(string_value, buffer.data(), buffer.size(), &written) !=
      JsNoError) {
    return false;
  }
  buffer.resize(written > length ? length : written);
  *out = std::move(buffer);
  return true;
}

bool get_property(JsValueRef object, const char* name, JsValueRef* out) {
  JsPropertyIdRef id = JS_INVALID_REFERENCE;
  if (JsCreatePropertyId(name, std::strlen(name), &id) != JsNoError) {
    return false;
  }
  return JsGetProperty(object, id, out) == JsNoError;
}

bool get_property_string(JsValueRef object, const char* name,
                         std::string* out) {
  JsValueRef value = JS_INVALID_REFERENCE;
  if (!get_property(object, name, &value)) return false;
  return copy_js_string(value, out);
}

bool get_property_int(JsValueRef object, const char* name, int* out) {
  JsValueRef value = JS_INVALID_REFERENCE;
  if (!get_property(object, name, &value)) return false;
  double number = 0.0;
  if (JsNumberToDouble(value, &number) != JsNoError) return false;
  *out = static_cast<int>(number);
  return true;
}

}  // namespace

struct JsRuntime::Impl {
  JsRuntimeHandle runtime = JS_INVALID_RUNTIME_HANDLE;
  JsContextRef context = JS_INVALID_REFERENCE;
  JsSourceContext source_context = 0;
  std::string output;

  static JsValueRef undefined_value() {
    JsValueRef value = JS_INVALID_REFERENCE;
    if (JsGetUndefinedValue(&value) != JsNoError) return JS_INVALID_REFERENCE;
    return value;
  }

  static JsValueRef CHAKRA_CALLBACK print_callback(
      JsValueRef /*callee*/, bool /*is_construct_call*/, JsValueRef* arguments,
      unsigned short argument_count, void* callback_state) {
    auto* self = static_cast<Impl*>(callback_state);
    if (!self) return undefined_value();
    for (unsigned short i = 1; i < argument_count; ++i) {
      if (i > 1) self->output.push_back(' ');
      std::string text;
      if (copy_js_string(arguments[i], &text)) {
        self->output += text;
      } else {
        self->output += "<unprintable>";
      }
    }
    self->output.push_back('\n');
    return undefined_value();
  }

  void set_property(JsValueRef object, const char* name, JsValueRef value) {
    JsPropertyIdRef id = JS_INVALID_REFERENCE;
    if (JsCreatePropertyId(name, std::strlen(name), &id) != JsNoError) {
      throw std::runtime_error(error_code_string(JsErrorInvalidArgument));
    }
    JsErrorCode err = JsSetProperty(object, id, value, true);
    if (err != JsNoError) throw std::runtime_error(error_code_string(err));
  }

  void install_builtins() {
    JsValueRef global = JS_INVALID_REFERENCE;
    JsErrorCode err = JsGetGlobalObject(&global);
    if (err != JsNoError) throw std::runtime_error(error_code_string(err));

    JsValueRef print_fn = JS_INVALID_REFERENCE;
    err = JsCreateFunction(&Impl::print_callback, this, &print_fn);
    if (err != JsNoError) throw std::runtime_error(error_code_string(err));
    set_property(global, "print", print_fn);

    JsValueRef console_obj = JS_INVALID_REFERENCE;
    err = JsCreateObject(&console_obj);
    if (err != JsNoError) throw std::runtime_error(error_code_string(err));
    JsValueRef log_fn = JS_INVALID_REFERENCE;
    err = JsCreateFunction(&Impl::print_callback, this, &log_fn);
    if (err != JsNoError) throw std::runtime_error(error_code_string(err));
    set_property(console_obj, "log", log_fn);
    set_property(console_obj, "error", log_fn);
    set_property(console_obj, "warn", log_fn);
    set_property(global, "console", console_obj);
  }

  Impl() {
    JsErrorCode err = JsCreateRuntime(JsRuntimeAttributeDisableBackgroundWork,
                                      nullptr, &runtime);
    if (err != JsNoError) throw std::runtime_error(error_code_string(err));
    err = JsCreateContext(runtime, &context);
    if (err != JsNoError) {
      JsDisposeRuntime(runtime);
      runtime = JS_INVALID_RUNTIME_HANDLE;
      throw std::runtime_error(error_code_string(err));
    }
    JsContextRef previous = JS_INVALID_REFERENCE;
    JsGetCurrentContext(&previous);
    err = JsSetCurrentContext(context);
    if (err != JsNoError) {
      JsDisposeRuntime(runtime);
      runtime = JS_INVALID_RUNTIME_HANDLE;
      throw std::runtime_error(error_code_string(err));
    }
    try {
      install_builtins();
    } catch (...) {
      JsSetCurrentContext(previous);
      JsDisposeRuntime(runtime);
      runtime = JS_INVALID_RUNTIME_HANDLE;
      throw;
    }
    JsSetCurrentContext(previous);
  }

  ~Impl() {
    if (runtime == JS_INVALID_RUNTIME_HANDLE) return;
    JsContextRef current = JS_INVALID_REFERENCE;
    if (JsGetCurrentContext(&current) == JsNoError && current == context) {
      JsSetCurrentContext(JS_INVALID_REFERENCE);
    }
    JsDisposeRuntime(runtime);
    runtime = JS_INVALID_RUNTIME_HANDLE;
  }

  std::string describe_exception() {
    JsValueRef metadata = JS_INVALID_REFERENCE;
    if (JsGetAndClearExceptionWithMetadata(&metadata) == JsNoError) {
      std::string exception_text;
      std::string url_text;
      std::string source_text;
      int line = -1;
      int column = -1;
      get_property_string(metadata, "exception", &exception_text);
      get_property_string(metadata, "url", &url_text);
      get_property_string(metadata, "source", &source_text);
      get_property_int(metadata, "line", &line);
      get_property_int(metadata, "column", &column);
      if (!exception_text.empty()) {
        std::string result = exception_text;
        if (line >= 0) {
          result += " (line " + std::to_string(line + 1) + ", column " +
                    std::to_string(column >= 0 ? column + 1 : 0) + ")";
        }
        if (!url_text.empty()) result += " in " + url_text;
        if (!source_text.empty()) result += "\n  " + source_text;
        return result;
      }
    }
    JsValueRef exception = JS_INVALID_REFERENCE;
    if (JsGetAndClearException(&exception) == JsNoError) {
      std::string text;
      if (copy_js_string(exception, &text) && !text.empty()) return text;
    }
    return "JavaScript exception";
  }

  JsEvalResult eval(const std::string& script,
                    const std::string& source_name) {
    JsEvalResult result;
    output.clear();

    JsContextRef previous = JS_INVALID_REFERENCE;
    JsGetCurrentContext(&previous);
    JsErrorCode err = JsSetCurrentContext(context);
    if (err != JsNoError) {
      result.error = error_code_string(err);
      return result;
    }

    JsValueRef script_value = JS_INVALID_REFERENCE;
    const char* script_data = script.empty() ? "" : script.data();
    err = JsCreateString(script_data, script.size(), &script_value);
    if (err != JsNoError) {
      result.error = error_code_string(err);
      result.output = output;
      JsSetCurrentContext(previous);
      return result;
    }

    JsValueRef source_url = JS_INVALID_REFERENCE;
    const char* url_data = source_name.empty() ? "<eval>" : source_name.data();
    err = JsCreateString(url_data, source_name.empty() ? 6 : source_name.size(),
                         &source_url);
    if (err != JsNoError) {
      result.error = error_code_string(err);
      result.output = output;
      JsSetCurrentContext(previous);
      return result;
    }

    JsValueRef value = JS_INVALID_REFERENCE;
    err = JsRun(script_value, source_context++, source_url,
                JsParseScriptAttributeNone, &value);
    if (err != JsNoError) {
      result.ok = false;
      result.error = describe_exception();
      result.output = output;
      JsSetCurrentContext(previous);
      return result;
    }

    result.ok = true;
    if (!copy_js_string(value, &result.value)) result.value.clear();
    result.output = output;
    JsSetCurrentContext(previous);
    return result;
  }
};

JsRuntime::JsRuntime() : impl_(std::make_unique<Impl>()) {}
JsRuntime::~JsRuntime() = default;

JsEvalResult JsRuntime::eval(const std::string& script,
                             const std::string& source_name) {
  return impl_->eval(script, source_name);
}

#else  // !EDGEHTML_HAVE_CHAKRA

struct JsRuntime::Impl {};

JsRuntime::JsRuntime() : impl_(std::make_unique<Impl>()) {}
JsRuntime::~JsRuntime() = default;

JsEvalResult JsRuntime::eval(const std::string& /*script*/,
                             const std::string& /*source_name*/) {
  JsEvalResult result;
  result.error =
      "MSEdge+ was built without ChakraCore (configure with "
      "-DEDGEHTML_WITH_CHAKRA=ON and -DEDGEHTML_CHAKRA_ROOT=...)";
  return result;
}

#endif  // EDGEHTML_HAVE_CHAKRA

}  // namespace edgehtml
