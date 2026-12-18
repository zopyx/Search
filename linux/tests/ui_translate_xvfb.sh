#!/bin/bash
# Xvfb UI test for page translation: right-click → Translate to … → German
# against a local mock endpoint, check the translated page/status bar, restore
# with Show Original, skip rules, and the failure message when the mock is
# stopped. No external network is used.
#
#   make search.bin && ./tests/ui_translate_xvfb.sh
#
# Needs Xvfb, /tmp/xdo/usr/bin/xdotool (or XDOTOOL=...), ImageMagick import/
# convert, python3 and (for the status-bar text checks) tesseract.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:75}"
XDOTOOL="${XDOTOOL:-/tmp/xdo/usr/bin/xdotool}"
DISPLAY_NAME="${DISPLAY_NAME#:}"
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

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-translate-ui.XXXXXX")"
server_pid=""
xvfb_pid=""
app_pid=""
cleanup() {
    set +e
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null
    [ -n "$server_pid" ] && kill "$server_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ "${KEEP_UI_WORK:-0}" = "1" ]; then
        echo "kept $WORK" >&2
    else
        rm -rf "$WORK"
    fi
}
trap cleanup EXIT

PORT="$(python3 - <<'PY'
import socket
s = socket.socket()
s.bind(("127.0.0.1", 0))
print(s.getsockname()[1])
s.close()
PY
)"

mkdir -p "$WORK/config/search-linux" "$WORK/data"
cat > "$WORK/config/search-linux/settings.ini" <<EOF
[general]
engine=google
theme=light
proxy=
block-ads=false
restore-session=false
sidebar=true
translate-enabled=true
translate-target=en
translate-endpoint=http://127.0.0.1:$PORT/translate_a/single?client=gtx&sl=auto&tl={lang}&dt=t&q={q}
EOF

python3 "$HERE/mock_translate.py" "$PORT" "$WORK/mock.log" &
server_pid=$!
for _ in $(seq 1 50); do
    if (echo >/dev/tcp/127.0.0.1/"$PORT") 2>/dev/null; then break; fi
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

DISPLAY=":$DISPLAY_NAME" GDK_BACKEND=x11 \
    XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \
    "$LINUX/search" "file://$HERE/translate_test_page.html" >"$WORK/app.log" 2>&1 &
app_pid=$!

xdo() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" "$@"; }
window_title() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" getwindowname "$WID" 2>/dev/null || true; }
wait_title() {
    local want="$1" got=""
    for _ in $(seq 1 100); do
        got="$(window_title)"
        if [ "$got" = "$want" ]; then return 0; fi
        sleep 0.2
    done
    echo "FAIL: window title '$got', expected '$want'" >&2
    return 1
}

WID=""
for _ in $(seq 1 100); do
    WID="$(xdo search --onlyvisible --name '^Hello world$' 2>/dev/null | head -1 || true)"
    if [ -n "$WID" ]; then break; fi
    sleep 0.2
done
if [ -z "$WID" ]; then
    echo "FAIL: browser window did not appear" >&2
    cat "$WORK/app.log" >&2 || true
    exit 1
fi
wait_title "Hello world"

eval "$(xdo getwindowgeometry --shell "$WID")"
RX=$((X + WIDTH / 2))
RY=$((Y + HEIGHT * 5 / 8))

# Context menu: Translate to … submenu (offsets follow the menu drawn at the
# pointer; German is the second language row, English being the default).
translate_menu() {
    local lang_offset="$1"
    xdo mousemove "$RX" "$RY"
    xdo click 3
    sleep 0.7
    xdo mousemove $((RX + 80)) $((RY + 197))
    xdo click 1
    sleep 0.7
    xdo mousemove $((RX + 60)) $((RY + lang_offset))
    xdo click 1
}

banner_text() {
    DISPLAY=":$DISPLAY_NAME" import -window root "$WORK/shot.png"
    convert "$WORK/shot.png" -crop 500x50+450+45 -resize 300% "$WORK/banner.png"
    if command -v tesseract >/dev/null 2>&1; then
        tesseract "$WORK/banner.png" stdout 2>/dev/null | tr -d '[:space:]'
    fi
}
page_text() {
    if command -v tesseract >/dev/null 2>&1; then
        tesseract "$WORK/shot.png" stdout 2>/dev/null | tr '\n' ' '
    fi
}

# 1. Translate the page to German.
translate_menu 81
wait_title "[de] Hello world"
sleep 0.4
DISPLAY=":$DISPLAY_NAME" import -window root "$WORK/translated.png"
BANNER="$(banner_text)"
if command -v tesseract >/dev/null 2>&1; then
    echo "$BANNER" | grep -q "TranslatedtoGerman" || { echo "FAIL: status bar missing: $BANNER" >&2; exit 1; }
    echo "$BANNER" | grep -q "ShowOriginal" || { echo "FAIL: Show Original button missing: $BANNER" >&2; exit 1; }
fi
PAGE="$(page_text)"
if command -v tesseract >/dev/null 2>&1; then
    echo "$PAGE" | grep -q "\[de\] Hello world" || { echo "FAIL: page not translated: $PAGE" >&2; exit 1; }
    echo "$PAGE" | grep -q "Brand name" || { echo "FAIL: notranslate content changed: $PAGE" >&2; exit 1; }
    echo "$PAGE" | grep -q "Do not translate" || { echo "FAIL: translate=no content changed: $PAGE" >&2; exit 1; }
    echo "$PAGE" | grep -q "let x = 1;" || { echo "FAIL: code content changed: $PAGE" >&2; exit 1; }
fi

# 2. The backend saw deduplicated, allowed strings only.
python3 - "$WORK/mock.log" <<'PY'
import json, sys
rows = [json.loads(l) for l in open(sys.argv[1], encoding="utf-8")]
qs = [r["q"] for r in rows]
required = ["Hello world", "This is a test page for translation.", "Visible text",
            "A nice picture", "Search here", "Tooltip text"]
for item in required:
    assert item in qs, "missing translated string: %r in %r" % (item, qs)
assert qs.count("Hello world") == 1, "duplicate strings were not cached: %r" % qs
for skipped in ["let x = 1;", "Do not translate", "Brand name", "Textarea text",
                "Editable text", "Hidden text"]:
    assert skipped not in qs, "skipped string was translated: %r" % skipped
assert all(r["tl"] == "de" for r in rows), rows
PY

# 3. Show Original from the page context menu restores the text.
xdo mousemove "$RX" "$RY"
xdo click 3
sleep 0.7
xdo mousemove $((RX + 80)) $((RY + 196))
xdo click 1
wait_title "Hello world"
sleep 0.3
DISPLAY=":$DISPLAY_NAME" import -window root "$WORK/restored.png"
if command -v tesseract >/dev/null 2>&1; then
    RESTORED="$(tesseract "$WORK/restored.png" stdout 2>/dev/null | tr '\n' ' ')"
    echo "$RESTORED" | grep -q "\[de\]" && { echo "FAIL: translation not restored: $RESTORED" >&2; exit 1; }
    echo "$RESTORED" | grep -q "Hello world" || { echo "FAIL: original text missing: $RESTORED" >&2; exit 1; }
fi

# 4. Without the service a clear error is shown and the original stays.
kill "$server_pid" 2>/dev/null || true
wait "$server_pid" 2>/dev/null || true
server_pid=""
translate_menu 111  # French
sleep 2
wait_title "Hello world"
DISPLAY=":$DISPLAY_NAME" import -window root "$WORK/error.png"
ERROR_BANNER="$(banner_text)"
if command -v tesseract >/dev/null 2>&1; then
    echo "$ERROR_BANNER" | grep -qi "Translationfailed" || {
        echo "FAIL: error status missing: $ERROR_BANNER" >&2
        exit 1
    }
    ERROR_PAGE="$(tesseract "$WORK/error.png" stdout 2>/dev/null | tr '\n' ' ')"
    echo "$ERROR_PAGE" | grep -q "\[fr\]" && { echo "FAIL: page changed on failure: $ERROR_PAGE" >&2; exit 1; }
    echo "$ERROR_PAGE" | grep -q "Hello world" || { echo "FAIL: original missing on failure: $ERROR_PAGE" >&2; exit 1; }
fi

echo "translate UI: all passed"
