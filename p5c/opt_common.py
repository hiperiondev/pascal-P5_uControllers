"""Shared pieces of the optimizer passes: statistics, instruction predicates and stack-shape analysis.

The passes of the optimizer (`opt_peephole.py`, `opt_flow.py`) work on the instruction list of one function. What they
share lives here: the counters of the build report, small predicates and `operand_start`, which finds the instructions
that compute one operand of the stack code.
"""
from typing import Dict, List, Optional, Tuple

from .ir import FFI_EFFECT, VM_EFFECT, Ins, Module, ext_effect

# Pascal integers are the 32-bit values of the VM without the most negative one (`-maxint..maxint`).
MAXINT = 2147483647

# comparison followed by a logical negation is the opposite comparison (integers have no NaN; reals are compared by a
# service and are not inverted: an arithmetic overflow can produce a NaN)
INVERSE_COMPARISON = {"LT": "GTE", "LTE": "GT", "GT": "LTE", "GTE": "LT"}

# a service that leaves the straight-line code: an operand that contains one cannot be moved or analysed
NON_LINEAR = frozenset({"GOTOX", "TRAP", "BATCH"})
# an operand longer than this many instructions is not searched for (keeps the passes linear in practice)
MAX_OPERAND = 48


class Stats:
    """Counts what the optimizer did, for the build report."""

    def __init__(self) -> None:
        self.before = 0
        self.after = 0
        self.folded = 0         # constants folded and checks of constants removed
        self.peephole = 0       # local rewrites
        self.jumps = 0          # jumps threaded or removed
        self.dead = 0           # unreachable instructions removed
        self.routines = 0       # unreachable routines removed
        self.branches = 0       # conditional jumps decided at compile time
        self.inverted = 0       # conditions inverted so that a jump over a jump disappears
        self.duplicated = 0     # jumps to a return sequence replaced by a copy of it
        self.strings = 0        # string literals that no remaining code names, dropped from the image

    def as_dict(self) -> Dict[str, int]:
        return dict(self.__dict__)


def is_ins(i: Ins, op: str, a=None) -> bool:
    """True when `i` is the instruction `op` (with the first operand `a`, when given)."""
    return i.op == op and (a is None or i.a == a)


def is_int32(v: int) -> bool:
    return -2147483648 <= v <= 2147483647


def stack_effect(module: Module, i: Ins) -> Optional[Tuple[int, int]]:
    """(values popped, values pushed) of a straight-line instruction, None for control flow and anything unknown."""
    op = i.op
    if op in ("iconst", "local", "retval"):
        return 0, 1
    if op == "vm":
        return VM_EFFECT.get(i.a)
    if op == "ffi":
        if i.a in NON_LINEAR:
            return None
        if i.a == "XCALL":
            return ext_effect(module.tables, i)
        if i.a == "STRCMP":
            # an operand that is not a string literal is the address of an array and is on the stack
            left, right = module.tables[i.b + 2], module.tables[i.b + 3]
            return (left < 0) + (right < 0), 1
        return FFI_EFFECT.get(i.a)
    return None


def operand_start(module: Module, code: List[Ins], end: int) -> Optional[int]:
    """Index where the instructions that compute the value on top of the stack after `code[:end]` begin.

    `code[start:end]` is a complete operand: it needs nothing below it and leaves exactly one value. None when the
    value is not computed by straight-line code that the optimizer understands (a label, a jump or a call lies in
    between, or the operand is too long)."""
    need = 1
    i = end
    while need > 0:
        i -= 1
        if i < 0 or end - i > MAX_OPERAND:
            return None
        eff = stack_effect(module, code[i])
        if eff is None:
            return None
        pops, pushes = eff
        if pushes > need:
            return None         # it leaves a value that the operand does not consume
        need += pops - pushes
    return i


def copy_ins(i: Ins) -> Ins:
    """A new instruction equal to `i` (the passes change instructions in place, so a copy is never shared)."""
    c = Ins(i.op, i.a, i.b, i.line)
    c.steps = i.steps
    return c
