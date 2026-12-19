#!/bin/bash
# Xvfb UI test for "Peek at a link":
# - Shift-click on a link opens its page in a panel over the current page; the
#   original page stays put underneath; the panel shows title, URL, Keep as Tab
#   and a close button
# - Escape closes the panel; clicking beside the panel closes it too
# - Keep as Tab puts the peeked page into the tab column
# - Settings › Keyboard & Mouse › Peek at a link = Middle-click works from
#   shortcuts.ini (peek-click=middle)
# Runs on a private X display (:158 by default) without touching the desktop.
#
#   make -C linux && ./tests/ui_link_peek_xvfb.sh
#
# Needs Xvfb, /tmp/xdo/usr/bin/xdotool (or XDOTOOL=...), ImageMagick import,
# python3 (local test server), /usr/bin/python3 with GI Atspi, and dbus-run-session;
# tesseract is optional for the older text checks.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:158}"
XDOTOOL="${XDOTOOL:-/tmp/xdo/usr/bin/xdotool}"
DISPLAY_NAME="${DISPLAY_NAME#:}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

find_tool() {
    local tool="$1" candidate
    if command -v "$tool" >/dev/null 2>&1; then command -v "$tool"; return 0; fi
    for candidate in "/usr/libexec/$tool" "/usr/lib/$tool" "/usr/lib/at-spi2/$tool"; do
        if [ -x "$candidate" ]; then printf '%s\n' "$candidate"; return 0; fi
    done
    return 1
}
for tool in Xvfb python3 import "$XDOTOOL" dbus-run-session gdbus /usr/bin/python3; do
    if ! command -v "$tool" >/dev/null 2>&1 && [ ! -x "$tool" ]; then
        echo "missing required tool: $tool" >&2
        exit 2
    fi
done
A11Y_BUS_LAUNCHER="$(find_tool at-spi-bus-launcher)" || {
    echo "missing required tool: at-spi-bus-launcher" >&2
    exit 2
}
A11Y_REGISTRY="$(find_tool at-spi2-registryd)" || {
    echo "missing required tool: at-spi2-registryd" >&2
    exit 2
}
if ! /usr/bin/python3 -c 'import gi; gi.require_version("Atspi", "2.0"); from gi.repository import Atspi' >/dev/null 2>&1; then
    echo "missing required Python GI Atspi bindings for /usr/bin/python3" >&2
    exit 2
fi

# Private session and runtime buses make the accessibility assertions
# deterministic and avoid forwarding to another UI test's browser instance.
if [ "${SEARCH_PEEK_UI_DBUS:-0}" != "1" ]; then
    export SEARCH_PEEK_UI_DBUS=1
    exec dbus-run-session -- "$0" "$@"
fi
if [ ! -x "$LINUX/search.bin" ]; then
    echo "missing $LINUX/search.bin — run make -C linux first" >&2
    exit 2
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-peek-ui.XXXXXX")"
export XDG_RUNTIME_DIR="$WORK/runtime"
mkdir -p "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
Xdo() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" "$@"; }
xvfb_pid=""
app_pid=""
http_pid=""
a11y_bus_pid=""
a11y_registry_pid=""
cleanup() {
    set +e
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null
    [ -n "$http_pid" ] && kill "$http_pid" 2>/dev/null
    [ -n "$a11y_registry_pid" ] && kill "$a11y_registry_pid" 2>/dev/null
    [ -n "$a11y_bus_pid" ] && kill "$a11y_bus_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ -n "${UI_SHOT_DIR:-}" ]; then
        mkdir -p "$UI_SHOT_DIR"
        cp "$WORK"/*.png "$UI_SHOT_DIR"/ 2>/dev/null
    fi
    if [ "${KEEP_UI_WORK:-0}" = "1" ]; then
        echo "kept $WORK" >&2
    else
        rm -rf "$WORK"
    fi
}
trap cleanup EXIT

fail() { echo "FAIL: $*" >&2; exit 1; }

mkdir -p "$WORK/config/search-linux" "$WORK/data" "$WORK/www"
"$A11Y_BUS_LAUNCHER" --launch-immediately >"$WORK/a11y-bus.log" 2>&1 &
a11y_bus_pid=$!
"$A11Y_REGISTRY" >"$WORK/a11y-registry.log" 2>&1 &
a11y_registry_pid=$!
name_has_owner() {
    local bus_address="${2:-${DBUS_SESSION_BUS_ADDRESS:-}}"
    DBUS_SESSION_BUS_ADDRESS="$bus_address" \
        gdbus call --session --dest org.freedesktop.DBus \
        --object-path /org/freedesktop/DBus \
        --method org.freedesktop.DBus.NameHasOwner "$1" 2>/dev/null | grep -q true
}
a11y_bus_address() {
    local reply
    reply="$(gdbus call --session --dest org.a11y.Bus --object-path /org/a11y/bus \
        --method org.a11y.Bus.GetAddress 2>/dev/null)" || return 1
    python3 -c 'import ast, sys; print(ast.literal_eval(sys.argv[1])[0])' "$reply" 2>/dev/null
}
a11y_ready=0
for _ in $(seq 1 100); do
    a11y_address="$(a11y_bus_address)" || a11y_address=""
    if [ -n "$a11y_address" ] && name_has_owner org.a11y.Bus &&
       name_has_owner org.a11y.atspi.Registry "$a11y_address"; then
        a11y_ready=1
        break
    fi
    sleep 0.05
done
if [ "$a11y_ready" != "1" ]; then
    echo "AT-SPI bus/registry did not become ready; see $WORK/a11y-*.log" >&2
    exit 1
fi
cat > "$WORK/www/page1.html" <<'EOF'
<!DOCTYPE html><html><head><title>Page One</title><style>
body{margin:0;font:24px sans-serif;background:#eef6ff}
#lk{position:absolute;left:40px;top:70px;padding:12px 18px;background:#dbeafe;display:inline-block}
</style></head><body>
<a id="lk" href="page2.html">Open Peek Target Page</a>
<p style="position:absolute;left:40px;top:180px">Reading the first page.</p>
</body></html>
EOF
cat > "$WORK/www/page2.html" <<'EOF'
<!DOCTYPE html><html><head><title>Peek Target Page</title><style>
body{margin:0;font:28px sans-serif;background:#fff7e6;padding:30px}
</style></head><body><h1>Peek Target Page</h1><p>Inside the peek panel.</p></body></html>
EOF
cat > "$WORK/www/mission-owner-one.html" <<'EOF'
<!DOCTYPE html><html><head><title>Mission Owner One</title><style>
body{margin:0;font:24px sans-serif;background:#eef6ff}
a{position:absolute;left:40px;top:70px;padding:12px 18px;background:#dbeafe;display:inline-block}
</style></head><body><a href="mission-a.html">Open Mission A</a></body></html>
EOF
cat > "$WORK/www/mission-owner-two.html" <<'EOF'
<!DOCTYPE html><html><head><title>Mission Owner Two</title><style>
body{margin:0;font:24px sans-serif;background:#f0fff4}
a{position:absolute;left:40px;top:70px;padding:12px 18px;background:#dcfce7;display:inline-block}
</style></head><body><a href="mission-d.html">Open Mission D</a></body></html>
EOF
for page in a b c d; do
    next=""
    case "$page" in a) next=b;; b) next=c;; esac
    link=""
    if [ -n "$next" ]; then
        link="<a href=\"mission-$next.html\" style=\"position:absolute;left:40px;top:70px;padding:12px 18px;background:white\">Open Mission ${next^^}</a>"
    fi
    cat > "$WORK/www/mission-$page.html" <<EOF
<!DOCTYPE html><html><head><title>Mission ${page^^}</title><style>
body{margin:0;font:28px sans-serif;background:#fff7e6;padding:30px}
</style></head><body><h1>Mission ${page^^}</h1>$link
<script>window.addEventListener('keydown',function(e){
if(['x','z','u','i','o'].indexOf(e.key)>=0)
fetch('mission-key-'+document.title.replace(/ /g,'-')+'-'+e.key);
});</script></body></html>
EOF
done
cat > "$WORK/www/mission-media-owner.html" <<'EOF'
<!DOCTYPE html><html><head><title>Mission Media Owner</title><style>
body{margin:0;font:24px sans-serif;background:#eef6ff}
a{position:absolute;left:40px;top:70px;padding:12px 18px;background:#dbeafe;display:inline-block}
</style></head><body><a href="mission-media.html">Open Mission Media</a></body></html>
EOF
cat > "$WORK/www/mission-media.html" <<'EOF'
<!DOCTYPE html><html><head><title>Mission Media</title><style>
body{margin:0;font:28px sans-serif;background:#fff7e6;padding:30px}
</style></head><body><h1>Mission Media</h1><p>Click to play media</p>
<audio id="audio" loop src="mission-tone.wav"></audio>
<script>
const audio = document.getElementById('audio');
const start = () => { audio.play().catch(() => {}); };
document.addEventListener('pointerdown', start);
audio.addEventListener('play', () => fetch('media-playing'));
audio.addEventListener('pause', () => fetch('media-paused'));
start();
</script></body></html>
EOF
python3 - "$WORK/www/mission-tone.wav" <<'PY'
import math, struct, sys, wave
with wave.open(sys.argv[1], 'wb') as out:
    out.setnchannels(1)
    out.setsampwidth(2)
    out.setframerate(8000)
    out.writeframes(b''.join(struct.pack('<h', int(1200 * math.sin(i * 0.04)))
                             for i in range(8000 * 4)))
PY
cat > "$WORK/config/search-linux/settings.ini" <<'EOF'
[general]
welcomed=true
engine=google
theme=light
block-ads=false
restore-session=false
sidebar=true
EOF

if ! Xdo getdisplaygeometry >/dev/null 2>&1; then
    Xvfb ":$DISPLAY_NAME" -screen 0 1400x900x24 -nolisten tcp >"$WORK/xvfb.log" 2>&1 &
    xvfb_pid=$!
    for _ in $(seq 1 50); do
        if Xdo getdisplaygeometry >/dev/null 2>&1; then break; fi
        sleep 0.1
    done
fi
Xdo getdisplaygeometry >/dev/null 2>&1 || fail "could not start Xvfb on :$DISPLAY_NAME"

PORT=18099
python3 -m http.server "$PORT" --bind 127.0.0.1 --directory "$WORK/www" >"$WORK/http.log" 2>&1 &
http_pid=$!
for _ in $(seq 1 50); do
    if python3 - "$PORT" <<'PY' 2>/dev/null
import socket, sys
s = socket.create_connection(("127.0.0.1", int(sys.argv[1])), 0.2)
s.close()
PY
    then break; fi
    sleep 0.1
done

start_app() {
    DISPLAY=":$DISPLAY_NAME" GDK_BACKEND=x11 \
        XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \
        "$LINUX/search" "$@" >"$WORK/app.log" 2>&1 &
    app_pid=$!
}
stop_app() {
    if [ -n "$app_pid" ]; then
        kill "$app_pid" 2>/dev/null || true
        wait "$app_pid" 2>/dev/null || true
        app_pid=""
        sleep 0.5
    fi
}
wait_win() {
    local pattern="$1" wid=""
    for _ in $(seq 1 120); do
        wid="$(Xdo search --onlyvisible --name "$pattern" 2>/dev/null | head -1 || true)"
        if [ -n "$wid" ]; then echo "$wid"; return 0; fi
        sleep 0.2
    done
    return 1
}
focus_win() {
    local wid
    wid="$(wait_win "$1")" || fail "window did not appear for input focus: $1"
    Xdo windowraise "$wid"
    Xdo windowfocus "$wid"
    for _ in $(seq 1 50); do
        if [ "$(Xdo getwindowfocus 2>/dev/null)" = "$wid" ]; then return 0; fi
        sleep 0.05
    done
    fail "window did not take input focus: $1"
}
wait_log() {
    for _ in $(seq 1 80); do
        if grep -q "$1" "$WORK/http.log" 2>/dev/null; then return 0; fi
        sleep 0.1
    done
    fail "HTTP log did not show: $1"
}
shot() { DISPLAY=":$DISPLAY_NAME" import -window root "$WORK/$1" 2>/dev/null; }
ocr_crop() { # file x y w h scale
    if command -v tesseract >/dev/null 2>&1; then
        convert "$WORK/$1" -crop "${4}x${5}+${2}+${3}" +repage -resize "${6}%" png:- 2>/dev/null |
            tesseract - stdout 2>/dev/null | tr '\n' ' '
    fi
}
peek_text() { ocr_crop "$1" 190 50 1010 740 150; }
peek_header() { ocr_crop "$1" 190 40 1010 180 250; }

# Mandatory accessibility assertions for Mission Control (never OCR-gated).
cat > "$WORK/a11y.py" <<'PY'
import sys
import warnings
warnings.filterwarnings("ignore", category=DeprecationWarning)
import gi
gi.require_version("Atspi", "2.0")
from gi.repository import Atspi

Atspi.init()
desktop = Atspi.get_desktop(0)

def walk(node):
    yield node
    try:
        count = node.get_child_count()
    except Exception:
        count = 0
    for index in range(count):
        try:
            child = node.get_child_at_index(index)
        except Exception:
            continue
        if child is not None:
            yield from walk(child)

def text(node, attr):
    try:
        if attr == "name" and hasattr(node, "get_name"):
            return node.get_name() or ""
        if attr == "description" and hasattr(node, "get_description"):
            return node.get_description() or ""
        value = getattr(node, attr)
        return value() if callable(value) else value
    except Exception:
        return ""

def matches():
    wanted = sys.argv[2] if len(sys.argv) > 2 else None
    for node in walk(desktop):
        if wanted is None or text(node, "name") == wanted or text(node, "description") == wanted:
            yield node

command = sys.argv[1]
found = list(matches()) if command not in ("list", "focused", "focus-dump") else []
if command == "find":
    sys.exit(0 if found else 1)
if command == "absent":
    sys.exit(1 if found else 0)
if command == "focused":
    wanted = sys.argv[2] if len(sys.argv) > 2 else None
    for node in walk(desktop):
        try:
            if not node.get_state_set().contains(Atspi.StateType.FOCUSED):
                continue
        except Exception:
            continue
        chain = []
        current = node
        matched = wanted is None
        while current is not None:
            name = text(current, "name")
            description = text(current, "description")
            role = text(current, "get_role_name")
            chain.append("/".join(part for part in (role, name or description) if part))
            if wanted is not None and wanted in (name, description):
                matched = True
            try:
                current = current.get_parent()
            except Exception:
                current = None
        if not matched and wanted is not None and text(node, "get_role_name") == "panel":
            for descendant in walk(node):
                if wanted in (text(descendant, "name"), text(descendant, "description")):
                    matched = True
                    break
        if matched:
            print(" <- ".join(chain))
            sys.exit(0)
    sys.exit(1)
if command == "focus-dump":
    for node in walk(desktop):
        try:
            states = node.get_state_set()
            if not (states.contains(Atspi.StateType.FOCUSED) or
                    states.contains(Atspi.StateType.FOCUSABLE)):
                continue
            print(text(node, "get_role_name"), repr(text(node, "name")),
                  "focused=" + str(states.contains(Atspi.StateType.FOCUSED)))
        except Exception:
            continue
    sys.exit(0)
if command == "description":
    for node in found:
        description = text(node, "description")
        if description:
            print(description)
            sys.exit(0)
    sys.exit(1)
if command == "point":
    wanted_role = sys.argv[3] if len(sys.argv) > 3 else None
    for node in found:
        if wanted_role is not None and text(node, "get_role_name") != wanted_role:
            continue
        component = node.get_component()
        if component is None:
            continue
        rect = component.get_extents(Atspi.CoordType.SCREEN)
        print("POINT", int(rect.x + rect.width / 2), int(rect.y + rect.height / 2))
        sys.exit(0)
    sys.exit(1)
if command == "click":
    wanted_role = sys.argv[3] if len(sys.argv) > 3 else None
    for node in found:
        if wanted_role is not None and text(node, "get_role_name") != wanted_role:
            continue
        action = node.get_action()
        if action is None:
            continue
        for index in range(action.get_n_actions()):
            if text(action.get_action_name(index), "lower") in ("click", "press", "toggle"):
                if not action.do_action(index):
                    print(f"AT-SPI action {index} returned False for {text(node, 'name')}", file=sys.stderr)
                    sys.exit(1)
                sys.exit(0)
        if action.get_n_actions():
            if not action.do_action(0):
                print(f"AT-SPI action 0 returned False for {text(node, 'name')}", file=sys.stderr)
                sys.exit(1)
            sys.exit(0)
    if wanted_role is not None:
        for node in found:
            print(f"AT-SPI candidate role={text(node, 'get_role_name')!r} name={text(node, 'name')!r}",
                  file=sys.stderr)
    sys.exit(1)
sys.exit(2)
PY
a11y() { /usr/bin/python3 "$WORK/a11y.py" "$@"; }
a11y_click() { a11y click "$1" || fail "accessibility control not clickable: $1"; }
a11y_find() { a11y find "$1" || fail "accessibility control missing: $1"; }
a11y_absent() { a11y absent "$1" || fail "accessibility control still present: $1"; }
a11y_wait() {
    for _ in $(seq 1 80); do
        if a11y find "$1" 2>/dev/null; then return 0; fi
        sleep 0.1
    done
    fail "accessibility control did not appear: $1"
}
a11y_wait_absent() {
    for _ in $(seq 1 80); do
        if a11y absent "$1" 2>/dev/null; then return 0; fi
        sleep 0.1
    done
    fail "accessibility control did not disappear: $1"
}
a11y_wait_focus() {
    local chain=""
    for _ in $(seq 1 80); do
        if chain="$(a11y focused "$1" 2>/dev/null)"; then
            echo "focus: $chain"
            return 0
        fi
        sleep 0.1
    done
    a11y focus-dump >&2 || true
    fail "focus did not return to: $1 (last chain: $chain)"
}
shift_click_a11y() {
    a11y_wait "$1"
    local point x y
    point="$(a11y point "$1")" || fail "no screen position for $1"
    local tag
    read -r tag x y <<< "$point"
    [ "$tag" = "POINT" ] || fail "unexpected accessibility position: $point"
    Xdo keydown shift
    Xdo mousemove "$x" "$y" click 1
    Xdo keyup shift
    sleep 0.8
}

start_app "http://127.0.0.1:$PORT/page1.html"
wait_win '^Page One$' >/dev/null || fail "page 1 window did not appear"
sleep 0.8
shot 01_page.png

# 1. Shift-click opens the Peek panel (default: Shift-click).
Xdo keydown shift
Xdo mousemove 300 110 click 1
Xdo keyup shift
sleep 1.2
shot 02_peek_shift.png
a11y_absent "Every peek (Mission Control)"
if command -v tesseract >/dev/null 2>&1; then
    PEEK="$(peek_text 02_peek_shift.png)"
    HEADER="$(peek_header 02_peek_shift.png)"
    echo "$PEEK" | grep -qi "Peek Target Page" || fail "peek panel title/page missing: $PEEK"
    echo "$PEEK" | grep -qi "Inside the peek panel" || fail "peek panel page text missing: $PEEK"
    echo "$HEADER" | grep -qi "Keep as Tab" || fail "peek panel Keep as Tab missing: $HEADER"
fi
wait_win '^Page One$' >/dev/null || fail "original page title changed after peek-open"

# 2. Escape closes it; the original page is still there.
Xdo key Escape
sleep 0.5
shot 03_after_escape.png
if command -v tesseract >/dev/null 2>&1; then
    GONE="$(peek_text 03_after_escape.png)"
    echo "$GONE" | grep -qi "Inside the peek panel" && fail "peek panel still open after Escape: $GONE"
fi

# 3. Clicking beside the panel closes it.
Xdo keydown shift
Xdo mousemove 300 110 click 1
Xdo keyup shift
sleep 1.0
shot 04_peek_again.png
Xdo mousemove 195 400 click 1
sleep 0.5
shot 05_after_outside.png
if command -v tesseract >/dev/null 2>&1; then
    OUT="$(peek_text 05_after_outside.png)"
    echo "$OUT" | grep -qi "Inside the peek panel" && fail "peek panel still open after outside click: $OUT"
fi

# 4. Keep as Tab opens the page as a tab next to the first one.
Xdo keydown shift
Xdo mousemove 300 110 click 1
Xdo keyup shift
sleep 1.0
shot 06_peek_before_keep.png
Xdo key shift+Tab
sleep 0.2
Xdo key shift+Tab
sleep 0.2
Xdo key Return
wait_win '^Peek Target Page$' >/dev/null || fail "Keep as Tab did not open the peeked page as a tab"
sleep 0.6
shot 07_kept_tab.png
stop_app

# 5. Middle-click setting from shortcuts.ini opens the panel too.
cat > "$WORK/config/search-linux/shortcuts.ini" <<'EOF'
[general]
peek-click=middle
EOF
start_app "http://127.0.0.1:$PORT/page1.html"
wait_win '^Page One$' >/dev/null || fail "page 1 window did not appear (middle-click run)"
sleep 0.8
Xdo mousemove 300 110 click 2
sleep 1.2
shot 08_peek_middle.png
if command -v tesseract >/dev/null 2>&1; then
    MIDDLE="$(peek_text 08_peek_middle.png)"
    echo "$MIDDLE" | grep -qi "Inside the peek panel" || fail "middle-click peek did not open: $MIDDLE"
fi
Xdo key Escape
sleep 0.4
stop_app

# 6. Alt+Shift-click (Option+Shift-click) from shortcuts.ini opens the panel.
cat > "$WORK/config/search-linux/shortcuts.ini" <<'EOF'
[general]
peek-click=off
peek-click-alt-shift=true
EOF
start_app "http://127.0.0.1:$PORT/page1.html"
wait_win '^Page One$' >/dev/null || fail "page 1 window did not appear (alt+shift run)"
sleep 0.8
Xdo keydown alt
Xdo keydown shift
Xdo mousemove 300 110 click 1
Xdo keyup shift
Xdo keyup alt
sleep 1.2
shot 09_peek_alt_shift.png
if command -v tesseract >/dev/null 2>&1; then
    ALTSHIFT="$(peek_text 09_peek_alt_shift.png)"
    echo "$ALTSHIFT" | grep -qi "Inside the peek panel" ||
        fail "Alt+Shift-click peek did not open: $ALTSHIFT"
fi
Xdo key Escape
sleep 0.4
stop_app

# 7. Alt+Ctrl-click (Option+Command-click) from shortcuts.ini opens the panel.
cat > "$WORK/config/search-linux/shortcuts.ini" <<'EOF'
[general]
peek-click=off
peek-click-alt-ctrl=true
EOF
start_app "http://127.0.0.1:$PORT/page1.html"
wait_win '^Page One$' >/dev/null || fail "page 1 window did not appear (alt+ctrl run)"
sleep 0.8
Xdo keydown alt
Xdo keydown ctrl
Xdo mousemove 300 110 click 1
Xdo keyup ctrl
Xdo keyup alt
sleep 1.2
shot 10_peek_alt_ctrl.png
if command -v tesseract >/dev/null 2>&1; then
    ALTCTRL="$(peek_text 10_peek_alt_ctrl.png)"
    echo "$ALTCTRL" | grep -qi "Inside the peek panel" ||
        fail "Alt+Ctrl-click peek did not open: $ALTCTRL"
fi
Xdo key Escape
sleep 0.4
stop_app

# 8. Disabled combinations keep their default behaviour (no peek panel).
cat > "$WORK/config/search-linux/shortcuts.ini" <<'EOF'
[general]
peek-click=off
peek-click-alt-shift=false
peek-click-alt-ctrl=false
EOF
start_app "http://127.0.0.1:$PORT/page1.html"
wait_win '^Page One$' >/dev/null || fail "page 1 window did not appear (disabled run)"
sleep 0.8
Xdo keydown alt
Xdo keydown shift
Xdo mousemove 300 110 click 1
Xdo keyup shift
Xdo keyup alt
sleep 0.8
shot 11_no_peek_alt_shift.png
if command -v tesseract >/dev/null 2>&1; then
    NOALT="$(peek_header 11_no_peek_alt_shift.png)"
    echo "$NOALT" | grep -qi "Keep as Tab" && fail "disabled Alt+Shift-click opened a peek: $NOALT"
fi
if ! Xdo search --onlyvisible --name '^Page One$' >/dev/null 2>&1; then
    stop_app
    start_app "http://127.0.0.1:$PORT/page1.html"
    wait_win '^Page One$' >/dev/null || fail "page 1 window did not reappear (disabled run)"
    sleep 0.8
fi
Xdo keydown alt
Xdo keydown ctrl
Xdo mousemove 300 110 click 1
Xdo keyup ctrl
Xdo keyup alt
sleep 0.8
shot 12_no_peek_alt_ctrl.png
if command -v tesseract >/dev/null 2>&1; then
    NOCTRL="$(peek_header 12_no_peek_alt_ctrl.png)"
    echo "$NOCTRL" | grep -qi "Keep as Tab" && fail "disabled Alt+Ctrl-click opened a peek: $NOCTRL"
fi
stop_app

# 9. Mission Control overview: opt-in button, cards and non-destructive Escape.
cat > "$WORK/config/search-linux/shortcuts.ini" <<'EOF'
[general]
peek-click=shift
peek-mission=true
EOF
start_app "http://127.0.0.1:$PORT/mission-owner-one.html"
wait_win '^Mission Owner One$' >/dev/null || fail "Mission owner window did not appear"
sleep 0.8
Xdo key ctrl+comma
sleep 0.8
Xdo type --delay 20 "Mission Control"
sleep 0.5
Xdo mousemove 420 100 click 1
sleep 0.5
shot 13_settings_mission.png
Xdo mousemove 600 650
for _ in $(seq 1 45); do Xdo click 5; done
sleep 0.5
shot 13_settings_mission_bottom.png
a11y_find "Mission Control for peeks"
a11y_click "Close"
sleep 0.5
shot 13_mission_owner.png
Xdo keydown shift
Xdo mousemove 300 110 click 1
Xdo keyup shift
sleep 0.8
shift_click_a11y "Open Mission B"
shift_click_a11y "Open Mission C"
Xdo key ctrl+t
sleep 0.4
Xdo key ctrl+l
Xdo type --delay 5 "http://127.0.0.1:$PORT/mission-owner-two.html"
Xdo key Return
wait_win '^Mission Owner Two$' >/dev/null || fail "second Mission owner did not open"
sleep 0.6
Xdo keydown shift
Xdo mousemove 300 110 click 1
Xdo keyup shift
sleep 0.8
a11y_click "Every peek (Mission Control)"
sleep 0.8
shot 13_mission_open.png
a11y_find "Back to peek"
a11y_find "Close all peeks"
a11y_find "Mission Owner One — 3 peeks"
a11y_find "Mission Owner Two — 1 peek"
a11y_wait "Bring Mission A to front"
a11y_wait "Bring Mission B to front"
a11y_wait "Bring Mission C to front"
a11y_wait "Bring Mission D to front"
a11y_wait "Snapshot of Mission D"
focus_win '^Mission Owner Two$'
a11y_wait_focus "Back to peek"
# Plain and unrecognized modified keys stay inside the overview.
KEYS_BEFORE="$(grep -c 'GET /mission-key-' "$WORK/http.log" || true)"
Xdo key x
Xdo key ctrl+alt+x
sleep 0.2
KEYS_AFTER="$(grep -c 'GET /mission-key-' "$WORK/http.log" || true)"
[ "$KEYS_AFTER" = "$KEYS_BEFORE" ] || fail "swallowed overview key reached a covered peek"
a11y_find "Back to peek"
a11y_wait_focus "Back to peek"
# Escape dismisses only the overview and restores the visible peek's focus.
Xdo key Escape
a11y_wait_absent "Back to peek"
a11y_wait_focus "Mission D"
Xdo key z
wait_log "GET /mission-key-Mission-D-z"
a11y_find "Every peek (Mission Control)"
# A recognized modified shortcut closes first, then reaches its target.
a11y_wait "Every peek (Mission Control)"
a11y_click "Every peek (Mission Control)"
a11y_wait "Back to peek"
Xdo key ctrl+Tab
wait_win '^Mission Owner One$' >/dev/null || fail "modified tab shortcut did not work in overview"
a11y_wait_absent "Back to peek"
a11y_wait_focus "Mission C"
Xdo key u
wait_log "GET /mission-key-Mission-C-u"
a11y_find "Every peek (Mission Control)"
a11y_click "Every peek (Mission Control)"
a11y_wait "Back to peek"
Xdo key ctrl+Tab
wait_win '^Mission Owner Two$' >/dev/null || fail "second modified tab shortcut did not work"
a11y_wait_absent "Back to peek"
a11y_wait_focus "Mission D"
Xdo key i
wait_log "GET /mission-key-Mission-D-i"
# Ctrl+W also closes only the overview, not the peek or owner tab.
a11y_click "Every peek (Mission Control)"
a11y_wait "Back to peek"
Xdo key ctrl+w
a11y_wait_absent "Back to peek"
a11y_wait_focus "Mission D"
Xdo key o
wait_log "GET /mission-key-Mission-D-o"
a11y_absent "Bring Mission C to front"
a11y_find "Every peek (Mission Control)"
shot 14_mission_escape.png

# Back, outside click and Escape also dismiss only the overview.
a11y_click "Every peek (Mission Control)"
sleep 0.5
a11y_click "Back to peek"
sleep 0.4
a11y_absent "Back to peek"
a11y_find "Every peek (Mission Control)"
a11y_click "Every peek (Mission Control)"
sleep 0.5
Xdo mousemove 20 750 click 1
sleep 0.4
a11y_absent "Back to peek"
a11y_find "Every peek (Mission Control)"
a11y_click "Every peek (Mission Control)"
sleep 0.5
Xdo key Escape
sleep 0.5
a11y_absent "Back to peek"
a11y_find "Every peek (Mission Control)"

# Picking parked B activates its owner and promotes it without losing A/C/D.
a11y_click "Every peek (Mission Control)"
sleep 0.5
a11y_click "Bring Mission B to front"
sleep 0.6
wait_win '^Mission Owner One$' >/dev/null || fail "card selection did not activate Mission Owner One"
a11y_absent "Back to peek"
a11y_click "Every peek (Mission Control)"
sleep 0.5
a11y_wait "Snapshot of Mission B"
[ "$(a11y description 'Bring Mission B to front')" = "In front" ] ||
    fail "Mission B was not promoted to the top"
a11y_find "Bring Mission A to front"
a11y_find "Bring Mission C to front"
a11y_find "Bring Mission D to front"

# A parked card closes without disturbing the active stack or overview.
a11y_click "Close Mission D"
sleep 0.6
a11y_find "Back to peek"
a11y_absent "Bring Mission D to front"
a11y_find "Bring Mission A to front"
a11y_find "Bring Mission B to front"
a11y_find "Bring Mission C to front"

# The promoted order is bottom A -> C -> B(top), not a destructive reorder.
Xdo key Escape
sleep 0.4
Xdo key Escape
sleep 0.5
a11y_click "Every peek (Mission Control)"
sleep 0.5
[ "$(a11y description 'Bring Mission C to front')" = "In front" ] ||
    fail "C did not follow promoted B in stack order"
a11y_absent "Bring Mission B to front"
Xdo key Escape
sleep 0.4
Xdo key Escape
sleep 0.5
a11y_click "Every peek (Mission Control)"
sleep 0.5
[ "$(a11y description 'Bring Mission A to front')" = "In front" ] ||
    fail "A did not remain at the bottom after B and C closed"
Xdo key Escape
sleep 0.4

# Rebuild A -> B -> C, then close non-top B from the overview.
shift_click_a11y "Open Mission B"
shift_click_a11y "Open Mission C"
a11y_click "Every peek (Mission Control)"
sleep 0.5
shot 15_before_arbitrary_close.png
a11y_wait "Close Mission C"
a11y_wait "Close Mission B"
a11y_click "Close Mission B"
sleep 0.6
a11y_find "Back to peek"
a11y_absent "Bring Mission B to front"
a11y_wait "Bring Mission A to front"
a11y_wait "Bring Mission C to front"
a11y_wait "Mission Owner One — 2 peeks"
[ "$(a11y description 'Bring Mission C to front')" = "In front" ] ||
    fail "arbitrary close changed the remaining top"

# Picking bottom A from A -> C produces C -> A(top).
a11y_click "Bring Mission A to front"
sleep 0.5
a11y_absent "Back to peek"
a11y_click "Every peek (Mission Control)"
sleep 0.5
[ "$(a11y description 'Bring Mission A to front')" = "In front" ] ||
    fail "bottom A was not promoted"
Xdo key Escape
sleep 0.4
Xdo key Escape
sleep 0.5
a11y_click "Every peek (Mission Control)"
sleep 0.5
[ "$(a11y description 'Bring Mission C to front')" = "In front" ] ||
    fail "C did not remain above A after bottom promotion"

# Close All destroys every peek, never the owner tabs.
a11y_click "Close all peeks"
sleep 0.7
a11y_absent "Back to peek"
a11y_absent "Every peek (Mission Control)"
a11y_absent "Bring Mission C to front"
Xdo key ctrl+Tab
wait_win '^Mission Owner Two$' >/dev/null || fail "Close All closed Mission Owner Two tab"
Xdo key ctrl+Tab
wait_win '^Mission Owner One$' >/dev/null || fail "Close All closed Mission Owner One tab"
shot 16_mission_close_all.png

# Overview pauses every peek; closing resumes only the active top.
Xdo key ctrl+l
Xdo type --delay 5 "http://127.0.0.1:$PORT/mission-media-owner.html"
Xdo key Return
wait_win '^Mission Media Owner$' >/dev/null || fail "media owner did not open"
sleep 0.6
Xdo keydown shift
Xdo mousemove 300 110 click 1
Xdo keyup shift
sleep 0.8
a11y_wait "Mission Media"
Xdo mousemove 480 400 click 1
wait_log "GET /media-playing"
PLAY_BEFORE="$(grep -c 'GET /media-playing' "$WORK/http.log" || true)"
a11y_click "Every peek (Mission Control)"
wait_log "GET /media-paused"
a11y_find "Back to peek"
Xdo key Escape
sleep 0.8
PLAY_AFTER="$(grep -c 'GET /media-playing' "$WORK/http.log" || true)"
[ "$PLAY_AFTER" -gt "$PLAY_BEFORE" ] || fail "active peek media did not resume after overview"

# Disabling the setting closes an already-open overview and hides its button.
focus_win '^Mission Media Owner$'
Xdo key ctrl+comma
sleep 0.8
Xdo type --delay 20 "Mission Control"
sleep 0.5
Xdo mousemove 420 100 click 1
sleep 0.5
a11y_wait "Mission Control for peeks"
focus_win '^Mission Media Owner$'
a11y_click "Every peek (Mission Control)"
a11y_wait "Back to peek"
focus_win '^Settings$'
Xdo mousemove 600 650
for _ in $(seq 1 500); do Xdo click 5; done
sleep 0.5
# GTK reports stale extents and no action for this scrolled checkbox; the
# private 960x720 Settings window places its bottom-row checkbox here.
Xdo mousemove 350 621 click 1
a11y_wait_absent "Back to peek"
a11y_wait_absent "Every peek (Mission Control)"
Xdo mousemove 350 621 click 1
a11y_wait "Every peek (Mission Control)"
a11y_click "Close"
a11y_wait_absent "Mission Control for peeks"
shot 17_mission_setting_toggle.png

# Reset All has the same invariant even when Settings was opened first.
focus_win '^Mission Media Owner$'
Xdo key ctrl+comma
sleep 0.8
Xdo type --delay 20 "Reset all settings"
sleep 0.5
Xdo mousemove 420 100 click 1
sleep 0.5
a11y_wait "Reset All Settings…"
focus_win '^Mission Media Owner$'
a11y_click "Every peek (Mission Control)"
a11y_wait "Back to peek"
focus_win '^Settings$'
a11y_click "Reset All Settings…"
a11y_wait "Reset to Defaults"
focus_win '^Reset Settings$'
a11y_click "Reset to Defaults"
a11y_wait_absent "Back to peek"
a11y_wait_absent "Every peek (Mission Control)"
shot 18_mission_setting_reset.png
stop_app

echo "link peek UI: all passed"
