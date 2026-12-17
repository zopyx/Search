#!/usr/bin/env python3
"""Tiny local HTTP server used by the UI tests: serves /file.bin as an
attachment download and writes the chosen port to the file given as argv[1]."""
import http.server
import socketserver
import sys


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        if self.path.split("?", 1)[0] in ("/file.bin", "/search-notify-test.txt"):
            body = b"Search Linux download notification test\n"
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Disposition", 'attachment; filename="search-notify-test.txt"')
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
        else:
            self.send_response(404)
            self.end_headers()

    def log_message(self, fmt, *args):
        pass


class Server(socketserver.TCPServer):
    allow_reuse_address = True


def main():
    port_file = sys.argv[1]
    with Server(("127.0.0.1", 0), Handler) as server:
        with open(port_file, "w", encoding="utf-8") as f:
            f.write(str(server.server_address[1]))
        server.serve_forever()


if __name__ == "__main__":
    main()
