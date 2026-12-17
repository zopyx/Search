// Scroll position per tab: reports window.scrollX/scrollY to the host in
// "x,y" messages so switching tabs can put the page back where it was.
(function () {
  if (window.__searchScroll) return;
  var timer = 0;

  function post() {
    timer = 0;
    try {
      if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.searchscroll) {
        window.webkit.messageHandlers.searchscroll.postMessage(
          Math.round(window.scrollX || window.pageXOffset || 0) + ',' +
          Math.round(window.scrollY || window.pageYOffset || 0));
      }
    } catch (e) {}
  }

  function schedule() {
    if (timer) return;
    timer = setTimeout(post, 50);
  }

  // Mark the root while the page is being scrolled so the overlay
  // scrollbar thumb fades back out shortly after scrolling stops.
  var scrollMark = 0;
  function markScrolling() {
    var root = document.documentElement;
    if (!root) return;
    root.classList.add('search-scrolling');
    if (scrollMark) clearTimeout(scrollMark);
    scrollMark = setTimeout(function () {
      scrollMark = 0;
      root.classList.remove('search-scrolling');
    }, 900);
  }

  window.addEventListener('scroll', schedule, { passive: true });
  window.addEventListener('scroll', markScrolling, { passive: true });
  window.addEventListener('resize', schedule);
  window.addEventListener('pagehide', post);

  window.__searchScroll = {
    restore: function (x, y) {
      window.scrollTo(Math.max(0, x || 0), Math.max(0, y || 0));
    },
    current: function () {
      return Math.round(window.scrollX || window.pageXOffset || 0) + ',' +
             Math.round(window.scrollY || window.pageYOffset || 0);
    }
  };
})();
