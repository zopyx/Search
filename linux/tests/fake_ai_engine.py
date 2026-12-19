#!/usr/bin/python3
"""Stand-in for Engine/search-ai-engine.cpp in the tests.

Speaks the same line protocol on stdin/stdout, loads the "model" from
descriptor 3 (as the real engine does), and answers each request in pieces.
Special last-message texts trigger failure paths:
    "__crash__"  exit without an answer (the engine died)
    "__error__"  answer with {"id":n,"error":"The model stopped partway."}
"""
import json
import os
import select
import sys
import time

MODEL_ERROR = None
try:
    with os.fdopen(3, "rb") as model:
        MODEL_OK = bool(model.read(4))
        if not MODEL_OK:
            MODEL_ERROR = "empty"
except OSError as exc:
    MODEL_OK = False
    MODEL_ERROR = repr(exc)


def say(obj):
    sys.stdout.write(json.dumps(obj) + "\n")
    sys.stdout.flush()


if not MODEL_OK:
    say({"error": "The model couldn't be loaded. " + str(MODEL_ERROR)})
    sys.exit(1)

say({"ready": True, "context": 8192})

carry = b""
while True:
    line = sys.stdin.buffer.readline()
    if not line:
        break
    try:
        request = json.loads(line.decode("utf-8"))
    except ValueError:
        continue
    if not isinstance(request, dict) or not isinstance(request.get("id"), int):
        continue
    ident = request["id"]
    messages = request.get("messages") or []
    last = ""
    for message in reversed(messages):
        if isinstance(message, dict) and message.get("role") == "user":
            last = str(message.get("content", ""))
            break
    if last.strip() == "__crash__":
        sys.exit(3)
    if last.strip() == "__error__":
        say({"id": ident, "error": "The model stopped partway."})
        continue
    marker = "My request is:\n"
    if marker in last:
        last = last.split(marker, 1)[1]
    first = last.strip().splitlines()[0] if last.strip() else ""
    answer = "Local answer: " + first[:60]
    stopped = False
    for i in range(0, len(answer), 5):
        say({"id": ident, "piece": answer[i:i + 5]})
        ready, _, _ = select.select([sys.stdin.buffer], [], [], 0.01)
        if ready:
            extra = sys.stdin.buffer.readline()
            if extra:
                try:
                    msg = json.loads(extra.decode("utf-8"))
                except ValueError:
                    msg = {}
                if isinstance(msg, dict) and msg.get("stop") == ident:
                    stopped = True
                    break
                carry += extra
        time.sleep(0.003)
    if stopped:
        say({"id": ident, "done": True, "stopped": True, "prompt_tokens": 1, "tokens": 1})
    else:
        say({"id": ident, "done": True, "stopped": False, "prompt_tokens": 1, "tokens": 1})
