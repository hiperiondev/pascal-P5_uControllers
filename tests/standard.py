"""Scores p5c and runvm against the Pascal-P5 standard test suite (standard_tests/).

Expected behaviour comes from the files of every test:

* <name>.ecp  listing of the reference compiler. Its '****' marker lines give the
              (line, error-number) pairs the compiler must report; `Errors in program: 0`
              means the program must compile.
* <name>.cmp  output of the reference interpreter: the program output, followed by a
              `*** Runtime error [line]: message` block when the run fails.
* <name>.inp  standard input, when present.

`iso7185pat` is the self-checking conformance test of the suite: every result line that ends in
`s/b <value>` states what it should have been. It has no .ecp/.cmp, so its lines are compared
one by one (see `selfcheck`). Real numbers are compared with a relative error of 1e-4, because some
expected values were written by hand with few digits; text is compared case-insensitively.

A test with errors passes when the set of reported (line, number) pairs equals the
expected set (a program rejected only for a line-less error such as an unfinished
forward declaration passes when it is rejected without numbered pairs). A valid test
passes when it compiles and the complete output of runvm equals the .cmp file.

Every program is compiled with `--verify-ir`, so the IR is checked after generation and after
optimization; an `internal error` of the compiler counts as a crash. `--opt` selects the
optimization level (the whole suite must pass at 0, 1 and 2).

The programs are compiled with the default 32-bit reals and run on `build/runtime/runvm`. `--real64` compiles them with
`p5c --real64` (64-bit reals) and runs them on `build/runtime/runvm64`. A real that `iso7185pat` checks below the range of
the normal floats (4e-45) can only be as close to the expected value as the spacing of single-precision denormals, so
with 32-bit reals the comparison of numbers also accepts that absolute difference (see `same_token`).

Usage: python3 tests/standard.py [--only NAME ...] [--opt N] [--jobs N] [--json FILE] [--real64] [-v]
"""
import argparse
import concurrent.futures
import glob
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD_ROOT = os.environ.get("BUILD_ROOT") or os.path.join(ROOT, "build")  # where the Makefiles write what they build
SUITE = os.path.join(ROOT, "standard_tests")
RUNVM = os.environ.get("P5_RUNVM") or os.path.join(BUILD_ROOT, "runtime", "runvm")
OUT = os.path.join(BUILD_ROOT, "standard")
OPT_LEVEL = 2
REAL64 = False

INTERNAL_RE = re.compile(r"^(?:.*?:\d+:\d+: )?internal error", re.M)
DIAG_RE = re.compile(r"^(.*?):(\d+):(\d+): (\w+) error(?: \[P5-(\d+)\])?: ", re.M)
MARK_RE = re.compile(r"^\s*(\d+)\s+\*\*\*\*(.*)$")
CARET_RE = re.compile(r"\^(\d+(?:,\d+)*)")


def read(path):
    with open(path, encoding="latin-1") as fh:
        return fh.read().replace("\r", "")


def expected_compile(base):
    """Return (number of errors, set of (line, code)) from the .ecp listing."""
    txt = read(base + ".ecp")
    m = re.search(r"Errors in program:\s*(\d+)", txt)
    n = int(m.group(1)) if m else -1
    pairs = set()
    for line in txt.splitlines():
        m = MARK_RE.match(line)
        if m:
            for group in CARET_RE.findall(m.group(2)):
                for code in group.split(","):
                    pairs.add((int(m.group(1)), int(code)))
    return n, pairs


def compile_one(src, out_base):
    cmd = [sys.executable, "-m", "p5c", src, "-o", out_base, "-O", str(OPT_LEVEL), "--verify-ir"]
    if REAL64:
        cmd.append("--real64")
    p = subprocess.run(cmd, cwd=ROOT, capture_output=True, text=True, timeout=300)
    if "Traceback" in p.stderr:
        return "crash", p.stderr.strip().splitlines()[-1], set()
    if INTERNAL_RE.search(p.stderr) or p.returncode not in (0, 1):
        return "crash", p.stderr.strip().splitlines()[0] if p.stderr.strip() else f"status {p.returncode}", set()
    pairs = {(int(m.group(2)), int(m.group(5))) for m in DIAG_RE.finditer(p.stderr)
             if m.group(4) != "internal" and m.group(5)}
    return ("ok" if p.returncode == 0 else "rejected"), p.stderr, pairs


def run_one(out_base, inp):
    stdin = open(inp, "rb").read() if os.path.exists(inp) else b""
    p = subprocess.run([RUNVM, out_base + ".bin", out_base + ".map"], input=stdin,
                       capture_output=True, timeout=120)
    return p.stdout.decode("latin-1").replace("\r", ""), p.stderr.decode("latin-1")


def score_test(name):
    base = os.path.join(SUITE, name)
    n_exp, pairs_exp = expected_compile(base)
    rec = {"name": name, "valid": n_exp == 0}
    out_base = os.path.join(OUT, name)
    status, text, pairs_got = compile_one(base + ".pas", out_base)
    rec["compile"] = status
    if status == "crash":
        rec.update(passed=False, note="compiler crashed: " + text)
        return rec
    if n_exp == 0:
        if status != "ok":
            rec.update(passed=False, note="valid program rejected: " + text.strip().splitlines()[0][:200])
            return rec
        try:
            out, err = run_one(out_base, base + ".inp")
        except subprocess.TimeoutExpired:
            rec.update(passed=False, note="run timed out")
            return rec
        want = read(base + ".cmp")
        rec["passed"] = out == want
        if not rec["passed"]:
            rec["note"] = "output differs"
            rec["got"] = out[-400:]
            rec["want"] = want[-400:]
            rec["stderr"] = err[-300:]
    else:
        rec["expected_pairs"] = sorted(pairs_exp)
        rec["got_pairs"] = sorted(pairs_got)
        if pairs_exp:
            rec["passed"] = status == "rejected" and pairs_got == pairs_exp
        else:
            rec["passed"] = status == "rejected" and not pairs_got
    return rec


SELFCHECK = "iso7185pat"
FLOAT_RE = re.compile(r"^[-+]?\d+(\.\d*)?([eE][-+]?\d+)?$")


# Smallest spacing of the single-precision floats (the least denormal), an absolute tolerance of 32-bit reals.
FLOAT_DENORMAL_STEP = 1.5e-45


def same_token(a, b):
    """Tokens agree when they are equal text or numbers that agree to the digits of the expected text.

    A few `s/b` values of iso7185pat were written by hand with five or six significant digits
    (some come from a single-precision run), so numbers agree within a relative error of 1e-4.
    """
    if a.lower() == b.lower():
        return True
    if FLOAT_RE.match(a) and FLOAT_RE.match(b):
        x, y = float(a), float(b)
        return abs(x - y) <= max(max(abs(x), abs(y)) * 1e-4, 0.0 if REAL64 else FLOAT_DENORMAL_STEP)
    return False


def same_tokens(a, b):
    return len(a) == len(b) and all(same_token(x, y) for x, y in zip(a, b))


def selfcheck(out):
    """Return (checks, failures) for the `... s/b ...` lines of the output of iso7185pat."""
    lines = out.split("\n")
    checks, failures = 0, []
    for i, line in enumerate(lines):
        if " s/b " not in line and not line.endswith(" s/b"):
            continue
        actual, _, expected = line.partition(" s/b")
        at, et = actual.split(), expected.split()
        if not et:
            continue
        checks += 1
        # the result may have been written on the lines before the marker
        k = i
        while len(at) < len(et) + 1 and k > 0 and i - k < 3:
            k -= 1
            at = lines[k].split() + at
        ok = same_tokens(at[-len(et):], et) or same_tokens(at[1:1 + len(et)], et)
        if not ok:
            failures.append((i + 1, line.strip()))
    return checks, failures


def score_selfcheck(name):
    base = os.path.join(SUITE, name)
    rec = {"name": name, "valid": True}
    out_base = os.path.join(OUT, name)
    status, text, _ = compile_one(base + ".pas", out_base)
    rec["compile"] = status
    if status != "ok":
        rec.update(passed=False, note="rejected: " + (text.strip().splitlines() or [""])[0][:200])
        return rec
    try:
        out, err = run_one(out_base, base + ".inp")
    except subprocess.TimeoutExpired:
        rec.update(passed=False, note="run timed out")
        return rec
    checks, failures = selfcheck(out)
    done = out.rstrip().endswith("program complete") and "Runtime error" not in out
    rec["checks"] = checks
    rec["failures"] = failures
    rec["passed"] = done and checks > 0 and not failures
    if not rec["passed"]:
        rec["note"] = f"{len(failures)} of {checks} self-checks failed" if done else "the run did not finish"
        rec["stderr"] = err[-300:]
    return rec


def main(argv=None):
    ap = argparse.ArgumentParser()
    ap.add_argument("--only", nargs="*", help="run only the tests whose name contains one of these strings")
    ap.add_argument("--opt", type=int, default=2, choices=(0, 1, 2), help="optimization level of the compiler")
    ap.add_argument("--jobs", type=int, default=2)
    ap.add_argument("--json", help="write per-test results to this file")
    ap.add_argument("--real64", action="store_true", help="64-bit reals: compile with --real64, run on build/runtime/runvm64")
    ap.add_argument("-v", "--verbose", action="store_true", help="show the failures")
    args = ap.parse_args(argv)
    global OPT_LEVEL, OUT, REAL64, RUNVM
    OPT_LEVEL = args.opt
    REAL64 = args.real64
    if REAL64 and not os.environ.get("P5_RUNVM"):
        RUNVM = os.path.join(BUILD_ROOT, "runtime", "runvm64")
    OUT = os.path.join(BUILD_ROOT, f"standard-O{args.opt}" + ("-real64" if REAL64 else ""))

    if not os.path.exists(RUNVM):
        subprocess.run(["make", "-C", os.path.join(ROOT, "runtime"), os.path.basename(RUNVM)], check=True)
    os.makedirs(OUT, exist_ok=True)
    names = sorted(os.path.basename(p)[:-4] for p in glob.glob(os.path.join(SUITE, "*.pas")))
    names = [n for n in names if os.path.exists(os.path.join(SUITE, n + ".ecp"))]
    if args.only:
        names = [n for n in names if any(o in n for o in args.only)]
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as ex:
        results = list(ex.map(score_test, names))
    if os.path.exists(os.path.join(SUITE, SELFCHECK + ".pas")) and (not args.only or any(o in SELFCHECK for o in args.only)):
        results.append(score_selfcheck(SELFCHECK))

    valid = [r for r in results if r["valid"]]
    invalid = [r for r in results if not r["valid"]]
    summary = {"tests": len(results), "passed": sum(r["passed"] for r in results),
               "valid_programs": len(valid), "valid_passed": sum(r["passed"] for r in valid),
               "invalid_programs": len(invalid), "invalid_passed": sum(r["passed"] for r in invalid),
               "crashes": sum(r["compile"] == "crash" for r in results)}
    print(json.dumps(summary, indent=2))
    if args.verbose:
        for r in results:
            if not r["passed"]:
                print("FAIL", r["name"], r.get("note", ""))
                if "want" in r:
                    print("  want:", repr(r["want"][-200:]))
                    print("  got :", repr(r["got"][-200:]))
                    print("  err :", r["stderr"].strip()[-200:])
                elif "failures" in r:
                    for ln, text in r["failures"][:20]:
                        print(f"  line {ln}: {text}")
                elif "expected_pairs" in r:
                    print("  want:", r["expected_pairs"], "got:", r["got_pairs"])
    if args.json:
        with open(args.json, "w") as fh:
            json.dump({"summary": summary, "results": results}, fh, indent=2)
    return 0 if summary["passed"] == summary["tests"] else 1


if __name__ == "__main__":
    sys.exit(main())
