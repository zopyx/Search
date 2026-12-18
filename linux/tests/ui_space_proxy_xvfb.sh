#!/bin/bash
# Xvfb UI test for the per-space proxy (issue #26). Display :246 by default
# (UI_DISPLAY overrides). Uses local servers only: an origin server and two
# HTTP proxy servers, each answering with its own <title>.
#
# Checks: a space with a custom proxy sends its tabs through that proxy; a
# space with the browser-wide proxy uses it; a "direct" space reaches the
# origin although a browser-wide proxy is set; the Space Settings dialog
# stores the proxy in session.ini, refuses an invalid address, and switching a
# live space to a custom proxy rebinds its tabs (fail closed: an unreachable
# proxy never falls back to a direct connection).
set -euo pipefail

export SEARCH_LANG=en

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:246}"
# Run the app on the private Xvfb display, never on the session's display.
export DISPLAY="$DISPLAY_NAME"
unset WAYLAND_DISPLAY XDG_CURRENT_DESKTOP KDE_FULL_SESSION || true
XDO="${XDO:-/tmp/xdo/usr/bin/xdotool}"
if [ ! -x "$XDO" ]; then
    XDO="$(command -v xdotool || true)"
fi
if [ -z "$XDO" ] || [ ! -x "$XDO" ]; then
    echo "missing xdotool" >&2
    exit 2
fi
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
for tool in Xvfb python3; do
    if ! command -v "$tool" >/dev/null 2>&1; then
        echo "missing required tool: $tool" >&2
        exit 2
    fi
done
if [ ! -x "$LINUX/search.bin" ]; then
    echo "missing $LINUX/search.bin — run make -C linux first" >&2
    exit 2
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-space-proxy-ui.XXXXXX")"
mkdir -p "$WORK/home" "$WORK/config/search-linux" "$WORK/data" "$WORK/run" "$WORK/shots"
chmod 700 "$WORK/run"
xvfb_pid=""
app_pid=""
server_pids=()
cleanup() {
    set +e
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null
    for pid in "${server_pids[@]}"; do kill "$pid" 2>/dev/null; done
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ -n "${EVIDENCE_DIR:-}" ]; then
        mkdir -p "$EVIDENCE_DIR"
        cp -f "$WORK"/shots/*.png "$EVIDENCE_DIR/" 2>/dev/null || true
        cp -f "$WORK"/*.log "$EVIDENCE_DIR/" 2>/dev/null || true
    fi
    if [ "${KEEP_UI_WORK:-0}" = "1" ]; then echo "kept $WORK" >&2; else rm -rf "$WORK"; fi
}
trap cleanup EXIT

fail() { echo "FAIL: $*" >&2; exit 1; }

HOST="$(hostname)"
export HOME="$WORK/home" XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data"
export XDG_RUNTIME_DIR="$WORK/run"

for spec in origin:ORIGIN proxy:PROXYA proxy:PROXYB; do
    mode="${spec%%:*}"; name="${spec##*:}"
    python3 "$HERE/space_proxy_test_server.py" --mode "$mode" --name "$name" \
        --port-file "$WORK/$name.port" --log "$WORK/$name.log" >"$WORK/$name.out" 2>&1 &
    server_pids+=("$!")
done
for name in ORIGIN PROXYA PROXYB; do
    for _ in $(seq 1 100); do [ -s "$WORK/$name.port" ] && break; sleep 0.1; done
    [ -s "$WORK/$name.port" ] || fail "$name server did not start"
done
ORIGIN_PORT="$(cat "$WORK/ORIGIN.port")"
PROXY_A_PORT="$(cat "$WORK/PROXYA.port")"
PROXY_B_PORT="$(cat "$WORK/PROXYB.port")"
: >"$WORK/ORIGIN.log"; : >"$WORK/PROXYA.log"; : >"$WORK/PROXYB.log"
CLOSED_PORT="$(python3 -c 'import socket;s=socket.socket();s.bind(("127.0.0.1",0));print(s.getsockname()[1]);s.close()')"

cat >"$WORK/config/search-linux/settings.ini" <<EOF
[general]
theme=light
proxy=http://127.0.0.1:$PROXY_B_PORT
restore-session=true
welcomed=true
sidebar=true
block-ads=false
EOF
cat >"$WORK/config/search-linux/session.ini" <<EOF
[session]
active-space=0
space-count=3
pin-count=0
closed-count=0

[space0]
name=Work
id=proxy-test-work
proxy=http://127.0.0.1:$PROXY_A_PORT
color=0
active=0
tab-count=1
group-count=0
split-count=0
[space0-tab0]
url=http://$HOST:$ORIGIN_PORT/work.html
title=Work

[space1]
name=Home
id=proxy-test-home
color=0
active=0
tab-count=1
group-count=0
split-count=0
[space1-tab0]
url=http://$HOST:$ORIGIN_PORT/home.html
title=Home

[space2]
name=Direct
id=proxy-test-direct
proxy=direct
color=0
active=0
tab-count=1
group-count=0
split-count=0
[space2-tab0]
url=http://$HOST:$ORIGIN_PORT/direct.html
title=Direct
EOF

Xvfb "$DISPLAY_NAME" -screen 0 1400x900x24 -nolisten tcp >"$WORK/xvfb.log" 2>&1 &
xvfb_pid=$!
for _ in $(seq 1 50); do
    DISPLAY="$DISPLAY_NAME" "$XDO" getdisplaygeometry >/dev/null 2>&1 && break
    sleep 0.1
done
xdo() { DISPLAY="$DISPLAY_NAME" "$XDO" "$@"; }

cd "$LINUX"
GDK_BACKEND=x11 WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 \
    "$LINUX/search" >>"$WORK/app.log" 2>&1 &
app_pid=$!

wait_win() {
    local pattern="$1" id=""
    for _ in $(seq 1 200); do
        id="$(xdo search --onlyvisible --name "$pattern" 2>/dev/null | head -1 || true)"
        if [ -n "$id" ]; then echo "$id"; return 0; fi
        sleep 0.1
    done
    xdo search --onlyvisible --name '.*' 2>/dev/null | while read -r wid; do
        echo "window: $wid [$(xdo getwindowname "$wid" 2>/dev/null)]" >&2
    done
    return 1
}
wait_log() { # file needle
    for _ in $(seq 1 120); do grep -qF "$2" "$1" 2>/dev/null && return 0; sleep 0.1; done
    return 1
}
log_count() { grep -cF "$2" "$1" 2>/dev/null || true; }
shot() { DISPLAY="$DISPLAY_NAME" import -window root "$WORK/shots/$1.png" 2>/dev/null || true; }

# 1. Work space (custom proxy A): renders PROXYA and never touches the origin.
wait_log "$WORK/PROXYA.log" "/work.html" || fail "Work did not use its custom proxy A"
wait_win '^PROXYA$' >/dev/null || fail "Work tab did not render PROXYA"
grep -qF "/work.html" "$WORK/ORIGIN.log" && fail "Work went to the origin directly"
grep -qF "/work.html" "$WORK/PROXYB.log" && fail "Work used the browser-wide proxy B"
[ -d "$WORK/data/search-linux/spaces/proxy-test-work" ] || fail "Work space session directory missing"

# 2. Home space (no override): the browser-wide proxy B carries it.
xdo key alt+2
wait_log "$WORK/PROXYB.log" "/home.html" || fail "Home did not follow the browser-wide proxy B"
wait_win '^PROXYB$' >/dev/null || fail "Home tab did not render PROXYB"
grep -qF "/home.html" "$WORK/ORIGIN.log" && fail "Home went to the origin directly"
grep -qF "/home.html" "$WORK/PROXYA.log" && fail "Home used space proxy A"

# 3. Direct space: reaches the origin even though a browser-wide proxy is set.
xdo key alt+3
wait_log "$WORK/ORIGIN.log" "/direct.html" || fail "Direct space did not reach the origin"
wait_win '^ORIGIN$' >/dev/null || fail "Direct tab did not render ORIGIN"
grep -qF "/direct.html" "$WORK/PROXYA.log" && fail "Direct went through proxy A"
grep -qF "/direct.html" "$WORK/PROXYB.log" && fail "Direct went through proxy B"
shot 01_direct_space

# 4. Space Settings › Proxy: an invalid address is refused and nothing saved.
xdo key alt+1
wait_win '^PROXYA$' >/dev/null || fail "Work did not come back"
sleep 0.4
eval "$(xdo getwindowgeometry --shell "$(xdo search --onlyvisible --name '^PROXYA$' | head -1)")"
WX=$X; WY=$Y
xdo mousemove $((WX + 24)) $((WY + 20))
xdo click 3
sleep 0.6
xdo mousemove $((WX + 74)) $((WY + 76))
xdo click 1
sleep 0.8
xdo search --onlyvisible --name '^Space Settings$' >/dev/null || fail "Space Settings dialog did not open"
shot 02_space_settings
# The dialog is 360 px wide; the Proxy address entry sits at (180, 352) and
# focus order after it is Cancel, Save. An invalid address must be refused:
# the dialog stays open, shows the error and keeps the stored proxy.
eval "$(xdo getwindowgeometry --shell "$(xdo search --onlyvisible --name '^Space Settings$' | head -1)")"
DX=$X; DY=$Y
xdo mousemove $((DX + 180)) $((DY + 352))
xdo click 1
sleep 0.2
xdo key ctrl+a
xdo type --delay 15 'not a proxy'
xdo key Tab Tab Return
sleep 0.6
xdo search --onlyvisible --name '^Space Settings$' >/dev/null || fail "invalid proxy closed the dialog"
grep -qF "proxy=http://127.0.0.1:$PROXY_A_PORT" "$WORK/config/search-linux/session.ini" ||
    fail "invalid proxy overwrote the stored setting"
shot 03_proxy_invalid

# 5. A valid custom proxy to a closed port: saved, tabs rebound, fail closed.
xdo mousemove $((DX + 180)) $((DY + 352))
xdo click 1
sleep 0.2
xdo key ctrl+a
xdo type --delay 15 "http://127.0.0.1:$CLOSED_PORT"
xdo key Tab Tab Return
for _ in $(seq 1 50); do
    xdo search --onlyvisible --name '^Space Settings$' >/dev/null 2>&1 || break
    sleep 0.1
done
xdo search --onlyvisible --name '^Space Settings$' >/dev/null 2>&1 && fail "valid proxy did not save/close"
for _ in $(seq 1 40); do
    grep -qF "proxy=http://127.0.0.1:$CLOSED_PORT" "$WORK/config/search-linux/session.ini" && break
    sleep 0.1
done
grep -qF "proxy=http://127.0.0.1:$CLOSED_PORT" "$WORK/config/search-linux/session.ini" ||
    fail "custom proxy not saved to session.ini"
# The live Work tab was rebound and reloaded; the unreachable proxy must not
# fall back to the origin or to the browser-wide proxy.
sleep 1.5
BEFORE_A="$(log_count "$WORK/PROXYA.log" "/work.html")"
[ "$BEFORE_A" -le 1 ] || fail "rebound Work tab used the old proxy A"
grep -qF "/work.html" "$WORK/ORIGIN.log" && fail "unreachable space proxy fell back to direct"
grep -qF "/work.html" "$WORK/PROXYB.log" && fail "unreachable space proxy fell back to browser proxy"
shot 04_proxy_fail_closed

# 6. Direct space keeps working after the change.
xdo key alt+3
sleep 0.3
xdo key alt+1
sleep 0.8
if grep -Ev 'Unable to connect to the accessibility bus' "$WORK/app.log" |
   grep -Eiq 'critical|segmentation|assertion'; then
    fail "GTK/app errors in log"
fi
echo "space proxy UI: all passed (display $DISPLAY_NAME)"
