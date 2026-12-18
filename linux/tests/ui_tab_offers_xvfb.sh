#!/bin/bash
# Xvfb UI test for tab offers (#534): clicking the tab you are on turns its
# row into an address field; typing raises the list of offers under it:
#   - the open tabs that answer to what was typed (the tab being edited never
#     offers itself; a tab that does not match is not offered)
#   - no offer without a match; a search row for words that are no address
#   - the list is walked with ↓ and taken with Return, or clicked with the
#     pointer, and a taken tab offer brings that tab to the front
#   - Return in the field goes where what was typed points, in this tab
#   - Ctrl+Return opens a typed address in a new tab behind, keeping the
#     page of the tab being edited (TabEditAsideTests on the Mac)
#   - Escape leaves the tab as it was
# Uses its own session bus, Xvfb display and accessibility bus, so the
# assertions run through AT-SPI and no desktop is touched.
#
#   make -C linux && ./tests/ui_tab_offers_xvfb.sh
#
# Needs Xvfb, /tmp/xdo/usr/bin/xdotool (or XDOTOOL=...), python3, /usr/bin/python3
# with GI Atspi, dbus-run-session and gdbus.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:167}"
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
cat > /tmp/search-atspi-check.py <<'PY'
import gi
gi.require_version("Atspi", "2.0")
from gi.repository import Atspi
PY
if ! /usr/bin/python3 /tmp/search-atspi-check.py >/dev/null 2>&1; then
    rm -f /tmp/search-atspi-check.py
    echo "missing required Python GI Atspi bindings for /usr/bin/python3" >&2
    exit 2
fi
rm -f /tmp/search-atspi-check.py

if [ "${SEARCH_TABOFFERS_UI_DBUS:-0}" != "1" ]; then
    export SEARCH_TABOFFERS_UI_DBUS=1
    exec dbus-run-session -- "$0" "$@"
fi
if [ ! -x "$LINUX/search.bin" ]; then
    echo "missing $LINUX/search.bin — run make -C linux first" >&2
    exit 2
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-taboffers-ui.XXXXXX")"
export XDG_RUNTIME_DIR="$WORK/runtime"
mkdir -p "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
Xdo() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" "$@"; }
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
        cp "$WORK"/*.png "$UI_SHOT_DIR"/ 2>/dev/null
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
EOF
page() { # file title
    cat > "$WORK/pages/$1.html" <<EOF
<!doctype html><html><head><title>$2</title>
<style>body{font:24px sans-serif;padding:30px;background:#eef6ff}</style>
</head><body><h1>$2</h1></body></html>
EOF
}
page page1 "Alpha Docs"
page page2 "Beta Video"
page page3 "Gamma Mail"
page page4 "Delta Same Tab"
page page5 "Epsilon Aside"
page page6 "Zeta Inline"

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

if ! Xdo getdisplaygeometry >/dev/null 2>&1; then
    Xvfb ":$DISPLAY_NAME" -screen 0 1400x900x24 -nolisten tcp >"$WORK/xvfb.log" 2>&1 &
    xvfb_pid=$!
    for _ in $(seq 1 50); do
        if Xdo getdisplaygeometry >/dev/null 2>&1; then break; fi
        sleep 0.1
    done
fi
Xdo getdisplaygeometry >/dev/null 2>&1 || fail "could not start Xvfb on :$DISPLAY_NAME"

app_pid=""
start_app() {
    DISPLAY=":$DISPLAY_NAME" GDK_BACKEND=x11 \
        XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \
        "$LINUX/search" \
        "file://$WORK/pages/page1.html" \
        "file://$WORK/pages/page2.html" \
        "file://$WORK/pages/page3.html" >"$WORK/app.log" 2>&1 &
    app_pid=$!
}
wait_win() {
    local pattern="$1" wid=""
    for _ in $(seq 1 120); do
        wid="$(Xdo search --onlyvisible --name "$pattern" 2>/dev/null | head -1 || true)"
        if [ -n "$wid" ]; then echo "$wid"; return 0; fi
        sleep 0.2
    done
    local w
    for w in $(Xdo search --onlyvisible --name '.' 2>/dev/null || true); do
        echo "window: $(Xdo getwindowname "$w" 2>/dev/null || true)" >&2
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
if command == "texts":
    for node in walk(desktop):
        try:
            if text(node, "get_role_name") not in ("text", "entry"):
                continue
            comp = node.get_component()
            rect = comp.get_extents(Atspi.CoordType.SCREEN) if comp else None
            showing = node.get_state_set().contains(Atspi.StateType.SHOWING)
            print(repr(text(node, "name")), repr(text(node, "description")),
                  "showing=" + str(showing),
                  (rect.x, rect.y, rect.width, rect.height) if rect else None)
        except Exception:
            continue
    sys.exit(0)
if command == "chain":
    for node in walk(desktop):
        try:
            if not node.get_state_set().contains(Atspi.StateType.FOCUSED):
                continue
        except Exception:
            continue
        current = node
        while current is not None:
            print(text(current, "get_role_name"), repr(text(current, "name")),
                  repr(text(current, "description")))
            try:
                current = current.get_parent()
            except Exception:
                current = None
    sys.exit(0)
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
if command == "point":
    wanted_role = sys.argv[3] if len(sys.argv) > 3 and sys.argv[3] else None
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
    wanted_role = sys.argv[3] if len(sys.argv) > 3 and sys.argv[3] else None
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
a11y_absent() { a11y absent "$1"; }
a11y_wait() {
    for _ in $(seq 1 100); do
        if a11y find "$1" 2>/dev/null; then return 0; fi
        sleep 0.1
    done
    fail "accessibility control did not appear: $1"
}
a11y_wait_absent() {
    for _ in $(seq 1 100); do
        if a11y absent "$1" 2>/dev/null; then return 0; fi
        sleep 0.1
    done
    fail "accessibility control did not disappear: $1"
}
a11y_wait_focus() {
    local chain=""
    for _ in $(seq 1 100); do
        if chain="$(a11y focused "$1" 2>/dev/null)"; then
            echo "focus: $chain"
            return 0
        fi
        sleep 0.1
    done
    shot fail-focus.png
    a11y focus-dump >&2 || true
    a11y chain >&2 || true
    a11y texts >&2 || true
    fail "focus did not return to: $1 (last chain: $chain)"
}
click_row() { # 1-based tab row in the column: real pointer click at its centre
    local index="$1" wid="$2" x y
    wid="$(wait_win "$2")" || fail "window did not appear: $2"
    eval "$(Xdo getwindowgeometry --shell "$wid")"
    x=$((X + 60))
    y=$((Y + 55 + (index - 1) * 28))
    echo "click row $index at $x,$y"
    Xdo mousemove "$x" "$y"
    Xdo click 1
}
click_a11y() { # accessible name [role]: a real pointer click on its centre
    a11y_wait "$1"
    local point tag x y
    point="$(a11y point "$1" "${2:-}")" || fail "no screen position for $1"
    read -r tag x y <<< "$point"
    [ "$tag" = "POINT" ] || fail "unexpected accessibility position: $point"
    echo "click $1 at $x,$y"
    Xdo mousemove "$x" "$y"
    Xdo click 1
}
shot() { DISPLAY=":$DISPLAY_NAME" import -window root "$WORK/$1" 2>/dev/null || true; }

# ── Phase 1: clicking the active tab opens its address field ────────────────
start_app
wait_win 'Gamma Mail' >/dev/null || fail "browser window did not appear"
focus_win 'Gamma Mail'
a11y_wait 'Tab: Gamma Mail'
a11y_absent 'Edit tab address' || fail "address field present before any click"
click_row 3 'Gamma Mail'
a11y_wait_focus 'Edit tab address'
shot 01-edit-field.png

# ── Phase 2: offers while typing — matching tab, no self, no non-match ──────
Xdo key ctrl+a
Xdo type --delay 40 'alp'
a11y_wait 'Tab offer: Alpha Docs'
a11y_wait_focus 'Edit tab address'
a11y absent 'Tab offer: Gamma Mail' || fail "the tab being edited offered itself"
a11y absent 'Tab offer: Beta Video' || fail "a tab that does not match was offered"
shot 02-offers-alpha.png

# ↓ then Return takes the offered tab: Alpha Docs comes to the front.
Xdo key Down
a11y_wait_focus 'Edit tab address'
Xdo key Return
a11y_wait_absent 'Edit tab address'
wait_win 'Alpha Docs' >/dev/null || fail "the offered tab was not brought to the front"
focus_win 'Alpha Docs'

# ── Phase 3: no offer without a match; a search row for words ───────────────
click_row 1 'Alpha Docs'
a11y_wait_focus 'Edit tab address'
Xdo key ctrl+a
Xdo type --delay 40 'qqq'
a11y_wait 'Search: qqq'
a11y absent 'Tab offer: Beta Video' || fail "a non-matching tab was offered for qqq"
a11y absent 'Tab offer: Gamma Mail' || fail "a non-matching tab was offered for qqq"
a11y absent 'Tab offer: Alpha Docs' || fail "the tab being edited offered itself"
shot 03-search-row.png
Xdo key Escape
a11y_wait_absent 'Edit tab address'
a11y_wait_absent 'Search: qqq'

# ── Phase 4: clicking an offer brings that tab to the front ─────────────────
click_row 1 'Alpha Docs'
a11y_wait_focus 'Edit tab address'
Xdo key ctrl+a
Xdo type --delay 40 'beta'
a11y_wait 'Tab offer: Beta Video'
a11y absent 'Tab offer: Alpha Docs' || fail "the tab being edited offered itself"
a11y click 'Tab offer: Beta Video' 'button' || fail "the offer row is not clickable"
a11y_wait_absent 'Edit tab address'
wait_win 'Beta Video' >/dev/null || fail "clicking the offer did not bring Beta Video to the front"
focus_win 'Beta Video'

# ── Phase 5: Return in the field goes where what was typed points ───────────
click_row 3 'Beta Video'
wait_win 'Gamma Mail' >/dev/null || fail "clicking the row did not activate Gamma Mail"
focus_win 'Gamma Mail'
# Keep clear of the double-click interval: the second click edits the tab.
Xdo mousemove 800 400
sleep 0.6
click_row 3 'Gamma Mail'
a11y_wait_focus 'Edit tab address'
Xdo key ctrl+a
Xdo type --delay 20 "file://$WORK/pages/page6.html"
Xdo key Return
a11y_wait_absent 'Edit tab address'
wait_win 'Zeta Inline' >/dev/null || fail "Return did not go to the typed address in the tab"
focus_win 'Zeta Inline'

# ── Phase 6: Ctrl+Return opens a typed address in a new tab behind ──────────
click_row 3 'Zeta Inline'
a11y_wait_focus 'Edit tab address'
Xdo key ctrl+a
Xdo type --delay 20 "file://$WORK/pages/page5.html"
Xdo keydown ctrl
Xdo key Return
Xdo keyup ctrl
a11y_wait_absent 'Edit tab address'
a11y_wait 'Tab: Epsilon Aside'
wait_win 'Zeta Inline' >/dev/null || fail "Ctrl+Return took the page away from the edited tab"
shot 04-aside.png

# ── Phase 7: Escape leaves the tab as it was ────────────────────────────────
click_row 3 'Zeta Inline'
a11y_wait_focus 'Edit tab address'
Xdo key ctrl+a
Xdo type --delay 30 'beta'
a11y_wait 'Tab offer: Beta Video'
Xdo key Escape
a11y_wait_absent 'Edit tab address'
a11y_wait_absent 'Tab offer: Beta Video'
wait_win 'Zeta Inline' >/dev/null || fail "Escape changed the page of the tab"

# ── Phase 8: clicking elsewhere keeps what was typed, as Return does ────────
click_row 3 'Zeta Inline'
a11y_wait_focus 'Edit tab address'
Xdo key ctrl+a
Xdo type --delay 20 "file://$WORK/pages/page4.html"
# A click on the page, away from the field: the edit ends and the address goes.
Xdo mousemove 900 500
Xdo click 1
a11y_wait_absent 'Edit tab address'
wait_win 'Delta Same Tab' >/dev/null || fail "clicking elsewhere did not keep what was typed"

# Shut the app down cleanly before leaving.
kill "$app_pid" 2>/dev/null || true
wait "$app_pid" 2>/dev/null || true
app_pid=""

echo "ui_tab_offers: all passed"
