#!/usr/bin/env python3
"""Tests ai_engine's pinned model download against a local HTTP server.

    test_ai_engine_http.py BUILD/test_ai_engine

Serves a tiny stand-in model, runs the engine test's --download mode with the
right size and SHA-256 (accepted, kept and the fake engine starts), then with
a wrong SHA-256 (refused, partial file removed) and a missing path (HTTP 404).
No external network is used.
"""
import hashlib
import http.server
import os
import socket
import subprocess
import sys
import tempfile
import threading

BODY = b"GGUF-TINY-TEST-MODEL-0123456789"


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, *args):
        pass

    def do_GET(self):
        if self.path == "/model.gguf":
            self.send_response(200)
            self.send_header("Content-Type", "application/octet-stream")
            self.send_header("Content-Length", str(len(BODY)))
            self.end_headers()
            self.wfile.write(BODY)
        else:
            self.send_response(404)
            self.send_header("Content-Length", "0")
            self.end_headers()


def main():
    if len(sys.argv) < 2:
        print("usage: test_ai_engine_http.py BUILD/test_ai_engine", file=sys.stderr)
        return 2
    binary = sys.argv[1]
    fake = os.path.join(os.path.dirname(os.path.abspath(__file__)), "fake_ai_engine.py")
    server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
    port = server.server_port
    thread = threading.Thread(target=server.serve_forever, daemon=True)
    thread.start()
    env = dict(os.environ)
    env["SEARCH_FAKE_ENGINE"] = fake
    base = "http://127.0.0.1:%d" % port
    sha = hashlib.sha256(BODY).hexdigest()
    try:
        proc = subprocess.run([binary, "--download", base + "/model.gguf", str(len(BODY)), sha],
                              capture_output=True, text=True, timeout=30, env=env)
        assert proc.returncode == 0, proc.stdout + proc.stderr
        proc = subprocess.run([binary, "--download", base + "/model.gguf", str(len(BODY)), "bad"],
                              capture_output=True, text=True, timeout=30, env=env)
        assert proc.returncode == 0, proc.stdout + proc.stderr
        proc = subprocess.run([binary, "--download", base + "/missing.gguf", str(len(BODY)), "missing"],
                              capture_output=True, text=True, timeout=30, env=env)
        assert proc.returncode == 0, proc.stdout + proc.stderr
    finally:
        server.shutdown()
        server.server_close()
    print("ai_engine download: all passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
