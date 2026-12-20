// SPDX-License-Identifier: MIT
// ES5 bootstrap shared by the local ChakraCore and isolated QuickJS hosts.
R"JS(
(function (global, native) {
  'use strict';
  delete global.__msedgeHost;
  var nativeFetch = global.__msedgeFetch;
  delete global.__msedgeFetch;
  var instances = Object.create(null);
  var targets = [];
  var listeners = [];
  var listenerCount = Object.create(null);
  var timers = Object.create(null);
  var timerCount = 0;
  var nextId = 1;
  function node(id) {
    id = +id;
    if (!id) return null;
    if (instances[id]) return instances[id];
    var n = {
      get textContent() { return native('text', String(id)); },
      set textContent(v) { native('setText', String(id), v == null ? '' : String(v)); },
      get id() { return this.getAttribute('id') || ''; },
      set id(v) { this.setAttribute('id', v); },
      get className() { return this.getAttribute('class') || ''; },
      set className(v) { this.setAttribute('class', v); },
      get name() { return this.getAttribute('name') || ''; },
      set name(v) { this.setAttribute('name', v); },
      get value() { return native('formValue', String(id)); },
      set value(v) { native('setFormValue', String(id), v == null ? '' : String(v)); },
      get checked() { return this.getAttribute('checked') !== null; },
      set checked(v) { if (v) this.setAttribute('checked', ''); else this.removeAttribute('checked'); },
      get form() { return node(native('formOwner', String(id))); },
      get tagName() { return native('tag', String(id)); },
      get parentElement() { return node(native('parentElement', String(id))); },
      getAttribute: function (name) {
        var value = native('attr', String(id), String(name).toLowerCase());
        return value && value[0] === '+' ? value.slice(1) : null;
      },
      getAttributeNS: function (ns, local) {
        var value = native('attrNS', String(id), String(ns), String(local));
        return value && value[0] === '+' ? value.slice(1) : null;
      },
      hasAttributeNS: function (ns, local) {
        return native('hasAttrNS', String(id), String(ns), String(local)) === '1';
      },
      setAttributeNS: function (ns, name, value) {
        ns = String(ns); name = String(name); value = String(value);
        var colon = name.indexOf(':');
        var local = colon >= 0 ? name.slice(colon + 1) : name;
        native('setAttrNS', String(id), ns, name, value);
        drainAttrEvents();
      },
      removeAttributeNS: function (ns, local) {
        ns = String(ns); local = String(local);
        native('removeAttrNS', String(id), ns, local);
        drainAttrEvents();
      },
      setAttribute: function (name, value) {
        name = String(name).toLowerCase(); value = String(value);
        native('setAttr', String(id), name, value);
        drainAttrEvents();
      },
      removeAttribute: function (name) {
        name = String(name).toLowerCase();
        native('removeAttr', String(id), name);
        drainAttrEvents();
      },
      setCustomValidity: function (message) {
        native('setCustomValidity', String(id), message == null ? '' : String(message));
      },
      get validity() {
        var bits = function () { return +native('validityBits', String(id)) || 0; };
        return {
          get valueMissing() { return (bits() & 1) !== 0; },
          get typeMismatch() { return (bits() & 2) !== 0; },
          get patternMismatch() { return (bits() & 4) !== 0; },
          get tooLong() { return (bits() & 8) !== 0; },
          get rangeUnderflow() { return (bits() & 16) !== 0; },
          get rangeOverflow() { return (bits() & 32) !== 0; },
          get stepMismatch() { return (bits() & 64) !== 0; },
          get customError() { return (bits() & 128) !== 0; },
          get badInput() { return (bits() & 256) !== 0; },
          get tooShort() { return (bits() & 512) !== 0; },
          get valid() { return native('isValueValid', String(id)) === '1'; }
        };
      },
      get validationMessage() { return native('validationMessage', String(id)); },
      querySelector: function (selector) { return node(native('query', String(id), String(selector))); },
      addEventListener: function (type, callback) { add(n, type, callback); },
      removeEventListener: function (type, callback) { remove(n, type, callback); },
      toString: function () { return String(id); },
      get children() { return list(native('children', String(id))); },
      get firstElementChild() { var kids = this.children; return kids.length ? kids[0] : null; },
      get classList() { return class_list(n); },
      appendChild: function (child) {
        return native('append', String(id), String(child)) === '1' ? child : null;
      },
      insertBefore: function (child, reference) {
        return native('insertBefore', String(id), String(child), String(reference)) === '1'
          ? child : null;
      },
      removeChild: function (child) {
        return native('remove', String(id), String(child)) === '1' ? child : null;
      },
      click: function () { dispatch(id, 'click', true); },
      dispatchEvent: function (event) {
        var type = event && event.type !== undefined ? String(event.type) : String(event);
        return !dispatch(id, type, true);
      }
    };
    instances[id] = n;
    return n;
  }
  function list(text) {
    if (!text) return [];
    return text.split(',').map(function (value) { return node(value); });
  }
  function class_list(target) {
    function classes() {
      var value = target.getAttribute('class');
      return value ? value.split(/\s+/).filter(Boolean) : [];
    }
    function write(items) { target.setAttribute('class', items.join(' ')); }
    return {
      contains: function (name) { return classes().indexOf(String(name)) >= 0; },
      add: function (name) {
        name = String(name);
        var items = classes();
        if (items.indexOf(name) < 0) { items.push(name); write(items); }
      },
      remove: function (name) {
        name = String(name);
        write(classes().filter(function (item) { return item !== name; }));
      },
      toggle: function (name) {
        if (this.contains(name)) { this.remove(name); return false; }
        this.add(name);
        return true;
      }
    };
  }
  function add(target, type, callback) {
    if (typeof callback !== 'function') return;
    var index = targets.indexOf(target);
    if (index < 0) {
      index = targets.length;
      targets.push(target);
      listeners[index] = Object.create(null);
    }
    var events = listeners[index];
    type = String(type);
    var list = events[type] || (events[type] = []);
    if (list.indexOf(callback) < 0) {
      list.push(callback);
      listenerCount[type] = (listenerCount[type] || 0) + 1;
      if (type === 'DOMAttrModified') native('attrEvents', '1');
    }
  }
  function remove(target, type, callback) {
    var events = listeners[targets.indexOf(target)];
    var list = events && events[String(type)];
    if (!list) return;
    var i = list.indexOf(callback);
    if (i >= 0) {
      list.splice(i, 1);
      listenerCount[String(type)]--;
      if (type === 'DOMAttrModified' && !listenerCount[type])
        native('attrEvents', '0');
    }
  }
  function report(error) { native('error', String(error)); }
  // DOMAttrModified bridge. The C++ DOM delivers native attribute mutations
  // synchronously through __msedgePage.attr (see docs/EVIDENCE.md §153) and
  // queues the ones made while script is running; the bindings drain that
  // queue after mutating operations and at timer ticks.
  function fireAttr(e) {
    dispatch(e.target, 'DOMAttrModified', true, {
      attrName: e.name, attrChange: e.change, prevValue: e.prev,
      newValue: e.new, relatedNode: null, namespaceURI: e.ns || null
    });
  }
  function flushAttr() {
    for (var guard = 0; guard < 1024; ++guard) {
      var text = native('takeAttrEvent');
      if (!text) return;
      var events = JSON.parse(text);
      for (var i = 0; i < events.length; ++i) fireAttr(events[i]);
    }
  }
  function drainAttrEvents() {
    if (!listenerCount.DOMAttrModified) return;
    flushAttr();
  }
  function dispatch(id, type, bubbles, init) {
    var target = typeof id === 'object' && id !== null ? id : node(id);
    if (!target) return false;
    var path = [target];
    if (bubbles) {
      for (var p = +native('parent', String(target)); p; p = +native('parent', String(p)))
        path.push(node(p));
      if (path[path.length - 1] === doc) path.push(global);
    }
    var stopped = false, immediate = false, prevented = false;
    var event = {
      type: type, target: target, currentTarget: null, bubbles: bubbles,
      cancelable: type === 'click' || type === 'submit',
      get defaultPrevented() { return prevented; },
      preventDefault: function () {
        if (type === 'click' || type === 'submit') prevented = true;
      },
      stopPropagation: function () { stopped = true; },
      stopImmediatePropagation: function () { stopped = immediate = true; }
    };
    if (init) for (var key in init) event[key] = init[key];
    for (var i = 0; i < path.length; ++i) {
      var n = path[i];
      event.currentTarget = n;
      var events = listeners[targets.indexOf(n)];
      var list = events && events[type];
      var callbacks = list ? list.slice() : [];
      for (var j = 0; j < callbacks.length && !immediate; ++j) {
        var fn = callbacks[j];
        if (list.indexOf(fn) < 0) continue;
        try { fn.call(n, event); } catch (e) { report(e); }
      }
      if (!immediate) {
        try {
          var handler = n['on' + type];
          var inline = n.getAttribute && n.getAttribute('on' + type);
          if (typeof handler !== 'function' && inline && native('inlineAllowed'))
            handler = Function('event', inline);
          if (typeof handler === 'function' && handler.call(n, event) === false)
            event.preventDefault();
        } catch (e) { report(e); }
      }
      if (stopped) break;
    }
    event.currentTarget = null;
    return prevented;
  }
  var doc = node(1);
  Object.defineProperties(doc, {
    body: { get: function () { return node(native('body')); } },
    documentElement: { get: function () { return node(native('root')); } },
    title: {
      get: function () { var n = doc.querySelector('title'); return n ? n.textContent : ''; },
      set: function (value) { native('setTitle', value == null ? '' : String(value)); }
    },
    cookie: {
      get: function () { return native('cookie'); },
      set: function (value) { native('setCookie', String(value)); }
    }
  });
  doc.getElementById = function (id) { return node(native('id', String(id))); };
  doc.createElement = function (tag) { return node(native('create', String(tag))); };
  doc.querySelectorAll = function (selector) {
    return list(native('queryAll', '1', String(selector)));
  };
  global.document = doc;
  global.window = global;
  global.addEventListener = function (type, fn) { add(global, type, fn); };
  global.removeEventListener = function (type, fn) { remove(global, type, fn); };
  if (typeof nativeFetch === 'function') {
    global.fetch = function (input, init) {
      if (init && init.method && String(init.method).toUpperCase() !== 'GET')
        return Promise.reject(new TypeError('Only GET fetch is supported'));
      return new Promise(function (resolve, reject) {
        var reply;
        try {
          reply = nativeFetch(String(input));
        } catch (e) {
          reject(new TypeError(e && e.message ? e.message : String(e)));
          return;
        }
        if (typeof reply !== 'string') {
          reject(new TypeError('Failed to fetch'));
          return;
        }
        var first = reply.indexOf('\n');
        var second = first < 0 ? -1 : reply.indexOf('\n', first + 1);
        var third = second < 0 ? -1 : reply.indexOf('\n', second + 1);
        if (first < 0 || second < 0 || third < 0) {
          reject(new TypeError('Invalid fetch response'));
          return;
        }
        var status = +reply.slice(0, first);
        var url = reply.slice(first + 1, second);
        var contentType = reply.slice(second + 1, third);
        var body = reply.slice(third + 1);
        var headers = {
          get: function (name) {
            return String(name).toLowerCase() === 'content-type' && contentType ? contentType : null;
          },
          has: function (name) { return this.get(name) !== null; }
        };
        resolve({
          ok: status >= 200 && status < 300,
          status: status,
          statusText: '',
          url: url,
          type: 'basic',
          headers: headers,
          text: function () { return Promise.resolve(body); },
          json: function () {
            return new Promise(function (res, rej) {
              try { res(JSON.parse(body)); } catch (e) { rej(e); }
            });
          }
        });
      });
    };
  }

  function alertSchedule() {
    var due = Infinity;
    Object.keys(timers).forEach(function (id) { due = Math.min(due, timers[id].due); });
    native('schedule', due === Infinity ? '' : String(due));
  }
  function timer(fn, delay, repeat, args) {
    if (typeof fn !== 'function' || timerCount >= 256) return 0;
    delay = Math.max(16, Math.min(2147483647, Math.floor(Number(delay) || 0)));
    var id = nextId++;
    timers[id] = {fn: fn, repeat: repeat, args: args, delay: delay, due: +native('now') + delay};
    ++timerCount;
    alertSchedule();
    return id;
  }
  function forget(id) {
    if (timers[id]) { delete timers[id]; --timerCount; }
  }
  global.setTimeout = function (fn, delay) {
    return timer(fn, delay, false, Array.prototype.slice.call(arguments, 2));
  };
  global.setInterval = function (fn, delay) {
    return timer(fn, delay, true, Array.prototype.slice.call(arguments, 2));
  };
  global.clearTimeout = global.clearInterval = function (id) {
    forget(Number(id)); alertSchedule();
  };
  var bridge = {
    click: function (id) { return dispatch(id, 'click', true); },
    submit: function (id) { return dispatch(id, 'submit', true); },
    // Called synchronously by the DOM for a native attribute mutation.
    attr: function (e) {
      if (!listenerCount.DOMAttrModified) return;
      fireAttr(e);
      flushAttr();
    },
    ready: function () { return dispatch(1, 'DOMContentLoaded', true); },
    tick: function (now) {
      drainAttrEvents();
      var ready = Object.keys(timers).filter(function (id) { return timers[id].due <= now; });
      ready.sort(function (a, b) { return timers[a].due - timers[b].due || a - b; });
      for (var i = 0; i < ready.length; ++i) {
        var id = ready[i];
        var t = timers[id];
        if (!t) continue;
        if (t.repeat) t.due = now + t.delay;
        else forget(id);
        try { t.fn.apply(global, t.args); } catch (e) { report(e); }
      }
      alertSchedule();
    }
  };
  Object.defineProperty(global, '__msedgePage', {value: Object.freeze(bridge)});
})(this, this.__msedgeHost);
)JS"
