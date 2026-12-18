// Peek trigger tests for data/peek.js, run with node from make test.
// Verifies the primary modified click plus the additional Alt+Shift-click and
// Alt+Ctrl-click combinations, and that disabled combinations leave clicks
// with their default behaviour.
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const assert = require('assert');

const source = fs.readFileSync(path.join(__dirname, '..', 'data', 'peek.js'), 'utf8');

const LINK = { nodeType: 1, tagName: 'A', href: 'https://example.test/target', parentElement: null };

function load(config) {
  const listeners = {};
  const messages = [];
  const document = {
    addEventListener(type, fn) { (listeners[type] = listeners[type] || []).push(fn); },
    createElement() { return { setAttribute() {}, style: {}, textContent: '' }; },
    body: { appendChild() {} },
    documentElement: { appendChild() {} }
  };
  const window = Object.assign({
    webkit: { messageHandlers: { searchpeek: { postMessage(v) { messages.push(v); } } } },
    addEventListener() {},
    innerWidth: 1000,
    innerHeight: 800
  }, config);
  vm.runInNewContext(source, { window, document, console });
  return { window, listeners, messages };
}

function fire(listeners, type, event) {
  (listeners[type] || []).forEach((fn) => fn(event));
}

function mouseEvent(mods, button) {
  return {
    button: button || 0,
    shiftKey: !!mods.shift,
    altKey: !!mods.alt,
    ctrlKey: !!mods.ctrl,
    metaKey: !!mods.meta,
    target: LINK,
    defaultPrevented: false,
    propagationStopped: false,
    preventDefault() { this.defaultPrevented = true; },
    stopPropagation() { this.propagationStopped = true; }
  };
}

function leftClick(ctx, mods) {
  const ev = mouseEvent(mods, 0);
  fire(ctx.listeners, 'click', ev);
  return ev;
}

// Everything off: the script does nothing at all.
{
  const ctx = load({ __searchPeekModifier: 'none', __searchPeekClick: 'off' });
  assert.strictEqual(ctx.window.__searchPeek, undefined, 'off installs nothing');
}

// Alt+Shift-click enabled alone, primary click off.
{
  const ctx = load({
    __searchPeekModifier: 'none', __searchPeekClick: 'off',
    __searchPeekAltShift: true, __searchPeekAltCtrl: false
  });
  let ev = leftClick(ctx, { alt: true, shift: true });
  assert.strictEqual(ev.defaultPrevented, true, 'Alt+Shift-click peeks when enabled');
  assert.deepStrictEqual(ctx.messages, [LINK.href], 'Alt+Shift-click reports the link');

  for (const mods of [{ alt: true }, { shift: true }, { ctrl: true }, {}]) {
    const other = leftClick(ctx, mods);
    assert.strictEqual(other.defaultPrevented, false, `no peek for ${JSON.stringify(mods)}`);
  }
  assert.strictEqual(ctx.messages.length, 1, 'disabled combinations do not report');
}

// Alt+Ctrl-click (Option+Command) enabled alone.
{
  const ctx = load({
    __searchPeekModifier: 'none', __searchPeekClick: 'off',
    __searchPeekAltShift: false, __searchPeekAltCtrl: true
  });
  let ev = leftClick(ctx, { alt: true, ctrl: true });
  assert.strictEqual(ev.defaultPrevented, true, 'Alt+Ctrl-click peeks when enabled');
  assert.deepStrictEqual(ctx.messages, [LINK.href], 'Alt+Ctrl-click reports the link');

  // Ctrl-click and Alt-click keep their default behaviour while disabled.
  for (const mods of [{ ctrl: true }, { alt: true }, { alt: true, shift: true }, {}]) {
    const other = leftClick(ctx, mods);
    assert.strictEqual(other.defaultPrevented, false, `no peek for ${JSON.stringify(mods)}`);
  }
}

// Both additional combinations enabled together.
{
  const ctx = load({
    __searchPeekModifier: 'none', __searchPeekClick: 'off',
    __searchPeekAltShift: true, __searchPeekAltCtrl: true
  });
  assert.strictEqual(leftClick(ctx, { alt: true, shift: true }).defaultPrevented, true);
  assert.strictEqual(leftClick(ctx, { alt: true, ctrl: true }).defaultPrevented, true);
  assert.strictEqual(leftClick(ctx, { alt: true, shift: true, meta: true }).defaultPrevented, false,
                     'extra modifiers do not peek');
  assert.strictEqual(ctx.messages.length, 2, 'both combinations report');
}

// Existing Alt-click stays exact and unaffected when Alt+Shift is off.
{
  const ctx = load({
    __searchPeekModifier: 'none', __searchPeekClick: 'alt',
    __searchPeekAltShift: false, __searchPeekAltCtrl: false
  });
  assert.strictEqual(leftClick(ctx, { alt: true }).defaultPrevented, true, 'Alt-click still peeks');
  assert.strictEqual(leftClick(ctx, { alt: true, shift: true }).defaultPrevented, false,
                     'Alt+Shift-click is not Alt-click');
  assert.strictEqual(ctx.messages.length, 1);
}

// Existing Shift-click and Ctrl-click stay exact when combos are off.
{
  const shift = load({
    __searchPeekModifier: 'none', __searchPeekClick: 'shift',
    __searchPeekAltShift: false, __searchPeekAltCtrl: false
  });
  assert.strictEqual(leftClick(shift, { shift: true }).defaultPrevented, true, 'Shift-click peeks');
  assert.strictEqual(leftClick(shift, { alt: true, shift: true }).defaultPrevented, false,
                     'Alt+Shift-click is not Shift-click');
  assert.strictEqual(leftClick(shift, { ctrl: true, shift: true }).defaultPrevented, false,
                     'Ctrl+Shift-click is not Shift-click');

  const ctrl = load({
    __searchPeekModifier: 'none', __searchPeekClick: 'ctrl',
    __searchPeekAltShift: false, __searchPeekAltCtrl: false
  });
  assert.strictEqual(leftClick(ctrl, { ctrl: true }).defaultPrevented, true, 'Ctrl-click peeks');
  assert.strictEqual(leftClick(ctrl, { alt: true, ctrl: true }).defaultPrevented, false,
                     'Alt+Ctrl-click is not Ctrl-click');
}

// Plain clicks never peek, and middle-click only when selected.
{
  const ctx = load({
    __searchPeekModifier: 'none', __searchPeekClick: 'shift',
    __searchPeekAltShift: true, __searchPeekAltCtrl: true
  });
  assert.strictEqual(leftClick(ctx, {}).defaultPrevented, false, 'plain click is untouched');

  const middle = load({
    __searchPeekModifier: 'none', __searchPeekClick: 'middle',
    __searchPeekAltShift: true, __searchPeekAltCtrl: false
  });
  const aux = mouseEvent({}, 1);
  fire(middle.listeners, 'auxclick', aux);
  assert.strictEqual(aux.defaultPrevented, true, 'middle-click peeks when selected');
  assert.deepStrictEqual(middle.messages, [LINK.href]);

  const down = mouseEvent({}, 1);
  fire(middle.listeners, 'mousedown', down);
  assert.strictEqual(down.defaultPrevented, true, 'middle mousedown on a link is suppressed');

  // The additional left-click combos still work while Middle-click is chosen.
  assert.strictEqual(leftClick(middle, { alt: true, shift: true }).defaultPrevented, true,
                     'Alt+Shift-click peeks alongside Middle-click');

  const noMiddle = load({
    __searchPeekModifier: 'none', __searchPeekClick: 'off',
    __searchPeekAltShift: false, __searchPeekAltCtrl: false
  });
  const plainMiddle = mouseEvent({}, 1);
  (noMiddle.listeners.auxclick || []).forEach((fn) => fn(plainMiddle));
  assert.strictEqual(plainMiddle.defaultPrevented, false, 'no middle-click handler when off');
}

console.log('peek.js: all passed');
