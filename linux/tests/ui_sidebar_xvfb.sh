#!/bin/bash
# UI test for the Sidebar & Tabs options under Xvfb :66: sidebar layout with
# configurable buttons and "What's playing", folding to the icons-only strip
# (persisted across a restart), switching to tabs across the top in Settings
# (persisted), and clicking a tab in the horizontal top strip.
# Uses /tmp/xdo/usr/bin/xdotool, ImageMagick import and tesseract.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:66}"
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

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-sidebar-ui.XXXXXX")"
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
    if [ "${KEEP_UI_WORK:-0}" = "1" ]; then
        echo "kept $WORK" >&2
    else
        rm -rf "$WORK"
    fi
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
# Print "x y" of the first matching OCR word (optionally constrained to y range
# and chosen by a simple mode: first, last, biggest).
ocr_find() {
    local png="$1" word="$2" miny="${3:-0}" maxy="${4:-9999}" mode="${5:-first}"
    WORD="$word" MINY="$miny" MAXY="$maxy" MODE="$mode" python3 - "$png" <<'PY'
import csv, io, os, subprocess, sys
path = sys.argv[1]
word = os.environ["WORD"].lower()
miny = int(os.environ["MINY"]); maxy = int(os.environ["MAXY"]); mode = os.environ["MODE"]
out = subprocess.check_output(["tesseract", path, "stdout", "tsv"],
                              stderr=subprocess.DEVNULL, text=True)
hits = []
for row in csv.DictReader(io.StringIO(out), delimiter="\t"):
    text = (row.get("text") or "").strip().lower().strip(".,;:()[]")
    if text != word:
        continue
    try:
        conf = float(row.get("conf", "0"))
        top = int(row["top"]); height = int(row["height"]); left = int(row["left"]); width = int(row["width"])
    except Exception:
        continue
    if conf < 35:
        continue
    y = top + height / 2; x = left + width / 2
    if miny <= y <= maxy:
        hits.append((x, y, height))
if not hits:
    sys.exit(1)
if mode == "last":
    best = hits[-1]
elif mode == "biggest":
    best = max(hits, key=lambda h: h[2])
else:
    best = hits[0]
print(int(best[0]), int(best[1]))
PY
}
ocr_click() {
    local png="$1" word="$2" miny="${3:-0}" maxy="${4:-9999}" mode="${5:-first}"
    local pos x y
    pos="$(ocr_find "$png" "$word" "$miny" "$maxy" "$mode")" || {
        echo "FAIL: OCR could not find '$word' in $png" >&2; exit 1; }
    x="${pos%% *}"; y="${pos##* }"
    xdo mousemove "$x" "$y" click 1
    sleep 0.4
}
ocr_has() {
    local png="$1" word="$2"
    tesseract "$png" stdout 2>/dev/null | tr '[:upper:]' '[:lower:]' | grep -qi -- "$word"
}
# OCR on a cropped, enlarged region: the sidebar's grey small labels read
# reliably only when the strip is enlarged on its own.
ocr_has_region() {
    local png="$1" x="$2" y="$3" w="$4" h="$5" word="$6"
    convert "$png" -crop "${w}x${h}+${x}+${y}" +repage -resize 250% "$WORK/crop.png"
    tesseract "$WORK/crop.png" stdout 2>/dev/null | tr '[:upper:]' '[:lower:]' | grep -qi -- "$word"
}

write_settings() {
    cat > "$WORK/config/search-linux/settings.ini" <<EOF
[general]
engine=google
theme=light
proxy=
block-ads=false
restore-session=false
sidebar=true
bookmarks-bar=true
layout=${1:-sidebar}
sidebar-icons-only=${2:-false}
sidebar-newtab=true
sidebar-bookmarks=${3:-true}
sidebar-downloads=true
sidebar-profile=true
high-contrast-tabs=false
roomy-tabs=false
EOF
}

start_app() {
    XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" GDK_BACKEND=x11 \
        DISPLAY=":$DISPLAY_NAME" "$LINUX/search" \
        "file://$HERE/sidebar_layout_test_page.html" \
        "file://$HERE/sidebar_second_page.html" >>"$WORK/app.log" 2>&1 &
    app_pid=$!
    WID="$(wait_window 'Second Tab')"
    wait_title "$WID" "Second Tab"
}
stop_app() {
    if [ -n "$app_pid" ]; then
        kill "$app_pid" 2>/dev/null || true
        wait "$app_pid" 2>/dev/null || true
        app_pid=""
    fi
}

# ── 1. Sidebar layout: buttons, media panel ────────────────────────────────
write_settings sidebar false true
start_app
sleep 1.2
S1="$(shot 01-sidebar-layout)"
for word in "Bookmarks" "Profile" "playing" "Tone"; do
    if ! ocr_has_region "$S1" 0 0 186 800 "$word"; then
        echo "FAIL: sidebar layout screenshot missing '$word'" >&2
        exit 1
    fi
done

# Media control: Mute talks to the page over JS and the panel shows Unmute.
ocr_click "$S1" "Mute" 600 860 last
sleep 0.8
S1B="$(shot 01b-sidebar-media-muted)"
if ! ocr_has_region "$S1B" 0 700 186 100 "Unmute"; then
    echo "FAIL: What's playing Mute did not reach the media element" >&2
    exit 1
fi
ocr_click "$S1B" "Unmute" 700 860 last
sleep 0.5

# ── 2. Fold the sidebar to the icons-only strip (button in the header) ─────
xdo mousemove 128 18 click 1
sleep 0.6
grep -q '^sidebar-icons-only=true' "$WORK/config/search-linux/settings.ini" || {
    echo "FAIL: compact sidebar setting was not saved" >&2; exit 1; }
S2="$(shot 02-icons-only)"
if ocr_has_region "$S2" 0 0 60 800 "Bookmarks" || ocr_has_region "$S2" 0 0 60 800 "Profile"; then
    echo "FAIL: icons-only strip still shows sidebar button titles" >&2; exit 1
fi
WIDTH="$(python3 - "$S2" <<'PY'
import sys
from PIL import Image
im = Image.open(sys.argv[1]).convert("RGB")
y = 500
for x in range(0, 400):
    if im.getpixel((x, y)) != (255, 255, 255):
        print(x); break
else:
    print(999)
PY
)"
if [ "$WIDTH" -lt 45 ] || [ "$WIDTH" -gt 65 ]; then
    echo "FAIL: icons-only sidebar width is $WIDTH, expected ~52" >&2; exit 1
fi

# Restart: the folded sidebar persists.
stop_app
start_app
sleep 1.0
S3="$(shot 03-icons-only-persisted)"
WIDTH3="$(python3 - "$S3" <<'PY'
import sys
from PIL import Image
im = Image.open(sys.argv[1]).convert("RGB")
y = 500
for x in range(0, 400):
    if im.getpixel((x, y)) != (255, 255, 255):
        print(x); break
else:
    print(999)
PY
)"
if [ "$WIDTH3" -lt 45 ] || [ "$WIDTH3" -gt 65 ]; then
    echo "FAIL: icons-only setting did not persist (width $WIDTH3)" >&2; exit 1
fi

# ── 3. Configurable button via Settings, then layout via Settings ──────────
stop_app
write_settings sidebar false true
start_app
sleep 1.0
xdo key ctrl+comma
sleep 1.0
SET="$(shot 04-settings-general)"
ocr_click "$SET" "Sidebar" 0 250 first
sleep 0.6
PAGE="$(shot 05-settings-sidebar-tabs)"
if ! ocr_has "$PAGE" "Compact" || ! ocr_has "$PAGE" "Roomier"; then
    echo "FAIL: Sidebar & Tabs settings page did not open" >&2; exit 1
fi

# Uncheck the Bookmarks sidebar button (clicking the checkbox label).
ocr_click "$PAGE" "Bookmarks" 260 760 last
sleep 0.5
grep -q '^sidebar-bookmarks=false' "$WORK/config/search-linux/settings.ini" || {
    echo "FAIL: sidebar-bookmarks setting was not saved" >&2; exit 1; }

# Switch the layout dropdown to "Tabs across the top".
PAGE2="$(shot 06-settings-before-layout)"
ocr_click "$PAGE2" "left" 0 700 last
sleep 0.4
xdo key Down
xdo key Return
sleep 0.7
grep -q '^layout=top' "$WORK/config/search-linux/settings.ini" || {
    echo "FAIL: top tabs layout setting was not saved" >&2; exit 1; }
PAGE3="$(shot 07-settings-after-layout)"
ocr_click "$PAGE3" "Close" 0 900 last
sleep 0.7
S4="$(shot 08-top-tabs-layout)"

# Sidebar is gone, media panel is gone, and both tab titles sit on one row.
if ocr_has "$S4" "playing"; then
    echo "FAIL: sidebar media panel still visible in top tabs layout" >&2; exit 1
fi
POS="$(python3 - "$S4" <<'PY'
import csv, io, subprocess, sys
out = subprocess.check_output(["tesseract", sys.argv[1], "stdout", "tsv"],
                              stderr=subprocess.DEVNULL, text=True)
found = {}
for row in csv.DictReader(io.StringIO(out), delimiter="\t"):
    w = (row.get("text") or "").strip()
    try:
        conf = float(row.get("conf", "0"))
        y = int(row["top"]) + int(row["height"]) / 2
        x = int(row["left"]) + int(row["width"]) / 2
    except Exception:
        continue
    if conf < 35:
        continue
    if w in ("Test", "Second") and y < 90 and w not in found:
        found[w] = (x, y)
if "Test" not in found or "Second" not in found:
    print("FAIL", found); sys.exit(1)
if abs(found["Test"][1] - found["Second"][1]) > 14:
    print("FAIL", found); sys.exit(1)
if not (found["Test"][0] < found["Second"][0]):
    print("FAIL", found); sys.exit(1)
print("OK")
PY
)"
if [ "$POS" != "OK" ]; then
    echo "FAIL: top tab titles are not on one horizontal row: $POS" >&2; exit 1
fi

# Clicking the first top tab activates it.
TABSHOT="$(shot 09-top-tabs-before-click)"
ocr_click "$TABSHOT" "Test" 0 90 first
wait_title "$WID" "Sidebar Test"
S5="$(shot 10-top-tabs-first-active)"

# Restart: top tabs layout persists.
stop_app
start_app
sleep 1.0
S6="$(shot 11-top-tabs-persisted)"
POS2="$(python3 - "$S6" <<'PY'
import csv, io, subprocess, sys
out = subprocess.check_output(["tesseract", sys.argv[1], "stdout", "tsv"],
                              stderr=subprocess.DEVNULL, text=True)
ys = []
for row in csv.DictReader(io.StringIO(out), delimiter="\t"):
    w = (row.get("text") or "").strip()
    if w in ("Test", "Second"):
        try:
            if float(row.get("conf", "0")) >= 35 and int(row["top"]) < 90:
                ys.append(int(row["top"]) + int(row["height"]) / 2)
        except Exception:
            pass
print("OK" if len(ys) >= 2 and max(ys) - min(ys) <= 14 else "FAIL %r" % ys)
PY
)"
if [ "$POS2" != "OK" ]; then
    echo "FAIL: top tabs layout did not persist: $POS2" >&2; exit 1
fi
grep -q '^layout=top' "$WORK/config/search-linux/settings.ini" || {
    echo "FAIL: persisted settings lost layout=top" >&2; exit 1; }

echo "sidebar/tabs UI: all passed"
