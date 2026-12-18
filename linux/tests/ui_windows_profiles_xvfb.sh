#!/bin/bash
# Xvfb UI test for multiple windows, profiles and space colours/gradients.
# Uses display :67 (UI_DISPLAY overrides) and /tmp/xdo/usr/bin/xdotool.
#
#   make -C linux && ./linux/tests/ui_windows_profiles_xvfb.sh
#
# Checks: Ctrl+N opens a second independent window; Ctrl+Shift+W closes the
# focused window; Space Settings applies a colour/gradient saved to session.ini;
# the sidebar profile switcher creates the Work profile and opens its window in
# separate config/data directories.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:67}"
XDOTOOL="${XDOTOOL:-/tmp/xdo/usr/bin/xdotool}"
DISPLAY_NAME="${DISPLAY_NAME#:}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in Xvfb "$XDOTOOL"; do
    if ! command -v "$tool" >/dev/null 2>&1 && [ ! -x "$tool" ]; then
        echo "missing required tool: $tool" >&2
        exit 2
    fi
done
if [ ! -x "$LINUX/search.bin" ]; then
    echo "missing $LINUX/search.bin — run make -C linux first" >&2
    exit 2
fi

# The display is reserved for this check; refuse to share it.
if DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1; then
    echo "FAIL: display :$DISPLAY_NAME is already in use" >&2
    exit 2
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-windows-ui.XXXXXX")"
xvfb_pid=""
app_pid=""
cleanup() {
    set +e
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ "${KEEP_UI_WORK:-0}" = "1" ]; then
        echo "kept $WORK" >&2
    else
        rm -rf "$WORK"
    fi
}
trap cleanup EXIT

mkdir -p "$WORK/config/search-linux" "$WORK/data"
cat > "$WORK/config/search-linux/settings.ini" <<EOF
[general]
engine=google
theme=light
proxy=
block-ads=false
restore-session=false
sidebar=true
sidebar-bookmarks=false
bookmarks-bar=true
EOF

Xvfb ":$DISPLAY_NAME" -screen 0 1400x900x24 -nolisten tcp >/dev/null 2>&1 &
xvfb_pid=$!
for _ in $(seq 1 50); do
    if DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1; then break; fi
    sleep 0.1
done
if ! DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1; then
    echo "FAIL: Xvfb :$DISPLAY_NAME did not start" >&2
    exit 1
fi

DISPLAY=":$DISPLAY_NAME" GDK_BACKEND=x11 \
    XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \
    WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 \
    "$LINUX/search" >"$WORK/app.log" 2>&1 &
app_pid=$!

xdo() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" "$@"; }
count_windows() { xdo search --onlyvisible --name '^Search$' 2>/dev/null | wc -l | tr -d ' '; }

WID=""
for _ in $(seq 1 100); do
    WID="$(xdo search --onlyvisible --name '^Search$' 2>/dev/null | head -1 || true)"
    [ -n "$WID" ] && break
    sleep 0.2
done
if [ -z "$WID" ]; then
    echo "FAIL: browser window did not appear" >&2
    cat "$WORK/app.log" >&2 || true
    exit 1
fi
sleep 1
eval "$(xdo getwindowgeometry --shell "$WID")"
WX=$X
WY=$Y

# 1. Ctrl+N opens a second window; Ctrl+Shift+W closes the focused one.
xdo mousemove $((WX + 600)) $((WY + 400))
xdo click 1
sleep 0.3
xdo key ctrl+n
sleep 1.5
got="$(count_windows)"
if [ "$got" != "2" ]; then
    echo "FAIL: Ctrl+N gave $got window(s), expected 2" >&2
    exit 1
fi
# The new window is on top at the same size; click inside it and close it.
xdo mousemove $((WX + 600)) $((WY + 400))
xdo click 1
sleep 0.3
xdo key ctrl+shift+w
sleep 1
got="$(count_windows)"
if [ "$got" != "1" ]; then
    echo "FAIL: Ctrl+Shift+W left $got window(s), expected 1" >&2
    exit 1
fi

# 2. Space Settings: colour + gradient saved in session.ini.
xdo mousemove $((WX + 24)) $((WY + 20))
xdo click 3
sleep 0.6
xdo mousemove $((WX + 74)) $((WY + 76))
xdo click 1
sleep 0.8
# Dialog is at the top-left without a window manager.
xdo mousemove 180 133
xdo click 1
sleep 0.2
xdo key Down Down Return
sleep 0.2
xdo mousemove 180 204
xdo click 1
sleep 0.2
xdo key Down Down Return
sleep 0.2
xdo mousemove 313 461
xdo click 1
sleep 1.2
SESSION="$WORK/config/search-linux/session.ini"
if ! grep -q '^color=2$' "$SESSION" || ! grep -q '^gradient0=#2bb6a3$' "$SESSION"; then
    echo "FAIL: space colour/gradient not saved to session.ini" >&2
    cat "$SESSION" >&2 || true
    exit 1
fi

# 3. Profile switcher: create Work, open its window, separate directories.
xdo mousemove $((WX + 70)) $((WY + 169))
xdo click 1
sleep 0.6
xdo mousemove $((WX + 80)) $((WY + 272))
xdo click 1
sleep 0.8
xdo type --delay 40 'Work'
sleep 0.2
xdo key Return
sleep 1.5
if [ ! -f "$WORK/config/search-linux/profiles.ini" ]; then
    echo "FAIL: profiles.ini was not written" >&2
    exit 1
fi
if ! grep -q '^id=work$' "$WORK/config/search-linux/profiles.ini"; then
    echo "FAIL: Work profile missing from profiles.ini" >&2
    cat "$WORK/config/search-linux/profiles.ini" >&2
    exit 1
fi
if [ ! -d "$WORK/config/search-linux/profiles/work" ] ||
   [ ! -d "$WORK/data/search-linux/profiles/work" ]; then
    echo "FAIL: Work profile config/data directories missing" >&2
    find "$WORK" -maxdepth 5 >&2
    exit 1
fi
got="$(count_windows)"
if [ "$got" != "2" ]; then
    echo "FAIL: profile switch left $got window(s), expected 2 (Personal + Work)" >&2
    exit 1
fi

if grep -Ev 'Unable to connect to the accessibility bus' "$WORK/app.log" |
   grep -Eiq 'critical|segmentation|assertion'; then
    echo "FAIL: GTK/app errors in log" >&2
    cat "$WORK/app.log" >&2
    exit 1
fi
echo "ui_windows_profiles: all passed (display :$DISPLAY_NAME)"
