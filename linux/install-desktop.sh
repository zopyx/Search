#!/bin/bash
# install-desktop.sh — install Search's .desktop entry and make it the default
# browser. Thin wrapper around `./search --set-default-browser` (or
# `--install-desktop` with --no-default) so the build tree and the release
# tarball share the same implementation.
#
#   ./install-desktop.sh              install the entry and set default browser
#   ./install-desktop.sh --no-default install the entry only
#   ./install-desktop.sh --status     show the current default/entry state
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
LAUNCHER="$HERE/search"
if [ ! -x "$LAUNCHER" ]; then
  echo "install-desktop.sh: no executable $LAUNCHER (build with make first, or run from the unpacked tarball)" >&2
  exit 1
fi

case "${1:-}" in
  --no-default)
    shift
    exec "$LAUNCHER" --install-desktop "$@"
    ;;
  --status)
    shift
    exec "$LAUNCHER" --desktop-status "$@"
    ;;
  --help|-h)
    sed -n '2,10p' "$0" | sed 's/^# \{0,1\}//'
    exit 0
    ;;
  "")
    exec "$LAUNCHER" --set-default-browser
    ;;
  *)
    exec "$LAUNCHER" --set-default-browser "$@"
    ;;
esac
