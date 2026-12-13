"""Command line: python3 -m p5c source.pas [-o base] [-O0|-O1|-O2] [-I dir] [--emit-ir] [--emit-lst] [--verify-ir]
[--real64] [-q]"""
import argparse
import sys

from .driver import compile_file, run_deep


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(prog="p5c", description="Pascal-P5 compiler for the stack VM")
    ap.add_argument("source")
    ap.add_argument("-o", dest="out", help="output base name (without extension)")
    ap.add_argument("-O", dest="opt", type=int, default=2, choices=(0, 1, 2),
                    help="optimization level: 0 none, 1 local rewrites, 2 also control flow and whole program")
    ap.add_argument("-I", dest="include_dirs", action="append", default=[], metavar="DIR",
                    help="directory searched for {$include 'file'} (repeatable)")
    ap.add_argument("--emit-ir", action="store_true", help="write the optimized IR to <base>.ir")
    ap.add_argument("--emit-lst", action="store_true", help="write a listing to <base>.lst")
    ap.add_argument("--verify-ir", action="store_true", help="check the IR after generation and after optimization")
    ap.add_argument("--real64", action="store_true",
                    help="optional 64-bit arithmetic: reals are IEEE doubles (the default is the 32-bit float of the VM); "
                         "run the program with the runner that `make runvm64` builds")
    ap.add_argument("-q", "--quiet", action="store_true", help="do not print the VM resources the program needs")
    ap.add_argument("--debug", action="store_true", help="let internal errors raise (traceback) for debugging p5c")
    a = ap.parse_args(argv)
    return run_deep(lambda: compile_file(a.source, a.out, a.opt, a.emit_ir, a.emit_lst, a.verify_ir,
                                         debug=a.debug, include_dirs=a.include_dirs,
                                         info=None if a.quiet else sys.stdout, real64=a.real64))


if __name__ == "__main__":
    sys.exit(main())
