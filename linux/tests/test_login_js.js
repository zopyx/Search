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
const messages = [];
const consoleCalls = [];
const document = {
  addEventListener(type, fn) { (listeners[type] = listeners[type] || []).push(fn); },
  querySelectorAll(sel) {
    if (sel === 'input[type=password]') return [password, weak, newpw];
    return [];
  },
  querySelector() { return null; }
};

const sandbox = {
  window: {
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
const focusMsg = messages[messages.length - 1];
assert.strictEqual(focusMsg.type, 'focus');
assert.ok(!('password' in focusMsg), 'focus message carries no password');
assert.strictEqual(consoleCalls.length, 0, 'no console output from login.js');

// Empty submit does not post; a filled submit posts once without logging.
password.value = '';
const before = messages.length;
for (const fn of listeners.submit || []) fn({ target: form });
assert.strictEqual(messages.length, before, 'empty password submit ignored');
password.value = 's3cret';
for (const fn of listeners.submit || []) fn({ target: form });
assert.strictEqual(messages.length, before + 1, 'filled submit posts');
assert.strictEqual(consoleCalls.length, 0, 'still no console output');

console.log('login js hardening: all passed');
