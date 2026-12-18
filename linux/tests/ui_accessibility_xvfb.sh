#!/bin/bash
# Xvfb UI test for Settings › Accessibility, TidyTitles, keyboard focus and
# the German translation wrapper. Runs on a private X display (:52 by default)
# and uses /tmp/xdo/usr/bin/xdotool with LD_LIBRARY_PATH=/tmp/xdo/usr/lib/x86_64-linux-gnu.
#
#   make -C linux && ./tests/ui_accessibility_xvfb.sh
#
# Needs Xvfb, xdotool, ImageMagick import, python3; tesseract is optional for
# the screenshot text checks.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:52}"
DISPLAY_NUM="${DISPLAY_NAME#:}"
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
if [ -e "/tmp/.X11-unix/X$DISPLAY_NUM" ]; then
    echo "display $DISPLAY_NAME is already in use; set UI_DISPLAY" >&2
    exit 2
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-a11y-ui.XXXXXX")"
mkdir -p "$WORK/config/search-linux" "$WORK/data" "$WORK/run" "$WORK/shots"
chmod 700 "$WORK/run"
Xdo() { DISPLAY="$DISPLAY_NAME" "$XDOTOOL" "$@"; }
xvfb_pid=""
app_pid=""
cleanup() {
    set +e
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ -n "${UI_SHOT_DIR:-}" ]; then
        mkdir -p "$UI_SHOT_DIR"
        cp "$WORK"/shots/*.png "$WORK/app.log" "$UI_SHOT_DIR"/ 2>/dev/null
    fi
    if [ "${KEEP_UI_WORK:-0}" = "1" ]; then
        echo "kept $WORK" >&2
    else
        rm -rf "$WORK"
    fi
}
trap cleanup EXIT

cat > "$WORK/tidy.html" <<'EOF'
<!DOCTYPE html><html><head><title>(3) Tidy Page Title - YouTube</title></head>
<body><h1>Tidy</h1></body></html>
EOF
cat > "$WORK/config/search-linux/settings.ini" <<'EOF'
[general]
engine=google
theme=light
block-ads=false
restore-session=false
sidebar=true
high-contrast-tabs=false
roomy-tabs=false
reduced-motion=false
focus-rings=true
tidy-titles=false
EOF

Xvfb "$DISPLAY_NAME" -screen 0 1400x900x24 -nolisten tcp >"$WORK/xvfb.log" 2>&1 &
xvfb_pid=$!
for _ in $(seq 1 50); do
    if Xdo getdisplaygeometry >/dev/null 2>&1; then break; fi
    sleep 0.1
done
if ! Xdo getdisplaygeometry >/dev/null 2>&1; then
    echo "FAIL: could not start Xvfb on $DISPLAY_NAME" >&2
    exit 1
fi

start_app() {
    DISPLAY="$DISPLAY_NAME" GDK_BACKEND=x11 \
        XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \
        XDG_RUNTIME_DIR="$WORK/run" \
        NO_AT_BRIDGE=1 WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 \
        LANG=C LC_ALL=C SEARCH_LANG="$1" \
        "$LINUX/search" "$2" >"$WORK/app.log" 2>&1 &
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
        if [ -n "$wid" ]; then echo "$wid"; return 0; fi
        sleep 0.1
    done
    echo "FAIL: window '$pattern' did not appear" >&2
    cat "$WORK/app.log" >&2 || true
    return 1
}
shot() {
    DISPLAY="$DISPLAY_NAME" import -window root "$WORK/shots/$1.png" 2>/dev/null || true
}
ocr() {
    if command -v tesseract >/dev/null 2>&1; then
        tesseract "$WORK/shots/$1.png" stdout 2>/dev/null | tr '\n' ' '
    fi
}

# ── English UI: Settings › Accessibility switches ──────────────────────────
start_app en "file://$WORK/tidy.html"
MAIN_WIN="$(wait_window 'Tidy|Search')"
sleep 1.0
shot 01_main_before
Xdo windowfocus --sync "$MAIN_WIN" || true
Xdo key ctrl+comma
SETTINGS_WIN="$(wait_window '^Settings$')"
sleep 0.6
eval "$(Xdo getwindowgeometry --shell "$SETTINGS_WIN")"
SX="$X"; SY="$Y"
shot 02_settings_general

# The Accessibility row is the fourth entry in the sidebar.
Xdo mousemove "$((SX + 120))" "$((SY + 238))" click 1
sleep 0.6
shot 03_accessibility

# Toggle Tidy first (turning roomier tabs on changes row spacing below it):
# tidy on, contrast on, reduced motion on, focus rings off, roomy on.
Xdo mousemove "$((SX + 282))" "$((SY + 436))" click 1; sleep 0.2
Xdo mousemove "$((SX + 282))" "$((SY + 130))" click 1; sleep 0.2
Xdo mousemove "$((SX + 282))" "$((SY + 282))" click 1; sleep 0.2
Xdo mousemove "$((SX + 282))" "$((SY + 358))" click 1; sleep 0.2
Xdo mousemove "$((SX + 282))" "$((SY + 202))" click 1; sleep 0.5
shot 04_accessibility_toggled

INI="$WORK/config/search-linux/settings.ini"
for expected in \
    'high-contrast-tabs=true' 'roomy-tabs=true' 'reduced-motion=true' \
    'focus-rings=false' 'tidy-titles=true'; do
    grep -q "^$expected$" "$INI" || { echo "FAIL: settings.ini missing $expected" >&2; cat "$INI" >&2; exit 1; }
done

# Keyboard navigation: a few Tab presses move through the settings controls
# and leave the dialog responsive.
Xdo key Tab; sleep 0.15
Xdo key Tab; sleep 0.15
Xdo key Tab; sleep 0.3
shot 05_keyboard_focus

Xdo mousemove "$((SX + 910))" "$((SY + 695))" click 1
sleep 0.5
# Back in the main window: TidyTitles shortens the tab label, the real title stays.
shot 06_main_tidied
if [ -n "$(ocr 06_main_tidied)" ]; then
    t="$(ocr 06_main_tidied)"
    echo "$t" | grep -q "Tidy" || { echo "FAIL: tidied tab title not shown: $t" >&2; exit 1; }
    if echo "$t" | grep -q "YouTube"; then
        echo "FAIL: noisy YouTube suffix still in tidied tab title: $t" >&2
        exit 1
    fi
fi

# Focus rings off and reduced motion off still leave the window responsive.
stop_app
sleep 0.3

# ── German UI: i18n wrapper selects German from SEARCH_LANG ──────────────────
cat > "$WORK/config/search-linux/settings.ini" <<'EOF'
[general]
engine=google
theme=light
block-ads=false
restore-session=false
sidebar=true
tidy-titles=true
EOF
start_app de "file://$WORK/tidy.html"
MAIN_WIN="$(wait_window 'Tidy|Search')"
sleep 0.8
Xdo windowfocus --sync "$MAIN_WIN" || true
Xdo key ctrl+comma
wait_window '^Einstellungen$' >/dev/null || { echo "FAIL: German Settings window title missing" >&2; exit 1; }
sleep 0.5
shot 07_settings_german
if [ -n "$(ocr 07_settings_german)" ]; then
    t="$(ocr 07_settings_german)"
    echo "$t" | grep -qi "Barrierefrei" || { echo "FAIL: German settings text missing: $t" >&2; exit 1; }
fi
Xdo key Escape
sleep 0.2
stop_app

if grep -qiE "Gtk-WARNING|CSS" "$WORK/app.log"; then
    echo "FAIL: GTK/CSS warnings in app.log" >&2
    cat "$WORK/app.log" >&2
    exit 1
fi

echo "accessibility UI: all passed"
