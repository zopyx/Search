#!/bin/bash
# Xvfb UI test for TidyTitles parity (Mac TidyTitlesTests /
# TidyTitlesSearchTests): the tab list shows the tidied title, the page's own
# title is still used for tab offers (words cut by the tidy pass stay
# findable), and a private tab's title is never tidied.
# Uses its own session bus, Xvfb display (:207 by default) and accessibility
# bus, so the assertions run through AT-SPI and no desktop is touched.
#
#   make -C linux && ./tests/ui_a11y_tidy_xvfb.sh
#
# Needs Xvfb, /tmp/xdo/usr/bin/xdotool (or XDOTOOL=...), python3, /usr/bin/python3
# with GI Atspi, dbus-run-session and gdbus.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NUM="${UI_DISPLAY:-:207}"
DISPLAY_NUM="${DISPLAY_NUM#:}"
XDOTOOL="${XDOTOOL:-/tmp/xdo/usr/bin/xdotool}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

find_tool() {
    local tool="$1" candidate
    if command -v "$tool" >/dev/null 2>&1; then command -v "$tool"; return 0; fi
    for candidate in "/usr/libexec/$tool" "/usr/lib/$tool" "/usr/lib/at-spi2/$tool"; do
        if [ -x "$candidate" ]; then printf '%s\n' "$candidate"; return 0; fi
    done
    return 1
}
for tool in Xvfb python3 "$XDOTOOL" dbus-run-session gdbus /usr/bin/python3; do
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
cat > /tmp/search-a11y-tidy-check.py <<'PY'
import gi
gi.require_version("Atspi", "2.0")
from gi.repository import Atspi
PY
if ! /usr/bin/python3 /tmp/search-a11y-tidy-check.py >/dev/null 2>&1; then
    rm -f /tmp/search-a11y-tidy-check.py
    echo "missing required Python GI Atspi bindings for /usr/bin/python3" >&2
    exit 2
fi
rm -f /tmp/search-a11y-tidy-check.py

if [ "${SEARCH_A11Y_TIDY_UI_DBUS:-0}" != "1" ]; then
    export SEARCH_A11Y_TIDY_UI_DBUS=1
    exec dbus-run-session -- "$0" "$@"
fi
if [ ! -x "$LINUX/search.bin" ]; then
    echo "missing $LINUX/search.bin — run make -C linux first" >&2
    exit 2
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-a11y-tidy-ui.XXXXXX")"
export XDG_RUNTIME_DIR="$WORK/runtime"
mkdir -p "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
Xdo() { DISPLAY=":$DISPLAY_NUM" "$XDOTOOL" "$@"; }
xvfb_pid=""
app_pid=""
a11y_bus_pid=""
a11y_registry_pid=""
cleanup() {
    set +e
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null
    [ -n "$a11y_registry_pid" ] && kill "$a11y_registry_pid" 2>/dev/null
    [ -n "$a11y_bus_pid" ] && kill "$a11y_bus_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ -n "${UI_SHOT_DIR:-}" ]; then
        mkdir -p "$UI_SHOT_DIR"
        cp "$WORK"/*.png "$WORK/app.log" "$UI_SHOT_DIR"/ 2>/dev/null
    fi
    if [ "${KEEP_UI_WORK:-0}" = "1" ]; then echo "kept $WORK" >&2; else rm -rf "$WORK"; fi
}
trap cleanup EXIT

fail() { echo "FAIL: $*" >&2; exit 1; }

mkdir -p "$WORK/config/search-linux" "$WORK/data" "$WORK/pages"
cat > "$WORK/config/search-linux/settings.ini" <<'EOF'
[general]
welcomed=true
engine=google
theme=light
block-ads=false
restore-session=false
sidebar=true
tidy-titles=true
EOF
RAW_TITLE="(3) Screen sharing pill with a long title by harshith-ashok - Pull Request #1592 | GitHub"
cat > "$WORK/pages/tidy.html" <<EOF
<!doctype html><html><head><title>$RAW_TITLE</title>
<style>body{font:24px sans-serif;padding:30px;background:#eef6ff}</style>
</head><body><h1>First page body</h1></body></html>
EOF
cat > "$WORK/pages/beta.html" <<'EOF'
<!doctype html><html><head><title>Beta Video</title>
<style>body{font:24px sans-serif;padding:30px;background:#eef6ff}</style>
</head><body><h1>Second page body</h1></body></html>
EOF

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

if [ -e "/tmp/.X11-unix/X$DISPLAY_NUM" ]; then
    fail "display :$DISPLAY_NUM is already in use; set UI_DISPLAY"
fi
Xvfb ":$DISPLAY_NUM" -screen 0 1400x900x24 -nolisten tcp >"$WORK/xvfb.log" 2>&1 &
xvfb_pid=$!
for _ in $(seq 1 50); do
    if Xdo getdisplaygeometry >/dev/null 2>&1; then break; fi
    sleep 0.1
done
Xdo getdisplaygeometry >/dev/null 2>&1 || fail "could not start Xvfb on :$DISPLAY_NUM"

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


def names(node):
    return (text(node, "name"), text(node, "description"))


command = sys.argv[1]
wanted = sys.argv[2] if len(sys.argv) > 2 else None
if command in ("find", "absent"):
    found = any(wanted in names(node) for node in walk(desktop))
    sys.exit((0 if found else 1) if command == "find" else (1 if found else 0))
if command in ("find-sub", "absent-sub"):
    found = any(wanted in name or wanted in desc
                for name, desc in (names(node) for node in walk(desktop)))
    sys.exit((0 if found else 1) if command == "find-sub" else (1 if found else 0))
if command == "point":
    wanted_role = sys.argv[3] if len(sys.argv) > 3 and sys.argv[3] else None
    for node in walk(desktop):
        if wanted not in names(node):
            continue
        if wanted_role is not None and text(node, "get_role_name") != wanted_role:
            continue
        component = node.get_component()
        if component is None:
            continue
        rect = component.get_extents(Atspi.CoordType.SCREEN)
        print("POINT", int(rect.x + rect.width / 2), int(rect.y + rect.height / 2))
        sys.exit(0)
    sys.exit(1)
sys.exit(2)
PY
a11y() { /usr/bin/python3 "$WORK/a11y.py" "$@"; }
a11y_wait_sub() {
    for _ in $(seq 1 100); do
        if a11y find-sub "$1" 2>/dev/null; then return 0; fi
        sleep 0.1
    done
    fail "accessibility text did not appear: $1"
}
a11y_wait() {
    for _ in $(seq 1 100); do
        if a11y find "$1" 2>/dev/null; then return 0; fi
        sleep 0.1
    done
    fail "accessibility control did not appear: $1"
}
shot() { DISPLAY=":$DISPLAY_NUM" import -window root "$WORK/$1" 2>/dev/null || true; }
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
click_row() {
    local index="$1" wid x y
    wid="$(wait_win "$2")" || fail "window did not appear: $2"
    eval "$(Xdo getwindowgeometry --shell "$wid")"
    x=$((X + 60))
    y=$((Y + 55 + (index - 1) * 28))
    Xdo mousemove "$x" "$y"
    Xdo click 1
}

DISPLAY=":$DISPLAY_NUM" GDK_BACKEND=x11 \
    XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \
    WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 \
    "$LINUX/search" "file://$WORK/pages/tidy.html" "file://$WORK/pages/beta.html" \
    >"$WORK/app.log" 2>&1 &
app_pid=$!

wait_win 'Beta Video' >/dev/null || fail "browser window did not appear"
focus_win 'Beta Video'
a11y_wait 'Tab: Beta Video'

# The long title is tidied in the tab list: noisy site suffix and the cut
# words (harshith, 1592) are gone, and the beginning is kept.
a11y_wait_sub 'Tab: Screen sharing pill with a long title by'
a11y absent-sub 'GitHub' || fail "noisy GitHub suffix still in the tab title"
a11y absent-sub 'harshith' || fail "long title was not shortened"
shot 01-tidied-tab.png

# The page's own title is still what tab offers search: the words the tidy
# pass cut ("1592") find the open tab, shown under its original title.
click_row 2 'Beta Video'
a11y_wait 'Edit tab address'
Xdo key ctrl+a
Xdo type --delay 30 '1592'
a11y_wait_sub 'Tab offer: (3) Screen sharing pill'
a11y find-sub 'Pull Request #1592' || fail "tab offer did not keep the own title"
shot 02-offer-own-title.png
Xdo key Escape

# A private tab's title is never tidied (Mac TidyTitlesTests): opening the
# same page in a private tab brings the full title, suffix included, back.
Xdo key ctrl+shift+n
a11y_wait 'Tab: Private'
sleep 0.3
Xdo key ctrl+l
Xdo type --delay 10 "file://$WORK/pages/tidy.html"
Xdo key Return
a11y_wait_sub 'GitHub'
shot 03-private-untidied.png

kill "$app_pid" 2>/dev/null || true
wait "$app_pid" 2>/dev/null || true
app_pid=""

if grep -qiE "Gtk-WARNING|CSS" "$WORK/app.log"; then
    echo "FAIL: GTK/CSS warnings in app.log" >&2
    cat "$WORK/app.log" >&2
    exit 1
fi

echo "a11y tidy UI: all passed"
