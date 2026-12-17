#!/usr/bin/env python3
"""Local stand-in for an OpenAI-compatible chat endpoint for tests.

Usage: mock_ai.py PORT [LOG_PATH]

POST /v1/chat/completions (any path ending in /chat/completions):
  - streams server-sent events when "stream": true
  - answers plain JSON when "stream": false, or for model "plain"
  - model "http-error" returns HTTP 401 echoing the Authorization value in the
    error message (to prove keys are redacted before they reach the UI/logs)
Never touches the external network. The log holds request metadata and
messages, never an Authorization header value.
"""
import http.server
import json
import sys
import time

port = int(sys.argv[1]) if len(sys.argv) > 1 else 18766
log_path = sys.argv[2] if len(sys.argv) > 2 else None


def make_answer(messages):
    last = ""
    for message in reversed(messages):
        if message.get("role") == "user":
            last = message.get("content", "")
            break
    marker = "My request is:\n"
    if marker in last:
        request = last.split(marker, 1)[1].strip()
    else:
        request = last.strip()
    first = request.splitlines()[0].strip() if request else ""
    if first.lower().startswith("summarize this page"):
        return "Mock summary of the page."
    if first.lower().startswith("write a short draft"):
        return "Mock draft from the page."
    if request.lower().startswith("what is this page about"):
        return "Mock answer: " + first
    if len(first) > 120 or not first:
        return "Mock answer from the local endpoint."
    return "Mock answer: " + first


class Handler(http.server.BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.1"

    def log_message(self, format, *args):
        pass

    def send_json(self, status, payload):
        body = json.dumps(payload).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path == "/health":
            self.send_json(200, {"ok": True})
        else:
            self.send_json(404, {"error": {"message": "not found"}})

    def do_POST(self):
        if not self.path.split("?", 1)[0].endswith("/chat/completions"):
            self.send_json(404, {"error": {"message": "not found"}})
            return
        length = int(self.headers.get("Content-Length", "0"))
        raw = self.rfile.read(length) if length else b"{}"
        try:
            request = json.loads(raw.decode("utf-8"))
        except ValueError:
            self.send_json(400, {"error": {"message": "invalid JSON"}})
            return
        model = request.get("model", "")
        messages = request.get("messages", [])
        stream = bool(request.get("stream", False))
        auth = self.headers.get("Authorization", "")
        if log_path:
            with open(log_path, "a", encoding="utf-8") as log:
                log.write(json.dumps({
                    "path": self.path,
                    "model": model,
                    "stream": stream,
                    "auth_present": bool(auth),
                    "messages": messages,
                }) + "\n")
        if model in ("error", "http-error"):
            said = "The endpoint rejected the request"
            if auth:
                said += " for " + auth
            self.send_json(401, {"error": {"message": said}})
            return
        answer = make_answer(messages)
        if model == "plain" or not stream:
            self.send_json(200, {"choices": [{"message": {"role": "assistant", "content": answer}}]})
            return
        self.send_response(200)
        self.send_header("Content-Type", "text/event-stream")
        self.send_header("Cache-Control", "no-cache")
        self.send_header("Connection", "close")
        self.end_headers()
        pieces = [answer[i:i + 9] for i in range(0, len(answer), 9)] or [""]
        for piece in pieces:
            event = {"choices": [{"delta": {"content": piece}}]}
            line = ("data: " + json.dumps(event) + "\n\n").encode("utf-8")
            self.wfile.write(line)
            self.wfile.flush()
            time.sleep(0.015)
        self.wfile.write(b"data: [DONE]\n\n")
        self.wfile.flush()
        self.close_connection = True


if __name__ == "__main__":
    http.server.HTTPServer(("127.0.0.1", port), Handler).serve_forever()
