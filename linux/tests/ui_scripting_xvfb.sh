#!/bin/bash
# Xvfb UI test for the read-only scripting API (the Linux counterpart of the
# AppleScript dictionary): tunring Settings on opens Script/script.sock (0700
# folder, 0600 socket); linux/search-script lists windows, tabs, space and
# profile, never lists a private tab (and reports no current tab/space/profile
# while one is in front), and switches the profile in front.
#
#   make -C linux && ./tests/ui_scripting_xvfb.sh
set -euo pipefail

export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_SCRIPTING_DISPLAY:-:62}"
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

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-scripting-ui.XXXXXX")"
http_pid=""
xvfb_pid=""
app_pid=""
cleanup() {
    set +e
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
scripting-enabled=true
EOF
cat > "$WORK/config/search-linux/profiles.ini" <<EOF
[general]
active=personal
count=2
[profile0]
id=personal
name=Personal
[profile1]
id=work
name=Work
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

DISPLAY=":$DISPLAY_NAME" GDK_BACKEND=x11 \
    XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \
    "$LINUX/search" "http://127.0.0.1:$HTTP_PORT/ai_test_page.html" >"$WORK/app.log" 2>&1 &
app_pid=$!

xdo() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" "$@"; }
fail() { echo "FAIL: $*" >&2; exit 1; }
SCRIPT="$LINUX/search-script"
SOCK="$WORK/config/search-linux/Script/script.sock"

WID=""
for _ in $(seq 1 100); do
    WID="$(xdo search --onlyvisible --name '^AI Test Page$' 2>/dev/null | head -1 || true)"
    [ -n "$WID" ] && break
    sleep 0.2
done
[ -n "$WID" ] || { echo "FAIL: browser window did not appear" >&2; cat "$WORK/app.log" >&2 || true; exit 1; }
xdo windowfocus --sync "$WID" || true
sleep 0.5

[ -S "$SOCK" ] || fail "scripting socket was not created"
MODE="$(stat -c %a "$SOCK")"; [ "$MODE" = "600" ] || fail "socket mode $MODE, want 600"
DIRMODE="$(stat -c %a "$(dirname "$SOCK")")"; [ "$DIRMODE" = "700" ] || fail "socket folder mode $DIRMODE, want 700"

# 1. Windows, tabs, space and profile through the CLI.
"$SCRIPT" --socket "$SOCK" --json windows > "$WORK/windows.json"
python3 - "$WORK/windows.json" <<'PY'
import json, sys
data = json.load(open(sys.argv[1]))
windows = data["windows"]
assert len(windows) == 1, windows
w = windows[0]
assert w["id"] == 1 and w["profile"] == "Personal", w
assert w["current_tab"] == 0, w
assert isinstance(w["space"], str) and w["space"], w
assert len(w["tabs"]) == 1, w["tabs"]
assert "ai_test_page.html" in w["tabs"][0]["url"], w["tabs"][0]
assert w["tabs"][0]["name"] == "AI Test Page", w["tabs"][0]
PY

"$SCRIPT" --socket "$SOCK" tabs | grep -q "ai_test_page.html" || fail "tabs output missing the page"
"$SCRIPT" --socket "$SOCK" current-tab | grep -q "ai_test_page.html" || fail "current-tab output missing the page"
"$SCRIPT" --socket "$SOCK" current-profile | grep -qx "Personal" || fail "current-profile wrong"
"$SCRIPT" --socket "$SOCK" profiles > "$WORK/profiles.txt"
grep -q "^work	Work$" "$WORK/profiles.txt" || fail "profiles list missing Work: $(cat "$WORK/profiles.txt")"

# 2. A private tab in front: never listed, and the window reports no current
#    tab, space or profile.
xdo key ctrl+shift+n
sleep 1.2
"$SCRIPT" --socket "$SOCK" --json windows > "$WORK/windows_private.json"
python3 - "$WORK/windows_private.json" <<'PY'
import json, sys
w = json.load(open(sys.argv[1]))["windows"][0]
assert len(w["tabs"]) == 1, w["tabs"]
assert all("ai_test_page.html" in t["url"] for t in w["tabs"]), w["tabs"]
assert w["current_tab"] is None and w["space"] is None and w["profile"] is None, w
PY
"$SCRIPT" --socket "$SOCK" current-profile | grep -qx "missing value" || fail "current-profile should be missing with a private tab in front"
xdo key ctrl+w
sleep 0.8

# 3. Switching the profile in front opens its window.
"$SCRIPT" --socket "$SOCK" set-current-profile Work | grep -qx "Work" || fail "set-current-profile failed"
sleep 1.0
"$SCRIPT" --socket "$SOCK" --json windows > "$WORK/windows_work.json"
python3 - "$WORK/windows_work.json" <<'PY'
import json, sys
windows = json.load(open(sys.argv[1]))["windows"]
assert any(w["profile"] == "Work" for w in windows), windows
PY
"$SCRIPT" --socket "$SOCK" set-current-profile "No Such" >/dev/null 2>&1 && fail "unknown profile should fail"
grep -q '^scripting-enabled=true$' "$WORK/config/search-linux/settings.ini" || fail "scripting setting lost"

echo "scripting UI: all passed"
