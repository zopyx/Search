#!/bin/bash
# UI test for drag-and-drop ordering of bookmarks: on the bookmarks bar
# (reorder next to another bookmark, drop onto a folder to move it inside)
# and in the bookmarks panel (drag a row above another one). Every drop must
# persist into bookmarks.ini. Runs under Xvfb :93 with xdotool, ImageMagick
# import and tesseract. No external network.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:93}"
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

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-bm-order-ui.XXXXXX")"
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
fail() {
    echo "FAIL: $*" >&2
    exit 1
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
welcomed=true
EOF
BOOKMARKS="$WORK/config/search-linux/bookmarks.ini"
cat > "$BOOKMARKS" <<'EOF'
[bookmarks]
count=4

[folders]
count=1

[folder0]
name=Docs

[bookmark0]
url=https://alpha.example/
title=Alpha
time=100

[bookmark1]
url=https://beta.example/
title=Beta
time=101

[bookmark2]
url=https://gamma.example/
title=Gamma
time=102

[bookmark3]
url=https://docs.example/
title=Inside
time=103
folder=Docs
EOF

XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" GDK_BACKEND=x11 \
    DISPLAY=":$DISPLAY_NAME" "$LINUX/search" \
    "file://$HERE/sidebar_layout_test_page.html" >>"$WORK/app.log" 2>&1 &
app_pid=$!
WID=""
for _ in $(seq 1 150); do
    WID="$(xdo search --onlyvisible --name 'Sidebar Test' 2>/dev/null | head -1 || true)"
    [ -n "$WID" ] && break
    sleep 0.1
done
[ -n "$WID" ] || fail "browser window did not appear"
sleep 1.5

# Print "x y width height" of an OCR word inside a screen region.
ocr_word_pos() {
    local png="$1" word="$2" xmin="$3" xmax="$4" ymin="$5" ymax="$6"
    WORD="$word" XMIN="$xmin" XMAX="$xmax" YMIN="$ymin" YMAX="$ymax" \
        python3 - "$png" <<'PY'
import os, subprocess, sys
out = subprocess.check_output(["tesseract", sys.argv[1], "stdout", "tsv"],
                              stderr=subprocess.DEVNULL, text=True)
word = os.environ["WORD"].lower()
xmin = int(os.environ["XMIN"]); xmax = int(os.environ["XMAX"])
ymin = int(os.environ["YMIN"]); ymax = int(os.environ["YMAX"])
for line in out.splitlines()[1:]:
    parts = line.split("\t")
    if len(parts) < 12:
        continue
    text = parts[11].strip().lower().strip(".,;:()[]")
    if text != word:
        continue
    try:
        conf = float(parts[10])
        left = int(parts[6]); top = int(parts[7])
        width = int(parts[8]); height = int(parts[9])
    except ValueError:
        continue
    cx = left + width / 2.0; cy = top + height / 2.0
    if conf >= 35 and xmin <= cx <= xmax and ymin <= cy <= ymax:
        print(int(cx), int(cy), width, height)
        break
PY
}
# Position of a word in the bookmarks bar strip at the top of the window.
bar_pos() {
    local png pos
    for _ in $(seq 1 20); do
        png="$(shot "bar_$1" | tail -1)"
        pos="$(ocr_word_pos "$png" "$1" 190 1200 0 60 || true)"
        if [ -n "$pos" ]; then echo "$pos"; return 0; fi
        sleep 0.25
    done
    return 1
}
bar_has() {
    local png
    png="$(shot "barcheck_$1" | tail -1)"
    [ -n "$(ocr_word_pos "$png" "$2" 190 1200 0 60 || true)" ]
}
# Press at x1,y1, move in steps and release at x2,y2.
drag() {
    local x1="$1" y1="$2" x2="$3" y2="$4" i x y
    xdo mousemove "$x1" "$y1"
    sleep 0.25
    xdo mousedown 1
    sleep 0.25
    for i in 1 2 3 4 5 6 7 8; do
        x=$(( x1 + (x2 - x1) * i / 8 ))
        y=$(( y1 + (y2 - y1) * i / 8 ))
        xdo mousemove "$x" "$y"
        sleep 0.08
    done
    sleep 0.35
    xdo mouseup 1
    sleep 0.9
}
# Wait until bookmarks.ini lists the bookmarks in the expected order as
# "name:folder,..." ("name" = host without https:// and .example/).
expect_bookmarks() {
    local expected="$1"
    for _ in $(seq 1 25); do
        if ORDER_FILE="$BOOKMARKS" EXPECTED="$expected" python3 - <<'PY'
import configparser, os, sys
p = configparser.RawConfigParser()
p.read(os.environ["ORDER_FILE"])
n = int(p["bookmarks"].get("count", "0"))
got = []
for i in range(n):
    sec = p[f"bookmark{i}"]
    url = sec.get("url", "")
    name = url.replace("https://", "").replace(".example/", "").replace(".example", "")
    got.append(f"{name}:{sec.get('folder', '')}")
if ",".join(got) != os.environ["EXPECTED"]:
    sys.exit(1)
PY
        then
            return 0
        fi
        sleep 0.2
    done
    grep -E '^(url|title|folder)=' "$BOOKMARKS" | tr '\n' ' ' >&2 || true
    fail "bookmarks.ini order != $expected"
}

# ── 1. Bar: drag Gamma onto the left half of Alpha -> Gamma before Alpha ──
shot start >/dev/null
gam="$(bar_pos Gamma || true)"
alp="$(bar_pos Alpha || true)"
[ -n "$gam" ] || fail "Gamma not found in the bookmarks bar"
[ -n "$alp" ] || fail "Alpha not found in the bookmarks bar"
gx="${gam%% *}"; gy="$(echo "$gam" | awk '{print $2}')"
ax="${alp%% *}"; ay="$(echo "$alp" | awk '{print $2}')"
drag "$gx" "$gy" "$((ax - 9))" "$ay"
expect_bookmarks "gamma:,alpha:,beta:,docs:Docs"
png="$(shot bar_reordered | tail -1)"
nx="$(ocr_word_pos "$png" Gamma 190 1200 0 60 | awk '{print $1}' || true)"
nx_a="$(ocr_word_pos "$png" Alpha 190 1200 0 60 | awk '{print $1}' || true)"
[ -n "$nx" ] && [ -n "$nx_a" ] || fail "bar lost Gamma or Alpha after reorder"
[ "$nx" -lt "$nx_a" ] || fail "bar shows Gamma right of Alpha after reorder"
echo "ok: bar drag reorders top-level bookmarks and persists"

# ── 2. Bar: drag Beta onto the Docs folder -> Beta moves into Docs ────────
bet="$(bar_pos Beta || true)"
doc="$(bar_pos Docs || true)"
[ -n "$bet" ] || fail "Beta not found in the bookmarks bar"
[ -n "$doc" ] || fail "Docs folder not found in the bookmarks bar"
drag "${bet%% *}" "$(echo "$bet" | awk '{print $2}')" \
     "${doc%% *}" "$(echo "$doc" | awk '{print $2}')"
expect_bookmarks "gamma:,alpha:,docs:Docs,beta:Docs"
if bar_has x Beta; then
    fail "Beta still on the bar after dropping it into Docs"
fi
echo "ok: dropping a bookmark onto a folder moves it inside"

# ── 3. Panel: drag Alpha above Gamma ──────────────────────────────────────
# Bookmarks › Show Bookmarks (Ctrl+Shift+B) opens the panel.
xdo key ctrl+shift+b
for _ in $(seq 1 20); do
    sleep 0.3
    png="$(shot panel | tail -1)"
    sort_btn="$(ocr_word_pos "$png" Sort 850 1200 80 180 || true)"
    [ -n "$sort_btn" ] && break
done
[ -n "$sort_btn" ] || fail "bookmarks panel did not open"
alp="$(ocr_word_pos "$png" Alpha 860 1180 180 700 || true)"
gam="$(ocr_word_pos "$png" Gamma 860 1180 180 700 || true)"
[ -n "$alp" ] || fail "Alpha row not found in the bookmarks panel"
[ -n "$gam" ] || fail "Gamma row not found in the bookmarks panel"
ax="${alp%% *}"; ay="$(echo "$alp" | awk '{print $2}')"
gx="${gam%% *}"; gy="$(echo "$gam" | awk '{print $2}')"
[ "$ay" -gt "$gy" ] || fail "panel rows not in expected starting order"
drag "$ax" "$ay" "$gx" "$((gy - 3))"
expect_bookmarks "alpha:,gamma:,docs:Docs,beta:Docs"
png="$(shot panel_reordered | tail -1)"
ay2="$(ocr_word_pos "$png" Alpha 860 1180 180 700 | awk '{print $2}' || true)"
gy2="$(ocr_word_pos "$png" Gamma 860 1180 180 700 | awk '{print $2}' || true)"
[ -n "$ay2" ] && [ -n "$gy2" ] || fail "panel lost Alpha or Gamma after reorder"
[ "$ay2" -lt "$gy2" ] || fail "panel still shows Alpha below Gamma after reorder"
echo "ok: panel drag reorders bookmarks and persists"

echo "bookmarks reorder UI: all passed"
