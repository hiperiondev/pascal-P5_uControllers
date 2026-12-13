#!/usr/bin/env python3
"""Tests of hal_mcu_ffi: Pascal programs that call the HAL through the runner of the dummy port.

    python3 tests/run_tests.py [--update] [name ...]

Each program of tests/programs is compiled with p5c, once for 32-bit reals and once with --real64, and run on the
matching runner (build/hal_mcu_ffi/runvm_hal, build/hal_mcu_ffi/runvm64_hal). The standard output must equal the file `<name>.out` of the
program, for both widths. The programs that end with a run-time error list the expected error in `<name>.err`, and
the program that needs a group that the runner does not have runs on a runner that was built without it.
`--update` writes the expected files from the current output (review the difference before committing it).
"""
import os
import re
import shutil
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
FFI = os.path.dirname(HERE)
ROOT = os.path.dirname(FFI)
PROGRAMS = os.path.join(HERE, "programs")
INCLUDE = os.path.join(FFI, "include")
BUILD = os.path.join(os.environ.get("BUILD_ROOT") or os.path.join(ROOT, "build"), "hal_mcu_ffi")
RUNNERS = {32: os.path.join(BUILD, "runvm_hal"), 64: os.path.join(BUILD, "runvm64_hal")}
SUBSET = {32: os.path.join(BUILD, "subset", "runvm_hal"), 64: os.path.join(BUILD, "subset", "runvm64_hal")}

# Programs that must stop with a run-time error, and the program that needs the subset runner.
FAILING = {"hal_trap", "hal_unregistered"}
NEEDS_SUBSET = {"hal_unregistered"}


def compile_program(name, width, work):
    base = os.path.join(work, f"{name}_{width}")
    cmd = [sys.executable, "-m", "p5c", os.path.join(PROGRAMS, name + ".pas"), "-I", INCLUDE, "-o", base]
    if width == 64:
        cmd.append("--real64")
    proc = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(f"{name}: compilation failed\n{proc.stdout}{proc.stderr}")
    return base


def run_program(name, width, work):
    base = compile_program(name, width, work)
    runner = (SUBSET if name in NEEDS_SUBSET else RUNNERS)[width]
    env = dict(os.environ)
    env.update(HAL_DUMMY_UART1="loop", HAL_DUMMY_USB_CDC="loop", HAL_DUMMY_RESET="exit",
               HAL_DUMMY_DIR=os.path.join(work, f"data_{name}_{width}"))
    proc = subprocess.run([runner, "--plain", base + ".bin", base + ".map"], capture_output=True, text=True, env=env,
                          timeout=120)
    return proc.returncode, proc.stdout, proc.stderr


def error_line(stderr):
    match = re.search(r"runtime error \[P5-\d+\]: ([^\n]+)", stderr)
    return match.group(1).strip() if match else stderr.strip()


def main():
    args = sys.argv[1:]
    update = "--update" in args
    names = [a for a in args if not a.startswith("--")]
    if not names:
        names = sorted(f[:-4] for f in os.listdir(PROGRAMS) if f.endswith(".pas"))
    for width in (32, 64):
        for path in (RUNNERS[width], SUBSET[width]):
            if not os.path.exists(path):
                print(f"missing {path}: run `make -C hal_mcu_ffi test`")
                return 2
    failures = 0
    work = tempfile.mkdtemp(prefix="hal_ffi_")
    try:
        for name in names:
            for width in (32, 64):
                code, out, err = run_program(name, width, work)
                expected = os.path.join(PROGRAMS, name + ".out")
                failing = name in FAILING
                if failing != (code != 0):
                    print(f"FAIL {name} ({width}): exit code {code}\n{err}")
                    failures += 1
                    continue
                if update and width == 32:
                    with open(expected, "w") as f:
                        f.write(out)
                    if failing:
                        with open(os.path.join(PROGRAMS, name + ".err"), "w") as f:
                            f.write(error_line(err) + "\n")
                with open(expected) as f:
                    want = f.read()
                if out != want:
                    print(f"FAIL {name} ({width}): output differs")
                    sys.stdout.writelines(
                        f"  {line}\n" for line in difflines(want, out))
                    failures += 1
                    continue
                if failing:
                    with open(os.path.join(PROGRAMS, name + ".err")) as f:
                        want_err = f.read().strip()
                    if error_line(err) != want_err:
                        print(f"FAIL {name} ({width}): error '{error_line(err)}', expected '{want_err}'")
                        failures += 1
                        continue
                print(f"ok   {name} ({width})")
    finally:
        shutil.rmtree(work, ignore_errors=True)
    print(f"{failures} failure(s)")
    return 1 if failures else 0


def difflines(want, got):
    import difflib
    return list(difflib.unified_diff(want.splitlines(), got.splitlines(), "expected", "got", lineterm="", n=1))


if __name__ == "__main__":
    sys.exit(main())
