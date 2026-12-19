// Tests for data/reach-local.js: rewriting fetch, XMLHttpRequest and
// EventSource requests to http://localhost, 127.0.0.0/8 and [::1] into the
// custom searchlocal:// scheme, and leaving every other URL alone. Run with
// node from make test.
const fs = require('fs');
const path = require('path');
const vm = require('vm');
const assert = require('assert');

const source = fs.readFileSync(path.join(__dirname, '..', 'data', 'reach-local.js'), 'utf8');

function makeSandbox(opts) {
  opts = opts || {};
  const calls = { fetch: [], open: [], eventSource: [] };
  function FakeURL(input, base) {
    const u = new URL(input, base);
    this.protocol = u.protocol;
    this.host = u.host;
    this.hostname = u.hostname;
    this.pathname = u.pathname;
    this.search = u.search;
    this.hash = u.hash;
    this.href = u.href;
    this.username = u.username;
    this.password = u.password;
  }
  function FakeRequest(url, init) {
    this.url = url;
    this.method = (init && init.method) || 'GET';
  }
  function FakeXHR() {}
  FakeXHR.prototype.open = function (method, url) {
    calls.open.push(Array.prototype.slice.call(arguments));
  };
  function FakeEventSource(url, config) {
    calls.eventSource.push({ url: url, config: config });
  }
  FakeEventSource.prototype = { constructor: FakeEventSource };
  FakeEventSource.CONNECTING = 0;
  FakeEventSource.OPEN = 1;
  FakeEventSource.CLOSED = 2;

  const windowObj = {
    location: { href: opts.href || 'https://smith.langchain.com/studio', protocol: opts.protocol || 'https:' },
    URL: FakeURL,
    Request: FakeRequest,
    fetch: function (input, init) {
      calls.fetch.push({ input: input, init: init });
      return 'fetch-result';
    },
    XMLHttpRequest: FakeXHR,
    EventSource: FakeEventSource,
    __searchReachToken: opts.token !== undefined ? opts.token : 'tab-token-1',
  };
  const sandbox = { window: windowObj, URL: URL, console: console, parseInt: parseInt };
  vm.createContext(sandbox);
  vm.runInContext(source, sandbox);
  return { window: windowObj, calls: calls };
}

// Rewrites local targets, leaves remote/auth/https targets alone.
{
  const { window, calls } = makeSandbox();
  assert.strictEqual(window.__searchReachLocal.rewrite('http://127.0.0.1:2024/api'), 'searchlocal://127.0.0.1:2024/__search_reach/tab-token-1/api');
  assert.strictEqual(window.__searchReachLocal.rewrite('http://localhost:2024/x?y=1#z'), 'searchlocal://localhost:2024/__search_reach/tab-token-1/x?y=1#z');
  assert.strictEqual(window.__searchReachLocal.rewrite('http://127.5.6.7/'), 'searchlocal://127.5.6.7/__search_reach/tab-token-1/');
  assert.strictEqual(window.__searchReachLocal.rewrite('http://[::1]:9000/echo'), 'searchlocal://[::1]:9000/__search_reach/tab-token-1/echo');
  assert.strictEqual(window.__searchReachLocal.rewrite('http://example.com/'), null);
  assert.strictEqual(window.__searchReachLocal.rewrite('http://localhost.example.com/'), null);
  assert.strictEqual(window.__searchReachLocal.rewrite('http://128.0.0.1/'), null);
  assert.strictEqual(window.__searchReachLocal.rewrite('https://127.0.0.1:2024/'), null);
  assert.strictEqual(window.__searchReachLocal.rewrite('http://user:pw@127.0.0.1:2024/'), null);
  assert.strictEqual(window.__searchReachLocal.rewrite('/relative'), null);
  assert.strictEqual(window.__searchReachLocal.rewrite(null), null);

  const res = window.fetch('http://127.0.0.1:2024/run');
  assert.strictEqual(res, 'fetch-result');
  assert.strictEqual(calls.fetch.length, 1);
  assert.strictEqual(calls.fetch[0].input, 'searchlocal://127.0.0.1:2024/__search_reach/tab-token-1/run');

  window.fetch('http://example.com/data', { method: 'POST' });
  assert.strictEqual(calls.fetch[1].input, 'http://example.com/data');
  assert.deepStrictEqual(calls.fetch[1].init, { method: 'POST' });

  // A Request object with a local URL is rebuilt for the custom scheme and
  // keeps its method.
  window.fetch(new window.Request('http://localhost:2024/a', { method: 'PUT' }));
  assert.strictEqual(calls.fetch[2].input.url, 'searchlocal://localhost:2024/__search_reach/tab-token-1/a');
  assert.strictEqual(calls.fetch[2].input.method, 'PUT');

  // XMLHttpRequest.open rewrites the URL and keeps the other arguments.
  const xhr = new window.XMLHttpRequest();
  xhr.open('POST', 'http://127.0.0.1:2024/path', true, 'user', 'pw');
  assert.strictEqual(calls.open.length, 1);
  assert.deepStrictEqual(calls.open[0], ['POST', 'searchlocal://127.0.0.1:2024/__search_reach/tab-token-1/path', true, 'user', 'pw']);
  xhr.open('GET', 'http://example.com/');
  assert.strictEqual(calls.open[1][1], 'http://example.com/');

  // EventSource rewrites local URLs and keeps the instance usable.
  const es = new window.EventSource('http://127.0.0.1:2024/events', { withCredentials: false });
  assert.ok(es instanceof window.EventSource);
  assert.strictEqual(calls.eventSource[0].url, 'searchlocal://127.0.0.1:2024/__search_reach/tab-token-1/events');
  assert.deepStrictEqual(calls.eventSource[0].config, { withCredentials: false });
  new window.EventSource('http://example.com/events');
  assert.strictEqual(calls.eventSource[1].url, 'http://example.com/events');
  assert.strictEqual(window.EventSource.OPEN, 1);
}

// Switching the state off stops rewriting; the script is idempotent.
{
  const { window, calls } = makeSandbox();
  const firstFetch = window.fetch;
  window.__searchReachLocal.setEnabled(false);
  window.fetch('http://127.0.0.1:2024/run');
  assert.strictEqual(calls.fetch[0].input, 'http://127.0.0.1:2024/run');
  window.__searchReachLocal.setEnabled(true);
  window.fetch('http://127.0.0.1:2024/run');
  assert.strictEqual(calls.fetch[1].input, 'searchlocal://127.0.0.1:2024/__search_reach/tab-token-1/run');
  const sandbox = { window: window, URL: URL, console: console };
  vm.createContext(sandbox);
  vm.runInContext(source, sandbox);
  assert.strictEqual(window.fetch, firstFetch);
}

// A non-https page (or a page without a token) is never patched.
{
  const { window } = makeSandbox({ href: 'http://localhost:8080/', protocol: 'http:' });
  assert.strictEqual(window.__searchReachLocal, undefined);
  const noToken = makeSandbox({ token: '' });
  assert.strictEqual(noToken.window.__searchReachLocal, undefined);
  const badToken = makeSandbox({ token: 'bad/token' });
  assert.strictEqual(badToken.window.__searchReachLocal, undefined);
}

console.log('reach-local.js: all passed');
