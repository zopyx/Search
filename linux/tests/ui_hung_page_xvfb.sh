#!/bin/bash
# UI test: a page whose web process is spinning no longer locks up reload or
# leaves a core running after its tab is gone (issue #17, "Spinning wheel of
# death"; macOS HungPageReloadTests #2419 and Stuck.swift #1468):
#
#   1. a tab stuck in an endless JS loop is reloaded: Reload asks the page
#      whether it answers, ends the spinning web process after 3 s and loads
#      the address again in a fresh process; an answering page keeps its
#      process when reloaded;
#   2. closing a spinning tab ends its web process after the grace period
#      instead of leaving it at ~100 % CPU for good;
#   3. controls: closing an idle tab leaves WebKit's cached process alone, and
#      a busy-but-answering tab left open is not touched.
#
#   make -C linux && ./tests/ui_hung_page_xvfb.sh
#
# Needs Xvfb, /tmp/xdo/usr/bin/xdotool (or XDOTOOL=...), python3 and dbus-run-session.
set -euo pipefail
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:247}"
DISPLAY_NUM="${DISPLAY_NAME#:}"
XDOTOOL="${XDOTOOL:-/tmp/xdo/usr/bin/xdotool}"
export XDOTOOL
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in Xvfb python3 dbus-run-session "$XDOTOOL"; do
    if ! command -v "$tool" >/dev/null 2>&1 && [ ! -x "$tool" ]; then
        echo "missing required tool: $tool" >&2
        exit 2
    fi
done
if [ ! -x "$LINUX/search.bin" ]; then
    echo "missing $LINUX/search.bin — run make -C linux first" >&2
    exit 2
fi
if [ -e "/tmp/.X11-unix/X$DISPLAY_NUM" ]; then
    echo "display $DISPLAY_NAME is already in use; set UI_DISPLAY" >&2
    exit 2
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-hung-ui.XXXXXX")"
mkdir -p "$WORK/config/search-linux" "$WORK/data" "$WORK/run" "$WORK/shots"
chmod 700 "$WORK/run"
xvfb_pid=""
server_pid=""
wrapper_pid=""
app_pid=""
cleanup() {
    set +e
    if [ -n "$app_pid" ]; then
        for p in $(webprocs "$app_pid"); do kill "$p" 2>/dev/null; done
        kill "$app_pid" 2>/dev/null
    fi
    [ -n "$wrapper_pid" ] && kill "$wrapper_pid" 2>/dev/null
    [ -n "$server_pid" ] && kill "$server_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ -n "${EVIDENCE_DIR:-}" ]; then
        mkdir -p "$EVIDENCE_DIR"
        cp -f "$WORK"/*.log "$EVIDENCE_DIR/" 2>/dev/null || true
    fi
    if [ "${KEEP_UI_WORK:-0}" = "1" ]; then
        echo "kept $WORK" >&2
    else
        rm -rf "$WORK"
    fi
}
trap cleanup EXIT

xdo() { DISPLAY="$DISPLAY_NAME" "$XDOTOOL" "$@"; }

# All WebKitWebProcess descendants of a UI process.
webprocs() {
    local parent="$1" child
    for child in $(cat "/proc/$parent/task/"*/children 2>/dev/null || true); do
        case "$(tr '\0' ' ' <"/proc/$child/cmdline" 2>/dev/null || true)" in
            *WebKitWebProcess*) echo "$child" ;;
        esac
        webprocs "$child"
    done
}

alive() {
    [ -n "$1" ] && kill -0 "$1" 2>/dev/null
}

# Stateful test server: /reload spins on the first request and answers on the
# reload; /close always spins; /idle and /busy are controls.
cat > "$WORK/server.py" <<'PY'
import http.server, socketserver, sys
hits = {}
SPIN = ("<!doctype html><title>spin</title><p>spinning"
        "<script>setTimeout(function(){for(;;){}}, 600)</script>")
PAGES = {
    "/reload": lambda n: SPIN if n == 1 else "<!doctype html><title>Reloaded OK</title><p>loaded",
    "/close": lambda n: SPIN,
    "/idle": lambda n: "<!doctype html><title>Idle Page</title><p>idle",
    "/busy": lambda n: ("<!doctype html><title>Busy Page</title><p>busy"
                        "<script>function c(){var t=Date.now();while(Date.now()-t<45){}"
                        "setTimeout(c,0)} c()</script>"),
}
class H(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        path = self.path.split("?")[0]
        hits[path] = hits.get(path, 0) + 1
        body = PAGES.get(path, lambda n: "<!doctype html><title>other</title>x")(hits[path]).encode()
        self.send_response(200)
        self.send_header("Content-Type", "text/html")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)
    def log_message(self, *a):
        pass
class S(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True
srv = S(("127.0.0.1", 0), H)
open(sys.argv[1], "w").write(str(srv.server_address[1]))
srv.serve_forever()
PY
python3 "$WORK/server.py" "$WORK/port" >"$WORK/server.log" 2>&1 &
server_pid=$!
for _ in $(seq 1 100); do [ -s "$WORK/port" ] && break; sleep 0.05; done
if [ ! -s "$WORK/port" ]; then
    echo "FAIL: test HTTP server did not start" >&2
    exit 1
fi
PORT="$(cat "$WORK/port")"

cat > "$WORK/config/search-linux/settings.ini" <<'EOF'
[general]
engine=google
theme=light
block-ads=false
restore-session=false
welcomed=true
sidebar=true
tab-sleep-enabled=false
EOF

# Starts ./search inside a private session bus so a stale instance on the
# desktop bus cannot swallow the launch. $app_pid is the search.bin process.
start_app() {
    local url="$1" log="$2"
    rm -f "$WORK/app.pid"
    cat > "$WORK/run-app.sh" <<SH
#!/bin/bash
echo \$\$ > "$WORK/app.pid"
exec env DISPLAY="$DISPLAY_NAME" GDK_BACKEND=x11 NO_AT_BRIDGE=1 \\
    WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 \\
    XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \\
    XDG_RUNTIME_DIR="$WORK/run" "$LINUX/search" "$url"
SH
    chmod +x "$WORK/run-app.sh"
    dbus-run-session -- "$WORK/run-app.sh" >"$log" 2>&1 &
    wrapper_pid=$!
    app_pid=""
    for _ in $(seq 1 100); do
        if [ -s "$WORK/app.pid" ]; then app_pid="$(cat "$WORK/app.pid")"; break; fi
        sleep 0.05
    done
    if [ -z "$app_pid" ]; then
        echo "FAIL: search.bin did not start" >&2
        cat "$log" >&2 || true
        exit 1
    fi
    WID=""
    for _ in $(seq 1 150); do
        WID="$(xdo search --onlyvisible --name . 2>/dev/null | while read -r w; do
            eval "$(xdo getwindowgeometry --shell "$w" 2>/dev/null || true)"
            [ -n "${WIDTH:-}" ] && [ "$WIDTH" -lt 1400 ] && [ "$WIDTH" -gt 200 ] && { echo "$w"; break; }
        done || true)"
        [ -n "$WID" ] && break
        sleep 0.1
    done
    if [ -z "$WID" ]; then
        echo "FAIL: browser window did not appear" >&2
        cat "$log" >&2 || true
        exit 1
    fi
}

wait_title() {
    local want="$1" tries="${2:-150}" got=""
    for _ in $(seq 1 "$tries"); do
        got="$(xdo getwindowname "$WID" 2>/dev/null || true)"
        [ "$got" = "$want" ] && return 0
        sleep 0.1
    done
    echo "FAIL: window title '$got', expected '$want'" >&2
    return 1
}

wait_webproc() {
    local tries="${1:-50}" p=""
    for _ in $(seq 1 "$tries"); do
        p="$(webprocs "$app_pid" | sort -u | head -1 || true)"
        [ -n "$p" ] && { echo "$p"; return 0; }
        sleep 0.1
    done
    echo "FAIL: no WebKitWebProcess for the page" >&2
    return 1
}

stop_app() {
    set +e
    if [ -n "$app_pid" ]; then
        for p in $(webprocs "$app_pid"); do kill "$p" 2>/dev/null; done
        kill "$app_pid" 2>/dev/null
    fi
    if [ -n "$wrapper_pid" ]; then
        kill "$wrapper_pid" 2>/dev/null
        wait "$wrapper_pid" 2>/dev/null
    fi
    set -e
    app_pid=""
    wrapper_pid=""
    WID=""
    sleep 0.5
}

Xvfb "$DISPLAY_NAME" -screen 0 1400x900x24 -nolisten tcp >"$WORK/xvfb.log" 2>&1 &
xvfb_pid=$!
for _ in $(seq 1 50); do xdo getdisplaygeometry >/dev/null 2>&1 && break; sleep 0.1; done
if ! xdo getdisplaygeometry >/dev/null 2>&1; then
    echo "FAIL: could not start Xvfb on $DISPLAY_NAME" >&2
    exit 1
fi

# ── 1. Reload on a spinning page starts a new web process ───────────────────
start_app "http://127.0.0.1:$PORT/reload" "$WORK/reload.log"
wait_title "spin"
P1="$(wait_webproc)"
sleep 2
xdo windowfocus "$WID" 2>/dev/null || true
xdo key ctrl+r
wait_title "Reloaded OK" 150
P2=""
for _ in $(seq 1 100); do
    P2="$(webprocs "$app_pid" | sort -u | head -1 || true)"
    [ -n "$P2" ] && [ "$P2" != "$P1" ] && break
    sleep 0.1
done
if [ -z "$P2" ] || [ "$P2" = "$P1" ]; then
    echo "FAIL: reload on a hung page did not start a new web process (was $P1, now $P2)" >&2
    exit 1
fi
for _ in $(seq 1 50); do alive "$P1" || break; sleep 0.1; done
if alive "$P1"; then
    echo "FAIL: the hung web process $P1 was not ended by reload" >&2
    exit 1
fi
echo "ok: reload on a spinning page ended $P1 and loaded in $P2"

# Reload an answering page: same process, no needless restart.
xdo key ctrl+r
wait_title "Reloaded OK" 100
sleep 1
P3="$(webprocs "$app_pid" | sort -u | head -1 || true)"
if [ -z "$P3" ] || [ "$P3" != "$P2" ]; then
    echo "FAIL: reload on an answering page replaced its process ($P2 -> $P3)" >&2
    exit 1
fi
echo "ok: reload on an answering page kept its process $P3"
stop_app

# ── 2. Closing a spinning tab ends its web process ──────────────────────────
start_app "http://127.0.0.1:$PORT/close" "$WORK/close.log"
wait_title "spin"
P_SPIN="$(wait_webproc)"
sleep 2
xdo windowfocus "$WID" 2>/dev/null || true
xdo key ctrl+w
sleep 1
for _ in $(seq 1 180); do
    alive "$P_SPIN" || break
    sleep 0.1
done
if alive "$P_SPIN"; then
    echo "FAIL: closing the spinning tab left web process $P_SPIN running" >&2
    exit 1
fi
if ! alive "$app_pid"; then
    echo "FAIL: browser exited when the spinning tab closed" >&2
    exit 1
fi
echo "ok: closing a spinning tab ended its web process $P_SPIN"
stop_app

# ── 3. Controls: idle closed process is kept, busy open tab is left alone ───
start_app "http://127.0.0.1:$PORT/idle" "$WORK/idle.log"
wait_title "Idle Page"
P_IDLE="$(wait_webproc)"
sleep 1
xdo windowfocus "$WID" 2>/dev/null || true
xdo key ctrl+w
sleep 12
if ! alive "$P_IDLE"; then
    echo "FAIL: closing an idle tab killed the process WebKit kept ($P_IDLE)" >&2
    exit 1
fi
echo "ok: closing an idle tab left WebKit's cached process $P_IDLE alone"
stop_app

start_app "http://127.0.0.1:$PORT/busy" "$WORK/busy.log"
wait_title "Busy Page"
P_BUSY="$(wait_webproc)"
sleep 4
if ! alive "$P_BUSY" || [ "$(xdo getwindowname "$WID" 2>/dev/null || true)" != "Busy Page" ]; then
    echo "FAIL: a busy tab left open was ended or stopped answering" >&2
    exit 1
fi
echo "ok: a busy page left open is still $P_BUSY and answers"
stop_app

echo "hung page test: all passed"
