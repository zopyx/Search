// Password-field hardening tests for data/login.js, run with node from make test.
// A tiny DOM stub is enough for the initial scan, focus handling and asserting
// that no field value is ever logged to the console.
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const assert = require('assert');

function makeElement(tag, attrs) {
  const attributes = Object.assign({}, attrs || {});
  return {
    tagName: tag.toUpperCase(),
    type: attributes.type || '',
    value: attributes.value || '',
    attrs: attributes,
    form: null,
    getAttribute(name) {
      return Object.prototype.hasOwnProperty.call(this.attrs, name) ? this.attrs[name] : null;
    },
    setAttribute(name, value) {
      this.attrs[name] = String(value);
      if (name === 'type') this.type = String(value);
    },
    closest(sel) {
      return sel === 'form' ? this.form : null;
    },
    getBoundingClientRect() {
      return { width: 120, height: 24 };
    }
  };
}

const form = makeElement('form');
form.querySelector = function (sel) {
  if (sel === 'input[type=password]') return password;
  if (sel === 'input[type=email]') return username;
  return null;
};
const password = makeElement('input', { type: 'password', value: 's3cret' });
const weak = makeElement('input', { type: 'password', autocomplete: 'on' });
const newpw = makeElement('input', { type: 'password', autocomplete: 'new-password' });
const username = makeElement('input', { type: 'email', value: 'user@example.test' });
password.form = form;
username.form = form;

const listeners = {};
const windowListeners = {};
const messages = [];
const consoleCalls = [];
const document = {
  hidden: false,
  activeElement: null,
  addEventListener(type, fn) { (listeners[type] = listeners[type] || []).push(fn); },
  querySelectorAll(sel) {
    if (sel === 'input[type=password]') return [password, weak, newpw];
    return [];
  },
  querySelector() { return null; }
};

const sandbox = {
  window: {
    addEventListener(type, fn) { (windowListeners[type] = windowListeners[type] || []).push(fn); },
    webkit: {
      messageHandlers: {
        searchlogin: {
          postMessage(obj) { messages.push(obj); }
        }
      }
    }
  },
  document,
  Event: function Event() {},
  console: {
    log() { consoleCalls.push('log'); },
    info() { consoleCalls.push('info'); },
    warn() { consoleCalls.push('warn'); },
    error() { consoleCalls.push('error'); }
  }
};

const source = fs.readFileSync(path.join(__dirname, '..', 'data', 'login.js'), 'utf8');
vm.runInNewContext(source, sandbox);
assert.strictEqual(sandbox.window.__searchLoginInit, true, 'login.js initializes');

// Initial scan: missing/weak autocomplete becomes current-password, existing
// new-password is preserved, spellcheck/autocorrect off and form autocomplete off.
assert.strictEqual(password.getAttribute('autocomplete'), 'current-password');
assert.strictEqual(weak.getAttribute('autocomplete'), 'current-password');
assert.strictEqual(newpw.getAttribute('autocomplete'), 'new-password');
assert.strictEqual(password.getAttribute('spellcheck'), 'false');
assert.strictEqual(password.getAttribute('autocapitalize'), 'off');
assert.strictEqual(password.getAttribute('autocorrect'), 'off');
assert.strictEqual(form.getAttribute('autocomplete'), 'off');

// Focus on the password field hardens it again and reports only the username,
// never the password, and writes nothing to the console.
weak.setAttribute('autocomplete', 'on');
assert.ok((listeners.focusin || []).length >= 1, 'focus listener registered');
for (const fn of listeners.focusin) fn({ target: weak });
assert.strictEqual(weak.getAttribute('autocomplete'), 'current-password');
assert.ok(messages.length >= 1, 'focus message posted');
const focusMsg = messages.find((m) => m.type === 'focus');
assert.ok(focusMsg, 'focus message posted');
assert.strictEqual(focusMsg.type, 'focus');
assert.ok(!('password' in focusMsg), 'focus message carries no password');
assert.strictEqual(consoleCalls.length, 0, 'no console output from login.js');

// Secure input: focusing a password field reports {type:'secure', active:true}
// without a value; leaving it (focusout) reports active:false; ordinary text
// fields never toggle secure input.
const secureMessages = () => messages.filter((m) => m.type === 'secure');
assert.strictEqual(secureMessages().length, 1, 'password focus posts secure active');
assert.strictEqual(secureMessages()[0].active, true, 'secure active flag');
assert.ok(!('password' in secureMessages()[0]), 'secure message carries no value');
for (const fn of listeners.focusin) fn({ target: weak });
assert.strictEqual(secureMessages().length, 1, 'repeat focus does not re-post secure');
for (const fn of listeners.focusout || []) fn({ target: weak });
assert.strictEqual(secureMessages().length, 2, 'password blur posts secure inactive');
assert.strictEqual(secureMessages()[1].active, false, 'secure inactive flag');
const plainBeforeSecure = secureMessages().length;
for (const fn of listeners.focusin) fn({ target: username });
for (const fn of listeners.focusout || []) fn({ target: username });
assert.strictEqual(secureMessages().length, plainBeforeSecure, 'plain fields never toggle secure');
// Focusing the password again, then hiding the page / blurring the window
// releases secure input too.
for (const fn of listeners.focusin) fn({ target: password });
assert.strictEqual(secureMessages()[secureMessages().length - 1].active, true, 'password focus again');
document.hidden = true;
for (const fn of listeners.visibilitychange || []) fn({});
assert.strictEqual(secureMessages()[secureMessages().length - 1].active, false, 'hidden page releases');
document.hidden = false;
for (const fn of windowListeners.blur || []) fn({});
document.activeElement = password;
for (const fn of windowListeners.focus || []) fn({});
assert.strictEqual(secureMessages()[secureMessages().length - 1].active, true, 'window focus restores');
for (const fn of listeners.focusout || []) fn({ target: password });
assert.strictEqual(secureMessages()[secureMessages().length - 1].active, false, 'blur releases');
assert.strictEqual(consoleCalls.length, 0, 'still no console output from login.js');

// Empty submit does not post; a filled submit posts once without logging.
password.value = '';
const before = messages.length;
for (const fn of listeners.submit || []) fn({ target: form });
assert.strictEqual(messages.length, before, 'empty password submit ignored');
password.value = 's3cret';
for (const fn of listeners.submit || []) fn({ target: form });
assert.strictEqual(messages.length, before + 1, 'filled submit posts');
assert.strictEqual(consoleCalls.length, 0, 'still no console output');

// German one-time-code fields are reported too (code hints with maxlength 6
// or numeric input), while ordinary fields stay untouched.
function focusIn(target) {
  for (const fn of listeners.focusin || []) fn({ target });
}
const germanOtp = makeElement('input', { type: 'text', maxlength: '6', name: 'bestätigungscode' });
let beforeOtp = messages.length;
focusIn(germanOtp);
assert.strictEqual(messages.length, beforeOtp + 1, 'German confirmation-code field reports focus');
assert.strictEqual(messages[messages.length - 1].type, 'otp');
const tanField = makeElement('input', { type: 'text', maxlength: '6', name: 'tan' });
beforeOtp = messages.length;
focusIn(tanField);
assert.strictEqual(messages.length, beforeOtp + 1, 'TAN field reports focus');
assert.strictEqual(messages[messages.length - 1].type, 'otp');
const plainField = makeElement('input', { type: 'text', maxlength: '6', name: 'straßenname' });
beforeOtp = messages.length;
focusIn(plainField);
assert.strictEqual(messages.length, beforeOtp, 'plain text field posts nothing');
assert.strictEqual(consoleCalls.length, 0, 'still no console output from login.js');

console.log('login js hardening: all passed');
