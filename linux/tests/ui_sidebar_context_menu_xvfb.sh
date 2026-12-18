#!/bin/bash
# UI test for the sidebar column menu (right-click on the sidebar where no tab
# row answers): New Tab, Reopen Closed Tab, Hide Sidebar, Sidebar Settings….
# A right-click on a tab row must still open the tab's own menu, not the column
# menu. Runs under Xvfb :81 with xdotool, ImageMagick import and tesseract.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:81}"
XDOTOOL="${XDOTOOL:-/tmp/xdo/usr/bin/xdotool}"
DISPLAY_NAME="${DISPLAY_NAME#:}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in Xvfb python3 import tesseract "$XDOTOOL"; do
    if ! command -v "$tool" >/dev/null 2>&1 && [ ! -x "$tool" ]; then
        echo "missing required tool: $tool" >&2
        exit 2
    fi
done
if [ ! -x "$LINUX/search.bin" ]; then
    echo "missing $LINUX/search.bin — run make -C linux first" >&2
    exit 2
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-sidebar-menu.XXXXXX")"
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
ocr_has() {
    local png="$1" word="$2"
    tesseract "$png" stdout 2>/dev/null | tr '[:upper:]' '[:lower:]' | grep -qi -- "$word"
}
ocr_click_word_within() {
    local png="$1" word="$2" xmax="$3" ymin="$4" ymax="$5"
    local pos
    pos="$(WORD="$word" XMAX="$xmax" YMIN="$ymin" YMAX="$ymax" python3 - "$png" <<'PY'
import os, subprocess, sys
out = subprocess.check_output(["tesseract", sys.argv[1], "stdout", "tsv"],
                              stderr=subprocess.DEVNULL, text=True)
word = os.environ["WORD"].lower().strip(".,;:()[]…")
xmax = int(os.environ["XMAX"]); ymin = int(os.environ["YMIN"]); ymax = int(os.environ["YMAX"])
for line in out.splitlines():
    parts = line.split("\t")
    if len(parts) < 12:
        continue
    text = parts[11].strip().lower().strip(".,;:()[]…")
    if text != word:
        continue
    try:
        conf = float(parts[10])
        left = int(parts[6]); top = int(parts[7])
        width = int(parts[8]); height = int(parts[9])
    except ValueError:
        continue
    if conf >= 35 and left < xmax and ymin <= top + height / 2 <= ymax:
        print(int(left + width / 2), int(top + height / 2))
        break
PY
)" || true
    if [ -z "$pos" ]; then
        echo "FAIL: OCR could not find '$word' in $png" >&2
        exit 1
    fi
    xdo mousemove ${pos%% *} ${pos##* } click 1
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
sidebar-icons-only=false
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

# Close the second tab so "Reopen Closed Tab" is enabled (its greyed-out
# label is too faint for OCR) and can be exercised from the column menu.
xdo key ctrl+w
wait_title "$WID" "Sidebar Test"

# ── 1. Empty sidebar column: the column menu ────────────────────────────────
xdo mousemove 80 400 click 3
sleep 0.7
png="$(shot column_menu)"
for word in "Reopen Closed Tab" "Hide Sidebar" "Sidebar Settings"; do
    if ! ocr_has "$png" "$word"; then
        echo "FAIL: column menu is missing '$word' ($png)" >&2
        exit 1
    fi
done
if ocr_has "$png" "Pin Tab"; then
    echo "FAIL: column menu on empty sidebar shows a tab menu ($png)" >&2
    exit 1
fi
echo "ok: empty sidebar opens the column menu"

# Reopen the tab from the column menu.
ocr_click_word_within "$png" "reopen" 200 300 650
wait_title "$WID" "Second Tab"
echo "ok: Reopen Closed Tab restored the tab"

# ── 2. A tab row keeps its own menu ─────────────────────────────────────────
xdo key Escape
sleep 0.3
xdo mousemove 100 54 click 3
sleep 0.7
png="$(shot row_menu)"
if ! ocr_has "$png" "Duplicate Tab" || ! ocr_has "$png" "Close Tab"; then
    echo "FAIL: right-click on a tab row did not open the tab menu ($png)" >&2
    exit 1
fi
if ocr_has "$png" "Hide Sidebar"; then
    echo "FAIL: right-click on a tab row also opened the column menu ($png)" >&2
    exit 1
fi
echo "ok: tab row keeps its tab menu"

# ── 3. New Tab from the column menu ─────────────────────────────────────────
xdo key Escape
sleep 0.3
# The first item ("New Tab") carries the focus ring, which makes its label
# unreadable for tesseract; activate it with Return instead.
xdo mousemove 80 400 click 3
sleep 0.7
xdo key Return
sleep 0.8
wait_title "$WID" "Search"
echo "ok: New Tab opened a new tab"

# ── 4. Sidebar Settings… from the column menu ───────────────────────────────
xdo mousemove 80 400 click 3
sleep 0.7
png="$(shot column_menu_before_settings)"
ocr_click_word_within "$png" "settings." 200 300 700
settings_id="$(wait_window 'Settings')"
if [ -z "$settings_id" ]; then
    echo "FAIL: Sidebar Settings… did not open Settings" >&2
    exit 1
fi
echo "ok: Sidebar Settings… opened Settings"

echo "sidebar context menu UI: all passed"
