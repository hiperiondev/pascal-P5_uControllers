#!/usr/bin/env python3
"""Benchmark harness: compiles every tests/bench/*.pas, runs it on the VM, checks the output against the
`.out` file and reports the number of VM steps (a deterministic measure of the generated code) and the time.

Usage: python3 tests/bench.py [--opt N] [--real64] [NAME ...]

The programs are compiled with the default 32-bit reals and run on `build/runtime/runvm`; `--real64` compiles them with
`p5c --real64` and runs them on `build/runtime/runvm64`.
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD_ROOT = os.environ.get("BUILD_ROOT") or os.path.join(ROOT, "build")  # where the Makefiles write what they build
BENCH = os.path.join(ROOT, "tests", "bench")
RUNVM = os.environ.get("P5_RUNVM") or os.path.join(BUILD_ROOT, "runtime", "runvm")


def run_one(name: str, opt: int, tmp: str, real64: bool = False, runvm: str = RUNVM):
    """Compile and run one benchmark; returns (ok, steps, seconds, message)."""
    src = os.path.join(BENCH, name + ".pas")
    base = os.path.join(tmp, name)
    comp = subprocess.run([sys.executable, "-m", "p5c", src, "-o", base, "-O", str(opt)] + (["--real64"] if real64 else []),
                          cwd=ROOT, capture_output=True, text=True)
    if comp.returncode != 0:
        return False, 0, 0.0, "compile error:\n" + comp.stderr
    t0 = time.time()
    run = subprocess.run([runvm, "--plain", "--stats", base + ".bin", base + ".map"], capture_output=True, text=True)
    elapsed = time.time() - t0
    expected = open(os.path.join(BENCH, name + ".out")).read().split()
    got = run.stdout.split()
    m = re.search(r"vm steps: (\d+)", run.stderr)
    steps = int(m.group(1)) if m else 0
    if run.returncode != 0 or got != expected:
        return False, steps, elapsed, f"expected {expected}, got {got}\n{run.stderr}"
    return True, steps, elapsed, ""


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--opt", type=int, default=2, choices=(0, 1, 2))
    ap.add_argument("--real64", action="store_true", help="64-bit reals: compile with --real64, run on build/runtime/runvm64")
    ap.add_argument("names", nargs="*")
    a = ap.parse_args()
    runvm = RUNVM
    if a.real64 and not os.environ.get("P5_RUNVM"):
        runvm = os.path.join(BUILD_ROOT, "runtime", "runvm64")
    names = a.names or sorted(f[:-4] for f in os.listdir(BENCH) if f.endswith(".pas"))
    failed = 0
    total_steps = 0
    with tempfile.TemporaryDirectory() as tmp:
        print(f"{'program':<10} {'vm steps':>12} {'seconds':>9}")
        for n in names:
            ok, steps, secs, msg = run_one(n, a.opt, tmp, a.real64, runvm)
            total_steps += steps
            print(f"{n:<10} {steps:>12} {secs:>9.3f}  {'ok' if ok else 'FAIL'}")
            if not ok:
                failed += 1
                print(msg)
    print(f"{'total':<10} {total_steps:>12}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
