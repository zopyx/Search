// AutoScroll: smoothly scrolls the page down until toggled off, the end is
// reached, or the page unloads. The menu toggles it through set(); a
// middle-click on the page (not on a link) toggles it and reports the new
// state back to the host through the searchautoscroll message handler.
(function () {
  if (window.__searchAutoScroll) return;
  var on = false;
  var raf = 0;
  var speed = 2.5;
  var reported = false;

  function post() {
    try {
      if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.searchautoscroll) {
        window.webkit.messageHandlers.searchautoscroll.postMessage(on ? 'on' : 'off');
      }
    } catch (e) {}
  }

  function stop() {
    on = false;
    if (raf) {
      cancelAnimationFrame(raf);
      raf = 0;
    }
  }

  function step() {
    raf = 0;
    if (!on) return;
    var before = window.scrollY || window.pageYOffset || 0;
    var max = Math.max(0, (document.documentElement.scrollHeight || 0) -
                          (window.innerHeight || 0));
    if (before >= max - 0.5) {
      stop();
      post();
      return;
    }
    window.scrollBy(0, speed);
    if ((window.scrollY || window.pageYOffset || 0) <= before) {
      stop();
      post();
      return;
    }
    raf = requestAnimationFrame(step);
  }

  function set(value) {
    value = !!value;
    if (on === value) return;
    if (value) {
      on = true;
      if (!raf) raf = requestAnimationFrame(step);
    } else {
      stop();
    }
  }

  document.addEventListener('mousedown', function (e) {
    if (e.button !== 1) return;
    var el = e.target;
    while (el && el.nodeType === 1) {
      if (el.tagName === 'A') return; // keep middle-click "open in new tab"
      el = el.parentElement;
    }
    e.preventDefault();
    reported = true;
    set(!on);
    post();
  }, true);

  window.__searchAutoScroll = {
    set: set,
    toggle: function () { set(!on); },
    isOn: function () { return on; }
  };
})();
