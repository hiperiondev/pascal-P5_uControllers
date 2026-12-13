"""Control-flow passes of the optimizer: jump threading, unreachable code, jumps over jumps and return sequences.

Every pass takes the instruction list of one function and returns True when it changed it. Labels that other routines
reach (the entry of the routine, the targets of a non-local `goto`) are the `roots` of the function and are never
removed.

    thread_jumps               a jump to a label that is followed by another jump goes straight to its target
    remove_unreachable         instructions that no path from a root reaches are deleted
    remove_jump_to_next        a jump to the instruction that follows it is deleted
    drop_unused_labels         a label that no jump or call names is deleted, so the blocks around it merge
    invert_branch_over_jump    `jz L; jmp M; L:` is one jump on the opposite condition
    duplicate_returns          a jump to a short sequence that ends the routine is replaced by a copy of the sequence
"""
from typing import Dict, List, Set

from .ir import Ins
from .opt_common import INVERSE_COMPARISON, Stats, copy_ins, is_ins

# a sequence that ends a routine is copied in place of a jump to it when it has at most this many instructions
MAX_RETURN_COPY = 4
# instructions of a sequence that ends a routine: no control flow but the last one, no label, no call
RETURNS = ("ret", "retv", "halt")


def thread_jumps(code: List[Ins], st: Stats) -> bool:
    """A jump to a label that is followed by another jump goes straight to the target of that jump."""
    changed = False
    target: Dict[str, str] = {}
    for idx, ins in enumerate(code):
        if is_ins(ins, "label"):
            j = idx + 1
            while j < len(code) and is_ins(code[j], "label"):
                j += 1
            if j < len(code) and is_ins(code[j], "jmp"):
                target[ins.a] = code[j].a
    for ins in code:
        if ins.op in ("jmp", "jz"):
            seen = set()
            t = ins.a
            while t in target and t not in seen:
                seen.add(t)
                t = target[t]
            if t != ins.a:
                ins.a = t
                st.jumps += 1
                changed = True
    return changed


def remove_unreachable(code: List[Ins], roots: Set[str], st: Stats) -> bool:
    """Delete the instructions that no path from the start of the routine or from a root label reaches."""
    index = {ins.a: n for n, ins in enumerate(code) if is_ins(ins, "label")}
    reached = [False] * len(code)
    work = [0] + [index[r] for r in roots if r in index]
    while work:
        pos = work.pop()
        while pos < len(code) and not reached[pos]:
            reached[pos] = True
            ins = code[pos]
            if ins.op in ("jmp", "jz"):
                t = index.get(ins.a)
                if t is not None and not reached[t]:
                    work.append(t)
                if ins.op == "jmp":
                    break
            elif ins.op in RETURNS:
                break
            pos += 1
    if all(reached):
        return False
    st.dead += sum(1 for n, ins in enumerate(code) if not reached[n] and not is_ins(ins, "label"))
    code[:] = [ins for n, ins in enumerate(code) if reached[n]]
    return True


def remove_jump_to_next(code: List[Ins], st: Stats) -> bool:
    """A jump to a label that immediately follows it (possibly after other labels) does nothing."""
    out: List[Ins] = []
    changed = False
    for idx, ins in enumerate(code):
        if is_ins(ins, "jmp"):
            j = idx + 1
            while j < len(code) and is_ins(code[j], "label") and code[j].a != ins.a:
                j += 1
            if j < len(code) and is_ins(code[j], "label") and code[j].a == ins.a:
                st.jumps += 1
                changed = True
                continue
        out.append(ins)
    code[:] = out
    return changed


def drop_unused_labels(code: List[Ins], keep: Set[str]) -> bool:
    """Delete the labels that no jump or call names and that are not roots."""
    used = {i.a for i in code if i.op in ("jmp", "jz", "call")} | keep
    kept = [i for i in code if not (is_ins(i, "label") and i.a not in used)]
    if len(kept) == len(code):
        return False
    code[:] = kept
    return True


def invert_branch_over_jump(code: List[Ins], st: Stats) -> bool:
    """`<cond>; jz L; jmp M; L:` is `<not cond>; jz M; L:`: one jump instead of two on the path that took the `jmp`.

    The negation is free for an integer comparison (it becomes the opposite comparison) and for a `NOT` that is
    already there; any other BOOL gets a `NOT`, which costs one service step and saves a VM instruction."""
    out: List[Ins] = []
    changed = False
    idx = 0
    while idx < len(code):
        ins = code[idx]
        if is_ins(ins, "jz") and idx + 2 < len(code) and is_ins(code[idx + 1], "jmp") and out:
            j = idx + 2
            labels = set()
            while j < len(code) and is_ins(code[j], "label"):
                labels.add(code[j].a)
                j += 1
            far = code[idx + 1]
            if ins.a in labels and far.a != ins.a:
                last = out[-1]
                if is_ins(last, "vm", "NOT"):
                    out.pop()
                elif last.op == "vm" and last.a in INVERSE_COMPARISON:
                    last.a = INVERSE_COMPARISON[last.a]
                else:
                    out.append(Ins("vm", "NOT", None, ins.line))
                out.append(Ins("jz", far.a, 0, ins.line))
                st.inverted += 1
                changed = True
                idx += 2
                continue
        out.append(ins)
        idx += 1
    code[:] = out
    return changed


def _return_sequences(code: List[Ins]) -> Dict[str, List[Ins]]:
    """For every label that starts a short sequence that ends the routine, that sequence."""
    found: Dict[str, List[Ins]] = {}
    for idx, ins in enumerate(code):
        if not is_ins(ins, "label"):
            continue
        j = idx + 1
        while j < len(code) and is_ins(code[j], "label"):
            j += 1
        seq: List[Ins] = []
        while j < len(code) and len(seq) < MAX_RETURN_COPY:
            nxt = code[j]
            if nxt.op in ("label", "jmp", "jz", "call") or (nxt.op == "ffi" and nxt.a == "GOTOX"):
                break
            seq.append(nxt)
            if nxt.op in RETURNS:
                found[ins.a] = seq
                break
            j += 1
    return found


def duplicate_returns(code: List[Ins], st: Stats) -> bool:
    """A jump to a short sequence that ends the routine (`LDV result; FLEAVE; retv`) is replaced by a copy of it:
    the path does not pay for the jump, and the copy can be simplified in the context of the jump."""
    sequences = _return_sequences(code)
    if not sequences:
        return False
    out: List[Ins] = []
    changed = False
    for ins in code:
        if is_ins(ins, "jmp") and ins.a in sequences:
            for src in sequences[ins.a]:
                out.append(copy_ins(src))
            st.duplicated += 1
            changed = True
            continue
        out.append(ins)
    code[:] = out
    return changed
