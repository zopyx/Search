#!/usr/bin/env python3
"""Test-parity ledger for the Search Linux port.

Every Mac test file (Tests/SearchTests/*.swift and Tests/*.py) must have one
row in TEST_PARITY.tsv.  A row either names the Linux test(s) that cover the
same behaviour (status `ported`) or explains why the test is macOS-only
(status `macos-only`).  `pending` rows are the backfill queue and fail
`--strict` (release gate).

Usage:
    check_test_parity.py            # validate ledger; pending rows are reported
    check_test_parity.py --strict   # fail while any row is pending/incomplete
    check_test_parity.py --summary  # counts only
"""
import argparse
import csv
import glob
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
LEDGER = os.path.join(ROOT, "linux", "tests", "TEST_PARITY.tsv")
ALLOWED = {"ported", "macos-only", "pending"}
COLUMNS = ["mac_file", "kind", "mac_tests", "linux_tests", "status", "reason"]


def mac_test_files():
    files = []
    for p in sorted(glob.glob(os.path.join(ROOT, "Tests", "SearchTests", "*.swift"))):
        rel = os.path.relpath(p, ROOT)
        txt = open(p, encoding="utf-8", errors="ignore").read()
        n = len(re.findall(r"^\s*func\s+test[A-Za-z0-9_]+\s*\(", txt, re.M))
        files.append((rel, "swift", str(n)))
    for p in sorted(glob.glob(os.path.join(ROOT, "Tests", "*.py"))):
        rel = os.path.relpath(p, ROOT)
        files.append((rel, "python", "1"))
    return {rel: (kind, count) for rel, kind, count in files}


def load_ledger(path=LEDGER):
    rows = []
    if not os.path.exists(path):
        return rows
    with open(path, newline="", encoding="utf-8") as fh:
        lines = [ln for ln in fh if not ln.startswith("#")]
    reader = csv.DictReader(lines, delimiter="\t")
    if reader.fieldnames != COLUMNS:
        raise SystemExit(f"ledger header must be: {' '.join(COLUMNS)}")
    for row in reader:
        if not any((row.get(c) or "").strip() for c in COLUMNS):
            continue
        rows.append({c: (row.get(c) or "").strip() for c in COLUMNS})
    return rows


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--strict", action="store_true")
    ap.add_argument("--summary", action="store_true")
    args = ap.parse_args()

    mac = mac_test_files()
    rows = load_ledger()
    errors = []
    seen = set()
    by_status = {s: 0 for s in ALLOWED}
    for row in rows:
        rel = row["mac_file"]
        if rel in seen:
            errors.append(f"duplicate ledger row: {rel}")
        seen.add(rel)
        if rel not in mac:
            errors.append(f"ledger row for unknown/removed Mac test: {rel}")
            continue
        kind, count = mac[rel]
        if row["kind"] != kind:
            errors.append(f"{rel}: kind {row['kind']!r}, expected {kind!r}")
        if kind == "swift" and row["mac_tests"] != count:
            errors.append(f"{rel}: mac_tests {row['mac_tests']!r}, expected {count}")
        status = row["status"]
        if status not in ALLOWED:
            errors.append(f"{rel}: invalid status {status!r}")
            continue
        by_status[status] += 1
        if status == "ported":
            if not row["linux_tests"]:
                errors.append(f"{rel}: ported without linux_tests")
            for item in [x.strip() for x in row["linux_tests"].split(",") if x.strip()]:
                if not os.path.exists(os.path.join(ROOT, item)):
                    errors.append(f"{rel}: linux test does not exist: {item}")
        elif status == "macos-only":
            if len(row["reason"]) < 10:
                errors.append(f"{rel}: macos-only needs a reason")
        elif status == "pending" and args.strict:
            errors.append(f"{rel}: still pending")

    for rel in sorted(set(mac) - seen):
        errors.append(f"Mac test missing from ledger: {rel}")

    if args.summary:
        print(f"mac test files: {len(mac)} (swift tests: {sum(int(v[1]) for v in mac.values() if v[0] == 'swift')})")
        print(f"ledger rows: {len(rows)}  ported={by_status['ported']}  macos-only={by_status['macos-only']}  pending={by_status['pending']}")
    if errors:
        for e in errors[:50]:
            print("FAIL:", e)
        if len(errors) > 50:
            print(f"... {len(errors) - 50} more")
        print(f"test parity: {len(errors)} error(s)")
        return 1
    if not args.summary:
        print(f"test parity ledger: {len(rows)} Mac test files tracked; "
              f"ported={by_status['ported']} macos-only={by_status['macos-only']} "
              f"pending={by_status['pending']}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
