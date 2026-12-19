#!/bin/bash
# Xvfb UI test for persistent TLS client-certificate choices (display :202 by
# default, isolated keyring, local mutual-TLS test servers): picker dialog,
# file chooser error handling, Remember + keyring storage, silent answer after
# restart, enumeration of stored certificates on another site, and the
# unreadable saved-certificate error case. No external network is used.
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

if [ -z "${SEARCH_CERT_UI_ROOT:-}" ]; then
  SEARCH_CERT_UI_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/search-cert-ui-XXXXXX")"
fi
export SEARCH_CERT_UI_ROOT
ROOT="$SEARCH_CERT_UI_ROOT"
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
# Prefer the GTK portal backend under Xvfb: the desktop's KDE portal cannot
# create file-dialog workers in this isolated session.
mkdir -p "$ROOT/config/xdg-desktop-portal"
cat >"$ROOT/config/xdg-desktop-portal/portals.conf" <<'EOF'
[preferred]
default=gtk
org.freedesktop.impl.portal.Secret=gnome-keyring;
EOF

# Throw-away CA, server certificate (localhost / 127.0.0.1) and client
# certificate bundle (certificate + key in one PEM file).
openssl req -x509 -newkey rsa:2048 -nodes -keyout "$ROOT/ca.key" -out "$ROOT/ca.pem" \
  -days 2 -subj "/CN=Search Test CA" >/dev/null 2>&1
openssl req -newkey rsa:2048 -nodes -keyout "$ROOT/server.key" -out "$ROOT/server.csr" \
  -subj "/CN=localhost" >/dev/null 2>&1
cat >"$ROOT/server.ext" <<'EOF'
subjectAltName=DNS:localhost,IP:127.0.0.1
extendedKeyUsage=serverAuth
EOF
openssl x509 -req -in "$ROOT/server.csr" -CA "$ROOT/ca.pem" -CAkey "$ROOT/ca.key" \
  -CAcreateserial -out "$ROOT/server.pem" -days 2 -extfile "$ROOT/server.ext" >/dev/null 2>&1
openssl req -newkey rsa:2048 -nodes -keyout "$ROOT/client.key" -out "$ROOT/client.csr" \
  -subj "/CN=Search Client" >/dev/null 2>&1
cat >"$ROOT/client.ext" <<'EOF'
extendedKeyUsage=clientAuth
EOF
openssl x509 -req -in "$ROOT/client.csr" -CA "$ROOT/ca.pem" -CAkey "$ROOT/ca.key" \
  -CAcreateserial -out "$ROOT/client.crt" -days 2 -extfile "$ROOT/client.ext" >/dev/null 2>&1
cat "$ROOT/client.crt" "$ROOT/client.key" >"$ROOT/work-cert.pem"
printf 'this is not a certificate\n' >"$ROOT/not-a-cert.pem"

if [ -z "${SEARCH_CERT_UI_INNER:-}" ]; then
  export DISPLAY="${SEARCH_CERT_UI_DISPLAY:-:202}"
  if [ ! -x "$LINUX_DIR/search.bin" ]; then
    echo "build first: make -C linux" >&2
    exit 1
  fi
  if [ -e "/tmp/.X11-unix/X${DISPLAY#:}" ]; then
    echo "display $DISPLAY is already in use; set SEARCH_CERT_UI_DISPLAY" >&2
    exit 2
  fi
  Xvfb "$DISPLAY" -screen 0 1400x900x24 -nolisten tcp >"$ROOT/xvfb.log" 2>&1 &
  XVFB_PID=$!
  for _ in $(seq 1 50); do
    [ -S "/tmp/.X11-unix/X${DISPLAY#:}" ] && break
    sleep 0.1
  done
  set +e
  SEARCH_CERT_UI_INNER=1 dbus-run-session -- bash "$0"
  status=$?
  set -e
  kill "$XVFB_PID" 2>/dev/null || true
  wait "$XVFB_PID" 2>/dev/null || true
  if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$ROOT/shots" ]; then
    mkdir -p "$EVIDENCE_DIR"
    cp -f "$ROOT"/shots/*.png "$ROOT/app.log" "$ROOT"/*.log "$EVIDENCE_DIR/" 2>/dev/null || true
  fi
  if [ -n "${SEARCH_CERT_UI_KEEP:-}" ]; then
    echo "kept: $ROOT"
  else
    rm -rf "$ROOT"
  fi
  exit "$status"
fi

# ── inside the isolated session bus ────────────────────────────────────────
export DISPLAY="${SEARCH_CERT_UI_DISPLAY:-:202}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export NO_AT_BRIDGE=1
export WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
unset KDE_FULL_SESSION WAYLAND_DISPLAY || true
export XDG_CURRENT_DESKTOP=GNOME
export GDK_BACKEND=x11
# Use GTK's own file chooser so Ctrl+L + clipboard drives it deterministically
# under Xvfb instead of a desktop portal dialog.
export GTK_USE_PORTAL=0

XDO_TIMEOUT=150
fail() { echo "FAIL: $*" >&2; exit 1; }
click() { "$XDO" mousemove "$1" "$2" click 1; sleep "${3:-0.3}"; }
shot() { import -display "$DISPLAY" -window root "$ROOT/shots/$1.png" 2>/dev/null || true; }
ocr() {
  if command -v tesseract >/dev/null 2>&1; then
    if command -v convert >/dev/null 2>&1; then
      convert "$ROOT/shots/$1.png" -resize 200% "$ROOT/ocr-tmp.png" 2>/dev/null || true
      tesseract "$ROOT/ocr-tmp.png" stdout --psm 11 2>/dev/null | tr '\n' ' '
    else
      tesseract "$ROOT/shots/$1.png" stdout --psm 11 2>/dev/null | tr '\n' ' '
    fi
  fi
}
ocr_crop() { # file x y w h scale
  if command -v tesseract >/dev/null 2>&1 && command -v convert >/dev/null 2>&1; then
    convert "$ROOT/shots/$1.png" -crop "${4}x${5}+${2}+${3}" +repage -resize "${6}%" png:- 2>/dev/null |
      tesseract - stdout --psm 11 2>/dev/null | tr '\n' ' '
  fi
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
wait_win() {
  local name="$1"
  for _ in $(seq 1 "$XDO_TIMEOUT"); do
    handle_keyring_prompt || true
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
wait_title() { wait_win "^${1}\$"; }
wait_log() {
  local pattern="$1"
  for _ in $(seq 1 150); do
    handle_keyring_prompt || true
    if grep -Fq "$pattern" "$ROOT/app.log" 2>/dev/null; then return 0; fi
    sleep 0.1
  done
  return 1
}

APP_PID=""
SERVER_PIDS=()
cleanup() {
  if [ -n "$APP_PID" ]; then kill "$APP_PID" 2>/dev/null || true; fi
  for pid in "${SERVER_PIDS[@]}"; do kill "$pid" 2>/dev/null || true; done
}
trap cleanup EXIT

start_server() {
  local portfile="$1"
  python3 "$HERE/http_client_cert_test_server.py" \
    --cert "$ROOT/server.pem" --key "$ROOT/server.key" --ca "$ROOT/ca.pem" \
    --port 0 --port-file "$portfile" --log "$ROOT/server.log" \
    >"$ROOT/server.out" 2>&1 &
  SERVER_PIDS+=("$!")
}
start_server "$ROOT/a.port"
start_server "$ROOT/b.port"
for portfile in "$ROOT/a.port" "$ROOT/b.port"; do
  for _ in $(seq 1 100); do
    [ -s "$portfile" ] && break
    sleep 0.1
  done
  [ -s "$portfile" ] || fail "mTLS test server did not start"
done
PORT_A="$(cat "$ROOT/a.port")"
PORT_B="$(cat "$ROOT/b.port")"

eval "$(printf "" | gnome-keyring-daemon --unlock --components=secrets --daemonize 2>/dev/null || true)"
sleep 1

cd "$LINUX_DIR"
start_app() {
  local url="$1"
  SEARCH_TESTING=1 SEARCH_TEST_TLS_CERT="$ROOT/server.pem" ./search "$url" >>"$ROOT/app.log" 2>&1 &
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
choose_file() {
  local path="$1"
  local fw
  fw="$(wait_win '^Choose Client Certificate File$')" || fail "certificate file chooser did not open"
  "$XDO" windowfocus --sync "$fw" 2>/dev/null || true
  sleep 0.3
  printf '%s' "$path" | xclip -selection clipboard
  sleep 0.2
  "$XDO" key ctrl+l
  sleep 0.6
  "$XDO" key ctrl+a
  sleep 0.2
  "$XDO" key ctrl+v
  sleep 0.3
  "$XDO" key Return
  sleep 0.5
}

# ── first challenge: picker, invalid file error, choose + Remember ─────────
start_app "https://localhost:$PORT_A/"
DLG="$(wait_win '^Choose Client Certificate$')" || fail "certificate picker did not open"
sleep 0.4
shot "01_cert_dialog"
T="$(ocr_crop 01_cert_dialog 0 0 520 360 200)"
if [ -n "$T" ]; then
  echo "$T" | grep -qi "Choose Client Certificate" || fail "picker title missing: $T"
  echo "$T" | grep -qi "Remember this certificate" || fail "remember checkbox missing: $T"
fi

# An unreadable/invalid file keeps the dialog open and reports the error.
"$XDO" windowfocus --sync "$DLG" 2>/dev/null || true
sleep 0.2
"$XDO" key alt+f
choose_file "$ROOT/not-a-cert.pem"
wait_gone '^Choose Client Certificate File$' || fail "file chooser did not close"
wait_log "could not read client certificate" || fail "invalid certificate file was not rejected"
if ! "$XDO" search --onlyvisible --name '^Choose Client Certificate$' >/dev/null 2>&1; then
  fail "certificate picker closed after an invalid file"
fi
sleep 0.3
shot "02_cert_invalid_file"

# Choose the real certificate bundle and keep Remember checked.
"$XDO" windowfocus --sync "$DLG" 2>/dev/null || true
sleep 0.2
"$XDO" key alt+f
choose_file "$ROOT/work-cert.pem"
wait_log "client certificate chosen host=localhost port=$PORT_A remember=1 saved=1" \
  || fail "client certificate was not answered and remembered"
wait_title 'Client Cert OK' >/dev/null || fail "mTLS page did not load"
wait_gone '^Choose Client Certificate$' || fail "certificate picker did not close"
shot "03_cert_ok"
grep -Fq "peer=commonName=Search Client" "$ROOT/server.log" \
  || fail "server did not receive the client certificate"
if command -v secret-tool >/dev/null 2>&1; then
  PAYLOAD="$(secret-tool lookup site "https://localhost:$PORT_A" 2>/dev/null || true)"
  [ -n "$PAYLOAD" ] || fail "certificate choice was not stored in the keyring"
  DECODED="$(printf '%s' "$PAYLOAD" | base64 -d 2>/dev/null || true)"
  case "$DECODED" in
    "$ROOT/work-cert.pem"$'\n'*) ;;
    *) fail "keyring payload does not reference the chosen certificate: '$DECODED'" ;;
  esac
fi
stop_app

# ── restart: the stored choice answers silently ────────────────────────────
start_app "https://localhost:$PORT_A/"
wait_title 'Client Cert OK' >/dev/null || fail "stored certificate did not answer after restart"
if "$XDO" search --onlyvisible --name '^Choose Client Certificate$' >/dev/null 2>&1; then
  fail "certificate picker appeared although a certificate was remembered"
fi
wait_log "client certificate stored host=localhost port=$PORT_A" \
  || fail "stored certificate answer was not logged"
shot "04_cert_restart_silent"
stop_app

# ── another site: the picker enumerates the stored certificate ─────────────
start_app "https://localhost:$PORT_B/"
DLG2="$(wait_win '^Choose Client Certificate$')" \
  || fail "certificate picker did not open for the second site"
wait_log "client certificate requested host=localhost port=$PORT_B retry=0 entries=1" \
  || fail "picker did not enumerate the stored certificate"
sleep 0.4
shot "05_cert_enumerated"
T="$(ocr_crop 05_cert_enumerated 0 0 520 360 200)"
if [ -n "$T" ]; then
  echo "$T" | grep -qi "work-cert" || fail "stored certificate label missing from picker: $T"
fi
"$XDO" windowfocus --sync "$DLG2" 2>/dev/null || true
sleep 0.2
"$XDO" key Down
sleep 0.2
"$XDO" key alt+u
wait_log "client certificate chosen host=localhost port=$PORT_B remember=1 saved=1" \
  || fail "enumerated certificate could not be used"
wait_title 'Client Cert OK' >/dev/null || fail "mTLS page did not load on the second site"
wait_gone '^Choose Client Certificate$' || fail "certificate picker did not close for the second site"
shot "06_cert_second_site_ok"
stop_app

# ── unreadable saved certificate: error shown, picker stays usable ─────────
rm -f "$ROOT/work-cert.pem"
start_app "https://localhost:$PORT_A/"
DLG3="$(wait_win '^Choose Client Certificate$')" \
  || fail "certificate picker did not open after the saved file vanished"
wait_log "saved client certificate for https://localhost:$PORT_A could not be read" \
  || fail "unreadable saved certificate was not reported"
sleep 0.4
shot "07_cert_saved_missing"
T="$(ocr_crop 07_cert_saved_missing 0 0 520 400 200)"
if [ -n "$T" ]; then
  echo "$T" | grep -Eqi "could not be read|another" \
    || fail "unreadable saved certificate error missing from picker: $T"
fi
"$XDO" windowfocus --sync "$DLG3" 2>/dev/null || true
sleep 0.2
"$XDO" key Escape
wait_gone '^Choose Client Certificate$' || fail "certificate picker did not close on Escape"
wait_log "client certificate cancelled host=localhost port=$PORT_A" \
  || fail "certificate cancel was not logged"
stop_app

echo "ui_http_client_cert: all passed"
