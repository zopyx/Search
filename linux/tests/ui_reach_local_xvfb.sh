#!/bin/bash
# Xvfb UI test for "Reach Servers on This Computer" (issue #28):
#
# An https page (https://localhost, local Developer Mode is on by default)
# tries to reach an http dev server on http://127.0.0.1:<port>. WebKit blocks
# that as mixed content, which the first run checks: with the site card switch
# off every call fails and the local server logs no request.
#
# The second run has reach-local=true for localhost in sites.ini: fetch (GET),
# a CORS-preflighted POST JSON with a custom header, XMLHttpRequest, a streaming
# EventSource, a same-server redirect (followed) and a redirect to another
# server (refused) are all proxied by Search; no cookie from the local server
# is kept or sent back.
#
#   make -C linux && ./tests/ui_reach_local_xvfb.sh
set -euo pipefail

export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:251}"
DISPLAY_NAME="${DISPLAY_NAME#:}"
XDO="${XDO:-/tmp/xdo/usr/bin/xdotool}"
if [ ! -x "$XDO" ]; then XDO="$(command -v xdotool || true)"; fi
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in Xvfb python3 openssl "$XDO"; do
    if ! command -v "$tool" >/dev/null 2>&1 && [ ! -x "$tool" ]; then
        echo "missing required tool: $tool" >&2
        exit 2
    fi
done
if [ ! -x "$LINUX/search.bin" ]; then
    echo "missing $LINUX/search.bin — run make -C linux first" >&2
    exit 2
fi

if [ "${SEARCH_REACH_UI_DBUS:-0}" != "1" ]; then
    export SEARCH_REACH_UI_DBUS=1
    exec dbus-run-session -- bash "$HERE/$(basename "$0")" "$@"
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-reach-ui.XXXXXX")"
mkdir -p "$WORK/home" "$WORK/config/search-linux" "$WORK/data" "$WORK/run" "$WORK/shots"
chmod 700 "$WORK/run"
xvfb_pid=""
server_pid=""
app_pid=""

cleanup() {
    set +e
    [ -n "$app_pid" ] && kill -KILL "$app_pid" 2>/dev/null
    [ -n "$server_pid" ] && kill -KILL "$server_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill -KILL "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ -n "${EVIDENCE_DIR:-}" ]; then
        mkdir -p "$EVIDENCE_DIR"
        cp -f "$WORK"/*.log "$WORK"/cert.pem "$EVIDENCE_DIR"/ 2>/dev/null || true
    fi
    if [ "${KEEP_UI_WORK:-0}" = "1" ]; then echo "kept $WORK" >&2; else rm -rf "$WORK"; fi
}
trap cleanup EXIT

fail() {
    echo "FAIL: $*" >&2
    echo "--- reports ---" >&2
    cat "$WORK/reports.log" 2>/dev/null || true
    echo "--- requests ---" >&2
    cat "$WORK/requests.log" 2>/dev/null || true
    echo "--- app.log ---" >&2
    tail -30 "$WORK/app.log" 2>/dev/null || true
    exit 1
}

# ── certificates and servers ────────────────────────────────────────────────
openssl req -x509 -newkey rsa:2048 -nodes -keyout "$WORK/key.pem" -out "$WORK/cert.pem" \
    -days 2 -subj "/CN=localhost" \
    -addext "subjectAltName=DNS:localhost,IP:127.0.0.1" >/dev/null 2>&1
: > "$WORK/requests.log"
: > "$WORK/reports.log"
python3 "$HERE/reach_local_test_server.py" \
    --https-port-file "$WORK/https.port" --http-port-file "$WORK/http.port" \
    --other-port-file "$WORK/other.port" --cert "$WORK/cert.pem" --key "$WORK/key.pem" \
    --requests-log "$WORK/requests.log" --reports-log "$WORK/reports.log" \
    >"$WORK/server.out" 2>&1 &
server_pid=$!
for _ in $(seq 1 100); do
    [ -s "$WORK/https.port" ] && [ -s "$WORK/http.port" ] && [ -s "$WORK/other.port" ] && break
    sleep 0.1
done
HTTPS_PORT="$(cat "$WORK/https.port")"
HTTP_PORT="$(cat "$WORK/http.port")"

Xvfb ":$DISPLAY_NAME" -screen 0 1400x900x24 -nolisten tcp >"$WORK/xvfb.log" 2>&1 &
xvfb_pid=$!
for _ in $(seq 1 100); do
    [ -S "/tmp/.X11-unix/X$DISPLAY_NAME" ] && break
    sleep 0.1
done

write_settings() {
    cat > "$WORK/config/search-linux/settings.ini" <<EOF
[general]
welcomed=true
engine=duckduckgo
theme=light
block-ads=false
restore-session=false
sidebar=true
developer-local=true
EOF
}

start_app() {
    : > "$WORK/reports.log"
    DISPLAY=":$DISPLAY_NAME" GDK_BACKEND=x11 NO_AT_BRIDGE=1 \
        XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" \
        SEARCH_TESTING=1 SEARCH_TEST_TLS_CERT="$WORK/cert.pem" \
        WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 \
        "$LINUX/search" "https://localhost:$HTTPS_PORT/page.html" >>"$WORK/app.log" 2>&1 &
    app_pid=$!
}

stop_app() {
    if [ -n "$app_pid" ]; then
        kill -KILL "$app_pid" 2>/dev/null || true
        wait "$app_pid" 2>/dev/null || true
        app_pid=""
        sleep 0.5
    fi
}

wait_report() {
    local key="$1"
    for _ in $(seq 1 50); do
        if grep -q "^$key=" "$WORK/reports.log" 2>/dev/null; then return 0; fi
        sleep 0.1
    done
    return 1
}

report_of() {
    grep "^$1=" "$WORK/reports.log" | tail -1 | cut -d= -f2-
}

# ── run 1: switch off (no sites.ini entry) — mixed content blocks ───────────
write_settings
rm -f "$WORK/config/search-linux/sites.ini"
start_app
for key in fetch post xhr sse redirect-same redirect-other cookie; do
    wait_report "$key" || fail "run 1: no report for $key"
done
[ "$(report_of fetch)" = "error:TypeError" ] || fail "run 1: fetch was not blocked: $(report_of fetch)"
[ "$(report_of post)" = "error:TypeError" ] || fail "run 1: post was not blocked: $(report_of post)"
[ "$(report_of xhr)" = "error" ] || fail "run 1: xhr was not blocked: $(report_of xhr)"
[ "$(report_of sse)" = "error" ] || fail "run 1: sse was not blocked: $(report_of sse)"
[ "$(report_of redirect-same)" = "error:TypeError" ] || fail "run 1: redirect was not blocked"
[ "$(report_of cookie)" = "error:TypeError" ] || fail "run 1: cookie fetch was not blocked"
if [ -s "$WORK/requests.log" ]; then
    fail "run 1: local server was reached with the switch off: $(cat "$WORK/requests.log")"
fi
stop_app
echo "PASS run 1: mixed content blocked with the switch off"

# ── run 2: switch on for localhost in sites.ini ─────────────────────────────
: > "$WORK/requests.log"
: > "$WORK/reports.log"
cat > "$WORK/config/search-linux/sites.ini" <<EOF
[sites]
count=1

[site0]
host=localhost
reach-local=true
EOF
start_app
for key in fetch post xhr sse redirect-same redirect-other cookie; do
    wait_report "$key" || fail "run 2: no report for $key"
done
[ "$(report_of fetch)" = "200:local-fetch-ok" ] || fail "fetch: $(report_of fetch)"
[ "$(report_of post)" = "200:local-post-ok" ] || fail "post: $(report_of post)"
[ "$(report_of xhr)" = "200:local-xhr-ok" ] || fail "xhr: $(report_of xhr)"
[ "$(report_of sse)" = "first,second" ] || fail "sse: $(report_of sse)"
[ "$(report_of redirect-same)" = "200:local-fetch-ok" ] || fail "redirect-same: $(report_of redirect-same)"
case "$(report_of redirect-other)" in
    error:*) ;;
    *) fail "redirect-other was not refused: $(report_of redirect-other)" ;;
esac
[ "$(report_of cookie)" = "no-cookie" ] || fail "cookie: $(report_of cookie)"

grep -q '^OPTIONS /post method=POST reqheaders=.*x-reach-test' "$WORK/requests.log" \
    || fail "preflight OPTIONS for the JSON POST was not sent"
grep -q '^POST /post body={"hello":"world"} xreach=yes contenttype=application/json cookie=None$' "$WORK/requests.log" \
    || fail "JSON POST did not arrive intact without cookies"
grep -q '^GET /events cookie=None' "$WORK/requests.log" || fail "EventSource request missing"
grep -q '^GET /redirect-other' "$WORK/requests.log" || fail "redirect-other was not requested"
if grep -q 'OTHER GET' "$WORK/requests.log"; then
    fail "redirect to another server was followed"
fi
if grep -q 'cookie=reach=secret' "$WORK/requests.log"; then
    fail "a cookie from the local server was sent back"
fi
stop_app
echo "PASS run 2: https site reaches the local server through Search"

# ── run 3: switch off, then switched on in the site card (real UI) ──────────
: > "$WORK/requests.log"
: > "$WORK/reports.log"
rm -f "$WORK/config/search-linux/sites.ini"
start_app
for key in fetch post xhr sse redirect-same redirect-other cookie; do
    wait_report "$key" || fail "run 3: no report for $key"
done
[ "$(report_of fetch)" = "error:TypeError" ] || fail "run 3: fetch was not blocked before the switch"
Xdo() { DISPLAY=":$DISPLAY_NAME" "$XDO" "$@"; }
WID=""
for _ in $(seq 1 100); do
    WID="$(Xdo search --onlyvisible --name "Reach Servers probe" 2>/dev/null | head -1 || true)"
    [ -n "$WID" ] && break
    sleep 0.1
done
[ -n "$WID" ] || fail "run 3: tab window not found"
Xdo windowraise "$WID"; Xdo windowfocus "$WID"
sleep 0.3
Xdo key ctrl+l
sleep 0.5
Xdo key Tab
sleep 0.2
Xdo key space
sleep 0.9
SC=""
for _ in $(seq 1 50); do
    SC="$(Xdo search --onlyvisible --name "Site Settings" 2>/dev/null | head -1 || true)"
    [ -n "$SC" ] && break
    sleep 0.1
done
[ -n "$SC" ] || fail "run 3: site card did not open"
eval "$(Xdo getwindowgeometry --shell "$SC" 2>/dev/null | grep -E '^(X|Y)=')"
# Switch "Reach Servers on This Computer" in the 560x640 site card.
Xdo mousemove "$(( ${X:-0} + 515 ))" "$(( ${Y:-0} + 359 ))" click 1
sleep 0.5
grep -q '^reach-local=true$' "$WORK/config/search-linux/sites.ini" \
    || fail "run 3: the site card switch did not store reach-local=true"
# Close the site card and reload the page so the next load uses the switch.
Xdo mousemove "$(( ${X:-0} + 513 ))" "$(( ${Y:-0} + 610 ))" click 1
sleep 0.4
Xdo windowraise "$WID"; Xdo windowfocus "$WID"
: > "$WORK/requests.log"
: > "$WORK/reports.log"
sleep 0.2
Xdo key ctrl+r
wait_report fetch || fail "run 3: no fetch report after reload"
[ "$(report_of fetch)" = "200:local-fetch-ok" ] || fail "run 3: fetch after switch: $(report_of fetch)"
wait_report sse || fail "run 3: no sse report after reload"
[ "$(report_of sse)" = "first,second" ] || fail "run 3: sse after switch: $(report_of sse)"
grep -q '^GET /fetch ' "$WORK/requests.log" || fail "run 3: local server was not reached after the switch"
stop_app
echo "PASS run 3: site card switch enables Reach Servers on This Computer"

echo "ui_reach_local_xvfb: all passed"
