#!/bin/bash
# Xvfb UI test for the optional standard menu bar (Settings › Appearance):
# - the About page names the author (Andreas Jung), e-mail, website and the
#   AI-assistance note
# - the default is the hamburger button (no menu bar at the top)
# - enabling "Standard menu bar" shows File/Edit/View/… at the top, hides the
#   hamburger, File offers Settings… and Quit, and the choice persists
# - turning it off returns to the hamburger button
# Runs on a private X display (:151 by default) without touching the desktop.
#
#   make -C linux && ./tests/ui_menu_style_xvfb.sh
#
# Needs Xvfb, /tmp/xdo/usr/bin/xdotool (or XDOTOOL=...), ImageMagick import;
# tesseract is optional for the screenshot text checks.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:151}"
XDOTOOL="${XDOTOOL:-/tmp/xdo/usr/bin/xdotool}"
DISPLAY_NAME="${DISPLAY_NAME#:}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in Xvfb import "$XDOTOOL"; do
    if ! command -v "$tool" >/dev/null 2>&1 && [ ! -x "$tool" ]; then
        echo "missing required tool: $tool" >&2
        exit 2
    fi
done
if [ ! -x "$LINUX/search.bin" ]; then
    echo "missing $LINUX/search.bin — run make -C linux first" >&2
    exit 2
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-menu-ui.XXXXXX")"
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

fail() { echo "FAIL: $*" >&2; exit 1; }

mkdir -p "$WORK/config/search-linux" "$WORK/data"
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
wait_window() {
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
top_text() { ocr_crop "$1" 0 0 1200 34 300; }
setting() { grep -E "^standard-menu=" "$WORK/config/search-linux/settings.ini" 2>/dev/null | tail -1 || true; }

# 1. About page carries the author block and the AI-assistance note.
start_app search://about
wait_window '^About$' >/dev/null || fail "About window did not appear"
sleep 1.0
shot 01_about.png
if command -v tesseract >/dev/null 2>&1; then
    ABOUT="$(ocr_crop 01_about.png 0 0 1200 500 200)"
    echo "$ABOUT" | grep -qi "Andreas Jung" || fail "About page missing author: $ABOUT"
    echo "$ABOUT" | grep -qi "andreas@andreas-jung" || fail "About page missing e-mail: $ABOUT"
    echo "$ABOUT" | grep -qi "www.andreas-jung.com" || fail "About page missing website: $ABOUT"
    echo "$ABOUT" | grep -qi "human assistance by a" || fail "About page missing AI note: $ABOUT"
    TOP="$(top_text 01_about.png)"
    echo "$TOP" | grep -qi "History" && fail "default menu bar visible in top strip: $TOP"
fi

# 2. Enable the standard menu bar in Settings › Appearance.
Xdo key ctrl+comma
sleep 1.0
Xdo mousemove 120 29 click 1
sleep 0.3
Xdo type --delay 25 'standard menu'
sleep 0.7
shot 02_settings_search.png
Xdo mousemove 420 100 click 1
sleep 0.7
Xdo mousemove 800 400
for _ in $(seq 1 15); do Xdo click 5; sleep 0.04; done
sleep 0.4
shot 03_settings_switch.png
Xdo mousemove 280 623 click 1
sleep 0.6
[ "$(setting)" = "standard-menu=true" ] || fail "standard menu switch did not save: $(setting)"
Xdo mousemove 912 694 click 1
sleep 0.8

# 3. Menu bar is visible, hamburger gone, File opens with Settings/Quit.
shot 04_standard_menu.png
if command -v tesseract >/dev/null 2>&1; then
    TOP="$(top_text 04_standard_menu.png)"
    echo "$TOP" | grep -qi "File" || fail "standard menu bar missing File: $TOP"
    echo "$TOP" | grep -qi "Edit" || fail "standard menu bar missing Edit: $TOP"
    echo "$TOP" | grep -qi "History" || fail "standard menu bar missing History: $TOP"
    echo "$TOP" | grep -qi "Help" || fail "standard menu bar missing Help: $TOP"
fi
Xdo mousemove 20 15 click 1
sleep 0.7
shot 05_file_menu.png
if command -v tesseract >/dev/null 2>&1; then
    FILEMENU="$(ocr_crop 05_file_menu.png 0 30 242 640 250)"
    echo "$FILEMENU" | grep -qi "New Tab" || fail "File menu missing New Tab: $FILEMENU"
    echo "$FILEMENU" | grep -qi "Settings" || fail "File menu missing Settings: $FILEMENU"
    echo "$FILEMENU" | grep -qi "Quit" || fail "File menu missing Quit: $FILEMENU"
fi
Xdo key Escape
sleep 0.3
stop_app

# 4. Restart: the standard menu bar persists.
start_app search://about
wait_window '^About$' >/dev/null || fail "About window did not appear after restart"
sleep 1.0
shot 06_restart_standard.png
if command -v tesseract >/dev/null 2>&1; then
    TOP="$(top_text 06_restart_standard.png)"
    echo "$TOP" | grep -qi "History" || fail "standard menu bar did not persist: $TOP"
fi

# 5. Turn it off again and confirm the hamburger default returns.
Xdo key ctrl+comma
sleep 1.0
Xdo mousemove 120 29 click 1
sleep 0.3
Xdo type --delay 25 'standard menu'
sleep 0.7
Xdo mousemove 420 100 click 1
sleep 0.7
Xdo mousemove 800 400
for _ in $(seq 1 15); do Xdo click 5; sleep 0.04; done
sleep 0.4
Xdo mousemove 280 623 click 1
sleep 0.6
[ "$(setting)" = "standard-menu=false" ] || fail "standard menu switch did not save false: $(setting)"
Xdo mousemove 912 694 click 1
sleep 0.8
shot 07_back_to_hamburger.png
if command -v tesseract >/dev/null 2>&1; then
    TOP="$(top_text 07_back_to_hamburger.png)"
    echo "$TOP" | grep -qi "History" && fail "standard menu bar still visible: $TOP"
fi
stop_app

echo "menu style UI: all passed"
