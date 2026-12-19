// chrome.* shim for the Linux port's lightweight extension loader.
//
// __SEARCH_EXT_CONFIG__ is replaced by extensions.c with a JSON object:
//   id, name, base ("chrome-extension://<id>/"), manifest (raw JSON text),
//   worker (true for a MV3 service worker / MV2 background context),
//   installGlobal (true for extension pages and the worker, false for
//   content scripts where the shim is the local `chrome` binding),
//   i18n (lowercase key -> message), language, arch.
//
// Content scripts run in the page's JavaScript world; each extension gets its
// own chrome object and all host requests go through the `searchext` script
// message handler with replies routed by window.__searchExtReply.
(function () {
  var __cfg = /*__SEARCH_EXT_CONFIG__*/null;
  var __global = (typeof window !== 'undefined') ? window : (typeof globalThis !== 'undefined' ? globalThis : this);
  var __extId = __cfg.id;
  var __extName = __cfg.name;
  var __extBase = __cfg.base;
  var __worker = !!__cfg.worker;
  var __installGlobal = !!__cfg.installGlobal;

  var __reg = __global.__searchExtRegistry;
  if (!__reg || !__reg.pending) {
    __reg = __global.__searchExtRegistry = {pending: {}, seq: 0};
  }
  if (!__reg.pending) __reg.pending = {};
  if (!__reg.events) __reg.events = {};
  if (!__reg.alarms) __reg.alarms = {};

  function __send(method, args) {
    return new Promise(function (resolve, reject) {
      if (!(__global.webkit && __global.webkit.messageHandlers && __global.webkit.messageHandlers.searchext)) {
        reject(new Error('extension host unavailable'));
        return;
      }
      var id = __extId + ':' + (++__reg.seq);
      __reg.pending[id] = {resolve: resolve, reject: reject};
      try {
        __global.webkit.messageHandlers.searchext.postMessage({id: id, ext: __extId, method: method, args: args || {}});
      } catch (e) {
        delete __reg.pending[id];
        reject(e);
      }
    });
  }

  function __post(extId, method, args) {
    try {
      if (__global.webkit && __global.webkit.messageHandlers && __global.webkit.messageHandlers.searchext) {
        var id = extId + ':' + (++__reg.seq);
        __global.webkit.messageHandlers.searchext.postMessage({id: id, ext: extId, method: method, args: args || {}});
      }
    } catch (e) {}
  }

  if (typeof __global.__searchExtReply !== 'function' || !__global.__searchExtReply.__searchExtShim) {
    __global.__searchExtReply = function (id, ok, payload) {
      var p = __reg.pending[id];
      if (!p) return;
      delete __reg.pending[id];
      if (ok) {
        try { p.resolve(JSON.parse(payload)); } catch (e) { p.reject(e); }
      } else {
        p.reject(new Error(String(payload)));
      }
    };
    __global.__searchExtReply.__searchExtShim = true;
  }

  function __cb(promise, callback) {
    if (typeof callback === 'function') {
      promise.then(function (v) { callback(v); }, function (e) {
        __extChrome.runtime.lastError = {message: String(e && e.message || e)};
        callback(undefined);
        __extChrome.runtime.lastError = null;
      });
      return undefined;
    }
    return promise;
  }

  function __event(name) {
    var key = __extId + ':' + name;
    var shared = __reg.events[key];
    if (!shared) {
      shared = [];
      __reg.events[key] = shared;
    }
    var ev = {
      addListener: function (fn) {
        if (typeof fn === 'function' && shared.indexOf(fn) < 0) shared.push(fn);
      },
      removeListener: function (fn) {
        var i = shared.indexOf(fn);
        if (i >= 0) shared.splice(i, 1);
      },
      hasListener: function (fn) { return shared.indexOf(fn) >= 0; },
      hasListeners: function () { return shared.length > 0; }
    };
    return ev;
  }

  function __fireEvent(name, args) {
    var list = __reg.events[__extId + ':' + name];
    if (!list || !list.length) return;
    var snapshot = list.slice();
    for (var i = 0; i < snapshot.length; i++) {
      try { snapshot[i].apply(null, args || []); } catch (e) {}
    }
  }

  if (!__global.__searchExtStorageChanged) {
    __global.__searchExtStorageChanged = function (extId, changesJson) {
      var list = __reg.events[extId + ':storage.onChanged'];
      if (!list || !list.length) return;
      var changes;
      try { changes = JSON.parse(changesJson); } catch (e) { return; }
      var snapshot = list.slice();
      for (var i = 0; i < snapshot.length; i++) {
        try { snapshot[i](changes); } catch (e) {}
      }
    };
  }

  if (!__global.__searchExtDispatchEvent) {
    __global.__searchExtDispatchEvent = function (extId, eventName, argsJson) {
      var list = __reg.events[extId + ':' + eventName];
      if (!list || !list.length) return;
      var args;
      try { args = JSON.parse(argsJson); } catch (e) { args = []; }
      if (!(args instanceof Array)) args = [args];
      var snapshot = list.slice();
      for (var i = 0; i < snapshot.length; i++) {
        try { snapshot[i].apply(null, args); } catch (e) {}
      }
    };
  }

  // Delivers a runtime/tabs message to listeners in this context and answers
  // the native side through `runtime.messageReply` with a correlation token.
  if (!__global.__searchExtDeliverMessage) {
    __global.__searchExtDeliverMessage = function (extId, token, messageJson, senderJson) {
      var list = __reg.events[extId + ':runtime.onMessage'];
      var message, sender;
      try { message = JSON.parse(messageJson); } catch (e) { message = messageJson; }
      try { sender = JSON.parse(senderJson); } catch (e) { sender = {}; }
      var done = false;
      function respond(hasResponse, response) {
        if (done) return;
        done = true;
        var args = {token: token, hasResponse: !!hasResponse};
        if (hasResponse && response !== undefined) args.response = response;
        __post(extId, 'runtime.messageReply', args);
      }
      function sendResponse(response) { respond(true, response); }
      var listeners = list ? list.slice() : [];
      if (!listeners.length) {
        respond(false, null);
        return;
      }
      var promises = [];
      var waiting = 0;
      for (var i = 0; i < listeners.length; i++) {
        var fn = listeners[i];
        var r;
        try { r = fn(message, sender, sendResponse); } catch (e) { continue; }
        if (r && typeof r.then === 'function') {
          promises.push(r.then(function (v) {
            if (v !== undefined && !done) respond(true, v);
          }, function () {}));
        } else if (r === true) {
          waiting++;
        } else if (r !== undefined && !done) {
          respond(true, r);
        }
      }
      Promise.all(promises).then(function () {
        if (done) return;
        setTimeout(function () {
          if (!done && waiting === 0) respond(false, null);
        }, 0);
        if (waiting > 0) {
          setTimeout(function () { if (!done) respond(false, null); }, 10000);
        }
      });
    };
  }

  function __area(name, nativeArea) {
    var area = nativeArea || name;
    return {
      get: function (keys, callback) {
        return __cb(__send('storage.get', {area: area, keys: keys === undefined ? null : keys}), callback);
      },
      set: function (items, callback) {
        return __cb(__send('storage.set', {area: area, items: items || {}}), callback);
      },
      remove: function (keys, callback) {
        return __cb(__send('storage.remove', {area: area, keys: keys}), callback);
      },
      clear: function (callback) {
        return __cb(__send('storage.clear', {area: area}), callback);
      },
      getBytesInUse: function (keys, callback) {
        if (typeof keys === 'function') { callback = keys; keys = null; }
        return __cb(__send('storage.getBytesInUse', {area: area, keys: keys === undefined ? null : keys}), callback);
      }
    };
  }

  function __unwrapEnvelope(r) {
    if (r && typeof r === 'object' && r.__searchExtEnvelope) {
      return r.hasResponse ? r.response : undefined;
    }
    return r;
  }

  var __alarmStore = __reg.alarms;

  function __alarmKey(name) { return __extId + '\x1f' + String(name === undefined ? '' : name); }

  function __alarmInfo(entry) {
    var info = {name: entry.name, scheduledTime: entry.scheduledTime};
    if (entry.periodInMinutes !== null && entry.periodInMinutes !== undefined)
      info.periodInMinutes = entry.periodInMinutes;
    return info;
  }

  function __clearAlarmKey(key) {
    var entry = __alarmStore[key];
    if (entry && entry.timer !== null && entry.timer !== undefined) {
      try { clearTimeout(entry.timer); } catch (e) {}
    }
    if (entry) delete __alarmStore[key];
  }

  function __scheduleAlarmEntry(key) {
    var entry = __alarmStore[key];
    if (!entry) return;
    var ms = entry.scheduledTime - Date.now();
    if (ms < 1000) ms = 1000;
    entry.timer = setTimeout(function () {
      var cur = __alarmStore[key];
      if (!cur) return;
      var info = __alarmInfo(cur);
      __fireEvent('alarms.onAlarm', [info]);
      if (__worker && typeof __dispatchSwEvent === 'function') __dispatchSwEvent('alarm', info);
      var still = __alarmStore[key];
      if (!still) return;
      if (still.periodInMinutes !== null && still.periodInMinutes !== undefined && still.periodInMinutes > 0) {
        still.scheduledTime = Date.now() + Math.max(1000, still.periodInMinutes * 60000);
        __scheduleAlarmEntry(key);
      } else {
        delete __alarmStore[key];
      }
    }, ms);
    if (entry.timer && typeof entry.timer.unref === 'function') entry.timer.unref();
  }

  function __createAlarm(name, info, callback) {
    if (typeof name === 'object' && name !== null) {
      callback = info;
      info = name;
      name = '';
    }
    name = name === undefined || name === null ? '' : String(name);
    info = info || {};
    var key = __alarmKey(name);
    __clearAlarmKey(key);
    var now = Date.now();
    var when = typeof info.when === 'number' ? info.when : null;
    var delayMin = typeof info.delayInMinutes === 'number' ? info.delayInMinutes : null;
    var periodMin = typeof info.periodInMinutes === 'number' ? info.periodInMinutes : null;
    var fireAt;
    if (when !== null) fireAt = when;
    else {
      var mins = delayMin !== null ? delayMin : (periodMin !== null ? periodMin : 1);
      fireAt = now + Math.max(1000, mins * 60000);
    }
    __alarmStore[key] = {
      name: name,
      scheduledTime: fireAt,
      periodInMinutes: periodMin,
      timer: null
    };
    __scheduleAlarmEntry(key);
    return __cb(Promise.resolve(undefined), callback);
  }

  var __storageChanged = __event('storage.onChanged');
  var __extChrome = {
    runtime: {
      id: __extId,
      name: __extName,
      __searchExtShim: true,
      lastError: null,
      getManifest: function () {
        try {
          var m = JSON.parse(__cfg.manifest);
          if (m && typeof m === 'object') {
            if (typeof m.name === 'string') m.name = __extName;
            return m;
          }
        } catch (e) {}
        return {manifest_version: 3, name: __extName};
      },
      getURL: function (path) {
        var s = String(path === undefined || path === null ? '' : path);
        while (s.charAt(0) === '/') s = s.slice(1);
        var cut = s.search(/[?#]/);
        var rest = '';
        if (cut >= 0) { rest = s.slice(cut); s = s.slice(0, cut); }
        var enc = s.split('/').map(function (p) { return encodeURIComponent(p); }).join('/');
        return __extBase + enc + rest;
      },
      getPlatformInfo: function (callback) {
        return __cb(Promise.resolve({os: 'linux', arch: __cfg.arch, nacl_arch: __cfg.nacl_arch}), callback);
      },
      setUninstallURL: function (url, callback) {
        return __cb(Promise.resolve(undefined), callback);
      },
      sendNativeMessage: function (host, message, callback) {
        return __cb(__send('native.sendMessage', {host: String(host), message: message}), callback);
      },
      connectNative: function () {
        throw new Error('chrome.runtime.connectNative is not supported by this loader (one-shot native messaging only)');
      },
      openOptionsPage: function (callback) {
        return __cb(__send('runtime.openOptionsPage', {}), callback);
      },
      reload: function () {
        return Promise.reject(new Error('chrome.runtime.reload is not supported by this loader'));
      },
      sendMessage: function (message, options, callback) {
        if (typeof options === 'function') { callback = options; options = undefined; }
        return __cb(__send('runtime.sendMessage', {message: message === undefined ? null : message})
          .then(__unwrapEnvelope), callback);
      },
      connect: function () {
        throw new Error('chrome.runtime.connect is not supported by this loader (no long-lived ports)');
      },
      onMessage: __event('runtime.onMessage'),
      onInstalled: __event('runtime.onInstalled'),
      onStartup: __event('runtime.onStartup'),
      onConnect: __event('runtime.onConnect'),
      onSuspend: __event('runtime.onSuspend'),
      onMessageExternal: __event('runtime.onMessageExternal')
    },
    storage: {
      onChanged: __storageChanged,
      local: __area('local'),
      sync: __area('sync', 'local'),
      session: __area('session')
    },
    tabs: {
      query: function (query, callback) {
        if (typeof query === 'function') { callback = query; query = {}; }
        return __cb(__send('tabs.query', {query: query || {}}), callback);
      },
      get: function (tabId, callback) {
        return __cb(__send('tabs.get', {tabId: tabId}), callback);
      },
      create: function (props, callback) {
        return __cb(__send('tabs.create', {props: props || {}}), callback);
      },
      update: function (tabId, props, callback) {
        if (typeof props === 'function') { callback = props; props = {}; }
        return __cb(__send('tabs.update', {tabId: tabId, props: props || {}}), callback);
      },
      remove: function (tabIds, callback) {
        return __cb(__send('tabs.remove', {tabIds: tabIds}), callback);
      },
      sendMessage: function (tabId, message, options, callback) {
        if (typeof options === 'function') { callback = options; options = undefined; }
        if (typeof tabId === 'object' && tabId !== null) tabId = tabId.id;
        return __cb(__send('tabs.sendMessage', {tabId: tabId, message: message === undefined ? null : message})
          .then(__unwrapEnvelope), callback);
      },
      onUpdated: __event('tabs.onUpdated'),
      onRemoved: __event('tabs.onRemoved'),
      onActivated: __event('tabs.onActivated'),
      onCreated: __event('tabs.onCreated')
    },
    windows: {
      WINDOW_ID_CURRENT: -2,
      WINDOW_ID_NONE: -1,
      getAll: function (getInfo, callback) {
        if (typeof getInfo === 'function') { callback = getInfo; getInfo = {}; }
        return __cb(__send('windows.getAll', {info: (typeof getInfo === 'object' && getInfo) ? getInfo : {}}), callback);
      },
      getCurrent: function (getInfo, callback) {
        if (typeof getInfo === 'function') { callback = getInfo; getInfo = {}; }
        return __cb(__send('windows.getCurrent', {info: (typeof getInfo === 'object' && getInfo) ? getInfo : {}}), callback);
      },
      getLastFocused: function (getInfo, callback) {
        if (typeof getInfo === 'function') { callback = getInfo; getInfo = {}; }
        return __cb(__send('windows.getCurrent', {info: (typeof getInfo === 'object' && getInfo) ? getInfo : {}}), callback);
      },
      onCreated: __event('windows.onCreated'),
      onRemoved: __event('windows.onRemoved')
    },
    scripting: {
      executeScript: function (details, callback) {
        return __cb(__send('scripting.executeScript', {details: details || {}}), callback);
      },
      insertCSS: function (details, callback) {
        return __cb(__send('scripting.insertCSS', {details: details || {}}), callback);
      },
      removeCSS: function (details, callback) {
        return __cb(__send('scripting.removeCSS', {details: details || {}}), callback);
      }
    },
    alarms: {
      create: function (name, info, callback) {
        if (typeof name === 'object' && name !== null) { callback = info; info = name; name = ''; }
        return __createAlarm(name, info, callback);
      },
      get: function (name, callback) {
        var key = __alarmKey(name);
        var entry = __alarmStore[key];
        return __cb(Promise.resolve(entry ? __alarmInfo(entry) : undefined), callback);
      },
      getAll: function (callback) {
        var out = [];
        var prefix = __extId + '\x1f';
        Object.keys(__alarmStore).forEach(function (k) {
          if (k.indexOf(prefix) === 0) out.push(__alarmInfo(__alarmStore[k]));
        });
        return __cb(Promise.resolve(out), callback);
      },
      clear: function (name, callback) {
        var key = __alarmKey(name);
        var had = Object.prototype.hasOwnProperty.call(__alarmStore, key);
        __clearAlarmKey(key);
        return __cb(Promise.resolve(had), callback);
      },
      clearAll: function (callback) {
        var prefix = __extId + '\x1f';
        var had = false;
        Object.keys(__alarmStore).forEach(function (k) {
          if (k.indexOf(prefix) === 0) {
            had = true;
            __clearAlarmKey(k);
          }
        });
        return __cb(Promise.resolve(had), callback);
      },
      onAlarm: __event('alarms.onAlarm')
    },
    i18n: {
      getUILanguage: function () { return __cfg.language || 'en-US'; },
      getAcceptLanguages: function (callback) {
        var lang = String(__cfg.language || 'en').split('-')[0];
        return __cb(Promise.resolve([lang]), callback);
      },
      getMessage: function (name, substitutions) {
        if (name === '') return '';
        var key = String(name).toLowerCase();
        if (key === '@@extension_id') return __extId;
        if (key === '@@ui_locale') return __cfg.language || 'en-US';
        var messages = __cfg.i18n || {};
        var msg;
        if (Object.prototype.hasOwnProperty.call(messages, key)) msg = messages[key];
        else {
          Object.keys(messages).forEach(function (k) {
            if (msg === undefined && k.toLowerCase() === key) msg = messages[k];
          });
        }
        if (msg === undefined) return '';
        var subs = substitutions === undefined ? [] : (substitutions instanceof Array ? substitutions : [substitutions]);
        var out = '';
        for (var i = 0; i < msg.length; i++) {
          var ch = msg.charAt(i);
          if (ch === '$') {
            var next = msg.charAt(i + 1);
            if (next === '$') { out += '$'; i++; continue; }
            if (next >= '1' && next <= '9') {
              var idx = parseInt(next, 10) - 1;
              out += idx < subs.length ? String(subs[idx]) : '';
              i++;
              continue;
            }
          }
          out += ch;
        }
        return out;
      }
    }
  };

  var __actionApi = {
    setBadgeText: function (details, callback) {
      return __cb(__send('action.setBadgeText', {details: details || {}}), callback);
    },
    getBadgeText: function (details, callback) {
      if (typeof details === 'function') { callback = details; details = {}; }
      return __cb(__send('action.getBadgeText', {details: details || {}}), callback);
    },
    setBadgeBackgroundColor: function (details, callback) {
      return __cb(__send('action.setBadgeBackgroundColor', {details: details || {}}), callback);
    },
    setTitle: function (details, callback) {
      return __cb(__send('action.setTitle', {details: details || {}}), callback);
    },
    getTitle: function (details, callback) {
      if (typeof details === 'function') { callback = details; details = {}; }
      return __cb(__send('action.getTitle', {details: details || {}}), callback);
    },
    setIcon: function (details, callback) {
      return __cb(__send('action.setIcon', {details: details || {}}), callback);
    },
    setPopup: function (details, callback) {
      return __cb(__send('action.setPopup', {details: details || {}}), callback);
    },
    onClicked: __event('action.onClicked')
  };
  __extChrome.action = __actionApi;
  __extChrome.browserAction = __actionApi;
  __extChrome.extension = {
    getURL: __extChrome.runtime.getURL,
    getManifest: __extChrome.runtime.getManifest,
    sendMessage: __extChrome.runtime.sendMessage,
    onMessage: __extChrome.runtime.onMessage,
    isAllowedFileSchemeAccess: function (callback) { return __cb(Promise.resolve(false), callback); }
  };

  // ── ServiceWorkerGlobalScope shim (hidden WebView running the worker) ─────
  var swListeners = {};
  var SW_EVENT_TYPES = {
    install: 1, activate: 1, message: 1, fetch: 1, alarm: 1,
    notificationclick: 1, periodicsync: 1, sync: 1, push: 1
  };

  function __dispatchSwEvent(type, info) {
    var list = (swListeners[type] || []).slice();
    if (!list.length) return Promise.resolve();
    var event = {type: type};
    var waits = [];
    if (type === 'install' || type === 'activate') {
      event.waitUntil = function (p) { waits.push(Promise.resolve(p)); };
    }
    if (type === 'alarm') event.alarm = info || null;
    if (type === 'message') event.data = info;
    var proms = [];
    for (var i = 0; i < list.length; i++) {
      try {
        var r = list[i].call(__global, event);
        if (r && typeof r.then === 'function') proms.push(r.catch ? r.catch(function () {}) : r);
      } catch (e) {}
    }
    return Promise.all(waits.concat(proms)).then(function () {});
  }

  if (__worker) {
    var __origAdd = (typeof __global.addEventListener === 'function') ? __global.addEventListener.bind(__global) : null;
    var __origRemove = (typeof __global.removeEventListener === 'function') ? __global.removeEventListener.bind(__global) : null;
    __global.addEventListener = function (type, listener, options) {
      if (SW_EVENT_TYPES[type]) {
        if (typeof listener === 'function') {
          var list = swListeners[type] || (swListeners[type] = []);
          if (list.indexOf(listener) < 0) list.push(listener);
        }
        return;
      }
      if (__origAdd) return __origAdd(type, listener, options);
    };
    __global.removeEventListener = function (type, listener, options) {
      if (SW_EVENT_TYPES[type]) {
        var list = swListeners[type];
        if (list) {
          var i = list.indexOf(listener);
          if (i >= 0) list.splice(i, 1);
        }
        return;
      }
      if (__origRemove) return __origRemove(type, listener, options);
    };
    __global.registration = {
      scope: __extBase,
      installing: null,
      waiting: null,
      active: {state: 'activated', scriptURL: __extBase + 'service-worker.js'},
      update: function () { return Promise.resolve(); },
      unregister: function () { return Promise.resolve(false); },
      showNotification: function () { return Promise.reject(new Error('notifications are not supported by this loader')); },
      getNotifications: function () { return Promise.resolve([]); }
    };
    __global.clients = {
      claim: function () { return Promise.resolve(); },
      matchAll: function (options) { return __send('clients.matchAll', {options: options || {}}); },
      openWindow: function (url) {
        return __send('tabs.create', {props: {url: String(url)}}).then(function () { return null; });
      },
      get: function () { return Promise.resolve(null); }
    };
    __global.skipWaiting = function () { return Promise.resolve(); };
    __global.importScripts = function () {
      for (var i = 0; i < arguments.length; i++) {
        var xhr = new XMLHttpRequest();
        xhr.open('GET', String(arguments[i]), false);
        xhr.send(null);
        if (xhr.status && xhr.status >= 400) throw new Error('importScripts failed: ' + arguments[i]);
        (0, eval)(xhr.responseText);
      }
    };
    if (typeof __global.ServiceWorkerGlobalScope !== 'function') {
      __global.ServiceWorkerGlobalScope = function () {};
    }
    __global.__searchExtWorkerEvent = function (type, infoJson) {
      var info = null;
      if (infoJson) {
        try { info = JSON.parse(infoJson); } catch (e) { info = null; }
      }
      return __dispatchSwEvent(type, info);
    };
    __global.__searchExtWorkerReady = function (reason, previousVersion) {
      return __dispatchSwEvent('install').then(function () {
        if (reason) {
          var args = [{reason: reason}];
          if (previousVersion) args[0].previousVersion = previousVersion;
          __fireEvent('runtime.onInstalled', args);
        }
        return __dispatchSwEvent('activate');
      }).then(function () {
        __fireEvent('runtime.onStartup', []);
      }).catch(function () {});
    };
  }

  if (__installGlobal) {
    if (!(__global.chrome && __global.chrome.runtime && __global.chrome.runtime.__searchExtShim &&
          __global.chrome.runtime.id === __extId)) {
      try { __global.chrome = __extChrome; } catch (e) {}
    }
  }
  return __extChrome;
})()
