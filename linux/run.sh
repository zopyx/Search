#!/bin/bash
# run.sh — same as ./search: starts the Linux port (see the ./search script).
set -euo pipefail
cd "$(dirname "$0")"
exec ./search "$@"
