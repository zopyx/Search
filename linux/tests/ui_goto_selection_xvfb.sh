#!/bin/bash
# Xvfb UI test for Go to a selected address (GoToSelection.swift): select an
# address on a page, right-click, and the menu has Go to … above Search the
# Web; choosing it opens the address in a new tab in front. Words with no
# address, two addresses, and the setting off give no such item; on a link
# the item sits after Copy Clean Link (#2532). No external network is used.
#
#   make search.bin && ./tests/ui_goto_selection_xvfb.sh
#
# Needs Xvfb, /tmp/xdo/usr/bin/xdotool (or XDOTOOL=...), ImageMagick import,
# python3 and (for the visible label check) tesseract.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:76}"
XDOTOOL="${XDOTOOL:-/tmp/xdo/usr/bin/xdotool}"
DISPLAY_NAME="${DISPLAY_NAME#:}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in Xvfb python3 import "$XDOTOOL"; do
    if ! command -v "$tool" >/dev/null 2>&1 && [ ! -x "$tool" ]; then
        echo "missing required tool: $tool" >&2
        exit 2
    fi
done
if [ ! -x "$LINUX/search.bin" ]; then
    echo "missing $LINUX/search.bin — run make -C linux first" >&2
    exit 2
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-goto-ui.XXXXXX")"
server_pid=""
xvfb_pid=""
app_pid=""
cleanup() {
    set +e
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null
    [ -n "$server_pid" ] && kill "$server_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ -n "${EVIDENCE_DIR:-}" ]; then
        mkdir -p "$EVIDENCE_DIR"
        cp -f "$WORK"/*.png "$EVIDENCE_DIR"/ 2>/dev/null
        cp -f "$WORK/app.log" "$EVIDENCE_DIR"/ 2>/dev/null
        cp -f "$WORK/requests.log" "$EVIDENCE_DIR"/ 2>/dev/null
    fi
    if [ "${KEEP_UI_WORK:-0}" = "1" ]; then
        echo "kept $WORK" >&2
    else
        rm -rf "$WORK"
    fi
}
trap cleanup EXIT

PORT="$(python3 -c 'import socket; s=socket.socket(); s.bind(("127.0.0.1",0)); print(s.getsockname()[1]); s.close()')"
HOST="127.0.0.1:$PORT"

mkdir -p "$WORK/config/search-linux" "$WORK/data/search-linux"
write_settings() {
    local goto="$1"
    cat > "$WORK/config/search-linux/settings.ini" <<EOF
[general]
engine=google
theme=light
proxy=
block-ads=false
restore-session=false
sidebar=true
bookmarks-bar=false
translate-enabled=false
web-inspector=true
go-to-selection=$goto
EOF
}
write_settings true

cat > "$WORK/server.py" <<'PY'
import http.server
import sys

port = int(sys.argv[1])
log_path = sys.argv[2]
host = "127.0.0.1:%d" % port

def page(title, body):
    return ("<!doctype html><html><head><meta charset=\"utf-8\"><title>%s</title>"
            "<style>html,body{margin:0;padding:0;height:100%%}"
            "body{display:flex;align-items:center;justify-content:center;"
            "font:32px sans-serif;text-align:center}</style></head><body>%s</body></html>"
            % (title, body))

PAGES = {
    "/addr": page("Addr Page", '<span id="s">%s/two</span>' % host),
    "/words": page("Words Page", "The page is at %s/two, have a look." % host),
    "/plain": page("Plain Page", '<span id="s">hello world</span>'),
    "/twoaddr": page("TwoAddr Page", '<span id="s">%s/one and %s/two</span>' % (host, host)),
    "/linkpage": page("Link Page", '<a href="http://%s/one">%s/two</a>' % (host, host)),
    "/one": page("Target One", "ok"),
    "/two": page("Target Two", "ok"),
}

class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        with open(log_path, "a", encoding="utf-8") as f:
            f.write(self.path + "\n")
        body = PAGES.get(self.path)
        if body is None:
            body = page("Not Found", "missing")
        data = body.encode("utf-8")
        self.send_response(200 if self.path in PAGES else 404)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)
    def log_message(self, *args):
        pass

http.server.HTTPServer(("127.0.0.1", port), Handler).serve_forever()
PY
: > "$WORK/requests.log"
python3 "$WORK/server.py" "$PORT" "$WORK/requests.log" &
server_pid=$!
for _ in $(seq 1 50); do
    if (echo > /dev/tcp/127.0.0.1/"$PORT") 2>/dev/null; then break; fi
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
: > "$WORK/app.log"

start_app() {
    DISPLAY=":$DISPLAY_NAME" GDK_BACKEND=x11 SEARCH_TESTING=1 \
        XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \
        "$LINUX/search" "http://$HOST/addr" >>"$WORK/app.log" 2>&1 &
    app_pid=$!
    WID=""
    for _ in $(seq 1 150); do
        WID="$(xdo search --onlyvisible --name '^Addr Page$' 2>/dev/null | head -1 || true)"
        if [ -n "$WID" ]; then break; fi
        sleep 0.1
    done
    if [ -z "$WID" ]; then
        echo "FAIL: browser window did not appear" >&2
        tail -40 "$WORK/app.log" >&2 || true
        exit 1
    fi
    sleep 0.5
    eval "$(xdo getwindowgeometry --shell "$WID")"
    # Page area starts after the 186px sidebar; the page text is centred in it.
    PX=$((X + 186 + (WIDTH - 186) / 2))
    PY=$((Y + HEIGHT / 2))
}

stop_app() {
    if [ -n "$app_pid" ]; then
        kill "$app_pid" 2>/dev/null || true
        wait "$app_pid" 2>/dev/null || true
        app_pid=""
    fi
    sleep 0.4
}

wait_title() {
    local want="$1" got=""
    for _ in $(seq 1 150); do
        got="$(xdo getwindowname "$WID" 2>/dev/null || true)"
        if [ "$got" = "$want" ]; then return 0; fi
        sleep 0.1
    done
    echo "FAIL: window title '$got', expected '$want'" >&2
    tail -40 "$WORK/app.log" >&2 || true
    exit 1
}

navigate() {
    local path="$1" title="$2"
    xdo key --window "$WID" ctrl+l
    sleep 0.25
    xdo type --delay 5 "http://$HOST$path"
    xdo key Return
    wait_title "$title"
    sleep 0.5
}

# Select everything on the page, right-click the text, and return the item
# list the app logged for the page menu (SEARCH_TESTING).
open_menu() {
    local away="${1:-0}" before after line
    before="$(grep -c 'search: context menu:' "$WORK/app.log" 2>/dev/null || true)"
    if [ "$away" = "1" ]; then
        # Focus the page without clicking the link under the menu point.
        xdo mousemove $((PX + 250)) $((PY + 250)) click 1
    else
        xdo mousemove "$PX" "$PY" click 1
    fi
    sleep 0.25
    xdo key ctrl+a
    sleep 0.3
    xdo mousemove "$PX" "$PY" click 3
    line=""
    for _ in $(seq 1 50); do
        after="$(grep -c 'search: context menu:' "$WORK/app.log" 2>/dev/null || true)"
        if [ "${after:-0}" -gt "${before:-0}" ]; then
            line="$(grep 'search: context menu:' "$WORK/app.log" | tail -1 | sed 's/^.*search: context menu: //')"
            break
        fi
        sleep 0.1
    done
    if [ -z "$line" ]; then
        echo "FAIL: context menu did not open at $PX,$PY" >&2
        tail -40 "$WORK/app.log" >&2 || true
        exit 1
    fi
    sleep 0.4
    printf '%s' "$line"
}

dismiss_menu() {
    xdo key Escape
    sleep 0.3
}

index_of_item() {
    local line="$1" label="$2"
    LINE="$line" LABEL="$label" python3 -c '
import os, sys
items = [x.strip() for x in os.environ["LINE"].split(" | ")]
label = os.environ["LABEL"]
try:
    print(items.index(label))
except ValueError:
    sys.exit(1)
'
}

click_item() {
    local line="$1" label="$2" idx
    idx="$(index_of_item "$line" "$label")"
    # The menu is drawn at the pointer: ~28 px rows below its top padding.
    if command -v tesseract >/dev/null 2>&1; then
        DISPLAY=":$DISPLAY_NAME" import -window root "$WORK/menu_pick.png"
        local pos
        pos="$(PNG="$WORK/menu_pick.png" LABEL="$label" python3 - "$WORK/menu_pick.png" "$label" <<'PY'
import subprocess, sys, re
png, label = sys.argv[1], sys.argv[2]
first = label.split()[0]
out = subprocess.check_output(["tesseract", png, "stdout", "tsv"], stderr=subprocess.DEVNULL, text=True)
for line in out.splitlines():
    parts = line.split("\t")
    if len(parts) < 12:
        continue
    word = parts[11].strip()
    if word.lower().rstrip(".,:") != first.lower():
        continue
    try:
        conf = float(parts[10]); left = int(parts[6]); top = int(parts[7])
        width = int(parts[8]); height = int(parts[9])
    except ValueError:
        continue
    if conf >= 40:
        print(int(left + width / 2), int(top + height / 2))
        break
PY
)" || true
        if [ -n "$pos" ]; then
            xdo mousemove ${pos%% *} ${pos##* } click 1
            return
        fi
    fi
    xdo mousemove $((PX + 80)) $((PY + 22 + idx * 28)) click 1
}

# Go to the selected address in the page menu: first on WebKitGTK's selection
# menu (its GTK build leaves out Search the Web), after Copy Clean Link on a
# link.
expect_go_first() {
    local line="$1" label="$2"
    case "$line" in
        "$label | "*) ;;
        *)
            echo "FAIL: '$label' is not the first menu item in: $line" >&2
            exit 1
            ;;
    esac
}

expect_no_go() {
    local line="$1" what="$2"
    if echo "$line" | grep -q 'Go to '; then
        echo "FAIL: $what offered Go to in: $line" >&2
        exit 1
    fi
}

start_app

# ── 1. An address selected on the page: Go to it, above Search the Web ─────
LINE="$(open_menu)"
expect_go_first "$LINE" "Go to $HOST/two"
DISPLAY=":$DISPLAY_NAME" import -window root "$WORK/menu_addr.png"
if command -v tesseract >/dev/null 2>&1; then
    TEXT="$(tesseract "$WORK/menu_addr.png" stdout 2>/dev/null | tr '\n' ' ')"
    echo "$TEXT" | grep -qi "Go to" || { echo "FAIL: visible menu lacks Go to: $TEXT" >&2; exit 1; }
fi
click_item "$LINE" "Go to $HOST/two"
wait_title "Target Two"
sleep 0.5
grep -qx "/two" "$WORK/requests.log" || {
    echo "FAIL: chosen Go to did not request /two" >&2
    cat "$WORK/requests.log" >&2 || true
    exit 1
}

# ── 2. One address among words: Go to it ────────────────────────────────────
navigate /words "Words Page"
LINE="$(open_menu)"
expect_go_first "$LINE" "Go to $HOST/two"
dismiss_menu

# ── 3. No address: no Go to ─────────────────────────────────────────────────
navigate /plain "Plain Page"
LINE="$(open_menu)"
expect_no_go "$LINE" "plain words"
dismiss_menu

# ── 4. Two addresses: no Go to ──────────────────────────────────────────────
navigate /twoaddr "TwoAddr Page"
LINE="$(open_menu)"
expect_no_go "$LINE" "two addresses"
dismiss_menu

# ── 5. On a link, a selected address sits after Copy Clean Link (#2532) ─────
navigate /linkpage "Link Page"
LINE="$(open_menu 1)"
DISPLAY=":$DISPLAY_NAME" import -window root "$WORK/menu_link.png"
case "$LINE" in
    *"Copy Clean Link | Go to $HOST/two"*) ;;
    *)
        echo "FAIL: link menu lacks Go to after Copy Clean Link: $LINE" >&2
        exit 1
        ;;
esac
click_item "$LINE" "Go to $HOST/two"
wait_title "Target Two"
sleep 0.5
stop_app

# ── 6. Switch off (Settings › Keyboard & Mouse): no Go to ───────────────────
write_settings false
: > "$WORK/app.log"
start_app
LINE="$(open_menu)"
expect_no_go "$LINE" "go-to-selection off"
dismiss_menu
stop_app

echo "goto selection UI: all passed"
