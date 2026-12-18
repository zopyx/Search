#!/bin/bash
# Xvfb UI test for the website side panel (issue #5, display :82): a local
# page with an unpacked extension whose page script (content CSS/JS) hides
# every paragraph that is not English. The same page opened in the side panel
# (View › Side Panel › Open Current Page in Side Panel, Ctrl+Shift+E) must get
# the same page scripts as the tab: the marker the content script drops into
# the panel shows display=none, and the German paragraph stays hidden. Opening
# the same site again closes the panel.
#
#   make -C linux && ./tests/ui_site_panel_xvfb.sh
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_SITE_PANEL_DISPLAY:-:82}"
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

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-sitepanel-ui.XXXXXX")"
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

mkdir -p "$WORK/config/search-linux" "$WORK/data" "$WORK/shots" "$WORK/www" "$WORK/ext"
cat > "$WORK/config/search-linux/settings.ini" <<EOF
[general]
engine=google
theme=light
proxy=
block-ads=false
restore-session=false
sidebar=true
EOF

# The page: one English and one German paragraph, plus a title.
cat > "$WORK/www/panel_page.html" <<'EOF'
<!doctype html>
<html lang="en"><head><meta charset="utf-8"><title>Side Panel Test Page</title>
<style>body{font:20px sans-serif;padding:30px;} p{margin:14px 0;}</style></head>
<body>
<h1>Side Panel Page Script Test</h1>
<p lang="en" id="en">This English paragraph stays visible in the tab and the panel.</p>
<p lang="de" id="de">Dieser deutsche Absatz ist versteckt.</p>
</body></html>
EOF

# Unpacked MV3 extension: the page script (content CSS + JS) from issue #5.
cat > "$WORK/ext/manifest.json" <<'EOF'
{
  "manifest_version": 3,
  "name": "PanelScript",
  "version": "1.0.0",
  "description": "Hides non-English paragraphs with a page script",
  "permissions": ["storage"],
  "host_permissions": ["<all_urls>"],
  "content_scripts": [{
    "matches": ["<all_urls>"],
    "js": ["content.js"],
    "css": ["content.css"],
    "run_at": "document_end"
  }]
}
EOF
cat > "$WORK/ext/content.css" <<'EOF'
p:not([lang='en']) { display: none !important; }
EOF
cat > "$WORK/ext/content.js" <<'EOF'
(function () {
  function mark() {
    var de = document.getElementById("de");
    var state = de ? getComputedStyle(de).display : "missing";
    var d = document.getElementById("extproof");
    if (!d) {
      d = document.createElement("div");
      d.id = "extproof";
      d.style.cssText = "position:fixed;bottom:14px;left:10px;z-index:2147483647;" +
        "background:#ffe14a;color:#000;padding:8px 10px;font:16px sans-serif;border:1px solid #000;";
      document.documentElement.appendChild(d);
    }
    d.textContent = "PAGESCRIPT display=" + state;
  }
  setTimeout(mark, 150);
  setTimeout(mark, 500);
})();
EOF
cat > "$WORK/config/search-linux/extensions.ini" <<EOF
[extension:abcdefghijklmnopabcdefghijklmnop]
path=$WORK/ext
enabled=true
EOF

python3 -m http.server "$HTTP_PORT" --bind 127.0.0.1 --directory "$WORK/www" >"$WORK/http.log" 2>&1 &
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

DISPLAY=":$DISPLAY_NAME" GDK_BACKEND=x11 SEARCH_LANG=en \
    XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \
    "$LINUX/search" "http://127.0.0.1:$HTTP_PORT/panel_page.html" >"$WORK/app.log" 2>&1 &
app_pid=$!

xdo() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" "$@"; }
shot() { import -display ":$DISPLAY_NAME" -window root "$WORK/shots/$1.png"; }
ocr() { if command -v tesseract >/dev/null 2>&1; then convert "$1" -colorspace Gray -resize 150% png:- | tesseract - stdout --psm 11 2>/dev/null | tr '\n' ' '; fi; }
fail() { echo "FAIL: $*" >&2; exit 1; }

WID=""
for _ in $(seq 1 100); do
    WID="$(xdo search --onlyvisible --name '^Side Panel Test Page$' 2>/dev/null | head -1 || true)"
    [ -n "$WID" ] && break
    sleep 0.2
done
[ -n "$WID" ] || { echo "FAIL: browser window did not appear" >&2; cat "$WORK/app.log" >&2 || true; exit 1; }
xdo windowfocus --sync "$WID" || true
eval "$(xdo getwindowgeometry --shell "$WID")"
PANEL_X=$((X + WIDTH - 400))
PANEL_Y=$((Y + 40))
PANEL_W=400
PANEL_H=$((HEIGHT - 40))

panel_ocr() {
    if command -v tesseract >/dev/null 2>&1; then
        convert "$1" -crop "${PANEL_W}x${PANEL_H}+${PANEL_X}+${PANEL_Y}" +repage -colorspace Gray -resize 200% png:- |
            tesseract - stdout --psm 11 2>/dev/null | tr '\n' ' '
    fi
}

# 1. The tab itself: the page script hides the German paragraph (baseline).
TAB=""
for _ in $(seq 1 30); do
    sleep 0.4
    shot 01_tab
    TAB="$(ocr "$WORK/shots/01_tab.png")"
    echo "$TAB" | grep -qi "PAGESCRIPT" && break
done
echo "$TAB" | grep -qiE "PAGESCRIPT display[=: ]?none" || fail "page script did not run in the tab: $TAB"

# 2. Open the current page in the side panel (View › Side Panel, Ctrl+Shift+E).
xdo key ctrl+shift+e
PANEL=""
for _ in $(seq 1 40); do
    sleep 0.4
    shot 02_panel
    PANEL="$(panel_ocr "$WORK/shots/02_panel.png")"
    echo "$PANEL" | grep -qi "PAGESCRIPT" && break
done
echo "$PANEL" | grep -qiE "PAGESCRIPT display[=: ]?none" \
    || fail "page script did not run in the side panel: $PANEL"
echo "$PANEL" | grep -qi "Side Panel Test Page" || fail "side panel did not load the page: $PANEL"
echo "$PANEL" | grep -qi "Dieser deutsche Absatz" && fail "non-English paragraph visible in the side panel: $PANEL"
echo "$PANEL" | grep -qi "This English paragraph" || fail "English paragraph missing in the side panel: $PANEL"

# 3. The same site again closes the panel; its page script is gone with it.
xdo key ctrl+shift+e
sleep 1.0
shot 03_closed
CLOSED="$(panel_ocr "$WORK/shots/03_closed.png")"
echo "$CLOSED" | grep -qi "PAGESCRIPT" && fail "side panel did not close on the same site again: $CLOSED"

echo "site panel UI: all passed"
