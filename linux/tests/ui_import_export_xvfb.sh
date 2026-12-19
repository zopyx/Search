#!/bin/bash
# Xvfb UI test for the first-run Welcome panel, the unified Import dialog and
# one-time-only Welcome behaviour. Uses display :58 by default and
# /tmp/xdo/usr/bin/xdotool.
#
#   make -C linux && ./tests/ui_import_export_xvfb.sh
# Set EVIDENCE_DIR=... to keep screenshots and the app log.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

LINUX_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
FIXTURES="$LINUX_DIR/tests/fixtures"
DISPLAY_NAME="${UI_DISPLAY:-:58}"
DISPLAY_NAME="${DISPLAY_NAME#:}"
XDO="${XDO:-/tmp/xdo/usr/bin/xdotool}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in Xvfb import tesseract; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    echo "missing required tool: $tool" >&2
    exit 2
  fi
done
if [ ! -x "$XDO" ]; then
  XDO="$(command -v xdotool || true)"
fi
if [ -z "$XDO" ] || [ ! -x "$XDO" ]; then
  echo "xdotool not found (expected /tmp/xdo/usr/bin/xdotool)" >&2
  exit 1
fi
if [ ! -x "$LINUX_DIR/search.bin" ]; then
  echo "build first: make -C linux" >&2
  exit 1
fi

if [ -z "${SEARCH_IMPORT_UI_INNER:-}" ]; then
  ROOT="$(mktemp -d "${TMPDIR:-/tmp}/search-import-ui-XXXXXX")"
  export SEARCH_IMPORT_UI_ROOT="$ROOT"
  mkdir -p "$ROOT/home" "$ROOT/run" "$ROOT/config" "$ROOT/data" "$ROOT/shots"
  chmod 700 "$ROOT/run"
  export HOME="$ROOT/home"
  export XDG_RUNTIME_DIR="$ROOT/run"
  export XDG_CONFIG_HOME="$ROOT/config"
  export XDG_DATA_HOME="$ROOT/data"
  export XDG_CACHE_HOME="$HOME/.cache"
  export DISPLAY=":$DISPLAY_NAME"
  if [ -e "/tmp/.X11-unix/X$DISPLAY_NAME" ]; then
    echo "display :$DISPLAY_NAME is already in use; set UI_DISPLAY" >&2
    exit 2
  fi
  Xvfb "$DISPLAY" -screen 0 1400x900x24 -nolisten tcp >"$ROOT/xvfb.log" 2>&1 &
  XVFB_PID=$!
  for _ in $(seq 1 50); do
    [ -S "/tmp/.X11-unix/X$DISPLAY_NAME" ] && break
    sleep 0.1
  done
  set +e
  SEARCH_IMPORT_UI_INNER=1 UI_DISPLAY=":$DISPLAY_NAME" dbus-run-session -- bash "$0"
  status=$?
  set -e
  kill "$XVFB_PID" 2>/dev/null || true
  wait "$XVFB_PID" 2>/dev/null || true
  if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$ROOT/shots" ]; then
    mkdir -p "$EVIDENCE_DIR"
    cp -f "$ROOT"/shots/*.png "$ROOT/app.log" "$EVIDENCE_DIR/" 2>/dev/null || true
  fi
  if [ -n "${SEARCH_IMPORT_UI_KEEP:-}" ]; then
    echo "kept: $ROOT"
  else
    rm -rf "$ROOT"
  fi
  exit "$status"
fi

ROOT="${SEARCH_IMPORT_UI_ROOT:?}"
export DISPLAY="${UI_DISPLAY:-:$DISPLAY_NAME}"
export NO_AT_BRIDGE=1
export WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
unset XDG_CURRENT_DESKTOP KDE_FULL_SESSION WAYLAND_DISPLAY || true
export GDK_BACKEND=x11

fail() { echo "FAIL: $*" >&2; exit 1; }
shot() { import -display "$DISPLAY" -window root "$ROOT/shots/$1.png" 2>/dev/null || true; }
ocr() {
  convert "$ROOT/shots/$1.png" -resize 200% -colorspace Gray "$ROOT/shots/$1.ocr.png" 2>/dev/null || true
  tesseract "$ROOT/shots/$1.ocr.png" stdout 2>/dev/null | tr '\n' ' '
}
click() { "$XDO" mousemove "$1" "$2" click 1; sleep "${3:-0.35}"; }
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
wait_gone() {
  local name="$1"
  for _ in $(seq 1 60); do
    if ! "$XDO" search --onlyvisible --name "$name" >/dev/null 2>&1; then return 0; fi
    sleep 0.1
  done
  return 1
}
geometry_of() {
  eval "$("$XDO" getwindowgeometry --shell "$1")"
}
expect_ocr() {
  local name="$1"; shift
  local text want ok
  for _ in $(seq 1 10); do
    shot "$name"
    text="$(ocr "$name")"
    ok=1
    for want in "$@"; do
      if ! printf '%s' "$text" | grep -qi -- "$want"; then ok=0; break; fi
    done
    if [ "$ok" = "1" ]; then return 0; fi
    sleep 0.3
  done
  for want in "$@"; do
    printf '%s' "$text" | grep -qi -- "$want" || {
      echo "OCR text: $text" >&2
      fail "expected '$want' in $name"
    }
  done
}

APP_PID=""
cleanup() { if [ -n "$APP_PID" ]; then kill "$APP_PID" 2>/dev/null || true; fi; }
trap cleanup EXIT

start_app() {
  cd "$LINUX_DIR"
  ./search search://about >>"$ROOT/app.log" 2>&1 &
  APP_PID=$!
}
stop_app() {
  if [ -n "$APP_PID" ]; then
    kill "$APP_PID" 2>/dev/null || true
    wait "$APP_PID" 2>/dev/null || true
    APP_PID=""
  fi
}

# 1. Fresh profile (no settings.ini): the Welcome panel appears once, with
# import shortcuts and the bundled What's New notes.
start_app
WELCOME_WIN="$(wait_win '^Welcome to Search$')" || fail "Welcome panel did not open on first run"
sleep 2.5
shot 01_welcome
expect_ocr 01_welcome "Welcome to Search" "Bring your browsing over" "What's New" \
  "Import from Another Browser" "1.0.29"
geometry_of "$WELCOME_WIN"
WX=$X; WY=$Y
# "Import from Another Browser…" sits at (137, 232) in the 660x700 dialog.
click $((WX + 137)) $((WY + 232)) 0.8
wait_gone '^Welcome to Search$' || fail "Welcome panel did not close after Import shortcut"

IMPORT_WIN="$(wait_win '^Import$')" || fail "Import dialog did not open from Welcome"
sleep 1.2
shot 02_import_dialog
expect_ocr 02_import_dialog "Import from Another Browser" "Source" "File" "Detect automatically" "Import"
grep -q '^welcomed=true$' "$XDG_CONFIG_HOME/search-linux/settings.ini" ||
  fail "Welcome was not marked as shown in settings.ini"

geometry_of "$IMPORT_WIN"
IX=$X; IY=$Y
# 2. Netscape HTML bookmarks: path entry has focus after opening.
"$XDO" type --delay 5 "$FIXTURES/netscape_bookmarks.html"
"$XDO" key Return
sleep 1.0
shot 03_import_html
grep -qi "Imported 3 of 3 bookmarks" "$ROOT/app.log" || fail "HTML bookmarks import not logged"
expect_ocr 03_import_html "Imported 3 of 3 bookmarks"
BOOKMARKS="$XDG_CONFIG_HOME/search-linux/bookmarks.ini"
grep -q 'https://netscape.example/' "$BOOKMARKS" || fail "Netscape bookmark missing"
grep -q 'https://deep.example/' "$BOOKMARKS" || fail "Nested Netscape bookmark missing"
grep -q 'folder=Reading/Deep' "$BOOKMARKS" || fail "Nested bookmark folder missing"

# 3. Chrome/Edge/Brave/Chromium Bookmarks JSON in the same dialog.
click $((IX + 180)) $((IY + 212)) 0.2
"$XDO" key ctrl+a
"$XDO" type --delay 5 "$FIXTURES/chrome_bookmarks.json"
"$XDO" key Return
sleep 1.0
grep -q 'https://work.example/project' "$BOOKMARKS" || fail "Chrome JSON bookmark missing"
grep -q 'folder=Bookmarks bar/Work' "$BOOKMARKS" || fail "Chrome JSON folder missing"

# 4. History JSON export shape.
click $((IX + 180)) $((IY + 212)) 0.2
"$XDO" key ctrl+a
"$XDO" type --delay 5 "$FIXTURES/history.json"
"$XDO" key Return
sleep 1.0
shot 04_import_history
HISTORY="$XDG_DATA_HOME/search-linux/history.jsonl"
grep -q 'https://history.example/new' "$HISTORY" || fail "History JSON import missing"
expect_ocr 04_import_history "Imported 2 history entries"

# 5. Chrome History SQLite (runtime libsqlite3), detected automatically.
if grep -q "libsqlite3.so.0 missing" "$ROOT/app.log" 2>/dev/null; then
  echo "note: SQLite runtime not available, skipping Chrome History UI check"
else
  click $((IX + 180)) $((IY + 212)) 0.2
  "$XDO" key ctrl+a
  "$XDO" type --delay 5 "$FIXTURES/chrome_history.sqlite"
  "$XDO" key Return
  sleep 1.2
  grep -q 'https://chrome.example/' "$HISTORY" || fail "Chrome History SQLite import missing"
  shot 05_import_sqlite

  # 5b. Safari History.db (SQLite, history_items/history_visits), detected by
  # its tables.
  click $((IX + 180)) $((IY + 212)) 0.2
  "$XDO" key ctrl+a
  "$XDO" type --delay 5 "$FIXTURES/safari_history.sqlite"
  "$XDO" key Return
  sleep 1.2
  grep -q 'https://safari-history.example/old' "$HISTORY" || fail "Safari History.db import missing"
  shot 05b_import_safari_history
fi

# 5c. Safari Bookmarks.plist saved as a binary plist (bplist00).
click $((IX + 180)) $((IY + 212)) 0.2
"$XDO" key ctrl+a
"$XDO" type --delay 5 "$FIXTURES/safari_bookmarks_binary.plist"
"$XDO" key Return
sleep 1.0
shot 05c_import_safari_bplist
grep -q 'https://safari.example/binary' "$BOOKMARKS" || fail "Safari binary plist import missing"
grep -q 'https://safari.example/deep' "$BOOKMARKS" || fail "Safari nested binary plist bookmark missing"
grep -q 'folder=Favorites/' "$BOOKMARKS" || fail "Safari binary plist folder missing"

# 5d. Open tabs from a Chrome session file (SNSS): a new space with the tabs.
click $((IX + 180)) $((IY + 212)) 0.2
"$XDO" key ctrl+a
"$XDO" type --delay 5 "$FIXTURES/chrome_session.snss"
"$XDO" key Return
sleep 1.5
shot 05d_import_session_tabs
grep -q 'Imported 6 tabs' "$ROOT/app.log" || fail "session open-tab import not logged"
SESSION_FILE="$(grep -rl 'Imported tabs' "$XDG_CONFIG_HOME/search-linux" 2>/dev/null | head -1 || true)"
[ -n "$SESSION_FILE" ] || fail "Imported tabs space not saved"
grep -q 'chrome-session.example/grouped' "$SESSION_FILE" || fail "session tab URL not saved"

# 5e. Unpacked extensions folder (a browser's Extensions/<id>/<version>/ tree).
click $((IX + 180)) $((IY + 212)) 0.2
"$XDO" key ctrl+a
"$XDO" type --delay 5 "$FIXTURES/extensions_tree"
"$XDO" key Return
sleep 1.2
shot 05e_import_extensions
grep -q 'Imported 2 extensions' "$ROOT/app.log" || fail "extension folder import not logged"
grep -q 'abcabcabcabcabcabcabcabcabcabcab/1.10.0_0' "$XDG_CONFIG_HOME/search-linux/extensions.ini" ||
  fail "extension folder not stored"
grep -q 'defdefdefdefdefdefdefdefdefdefde/2.0.0_0' "$XDG_CONFIG_HOME/search-linux/extensions.ini" ||
  fail "second extension folder not stored"

# Close the Import dialog and verify the Welcome does not appear again.
click $((IX + 502)) $((IY + 352)) 0.4
wait_gone '^Import$' || fail "Import dialog did not close"
stop_app
sleep 0.4

start_app
ABOUT_WIN="$(wait_win '^About$')" || fail "main window did not appear after restart"
sleep 2.5
if "$XDO" search --onlyvisible --name '^Welcome to Search$' >/dev/null 2>&1; then
  shot 06_welcome_again
  fail "Welcome panel appeared again on the second start"
fi
shot 06_second_start
grep -q '^welcomed=true$' "$XDG_CONFIG_HOME/search-linux/settings.ini" ||
  fail "welcomed=true was not persisted"
stop_app

echo "import/export UI: all passed"
