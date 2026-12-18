#!/bin/bash
# Xvfb UI test for Settings: sidebar pages, live search across pages, the
# Advanced page (transfer/reset) and Reset to Defaults with confirmation.
# Uses display :64 and /tmp/xdo/usr/bin/xdotool.
#
#   make -C linux && ./tests/ui_settings_xvfb.sh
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

if [ -z "${SEARCH_SETTINGS_UI_ROOT:-}" ]; then
  SEARCH_SETTINGS_UI_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/search-settings-ui-XXXXXX")"
fi
export SEARCH_SETTINGS_UI_ROOT
ROOT="$SEARCH_SETTINGS_UI_ROOT"
mkdir -p "$ROOT/home" "$ROOT/run" "$ROOT/shots" "$ROOT/config/search-linux"
chmod 700 "$ROOT/run"
export ROOT HOME="$ROOT/home" XDG_RUNTIME_DIR="$ROOT/run"
export XDG_DATA_HOME="$HOME/.local/share"
export XDG_CONFIG_HOME="$ROOT/config"
export XDG_CACHE_HOME="$HOME/.cache"

# Start with non-default settings and a changed shortcut so Reset has work to do.
cat >"$ROOT/config/search-linux/settings.ini" <<'EOF'
[general]
engine=bing
theme=dark
sidebar=true
suggestions=true
ask-where-to-save=true
translate-target=de
EOF
cat >"$ROOT/config/search-linux/shortcuts.ini" <<'EOF'
[general]
peek-modifier=alt
space-numbers-on-ctrl=true

[shortcuts]
new-tab=Ctrl+Shift+Y
EOF

if [ -z "${SEARCH_SETTINGS_UI_INNER:-}" ]; then
  export DISPLAY="${SEARCH_SETTINGS_UI_DISPLAY:-:64}"
  if [ ! -x "$LINUX_DIR/search.bin" ]; then
    echo "build first: make -C linux" >&2
    exit 1
  fi
  if [ -e "/tmp/.X11-unix/X${DISPLAY#:}" ]; then
    echo "display $DISPLAY is already in use; set SEARCH_SETTINGS_UI_DISPLAY" >&2
    exit 2
  fi
  Xvfb "$DISPLAY" -screen 0 1400x900x24 -nolisten tcp >"$ROOT/xvfb.log" 2>&1 &
  XVFB_PID=$!
  for _ in $(seq 1 50); do
    [ -S "/tmp/.X11-unix/X${DISPLAY#:}" ] && break
    sleep 0.1
  done
  set +e
  SEARCH_SETTINGS_UI_INNER=1 dbus-run-session -- bash "$0"
  status=$?
  set -e
  kill "$XVFB_PID" 2>/dev/null || true
  wait "$XVFB_PID" 2>/dev/null || true
  if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$ROOT/shots" ]; then
    mkdir -p "$EVIDENCE_DIR"
    cp -f "$ROOT"/shots/*.png "$ROOT/app.log" "$EVIDENCE_DIR/" 2>/dev/null || true
  fi
  if [ -n "${SEARCH_SETTINGS_UI_KEEP:-}" ]; then
    echo "kept: $ROOT"
  else
    rm -rf "$ROOT"
  fi
  exit "$status"
fi

# ── inside the isolated session bus ────────────────────────────────────────
export DISPLAY="${SEARCH_SETTINGS_UI_DISPLAY:-:64}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export NO_AT_BRIDGE=1
export WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
unset XDG_CURRENT_DESKTOP KDE_FULL_SESSION WAYLAND_DISPLAY || true
export GDK_BACKEND=x11

fail() { echo "FAIL: $*" >&2; exit 1; }
click() { "$XDO" mousemove "$1" "$2" click 1; sleep "${3:-0.3}"; }
shot() { import -display "$DISPLAY" -window root "$ROOT/shots/$1.png" 2>/dev/null || true; }
text() {
  if command -v tesseract >/dev/null 2>&1; then
    tesseract "$ROOT/shots/$1.png" stdout 2>/dev/null | tr '\n' ' '
  fi
}
text_sidebar() {
  if command -v tesseract >/dev/null 2>&1; then
    convert "$ROOT/shots/$1.png" -crop 230x780+0+50 +repage -resize 180% png:- |
      tesseract - stdout --psm 6 2>/dev/null | tr '\n' ' '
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
cleanup() { if [ -n "$APP_PID" ]; then kill "$APP_PID" 2>/dev/null || true; fi; }
trap cleanup EXIT

cd "$LINUX_DIR"
./search search://about >"$ROOT/app.log" 2>&1 &
APP_PID=$!

ABOUT_WIN="$(wait_win '^About$')" || fail "main window did not appear"
"$XDO" windowfocus --sync "$ABOUT_WIN" || true
"$XDO" key ctrl+comma
SETTINGS_WIN="$(wait_win '^Settings$')" || fail "Settings dialog did not open"
sleep 0.7
shot 01_settings_general

if [ -n "$(text 01_settings_general)" ]; then
  t="$(text_sidebar 01_settings_general)"
  echo "$t" | grep -q "General" || fail "General page missing"
  echo "$t" | grep -q "Appearance" || fail "sidebar Appearance missing"
  echo "$t" | grep -q "Accessibility" || fail "sidebar Accessibility missing"
  text 01_settings_general | grep -q "Suggestions" || fail "General settings rows missing"
fi

# Live search across pages: typing proxy shows the Advanced › Proxy result.
"$XDO" type --delay 30 "proxy"
sleep 0.6
shot 02_search_proxy
if [ -n "$(text 02_search_proxy)" ]; then
  t="$(convert "$ROOT/shots/02_search_proxy.png" -crop 700x120+250+55 +repage -resize 300% png:- |
      tesseract - stdout --psm 6 2>/dev/null | tr '\n' ' ')"
  echo "$t" | grep -qi "proxy" || fail "search result Proxy missing"
  echo "$t" | grep -qi "Advanced" || fail "search result page label missing"
fi

# Click the first result: lands on Advanced with the search cleared.
click 420 100 0.5
shot 03_advanced
if [ -n "$(text 03_advanced)" ]; then
  t="$(text 03_advanced)"
  echo "$t" | grep -qi "Settings transfer" || fail "Advanced page transfer row missing"
  echo "$t" | grep -qi "Proxy" || fail "Advanced proxy row missing"
fi

# Reset confirmation.
click 330 384 0.4
wait_win '^Reset Settings$' >/dev/null || fail "Reset confirmation did not open"
shot 04_reset_confirm
if [ -n "$(text 04_reset_confirm)" ]; then
  t="$(text 04_reset_confirm)"
  echo "$t" | grep -qi "Reset all settings" || fail "confirmation heading missing"
fi
RESET_WIN="$("$XDO" search --onlyvisible --name '^Reset Settings$' | head -1)"
eval "$("$XDO" getwindowgeometry --shell "$RESET_WIN")"
# Confirm button is the bottom-right button in the confirmation dialog.
click "$((X + WIDTH - 70))" "$((Y + HEIGHT - 28))" 0.6
sleep 0.7
shot 05_after_reset

grep -q '^engine=google$' "$ROOT/config/search-linux/settings.ini" || fail "reset did not restore engine"
grep -q '^theme=system$' "$ROOT/config/search-linux/settings.ini" || fail "reset did not restore theme"
grep -q '^suggestions=false$' "$ROOT/config/search-linux/settings.ini" || fail "reset did not restore suggestions"
grep -q '^ask-where-to-save=false$' "$ROOT/config/search-linux/settings.ini" || fail "reset did not restore downloads"
if grep -q '^new-tab=' "$ROOT/config/search-linux/shortcuts.ini"; then fail "reset left shortcut override"; fi
grep -q '^peek-modifier=shift$' "$ROOT/config/search-linux/shortcuts.ini" || fail "reset did not restore peek"
echo "settings UI: all passed"
