// Tests for data/selection.js: what the page tells Search as the right-click
// comes (GoToSelection.swift's SelectionRelay), run with node from make test.
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const assert = require('assert');

function load(env) {
  const listeners = {};
  const messages = [];
  const selection = env.selection || { text: '', rangeCount: 0 };
  const document = {
    activeElement: env.activeElement || null,
    addEventListener(type, fn) { (listeners[type] = listeners[type] || []).push(fn); },
    getSelection() {
      return {
        toString() { return selection.text; },
        get rangeCount() { return selection.rangeCount || 0; },
        getRangeAt() { return { intersectsNode(node) { return selection.intersects === node; } }; }
      };
    }
  };
  const sandbox = {
    window: {
      webkit: env.noHandler ? {} : {
        messageHandlers: { searchselection: { postMessage(obj) { messages.push(obj); } } }
      }
    },
    document,
    console
  };
  const source = fs.readFileSync(path.join(__dirname, '..', 'data', 'selection.js'), 'utf8');
  vm.runInNewContext(source, sandbox);
  assert.strictEqual(sandbox.window.__searchSelection, true, 'selection.js initializes');
  function contextmenu(target, trusted) {
    for (const fn of listeners.contextmenu || []) {
      fn({ isTrusted: trusted !== false, target: target || {} });
    }
  }
  return { contextmenu, messages, selection, sandbox };
}

// A selected address on the page is relayed as-is on a trusted right-click.
const plain = load({ selection: { text: 'example.com/docs', rangeCount: 1 } });
plain.contextmenu();
assert.strictEqual(plain.messages.length, 1, 'page selection relayed once');
assert.strictEqual(plain.messages[0].text, 'example.com/docs', 'page selection text');

// A page-dispatched contextmenu event is ignored.
plain.contextmenu({}, false);
assert.strictEqual(plain.messages.length, 1, 'untrusted contextmenu ignored');

// No page selection: empty text is relayed (no Go to item).
const none = load({ selection: { text: '', rangeCount: 0 } });
none.contextmenu();
assert.strictEqual(none.messages[0].text, '', 'empty selection relayed');

// A selection inside a text field is the field's own.
const field = load({
  activeElement: { tagName: 'TEXTAREA', selectionStart: 4, selectionEnd: 15, value: 'see example.com now' },
  selection: { text: 'elsewhere', rangeCount: 0 }
});
field.contextmenu();
assert.strictEqual(field.messages[0].text, 'example.com', 'textarea selection read first');

const input = load({
  activeElement: { tagName: 'INPUT', type: 'text', selectionStart: 0, selectionEnd: 11, value: 'example.org' },
  selection: { text: '', rangeCount: 0 }
});
input.contextmenu();
assert.strictEqual(input.messages[0].text, 'example.org', 'input selection used');

// A password field gives nothing, not even its value.
const secret = load({
  activeElement: { tagName: 'INPUT', type: 'password', selectionStart: 0, selectionEnd: 6, value: 'secret' },
  selection: { text: 'example.com', rangeCount: 1 }
});
secret.contextmenu();
assert.strictEqual(secret.messages[0].text, '', 'password field gives nothing');

// On a link, a selection left elsewhere on the page is no part of its menu
// (#2532); a selection on the link itself is.
const link = { closest(sel) { return sel === 'a[href]' ? link : null; } };
const elsewhere = load({
  selection: { text: 'example.com/docs', rangeCount: 1, intersects: null }
});
elsewhere.contextmenu(link);
assert.strictEqual(elsewhere.messages[0].text, '', 'selection elsewhere than the link cleared');

const onLink = load({
  selection: { text: 'example.com/docs', rangeCount: 1 }
});
onLink.selection.intersects = link;
onLink.contextmenu(link);
assert.strictEqual(onLink.messages[0].text, 'example.com/docs', 'selection on the link kept');

// A text field selection is not subjected to the link rule.
const fieldOnLink = load({
  activeElement: { tagName: 'INPUT', type: 'text', selectionStart: 0, selectionEnd: 11, value: 'example.org' },
  selection: { text: '', rangeCount: 0 }
});
fieldOnLink.contextmenu(link);
assert.strictEqual(fieldOnLink.messages[0].text, 'example.org', 'field selection on a link kept');

// A page selected whole (over 2048 characters) is no address.
const huge = load({ selection: { text: 'a'.repeat(2049), rangeCount: 1 } });
huge.contextmenu();
assert.strictEqual(huge.messages[0].text, '', 'overlong selection dropped');

// Without the message handler the script stays quiet.
const missing = load({ selection: { text: 'example.com', rangeCount: 1 }, noHandler: true });
missing.contextmenu();
assert.strictEqual(missing.messages.length, 0, 'no handler, no message');

console.log('test_selection_js: all passed');
