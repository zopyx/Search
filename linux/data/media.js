// Media watcher for the "What's playing" panel and media keys.
//
// Runs in every page at document end and reports the page's active
// <video>/<audio> element over the "searchmedia" message handler: active,
// playing, muted, title and src (only when they change). Media events on an
// element trigger an immediate refresh.
//
// The one-second tick must not walk the whole document every second: a
// querySelectorAll('audio,video') over a large page costs milliseconds and
// keeps an idle tab busy (GitHub issue #18; 300,000 nodes: ~12 ms per call,
// ~1% CPU per tab). The media elements are scanned once and cached; the cache
// is rebuilt only after a MutationObserver saw a node that is or contains
// media added or removed. Pages the observer cannot watch (no
// documentElement at injection time) fall back to scanning every tick.
//
// window.__searchMedia is the test surface (tick, stateOf, media).
(function () {
  if (typeof window === 'undefined' || window.__searchMediaInit) return;
  window.__searchMediaInit = true;

  var media = []; // cached <video>/<audio> elements in document order
  var cacheClean = false; // true: media matches the document
  var observing = false;
  var last = '';

  function send(o) {
    try {
      if (window.webkit && window.webkit.messageHandlers &&
          window.webkit.messageHandlers.searchmedia)
        window.webkit.messageHandlers.searchmedia.postMessage(o);
    } catch (e) {}
  }

  function isMedia(n) {
    return !!(n && n.tagName && (n.tagName === 'VIDEO' || n.tagName === 'AUDIO'));
  }

  function scan() {
    var list = [];
    try {
      var els = document.querySelectorAll('audio,video');
      for (var i = 0; i < els.length; i++) list.push(els[i]);
    } catch (e) {}
    media = list;
    cacheClean = observing;
  }

  function hook(m) {
    if (!m || m.__searchMediaHooked) return;
    try {
      m.__searchMediaHooked = true;
      var events = ['play', 'pause', 'ended', 'volumechange', 'loadedmetadata', 'emptied'];
      for (var i = 0; i < events.length; i++) {
        m.addEventListener(events[i], function () {
          setTimeout(function () { tick(false); }, 0);
        }, true);
      }
    } catch (e) {}
  }

  function addedCouldBeMedia(node) {
    if (!node || node.nodeType !== 1) return false;
    if (isMedia(node)) return true;
    try {
      return !!(node.querySelector && node.querySelector('audio,video'));
    } catch (e) {
      return false;
    }
  }

  function removedHeldMedia(node) {
    for (var i = 0; i < media.length; i++) {
      var m = media[i];
      if (m === node) return true;
      try {
        if (node && node.contains && node.contains(m)) return true;
      } catch (e) {}
    }
    return false;
  }

  function onMutations(records) {
    if (!cacheClean || !records) return;
    for (var r = 0; r < records.length; r++) {
      var rec = records[r];
      if (!rec) continue;
      var added = rec.addedNodes || [];
      for (var i = 0; i < added.length; i++) {
        if (addedCouldBeMedia(added[i])) {
          cacheClean = false;
          return;
        }
      }
      var removed = rec.removedNodes || [];
      for (var k = 0; k < removed.length; k++) {
        if (removedHeldMedia(removed[k])) {
          cacheClean = false;
          return;
        }
      }
    }
  }

  // Playing media wins over merely loaded media; a later element is only
  // picked when it is playing (the first loaded one stays otherwise).
  function pick() {
    var chosen = null;
    var playing = false;
    for (var i = 0; i < media.length; i++) {
      var m = media[i];
      hook(m);
      var has = false;
      try {
        has = !!(m.currentSrc || m.src);
      } catch (e) {}
      if (!has) continue;
      if (!chosen) chosen = m;
      try {
        if (!m.paused && !m.ended) {
          chosen = m;
          playing = true;
          break;
        }
      } catch (e) {}
    }
    return { el: chosen, playing: playing };
  }

  function stateOf() {
    var picked = pick();
    var chosen = picked.el;
    if (!chosen) return { active: false, playing: false, muted: false, title: '', src: '' };
    var title = '';
    try {
      title = chosen.getAttribute('title') || '';
    } catch (e) {}
    try {
      var md = navigator.mediaSession && navigator.mediaSession.metadata;
      if (md && md.title) title = md.title + (md.artist ? ' \u2014 ' + md.artist : '');
    } catch (e) {}
    if (!title) {
      try {
        title = document.title || '';
      } catch (e) {}
    }
    if (!title) {
      try {
        title = location.hostname || '';
      } catch (e) {}
    }
    if (!title) title = 'Media';
    var src = '';
    try {
      src = chosen.currentSrc || chosen.src || '';
    } catch (e) {}
    return {
      active: true,
      playing: picked.playing,
      muted: !!chosen.muted,
      title: title,
      src: src
    };
  }

  function tick(force) {
    if (force || !cacheClean) scan();
    var o = stateOf();
    var s = JSON.stringify(o);
    if (s !== last) {
      last = s;
      send(o);
    }
  }

  window.__searchMedia = {
    tick: tick,
    stateOf: stateOf,
    media: function () { return media; },
    onMutations: onMutations
  };

  try {
    if (typeof MutationObserver === 'function' && document && document.documentElement) {
      var observer = new MutationObserver(onMutations);
      observer.observe(document.documentElement, { childList: true, subtree: true });
      observing = true;
    }
  } catch (e) {}

  if (typeof setInterval === 'function') {
    setInterval(function () { tick(false); }, 1000);
  }
  if (document && document.addEventListener) {
    document.addEventListener('DOMContentLoaded', function () { tick(true); });
  }
  if (window.addEventListener) {
    window.addEventListener('load', function () { tick(true); });
  }
  if (typeof setTimeout === 'function') {
    setTimeout(function () { tick(true); }, 250);
  }
})();
