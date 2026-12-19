#!/usr/bin/env python3
"""Tests linux/search-mcp over stdio against tests/mock_ai.py.

Runs from `make -C linux test`. No external network; temp settings file.
"""
import json
import os
import socket
import subprocess
import sys
import tempfile
import time
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))
LINUX = os.path.dirname(HERE)
MOCK = os.path.join(HERE, "mock_ai.py")
MCP = os.path.join(LINUX, "search-mcp")


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


def wait_health(port):
    deadline = time.time() + 5
    while time.time() < deadline:
        try:
            with urllib.request.urlopen("http://127.0.0.1:%d/health" % port, timeout=0.5) as r:
                if r.status == 200:
                    return True
        except Exception:
            time.sleep(0.05)
    return False


def run_mcp(settings, lines, env_extra=None):
    env = dict(os.environ)
    env.pop("SEARCH_AI_KEY", None)
    if env_extra:
        env.update(env_extra)
    proc = subprocess.run(
        [sys.executable, MCP, "--settings", settings],
        input="\n".join(json.dumps(line) for line in lines) + "\n",
        capture_output=True, text=True, timeout=20, env=env,
    )
    if proc.returncode != 0:
        raise AssertionError("search-mcp exited %d: %s" % (proc.returncode, proc.stderr))
    out = [json.loads(line) for line in proc.stdout.splitlines() if line.strip()]
    return out, proc


def main():
    port = free_port()
    tmp = tempfile.mkdtemp(prefix="search-mcp-test-")
    log_path = os.path.join(tmp, "mock.log")
    settings = os.path.join(tmp, "settings.ini")
    with open(settings, "w", encoding="utf-8") as f:
        f.write("[general]\nengine=google\nai-enabled=true\n")
        f.write("ai-endpoint=http://127.0.0.1:%d/v1\n" % port)
        f.write("ai-model=mock\n")
    original = open(settings, encoding="utf-8").read()

    server = subprocess.Popen([sys.executable, MOCK, str(port), log_path])
    try:
        assert wait_health(port), "mock_ai server did not start"
        lines = [
            {"jsonrpc": "2.0", "id": 1, "method": "initialize",
             "params": {"protocolVersion": "2024-11-05", "capabilities": {},
                        "clientInfo": {"name": "test", "version": "1"}}},
            {"jsonrpc": "2.0", "method": "notifications/initialized"},
            {"jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {}},
            {"jsonrpc": "2.0", "id": 3, "method": "tools/call",
             "params": {"name": "ai_status", "arguments": {}}},
            {"jsonrpc": "2.0", "id": 4, "method": "tools/call",
             "params": {"name": "ai_summarize",
                        "arguments": {"page_text": "The alpha project shipped in May.",
                                      "page_title": "Alpha", "page_url": "https://example.com/a?token=secret"}}},
            {"jsonrpc": "2.0", "id": 5, "method": "tools/call",
             "params": {"name": "ai_ask",
                        "arguments": {"question": "What is this page about?",
                                      "page_text": "The alpha project shipped in May."}}},
            {"jsonrpc": "2.0", "id": 6, "method": "tools/call",
             "params": {"name": "ai_draft", "arguments": {"page_text": "Notes for a draft."}}},
            {"jsonrpc": "2.0", "id": 7, "method": "no/such/method", "params": {}},
        ]
        out, _ = run_mcp(settings, lines)
        by_id = {item.get("id"): item for item in out}
        assert by_id[1]["result"]["capabilities"]["tools"] is not None, by_id[1]
        assert by_id[1]["result"]["serverInfo"]["name"] == "search-linux-mcp", by_id[1]
        names = [tool["name"] for tool in by_id[2]["result"]["tools"]]
        expected = ["ai_status", "ai_ask", "ai_summarize", "ai_draft", "browser_status", "list_tabs",
                    "open_tab", "read_page", "navigate", "back", "forward", "close_tab", "disconnect"]
        assert names == expected, names
        status = json.loads(by_id[3]["result"]["content"][0]["text"])
        assert status["enabled"] is True and status["model"] == "mock", status
        assert status["local"] is True and status["key_present"] is False, status
        assert "key" not in status or status.get("key") is None, status
        summary = by_id[4]["result"]
        assert summary["isError"] is False, summary
        assert summary["content"][0]["text"] == "Mock summary of the page.", summary
        draft = by_id[6]["result"]
        assert draft["isError"] is False and draft["content"][0]["text"] == "Mock draft from the page.", draft
        ask = by_id[5]["result"]
        assert ask["isError"] is False, ask
        assert ask["content"][0]["text"] == "Mock answer: What is this page about?", ask
        assert by_id[7]["error"]["code"] == -32601, by_id[7]

        # The prompt carried the page text fenced as website content, never
        # the address's query token (which was stripped before sending).
        rows = [json.loads(line) for line in open(log_path, encoding="utf-8")]
        assert rows, "mock server saw no requests"
        summarize_prompt = rows[0]["messages"][-1]["content"]
        assert "The alpha project shipped in May." in summarize_prompt, summarize_prompt
        assert "<page-" in summarize_prompt and "</page-" in summarize_prompt, summarize_prompt
        assert "token=secret" not in summarize_prompt, summarize_prompt
        assert rows[0]["auth_present"] is False, rows[0]

        # A key is sent in the Authorization header, never in the prompt or
        # output, and any echo of it in an error is redacted.
        secret = "super-secret-key-98765"
        with open(settings, "w", encoding="utf-8") as f:
            f.write("[general]\nengine=google\nai-enabled=true\n")
            f.write("ai-endpoint=http://127.0.0.1:%d/v1\n" % port)
            f.write("ai-model=error\n")
        out2, proc2 = run_mcp(settings, [
            {"jsonrpc": "2.0", "id": 1, "method": "tools/call",
             "params": {"name": "ai_ask", "arguments": {"question": "Hi", "page_text": "Text"}}},
            {"jsonrpc": "2.0", "id": 2, "method": "tools/call",
             "params": {"name": "ai_status", "arguments": {}}},
        ], {"SEARCH_AI_KEY": secret})
        by_id2 = {item.get("id"): item for item in out2}
        err_text = by_id2[1]["result"]["content"][0]["text"]
        assert by_id2[1]["result"]["isError"] is True, by_id2[1]
        assert secret not in err_text, err_text
        assert "[redacted]" in err_text, err_text
        assert secret not in proc2.stdout and secret not in proc2.stderr
        status2 = json.loads(by_id2[2]["result"]["content"][0]["text"])
        assert status2["key_present"] is True and secret not in json.dumps(status2), status2
        rows2 = [json.loads(line) for line in open(log_path, encoding="utf-8")]
        assert rows2[-1]["auth_present"] is True, rows2[-2:]
        assert secret not in json.dumps(rows2), "key leaked into mock log"
        assert "super-secret-key" not in open(settings, encoding="utf-8").read()
    finally:
        server.terminate()
        try:
            server.wait(timeout=3)
        except subprocess.TimeoutExpired:
            server.kill()

    print("search-mcp: all passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
