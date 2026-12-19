#!/usr/bin/env python3
"""Local servers for the Reach Servers on This Computer UI test (issue #28).

  https page server: serves page.html over TLS on localhost and records the
                     page's /report?kind=...&result=... messages
  http target server: a local dev server on 127.0.0.1 the https page reaches
                      (echo, JSON POST with preflight, streaming SSE, redirect,
                      cookies that must not be kept)

Writes the chosen ports to the --https-port-file / --http-port-file files and
appends every request to --requests-log / --reports-log.
"""
import argparse
import ssl
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse


PAGE = r"""<!doctype html>
<html><head><meta charset="utf-8"><title>Reach Servers probe</title>
<style>body{font:18px sans-serif;padding:30px}</style></head>
<body><h1>Reach Servers probe</h1><pre id="out">starting</pre>
<script>
(function () {
  var http = 'http://127.0.0.1:__HTTP_PORT__';
  var other = 'http://127.0.0.1:__OTHER_PORT__';
  var out = [];
  function report(kind, result) {
    out.push(kind + '=' + result);
    document.getElementById('out').textContent = out.join('\n');
    (new Image()).src = '/report?kind=' + encodeURIComponent(kind) +
      '&result=' + encodeURIComponent(result);
  }

  // 1. simple GET fetch
  fetch(http + '/fetch')
    .then(function (r) { return r.text().then(function (t) { report('fetch', r.status + ':' + t); }); })
    .catch(function (e) { report('fetch', 'error:' + e.name); });

  // 2. CORS preflight: POST JSON with a custom header
  fetch(http + '/post', { method: 'POST', headers: { 'Content-Type': 'application/json', 'X-Reach-Test': 'yes' }, body: '{"hello":"world"}' })
    .then(function (r) { return r.text().then(function (t) { report('post', r.status + ':' + t); }); })
    .catch(function (e) { report('post', 'error:' + e.name); });

  // 3. XMLHttpRequest to a local server
  var xhr = new XMLHttpRequest();
  xhr.open('GET', http + '/xhr');
  xhr.onload = function () { report('xhr', xhr.status + ':' + xhr.responseText); };
  xhr.onerror = function () { report('xhr', 'error'); };
  xhr.send();

  // 4. streaming EventSource
  try {
    var es = new EventSource(http + '/events');
    var seen = [];
    es.onmessage = function (ev) {
      seen.push(ev.data);
      if (seen.length === 2) { report('sse', seen.join(',')); es.close(); }
    };
    es.onerror = function () { report('sse', 'error'); es.close(); };
  } catch (e) { report('sse', 'throw'); }

  // 5. redirect on the same server is followed
  fetch(http + '/redirect-same')
    .then(function (r) { return r.text().then(function (t) { report('redirect-same', r.status + ':' + t); }); })
    .catch(function (e) { report('redirect-same', 'error:' + e.name); });

  // 6. redirect to another server is refused
  fetch(http + '/redirect-other')
    .then(function (r) { return r.text().then(function (t) { report('redirect-other', r.status + ':' + t); }); })
    .catch(function (e) { report('redirect-other', 'error:' + e.name); });

  // 7. cookies from the local server must not be kept or sent back
  fetch(http + '/set-cookie')
    .then(function (r) { return r.text(); })
    .then(function () { return fetch(http + '/check-cookie'); })
    .then(function (r) { return r.text(); })
    .then(function (t) { report('cookie', t); })
    .catch(function (e) { report('cookie', 'error:' + e.name); });
})();
</script></body></html>
"""


def parse_args():
    ap = argparse.ArgumentParser()
    ap.add_argument("--https-port-file", required=True)
    ap.add_argument("--http-port-file", required=True)
    ap.add_argument("--other-port-file", required=True)
    ap.add_argument("--cert", required=True)
    ap.add_argument("--key", required=True)
    ap.add_argument("--requests-log", required=True)
    ap.add_argument("--reports-log", required=True)
    return ap.parse_args()


def main():
    args = parse_args()

    def log_req(line):
        with open(args.requests_log, "a", encoding="utf-8") as fh:
            fh.write(line + "\n")

    class TargetHandler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, fmt, *a):
            pass

        def cors(self):
            self.send_header("Access-Control-Allow-Origin", "*")
            self.send_header("Access-Control-Allow-Headers", "X-Reach-Test, Content-Type")
            self.send_header("Access-Control-Allow-Methods", "GET, POST, OPTIONS")

        def do_OPTIONS(self):
            log_req("OPTIONS %s method=%s reqheaders=%s origin=%s" % (
                self.path, self.headers.get("Access-Control-Request-Method"),
                self.headers.get("Access-Control-Request-Headers"),
                self.headers.get("Origin")))
            self.send_response(204)
            self.cors()
            self.send_header("Content-Length", "0")
            self.end_headers()

        def do_GET(self):
            log_req("GET %s cookie=%s origin=%s" % (
                self.path, self.headers.get("Cookie"), self.headers.get("Origin")))
            if self.path == "/fetch":
                body = b"local-fetch-ok"
                self.send_response(200)
                self.cors()
                self.send_header("Content-Type", "text/plain")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
            elif self.path == "/xhr":
                body = b"local-xhr-ok"
                self.send_response(200)
                self.cors()
                self.send_header("Content-Type", "text/plain")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
            elif self.path == "/events":
                self.send_response(200)
                self.cors()
                self.send_header("Content-Type", "text/event-stream")
                self.send_header("Cache-Control", "no-cache")
                self.send_header("Connection", "close")
                self.end_headers()
                self.wfile.write(b"data: first\n\n")
                self.wfile.flush()
                time.sleep(0.8)
                self.wfile.write(b"data: second\n\n")
                self.wfile.flush()
                self.close_connection = True
            elif self.path == "/redirect-same":
                self.send_response(302)
                self.cors()
                self.send_header("Location", "/fetch")
                self.send_header("Content-Length", "0")
                self.end_headers()
            elif self.path == "/redirect-other":
                self.send_response(302)
                self.cors()
                self.send_header("Location", "http://127.0.0.1:%d/elsewhere" % other_port)
                self.send_header("Content-Length", "0")
                self.end_headers()
            elif self.path == "/set-cookie":
                body = b"cookie-set"
                self.send_response(200)
                self.cors()
                self.send_header("Set-Cookie", "reach=secret; Path=/")
                self.send_header("Content-Type", "text/plain")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
            elif self.path == "/check-cookie":
                body = (b"cookie-received" if self.headers.get("Cookie") else b"no-cookie")
                self.send_response(200)
                self.cors()
                self.send_header("Content-Type", "text/plain")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
            else:
                self.send_response(404)
                self.end_headers()

        def do_POST(self):
            length = int(self.headers.get("Content-Length") or 0)
            body = self.rfile.read(length)
            log_req("POST %s body=%s xreach=%s contenttype=%s cookie=%s" % (
                self.path, body.decode("utf-8", "replace"),
                self.headers.get("X-Reach-Test"), self.headers.get("Content-Type"),
                self.headers.get("Cookie")))
            reply = b"local-post-ok"
            self.send_response(200)
            self.cors()
            self.send_header("Content-Type", "text/plain")
            self.send_header("Content-Length", str(len(reply)))
            self.end_headers()
            self.wfile.write(reply)

    class OtherHandler(BaseHTTPRequestHandler):
        def log_message(self, fmt, *a):
            pass

        def do_GET(self):
            log_req("OTHER GET %s" % self.path)
            body = b"other-server"
            self.send_response(200)
            self.send_header("Access-Control-Allow-Origin", "*")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

    class PageHandler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, fmt, *a):
            pass

        def do_GET(self):
            parsed = urlparse(self.path)
            if parsed.path == "/report":
                query = parse_qs(parsed.query)
                with open(args.reports_log, "a", encoding="utf-8") as fh:
                    fh.write("%s=%s\n" % (query.get("kind", [""])[0], query.get("result", [""])[0]))
                self.send_response(204)
                self.send_header("Content-Length", "0")
                self.end_headers()
                return
            if parsed.path == "/page.html":
                body = (PAGE.replace("__HTTP_PORT__", str(http_port))
                            .replace("__OTHER_PORT__", str(other_port))).encode()
                self.send_response(200)
                self.send_header("Content-Type", "text/html; charset=utf-8")
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                self.wfile.write(body)
                return
            self.send_response(404)
            self.send_header("Content-Length", "0")
            self.end_headers()

    httpd = ThreadingHTTPServer(("127.0.0.1", 0), TargetHandler)
    http_port = httpd.server_address[1]
    otherd = ThreadingHTTPServer(("127.0.0.1", 0), OtherHandler)
    other_port = otherd.server_address[1]
    httpsd = ThreadingHTTPServer(("127.0.0.1", 0), PageHandler)
    https_port = httpsd.server_address[1]
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain(args.cert, args.key)
    httpsd.socket = context.wrap_socket(httpsd.socket, server_side=True)
    open(args.http_port_file, "w", encoding="utf-8").write(str(http_port))
    open(args.other_port_file, "w", encoding="utf-8").write(str(other_port))
    open(args.https_port_file, "w", encoding="utf-8").write(str(https_port))
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    threading.Thread(target=otherd.serve_forever, daemon=True).start()
    threading.Thread(target=httpsd.serve_forever, daemon=True).start()
    while True:
        time.sleep(1)


if __name__ == "__main__":
    main()
