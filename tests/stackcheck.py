#!/usr/bin/env python3
"""Checks the VM resources that p5c reports (`.report.json`, key `vm_resources`) against real runs.

Every `tests/stack/<name>.pas` is compiled; the runner is then built four times with the sizes that the compiler
reports (`VM_THREAD_STACK_SIZE`, `VM_THREAD_MAX_CALL_DEPTH`, `PAS_MEM_CELLS`):

    * at the reported minimum the program must run and print what the reference build prints;
    * with a value stack that is `SLACK + 1` slots smaller, the run must end with "Stack overflow";
    * with a call depth that is `SLACK + 1` smaller, the run must end with "Stack overflow";
    * with a Pascal memory that is `SLACK + 1` cells smaller, the run must end with "Stack overflow". The reported cells
      are those of the frames: the memory of the runner also holds the heap that the reference run used (the buffers of
      the standard files), which `runvm --stats` measures and the build adds;
    * the runner is built with the table of file objects that the compiler reports (`PAS_MAX_FILES`), and a program that
      declares files of its own must end with "Heap exhausted" when the table has one entry less.

The reported figure is an upper bound over every path of the program, so it can exceed what one run uses by a
few slots; `SLACK` is that tolerance (0: the figure must be exact; the cells of the memory have a tolerance of their own). A recursive program reports `fixed + per_level * D`;
`DEPTH` below gives the D of each program (the number of nested recursive calls it makes). Run it from the project
root; it compiles four runners per program with gcc:

    python3 tests/stackcheck.py [--real64]

The runners have 32-bit reals, like `build/runtime/runvm`; `--real64` compiles the programs with `p5c --real64` and builds the
runners with 64-bit reals (`-DPAS_REAL64`).
"""
import argparse
import json
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD_ROOT = os.environ.get("BUILD_ROOT") or os.path.join(ROOT, "build")  # where the Makefiles write what they build
CASES = os.path.join(ROOT, "tests", "stack")
REFERENCE = os.environ.get("P5_RUNVM") or os.path.join(BUILD_ROOT, "runtime", "runvm")
GROUP_SOURCES = ["pas_group.c", "grp_math.c", "grp_real.c", "grp_arith.c", "grp_ordinal.c", "grp_heap.c", "grp_pack.c",
                 "pas_file.c", "pas_text.c", "grp_realio.c"]
SOURCES = ["runtime/runvm.c", "ffi_pascal/ffi_pascal.c"] + ["ffi_pascal/" + f for f in GROUP_SOURCES] + [
           "ffi_pascal/pas_ext.c", "ffi_pascal/ext_demo.c", "ffi_pascal/ext_str.c", "stack_vm/vm_ffis/ffi_print.c", "stack_vm/vm/vm.c", "stack_vm/vm/vm_heap.c"]

# nested recursive calls made by each program (0: not recursive) and the tolerance of its figures, in slots/frames
# and of its figure of memory cells (a recursive program reports `fixed + per_level * D`, which is a few cells above the
# real need because `fixed` counts the deepest point of a single entry into the cycle)
DEPTH = {"nested": (0, 0, 0), "external": (0, 0, 0), "files": (0, 0, 0), "files_local": (0, 0, 0),
         "files_rec": (200, 1, 7), "rec_self": (2000, 1, 3),
         "rec_mutual": (1500, 0, 3), "rec_param": (700, 1, 4)}


def build(work: str, stack: int, depth: int, real64: bool = False, cells: int = 0, files: int = 0) -> str:
    exe = os.path.join(work, "runvm_%d_%d_%d_%d" % (stack, depth, cells, files))
    if not os.path.exists(exe):
        subprocess.run(["gcc", "-std=gnu2x", "-O1", "-w", "-DVM_THREAD_STACK_SIZE=%d" % stack,
                        "-DVM_THREAD_MAX_CALL_DEPTH=%d" % depth] + (["-DPAS_MEM_CELLS=%du" % cells] if cells else [])
                       + (["-DPAS_MAX_FILES=%d" % files] if files else [])
                       + ["-Istack_vm/vm", "-Iffi_pascal",
                        "-Istack_vm/vm_ffis", "-o", exe] + (["-DPAS_REAL64"] if real64 else []) + SOURCES + ["-lm"],
                       cwd=ROOT, check=True)
    return exe


def run(exe: str, base: str, inp: str, stats: bool = False):
    stdin = open(inp, "rb") if os.path.exists(inp) else subprocess.DEVNULL
    p = subprocess.run([exe, "--plain"] + (["--stats"] if stats else []) + [base + ".bin", base + ".map"], stdin=stdin,
                       capture_output=True, timeout=120)
    return p.stdout + p.stderr, p.returncode


def memory_used(output: bytes):
    """(cells in frames, cells in the heap) that `runvm --stats` printed."""
    m = re.search(rb"memory cells: (\d+) in frames, (\d+) in the heap", output)
    return (int(m.group(1)), int(m.group(2))) if m else (0, 0)


def check(name: str, work: str, real64: bool = False) -> str:
    """Return an empty string when the case passes, otherwise the reason it fails."""
    levels, slack, cell_slack = DEPTH[name]
    src = os.path.join(CASES, name + ".pas")
    base = os.path.join(work, name)
    comp = subprocess.run([sys.executable, "-m", "p5c", src, "-o", base, "-q"] + (["--real64"] if real64 else []),
                          cwd=ROOT, capture_output=True, text=True)
    if comp.returncode != 0:
        return "does not compile: " + comp.stderr.strip()
    with open(base + ".report.json") as fh:
        res = json.load(fh)["vm_resources"]
    if res["recursive"] != (levels > 0):
        return "recursive is %s" % res["recursive"]
    stack = res["min_stack_size"] + res["stack_per_recursive_call"] * levels
    depth = res["min_call_depth"] + res["calls_per_recursive_call"] * levels
    cells = res["min_data_cells"] + res["cells_per_recursive_call"] * levels
    files = res["min_files"] + res["files_per_recursive_call"] * levels
    inp = os.path.join(CASES, name + ".inp")
    reference = REFERENCE
    if real64 and not os.environ.get("P5_RUNVM"):
        reference = os.path.join(BUILD_ROOT, "runtime", "runvm64")
    want, _ = run(reference, base, inp)
    _, heap = memory_used(run(reference, base, inp, stats=True)[0])
    cells += heap
    got, status = run(build(work, stack, depth, real64, cells, files), base, inp)
    if got != want or status != 0:
        return "fails with the reported minimum (stack %d, calls %d, cells %d, files %d): %s" % (
            stack, depth, cells, files, got.decode()[-160:])
    if files > 3:
        got, _ = run(build(work, stack, depth, real64, cells, files - 1), base, inp)
        if b"Heap exhausted" not in got:
            return "a table of %d file objects (reported minimum %d) does not run out" % (files - 1, files)
    got, _ = run(build(work, stack - slack - 1, depth, real64, cells, files), base, inp)
    if b"Stack overflow" not in got:
        return "stack %d (reported minimum %d) does not overflow" % (stack - slack - 1, stack)
    got, _ = run(build(work, stack, depth - slack - 1, real64, cells, files), base, inp)
    if b"Stack overflow" not in got:
        return "call depth %d (reported minimum %d) does not overflow" % (depth - slack - 1, depth)
    got, _ = run(build(work, stack, depth, real64, cells - cell_slack - 1, files), base, inp)
    if b"Stack overflow" not in got:
        return "memory of %d cells (reported minimum %d, heap %d) does not overflow" % (cells - cell_slack - 1, cells, heap)
    return ""


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--real64", action="store_true", help="64-bit reals: compile with --real64, build the runners with them")
    a = ap.parse_args()
    failed = 0
    with tempfile.TemporaryDirectory() as work:
        for name in sorted(DEPTH):
            why = check(name, work, a.real64)
            print(("FAIL " if why else "ok   ") + name + (": " + why if why else ""))
            failed += bool(why)
    print("%d of %d passed" % (len(DEPTH) - failed, len(DEPTH)))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
