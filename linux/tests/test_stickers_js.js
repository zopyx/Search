// Tests for data/stickers.js: the ten new-tab sticker packs, their seeded
// layout and the canvas painter, run with node from make test.
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const assert = require('assert');

const source = fs.readFileSync(path.join(__dirname, '..', 'data', 'stickers.js'), 'utf8');
const settingsC = fs.readFileSync(path.join(__dirname, '..', 'src', 'settings.c'), 'utf8');

function makeCtx() {
  const ops = [];
  const state = { fillStyle: '', strokeStyle: '', lineWidth: 1, lineCap: '', lineJoin: '' };
  const stack = [];
  const ctx = {
    ops,
    get fillStyle() { return state.fillStyle; },
    set fillStyle(v) { state.fillStyle = v; },
    get strokeStyle() { return state.strokeStyle; },
    set strokeStyle(v) { state.strokeStyle = v; },
    get lineWidth() { return state.lineWidth; },
    set lineWidth(v) { state.lineWidth = v; },
    get lineCap() { return state.lineCap; },
    set lineCap(v) { state.lineCap = v; },
    get lineJoin() { return state.lineJoin; },
    set lineJoin(v) { state.lineJoin = v; },
    save() { stack.push(Object.assign({}, state)); ops.push(['save']); },
    restore() { Object.assign(state, stack.pop() || {}); ops.push(['restore']); },
    translate(x, y) { ops.push(['translate', x, y]); },
    rotate(a) { ops.push(['rotate', a]); },
    scale(x, y) { ops.push(['scale', x, y]); },
    beginPath() { ops.push(['beginPath']); },
    closePath() { ops.push(['closePath']); },
    moveTo(x, y) { ops.push(['moveTo', x, y]); },
    lineTo(x, y) { ops.push(['lineTo', x, y]); },
    quadraticCurveTo(cx, cy, x, y) { ops.push(['quadraticCurveTo', cx, cy, x, y]); },
    bezierCurveTo(c1x, c1y, c2x, c2y, x, y) { ops.push(['bezierCurveTo', c1x, c1y, c2x, c2y, x, y]); },
    arc(x, y, r, a0, a1, ccw) { ops.push(['arc', x, y, r, a0, a1, !!ccw]); },
    ellipse(x, y, rx, ry, rot, a0, a1, ccw) { ops.push(['ellipse', x, y, rx, ry, rot, a0, a1, !!ccw]); },
    fill() { ops.push(['fill', state.fillStyle]); },
    stroke() { ops.push(['stroke', state.strokeStyle, state.lineWidth]); },
    fillRect(x, y, w, h) { ops.push(['fillRect', state.fillStyle, x, y, w, h]); },
    setTransform(a, b, c, d, e, f) { ops.push(['setTransform', a, b, c, d, e, f]); },
  };
  return ctx;
}

const timers = [];
const sandbox = {
  window: {
    addEventListener(ev, fn) { sandbox.resizeHandler = ev === 'resize' ? fn : null; },
  },
  Math, Object, Array, Number, String, Boolean,
  setTimeout(fn, ms) { timers.push({ fn, ms }); return timers.length; },
  clearTimeout() {},
  console,
};
vm.runInNewContext(source, sandbox, { filename: 'stickers.js' });
const S = sandbox.window.SearchStickers;
assert.ok(S, 'window.SearchStickers exported');

// Pack ids in C and JS agree, in the same order.
const block = settingsC.match(/static const StickerPack sticker_packs\[\] = \{([\s\S]*?)\};/);
assert.ok(block, 'sticker_packs table in settings.c');
const cIds = Array.from(block[1].matchAll(/\{"([^"]+)",\s*"[^"]+"\}/g)).map((m) => m[1]);
assert.deepStrictEqual(S.packIds, cIds);
assert.strictEqual(S.packIds.length, 10);

// Every pack has a ground, a palette and several multi-layer stickers.
for (const id of S.packIds) {
  const pack = S.packs[id];
  assert.strictEqual(pack.ground.length, 3, id + ' ground');
  assert.ok(pack.ground.every((c) => c >= 0 && c <= 1), id + ' ground channels');
  assert.ok(pack.palette.length >= 4, id + ' palette');
  assert.ok(pack.palette.every((c) => c.length === 3 && c.every((v) => v >= 0 && v <= 1)), id + ' palette channels');
  assert.ok(pack.art.length >= 4, id + ' stickers');
  for (const layers of pack.art) {
    assert.ok(layers.length >= 1, id + ' layers');
    for (const layer of layers) {
      assert.strictEqual(typeof layer.p, 'function', id + ' path');
      assert.ok(Number.isInteger(layer.c), id + ' colour code');
      assert.ok(typeof layer.w === 'number' && layer.w >= 0, id + ' width');
    }
  }
}

// The layout is deterministic, keeps the middle clear and spaces stickers out.
const plan = S.layout('ocean', 1200, 800, 0.5, 0.5);
const planAgain = S.layout('ocean', 1200, 800, 0.5, 0.5);
assert.deepStrictEqual(plan, planAgain, 'layout is deterministic');
assert.ok(plan.placed.length >= 8, 'enough stickers placed');
for (const s of plan.placed) {
  const dx = (s.x - 600) / (1200 * 0.3), dy = (s.y - 400) / (800 * 0.25);
  assert.ok(dx * dx + dy * dy >= 1 - 1e-9, 'sticker kept out of the middle');
}
for (let i = 0; i < plan.placed.length; i++) {
  for (let j = i + 1; j < plan.placed.length; j++) {
    const a = plan.placed[i], b = plan.placed[j];
    const d = Math.hypot(a.x - b.x, a.y - b.y);
    assert.ok(d >= (0.1 + Math.min(a.r, b.r)) * 1.35 - 1e-9, 'stickers do not overlap');
  }
}

// Density and scale move the plan; another pack uses another ground.
const dense = S.layout('ocean', 1200, 800, 1.0, 0.5);
const sparse = S.layout('ocean', 1200, 800, 0.0, 0.5);
assert.ok(dense.count > sparse.count, 'density changes the count');
assert.ok(dense.placed.length > sparse.placed.length, 'density places more stickers');
const small = S.layout('ocean', 1200, 800, 0.5, 0.0);
const big = S.layout('ocean', 1200, 800, 0.5, 1.0);
assert.ok(big.placed[0].r > small.placed[0].r * 2, 'scale changes the sticker size');
assert.notDeepStrictEqual(S.layout('space', 1200, 800, 0.5, 0.5).ground,
                         S.layout('search', 1200, 800, 0.5, 0.5).ground);

// paint: ground first, balanced save/restore, same ops on every run.
function signature(ctx) { return JSON.stringify(ctx.ops); }
const c1 = makeCtx();
S.paint(c1, 1200, 800, { pack: 'space', density: 0.5, scale: 0.5, dark: false });
const c2 = makeCtx();
S.paint(c2, 1200, 800, { pack: 'space', density: 0.5, scale: 0.5, dark: false });
assert.strictEqual(signature(c1), signature(c2), 'paint is deterministic');
assert.strictEqual(c1.ops[0][0], 'fillRect', 'ground painted first');
assert.strictEqual(c1.ops[0][1], 'rgb(224,219,247)', 'space ground colour');
let depth = 0;
for (const op of c1.ops) {
  if (op[0] === 'save') depth++;
  if (op[0] === 'restore') depth--;
  assert.ok(depth >= 0, 'restore without save');
}
assert.strictEqual(depth, 0, 'save/restore balanced');
// White die-cut edges and coloured fills/strokes are drawn.
assert.ok(c1.ops.some((op) => op[0] === 'stroke' && op[1] === 'rgb(255,255,255)'), 'white die-cut edge');
assert.ok(c1.ops.some((op) => op[0] === 'fill' && op[1] !== 'rgb(255,255,255)'), 'coloured fills');
assert.ok(c1.ops.some((op) => op[0] === 'translate'), 'stickers are placed');

// Dark look takes every pigment down; an unknown pack falls back to Space.
const darkC = makeCtx();
S.paint(darkC, 1200, 800, { pack: 'space', density: 0.5, scale: 0.5, dark: true });
assert.notStrictEqual(darkC.ops[0][1], c1.ops[0][1], 'dark ground differs');
assert.strictEqual(darkC.ops[0][1], 'rgb(94,92,104)', 'dark ground scaled down');
const unknown = makeCtx();
S.paint(unknown, 1200, 800, { pack: 'bogus', density: 0.5, scale: 0.5 });
assert.strictEqual(unknown.ops[0][1], 'rgb(224,219,247)', 'unknown pack falls back to space');
const zero = makeCtx();
S.paint(zero, 0, 0, { pack: 'space' });
assert.strictEqual(zero.ops.length, 0, 'empty canvas draws nothing');

// paintCanvas sizes to the HiDPI backing store and repaints on resize.
const canvasCtx = makeCtx();
const canvas = { clientWidth: 1000, clientHeight: 500, width: 0, height: 0, getContext() { return canvasCtx; } };
const win = { devicePixelRatio: 2, innerWidth: 1000, innerHeight: 500, addEventListener() {} };
const sandbox2 = {
  window: win, Math, Object, Array, Number, String, Boolean,
  setTimeout(fn, ms) { timers.push({ fn, ms }); return timers.length; },
  clearTimeout() {}, console,
};
vm.runInNewContext(source, sandbox2, { filename: 'stickers.js' });
sandbox2.window.SearchStickers.paintCanvas(canvas, { pack: 'music', density: 0.4, scale: 0.6 });
assert.strictEqual(canvas.width, 2000, 'canvas backing width');
assert.strictEqual(canvas.height, 1000, 'canvas backing height');
assert.ok(canvasCtx.ops.some((op) => op[0] === 'setTransform' && op[1] === 2 && op[4] === 2), 'dpr transform');
assert.ok(canvasCtx.ops.some((op) => op[0] === 'translate'), 'stickers painted');

console.log('stickers_js: all passed');
