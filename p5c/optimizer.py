"""IR optimizer: the pass pipeline that runs between the IR generator and the packer.

Levels: 0 changes nothing; 1 applies the local rewrites (`opt_peephole.py`) and the control-flow cleanup
(`opt_flow.py`); 2 adds the comparison inversion, the removal of jumps over jumps, the copy of short return sequences
and the removal of routines that the program never calls.

Every pass takes the instruction list of one function and reports whether it changed it. The function passes are
repeated until none of them changes anything (the result of one feeds the others, for example a branch that is decided
at compile time leaves unreachable code that the flow passes remove, and the removal merges blocks that the peephole
rules then see as one). The passes that look at the whole program run once at the end. All of them preserve the
run-time checks of the program.
"""
from typing import Callable, List, Set

from .ir import Function, LabelArg, Module
from .opt_common import Stats
from .opt_flow import (drop_unused_labels, duplicate_returns, invert_branch_over_jump, remove_jump_to_next,
                       remove_unreachable, thread_jumps)
from .opt_peephole import fold_checks, invert_comparisons, peephole

__all__ = ["Stats", "optimize"]

# upper bound of the rounds of the function passes; the passes converge long before it
MAX_ROUNDS = 20


def remove_dead_routines(module: Module, st: Stats) -> None:
    """Drop every routine that cannot be reached from the main routine through `call` and jump instructions."""
    by_label = {f.label: f for f in module.functions}
    live = set()
    work = [module.functions[0]]
    while work:
        fn = work.pop()
        if fn.label in live:
            continue
        live.add(fn.label)
        for i in fn.code:
            if i.op in ("call", "jmp", "jz") and i.a in by_label and i.a not in live:
                work.append(by_label[i.a])
    kept = [f for f in module.functions if f.label in live]
    st.routines += len(module.functions) - len(kept)
    module.functions[:] = kept


# services whose argument is the index of a string of the image
STRING_SERVICES = ("WR_STR", "EXTFILE")


def remove_unused_strings(module: Module, st: Stats) -> None:
    """Drop the string literals that no instruction names any more and renumber the others.

    A literal stays in the image when the code can still reach it: the argument of `WR_STR` and `EXTFILE`, the literal
    operands of a `STRCMP` table (an operand below 0 is an array on the stack) and the module and symbol of an `XCALL` or
    `XIMPORT` table. What the earlier passes removed (a branch that is decided at compile time, a routine that nothing
    calls) leaves its strings behind otherwise, and a string is flash of the microcontroller. The tables that hold
    string numbers are rewritten in place, once each (instructions may share a table); later calls of `Module.table`
    must not find them in the cache of the module, so the cache is dropped."""
    if not module.strings:
        return
    tables = module.tables
    positions = set()               # entries of the constant tables that hold the number of a string
    direct = []                     # instructions whose own argument is the number of a string
    for fn in module.functions:
        for i in fn.code:
            if i.op != "ffi":
                continue
            if i.a in STRING_SERVICES:
                direct.append(i)
            elif i.a == "STRCMP":
                positions.update(p for p in (i.b + 2, i.b + 3) if tables[p] >= 0)
            elif i.a in ("XCALL", "XIMPORT"):
                positions.update((i.b, i.b + 1))
    used = sorted({i.b for i in direct} | {tables[p] for p in positions})
    if len(used) == len(module.strings):
        return
    renumber = {old: new for new, old in enumerate(used)}
    for i in direct:
        i.b = renumber[i.b]
    for p in positions:
        tables[p] = renumber[tables[p]]
    st.strings += len(module.strings) - len(used)
    module.strings[:] = [module.strings[old] for old in used]
    module._string_cache = {s: k for k, s in enumerate(module.strings)}
    module._table_cache.clear()


def _entry_labels(module: Module) -> Set[str]:
    """Labels that code outside their own routine can reach: routine entries and targets of a non-local goto."""
    entry = {f.label for f in module.functions}
    entry |= {i.b.label for f in module.functions for i in f.code if i.op == "ffi" and isinstance(i.b, LabelArg)}
    return entry


def optimize_function(fn: Function, module: Module, st: Stats, level: int, entry: Set[str]) -> None:
    """Run the function passes of `level` on `fn` until they reach a fixed point."""
    code = fn.code
    passes: List[Callable[[], bool]] = [
        lambda: peephole(code, st, module),
        lambda: fold_checks(code, module, st),
        lambda: thread_jumps(code, st),
        lambda: drop_unused_labels(code, entry),
        lambda: remove_unreachable(code, entry, st),
        lambda: remove_jump_to_next(code, st),
    ]
    if level >= 2:
        passes += [
            lambda: invert_comparisons(code, st),
            lambda: invert_branch_over_jump(code, st),
            lambda: duplicate_returns(code, st),
        ]
    for _ in range(MAX_ROUNDS):
        changed = False
        for run in passes:
            changed |= run()
        if not changed:
            break
    drop_unused_labels(code, entry)


def optimize(module: Module, level: int = 2) -> Stats:
    """Optimize every function of the module in place."""
    st = Stats()
    st.before = sum(len(f.code) for f in module.functions)
    if level > 0:
        entry = _entry_labels(module)
        for fn in module.functions:
            optimize_function(fn, module, st, level, entry)
        if level >= 2:
            remove_dead_routines(module, st)
        remove_unused_strings(module, st)
    st.after = sum(len(f.code) for f in module.functions)
    return st
