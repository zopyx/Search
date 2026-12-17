// Reader mode, injected with Ctrl+Shift+R: keeps the article and drops the
// rest of the page — navigation, sidebars, banners, cookie walls. Toggling it
// off reloads the page, as Search does with its reader.
(function () {
  if (window.__searchReaderOn) return;
  window.__searchReaderOn = true;

  var doc = document;
  var candidates = doc.querySelectorAll('article, main, [role="main"], .post, .entry-content, .article-body, #content, .content, div');
  var best = null;
  var bestScore = 0;
  candidates.forEach(function (el) {
    var ps = el.querySelectorAll('p');
    if (ps.length === 0) return;
    var text = 0;
    ps.forEach(function (p) { text += (p.innerText || '').trim().length; });
    var links = el.querySelectorAll('a').length;
    var score = text - links * 8;
    if (score > bestScore) { bestScore = score; best = el; }
  });
  if (!best) return;

  var title = doc.title || '';
  var heading = best.querySelector('h1') || doc.querySelector('h1');
  var headingText = heading ? heading.innerText.trim() : title;

  var style = doc.createElement('style');
  style.textContent = [
    'html, body { background: #ffffff !important; color: #171717 !important; margin: 0 !important; padding: 0 !important; }',
    '@media (prefers-color-scheme: dark) { html, body { background: #1c1c1c !important; color: #ededed !important; } }',
    'body { font: 19px/1.65 -apple-system, "Segoe UI", Cantarell, sans-serif !important; }',
    '#search-reader { max-width: 680px; margin: 0 auto; padding: 56px 24px 96px; }',
    '#search-reader h1 { font-size: 34px; line-height: 1.2; margin: 0 0 24px; }',
    '#search-reader h2 { font-size: 25px; margin: 32px 0 12px; }',
    '#search-reader h3 { font-size: 21px; margin: 28px 0 10px; }',
    '#search-reader p, #search-reader li { margin: 0 0 18px; }',
    '#search-reader a { color: inherit; text-decoration: underline; }',
    '#search-reader img, #search-reader figure, #search-reader video { max-width: 100%; height: auto; margin: 20px 0; }',
    '#search-reader blockquote { margin: 20px 0; padding-left: 18px; border-left: 3px solid #8c8c8c; }',
    '#search-reader pre { overflow-x: auto; background: rgba(127,127,127,.15); padding: 12px; border-radius: 6px; }',
    '#search-reader table { max-width: 100%; border-collapse: collapse; }',
    '#search-reader * { max-width: 100% !important; }'
  ].join('\n');

  var keep = ['P', 'H1', 'H2', 'H3', 'H4', 'UL', 'OL', 'LI', 'BLOCKQUOTE', 'PRE', 'CODE', 'IMG', 'FIGURE',
              'FIGCAPTION', 'TABLE', 'THEAD', 'TBODY', 'TR', 'TD', 'TH', 'A', 'STRONG', 'EM', 'BR', 'HR',
              'DIV', 'SECTION', 'SPAN', 'SUP', 'SUB', 'VIDEO', 'SOURCE'];
  var out = doc.createElement('div');
  out.id = 'search-reader';
  var h1 = doc.createElement('h1');
  h1.textContent = headingText;
  out.appendChild(h1);

  function copy(node) {
    if (node.nodeType === 3) return doc.createTextNode(node.textContent);
    if (node.nodeType !== 1) return null;
    var tag = node.tagName;
    if (['SCRIPT', 'STYLE', 'NOSCRIPT', 'IFRAME', 'FORM', 'BUTTON', 'NAV', 'ASIDE', 'FOOTER', 'HEADER'].indexOf(tag) >= 0) return null;
    if (!keep.includes(tag)) {
      var frag = doc.createDocumentFragment();
      Array.prototype.forEach.call(node.childNodes, function (child) {
        var c = copy(child);
        if (c) frag.appendChild(c);
      });
      return frag;
    }
    var el = doc.createElement(tag.toLowerCase());
    if (tag === 'A' && node.href) el.setAttribute('href', node.href);
    if (tag === 'IMG') {
      var src = node.currentSrc || node.src;
      if (!src) return null;
      el.setAttribute('src', src);
      el.setAttribute('alt', node.alt || '');
      return el;
    }
    if (tag === 'DIV' || tag === 'SECTION') {
      var frag2 = doc.createDocumentFragment();
      Array.prototype.forEach.call(node.childNodes, function (child) {
        var c = copy(child);
        if (c) frag2.appendChild(c);
      });
      return frag2;
    }
    if (tag === 'CODE' || tag === 'PRE') el.textContent = node.textContent;
    else Array.prototype.forEach.call(node.childNodes, function (child) {
      var c = copy(child);
      if (c) el.appendChild(c);
    });
    return el;
  }

  var body = copy(best);
  if (body) out.appendChild(body);
  if ((out.innerText || '').length < 200) {
    window.__searchReaderOn = false;
    return;
  }

  doc.body.textContent = '';
  doc.head.appendChild(style);
  doc.body.appendChild(out);
  doc.body.style.overflow = 'auto';
  doc.title = headingText || title;
})();
