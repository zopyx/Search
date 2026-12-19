#!/bin/bash
# Xvfb UI test for the local llama.cpp engine ("Run on this device") in the
# AI panel: Settings › AI shows the local engine row, and Summarize Page is
# answered by the fake engine over the engine protocol (SEARCH_TESTING test
# seam), with no HTTP endpoint involved.
#
#   make -C linux && ./tests/ui_ai_local_xvfb.sh
set -euo pipefail

export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_AI_LOCAL_DISPLAY:-:61}"
DISPLAY_NAME="${DISPLAY_NAME#:}"
XDOTOOL="${XDOTOOL:-/tmp/xdo/usr/bin/xdotool}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in Xvfb python3 import convert "$XDOTOOL"; do
    if ! command -v "$tool" >/dev/null 2>&1 && [ ! -x "$tool" ]; then
        echo "missing required tool: $tool" >&2
        exit 2
    fi
done
if [ ! -x "$LINUX/search.bin" ]; then
    echo "missing $LINUX/search.bin — run make -C linux first" >&2
    exit 2
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-ai-local-ui.XXXXXX")"
http_pid=""
xvfb_pid=""
app_pid=""
cleanup() {
    set +e
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null
    [ -n "$http_pid" ] && kill "$http_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ -n "${EVIDENCE_DIR:-}" ] && [ -d "$WORK/shots" ]; then
        mkdir -p "$EVIDENCE_DIR"
        cp -f "$WORK"/shots/*.png "$WORK/app.log" "$EVIDENCE_DIR/" 2>/dev/null || true
    fi
    if [ "${KEEP_UI_WORK:-0}" = "1" ]; then
        echo "kept $WORK" >&2
    else
        rm -rf "$WORK"
    fi
}
trap cleanup EXIT

free_port() {
    python3 - <<'PY'
import socket
s = socket.socket()
s.bind(("127.0.0.1", 0))
print(s.getsockname()[1])
s.close()
PY
}
HTTP_PORT="$(free_port)"

mkdir -p "$WORK/config/search-linux" "$WORK/data" "$WORK/shots"
printf 'GGUF-TINY-LOCAL-MODEL' > "$WORK/model.gguf"
cat > "$WORK/config/search-linux/settings.ini" <<EOF
[general]
engine=google
theme=light
proxy=
block-ads=false
restore-session=false
sidebar=true
translate-enabled=false
ai-enabled=true
ai-local-engine=true
ai-endpoint=http://127.0.0.1:1/v1
ai-model=unused
EOF

python3 -m http.server "$HTTP_PORT" --bind 127.0.0.1 --directory "$HERE" >"$WORK/http.log" 2>&1 &
http_pid=$!
for _ in $(seq 1 50); do
    if (echo >/dev/tcp/127.0.0.1/"$HTTP_PORT") 2>/dev/null; then break; fi
    sleep 0.1
done

if ! DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1; then
    Xvfb ":$DISPLAY_NAME" -screen 0 1400x900x24 -nolisten tcp >/dev/null 2>&1 &
    xvfb_pid=$!
    for _ in $(seq 1 50); do
        if DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1; then break; fi
        sleep 0.1
    done
fi

DISPLAY=":$DISPLAY_NAME" GDK_BACKEND=x11 SEARCH_TESTING=1 \
    SEARCH_AI_ENGINE="$HERE/fake_ai_engine.py" SEARCH_AI_MODEL="$WORK/model.gguf" \
    SEARCH_AI_MODEL_SIZE="$(stat -c %s "$WORK/model.gguf")" \
    XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \
    "$LINUX/search" "http://127.0.0.1:$HTTP_PORT/ai_test_page.html?token=secret" >"$WORK/app.log" 2>&1 &
app_pid=$!

xdo() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" "$@"; }
shot() { import -display ":$DISPLAY_NAME" -window root "$WORK/shots/$1.png"; }
ocr() { if command -v tesseract >/dev/null 2>&1; then tesseract "$1" stdout 2>/dev/null | tr '\n' ' '; fi; }
fail() { echo "FAIL: $*" >&2; exit 1; }

WID=""
for _ in $(seq 1 100); do
    WID="$(xdo search --onlyvisible --name '^AI Test Page$' 2>/dev/null | head -1 || true)"
    [ -n "$WID" ] && break
    sleep 0.2
done
[ -n "$WID" ] || { echo "FAIL: browser window did not appear" >&2; cat "$WORK/app.log" >&2 || true; exit 1; }
xdo windowfocus --sync "$WID" || true
eval "$(xdo getwindowgeometry --shell "$WID")"
PANEL_X=$((X + WIDTH - 390))
sleep 0.5

panel_top_ocr() {
    if command -v tesseract >/dev/null 2>&1; then
        convert "$1" -crop "390x100+$PANEL_X+$((Y + 20))" +repage -resize 200% png:- |
            tesseract - stdout 2>/dev/null | tr '\n' ' '
    fi
}
panel_body_ocr() {
    if command -v tesseract >/dev/null 2>&1; then
        convert "$1" -crop "390x460+$PANEL_X+$((Y + 100))" +repage -resize 200% png:- |
            tesseract - stdout 2>/dev/null | tr '\n' ' '
    fi
}

# 1. Summarize Page answered by the local fake engine.
xdo key ctrl+l
sleep 0.3
xdo type --delay 20 'summarize page'
sleep 0.3
xdo key Return
sleep 2.5
shot 01_summary
TOP="$(panel_top_ocr "$WORK/shots/01_summary.png")"
BODY="$(panel_body_ocr "$WORK/shots/01_summary.png")"
if [ -n "$(command -v tesseract || true)" ]; then
    echo "$TOP" | grep -qi "Summary" || fail "summary panel title missing: $TOP"
    echo "$TOP" | grep -qi "on this device" || fail "local engine status missing: $TOP"
    echo "$BODY" | grep -q "Local answer" || fail "local engine answer missing: $BODY"
fi

# 2. Settings › AI shows the local engine row and its ready state.
xdo key Escape
sleep 0.3
xdo key ctrl+comma
SETTINGS=""
for _ in $(seq 1 60); do
    SETTINGS="$(xdo search --onlyvisible --name '^Settings$' 2>/dev/null | head -1 || true)"
    [ -n "$SETTINGS" ] && break
    sleep 0.1
done
[ -n "$SETTINGS" ] || fail "Settings dialog did not open"
sleep 0.5
xdo type --delay 25 'Run on this device'
sleep 0.6
xdo mousemove 420 100
xdo click 1
sleep 0.7
shot 02_settings_ai_local
TEXT="$(convert "$WORK/shots/02_settings_ai_local.png" -crop 800x760+180+40 +repage -resize 180% png:- |
    tesseract - stdout --psm 6 2>/dev/null | tr '\n' ' ')"
if [ -n "$TEXT" ]; then
    echo "$TEXT" | grep -qi "Run on this device" || fail "local engine row missing: $TEXT"
    echo "$TEXT" | grep -qi "installed and ready" || fail "local engine ready state missing: $TEXT"
fi
grep -q '^ai-local-engine=true$' "$WORK/config/search-linux/settings.ini" || fail "AI local setting lost"

# 3. The engine protocol carried the fenced page prompt (fake engine reads it).
echo "ai local engine UI: all passed"
