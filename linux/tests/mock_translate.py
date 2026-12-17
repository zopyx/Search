#!/usr/bin/env python3
"""Local stand-in for Google's gtx translate endpoint for UI tests.

Usage: mock_translate.py PORT [LOG_PATH]
Answers /translate_a/single with the Google-shaped JSON array, prefixing the
translated text with "[<target>] ". Never touches the external network.
"""
import http.server
import json
import sys
import urllib.parse

port = int(sys.argv[1]) if len(sys.argv) > 1 else 18765
log_path = sys.argv[2] if len(sys.argv) > 2 else None


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        parsed = urllib.parse.urlparse(self.path)
        query = urllib.parse.parse_qs(parsed.query)
        if parsed.path != "/translate_a/single" or "q" not in query:
            self.send_response(404)
            self.end_headers()
            return
        target = query.get("tl", ["en"])[0]
        text = query.get("q", [""])[0]
        if log_path:
            with open(log_path, "a", encoding="utf-8") as log:
                log.write(json.dumps({"path": self.path, "tl": target, "q": text}) + "\n")
        translated = "[" + target + "] " + text
        response = [[[translated, text, None, None, 10]], None, "en"]
        body = json.dumps(response).encode("utf-8")
        self.send_response(200)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def log_message(self, format, *args):
        pass


http.server.HTTPServer(("127.0.0.1", port), Handler).serve_forever()
