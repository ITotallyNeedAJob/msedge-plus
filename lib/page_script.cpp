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

// JSON string literal for a UTF-8 transport of DOM text (the binding parses the
// queued attribute mutations with JSON.parse).
std::string json_string(const u16string& text) {
  std::string out = "\"";
  for (const char raw : utf16_to_utf8(text)) {
    const auto c = static_cast<unsigned char>(raw);
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          constexpr char digits[] = "0123456789abcdef";
          out += "\\u00";
          out += digits[(c >> 4) & 0xF];
          out += digits[c & 0xF];
        } else {
          out += raw;
        }
    }
  }
  out += '"';
  return out;
}

struct ScriptJob {
  std::string source_or_ref;
  bool external;
  bool deferred;
  bool module;
  u16string nonce;
};

void collect_scripts(const Node& node, bool allow_external, bool allow_modules,
                     std::vector<ScriptJob>& scripts) {
  if (scripts.size() >= 128) return;
  if (node.is_element() && node.ns == Namespace::HTML) {
    if (node.tag_name == u"template" || node.tag_name == u"noscript") return;
    if (node.tag_name == u"script") {
      const auto* nonce_attr = node.get_attribute(u"nonce");
      const u16string nonce = nonce_attr ? *nonce_attr : u16string{};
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
          scripts.push_back({utf16_to_utf8(ref), true,
                             module || node.has_attribute(u"defer"), module,
                             nonce});
      } else {
        scripts.push_back({utf16_to_utf8(node.text_content()), false, module,
                           module, nonce});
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
  // Retained nodes that are not in the document tree: removed subtrees and
  // script-created elements. Bounded like the handle table.
  std::vector<std::unique_ptr<Node>> detached;
  std::vector<std::unique_ptr<Node>> created;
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
    // The DOM attribute dispatcher must not re-enter the engine while it is
    // executing; mutations made from script are queued instead.
    const bool was_in_script = in_script_;
    in_script_ = true;
    auto result = evaluate(source, name);
    in_script_ = was_in_script;
    if (!result.ok) error = result.error;
    return result;
  }

  bool in_script_ = false;

  // One queued/native attribute mutation as a JavaScript object literal.
  static std::string mutation_js(const DomAttrMutation& m,
                                 const std::string& target) {
    std::string out = "{\"target\":" + target;
    out += ",\"change\":" + std::to_string(m.attr_change);
    out += ",\"name\":" + json_string(m.name);
    out += ",\"ns\":" + json_string(m.namespace_uri);
    out += ",\"prev\":" + json_string(m.prev_value);
    out += ",\"new\":" + json_string(m.new_value);
    out += '}';
    return out;
  }

  // Synchronous delivery: called from the DOM while no script is running.
  bool dispatch_attr_sync(const DomAttrMutation& m) {
    if (in_script_ || m.target == nullptr) return false;
    const std::string target = handle(m.target);
    if (target == "0") return true;
    eval("__msedgePage.attr(" + mutation_js(m, target) + ");",
         "<DOMAttrModified>");
    return true;
  }

  std::string handle(const Node* n) {
    if (!n) return "0";
    auto it = std::find(nodes.begin(), nodes.end(), n);
    if (it != nodes.end()) return std::to_string(it - nodes.begin());
    if (nodes.size() >= 4096) return "0";
    nodes.push_back(n);
    return std::to_string(nodes.size() - 1);
  }

  Node* lookup(std::string_view id_text) {
    const auto id = number(id_text);
    if (id <= 0 || static_cast<std::size_t>(id) >= nodes.size()) return nullptr;
    return const_cast<Node*>(nodes[static_cast<std::size_t>(id)]);
  }

  std::unique_ptr<Node> take_node(Node* node) {
    auto take_from = [&](std::vector<std::unique_ptr<Node>>& pool)
        -> std::unique_ptr<Node> {
      for (auto it = pool.begin(); it != pool.end(); ++it) {
        if (it->get() == node) {
          auto owned = std::move(*it);
          pool.erase(it);
          return owned;
        }
      }
      return nullptr;
    };
    if (auto owned = take_from(created)) return owned;
    if (auto owned = take_from(detached)) return owned;
    if (node->parent() != nullptr) return node->parent()->remove_child(node);
    return nullptr;
  }

  // Rejects cycles and parents that cannot contain children.
  static bool can_contain(const Node* parent, const Node* child) {
    if (parent == nullptr || child == nullptr) return false;
    if (child->is_document()) return false;
    if (parent->type() == NodeType::Text ||
        parent->type() == NodeType::Comment ||
        parent->type() == NodeType::DocumentType)
      return false;
    for (const Node* n = parent; n != nullptr; n = n->parent())
      if (n == child) return false;
    return true;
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
    if (op == "setTitle" && args.size() == 2) {
      Node* title = document.query_selector(u"title");
      if (title == nullptr) {
        Node* root = document.head_element();
        if (root == nullptr) root = document.document_element();
        if (root == nullptr) return {};
        title = root->append_child(Node::make_element(u"title"));
      }
      if (title != nullptr) {
        replace_text(*title, utf8_to_utf16(args[1]));
        dirty = true;
      }
      return {};
    }
    if (op == "create" && args.size() == 2) {
      if (created.size() >= 4096) return "0";
      const u16string tag = utf8_to_utf16(args[1]);
      if (tag.empty() || tag.size() > 64) return "0";
      for (char16_t c : tag) {
        const bool ok = (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z') ||
                        (c >= u'0' && c <= u'9') || c == u'-' || c == u'_';
        if (!ok) return "0";
      }
      auto element = Node::make_element(tag);
      Node* raw = element.get();
      created.push_back(std::move(element));
      return handle(raw);
    }
    if (op == "append" || op == "insertBefore" || op == "remove") {
      if (args.size() < 3) return "0";
      Node* parent = lookup(args[1]);
      Node* child = lookup(args[2]);
      if (parent == nullptr || child == nullptr) return "0";
      if (op == "remove") {
        if (created.size() >= 4096) return "0";
        auto owned = parent->remove_child(child);
        if (!owned) return "0";
        created.push_back(std::move(owned));
        dirty = true;
        return "1";
      }
      if (!can_contain(parent, child)) return "0";
      auto owned = take_node(child);
      if (!owned) return "0";
      Node* result = nullptr;
      if (op == "append") {
        result = parent->append_child(std::move(owned));
      } else {
        Node* reference = args.size() >= 4 ? lookup(args[3]) : nullptr;
        result = parent->insert_before(std::move(owned), reference);
      }
      if (result == nullptr) return "0";
      dirty = true;
      return "1";
    }
    if (op == "cookie") return cookie_get ? cookie_get() : std::string{};
    if (op == "inlineAllowed")
      return script_policy && !script_policy(true, {}, {}) ? std::string{} : "1";
    if (op == "setCookie" && args.size() == 2) {
      if (cookie_set && args[1].size() <= CookieJar::kMaxHeaderBytes)
        cookie_set(args[1]);
      return {};
    }
    if (op == "body") return handle(document.body_element());
    if (op == "root") return handle(document.document_element());
    if (op == "id" && args.size() == 2) return handle(document.get_element_by_id(utf8_to_utf16(args[1])));
    // Script attribute-mutation bridge: the bindings enable collection while a
    // DOMAttrModified listener exists and drain the queue after mutating ops
    // and at timer ticks.
    if (op == "attrEvents" && args.size() == 2) {
      const bool enabled = args[1] == "1";
      document.set_attr_mutation_collection(enabled);
      if (enabled) {
        document.set_attr_mutation_dispatch(
            [this](const DomAttrMutation& m) { return dispatch_attr_sync(m); });
      }
      return {};
    }
    if (op == "takeAttrEvent") {
      std::string out = "[";
      for (const DomAttrMutation& m : document.take_attr_mutations()) {
        const std::string target = m.target != nullptr ? handle(m.target) : "0";
        if (target == "0") continue;
        if (out.size() > 1) out += ',';
        out += mutation_js(m, target);
      }
      out += ']';
      return out;
    }
    if (args.size() < 2) return {};
    const auto id = number(args[1]);
    if (id <= 0 || static_cast<std::size_t>(id) >= nodes.size()) return {};
    Node& n = *const_cast<Node*>(nodes[static_cast<std::size_t>(id)]);
    if (op == "parent") return handle(n.parent());
    if (op == "children") {
      std::string out;
      for (Node* child : n.element_children()) {
        if (!out.empty()) out.push_back(',');
        out += handle(child);
      }
      return out;
    }
    if (op == "queryAll" && args.size() == 3 && args[2].size() <= 256 * 1024) {
      std::string out;
      std::size_t count = 0;
      for (Node* match : n.query_selector_all(utf8_to_utf16(args[2]))) {
        if (count++ >= 256) break;
        if (!out.empty()) out.push_back(',');
        out += handle(match);
      }
      return out;
    }
    if (op == "parentElement") return handle(n.parent() && n.parent()->is_element() ? n.parent() : nullptr);
    if (op == "text") return utf16_to_utf8(n.text_content());
    if (op == "formValue")
      return n.is_element() ? utf16_to_utf8(form_control_value(n)) : std::string{};
    if (op == "formOwner")
      return handle(n.is_element() ? form_owner(n, document) : nullptr);
    if (op == "customError") return n.custom_error() ? "1" : "0";
    if (op == "validityBits") return std::to_string(validity_state(n).error_bits());
    if (op == "isValueValid") return validity_state(n).is_value_valid() ? "1" : "0";
    // A barred control is valid: :invalid is false for non-candidates.
    if (op == "validityValid") return n.matches(u":invalid") ? "0" : "1";
    if (op == "validationMessage")
      return utf16_to_utf8(n.validation_message());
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
    if (op == "setAttrNS" && args.size() >= 5 && args[3].size() <= 256 * 1024 &&
        args[4].size() <= 256 * 1024) {
      if (n.set_attribute_ns(arg, utf8_to_utf16(args[3]),
                             utf8_to_utf16(args[4])))
        dirty = true;
      return {};
    }
    if (op == "removeAttrNS" && args.size() >= 4 &&
        args[3].size() <= 256 * 1024) {
      dirty = n.remove_attribute_ns(arg, utf8_to_utf16(args[3])) || dirty;
      return {};
    }
    if ((op == "attrNS" || op == "hasAttrNS") && args.size() >= 4 &&
        args[3].size() <= 256 * 1024) {
      const auto local = utf8_to_utf16(args[3]);
      auto* value = n.get_attribute_ns(arg, local);
      if (op == "hasAttrNS") return value != nullptr ? "1" : "0";
      return value ? "+" + utf16_to_utf8(*value) : std::string{};
    }
    if (op == "setCustomValidity" && args.size() >= 3 &&
        args[2].size() <= 64 * 1024) {
      n.set_custom_validity(utf8_to_utf16(args[2]));
      dirty = true;
      return {};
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
                                             : std::string_view(job.source_or_ref),
                                utf16_to_utf8(job.nonce)))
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

bool PageScript::dispatch_submit(const Node& form) {
  if (!impl_->initialized) return false;
  auto* root = &form;
  while (root->parent()) root = root->parent();
  if (root != &impl_->document) return false;
  const auto id = impl_->handle(&form);
  const auto result = impl_->eval("__msedgePage.submit(" + id + ")", "<submit>");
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
