#!/usr/bin/env python3
"""Local HTTP server for the mailto/webmail UI test.

Serves /page with a mailto: link at a fixed position (the test clicks it at
300,110) and answers any /compose request with a small page while logging
every request path to the file given as argv[2]. Writes the chosen port to
argv[1].
"""
import http.server
import socketserver
import sys
import urllib.parse

PAGE = """<!DOCTYPE html><html><head><title>Mailto Test</title><style>
body{margin:0;font:24px sans-serif;background:#eef6ff}
#lk{position:absolute;left:40px;top:70px;padding:12px 18px;background:#dbeafe;display:inline-block}
</style></head><body>
<a id="lk" href="mailto:link@example.com?subject=From%20Link&body=Click%20Body">Write mail</a>
<p style="position:absolute;left:40px;top:180px">Mailto link test page.</p>
</body></html>
"""

COMPOSE = """<!DOCTYPE html><html><head><title>Compose</title></head>
<body><h1>Compose</h1><p id="target">Webmail compose page</p></body></html>
"""


class Handler(http.server.BaseHTTPRequestHandler):
    log_path = None

    def do_GET(self):
        path = self.path
        with open(self.log_path, "a", encoding="utf-8") as log:
            log.write(path + "\n")
        if urllib.parse.urlsplit(path).path == "/page":
            body = PAGE.encode("utf-8")
            content_type = "text/html; charset=utf-8"
        elif urllib.parse.urlsplit(path).path == "/compose":
            body = COMPOSE.encode("utf-8")
            content_type = "text/html; charset=utf-8"
        else:
            body = b"not found\n"
            content_type = "text/plain"
        self.send_response(200)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, fmt, *args):
        pass


class Server(socketserver.TCPServer):
    allow_reuse_address = True


def main():
    port_file = sys.argv[1]
    Handler.log_path = sys.argv[2]
    open(Handler.log_path, "w", encoding="utf-8").close()
    with Server(("127.0.0.1", 0), Handler) as server:
        with open(port_file, "w", encoding="utf-8") as f:
            f.write(str(server.server_address[1]))
        server.serve_forever()


if __name__ == "__main__":
    main()
