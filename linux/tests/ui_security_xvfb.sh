#!/bin/bash
# Xvfb UI test for Settings › Security: status indicator (at-rest, key store,
# secure input), at-rest toggle, migration of plain settings/bookmarks/
# history/session to AES-256-GCM, restart decryption, unsealing again, key
# file fallback and 0600 permissions. Uses display :54 and /tmp/xdo/usr/bin/xdotool.
#
#   make -C linux && ./tests/ui_security_xvfb.sh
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

if [ -z "${SEARCH_SECURITY_UI_ROOT:-}" ]; then
  SEARCH_SECURITY_UI_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/search-security-ui-XXXXXX")"
fi
export SEARCH_SECURITY_UI_ROOT
ROOT="$SEARCH_SECURITY_UI_ROOT"
mkdir -p "$ROOT/home" "$ROOT/run" "$ROOT/shots"
chmod 700 "$ROOT/run"
export ROOT HOME="$ROOT/home" XDG_RUNTIME_DIR="$ROOT/run"
export XDG_DATA_HOME="$HOME/.local/share"
export XDG_CONFIG_HOME="$ROOT/config"
export XDG_CACHE_HOME="$HOME/.cache"
CFG="$ROOT/config/search-linux"
DATA="$HOME/.local/share/search-linux"
mkdir -p "$CFG" "$DATA"

# Start with legacy plain-text history and session, deliberately loose modes
# (0644) so the start-up hardening is exercised as well as the toggle.
cat >"$CFG/settings.ini" <<'EOF'
[general]
engine=google
theme=light
encrypt-at-rest=false
EOF
cat >"$DATA/history.jsonl" <<'EOF'
{"url":"https://secret.example.test/page","title":"Secret Page","time":1700000000000000}
EOF
cat >"$CFG/session.ini" <<'EOF'
[session]
active-space=0
space-count=1
pin-count=0
closed-count=1
[space0]
name=Space
color=0
active=0
tab-count=1
group-count=0
split-count=0
[space0-tab0]
url=https://secret.example.test/page
title=Secret Page
group=0
split=0
split-pos=0
keep-awake=false
[closed0]
url=https://closed.example.test/private
title=Closed Private
EOF
cat >"$CFG/bookmarks.ini" <<'EOF'
[bookmarks]
count=1

[bookmark0]
url=https://bookmark-secret.example.test/page
title=Secret Bookmark
time=1700000000000000
EOF
chmod 0644 "$CFG/settings.ini" "$DATA/history.jsonl" "$CFG/session.ini" "$CFG/bookmarks.ini"

if [ -z "${SEARCH_SECURITY_UI_INNER:-}" ]; then
  export DISPLAY="${SEARCH_SECURITY_UI_DISPLAY:-:54}"
  if [ ! -x "$LINUX_DIR/search.bin" ]; then
    echo "build first: make -C linux" >&2
    exit 1
  fi
  if [ -e "/tmp/.X11-unix/X${DISPLAY#:}" ]; then
    echo "display $DISPLAY is already in use; set SEARCH_SECURITY_UI_DISPLAY" >&2
    exit 2
  fi
  Xvfb "$DISPLAY" -screen 0 1400x900x24 -nolisten tcp >"$ROOT/xvfb.log" 2>&1 &
  XVFB_PID=$!
  for _ in $(seq 1 50); do
    [ -S "/tmp/.X11-unix/X${DISPLAY#:}" ] && break
    sleep 0.1
  done
  set +e
  SEARCH_SECURITY_UI_INNER=1 dbus-run-session -- bash "$0"
  status=$?
  set -e
  kill "$XVFB_PID" 2>/dev/null || true
  wait "$XVFB_PID" 2>/dev/null || true
  if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$ROOT/shots" ]; then
    mkdir -p "$EVIDENCE_DIR"
    cp -f "$ROOT"/shots/*.png "$ROOT/app.log" "$EVIDENCE_DIR/" 2>/dev/null || true
    cp -f "$CFG/settings.ini" "$EVIDENCE_DIR/settings.ini" 2>/dev/null || true
    cp -f "$CFG/atrest.key" "$EVIDENCE_DIR/atrest.key" 2>/dev/null || true
  fi
  if [ -n "${SEARCH_SECURITY_UI_KEEP:-}" ]; then
    echo "kept: $ROOT"
  else
    rm -rf "$ROOT"
  fi
  exit "$status"
fi

# ── inside the isolated session bus ────────────────────────────────────────
export DISPLAY="${SEARCH_SECURITY_UI_DISPLAY:-:54}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export NO_AT_BRIDGE=1
export WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
unset XDG_CURRENT_DESKTOP KDE_FULL_SESSION WAYLAND_DISPLAY || true
export GDK_BACKEND=x11

fail() { echo "FAIL: $*" >&2; exit 1; }
click() { "$XDO" mousemove "$1" "$2" click 1; sleep "${3:-0.3}"; }
# Sealed files start with the SRCHATR1 header (same magic as atrest.c).
sealed_file() { [ -f "$1" ] && head -c 8 "$1" 2>/dev/null | grep -q 'SRCHATR1'; }
shot() { import -display "$DISPLAY" -window root "$ROOT/shots/$1.png" 2>/dev/null || true; }
text() {
  if command -v tesseract >/dev/null 2>&1; then
    tesseract "$ROOT/shots/$1.png" stdout 2>/dev/null | tr '\n' ' '
  fi
}
card_text() {
  if command -v tesseract >/dev/null 2>&1; then
    convert "$ROOT/shots/$1.png" -crop 700x210+250+75 +repage -resize 220% png:- 2>/dev/null |
      tesseract - stdout 2>/dev/null | tr '\n' ' '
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

# Accept the "create default keyring" prompt of the isolated test keyring with
# a blank password (same pattern as ui_passwords_test.sh).
handle_keyring_prompt() {
  for _ in $(seq 1 20); do
    local ids id
    ids="$("$XDO" search --onlyvisible --class gcr-prompter 2>/dev/null || true)"
    [ -z "$ids" ] && ids="$("$XDO" search --onlyvisible --classname gcr-prompter 2>/dev/null || true)"
    if [ -z "$ids" ]; then return 1; fi
    for id in $ids; do
      X=0; Y=0; WIDTH=0; HEIGHT=0
      eval "$("$XDO" getwindowgeometry --shell "$id" 2>/dev/null || true)"
      if [ "${WIDTH:-0}" -gt 300 ] && [ "${HEIGHT:-0}" -gt 60 ]; then
        "$XDO" mousemove "$((X + WIDTH - 48))" "$((Y + HEIGHT - 18))" click 1
        sleep 0.6
        return 0
      fi
    done
    sleep 0.2
  done
  return 1
}

APP_PID=""
cleanup() { if [ -n "$APP_PID" ]; then kill "$APP_PID" 2>/dev/null || true; fi; }
trap cleanup EXIT

# Isolated keyring so the libsecret path works without touching the real
# desktop keyring. When no daemon is available the app falls back to a 0600
# key file (covered by the fallback branch below and test_atrest).
eval "$(printf "" | gnome-keyring-daemon --unlock --components=secrets --daemonize 2>/dev/null || true)"
sleep 1

cd "$LINUX_DIR"
./search search://about >"$ROOT/app.log" 2>&1 &
APP_PID=$!

ABOUT_WIN="$(wait_win '^About$')" || fail "main window did not appear"

# Start-up hardening: 0644 files become 0600 (and dirs 0700).
for f in "$CFG/settings.ini" "$DATA/history.jsonl" "$CFG/session.ini" "$CFG/bookmarks.ini"; do
  mode="$(stat -c '%a' "$f")"
  [ "$mode" = "600" ] || fail "start-up did not harden $f to 0600 (got $mode)"
done
[ "$(stat -c '%a' "$CFG")" = "700" ] || fail "config dir not 0700"
[ "$(stat -c '%a' "$DATA")" = "700" ] || fail "data dir not 0700"

"$XDO" windowfocus --sync "$ABOUT_WIN" || true
"$XDO" key ctrl+comma
SETTINGS_WIN="$(wait_win '^Settings$')" || fail "Settings dialog did not open"
sleep 0.7
shot 01_settings_general

# Find the Security page through the live settings search.
"$XDO" type --delay 30 "vault"
sleep 0.6
shot 02_search_vault
if [ -n "$(text 02_search_vault)" ]; then
  t="$(text 02_search_vault)"
  echo "$t" | grep -qi "Vault" || fail "vault search result missing"
  echo "$t" | grep -qi "Security" || fail "Security page label missing"
fi
click 420 100 0.6
shot 03_security_off
t="$(card_text 03_security_off)"
if [ -n "$t" ]; then
  echo "$t" | grep -qi "At-rest encryption" || fail "security status indicator missing"
  echo "$t" | grep -qi "plain text" || fail "status should show encryption off"
fi

# Toggle "Encrypt browser data at rest" (switch below the status card).
click "${SECURITY_SWITCH_X:-281}" "${SECURITY_SWITCH_Y:-405}" 0.4
for _ in $(seq 1 40); do
  handle_keyring_prompt || true
  shot 04_security_on
  if sealed_file "$CFG/settings.ini"; then break; fi
  sleep 0.25
done
shot 04_security_on
t="$(card_text 04_security_on)"
for _ in $(seq 1 15); do
  if [ -z "$t" ] || echo "$t" | grep -qi "At-rest encryption"; then break; fi
  sleep 0.3
  shot 04_security_on
  t="$(card_text 04_security_on)"
done
if [ -n "$t" ]; then
  echo "$t" | grep -qi "At-rest encryption" || fail "security status missing after toggle"
  echo "$t" | grep -qi "Key storage" || fail "key storage status missing after toggle"
  echo "$t" | grep -qi "Secure input" || fail "secure input status missing"
fi

sealed_file "$CFG/settings.ini" || fail "settings.ini not sealed after toggle"
if grep -aq 'encrypt-at-rest\|\[general\]' "$CFG/settings.ini"; then
  fail "settings.ini still contains plaintext settings after toggle"
fi
sealed_file "$CFG/bookmarks.ini" || fail "bookmarks.ini not sealed after toggle"
if grep -aq 'bookmark-secret' "$CFG/bookmarks.ini"; then fail "bookmarks still plain after toggle"; fi
[ "$(stat -c '%a' "$CFG/settings.ini")" = "600" ] || fail "sealed settings mode not 0600"
[ "$(stat -c '%a' "$CFG/bookmarks.ini")" = "600" ] || fail "sealed bookmarks mode not 0600"
KEYRING_KEY="$(printf "" | secret-tool lookup purpose at-rest-key 2>/dev/null || true)"
if [ -z "$KEYRING_KEY" ] && grep -aqs 'at-rest encryption key' "$HOME"/.local/share/keyrings/*.keyring 2>/dev/null; then
  # secret-tool (libsecret-tools) may not be installed; the keyring file itself
  # still records the stored item.
  KEYRING_KEY="stored"
fi
if [ -n "$KEYRING_KEY" ]; then
  [ ! -e "$CFG/atrest.key" ] || fail "key file written even though the keyring stored the key"
else
  [ -f "$CFG/atrest.key" ] || fail "neither keyring key nor key file fallback was created"
  [ "$(stat -c '%a' "$CFG/atrest.key")" = "600" ] || fail "key file not 0600"
  [ "$(stat -c '%s' "$CFG/atrest.key")" = "32" ] || fail "key file not 32 bytes"
fi
grep -q 'SRCHATR1' "$DATA/history.jsonl" || fail "history.jsonl not sealed"
if grep -q 'secret.example.test' "$DATA/history.jsonl"; then fail "history still plain after toggle"; fi
grep -q 'SRCHATR1' "$CFG/session.ini" || fail "session.ini not sealed"
if grep -q 'closed.example.test' "$CFG/session.ini"; then fail "session still plain after toggle"; fi
[ "$(stat -c '%a' "$DATA/history.jsonl")" = "600" ] || fail "sealed history mode not 0600"
[ "$(stat -c '%a' "$CFG/session.ini")" = "600" ] || fail "sealed session mode not 0600"

# Restart with encryption still on: settings, history, bookmarks and session
# must decrypt again.
kill "$APP_PID" 2>/dev/null || true
wait "$APP_PID" 2>/dev/null || true
APP_PID=""
./search search://history >"$ROOT/app2.log" 2>&1 &
APP_PID=$!
ABOUT_WIN2="$(wait_win '^History$')" || fail "second window (history) did not appear"
sleep 1.0
shot 05_history_after_restart
t="$(text 05_history_after_restart)"
if [ -n "$t" ]; then
  echo "$t" | grep -qi "secret.example.test" || fail "sealed history did not decrypt after restart"
fi
kill -0 "$APP_PID" || fail "app exited after reopening sealed data"
grep -q 'SRCHATR1' "$CFG/history.jsonl" 2>/dev/null || grep -q 'SRCHATR1' "$DATA/history.jsonl" || true
grep -q 'SRCHATR1' "$DATA/history.jsonl" || fail "history lost seal on restart"
grep -q 'SRCHATR1' "$CFG/session.ini" || fail "session lost seal on restart"
sealed_file "$CFG/settings.ini" || fail "settings lost seal on restart"
sealed_file "$CFG/bookmarks.ini" || fail "bookmarks lost seal on restart"
if grep -qi 'could not read history\|could not read session\|wrong key\|could not read settings\|could not read bookmarks' "$ROOT/app2.log"; then
  fail "app logged a decryption error after restart"
fi

# The sealed bookmarks.ini decrypts too: open the bookmarks page.
"$XDO" windowfocus --sync "$ABOUT_WIN2" || true
"$XDO" key ctrl+l
sleep 0.3
"$XDO" type --delay 20 "search://bookmarks"
"$XDO" key Return
sleep 1.0
shot 06_bookmarks_after_restart
t="$(text 06_bookmarks_after_restart)"
if [ -n "$t" ]; then
  # The URL is drawn in low-contrast grey; the bookmark title proves the
  # sealed bookmarks.ini was decrypted into the live store.
  echo "$t" | grep -qi "Secret Bookmark" || fail "sealed bookmarks did not decrypt after restart"
fi
kill -0 "$APP_PID" || fail "app exited after opening bookmarks"

# Turning the switch off writes every file back as plain text (0600).
"$XDO" windowfocus --sync "$ABOUT_WIN2" || true
"$XDO" key ctrl+comma
SETTINGS_WIN2="$(wait_win '^Settings$')" || fail "Settings dialog did not open on restart"
sleep 0.7
"$XDO" windowfocus --sync "$SETTINGS_WIN2" || true
"$XDO" type --delay 30 "vault"
sleep 0.6
shot 07_security_search_restart
click 420 100 0.6
shot 07_security_on_restart
click "${SECURITY_SWITCH_X:-281}" "${SECURITY_SWITCH_Y:-405}" 0.4
for _ in $(seq 1 40); do
  if [ -f "$CFG/settings.ini" ] && ! sealed_file "$CFG/settings.ini" &&
     grep -aq '^encrypt-at-rest=false$' "$CFG/settings.ini"; then break; fi
  sleep 0.25
done
grep -aq '^encrypt-at-rest=false$' "$CFG/settings.ini" || fail "turning encryption off did not write plain settings.ini"
if grep -aq 'SRCHATR1' "$DATA/history.jsonl" "$CFG/session.ini" "$CFG/bookmarks.ini" "$CFG/settings.ini"; then
  fail "files still sealed after turning encryption off"
fi
grep -aq 'secret.example.test' "$DATA/history.jsonl" || fail "history not plain after turning encryption off"
grep -aq 'closed.example.test' "$CFG/session.ini" || fail "session not plain after turning encryption off"
grep -aq 'bookmark-secret.example.test' "$CFG/bookmarks.ini" || fail "bookmarks not plain after turning encryption off"
for f in "$DATA/history.jsonl" "$CFG/session.ini" "$CFG/bookmarks.ini" "$CFG/settings.ini"; do
  [ "$(stat -c '%a' "$f")" = "600" ] || fail "unsealed $f mode not 0600"
done

echo "security UI: all passed"
