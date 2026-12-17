#!/usr/bin/env python3
"""Runs build/test_ai with SEARCH_AI_TEST_ENDPOINT against tests/mock_ai.py.

Usage: test_ai_http.py PATH_TO_TEST_AI
"""
import os
import socket
import subprocess
import sys
import time
import urllib.request

HERE = os.path.dirname(os.path.abspath(__file__))


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    port = s.getsockname()[1]
    s.close()
    return port


def main():
    if len(sys.argv) != 2:
        print("usage: test_ai_http.py TEST_AI_BINARY", file=sys.stderr)
        return 2
    binary = sys.argv[1]
    port = free_port()
    server = subprocess.Popen([sys.executable, os.path.join(HERE, "mock_ai.py"), str(port)])
    try:
        deadline = time.time() + 5
        while time.time() < deadline:
            try:
                with urllib.request.urlopen("http://127.0.0.1:%d/health" % port, timeout=0.5) as r:
                    if r.status == 200:
                        break
            except Exception:
                time.sleep(0.05)
        else:
            print("mock_ai server did not start", file=sys.stderr)
            return 1
        env = dict(os.environ)
        env["SEARCH_AI_TEST_ENDPOINT"] = "http://127.0.0.1:%d/v1" % port
        result = subprocess.run([binary], env=env)
        if result.returncode != 0:
            return result.returncode
        print("ai http: all passed")
        return 0
    finally:
        server.terminate()
        try:
            server.wait(timeout=3)
        except subprocess.TimeoutExpired:
            server.kill()


if __name__ == "__main__":
    sys.exit(main())
