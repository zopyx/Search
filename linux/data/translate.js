// Page translation, running in the isolated "search-translate" script world.
// Collects visible text nodes and title/alt/placeholder/aria-label values and
// exposes collect()/apply()/restore(). Translations are written back to the
// same text nodes (nodeValue) and attributes; no element is replaced, so
// restoring brings the original page back exactly.
(function () {
  if (window.__searchTranslateInit) return;
  window.__searchTranslateInit = true;

  var SKIP_TEXT_TAGS = {
    SCRIPT: 1, STYLE: 1, CODE: 1, NOSCRIPT: 1, TEXTAREA: 1,
    SELECT: 1, OPTION: 1, INPUT: 1, SVG: 1, CANVAS: 1
  };
  var SKIP_ATTR_TAGS = { SCRIPT: 1, STYLE: 1, CODE: 1, NOSCRIPT: 1 };
  var ATTRS = ['title', 'alt', 'placeholder', 'aria-label'];

  var entries = [];
  var translated = false;

  function isContentEditable(el) {
    if (!el) return false;
    if (el.isContentEditable) return true;
    var ce = el.closest ? el.closest('[contenteditable]') : null;
    if (!ce) return false;
    var val = ce.getAttribute('contenteditable');
    return val === '' || val === null || val.toLowerCase() === 'true' || val.toLowerCase() === 'plaintext-only';
  }

  function shouldSkip(el, forAttr) {
    if (!el || el.nodeType !== 1) return true;
    var tag = el.tagName;
    if (forAttr) {
      if (SKIP_ATTR_TAGS[tag]) return true;
    } else {
      if (SKIP_TEXT_TAGS[tag]) return true;
    }
    if (el.closest && el.closest('[translate="no"]')) return true;
    if (el.closest && el.closest('.notranslate')) return true;
    if (isContentEditable(el)) return true;
    return false;
  }

  function isVisible(el) {
    if (!el || el.nodeType !== 1) return false;
    if (el.hidden) return false;
    var style = null;
    try { style = window.getComputedStyle(el); } catch (e) {}
    if (style) {
      if (style.display === 'none' || style.visibility === 'hidden' || style.visibility === 'collapse') return false;
    }
    try {
      if (el.getClientRects().length > 0) return true;
      var r = el.getBoundingClientRect();
      return r.width > 0 && r.height > 0;
    } catch (e) {
      return false;
    }
  }

  function hasText(s) {
    return typeof s === 'string' && /\S/.test(s);
  }

  function collect() {
    if (translated) restore();
    entries = [];

    if (document.title && hasText(document.title)) {
      entries.push({ kind: 'title', original: document.title });
    }

    var root = document.body || document.documentElement;
    if (root && document.createTreeWalker) {
      var walker = document.createTreeWalker(root, NodeFilter.SHOW_TEXT, {
        acceptNode: function (node) {
          if (!node.nodeValue || !hasText(node.nodeValue)) return NodeFilter.FILTER_REJECT;
          var p = node.parentElement;
          if (!p || shouldSkip(p, false) || !isVisible(p)) return NodeFilter.FILTER_REJECT;
          return NodeFilter.FILTER_ACCEPT;
        }
      });
      var node;
      while ((node = walker.nextNode())) {
        entries.push({ kind: 'text', node: node, original: node.nodeValue });
      }
    }

    var elements = document.querySelectorAll('[title],[alt],[placeholder],[aria-label]');
    for (var i = 0; i < elements.length; i++) {
      var el = elements[i];
      if (shouldSkip(el, true)) continue;
      if (!isVisible(el)) continue;
      for (var a = 0; a < ATTRS.length; a++) {
        var name = ATTRS[a];
        var value = el.getAttribute(name);
        if (!hasText(value)) continue;
        entries.push({ kind: 'attr', node: el, name: name, original: value });
      }
    }

    var texts = [];
    for (var j = 0; j < entries.length; j++) texts.push(entries[j].original);
    return JSON.stringify(texts);
  }

  function apply(translations) {
    if (!translations || translations.length !== entries.length) return false;
    for (var i = 0; i < entries.length; i++) {
      var e = entries[i];
      var t = translations[i];
      if (typeof t !== 'string' || !hasText(t)) continue;
      try {
        if (e.kind === 'title') {
          document.title = t;
        } else if (e.kind === 'text') {
          if (e.node && e.node.isConnected) e.node.nodeValue = t;
        } else if (e.kind === 'attr') {
          if (e.node && e.node.isConnected) e.node.setAttribute(e.name, t);
        }
      } catch (err) {}
    }
    translated = true;
    return true;
  }

  function restore() {
    if (!entries.length) return false;
    for (var i = 0; i < entries.length; i++) {
      var e = entries[i];
      try {
        if (e.kind === 'title') {
          document.title = e.original;
        } else if (e.kind === 'text') {
          if (e.node && e.node.isConnected) e.node.nodeValue = e.original;
        } else if (e.kind === 'attr') {
          if (e.node && e.node.isConnected) e.node.setAttribute(e.name, e.original);
        }
      } catch (err) {}
    }
    translated = false;
    return true;
  }

  window.__searchTranslate = {
    collect: collect,
    apply: apply,
    restore: restore,
    count: function () { return entries.length; },
    isTranslated: function () { return translated; }
  };
})();
