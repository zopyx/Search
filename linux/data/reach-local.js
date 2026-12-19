// Reach Servers on This Computer (issue #28): an https site in Developer Mode
// may call http servers on localhost, 127.0.0.0/8 and [::1]. WebKit blocks
// those requests as mixed content. This script runs in the page's own world
// (top frame only, only on sites with the switch on) and rewrites fetch,
// XMLHttpRequest and EventSource calls to those local http URLs into the
// custom searchlocal:// scheme, which main.c proxies with libsoup.
//
// The native side prepends `window.__searchReachToken = "<token>";` for the
// tab; the token is part of every rewritten path and the scheme handler only
// accepts requests carrying the token of an enabled https tab's view.
(function () {
  'use strict';
  var w = window;
  if (w.__searchReachLocal) return;
  var token = w.__searchReachToken;
  if (typeof token !== 'string' || !/^[A-Za-z0-9_.-]+$/.test(token)) return;
  if (!w.location || w.location.protocol !== 'https:') return;
  if (typeof w.URL !== 'function') return;

  var SCHEME = 'searchlocal';
  var PREFIX = '/__search_reach/';

  function isLocalHostname(hostname) {
    var h = String(hostname || '').toLowerCase();
    if (h.charAt(0) === '[' && h.charAt(h.length - 1) === ']') h = h.slice(1, -1);
    if (h === 'localhost') return true;
    if (h === '::1' || h === '0:0:0:0:0:0:0:1') return true;
    var m = /^127\.(\d{1,3})\.(\d{1,3})\.(\d{1,3})$/.exec(h);
    if (!m) return false;
    for (var i = 1; i <= 3; i++) {
      if (parseInt(m[i], 10) > 255) return false;
    }
    return true;
  }

  function rewrite(raw) {
    if (raw === null || raw === undefined) return null;
    var u;
    try {
      u = new w.URL(String(raw), w.location.href);
    } catch (e) {
      return null;
    }
    if (u.protocol !== 'http:') return null;
    if (!isLocalHostname(u.hostname)) return null;
    if (u.username || u.password) return null;
    var path = u.pathname || '/';
    return SCHEME + '://' + u.host + PREFIX + token + path +
      (u.search || '') + (u.hash || '');
  }

  var state = {
    enabled: true,
    token: token,
    rewrite: rewrite,
    setEnabled: function (on) { state.enabled = !!on; }
  };
  w.__searchReachLocal = state;

  var origFetch = w.fetch;
  if (typeof origFetch === 'function') {
    w.fetch = function (input, init) {
      try {
        if (state.enabled) {
          if (typeof w.Request === 'function' && input instanceof w.Request) {
            var reqUrl = rewrite(input.url);
            if (reqUrl) input = new w.Request(reqUrl, input);
          } else if (typeof input === 'string' || (typeof w.URL === 'function' && input instanceof w.URL)) {
            var target = rewrite(typeof input === 'string' ? input : input.href);
            if (target) input = target;
          }
        }
      } catch (e) { /* leave the request as it was */ }
      if (arguments.length > 1) return origFetch.call(this, input, init);
      return origFetch.call(this, input);
    };
  }

  if (w.XMLHttpRequest && w.XMLHttpRequest.prototype &&
      typeof w.XMLHttpRequest.prototype.open === 'function') {
    var origOpen = w.XMLHttpRequest.prototype.open;
    w.XMLHttpRequest.prototype.open = function (method, url) {
      var args = Array.prototype.slice.call(arguments);
      if (state.enabled) {
        var target = rewrite(url && typeof url === 'object' ? url.href : url);
        if (target) args[1] = target;
      }
      return origOpen.apply(this, args);
    };
  }

  var OrigEventSource = w.EventSource;
  if (typeof OrigEventSource === 'function') {
    var WrappedEventSource = function (url, config) {
      if (state.enabled) {
        var target = rewrite(url && typeof url === 'object' ? url.href : url);
        if (target) url = target;
      }
      if (arguments.length > 1) return new OrigEventSource(url, config);
      return new OrigEventSource(url);
    };
    WrappedEventSource.prototype = OrigEventSource.prototype;
    if (OrigEventSource.CONNECTING !== undefined) WrappedEventSource.CONNECTING = OrigEventSource.CONNECTING;
    if (OrigEventSource.OPEN !== undefined) WrappedEventSource.OPEN = OrigEventSource.OPEN;
    if (OrigEventSource.CLOSED !== undefined) WrappedEventSource.CLOSED = OrigEventSource.CLOSED;
    w.EventSource = WrappedEventSource;
  }
})();
