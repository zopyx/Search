#!/bin/bash
# setup-dev.sh — the GTK 4 and WebKitGTK headers and link names this port
# builds against, without root.
#
# A Linux desktop that runs GTK 4 and WebKitGTK already has the libraries
# (libgtk-4.so.1, libwebkit2gtk-4.1.so.0), but not the -dev packages: the
# headers, the .pc files and the unfiled `libgtk-4.so` names the linker
# needs. This fetches those packages' .deb files with apt-get download (no
# installation) and unpacks them under linux/.sysroot. Nothing outside this
# folder is touched.
#
#   ./setup-dev.sh        once, then `make`
set -euo pipefail
cd "$(dirname "$0")"

SYSROOT=".sysroot"
PACKAGES=(
  libgtk-4-dev
  libwebkitgtk-6.0-dev
  libwebkitgtk-6.0-4
  libjavascriptcoregtk-6.0-dev
  libjavascriptcoregtk-6.0-1
  libpango1.0-dev
  libcairo2-dev
  libgdk-pixbuf-2.0-dev
  libgraphene-1.0-dev
  libsoup-3.0-dev
  libharfbuzz-dev
  libfontconfig-dev
  libfreetype-dev
  libsecret-1-dev
)

if [ -f "$SYSROOT/.complete" ]; then
  echo "sysroot already in $SYSROOT"
  exit 0
fi

mkdir -p "$SYSROOT/.debs"
for pkg in "${PACKAGES[@]}"; do
  echo "fetching $pkg"
  (cd "$SYSROOT/.debs" && apt-get download "$pkg" >/dev/null)
done
for deb in "$SYSROOT"/.debs/*.deb; do
  dpkg-deb -x "$deb" "$SYSROOT"
done
rm -rf "$SYSROOT/.debs"

# The -dev packages' libfoo.so links point at libfoo.so.N, which the runtime
# packages already installed in /usr/lib/x86_64-linux-gnu hold. Point the
# dangling ones at the system's copy so the linker can follow them.
libdir="$SYSROOT/usr/lib/x86_64-linux-gnu"
for link in "$libdir"/*.so; do
  [ -L "$link" ] || continue
  if [ ! -e "$link" ]; then
    target=$(readlink "$link")
    if [ -e "/usr/lib/x86_64-linux-gnu/$target" ]; then
      ln -sf "/usr/lib/x86_64-linux-gnu/$target" "$link"
    else
      echo "warning: $target not installed on this system ($link stays dangling)" >&2
    fi
  fi
done

touch "$SYSROOT/.complete"
echo "headers and linker names in $SYSROOT"
