#!/bin/bash
# install-update.sh — verify a Search for Linux release tarball and install it
# into the user-local app folder (~/.local/share/search-linux/installed).
#
#   ./install-update.sh <tarball> [<sha256-file> [<signature-file>]] [--root DIR] [--version V]
#   ./install-update.sh --verify <tarball> [<sha256-file> [<signature-file>]]
#
# The checksum file defaults to <tarball>.sha256 and the signature file to
# <tarball>.sha256.sig. Verification uses the release key built into this
# Search binary: Ed25519 signature over the checksum file, then the tarball's
# SHA-256 against that signed checksum. Thin wrapper around
# `./search --install-update` / `./search --verify-update`.
set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
LAUNCHER="$HERE/search"
MODE="--install-update"
if [ "${1:-}" = "--help" ] || [ "${1:-}" = "-h" ]; then
  sed -n '2,13p' "$0" | sed 's/^# \{0,1\}//'
  exit 0
fi
if [ "${1:-}" = "--verify" ]; then
  MODE="--verify-update"
  shift
fi
if [ $# -lt 1 ]; then
  echo "usage: $0 [--verify] <tarball> [<sha256-file> [<signature-file>]] [--root DIR] [--version V]" >&2
  exit 2
fi
if [ ! -x "$LAUNCHER" ]; then
  echo "install-update.sh: no executable $LAUNCHER (build with make first, or run from the unpacked tarball)" >&2
  exit 1
fi

TARBALL="$1"
shift
SHA="$TARBALL.sha256"
SIG="$TARBALL.sha256.sig"
if [ $# -ge 1 ] && [ "${1#-}" = "$1" ]; then
  SHA="$1"
  shift
  if [ $# -ge 1 ] && [ "${1#-}" = "$1" ]; then
    SIG="$1"
    shift
  fi
fi
exec "$LAUNCHER" "$MODE" "$TARBALL" "$SHA" "$SIG" "$@"
