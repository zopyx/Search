#!/bin/bash
# Compiler/linker wrapper used by `make coverage`.
#
# Adds gcov instrumentation (--coverage) and redirects the .gcno/.gcda files
# of each test binary to COVERAGE_DUMP_DIR/<binary>-*, so test binaries that
# compile the same source file do not overwrite each other's counters.
set -euo pipefail

if [ -z "${COVERAGE_DUMP_DIR:-}" ]; then
    echo "coverage-cc.sh: COVERAGE_DUMP_DIR is not set" >&2
    exit 1
fi

out=""
prev=""
for arg in "$@"; do
    if [ "$prev" = "-o" ]; then
        out="$arg"
    fi
    prev="$arg"
done
if [ -z "$out" ]; then
    echo "coverage-cc.sh: no -o output argument found" >&2
    exit 1
fi

name="$(basename "$out")"
mkdir -p "$COVERAGE_DUMP_DIR"
exec "${COVERAGE_REAL_CC:-cc}" "$@" --coverage -dumpdir "$COVERAGE_DUMP_DIR/$name-"
