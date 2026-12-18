#!/bin/bash
# Xvfb UI test for the address field extras (display :69): Settings › Omnibox
# keyword book, the "priv tab" command, "@keyword words", Clean Link when
# opening and from the link menu, e-mail typo and fuzzy/IDN completion rows.
# All network is a local Python HTTP server; no external requests are made.
#
#   make search.bin && ./tests/ui_omnibox_xvfb.sh
#
# Needs Xvfb, /tmp/xdo/usr/bin/xdotool (or XDOTOOL=...), ImageMagick import,
# python3, xclip for the Clean Link copy check, and optionally tesseract for
# screenshot text assertions.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:69}"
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
if ! command -v xclip >/dev/null 2>&1; then
    echo "missing required tool: xclip" >&2
    exit 2
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-omnibox-ui.XXXXXX")"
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
        cp -f "$WORK/config/search-linux/keywords.ini" "$EVIDENCE_DIR"/ 2>/dev/null
    fi
    if [ "${KEEP_UI_WORK:-0}" = "1" ]; then
        echo "kept $WORK" >&2
    else
        rm -rf "$WORK"
    fi
}
trap cleanup EXIT

PORT="$(python3 - <<'PY'
import socket
s = socket.socket()
s.bind(("127.0.0.1", 0))
print(s.getsockname()[1])
s.close()
PY
)"

mkdir -p "$WORK/config/search-linux" "$WORK/data/search-linux" "$WORK/www"
cat > "$WORK/config/search-linux/settings.ini" <<EOF
[general]
engine=google
theme=light
proxy=
block-ads=false
restore-session=false
sidebar=true
translate-enabled=false
EOF
cat > "$WORK/data/search-linux/history.jsonl" <<EOF
{"url":"https://xn--mnchen-3ya.de/","title":"München","time":2000}
{"url":"https://example.com/","title":"Example Domain","time":1000}
EOF

cat > "$WORK/server.py" <<'PY'
import http.server, sys
port = int(sys.argv[1])
log_path = sys.argv[2]
class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        with open(log_path, "a", encoding="utf-8") as f:
            f.write(self.path + "\n")
        path = self.path.split("?", 1)[0]
        if path == "/page":
            title = "Clean Test"
            body = (
                '<!doctype html><html><head><meta charset="utf-8"><title>Clean Test</title>'
                '<style>body{margin:0}a{position:absolute;left:20px;top:20px;font-size:20px}</style>'
                '</head><body>'
                f'<a id="clean" href="http://127.0.0.1:{port}/link?utm_source=test&amp;keep=1#frag2">Clean link</a>'
                '</body></html>'
            )
        elif path == "/search":
            title = "Search result"
            body = '<!doctype html><html><head><meta charset="utf-8"><title>Search result</title></head><body>results</body></html>'
        else:
            title = "Link target" if path == "/link" else "Test page"
            body = f'<!doctype html><html><head><meta charset="utf-8"><title>{title}</title></head><body>ok</body></html>'
        data = body.encode("utf-8")
        self.send_response(200)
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
    if (echo >/dev/tcp/127.0.0.1/"$PORT") 2>/dev/null; then break; fi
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
    "$LINUX/search" >"$WORK/app.log" 2>&1 &
app_pid=$!

xdo() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" "$@"; }
shot() { DISPLAY=":$DISPLAY_NAME" import -window root "$WORK/$1"; }
ocr() {
    shot "$2"
    if command -v tesseract >/dev/null 2>&1; then
        tesseract "$WORK/$2" stdout 2>/dev/null | tr '\n' ' '
    fi
}
expect_ocr() {
    local text="$1" file="$2" needle="$3" what="$4"
    if command -v tesseract >/dev/null 2>&1; then
        echo "$text" | grep -qi -- "$needle" || {
            echo "FAIL: $what missing from $file (wanted '$needle'): $text" >&2
            exit 1
        }
    fi
}

WID=""
for _ in $(seq 1 100); do
    WID="$(xdo search --onlyvisible --name '^(Search|New Tab)$' 2>/dev/null | head -1 || true)"
    if [ -n "$WID" ]; then break; fi
    sleep 0.2
done
if [ -z "$WID" ]; then
    echo "FAIL: browser window did not appear" >&2
    cat "$WORK/app.log" >&2 || true
    exit 1
fi
sleep 0.5

# ── 1. Settings › Omnibox: add a keyword through the page ──────────────────
xdo key --window "$WID" ctrl+comma
SETTINGS=""
for _ in $(seq 1 50); do
    SETTINGS="$(xdo search --onlyvisible --name '^Settings$' 2>/dev/null | head -1 || true)"
    if [ -n "$SETTINGS" ]; then break; fi
    sleep 0.2
done
[ -n "$SETTINGS" ] || { echo "FAIL: Settings window did not open" >&2; exit 1; }
sleep 0.4
eval "$(xdo getwindowgeometry --shell "$SETTINGS")"
SX=$X; SY=$Y
# Settings opens on General; use its search field to open the Omnibox page.
xdo mousemove $((SX + 120)) $((SY + 29)) click 1
xdo key ctrl+a
xdo type --delay 30 'omnibox'
sleep 0.6
xdo mousemove $((SX + 420)) $((SY + 100)) click 1
sleep 0.7
shot "omnibox_settings.png"
TEXT=""
if command -v tesseract >/dev/null 2>&1; then
    TEXT="$(convert "$WORK/omnibox_settings.png" -crop 850x420+250+20 +repage -resize 160% png:- |
        tesseract - stdout --psm 6 2>/dev/null | tr '\n' ' ')"
fi
expect_ocr "$TEXT" omnibox_settings.png "Address bar commands" "settings commands switch"
expect_ocr "$TEXT" omnibox_settings.png "Clean links" "settings clean links switch"
expect_ocr "$TEXT" omnibox_settings.png "Keywords" "settings keyword section"

xdo mousemove $((SX + 340)) $((SY + 338)) click 1
xdo type --delay 30 'loc'
xdo mousemove $((SX + 620)) $((SY + 338)) click 1
xdo type --delay 15 "http://127.0.0.1:$PORT/search?q=%s"
xdo mousemove $((SX + 886)) $((SY + 338)) click 1
sleep 0.8
TEXT="$(ocr omnibox_keyword_added.png omnibox_keyword_added.png)"
expect_ocr "$TEXT" omnibox_keyword_added.png "Added @loc" "keyword added status"
expect_ocr "$TEXT" omnibox_keyword_added.png "@loc" "keyword row"
grep -q "loc=http://127.0.0.1:$PORT/search?q=%s" "$WORK/config/search-linux/keywords.ini" || {
    echo "FAIL: keywords.ini did not persist the added keyword" >&2
    cat "$WORK/config/search-linux/keywords.ini" >&2 || true
    exit 1
}
# Close Settings.
xdo mousemove $((SX + 912)) $((SY + 694)) click 1
sleep 0.6

# ── 2. "priv tab" command opens a private tab ───────────────────────────────
xdo windowfocus "$WID" 2>/dev/null || true
sleep 0.2
xdo mousemove 600 400 click 1
sleep 0.2
xdo mousemove 600 400 click 1
xdo type --delay 30 'priv tab'
sleep 1.0
TEXT="$(ocr omnibox_privtab_completion.png omnibox_privtab_completion.png)"
expect_ocr "$TEXT" omnibox_privtab_completion.png "New Private Tab" "priv tab completion row"
xdo key Return
sleep 1.0
TITLE="$(xdo getwindowname "$WID" 2>/dev/null || true)"
if [ "$TITLE" != "Private Tab" ]; then
    echo "FAIL: priv tab did not open a private tab (title '$TITLE')" >&2
    exit 1
fi
TEXT="$(ocr omnibox_private_tab.png omnibox_private_tab.png)"
expect_ocr "$TEXT" omnibox_private_tab.png "Private" "private tab indicator"

# ── 3. Keyword search @loc hello world reaches the site's search URL ────────
xdo type --delay 25 '@loc hello world'
sleep 0.4
xdo key Return
for _ in $(seq 1 60); do
    grep -q '^/search?q=hello%20world$' "$WORK/requests.log" && break
    sleep 0.2
done
grep -q '^/search?q=hello%20world$' "$WORK/requests.log" || {
    echo "FAIL: keyword search did not reach /search?q=hello%20world" >&2
    cat "$WORK/requests.log" >&2 || true
    exit 1
}
sleep 0.4

# ── 4. Clean Link on opening a typed address ────────────────────────────────
xdo key ctrl+l
sleep 0.3
xdo type --delay 10 "http://127.0.0.1:$PORT/page?utm_source=test&fbclid=abc&id=2#frag"
xdo key Return
for _ in $(seq 1 60); do
    grep -q '^/page?id=2$' "$WORK/requests.log" && break
    sleep 0.2
done
grep -q '^/page?id=2$' "$WORK/requests.log" || {
    echo "FAIL: Clean Link did not strip tracking parameters on open" >&2
    cat "$WORK/requests.log" >&2 || true
    exit 1
}
if grep -q 'utm_source\|fbclid' "$WORK/requests.log"; then
    echo "FAIL: tracking parameters reached the server" >&2
    cat "$WORK/requests.log" >&2 || true
    exit 1
fi
sleep 0.8

# ── 5. Copy Clean Link from the link context menu ───────────────────────────
# Page content starts after the 186px sidebar; the link sits at 20,20 in it
# (rendered around y=68 in the window).
xdo mousemove 230 68 click 3
sleep 0.7
TEXT="$(ocr omnibox_link_menu.png omnibox_link_menu.png)"
expect_ocr "$TEXT" omnibox_link_menu.png "Copy Clean Link" "link menu clean entry"
# Copy Clean Link is the fifth offered entry. Find its row from the menu
# drawn at the pointer (WebKit/GTK menu rows are ~26px high).
xdo mousemove 310 $((68 + 4 * 26 + 10)) click 1
sleep 0.6
CLIP="$(DISPLAY=":$DISPLAY_NAME" xclip -selection clipboard -o 2>/dev/null || true)"
if [ "$CLIP" != "http://127.0.0.1:$PORT/link?keep=1#frag2" ]; then
    echo "FAIL: Copy Clean Link put '$CLIP' on the clipboard" >&2
    exit 1
fi

# ── 6. E-mail typo, fuzzy history and IDN rows in the completion popup ──────
xdo key ctrl+l
sleep 0.3
xdo type --delay 25 'ana@gmial.com'
sleep 0.7
shot "omnibox_email_typo.png"
TEXT=""
if command -v tesseract >/dev/null 2>&1; then
    TEXT="$(convert "$WORK/omnibox_email_typo.png" -crop 700x300+0+40 +repage -resize 180% png:- |
        tesseract - stdout --psm 6 2>/dev/null | tr '\n' ' ')"
fi
expect_ocr "$TEXT" omnibox_email_typo.png "ana@gmail.com" "corrected e-mail row"
xdo key Escape
sleep 0.3

xdo key ctrl+l
sleep 0.3
xdo type --delay 25 'exmple'
sleep 0.7
TEXT="$(ocr omnibox_fuzzy.png omnibox_fuzzy.png)"
expect_ocr "$TEXT" omnibox_fuzzy.png "example.com" "fuzzy history row"
xdo key Escape
sleep 0.3

xdo key ctrl+l
sleep 0.3
xdo type --delay 25 'xn--mnchen'
sleep 0.7
shot "omnibox_idn.png"
TEXT=""
if command -v tesseract >/dev/null 2>&1; then
    TEXT="$(convert "$WORK/omnibox_idn.png" -crop 700x300+0+40 +repage -resize 180% png:- |
        tesseract - stdout --psm 6 2>/dev/null | tr '\n' ' ')"
    echo "$TEXT" | grep -Eqi 'm[üu]?nchen\.de' || {
        echo "FAIL: IDN host shown in Unicode missing from omnibox_idn.png: $TEXT" >&2
        exit 1
    }
fi
xdo key Escape

echo "omnibox UI: all passed"
