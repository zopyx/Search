#!/bin/bash
# Xvfb UI test for Updates: About version, startup GitHub release check
# against a local mock API, update banner with release page + optional verified
# tarball download to Downloads, Settings › Updates page (toggle, interval,
# Check Now) and Relaunch.
# Uses display :57 and /tmp/xdo/usr/bin/xdotool.
#
#   make -C linux && ./tests/ui_updater_xvfb.sh
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

LINUX_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
APP_VERSION="$(sed -n 's/^#define SEARCH_LINUX_VERSION "\([^"]*\)"/\1/p' "$LINUX_DIR/src/updater.h")"
[ -n "$APP_VERSION" ] || { echo "cannot read SEARCH_LINUX_VERSION" >&2; exit 1; }
XDO="${XDO:-/tmp/xdo/usr/bin/xdotool}"
if [ ! -x "$XDO" ]; then
  XDO="$(command -v xdotool || true)"
fi
if [ -z "$XDO" ] || [ ! -x "$XDO" ]; then
  echo "xdotool not found (expected /tmp/xdo/usr/bin/xdotool)" >&2
  exit 1
fi

if [ -z "${SEARCH_UPDATER_UI_ROOT:-}" ]; then
  SEARCH_UPDATER_UI_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/search-updater-ui-XXXXXX")"
fi
export SEARCH_UPDATER_UI_ROOT
ROOT="$SEARCH_UPDATER_UI_ROOT"
mkdir -p "$ROOT/home" "$ROOT/run" "$ROOT/shots" "$ROOT/config/search-linux" \
         "$ROOT/Downloads" "$ROOT/web"
chmod 700 "$ROOT/run"
export ROOT HOME="$ROOT/home" XDG_RUNTIME_DIR="$ROOT/run"
export XDG_DATA_HOME="$HOME/.local/share"
export XDG_CONFIG_HOME="$ROOT/config"
export XDG_CACHE_HOME="$HOME/.cache"

cat >"$ROOT/config/user-dirs.dirs" <<EOF
XDG_DOWNLOAD_DIR="$ROOT/Downloads"
EOF

cat >"$ROOT/config/search-linux/settings.ini" <<'EOF'
[general]
engine=google
theme=light
sidebar=true
restore-session=false
check-for-updates=true
update-interval-hours=24
EOF

if [ -z "${SEARCH_UPDATER_UI_INNER:-}" ]; then
  export DISPLAY="${SEARCH_UPDATER_UI_DISPLAY:-:57}"
  if [ ! -x "$LINUX_DIR/search.bin" ]; then
    echo "build first: make -C linux" >&2
    exit 1
  fi
  if [ -e "/tmp/.X11-unix/X${DISPLAY#:}" ]; then
    echo "display $DISPLAY is already in use; set SEARCH_UPDATER_UI_DISPLAY" >&2
    exit 2
  fi
  Xvfb "$DISPLAY" -screen 0 1400x900x24 -nolisten tcp >"$ROOT/xvfb.log" 2>&1 &
  XVFB_PID=$!
  for _ in $(seq 1 50); do
    [ -S "/tmp/.X11-unix/X${DISPLAY#:}" ] && break
    sleep 0.1
  done
  set +e
  SEARCH_UPDATER_UI_INNER=1 dbus-run-session -- bash "$0"
  status=$?
  set -e
  kill "$XVFB_PID" 2>/dev/null || true
  wait "$XVFB_PID" 2>/dev/null || true
  if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$ROOT/shots" ]; then
    mkdir -p "$EVIDENCE_DIR"
    cp -f "$ROOT"/shots/*.png "$ROOT/app.log" "$ROOT/http.log" "$EVIDENCE_DIR/" 2>/dev/null || true
    [ -f "$ROOT/Downloads/search-linux-9.9.9-x86_64.tar.gz" ] &&
      cp -f "$ROOT/Downloads/search-linux-9.9.9-x86_64.tar.gz" "$EVIDENCE_DIR/" 2>/dev/null || true
  fi
  if [ -n "${SEARCH_UPDATER_UI_KEEP:-}" ]; then
    echo "kept: $ROOT"
  else
    rm -rf "$ROOT"
  fi
  exit "$status"
fi

# ── inside the isolated session bus ────────────────────────────────────────
export DISPLAY="${SEARCH_UPDATER_UI_DISPLAY:-:57}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export NO_AT_BRIDGE=1
export WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
export SEARCH_TESTING=1
unset XDG_CURRENT_DESKTOP KDE_FULL_SESSION WAYLAND_DISPLAY || true
export GDK_BACKEND=x11

fail() { echo "FAIL: $*" >&2; exit 1; }
click() { "$XDO" mousemove "$1" "$2" click 1; sleep "${3:-0.3}"; }
shot() { import -display "$DISPLAY" -window root "$ROOT/shots/$1.png" 2>/dev/null || true; }
text() {
  if command -v tesseract >/dev/null 2>&1; then
    tesseract "$ROOT/shots/$1.png" stdout 2>/dev/null | tr '\n' ' '
  fi
}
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
wait_text() {
  local name="$1" needle="$2"
  for _ in $(seq 1 80); do
    shot "$name"
    if text "$name" | grep -qi -- "$needle"; then return 0; fi
    sleep 0.15
  done
  return 1
}
# Find a phrase in the last shot with tesseract TSV and click its centre.
# Case-sensitive match is preferred (so "Check Now" clicks the button rather
# than the "Check now" hint); case-insensitive is the fallback.
click_ocr() {
  local shot_name="$1" phrase="$2"
  tesseract "$ROOT/shots/$shot_name.png" "$ROOT/shots/ocr" tsv >/dev/null 2>&1 || true
  local xy
  xy="$(python3 - "$ROOT/shots/ocr.tsv" "$phrase" <<'PY'
import sys
tsv, phrase = sys.argv[1], sys.argv[2]
lines = {}
with open(tsv, encoding="utf-8", errors="replace") as f:
    next(f, None)
    for row in f:
        cols = row.rstrip("\n").split("\t")
        if len(cols) < 12 or not cols[11].strip():
            continue
        key = (cols[1], cols[2], cols[3], cols[4])
        lines.setdefault(key, []).append((cols[11], int(cols[6]), int(cols[7]), int(cols[8]), int(cols[9])))
def find(target, sensitive):
    wanted = target.split()
    want = wanted if sensitive else [w.lower() for w in wanted]
    for key, words in lines.items():
        toks = [w[0].strip(".,:;()") for w in words]
        norm = toks if sensitive else [t.lower() for t in toks]
        for i in range(len(words) - len(want) + 1):
            if norm[i:i+len(want)] == want:
                sel = words[i:i+len(want)]
                x0 = min(w[1] for w in sel); y0 = min(w[2] for w in sel)
                x1 = max(w[1] + w[3] for w in sel); y1 = max(w[2] + w[4] for w in sel)
                return ((x0 + x1) // 2, (y0 + y1) // 2)
    return None
hit = find(phrase, True) or find(phrase, False)
if hit is None:
    sys.exit(1)
print(hit[0], hit[1])
PY
)" || fail "OCR could not find '$phrase' in $shot_name"
  click $xy 0.4
}

# ── mock GitHub Releases API ────────────────────────────────────────────────
PORT="$(python3 - <<'PY'
import socket
s = socket.socket()
s.bind(("127.0.0.1", 0))
print(s.getsockname()[1])
s.close()
PY
)"

# Test signing key (Ed25519): the app trusts this key via SEARCH_UPDATE_PUBKEY
# (only honoured together with SEARCH_TESTING=1).
SIGN_KEY="$ROOT/signing.pem"
openssl genpkey -algorithm ED25519 -out "$SIGN_KEY" 2>/dev/null
TEST_PUBKEY="$(openssl pkey -in "$SIGN_KEY" -pubout -outform DER 2>/dev/null | tail -c 32 | od -An -tx1 -v | tr -d ' \n')"
[ -n "$TEST_PUBKEY" ] || fail "could not derive the test signing key"
export SEARCH_UPDATE_PUBKEY="$TEST_PUBKEY"

# A real tar.gz release fixture: search.bin marker plus a launcher that starts
# the real dev binary, so Relaunch from the installed update opens a window.
mkdir -p "$ROOT/web/stage/search-linux-9.9.9-x86_64"
printf '#!/bin/sh\necho mock update binary\n' >"$ROOT/web/stage/search-linux-9.9.9-x86_64/search.bin"
{
  printf '#!/bin/sh\nexport SEARCH_TEST_INSTALLED=1\nexec "%s/search.bin" "$@"\n' "$LINUX_DIR"
} >"$ROOT/web/stage/search-linux-9.9.9-x86_64/search"
printf '#!/bin/sh\necho desktop\n' >"$ROOT/web/stage/search-linux-9.9.9-x86_64/install-desktop.sh"
cp "$LINUX_DIR/search.desktop" "$ROOT/web/stage/search-linux-9.9.9-x86_64/search.desktop"
tar -C "$ROOT/web/stage" -czf "$ROOT/web/search-linux-9.9.9-x86_64.tar.gz" search-linux-9.9.9-x86_64
(cd "$ROOT/web" && sha256sum "search-linux-9.9.9-x86_64.tar.gz" >"search-linux-9.9.9-x86_64.tar.gz.sha256")
openssl pkeyutl -sign -rawin -inkey "$SIGN_KEY" \
  -in "$ROOT/web/search-linux-9.9.9-x86_64.tar.gz.sha256" -out "$ROOT/raw.sig" 2>/dev/null
base64 -w0 "$ROOT/raw.sig" >"$ROOT/web/search-linux-9.9.9-x86_64.tar.gz.sha256.sig"
printf '\n' >>"$ROOT/web/search-linux-9.9.9-x86_64.tar.gz.sha256.sig"
cat >"$ROOT/web/releases" <<EOF
[
  {
    "tag_name": "linux-v9.9.10-beta.1",
    "name": "Search for Linux 9.9.10 beta",
    "prerelease": true,
    "draft": false,
    "html_url": "http://127.0.0.1:$PORT/beta.html",
    "body": "Beta notes",
    "assets": []
  },
  {
    "tag_name": "linux-v9.9.9",
    "name": "Search for Linux 9.9.9",
    "prerelease": false,
    "draft": false,
    "html_url": "http://127.0.0.1:$PORT/release.html",
    "body": "Test release notes",
    "assets": [
      {"name": "search-linux-9.9.9-x86_64.tar.gz.sha256",
       "browser_download_url": "http://127.0.0.1:$PORT/search-linux-9.9.9-x86_64.tar.gz.sha256",
       "size": 90},
      {"name": "search-linux-9.9.9-x86_64.tar.gz.sha256.sig",
       "browser_download_url": "http://127.0.0.1:$PORT/search-linux-9.9.9-x86_64.tar.gz.sha256.sig",
       "size": 89},
      {"name": "search-linux-9.9.9-x86_64.tar.gz",
       "browser_download_url": "http://127.0.0.1:$PORT/search-linux-9.9.9-x86_64.tar.gz",
       "size": 27}
    ]
  }
]
EOF
cat >"$ROOT/web/release.html" <<'EOF'
<!DOCTYPE html><html><head><title>Release Notes Mock</title></head>
<body><h1>Release Notes Mock</h1><p>Search 9.9.9 test notes.</p></body></html>
EOF
python3 -m http.server "$PORT" --bind 127.0.0.1 --directory "$ROOT/web" >"$ROOT/http.log" 2>&1 &
SERVER_PID=$!
for _ in $(seq 1 50); do
  if (echo >/dev/tcp/127.0.0.1/"$PORT") 2>/dev/null; then break; fi
  sleep 0.1
done

export SEARCH_UPDATE_API="http://127.0.0.1:$PORT/releases?per_page=30"

APP_PID=""
cleanup() {
  if [ -n "$APP_PID" ]; then kill "$APP_PID" 2>/dev/null || true; fi
  kill "$SERVER_PID" 2>/dev/null || true
}
trap cleanup EXIT

cd "$LINUX_DIR"
./search search://about >"$ROOT/app.log" 2>&1 &
APP_PID=$!

WIN="$(wait_win '^About$')" || fail "main window did not appear"
"$XDO" windowfocus --sync "$WIN" || true
sleep 0.8
shot 01_about
text 01_about | grep -q "Version $APP_VERSION" || fail "About page does not show Version $APP_VERSION"
text 01_about | grep -q "Releases on GitHub" || fail "About page releases link missing"

# Startup check runs after ~2s and should show the unobtrusive banner.
wait_text 02_banner "Download Tarball" || fail "update banner did not appear"
text 02_banner | grep -qi "Release Notes" || fail "update banner release link missing"
"$XDO" windowfocus --sync "$WIN" || true

# Optional verified tarball download from the banner.
click_ocr 02_banner "Download Tarball"
for _ in $(seq 1 80); do
  [ -f "$ROOT/Downloads/search-linux-9.9.9-x86_64.tar.gz" ] && break
  sleep 0.1
done
[ -f "$ROOT/Downloads/search-linux-9.9.9-x86_64.tar.gz" ] || fail "tarball not saved to Downloads"
cmp -s "$ROOT/Downloads/search-linux-9.9.9-x86_64.tar.gz" \
       "$ROOT/web/search-linux-9.9.9-x86_64.tar.gz" || fail "saved tarball differs"
(cd "$ROOT/Downloads" && sha256sum -c "$ROOT/web/search-linux-9.9.9-x86_64.tar.gz.sha256") >/dev/null 2>&1 ||
  fail "saved tarball fails SHA-256 check"
sleep 0.4
shot 03_downloaded

# Verified installation from the banner into the user install folder.
click_ocr 03_downloaded "Install Update"
INSTALL_ROOT="$ROOT/home/.local/share/search-linux/installed"
for _ in $(seq 1 100); do
  [ -e "$INSTALL_ROOT/current/search" ] && break
  sleep 0.1
done
[ -e "$INSTALL_ROOT/current/search" ] || fail "Install Update did not install the launcher"
[ -x "$INSTALL_ROOT/versions/9.9.9/search.bin" ] || fail "installed search.bin missing"
[ "$(readlink "$INSTALL_ROOT/current")" = "versions/9.9.9" ] || fail "current symlink not switched"
[ -L "$INSTALL_ROOT/bin/search" ] || fail "installed bin/search symlink missing"
sleep 0.4
shot 03b_installed

# Release Notes link in the banner opens the release page in a tab.
click_ocr 03b_installed "Release Notes"
wait_text 04_release_notes "Release Notes Mock" || fail "release notes did not open"
text 04_release_notes | grep -q "9.9.9 test notes" || fail "release page text missing"
"$XDO" key ctrl+w
sleep 0.5
wait_text 04b_back "Version $APP_VERSION" || fail "closing release tab did not return to About"

# Settings › Updates via live search.
WIN="$(wait_win '^About$')" || WIN="$("$XDO" search --onlyvisible --name 'Search' | head -1 || true)"
"$XDO" windowfocus --sync "$WIN" || true
"$XDO" key ctrl+comma
SETTINGS_WIN="$(wait_win '^Settings$')" || fail "Settings dialog did not open"
sleep 0.5
"$XDO" type --delay 30 "check interval"
wait_text 05_search "Check interval" || true
shot 05_search
click 500 100 0.5
sleep 0.5
shot 06_updates
for needle in "Check for updates automatically" "Check interval" "Update channel" "Target version" \
              "Require signed checksums" "Check Now" "Open Releases Page" "Download Tarball" \
              "Install Update" "Relaunch" "$APP_VERSION"; do
  text 06_updates | grep -qi -- "$needle" || fail "Updates page missing: $needle"
done

# Scroll to the end of the Updates page: the signature policy description and
# the verification status line sit below the fold.
for _ in 1 2 3 4 5 6 7 8; do "$XDO" mousemove 700 400 click 5; sleep 0.1; done
sleep 0.4
shot 06b_bottom
text 06b_bottom | grep -qi "Ed25519" || fail "signature verification not shown on Updates page"
text 06b_bottom | grep -qi "SHA-256 verified" || fail "verification status not shown on Updates page"
for _ in 1 2 3 4 5 6 7 8 9 10; do "$XDO" mousemove 700 400 click 4; sleep 0.1; done
sleep 0.4
shot 06c_top

# Manual Check Now hits the mock Releases API again.
BEFORE="$(grep -c 'GET /releases' "$ROOT/http.log" || true)"
click_ocr 06c_top "Check Now"
sleep 1.0
AFTER="$(grep -c 'GET /releases' "$ROOT/http.log" || true)"
[ "$AFTER" -gt "$BEFORE" ] || fail "Check Now did not request /releases"
shot 07_checked
text 07_checked | grep -qi "9.9.9 is available" || fail "manual check status missing"

# Turning the toggle off persists settings.ini.
click 283 196 0.4
sleep 0.4
grep -q '^check-for-updates=false$' "$ROOT/config/search-linux/settings.ini" ||
  fail "update toggle was not saved"
shot 08_toggle_off

# Relaunch replaces the process with a fresh one, from the installed update.
# The page's Relaunch button sits at the end of the Updates page.
for _ in 1 2 3 4 5 6 7 8; do "$XDO" mousemove 700 400 click 5; sleep 0.1; done
sleep 0.4
shot 08b_bottom
OLD_PID="$(printf '%s' "$APP_PID")"
click_ocr 08b_bottom "Relaunch"
NEW_WIN=""
for _ in $(seq 1 100); do
  NEW_WIN="$("$XDO" search --onlyvisible --name '^Search$' 2>/dev/null | head -1 || true)"
  if [ -n "$NEW_WIN" ]; then
    CAND_PID="$("$XDO" getwindowpid "$NEW_WIN" 2>/dev/null || true)"
    if [ -n "$CAND_PID" ] && [ "$CAND_PID" != "$OLD_PID" ]; then break; fi
  fi
  sleep 0.15
done
[ -n "$NEW_WIN" ] || fail "relaunch did not open a new window"
NEW_PID="$("$XDO" getwindowpid "$NEW_WIN" 2>/dev/null || true)"
[ -n "$NEW_PID" ] && [ "$NEW_PID" != "$OLD_PID" ] || fail "relaunch did not replace the process"
# The relaunched process must have come from the installed launcher.
tr '\0' '\n' <"/proc/$NEW_PID/environ" 2>/dev/null | grep -q '^SEARCH_TEST_INSTALLED=1$' ||
  fail "relaunch did not start the installed launcher"
kill "$APP_PID" 2>/dev/null || true
APP_PID="$NEW_PID"
sleep 0.3
shot 09_relaunched

echo "updater UI: all passed"
