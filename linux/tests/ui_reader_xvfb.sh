#!/bin/bash
# Xvfb UI test for the reading tools: reader options (font/width/theme),
# page outline panel with jump, find indicator + scroll markers, Ctrl+wheel
# zoom persisted per site, AutoScroll, and scroll position remembered when
# switching tabs. Runs against a local HTTP page on display :63.
#
#   make -C linux && ./tests/ui_reader_xvfb.sh
#
# Needs Xvfb, /tmp/xdo/usr/bin/xdotool, ImageMagick import/convert, python3
# and (for text checks) tesseract.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NUM="${UI_READER_DISPLAY:-63}"
DISPLAY_NUM="${DISPLAY_NUM#:}"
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

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-reader-ui.XXXXXX")"
server_pid=""
xvfb_pid=""
app_pid=""
cleanup() {
    set +e
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null
    [ -n "$server_pid" ] && kill "$server_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$WORK/shots" ]; then
        mkdir -p "$EVIDENCE_DIR"
        cp -f "$WORK"/shots/*.png "$WORK/app.log" "$WORK/zoom_after.ini" "$EVIDENCE_DIR/" 2>/dev/null || true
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
reader-font-size=24
reader-line-width=520
reader-theme=sepia
EOF

python3 -m http.server "$PORT" --bind 127.0.0.1 --directory "$HERE" >"$WORK/http.log" 2>&1 &
server_pid=$!
for _ in $(seq 1 50); do
    if (echo >/dev/tcp/127.0.0.1/"$PORT") 2>/dev/null; then break; fi
    sleep 0.1
done

if ! DISPLAY=":$DISPLAY_NUM" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1; then
    Xvfb ":$DISPLAY_NUM" -screen 0 1400x900x24 -nolisten tcp >/dev/null 2>&1 &
    xvfb_pid=$!
    for _ in $(seq 1 50); do
        if DISPLAY=":$DISPLAY_NUM" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1; then break; fi
        sleep 0.1
    done
fi

DISPLAY=":$DISPLAY_NUM" GDK_BACKEND=x11 \
    XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \
    "$LINUX/search" "http://127.0.0.1:$PORT/reader_test_page.html" >"$WORK/app.log" 2>&1 &
app_pid=$!

xdo() { DISPLAY=":$DISPLAY_NUM" "$XDOTOOL" "$@"; }
shot() { import -display ":$DISPLAY_NUM" -window root "$WORK/shots/$1.png"; }
ocr() { tesseract "$1" stdout 2>/dev/null | tr '\n' ' '; }
fail() { echo "FAIL: $*" >&2; exit 1; }
diff_px() { compare -metric AE "$1" "$2" null: 2>&1 | awk '{print $1}' || true; }

WID=""
for _ in $(seq 1 100); do
    WID="$(xdo search --onlyvisible --name '^Reader Test Article$' 2>/dev/null | head -1 || true)"
    if [ -n "$WID" ]; then break; fi
    sleep 0.2
done
[ -n "$WID" ] || { echo "FAIL: browser window did not appear" >&2; cat "$WORK/app.log" >&2 || true; exit 1; }
xdo windowfocus --sync "$WID" || true
eval "$(xdo getwindowgeometry --shell "$WID")"
PAGE_X=$((X + WIDTH * 55 / 100))
PAGE_Y=$((Y + HEIGHT * 55 / 100))
xdo mousemove "$PAGE_X" "$PAGE_Y"

# 1. Reader mode with seeded options (24 px, 520 px, sepia).
xdo key ctrl+shift+r
sleep 1.5
shot "01_reader"
READER_TEXT="$(ocr "$WORK/shots/01_reader.png")"
echo "$READER_TEXT" | grep -q "Reader Test Article" || fail "reader title missing: $READER_TEXT"
SOURCE_TEXT="$(convert "$WORK/shots/01_reader.png" -crop 620x95+400+135 +repage -resize 200% png:- | tesseract - stdout 2>/dev/null | tr '\n' ' ')"
echo "$SOURCE_TEXT" | grep -qiE "From|127" || fail "reader source line missing: $SOURCE_TEXT"
echo "$READER_TEXT" | grep -qi "Sidebar promo" && fail "reader kept sidebar: $READER_TEXT"
# The sepia background is #f4ecd8; sample a blank strip near the top.
SEPIA="$(convert "$WORK/shots/01_reader.png" -format '%[pixel:p{300,60}]' info:)"
echo "$SEPIA" | grep -qiE 'srgb\(24[0-9],23[0-9],21[0-9]\)|#F4ECD8|srgb\(244,236,216\)' || \
    fail "reader sepia background not applied (got $SEPIA)"

# 2. Page outline panel and jump to heading.
xdo key ctrl+shift+o
sleep 1
shot "02_outline"
OUTLINE_TEXT="$(ocr "$WORK/shots/02_outline.png")"
echo "$OUTLINE_TEXT" | grep -qi "Outline" || fail "outline panel title missing: $OUTLINE_TEXT"
echo "$OUTLINE_TEXT" | grep -q "Second Section" || fail "outline headings missing: $OUTLINE_TEXT"
echo "$OUTLINE_TEXT" | grep -q "Subsection Beta" || fail "outline h3 missing: $OUTLINE_TEXT"
# Click the "Third Section" row near the bottom of the outline panel and
# verify the article jumps there.
xdo mousemove $((X + WIDTH - 270)) $((Y + 360))
xdo click 1
sleep 1.0
shot "02b_outline_jump"
JUMP_TEXT="$(ocr "$WORK/shots/02b_outline_jump.png")"
echo "$JUMP_TEXT" | grep -q "Third Section" || fail "outline jump did not reveal Third Section: $JUMP_TEXT"
echo "$JUMP_TEXT" | grep -qi "Paragraph twenty six" || fail "outline jump did not scroll to section body: $JUMP_TEXT"
JUMP_DIFF="$(diff_px "$WORK/shots/02_outline.png" "$WORK/shots/02b_outline_jump.png")"
[ "${JUMP_DIFF:-0}" -gt 10000 ] || fail "outline click did not change the page (diff=$JUMP_DIFF)"
# Close outline again so the page has focus for find/zoom.
xdo key Escape
sleep 0.4

# 3. Find in page: current/total count and scroll marker rail.
xdo key ctrl+f
sleep 0.3
xdo type --delay 25 'needle'
sleep 1.0
shot "03_find"
LABEL_GEOM="70x36+$((X + WIDTH - 85))+$((Y + 55))"
convert "$WORK/shots/03_find.png" -crop "$LABEL_GEOM" +repage -colorspace Gray "$WORK/label1.png"
DARK1="$(convert "$WORK/label1.png" -threshold 55% -format '%[fx:1-mean]' info:)"
python3 - "$DARK1" <<'PY' || fail "find count label is empty"
import sys
v = float(sys.argv[1])
assert v > 0.01, "no dark count glyphs in label (dark fraction %s)" % v
PY
# Rail ticks are amber (#f5b13e) and current is red (#e5484d) at the right edge.
RAIL_PIXELS="$(convert "$WORK/shots/03_find.png" -crop 16x700+$((X + WIDTH - 16))+$((Y + 100)) +repage -format %c histogram:info:- | grep -iE 'E5484D|F5B13E|F59E0B|F5A|E5A' | head -3 || true)"
[ -n "$RAIL_PIXELS" ] || fail "find scroll marker rail not visible"
xdo key Return
sleep 0.6
shot "04_find_next"
convert "$WORK/shots/04_find_next.png" -crop "$LABEL_GEOM" +repage -colorspace Gray "$WORK/label2.png"
LABEL_DIFF="$(diff_px "$WORK/label1.png" "$WORK/label2.png")"
[ "${LABEL_DIFF:-0}" -gt 5 ] || fail "find count did not advance after Return (label diff=$LABEL_DIFF)"
PAGE_DIFF="$(diff_px "$WORK/shots/03_find.png" "$WORK/shots/04_find_next.png")"
[ "${PAGE_DIFF:-0}" -gt 1000 ] || fail "find next did not move to the next match (diff=$PAGE_DIFF)"
xdo key Escape
sleep 0.3

# 4. Ctrl+wheel zoom persists per site.
xdo keydown ctrl
xdo mousemove "$PAGE_X" "$PAGE_Y"
xdo click 4
sleep 0.2
xdo click 4
sleep 0.4
xdo keyup ctrl
sleep 0.4
[ -f "$WORK/config/search-linux/zooms.ini" ] || fail "zooms.ini was not written by Ctrl+wheel"
grep -q "127.0.0.1" "$WORK/config/search-linux/zooms.ini" || fail "wheel zoom not saved per host"
grep -qE '127\.0\.0\.1=(1\.21|1\.331)' "$WORK/config/search-linux/zooms.ini" || fail "wheel zoom value missing"
cp "$WORK/config/search-linux/zooms.ini" "$WORK/zoom_after.ini"
# Reset zoom with Ctrl+0 so later screenshots are at 100% and the site entry is dropped.
xdo key ctrl+0
sleep 0.3
grep -q "127.0.0.1" "$WORK/config/search-linux/zooms.ini" && fail "Ctrl+0 did not reset the saved zoom" || true

# 5. AutoScroll moves the page down and stops when toggled off.
xdo key ctrl+Home
sleep 0.3
shot "05_before_autoscroll"
xdo key ctrl+shift+a
sleep 1.6
shot "06_autoscroll"
xdo key ctrl+shift+a
sleep 0.3
DIFF="$(diff_px "$WORK/shots/05_before_autoscroll.png" "$WORK/shots/06_autoscroll.png")"
[ "${DIFF:-0}" -gt 1000 ] || fail "AutoScroll did not move the page (diff=$DIFF)"

# 6. Scroll position remembered when switching tabs.
xdo key ctrl+Home
sleep 0.3
xdo mousemove "$PAGE_X" "$PAGE_Y"
xdo click 5
sleep 0.1
xdo click 5
sleep 0.1
xdo click 5
xdo click 5
sleep 0.8
shot "07_tab1_scrolled"
xdo key ctrl+t
sleep 0.5
xdo key ctrl+1
sleep 0.8
shot "08_tab1_restored"
DIFF2="$(diff_px "$WORK/shots/07_tab1_scrolled.png" "$WORK/shots/08_tab1_restored.png")"
[ "${DIFF2:-999999}" -lt 20000 ] || fail "scroll position not restored after tab switch (diff=$DIFF2)"

# 7. Settings › General shows the reader options and keeps the saved values.
xdo key ctrl+comma
sleep 0.8
SET_WID=""
for _ in $(seq 1 50); do
    SET_WID="$(xdo search --onlyvisible --name '^Settings$' 2>/dev/null | head -1 || true)"
    [ -n "$SET_WID" ] && break
    sleep 0.1
done
[ -n "$SET_WID" ] || fail "Settings dialog did not open"
shot "09_settings"
SET_TEXT="$(ocr "$WORK/shots/09_settings.png")"
echo "$SET_TEXT" | grep -qi "Reader text size" || fail "reader font control missing in Settings: $SET_TEXT"
echo "$SET_TEXT" | grep -qi "Reader theme" || fail "reader theme control missing in Settings: $SET_TEXT"
xdo key Escape
sleep 0.4

grep -q "reader-font-size=24" "$WORK/config/search-linux/settings.ini" || fail "reader settings lost"
grep -q "reader-line-width=520" "$WORK/config/search-linux/settings.ini" || fail "reader width settings lost"
grep -q "reader-theme=sepia" "$WORK/config/search-linux/settings.ini" || fail "reader theme settings lost"

echo "reader UI: all passed"
