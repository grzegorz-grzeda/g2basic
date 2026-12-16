"""Write shields.io endpoint badges for test results and coverage.

Usage: python3 tests/make_badges.py BUILD_DIR OUTPUT_DIR

BUILD_DIR must be a standalone build configured with --coverage -O0 (see
docs/development.md). The script runs CTest there, then gcov on the unit test,
and writes tests.json and coverage.json to OUTPUT_DIR. It exits with CTest's
status after writing the badges, so a failing run still publishes a red badge.
"""
import json
import pathlib
import re
import subprocess
import sys

build = pathlib.Path(sys.argv[1]).resolve()
output = pathlib.Path(sys.argv[2])
output.mkdir(parents=True, exist_ok=True)


def badge(name, label, message, color):
    data = {"schemaVersion": 1, "label": label, "message": message, "color": color}
    (output / f"{name}.json").write_text(json.dumps(data) + "\n")
    print(f"{name}: {message} ({color})")


ctest = subprocess.run(["ctest", "--test-dir", str(build), "--output-on-failure", "-V"],
                       capture_output=True, text=True)
print(ctest.stdout[-2000:])
suites = re.search(r"(\d+)% tests passed, (\d+) tests failed out of (\d+)", ctest.stdout)
checks = re.search(r"PASS: (\d+) checks", ctest.stdout)

if ctest.returncode == 0 and suites:
    total = int(suites.group(3))
    detail = f"{checks.group(1)} checks, " if checks else ""
    badge("tests", "tests", f"{detail}{total}/{total} suites passing", "brightgreen")
else:
    failed = suites.group(2) if suites else "?"
    total = suites.group(3) if suites else "?"
    badge("tests", "tests", f"{failed} of {total} suites failing", "red")

objects = build / "tests" / "CMakeFiles" / "test_g2basic.dir"
gcov = subprocess.run(["gcov", "-b", "-o", ".", "test_g2basic.c.gcda"], cwd=objects,
                      capture_output=True, text=True)
report = re.search(r"File '[^']*src/g2basic\.c'\nLines executed:([\d.]+)%", gcov.stdout)
if report:
    lines = float(report.group(1))
    color = "brightgreen" if lines >= 95 else "green" if lines >= 90 else "yellow" if lines >= 75 else "red"
    badge("coverage", "coverage", f"{lines:.1f}%", color)
else:
    badge("coverage", "coverage", "unknown", "lightgrey")

sys.exit(ctest.returncode)
