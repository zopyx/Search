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
      appDesc: { message: 'Alpha desc' }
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
  assert(a.url.startsWith('file://') && a.url.includes('/alpha/'), 'A getURL points into A folder');
  assert(a.url.endsWith('/site.js'), 'A getURL keeps the relative path');
  assert(b.url.startsWith('file://') && b.url.includes('/beta/'), 'B getURL points into B folder');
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

  console.log('extensions js: all passed');
}

main().then(() => {
  fs.rmSync(root, { recursive: true, force: true });
}).catch((err) => {
  fs.rmSync(root, { recursive: true, force: true });
  console.error(err && err.stack ? err.stack : err);
  process.exit(1);
});
