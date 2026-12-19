#!/bin/bash
# Xvfb UI test for secure input (password fields): while a password field has
# focus in the active tab of a visible, active window Search reports
# "secure input active (X11 keyboard grab)"; blurring the field, focusing a
# plain field, switching tabs or deactivating the window releases it again.
# Needs ./search.bin (make -C linux) and xdotool in /tmp/xdo.
#
#   make -C linux && ./tests/ui_secureinput_xvfb.sh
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

if [ -z "${SEARCH_SECUREINPUT_UI_ROOT:-}" ]; then
  SEARCH_SECUREINPUT_UI_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/search-secureinput-ui-XXXXXX")"
fi
export SEARCH_SECUREINPUT_UI_ROOT
ROOT="$SEARCH_SECUREINPUT_UI_ROOT"
mkdir -p "$ROOT/home" "$ROOT/run" "$ROOT/shots"
chmod 700 "$ROOT/run"
export ROOT HOME="$ROOT/home" XDG_RUNTIME_DIR="$ROOT/run"
export XDG_DATA_HOME="$HOME/.local/share"
export XDG_CONFIG_HOME="$ROOT/config"
export XDG_CACHE_HOME="$HOME/.cache"
CFG="$ROOT/config/search-linux"
mkdir -p "$CFG"
cat >"$CFG/settings.ini" <<'EOF'
[general]
engine=google
theme=light
welcomed=true
restore-session=false
encrypt-at-rest=false
EOF
cp "$LINUX_DIR/tests/secure_input_test_page.html" "$ROOT/page.html"
PAGE="file://$ROOT/page.html"

if [ -z "${SEARCH_SECUREINPUT_UI_INNER:-}" ]; then
  export DISPLAY="${SEARCH_SECUREINPUT_UI_DISPLAY:-:97}"
  if [ ! -x "$LINUX_DIR/search.bin" ]; then
    echo "build first: make -C linux" >&2
    exit 1
  fi
  if [ -e "/tmp/.X11-unix/X${DISPLAY#:}" ]; then
    echo "display $DISPLAY is already in use; set SEARCH_SECUREINPUT_UI_DISPLAY" >&2
    exit 2
  fi
  Xvfb "$DISPLAY" -screen 0 1400x900x24 -nolisten tcp >"$ROOT/xvfb.log" 2>&1 &
  XVFB_PID=$!
  for _ in $(seq 1 50); do
    [ -S "/tmp/.X11-unix/X${DISPLAY#:}" ] && break
    sleep 0.1
  done
  set +e
  SEARCH_SECUREINPUT_UI_INNER=1 dbus-run-session -- bash "$0"
  status=$?
  set -e
  kill "$XVFB_PID" 2>/dev/null || true
  wait "$XVFB_PID" 2>/dev/null || true
  if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$ROOT/shots" ]; then
    mkdir -p "$EVIDENCE_DIR"
    cp -f "$ROOT"/shots/*.png "$ROOT/app.log" "$EVIDENCE_DIR/" 2>/dev/null || true
  fi
  if [ -n "${SEARCH_SECUREINPUT_UI_KEEP:-}" ]; then
    echo "kept: $ROOT"
  else
    rm -rf "$ROOT"
  fi
  exit "$status"
fi

# ── inside the isolated session bus ────────────────────────────────────────
export DISPLAY="${SEARCH_SECUREINPUT_UI_DISPLAY:-:97}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export NO_AT_BRIDGE=1
export WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
unset XDG_CURRENT_DESKTOP KDE_FULL_SESSION WAYLAND_DISPLAY || true
export GDK_BACKEND=x11

fail() { echo "FAIL: $*" >&2; exit 1; }
click() { "$XDO" mousemove "$1" "$2" click 1; sleep "${3:-0.4}"; }
shot() { import -display "$DISPLAY" -window root "$ROOT/shots/$1.png" 2>/dev/null || true; }
wait_win() {
  local name="$1"
  for _ in $(seq 1 120); do
    local id
    id="$("$XDO" search --onlyvisible --name "$name" 2>/dev/null | head -1 || true)"
    if [ -n "$id" ]; then echo "$id"; return 0; fi
    sleep 0.1
  done
  return 1
}
wait_log() {
  local pattern="$1"
  for _ in $(seq 1 60); do
    if grep -q "$pattern" "$ROOT/app.log" 2>/dev/null; then return 0; fi
    sleep 0.1
  done
  return 1
}
log_count() { grep -c "$1" "$ROOT/app.log" 2>/dev/null || true; }

APP_PID=""
cleanup() { if [ -n "$APP_PID" ]; then kill "$APP_PID" 2>/dev/null || true; fi; }
trap cleanup EXIT

cd "$LINUX_DIR"
./search "$PAGE" >"$ROOT/app.log" 2>&1 &
APP_PID=$!

WIN="$(wait_win '^Secure Input Test$')" || fail "page window did not appear"
wait_log 'secure input backend: X11 keyboard grab' || fail "X11 secure input backend not initialised"
sleep 0.8
shot 01_page
"$XDO" windowfocus --sync "$WIN" || true

# Click into the password field: secure input becomes active.
click "${PASSWORD_FIELD_X:-300}" "${PASSWORD_FIELD_Y:-230}" 0.4
wait_log 'secure input active (X11 keyboard grab)' || fail "password focus did not activate secure input"
[ "$(log_count 'secure input active (X11 keyboard grab)')" = "1" ] || fail "secure input activated more than once"
shot 02_password_focused

# Typing still reaches the page while the keyboard is grabbed.
"$XDO" type --delay 25 "s3cret"
sleep 0.3

# Moving to a plain text field releases secure input.
click "${PLAIN_FIELD_X:-300}" "${PLAIN_FIELD_Y:-290}" 0.4
wait_log 'secure input released (X11 keyboard grab)' || fail "plain field focus did not release secure input"
shot 03_plain_focused

# Password again, then switching tabs (Ctrl+T) releases it (hidden holder).
click "${PASSWORD_FIELD_X:-300}" "${PASSWORD_FIELD_Y:-230}" 0.4
for _ in $(seq 1 40); do
  if [ "$(log_count 'secure input active (X11 keyboard grab)')" = "2" ]; then break; fi
  sleep 0.1
done
[ "$(log_count 'secure input active (X11 keyboard grab)')" = "2" ] || fail "second password focus did not activate secure input"
"$XDO" key ctrl+t
sleep 0.6
for _ in $(seq 1 40); do
  if [ "$(log_count 'secure input released (X11 keyboard grab)')" = "2" ]; then break; fi
  sleep 0.1
done
[ "$(log_count 'secure input released (X11 keyboard grab)')" = "2" ] || fail "tab switch did not release secure input"
shot 04_new_tab_released

# Back to the page tab (click its row in the sidebar), the password field is
# no longer treated as focused until clicked again; deactivating the window
# (opening Settings) also releases a held grab.
"$XDO" key ctrl+w
sleep 0.5
shot 05_back_on_page
"$XDO" windowfocus --sync "$WIN" || true
click "${PASSWORD_FIELD_X:-300}" "${PASSWORD_FIELD_Y:-230}" 0.4
for _ in $(seq 1 40); do
  if [ "$(log_count 'secure input active (X11 keyboard grab)')" = "3" ]; then break; fi
  sleep 0.1
done
[ "$(log_count 'secure input active (X11 keyboard grab)')" = "3" ] || fail "password focus after tab return did not activate secure input"
"$XDO" key ctrl+comma
sleep 0.8
shot 06_after_ctrl_comma
for _ in $(seq 1 40); do
  if [ "$(log_count 'secure input released (X11 keyboard grab)')" = "3" ]; then break; fi
  sleep 0.1
done
[ "$(log_count 'secure input released (X11 keyboard grab)')" = "3" ] || fail "deactivating window did not release secure input"
shot 06_settings_released
if wait_win '^Settings$' >/dev/null; then
  # The Security page shows the secure input status row.
  "$XDO" type --delay 30 "vault"
  sleep 0.5
  click 420 100 0.6
  shot 07_security_status
fi
kill -0 "$APP_PID" || fail "app exited during secure input test"

echo "secure input UI: all passed"
