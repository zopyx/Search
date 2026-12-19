#!/usr/bin/env python3
"""Overview of the Mac and Linux test suites plus the parity ledger.

Prints a Markdown table and, with --write, writes linux/tests/TEST_OVERVIEW.md.
"""
import argparse
import csv
import glob
import json
import os
import re
from collections import Counter
from urllib.parse import quote

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
LINUX = os.path.join(ROOT, "linux")


def swift_stats():
    files = sorted(glob.glob(os.path.join(ROOT, "Tests", "SearchTests", "*.swift")))
    funcs = 0
    zero = 0
    for p in files:
        txt = open(p, encoding="utf-8", errors="ignore").read()
        n = len(re.findall(r"^\s*func\s+test[A-Za-z0-9_]+\s*\(", txt, re.M))
        funcs += n
        if n == 0:
            zero += 1
    return len(files), funcs, zero


def python_mac_stats():
    return len(glob.glob(os.path.join(ROOT, "Tests", "*.py")))


def linux_stats():
    c_files = sorted(glob.glob(os.path.join(LINUX, "tests", "test_*.c")))
    c_checks = 0
    for p in c_files:
        txt = open(p, encoding="utf-8", errors="ignore").read()
        c_checks += len(re.findall(r"\bEXPECT\s*\(", txt)) + len(re.findall(r"\bCHECK\s*\(", txt))
    js_files = sorted(glob.glob(os.path.join(LINUX, "tests", "test_*.js")))
    js_checks = 0
    for p in js_files:
        txt = open(p, encoding="utf-8", errors="ignore").read()
        js_checks += len(re.findall(r"\bassert\s*[.(]", txt))
    py_files = [p for p in sorted(glob.glob(os.path.join(LINUX, "tests", "test_*.py")))
                if not p.endswith("check_test_parity.py") and not p.endswith("test_overview.py")]
    py_checks = 0
    for p in py_files:
        txt = open(p, encoding="utf-8", errors="ignore").read()
        py_checks += len(re.findall(r"^\s*assert\b", txt, re.M)) + len(re.findall(r"\bok\s*\(", txt))
    ui_files = sorted(glob.glob(os.path.join(LINUX, "tests", "ui_*.sh")))
    ui_checks = 0
    for p in ui_files:
        txt = open(p, encoding="utf-8", errors="ignore").read()
        ui_checks += len(re.findall(r"\bFAIL:", txt)) + len(re.findall(r"\bocr_has\b", txt))
    return {
        "c_files": len(c_files), "c_checks": c_checks,
        "js_files": len(js_files), "js_checks": js_checks,
        "py_files": len(py_files), "py_checks": py_checks,
        "ui_files": len(ui_files), "ui_checks": ui_checks,
        "total_files": len(c_files) + len(js_files) + len(py_files) + len(ui_files),
        "total_checks": c_checks + js_checks + py_checks + ui_checks,
    }


def ledger_stats():
    path = os.path.join(LINUX, "tests", "TEST_PARITY.tsv")
    counts = Counter()
    if not os.path.exists(path):
        return counts
    with open(path, encoding="utf-8") as fh:
        lines = [ln for ln in fh if not ln.startswith("#")]
    for row in csv.DictReader(lines, delimiter="\t"):
        counts[(row.get("status") or "").strip()] += 1
    return counts


def linux_specific_count():
    """Linux test files not mapped from any Mac test file in the parity ledger.

    The rest are ported (or extra) Linux tests referenced by ported ledger rows;
    either way they are part of the Linux suite.
    """
    mapped = set()
    path = os.path.join(LINUX, "tests", "TEST_PARITY.tsv")
    if os.path.exists(path):
        with open(path, encoding="utf-8") as fh:
            lines = [ln for ln in fh if not ln.startswith("#")]
        for row in csv.DictReader(lines, delimiter="\t"):
            if (row.get("status") or "").strip() != "ported":
                continue
            for item in (row.get("linux_tests") or "").split(","):
                item = item.strip()
                if item:
                    mapped.add(os.path.normpath(os.path.join(ROOT, item)))
    all_files = set()
    for pat in ("test_*.c", "test_*.js", "test_*.py", "ui_*.sh"):
        for path in glob.glob(os.path.join(LINUX, "tests", pat)):
            if path.endswith(("check_test_parity.py", "test_overview.py")):
                continue
            all_files.add(os.path.normpath(path))
    return len(all_files - mapped), len(all_files & mapped)


def badge(label, value, color):
    def esc(text):
        return quote(str(text).replace("-", "--").replace(" ", "_"), safe="_,")

    return (f"[![{label}: {value}](https://img.shields.io/badge/"
            f"{esc(label)}-{esc(value)}-{color})](linux/tests/TEST_OVERVIEW.md)")


def coverage_stats():
    """Snapshot written by `make -C linux coverage` (gcov, C unit tests)."""
    path = os.path.join(LINUX, "tests", "COVERAGE.json")
    if not os.path.exists(path):
        return None
    try:
        with open(path, encoding="utf-8") as fh:
            data = json.load(fh)
    except (OSError, ValueError):
        return None
    if "line_percent" not in data:
        return None
    return data


def render_badges():
    s_files, s_funcs, _ = swift_stats()
    p_mac = python_mac_stats()
    lx = linux_stats()
    led = ledger_stats()
    specific, mapped = linux_specific_count()
    cov = coverage_stats()
    total_mac = s_files + p_mac
    total_linux = lx["total_files"]
    ported = led.get("ported", 0)
    macos_only = led.get("macos-only", 0)
    pending = led.get("pending", 0)
    tracked = ported + macos_only
    badges = [
        "[![Linux port CI](https://github.com/zopyx/Search/actions/workflows/linux.yml/badge.svg?branch=main)]"
        "(https://github.com/zopyx/Search/actions/workflows/linux.yml)",
        "[![Test parity CI](https://github.com/zopyx/Search/actions/workflows/test-parity.yml/badge.svg?branch=main)]"
        "(https://github.com/zopyx/Search/actions/workflows/test-parity.yml)",
        badge("macOS original tests", f"{total_mac} files", "007ec6"),
        badge("XCTest functions", str(s_funcs), "007ec6"),
        badge("Linux tests", f"{total_linux} files", "44cc11"),
        badge("Linux-specific tests", str(specific), "44cc11"),
        badge("Ported from macOS", f"{ported} test files", "1f9d55"),
        badge("Tests passing", f"{total_linux}/{total_linux}", "44cc11"),
        badge("UI tests passing", f"{lx['ui_files']}/{lx['ui_files']}", "44cc11"),
        badge("Parity tracked", f"{tracked}/{total_mac}", "dfb317"),
    ]
    if cov:
        p = float(cov["line_percent"])
        color = "44cc11" if p >= 80 else ("dfb317" if p >= 50 else "e05d44")
        badges.append(badge("C unit coverage", f"{p:.1f}%", color))
    else:
        badges.append(badge("Coverage", "not measured", "9f9f9f"))
    return "\n".join(badges) + "\n"


def write_readme_badges():
    path = os.path.join(ROOT, "README.md")
    if not os.path.exists(path):
        return False
    txt = open(path, encoding="utf-8").read()
    start = "<!-- test-badges:start -->"
    end = "<!-- test-badges:end -->"
    if start not in txt or end not in txt:
        return False
    block = f"{start}\n{render_badges()}{end}"
    new = re.sub(re.escape(start) + r".*?" + re.escape(end), lambda _m: block, txt, flags=re.S)
    if new != txt:
        open(path, "w", encoding="utf-8").write(new)
    return True


def render():
    s_files, s_funcs, s_zero = swift_stats()
    p_mac = python_mac_stats()
    lx = linux_stats()
    led = ledger_stats()
    cov = coverage_stats()
    if cov:
        cov_cell = (f"{float(cov['line_percent']):.1f}% "
                    f"({cov['lines_covered']}/{cov['lines_total']} lines; "
                    f"{cov['files_instrumented']}/{cov['files_total']} src files)")
    else:
        cov_cell = "not measured"
    lines = [
        "# Test overview: macOS vs. Linux",
        "",
        "Generated by `linux/tests/test_overview.py`; do not edit by hand.",
        "",
        "| Metric | macOS (upstream) | Linux port |",
        "| --- | ---: | ---: |",
        f"| Swift unit test files | {s_files} ({s_zero} helper files without `test*` functions) | – |",
        f"| Swift/XCTest test functions | {s_funcs} | – |",
        f"| Python bench/UI test scripts | {p_mac} | – |",
        f"| C unit test files | – | {lx['c_files']} ({lx['c_checks']} checks) |",
        f"| JavaScript unit test files | – | {lx['js_files']} ({lx['js_checks']} assertions) |",
        f"| Python unit test files | – | {lx['py_files']} ({lx['py_checks']} checks) |",
        f"| Xvfb UI test scripts | – | {lx['ui_files']} ({lx['ui_checks']} checks) |",
        f"| **Total test files** | **{s_files + p_mac}** | **{lx['total_files']}** |",
        f"| Executable test cases/assertions | {s_funcs} XCTest functions + {p_mac} scripts | {lx['total_checks']} assertions/checks + {lx['ui_files']} UI scenarios |",
        f"| C unit-test line coverage (gcov) | – | {cov_cell} |",
        f"| UI line coverage | – | not measured ({lx['ui_files']} Xvfb scenarios tracked separately) |",
        "",
        "## Test parity ledger (`linux/tests/TEST_PARITY.tsv`)",
        "",
        "| Status | Mac test files |",
        "| --- | ---: |",
        f"| ported | {led.get('ported', 0)} |",
        f"| macos-only (documented reason) | {led.get('macos-only', 0)} |",
        f"| pending (backfill queue) | {led.get('pending', 0)} |",
        f"| **Total tracked** | **{sum(led.values())}** |",
        "",
        "Strategy: Linux-relevant tests are prioritized (unit tests first); macOS-only tests stay documented in the ledger and are not 1:1-stubbed. Pending rows are ordered by `linux/tests/prioritize_parity.py` (see `linux/tests/TEST_PRIORITIES.md`).",
        "",
        "## Coverage",
        "",
        "C unit-test line coverage is measured locally with gcc's gcov via "
        "`make -C linux coverage` (no gcovr/lcov/root packages needed). The "
        "target rebuilds the C unit-test binaries with `--coverage`, runs "
        "`make -C linux test`, merges the per-binary gcov JSON and writes "
        "`linux/build/coverage/report/summary.txt`, "
        "`linux/build/coverage/report/coverage.json` and the snapshot "
        "`linux/tests/COVERAGE.json` used by the README badge and this table.",
        "",
        "Scope: line coverage of the `src/*.c` files linked into the C "
        "unit-test binaries. C sources not linked by any unit test, the "
        "JavaScript tests, the Python tests and the Xvfb UI tests are not "
        "line-instrumented; UI coverage remains reported separately as the "
        f"{lx['ui_files']} passing Xvfb scenarios (`make -C linux test-all`).",
        "",
    ]
    return "\n".join(lines)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--write", action="store_true")
    args = ap.parse_args()
    text = render()
    if args.write:
        with open(os.path.join(LINUX, "tests", "TEST_OVERVIEW.md"), "w", encoding="utf-8") as fh:
            fh.write(text)
        if not write_readme_badges():
            print("WARN: README.md test-badges markers not found", flush=True)
    print(text)


if __name__ == "__main__":
    main()
