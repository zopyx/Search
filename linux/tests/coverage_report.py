#!/usr/bin/env python3
"""Merge gcov JSON from the instrumented unit-test binaries and write a report.

`make -C linux coverage` builds the C unit tests with `--coverage`, runs them,
and leaves one .gcno/.gcda pair per (test binary, source file) under
build/coverage/dump.  This script runs `gcov --json-format --stdout` on every
.gcno, sums the line counts per src/*.c file across binaries, and writes:

  build/coverage/report/summary.txt   human-readable table
  build/coverage/report/coverage.json machine-readable report
  linux/tests/COVERAGE.json           committed snapshot read by test_overview.py

Coverage is line coverage of the C sources linked into the unit-test binaries.
JavaScript, Python, Xvfb UI tests and C sources not linked by any unit test are
not instrumented.
"""
import argparse
import glob
import json
import os
import subprocess
import sys


def run_gcov(gcno, linux_root):
    proc = subprocess.run(
        ["gcov", "--json-format", "--stdout", "--object-directory",
         os.path.dirname(gcno), gcno],
        cwd=linux_root, capture_output=True, text=True,
    )
    if proc.returncode != 0 or not proc.stdout.strip():
        raise RuntimeError(
            f"gcov failed for {gcno}: {proc.stderr.strip() or 'no output'}")
    return json.loads(proc.stdout)


def source_relpath(name, cwd, linux_root):
    if not os.path.isabs(name):
        base = cwd if cwd and os.path.isdir(cwd) else linux_root
        name = os.path.join(base, name)
    rel = os.path.relpath(os.path.abspath(name), linux_root)
    rel = rel.replace(os.sep, "/")
    if rel.startswith("src/") and rel.endswith(".c"):
        return rel
    return None


def collect(dump_dir, linux_root):
    gcnos = sorted(glob.glob(os.path.join(dump_dir, "**", "*.gcno"),
                             recursive=True))
    if not gcnos:
        raise RuntimeError(f"no .gcno files under {dump_dir}; run `make coverage`")
    counts = {}
    for gcno in gcnos:
        data = run_gcov(gcno, linux_root)
        cwd = data.get("current_working_directory") or linux_root
        for entry in data.get("files", []):
            rel = source_relpath(entry.get("file", ""), cwd, linux_root)
            if not rel:
                continue
            # A source can list the same line more than once (inlined helpers);
            # take the maximum within one compilation unit, then add across
            # the different test binaries.
            per_unit = {}
            for line in entry.get("lines", []):
                num = line.get("line_number")
                if num is None:
                    continue
                per_unit[num] = max(per_unit.get(num, 0), int(line.get("count", 0)))
            dest = counts.setdefault(rel, {})
            for num, cnt in per_unit.items():
                dest[num] = dest.get(num, 0) + cnt
    return gcnos, counts


def pct(covered, total):
    return (100.0 * covered / total) if total else 0.0


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--linux-root", default=".")
    ap.add_argument("--dump", default="build/coverage/dump")
    ap.add_argument("--out", default="build/coverage/report")
    ap.add_argument("--snapshot", default="tests/COVERAGE.json")
    args = ap.parse_args()

    linux_root = os.path.abspath(args.linux_root)
    dump_dir = os.path.abspath(os.path.join(linux_root, args.dump))
    out_dir = os.path.abspath(os.path.join(linux_root, args.out))
    snapshot = os.path.join(linux_root, args.snapshot)

    all_src = sorted(
        os.path.relpath(p, linux_root).replace(os.sep, "/")
        for p in glob.glob(os.path.join(linux_root, "src", "*.c")))
    gcnos, counts = collect(dump_dir, linux_root)

    gcc_version = None
    files_report = []
    total_lines = 0
    total_covered = 0
    for rel in sorted(counts):
        lines = counts[rel]
        total = len(lines)
        covered = sum(1 for c in lines.values() if c > 0)
        total_lines += total
        total_covered += covered
        files_report.append({
            "file": rel, "lines": total, "covered": covered,
            "percent": round(pct(covered, total), 1),
        })

    if gcc_version is None:
        try:
            gcc_version = subprocess.run(["gcov", "--version"], capture_output=True,
                                         text=True).stdout.splitlines()[0].strip()
        except Exception:
            gcc_version = "gcov"

    overall = round(pct(total_covered, total_lines), 1)
    instrumented = set(counts)
    uninstrumented = [p for p in all_src if p not in instrumented]

    os.makedirs(out_dir, exist_ok=True)
    report = {
        "tool": gcc_version,
        "command": "make -C linux coverage",
        "scope": "C unit-test line coverage (sources linked into unit-test binaries)",
        "line_percent": overall,
        "lines_total": total_lines,
        "lines_covered": total_covered,
        "files_instrumented": len(instrumented),
        "files_total": len(all_src),
        "uninstrumented_files": uninstrumented,
        "files": files_report,
    }
    with open(os.path.join(out_dir, "coverage.json"), "w", encoding="utf-8") as fh:
        json.dump(report, fh, indent=2)
        fh.write("\n")

    snapshot_data = {
        "tool": gcc_version,
        "command": report["command"],
        "scope": report["scope"],
        "line_percent": overall,
        "lines_total": total_lines,
        "lines_covered": total_covered,
        "files_instrumented": len(instrumented),
        "files_total": len(all_src),
    }
    with open(snapshot, "w", encoding="utf-8") as fh:
        json.dump(snapshot_data, fh, indent=2, sort_keys=True)
        fh.write("\n")

    width = len("File")
    for f in files_report:
        width = max(width, len(str(f["file"])))
    lines_out = [
        "Search for Linux - C unit-test line coverage (gcov)",
        f"Tool: {gcc_version}",
        "Command: make -C linux coverage",
        "Scope: C sources linked into the unit-test binaries "
        f"({len(instrumented)} of {len(all_src)} src/*.c files).",
        "Not measured: Xvfb UI tests, JavaScript, Python, and src/*.c files "
        "not linked by any unit test.",
        "",
        f"TOTAL: {overall:.1f}% ({total_covered}/{total_lines} lines, "
        f"{len(instrumented)} files)",
        "",
        f"{'File':<{width}}  Lines  Covered  Coverage",
        f"{'-' * width}  -----  -------  --------",
    ]
    for f in files_report:
        lines_out.append(
            f"{f['file']:<{width}}  {f['lines']:>5}  {f['covered']:>7}  "
            f"{f['percent']:>6.1f}%")
    lines_out.append("")
    lines_out.append(
        f"Instrumented files: {len(instrumented)}/{len(all_src)}; "
        f"not linked by unit tests ({len(uninstrumented)}): "
        + (", ".join(uninstrumented) if uninstrumented else "none"))
    lines_out.append("")
    with open(os.path.join(out_dir, "summary.txt"), "w", encoding="utf-8") as fh:
        fh.write("\n".join(lines_out))

    print(f"coverage: {overall:.1f}% ({total_covered}/{total_lines} lines, "
          f"{len(gcnos)} gcov data sets)")


if __name__ == "__main__":
    try:
        main()
    except Exception as exc:  # noqa: BLE001 - CLI error path
        print(f"coverage_report: {exc}", file=sys.stderr)
        sys.exit(1)
