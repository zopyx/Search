#!/bin/bash
# Xvfb UI test for popups and sign-in windows (display :250).
#
# Issue #11: Claude's "Continue with Google/Apple" buttons open a sign-in
# window with window.open from the click handler. The popup blocker used to
# stop every window that was not a clicked link — including that sign-in
# window — and a popup that got through was built as a plain web view, which
# crashes WebKitGTK 2.54.5 (assertion on an empty WindowFeatures) and loses
# window.opener. This test drives the real app with a local page:
#   - a window asked for by a script without a click or key stays shut;
#   - a window opened from a click opens at once, with window.opener, as a
#     tab, and no popup is blocked (the click-gesture path).
#
#   make -C linux && ./tests/ui_popups_xvfb.sh
set -euo pipefail
export SEARCH_LANG=en

LINUX_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
XDO="/tmp/xdo/usr/bin/xdotool"
if [ ! -x "$XDO" ]; then
  XDO="$(command -v xdotool || true)"
fi
if [ -z "$XDO" ] || [ ! -x "$XDO" ]; then
  echo "xdotool not found (expected /tmp/xdo/usr/bin/xdotool)" >&2
  exit 1
fi

if [ -z "${SEARCH_POPUP_UI_ROOT:-}" ]; then
  SEARCH_POPUP_UI_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/search-popup-ui-XXXXXX")"
fi
export SEARCH_POPUP_UI_ROOT
ROOT="$SEARCH_POPUP_UI_ROOT"
mkdir -p "$ROOT/home" "$ROOT/run" "$ROOT/shots" "$ROOT/config/search-linux"
printf '[general]\nwelcomed=true\n' >"$ROOT/config/search-linux/settings.ini"
chmod 700 "$ROOT/run"
export HOME="$ROOT/home" XDG_RUNTIME_DIR="$ROOT/run"
export XDG_DATA_HOME="$HOME/.local/share"
export XDG_CONFIG_HOME="$ROOT/config"
export XDG_CACHE_HOME="$HOME/.cache"

cat >"$ROOT/popup.html" <<'EOF'
<!doctype html><html><head><meta charset="utf-8"><title>Popup</title></head>
<body style="font:20px sans-serif;padding:20px"><h1>Popup</h1>
<script>document.title = 'PopupTarget opener=' + (window.opener ? 'yes' : 'no');</script>
</body></html>
EOF
cat >"$ROOT/auto.html" <<'EOF'
<!doctype html><html><head><meta charset="utf-8"><title>AutoPopup</title></head>
<body style="font:20px sans-serif;padding:20px"><h1>Auto Popup</h1>
<script>document.title = 'AutoPopup opener=' + (window.opener ? 'yes' : 'no');</script>
</body></html>
EOF
cat >"$ROOT/page.html" <<'EOF'
<!doctype html><html><head><meta charset="utf-8"><title>PopupHostPage</title>
<style>body{font:20px sans-serif;padding:20px}button{display:block;width:320px;height:60px;font-size:18px;margin:14px 0}</style></head>
<body><h1>Popup Host</h1>
<button id="clicked" onclick="window.open('popup.html','_blank','width=420,height=320')">CLICK POPUP</button>
<script>
// A window asked for with no click or key: the popup blocker must hold it.
setTimeout(function(){ window.open('auto.html','_blank'); }, 400);
</script>
</body></html>
EOF

if [ -z "${SEARCH_POPUP_UI_INNER:-}" ]; then
  export DISPLAY="${SEARCH_POPUP_UI_DISPLAY:-:250}"
  if [ ! -x "$LINUX_DIR/search.bin" ]; then
    echo "build first: make -C linux" >&2
    exit 1
  fi
  if [ -e "/tmp/.X11-unix/X${DISPLAY#:}" ]; then
    echo "display $DISPLAY is already in use; set SEARCH_POPUP_UI_DISPLAY" >&2
    exit 2
  fi
  Xvfb "$DISPLAY" -screen 0 1400x900x24 -nolisten tcp >"$ROOT/xvfb.log" 2>&1 &
  XVFB_PID=$!
  for _ in $(seq 1 50); do
    [ -S "/tmp/.X11-unix/X${DISPLAY#:}" ] && break
    sleep 0.1
  done
  set +e
  SEARCH_POPUP_UI_ROOT="$ROOT" SEARCH_POPUP_UI_INNER=1 dbus-run-session -- bash "$0"
  status=$?
  set -e
  kill "$XVFB_PID" 2>/dev/null || true
  sleep 0.2
  if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$ROOT/shots" ]; then
    mkdir -p "$EVIDENCE_DIR"
    cp -f "$ROOT"/shots/*.png "$ROOT/app.log" "$EVIDENCE_DIR/" 2>/dev/null || true
  fi
  if [ -n "${SEARCH_POPUP_UI_KEEP:-}" ]; then
    echo "kept: $ROOT"
  else
    rm -rf "$ROOT"
  fi
  exit "$status"
fi

# ── inside the isolated session bus ────────────────────────────────────────
export DISPLAY="${SEARCH_POPUP_UI_DISPLAY:-:250}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export NO_AT_BRIDGE=1
export WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
unset XDG_CURRENT_DESKTOP KDE_FULL_SESSION WAYLAND_DISPLAY || true
export GDK_BACKEND=x11

fail() { echo "FAIL: $*" >&2; exit 1; }
xdo() { "$XDO" "$@"; }
shot() { import -display "$DISPLAY" -window root "$ROOT/shots/$1.png" 2>/dev/null || true; }
ocr() {
  if command -v tesseract >/dev/null 2>&1; then
    tesseract "$ROOT/shots/$1.png" stdout --psm 11 2>/dev/null | tr '\n' ' '
  fi
}
wait_win() {
  local name="$1"
  for _ in $(seq 1 150); do
    local id
    id="$(xdo search --onlyvisible --name "$name" 2>/dev/null | head -1 || true)"
    if [ -n "$id" ]; then echo "$id"; return 0; fi
    sleep 0.1
  done
  return 1
}
wait_title() {
  local win="$1" want="$2"
  for _ in $(seq 1 100); do
    local got
    got="$(xdo getwindowname "$win" 2>/dev/null || true)"
    if [ "$got" = "$want" ]; then return 0; fi
    sleep 0.1
  done
  return 1
}
app_title() { xdo getwindowname "$MAIN_WIN" 2>/dev/null || true; }

APP_PID=""
cleanup() {
  if [ -n "$APP_PID" ]; then kill -9 "$APP_PID" 2>/dev/null || true; fi
}
trap cleanup EXIT

cd "$LINUX_DIR"
./search "file://$ROOT/page.html" >"$ROOT/app.log" 2>&1 &
APP_PID=$!

MAIN_WIN="$(wait_win 'PopupHostPage')" || { tail -30 "$ROOT/app.log" >&2 || true; fail "main window did not appear"; }
xdo windowfocus --sync "$MAIN_WIN" 2>/dev/null || true
sleep 1.5

# 1. A window asked for with no click or key stays shut: the page is still
#    on the host tab (WebKit or the blocker refuses it).
shot 01_script_blocked
title="$(app_title)"
case "$title" in
  PopupHostPage*) ;;
  *) fail "script popup opened without a gesture: title=$title" ;;
esac

# 2. Open a window from a click. The click is a real user gesture, so it
#    opens at once, keeps window.opener, and no popup bar appears. Claude's
#    Google/Apple sign-in uses exactly this.
xdo windowfocus --sync "$MAIN_WIN" 2>/dev/null || true
xdo mousemove 368 206
sleep 0.2
xdo click 1
wait_title "$MAIN_WIN" 'PopupTarget opener=yes' || fail "click-opened window missing (blocked or crash?): title=$(app_title)"
sleep 0.5
shot 03_click_popup
CLICK_OCR="$(ocr 03_click_popup)"
if [ -n "$CLICK_OCR" ]; then
  if echo "$CLICK_OCR" | grep -qi "Popup blocked"; then
    fail "click-opened window reported as blocked: $CLICK_OCR"
  fi
fi
if ! kill -0 "$APP_PID" 2>/dev/null; then
  fail "app crashed after opening a popup"
fi
echo "PASS: click-opened popup allowed with opener; script popup without gesture stayed shut"
