// Page outline: extracts h1–h3 headings and jumps to one. The host evaluates
// this script and reads the returned line format:
//   level<TAB>index<TAB>title
// with one heading per line; index is passed back to jump().
(function () {
  var headings = [];
  function clean(text) {
    return String(text || '').replace(/\s+/g, ' ').trim();
  }
  window.__searchOutline = {
    extract: function () {
      headings = [];
      var all = document.querySelectorAll('h1, h2, h3');
      for (var i = 0; i < all.length && headings.length < 400; i++) {
        var el = all[i];
        var text = clean(el.textContent);
        if (!text) continue;
        var rect = el.getBoundingClientRect();
        if (!el.getClientRects || (rect.width === 0 && rect.height === 0 && !el.offsetParent)) continue;
        headings.push(el);
      }
      var lines = [];
      for (var j = 0; j < headings.length; j++) {
        var h = headings[j];
        var tag = h.tagName.toLowerCase();
        var level = tag === 'h1' ? 1 : tag === 'h2' ? 2 : 3;
        var title = clean(h.textContent).replace(/\t/g, ' ').slice(0, 200);
        lines.push(level + '\t' + j + '\t' + title);
      }
      return lines.join('\n');
    },
    jump: function (index) {
      var h = headings[index];
      if (!h) return false;
      try {
        h.scrollIntoView({ behavior: 'smooth', block: 'start' });
      } catch (e) {
        h.scrollIntoView(true);
      }
      var old = h.style.outline;
      h.style.outline = '2px solid #0090ff';
      h.style.outlineOffset = '3px';
      setTimeout(function () {
        h.style.outline = old || '';
        h.style.outlineOffset = '';
      }, 1200);
      return true;
    }
  };
})();
