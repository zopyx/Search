// Find-in-page scroll markers: a thin rail along the right edge of the page
// with one tick per match and a stronger marker for the current match. The
// host keeps WebKit's own find controller for search, highlighting and
// scrolling; this script mirrors the order so next/previous stay in step.
(function () {
  if (window.__searchFindMarkers) return;
  var rail = null;
  var ticks = [];
  var positions = [];
  var current = 0;
  var query = '';
  var LIMIT = 500;

  function dropRail() {
    if (rail && rail.parentNode) rail.parentNode.removeChild(rail);
    rail = null;
    ticks = [];
  }

  function clear() {
    dropRail();
    positions = [];
    current = 0;
    query = '';
  }

  function skipTag(tag) {
    return tag === 'SCRIPT' || tag === 'STYLE' || tag === 'NOSCRIPT' || tag === 'TEXTAREA' ||
           tag === 'SELECT' || tag === 'OPTION' || tag === 'SVG' || tag === 'CANVAS';
  }

  function collect(text) {
    var lower = text.toLowerCase();
    var found = [];
    var root = document.body || document.documentElement;
    if (!root) return found;
    var filter = {
      acceptNode: function (node) {
        if (!node.nodeValue || node.nodeValue.length === 0) return NodeFilter.FILTER_REJECT;
        if (node.nodeValue.toLowerCase().indexOf(lower) < 0) return NodeFilter.FILTER_REJECT;
        var parent = node.parentElement;
        if (!parent || skipTag(parent.tagName)) return NodeFilter.FILTER_REJECT;
        return NodeFilter.FILTER_ACCEPT;
      }
    };
    var walker = document.createTreeWalker(root, NodeFilter.SHOW_TEXT, filter);
    var node;
    while ((node = walker.nextNode()) && found.length < LIMIT) {
      var hay = node.nodeValue.toLowerCase();
      var from = 0;
      while (found.length < LIMIT) {
        var idx = hay.indexOf(lower, from);
        if (idx < 0) break;
        var range = document.createRange();
        range.setStart(node, idx);
        range.setEnd(node, idx + text.length);
        var rect = range.getBoundingClientRect();
        var visible = rect.height > 0 || rect.width > 0;
        found.push({ y: visible ? rect.top + (window.scrollY || window.pageYOffset || 0) : -1 });
        from = idx + lower.length;
      }
    }
    return found;
  }

  function paint() {
    if (!rail) return;
    var docHeight = Math.max(document.documentElement.scrollHeight || 0,
                             document.body ? document.body.scrollHeight : 0,
                             window.innerHeight || 0, 1);
    for (var i = 0; i < ticks.length; i++) {
      var t = ticks[i];
      if (t.y < 0) continue;
      var ratio = t.y / docHeight;
      if (ratio < 0) ratio = 0;
      if (ratio > 0.995) ratio = 0.995;
      t.el.style.top = (ratio * 100) + '%';
    }
  }

  function renderRail() {
    dropRail();
    rail = document.createElement('div');
    rail.id = 'search-find-rail';
    rail.setAttribute('aria-hidden', 'true');
    rail.style.cssText = 'position:fixed;top:0;right:1px;bottom:0;width:8px;z-index:2147483646;' +
      'pointer-events:none;contain:layout style paint;';
    for (var i = 0; i < positions.length; i++) {
      if (positions[i].y < 0) continue;
      var tick = document.createElement('div');
      tick.className = 'search-find-tick';
      tick.style.cssText = 'position:absolute;right:1px;width:5px;height:2px;border-radius:1px;' +
        'background:rgba(245,158,11,.75);transform:translateY(-1px);';
      rail.appendChild(tick);
      ticks.push({ el: tick, y: positions[i].y, match: i });
    }
    (document.body || document.documentElement).appendChild(rail);
    paint();
    markCurrent();
  }

  function markCurrent() {
    for (var i = 0; i < ticks.length; i++) {
      var t = ticks[i];
      if (t.match === current) {
        t.el.style.background = '#e5484d';
        t.el.style.width = '8px';
        t.el.style.height = '3px';
        t.el.style.right = '0';
      } else {
        t.el.style.background = 'rgba(245,158,11,.75)';
        t.el.style.width = '5px';
        t.el.style.height = '2px';
        t.el.style.right = '1px';
      }
    }
  }

  function set(text) {
    clear();
    if (!text) return;
    query = String(text);
    positions = collect(query);
    current = 0;
    if (positions.length > 0) renderRail();
  }

  function next() {
    if (positions.length === 0) return;
    current = (current + 1) % positions.length;
    markCurrent();
  }

  function prev() {
    if (positions.length === 0) return;
    current = (current - 1 + positions.length) % positions.length;
    markCurrent();
  }

  window.addEventListener('resize', function () {
    if (query && rail) paint();
  });

  window.__searchFindMarkers = {
    set: set,
    clear: clear,
    next: next,
    prev: prev,
    count: function () { return positions.length; }
  };
})();
