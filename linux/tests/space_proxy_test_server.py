#!/usr/bin/env python3
"""Local servers for the per-space proxy UI test (tests/ui_space_proxy_xvfb.sh).

  --mode origin   the page server (direct)
  --mode proxy    an HTTP proxy: requests arrive as absolute URIs and are
                  answered here, so every hit is proof of the route taken

Every response names the server in <title> and logs the request to --log.
"""
import argparse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--mode", choices=["origin", "proxy"], required=True)
    ap.add_argument("--name", required=True)
    ap.add_argument("--port-file", required=True)
    ap.add_argument("--log", required=True)
    args = ap.parse_args()
    name = args.name

    class Handler(BaseHTTPRequestHandler):
        protocol_version = "HTTP/1.1"

        def log_message(self, format, *args):  # noqa: A002 - base class signature
            pass

        def do_GET(self):
            with open(args.log, "a", encoding="utf-8") as fh:
                fh.write("GET %s\n" % self.path)
            body = ("<!doctype html><html><head><title>%s</title></head>"
                    "<body><h1>%s</h1><p>%s</p></body></html>" % (name, name, self.path)).encode()
            self.send_response(200)
            self.send_header("Content-Type", "text/html; charset=utf-8")
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.end_headers()
            self.wfile.write(body)

    server = ThreadingHTTPServer(("0.0.0.0", 0), Handler)
    with open(args.port_file, "w", encoding="utf-8") as fh:
        fh.write(str(server.server_address[1]))
    server.serve_forever()


if __name__ == "__main__":
    main()
