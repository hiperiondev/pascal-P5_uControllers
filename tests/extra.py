#!/usr/bin/env python3
"""Regression tests for behaviour that the standard suite does not exercise.

Every `tests/extra/<name>.pas` is compiled, run in an empty directory and its output compared with
`tests/extra/<name>.out`. Run it from the project root after `make -C runtime`:

    python3 tests/extra.py [--real64]

The programs are compiled with the default 32-bit reals and run on `build/runtime/runvm`. With `--real64` they are compiled
with `p5c --real64` and run on `build/runtime/runvm64`; a case whose output depends on the width of the reals has the expected
output of that mode in `tests/extra/<name>.out64`, and the other cases use `<name>.out` in both. A case whose name contains `_i64`
uses the 64-bit integer types, which exist only in the 64-bit mode, so it runs only with `--real64`.
"""
import argparse
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD_ROOT = os.environ.get("BUILD_ROOT") or os.path.join(ROOT, "build")  # where the Makefiles write what they build
EXTRA = os.path.join(ROOT, "tests", "extra")
RUNVM = os.environ.get("P5_RUNVM") or os.path.join(BUILD_ROOT, "runtime", "runvm")


def run_case(name: str, real64: bool = False, runvm: str = RUNVM) -> str:
    """Return an empty string when the case passes, otherwise the reason it fails."""
    with tempfile.TemporaryDirectory() as work:
        base = os.path.join(work, name)
        comp = subprocess.run([sys.executable, "-m", "p5c", os.path.join(EXTRA, name + ".pas"), "-o", base]
                              + (["--real64"] if real64 else []), cwd=ROOT, capture_output=True, text=True)
        if comp.returncode != 0:
            return "does not compile: " + (comp.stdout + comp.stderr).strip().splitlines()[0]
        run = subprocess.run([runvm, "--plain", base + ".bin", base + ".map"], cwd=work, capture_output=True,
                             text=True, stdin=subprocess.DEVNULL, timeout=120)
        expected_file = os.path.join(EXTRA, name + ".out")
        if real64 and os.path.exists(expected_file + "64"):
            expected_file += "64"
        with open(expected_file) as f:
            expected = f.read()
        # a run-time error quotes the absolute path of the source: compare it with the name of the case
        got = (run.stdout + run.stderr).replace(os.path.join(EXTRA, name + ".pas"), name + ".pas")
        if got != expected:
            return "output differs from %s.out" % name
    return ""


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--real64", action="store_true", help="64-bit reals: compile with --real64, run on build/runtime/runvm64")
    a = ap.parse_args()
    runvm = RUNVM
    if a.real64 and not os.environ.get("P5_RUNVM"):
        runvm = os.path.join(BUILD_ROOT, "runtime", "runvm64")
    names = sorted(f[:-4] for f in os.listdir(EXTRA) if f.endswith(".pas") and (a.real64 or "_i64" not in f))
    failed = 0
    for name in names:
        why = run_case(name, a.real64, runvm)
        print(("FAIL " if why else "ok   ") + name + (": " + why if why else ""))
        failed += bool(why)
    print("%d of %d passed" % (len(names) - failed, len(names)))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
