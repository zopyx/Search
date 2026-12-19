#!/usr/bin/env python3
"""Drive linux/search-mcp over stdio for the agent UI test.

    agent_mcp_client.py --socket PATH CALLS_JSON

CALLS_JSON is a list of [tool_name, arguments] pairs; each is called in order
on one MCP connection and the answers are printed as one JSON list of
{"isError": bool, "text": str}. Extra arguments (e.g. --client NAME) are
passed on to search-mcp.
"""
import json
import os
import subprocess
import sys
import time


def main():
    args = sys.argv[1:]
    socket_path = None
    calls_text = None
    rest = []
    i = 0
    while i < len(args):
        if args[i] == "--socket" and i + 1 < len(args):
            socket_path = args[i + 1]
            i += 2
        elif args[i] == "--calls" and i + 1 < len(args):
            calls_text = args[i + 1]
            i += 2
        else:
            rest.append(args[i])
            i += 1
    if socket_path is None or calls_text is None:
        print("usage: agent_mcp_client.py --socket PATH --calls JSON [--client NAME]",
              file=sys.stderr)
        return 2
    calls = json.loads(calls_text)
    here = os.path.dirname(os.path.abspath(__file__))
    linux = os.path.dirname(here)
    env = dict(os.environ)
    proc = subprocess.Popen(
        [sys.executable, os.path.join(linux, "search-mcp"), "--socket", socket_path] + rest,
        stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env)

    def send(obj):
        proc.stdin.write(json.dumps(obj) + "\n")
        proc.stdin.flush()

    def read_reply(want_id, timeout):
        deadline = time.time() + timeout
        while time.time() < deadline:
            line = proc.stdout.readline()
            if not line:
                return None
            try:
                msg = json.loads(line)
            except ValueError:
                continue
            if msg.get("id") == want_id:
                return msg
        return None

    results = []
    try:
        send({"jsonrpc": "2.0", "id": 1, "method": "initialize",
              "params": {"protocolVersion": "2024-11-05", "capabilities": {},
                         "clientInfo": {"name": "agent-ui-test", "version": "1"}}})
        read_reply(1, 5)
        send({"jsonrpc": "2.0", "method": "notifications/initialized"})
        for number, (name, arguments) in enumerate(calls, start=2):
            send({"jsonrpc": "2.0", "id": number, "method": "tools/call",
                  "params": {"name": name, "arguments": arguments}})
            answer = read_reply(number, 60)
            if answer is None:
                results.append({"isError": True, "text": "timeout"})
                break
            result = answer.get("result", {})
            text = ""
            content = result.get("content") or []
            if content:
                text = content[0].get("text", "")
            results.append({"isError": bool(result.get("isError")), "text": text})
    finally:
        try:
            proc.stdin.close()
        except OSError:
            pass
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()
    print(json.dumps(results, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    sys.exit(main())
