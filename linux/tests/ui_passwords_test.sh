#!/bin/bash
# UI test for Settings › Passwords: add, mask/reveal, copy, search, edit,
# CSV import with skipped rows, delete — against an isolated keyring under
# Xvfb :80. Needs ./search.bin (make -C linux) and xdotool in /tmp/xdo.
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

if [ -z "${SEARCH_PW_UI_ROOT:-}" ]; then
  SEARCH_PW_UI_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/search-pwui-XXXXXX")"
fi
export SEARCH_PW_UI_ROOT
ROOT="$SEARCH_PW_UI_ROOT"
mkdir -p "$ROOT/home" "$ROOT/run" "$ROOT/shots"
chmod 700 "$ROOT/run"
export ROOT HOME="$ROOT/home" XDG_RUNTIME_DIR="$ROOT/run"
export XDG_DATA_HOME="$HOME/.local/share"
export XDG_CONFIG_HOME="$HOME/.config"
export XDG_CACHE_HOME="$HOME/.cache"
mkdir -p "$XDG_CONFIG_HOME/search-linux"
cat > "$XDG_CONFIG_HOME/search-linux/settings.ini" <<'EOF'
[general]
engine=google
theme=light
welcomed=true
restore-session=false
EOF

if [ -z "${SEARCH_PW_UI_INNER:-}" ]; then
  export DISPLAY="${SEARCH_PW_UI_DISPLAY:-:80}"
  if [ ! -x "$LINUX_DIR/search.bin" ]; then
    echo "build first: make -C linux" >&2
    exit 1
  fi
  Xvfb "$DISPLAY" -screen 0 1400x900x24 -nolisten tcp >"$ROOT/xvfb.log" 2>&1 &
  XVFB_PID=$!
  for _ in $(seq 1 50); do
    [ -S "/tmp/.X11-unix/X${DISPLAY#:}" ] && break
    sleep 0.1
  done
  set +e
  SEARCH_PW_UI_INNER=1 dbus-run-session -- bash "$0"
  status=$?
  set -e
  kill "$XVFB_PID" 2>/dev/null || true
  wait "$XVFB_PID" 2>/dev/null || true
  if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$ROOT/shots" ]; then
    mkdir -p "$EVIDENCE_DIR"
    cp -f "$ROOT"/shots/*.png "$ROOT/app.log" "$EVIDENCE_DIR/" 2>/dev/null || true
  fi
  if [ -n "${SEARCH_PW_UI_KEEP:-}" ]; then
    echo "kept: $ROOT"
  else
    rm -rf "$ROOT"
  fi
  exit "$status"
fi

# ── inside the isolated session bus ────────────────────────────────────────
export DISPLAY="${SEARCH_PW_UI_DISPLAY:-:80}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export NO_AT_BRIDGE=1
export WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
unset XDG_CURRENT_DESKTOP KDE_FULL_SESSION WAYLAND_DISPLAY || true
export GDK_BACKEND=x11

XDO_TIMEOUT=120
fail() { echo "FAIL: $*" >&2; exit 1; }
click() { "$XDO" mousemove "$1" "$2" click 1; sleep "${3:-0.3}"; }
shot() { import -display "$DISPLAY" -window root "$ROOT/shots/$1.png" 2>/dev/null || true; }
wait_win() {
  local name="$1"
  for _ in $(seq 1 "$XDO_TIMEOUT"); do
    local id
    id="$("$XDO" search --onlyvisible --name "$name" 2>/dev/null | head -1 || true)"
    if [ -n "$id" ]; then echo "$id"; return 0; fi
    sleep 0.1
  done
  return 1
}
wait_gone() {
  local name="$1"
  for _ in $(seq 1 "$XDO_TIMEOUT"); do
    if ! "$XDO" search --onlyvisible --name "$name" >/dev/null 2>&1; then return 0; fi
    sleep 0.1
  done
  return 1
}
wait_toast_gone() { sleep 3.2; }

APP_PID=""
cleanup() {
  if [ -n "$APP_PID" ]; then kill "$APP_PID" 2>/dev/null || true; fi
}
trap cleanup EXIT

eval "$(printf "" | gnome-keyring-daemon --unlock --components=secrets --daemonize 2>/dev/null || true)"
sleep 1

cd "$LINUX_DIR"
./search search://about >"$ROOT/app.log" 2>&1 &
APP_PID=$!

# The first password store on a fresh keyring asks gcr-prompter to create the
# default keyring. Accept a blank password (test keyring only).
handle_keyring_prompt() {
  for _ in $(seq 1 60); do
    local ids id
    ids="$("$XDO" search --onlyvisible --class gcr-prompter 2>/dev/null || true)"
    [ -z "$ids" ] && ids="$("$XDO" search --onlyvisible --classname gcr-prompter 2>/dev/null || true)"
    if [ -z "$ids" ]; then
      return 1
    fi
    for id in $ids; do
      X=0; Y=0; WIDTH=0; HEIGHT=0
      eval "$("$XDO" getwindowgeometry --shell "$id" 2>/dev/null || true)"
      if [ "${WIDTH:-0}" -gt 300 ] && [ "${HEIGHT:-0}" -gt 60 ]; then
        shot "keyring_prompt"
        "$XDO" mousemove "$((X + WIDTH - 48))" "$((Y + HEIGHT - 18))" click 1
        sleep 0.6
        return 0
      fi
    done
    sleep 0.2
  done
  return 1
}

keyring_has() {
  if ! command -v secret-tool >/dev/null 2>&1; then return 0; fi
  secret-tool lookup origin "$1" username "$2" >/dev/null 2>&1
}

# Start in the browser window and open Settings.
ABOUT_WIN="$(wait_win '^About$')" || fail "main window did not appear"
"$XDO" windowfocus --sync "$ABOUT_WIN" || true
"$XDO" key ctrl+comma
wait_win '^Settings$' >/dev/null || fail "Settings dialog did not open"
sleep 0.5

# Passwords tab (sidebar).
click 100 582 0.5
shot "01_passwords_empty"

# Add a login.
click 754 91 0.4
wait_win '^Add Password$' >/dev/null || fail "Add Password dialog did not open"
click 285 63 0.1
"$XDO" type --delay 15 'example.com'
click 285 106 0.1
"$XDO" type --delay 15 'alice'
click 245 150 0.1
"$XDO" type --delay 15 'S3cret!Test'
shot "02_add_dialog"
click 430 396 0.5
for _ in $(seq 1 80); do
  if ! "$XDO" search --onlyvisible --name '^Add Password$' >/dev/null 2>&1; then break; fi
  handle_keyring_prompt || true
  sleep 0.25
done
if "$XDO" search --onlyvisible --name '^Add Password$' >/dev/null 2>&1; then
  shot "02_add_stuck"
  fail "Add Password dialog did not save"
fi
if command -v secret-tool >/dev/null 2>&1; then
  keyring_has example.com alice || fail "saved login not in the keyring"
fi
shot "03_added"
wait_toast_gone

# Copy to clipboard and reveal are click-only.
click 818 168 0.4
CLIP="$(xclip -o -selection clipboard 2>/dev/null || true)"
[ "$CLIP" = "S3cret!Test" ] || fail "clipboard did not get the password (got '$CLIP')"
wait_toast_gone
click 761 168 0.3
shot "04_revealed"
click 761 168 0.2

# Search filters the list; clearing brings the row back.
click 400 91 0.2
"$XDO" type --delay 15 'zzz'
sleep 0.3
shot "05_search_none"
"$XDO" key ctrl+a
"$XDO" type --delay 15 'ali'
sleep 0.3
"$XDO" key ctrl+a
"$XDO" key BackSpace
sleep 0.3

# Edit: change username and generate a password in the dialog.
click 863 168 0.4
wait_win '^Edit Password$' >/dev/null || fail "Edit Password dialog did not open"
shot "06_edit_dialog"
click 95 346 0.3
click 429 151 0.3
shot "07_generated"
click 285 106 0.1
"$XDO" key ctrl+a
"$XDO" type --delay 15 'alice2'
click 430 396 0.5
wait_gone '^Edit Password$' || fail "Edit Password dialog did not close"
if command -v secret-tool >/dev/null 2>&1; then
  keyring_has example.com alice2 || fail "edited login not in the keyring"
  if keyring_has example.com alice; then fail "old username still in the keyring"; fi
fi
shot "08_edited"
wait_toast_gone

# CSV import (Chrome columns + quoted field + one invalid row).
CSV="$ROOT/import.csv"
cat >"$CSV" <<'CSVEOF'
name,url,username,password,note
Example Import,https://import.example.com/login,impuser,"p,a""ss",note
Bad Row,not a url,bad,secret
Second,https://www.second.example.org/,second,"line1
line2",
CSVEOF
click 883 91 0.6
PORTAL_WIN="$(wait_win '^Import Passwords \(CSV\)$')" || fail "CSV file dialog did not open"
"$XDO" windowfocus --sync "$PORTAL_WIN" 2>/dev/null || true
"$XDO" type --delay 8 "$CSV"
sleep 0.2
"$XDO" key Return
sleep 1.0
if "$XDO" search --onlyvisible --name '^Import Passwords \(CSV\)$' >/dev/null 2>&1; then
  # GTK-style fallback: location bar with Ctrl+L.
  "$XDO" key ctrl+l
  "$XDO" type --delay 8 "$CSV"
  "$XDO" key Return
fi
RESULT_WIN="$(wait_win '^Import Passwords$')" || { shot "09_import_stuck"; fail "import result dialog did not open"; }
sleep 0.4
shot "09_import_result"
eval "$("$XDO" getwindowgeometry --shell "$RESULT_WIN")"
click "$((X + WIDTH - 48))" "$((Y + HEIGHT - 34))" 0.3
wait_gone '^Import Passwords$' || fail "import result dialog did not close"
if command -v secret-tool >/dev/null 2>&1; then
  keyring_has import.example.com impuser || fail "imported login missing"
  keyring_has second.example.org second || fail "second imported login missing"
  if keyring_has example.com bad || keyring_has "" bad; then fail "invalid CSV row was imported"; fi
fi
shot "10_imported"
wait_toast_gone

# Delete the imported login (middle row).
click 913 224 0.4
wait_win '^Delete Password$' >/dev/null || fail "delete confirmation did not open"
shot "11_delete_confirm"
DEL_WIN="$("$XDO" search --onlyvisible --name '^Delete Password$' | head -1)"
eval "$("$XDO" getwindowgeometry --shell "$DEL_WIN")"
click "$((X + WIDTH - 55))" "$((Y + HEIGHT - 33))" 0.5
wait_gone '^Delete Password$' || fail "delete confirmation did not close"
if command -v secret-tool >/dev/null 2>&1; then
  if keyring_has import.example.com impuser; then fail "deleted login still in the keyring"; fi
  keyring_has example.com alice2 || fail "other login lost on delete"
fi
shot "12_deleted"
wait_toast_gone

# No plaintext password in the application log.
if grep -Fq 'S3cret!Test' "$ROOT/app.log" || grep -Fq 'p,a"ss' "$ROOT/app.log"; then
  fail "plaintext password found in app.log"
fi

echo "ui_passwords: all passed"
