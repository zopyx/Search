#!/bin/bash
# Xvfb UI test for the tab features: tab memory (sleep + wake with URL/scroll/
# back-forward restore), Keep Awake, unread badges, hover peek thumbnail,
# tab group assignment (New Group / Move to Group), pin folders and the
# session persistence of keep-awake/folders/groups. No external network.
#
#   make search.bin && ./tests/ui_tabs_xvfb.sh
#
# Needs Xvfb, /tmp/xdo/usr/bin/xdotool (or XDOTOOL=...), ImageMagick import/
# convert, python3 and (for text checks) tesseract.
set -euo pipefail

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:68}"
XDOTOOL="${XDOTOOL:-/tmp/xdo/usr/bin/xdotool}"
DISPLAY_NAME="${DISPLAY_NAME#:}"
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

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-tabs-ui.XXXXXX")"
xvfb_pid=""
app_pid=""
cleanup() {
    set +e
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ "${KEEP_UI_WORK:-0}" = "1" ]; then echo "kept $WORK" >&2; else rm -rf "$WORK"; fi
}
trap cleanup EXIT

mkdir -p "$WORK/config/search-linux" "$WORK/data" "$WORK/pages"
cat > "$WORK/config/search-linux/settings.ini" <<EOF
[general]
engine=google
theme=light
proxy=
block-ads=false
restore-session=false
sidebar=true
tab-sleep-enabled=true
tab-sleep-minutes=30
tab-sleep-max-tabs=2
EOF

for i in 1 2 3; do
    cat > "$WORK/pages/page$i.html" <<EOF
<!doctype html><html><head><title>Page $i</title>
<style>body{font:32px sans-serif;padding:40px;background:#eef} #spacer{height:3000px}</style>
</head><body><h1>Page $i</h1><p>scroll area $i</p><div id="spacer"></div></body></html>
EOF
done
cat > "$WORK/pages/a.html" <<'EOF'
<!doctype html><html><head><title>History A</title>
<style>body{font:32px sans-serif;padding:40px;background:#ffe} a{font-size:32px}</style>
</head><body><h1>History A</h1><a id="go" href="b.html">Go to B</a></body></html>
EOF
cat > "$WORK/pages/b.html" <<'EOF'
<!doctype html><html><head><title>History B</title>
<style>body{font:32px sans-serif;padding:40px;background:#efe} #spacer{height:1500px}</style>
</head><body><h1>History B</h1><p>scroll target</p><div id="spacer"></div><p id="bottom">BOTTOM MARKER</p></body></html>
EOF

if ! DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1; then
    Xvfb ":$DISPLAY_NAME" -screen 0 1400x900x24 -nolisten tcp >"$WORK/xvfb.log" 2>&1 &
    xvfb_pid=$!
    for _ in $(seq 1 50); do
        DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1 && break
        sleep 0.1
    done
fi

xdo() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" "$@"; }
OX=0
OY=0
WID=""
window_title() { xdo getwindowname "$WID" 2>/dev/null || true; }
wait_title() {
    local want="$1" got=""
    for _ in $(seq 1 100); do
        got="$(window_title)"
        [ "$got" = "$want" ] && return 0
        sleep 0.2
    done
    echo "FAIL: window title '$got', expected '$want'" >&2
    return 1
}
start_app() {
    local log="$1"; shift
    DISPLAY=":$DISPLAY_NAME" GDK_BACKEND=x11 \
        XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \
        "$LINUX/search" "$@" >"$log" 2>&1 &
    app_pid=$!
    WID=""
    for _ in $(seq 1 100); do
        WID="$(xdo search --onlyvisible --name 'Search|Page|History|New Tab' 2>/dev/null | head -1 || true)"
        if [ -n "$WID" ]; then
            eval "$(xdo getwindowgeometry --shell "$WID")"
            OX=$X; OY=$Y
            return 0
        fi
        sleep 0.2
    done
    echo "FAIL: browser window did not appear" >&2
    cat "$log" >&2 || true
    exit 1
}
stop_app() {
    local wid="$1"
    xdo windowclose "$wid" 2>/dev/null || true
    sleep 0.8
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null || true
    wait "$app_pid" 2>/dev/null || true
    app_pid=""
}
shot() { DISPLAY=":$DISPLAY_NAME" import -window root "$1"; }
move() { xdo mousemove "$((OX + $1))" "$((OY + $2))"; }
click() { move "$1" "$2"; xdo click "${3:-1}"; sleep 0.25; }
pixel_at() { convert "$1" -format "%[pixel:p{$((OX + $2)),$((OY + $3))}]" info:; }
is_blue() { pixel_at "$1" "$2" "$3" | grep -q '0,144,255'; }
row_badge_gone() { # shot row_y: sleep badge area empty
    local m
    m="$(convert "$1" -crop "20x16+$((OX + 130))+$((OY + $2 - 9))" -colorspace gray \
         -format '%[fx:minima]' info:)"
    python3 - "$m" <<'PY'
import sys
sys.exit(0 if float(sys.argv[1]) > 0.9 else 1)
PY
}
row_sleeping() { # shot row_y: zZ badge visible
    local m
    m="$(convert "$1" -crop "20x16+$((OX + 130))+$((OY + $2 - 9))" -colorspace gray \
         -format '%[fx:minima]' info:)"
    python3 - "$m" <<'PY'
import sys
sys.exit(0 if float(sys.argv[1]) < 0.85 else 1)
PY
}
ocr_crop() { # shot x y w h [scale%]
    local scale="${6:-200}"
    convert "$1" -crop "${4}x${5}+$((OX + $2))+$((OY + $3))" -resize "${scale}%" "$WORK/crop.png"
    tesseract "$WORK/crop.png" stdout 2>/dev/null || true
}
wait_row_sleeping() { # row_y shot_path
    local row="$1" out="$2"
    for _ in $(seq 1 80); do
        shot "$out"
        if row_sleeping "$out" "$row"; then return 0; fi
        sleep 0.35
    done
    echo "FAIL: timeout waiting for row $row to sleep" >&2
    return 1
}
wait_row_awake() { # row_y shot_path
    local row="$1" out="$2"
    for _ in $(seq 1 60); do
        shot "$out"
        if row_badge_gone "$out" "$row"; then return 0; fi
        sleep 0.35
    done
    echo "FAIL: timeout waiting for row $row to wake" >&2
    return 1
}

# ── Phase 1: sleep, wake, unread, peek, Keep Awake, groups, pin folder ──────
start_app "$WORK/app1.log" \
    "file://$WORK/pages/page1.html" "file://$WORK/pages/page2.html" \
    "file://$WORK/pages/page3.html"
wait_title "Page 3"
move 800 500
sleep 4
wait_row_sleeping 55 "$WORK/sleep_try.png"
shot "$WORK/sleep.png"
if ! is_blue "$WORK/sleep.png" 126 54 && ! is_blue "$WORK/sleep.png" 126 82; then
    echo "FAIL: no unread badge on a background tab" >&2
    exit 1
fi

# Wake the sleeping tab by clicking its row; title, badge and unread clear.
click 60 55
move 800 500
wait_title "Page 1"
sleep 0.6
shot "$WORK/wake.png"
if ! row_badge_gone "$WORK/wake.png" 55; then
    echo "FAIL: sleeping badge still shown after waking" >&2
    exit 1
fi
if is_blue "$WORK/wake.png" 126 54; then
    echo "FAIL: unread badge not cleared on activation" >&2
    exit 1
fi

# Hover preview on the active Page 3 row: compact snapshot popover.
move 60 111
sleep 1.4
shot "$WORK/peek.png"
if command -v tesseract >/dev/null 2>&1; then
    PEEK="$(ocr_crop "$WORK/peek.png" 190 0 330 280 200 | tr -d '\n')"
    echo "$PEEK" | grep -qi "page" || { echo "FAIL: peek preview text missing: $PEEK" >&2; exit 1; }
fi
move 800 500
sleep 0.5

# Keep Awake on the first tab: it stays loaded, another inactive tab sleeps.
click 60 55 3
sleep 0.6
click 100 148
sleep 0.4
click 60 111
move 800 500
sleep 7
shot "$WORK/keepawake.png"
if ! row_badge_gone "$WORK/keepawake.png" 55; then
    echo "FAIL: kept-awake tab was put to sleep" >&2
    exit 1
fi
if ! row_sleeping "$WORK/keepawake.png" 83; then
    echo "FAIL: another inactive tab should sleep instead" >&2
    exit 1
fi

# Tab groups: New Group… then Move to Group.
click 60 111 3
sleep 0.6
click 100 348
sleep 0.6
xdo type --delay 30 'Work'
xdo key Return
sleep 0.8
# Page 3 is now under the Work header; Page 1 is the first ungrouped row.
click 60 111 3
sleep 0.6
click 90 374
sleep 0.8
shot "$WORK/groups.png"
if command -v tesseract >/dev/null 2>&1; then
    SIDEBAR="$(ocr_crop "$WORK/groups.png" 0 40 180 200 200)"
    echo "$SIDEBAR" | grep -qi "work" || { echo "FAIL: group header missing: $SIDEBAR" >&2; exit 1; }
fi

# Pin the active Page 3 tab and move the pin into a folder, then Keep Awake.
click 60 83 3
sleep 0.6
click 100 139
sleep 0.8
click 36 48 3
sleep 0.6
click 85 142
sleep 0.6
xdo type --delay 30 'News'
xdo key Return
sleep 0.8
click 36 80 3
sleep 0.6
click 80 139
sleep 0.5
shot "$WORK/pins.png"
if command -v tesseract >/dev/null 2>&1; then
    PINS="$(ocr_crop "$WORK/pins.png" 0 30 180 160 250)"
    echo "$PINS" | grep -qi "news" || { echo "FAIL: pin folder missing: $PINS" >&2; exit 1; }
fi

stop_app "$WID"
python3 - "$WORK/config/search-linux/session.ini" <<'PY'
import configparser, sys
cp = configparser.ConfigParser()
cp.optionxform = str
cp.read(sys.argv[1])
def get(sec, key, default=None):
    return cp.get(sec, key, fallback=default)
assert get("session", "pin-count") == "1", "one pin expected"
assert get("space0", "group-count") == "1", "one group expected"
assert get("space0", "tab-count") == "3", "three tabs expected"
assert get("space0-group0", "name") == "Work", "group name Work"
assert get("space0-tab0", "group") == "1", "first tab moved into group"
assert get("space0-tab0", "keep-awake") == "true", "tab keep-awake persisted"
assert get("space0-tab2", "group") == "1", "third tab in group"
assert get("pin0", "folder") == "News", "pin folder persisted"
assert get("pin0", "keep-awake") == "true", "pin keep-awake persisted"
print("session persistence: ok")
PY

# ── Phase 2: scroll and back/forward history restored after sleep ───────────
start_app "$WORK/app2.log" \
    "file://$WORK/pages/a.html" "file://$WORK/pages/page3.html"
wait_title "Page 3"
sleep 1.5
click 60 55
wait_title "History A"
sleep 0.8
click 291 280
wait_title "History B"
sleep 0.8
move 700 400
xdo click --repeat 90 --delay 10 5
sleep 0.8
shot "$WORK/scrolled.png"
if command -v tesseract >/dev/null 2>&1; then
    SCROLLED="$(ocr_crop "$WORK/scrolled.png" 200 40 900 740 100)"
    echo "$SCROLLED" | grep -q "BOTTOM MARKER" || { echo "FAIL: page not scrolled before sleep: $SCROLLED" >&2; exit 1; }
fi
click 60 83
wait_title "Page 3"
sleep 0.5
xdo key ctrl+t
move 800 500
sleep 4
wait_row_sleeping 55 "$WORK/s2.png"
click 60 55
move 800 500
wait_title "History B"
sleep 2.5
shot "$WORK/restored.png"
if command -v tesseract >/dev/null 2>&1; then
    RESTORED="$(ocr_crop "$WORK/restored.png" 200 40 900 740 100)"
    echo "$RESTORED" | grep -q "BOTTOM MARKER" || { echo "FAIL: scroll position not restored: $RESTORED" >&2; exit 1; }
fi
xdo key ctrl+bracketleft
wait_title "History A"
stop_app "$WID"

echo "tabs UI: all passed"
