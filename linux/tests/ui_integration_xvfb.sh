#!/bin/bash
# Xvfb UI test for App Integration (display :53 by default, overridable with
# SEARCH_INTEGRATION_UI_DISPLAY): Settings › Integration default-browser
# registration, the generated .desktop file, single-instance URL forwarding
# and the desktop notification on a finished download.
#
#   make -C linux && ./tests/ui_integration_xvfb.sh
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

LINUX_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
XDO="${XDO:-/tmp/xdo/usr/bin/xdotool}"
if [ ! -x "$XDO" ]; then
  XDO="$(command -v xdotool || true)"
fi
if [ -z "$XDO" ] || [ ! -x "$XDO" ]; then
  echo "xdotool not found (expected /tmp/xdo/usr/bin/xdotool)" >&2
  exit 1
fi

if [ -z "${SEARCH_INTEGRATION_UI_ROOT:-}" ]; then
  SEARCH_INTEGRATION_UI_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/search-integration-ui-XXXXXX")"
fi
export SEARCH_INTEGRATION_UI_ROOT
ROOT="$SEARCH_INTEGRATION_UI_ROOT"
mkdir -p "$ROOT/home/Downloads" "$ROOT/run" "$ROOT/shots" "$ROOT/config/search-linux" "$ROOT/data" "$ROOT/cache"
printf '[general]\nwelcomed=true\n' >"$ROOT/config/search-linux/settings.ini"
printf 'XDG_DOWNLOAD_DIR="$HOME/Downloads"\n' >"$ROOT/config/user-dirs.dirs"
chmod 700 "$ROOT/run"
export ROOT HOME="$ROOT/home" XDG_RUNTIME_DIR="$ROOT/run"
export XDG_DATA_HOME="$ROOT/data"
export XDG_CONFIG_HOME="$ROOT/config"
export XDG_CACHE_HOME="$ROOT/cache"

if [ -z "${SEARCH_INTEGRATION_UI_INNER:-}" ]; then
  export DISPLAY="${SEARCH_INTEGRATION_UI_DISPLAY:-:53}"
  if [ ! -x "$LINUX_DIR/search.bin" ]; then
    echo "build first: make -C linux" >&2
    exit 1
  fi
  if [ -e "/tmp/.X11-unix/X${DISPLAY#:}" ]; then
    echo "display $DISPLAY is already in use; set SEARCH_INTEGRATION_UI_DISPLAY" >&2
    exit 2
  fi
  Xvfb "$DISPLAY" -screen 0 1400x900x24 -nolisten tcp >"$ROOT/xvfb.log" 2>&1 &
  XVFB_PID=$!
  for _ in $(seq 1 50); do
    [ -S "/tmp/.X11-unix/X${DISPLAY#:}" ] && break
    sleep 0.1
  done
  set +e
  SEARCH_INTEGRATION_UI_INNER=1 dbus-run-session -- bash "$0"
  status=$?
  set -e
  kill "$XVFB_PID" 2>/dev/null || true
  wait "$XVFB_PID" 2>/dev/null || true
  if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$ROOT/shots" ]; then
    mkdir -p "$EVIDENCE_DIR"
    cp -f "$ROOT"/shots/*.png "$ROOT/app.log" "$ROOT/notify.log" "$EVIDENCE_DIR/" 2>/dev/null || true
  fi
  if [ -n "${SEARCH_INTEGRATION_UI_KEEP:-}" ]; then
    echo "kept: $ROOT"
  else
    rm -rf "$ROOT"
  fi
  exit "$status"
fi

# ── inside the isolated session bus ────────────────────────────────────────
export DISPLAY="${SEARCH_INTEGRATION_UI_DISPLAY:-:53}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export NO_AT_BRIDGE=1
export WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
unset XDG_CURRENT_DESKTOP KDE_FULL_SESSION WAYLAND_DISPLAY || true
export GDK_BACKEND=x11

fail() { echo "FAIL: $*" >&2; exit 1; }
click() { "$XDO" mousemove "$1" "$2" click 1; sleep "${3:-0.35}"; }
shot() { import -display "$DISPLAY" -window root "$ROOT/shots/$1.png" 2>/dev/null || true; }
text() {
  if command -v tesseract >/dev/null 2>&1; then
    tesseract "$ROOT/shots/$1.png" stdout --psm 6 2>/dev/null | tr '\n' ' '
  fi
}
wait_win() {
  local name="$1"
  for _ in $(seq 1 100); do
    local id
    id="$("$XDO" search --onlyvisible --name "$name" 2>/dev/null | head -1 || true)"
    if [ -n "$id" ]; then echo "$id"; return 0; fi
    sleep 0.1
  done
  return 1
}

APP_PID=""
SERVER_PID=""
MONITOR_PID=""
DUNST_PID=""
cleanup() {
  [ -n "$APP_PID" ] && kill "$APP_PID" 2>/dev/null || true
  [ -n "$SERVER_PID" ] && kill "$SERVER_PID" 2>/dev/null || true
  [ -n "$MONITOR_PID" ] && kill "$MONITOR_PID" 2>/dev/null || true
  [ -n "$DUNST_PID" ] && kill "$DUNST_PID" 2>/dev/null || true
}
trap cleanup EXIT

cd "$LINUX_DIR"
./search search://about >"$ROOT/app.log" 2>&1 &
APP_PID=$!

ABOUT_WIN="$(wait_win '^About$')" || fail "main window did not appear"
"$XDO" windowfocus --sync "$ABOUT_WIN" || true
sleep 1
"$XDO" key ctrl+comma
SETTINGS_WIN="$(wait_win '^Settings$')" || fail "Settings dialog did not open"
sleep 0.7
shot 01_settings_general

# Search settings for the Integration page and click the first result.
"$XDO" type --delay 30 "default browser"
sleep 0.6
shot 02_search_default_browser
if [ -n "$(text 02_search_default_browser)" ]; then
  t="$(text 02_search_default_browser)"
  echo "$t" | grep -qi "default browser" || fail "search result Default browser missing"
  echo "$t" | grep -qi "Install the desktop entry" || fail "search result description missing"
fi
click 420 100 0.7
shot 03_integration
if [ -n "$(text 03_integration)" ]; then
  t="$(text 03_integration)"
  echo "$t" | grep -qi "Integration" || fail "Integration page title missing"
  echo "$t" | grep -qi "Default browser" || fail "Default browser row missing"
  echo "$t" | grep -qi "Download notifications" || fail "Download notifications row missing"
  echo "$t" | grep -qi "macOS-only services" || fail "macOS-only services row missing"
fi

# The Settings window has a fixed size and opens at 0,0 on the bare Xvfb
# screen; the two buttons are the first row below the Default browser hint.
click 336 150 0.2
ENTRY="$XDG_DATA_HOME/applications/app.searchbrowser.SearchLinux.desktop"
for _ in $(seq 1 100); do [ -f "$ENTRY" ] && break; sleep 0.1; done
[ -f "$ENTRY" ] || fail "desktop entry was not installed at $ENTRY"
sleep 0.5
shot 04_after_install
grep -q '^MimeType=x-scheme-handler/http;x-scheme-handler/https;text/html;x-scheme-handler/about;x-scheme-handler/unknown;$' "$ENTRY" || fail "MimeType line wrong"
grep -q "^Exec=\"\\?$LINUX_DIR/search\"\\? %U$" "$ENTRY" || fail "Exec does not point at the launcher: $(grep '^Exec=' "$ENTRY")"
if command -v desktop-file-validate >/dev/null 2>&1; then
  desktop-file-validate "$ENTRY" || fail "desktop-file-validate failed"
fi
if [ -n "$(text 04_after_install)" ]; then
  t="$(text 04_after_install)"
  echo "$t" | grep -qi "Installed" || fail "install status missing"
fi

click 514 150 0.2
if command -v xdg-settings >/dev/null 2>&1; then
  for _ in $(seq 1 100); do
    xdg-settings check default-web-browser app.searchbrowser.SearchLinux.desktop 2>/dev/null | grep -q '^yes$' && break
    sleep 0.1
  done
  sleep 3
fi
shot 05_after_default
if command -v xdg-settings >/dev/null 2>&1; then
  xdg-settings check default-web-browser app.searchbrowser.SearchLinux.desktop | grep -q '^yes$' \
    || fail "xdg-settings check default-web-browser did not say yes"
fi
[ "$(xdg-mime query default x-scheme-handler/http)" = "app.searchbrowser.SearchLinux.desktop" ] || fail "http handler not set"
[ "$(xdg-mime query default x-scheme-handler/https)" = "app.searchbrowser.SearchLinux.desktop" ] || fail "https handler not set"
[ "$(xdg-mime query default text/html)" = "app.searchbrowser.SearchLinux.desktop" ] || fail "text/html handler not set"
if [ -n "$(text 05_after_default)" ]; then
  t="$(text 05_after_default)"
  echo "$t" | grep -qi "default browser" || fail "default browser status missing"
fi

# Close the Settings dialog so the next checks work on the main window.
click 910 693 1.0
"$XDO" search --onlyvisible --name '^Settings$' >/dev/null 2>&1 && fail "Settings dialog did not close"

# Single instance: a second invocation forwards its URL to the running
# process and exits; there is still exactly one search.bin process for this
# profile.
BEFORE_COUNT="$(pgrep -fc "search.bin search://about" || true)"
set +e
timeout 6 ./search search://downloads >"$ROOT/second.log" 2>&1
SECOND_RC=$?
set -e
[ "$SECOND_RC" -eq 0 ] || fail "second invocation did not exit cleanly (rc=$SECOND_RC): $(cat "$ROOT/second.log")"
sleep 0.8
AFTER_COUNT="$(pgrep -fc "search.bin search://about" || true)"
[ "$BEFORE_COUNT" = "1" ] || fail "expected one search.bin before second launch, got $BEFORE_COUNT"
[ "$AFTER_COUNT" = "1" ] || fail "single-instance failed: $AFTER_COUNT search.bin processes"
kill -0 "$APP_PID" 2>/dev/null || fail "primary process died"
shot 06_after_second_invocation
if [ -n "$(text 06_after_second_invocation)" ]; then
  t="$(text 06_after_second_invocation)"
  echo "$t" | grep -qi "Downloads" || fail "forwarded URL did not open as a tab"
fi

# Download notification: a local attachment download completes and sends a
# GNotification, captured on the session bus.
python3 "$LINUX_DIR/tests/download_server.py" "$ROOT/port" &
SERVER_PID=$!
for _ in $(seq 1 50); do [ -s "$ROOT/port" ] && break; sleep 0.1; done
[ -s "$ROOT/port" ] || fail "download server did not start"
PORT="$(cat "$ROOT/port")"
if command -v dunst >/dev/null 2>&1; then
  dunst >"$ROOT/dunst.log" 2>&1 &
  DUNST_PID=$!
  sleep 0.4
fi
dbus-monitor --session "interface='org.freedesktop.Notifications'" >"$ROOT/notify.log" 2>&1 &
MONITOR_PID=$!
sleep 0.3
timeout 6 ./search "http://127.0.0.1:$PORT/search-notify-test.txt" >"$ROOT/download.log" 2>&1 || true
DOWNLOADED="$HOME/Downloads/search-notify-test.txt"
for _ in $(seq 1 80); do [ -s "$DOWNLOADED" ] && break; sleep 0.1; done
[ -s "$DOWNLOADED" ] || fail "download did not finish at $DOWNLOADED"
sleep 0.8
kill "$MONITOR_PID" 2>/dev/null || true
wait "$MONITOR_PID" 2>/dev/null || true
MONITOR_PID=""
grep -q "Download complete" "$ROOT/notify.log" || fail "download notification not sent on D-Bus"
grep -q "search-notify-test.txt" "$ROOT/notify.log" || fail "notification body lacks the file name"

echo "integration UI: all passed"
