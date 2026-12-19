#!/bin/bash
# Xvfb UI test for the built-in document views on a unique display (:62 by
# default): local Markdown preview + edit + Ctrl+S save, local text viewer with
# encoding label, ZIP/TAR listing and extraction, remote Markdown fetch/reload
# from a local HTTP server, and PDF through WebKit's built-in viewer.
#
#   make -C linux search.bin && ./tests/ui_documents_xvfb.sh
# Needs Xvfb, /tmp/xdo/usr/bin/xdotool (or XDOTOOL=...), ImageMagick import,
# python3 and tesseract.
set -euo pipefail

# The assertions below match the English UI; pin the language so a
# German desktop locale does not switch the window to German.
export SEARCH_LANG=en

HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
DISPLAY_NAME="${UI_DISPLAY:-:62}"
DISPLAY_NAME="${DISPLAY_NAME#:}"
XDOTOOL="${XDOTOOL:-/tmp/xdo/usr/bin/xdotool}"
export LD_LIBRARY_PATH="/tmp/xdo/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

for tool in Xvfb python3 import convert tesseract "$XDOTOOL"; do
    if ! command -v "$tool" >/dev/null 2>&1 && [ ! -x "$tool" ]; then
        echo "missing required tool: $tool" >&2
        exit 2
    fi
done
if [ ! -x "$LINUX/search.bin" ]; then
    echo "missing $LINUX/search.bin — run make -C linux first" >&2
    exit 2
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/search-docs-ui.XXXXXX")"
app_pid=""
server_pid=""
xvfb_pid=""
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

mkdir -p "$WORK/config/search-linux" "$WORK/data" "$WORK/files"
cat > "$WORK/config/search-linux/settings.ini" <<EOF
[general]
engine=google
theme=light
proxy=
block-ads=false
restore-session=false
sidebar=true
EOF

# Fixtures: Markdown with an embedded script tag, a UTF-8 text file, a UTF-16
# text file, ZIP and TAR archives, remote Markdown and a one-page PDF.
cat > "$WORK/files/note.md" <<'EOF'
# Hello Markdown

Some **bold** text and a [safe link](https://example.com/).

- one
- two

<script>alert('xss')</script>
EOF
printf 'Grüße aus München\nZeile zwei\n' > "$WORK/files/readme.txt"
python3 - "$WORK/files/utf16.txt" <<'PY'
import sys
open(sys.argv[1], "wb").write(b"\xff\xfe" + "Hallo UTF16\n".encode("utf-16-le"))
PY
python3 - "$WORK/files/bundle.zip" "$WORK/files/tarbundle.tar" <<'PY'
import sys, tarfile, zipfile
with zipfile.ZipFile(sys.argv[1], "w", zipfile.ZIP_DEFLATED) as z:
    z.writestr("folder/inside.txt", "inside content\n")
    z.writestr("root.txt", "root content\n")
with tarfile.open(sys.argv[2], "w") as t:
    for name, data in [("tdir/tfile.txt", b"tar content\n"), ("top.txt", b"top\n")]:
        info = tarfile.TarInfo(name)
        info.size = len(data)
        t.addfile(info, __import__("io").BytesIO(data))
PY
python3 - "$WORK/files/secret.zip" <<'PY'
import struct, sys, zlib
# Stored ZipCrypto entry, password "geheim" (check byte = high CRC byte).
T = []
for i in range(256):
    c = i
    for _ in range(8):
        c = (c >> 1) ^ 0xEDB88320 if c & 1 else c >> 1
    T.append(c)
def upd(keys, b):
    k0, k1, k2 = keys
    k0 = (k0 >> 8) ^ T[(k0 ^ b) & 0xff]
    k1 = ((k1 + (k0 & 0xff)) * 134775813 + 1) & 0xffffffff
    k2 = (k2 >> 8) ^ T[(k2 ^ (k1 >> 24)) & 0xff]
    return k0, k1, k2
def encrypt(data, password):
    keys = (0x12345678, 0x23456789, 0x34567890)
    for b in password:
        keys = upd(keys, b)
    out = bytearray()
    for b in data:
        t = (keys[2] | 2) & 0xffff
        out.append(b ^ (((t * (t ^ 1)) >> 8) & 0xff))
        keys = upd(keys, b)
    return bytes(out)
name = b"locked.txt"
data = b"decrypted secret"
crc = zlib.crc32(data) & 0xffffffff
enc = encrypt(bytes(range(0x30, 0x3b)) + bytes([crc >> 24]) + data, b"geheim")
flags = 0x0800 | 1
local = b"PK\x03\x04" + struct.pack("<HHHHHIIIHH", 20, flags, 0, 0, 0, crc, len(enc), len(data), len(name), 0) + name + enc
central = b"PK\x01\x02" + struct.pack("<HHHHHHIIIHHHHHII", 0x031e, 20, flags, 0, 0, 0, crc, len(enc), len(data), len(name), 0, 0, 0, 0, 0, 0) + name
eocd = b"PK\x05\x06" + struct.pack("<HHHHIIH", 0, 0, 1, 1, len(central), len(local), 0)
open(sys.argv[1], "wb").write(local + central + eocd)
PY
cat > "$WORK/files/remote.md" <<'EOF'
# Remote Title

Fetched **over HTTP** from the local mock server.

- remote item
EOF
python3 - "$WORK/files/doc.pdf" <<'PY'
import sys
pdf = b"""%PDF-1.4
1 0 obj<</Type/Catalog/Pages 2 0 R>>endobj
2 0 obj<</Type/Pages/Kids[3 0 R]/Count 1>>endobj
3 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 300 200]/Contents 4 0 R/Resources<</Font<</F1 5 0 R>>>>>>endobj
4 0 obj<</Length 44>>stream
BT /F1 18 Tf 30 120 Td (PDF works here) Tj ET
endstream endobj
5 0 obj<</Type/Font/Subtype/Type1/BaseFont/Helvetica>>endobj
xref
0 6
0000000000 65535 f 
0000000009 00000 n 
0000000052 00000 n 
0000000101 00000 n 
0000000210 00000 n 
0000000304 00000 n 
trailer<</Size 6/Root 1 0 R>>
startxref
374
%%EOF
"""
open(sys.argv[1], "wb").write(pdf)
PY

PORT="$(python3 - <<'PY'
import socket
s = socket.socket()
s.bind(("127.0.0.1", 0))
print(s.getsockname()[1])
s.close()
PY
)"
(cd "$WORK/files" && python3 -m http.server "$PORT" --bind 127.0.0.1 >"$WORK/http.log" 2>&1) &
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

xdo() { DISPLAY=":$DISPLAY_NAME" "$XDOTOOL" "$@"; }
shot() { DISPLAY=":$DISPLAY_NAME" import -window root "$WORK/$1"; }
ocr() { tesseract "$WORK/$1" stdout 2>/dev/null | tr '\n' ' '; }
bar_ocr() {
    shot "$1.png"
    convert "$WORK/$1.png" -crop 720x50+$((X + 480))+$((Y + 32)) -resize 300% "$WORK/$1.crop.png"
    tesseract "$WORK/$1.crop.png" stdout 2>/dev/null | tr '\n' ' '
}
wait_bar_ocr() {
    local want="$1" name="${2:-bar}" text=""
    for _ in $(seq 1 40); do
        text="$(bar_ocr "$name")"
        if printf '%s' "$text" | grep -qi -- "$want"; then return 0; fi
        sleep 0.25
    done
    echo "OCR bar text: $text" >&2
    fail "expected '$want' in bar $name"
}
fail() { echo "FAIL: $*" >&2; exit 1; }

stop_app() {
    if [ -n "$app_pid" ]; then
        kill "$app_pid" 2>/dev/null || true
        wait "$app_pid" 2>/dev/null || true
        app_pid=""
    fi
    WID=""
}

launch() {
    local url="$1" title_re="$2"
    stop_app
    XDG_CONFIG_HOME="$WORK/config" XDG_DATA_HOME="$WORK/data" DISPLAY=":$DISPLAY_NAME" GDK_BACKEND=x11 \
        "$LINUX/search" "$url" >"$WORK/app.log" 2>&1 &
    app_pid=$!
    WID=""
    for _ in $(seq 1 80); do
        WID="$(xdo search --onlyvisible --name "$title_re" 2>/dev/null | head -1 || true)"
        if [ -n "$WID" ]; then break; fi
        sleep 0.15
    done
    [ -n "$WID" ] || { cat "$WORK/app.log" >&2 || true; fail "window matching $title_re did not appear"; }
    geom
    sleep 0.8
}

wait_ocr() {
    local want="$1" name="${2:-check}"
    local text=""
    for _ in $(seq 1 40); do
        shot "$name.png"
        text="$(ocr "$name.png")"
        if printf '%s' "$text" | grep -qi -- "$want"; then return 0; fi
        sleep 0.25
    done
    echo "OCR text: $text" >&2
    fail "expected '$want' in $name"
}

geom() { eval "$(xdo getwindowgeometry --shell "$WID")"; }

# 1. Local Markdown: preview renders safely, Edit opens the source textarea,
#    Ctrl+S saves to the original file, Preview shows the new content.
launch "file://$WORK/files/note.md" '^note.md$'
wait_ocr "Hello Markdown" md-preview
wait_ocr "safe link" md-preview
OCR_MD="$(ocr md-preview.png)"
printf '%s' "$OCR_MD" | grep -q "alert" || fail "escaped script text missing from preview: $OCR_MD"
geom
xdo mousemove $((X + 220)) $((Y + 57)) click 1
sleep 0.7
wait_ocr "Editing" md-edit
OCR_EDIT="$(ocr md-edit.png)"
printf '%s' "$OCR_EDIT" | grep -q "# Hello Markdown" || fail "textarea source missing: $OCR_EDIT"
xdo key ctrl+End
printf '\n\n## UI Saved Heading\n' | xdo type --delay 5 --file -
sleep 0.2
xdo key ctrl+s
sleep 0.8
grep -q "UI Saved Heading" "$WORK/files/note.md" || fail "Ctrl+S did not save the Markdown file"
wait_bar_ocr "Saved" md-saved
xdo mousemove $((X + 220)) $((Y + 57)) click 1
sleep 0.8
wait_ocr "UI Saved Heading" md-preview2

# 2. Local text viewer, UTF-8 and UTF-16 LE encoding detection.
launch "file://$WORK/files/readme.txt" '^readme.txt$'
wait_ocr "Zeile zwei" text-utf8
wait_bar_ocr "UTF-8" text-utf8
launch "file://$WORK/files/utf16.txt" '^utf16.txt$'
wait_ocr "Hallo UTF16" text-utf16
wait_bar_ocr "UTF-16 LE" text-utf16

# 3. ZIP listing + Extract All.
launch "file://$WORK/files/bundle.zip" '^bundle.zip$'
wait_ocr "folder/inside.txt" zip
wait_ocr "root.txt" zip
xdo mousemove $((X + 220)) $((Y + 57)) click 1
for _ in $(seq 1 40); do
    [ -f "$WORK/files/bundle-extracted/folder/inside.txt" ] && break
    sleep 0.2
done
[ "$(cat "$WORK/files/bundle-extracted/folder/inside.txt" 2>/dev/null)" = "inside content" ] || fail "ZIP extract missing folder/inside.txt"
[ "$(cat "$WORK/files/bundle-extracted/root.txt" 2>/dev/null)" = "root content" ] || fail "ZIP extract missing root.txt"
wait_bar_ocr "Extracted" zip-done

# 4. TAR listing + Extract All.
launch "file://$WORK/files/tarbundle.tar" '^tarbundle.tar$'
wait_ocr "tdir/tfile.txt" tar
wait_ocr "top.txt" tar
xdo mousemove $((X + 220)) $((Y + 57)) click 1
for _ in $(seq 1 40); do
    [ -f "$WORK/files/tarbundle-extracted/tdir/tfile.txt" ] && break
    sleep 0.2
done
[ "$(cat "$WORK/files/tarbundle-extracted/tdir/tfile.txt" 2>/dev/null)" = "tar content" ] || fail "TAR extract missing tdir/tfile.txt"
wait_bar_ocr "Extracted" tar-done

# 4b. Encrypted ZIP: Extract All asks for the password and decrypts.
launch "file://$WORK/files/secret.zip" '^secret.zip$'
wait_ocr "locked.txt" enczip
xdo mousemove $((X + 220)) $((Y + 57)) click 1
PWD_WID=""
for _ in $(seq 1 40); do
    PWD_WID="$(xdo search --onlyvisible --name '^Enter Archive Password$' 2>/dev/null | head -1 || true)"
    [ -n "$PWD_WID" ] && break
    sleep 0.2
done
[ -n "$PWD_WID" ] || fail "archive password dialog did not appear"
xdo type --delay 20 "geheim"
xdo key Return
for _ in $(seq 1 40); do
    [ -f "$WORK/files/secret-extracted/locked.txt" ] && break
    sleep 0.2
done
[ "$(cat "$WORK/files/secret-extracted/locked.txt" 2>/dev/null)" = "decrypted secret" ] || fail "encrypted ZIP extract missing locked.txt"

# 5. Remote Markdown over libsoup with Reload.
launch "http://127.0.0.1:$PORT/remote.md" '^remote.md$'
wait_ocr "Remote Title" remote1
cat > "$WORK/files/remote.md" <<'EOF'
# Remote Updated

Reloaded **content**.
EOF
xdo mousemove $((X + 232)) $((Y + 57)) click 1
sleep 1.5
wait_ocr "Remote Updated" remote2
GETS="$(grep -c 'GET /remote.md' "$WORK/http.log" || true)"
[ "$GETS" = "2" ] || fail "remote Markdown fetched $GETS times, expected 2 (one load, one reload)"

# 6. PDF through WebKit's built-in viewer.
launch "file://$WORK/files/doc.pdf" '^Search$'
wait_ocr "PDF works here" pdf

stop_app
echo "documents UI: all passed"
