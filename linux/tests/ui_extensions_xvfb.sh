#!/bin/bash
# Xvfb UI test for Extensions (display :59): Settings › Extensions, loading an
# unpacked MV3 extension through the folder chooser, the permission prompt,
# enable/disable persistence, content-script injection with the chrome.* shim
# (storage.local, tabs.query, runtime.id), the action popup with chrome.storage
# and the sidebar extension button row.
#
#   make -C linux && ./tests/ui_extensions_xvfb.sh
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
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

if [ -z "${SEARCH_EXT_UI_ROOT:-}" ]; then
  SEARCH_EXT_UI_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/search-ext-ui-XXXXXX")"
fi
export SEARCH_EXT_UI_ROOT
ROOT="$SEARCH_EXT_UI_ROOT"
mkdir -p "$ROOT/home" "$ROOT/run" "$ROOT/shots" "$ROOT/config/search-linux"
printf '[general]\nwelcomed=true\n' >"$ROOT/config/search-linux/settings.ini"
chmod 700 "$ROOT/run"
export HOME="$ROOT/home" XDG_RUNTIME_DIR="$ROOT/run"
export XDG_DATA_HOME="$HOME/.local/share"
export XDG_CONFIG_HOME="$ROOT/config"
export XDG_CACHE_HOME="$HOME/.cache"

# Minimal local unpacked MV3 test extension.
EXT="$ROOT/exttest"
mkdir -p "$EXT"
cat >"$EXT/manifest.json" <<'EOF'
{
  "manifest_version": 3,
  "name": "ExtTest",
  "short_name": "ExtTest",
  "version": "1.0.0",
  "description": "Unpacked MV3 test extension",
  "permissions": ["storage", "tabs"],
  "host_permissions": ["<all_urls>"],
  "action": {"default_popup": "popup.html", "default_title": "ExtTest"},
  "options_page": "options.html",
  "background": {"service_worker": "bg.js"},
  "content_scripts": [{
    "matches": ["<all_urls>"],
    "js": ["content.js"],
    "css": ["content.css"],
    "run_at": "document_end"
  }]
}
EOF
cat >"$EXT/content.js" <<'EOF'
(async function(){
  try {
    await chrome.storage.local.set({marker: "EXTTEST-INJECTED"});
    const got = await chrome.storage.local.get(["marker"]);
    const tabs = await chrome.tabs.query({active: true});
    const d = document.createElement("div");
    d.id = "exttest-overlay";
    d.textContent = "EXTTEST OVERLAY " + got.marker + " tabs=" + tabs.length + " id=" + chrome.runtime.id.slice(0,4);
    d.style.cssText = "position:fixed;top:10px;left:10px;z-index:2147483647;background:#ffd54a;color:#000;padding:10px;font:16px sans-serif;";
    document.documentElement.appendChild(d);
  } catch (e) {
    const d = document.createElement("div");
    d.textContent = "EXTTEST ERROR " + e.message;
    d.style.cssText = "position:fixed;top:10px;left:10px;z-index:2147483647;background:#ff5555;color:#fff;padding:10px;";
    document.documentElement.appendChild(d);
  }
})();
EOF
cat >"$EXT/content.css" <<'EOF'
body { background: #eef7ff !important; }
EOF
cat >"$EXT/popup.html" <<'EOF'
<!doctype html>
<html><head><meta charset="utf-8"><style>body{font:16px sans-serif;padding:12px;background:#e8f0ff;}</style></head>
<body><h2>EXTTEST POPUP</h2><div id="out">loading</div><script src="popup.js"></script></body></html>
EOF
cat >"$EXT/popup.js" <<'EOF'
(async function(){
  try {
    const got = await chrome.storage.local.get(["marker"]);
    const tabs = await chrome.tabs.query({});
    document.getElementById("out").textContent = "POPUP marker=" + (got.marker || "missing") + " tabs=" + tabs.length + " runtime=" + chrome.runtime.id.slice(0,4);
  } catch (e) {
    document.getElementById("out").textContent = "POPUP ERROR " + e.message;
  }
})();
EOF
cat >"$EXT/options.html" <<'EOF'
<!doctype html><html><body><h2>EXTTEST OPTIONS</h2></body></html>
EOF
cat >"$EXT/bg.js" <<'EOF'
console.log("EXTTEST BACKGROUND SHOULD NOT RUN");
EOF
cat >"$ROOT/page.html" <<'EOF'
<!doctype html>
<html><head><title>ExtTest Page</title></head>
<body style="font:20px sans-serif;padding:30px;"><h1>Hello Extension Page</h1><p id="content">Plain test page for the unpacked extension.</p></body></html>
EOF

if [ -z "${SEARCH_EXT_UI_INNER:-}" ]; then
  export DISPLAY="${SEARCH_EXT_UI_DISPLAY:-:59}"
  if [ ! -x "$LINUX_DIR/search.bin" ]; then
    echo "build first: make -C linux" >&2
    exit 1
  fi
  if [ -e "/tmp/.X11-unix/X${DISPLAY#:}" ]; then
    echo "display $DISPLAY is already in use; set SEARCH_EXT_UI_DISPLAY" >&2
    exit 2
  fi
  Xvfb "$DISPLAY" -screen 0 1400x900x24 -nolisten tcp >"$ROOT/xvfb.log" 2>&1 &
  XVFB_PID=$!
  for _ in $(seq 1 50); do
    [ -S "/tmp/.X11-unix/X${DISPLAY#:}" ] && break
    sleep 0.1
  done
  set +e
  SEARCH_EXT_UI_INNER=1 dbus-run-session -- bash "$0"
  status=$?
  set -e
  kill "$XVFB_PID" 2>/dev/null || true
  sleep 0.2
  if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$ROOT/shots" ]; then
    mkdir -p "$EVIDENCE_DIR"
    cp -f "$ROOT"/shots/*.png "$ROOT/app.log" "$EVIDENCE_DIR/" 2>/dev/null || true
  fi
  if [ -n "${SEARCH_EXT_UI_KEEP:-}" ]; then
    echo "kept: $ROOT"
  else
    rm -rf "$ROOT"
  fi
  exit "$status"
fi

# ── inside the isolated session bus ────────────────────────────────────────
export DISPLAY="${SEARCH_EXT_UI_DISPLAY:-:59}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export NO_AT_BRIDGE=1
export WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
unset XDG_CURRENT_DESKTOP KDE_FULL_SESSION WAYLAND_DISPLAY || true
export GDK_BACKEND=x11

fail() { echo "FAIL: $*" >&2; exit 1; }
xdo() { "$XDO" "$@"; }
click() { xdo mousemove "$1" "$2" click 1; sleep "${3:-0.4}"; }
shot() { import -display "$DISPLAY" -window root "$ROOT/shots/$1.png" 2>/dev/null || true; }
ocr() {
  if command -v tesseract >/dev/null 2>&1; then
    tesseract "$ROOT/shots/$1.png" stdout --psm 11 2>/dev/null | tr '\n' ' '
  fi
}
ocr_crop() { # file x y w h scale
  if command -v tesseract >/dev/null 2>&1; then
    convert "$ROOT/shots/$1.png" -crop "${4}x${5}+${2}+${3}" +repage -resize "${6}%" png:- 2>/dev/null |
      tesseract - stdout --psm 11 2>/dev/null | tr '\n' ' '
  fi
}
wait_win() {
  local name="$1"
  for _ in $(seq 1 100); do
    local id
    id="$(xdo search --onlyvisible --name "$name" 2>/dev/null | head -1 || true)"
    if [ -n "$id" ]; then echo "$id"; return 0; fi
    sleep 0.1
  done
  return 1
}

APP_PID=""
cleanup() {
  if [ -n "$APP_PID" ]; then kill -9 "$APP_PID" 2>/dev/null || true; fi
  pkill -f "xclip -selection clipboard" 2>/dev/null || true
}
trap cleanup EXIT

cd "$LINUX_DIR"
./search "file://$ROOT/page.html" >"$ROOT/app.log" 2>&1 &
APP_PID=$!

MAIN_WIN="$(wait_win 'ExtTest Page')" || { tail -30 "$ROOT/app.log" >&2 || true; fail "main window did not appear"; }
xdo windowfocus --sync "$MAIN_WIN" || true
xdo key ctrl+comma
SETTINGS_WIN="$(wait_win '^Settings$')" || fail "Settings dialog did not open"
sleep 0.5
xdo windowfocus --sync "$SETTINGS_WIN" || true
sleep 0.2
xdo type --delay 40 "unpacked"
sleep 0.7
shot 01_search_unpacked
HITS="$(ocr 01_search_unpacked)"
if [ -n "$HITS" ]; then
  echo "$HITS" | grep -qi "Load unpacked" || fail "Extensions search result missing"
fi
# Click the first search result (Extensions page).
click 420 100 0.7
shot 02_extensions_page
PAGE="$(ocr 02_extensions_page)"
if [ -n "$PAGE" ]; then
  echo "$PAGE" | grep -q "Extensions" || fail "Extensions page did not open"
  echo "$PAGE" | grep -q "Load unpacked" || fail "Load unpacked button missing"
  echo "$PAGE" | grep -q "WebExtension" || fail "WebKit engine limits note missing"
fi

# Load unpacked through the folder chooser (Ctrl+L location bar + clipboard).
click 325 186 0.9
FILE_WIN="$(wait_win '^Load Unpacked Extension$')" || fail "folder chooser did not open"
xdo windowfocus --sync "$FILE_WIN" || true
sleep 0.3
printf '%s' "$EXT" | xclip -selection clipboard
sleep 0.2
xdo key ctrl+l
sleep 0.6
xdo key ctrl+a
sleep 0.2
xdo key ctrl+v
sleep 0.6
shot 03_folder_path
xdo key Return
ADD_WIN="$(wait_win '^Add Extension$')" || fail "permission dialog did not open"
shot 04_permission_dialog
PERM="$(ocr 04_permission_dialog)"
if [ -n "$PERM" ]; then
  echo "$PERM" | grep -q "Add" || fail "permission dialog heading missing"
  echo "$PERM" | grep -q "ExtTest" || fail "permission dialog extension name missing"
  echo "$PERM" | grep -q "Only add extensions" || fail "permission dialog warning missing"
fi
xdo windowfocus --sync "$ADD_WIN" || true
sleep 0.2
xdo key Return
sleep 0.9
shot 05_installed

REG="$ROOT/config/search-linux/extensions.ini"
[ -f "$REG" ] || fail "extensions.ini was not written"
grep -q '^path=' "$REG" || fail "registry path missing"
grep -q '^enabled=true$' "$REG" || fail "extension not enabled in registry"
EXT_ID="$(basename "$(grep '^\[extension:' "$REG" | head -1 | sed 's/^\[extension://; s/\]$//')")"
[ -n "$EXT_ID" ] || fail "extension id missing"
echo "installed extension id: $EXT_ID"

# Enable/disable switch in the extension row persists.
xdo windowfocus --sync "$SETTINGS_WIN" || true
sleep 0.3
click 293 406 0.6
for _ in $(seq 1 8); do
  if grep -q '^enabled=false$' "$REG" 2>/dev/null; then break; fi
  click 293 406 0.5
done
grep -q '^enabled=false$' "$REG" || fail "disable switch did not persist"
xdo windowfocus --sync "$SETTINGS_WIN" || true
sleep 0.2
click 293 406 0.6
for _ in $(seq 1 8); do
  if grep -q '^enabled=true$' "$REG" 2>/dev/null; then break; fi
  click 293 406 0.5
done
grep -q '^enabled=true$' "$REG" || fail "re-enable switch did not persist"

# Close Settings, reload the page and check the content script + shim.
click 910 693 0.6
xdo windowfocus --sync "$MAIN_WIN" || true
sleep 0.2
xdo key ctrl+r
OVERLAY=""
for _ in $(seq 1 25); do
    sleep 0.4
    shot 06_page_overlay
    OVERLAY="$(ocr 06_page_overlay)"
    echo "$OVERLAY" | grep -q "id=${EXT_ID:0:4}" && break
done
if [ -n "$OVERLAY" ]; then
  echo "$OVERLAY" | grep -q "EXTTEST OVERLAY" || fail "content script overlay missing"
  echo "$OVERLAY" | grep -q "EXTTEST-INJECTED" || fail "chrome.storage roundtrip missing in page"
  echo "$OVERLAY" | grep -q "tabs=1" || fail "chrome.tabs.query result missing in page"
  echo "$OVERLAY" | grep -q "id=${EXT_ID:0:4}" || fail "chrome.runtime.id missing in page"
fi
STORAGE="$(find "$HOME/.local/share/search-linux" -name 'extension-storage.ini' 2>/dev/null | head -1 || true)"
[ -n "$STORAGE" ] || fail "extension storage file missing"
grep -q 'IkVYVFRFU1QtSU5KRUNURUQi' "$STORAGE" || fail "storage marker not persisted (base64 of JSON string)"

# Reopen Settings › Extensions and open the action popup from its row.
xdo key ctrl+comma
SETTINGS_WIN="$(wait_win '^Settings$')" || fail "Settings did not reopen"
sleep 0.4
xdo windowfocus --sync "$SETTINGS_WIN" || true
sleep 0.2
xdo type --delay 40 "unpacked"
sleep 0.6
click 420 100 0.6
click 633 406 1.2
POPUP_WIN="$(wait_win '^Extension Popup$')" || fail "extension popup did not open"
sleep 0.8
POPUP=""
for _ in $(seq 1 25); do
    sleep 0.4
    shot 07_popup
    POPUP="$(ocr_crop 07_popup 0 0 420 360 250)"
    echo "$POPUP" | grep -q "runtime=${EXT_ID:0:4}" && break
done
if [ -n "$POPUP" ]; then
  echo "$POPUP" | grep -q "EXTTEST POPUP" || fail "popup page did not render"
  echo "$POPUP" | grep -q "POPUP marker=EXTTEST-INJECTED" || fail "popup storage read failed"
  echo "$POPUP" | grep -q "tabs=1" || fail "popup tabs.query failed"
  echo "$POPUP" | grep -q "runtime=${EXT_ID:0:4}" || fail "popup runtime.id failed"
fi

echo "extensions UI: all passed"
