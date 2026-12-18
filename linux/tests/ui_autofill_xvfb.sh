#!/bin/bash
# Xvfb UI test for address and payment-card autofill: Settings › Autofill
# (add/edit/delete, masked card number, libsecret keyring) and the click-only
# suggestion bar on a local test form. Runs on display :70 by default with an
# isolated keyring; screenshots and the app log go to EVIDENCE_DIR when set.
#
#   make -C linux && ./tests/ui_autofill_xvfb.sh
#
# Needs Xvfb, /tmp/xdo/usr/bin/xdotool (or XDOTOOL=...), gnome-keyring-daemon,
# secret-tool (optional keyring checks), ImageMagick and tesseract (optional).
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
LINUX_DIR="$(cd "$HERE/.." && pwd)"
XDO="${XDO:-/tmp/xdo/usr/bin/xdotool}"
if [ ! -x "$XDO" ]; then
  XDO="$(command -v xdotool || true)"
fi
if [ -z "$XDO" ] || [ ! -x "$XDO" ]; then
  echo "xdotool not found (expected /tmp/xdo/usr/bin/xdotool)" >&2
  exit 1
fi

if [ -z "${SEARCH_AF_UI_ROOT:-}" ]; then
  SEARCH_AF_UI_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/search-afui-XXXXXX")"
fi
export SEARCH_AF_UI_ROOT
ROOT="$SEARCH_AF_UI_ROOT"
mkdir -p "$ROOT/home" "$ROOT/run" "$ROOT/shots" "$ROOT/config/search-linux" "$ROOT/data"
chmod 700 "$ROOT/run"
export ROOT HOME="$ROOT/home" XDG_RUNTIME_DIR="$ROOT/run"
export XDG_DATA_HOME="$HOME/.local/share"
export XDG_CONFIG_HOME="$ROOT/config"
export XDG_CACHE_HOME="$HOME/.cache"

cat > "$XDG_CONFIG_HOME/search-linux/settings.ini" <<'EOF'
[general]
theme=light
block-ads=false
restore-session=false
sidebar=true
EOF

if [ -z "${SEARCH_AF_UI_INNER:-}" ]; then
  export DISPLAY="${SEARCH_AF_UI_DISPLAY:-:70}"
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
  SEARCH_AF_UI_INNER=1 dbus-run-session -- bash "$0"
  status=$?
  set -e
  kill "$XVFB_PID" 2>/dev/null || true
  wait "$XVFB_PID" 2>/dev/null || true
  if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$ROOT/shots" ]; then
    mkdir -p "$EVIDENCE_DIR"
    cp -f "$ROOT"/shots/*.png "$ROOT/app.log" "$EVIDENCE_DIR/" 2>/dev/null || true
  fi
  if [ -n "${SEARCH_AF_UI_KEEP:-}" ]; then
    echo "kept: $ROOT"
  else
    rm -rf "$ROOT"
  fi
  exit "$status"
fi

# ── inside the isolated session bus ────────────────────────────────────────
export DISPLAY="${SEARCH_AF_UI_DISPLAY:-:70}"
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

# The first password store on a fresh keyring asks gcr-prompter to allow an
# unencrypted test keyring. Accept a blank password (test keyring only).
handle_keyring_prompt() {
  for _ in $(seq 1 60); do
    local ids id
    ids="$("$XDO" search --onlyvisible --class gcr-prompter 2>/dev/null || true)"
    [ -z "$ids" ] && ids="$("$XDO" search --onlyvisible --classname gcr-prompter 2>/dev/null || true)"
    if [ -z "$ids" ]; then return 1; fi
    for id in $ids; do
      X=0; Y=0; WIDTH=0; HEIGHT=0
      eval "$("$XDO" getwindowgeometry --shell "$id" 2>/dev/null || true)"
      if [ "${WIDTH:-0}" -gt 300 ] && [ "${HEIGHT:-0}" -gt 60 ]; then
        shot "00_keyring_prompt"
        "$XDO" mousemove "$((X + WIDTH - 48))" "$((Y + HEIGHT - 18))" click 1
        sleep 0.6
        return 0
      fi
    done
    sleep 0.2
  done
  return 1
}
wait_dialog_gone() {
  local name="$1"
  for _ in $(seq 1 "$XDO_TIMEOUT"); do
    if ! "$XDO" search --onlyvisible --name "$name" >/dev/null 2>&1; then return 0; fi
    handle_keyring_prompt || true
    sleep 0.2
  done
  return 1
}
keyring_item() {
  if ! command -v secret-tool >/dev/null 2>&1; then return 0; fi
  secret-tool lookup kind "$1" 2>/dev/null | base64 -d 2>/dev/null || true
}
keyring_has() {
  command -v secret-tool >/dev/null 2>&1 || return 0
  keyring_item "$1" | grep -Fqx "$2"
}
window_title() { "$XDO" getwindowname "$WID" 2>/dev/null || true; }
wait_main_title() {
  local want="$1"
  for _ in $(seq 1 100); do
    if [ "$(window_title)" = "$want" ]; then return 0; fi
    sleep 0.1
  done
  echo "FAIL: window title '$(window_title)', expected '$want'" >&2
  return 1
}
confirm_delete() {
  local title="$1"
  local id
  id="$(wait_win "$title")" || fail "delete confirmation '$title' did not open"
  sleep 0.3
  shot "${2:-delete_confirm}"
  X=0; Y=0; WIDTH=0; HEIGHT=0
  eval "$("$XDO" getwindowgeometry --shell "$id")"
  click "$((X + WIDTH - 55))" "$((Y + HEIGHT - 33))" 0.5
  wait_gone "$title" || fail "delete confirmation '$title' did not close"
}

APP_PID=""
cleanup() {
  if [ -n "$APP_PID" ]; then kill "$APP_PID" 2>/dev/null || true; fi
}
trap cleanup EXIT

eval "$(printf "" | gnome-keyring-daemon --unlock --components=secrets --daemonize 2>/dev/null || true)"
sleep 1

cd "$LINUX_DIR"
./search "file://$HERE/autofill_test_page.html" >"$ROOT/app.log" 2>&1 &
APP_PID=$!

WID="$(wait_win '^Autofill Test Page$')" || fail "test page window did not appear"
"$XDO" windowfocus --sync "$WID" || true
sleep 0.5
shot "01_page"

# ── Settings › Autofill: add an address ────────────────────────────────────
"$XDO" key ctrl+comma
wait_win '^Settings$' >/dev/null || fail "Settings dialog did not open"
sleep 0.5
"$XDO" type --delay 30 'autofill'
sleep 0.6
click 420 100 0.7
shot "02_autofill_empty"

click 866 204 0.5
wait_win '^Add Address$' >/dev/null || fail "Add Address dialog did not open"
"$XDO" type --delay 10 'Alice Example'
"$XDO" key Tab; "$XDO" type --delay 10 'alice@example.com'
"$XDO" key Tab; "$XDO" type --delay 10 '+49 30 123456'
"$XDO" key Tab; "$XDO" type --delay 10 'Musterstrasse 12'
"$XDO" key Tab; "$XDO" type --delay 10 'Berlin'
"$XDO" key Tab; "$XDO" type --delay 10 '10115'
"$XDO" key Tab; "$XDO" type --delay 10 'Germany'
shot "03_address_typed"
"$XDO" key Tab; "$XDO" key Tab; "$XDO" key Return
wait_dialog_gone '^Add Address$' || fail "Add Address dialog did not save"
keyring_has address 'name=Alice Example' || fail "saved address not in the keyring"
keyring_has address 'street=Musterstrasse 12' || fail "saved address street missing"
keyring_has address 'email=alice@example.com' || fail "saved address email missing"
shot "04_address_saved"
wait_toast_gone

# ── edit the address (email) ────────────────────────────────────────────────
click 850 322 0.5
wait_win '^Edit Address$' >/dev/null || fail "Edit Address dialog did not open"
"$XDO" key Tab
"$XDO" key ctrl+a
"$XDO" type --delay 10 'alice.new@example.com'
shot "05_address_edit"
click 472 377 0.5
wait_dialog_gone '^Edit Address$' || fail "Edit Address dialog did not save"
keyring_has address 'email=alice.new@example.com' || fail "edited address email not saved"
keyring_has address 'name=Alice Example' || fail "address name lost on edit"
if keyring_item address | grep -Fqx 'email=alice@example.com'; then
  fail "old address email still in the keyring"
fi
shot "06_address_edited"
wait_toast_gone

# ── add a payment card (brand autodetected) ────────────────────────────────
click 880 402 0.5
wait_win '^Add Payment Card$' >/dev/null || fail "Add Payment Card dialog did not open"
"$XDO" type --delay 10 'Alice Example'
"$XDO" key Tab; "$XDO" key Tab
"$XDO" type --delay 10 '4242 4242 4242 4242'
"$XDO" key Tab; "$XDO" type --delay 10 '12/29'
shot "07_card_typed"
"$XDO" key Tab; "$XDO" key Tab; "$XDO" key Return
wait_dialog_gone '^Add Payment Card$' || fail "Add Payment Card dialog did not save"
keyring_has card 'number=4242424242424242' || fail "saved card number missing in keyring"
keyring_has card 'brand=Visa' || fail "card brand not detected/saved"
keyring_has card 'expiry=12/29' || fail "card expiry missing"
keyring_has card 'cardholder=Alice Example' || fail "card cardholder missing"
wait_toast_gone
shot "08_cards_masked"
if command -v tesseract >/dev/null 2>&1; then
  OCR="$(tesseract "$ROOT/shots/08_cards_masked.png" stdout 2>/dev/null | tr '\n' ' ')"
  echo "$OCR" | grep -q '4242' || fail "masked card last four missing in Settings: $OCR"
  if echo "$OCR" | grep -q '4242 4242 4242 4242' || echo "$OCR" | grep -q '4242424242424242'; then
    fail "full card number shown in Settings list"
  fi
fi
click 912 692 0.5
wait_gone '^Settings$' || fail "Settings dialog did not close"

# ── address suggestion bar: click-only fill ────────────────────────────────
click 390 170 0.6
shot "09_address_bar"
if [ "$(window_title)" != "Autofill Test Page" ]; then
  fail "address form changed before clicking the suggestion (title: $(window_title))"
fi
click 731 67 0.6
wait_main_title "Autofill Address: Alice Example|alice.new@example.com|+49 30 123456|Musterstrasse 12|Berlin|10115|Germany" \
  || fail "address form was not filled correctly"
shot "10_address_filled"

# ── card suggestion bar: click-only fill ───────────────────────────────────
BEFORE_CARD="$(window_title)"
click 780 170 0.6
shot "11_card_bar"
if [ "$(window_title)" != "$BEFORE_CARD" ]; then
  fail "card form changed before clicking the suggestion"
fi
click 747 67 0.6
wait_main_title "Autofill Card: Alice Example|Visa|4242424242424242|12/29" \
  || fail "card form was not filled correctly"
shot "12_card_filled"

# ── delete the card and the address ────────────────────────────────────────
"$XDO" windowfocus --sync "$WID" || true
"$XDO" key ctrl+comma
wait_win '^Settings$' >/dev/null || fail "Settings dialog did not reopen"
sleep 0.4
"$XDO" type --delay 30 'autofill'
sleep 0.6
click 420 100 0.7
shot "13_settings_before_delete"
click 901 516 0.5
confirm_delete '^Delete Payment Card$' "14_delete_card_confirm"
if command -v secret-tool >/dev/null 2>&1; then
  if keyring_item card | grep -q 'number='; then fail "deleted card still in keyring"; fi
fi
wait_toast_gone
click 901 322 0.5
confirm_delete '^Delete Address$' "15_delete_address_confirm"
if command -v secret-tool >/dev/null 2>&1; then
  if keyring_item address | grep -q 'name='; then fail "deleted address still in keyring"; fi
fi
wait_toast_gone
shot "16_after_delete"

# Never log the full card number.
if grep -Fq '4242424242424242' "$ROOT/app.log"; then
  fail "plaintext card number found in app.log"
fi

echo "ui_autofill: all passed"
