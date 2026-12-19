#!/bin/bash
# Xvfb UI test for the screenshots list in the Downloads panel (display :137 by
# default, overridable with SEARCH_DOWNLOADS_UI_DISPLAY):
#
#  1. empty state: the panel shows the Screenshots and Downloads sections with
#     "No screenshots yet" and "No downloads yet"
#  2. a screenshot file written into the desktop screenshot folder while the
#     panel is open appears without reopening it (folder monitor)
#  3. Search's own Ctrl+Shift+P capture lands in Downloads and is listed too
#  4. Open on the row passes the file to the desktop's image handler, Show
#     opens the containing folder, and the row's remove button deletes the
#     file and makes the row disappear
#
#   make -C linux && ./tests/ui_downloads_xvfb.sh
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

LINUX_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
HERE="$LINUX_DIR/tests"
XDO="${XDO:-/tmp/xdo/usr/bin/xdotool}"
if [ ! -x "$XDO" ]; then
  XDO="$(command -v xdotool || true)"
fi
for tool in Xvfb import convert python3 dbus-run-session; do
  if ! command -v "$tool" >/dev/null 2>&1; then
    echo "missing required tool: $tool" >&2
    exit 2
  fi
done
if [ -z "$XDO" ] || [ ! -x "$XDO" ]; then
  echo "xdotool not found (expected /tmp/xdo/usr/bin/xdotool)" >&2
  exit 1
fi
if [ ! -x "$LINUX_DIR/search.bin" ]; then
  echo "build first: make -C linux" >&2
  exit 2
fi

if [ -z "${SEARCH_DOWNLOADS_UI_ROOT:-}" ]; then
  SEARCH_DOWNLOADS_UI_ROOT="$(mktemp -d "${TMPDIR:-/tmp}/search-downloads-ui-XXXXXX")"
fi
export SEARCH_DOWNLOADS_UI_ROOT
ROOT="$SEARCH_DOWNLOADS_UI_ROOT"
mkdir -p "$ROOT/home/Downloads" "$ROOT/home/Pictures/Screenshots" "$ROOT/run" \
         "$ROOT/shots" "$ROOT/config/search-linux" "$ROOT/data/applications" \
         "$ROOT/cache" "$ROOT/bin"
printf 'XDG_DOWNLOAD_DIR="$HOME/Downloads"\nXDG_PICTURES_DIR="$HOME/Pictures"\n' \
  >"$ROOT/config/user-dirs.dirs"
cat >"$ROOT/config/search-linux/settings.ini" <<'EOF'
[general]
engine=google
theme=light
block-ads=false
restore-session=false
sidebar=true
welcomed=true
check-for-updates=false
show-screenshots=true
EOF
cat >"$ROOT/bin/open.sh" <<EOF
#!/bin/sh
printf '%s\n' "\$1" >>"$ROOT/opened.log"
EOF
chmod +x "$ROOT/bin/open.sh"
cat >"$ROOT/data/applications/search-test-open.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=Search Test Open
Exec=$ROOT/bin/open.sh %u
MimeType=image/png;inode/directory;
NoDisplay=true
Terminal=false
EOF
cat >"$ROOT/config/mimeapps.list" <<'EOF'
[Default Applications]
image/png=search-test-open.desktop
inode/directory=search-test-open.desktop
EOF
cp "$ROOT/config/mimeapps.list" "$ROOT/data/applications/mimeapps.list"
chmod 700 "$ROOT/run"
export ROOT HOME="$ROOT/home" XDG_RUNTIME_DIR="$ROOT/run"
export XDG_DATA_HOME="$ROOT/data"
export XDG_CONFIG_HOME="$ROOT/config"
export XDG_CACHE_HOME="$ROOT/cache"
export SEARCH_SCREENSHOT_DIR="$ROOT/home/Pictures/Screenshots"

if [ -z "${SEARCH_DOWNLOADS_UI_INNER:-}" ]; then
  export DISPLAY="${SEARCH_DOWNLOADS_UI_DISPLAY:-:137}"
  if [ -e "/tmp/.X11-unix/X${DISPLAY#:}" ]; then
    echo "display $DISPLAY is already in use; set SEARCH_DOWNLOADS_UI_DISPLAY" >&2
    exit 2
  fi
  Xvfb "$DISPLAY" -screen 0 1400x900x24 -nolisten tcp >"$ROOT/xvfb.log" 2>&1 &
  XVFB_PID=$!
  for _ in $(seq 1 50); do
    [ -S "/tmp/.X11-unix/X${DISPLAY#:}" ] && break
    sleep 0.1
  done
  set +e
  SEARCH_DOWNLOADS_UI_INNER=1 dbus-run-session -- bash "$0"
  status=$?
  set -e
  kill "$XVFB_PID" 2>/dev/null || true
  wait "$XVFB_PID" 2>/dev/null || true
  if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$ROOT/shots" ]; then
    mkdir -p "$EVIDENCE_DIR"
    cp -f "$ROOT"/shots/*.png "$ROOT/app.log" "$ROOT/opened.log" "$EVIDENCE_DIR/" 2>/dev/null || true
  fi
  if [ -n "${SEARCH_DOWNLOADS_UI_KEEP:-}" ]; then
    echo "kept: $ROOT"
  else
    rm -rf "$ROOT"
  fi
  exit "$status"
fi

# ── inside the isolated session bus ────────────────────────────────────────
export DISPLAY="${SEARCH_DOWNLOADS_UI_DISPLAY:-:137}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export NO_AT_BRIDGE=1
export WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1
unset XDG_CURRENT_DESKTOP KDE_FULL_SESSION WAYLAND_DISPLAY || true
export GDK_BACKEND=x11

fail() { echo "FAIL: $*" >&2; exit 1; }
PANEL_LEFT=0
PANEL_Y=0
shot() {
  import -display "$DISPLAY" -window root "$ROOT/shots/$1.png" 2>/dev/null || true
  # Panel crop at 2x: the 11-12 px list text reads reliably only upscaled.
  convert "$ROOT/shots/$1.png" -crop "340x${HEIGHT}+${PANEL_LEFT}+${PANEL_Y}" +repage \
    -resize 200% "$ROOT/shots/$1_panel.png" 2>/dev/null || true
}
text() {
  if command -v tesseract >/dev/null 2>&1; then
    tesseract "$ROOT/shots/$1_panel.png" stdout --psm 6 2>/dev/null | tr '\n' ' '
  fi
}
require_ocr() {
  local file="$1" needle="$2" what="$3"
  if command -v tesseract >/dev/null 2>&1; then
    local t
    t="$(text "$file")"
    if ! printf '%s' "$t" | grep -qi -- "$needle"; then
      echo "FAIL: $what (wanted '$needle' in OCR: $t)" >&2
      exit 1
    fi
  fi
}
forbid_ocr() {
  local file="$1" needle="$2" what="$3"
  if command -v tesseract >/dev/null 2>&1; then
    local t
    t="$(text "$file")"
    if printf '%s' "$t" | grep -qi -- "$needle"; then
      echo "FAIL: $what (unexpected '$needle' in OCR: $t)" >&2
      exit 1
    fi
  fi
}
# OCR of the left sidebar column (186 px wide at the window's left edge) to
# see the Downloads button without opening the Downloads panel.
side_text() {
  import -display "$DISPLAY" -window root "$ROOT/shots/$1.png" 2>/dev/null || true
  convert "$ROOT/shots/$1.png" -crop "186x800+0+0" +repage \
    -resize 250% "$ROOT/shots/$1_side.png" 2>/dev/null || true
  if command -v tesseract >/dev/null 2>&1; then
    tesseract "$ROOT/shots/$1_side.png" stdout --psm 6 2>/dev/null | tr '\n' ' '
  fi
}
# Word position from tesseract's TSV on the upscaled panel crop, mapped back
# to screen coordinates. word_at <image> <needle> [near-y] → "cx cy".
word_at() {
  python3 - "$ROOT/shots/$1_panel.png" "$2" "${3:-}" "$PANEL_LEFT" "$PANEL_Y" <<'PY'
import subprocess, sys
img, needle, near, left, top = sys.argv[1], sys.argv[2].lower(), sys.argv[3], int(sys.argv[4]), int(sys.argv[5])
out = subprocess.run(["tesseract", img, "stdout", "--psm", "6", "tsv"],
                     capture_output=True, text=True).stdout
best = None
for line in out.splitlines()[1:]:
    cols = line.split("\t")
    if len(cols) < 12:
        continue
    word = cols[11].strip().lower()
    if not word or needle not in word:
        continue
    cx = left + (int(cols[6]) + int(cols[8]) // 2) // 2
    cy = top + (int(cols[7]) + int(cols[9]) // 2) // 2
    if near and best is not None:
        if abs(cy - int(near)) < abs(best[1] - int(near)):
            best = (cx, cy)
    else:
        best = (cx, cy)
        if not near:
            break
if best is None:
    sys.exit(1)
print(best[0], best[1])
PY
}
wait_win() {
  local name="$1"
  for _ in $(seq 1 120); do
    local id
    id="$("$XDO" search --onlyvisible --name "$name" 2>/dev/null | head -1 || true)"
    if [ -n "$id" ]; then echo "$id"; return 0; fi
    sleep 0.2
  done
  return 1
}
wait_file() {
  local path="$1"
  for _ in $(seq 1 100); do
    [ -e "$path" ] && return 0
    sleep 0.1
  done
  return 1
}
wait_ocr_gone() {
  local needle="$1" name="$2"
  for _ in $(seq 1 40); do
    shot "$name"
    if ! text "$name" | grep -qi -- "$needle"; then return 0; fi
    sleep 0.15
  done
  return 1
}

APP_PID=""
cleanup() { if [ -n "$APP_PID" ]; then kill "$APP_PID" 2>/dev/null || true; fi; }
trap cleanup EXIT

cat >"$ROOT/page.html" <<'EOF'
<!DOCTYPE html>
<html><head><meta charset="utf-8"><title>Downloads Test Page</title>
<style>body { margin: 0; background: #1e5aa8; color: #fff; font: 24px sans-serif; }</style>
</head><body><h1>Downloads Test Page</h1></body></html>
EOF

cd "$LINUX_DIR"
./search "file://$ROOT/page.html" >"$ROOT/app.log" 2>&1 &
APP_PID=$!
WID="$(wait_win '^Downloads Test Page$')" || { cat "$ROOT/app.log" >&2 || true; fail "browser window did not appear"; }
sleep 1.2
"$XDO" windowfocus --sync "$WID" || true
sleep 0.3
"$XDO" windowsize "$WID" 1200 800 || true
"$XDO" windowmove "$WID" 0 0 || true
sleep 0.6
eval "$("$XDO" getwindowgeometry --shell "$WID")"
PANEL_RIGHT=$((X + WIDTH))
PANEL_LEFT=$((PANEL_RIGHT - 340))
PANEL_Y="$Y"

# 1. Empty state: both sections and their empty messages.
"$XDO" key ctrl+j
sleep 0.8
shot 01_empty
require_ocr 01_empty "Screenshots" "screenshots section heading"
require_ocr 01_empty "No screenshots yet" "screenshots empty state"
require_ocr 01_empty "No downloads yet" "downloads empty state"

# 1b. Close the panel: with no captures the Downloads button is not shown.
"$XDO" key Escape
sleep 0.5
if command -v tesseract >/dev/null 2>&1; then
  if side_text 01_closed | grep -qi "Downloads"; then
    fail "Downloads button shown with an empty list"
  fi
fi

# 2. A screenshot landing in the desktop screenshot folder while the panel is
#    closed updates the sidebar Downloads button (watcher, not panel render).
DESKTOP_SHOT="$SEARCH_SCREENSHOT_DIR/Screenshot 2099-01-01 at 01.01.01.png"
convert -size 480x320 xc:steelblue "$DESKTOP_SHOT"
BUTTON=0
for _ in $(seq 1 50); do
  if ! command -v tesseract >/dev/null 2>&1; then BUTTON=1; break; fi
  if side_text 02_sidebar | grep -qi "Downloads"; then BUTTON=1; break; fi
  sleep 0.2
done
[ "$BUTTON" = "1" ] || fail "desktop screenshot did not update the sidebar Downloads button while the panel was closed"

# 2b. Opening the panel lists the screenshot that arrived while it was closed.
"$XDO" key ctrl+j
FOUND=""
for _ in $(seq 1 30); do
  shot 02_desktop
  if ! command -v tesseract >/dev/null 2>&1; then FOUND=1; break; fi
  if text 02_desktop | grep -qi "2099"; then FOUND=1; break; fi
  sleep 0.2
done
[ -n "$FOUND" ] || fail "desktop screenshot that arrived while closed is not listed"
if command -v tesseract >/dev/null 2>&1; then
  ACTIONS=""
  for _ in $(seq 1 30); do
    shot 02_desktop
    if text 02_desktop | grep -qi "Show"; then ACTIONS=1; break; fi
    sleep 0.2
  done
  [ -n "$ACTIONS" ] || fail "screenshot row actions missing"
fi

# 2c. A second screenshot landing while the panel stays open appears live.
DESKTOP_SHOT_LIVE="$SEARCH_SCREENSHOT_DIR/Screenshot 2098-01-01 at 01.01.01.png"
convert -size 480x320 xc:seagreen "$DESKTOP_SHOT_LIVE"
LIVE=""
for _ in $(seq 1 30); do
  shot 02_desktop_live
  if ! command -v tesseract >/dev/null 2>&1; then LIVE=1; break; fi
  if text 02_desktop_live | grep -qi "2098"; then LIVE=1; break; fi
  sleep 0.2
done
[ -n "$LIVE" ] || fail "new desktop screenshot did not appear in the open panel"

# 3. Search's own Ctrl+Shift+P capture is listed too.
"$XDO" key ctrl+shift+p
OWN_SHOT=""
for _ in $(seq 1 120); do
  OWN_SHOT="$(find "$HOME/Downloads" -maxdepth 1 -name 'screenshot-*.png' | head -1 || true)"
  [ -n "$OWN_SHOT" ] && break
  sleep 0.1
done
[ -n "$OWN_SHOT" ] || fail "Ctrl+Shift+P did not save a screenshot in Downloads"
OWN_LISTED=""
for _ in $(seq 1 30); do
  shot 03_own
  if text 03_own | grep -qi "screenshot-"; then OWN_LISTED=1; break; fi
  sleep 0.2
done
[ -n "$OWN_LISTED" ] || fail "own capture did not appear in the screenshots section"
sleep 0.3
shot 03_own
require_ocr 03_own "2099" "desktop screenshot row still listed"

# 4a. Open: clicking the row passes the file to the registered image handler.
ROW_POS="$(word_at 03_own "2099")" || fail "could not locate the desktop screenshot row"
ROW_X="${ROW_POS% *}"
ROW_Y="${ROW_POS#* }"
"$XDO" mousemove "$ROW_X" "$ROW_Y" click 1
wait_file "$ROOT/opened.log" || fail "Open did not hand the screenshot to the image handler"
grep -q "Screenshot 2099-01-01 at 01.01.01.png" "$ROOT/opened.log" || fail "Open passed the wrong path"
sleep 0.4

# 4b. Show: the row's Show button opens the containing folder.
SHOW_POS="$(word_at 03_own "Show" "$ROW_Y")" || fail "could not locate the Show button"
"$XDO" mousemove "${SHOW_POS% *}" "${SHOW_POS#* }" click 1
for _ in $(seq 1 20); do
  grep -q "Pictures/Screenshots" "$ROOT/opened.log" && break
  sleep 0.15
done
grep -q "Pictures/Screenshots" "$ROOT/opened.log" || fail "Show did not open the screenshot folder"
sleep 0.4

# 4c. Remove deletes the file and the row disappears from the open panel.
shot 04_before_remove
ROW_POS="$(word_at 04_before_remove "2099")" || fail "could not locate the desktop screenshot row before removing"
ROW_Y="${ROW_POS#* }"
"$XDO" mousemove "$((PANEL_RIGHT - 24))" "$ROW_Y" click 1
for _ in $(seq 1 30); do
  [ ! -e "$DESKTOP_SHOT" ] && break
  sleep 0.1
done
[ ! -e "$DESKTOP_SHOT" ] || fail "remove did not delete the screenshot file"
wait_ocr_gone "2099" 05_removed || fail "removed screenshot still listed in the panel"
[ -e "$OWN_SHOT" ] || fail "removing the desktop screenshot touched Search's own capture"

echo "ui_downloads: all passed"
