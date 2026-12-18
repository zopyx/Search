#!/bin/bash
# Full Linux quality gate: unit tests (C/JS/Python), parity ledger check and
# every Xvfb UI script.  Any failure makes the run exit non-zero.
set -uo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
LINUX="$(cd "$HERE/.." && pwd)"
cd "$LINUX" || exit 1

failures=0
echo "== unit tests =="
if ! make test; then
    failures=$((failures + 1))
fi

echo "== test parity ledger =="
if ! python3 tests/check_test_parity.py; then
    failures=$((failures + 1))
fi

echo "== UI tests (Xvfb) =="
ui_logs="$(mktemp -d "${TMPDIR:-/tmp}/search-ui-all.XXXXXX")"
ui_pass=0
ui_fail=0
for t in tests/ui_*.sh; do
    base="$(basename "$t")"
    log="$ui_logs/$base.log"
    if timeout "${UI_TEST_TIMEOUT:-300}" bash "$t" >"$log" 2>&1; then
        echo "PASS $base"
        ui_pass=$((ui_pass + 1))
    else
        rc=$?
        echo "FAIL $base (rc=$rc) — log: $log"
        grep -E "FAIL:|FAIL " "$log" | head -2 || true
        ui_fail=$((ui_fail + 1))
        failures=$((failures + 1))
    fi
    # Let the app unregister its GApplication DBus name before the next test.
    sleep 1
done
echo "UI: $ui_pass passed, $ui_fail failed (logs: $ui_logs)"

if [ "$failures" -ne 0 ]; then
    echo "ALL TESTS: $failures failure(s)"
    exit 1
fi
echo "ALL TESTS: all passed"
