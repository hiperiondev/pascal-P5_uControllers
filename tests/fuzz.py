"""Mutation fuzzer for the compiler front end.

Takes the programs of standard_tests/, damages them (delete or duplicate a line, delete a token,
truncate, insert a stray character, swap two neighbouring characters) and compiles every mutant.
The compiler must never crash, never hang and, when it rejects a program, must say where: every
diagnostic has the form `file:line:col: phase error ...`.

A mutant that is accepted is also checked by the IR verifier (`--verify-ir`), so a damaged program
that still compiles cannot produce inconsistent code.

Usage: python3 tests/fuzz.py [--count N] [--seed S] [--jobs J] [--timeout SECONDS] [--keep DIR]
Exit status: 0 when no mutant crashed, hung or produced a diagnostic without a location.
"""
import argparse
import concurrent.futures
import glob
import os
import random
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SUITE = os.path.join(ROOT, "standard_tests")

LOCATED = re.compile(r"^[^\s:][^:]*:\d+:\d+: (lexical|syntax|semantic|codegen|internal) error", re.M)
INTERNAL = re.compile(r"^(?:.*?:\d+:\d+: )?internal error", re.M)
STRAY = ["é", "\x00", "\x7f", "\x1a", "ÿ", "{", "}", "(*", "*)", "'", "#", "$", "`", "\\", "~", "\t", "\f"]


def mutate(text: str, rnd: random.Random) -> str:
    lines = text.split("\n")
    kind = rnd.randrange(8)
    if kind == 0 and len(lines) > 2:
        del lines[rnd.randrange(len(lines))]
    elif kind == 1:
        i = rnd.randrange(len(lines))
        lines.insert(i, lines[i])
    elif kind == 2:
        return text[:rnd.randrange(len(text) + 1)]
    elif kind == 3:
        i = rnd.randrange(len(text) + 1)
        return text[:i] + rnd.choice(STRAY) + text[i:]
    elif kind == 4 and len(text) > 2:
        i = rnd.randrange(len(text) - 1)
        return text[:i] + text[i + 1] + text[i] + text[i + 2:]
    elif kind == 5:
        words = re.findall(r"\w+|\W", text)
        if words:
            del words[rnd.randrange(len(words))]
        return "".join(words)
    elif kind == 6:
        words = re.findall(r"\w+|\W", text)
        if len(words) > 2:
            i = rnd.randrange(len(words))
            words.insert(rnd.randrange(len(words)), words[i])
        return "".join(words)
    else:
        i = rnd.randrange(len(text) + 1)
        j = min(len(text), i + rnd.randrange(1, 40))
        return text[:i] + text[j:]
    return "\n".join(lines)


def run_one(args):
    idx, text, timeout, keep = args
    with tempfile.TemporaryDirectory() as d:
        src = os.path.join(d, "mutant.pas")
        with open(src, "w", encoding="latin-1", newline="") as fh:
            fh.write(text)
        out = os.path.join(d, "mutant")
        try:
            p = subprocess.run([sys.executable, "-m", "p5c", src, "-o", out, "--verify-ir"], cwd=ROOT,
                               capture_output=True, text=True, timeout=timeout)
        except subprocess.TimeoutExpired:
            verdict = ("hang", "no result after %d s" % timeout)
        else:
            err = p.stderr
            if "Traceback" in err:
                verdict = ("crash", err.strip().splitlines()[-1])
            elif p.returncode not in (0, 1):
                verdict = ("status", f"exit status {p.returncode}")
            elif p.returncode == 1 and not LOCATED.search(err):
                verdict = ("nolocation", err.strip()[:200])
            elif INTERNAL.search(err):
                verdict = ("internal", err.strip().splitlines()[0])
            else:
                verdict = ("ok", "")
        if verdict[0] != "ok" and keep:
            os.makedirs(keep, exist_ok=True)
            with open(os.path.join(keep, f"mutant{idx:05d}_{verdict[0]}.pas"), "w", encoding="latin-1",
                      newline="") as fh:
                fh.write(text)
    return idx, verdict


def main(argv=None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--count", type=int, default=400)
    ap.add_argument("--seed", type=int, default=1)
    ap.add_argument("--jobs", type=int, default=2)
    ap.add_argument("--timeout", type=int, default=30)
    ap.add_argument("--keep", help="directory that receives every failing mutant")
    a = ap.parse_args(argv)
    rnd = random.Random(a.seed)
    sources = []
    for path in sorted(glob.glob(os.path.join(SUITE, "*.pas"))):
        with open(path, encoding="latin-1") as fh:
            text = fh.read()
        if len(text) < 60000:
            sources.append(text.replace("\r", ""))
    jobs = []
    for i in range(a.count):
        text = rnd.choice(sources)
        for _ in range(rnd.choice((1, 1, 2, 3))):
            text = mutate(text, rnd)
        jobs.append((i, text, a.timeout, a.keep))
    bad = {}
    with concurrent.futures.ThreadPoolExecutor(a.jobs) as ex:
        for idx, (kind, detail) in ex.map(run_one, jobs):
            if kind != "ok":
                bad.setdefault(kind, []).append((idx, detail))
    total = sum(len(v) for v in bad.values())
    print(f"{a.count} mutants, {total} problems")
    for kind, items in sorted(bad.items()):
        print(f"  {kind}: {len(items)}")
        seen = set()
        for idx, detail in items:
            if detail not in seen and len(seen) < 6:
                seen.add(detail)
                print(f"    mutant {idx}: {detail}")
    return 1 if total else 0


if __name__ == "__main__":
    sys.exit(main())
