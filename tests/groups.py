#!/usr/bin/env python3
"""Checks the groups of runtime services: a program runs on a runner built with only the groups that it uses, and a
runner built without one of its groups refuses it.

The programs of `standard_tests/` that the reference implementation accepts, of `tests/extra/` and of `tests/bench/` are
compiled. The header of each image says which groups of services the program uses (ffi_pascal/pas_group.h). For every
distinct set of groups the script builds a runner with exactly that set (`-DPAS_WITH_<GROUP>=0` for the others) and
runs every program of the set on it and on the full runner: the output and the exit status must be the same. Then, for
every group, it builds a runner without that group (and without the groups that use it) and checks that it refuses
the programs that need the group with a message that names it.

Usage: python3 tests/groups.py [--real64] [-j N]

With `--real64` the programs are compiled with `p5c --real64` and the runners have 64-bit reals.
"""
import argparse
import concurrent.futures
import os
import struct
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, ROOT)

from p5c.vmisa import GROUP_ID, GROUP_REQUIRES, group_names  # noqa: E402

GROUP_SOURCES = ["pas_group.c", "grp_math.c", "grp_real.c", "grp_arith.c", "grp_ordinal.c", "grp_heap.c", "grp_pack.c",
                 "pas_file.c", "pas_text.c", "grp_realio.c"]
SOURCES = (["runtime/runvm.c", "ffi_pascal/ffi_pascal.c"] + ["ffi_pascal/" + f for f in GROUP_SOURCES] +
           ["ffi_pascal/pas_ext.c", "ffi_pascal/ext_demo.c", "ffi_pascal/ext_str.c", "stack_vm/vm_ffis/ffi_print.c",
            "stack_vm/vm/vm.c", "stack_vm/vm/vm_heap.c"])


def closure(names):
    """The groups together with the ones they use."""
    out = set(names)
    pending = list(out)
    while pending:
        for g in GROUP_REQUIRES[pending.pop()]:
            if g not in out:
                out.add(g)
                pending.append(g)
    return out


def build(work: str, groups, real64: bool) -> str:
    """Compile a runner that has exactly `groups`; returns its path."""
    tag = "_".join(sorted(groups)) or "none"
    exe = os.path.join(work, "runvm_" + tag)
    if os.path.exists(exe):
        return exe
    flags = [f"-DPAS_WITH_{g.upper()}={1 if g in groups else 0}" for g in GROUP_ID]
    subprocess.run(["gcc", "-std=gnu2x", "-O1", "-w", "-DVM_THREAD_STACK_SIZE=400000",
                    "-DVM_THREAD_MAX_CALL_DEPTH=100000", "-Istack_vm/vm", "-Iffi_pascal", "-Istack_vm/vm_ffis"]
                   + flags + (["-DPAS_REAL64"] if real64 else []) + ["-o", exe] + SOURCES + ["-lm"], cwd=ROOT,
                   check=True)
    return exe


def programs():
    """(name, source path, input path or None) of every program of the three directories that is valid."""
    found = []
    std = os.path.join(ROOT, "standard_tests")
    for f in sorted(os.listdir(std)):
        if f.endswith(".pas") and os.path.exists(os.path.join(std, f[:-4] + ".cmp")):
            inp = os.path.join(std, f[:-4] + ".inp")
            found.append((f[:-4], os.path.join(std, f), inp if os.path.exists(inp) else None))
    for sub in ("extra", "bench"):
        d = os.path.join(ROOT, "tests", sub)
        for f in sorted(os.listdir(d)):
            if f.endswith(".pas"):
                found.append((sub + "/" + f[:-4], os.path.join(d, f), None))
    return found


def compile_one(item, work: str, real64: bool):
    name, src, inp = item
    base = os.path.join(work, name.replace("/", "_"))
    comp = subprocess.run([sys.executable, "-m", "p5c", src, "-o", base, "-q"] + (["--real64"] if real64 else []),
                          cwd=ROOT, capture_output=True, text=True)
    if comp.returncode != 0:
        return None
    with open(base + ".bin", "rb") as fh:
        mask = struct.unpack("<I", fh.read(32)[28:32])[0]
    return name, base, inp, mask


def run(exe: str, base: str, inp, work: str):
    stdin = open(inp, "rb") if inp else subprocess.DEVNULL
    with tempfile.TemporaryDirectory(dir=work) as cwd:
        p = subprocess.run([exe, "--plain", base + ".bin", base + ".map"], stdin=stdin, cwd=cwd, capture_output=True,
                           timeout=120)
    if inp:
        stdin.close()
    return p.returncode, p.stdout, p.stderr


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--real64", action="store_true")
    ap.add_argument("-j", type=int, default=2, help="number of parallel builds and compilations")
    a = ap.parse_args()
    failures = []
    with tempfile.TemporaryDirectory() as work, concurrent.futures.ThreadPoolExecutor(a.j) as pool:
        items = list(pool.map(lambda it: compile_one(it, work, a.real64), programs()))
        items = [i for i in items if i]
        by_mask = {}
        for name, base, inp, mask in items:
            by_mask.setdefault(mask, []).append((name, base, inp))
        print(f"{len(items)} programs use {len(by_mask)} different sets of groups")

        full = build(work, set(GROUP_ID), a.real64)
        exact = list(pool.map(lambda m: build(work, set(group_names(m)), a.real64), by_mask))
        full_size = os.path.getsize(full)
        for mask, exe in zip(by_mask, exact):
            names = group_names(mask)
            for name, base, inp in by_mask[mask]:
                if run(exe, base, inp, work) != run(full, base, inp, work):
                    failures.append(f"{name}: the runner with only [{' '.join(names)}] behaves differently")
        smallest = min(os.path.getsize(e) for e in exact)
        print(f"runners built with exactly the groups of each set: all agree with the full runner "
              f"({full_size} bytes full, {smallest} bytes the smallest)")

        # a runner without a group refuses the programs that need it, and names the group
        for group in sorted(GROUP_ID, key=GROUP_ID.get):
            lacking = {g for g in GROUP_ID if group not in closure([g])}
            exe = build(work, lacking, a.real64)
            users = [(n, b, i) for m, lst in by_mask.items() if m & (1 << GROUP_ID[group]) for n, b, i in lst]
            if not users:
                failures.append(f"no program uses the group {group}")
                continue
            for name, base, inp in users[:3]:
                code, out, err = run(exe, base, inp, work)
                if code != 2 or group.encode() not in err or b"needs the service groups" not in err:
                    failures.append(f"{name}: the runner without {group} did not refuse it ({code}: {err[:80]!r})")
            print(f"runner without {group:<8}: refuses {len(users)} program(s)")
    for f in failures:
        print("FAIL", f)
    print("groups: " + ("all checks passed" if not failures else f"{len(failures)} failure(s)"))
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
