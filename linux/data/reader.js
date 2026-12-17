// Reader mode, injected with Ctrl+Shift+R: keeps the article and drops the
// rest of the page — navigation, sidebars, banners, cookie walls. Toggling it
// off reloads the page, as Search does with its reader.
//
// main.c prepends window.__searchReaderOptions with the typography and theme
// chosen in Settings › General ({fontSize, width, theme}); the same options
// can be applied live through window.__searchApplyReaderOptions(opts).
(function () {
  if (window.__searchReaderOn) return true;

  var defaults = { fontSize: 19, width: 680, theme: 'auto' };
  var given = window.__searchReaderOptions || {};
  function cleanOptions(o) {
    o = o || {};
    var size = parseInt(o.fontSize, 10);
    if (!(size >= 14 && size <= 28)) size = defaults.fontSize;
    var width = parseInt(o.width, 10);
    if (!(width >= 480 && width <= 1200)) width = defaults.width;
    var theme = o.theme;
    if (['auto', 'light', 'dark', 'sepia'].indexOf(theme) < 0) theme = defaults.theme;
    return { fontSize: size, width: width, theme: theme };
  }
  var options = cleanOptions(given);

  function readerCss(o) {
    var size = o.fontSize;
    var width = o.width;
    var palette;
    if (o.theme === 'dark') {
      palette = 'html, body { background: #1c1c1c !important; color: #ededed !important; }' +
        '#search-reader-source, #search-reader-source a { color: #a3a3a3 !important; }' +
        '#search-reader blockquote { border-left-color: #555555; }' +
        '#search-reader pre { background: rgba(255,255,255,.08); }';
    } else if (o.theme === 'sepia') {
      palette = 'html, body { background: #f4ecd8 !important; color: #3b2f1e !important; }' +
        '#search-reader-source, #search-reader-source a { color: #7a6848 !important; }' +
        '#search-reader blockquote { border-left-color: #b8a98a; }' +
        '#search-reader pre { background: rgba(92,70,38,.12); }';
    } else if (o.theme === 'light') {
      palette = 'html, body { background: #ffffff !important; color: #171717 !important; }' +
        '#search-reader-source, #search-reader-source a { color: #737373 !important; }';
    } else {
      palette = 'html, body { background: #ffffff !important; color: #171717 !important; }' +
        '#search-reader-source, #search-reader-source a { color: #737373 !important; }' +
        '@media (prefers-color-scheme: dark) {' +
        ' html, body { background: #1c1c1c !important; color: #ededed !important; }' +
        ' #search-reader-source, #search-reader-source a { color: #a3a3a3 !important; }' +
        ' #search-reader blockquote { border-left-color: #555555; }' +
        ' #search-reader pre { background: rgba(255,255,255,.08); }' +
        '}';
    }
    return [
      palette,
      'html, body { margin: 0 !important; padding: 0 !important; }',
      'body { font: ' + size + 'px/1.65 -apple-system, "Segoe UI", Cantarell, sans-serif !important; }',
      '#search-reader { max-width: ' + width + 'px; margin: 0 auto; padding: 56px 24px 96px; }',
      '#search-reader h1 { font-size: ' + Math.round(size * 1.8) + 'px; line-height: 1.2; margin: 0 0 12px; }',
      '#search-reader h2 { font-size: ' + Math.round(size * 1.32) + 'px; margin: 32px 0 12px; }',
      '#search-reader h3 { font-size: ' + Math.round(size * 1.11) + 'px; margin: 28px 0 10px; }',
      '#search-reader p, #search-reader li { margin: 0 0 18px; }',
      '#search-reader a { color: inherit; text-decoration: underline; }',
      '#search-reader-source { font-size: ' + Math.max(11, Math.round(size * 0.68)) + 'px; margin: 0 0 28px; }',
      '#search-reader-hero { display: block; max-width: 100%; height: auto; margin: 20px 0 8px; border-radius: 6px; }',
      '#search-reader img, #search-reader figure, #search-reader video { max-width: 100%; height: auto; margin: 20px 0; }',
      '#search-reader blockquote { margin: 20px 0; padding-left: 18px; border-left: 3px solid #8c8c8c; }',
      '#search-reader pre { overflow-x: auto; background: rgba(127,127,127,.15); padding: 12px; border-radius: 6px; }',
      '#search-reader table { max-width: 100%; border-collapse: collapse; }',
      '#search-reader * { max-width: 100% !important; }'
    ].join('\n');
  }

  function safeUrl(url, allowImageData) {
    if (!url) return null;
    var low = String(url).replace(/^\s+/, '').toLowerCase();
    if (low.indexOf('http://') === 0 || low.indexOf('https://') === 0 ||
        low.indexOf('mailto:') === 0 || low.indexOf('#') === 0) return url;
    if (allowImageData && low.indexOf('data:image/') === 0) return url;
    return null;
  }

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
  if (!best) return false;

  // A likely title image: og:image (or twitter:image) when the page names one,
  // otherwise a wide image near the top of the article. Images inside the
  // copied article are kept either way.
  var heroSrc = null;
  var meta = doc.querySelector('meta[property="og:image"], meta[name="og:image"], meta[name="twitter:image"]');
  if (meta && meta.content) heroSrc = safeUrl(meta.content, true);
  if (!heroSrc) {
    var firstImg = best.querySelector('img');
    if (firstImg) heroSrc = safeUrl(firstImg.currentSrc || firstImg.src, true);
  }

  var title = doc.title || '';
  var heading = best.querySelector('h1') || doc.querySelector('h1');
  var headingText = heading ? heading.innerText.trim() : title;
  var originalUrl = location.href;

  var style = doc.createElement('style');
  style.id = 'search-reader-style';
  style.textContent = readerCss(options);

  var keep = ['P', 'H1', 'H2', 'H3', 'H4', 'UL', 'OL', 'LI', 'BLOCKQUOTE', 'PRE', 'CODE', 'IMG', 'FIGURE',
              'FIGCAPTION', 'TABLE', 'THEAD', 'TBODY', 'TR', 'TD', 'TH', 'A', 'STRONG', 'EM', 'BR', 'HR',
              'DIV', 'SECTION', 'SPAN', 'SUP', 'SUB', 'VIDEO', 'SOURCE'];
  var drop = ['SCRIPT', 'STYLE', 'NOSCRIPT', 'IFRAME', 'FORM', 'BUTTON', 'INPUT', 'SELECT', 'TEXTAREA',
              'NAV', 'ASIDE', 'FOOTER', 'HEADER', 'SVG', 'CANVAS', 'OBJECT', 'EMBED'];
  var out = doc.createElement('div');
  out.id = 'search-reader';
  var h1 = doc.createElement('h1');
  h1.textContent = headingText;
  out.appendChild(h1);

  if (heroSrc) {
    var hero = doc.createElement('img');
    hero.id = 'search-reader-hero';
    hero.setAttribute('src', heroSrc);
    hero.setAttribute('alt', headingText || '');
    out.appendChild(hero);
  }

  var source = doc.createElement('p');
  source.id = 'search-reader-source';
  source.appendChild(doc.createTextNode('From '));
  var sourceLink = doc.createElement('a');
  var safePage = safeUrl(originalUrl);
  if (safePage) sourceLink.setAttribute('href', safePage); else sourceLink.setAttribute('href', '#');
  sourceLink.textContent = location.hostname || location.host || originalUrl;
  source.appendChild(sourceLink);
  out.appendChild(source);

  function copy(node, isRoot) {
    if (node.nodeType === 3) return doc.createTextNode(node.textContent);
    if (node.nodeType !== 1) return null;
    var tag = node.tagName;
    if (drop.indexOf(tag) >= 0) return null;
    if (tag === 'H1' && node === heading) return null;
    if (!keep.includes(tag)) {
      var frag = doc.createDocumentFragment();
      Array.prototype.forEach.call(node.childNodes, function (child) {
        var c = copy(child, false);
        if (c) frag.appendChild(c);
      });
      return frag;
    }
    var el = doc.createElement(tag.toLowerCase());
    if (tag === 'A') {
      var href = safeUrl(node.href || node.getAttribute('href'));
      if (href) el.setAttribute('href', href);
      el.setAttribute('rel', 'noopener noreferrer');
    }
    if (tag === 'IMG') {
      var src = safeUrl(node.currentSrc || node.src, true);
      if (!src) return null;
      if (!isRoot && heroSrc && src === heroSrc) return null;
      el.setAttribute('src', src);
      el.setAttribute('alt', node.alt || '');
      el.setAttribute('loading', 'lazy');
      return el;
    }
    if (tag === 'VIDEO' || tag === 'SOURCE') {
      var media = safeUrl(node.currentSrc || node.src, false);
      if (!media) return null;
      el.setAttribute('src', media);
      return el;
    }
    if (tag === 'DIV' || tag === 'SECTION') {
      var frag2 = doc.createDocumentFragment();
      Array.prototype.forEach.call(node.childNodes, function (child) {
        var c = copy(child, false);
        if (c) frag2.appendChild(c);
      });
      return frag2;
    }
    if (tag === 'CODE' || tag === 'PRE') el.textContent = node.textContent;
    else Array.prototype.forEach.call(node.childNodes, function (child) {
      var c = copy(child, false);
      if (c) el.appendChild(c);
    });
    return el;
  }

  var body = copy(best, true);
  if (body) out.appendChild(body);
  if ((out.innerText || '').length < 200) return false;

  doc.body.textContent = '';
  doc.head.appendChild(style);
  doc.body.appendChild(out);
  doc.body.style.overflow = 'auto';
  doc.title = headingText || title;
  window.__searchReaderOn = true;
  window.__searchApplyReaderOptions = function (next) {
    if (!window.__searchReaderOn) return false;
    options = cleanOptions(next);
    var el = document.getElementById('search-reader-style');
    if (el) el.textContent = readerCss(options);
    return true;
  };
  return true;
})();
