// Tests for data/pip.js: media detection, state reporting, commands, YouTube
// skip-ad and canvas frame encoding, run with node from make test.
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const assert = require('assert');

const source = fs.readFileSync(path.join(__dirname, '..', 'data', 'pip.js'), 'utf8');

const posted = [];
let elements = [];
let queryMap = {};
let canvases = [];

function makeEl(tag, opts) {
  opts = opts || {};
  const el = {
    nodeType: 1,
    tagName: tag.toUpperCase(),
    paused: opts.paused !== undefined ? opts.paused : false,
    ended: !!opts.ended,
    muted: !!opts.muted,
    volume: opts.volume !== undefined ? opts.volume : 1,
    currentTime: opts.currentTime !== undefined ? opts.currentTime : 12,
    duration: opts.duration !== undefined ? opts.duration : 120,
    videoWidth: tag === 'video' ? (opts.videoWidth !== undefined ? opts.videoWidth : 320) : 0,
    videoHeight: tag === 'video' ? (opts.videoHeight !== undefined ? opts.videoHeight : 180) : 0,
    src: opts.src !== undefined ? opts.src : 'file:///media/a.mp4',
    currentSrc: opts.src !== undefined ? opts.src : 'file:///media/a.mp4',
    _attrs: opts.attrs || {},
    clicked: false,
    disabled: !!opts.disabled,
    shadowRoot: opts.shadowRoot || null,
    getAttribute(name) { return name in this._attrs ? this._attrs[name] : null; },
    hasAttribute(name) { return name in this._attrs; },
    getBoundingClientRect() { return opts.rect || { left: 10, top: 20, width: 320, height: 180 }; },
    closest(sel) {
      if (sel.indexOf('.html5-video-player') !== -1) return opts.player || null;
      return null;
    },
    play() { this.paused = false; return { catch() {} }; },
    pause() { this.paused = true; },
    click() { this.clicked = true; },
    addEventListener() {},
  };
  if (opts.beforePlay) el.play = opts.beforePlay;
  return el;
}

function makeCanvas() {
  const canvas = {
    width: 0,
    height: 0,
    ctx: {
      drawImage() {},
      getImageData(x, y, w, h) {
        const data = new Uint8ClampedArray(w * h * 4);
        for (let i = 0; i < w * h; i++) {
          data[i * 4] = 180;
          data[i * 4 + 1] = 60;
          data[i * 4 + 2] = 20;
          data[i * 4 + 3] = 255;
        }
        return { data };
      },
    },
    getContext() { return this.ctx; },
  };
  canvases.push(canvas);
  return canvas;
}

const sandbox = {
  console,
  JSON,
  Math,
  Date,
  isFinite,
  String,
  Uint8ClampedArray,
  btoa: (bin) => Buffer.from(bin, 'binary').toString('base64'),
  Buffer,
  setTimeout() {},
  setInterval() { return 1; },
  clearInterval() {},
  location: { hostname: 'example.test' },
  navigator: {},
  window: {
    innerWidth: 1000,
    innerHeight: 500,
    webkit: { messageHandlers: { searchpip: { postMessage: (m) => posted.push(m) } } },
    addEventListener() {},
  },
  document: {
    title: 'Page Title',
    addEventListener() {},
    createElement(tag) { return tag === 'canvas' ? makeCanvas() : {}; },
    querySelectorAll(sel) {
      if (sel === 'video,audio') return elements;
      if (sel === '*') return elements;
      return queryMap[sel] || [];
    },
    querySelector(sel) {
      const list = queryMap[sel];
      return list && list.length ? list[0] : null;
    },
  },
};
sandbox.window.document = sandbox.document;
sandbox.window.location = sandbox.location;
sandbox.window.navigator = sandbox.navigator;
vm.runInNewContext(source, sandbox);

const pip = sandbox.window.__searchPip;
assert(pip && typeof pip.pickMedia === 'function', 'pip.js exports pickMedia');
assert(typeof pip.command === 'function', 'pip.js exports command');
assert(typeof pip.stateOf === 'function', 'pip.js exports stateOf');

// ── host helpers ────────────────────────────────────────────────────────────
assert.strictEqual(pip.isYouTube('www.youtube.com'), true);
assert.strictEqual(pip.isYouTube('music.youtube.com'), true);
assert.strictEqual(pip.isYouTube('youtu.be'), true);
assert.strictEqual(pip.isYouTube('notyoutube.com'), false);
assert.strictEqual(pip.isYouTube('youtube.com.evil.test'), false);
assert.strictEqual(pip.isSoundCloud('soundcloud.com'), true);
assert.strictEqual(pip.isSoundCloud('m.soundcloud.com'), true);
assert.strictEqual(pip.isSoundCloud('soundcloud.com.example'), false);

// ── media picking: playing wins, video preferred over loaded audio ─────────
const audioIdle = makeEl('audio', { paused: true, src: 'file:///tone.wav' });
const videoIdle = makeEl('video', { paused: true });
const videoPlaying = makeEl('video', { paused: false });
elements = [audioIdle, videoIdle];
assert.strictEqual(pip.pickMedia(), videoIdle, 'loaded video preferred over loaded audio');
elements = [audioIdle, videoPlaying];
assert.strictEqual(pip.pickMedia(), videoPlaying, 'playing media chosen');
elements = [makeEl('video', { paused: true, src: '' }), videoIdle];
assert.strictEqual(pip.pickMedia(), videoIdle, 'empty src ignored');
elements = [];
assert.strictEqual(pip.pickMedia(), null, 'no media is null');

// shadow root media is found
const shadowVideo = makeEl('video', { paused: false });
const host = { tagName: 'DIV', shadowRoot: { querySelectorAll: (sel) => (sel === 'video,audio' ? [shadowVideo] : []) } };
elements = [host];
assert.strictEqual(pip.pickMedia(), shadowVideo, 'media in open shadow root found');

// ── state reporting ─────────────────────────────────────────────────────────
elements = [makeEl('video', { paused: false, currentTime: 12, duration: 225, volume: 0.4, muted: true, attrs: { title: 'Clip' } })];
let st = pip.stateOf(elements[0]);
assert.strictEqual(st.type, 'state');
assert.strictEqual(st.active, true);
assert.strictEqual(st.playing, true);
assert.strictEqual(st.muted, true);
assert.strictEqual(st.title, 'Clip');
assert.strictEqual(st.time, 12);
assert.strictEqual(st.duration, 225);
assert.strictEqual(st.volume, 0.4);
assert.strictEqual(st.hasVideo, true);
assert.strictEqual(st.videoWidth, 320);
assert.strictEqual(st.rect.x, 10);
assert.strictEqual(st.rect.y, 20);
assert.strictEqual(st.rect.w, 320);
assert.strictEqual(st.rect.h, 180);
assert.strictEqual(st.vw, 1000);
assert.strictEqual(st.vh, 500);
assert.strictEqual(st.host, 'example.test');
const empty = pip.stateOf(null);
assert.strictEqual(empty.active, false);
assert.strictEqual(empty.hasVideo, false);

// title falls back to media session metadata, then document title
sandbox.navigator.mediaSession = { metadata: { title: 'Song', artist: 'Band' } };
st = pip.stateOf(makeEl('audio', { paused: true }));
assert.strictEqual(st.title, 'Song \u2014 Band');
assert.strictEqual(st.hasVideo, false);
sandbox.navigator.mediaSession = {};
st = pip.stateOf(makeEl('audio', { paused: true }));
assert.strictEqual(st.title, 'Page Title');

// ── commands reach the media element ────────────────────────────────────────
const v = makeEl('video', { paused: true, currentTime: 30, duration: 100 });
elements = [v];
assert.strictEqual(pip.command('play'), true);
assert.strictEqual(v.paused, false, 'play unpauses');
assert.strictEqual(pip.command('pause'), true);
assert.strictEqual(v.paused, true, 'pause pauses');
assert.strictEqual(pip.command('toggle'), true);
assert.strictEqual(v.paused, false, 'toggle plays');
assert.strictEqual(pip.command('toggle'), true);
assert.strictEqual(v.paused, true, 'toggle pauses');
assert.strictEqual(pip.command('mute'), true);
assert.strictEqual(v.muted, true, 'mute toggles on');
assert.strictEqual(pip.command('mute', false), true);
assert.strictEqual(v.muted, false, 'mute(false) unmutes');
assert.strictEqual(pip.command('seek', 75), true);
assert.strictEqual(v.currentTime, 75, 'seek sets time');
assert.strictEqual(pip.command('seek', 999), true);
assert.strictEqual(v.currentTime, 100, 'seek clamps to duration');
assert.strictEqual(pip.command('seek', -5), true);
assert.strictEqual(v.currentTime, 0, 'seek clamps to zero');
assert.strictEqual(pip.command('volume', 0.25), true);
assert.strictEqual(v.volume, 0.25, 'volume sets');
assert.strictEqual(pip.command('stop'), true);
assert.strictEqual(v.paused, true, 'stop pauses');
assert.strictEqual(pip.command('bogus'), false, 'unknown command false');
assert.strictEqual(pip.command('seek', 'x'), false, 'bad seek value false');

// page without media: commands answer false, next can click a site button
elements = [];
const nextBtn = makeEl('button');
queryMap = { '.ytp-next-button': [nextBtn] };
assert.strictEqual(pip.command('next'), true, 'next clicks button with no media');
assert.strictEqual(nextBtn.clicked, true, 'next button clicked');
queryMap = {};

// ── YouTube skip-ad detection ───────────────────────────────────────────────
const player = {
  className: 'html5-video-player ad-showing',
  classList: { contains: (c) => c === 'ad-showing' },
  querySelectorAll(sel) {
    if (sel.indexOf('ytp-skip-ad-button') !== -1) return [skipButton];
    return [];
  },
};
const skipButton = makeEl('button', {
  rect: { left: 0, top: 0, width: 80, height: 24 },
  attrs: {},
});
const adVideo = makeEl('video', { paused: false, player });
assert.strictEqual(pip.adShowing(adVideo), true);
assert.strictEqual(pip.findSkipButton(player), skipButton);
elements = [adVideo];
assert.strictEqual(pip.command('skip-ad'), true, 'skip-ad clicks the button');
assert.strictEqual(skipButton.clicked, true, 'skip button clicked');
assert.strictEqual(pip.adShowing(makeEl('video', { player: { className: 'html5-video-player' } })), false);

// Hidden or disabled skip buttons are not reported.
const hiddenSkip = makeEl('button', { attrs: { hidden: '' }, rect: { left: 0, top: 0, width: 80, height: 24 } });
const hiddenPlayer = {
  className: 'html5-video-player ad-showing',
  classList: { contains: () => true },
  querySelectorAll: () => [hiddenSkip],
};
assert.strictEqual(pip.findSkipButton(hiddenPlayer), null, 'hidden skip button skipped');
const offscreenSkip = makeEl('button', { rect: { left: 0, top: 0, width: 0, height: 0 } });
const offscreenPlayer = { className: 'html5-video-player ad-showing', querySelectorAll: () => [offscreenSkip] };
assert.strictEqual(pip.findSkipButton(offscreenPlayer), null, 'zero-size skip button skipped');
const disabledSkip = makeEl('button', { disabled: true, rect: { left: 0, top: 0, width: 80, height: 24 } });
const disabledPlayer = { className: 'html5-video-player ad-showing', querySelectorAll: () => [disabledSkip] };
assert.strictEqual(pip.findSkipButton(disabledPlayer), null, 'disabled skip button skipped');

// ── state tick posts to the app bridge ──────────────────────────────────────
posted.length = 0;
elements = [makeEl('video', { paused: false, attrs: { title: 'Tick' } })];
pip.tick(true);
assert(posted.length >= 1, 'tick posts state');
assert.strictEqual(posted[posted.length - 1].type, 'state');
assert.strictEqual(posted[posted.length - 1].title, 'Tick');

// ── canvas frames: 240-wide RGBA base64 ─────────────────────────────────────
posted.length = 0;
sandbox.document.body = {};
elements = [makeEl('video', { paused: false, videoWidth: 320, videoHeight: 180 })];
pip.frames(true, 8);
const frame = posted.find((m) => m.type === 'frame');
assert(frame, 'frames() posts a frame');
pip.frames(false);
assert.strictEqual(frame.w, 240);
assert.strictEqual(frame.h, 135);
const decoded = Buffer.from(frame.rgba, 'base64');
assert.strictEqual(decoded.length, 240 * 135 * 4, 'RGBA frame has w*h*4 bytes');
assert.strictEqual(decoded[0], 180, 'first pixel red');
assert.strictEqual(decoded[1], 60, 'first pixel green');
assert.strictEqual(decoded[2], 20, 'first pixel blue');
assert.strictEqual(decoded[3], 255, 'first pixel alpha');

// A tainted canvas reports an error once and stops streaming.
const taintedEl = makeEl('video', { paused: false });
const originalCreate = sandbox.document.createElement;
sandbox.document.createElement = (tag) => {
  if (tag !== 'canvas') return {};
  return {
    width: 0,
    height: 0,
    getContext() {
      return {
        drawImage() { const e = new Error('tainted'); e.name = 'SecurityError'; throw e; },
      };
    },
  };
};
posted.length = 0;
pip.frames(true, 8);
const err = posted.find((m) => m.type === 'frame' && m.error);
assert(err && err.error === 'SecurityError', 'tainted canvas posts error');
assert.strictEqual(pip.frames(false), true, 'frames off');
sandbox.document.createElement = originalCreate;
elements = [];

// ── periodic ticks cache the media scan (issue #15: slow browsing) ──────────
// The 250 ms tick used to run querySelectorAll('video,audio') and
// querySelectorAll('*') over the whole document every time to find media in
// shadow roots; on a large DOM that is milliseconds of main-thread work four
// times a second. With a MutationObserver the scan is cached and repeated only
// when media can have changed.
function makeObserverContext() {
  const counts = { star: 0, media: 0 };
  const listeners = [];
  class FakeMutationObserver {
    constructor(cb) { this.cb = cb; }
    observe() { listeners.push(this.cb); }
    disconnect() {}
  }
  let docElements = [];
  const tickPosted = [];
  const ctx = {
    console, JSON, Math, Date, isFinite, String, Uint8ClampedArray,
    btoa: (bin) => Buffer.from(bin, 'binary').toString('base64'),
    Buffer,
    setTimeout() {}, setInterval() { return 1; }, clearInterval() {},
    MutationObserver: FakeMutationObserver,
    location: { hostname: 'example.test' },
    navigator: {},
    window: {
      innerWidth: 1000, innerHeight: 500,
      webkit: { messageHandlers: { searchpip: { postMessage: (m) => tickPosted.push(m) } } },
      addEventListener() {},
    },
    document: {
      title: 'Tick Page',
      documentElement: {},
      addEventListener() {},
      createElement() { return {}; },
      querySelectorAll(sel) {
        if (sel === 'video,audio') { counts.media++; return docElements; }
        if (sel === '*') { counts.star++; return docElements; }
        return [];
      },
      querySelector() { return null; },
    },
  };
  ctx.window.document = ctx.document;
  vm.runInNewContext(source, ctx);
  return { pip: ctx.window.__searchPip, counts, docElements: () => docElements,
           setElements: (els) => { docElements = els; },
           mutate: (rec) => listeners.forEach((cb) => cb([rec])), posted: tickPosted };
}

{
  const c = makeObserverContext();
  c.pip.tick(true);
  assert.strictEqual(c.counts.star, 1, 'first tick scans the document');
  const mediaQueries = c.counts.media;
  c.pip.tick(false);
  c.pip.tick(false);
  assert.strictEqual(c.counts.star, 1, 'quiet periodic ticks do not rescan the document');
  assert.strictEqual(c.counts.media, mediaQueries, 'quiet periodic ticks do not query media');

  // A media element added later invalidates the cache and is reported.
  const late = makeEl('video', { paused: false, attrs: { title: 'Late' } });
  c.setElements([late]);
  c.mutate({ addedNodes: [late], removedNodes: [] });
  c.posted.length = 0;
  c.pip.tick(false);
  assert.strictEqual(c.counts.star, 2, 'added media rescans once');
  assert(c.posted.some((m) => m && m.title === 'Late'), 'added media is reported');
  c.pip.tick(false);
  assert.strictEqual(c.counts.star, 2, 'cache is used again after the rescan');

  // Removing the media element invalidates the cache as well.
  const wrapper = { nodeType: 1, tagName: 'DIV', querySelector: () => null,
                    contains: (el) => el === late };
  c.setElements([]);
  c.mutate({ addedNodes: [], removedNodes: [wrapper] });
  c.pip.tick(false);
  assert.strictEqual(c.counts.star, 3, 'removed media rescans');

  // Unrelated DOM churn keeps the cached scan.
  c.mutate({ addedNodes: [{ nodeType: 1, tagName: 'SPAN', querySelector: () => null }],
             removedNodes: [] });
  c.pip.tick(false);
  assert.strictEqual(c.counts.star, 3, 'unrelated nodes keep the cache');

  // A subtree that brings media in with it invalidates without a full scan.
  const box = { nodeType: 1, tagName: 'DIV', querySelector: (sel) => (sel === 'video,audio' ? [late] : null) };
  c.setElements([late]);
  c.mutate({ addedNodes: [box], removedNodes: [] });
  c.pip.tick(false);
  assert.strictEqual(c.counts.star, 4, 'subtree with media rescans');
}

// Pages with shadow roots keep scanning every tick: an observer does not see
// into shadow roots, so their media could appear without a light-DOM mutation.
{
  const c = makeObserverContext();
  const shadowVideo = makeEl('video', { paused: false });
  const host = {
    nodeType: 1,
    tagName: 'DIV',
    shadowRoot: { querySelectorAll: (sel) => (sel === 'video,audio' ? [shadowVideo] : []) },
  };
  c.setElements([host]);
  c.pip.tick(true);
  assert.strictEqual(c.counts.star, 1, 'shadow root found by the first scan');
  c.pip.tick(false);
  c.pip.tick(false);
  assert.strictEqual(c.counts.star, 3, 'shadow-root pages scan on every tick');
}

console.log('test_pip_js: all checks passed');
