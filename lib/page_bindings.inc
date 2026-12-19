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
      setAttribute: function (name, value) {
        native('setAttr', String(id), String(name).toLowerCase(), String(value));
      },
      removeAttribute: function (name) { native('removeAttr', String(id), String(name).toLowerCase()); },
      querySelector: function (selector) { return node(native('query', String(id), String(selector))); },
      addEventListener: function (type, callback) { add(n, type, callback); },
      removeEventListener: function (type, callback) { remove(n, type, callback); }
    };
    instances[id] = n;
    return n;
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
    if (list.indexOf(callback) < 0) list.push(callback);
  }
  function remove(target, type, callback) {
    var events = listeners[targets.indexOf(target)];
    var list = events && events[String(type)];
    if (!list) return;
    var i = list.indexOf(callback);
    if (i >= 0) list.splice(i, 1);
  }
  function report(error) { native('error', String(error)); }
  function dispatch(id, type, bubbles) {
    var target = node(id);
    if (!target) return false;
    var path = [target];
    if (bubbles) {
      for (var p = +native('parent', String(id)); p; p = +native('parent', String(p)))
        path.push(node(p));
      if (path[path.length - 1] === doc) path.push(global);
    }
    var stopped = false, immediate = false, prevented = false;
    var event = {
      type: type, target: target, currentTarget: null, bubbles: bubbles, cancelable: type === 'click',
      get defaultPrevented() { return prevented; },
      preventDefault: function () { if (type === 'click') prevented = true; },
      stopPropagation: function () { stopped = true; },
      stopImmediatePropagation: function () { stopped = immediate = true; }
    };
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
    title: { get: function () { var n = doc.querySelector('title'); return n ? n.textContent : ''; } },
    cookie: {
      get: function () { return native('cookie'); },
      set: function (value) { native('setCookie', String(value)); }
    }
  });
  doc.getElementById = function (id) { return node(native('id', String(id))); };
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
    ready: function () { return dispatch(1, 'DOMContentLoaded', true); },
    tick: function (now) {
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
