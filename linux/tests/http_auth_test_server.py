#!/usr/bin/env python3
"""Local test servers for the Linux HTTP auth, proxy auth and captive
portal UI test. No external network is used.

  basic  -- 401 Basic realm="Search Test" until alice/S3cret!Test is sent
  proxy  -- 407 Proxy Basic realm="Search Proxy" until bob/ProxyPass1 is sent
  portal -- /hotspot-detect.html redirects to /login
"""
import argparse
import base64
import os
import sys
import threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

BASIC_USER = "alice"
BASIC_PASS = "S3cret!Test"
PROXY_USER = "bob"
PROXY_PASS = "ProxyPass1"


def expected():
    return "Basic " + base64.b64encode(f"{BASIC_USER}:{BASIC_PASS}".encode()).decode()


def expected_proxy():
    return "Basic " + base64.b64encode(f"{PROXY_USER}:{PROXY_PASS}".encode()).decode()


class Handler(BaseHTTPRequestHandler):
    mode = "basic"
    log_path = None
    protocol_version = "HTTP/1.1"

    def log_message(self, format, *args):  # noqa: A002 - base class signature
        line = "%s %s" % (self.address_string(), format % args)
        if self.log_path:
            try:
                with open(self.log_path, "a", encoding="utf-8") as fh:
                    fh.write(line + "\n")
            except OSError:
                pass

    def _send(self, status, body, headers=None, content_type="text/html; charset=utf-8"):
        data = body.encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        for key, value in (headers or {}).items():
            self.send_header(key, value)
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        if self.mode == "basic":
            if self.headers.get("Authorization") == expected():
                self._send(200, "<!doctype html><title>Auth OK</title>"
                                "<h1>Auth OK</h1><p>Signed in as alice.</p>")
            else:
                self._send(401, "<!doctype html><title>Auth Denied</title>"
                                "<h1>Auth Denied</h1><p>Authentication required.</p>",
                           {"WWW-Authenticate": 'Basic realm="Search Test"'})
            return
        if self.mode == "proxy":
            if self.headers.get("Proxy-Authorization") == expected_proxy():
                self._send(200, "<!doctype html><title>Proxy OK</title>"
                                "<h1>Proxy OK</h1><p>Signed in through the proxy as bob.</p>")
            else:
                self._send(407, "<!doctype html><title>Proxy Denied</title>"
                                "<h1>Proxy Denied</h1><p>Proxy authentication required.</p>",
                           {"Proxy-Authenticate": 'Basic realm="Search Proxy"'})
            return
        if self.mode == "portal":
            path = self.path.split("?", 1)[0]
            if path == "/hotspot-detect.html":
                port = self.server.server_address[1]
                self._send(302, "", {"Location": f"http://127.0.0.1:{port}/login"})
            elif path == "/login":
                self._send(200, "<!doctype html><title>Captive Portal Login</title>"
                                "<h1>Captive Portal Login</h1><p>Sign in to Wi-Fi.</p>")
            else:
                self._send(404, "<!doctype html><title>Not Found</title>")
            return
        self._send(404, "<!doctype html><title>Not Found</title>")


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--mode", choices=["basic", "proxy", "portal"], required=True)
    parser.add_argument("--port", type=int, default=0)
    parser.add_argument("--port-file", default=None)
    parser.add_argument("--log", default=None)
    args = parser.parse_args()

    Handler.mode = args.mode
    Handler.log_path = args.log
    server = ThreadingHTTPServer(("127.0.0.1", args.port), Handler)
    port = server.server_address[1]
    if args.port_file:
        tmp = args.port_file + ".tmp"
        with open(tmp, "w", encoding="utf-8") as fh:
            fh.write(str(port))
        os.replace(tmp, args.port_file)
    print(port, flush=True)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == "__main__":
    main()
