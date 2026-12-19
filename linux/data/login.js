// Login forms, for saved passwords: tells Search when a password field is
// focused or a form with a password is submitted, and fills a form when the
// person picks a saved account. Also reports focused one-time-code fields so
// Search can offer a code from the clipboard; nothing is filled on its own.
(function () {
  if (window.__searchLoginInit) return;
  window.__searchLoginInit = true;

  var lastPassword = null;
  var lastUsername = null;
  var lastOtpField = null;
  var secureActive = false;

  // Password field focused/unfocused: asks Search to hold its secure-input
  // state (OS-level keyboard grab on X11, compositor isolation on Wayland)
  // while the secret is being typed. Never carries a value.
  function postSecure(active) {
    if (secureActive === active) return;
    secureActive = active;
    post({ type: 'secure', active: active });
  }

  function isPasswordInput(el) {
    return !!(el && el.tagName === 'INPUT' && el.type === 'password');
  }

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

  // Password fields never carry "autocomplete=on"/weak hints or spellcheck,
  // and their form is marked autocomplete=off so the page cannot ask the
  // engine to remember or spell-correct secrets. Never logs field values.
  function hardenPasswordField(el) {
    if (!el || !el.tagName || el.tagName !== 'INPUT' || el.type !== 'password') return;
    var ac = (el.getAttribute('autocomplete') || '').toLowerCase();
    if (!ac || ac === 'on') {
      el.setAttribute('autocomplete', 'current-password');
    }
    el.setAttribute('autocapitalize', 'off');
    el.setAttribute('autocorrect', 'off');
    el.setAttribute('spellcheck', 'false');
    var form = el.form || (el.closest ? el.closest('form') : null);
    if (form && !form.getAttribute('autocomplete')) form.setAttribute('autocomplete', 'off');
  }

  function hardenPasswordFields(root) {
    try {
      var scope = root || document;
      if (!scope.querySelectorAll) return;
      var inputs = scope.querySelectorAll('input[type=password]');
      for (var i = 0; i < inputs.length; i++) hardenPasswordField(inputs[i]);
    } catch (e) {}
  }

  try {
    hardenPasswordFields(document);
    if (document.addEventListener) {
      document.addEventListener('DOMContentLoaded', function () { hardenPasswordFields(document); });
    }
  } catch (e) {}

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

  function isOtpField(el) {
    if (!el || !el.tagName || el.tagName !== 'INPUT') return false;
    if (el.type === 'password' || el.type === 'hidden' || !visible(el)) return false;
    var ac = (el.getAttribute('autocomplete') || '').toLowerCase();
    if (/(^|\s)one-time-code(\s|$)/.test(ac)) return true;
    var hay = [
      el.getAttribute('name') || '',
      el.getAttribute('id') || '',
      el.getAttribute('placeholder') || '',
      el.getAttribute('aria-label') || '',
      el.getAttribute('autocomplete') || ''
    ].join(' ').toLowerCase();
    if (!/(otp|one[-_ ]?time|totp|2fa|mfa|verification|verifizier|passcode|auth code|security code|sms code|sicherheitscode|best\u00e4tigungscode|einmalcode|einmalpasswort|\btan\b|\bcode\b)/.test(hay)) {
      return false;
    }
    var inputmode = (el.getAttribute('inputmode') || '').toLowerCase();
    var numeric = inputmode === 'numeric' || inputmode === 'tel' || el.type === 'tel' ||
                  el.type === 'number' || (el.getAttribute('pattern') || '').indexOf('[0-9]') !== -1;
    var ml = parseInt(el.getAttribute('maxlength') || '0', 10);
    return numeric || (ml >= 4 && ml <= 8);
  }

  function onFocus(e) {
    var t = e.target;
    if (!t || !t.tagName || t.tagName !== 'INPUT') return;
    if (isOtpField(t)) {
      lastOtpField = t;
      post({ type: 'otp' });
      return;
    }
    var pass = t.type === 'password' ? t : null;
    if (pass) hardenPasswordField(pass);
    if (isPasswordInput(t)) postSecure(true);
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
    hardenPasswordField(pass);
    var user = usernameFor(pass);
    lastPassword = pass;
    lastUsername = user;
    post({ type: 'submit', username: user ? user.value : '', password: pass.value });
  }

  function onFocusOut(e) {
    var t = e.target;
    if (isPasswordInput(t)) postSecure(false);
  }

  function onVisibilityChange() {
    if (document.hidden) postSecure(false);
  }

  document.addEventListener('focusin', onFocus, true);
  document.addEventListener('focusout', onFocusOut, true);
  document.addEventListener('click', onFocus, true);
  document.addEventListener('submit', onSubmit, true);
  document.addEventListener('visibilitychange', onVisibilityChange);
  if (window.addEventListener) {
    window.addEventListener('blur', function () { postSecure(false); });
    window.addEventListener('pagehide', function () { postSecure(false); });
    window.addEventListener('focus', function () {
      try {
        postSecure(isPasswordInput(document.activeElement));
      } catch (e) {}
    });
  }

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

  window.__searchFillOtp = function (code) {
    var el = lastOtpField;
    if (!el || !el.isConnected) {
      var sels = [
        'input[autocomplete="one-time-code"]',
        'input[name*=otp i]',
        'input[id*=otp i]',
        'input[name*=code i]',
        'input[name*=verification i]'
      ];
      for (var i = 0; i < sels.length; i++) {
        var c = document.querySelector(sels[i]);
        if (c && isOtpField(c)) {
          el = c;
          break;
        }
      }
    }
    if (!el) return false;
    lastOtpField = el;
    el.focus();
    el.value = String(code || '');
    el.dispatchEvent(new Event('input', { bubbles: true }));
    el.dispatchEvent(new Event('change', { bubbles: true }));
    return true;
  };
})();
