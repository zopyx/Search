// Login forms, for saved passwords: tells Search when a password field is
// focused or a form with a password is submitted, and fills a form when the
// person picks a saved account. Never fills anything on its own.
(function () {
  if (window.__searchLoginInit) return;
  window.__searchLoginInit = true;

  var lastPassword = null;
  var lastUsername = null;

  function post(obj) {
    try {
      if (window.webkit && window.webkit.messageHandlers && window.webkit.messageHandlers.searchlogin) {
        window.webkit.messageHandlers.searchlogin.postMessage(obj);
      }
    } catch (e) {}
  }

  function visible(el) {
    if (!el) return false;
    var r = el.getBoundingClientRect();
    return r.width > 0 && r.height > 0;
  }

  function usernameFor(pass) {
    var form = pass.form || pass.closest('form') || document;
    var sels = [
      'input[autocomplete="username"]',
      'input[type=email]',
      'input[name*=user i]',
      'input[id*=user i]',
      'input[name*=email i]',
      'input[type=text]',
      'input:not([type])'
    ];
    for (var i = 0; i < sels.length; i++) {
      var c = form.querySelector(sels[i]);
      if (c && c !== pass && visible(c) && c.type !== 'password' && c.type !== 'hidden') return c;
    }
    var inputs = document.querySelectorAll('input');
    var prev = null;
    for (var j = 0; j < inputs.length; j++) {
      if (inputs[j] === pass) return prev;
      if (inputs[j].type !== 'password' && inputs[j].type !== 'hidden' && visible(inputs[j])) prev = inputs[j];
    }
    return null;
  }

  function onFocus(e) {
    var t = e.target;
    if (!t || !t.tagName || t.tagName !== 'INPUT') return;
    var pass = t.type === 'password' ? t : null;
    if (!pass) {
      var form = t.form || t.closest('form') || document;
      var p = form.querySelector('input[type=password]');
      if (!p || !visible(p)) return;
      pass = p;
    }
    lastPassword = pass;
    lastUsername = usernameFor(pass);
    post({ type: 'focus', username: t.type === 'password' && lastUsername ? lastUsername.value : (t.value || '') });
  }

  function onSubmit(e) {
    var form = e.target;
    if (!form || form.tagName !== 'FORM') return;
    var pass = form.querySelector('input[type=password]');
    if (!pass || !pass.value) return;
    var user = usernameFor(pass);
    lastPassword = pass;
    lastUsername = user;
    post({ type: 'submit', username: user ? user.value : '', password: pass.value });
  }

  document.addEventListener('focusin', onFocus, true);
  document.addEventListener('click', onFocus, true);
  document.addEventListener('submit', onSubmit, true);

  window.__searchFill = function (user, pass) {
    if (!lastPassword) {
      var p = document.querySelector('input[type=password]');
      if (p) {
        lastPassword = p;
        lastUsername = usernameFor(p);
      }
    }
    if (!lastPassword) return false;
    function setVal(el, v) {
      if (!el) return;
      el.focus();
      el.value = v;
      el.dispatchEvent(new Event('input', { bubbles: true }));
      el.dispatchEvent(new Event('change', { bubbles: true }));
    }
    if (lastUsername) setVal(lastUsername, user || '');
    setVal(lastPassword, pass || '');
    return true;
  };
})();
