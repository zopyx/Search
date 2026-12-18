#!/bin/bash
# Xvfb UI test for HTTP authentication, proxy authentication, remembered
# sign-ins (libsecret), the friendly network error page / DNS retry and
# captive portal detection. Runs on display :55 with an isolated keyring and
# local test servers; no external network is used.
#
#   make -C linux && ./tests/ui_http_auth_xvfb.sh
#
# Needs Xvfb, /tmp/xdo/usr/bin/xdotool (or XDO=...), gnome-keyring-daemon,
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

if [ -z "${SEARCH_HTTP_UI_ROOT:-}" ]; then
  SEARCH_HTTP_UI_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/search-httpauth-ui-XXXXXX")"
fi
export SEARCH_HTTP_UI_ROOT
ROOT="$SEARCH_HTTP_UI_ROOT"
mkdir -p "$ROOT/home" "$ROOT/run" "$ROOT/shots" "$ROOT/config/search-linux"
chmod 700 "$ROOT/run"
export ROOT HOME="$ROOT/home" XDG_RUNTIME_DIR="$ROOT/run"
export XDG_DATA_HOME="$HOME/.local/share"
export XDG_CONFIG_HOME="$ROOT/config"
export XDG_CACHE_HOME="$HOME/.cache"

cat >"$ROOT/config/search-linux/settings.ini" <<'EOF'
[general]
theme=light
sidebar=true
restore-session=false
block-ads=false
EOF

if [ -z "${SEARCH_HTTP_UI_INNER:-}" ]; then
  export DISPLAY="${SEARCH_HTTP_UI_DISPLAY:-:55}"
  if [ ! -x "$LINUX_DIR/search.bin" ]; then
    echo "build first: make -C linux" >&2
    exit 1
  fi
  if [ -e "/tmp/.X11-unix/X${DISPLAY#:}" ]; then
    echo "display $DISPLAY is already in use; set SEARCH_HTTP_UI_DISPLAY" >&2
    exit 2
  fi
  Xvfb "$DISPLAY" -screen 0 1400x900x24 -nolisten tcp >"$ROOT/xvfb.log" 2>&1 &
  XVFB_PID=$!
  for _ in $(seq 1 50); do
    [ -S "/tmp/.X11-unix/X${DISPLAY#:}" ] && break
    sleep 0.1
  done
  set +e
  SEARCH_HTTP_UI_INNER=1 dbus-run-session -- bash "$0"
  status=$?
  set -e
  kill "$XVFB_PID" 2>/dev/null || true
  wait "$XVFB_PID" 2>/dev/null || true
  if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$ROOT/shots" ]; then
    mkdir -p "$EVIDENCE_DIR"
    cp -f "$ROOT"/shots/*.png "$ROOT/app.log" "$ROOT"/*.log "$EVIDENCE_DIR/" 2>/dev/null || true
  fi
  if [ -n "${SEARCH_HTTP_UI_KEEP:-}" ]; then
    echo "kept: $ROOT"
  else
    rm -rf "$ROOT"
  fi
  exit "$status"
fi

# ── inside the isolated session bus ────────────────────────────────────────
export DISPLAY="${SEARCH_HTTP_UI_DISPLAY:-:55}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export NO_AT_BRIDGE=1
export WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
unset XDG_CURRENT_DESKTOP KDE_FULL_SESSION WAYLAND_DISPLAY || true
export GDK_BACKEND=x11

XDO_TIMEOUT=120
fail() { echo "FAIL: $*" >&2; exit 1; }
click() { "$XDO" mousemove "$1" "$2" click 1; sleep "${3:-0.3}"; }
shot() { import -display "$DISPLAY" -window root "$ROOT/shots/$1.png" 2>/dev/null || true; }
ocr() {
  if command -v tesseract >/dev/null 2>&1; then
    if command -v convert >/dev/null 2>&1; then
      convert "$ROOT/shots/$1.png" -resize 200% "$ROOT/ocr-tmp.png" 2>/dev/null || true
      tesseract "$ROOT/ocr-tmp.png" stdout 2>/dev/null | tr '\n' ' '
    else
      tesseract "$ROOT/shots/$1.png" stdout 2>/dev/null | tr '\n' ' '
    fi
  fi
}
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
wait_log() {
  local pattern="$1"
  for _ in $(seq 1 150); do
    if grep -Fq "$pattern" "$ROOT/app.log" 2>/dev/null; then return 0; fi
    sleep 0.1
  done
  return 1
}
handle_keyring_prompt() {
  for _ in $(seq 1 30); do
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
wait_title() {
  local want="$1"
  for _ in $(seq 1 200); do
    handle_keyring_prompt || true
    local id name
    id="$("$XDO" search --onlyvisible --name "$want" 2>/dev/null | head -1 || true)"
    if [ -n "$id" ]; then echo "$id"; return 0; fi
    sleep 0.1
  done
  return 1
}
submit_dialog() {
  # focus the dialog and press the mnemonic button from the keyboard
  local id="$1" mnemonic="$2"
  "$XDO" windowfocus --sync "$id" 2>/dev/null || true
  sleep 0.15
  "$XDO" key "$mnemonic"
}

APP_PID=""
SERVER_PIDS=()
cleanup() {
  if [ -n "$APP_PID" ]; then kill "$APP_PID" 2>/dev/null || true; fi
  for pid in "${SERVER_PIDS[@]}"; do kill "$pid" 2>/dev/null || true; done
}
trap cleanup EXIT

start_server() {
  local mode="$1"
  python3 "$HERE/http_auth_test_server.py" --mode "$mode" --port 0 \
    --port-file "$ROOT/$mode.port" --log "$ROOT/$mode.log" \
    >"$ROOT/$mode.out" 2>&1 &
  SERVER_PIDS+=("$!")
}
for mode in basic proxy portal; do start_server "$mode"; done
for mode in basic proxy portal; do
  for _ in $(seq 1 100); do
    [ -s "$ROOT/$mode.port" ] && break
    sleep 0.1
  done
  [ -s "$ROOT/$mode.port" ] || fail "$mode test server did not start"
done
BASIC_PORT="$(cat "$ROOT/basic.port")"
PROXY_PORT="$(cat "$ROOT/proxy.port")"
PORTAL_PORT="$(cat "$ROOT/portal.port")"
CLOSED_PORT="$(python3 -c 'import socket;s=socket.socket();s.bind(("127.0.0.1",0));print(s.getsockname()[1]);s.close()')"

eval "$(printf "" | gnome-keyring-daemon --unlock --components=secrets --daemonize 2>/dev/null || true)"
sleep 1

export SEARCH_CAPTIVE_PROBE_URL="http://127.0.0.1:$PORTAL_PORT/hotspot-detect.html"
export SEARCH_DNS_RETRY_MS="150,150,150"

cd "$LINUX_DIR"
start_app() {
  local url="$1"
  ./search "$url" >>"$ROOT/app.log" 2>&1 &
  APP_PID=$!
}
stop_app() {
  if [ -n "$APP_PID" ]; then
    kill "$APP_PID" 2>/dev/null || true
    wait "$APP_PID" 2>/dev/null || true
    APP_PID=""
  fi
  sleep 0.4
}

# ── HTTP Basic: cancel, wrong password retry, correct sign-in + Remember ────
start_app "http://127.0.0.1:$BASIC_PORT/"
DLG="$(wait_win '^Sign In$')" || fail "HTTP auth dialog did not open"
sleep 0.3
shot "01_auth_dialog"
T="$(ocr 01_auth_dialog)"
if [ -n "$T" ]; then
  echo "$T" | grep -q "Sign In" || fail "auth dialog title missing: $T"
  echo "$T" | grep -q "Remember this sign-in" || fail "remember checkbox missing: $T"
fi
grep -Fq "realm=Search Test" "$ROOT/app.log" || fail "realm not passed to auth dialog"

# Cancel with Escape: the server's 401 document is shown.
"$XDO" windowfocus --sync "$DLG" 2>/dev/null || true
"$XDO" key Escape
wait_gone '^Sign In$' || fail "auth dialog did not close on Escape"
wait_title '^Auth Denied$' >/dev/null || fail "401 page after cancel did not load"
shot "02_auth_cancelled"

# Reload triggers the challenge again; enter a wrong password first.
MAIN_WIN="$("$XDO" search --onlyvisible --name '^Auth Denied$' | head -1)"
"$XDO" windowfocus --sync "$MAIN_WIN" 2>/dev/null || true
"$XDO" key ctrl+r
DLG="$(wait_win '^Sign In$')" || fail "auth dialog did not reopen on reload"
"$XDO" windowfocus --sync "$DLG" 2>/dev/null || true
sleep 0.2
"$XDO" type --delay 15 'alice'
"$XDO" key Tab
"$XDO" type --delay 15 'wrongpass'
"$XDO" key Return
wait_log "retry=1" || fail "no retry challenge after wrong password"
sleep 0.4
DLG="$(wait_win '^Sign In$')" || fail "retry auth dialog did not open"
shot "03_auth_retry"
T="$(ocr 03_auth_retry)"
if [ -n "$T" ]; then
  echo "$T" | grep -qi "wasn't accepted" || fail "retry warning missing: $T"
fi

# Correct password, check Remember, submit with the Sign In mnemonic.
"$XDO" windowfocus --sync "$DLG" 2>/dev/null || true
sleep 0.2
"$XDO" key ctrl+a
"$XDO" type --delay 15 'alice'
"$XDO" key Tab
"$XDO" key ctrl+a
"$XDO" type --delay 15 'S3cret!Test'
"$XDO" key Tab
"$XDO" key space
shot "04_auth_remember_checked"
submit_dialog "$DLG" alt+s
wait_title '^Auth OK$' >/dev/null || fail "auth did not succeed"
wait_gone '^Sign In$' || fail "auth dialog did not close after sign in"
shot "05_auth_ok"
if command -v secret-tool >/dev/null 2>&1; then
  PASS="$(secret-tool lookup origin "http://127.0.0.1:$BASIC_PORT" realm "Search Test" username "alice" 2>/dev/null || true)"
  [ "$PASS" = "S3cret!Test" ] || fail "remembered HTTP sign-in not in keyring (got '$PASS')"
fi

# Restart with the same profile/keyring: the stored sign-in answers silently.
stop_app
start_app "http://127.0.0.1:$BASIC_PORT/"
wait_title '^Auth OK$' >/dev/null || fail "remembered sign-in did not answer after restart"
if "$XDO" search --onlyvisible --name '^Sign In$' >/dev/null 2>&1; then
  fail "auth dialog appeared although sign-in was remembered"
fi
shot "06_auth_restart_silent"
stop_app

# ── proxy authentication: 407 Proxy-Authenticate ────────────────────────────
cat >"$ROOT/config/search-linux/settings.ini" <<EOF
[general]
theme=light
sidebar=true
restore-session=false
block-ads=false
proxy=http://127.0.0.1:$PROXY_PORT
EOF
start_app "http://proxied.test/"
DLG="$(wait_win '^Proxy Sign-In$')" || fail "proxy auth dialog did not open"
sleep 0.3
shot "07_proxy_dialog"
T="$(ocr 07_proxy_dialog)"
if [ -n "$T" ]; then
  echo "$T" | grep -qi "proxy" || fail "proxy dialog text missing: $T"
fi
grep -Fq "realm=Search Proxy" "$ROOT/app.log" || fail "proxy realm not passed to dialog"
"$XDO" windowfocus --sync "$DLG" 2>/dev/null || true
sleep 0.2
"$XDO" type --delay 15 'bob'
"$XDO" key Tab
"$XDO" type --delay 15 'ProxyPass1'
"$XDO" key Tab
"$XDO" key space
submit_dialog "$DLG" alt+s
wait_title '^Proxy OK$' >/dev/null || fail "proxy auth did not succeed"
wait_gone '^Proxy Sign-In$' || fail "proxy dialog did not close"
shot "08_proxy_ok"
if command -v secret-tool >/dev/null 2>&1; then
  PPASS="$(secret-tool lookup origin "proxy://127.0.0.1:$PROXY_PORT" realm "Search Proxy" username "bob" 2>/dev/null || true)"
  [ "$PPASS" = "ProxyPass1" ] || fail "remembered proxy sign-in not in keyring (got '$PPASS')"
fi
stop_app
cat >"$ROOT/config/search-linux/settings.ini" <<'EOF'
[general]
theme=light
sidebar=true
restore-session=false
block-ads=false
EOF

# ── captive portal: connection failure + probe redirect ─────────────────────
start_app "http://127.0.0.1:$CLOSED_PORT/"
wait_log "portal=1" || fail "captive portal was not detected"
sleep 0.4
shot "09_captive_portal"
T="$(ocr 09_captive_portal)"
if [ -n "$T" ]; then
  echo "$T" | grep -Eqi "Wi.?Fi|sign.?in required" || fail "captive portal banner missing: $T"
  echo "$T" | grep -Eqi "Open.*Page|Login" || fail "portal login button missing: $T"
fi
# Open Login Page button in the top bar; the new tab lands on the portal page.
# (Coordinates are relative to the 1200x800 window at the top-left of Xvfb.)
click 709 70 0.6
wait_title '^Captive Portal Login$' >/dev/null || fail "portal login page did not open"
shot "10_captive_portal_login"
stop_app

# ── DNS failure: friendly page, automatic retries, Retry button ─────────────
export SEARCH_DISABLE_CAPTIVE_PORTAL=1
start_app "http://no-such-host.invalid/"
wait_log "load failed kind=dns" || fail "DNS failure was not classified"
for _ in $(seq 1 80); do
  COUNT="$(grep -c "load failed kind=dns" "$ROOT/app.log" || true)"
  [ "$COUNT" -ge 4 ] && break
  sleep 0.1
done
COUNT="$(grep -c "load failed kind=dns" "$ROOT/app.log" || true)"
[ "$COUNT" -ge 4 ] || fail "DNS retries did not run (saw $COUNT failures)"
sleep 0.4
shot "11_dns_error"
T="$(ocr 11_dns_error)"
if [ -n "$T" ]; then
  echo "$T" | grep -qi "Site not found" || fail "DNS error page heading missing: $T"
  echo "$T" | grep -Eqi "Try Again|Retry" || fail "DNS error page Retry missing: $T"
fi
# Native Retry button in the error bar starts another load.
click 744 70 0.6
sleep 0.4
COUNT2="$(grep -c "load failed kind=dns" "$ROOT/app.log" || true)"
[ "$COUNT2" -gt "$COUNT" ] || fail "Retry button did not reload the DNS page"
shot "12_dns_retry"
stop_app
unset SEARCH_DISABLE_CAPTIVE_PORTAL

# Passwords and usernames must never be logged.
if grep -Fq 'S3cret!Test' "$ROOT/app.log" || grep -Fq 'ProxyPass1' "$ROOT/app.log" || grep -Fq 'wrongpass' "$ROOT/app.log"; then
  fail "a password was written to app.log"
fi

echo "ui_http_auth: all passed"
