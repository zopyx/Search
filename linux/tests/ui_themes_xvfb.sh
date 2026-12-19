#!/bin/bash
# Xvfb UI test for Settings › Appearance and new-tab backgrounds:
# - a blank new tab shows a chosen CSS gradient preset
# - the Appearance page lists the controls and persists preset/colour choices
# - the local image picker copies a PNG into ~/.config/search-linux/backgrounds
# - the "Darken pages that stay light" switch persists and darkens a light page
# Runs on a private X display (:65 by default) without touching the desktop.
#
#   make -C linux && ./tests/ui_themes_xvfb.sh
#
# Needs Xvfb, /tmp/xdo/usr/bin/xdotool (or XDOTOOL=...), ImageMagick
# import/convert, python3; tesseract is optional for the page-text check.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:65}"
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

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-themes-ui.XXXXXX")"
Xdo() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" "$@"; }
xvfb_pid=""
app_pid=""
cleanup() {
    set +e
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null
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

mkdir -p "$WORK/config/search-linux" "$WORK/data" "$WORK/img"
convert -size 16x16 xc:'#ff00ff' "$WORK/img/bgtest.png"
cat > "$WORK/lightpage.html" <<'EOF'
<!DOCTYPE html><html><head><title>Light Page</title><style>
html,body{margin:0;height:100%;background:#ffffff;color:#000000;font:32px sans-serif}
</style></head><body>Light page</body></html>
EOF
cat > "$WORK/config/search-linux/settings.ini" <<'EOF'
[general]
engine=google
theme=light
newtab-background=gradient
newtab-gradient=ocean
darken-light-pages=false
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
if ! Xdo getdisplaygeometry >/dev/null 2>&1; then
    echo "FAIL: could not start Xvfb on :$DISPLAY_NAME" >&2
    exit 1
fi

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
    fi
}
wait_window() {
    local pattern="$1" wid=""
    for _ in $(seq 1 100); do
        wid="$(Xdo search --onlyvisible --name "$pattern" 2>/dev/null | head -1 || true)"
        if [ -n "$wid" ]; then
            echo "$wid"
            return 0
        fi
        sleep 0.2
    done
    echo "FAIL: window '$pattern' did not appear" >&2
    cat "$WORK/app.log" >&2 || true
    return 1
}
geometry_of() {
    eval "$(Xdo getwindowgeometry --shell "$1")"
}
screenshot() {
    DISPLAY=":$DISPLAY_NAME" import -window root "$WORK/$1"
    echo "shot: $WORK/$1"
}
pixel_hex() {
    convert "$WORK/$1" -crop 1x1+"$2"+"$3" +repage -format '%[hex:p{0,0}]' info:
}
assert_blue() {
    local hex r g b
    hex="$(pixel_hex "$1" "$2" "$3")"
    r=$((16#${hex:0:2})); g=$((16#${hex:2:2})); b=$((16#${hex:4:2}))
    if ! [ "$b" -gt 60 ] || [ "$r" -gt 90 ] || [ "$g" -gt 110 ] || [ "$b" -le "$r" ]; then
        echo "FAIL: expected blue gradient at $2,$3, got #$hex" >&2
        exit 1
    fi
    echo "blue gradient pixel: #$hex"
}
assert_magenta() {
    local hex r g b
    hex="$(pixel_hex "$1" "$2" "$3")"
    r=$((16#${hex:0:2})); g=$((16#${hex:2:2})); b=$((16#${hex:4:2}))
    if ! [ "$r" -gt 110 ] || ! [ "$b" -gt 110 ] || [ "$g" -gt 80 ]; then
        echo "FAIL: expected magenta image background at $2,$3, got #$hex" >&2
        exit 1
    fi
    echo "image background pixel: #$hex"
}
assert_dark() {
    local hex r g b
    hex="$(pixel_hex "$1" "$2" "$3")"
    r=$((16#${hex:0:2})); g=$((16#${hex:2:2})); b=$((16#${hex:4:2}))
    if [ "$r" -gt 80 ] || [ "$g" -gt 80 ] || [ "$b" -gt 80 ]; then
        echo "FAIL: expected darkened page at $2,$3, got #$hex" >&2
        exit 1
    fi
    echo "darkened page pixel: #$hex"
}
assert_light() {
    local hex r g b
    hex="$(pixel_hex "$1" "$2" "$3")"
    r=$((16#${hex:0:2})); g=$((16#${hex:2:2})); b=$((16#${hex:4:2}))
    if [ "$r" -lt 230 ] || [ "$g" -lt 230 ] || [ "$b" -lt 230 ]; then
        echo "FAIL: expected plain light page at $2,$3, got #$hex" >&2
        exit 1
    fi
    echo "light page pixel: #$hex"
}
assert_pale_blue() {
    # Ocean sticker pack ground: #d6edf5 (r 214, g 237, b 245).
    local hex r g b
    hex="$(pixel_hex "$1" "$2" "$3")"
    r=$((16#${hex:0:2})); g=$((16#${hex:2:2})); b=$((16#${hex:4:2}))
    if [ "$r" -lt 180 ] || [ "$r" -gt 235 ] || [ "$g" -lt 220 ] || [ "$b" -lt 230 ] || [ "$b" -lt "$r" ]; then
        echo "FAIL: expected pale blue sticker ground at $2,$3, got #$hex" >&2
        exit 1
    fi
    echo "sticker ground pixel: #$hex"
}
ocr_contains() {
    local file="$1" want="$2"
    if ! command -v tesseract >/dev/null 2>&1; then return 0; fi
    local text
    text="$(tesseract "$WORK/$file" stdout 2>/dev/null | tr '\n' ' ')"
    echo "$text" | grep -qi "$want" || { echo "FAIL: OCR missing '$want' in $file: $text" >&2; exit 1; }
}

# 1. Blank new tab with the Ocean CSS gradient, then open Appearance.
start_app
WID="$(wait_window '^Search$')"
sleep 1.5
screenshot newtab-gradient.png
assert_blue newtab-gradient.png 700 100
ocr_contains newtab-gradient.png Search

Xdo windowfocus "$WID"
sleep 0.3
Xdo key ctrl+comma
sleep 1.0
SET_WID="$(wait_window '^Settings$')"
geometry_of "$SET_WID"
SET_X="$X"; SET_Y="$Y"
Xdo mousemove $((SET_X + 120)) $((SET_Y + 29)) click 1
Xdo type --delay 30 'appearance'
sleep 0.6
Xdo mousemove $((SET_X + 420)) $((SET_Y + 100)) click 1
sleep 0.8
screenshot settings-appearance.png
ocr_contains settings-appearance.png Appearance
ocr_contains settings-appearance.png "New tab background"
ocr_contains settings-appearance.png Gradients
ocr_contains settings-appearance.png Murals

# 2. Colour swatch (navy) and mural preset (Dunes) update and persist.
Xdo mousemove $((SET_X + 309)) $((SET_Y + 355)) click 1
sleep 0.6
grep -q '^newtab-background=color$' "$WORK/config/search-linux/settings.ini" ||
    { echo "FAIL: colour swatch did not set background=color" >&2; exit 1; }
grep -q '^newtab-color=#1e3a5f$' "$WORK/config/search-linux/settings.ini" ||
    { echo "FAIL: colour swatch did not save #1e3a5f" >&2; exit 1; }
Xdo mousemove $((SET_X + 345)) $((SET_Y + 542)) click 1
sleep 0.6
grep -q '^newtab-background=mural$' "$WORK/config/search-linux/settings.ini" ||
    { echo "FAIL: mural preset did not set background=mural" >&2; exit 1; }
grep -q '^newtab-mural=dunes$' "$WORK/config/search-linux/settings.ini" ||
    { echo "FAIL: mural preset did not save dunes" >&2; exit 1; }

# 3. Local image picker copies the PNG into the profile and persists the path.
Xdo mousemove $((SET_X + 321)) $((SET_Y + 631)) click 1
sleep 1.2
DLG_WID="$(wait_window '^Choose New Tab Background$')"
geometry_of "$DLG_WID"
DLG_X="$X"; DLG_Y="$Y"; DLG_W="$WIDTH"; DLG_H="$HEIGHT"
Xdo windowfocus "$DLG_WID"
sleep 0.2
Xdo key ctrl+l
sleep 0.4
printf '%s' "$WORK/img/bgtest.png" | DISPLAY=":$DISPLAY_NAME" xclip -selection clipboard
sleep 0.2
Xdo key ctrl+a
sleep 0.1
Xdo key ctrl+v
sleep 0.4
Xdo key Return
sleep 0.8
if Xdo search --onlyvisible --name '^Choose New Tab Background$' >/dev/null 2>&1; then
    Xdo key alt+o
    sleep 1.2
fi
grep -q '^newtab-background=image$' "$WORK/config/search-linux/settings.ini" ||
    { echo "FAIL: image chooser did not set background=image" >&2; exit 1; }
CACHED="$WORK/config/search-linux/backgrounds/bgtest.png"
[ -f "$CACHED" ] || { echo "FAIL: image was not copied to $CACHED" >&2; exit 1; }
cmp "$WORK/img/bgtest.png" "$CACHED" || { echo "FAIL: copied image differs" >&2; exit 1; }
grep -q "^newtab-image=$CACHED$" "$WORK/config/search-linux/settings.ini" ||
    { echo "FAIL: newtab-image path not saved" >&2; exit 1; }
screenshot settings-image-selected.png

# 4. Darken switch persists (scroll the Appearance page down to the row).
Xdo mousemove $((SET_X + 800)) $((SET_Y + 400))
for _ in $(seq 1 6); do Xdo click 5; sleep 0.05; done
sleep 0.5
screenshot settings-darken-scrolled.png
ocr_contains settings-darken-scrolled.png "Darken"
Xdo mousemove $((SET_X + 280)) $((SET_Y + 301)) click 1
sleep 0.6
grep -q '^darken-light-pages=true$' "$WORK/config/search-linux/settings.ini" ||
    { echo "FAIL: darken switch did not save true" >&2; exit 1; }
stop_app
sleep 0.5

# 5. Restart: the cached image background is shown on a blank new tab.
start_app
WID="$(wait_window '^Search$')"
sleep 1.5
screenshot newtab-image.png
assert_magenta newtab-image.png 700 100
stop_app
sleep 0.5

# 6. Restart with a light page: the persisted darken setting darkens it.
start_app "file://$WORK/lightpage.html"
WID="$(wait_window '^Light Page$')"
sleep 1.5
screenshot page-darken.png
assert_dark page-darken.png 700 100
stop_app
sleep 0.5

# 7. With the setting off the same page stays light (control).
sed -i 's/^darken-light-pages=true$/darken-light-pages=false/' \
    "$WORK/config/search-linux/settings.ini"
start_app "file://$WORK/lightpage.html"
WID="$(wait_window '^Light Page$')"
sleep 1.5
screenshot page-light.png
assert_light page-light.png 700 100
stop_app

# 8. Sticker-pack background: the persisted pack and tuning paint the new tab.
#    (A density of 0 keeps the middle clear, so the pack's ground colour is
#    measured there; the pack and tuning keys round-trip through settings.ini.)
sed -i -e 's/^newtab-background=.*/newtab-background=stickers/' \
       -e 's/^darken-light-pages=.*/darken-light-pages=false/' \
       "$WORK/config/search-linux/settings.ini"
printf 'newtab-pack=ocean\nnewtab-density=0.0\nnewtab-scale=0.2\n' \
    >> "$WORK/config/search-linux/settings.ini"
start_app
WID="$(wait_window '^Search$')"
sleep 1.5
screenshot newtab-stickers.png
assert_pale_blue newtab-stickers.png 700 450
grep -q '^newtab-background=stickers$' "$WORK/config/search-linux/settings.ini" ||
    { echo "FAIL: sticker background choice not kept" >&2; exit 1; }
grep -q '^newtab-pack=ocean$' "$WORK/config/search-linux/settings.ini" ||
    { echo "FAIL: sticker pack not kept" >&2; exit 1; }
grep -q '^newtab-density=0\.0$' "$WORK/config/search-linux/settings.ini" ||
    { echo "FAIL: sticker density not kept" >&2; exit 1; }
stop_app

echo "themes UI: all passed"
