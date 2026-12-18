// Media watcher and Picture-in-Picture bridge for the floating video window.
//
// Runs in every page (default world: a canvas can only draw a video element
// from the page's own world). Every 250 ms it looks for the page's active
// <video>/<audio> element (playing first, then any loaded media), and sends
// its state to the app over the "searchpip" message handler: title, playing,
// paused, muted, time, duration, hasVideo, the video's bounding rect (used to
// crop a WebKit snapshot when the page's video is cross-origin), whether the
// page is YouTube/SoundCloud, and whether a YouTube Skip Ad button is up.
//
// While the floating window is open, frames() asks for ~8 fps of the video
// drawn onto a canvas and sent as base64 RGBA pixels. A cross-origin video
// taints the canvas; that is reported once as {type:'frame', error:'tainted'}
// and the app falls back to cropping a WebKit snapshot of the video's rect.
//
// window.__searchPip is the public surface: pickMedia, stateOf, command,
// frames, tick, findSkipButton, adShowing, and the pure helpers used by
// tests/test_pip_js.js.
(function () {
  if (typeof window === 'undefined' || window.__searchPip) return;

  var canvas = null;
  var frameTimer = null;
  var streaming = false;
  var lastState = '';
  var lastSent = 0;
  var frameError = false;

  // The 250 ms tick must not walk the whole document on quiet pages: a '*'
  // query looking for media in shadow roots costs milliseconds on a large DOM
  // and stutters scrolling four times a second (GitHub issue #15). The last
  // scan is cached and repeated only when the DOM changed in a way that could
  // add or remove media or a shadow host. Shadow roots that are found are
  // observed with the same MutationObserver, so changes inside a shadow tree
  // invalidate the cache too; a slow two-second rescan only catches a shadow
  // root attached to an element already in the document, which fires no
  // mutation record of its own (GitHub issue #25: call UIs built from web
  // components kept the '*'-scan running four times a second).
  var mediaCache = null;
  var mediaCacheClean = false;
  var shadowSeen = false;
  var observing = false;
  var observer = null;
  var observedRoots = [];
  var observedHosts = [];
  var lastShadowScan = 0;
  var SHADOW_RESCAN_MS = 2000;

  function hasBridge() {
    return !!(window.webkit && window.webkit.messageHandlers &&
              window.webkit.messageHandlers.searchpip);
  }

  function post(msg) {
    try {
      if (hasBridge()) window.webkit.messageHandlers.searchpip.postMessage(msg);
    } catch (e) {}
  }

  // Every <video>/<audio> in the document and in open shadow roots. YouTube's
  // player and several web components keep their media one root down. Each
  // shadow root found is observed like the document, so media added inside it
  // invalidates the cache without scanning every tick.
  function allMedia(root, out) {
    out = out || [];
    var scope = root || document;
    if (!scope || !scope.querySelectorAll) return out;
    var list = scope.querySelectorAll('video,audio');
    for (var i = 0; i < list.length; i++) out.push(list[i]);
    var all = scope.querySelectorAll('*');
    for (var j = 0; j < all.length; j++) {
      var node = all[j];
      if (node && node.shadowRoot) {
        shadowSeen = true;
        observeShadow(node, node.shadowRoot);
        allMedia(node.shadowRoot, out);
      }
    }
    return out;
  }

  function observeShadow(host, root) {
    if (observedRoots.indexOf(root) !== -1) return;
    observedHosts.push(host);
    observedRoots.push(root);
    if (observing && observer) {
      try { observer.observe(root, { childList: true, subtree: true }); } catch (e) {}
    }
  }

  // Forget shadow hosts that left the document, so long-lived single-page apps
  // do not keep detached subtrees alive in these lists or in the observer.
  function pruneShadows() {
    var removed = false;
    for (var i = observedHosts.length - 1; i >= 0; i--) {
      var h = observedHosts[i];
      if (h && h.isConnected === false) {
        observedHosts.splice(i, 1);
        observedRoots.splice(i, 1);
        removed = true;
      }
    }
    if (removed) resubscribe();
  }

  // MutationObserver has no unobserve; disconnect and observe the document and
  // the remaining shadow roots again after a host was dropped.
  function resubscribe() {
    if (!observing || !observer) return;
    try { observer.disconnect(); } catch (e) {}
    try {
      if (document && document.documentElement)
        observer.observe(document.documentElement, { childList: true, subtree: true });
    } catch (e) {}
    for (var i = 0; i < observedRoots.length; i++) {
      try { observer.observe(observedRoots[i], { childList: true, subtree: true }); } catch (e) {}
    }
  }

  function srcOf(el) {
    if (!el) return '';
    try { return el.currentSrc || el.src || ''; } catch (e) { return ''; }
  }

  // Playing media wins; otherwise the first loaded element (video preferred
  // when both are merely loaded).
  function pickFromList(els) {
    var loaded = null;
    for (var i = 0; i < els.length; i++) {
      var m = els[i];
      if (!srcOf(m)) continue;
      if (!m.paused && !m.ended) return m;
      if (!loaded) loaded = m;
      else if (loaded.tagName !== 'VIDEO' && m.tagName === 'VIDEO') loaded = m;
    }
    return loaded;
  }

  function pickMedia(root) {
    return pickFromList(allMedia(root));
  }

  // Any change that could bring in or take away media invalidates the cache;
  // other DOM churn stays cheap because the added/removed subtrees are only
  // looked at, never the whole document.
  function removedHadMedia(node, cached) {
    for (var i = 0; i < cached.length; i++) {
      var el = cached[i];
      if (el === node) return true;
      try {
        if (node.contains && node.contains(el)) return true;
      } catch (e) {}
      try {
        if (node.shadowRoot && node.shadowRoot.contains && node.shadowRoot.contains(el)) return true;
      } catch (e) {}
    }
    return false;
  }

  function addedRelevant(n) {
    if (!n || n.nodeType !== 1) return false;
    var tag = (n.tagName || '').toUpperCase();
    if (tag === 'VIDEO' || tag === 'AUDIO') return true;
    if (n.shadowRoot) return true;
    // A custom element (tag with a dash) may attach its shadow root in its
    // constructor or connectedCallback, so a light-DOM insertion is the only
    // notification we get.
    if (tag.indexOf('-') !== -1) return true;
    try {
      return !!(n.querySelector && n.querySelector('video,audio'));
    } catch (e) { return false; }
  }

  function removedRelevant(n, cached) {
    if (removedHadMedia(n, cached || [])) return true;
    if (!n || n.nodeType !== 1) return false;
    if (n.shadowRoot) return true;
    try {
      if (n.querySelector && n.querySelector('video,audio')) return true;
    } catch (e) {}
    for (var i = 0; i < observedHosts.length; i++) {
      var h = observedHosts[i];
      if (n === h) return true;
      try {
        if (n.contains && n.contains(h)) return true;
      } catch (e) {}
    }
    return false;
  }

  function onDomMutation(records) {
    if (!records || mediaCacheClean === false) return;
    for (var r = 0; r < records.length; r++) {
      var rec = records[r];
      if (!rec) continue;
      var added = rec.addedNodes || [];
      for (var i = 0; i < added.length; i++) {
        if (addedRelevant(added[i])) {
          mediaCacheClean = false;
          return;
        }
      }
      var removed = rec.removedNodes || [];
      for (var k = 0; k < removed.length; k++) {
        if (removed[k] && removedRelevant(removed[k], mediaCache || [])) {
          mediaCacheClean = false;
          return;
        }
      }
    }
  }

  function titleOf(el) {
    var title = '';
    try {
      if (el && el.getAttribute) title = el.getAttribute('title') || '';
    } catch (e) {}
    try {
      var md = navigator.mediaSession && navigator.mediaSession.metadata;
      if (md && md.title) title = md.title + (md.artist ? ' \u2014 ' + md.artist : '');
    } catch (e) {}
    if (!title) {
      try { title = document.title || ''; } catch (e) {}
    }
    if (!title) {
      try { title = location.hostname || ''; } catch (e) {}
    }
    return title || 'Media';
  }

  var SKIP_SELECTORS = [
    'button.ytp-skip-ad-button',
    'button.ytp-ad-skip-button-modern',
    'button.ytp-skip-ad-button, button.ytp-ad-skip-button',
    '.ytp-ad-skip-button-slot button',
    '.ytp-skip-ad-button'
  ];

  function buttonVisible(b) {
    if (!b) return false;
    try {
      if (b.disabled) return false;
      if (b.getAttribute) {
        if (b.getAttribute('aria-disabled') === 'true') return false;
        if (b.getAttribute('aria-hidden') === 'true') return false;
        if (b.hasAttribute && b.hasAttribute('hidden')) return false;
      }
      if (b.getBoundingClientRect) {
        var r = b.getBoundingClientRect();
        if (r && (r.width <= 0 || r.height <= 0)) return false;
      }
      if (window.getComputedStyle) {
        var style = window.getComputedStyle(b);
        if (style) {
          if (style.pointerEvents === 'none') return false;
          if (style.visibility === 'hidden' || style.display === 'none') return false;
          if (style.opacity === '0') return false;
        }
      }
    } catch (e) {}
    return true;
  }

  function findSkipButton(root) {
    var scope = root && root.querySelectorAll ? root : document;
    if (!scope || !scope.querySelectorAll) return null;
    for (var i = 0; i < SKIP_SELECTORS.length; i++) {
      var list;
      try { list = scope.querySelectorAll(SKIP_SELECTORS[i]); } catch (e) { continue; }
      for (var j = 0; j < list.length; j++) {
        if (buttonVisible(list[j])) return list[j];
      }
    }
    return null;
  }

  function playerOf(el) {
    if (!el || !el.closest) return null;
    try {
      var p = el.closest('.html5-video-player');
      return p || null;
    } catch (e) { return null; }
  }

  function adShowing(el) {
    var player = playerOf(el);
    if (!player) return false;
    try {
      if (player.classList && player.classList.contains('ad-showing')) return true;
      var cls = (player.className || '') + '';
      return cls.indexOf('ad-showing') !== -1;
    } catch (e) { return false; }
  }

  function stateOf(el) {
    if (!el) {
      return {
        type: 'state', active: false, playing: false, muted: false,
        title: '', src: '', time: 0, duration: 0, volume: 1,
        hasVideo: false, videoWidth: 0, videoHeight: 0,
        rect: { x: 0, y: 0, w: 0, h: 0 }, vw: 0, vh: 0,
        host: '', youtube: false, soundcloud: false, ad: false
      };
    }
    var rect = { x: 0, y: 0, w: 0, h: 0 };
    try {
      if (el.getBoundingClientRect) {
        var b = el.getBoundingClientRect();
        rect = { x: b.left || 0, y: b.top || 0, w: b.width || 0, h: b.height || 0 };
      }
    } catch (e) {}
    var host = '';
    try { host = location.hostname || ''; } catch (e) {}
    var dur = 0, cur = 0, vol = 1;
    try { dur = isFinite(el.duration) ? el.duration : 0; } catch (e) {}
    try { cur = isFinite(el.currentTime) ? el.currentTime : 0; } catch (e) {}
    try { vol = typeof el.volume === 'number' ? el.volume : 1; } catch (e) {}
    var hasVideo = false, vw = 0, vh = 0;
    try {
      hasVideo = el.tagName === 'VIDEO';
      if (hasVideo) {
        vw = el.videoWidth || 0;
        vh = el.videoHeight || 0;
      }
    } catch (e) {}
    return {
      type: 'state',
      active: true,
      playing: !el.paused && !el.ended,
      muted: !!el.muted,
      title: titleOf(el),
      src: srcOf(el),
      time: cur,
      duration: dur,
      volume: vol,
      hasVideo: hasVideo,
      videoWidth: vw,
      videoHeight: vh,
      rect: rect,
      vw: window.innerWidth || 0,
      vh: window.innerHeight || 0,
      host: host,
      youtube: isYouTube(host),
      soundcloud: isSoundCloud(host),
      ad: adShowing(el) && !!(findSkipButton(playerOf(el) || document))
    };
  }

  function isYouTube(host) {
    if (!host) return false;
    host = (host + '').toLowerCase();
    return /(^|\.)youtube(-nocookie)?\.com$/.test(host) || /(^|\.)youtu\.be$/.test(host);
  }

  function isSoundCloud(host) {
    if (!host) return false;
    host = (host + '').toLowerCase();
    return /(^|\.)soundcloud\.com$/.test(host);
  }

  function clickFirst(selectors) {
    if (!document || !document.querySelector) return false;
    for (var i = 0; i < selectors.length; i++) {
      var el = null;
      try { el = document.querySelector(selectors[i]); } catch (e) {}
      if (el && !el.disabled) {
        try { el.click(); return true; } catch (e) {}
      }
    }
    return false;
  }

  var NEXT_SELECTORS = [
    '.ytp-next-button',
    'a.ytp-next-button',
    '.playControls__next',
    'button[data-testid="next-track"]',
    'button[aria-label="Next"]',
    'button[aria-label="Next song"]',
    'button[aria-label="Next track"]'
  ];

  var PREV_SELECTORS = [
    '.ytp-prev-button',
    'a.ytp-prev-button',
    '.playControls__prev',
    'button[data-testid="previous-track"]',
    'button[aria-label="Previous"]',
    'button[aria-label="Previous song"]',
    'button[aria-label="Previous track"]'
  ];

  function command(name, value) {
    var el = pickMedia();
    if (!el) {
      if (name === 'next') return clickFirst(NEXT_SELECTORS);
      if (name === 'previous') return clickFirst(PREV_SELECTORS);
      if (name === 'skip-ad') {
        var sb = findSkipButton(document);
        if (!sb) return false;
        try { sb.click(); } catch (e) {}
        return true;
      }
      return false;
    }
    try {
      if (name === 'play') {
        var p = el.play();
        if (p && p.catch) p.catch(function () {});
        return true;
      }
      if (name === 'pause' || name === 'stop') {
        el.pause();
        return true;
      }
      if (name === 'toggle') {
        if (el.paused || el.ended) {
          var q = el.play();
          if (q && q.catch) q.catch(function () {});
        } else {
          el.pause();
        }
        return true;
      }
      if (name === 'mute') {
        el.muted = (value === undefined || value === null) ? !el.muted : !!value;
        return true;
      }
      if (name === 'volume') {
        var v = +value;
        if (!isFinite(v)) return false;
        el.volume = Math.max(0, Math.min(1, v));
        if (el.volume > 0) el.muted = false;
        return true;
      }
      if (name === 'seek') {
        var to = +value;
        if (!isFinite(to)) return false;
        var dur = isFinite(el.duration) ? el.duration : to;
        el.currentTime = Math.max(0, Math.min(dur, to));
        return true;
      }
      if (name === 'skip-ad') {
        var btn = findSkipButton(playerOf(el) || document);
        if (!btn) return false;
        try { btn.click(); } catch (e) {}
        return true;
      }
      if (name === 'next') return clickFirst(NEXT_SELECTORS);
      if (name === 'previous') return clickFirst(PREV_SELECTORS);
    } catch (e) {
      return false;
    }
    return false;
  }

  function bytesToBase64(bytes) {
    var bin = '';
    var chunk = 8192;
    for (var i = 0; i < bytes.length; i += chunk) {
      var end = Math.min(i + chunk, bytes.length);
      bin += String.fromCharCode.apply(null, bytes.subarray(i, end));
    }
    if (typeof btoa === 'function') return btoa(bin);
    if (typeof Buffer !== 'undefined') return Buffer.from(bin, 'binary').toString('base64');
    return '';
  }

  function sendFrame() {
    if (!streaming || frameError) return;
    var el = pickMedia();
    if (!el || el.tagName !== 'VIDEO' || !el.videoWidth || !el.videoHeight) return;
    if (typeof el.readyState === 'number' && el.readyState < 2) return;
    var W = Math.min(240, el.videoWidth);
    var H = Math.max(1, Math.round((el.videoHeight || 1) * W / el.videoWidth));
    try {
      if (!canvas) canvas = document.createElement('canvas');
      if (canvas.width !== W) canvas.width = W;
      if (canvas.height !== H) canvas.height = H;
      var ctx = canvas.getContext ? canvas.getContext('2d') : null;
      if (!ctx) return;
      ctx.drawImage(el, 0, 0, W, H);
      var img = ctx.getImageData(0, 0, W, H);
      var b64 = bytesToBase64(img.data);
      if (!b64) return;
      post({ type: 'frame', w: W, h: H, rgba: b64 });
    } catch (e) {
      frameError = true;
      stopFrames();
      post({ type: 'frame', error: (e && e.name) || 'tainted' });
    }
  }

  function stopFrames() {
    streaming = false;
    if (frameTimer) {
      clearInterval(frameTimer);
      frameTimer = null;
    }
  }

  function frames(on, fps) {
    if (!on) {
      stopFrames();
      return true;
    }
    frameError = false;
    streaming = true;
    if (frameTimer) return true;
    canvas = null;
    var rate = Math.max(1, Math.min(15, fps || 8));
    frameTimer = setInterval(sendFrame, Math.round(1000 / rate));
    sendFrame();
    return true;
  }

  function tick(force) {
    var now = Date.now();
    var shadowStale = shadowSeen && (now - lastShadowScan >= SHADOW_RESCAN_MS);
    var els;
    if (!force && mediaCacheClean && mediaCache && !shadowStale) {
      els = mediaCache;
    } else {
      pruneShadows();
      shadowSeen = false;
      els = allMedia(document);
      mediaCache = els;
      mediaCacheClean = observing;
      lastShadowScan = now;
    }
    var el = pickFromList(els);
    var st = stateOf(el);
    var s = JSON.stringify(st);
    var periodic = st.active && (now - lastSent >= 500);
    if (s !== lastState || force || periodic) {
      lastState = s;
      lastSent = now;
      post(st);
    }
  }

  window.__searchPip = {
    pickMedia: pickMedia,
    stateOf: stateOf,
    titleOf: titleOf,
    command: command,
    frames: frames,
    tick: tick,
    sendFrame: sendFrame,
    startFrames: function (fps) { return frames(true, fps); },
    stopFrames: frames.bind(null, false),
    findSkipButton: findSkipButton,
    adShowing: adShowing,
    isYouTube: isYouTube,
    isSoundCloud: isSoundCloud,
    buttonVisible: buttonVisible,
    allMedia: allMedia
  };

  try {
    if (typeof MutationObserver === 'function' && document && document.documentElement) {
      observer = new MutationObserver(onDomMutation);
      observer.observe(document.documentElement, { childList: true, subtree: true });
      observing = true;
    }
  } catch (e) {}

  if (typeof setInterval === 'function') {
    setInterval(function () { tick(false); }, 250);
  }
  if (document && document.addEventListener) {
    document.addEventListener('DOMContentLoaded', function () { tick(true); });
  }
  if (window.addEventListener) {
    window.addEventListener('load', function () { tick(true); });
  }
  setTimeout(function () { tick(true); }, 250);
})();
