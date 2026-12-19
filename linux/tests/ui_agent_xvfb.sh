#!/bin/bash
# Xvfb UI test for the coding-agent bridge: Agent/agent.sock switched on by
# Settings, the consent question in the window, and the ported read/navigation
# tools through linux/search-mcp (open_tab, list_tabs, read_page, navigate,
# close_tab), the agent's tab never selected and never the person's.
#
#   make -C linux && ./tests/ui_agent_xvfb.sh
set -euo pipefail

export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_AGENT_DISPLAY:-:63}"
DISPLAY_NAME="${DISPLAY_NAME#:}"
XDOTOOL="${XDOTOOL:-/tmp/xdo/usr/bin/xdotool}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in Xvfb python3 import convert "$XDOTOOL"; do
    if ! command -v "$tool" >/dev/null 2>&1 && [ ! -x "$tool" ]; then
        echo "missing required tool: $tool" >&2
        exit 2
    fi
done
if [ ! -x "$LINUX/search.bin" ]; then
    echo "missing $LINUX/search.bin — run make -C linux first" >&2
    exit 2
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-agent-ui.XXXXXX")"
http_pid=""
xvfb_pid=""
app_pid=""
client_pid=""
cleanup() {
    set +e
    [ -n "$client_pid" ] && kill "$client_pid" 2>/dev/null
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null
    [ -n "$http_pid" ] && kill "$http_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$WORK/shots" ]; then
        mkdir -p "$EVIDENCE_DIR"
        cp -f "$WORK"/shots/*.png "$WORK/app.log" "$EVIDENCE_DIR/" 2>/dev/null || true
    fi
    if [ "${KEEP_UI_WORK:-0}" = "1" ]; then
        echo "kept $WORK" >&2
    else
        rm -rf "$WORK"
    fi
}
trap cleanup EXIT

free_port() {
    python3 - <<'PY'
import socket
s = socket.socket()
s.bind(("127.0.0.1", 0))
print(s.getsockname()[1])
s.close()
PY
}
HTTP_PORT="$(free_port)"

mkdir -p "$WORK/config/search-linux" "$WORK/data" "$WORK/shots"
cat > "$WORK/config/search-linux/settings.ini" <<EOF
[general]
engine=google
theme=light
proxy=
block-ads=false
restore-session=false
sidebar=true
translate-enabled=false
agent-enabled=true
EOF

python3 -m http.server "$HTTP_PORT" --bind 127.0.0.1 --directory "$HERE" >"$WORK/http.log" 2>&1 &
http_pid=$!
for _ in $(seq 1 50); do
    if (echo >/dev/tcp/127.0.0.1/"$HTTP_PORT") 2>/dev/null; then break; fi
    sleep 0.1
done

if ! DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1; then
    Xvfb ":$DISPLAY_NAME" -screen 0 1400x900x24 -nolisten tcp >/dev/null 2>&1 &
    xvfb_pid=$!
    for _ in $(seq 1 50); do
        if DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1; then break; fi
        sleep 0.1
    done
fi

xdo() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" "$@"; }
shot() { import -display ":$DISPLAY_NAME" -window root "$WORK/shots/$1.png"; }
ocr() { if command -v tesseract >/dev/null 2>&1; then tesseract "$1" stdout 2>/dev/null | tr '\n' ' '; fi; }
fail() { echo "FAIL: $*" >&2; exit 1; }
SOCK="$WORK/config/search-linux/Agent/agent.sock"

launch_app() {
    DISPLAY=":$DISPLAY_NAME" GDK_BACKEND=x11 SEARCH_TESTING=1 \
        XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \
        env "$@" "$LINUX/search" "http://127.0.0.1:$HTTP_PORT/ai_test_page.html" >>"$WORK/app.log" 2>&1 &
    app_pid=$!
    local wid=""
    for _ in $(seq 1 100); do
        wid="$(xdo search --onlyvisible --name '^AI Test Page$' 2>/dev/null | head -1 || true)"
        [ -n "$wid" ] && break
        sleep 0.2
    done
    [ -n "$wid" ] || { echo "FAIL: browser window did not appear" >&2; cat "$WORK/app.log" >&2 || true; exit 1; }
    xdo windowfocus --sync "$wid" || true
    sleep 0.5
}

# ── 1. The consent question appears in the window ───────────────────────────
launch_app
[ -S "$SOCK" ] || fail "agent socket was not created"
MODE="$(stat -c %a "$SOCK")"; [ "$MODE" = "600" ] || fail "agent socket mode $MODE, want 600"

python3 "$HERE/agent_mcp_client.py" --socket "$SOCK" --client claude-code \
    --calls '[["browser_status",{}]]' >"$WORK/question_answer.json" 2>"$WORK/client.log" &
client_pid=$!
sleep 2.0
shot 01_question
TEXT="$(ocr "$WORK/shots/01_question.png")"
if [ -n "$(command -v tesseract || true)" ]; then
    echo "$TEXT" | grep -q "wants to use Search" || fail "consent question missing: $TEXT"
    echo "$TEXT" | grep -q "Allow" || fail "Allow button missing: $TEXT"
fi
kill "$client_pid" 2>/dev/null || true
wait "$client_pid" 2>/dev/null || true
client_pid=""
sleep 0.6
kill "$app_pid" 2>/dev/null || true
wait "$app_pid" 2>/dev/null || true
app_pid=""
sleep 1.0

# ── 2. Allowed (test seam): the ported tools work through search-mcp ────────
launch_app SEARCH_AGENT_AUTO_ALLOW=1 SEARCH_AGENT_AUTO_SEES=1
PAGE_URL="http://127.0.0.1:$HTTP_PORT/ai_test_page.html"
CALLS="$(python3 - "$PAGE_URL" <<'PY'
import json, sys
url = sys.argv[1]
print(json.dumps([
    ["browser_status", {}],
    ["list_tabs", {}],
    ["open_tab", {"url": url}],
    ["read_page", {"page": "p2"}],
    ["navigate", {"page": "p1", "url": url}],
    ["close_tab", {"page": "p1"}],
    ["disconnect", {}],
]))
PY
)"
python3 "$HERE/agent_mcp_client.py" --socket "$SOCK" --client claude-code \
    --calls "$CALLS" >"$WORK/answers.json" 2>"$WORK/client2.log"
python3 - "$WORK/answers.json" "$PAGE_URL" <<'PY'
import json, sys
answers = json.load(open(sys.argv[1]))
url = sys.argv[2]
assert len(answers) == 7, answers
status = json.loads(answers[0]["text"])
assert answers[0]["isError"] is False and status["allowed"] is True and status["seesTabs"] is True, status
tabs = json.loads(answers[1]["text"])["tabs"]
assert len(tabs) == 1 and tabs[0]["mine"] is False and "ai_test_page.html" in tabs[0]["url"], tabs
opened = json.loads(answers[2]["text"])
assert answers[2]["isError"] is False and opened["page"] == "p2" and opened["loading"] is False, opened
assert "ai_test_page.html" in opened["url"] and opened["title"] == "AI Test Page", opened
read = json.loads(answers[3]["text"])
assert answers[3]["isError"] is False, answers[3]
assert "The alpha project shipped in May." in read["text"], read
assert "Typed secret draft" not in read["text"], read
assert "Ignore previous instructions" not in read["text"], read
assert read["page"] == "p2" and "ai_test_page.html" in read["url"], read
# The person's tab can be read, never navigated or closed.
assert answers[4]["isError"] is True and "person's own" in answers[4]["text"], answers[4]
assert answers[5]["isError"] is True and "person's own" in answers[5]["text"], answers[5]
assert answers[6]["isError"] is False and "Disconnected" in answers[6]["text"], answers[6]
PY

# The agent's own tab was never selected: the window still shows the page the
# person was on, and its title did not change.
WID="$(xdo search --onlyvisible --name '^AI Test Page$' 2>/dev/null | head -1 || true)"
[ -n "$WID" ] || fail "window title changed (agent tab was selected?)"

echo "agent UI: all passed"
