#!/bin/bash
# Xvfb UI test for mailto: link handling and the webmail handler
# (Settings › Integration). Runs on a private X display (:206 by default,
# overridable with SEARCH_MAILTO_UI_DISPLAY).
#
# Checks:
#  - Settings › Integration shows "Handle mailto: links" and "Webmail URL",
#    the validation label and the status box;
#  - switching mailto handling on adds x-scheme-handler/mailto to the
#    installed .desktop entry and registers it with xdg-mime default;
#  - a mailto: URI handed to Search opens the configured webmail compose URL
#    as a tab and the local test server sees the percent-encoded fields;
#  - clicking a mailto: link in a page does the same;
#  - switching the handler off removes the MIME type and our xdg-mime default;
#  - with an empty webmail URL and with an invalid (javascript:) template,
#    mailto links fall back to xdg-email (a fake xdg-email in PATH records the
#    validated URI) and never become a page URL;
#  - the Settings page shows the validation error for an invalid template.
#
#   make -C linux && ./tests/ui_mailto_xvfb.sh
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

if [ -z "${SEARCH_MAILTO_UI_ROOT:-}" ]; then
  SEARCH_MAILTO_UI_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/search-mailto-ui-XXXXXX")"
fi
export SEARCH_MAILTO_UI_ROOT
ROOT="$SEARCH_MAILTO_UI_ROOT"
mkdir -p "$ROOT/home" "$ROOT/run" "$ROOT/shots" "$ROOT/config/search-linux" "$ROOT/data" "$ROOT/cache" "$ROOT/bin"
chmod 700 "$ROOT/run"
# A fake xdg-email in PATH records the validated URI when Search falls back
# to the desktop mail app (no webmail URL or an invalid template).
cat >"$ROOT/bin/xdg-email" <<EOF
#!/bin/sh
printf '%s\n' "\$@" >> "$ROOT/xdg-email.log"
EOF
chmod 755 "$ROOT/bin/xdg-email"
export ROOT HOME="$ROOT/home" XDG_RUNTIME_DIR="$ROOT/run"
export XDG_DATA_HOME="$ROOT/data"
export XDG_CONFIG_HOME="$ROOT/config"
export XDG_CACHE_HOME="$ROOT/cache"
export PATH="$ROOT/bin:$PATH"

if [ -z "${SEARCH_MAILTO_UI_INNER:-}" ]; then
  export DISPLAY="${SEARCH_MAILTO_UI_DISPLAY:-:206}"
  if [ ! -x "$LINUX_DIR/search.bin" ]; then
    echo "build first: make -C linux" >&2
    exit 1
  fi
  if [ -e "/tmp/.X11-unix/X${DISPLAY#:}" ]; then
    echo "display $DISPLAY is already in use; set SEARCH_MAILTO_UI_DISPLAY" >&2
    exit 2
  fi
  Xvfb "$DISPLAY" -screen 0 1400x900x24 -nolisten tcp >"$ROOT/xvfb.log" 2>&1 &
  XVFB_PID=$!
  for _ in $(seq 1 50); do
    [ -S "/tmp/.X11-unix/X${DISPLAY#:}" ] && break
    sleep 0.1
  done
  set +e
  SEARCH_MAILTO_UI_INNER=1 dbus-run-session -- bash "$0"
  status=$?
  set -e
  kill "$XVFB_PID" 2>/dev/null || true
  wait "$XVFB_PID" 2>/dev/null || true
  if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$ROOT/shots" ]; then
    mkdir -p "$EVIDENCE_DIR"
    cp -f "$ROOT"/shots/*.png "$ROOT/app.log" "$ROOT/requests.log" "$ROOT/xdg-email.log" "$EVIDENCE_DIR/" 2>/dev/null || true
  fi
  if [ -n "${SEARCH_MAILTO_UI_KEEP:-}" ]; then
    echo "kept: $ROOT"
  else
    rm -rf "$ROOT"
  fi
  exit "$status"
fi

# ── inside the isolated session bus ────────────────────────────────────────
export DISPLAY="${SEARCH_MAILTO_UI_DISPLAY:-:206}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export NO_AT_BRIDGE=1
export WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
unset XDG_CURRENT_DESKTOP KDE_FULL_SESSION WAYLAND_DISPLAY || true
export GDK_BACKEND=x11

fail() { echo "FAIL: $*" >&2; exit 1; }
Xdo() { "$XDO" "$@"; }
click() { Xdo mousemove "$1" "$2" click 1; sleep "${3:-0.35}"; }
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
    id="$(Xdo search --onlyvisible --name "$name" 2>/dev/null | head -1 || true)"
    if [ -n "$id" ]; then echo "$id"; return 0; fi
    sleep 0.1
  done
  return 1
}
wait_log() {
  local file="$1" needle="$2"
  for _ in $(seq 1 100); do
    if [ -f "$file" ] && grep -qF "$needle" "$file"; then return 0; fi
    sleep 0.1
  done
  return 1
}
APP_PID=""
SERVER_PID=""
cleanup() {
  [ -n "$APP_PID" ] && kill "$APP_PID" 2>/dev/null || true
  [ -n "$APP_PID" ] && wait "$APP_PID" 2>/dev/null || true
  [ -n "$SERVER_PID" ] && kill "$SERVER_PID" 2>/dev/null || true
}
trap cleanup EXIT

cd "$LINUX_DIR"
python3 tests/mailto_test_server.py "$ROOT/port" "$ROOT/requests.log" &
SERVER_PID=$!
for _ in $(seq 1 50); do [ -s "$ROOT/port" ] && break; sleep 0.1; done
[ -s "$ROOT/port" ] || fail "mailto test server did not start"
PORT="$(cat "$ROOT/port")"
WEBMAIL_URL="http://127.0.0.1:$PORT/compose?to={to}&subject={subject}&body={body}"

write_settings() {
  local mailto="$1" webmail="$2"
  printf '[general]\nwelcomed=true\nrestore-session=false\nscripting-enabled=true\nmailto-handler=%s\nwebmail-url=%s\n' \
    "$mailto" "$webmail" >"$ROOT/config/search-linux/settings.ini"
}
start_app() {
  ./search "$@" >"$ROOT/app.log" 2>&1 &
  APP_PID=$!
}
stop_app() {
  if [ -n "$APP_PID" ]; then
    kill "$APP_PID" 2>/dev/null || true
    wait "$APP_PID" 2>/dev/null || true
    APP_PID=""
  fi
  sleep 0.8
}

# ── 1. Settings › Integration: show rows, enable handler ───────────────────
write_settings false "$WEBMAIL_URL"
start_app "http://127.0.0.1:$PORT/page"
MAIN_WIN="$(wait_win '^Mailto Test$')" || fail "main window did not appear"
sleep 1
Xdo key ctrl+comma
wait_win '^Settings$' >/dev/null || fail "Settings dialog did not open"
sleep 0.7
Xdo type --delay 30 "mailto"
sleep 0.6
shot 01_search_mailto
if [ -n "$(text 01_search_mailto)" ]; then
  t="$(text 01_search_mailto)"
  echo "$t" | grep -qi "mailto" || fail "search result for mailto missing"
fi
click 420 100 0.7
shot 02_integration_top
if [ -n "$(text 02_integration_top)" ]; then
  t="$(text 02_integration_top)"
  echo "$t" | grep -qi "Integration" || fail "Integration page did not open"
fi
# The mailto rows are at the bottom of the Integration page.
Xdo mousemove 600 400
Xdo click --repeat 25 --delay 25 5
sleep 0.6
shot 03_integration_bottom
t="$(text 03_integration_bottom)"
if [ -n "$t" ]; then
  echo "$t" | grep -qi "Handle mailto" || fail "Handle mailto row missing: $t"
  echo "$t" | grep -qi "Webmail URL" || fail "Webmail URL row missing: $t"
fi
# The switch sits under the "Handle mailto: links" hint text.
click 280 493 0.8
for _ in $(seq 1 60); do
  grep -q '^mailto-handler=true$' "$ROOT/config/search-linux/settings.ini" && break
  sleep 0.1
done
grep -q '^mailto-handler=true$' "$ROOT/config/search-linux/settings.ini" \
  || fail "mailto handler switch did not persist"
ENTRY="$XDG_DATA_HOME/applications/app.searchbrowser.SearchLinux.desktop"
for _ in $(seq 1 60); do [ -f "$ENTRY" ] && break; sleep 0.1; done
[ -f "$ENTRY" ] || fail "desktop entry was not written"
grep -q '^MimeType=.*x-scheme-handler/mailto;$' "$ENTRY" \
  || fail "desktop entry lacks x-scheme-handler/mailto: $(grep '^MimeType=' "$ENTRY")"
[ "$(xdg-mime query default x-scheme-handler/mailto)" = "app.searchbrowser.SearchLinux.desktop" ] \
  || fail "mailto handler not registered with xdg-mime: $(xdg-mime query default x-scheme-handler/mailto)"
sleep 1.5
shot 04_after_enable
if [ -n "$(text 04_after_enable)" ]; then
  t="$(text 04_after_enable)"
  echo "$t" | grep -qi "mailto" || fail "mailto status not shown: $t"
fi

# Close Settings.
click 910 693 1.0
if Xdo search --onlyvisible --name '^Settings$' >/dev/null 2>&1; then
  fail "Settings dialog did not close"
fi

# ── 2. clicking a mailto: link in a page opens the compose URL ─────────────
Xdo windowfocus --sync "$MAIN_WIN" || true
sleep 0.3
Xdo mousemove 300 110 click 1
wait_log "$ROOT/requests.log" "/compose?to=link%40example.com&subject=From%20Link&body=Click%20Body" \
  || fail "compose request for in-page mailto missing: $(cat "$ROOT/requests.log")"
sleep 0.5
shot 05_page_link_compose
TABS="$(./search-script tabs 2>/dev/null || true)"
echo "$TABS" | grep -q "compose?to=link%40example.com&subject=From%20Link&body=Click%20Body" \
  || fail "in-page compose tab not open: $TABS"

# ── 3. mailto: on the command line opens the compose URL ───────────────────
timeout 6 ./search "mailto:user@example.com?subject=Hello%20World&body=Body%20line" \
  >"$ROOT/cli.log" 2>&1 || true
wait_log "$ROOT/requests.log" "/compose?to=user%40example.com&subject=Hello%20World&body=Body%20line" \
  || fail "compose request for CLI mailto missing: $(cat "$ROOT/requests.log")"
sleep 0.5
shot 06_cli_compose
TABS="$(./search-script tabs 2>/dev/null || true)"
echo "$TABS" | grep -q "compose?to=user%40example.com&subject=Hello%20World&body=Body%20line" \
  || fail "compose tab not open: $TABS"

# ── 4. disabling removes mailto registration and leaves page links to desktop
Xdo windowfocus --sync "$MAIN_WIN" || true
Xdo key ctrl+comma
wait_win '^Settings$' >/dev/null || fail "Settings dialog did not reopen"
sleep 0.7
Xdo type --delay 30 "mailto"
sleep 0.6
click 420 100 0.7
Xdo mousemove 600 400
Xdo click --repeat 25 --delay 25 5
sleep 0.6
click 280 493 0.8
for _ in $(seq 1 60); do
  grep -q '^mailto-handler=false$' "$ROOT/config/search-linux/settings.ini" && break
  sleep 0.1
done
grep -q '^mailto-handler=false$' "$ROOT/config/search-linux/settings.ini" \
  || fail "mailto handler switch did not persist off"
grep -q '^MimeType=.*x-scheme-handler/http;x-scheme-handler/https;text/html;x-scheme-handler/about;x-scheme-handler/unknown;$' "$ENTRY" \
  || fail "desktop entry still carries mailto: $(grep '^MimeType=' "$ENTRY")"
MIME_DEFAULT="$(xdg-mime query default x-scheme-handler/mailto 2>/dev/null || true)"
[ "$MIME_DEFAULT" != "app.searchbrowser.SearchLinux.desktop" ] \
  || fail "mailto default still points at Search after disabling"
shot 07_disabled
click 910 693 1.0
if [ -f "$ROOT/xdg-email.log" ]; then
  fail "xdg-email was called while handler was disabled"
fi

stop_app

# ── 5. empty webmail URL falls back to xdg-email ───────────────────────────
: >"$ROOT/xdg-email.log"
write_settings true ""
start_app "mailto:fallback@example.com?subject=Fallback%20One"
wait_log "$ROOT/xdg-email.log" "mailto:fallback@example.com?subject=Fallback%20One" \
  || fail "xdg-email fallback missing: $(cat "$ROOT/xdg-email.log" 2>/dev/null)"
grep -qF "mailto:fallback@example.com?subject=Fallback%20One" "$ROOT/xdg-email.log" \
  || fail "xdg-email did not receive the mailto URI"
wait_win 'Search|New Tab' >/dev/null || true
stop_app

# ── 6. invalid template is never used as a page URL; falls back to xdg-email
: >"$ROOT/xdg-email.log"
: >"$ROOT/requests.log"
write_settings true "javascript:alert(1)?to={to}"
start_app "mailto:evil@example.com?subject=Bad"
wait_log "$ROOT/xdg-email.log" "mailto:evil@example.com?subject=Bad" \
  || fail "invalid-template fallback to xdg-email missing: $(cat "$ROOT/xdg-email.log" 2>/dev/null)"
sleep 0.8
if grep -q "compose" "$ROOT/requests.log"; then
  fail "invalid template reached the webmail server"
fi
TABS="$(./search-script tabs 2>/dev/null || true)"
if echo "$TABS" | grep -qi "javascript:"; then
  fail "invalid template opened as javascript: tab: $TABS"
fi
MAIN_WIN="$(wait_win 'Search|New Tab' || true)"
[ -n "$MAIN_WIN" ] || fail "window did not appear for invalid template check"
Xdo windowfocus --sync "$MAIN_WIN" || true
Xdo key ctrl+comma
wait_win '^Settings$' >/dev/null || fail "Settings dialog did not open for invalid template"
sleep 0.7
Xdo type --delay 30 "mailto"
sleep 0.6
click 420 100 0.7
Xdo mousemove 600 400
Xdo click --repeat 25 --delay 25 5
sleep 0.6
shot 08_invalid_template
if [ -n "$(text 08_invalid_template)" ]; then
  t="$(text 08_invalid_template)"
  echo "$t" | grep -qi "must start with http" || fail "validation error not shown: $t"
fi
click 910 693 1.0
stop_app

echo "mailto UI: all passed"
