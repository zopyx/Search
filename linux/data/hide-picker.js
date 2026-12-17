// The "hide anything, for good" picker: Ctrl+Shift+H highlights what is under
// the pointer; a click sends the element's CSS selector to Search, which keeps
// it hidden on that site from then on. Esc leaves the picker.
(function () {
  if (window.__searchHidePicker) return;
  window.__searchHidePicker = true;

  var hl = document.createElement('div');
  hl.style.cssText =
    'position:fixed;z-index:2147483647;pointer-events:none;box-sizing:border-box;' +
    'background:rgba(255,196,0,.25);border:2px solid #ffb400;border-radius:3px;display:none;';
  document.documentElement.appendChild(hl);
  var current = null;

  function selectorFor(el) {
    var parts = [];
    while (el && el.nodeType === 1 && el !== document.documentElement && parts.length < 6) {
      var id;
      try {
        if (el.id && /^[A-Za-z][\w-]*$/.test(el.id)) id = '#' + el.id;
      } catch (e) {}
      if (id) {
        parts.unshift(id);
        break;
      }
      var tag = el.tagName.toLowerCase();
      var classes = [];
      try {
        classes = Array.prototype.slice.call(el.classList).filter(function (c) {
          return /^[A-Za-z_][\w-]*$/.test(c);
        });
      } catch (e) {}
      var sel = tag;
      if (classes.length) {
        sel += '.' + classes.slice(0, 2).join('.');
      } else {
        var sib = el, n = 1;
        while ((sib = sib.previousElementSibling)) {
          if (sib.tagName === el.tagName) n++;
        }
        sel += ':nth-of-type(' + n + ')';
      }
      parts.unshift(sel);
      el = el.parentElement;
      try {
        if (parts.length > 1 && document.querySelectorAll(parts.join(' > ')).length === 1) break;
      } catch (e) {}
    }
    return parts.join(' > ');
  }

  function move(e) {
    var el = e.target;
    if (!el || el === document.documentElement || el === document.body || el === hl) {
      current = null;
      hl.style.display = 'none';
      return;
    }
    current = el;
    var r = el.getBoundingClientRect();
    hl.style.display = 'block';
    hl.style.left = r.left + 'px';
    hl.style.top = r.top + 'px';
    hl.style.width = r.width + 'px';
    hl.style.height = r.height + 'px';
  }

  function stop(e) {
    e.preventDefault();
    e.stopPropagation();
  }

  function cleanup() {
    document.removeEventListener('mousemove', move, true);
    document.removeEventListener('click', click, true);
    document.removeEventListener('mousedown', stop, true);
    document.removeEventListener('mouseup', stop, true);
    document.removeEventListener('keydown', key, true);
    hl.remove();
    window.__searchHidePicker = false;
  }

  function click(e) {
    stop(e);
    if (current) {
      var sel = selectorFor(current);
      try {
        if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.searchhide) {
          window.webkit.messageHandlers.searchhide.postMessage(sel);
        }
      } catch (err) {}
    }
    cleanup();
  }

  function key(e) {
    if (e.key === 'Escape') cleanup();
  }

  document.addEventListener('mousemove', move, true);
  document.addEventListener('click', click, true);
  document.addEventListener('mousedown', stop, true);
  document.addEventListener('mouseup', stop, true);
  document.addEventListener('keydown', key, true);
})();
