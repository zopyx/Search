#!/bin/bash
# UI test: session restore with many pins and pin folders must not block the
# main thread (issue #17, "Spinning wheel of death"): a session carrying 1500
# pins in 300 folders restores in a few seconds, the window answers at once,
# and the folder headers still collapse their pins. Before the fix every
# pin_add() rebuilt the whole pinned box (O(pins^2 * folders)), pegging one
# core for 13 seconds at 1000 pins in 200 folders.
#
#   make -C linux && ./tests/ui_many_pins_xvfb.sh
set -euo pipefail
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:245}"
DISPLAY_NUM="${DISPLAY_NAME#:}"
XDOTOOL="${XDOTOOL:-/tmp/xdo/usr/bin/xdotool}"
export XDOTOOL
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in Xvfb python3 import tesseract "$XDOTOOL"; do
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

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-many-pins-ui.XXXXXX")"
mkdir -p "$WORK/config/search-linux" "$WORK/data" "$WORK/run" "$WORK/shots"
chmod 700 "$WORK/run"
xvfb_pid=""
app_pid=""
cleanup() {
    set +e
    [ -n "$app_pid" ] && kill "$app_pid" 2>/dev/null
    [ -n "$xvfb_pid" ] && kill "$xvfb_pid" 2>/dev/null
    wait 2>/dev/null
    if [ -n "${EVIDENCE_DIR:-}" ]; then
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

xdo() { DISPLAY="$DISPLAY_NAME" "$XDOTOOL" "$@"; }
shot() {
    DISPLAY="$DISPLAY_NAME" import -window root "$WORK/shots/$1.png" 2>/dev/null || true
    echo "$WORK/shots/$1.png"
}
# 1500 pins spread over 300 folders, three lazy tabs.
python3 - "$WORK/config/search-linux/session.ini" <<'PY'
import sys
tabs, pins, folders = 3, 1500, 300
lines = ["[session]", "active-space=0", "space-count=1", f"pin-count={pins}", "closed-count=0", ""]
lines += ["[space0]", "name=Personal", "active=0", f"tab-count={tabs}", "group-count=0", "split-count=0", ""]
for t in range(tabs):
    lines += [f"[space0-tab{t}]", f"url=http://127.0.0.1:9/page{t}.html", f"title=Tab {t}",
              "group=0", "split=0", "split-pos=0", "keep-awake=false", ""]
for i in range(pins):
    lines += [f"[pin{i}]", f"url=http://127.0.0.1:9/pin{i}.html", f"title=Pin {i}",
              "keep-awake=false", f"folder=Folder{i % folders:03d}", ""]
open(sys.argv[1], "w").write("\n".join(lines) + "\n")
PY

cat > "$WORK/config/search-linux/settings.ini" <<'EOF'
[general]
engine=google
theme=light
block-ads=false
restore-session=true
welcomed=true
sidebar=true
layout=sidebar
sidebar-icons-only=false
high-contrast-tabs=false
roomy-tabs=false
EOF

Xvfb "$DISPLAY_NAME" -screen 0 1400x900x24 -nolisten tcp >"$WORK/xvfb.log" 2>&1 &
xvfb_pid=$!
for _ in $(seq 1 50); do
    if xdo getdisplaygeometry >/dev/null 2>&1; then break; fi
    sleep 0.1
done
if ! xdo getdisplaygeometry >/dev/null 2>&1; then
    echo "FAIL: could not start Xvfb on $DISPLAY_NAME" >&2
    exit 1
fi
export DISPLAY="$DISPLAY_NAME"

T0="$(date +%s.%N)"
DISPLAY="$DISPLAY_NAME" GDK_BACKEND=x11 NO_AT_BRIDGE=1 \
    WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1 \
    XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" XDG_RUNTIME_DIR="$WORK/run" \
    "$LINUX/search" >>"$WORK/app.log" 2>&1 &
app_pid=$!

# The window comes up before session restore finishes; what matters is when the
# main thread stops pegging the CPU (then the window answers clicks again).
APP_PID=""
for _ in $(seq 1 100); do
    APP_PID="$(pgrep -n -x search.bin 2>/dev/null || true)"
    [ -n "$APP_PID" ] && break
    sleep 0.05
done
if [ -z "$APP_PID" ]; then
    echo "FAIL: search.bin did not start" >&2
    tail -30 "$WORK/app.log" >&2 || true
    exit 1
fi

# Time until the main thread has been under 5% CPU for 0.8 s (responsive).
SETTLE="$(python3 - "$APP_PID" "$T0" <<'PY'
import os, sys, time
pid, t0 = sys.argv[1], float(sys.argv[2])
clk = os.sysconf("SC_CLK_TCK")
def ticks():
    p = open(f"/proc/{pid}/stat").read().split()
    return int(p[13]) + int(p[14])
last, last_t = ticks(), time.monotonic()
quiet = 0.0
deadline = time.monotonic() + 60
while time.monotonic() < deadline:
    time.sleep(0.2)
    cur, now = ticks(), time.monotonic()
    pct = 100.0 * (cur - last) / clk / (now - last_t)
    quiet = quiet + (now - last_t) if pct < 5.0 else 0.0
    last, last_t = cur, now
    if quiet >= 0.8:
        print(f"{time.time() - t0:.2f}")
        sys.exit(0)
print("timeout")
PY
)"
if [ "$SETTLE" = "timeout" ]; then
    echo "FAIL: main thread stayed busy for 60 s restoring the session" >&2
    exit 1
fi
# After the fix: ~2 s (window up at ~0.3 s, restore finishes right after).
# Before: 13 s of one core pegged at 1000 pins in 200 folders.
if ! python3 -c "import sys; sys.exit(0 if float('$SETTLE') < 12.0 else 1)"; then
    echo "FAIL: session restore with 1500 pins/300 folders took ${SETTLE}s (limit 12s)" >&2
    exit 1
fi
echo "ok: window responsive ${SETTLE}s after launch with 1500 pins in 300 folders"

sleep 0.5
S0="$(shot 01-restored)"
if ! python3 - "$S0" "$WORK/shots/02-collapsed.png" <<'PY'
import os, subprocess, sys, time
from PIL import Image, ImageChops

shot1, shot2 = sys.argv[1], sys.argv[2]
env = dict(os.environ)
im = Image.open(shot1).convert("RGB")
# The folder headers are small: crop the top of the sidebar where Folder000
# sits, scale it up and OCR that.
CROP = (0, 30, 200, 170)
crop = im.crop(CROP)
big = crop.resize((crop.width * 3, crop.height * 3))
big.save(shot1 + ".crop.png")
out = subprocess.check_output(["tesseract", shot1 + ".crop.png", "stdout", "tsv"],
                              stderr=subprocess.DEVNULL, text=True)
x = y = None
for line in out.splitlines():
    parts = line.split("\t")
    if len(parts) < 12:
        continue
    if "folder000" in parts[11].strip().lower().replace(" ", ""):
        x = CROP[0] + (int(parts[6]) + int(parts[8]) // 2) // 3
        y = CROP[1] + (int(parts[7]) + int(parts[9]) // 2) // 3
        break
if x is None:
    print("FAIL: restored pin folder header Folder000 not found in the sidebar", file=sys.stderr)
    sys.exit(1)
subprocess.run([os.environ.get("XDOTOOL", "xdotool"), "mousemove", str(x), str(y), "click", "1"], env=env, check=True)
time.sleep(0.8)
subprocess.run(["import", "-window", "root", shot2], env=env, check=True)
im2 = Image.open(shot2).convert("RGB")
diff = ImageChops.difference(im.crop((0, 0, 260, im.height)), im2.crop((0, 0, 260, im2.height)))
raw = diff.tobytes()
changed = sum(1 for i in range(0, len(raw), 3) if raw[i] or raw[i + 1] or raw[i + 2])
if changed < 500:
    print(f"FAIL: clicking the pin folder header did not collapse its pins ({changed} changed pixels)",
          file=sys.stderr)
    sys.exit(1)
print(f"ok: pin folders restored and Folder000 collapses its pins ({changed} changed pixels)")
PY
then
    echo "FAIL: many pins restore check failed" >&2
    exit 1
fi

echo "many pins UI: all passed"
