#!/bin/bash
# Xvfb UI test for "Peek at a link":
# - Shift-click on a link opens its page in a panel over the current page; the
#   original page stays put underneath; the panel shows title, URL, Keep as Tab
#   and a close button
# - Escape closes the panel; clicking beside the panel closes it too
# - Keep as Tab puts the peeked page into the tab column
# - Settings › Keyboard & Mouse › Peek at a link = Middle-click works from
#   shortcuts.ini (peek-click=middle)
# Runs on a private X display (:158 by default) without touching the desktop.
#
#   make -C linux && ./tests/ui_link_peek_xvfb.sh
#
# Needs Xvfb, /tmp/xdo/usr/bin/xdotool (or XDOTOOL=...), ImageMagick import,
# python3 (local test server); tesseract is optional for the text checks.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:158}"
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

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-peek-ui.XXXXXX")"
Xdo() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" "$@"; }
xvfb_pid=""
app_pid=""
http_pid=""
cleanup() {
    set +e
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null
    [ -n "$http_pid" ] && kill "$http_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ -n "${UI_SHOT_DIR:-}" ]; then
        mkdir -p "$UI_SHOT_DIR"
        cp "$WORK"/*.png "$UI_SHOT_DIR"/ 2>/dev/null
    fi
    if [ "${KEEP_UI_WORK:-0}" = "1" ]; then
        echo "kept $WORK" >&2
    else
        rm -rf "$WORK"
    fi
}
trap cleanup EXIT

fail() { echo "FAIL: $*" >&2; exit 1; }

mkdir -p "$WORK/config/search-linux" "$WORK/data" "$WORK/www"
cat > "$WORK/www/page1.html" <<'EOF'
<!DOCTYPE html><html><head><title>Page One</title><style>
body{margin:0;font:24px sans-serif;background:#eef6ff}
#lk{position:absolute;left:40px;top:70px;padding:12px 18px;background:#dbeafe;display:inline-block}
</style></head><body>
<a id="lk" href="page2.html">Open Peek Target Page</a>
<p style="position:absolute;left:40px;top:180px">Reading the first page.</p>
</body></html>
EOF
cat > "$WORK/www/page2.html" <<'EOF'
<!DOCTYPE html><html><head><title>Peek Target Page</title><style>
body{margin:0;font:28px sans-serif;background:#fff7e6;padding:30px}
</style></head><body><h1>Peek Target Page</h1><p>Inside the peek panel.</p></body></html>
EOF
cat > "$WORK/config/search-linux/settings.ini" <<'EOF'
[general]
welcomed=true
engine=google
theme=light
block-ads=false
restore-session=false
sidebar=true
EOF

if ! Xdo getdisplaygeometry >/dev/null 2>&1; then
    Xvfb ":$DISPLAY_NAME" -screen 0 1400x900x24 -nolisten tcp >"$WORK/xvfb.log" 2>&1 &
    xvfb_pid=$!
    for _ in $(seq 1 50); do
        if Xdo getdisplaygeometry >/dev/null 2>&1; then break; fi
        sleep 0.1
    done
fi
Xdo getdisplaygeometry >/dev/null 2>&1 || fail "could not start Xvfb on :$DISPLAY_NAME"

PORT=18099
python3 -m http.server "$PORT" --bind 127.0.0.1 --directory "$WORK/www" >"$WORK/http.log" 2>&1 &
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

start_app() {
    DISPLAY=":$DISPLAY_NAME" GDK_BACKEND=x11 \
        XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \
        "$LINUX/search" "$@" >"$WORK/app.log" 2>&1 &
    app_pid=$!
}
stop_app() {
    if [ -n "$app_pid" ]; then
        kill "$app_pid" 2>/dev/null || true
        wait "$app_pid" 2>/dev/null || true
        app_pid=""
        sleep 0.5
    fi
}
wait_win() {
    local pattern="$1" wid=""
    for _ in $(seq 1 120); do
        wid="$(Xdo search --onlyvisible --name "$pattern" 2>/dev/null | head -1 || true)"
        if [ -n "$wid" ]; then echo "$wid"; return 0; fi
        sleep 0.2
    done
    return 1
}
shot() { DISPLAY=":$DISPLAY_NAME" import -window root "$WORK/$1" 2>/dev/null; }
ocr_crop() { # file x y w h scale
    if command -v tesseract >/dev/null 2>&1; then
        convert "$WORK/$1" -crop "${4}x${5}+${2}+${3}" +repage -resize "${6}%" png:- 2>/dev/null |
            tesseract - stdout 2>/dev/null | tr '\n' ' '
    fi
}
peek_text() { ocr_crop "$1" 190 50 1010 740 150; }
peek_header() { ocr_crop "$1" 190 40 1010 180 250; }

start_app "http://127.0.0.1:$PORT/page1.html"
wait_win '^Page One$' >/dev/null || fail "page 1 window did not appear"
sleep 0.8
shot 01_page.png

# 1. Shift-click opens the Peek panel (default: Shift-click).
Xdo keydown shift
Xdo mousemove 300 110 click 1
Xdo keyup shift
sleep 1.2
shot 02_peek_shift.png
if command -v tesseract >/dev/null 2>&1; then
    PEEK="$(peek_text 02_peek_shift.png)"
    HEADER="$(peek_header 02_peek_shift.png)"
    echo "$PEEK" | grep -qi "Peek Target Page" || fail "peek panel title/page missing: $PEEK"
    echo "$PEEK" | grep -qi "Inside the peek panel" || fail "peek panel page text missing: $PEEK"
    echo "$HEADER" | grep -qi "Keep as Tab" || fail "peek panel Keep as Tab missing: $HEADER"
fi
wait_win '^Page One$' >/dev/null || fail "original page title changed after peek-open"

# 2. Escape closes it; the original page is still there.
Xdo key Escape
sleep 0.5
shot 03_after_escape.png
if command -v tesseract >/dev/null 2>&1; then
    GONE="$(peek_text 03_after_escape.png)"
    echo "$GONE" | grep -qi "Inside the peek panel" && fail "peek panel still open after Escape: $GONE"
fi

# 3. Clicking beside the panel closes it.
Xdo keydown shift
Xdo mousemove 300 110 click 1
Xdo keyup shift
sleep 1.0
shot 04_peek_again.png
Xdo mousemove 195 400 click 1
sleep 0.5
shot 05_after_outside.png
if command -v tesseract >/dev/null 2>&1; then
    OUT="$(peek_text 05_after_outside.png)"
    echo "$OUT" | grep -qi "Inside the peek panel" && fail "peek panel still open after outside click: $OUT"
fi

# 4. Keep as Tab opens the page as a tab next to the first one.
Xdo keydown shift
Xdo mousemove 300 110 click 1
Xdo keyup shift
sleep 1.0
shot 06_peek_before_keep.png
Xdo key shift+Tab
sleep 0.2
Xdo key shift+Tab
sleep 0.2
Xdo key Return
wait_win '^Peek Target Page$' >/dev/null || fail "Keep as Tab did not open the peeked page as a tab"
sleep 0.6
shot 07_kept_tab.png
stop_app

# 5. Middle-click setting from shortcuts.ini opens the panel too.
cat > "$WORK/config/search-linux/shortcuts.ini" <<'EOF'
[general]
peek-click=middle
EOF
start_app "http://127.0.0.1:$PORT/page1.html"
wait_win '^Page One$' >/dev/null || fail "page 1 window did not appear (middle-click run)"
sleep 0.8
Xdo mousemove 300 110 click 2
sleep 1.2
shot 08_peek_middle.png
if command -v tesseract >/dev/null 2>&1; then
    MIDDLE="$(peek_text 08_peek_middle.png)"
    echo "$MIDDLE" | grep -qi "Inside the peek panel" || fail "middle-click peek did not open: $MIDDLE"
fi
Xdo key Escape
sleep 0.4
stop_app

# 6. Alt+Shift-click (Option+Shift-click) from shortcuts.ini opens the panel.
cat > "$WORK/config/search-linux/shortcuts.ini" <<'EOF'
[general]
peek-click=off
peek-click-alt-shift=true
EOF
start_app "http://127.0.0.1:$PORT/page1.html"
wait_win '^Page One$' >/dev/null || fail "page 1 window did not appear (alt+shift run)"
sleep 0.8
Xdo keydown alt
Xdo keydown shift
Xdo mousemove 300 110 click 1
Xdo keyup shift
Xdo keyup alt
sleep 1.2
shot 09_peek_alt_shift.png
if command -v tesseract >/dev/null 2>&1; then
    ALTSHIFT="$(peek_text 09_peek_alt_shift.png)"
    echo "$ALTSHIFT" | grep -qi "Inside the peek panel" ||
        fail "Alt+Shift-click peek did not open: $ALTSHIFT"
fi
Xdo key Escape
sleep 0.4
stop_app

# 7. Alt+Ctrl-click (Option+Command-click) from shortcuts.ini opens the panel.
cat > "$WORK/config/search-linux/shortcuts.ini" <<'EOF'
[general]
peek-click=off
peek-click-alt-ctrl=true
EOF
start_app "http://127.0.0.1:$PORT/page1.html"
wait_win '^Page One$' >/dev/null || fail "page 1 window did not appear (alt+ctrl run)"
sleep 0.8
Xdo keydown alt
Xdo keydown ctrl
Xdo mousemove 300 110 click 1
Xdo keyup ctrl
Xdo keyup alt
sleep 1.2
shot 10_peek_alt_ctrl.png
if command -v tesseract >/dev/null 2>&1; then
    ALTCTRL="$(peek_text 10_peek_alt_ctrl.png)"
    echo "$ALTCTRL" | grep -qi "Inside the peek panel" ||
        fail "Alt+Ctrl-click peek did not open: $ALTCTRL"
fi
Xdo key Escape
sleep 0.4
stop_app

# 8. Disabled combinations keep their default behaviour (no peek panel).
cat > "$WORK/config/search-linux/shortcuts.ini" <<'EOF'
[general]
peek-click=off
peek-click-alt-shift=false
peek-click-alt-ctrl=false
EOF
start_app "http://127.0.0.1:$PORT/page1.html"
wait_win '^Page One$' >/dev/null || fail "page 1 window did not appear (disabled run)"
sleep 0.8
Xdo keydown alt
Xdo keydown shift
Xdo mousemove 300 110 click 1
Xdo keyup shift
Xdo keyup alt
sleep 0.8
shot 11_no_peek_alt_shift.png
if command -v tesseract >/dev/null 2>&1; then
    NOALT="$(peek_header 11_no_peek_alt_shift.png)"
    echo "$NOALT" | grep -qi "Keep as Tab" && fail "disabled Alt+Shift-click opened a peek: $NOALT"
fi
if ! Xdo search --onlyvisible --name '^Page One$' >/dev/null 2>&1; then
    stop_app
    start_app "http://127.0.0.1:$PORT/page1.html"
    wait_win '^Page One$' >/dev/null || fail "page 1 window did not reappear (disabled run)"
    sleep 0.8
fi
Xdo keydown alt
Xdo keydown ctrl
Xdo mousemove 300 110 click 1
Xdo keyup ctrl
Xdo keyup alt
sleep 0.8
shot 12_no_peek_alt_ctrl.png
if command -v tesseract >/dev/null 2>&1; then
    NOCTRL="$(peek_header 12_no_peek_alt_ctrl.png)"
    echo "$NOCTRL" | grep -qi "Keep as Tab" && fail "disabled Alt+Ctrl-click opened a peek: $NOCTRL"
fi
stop_app

echo "link peek UI: all passed"
