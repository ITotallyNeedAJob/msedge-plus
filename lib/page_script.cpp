// SPDX-License-Identifier: MIT
// Portable browser-host glue; this is not a reconstruction of the WinRT DOM ABI.
#include "edgehtml/page_script.h"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <limits>
#include <string_view>
#include <vector>

#include "edgehtml/js_runtime.h"

namespace edgehtml {
namespace {

constexpr char kBindings[] = R"JS(
(function (global, native) {
  'use strict';
  delete global.__msedgeHost;
  const instances = new Map();
  const listeners = new Map();
  const timers = new Map();
  let nextId = 1;
  function node(id) {
    id = +id;
    if (!id) return null;
    if (instances.has(id)) return instances.get(id);
    const n = {
      get textContent() { return native('text', String(id)); },
      set textContent(v) { native('setText', String(id), v == null ? '' : String(v)); },
      get id() { return this.getAttribute('id') || ''; },
      set id(v) { this.setAttribute('id', v); },
      get className() { return this.getAttribute('class') || ''; },
      set className(v) { this.setAttribute('class', v); },
      get tagName() { return native('tag', String(id)); },
      get parentElement() { return node(native('parentElement', String(id))); },
      getAttribute(name) {
        const value = native('attr', String(id), String(name).toLowerCase());
        return value && value[0] === '+' ? value.slice(1) : null;
      },
      setAttribute(name, value) {
        native('setAttr', String(id), String(name).toLowerCase(), String(value));
      },
      removeAttribute(name) { native('removeAttr', String(id), String(name).toLowerCase()); },
      querySelector(selector) { return node(native('query', String(id), String(selector))); },
      addEventListener(type, callback) { add(n, type, callback); },
      removeEventListener(type, callback) { remove(n, type, callback); }
    };
    instances.set(id, n);
    return n;
  }
  function add(target, type, callback) {
    if (typeof callback !== 'function') return;
    let events = listeners.get(target);
    if (!events) { events = new Map(); listeners.set(target, events); }
    type = String(type);
    let list = events.get(type);
    if (!list) { list = []; events.set(type, list); }
    if (list.indexOf(callback) < 0) list.push(callback);
  }
  function remove(target, type, callback) {
    const events = listeners.get(target);
    const list = events && events.get(String(type));
    if (!list) return;
    const i = list.indexOf(callback);
    if (i >= 0) list.splice(i, 1);
  }
  function report(error) { native('error', String(error)); }
  function dispatch(id, type, bubbles) {
    const target = node(id);
    if (!target) return false;
    const path = [target];
    if (bubbles) {
      for (let p = +native('parent', String(id)); p; p = +native('parent', String(p)))
        path.push(node(p));
      if (path[path.length - 1] === doc) path.push(global);
    }
    let stopped = false, immediate = false, prevented = false;
    const event = {
      type, target, currentTarget: null, bubbles, cancelable: type === 'click',
      get defaultPrevented() { return prevented; },
      preventDefault() { if (type === 'click') prevented = true; },
      stopPropagation() { stopped = true; },
      stopImmediatePropagation() { stopped = immediate = true; }
    };
    for (const n of path) {
      event.currentTarget = n;
      const events = listeners.get(n);
      const list = events && events.get(type);
      if (list) for (const fn of list.slice()) {
        if (immediate) break;
        if (list.indexOf(fn) < 0) continue;
        try { fn.call(n, event); } catch (e) { report(e); }
      }
      if (!immediate) {
        try {
          let handler = n['on' + type];
          const inline = n.getAttribute && n.getAttribute('on' + type);
          if (typeof handler !== 'function' && inline) handler = Function('event', inline);
          if (typeof handler === 'function' && handler.call(n, event) === false)
            event.preventDefault();
        } catch (e) { report(e); }
      }
      if (stopped) break;
    }
    event.currentTarget = null;
    return prevented;
  }
  const doc = node(1);
  Object.defineProperties(doc, {
    body: { get() { return node(native('body')); } },
    documentElement: { get() { return node(native('root')); } },
    title: { get() { const n = doc.querySelector('title'); return n ? n.textContent : ''; } }
  });
  doc.getElementById = id => node(native('id', String(id)));
  global.document = doc;
  global.window = global;
  global.addEventListener = (type, fn) => add(global, type, fn);
  global.removeEventListener = (type, fn) => remove(global, type, fn);

  function alertSchedule() {
    let due = Infinity;
    timers.forEach(t => { due = Math.min(due, t.due); });
    native('schedule', Number.isFinite(due) ? String(due) : '');
  }
  function timer(fn, delay, repeat, args) {
    if (typeof fn !== 'function' || timers.size >= 256) return 0;
    delay = Math.max(16, Math.min(2147483647, Math.floor(Number(delay) || 0)));
    const id = nextId++;
    timers.set(id, {fn, repeat, args, delay, due: +native('now') + delay});
    alertSchedule();
    return id;
  }
  global.setTimeout = (fn, delay, ...args) => timer(fn, delay, false, args);
  global.setInterval = (fn, delay, ...args) => timer(fn, delay, true, args);
  global.clearTimeout = global.clearInterval = id => {
    timers.delete(Number(id)); alertSchedule();
  };
  const bridge = {
    click: id => dispatch(id, 'click', true),
    ready: () => dispatch(1, 'DOMContentLoaded', true),
    tick: now => {
      const ready = Array.from(timers.entries()).filter(pair => pair[1].due <= now);
      ready.sort((a, b) => a[1].due - b[1].due);
      for (const [id, t] of ready) {
        if (!timers.has(id)) continue;
        if (t.repeat) t.due = now + t.delay;
        else timers.delete(id);
        try { t.fn.apply(global, t.args); } catch (e) { report(e); }
      }
      alertSchedule();
    }
  };
  Object.defineProperty(global, '__msedgePage', {value: Object.freeze(bridge)});
})(this, this.__msedgeHost);
)JS";

std::int64_t number(std::string_view s) {
  std::int64_t n = 0;
  auto result = std::from_chars(s.data(), s.data() + s.size(), n);
  return result.ec == std::errc() && result.ptr == s.data() + s.size() ? n : 0;
}

void collect_scripts(const Node& node, std::vector<std::string>& scripts) {
  if (scripts.size() >= 128) return;
  if (node.is_element() && node.ns == Namespace::HTML) {
    if (node.tag_name == u"template" || node.tag_name == u"noscript") return;
    if (node.tag_name == u"script") {
      const auto* type = node.get_attribute(u"type");
      if (!node.has_attribute(u"src") &&
          (!type || type->empty() || equals_case_insensitive(*type, u"text/javascript") ||
           equals_case_insensitive(*type, u"application/javascript"))) {
        scripts.push_back(utf16_to_utf8(node.text_content()));
      }
      return;
    }
  }
  for (const auto& child : node.children()) collect_scripts(*child, scripts);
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
  JsRuntime js;

  explicit Impl(Node& doc)
      : document(doc), nodes{nullptr, &doc},
        js([this](const std::vector<std::string>& args) { return call(args); }) {
    initialized = eval(kBindings, "<DOM bindings>").ok;
  }

  JsEvalResult eval(const std::string& source, const std::string& name) {
    auto result = js.eval(source, name);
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
      // Retain detached element subtrees while JavaScript wrappers can exist.
      if (detached.size() + n.children().size() > 4096) return {};
      while (!n.children().empty()) {
        auto child = n.remove_child(n.children().back().get());
        if (child->is_element()) detached.push_back(std::move(child));
      }
      if (!arg.empty()) n.append_text(arg);
      dirty = true;
    }
    return {};
  }
};

PageScript::PageScript(Node& document) : impl_(std::make_unique<Impl>(document)) {}
PageScript::~PageScript() = default;

void PageScript::run_inline_scripts() {
  if (!impl_->initialized || impl_->ran_scripts) return;
  impl_->ran_scripts = true;
  std::vector<std::string> scripts;
  collect_scripts(impl_->document, scripts);
  std::size_t i = 0;
  for (const auto& source : scripts) impl_->eval(source, "<inline script " + std::to_string(++i) + ">");
  impl_->eval("__msedgePage.ready()", "<DOMContentLoaded>");
}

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

bool PageScript::take_dirty() {
  const bool dirty = impl_->dirty;
  impl_->dirty = false;
  return dirty;
}

const std::string& PageScript::last_error() const { return impl_->error; }

}  // namespace edgehtml
