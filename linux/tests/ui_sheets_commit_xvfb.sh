#!/bin/bash
# Xvfb UI test for Google Sheets cell edits committed with Return (issue #20):
#
# The issue reports an "An error occurred" card in Google Sheets after Return
# in a cell, with a console line "XMLHttpRequest cannot load .../bind?... due
# to access control checks". That message is WebKit's AccessControl error
# (e.g. a content-blocker block, see CachedResourceLoader.cpp's "Resource
# blocked by content blocker"). This test drives the same request shape from
# a Sheets-like page in the real app:
#
#  1. default settings (ad-block on, every page script injected): typing in a
#     contenteditable cell and pressing Return sends the same-origin XHR
#     POST .../spreadsheets/d/<id>/bind?...&cross=false&...&TYPE=xmlhttp and
#     it reaches the server with 200 — nothing in the port intercepts Return
#     or the request.
#  2. with a custom filter rule matching the XHR (custom-filters.txt "/bind?"),
#     the same Return leaves the request blocked before it reaches the server
#     (XHR error, nothing in the access log) — the content-blocker failure
#     mode. The built-in lists never match Google's editors (see
#     linux/README.md § "Google Sheets").
#
# Runs on a private X display (:169 by default) without touching the desktop.
#
#   make -C linux && ./tests/ui_sheets_commit_xvfb.sh
#
# Needs Xvfb, /tmp/xdo/usr/bin/xdotool (or XDOTOOL=...), ImageMagick import,
# python3 (local test server) and dbus-run-session.
set -euo pipefail

# The page's status text is English; pin the language so a German desktop
# locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:169}"
XDOTOOL="${XDOTOOL:-/tmp/xdo/usr/bin/xdotool}"
DISPLAY_NAME="${DISPLAY_NAME#:}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in Xvfb python3 import "$XDOTOOL" dbus-run-session; do
    if ! command -v "$tool" >/dev/null 2>&1 && [ ! -x "$tool" ]; then
        echo "missing required tool: $tool" >&2
        exit 2
    fi
done
if [ ! -x "$LINUX/search.bin" ]; then
    echo "missing $LINUX/search.bin — run make -C linux first" >&2
    exit 2
fi

# Private session bus so the app never forwards to another UI test's instance.
if [ "${SEARCH_SHEETS_UI_DBUS:-0}" != "1" ]; then
    export SEARCH_SHEETS_UI_DBUS=1
    exec dbus-run-session -- bash "$HERE/$(basename "$0")" "$@"
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-sheets-ui.XXXXXX")"
export XDG_RUNTIME_DIR="$WORK/runtime"
mkdir -p "$XDG_RUNTIME_DIR" "$WORK/config/search-linux" "$WORK/data" "$WORK/www"
chmod 700 "$XDG_RUNTIME_DIR"
LOG="$WORK/requests.log"
: > "$LOG"
xvfb_pid=""
http_pid=""
app_pid=""

Xdo() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" "$@"; }

cleanup() {
    set +e
    [ -n "$app_pid" ] && kill -KILL "$app_pid" 2>/dev/null
    [ -n "$http_pid" ] && kill -KILL "$http_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill -KILL "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$WORK/shots" ]; then
        mkdir -p "$EVIDENCE_DIR"
        cp -f "$WORK"/shots/*.png "$EVIDENCE_DIR"/ 2>/dev/null || true
        cp -f "$WORK/app.log" "$EVIDENCE_DIR"/ 2>/dev/null || true
    fi
    [ "${KEEP_UI_WORK:-0}" = "1" ] && echo "kept $WORK" >&2
    rm -rf "$WORK"
}
trap cleanup EXIT

fail() {
    echo "FAIL: $*" >&2
    echo "--- requests ---" >&2
    cat "$LOG" >&2 || true
    echo "--- app.log ---" >&2
    tail -20 "$WORK/app.log" >&2 || true
    exit 1
}

# ── test page and request log server ────────────────────────────────────────
cat > "$WORK/www/sheet.html" <<'EOF'
<!DOCTYPE html>
<html><head><meta charset="utf-8"><title>Sheets-like probe</title>
<style>
  body { margin: 0; font: 16px sans-serif; background: #fff; }
  #grid { position: absolute; left: 40px; top: 80px; width: 600px; border: 1px solid #888; }
  .cell { width: 300px; height: 90px; border: 1px solid #bbb; padding: 8px; box-sizing: border-box; outline: none; }
  #status { position: absolute; left: 40px; top: 300px; font-size: 20px; }
</style></head>
<body>
<div id="grid"><div class="cell" id="a1" contenteditable="true"></div></div>
<div id="status">idle</div>
<script>
(function () {
  var cell = document.getElementById('a1');
  var status = document.getElementById('status');
  function report(text) {
    status.textContent = text;
    (new Image()).src = '/report?r=' + encodeURIComponent(text);
  }
  cell.focus();
  cell.addEventListener('keydown', function (e) {
    if (e.key !== 'Enter') return;
    e.preventDefault();
    var value = cell.textContent;
    var sheet = '1AbCdEfGhIjKlMnOpQrStUvWxYz1234567890';
    var url = '/spreadsheets/d/' + sheet + '/bind?id=' + sheet +
      '&params=true&cross=false&VER=8&lsq=123&uid=0&TYPE=xmlhttp&zx=abc&t=2';
    var x = new XMLHttpRequest();
    x.open('POST', url, true);
    x.setRequestHeader('Content-Type', 'application/x-www-form-urlencoded');
    x.onload = function () {
      report(x.status === 200 ? 'xhr=ok value=' + value : 'xhr=http-' + x.status);
    };
    x.onerror = function () { report('xhr=error status=' + x.status); };
    x.send('value=' + encodeURIComponent(value));
  });
})();
</script>
</body></html>
EOF

cat > "$WORK/server.py" <<'PY'
import http.server
import os
import sys

port = int(sys.argv[1])
www = sys.argv[2]
log_path = sys.argv[3]


class Handler(http.server.SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=www, **kwargs)

    def write_log(self, line):
        with open(log_path, "a", encoding="utf-8") as out:
            out.write(line + "\n")

    def do_GET(self):
        if self.path.startswith("/report"):
            self.write_log("REPORT " + self.path)
            self.send_response(204)
            self.end_headers()
            return
        self.write_log("GET " + self.path)
        super().do_GET()

    def do_POST(self):
        length = int(self.headers.get("Content-Length") or 0)
        body = self.rfile.read(length) if length else b""
        self.write_log("POST " + self.path + " body=" + body.decode("utf-8", "replace"))
        if self.path.startswith("/spreadsheets/") and "/bind?" in self.path:
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.end_headers()
            self.wfile.write(b'{"ok":true}')
            return
        self.send_response(404)
        self.end_headers()

    def log_message(self, fmt, *args):
        pass


http.server.ThreadingHTTPServer(("127.0.0.1", port), Handler).serve_forever()
PY

PORT="$(python3 - "$WORK" <<'PY'
import socket
s = socket.socket()
s.bind(("127.0.0.1", 0))
print(s.getsockname()[1])
s.close()
PY
)"

write_settings() {
    cat > "$WORK/config/search-linux/settings.ini" <<EOF
[general]
welcomed=true
engine=duckduckgo
theme=light
block-ads=true
restore-session=false
sidebar=false
custom-filters=$1
EOF
}

start_app() {
    DISPLAY=":$DISPLAY_NAME" GDK_BACKEND=x11 \
        XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \
        "$LINUX/search" "http://127.0.0.1:$PORT/sheet.html" >>"$WORK/app.log" 2>&1 &
    app_pid=$!
    local wid=""
    for _ in $(seq 1 150); do
        wid="$(Xdo search --onlyvisible --name "Sheets-like probe" 2>/dev/null | head -1 || true)"
        [ -n "$wid" ] && break
        sleep 0.1
    done
    [ -n "$wid" ] || fail "browser window did not appear"
    Xdo windowraise "$wid"
    Xdo windowfocus "$wid"
    for _ in $(seq 1 50); do
        [ "$(Xdo getwindowfocus 2>/dev/null || true)" = "$wid" ] && break
        sleep 0.05
    done
    # The page focuses its cell; click it like a person would, then let the
    # page settle before typing.
    eval "$(Xdo getwindowgeometry --shell "$wid" 2>/dev/null | grep -E '^(X|Y)=')"
    sleep 2.0
    Xdo mousemove "$(( ${X:-0} + 200 ))" "$(( ${Y:-0} + 150 ))" click 1
    sleep 0.4
}

stop_app() {
    if [ -n "$app_pid" ]; then
        kill -KILL "$app_pid" 2>/dev/null || true
        wait "$app_pid" 2>/dev/null || true
        app_pid=""
        sleep 0.5
    fi
}

commit_cell() {
    Xdo type --delay 40 "hello sheets"
    sleep 0.3
    Xdo key Return
}

wait_log() {
    local pattern="$1"
    for _ in $(seq 1 100); do
        if grep -qE "$pattern" "$LOG" 2>/dev/null; then return 0; fi
        sleep 0.1
    done
    return 1
}

# ── environment ─────────────────────────────────────────────────────────────
if ! Xdo getdisplaygeometry >/dev/null 2>&1; then
    Xvfb ":$DISPLAY_NAME" -screen 0 1400x900x24 -nolisten tcp >"$WORK/xvfb.log" 2>&1 &
    xvfb_pid=$!
    for _ in $(seq 1 50); do
        Xdo getdisplaygeometry >/dev/null 2>&1 && break
        sleep 0.1
    done
fi
Xdo getdisplaygeometry >/dev/null 2>&1 || fail "could not start Xvfb on :$DISPLAY_NAME"
mkdir -p "$WORK/shots"

python3 "$WORK/server.py" "$PORT" "$WORK/www" "$LOG" >"$WORK/http.log" 2>&1 &
http_pid=$!
for _ in $(seq 1 50); do
    if python3 - "$PORT" <<'PY' 2>/dev/null
import socket, sys
s = socket.create_connection(("127.0.0.1", int(sys.argv[1])), 0.2)
s.close()
PY
    then break; fi
    sleep 0.1
done

# ── 1. default settings: Return commits, the bind XHR succeeds ──────────────
write_settings false
start_app
commit_cell
if ! wait_log '^REPORT /report\?r=xhr%3Dok%20value%3Dhello%20sheets'; then
    DISPLAY=":$DISPLAY_NAME" import -window root "$WORK/shots/allow.png" 2>/dev/null || true
    fail "Return in a cell did not commit its same-origin XHR with default settings"
fi
grep -q '^POST /spreadsheets/d/1AbCdEfGhIjKlMnOpQrStUvWxYz1234567890/bind?id=1AbCdEfGhIjKlMnOpQrStUvWxYz1234567890&params=true&cross=false&VER=8&lsq=123&uid=0&TYPE=xmlhttp&zx=abc&t=2 ' "$LOG" ||
    fail "the Sheets bind XHR (POST .../bind?...&cross=false&...&TYPE=xmlhttp) did not reach the server"
grep -q 'body=value=hello%20sheets' "$LOG" || fail "the typed value did not reach the bind request"
stop_app

# ── 2. a content-blocker rule matching the XHR: blocked before the server ───
: > "$LOG"
write_settings true
printf '/bind?\n' > "$WORK/config/search-linux/custom-filters.txt"
start_app
commit_cell
if ! wait_log '^REPORT /report\?r=xhr%3Derror%20status%3D0'; then
    DISPLAY=":$DISPLAY_NAME" import -window root "$WORK/shots/blocked.png" 2>/dev/null || true
    fail "a custom filter rule matching /bind? did not block the XHR"
fi
grep -q '^POST ' "$LOG" && fail "the blocked bind XHR still reached the server"
stop_app

echo "PASS ui_sheets_commit_xvfb.sh"
