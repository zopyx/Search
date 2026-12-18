#!/bin/bash
# UI test for Picture-in-Picture under Xvfb :61: floating always-on-top
# window for a local video (live canvas frames, title, play/pause, mute,
# seek, Back to Tab, Close), MPRIS media controls, and the audio-only
# fallback (title + controls, no video). The test page is served by
# tests/range_server.py because WebKitGTK needs HTTP Range support for video.
# Uses /tmp/xdo/usr/bin/xdotool, ImageMagick import/convert, tesseract and
# gdbus (in a private dbus-run-session for MPRIS).
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

# Run inside a private session bus so org.mpris.MediaPlayer2.search can be
# queried without touching the desktop session.
if [ "${PIP_TEST_INNER:-0}" != "1" ] && command -v dbus-run-session >/dev/null 2>&1; then
    exec dbus-run-session -- env PIP_TEST_INNER=1 bash "$0" "$@"
fi

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:61}"
XDOTOOL="${XDOTOOL:-/tmp/xdo/usr/bin/xdotool}"
DISPLAY_NAME="${DISPLAY_NAME#:}"
export DISPLAY=":$DISPLAY_NAME"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in Xvfb python3 import convert tesseract awk "$XDOTOOL"; do
    if ! command -v "$tool" >/dev/null 2>&1 && [ ! -x "$tool" ]; then
        echo "missing required tool: $tool" >&2
        exit 2
    fi
done
if [ ! -x "$LINUX/search.bin" ]; then
    echo "missing $LINUX/search.bin — run make -C linux first" >&2
    exit 2
fi

HAVE_MPRIS=0
if command -v gdbus >/dev/null 2>&1 && [ -n "${DBUS_SESSION_BUS_ADDRESS:-}" ]; then
    HAVE_MPRIS=1
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-pip-ui.XXXXXX")"
mkdir -p "$WORK/config/search-linux" "$WORK/data" "$WORK/shots"
xvfb_pid=""
app_pid=""
server_pid=""
cleanup() {
    set +e
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null
    [ -n "$server_pid" ] && kill "$server_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ -n "${EVIDENCE_DIR:-}" ]; then
        mkdir -p "$EVIDENCE_DIR"
        cp -f "$WORK"/shots/*.png "$EVIDENCE_DIR/" 2>/dev/null || true
        cp -f "$WORK/app.log" "$EVIDENCE_DIR/" 2>/dev/null || true
    fi
    if [ "${KEEP_UI_WORK:-0}" = "1" ]; then
        echo "kept $WORK" >&2
    else
        rm -rf "$WORK"
    fi
}
trap cleanup EXIT

if ! DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1; then
    Xvfb ":$DISPLAY_NAME" -screen 0 1400x900x24 -nolisten tcp >/dev/null 2>&1 &
    xvfb_pid=$!
    for _ in $(seq 1 50); do
        if DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1; then break; fi
        sleep 0.1
    done
fi

xdo() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" "$@"; }
shot_root() {
    DISPLAY=":$DISPLAY_NAME" import -window root "$1"
}
wait_window() {
    local name="$1" id=""
    for _ in $(seq 1 150); do
        id="$(xdo search --onlyvisible --name "$name" 2>/dev/null | head -1 || true)"
        if [ -n "$id" ]; then echo "$id"; return 0; fi
        sleep 0.1
    done
    echo "FAIL: window '$name' did not appear" >&2
    tail -40 "$WORK/app.log" >&2 || true
    exit 1
}
wait_title() {
    local wid="$1" want="$2" got=""
    for _ in $(seq 1 150); do
        got="$(xdo getwindowname "$wid" 2>/dev/null || true)"
        if [ "$got" = "$want" ]; then return 0; fi
        sleep 0.1
    done
    echo "FAIL: window title '$got', expected '$want'" >&2
    exit 1
}
fail() {
    echo "FAIL: $*" >&2
    [ -f "$WORK/shots/last.png" ] && echo "last screenshot: $WORK/shots/last.png" >&2
    exit 1
}

# Crop the floating window from the root screenshot and set PIP_X/Y/W/H.
pip_geom() {
    local wid="$1"
    local line
    line="$(xdo getwindowgeometry --shell "$wid")"
    PIP_X="$(printf '%s\n' "$line" | sed -n 's/^X=//p')"
    PIP_Y="$(printf '%s\n' "$line" | sed -n 's/^Y=//p')"
    PIP_W="$(printf '%s\n' "$line" | sed -n 's/^WIDTH=//p')"
    PIP_H="$(printf '%s\n' "$line" | sed -n 's/^HEIGHT=//p')"
}
pip_capture() {
    local wid="$1" out="$2"
    pip_geom "$wid"
    shot_root "$WORK/root.png"
    convert "$WORK/root.png" -crop "${PIP_W}x${PIP_H}+${PIP_X}+${PIP_Y}" +repage "$out"
}
# Lowercased, single-line OCR of a cropped image (upscaled for small fonts).
ocr_text() {
    convert "$1" -resize 250% -colorspace Gray "$WORK/ocr-big.png"
    tesseract "$WORK/ocr-big.png" stdout 2>/dev/null | tr '\n' ' ' \
        | tr -s ' ' | sed 's/^ //;s/ $//' | tr '[:upper:]' '[:lower:]'
}
ocr_has() { # png text
    ocr_text "$1" | grep -q -- "$2"
}
# Print "x y" (in original image coordinates) of a word in a cropped image.
ocr_pos() {
    local png="$1" word="$2"
    convert "$png" -resize 250% -colorspace Gray "$WORK/ocr-big.png"
    WORD="$word" python3 - "$WORK/ocr-big.png" <<'PY'
import csv, io, os, subprocess, sys
path = sys.argv[1]
word = os.environ["WORD"].lower()
out = subprocess.check_output(["tesseract", path, "stdout", "tsv"],
                              stderr=subprocess.DEVNULL, text=True)
hits = []
for row in csv.DictReader(io.StringIO(out), delimiter="\t"):
    text = (row.get("text") or "").strip().lower().strip(".,;:()[]")
    if text != word:
        continue
    try:
        conf = float(row.get("conf", "0"))
        top = int(row["top"]); height = int(row["height"])
        left = int(row["left"]); width = int(row["width"])
    except Exception:
        continue
    if conf < 30:
        continue
    hits.append((left + width / 2.0, top + height / 2.0))
if not hits:
    sys.exit(1)
x, y = hits[0]
print(int(round(x / 2.5)), int(round(y / 2.5)))
PY
}
# Click a word inside the floating window (captures a fresh crop first).
pip_click_word() {
    local wid="$1" word="$2" pos x y
    pip_capture "$wid" "$WORK/shots/pip.png"
    cp -f "$WORK/shots/pip.png" "$WORK/shots/last.png" 2>/dev/null || true
    pos="$(ocr_pos "$WORK/shots/pip.png" "$word")" || fail "OCR could not find '$word' in the float window"
    x="${pos%% *}"; y="${pos##* }"
    xdo mousemove $((PIP_X + x)) $((PIP_Y + y)) click 1
    sleep 0.5
}
# Check text in the float window and save a screenshot.
pip_expect() {
    local wid="$1" label="$2"; shift 2
    local out="$WORK/shots/$label.png"
    pip_capture "$wid" "$out"
    for word in "$@"; do
        if ! ocr_has "$out" "$word"; then
            fail "float window '$label' missing '$word' (OCR: $(ocr_text "$out"))"
        fi
    done
}
# Width stddev of the stage crop: a real video frame has colour across it.
pip_stage_stddev() {
    local png="$1"
    # Stage begins below the ~45px header; crop a central 300x140 window.
    convert "$png" -crop 300x140+20+55 +repage -colorspace Gray \
        -format "%[fx:standard_deviation]" info:
}
mpris_get() {
    gdbus call --session --dest org.mpris.MediaPlayer2.search \
        --object-path /org/mpris/MediaPlayer2 \
        --method org.freedesktop.DBus.Properties.Get "$1" "$2" 2>/dev/null
}
mpris_call() {
    gdbus call --session --dest org.mpris.MediaPlayer2.search \
        --object-path /org/mpris/MediaPlayer2 \
        --method "org.mpris.MediaPlayer2.Player.$1" "${@:2}" 2>/dev/null
}
expect_contains() {
    case "$1" in *"$2"*) ;; *) fail "$3: got '$1', wanted '$2'";; esac
}

write_settings() {
    cat > "$WORK/config/search-linux/settings.ini" <<EOF
[general]
engine=google
theme=light
proxy=
block-ads=false
restore-session=false
sidebar=true
bookmarks-bar=false
layout=sidebar
sidebar-icons-only=false
sidebar-newtab=true
sidebar-bookmarks=true
sidebar-downloads=true
sidebar-profile=true
high-contrast-tabs=false
roomy-tabs=false
EOF
}

start_app() {
    local url="$1"
    XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" GDK_BACKEND=x11 \
        DISPLAY=":$DISPLAY_NAME" "$LINUX/search" "$url" >>"$WORK/app.log" 2>&1 &
    app_pid=$!
}
stop_app() {
    if [ -n "$app_pid" ]; then
        kill "$app_pid" 2>/dev/null || true
        wait "$app_pid" 2>/dev/null || true
        app_pid=""
    fi
}
open_pip() { # wid -> prints PIP id
    local wid="$1" id=""
    for _ in $(seq 1 10); do
        if [ -z "$id" ]; then
            xdo windowfocus "$wid"
            sleep 0.15
            xdo key --window "$wid" ctrl+shift+p
        fi
        for _ in $(seq 1 8); do
            id="$(xdo search --onlyvisible --name "^Picture in Picture$" 2>/dev/null | head -1 || true)"
            [ -n "$id" ] && { echo "$id"; return 0; }
            sleep 0.1
        done
    done
    fail "floating window did not open after Ctrl+Shift+P"
}

write_settings
# Range-capable local HTTP server for the video/audio test pages.
python3 "$HERE/range_server.py" "$HERE" 0 >"$WORK/server.out" 2>"$WORK/server.log" &
server_pid=$!
PORT=""
for _ in $(seq 1 50); do
    PORT="$(sed -n 's/^PORT //p' "$WORK/server.out" 2>/dev/null | head -1)"
    [ -n "$PORT" ] && break
    sleep 0.1
done
[ -n "$PORT" ] || { echo "FAIL: range server did not start" >&2; cat "$WORK/server.log" >&2; exit 1; }

start_app "http://127.0.0.1:$PORT/pip_test_page.html"
VIDWID="$(wait_window 'PiP Video Page')"
wait_title "$VIDWID" "PiP Video Page"
sleep 1.0
# Click the page (a user gesture: WebKit needs one before playback starts).
xdo mousemove --window "$VIDWID" 600 200 click 1
sleep 1.5

PIPID="$(open_pip "$VIDWID")"
sleep 1.2
pip_geom "$PIPID"
echo "pip window: ${PIP_W}x${PIP_H}+${PIP_X}+${PIP_Y}"

# ── 1. Always-on-top state and live frames ──────────────────────────────────
if command -v xprop >/dev/null 2>&1; then
    STATE="$(xprop -id "$PIPID" _NET_WM_STATE 2>/dev/null || true)"
    expect_contains "$STATE" "_NET_WM_STATE_ABOVE" "float window always-on-top state"
fi
pip_expect "$PIPID" 01-pip-video "pip test video" "pause" "mute" "back to tab" "close"
STD="$(pip_stage_stddev "$WORK/shots/01-pip-video.png")"
if ! awk -v v="$STD" 'BEGIN { exit !(v > 0.20) }'; then
    fail "float window does not show a live video frame (stage stddev=$STD)"
fi
# Two captures ~0.7s apart must differ (the video is playing).
pip_capture "$PIPID" "$WORK/shots/frame-a.png"
sleep 0.7
pip_capture "$PIPID" "$WORK/shots/frame-b.png"
MOTION="$(convert "$WORK/shots/frame-a.png" "$WORK/shots/frame-b.png" \
    -compose difference -composite -colorspace Gray -format "%[fx:mean]" info:)"
if ! awk -v v="$MOTION" 'BEGIN { exit !(v > 0.0005) }'; then
    fail "float window frames are not moving (difference=$MOTION)"
fi

# ── 2. Controls: pause/play, mute, seek, MPRIS ──────────────────────────────
if [ "$HAVE_MPRIS" = "1" ]; then
    STATUS="$(mpris_get org.mpris.MediaPlayer2.Player PlaybackStatus)"
    expect_contains "$STATUS" "Playing" "MPRIS PlaybackStatus"
    IDENTITY="$(mpris_get org.mpris.MediaPlayer2 Identity)"
    expect_contains "$IDENTITY" "Search" "MPRIS Identity"
    META="$(mpris_get org.mpris.MediaPlayer2.Player Metadata)"
    expect_contains "$META" "PiP Test Video" "MPRIS Metadata title"
fi

# Pause through the float window's button.
pip_click_word "$PIPID" "pause"
sleep 0.8
pip_expect "$PIPID" 02-pip-paused "play" "mute" "close"
if [ "$HAVE_MPRIS" = "1" ]; then
    STATUS="$(mpris_get org.mpris.MediaPlayer2.Player PlaybackStatus)"
    expect_contains "$STATUS" "Paused" "MPRIS paused status"
    POSUS="$(mpris_get org.mpris.MediaPlayer2.Player Position)"
    PRE_NUM="$(printf '%s' "$POSUS" | grep -o 'int64 [0-9-]*' | awk '{print $2}' || echo 0)"
    # Seek while paused through the UI slider.
    pip_capture "$PIPID" "$WORK/shots/pip.png"
    POS="$(ocr_pos "$WORK/shots/pip.png" "play")" || fail "OCR could not find Play"
    BUTTON_Y="${POS##* }"
    xdo mousemove $((PIP_X + 210)) $((PIP_Y + BUTTON_Y - 28)) click 1
    sleep 0.9
    POSUS="$(mpris_get org.mpris.MediaPlayer2.Player Position)"
    POSUS_NUM="$(printf '%s' "$POSUS" | grep -o 'int64 [0-9-]*' | awk '{print $2}' || echo 0)"
    if awk -v a="$PRE_NUM" -v b="$POSUS_NUM" 'BEGIN { d = a - b; if (d < 0) d = -d; exit !(d > 300000) }'; then :; else
        sleep 0.5
        xdo mousemove $((PIP_X + 210)) $((PIP_Y + BUTTON_Y - 28)) click 1
        sleep 0.9
        POSUS="$(mpris_get org.mpris.MediaPlayer2.Player Position)"
        POSUS_NUM="$(printf '%s' "$POSUS" | grep -o 'int64 [0-9-]*' | awk '{print $2}' || echo 0)"
    fi
    if ! awk -v a="$PRE_NUM" -v b="$POSUS_NUM" 'BEGIN { d = a - b; if (d < 0) d = -d; exit !(d > 300000) }'; then
        fail "seek slider did not move playback position (before=$PRE_NUM after=$POSUS)"
    fi
    # SetPosition via MPRIS (another seek path) and read Position back.
    OUT="$(mpris_call SetPosition "/org/search/MediaPlayer2/Track/test" "int64 500000")" || fail "MPRIS SetPosition failed"
    sleep 0.5
    POSUS="$(mpris_get org.mpris.MediaPlayer2.Player Position)"
    POSUS_NUM="$(printf '%s' "$POSUS" | grep -o 'int64 [0-9-]*' | awk '{print $2}' || echo 0)"
    if ! awk -v p="$POSUS_NUM" 'BEGIN { exit !(p >= 400000 && p <= 900000) }'; then
        fail "MPRIS SetPosition did not seek (Position=$POSUS)"
    fi
    # PlayPause via MPRIS resumes; the button turns back to Pause.
    mpris_call PlayPause >/dev/null
    sleep 0.9
    STATUS="$(mpris_get org.mpris.MediaPlayer2.Player PlaybackStatus)"
    expect_contains "$STATUS" "Playing" "MPRIS PlayPause resumed"
    pip_expect "$PIPID" 03-pip-resumed "pause"
fi

# Mute / Unmute via the float window.
pip_click_word "$PIPID" "mute"
sleep 0.7
pip_expect "$PIPID" 04-pip-muted "unmute"
pip_click_word "$PIPID" "unmute"
sleep 0.7
pip_expect "$PIPID" 05-pip-unmuted "mute"

# Back to Tab closes the float and focuses the tab.
pip_click_word "$PIPID" "tab"
sleep 0.8
if xdo search --onlyvisible --name "^Picture in Picture$" 2>/dev/null | grep -q .; then
    fail "Back to Tab did not close the float window"
fi

# Reopen and close with Close.
PIPID="$(open_pip "$VIDWID")"
sleep 0.8
pip_click_word "$PIPID" "close"
sleep 0.8
if xdo search --onlyvisible --name "^Picture in Picture$" 2>/dev/null | grep -q .; then
    fail "Close did not close the float window"
fi

# ── 2b. HTML5 video fullscreen (Video-Vollbild) ─────────────────────────────
click_page_word() {
    local wid="$1" word="$2" pos x y
    shot_root "$WORK/root.png"
    convert "$WORK/root.png" -crop 700x500+180+0 +repage "$WORK/page.png"
    pos="$(ocr_pos "$WORK/page.png" "$word")" || fail "OCR could not find '$word' on the page"
    x="${pos%% *}"; y="${pos##* }"
    xdo mousemove $((180 + x)) $((y)) click 1
    sleep 0.7
}
xdo windowfocus "$VIDWID"
click_page_word "$VIDWID" "fullscreen"
sleep 0.8
shot_root "$WORK/shots/09-video-fullscreen.png"
convert "$WORK/shots/09-video-fullscreen.png" -crop 186x800+0+0 +repage "$WORK/sidebar.png"
if ocr_has "$WORK/sidebar.png" "bookmarks"; then
    fail "video fullscreen did not hide the sidebar"
fi
# Escape leaves fullscreen and restores the sidebar.
xdo key --window "$VIDWID" Escape
sleep 1.0
shot_root "$WORK/shots/10-video-windowed.png"
convert "$WORK/shots/10-video-windowed.png" -crop 186x800+0+0 +repage "$WORK/sidebar.png"
if ! ocr_has "$WORK/sidebar.png" "bookmarks"; then
    fail "leaving video fullscreen did not restore the sidebar"
fi

# ── 3. Audio-only fallback ──────────────────────────────────────────────────
xdo windowfocus "$VIDWID"
click_page_word "$VIDWID" "open"
wait_title "$VIDWID" "PiP Audio Page"
sleep 1.0
xdo mousemove --window "$VIDWID" 600 400 click 1
sleep 1.5
PIPID="$(open_pip "$VIDWID")"
sleep 1.0
pip_expect "$PIPID" 06-pip-audio "pip test audio" "audio" "pause" "mute" "back to tab" "close"
if [ "$HAVE_MPRIS" = "1" ]; then
    STATUS="$(mpris_get org.mpris.MediaPlayer2.Player PlaybackStatus)"
    expect_contains "$STATUS" "Playing" "MPRIS audio playing"
    META="$(mpris_get org.mpris.MediaPlayer2.Player Metadata)"
    expect_contains "$META" "PiP Test Audio" "MPRIS audio metadata"
fi
pip_click_word "$PIPID" "pause"
sleep 0.8
pip_expect "$PIPID" 07-pip-audio-paused "play"
if [ "$HAVE_MPRIS" = "1" ]; then
    STATUS="$(mpris_get org.mpris.MediaPlayer2.Player PlaybackStatus)"
    expect_contains "$STATUS" "Paused" "MPRIS audio paused"
fi
pip_click_word "$PIPID" "play"
sleep 0.8
pip_expect "$PIPID" 08-pip-audio-playing "pause"
pip_click_word "$PIPID" "tab"
sleep 0.8
if xdo search --onlyvisible --name "^Picture in Picture$" 2>/dev/null | grep -q .; then
    fail "Back to Tab did not close the audio float window"
fi

# No fatal errors or warnings from our own code in the log.
if grep -E "search: no handler|Theme parser error" "$WORK/app.log" >/dev/null; then
    echo "FAIL: app log contains warnings:" >&2
    grep -E "search: no handler|Theme parser error" "$WORK/app.log" >&2
    exit 1
fi

echo "ui_pip_xvfb: all checks passed"
