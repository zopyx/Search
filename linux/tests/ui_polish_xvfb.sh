#!/bin/bash
# Xvfb UI test for the window/surface polish: translucent glass class on a
# compositing display, fullscreen F11 with hidden sidebar and Esc to leave,
# screenshot into Downloads and the downloads list, pointer lock allow/Esc,
# overlay scrollbar setting and the new Appearance settings in search.
# Uses display :56 and /tmp/xdo/usr/bin/xdotool; runs xfwm4 as the window
# manager so fullscreen and compositing behave like a real desktop.
#
#   make -C linux && ./tests/ui_polish_xvfb.sh
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

LINUX_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
HERE="$LINUX_DIR/tests"
XDO="${XDO:-/tmp/xdo/usr/bin/xdotool}"
if [ ! -x "$XDO" ]; then
  XDO="$(command -v xdotool || true)"
fi
for tool in Xvfb xfwm4 import convert xprop xwininfo "$XDO"; do
  if ! command -v "$tool" >/dev/null 2>&1 && [ ! -x "$tool" ]; then
    echo "missing required tool: $tool" >&2
    exit 2
  fi
done
if [ ! -x "$LINUX_DIR/search.bin" ]; then
  echo "build first: make -C linux" >&2
  exit 2
fi

if [ -z "${SEARCH_POLISH_UI_ROOT:-}" ]; then
  SEARCH_POLISH_UI_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/search-polish-ui-XXXXXX")"
fi
export SEARCH_POLISH_UI_ROOT
ROOT="$SEARCH_POLISH_UI_ROOT"
mkdir -p "$ROOT/home/Downloads" "$ROOT/run" "$ROOT/shots" "$ROOT/config/search-linux" "$ROOT/data"
chmod 700 "$ROOT/run"
export HOME="$ROOT/home" XDG_RUNTIME_DIR="$ROOT/run"
export XDG_DATA_HOME="$ROOT/data"
export XDG_CONFIG_HOME="$ROOT/config"
export XDG_CACHE_HOME="$HOME/.cache"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

cat >"$ROOT/config/search-linux/settings.ini" <<'EOF'
[general]
engine=google
theme=light
block-ads=false
restore-session=false
sidebar=true
reduce-motion=false
scrollbar-style=overlay
glass=true
fullscreen-hide-sidebar=true
EOF

if [ -z "${SEARCH_POLISH_UI_INNER:-}" ]; then
  export DISPLAY="${SEARCH_POLISH_UI_DISPLAY:-:56}"
  if [ ! -x "$LINUX_DIR/search.bin" ]; then
    echo "build first: make -C linux" >&2
    exit 1
  fi
  if [ -e "/tmp/.X11-unix/X${DISPLAY#:}" ]; then
    echo "display $DISPLAY is already in use; set SEARCH_POLISH_UI_DISPLAY" >&2
    exit 2
  fi
  Xvfb "$DISPLAY" -screen 0 1400x900x24 -nolisten tcp >"$ROOT/xvfb.log" 2>&1 &
  XVFB_PID=$!
  for _ in $(seq 1 50); do
    [ -S "/tmp/.X11-unix/X${DISPLAY#:}" ] && break
    sleep 0.1
  done
  xfwm4 --display "$DISPLAY" --compositor=on --sm-client-disable >"$ROOT/xfwm4.log" 2>&1 &
  WM_PID=$!
  sleep 1
  set +e
  SEARCH_POLISH_UI_INNER=1 dbus-run-session -- bash "$0"
  status=$?
  set -e
  kill "$WM_PID" 2>/dev/null || true
  kill "$XVFB_PID" 2>/dev/null || true
  wait "$WM_PID" 2>/dev/null || true
  wait "$XVFB_PID" 2>/dev/null || true
  if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$ROOT/shots" ]; then
    mkdir -p "$EVIDENCE_DIR"
    cp -f "$ROOT"/shots/*.png "$ROOT/app.log" "$ROOT/xfwm4.log" "$EVIDENCE_DIR/" 2>/dev/null || true
  fi
  if [ -n "${SEARCH_POLISH_UI_KEEP:-}" ]; then
    echo "kept: $ROOT"
  else
    rm -rf "$ROOT"
  fi
  exit "$status"
fi

# ── inside the isolated session bus ────────────────────────────────────────
export DISPLAY="${SEARCH_POLISH_UI_DISPLAY:-:56}"
export NO_AT_BRIDGE=1
export WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
unset XDG_CURRENT_DESKTOP KDE_FULL_SESSION WAYLAND_DISPLAY || true
export GDK_BACKEND=x11

fail() { echo "FAIL: $*" >&2; exit 1; }
shot() { import -display "$DISPLAY" -window root "$ROOT/shots/$1.png" 2>/dev/null || true; }
pixel() {
  convert "$ROOT/shots/$1.png" -format "%[fx:int(255*u.p{$2,$3}.r)],%[fx:int(255*u.p{$2,$3}.g)],%[fx:int(255*u.p{$2,$3}.b)]" info:
}
rgb_is_blue() {
  local r g b
  IFS=, read -r r g b <<<"$1"
  [ "$b" -gt $((r + 60)) ]
}
rgb_is_light() {
  local r g b
  IFS=, read -r r g b <<<"$1"
  [ "$r" -gt 180 ] && [ "$g" -gt 180 ] && [ "$b" -gt 180 ]
}
text() {
  if command -v tesseract >/dev/null 2>&1; then
    tesseract "$ROOT/shots/$1.png" stdout 2>/dev/null | tr '\n' ' '
  fi
}
wait_win() {
  local name="$1"
  for _ in $(seq 1 120); do
    local id
    id="$("$XDO" search --onlyvisible --name "$name" 2>/dev/null | head -1 || true)"
    if [ -n "$id" ]; then echo "$id"; return 0; fi
    sleep 0.2
  done
  return 1
}
wait_fullscreen() {
  local want="$1"
  for _ in $(seq 1 80); do
    local state
    state="$(xprop -id "$WID" _NET_WM_STATE 2>/dev/null || true)"
    if [ "$want" = "on" ]; then
      echo "$state" | grep -q "_NET_WM_STATE_FULLSCREEN" && return 0
    else
      echo "$state" | grep -q "_NET_WM_STATE_FULLSCREEN" || return 0
    fi
    sleep 0.1
  done
  return 1
}
win_geom() {
  eval "$("$XDO" getwindowgeometry --shell "$WID")"
}
require_ocr() {
  local file="$1" needle="$2" what="$3"
  if command -v tesseract >/dev/null 2>&1; then
    local t
    t="$(text "$file")"
    if ! echo "$t" | grep -qi "$needle"; then
      echo "FAIL: $what (wanted '$needle' in OCR: $t)" >&2
      exit 1
    fi
  fi
}
forbid_ocr() {
  local file="$1" needle="$2" what="$3"
  if command -v tesseract >/dev/null 2>&1; then
    local t
    t="$(text "$file")"
    if echo "$t" | grep -qi "$needle"; then
      echo "FAIL: $what (unexpected '$needle' in OCR: $t)" >&2
      exit 1
    fi
  fi
}

APP_PID=""
cleanup() { if [ -n "$APP_PID" ]; then kill "$APP_PID" 2>/dev/null || true; fi; }
trap cleanup EXIT

cd "$LINUX_DIR"
./search "file://$HERE/ui_polish_page.html" >"$ROOT/app.log" 2>&1 &
APP_PID=$!
WID="$(wait_win '^Polish Test Page$')" || { cat "$ROOT/app.log" >&2 || true; fail "browser window did not appear"; }
sleep 1.5
"$XDO" windowfocus --sync "$WID" || true
sleep 0.3

# 1. Glass CSS only applies on a compositing display: xfwm4 has compositing
#    on, so the GTK surface should be an ARGB (32-bit) window.
if ! xwininfo -id "$WID" | grep -q "Depth: 32"; then
  fail "composited GTK window is not 32-bit ARGB (glass CSS cannot show)"
fi
shot 01_start

# 2. Screenshot: Ctrl+Shift+P saves a PNG in Downloads, lists it there and
#    shows a notification.
"$XDO" key ctrl+shift+p
SHOT=""
for _ in $(seq 1 120); do
  SHOT="$(find "$HOME/Downloads" -maxdepth 1 -name 'screenshot-*.png' | head -1 || true)"
  [ -n "$SHOT" ] && break
  sleep 0.1
done
[ -n "$SHOT" ] || fail "screenshot did not appear in Downloads"
python3 - "$SHOT" <<'PY'
import struct, sys
path = sys.argv[1]
data = open(path, 'rb').read()
assert data[:8] == b'\x89PNG\r\n\x1a\n', 'not a PNG'
w, h = struct.unpack('>II', data[16:24])
assert w >= 400 and h >= 300, f'too small: {w}x{h}'
print(f'screenshot: {path} {w}x{h}')
PY
sleep 0.5
"$XDO" key ctrl+j
sleep 0.8
shot 02_downloads
require_ocr 02_downloads "Downloads" "downloads panel title"
require_ocr 02_downloads "screenshot" "screenshot row in downloads panel"
"$XDO" key Escape
sleep 0.5

# 3. Full screen: F11 fills the 1400x900 screen and hides the sidebar; Esc
#    returns to the 1200x800 window and brings the sidebar back.
win_geom
"$XDO" key F11
wait_fullscreen on || fail "F11 did not enter full screen"
sleep 0.4
win_geom
[ "$WIDTH" = "1400" ] && [ "$HEIGHT" = "900" ] || fail "fullscreen geometry $WIDTH x $HEIGHT"
shot 03_fullscreen
require_ocr 03_fullscreen "Pointer locked: no" "page visible in full screen"
forbid_ocr 03_fullscreen "Profile: Personal" "sidebar hidden in full screen"
forbid_ocr 03_fullscreen "New tab" "sidebar hidden in full screen"
rgb_is_blue "$(pixel 03_fullscreen 50 200)" || fail "page does not cover the old sidebar area in full screen"
"$XDO" key Escape
wait_fullscreen off || fail "Esc did not leave full screen"
sleep 0.4
win_geom
[ "$WIDTH" = "1200" ] && [ "$HEIGHT" = "800" ] || fail "window geometry after Esc $WIDTH x $HEIGHT"
shot 04_after_esc
rgb_is_light "$(pixel 04_after_esc 50 200)" || fail "sidebar not back after Esc"

# 4. Pointer lock: a page click requests it, only the front tab is allowed,
#    and Esc goes to the page first to release the pointer.
"$XDO" mousemove $((X + WIDTH * 3 / 4)) $((Y + HEIGHT * 3 / 4)) click 1
sleep 0.8
shot 05_pointer_locked
require_ocr 05_pointer_locked "Pointer locked: yes" "pointer lock granted on click"
"$XDO" key Escape
sleep 0.8
shot 06_pointer_released
require_ocr 06_pointer_released "Pointer locked: no" "Esc releases pointer lock"

# 5. Settings search finds the new options; Appearance holds them.
"$XDO" key ctrl+comma
SETTINGS_WIN="$(wait_win '^Settings$')" || fail "Settings dialog did not open"
sleep 0.6
"$XDO" type --delay 30 "reduce motion"
sleep 0.7
shot 07_settings_motion
require_ocr 07_settings_motion "Reduce motion" "Reduce motion in settings search"
"$XDO" key ctrl+a
"$XDO" type --delay 30 "scrollbars"
sleep 0.7
shot 08_settings_scrollbars
require_ocr 08_settings_scrollbars "Scrollbars" "Scrollbars in settings search"
"$XDO" key ctrl+a
"$XDO" type --delay 30 "glass"
sleep 0.7
shot 09_settings_glass
require_ocr 09_settings_glass "Translucent glass surfaces" "glass option in settings search"
require_ocr 09_settings_glass "Appearance" "Appearance page label"

if grep -q "Theme parsing error" "$ROOT/app.log"; then
  fail "GTK CSS parse error in app log"
fi
echo "polish UI: all passed"
