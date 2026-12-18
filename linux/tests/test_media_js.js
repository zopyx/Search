// Tests for data/media.js: "What's playing" state reporting and the cached
// media scan (the cache is only rebuilt after a MutationObserver saw media
// added or removed), run with node from make test.
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const assert = require('assert');

const source = fs.readFileSync(path.join(__dirname, '..', 'data', 'media.js'), 'utf8');

const posted = [];
let elements = [];
let scans = 0;
const intervals = [];
const timeouts = [];
const docListeners = {};
const winListeners = {};
let observerCallback = null;
let observerTarget = null;
let observerOptions = null;

function makeEl(tag, opts) {
  opts = opts || {};
  const listeners = {};
  return {
    nodeType: 1,
    tagName: tag.toUpperCase(),
    paused: opts.paused !== undefined ? opts.paused : false,
    ended: false,
    muted: !!opts.muted,
    src: opts.src !== undefined ? opts.src : 'file:///media/a.mp4',
    currentSrc: opts.src !== undefined ? opts.src : 'file:///media/a.mp4',
    _attrs: opts.attrs || {},
    listeners,
    getAttribute(name) { return name in this._attrs ? this._attrs[name] : null; },
    addEventListener(ev, fn) { (listeners[ev] = listeners[ev] || []).push(fn); },
    querySelector() { return null; },
    contains() { return false; },
  };
}

const documentElement = { nodeType: 1, tagName: 'HTML' };
const sandbox = {
  console,
  JSON,
  setTimeout(fn) { timeouts.push(fn); return timeouts.length; },
  setInterval(fn, ms) { intervals.push({ fn, ms }); return intervals.length; },
  MutationObserver: function (cb) {
    observerCallback = cb;
    this.observe = (target, options) => { observerTarget = target; observerOptions = options; };
  },
  location: { hostname: 'example.test' },
  navigator: {},
  window: {
    webkit: { messageHandlers: { searchmedia: { postMessage: (m) => posted.push(m) } } },
    addEventListener(ev, fn) { winListeners[ev] = fn; },
  },
  document: {
    title: 'Page Title',
    documentElement,
    addEventListener(ev, fn) { docListeners[ev] = fn; },
    querySelectorAll(sel) {
      if (sel === 'audio,video') { scans++; return elements; }
      return [];
    },
  },
};
sandbox.window.document = sandbox.document;
vm.runInNewContext(source, sandbox);

const media = sandbox.window.__searchMedia;
assert(media && typeof media.tick === 'function', 'media.js exports tick');

// ── wiring ──────────────────────────────────────────────────────────────────
assert(observerTarget === documentElement, 'observes documentElement');
assert.strictEqual(observerOptions.childList, true);
assert.strictEqual(observerOptions.subtree, true);
assert(intervals.some((i) => i.ms === 1000), 'one-second tick registered');
assert(typeof docListeners['DOMContentLoaded'] === 'function', 'DOMContentLoaded tick');
assert(typeof winListeners['load'] === 'function', 'load tick');

// ── static page: one scan, then cached ──────────────────────────────────────
media.tick(true);
assert.strictEqual(scans, 1, 'first tick scans once');
assert.strictEqual(posted.length, 1, 'first state posted');
assert.strictEqual(posted[0].active, false);
for (let i = 0; i < 10; i++) media.tick(false);
assert.strictEqual(scans, 1, 'later ticks reuse the cached list');
assert.strictEqual(posted.length, 1, 'unchanged state is not posted again');
assert.strictEqual(intervals[0].fn() === undefined, true, 'interval tick runs');

// ── media added: invalidated by the observer, found on the next tick ────────
const video = makeEl('video', { attrs: { title: 'Clip' } });
elements = [video];
observerCallback([{ addedNodes: [video], removedNodes: [] }]);
media.tick(false);
assert.strictEqual(scans, 2, 'added media triggers one rescan');
assert.strictEqual(posted.length, 2, 'active state posted');
assert.strictEqual(posted[1].active, true);
assert.strictEqual(posted[1].playing, true);
assert.strictEqual(posted[1].title, 'Clip');
assert.strictEqual(posted[1].src, 'file:///media/a.mp4');
assert(Array.isArray(video.listeners.play) && video.listeners.play.length === 1, 'media events hooked');

// unrelated DOM churn does not rescan
const div = { nodeType: 1, tagName: 'DIV', querySelector: () => null };
observerCallback([{ addedNodes: [div], removedNodes: [] }]);
media.tick(false);
assert.strictEqual(scans, 2, 'non-media mutation keeps the cache');

// a container with media inside invalidates
const audio = makeEl('audio', { paused: true, src: 'file:///media/tone.wav' });
elements = [video, audio];
observerCallback([{ addedNodes: [{ nodeType: 1, tagName: 'DIV', querySelector: (s) => (s === 'audio,video' ? audio : null) }] }]);
media.tick(false);
assert.strictEqual(scans, 3, 'container with media triggers a rescan');

// ── media events refresh without a rescan ───────────────────────────────────
video.paused = true;
timeouts.length = 0;
video.listeners.pause.forEach((fn) => fn());
assert.strictEqual(timeouts.length, 1, 'pause schedules a refresh');
timeouts[0]();
assert.strictEqual(scans, 3, 'event refresh uses the cache');
assert.strictEqual(posted.length, 3);
assert.strictEqual(posted[2].playing, false, 'pause reported');
assert.strictEqual(posted[2].active, true);

// ── removed media invalidates and reports inactive ──────────────────────────
elements = [];
observerCallback([{ addedNodes: [], removedNodes: [video] }]);
media.tick(false);
assert.strictEqual(scans, 4, 'removed media triggers a rescan');
assert.strictEqual(posted.length, 4);
assert.strictEqual(posted[3].active, false);

// ── picking: playing wins, otherwise the first loaded element ───────────────
elements = [makeEl('audio', { paused: true, src: 'file:///a.wav' }), makeEl('video', { paused: true })];
media.tick(true);
let st = media.stateOf();
assert.strictEqual(st.active, true);
assert.strictEqual(st.playing, false);
assert.strictEqual(st.src, 'file:///a.wav', 'first loaded element is reported');
elements = [makeEl('audio', { paused: true, src: 'file:///a.wav' }), makeEl('video', { paused: false })];
media.tick(true);
st = media.stateOf();
assert.strictEqual(st.playing, true, 'playing media wins');
assert.strictEqual(st.src, 'file:///media/a.mp4');
elements = [makeEl('video', { paused: false, src: '' })];
media.tick(true);
st = media.stateOf();
assert.strictEqual(st.active, false, 'empty src ignored');

// ── title fallbacks ─────────────────────────────────────────────────────────
elements = [makeEl('video', { muted: true })];
media.tick(true);
sandbox.navigator.mediaSession = { metadata: { title: 'Song', artist: 'Band' } };
st = media.stateOf();
assert.strictEqual(st.title, 'Song \u2014 Band');
assert.strictEqual(st.muted, true);
sandbox.navigator.mediaSession = {};
st = media.stateOf();
assert.strictEqual(st.title, 'Page Title');
sandbox.document.title = '';
st = media.stateOf();
assert.strictEqual(st.title, 'example.test', 'hostname fallback');

console.log('test_media_js: all checks passed');
