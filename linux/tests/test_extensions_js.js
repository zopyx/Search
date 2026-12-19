// Extension content-script wrapper tests, run with node from make test.
// Executes the JS that the app really generates (test_extensions
// --emit-source) for several extensions on one page: per-extension chrome.*
// binding, localized manifest names, getManifest/getURL, storage.onChanged,
// MAIN-world scripts without wrapper, and reply routing through the shared
// pending registry.
const fs = require('fs');
const os = require('os');
const path = require('path');
const vm = require('vm');
const assert = require('assert');
const cp = require('child_process');

const BIN = path.join(__dirname, '..', 'build', 'test_extensions');
const root = fs.mkdtempSync(path.join(os.tmpdir(), 'search-ext-js-'));

function mk(name, manifest, files) {
  const dir = path.join(root, name);
  fs.mkdirSync(dir, { recursive: true });
  fs.writeFileSync(path.join(dir, 'manifest.json'), JSON.stringify(manifest));
  for (const [rel, content] of Object.entries(files)) {
    const p = path.join(dir, rel);
    fs.mkdirSync(path.dirname(p), { recursive: true });
    fs.writeFileSync(p, content);
  }
  return dir;
}

function emit(dir, index) {
  return cp.execFileSync(BIN, ['--emit-source', dir, String(index)], { encoding: 'utf8' });
}

async function main() {
  const extA = mk('alpha', {
    manifest_version: 3,
    name: '__MSG_appName__',
    description: '__MSG_appDesc__',
    default_locale: 'en',
    version: '1.0',
    content_scripts: [
      { matches: ['<all_urls>'], js: ['a.js'] },
      { matches: ['<all_urls>'], js: ['a_main.js'], world: 'MAIN' }
    ]
  }, {
    '_locales/en/messages.json': JSON.stringify({
      appName: { message: 'Alpha' },
      appDesc: { message: 'Alpha desc' },
      greet: { message: 'Hi $1' }
    }),
    'a.js': `
      window.__seen = window.__seen || [];
      window.__chromeA = chrome;
      var manifest = chrome.runtime.getManifest();
      chrome.storage.onChanged.addListener(function(){});
      window.__seen.push({
        tag: 'A',
        id: chrome.runtime.id,
        name: chrome.runtime.name,
        manifestName: manifest.name,
        manifestVersion: manifest.manifest_version,
        scriptCount: manifest.content_scripts.length,
        url: chrome.runtime.getURL('site.js')
      });
      window.__respA = chrome.storage.local.get('k');
    `,
    'a_main.js': `
      var pageGlobalFromExtension = 'main-world';
      window.__seen = window.__seen || [];
      window.__seen.push({ tag: 'A-MAIN', chromeRuntime: typeof chrome });
    `
  });
  const extB = mk('beta', {
    manifest_version: 3,
    name: 'Beta',
    version: '2.0',
    content_scripts: [{ matches: ['<all_urls>'], js: ['b.js'] }]
  }, {
    'b.js': `
      window.__seen = window.__seen || [];
      window.__chromeB = chrome;
      window.__seen.push({
        tag: 'B',
        id: chrome.runtime.id,
        name: chrome.runtime.name,
        url: chrome.runtime.getURL('site.js'),
        globalChromeId: window.chrome && window.chrome.runtime ? window.chrome.runtime.id : null
      });
      window.__respB = chrome.storage.local.get('k');
    `
  });

  const srcA = emit(extA, 0);
  const srcAMain = emit(extA, 1);
  const srcB = emit(extB, 0);

  assert(srcAMain.includes('pageGlobalFromExtension'), 'MAIN source has the script');
  assert(!srcAMain.includes('(function(chrome){'), 'MAIN source is not wrapped');
  assert(!srcAMain.includes('__searchExtRegistry'), 'MAIN source has no chrome shim');

  const messages = [];
  const ctx = {
    console,
    setTimeout,
    clearTimeout,
    document: {
      title: '',
      head: { appendChild() {} },
      documentElement: { appendChild() {} },
      createElement() { return { style: {}, setAttribute() {} }; },
      getElementById() { return null; }
    },
    webkit: { messageHandlers: { searchext: { postMessage(m) { messages.push(m); } } } }
  };
  ctx.window = ctx;
  vm.createContext(ctx);
  vm.runInContext(srcA, ctx);
  vm.runInContext(srcAMain, ctx);
  vm.runInContext(srcB, ctx);

  assert.strictEqual(ctx.pageGlobalFromExtension, 'main-world', 'MAIN script runs in page scope');
  const seen = ctx.__seen;
  assert.strictEqual(seen.length, 3, 'all three scripts ran');
  const a = seen.find((e) => e.tag === 'A');
  const b = seen.find((e) => e.tag === 'B');

  assert(/^[a-p]{32}$/.test(a.id), 'A has a chrome id');
  assert(/^[a-p]{32}$/.test(b.id), 'B has a chrome id');
  assert.notStrictEqual(a.id, b.id, 'each extension sees its own chrome.runtime.id');
  assert.strictEqual(a.name, 'Alpha', 'A uses localized manifest name');
  assert.strictEqual(a.manifestName, 'Alpha', 'getManifest returns localized name');
  assert.strictEqual(a.manifestVersion, 3, 'getManifest returns real manifest');
  assert.strictEqual(a.scriptCount, 2, 'getManifest keeps full manifest');
  assert.strictEqual(b.name, 'Beta', 'B keeps its own name');
  assert.strictEqual(a.url, 'chrome-extension://' + a.id + '/site.js', 'A getURL uses the chrome-extension origin');
  assert.strictEqual(b.url, 'chrome-extension://' + b.id + '/site.js', 'B getURL uses its own origin');
  assert.strictEqual(seen.find((e) => e.tag === 'A-MAIN').chromeRuntime, 'undefined',
    'MAIN script sees no chrome shim');
  assert.strictEqual(b.globalChromeId, null, 'page window.chrome is not polluted');
  assert.strictEqual(typeof ctx.chrome, 'undefined', 'no global chrome left on the page');

  assert.strictEqual(messages.length, 2, 'both extensions sent one host request');
  const msgA = messages.find((m) => m.ext === a.id);
  const msgB = messages.find((m) => m.ext === b.id);
  assert(msgA && msgB, 'requests carry their extension id');
  assert(msgA.id.startsWith(a.id + ':'), 'A request id is namespaced');
  assert(msgB.id.startsWith(b.id + ':'), 'B request id is namespaced');
  assert.notStrictEqual(msgA.id, msgB.id, 'request ids never collide');
  assert.strictEqual(msgA.method, 'storage.get', 'method forwarded');

  // A reply for A must resolve A's promise only; B stays pending until its own reply.
  ctx.__searchExtReply(msgA.id, true, JSON.stringify({ which: 'A' }));
  const resA = await ctx.__respA;
  assert.deepStrictEqual(JSON.parse(JSON.stringify(resA)), { which: 'A' });

  let bResolved = false;
  ctx.__respB.then(() => { bResolved = true; });
  await new Promise((resolve) => setImmediate(resolve));
  assert.strictEqual(bResolved, false, 'A reply must not resolve B');

  ctx.__searchExtReply(msgB.id, true, JSON.stringify({ which: 'B' }));
  const resB = await ctx.__respB;
  assert.deepStrictEqual(JSON.parse(JSON.stringify(resB)), { which: 'B' });

  // Error replies reject the matching promise.
  const ep = vm.runInContext("__chromeA.storage.local.get('y')", ctx);
  const msgErr = messages[messages.length - 1];
  assert(msgErr && msgErr.id.startsWith(a.id + ':'), 'second A request namespaced');
  ctx.__searchExtReply(msgErr.id, false, 'boom');
  await assert.rejects(ep, /boom/);

  // storage.onChanged dispatch reaches only the matching extension.
  ctx.__changesA = [];
  ctx.__changesB = [];
  ctx.__chromeA.storage.onChanged.addListener((c) => { ctx.__changesA.push(c); });
  ctx.__chromeB.storage.onChanged.addListener((c) => { ctx.__changesB.push(c); });
  ctx.__searchExtStorageChanged(a.id, JSON.stringify({ k: { newValue: 'v', oldValue: 'u' } }));
  assert.strictEqual(ctx.__changesA.length, 1, 'A receives storage changes');
  assert.strictEqual(ctx.__changesA[0].k.newValue, 'v');
  assert.strictEqual(ctx.__changesB.length, 0, 'B does not receive A storage changes');

  // runtime.onMessage delivery through __searchExtDeliverMessage.
  ctx.__chromeA.runtime.onMessage.addListener((message, sender, sendResponse) => {
    if (message && message.ping) {
      setTimeout(() => sendResponse({ pong: 'pongA', from: sender.url }), 5);
      return true;
    }
    return undefined;
  });
  ctx.__searchExtDeliverMessage(a.id, 'tok-async', JSON.stringify({ ping: true }),
    JSON.stringify({ id: a.id, url: 'https://page.example/' }));
  await new Promise((r) => setTimeout(r, 40));
  const replyAsync = messages.find((m) => m.method === 'runtime.messageReply' && m.args.token === 'tok-async');
  assert(replyAsync, 'async sendResponse replied');
  assert.strictEqual(replyAsync.args.hasResponse, true);
  assert.strictEqual(replyAsync.args.response.pong, 'pongA');
  assert.strictEqual(replyAsync.args.response.from, 'https://page.example/');
  ctx.__searchExtDeliverMessage(b.id, 'tok-none', '{}', '{}');
  const replyNone = messages.find((m) => m.method === 'runtime.messageReply' && m.args.token === 'tok-none');
  assert(replyNone && replyNone.args.hasResponse === false, 'no listener answers hasResponse false');

  // i18n.getMessage with substitution and platform info.
  assert.strictEqual(ctx.__chromeA.i18n.getMessage('appName'), 'Alpha');
  assert.strictEqual(ctx.__chromeA.i18n.getMessage('greet', ['Bob']), 'Hi Bob');
  assert.strictEqual(ctx.__chromeA.i18n.getMessage('missing'), '');
  const plat = await ctx.__chromeA.runtime.getPlatformInfo();
  assert.strictEqual(plat.os, 'linux');
  assert.strictEqual(plat.arch, 'x86_64');

  // runtime.sendMessage unwraps the native envelope.
  const smp = ctx.__chromeA.runtime.sendMessage({ hello: 1 });
  const sm = messages.find((m) => m.method === 'runtime.sendMessage');
  assert(sm, 'runtime.sendMessage forwarded');
  ctx.__searchExtReply(sm.id, true, JSON.stringify({ __searchExtEnvelope: true, hasResponse: true, response: { ok: 7 } }));
  assert.deepStrictEqual(JSON.parse(JSON.stringify(await smp)), { ok: 7 });

  // alarms fire onAlarm and can be listed/cleared.
  let alarmFired = null;
  ctx.__chromeA.alarms.onAlarm.addListener((info) => { alarmFired = info; });
  await ctx.__chromeA.alarms.create('quick', { when: Date.now() + 10 });
  await ctx.__chromeA.alarms.create('repeat', { periodInMinutes: 10 });
  const allAlarms = await ctx.__chromeA.alarms.getAll();
  assert.strictEqual(allAlarms.length, 2, 'two alarms scheduled');
  assert.strictEqual(await ctx.__chromeA.alarms.clear('repeat'), true, 'alarm cleared');
  assert.strictEqual(await ctx.__chromeA.alarms.get('repeat'), undefined, 'cleared alarm is gone');
  await new Promise((r) => setTimeout(r, 1300));
  assert(alarmFired && alarmFired.name === 'quick', 'one-shot alarm fired');
  assert.strictEqual((await ctx.__chromeA.alarms.getAll()).length, 0, 'one-shot alarm removed after firing');

  // Worker (ServiceWorkerGlobalScope) shim: lifecycle, message response, alarms.
  const extW = mk('workershim', {
    manifest_version: 3,
    name: 'WorkerShim',
    version: '1.0',
    background: { service_worker: 'bg.js' },
    action: { default_title: 'W' }
  }, { 'bg.js': '// loaded separately' });
  const wshim = cp.execFileSync(BIN, ['--emit-worker-shim', extW], { encoding: 'utf8' });
  const wmessages = [];
  const wctx = {
    console,
    setTimeout,
    clearTimeout,
    XMLHttpRequest: function () {},
    webkit: { messageHandlers: { searchext: { postMessage(m) { wmessages.push(m); } } } }
  };
  wctx.window = wctx;
  wctx.globalThis = wctx;
  wctx.self = wctx;
  vm.createContext(wctx);
  vm.runInContext(wshim, wctx);
  assert(wctx.chrome && wctx.chrome.runtime && /^[a-p]{32}$/.test(wctx.chrome.runtime.id),
    'worker shim installs chrome globally');
  vm.runInContext(`
    var installFired = false, activated = false, installedReason = null, startupFired = false;
    var alarmEvents = [];
    self.addEventListener('install', function(ev) {
      ev.waitUntil(Promise.resolve().then(function() { installFired = true; }));
    });
    self.addEventListener('activate', function() { activated = true; });
    self.addEventListener('alarm', function(ev) { alarmEvents.push(ev.alarm); });
    chrome.runtime.onInstalled.addListener(function(d) { installedReason = d.reason; });
    chrome.runtime.onStartup.addListener(function() { startupFired = true; });
    chrome.runtime.onMessage.addListener(function(msg, sender, sendResponse) {
      if (msg && msg.ping) { sendResponse({ pong: 'worker' }); return true; }
      return false;
    });
    chrome.action.setBadgeText({ text: '9' });
    var changed = 0;
    chrome.storage.onChanged.addListener(function() { changed++; });
  `, wctx);
  await vm.runInContext("window.__searchExtWorkerReady('install', '')", wctx);
  assert.strictEqual(vm.runInContext('installFired', wctx), true, 'install event + waitUntil');
  assert.strictEqual(vm.runInContext('activated', wctx), true, 'activate event');
  assert.strictEqual(vm.runInContext('installedReason', wctx), 'install', 'onInstalled reason');
  assert.strictEqual(vm.runInContext('startupFired', wctx), true, 'onStartup fired');
  const badgeCall = wmessages.find((m) => m.method === 'action.setBadgeText');
  assert(badgeCall && badgeCall.args.details.text === '9', 'action.setBadgeText forwarded');
  wctx.__searchExtDeliverMessage(wctx.chrome.runtime.id, 'w-tok', JSON.stringify({ ping: true }),
    JSON.stringify({ id: wctx.chrome.runtime.id }));
  const wReply = wmessages.find((m) => m.method === 'runtime.messageReply' && m.args.token === 'w-tok');
  assert(wReply && wReply.args.hasResponse === true && wReply.args.response.pong === 'worker',
    'worker answers runtime messages');
  wctx.__searchExtStorageChanged(wctx.chrome.runtime.id, JSON.stringify({ a: { newValue: 1 } }));
  assert.strictEqual(vm.runInContext('changed', wctx), 1, 'worker storage change listener');
  const wsend = vm.runInContext("chrome.runtime.sendMessage({ x: 1 })", wctx);
  const wsent = wmessages.find((m) => m.method === 'runtime.sendMessage');
  assert(wsent, 'worker sendMessage forwarded');
  wctx.__searchExtReply(wsent.id, true,
    JSON.stringify({ __searchExtEnvelope: true, hasResponse: true, response: { ok: 42 } }));
  assert.deepStrictEqual(JSON.parse(JSON.stringify(await wsend)), { ok: 42 });
  await vm.runInContext("chrome.alarms.create('w', { when: Date.now() + 10 })", wctx);
  await new Promise((r) => setTimeout(r, 1300));
  const wfired = vm.runInContext('alarmEvents', wctx);
  assert(wfired.length === 1 && wfired[0].name === 'w', 'worker alarm event fired');
  const bghtml = cp.execFileSync(BIN, ['--emit-background-html', extW], { encoding: 'utf8' });
  assert(bghtml.includes('chrome-extension://' + wctx.chrome.runtime.id + '/bg.js'),
    'background html loads the worker from the extension origin');

  console.log('extensions js: all passed');
}

main().then(() => {
  fs.rmSync(root, { recursive: true, force: true });
}).catch((err) => {
  fs.rmSync(root, { recursive: true, force: true });
  console.error(err && err.stack ? err.stack : err);
  process.exit(1);
});
