#!/bin/bash
# UI test for the icons-only strip close button (issue #21):
# hovering a tab tile for 0.5 s shows a small corner ×; clicking it closes
# that tab without switching to it. Runs under Xvfb :48 with xdotool.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:48}"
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

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-icons-close.XXXXXX")"
mkdir -p "$WORK/config/search-linux" "$WORK/data" "$WORK/shots"
xvfb_pid=""
app_pid=""
cleanup() {
    set +e
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ -n "${EVIDENCE_DIR:-}" ]; then
        mkdir -p "$EVIDENCE_DIR"
        cp -f "$WORK"/shots/*.png "$EVIDENCE_DIR/" 2>/dev/null || true
        cp -f "$WORK/app.log" "$EVIDENCE_DIR/" 2>/dev/null || true
    fi
    [ "${KEEP_UI_WORK:-0}" = "1" ] && echo "kept $WORK" >&2
    rm -rf "$WORK"
}
trap cleanup EXIT

if ! DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1; then
    Xvfb ":$DISPLAY_NAME" -screen 0 1400x900x24 -nolisten tcp >/dev/null 2>&1 &
    xvfb_pid=$!
    for _ in $(seq 1 50); do
        if DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1; then break; fi
        sleep 0.1
    done
fi

xdo() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" "$@"; }
shot() {
    DISPLAY=":$DISPLAY_NAME" import -window root "$WORK/shots/$1.png"
    echo "$WORK/shots/$1.png"
}
wait_window() {
    local name="$1" id=""
    for _ in $(seq 1 150); do
        id="$(xdo search --onlyvisible --name "$name" 2>/dev/null | head -1 || true)"
        if [ -n "$id" ]; then echo "$id"; return 0; fi
        sleep 0.1
    done
    echo "FAIL: window '$name' did not appear" >&2
    tail -30 "$WORK/app.log" >&2 || true
    exit 1
}
wait_title() {
    local wid="$1" want="$2" got=""
    for _ in $(seq 1 150); do
        got="$(xdo getwindowname "$wid" 2>/dev/null || true)"
        if [ "$got" = "$want" ]; then return 0; fi
        sleep 0.1
    done
    echo "FAIL: window title '$got', expected '$want'" >&2
    exit 1
}
# Number of dark pixels in the corner where the icons-only × appears.
dark_corner_pixels() {
    DARK_PNG="$1" python3 - "$1" <<'PY'
import os, sys
from PIL import Image
im = Image.open(sys.argv[1]).convert("RGB")
n = 0
for y in range(102, 121):
    for x in range(5, 24):
        r, g, b = im.getpixel((x, y))
        if r < 150 and g < 150 and b < 150:
            n += 1
print(n)
PY
}

cat > "$WORK/config/search-linux/settings.ini" <<'EOF'
[general]
engine=google
theme=light
proxy=
block-ads=false
restore-session=false
sidebar=true
bookmarks-bar=true
layout=sidebar
sidebar-icons-only=true
sidebar-newtab=true
sidebar-bookmarks=true
sidebar-downloads=true
sidebar-profile=true
high-contrast-tabs=false
roomy-tabs=false
EOF

XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" GDK_BACKEND=x11 \
    DISPLAY=":$DISPLAY_NAME" "$LINUX/search" \
    "file://$HERE/sidebar_layout_test_page.html" \
    "file://$HERE/sidebar_second_page.html" >>"$WORK/app.log" 2>&1 &
app_pid=$!
WID="$(wait_window 'Second Tab')"
wait_title "$WID" "Second Tab"
sleep 1.0

# No close button before hovering.
S0="$(shot 00-tab1-idle)"
IDLE_DARK="$(dark_corner_pixels "$S0")"
if [ "$IDLE_DARK" -gt 10 ]; then
    echo "FAIL: icons-only close button visible without hover ($IDLE_DARK dark pixels)" >&2
    exit 1
fi

# Hover the first tile for longer than 0.5 s: the corner × appears.
xdo mousemove 26 112
sleep 0.8
S1="$(shot 01-tab1-hover)"
HOVER_DARK="$(dark_corner_pixels "$S1")"
if [ "$HOVER_DARK" -lt 25 ]; then
    echo "FAIL: hover close button did not appear on the icons-only tile ($HOVER_DARK dark pixels)" >&2
    exit 1
fi

# Clicking the × closes the background tab without switching to it.
xdo mousemove 14 112 click 1
sleep 0.8
wait_title "$WID" "Second Tab"

# Clicking the tile where the closed tab sat must still show the second tab;
# if the first tab were still open, this would activate it ("Sidebar Test").
xdo mousemove 26 112 click 1
sleep 0.6
wait_title "$WID" "Second Tab"
shot 02-after-close >/dev/null

# Close button is hidden again when the pointer leaves.
xdo mousemove 500 500
sleep 0.4
S3="$(shot 03-after-leave)"
LEAVE_DARK="$(dark_corner_pixels "$S3")"
if [ "$LEAVE_DARK" -gt 10 ]; then
    echo "FAIL: close button stayed visible after leaving the tile ($LEAVE_DARK dark pixels)" >&2
    exit 1
fi

echo "icons-only close UI: all passed"
