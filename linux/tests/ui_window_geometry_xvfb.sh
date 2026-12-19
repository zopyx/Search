#!/bin/bash
# Xvfb UI test for per-window / per-profile window geometry persistence.
# Uses display :203 (UI_DISPLAY overrides) and /tmp/xdo/usr/bin/xdotool.
#
#   make -C linux && ./linux/tests/ui_window_geometry_xvfb.sh
#
# Checks: two open windows save their size and position to session.ini under
# window0/window1 and reopen with that geometry; off-screen oversized saved
# geometry is clamped to the monitor; another profile restores its own saved
# geometry without touching Personal's session.ini.
set -euo pipefail

export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:203}"
DISPLAY_NAME="${DISPLAY_NAME#:}"
XDOTOOL="${XDOTOOL:-/tmp/xdo/usr/bin/xdotool}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in Xvfb "$XDOTOOL"; do
    if ! command -v "$tool" >/dev/null 2>&1 && [ ! -x "$tool" ]; then
        echo "missing required tool: $tool" >&2
        exit 2
    fi
done
if [ ! -x "$LINUX/search.bin" ]; then
    echo "missing $LINUX/search.bin — run make -C linux first" >&2
    exit 2
fi
if DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1; then
    echo "FAIL: display :$DISPLAY_NAME is already in use" >&2
    exit 2
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-geometry-ui.XXXXXX")"
xvfb_pid=""
app_pid=""
cleanup() {
    set +e
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ "${KEEP_UI_WORK:-0}" = "1" ]; then
        echo "kept $WORK" >&2
    else
        rm -rf "$WORK"
    fi
}
trap cleanup EXIT

xdo() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" "$@"; }
fail() {
    echo "FAIL: $*" >&2
    [ -f "$WORK/app.log" ] && cat "$WORK/app.log" >&2 || true
    exit 1
}

write_settings() { # dir
    mkdir -p "$1"
    cat > "$1/settings.ini" <<'EOF'
[general]
engine=google
theme=light
proxy=
block-ads=false
restore-session=true
sidebar=true
sidebar-bookmarks=false
bookmarks-bar=true
EOF
}

write_session() { # path window-count width height x y [second width height x y]
    local path="$1" count="$2" w="$3" h="$4" x="$5" y="$6"
    mkdir -p "$(dirname "$path")"
    cat > "$path" <<EOF
[session]
active-space=0
space-count=1
pin-count=0
closed-count=0
window-count=$count

[window0]
width=$w
height=$h
x=$x
y=$y

[space0]
name=Personal
color=0
active=0
tab-count=0
group-count=0
split-count=0
EOF
    if [ "$count" -ge 2 ]; then
        cat >> "$path" <<EOF

[window1]
width=${7:-520}
height=${8:-410}
x=${9:-470}
y=${10:-330}
EOF
    fi
}

launch_app() {
    DISPLAY=":$DISPLAY_NAME" GDK_BACKEND=x11 \
        XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \
        WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 \
        "$@" >"$WORK/app.log" 2>&1 &
    app_pid=$!
}

window_ids() { xdo search --onlyvisible --name '^Search$' 2>/dev/null || true; }
count_windows() { window_ids | wc -l | tr -d ' '; }

wait_windows() { # count timeout-tenths
    local want="$1" ticks="${2:-100}"
    for _ in $(seq 1 "$ticks"); do
        [ "$(count_windows)" = "$want" ] && return 0
        sleep 0.2
    done
    fail "expected $want window(s), found $(count_windows)"
}

geometry_of() { # wid -> sets X Y WIDTH HEIGHT
    eval "$(xdo getwindowgeometry --shell "$1")"
}

wait_geometry() { # wid width height x y
    local wid="$1" ew="$2" eh="$3" ex="$4" ey="$5"
    for _ in $(seq 1 60); do
        geometry_of "$wid"
        if [ "$WIDTH" = "$ew" ] && [ "$HEIGHT" = "$eh" ] &&
           [ "$X" = "$ex" ] && [ "$Y" = "$ey" ]; then
            return 0
        fi
        sleep 0.2
    done
    fail "window $wid is ${WIDTH}x${HEIGHT}+${X}+${Y}, expected ${ew}x${eh}+${ex}+${ey}"
}

wait_geometry_set() { # "W H X Y" "W H X Y" ...
    local want="$1"
    for _ in $(seq 1 60); do
        local got=""
        local wid
        for wid in $(window_ids); do
            geometry_of "$wid"
            got+="${WIDTH} ${HEIGHT} ${X} ${Y}"$'\n'
        done
        got="$(printf '%s' "$got" | sort)"
        if [ "$got" = "$want" ]; then return 0; fi
        sleep 0.2
    done
    fail "window geometries did not match; got: $(printf '%s' "$got" | tr '\n' ';')"
}

focus_window() { # wid
    geometry_of "$1"
    xdo mousemove $((X + WIDTH / 2)) $((Y + HEIGHT / 2))
    xdo click 1
    sleep 0.2
}

quit_app() {
    # Quit through the app (Ctrl+Q) so it persists geometry on shutdown.
    local wid
    wid="$(window_ids | head -1 || true)"
    if [ -n "$wid" ]; then
        focus_window "$wid"
        xdo key ctrl+q
    fi
    for _ in $(seq 1 50); do
        kill -0 "$app_pid" 2>/dev/null || { app_pid=""; return 0; }
        sleep 0.1
    done
    fail "app did not exit after Ctrl+Q"
}

ini_get() { # file section key
    awk -v sec="[$2]" -v key="$3" '
        $0 == sec { insec = 1; next }
        /^\[/ { insec = 0 }
        insec && index($0, key "=") == 1 { print substr($0, length(key) + 2); exit }
    ' "$1"
}

expect_ini() { # file section key value
    local got
    got="$(ini_get "$1" "$2" "$3")"
    [ "$got" = "$4" ] || fail "session.ini [$2] $3=$got, expected $4"
}

mkdir -p "$WORK/config/search-linux" "$WORK/data"
CFG="$WORK/config/search-linux"
write_settings "$CFG"

Xvfb ":$DISPLAY_NAME" -screen 0 1400x900x24 -nolisten tcp >/dev/null 2>&1 &
xvfb_pid=$!
for _ in $(seq 1 50); do
    DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1 && break
    sleep 0.1
done
if ! DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" getdisplaygeometry >/dev/null 2>&1; then
    fail "Xvfb :$DISPLAY_NAME did not start"
fi

# 1. Two windows: move/resize both, quit, check session.ini geometry.
launch_app "$LINUX/search"
wait_windows 1
W1="$(window_ids | head -1)"
sleep 0.8
xdo windowsize "$W1" 820 610
xdo windowmove "$W1" 90 70
sleep 0.4
geometry_of "$W1"
[ "$WIDTH" = 820 ] && [ "$HEIGHT" = 610 ] && [ "$X" = 90 ] && [ "$Y" = 70 ] ||
    fail "could not size/move first window: ${WIDTH}x${HEIGHT}+${X}+${Y}"
focus_window "$W1"
xdo key ctrl+n
wait_windows 2
W2=""
for wid in $(window_ids); do
    [ "$wid" != "$W1" ] && W2="$wid"
done
[ -n "$W2" ] || fail "second window id not found"
sleep 0.5
xdo windowsize "$W2" 520 410
xdo windowmove "$W2" 470 330
sleep 0.4
geometry_of "$W2"
[ "$WIDTH" = 520 ] && [ "$HEIGHT" = 410 ] && [ "$X" = 470 ] && [ "$Y" = 330 ] ||
    fail "could not size/move second window: ${WIDTH}x${HEIGHT}+${X}+${Y}"
quit_app
SESSION="$CFG/session.ini"
[ -f "$SESSION" ] || fail "session.ini was not written"
expect_ini "$SESSION" session window-count 2
expect_ini "$SESSION" window0 width 820
expect_ini "$SESSION" window0 height 610
expect_ini "$SESSION" window0 x 90
expect_ini "$SESSION" window0 y 70
expect_ini "$SESSION" window1 width 520
expect_ini "$SESSION" window1 height 410
expect_ini "$SESSION" window1 x 470
expect_ini "$SESSION" window1 y 330

# 2. Restart: both windows reopen with their own saved geometry.
launch_app "$LINUX/search"
wait_windows 2
wait_geometry_set "$(printf '520 410 470 330\n820 610 90 70\n' | sort)"
quit_app

# 3. Clamp: far off-screen oversized geometry becomes the monitor area.
write_session "$SESSION" 1 5000 4000 5000 4000
launch_app "$LINUX/search"
wait_windows 1
W1="$(window_ids | head -1)"
wait_geometry "$W1" 1400 900 0 0
quit_app

# 4. Profile isolation: Work has its own session.ini geometry and none of its
#    restore/save touches Personal's session.ini.
PERSONAL_BEFORE="$(sha256sum "$SESSION" | cut -d' ' -f1)"
mkdir -p "$CFG/profiles/work" "$WORK/data/search-linux/profiles/work"
cat > "$CFG/profiles.ini" <<'EOF'
[general]
active=personal
count=2

[profile0]
id=personal
name=Personal

[profile1]
id=work
name=Work
EOF
write_settings "$CFG/profiles/work"
write_session "$CFG/profiles/work/session.ini" 1 640 500 250 170
launch_app env SEARCH_PROFILE=work "$LINUX/search"
wait_windows 1
W1="$(window_ids | head -1)"
wait_geometry "$W1" 640 500 250 170
quit_app
[ "$(sha256sum "$SESSION" | cut -d' ' -f1)" = "$PERSONAL_BEFORE" ] ||
    fail "Work profile modified Personal's session.ini"

if grep -Ev 'Unable to connect to the accessibility bus|Can.t connect to a11y bus' "$WORK/app.log" |
   grep -Eiq 'critical|segmentation|assertion'; then
    fail "GTK/app errors in log"
fi
echo "ui_window_geometry: all passed (display :$DISPLAY_NAME)"
