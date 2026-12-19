// SPDX-License-Identifier: MIT
// Portable browser-host glue; this is not a reconstruction of the WinRT DOM ABI.
#include "edgehtml/page_script.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <limits>
#include <string_view>
#include <vector>

#include "edgehtml/form.h"
#include "edgehtml/net.h"

namespace edgehtml {
namespace {

constexpr char kBindings[] =
#include "page_bindings.inc"
    ;

std::int64_t number(std::string_view s) {
  std::int64_t n = 0;
  auto result = std::from_chars(s.data(), s.data() + s.size(), n);
  return result.ec == std::errc() && result.ptr == s.data() + s.size() ? n : 0;
}

u16string_view trim_html_space(u16string_view text) {
  constexpr u16string_view space = u" \t\r\n\f";
  const auto first = text.find_first_not_of(space);
  return first == u16string_view::npos ? u16string_view{} :
      text.substr(first, text.find_last_not_of(space) - first + 1);
}

struct ScriptJob {
  std::string source_or_ref;
  bool external;
  bool deferred;
  bool module;
};

void collect_scripts(const Node& node, bool allow_external, bool allow_modules,
                     std::vector<ScriptJob>& scripts) {
  if (scripts.size() >= 128) return;
  if (node.is_element() && node.ns == Namespace::HTML) {
    if (node.tag_name == u"template" || node.tag_name == u"noscript") return;
    if (node.tag_name == u"script") {
      const auto* type = node.get_attribute(u"type");
      const auto essence = type ? trim_html_space(*type) : u16string_view{};
      const bool module = equals_case_insensitive(essence, u"module");
      if (!module && allow_modules && node.has_attribute(u"nomodule")) return;
      if (module) {
        if (!allow_modules || node.has_attribute(u"async")) return;
      } else if (!essence.empty() && (essence.size() > 32 ||
                 !is_classic_javascript_mime(utf16_to_utf8(essence)))) return;
      if (const auto* src = node.get_attribute(u"src")) {
        // Async scheduling and SRI are not implemented. In particular, never
        // execute an integrity-tagged script without verifying that integrity.
        if ((!allow_external && !module) || node.has_attribute(u"async") ||
            node.has_attribute(u"integrity")) return;
        const auto ref = trim_html_space(*src);
        if (!ref.empty() && ref.size() <= 8192)
          scripts.push_back({utf16_to_utf8(ref), true, module || node.has_attribute(u"defer"), module});
      } else {
        scripts.push_back({utf16_to_utf8(node.text_content()), false, module, module});
      }
      return;
    }
  }
  for (const auto& child : node.children()) collect_scripts(*child, allow_external, allow_modules, scripts);
}

}  // namespace

struct PageScript::Impl {
  Node& document;
  std::vector<const Node*> nodes;
  std::vector<std::unique_ptr<Node>> detached;
  std::string error;
  Clock::time_point epoch = Clock::now();
  std::int64_t current_time = 0;
  std::int64_t next_due = std::numeric_limits<std::int64_t>::max();
  bool dirty = false;
  bool initialized = false;
  bool ran_scripts = false;
  Evaluate evaluate;
  std::function<std::string()> cookie_get;
  std::function<void(std::string_view)> cookie_set;
  ScriptPolicy script_policy;

  Impl(Node& doc, const RuntimeFactory& make_runtime)
      : document(doc), nodes{nullptr, &doc},
        evaluate(make_runtime([this](const std::vector<std::string>& args) { return call(args); })) {
    initialized = eval(kBindings, "<DOM bindings>").ok;
  }

  JsEvalResult eval(const std::string& source, const std::string& name) {
    auto result = evaluate(source, name);
    if (!result.ok) error = result.error;
    return result;
  }

  std::string handle(const Node* n) {
    if (!n) return "0";
    auto it = std::find(nodes.begin(), nodes.end(), n);
    if (it != nodes.end()) return std::to_string(it - nodes.begin());
    if (nodes.size() >= 4096) return "0";
    nodes.push_back(n);
    return std::to_string(nodes.size() - 1);
  }

  bool replace_text(Node& n, const u16string& text) {
    // Retain detached element subtrees while JavaScript wrappers can exist.
    if (detached.size() + n.children().size() > 4096) return false;
    while (!n.children().empty()) {
      auto child = n.remove_child(n.children().back().get());
      if (child->is_element()) detached.push_back(std::move(child));
    }
    if (!text.empty()) n.append_text(text);
    dirty = true;
    return true;
  }

  std::int64_t milliseconds(Clock::time_point time) const {
    return std::chrono::duration_cast<std::chrono::milliseconds>(time - epoch).count();
  }

  std::string call(const std::vector<std::string>& args) {
    if (args.empty()) return {};
    const auto& op = args[0];
    if (op == "now") return std::to_string(std::max(current_time, milliseconds(Clock::now())));
    if (op == "schedule" && args.size() == 2) {
      next_due = args[1].empty() ? std::numeric_limits<std::int64_t>::max() : number(args[1]);
      return {};
    }
    if (op == "error" && args.size() == 2) { error = args[1]; return {}; }
    if (op == "cookie") return cookie_get ? cookie_get() : std::string{};
    if (op == "inlineAllowed")
      return script_policy && !script_policy(true, {}) ? std::string{} : "1";
    if (op == "setCookie" && args.size() == 2) {
      if (cookie_set && args[1].size() <= CookieJar::kMaxHeaderBytes)
        cookie_set(args[1]);
      return {};
    }
    if (op == "body") return handle(document.body_element());
    if (op == "root") return handle(document.document_element());
    if (op == "id" && args.size() == 2) return handle(document.get_element_by_id(utf8_to_utf16(args[1])));
    if (args.size() < 2) return {};
    const auto id = number(args[1]);
    if (id <= 0 || static_cast<std::size_t>(id) >= nodes.size()) return {};
    Node& n = *const_cast<Node*>(nodes[static_cast<std::size_t>(id)]);
    if (op == "parent") return handle(n.parent());
    if (op == "parentElement") return handle(n.parent() && n.parent()->is_element() ? n.parent() : nullptr);
    if (op == "text") return utf16_to_utf8(n.text_content());
    if (op == "formValue")
      return n.is_element() ? utf16_to_utf8(form_control_value(n)) : std::string{};
    if (op == "formOwner")
      return handle(n.is_element() ? form_owner(n, document) : nullptr);
    if (op == "tag") {
      auto tag = utf16_to_utf8(n.tag_name);
      if (n.ns == Namespace::HTML) for (auto& c : tag) if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
      return tag;
    }
    if (args.size() < 3 || args[2].size() > 256 * 1024) return {};
    const auto arg = utf8_to_utf16(args[2]);
    if (op == "query") return handle(n.query_selector(arg));
    if (!n.is_element()) return {};
    if (op == "attr") {
      auto* value = n.get_attribute(arg);
      return value ? "+" + utf16_to_utf8(*value) : std::string{};
    }
    if (op == "setAttr" && args.size() == 4 && args[3].size() <= 256 * 1024 && !arg.empty()) {
      n.set_attribute(arg, utf8_to_utf16(args[3]));
      dirty = true;
    } else if (op == "removeAttr") {
      dirty = n.remove_attribute(arg) || dirty;
    } else if (op == "setText") {
      replace_text(n, arg);
    } else if (op == "setFormValue") {
      if (n.tag_name == u"textarea") {
        replace_text(n, arg);
      } else if (n.tag_name == u"select") {
        bool chosen = false;
        for (Node* option : n.get_elements_by_tag_name(u"option")) {
          const bool match = !chosen && form_control_value(*option) == arg;
          if (match) {
            option->set_attribute(u"selected", u"");
            chosen = true;
          } else {
            option->remove_attribute(u"selected");
          }
        }
        dirty = true;
      } else {
        n.set_attribute(u"value", arg);
        dirty = true;
      }
    }
    return {};
  }
};

PageScript::PageScript(Node& document, const RuntimeFactory& make_runtime)
    : impl_(std::make_unique<Impl>(document, make_runtime)) {}
PageScript::~PageScript() = default;

void PageScript::run_startup_scripts(const ExternalScriptLoader& load_external,
                                     const EvaluateModule& evaluate_module) {
  if (!impl_->initialized || impl_->ran_scripts) return;
  impl_->ran_scripts = true;
  // The tree is already parsed. Snapshot jobs so script DOM mutations cannot
  // invalidate traversal or start fetching arbitrary newly inserted scripts.
  std::vector<ScriptJob> scripts;
  collect_scripts(impl_->document, static_cast<bool>(load_external),
                  static_cast<bool>(evaluate_module), scripts);
  for (bool deferred : {false, true}) {
    for (const auto& job : scripts) {
      if (job.deferred != deferred) continue;
      if (impl_->script_policy &&
          !impl_->script_policy(!job.external,
                                job.external ? job.source_or_ref
                                              : std::string_view{}))
        continue;
      if (job.module) {
        auto result = evaluate_module(job.source_or_ref, job.external);
        if (!result.ok) impl_->error = result.error;
      } else if (job.external) {
        if (auto source = load_external(job.source_or_ref))
          impl_->eval(*source, "<external script>");
      } else {
        impl_->eval(job.source_or_ref, "<inline script>");
      }
    }
  }
  impl_->eval("__msedgePage.ready()", "<DOMContentLoaded>");
}

void PageScript::run_classic_scripts(const ExternalScriptLoader& load_external) {
  run_startup_scripts(load_external, {});
}

void PageScript::run_inline_scripts() { run_classic_scripts({}); }

bool PageScript::dispatch_click(const Node& target) {
  if (!impl_->initialized) return false;
  auto* root = &target;
  while (root->parent()) root = root->parent();
  if (root != &impl_->document) return false;
  const auto id = impl_->handle(&target);
  const auto result = impl_->eval("__msedgePage.click(" + id + ")", "<click>");
  return result.ok && result.value == "true";
}

void PageScript::run_due_timers(Clock::time_point now) {
  if (!impl_->initialized) return;
  impl_->current_time = std::max(impl_->current_time, impl_->milliseconds(now));
  if (impl_->current_time < impl_->next_due) return;
  impl_->next_due = std::numeric_limits<std::int64_t>::max();
  impl_->eval("__msedgePage.tick(" + std::to_string(impl_->current_time) + ")", "<timer>");
}

void PageScript::set_cookie_access(CookieGetter getter, CookieSetter setter) {
  impl_->cookie_get = std::move(getter);
  impl_->cookie_set = std::move(setter);
}

void PageScript::set_script_policy(ScriptPolicy policy) {
  impl_->script_policy = std::move(policy);
}

bool PageScript::take_dirty() {
  const bool dirty = impl_->dirty;
  impl_->dirty = false;
  return dirty;
}

bool PageScript::available() const { return impl_->initialized; }

std::optional<std::chrono::milliseconds> PageScript::timer_delay() const {
  if (!impl_->initialized || impl_->next_due == std::numeric_limits<std::int64_t>::max())
    return std::nullopt;
  const auto now = std::max(impl_->current_time, impl_->milliseconds(Clock::now()));
  return std::chrono::milliseconds(impl_->next_due <= now ? 0 : impl_->next_due - now);
}

const std::string& PageScript::last_error() const { return impl_->error; }

}  // namespace edgehtml
