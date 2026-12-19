// Go to a selected address, in the page's right-click menu (GoToSelection.swift
// and src/gotoselection.c). Every frame, in an isolated script world: a frame's
// selection is its own, and one of another site cannot be read from the page
// above it. The words in a text field are the field's, so a field with the
// caret in it is read first; a password field gives nothing. The message goes
// out on the right-click itself, before WebKit asks the app for its menu.
(function () {
  if (window.__searchSelection) return;
  window.__searchSelection = true;

  function read() {
    var el = document.activeElement;
    if (el && el.tagName === 'INPUT' && el.type === 'password') return '';
    if (el && (el.tagName === 'TEXTAREA' || el.tagName === 'INPUT')) {
      try {
        var from = el.selectionStart, to = el.selectionEnd;
        if (typeof from === 'number' && typeof to === 'number' && to > from) {
          return el.value.slice(from, to);
        }
      } catch (e) {}
    }
    var s = document.getSelection();
    return s ? s.toString() : '';
  }

  document.addEventListener('contextmenu', function (e) {
    // A right-click of the person's only: a page can dispatch one itself.
    if (!e.isTrusted) return;
    var relay = window.webkit && window.webkit.messageHandlers &&
                window.webkit.messageHandlers.searchselection;
    if (!relay) return;
    var el = document.activeElement;
    var text = read();
    // On a link, the words selected must be on that link (#2532): a
    // selection left elsewhere on the page is no part of its menu.
    var link = e.target && e.target.closest ? e.target.closest('a[href]') : null;
    if (link && text && !(el && (el.tagName === 'TEXTAREA' || el.tagName === 'INPUT'))) {
      var s = document.getSelection();
      var on = false;
      try {
        on = !!(s && s.rangeCount && s.getRangeAt(0).intersectsNode(link));
      } catch (x) {}
      if (!on) text = '';
    }
    // An address is short; a page selected whole is not one.
    relay.postMessage({ text: text.length > 2048 ? '' : text });
  }, true);
})();
