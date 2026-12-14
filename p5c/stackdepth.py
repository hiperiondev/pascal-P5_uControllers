"""Resource requirements of a program: how large the VM and the Pascal memory must be so that the program runs
without overflow.

The VM keeps two bounded structures per thread, and the compiler can bound both from the final IR:

* the value stack (`VM_THREAD_STACK_SIZE` slots): it holds the operands of an expression and, below the frame of
  each call, the values that the call turns into the locals of the callee (`call L n`);
* the call frames (`VM_THREAD_MAX_CALL_DEPTH` entries): one for every nested `call`.

The runtime keeps the variables of the routines in frames of its own memory (`PAS_MEM_CELLS` cells). A frame is
reserved when the caller starts to build a call (`FNEW`, `FNEWS`, `FNEWP`), before its arguments are evaluated, and
released when the routine leaves it, so the same call graph bounds a third figure: the cells that the frames hold at
once (`cells`). The heap (the blocks of `new` and the buffers of files) grows from the other end of the same memory and
is not part of that figure.

The analysis
    1. scans each routine and records the deepest stack it reaches (`peak`) and every transfer to another routine:
       the depth at the transfer and whether it is a `call` (new VM frame, the callee starts above the depth at the
       call, locals included) or a `jmp`/`jz` to another routine (same frame; this is how `dispatch` continues a
       call through a procedural parameter);
    2. condenses the call graph into strongly connected components (Tarjan) and processes them callees first.
       A routine outside every cycle needs `max(peak, depth at a call + need of the callee)`;
    3. a cycle (recursion) has no static depth. Its cost is split into a fixed part, computed as if the cycle were
       entered once and left at once, and a per-level part: the deepest stack that one more nested call of the
       cycle adds. The result is `fixed + per_level * D`, where `D` is the number of nested calls inside cycles.

The figure is an upper bound that follows every path of the call graph, so it never under-reports. It is exact for
a program without recursion whose deepest path is executable, which is the normal case.

The runner keeps one slot of the value stack free (see `runtime/runvm.c`) and the Pascal runtime keeps
`CALL_DEPTH_RESERVE` frames of the call depth free (see `frame_alloc` in `ffi_pascal.c`); both are included in the
minimum sizes reported here.
"""
from dataclasses import dataclass, field
from typing import Dict, List, Optional, Set, Tuple

from .ir import FFI_EFFECT, ext_effect, VM_EFFECT, Function, Ins, LabelArg, Module, value_of

# free slots that the runner requires on the value stack after every VM instruction
STACK_SPARE = 1
# frames of `VM_THREAD_MAX_CALL_DEPTH` that the Pascal runtime keeps free: the main program owns one runtime frame
# and `frame_alloc` traps when `nframes + 4 >= max`, so N nested calls need a limit of N + 5
CALL_DEPTH_RESERVE = 5
# cells of the Pascal memory that stay free: cell 0 belongs to no frame, and `frame_alloc` keeps two cells free below the
# heap and requires the heap to start above the new frame (`g_sp + size + 2 < g_heap_top`)
MEM_SPARE = 4
# a verified routine never gets near this; it stops the scan of a routine whose IR is broken
_DEPTH_LIMIT = 1_000_000


@dataclass
class Edge:
    """A transfer of control from one routine to another."""
    target: str          # label of the destination routine
    depth: int           # stack depth, relative to the base of the routine, when the transfer happens
    is_call: bool        # True: `call` (new VM frame); False: `jmp`/`jz` into another routine (same frame)
    held: int = 0        # cells of frames that the routine has reserved for calls it is still building, the callee's
                         # frame not included


@dataclass
class RoutineScan:
    name: str
    peak: int = 0
    edges: List[Edge] = field(default_factory=list)
    peak_cells: int = 0  # most cells that the frames reserved for calls under construction hold at once


@dataclass
class RecursiveGroup:
    """A set of routines that can call each other (a cycle of the call graph)."""
    routines: List[str]
    per_level_slots: int     # stack that one more nested call of the cycle adds
    per_level_frames: int    # VM frames that one more nested call of the cycle adds
    per_level_cells: int = 0 # cells of Pascal memory that one more nested call of the cycle adds
    per_level_files: int = 0 # file objects that one more nested call of the cycle adds


# entries of the table of file objects that no Pascal file uses: handle 0, `input` and `output`
FILE_RESERVED = 3


@dataclass
class StackRequirement:
    """What the program asks of the VM. `slots`, `frames` and `cells` are for no nested call of a recursive cycle."""
    slots: int                          # value stack slots in use at the deepest point
    frames: int                         # VM call frames in use at the deepest point
    groups: List[RecursiveGroup] = field(default_factory=list)
    cells: int = 0                      # cells of Pascal memory that the frames hold at the deepest point
    files: int = FILE_RESERVED          # entries of the table of file objects at the deepest point, for no nested recursive call
    local_files: Dict[str, int] = field(default_factory=dict)   # routine -> file objects that each active call holds

    @property
    def recursive(self) -> bool:
        return bool(self.groups)

    @property
    def per_level_slots(self) -> int:
        return max((g.per_level_slots for g in self.groups), default=0)

    @property
    def per_level_frames(self) -> int:
        return max((g.per_level_frames for g in self.groups), default=0)

    @property
    def per_level_cells(self) -> int:
        return max((g.per_level_cells for g in self.groups), default=0)

    def min_stack_size(self, levels: int = 0) -> int:
        """Smallest `VM_THREAD_STACK_SIZE` that runs the program when `levels` nested recursive calls happen."""
        return self.slots + self.per_level_slots * levels + STACK_SPARE

    def min_call_depth(self, levels: int = 0) -> int:
        """Smallest `VM_THREAD_MAX_CALL_DEPTH` for the same program."""
        return self.frames + self.per_level_frames * levels + CALL_DEPTH_RESERVE

    @property
    def per_level_files(self) -> int:
        return max((g.per_level_files for g in self.groups), default=0)

    def min_data_cells(self, levels: int = 0) -> int:
        """Smallest `PAS_MEM_CELLS` that holds the frames of the program when `levels` nested recursive calls happen,
        without counting the heap (the blocks of `new` and the buffers of files take their cells on top)."""
        return self.cells + self.per_level_cells * levels + MEM_SPARE

    def min_files(self, levels: int = 0) -> int:
        """Smallest `PAS_MAX_FILES`: `input`, `output`, the file variables of the main program and those of the routines
        that are active at the deepest point, when `levels` nested recursive calls happen. The entry of a routine
        that has returned is taken again by the next file variable."""
        return self.files + self.per_level_files * levels

    def as_dict(self) -> Dict[str, object]:
        return {
            "min_stack_size": self.min_stack_size(),
            "min_call_depth": self.min_call_depth(),
            "min_data_cells": self.min_data_cells(),
            "min_files": self.min_files(),
            "files_per_call": dict(sorted(self.local_files.items())),
            "files_per_recursive_call": self.per_level_files,
            "recursive": self.recursive,
            "stack_per_recursive_call": self.per_level_slots,
            "calls_per_recursive_call": self.per_level_frames,
            "cells_per_recursive_call": self.per_level_cells,
            "recursive_routines": [g.routines for g in self.groups],
        }

    def summary(self) -> str:
        """Text for the end of a compilation."""
        s0, c0, m0 = self.min_stack_size(), self.min_call_depth(), self.min_data_cells()
        heap = "  PAS_MEM_CELLS counts the frames; the heap (blocks of `new`, buffers of files) needs more cells on top\n"
        if self.files > FILE_RESERVED or self.per_level_files:
            heap += f"  PAS_MAX_FILES >= {self.files}"
            if self.per_level_files:
                heap += f" + {self.per_level_files} * D"
            heap += " (file objects of `input`, `output` and the file variables of the active routines"
            if self.local_files:
                each = ", ".join(f"{n}: {k}" for n, k in sorted(self.local_files.items())[:6])
                more = ", ..." if len(self.local_files) > 6 else ""
                heap += f"; routines with file variables: {each}{more}"
            heap += ")\n"
        if not self.recursive:
            return (f"VM resources: VM_THREAD_STACK_SIZE >= {s0} (value stack slots), "
                    f"VM_THREAD_MAX_CALL_DEPTH >= {c0} (call frames), PAS_MEM_CELLS >= {m0} (memory cells)\n" + heap)
        names = sorted({n for g in self.groups for n in g.routines})
        shown = ", ".join(names[:6]) + (", ..." if len(names) > 6 else "")
        return (f"VM resources: VM_THREAD_STACK_SIZE >= {s0} + {self.per_level_slots} * D (value stack slots), "
                f"VM_THREAD_MAX_CALL_DEPTH >= {c0} + {self.per_level_frames} * D (call frames), "
                f"PAS_MEM_CELLS >= {m0} + {self.per_level_cells} * D (memory cells)\n"
                f"  D is the number of nested recursive calls at run time (N nested activations make D = N - 1);\n"
                f"  recursive routines: {shown}\n" + heap)


def _effect(module: Module, i: Ins) -> Tuple[int, int]:
    """(values popped, values pushed) by one instruction."""
    op = i.op
    if op in ("iconst", "local", "retval"):
        return 0, 1
    if op == "ffi":
        pops, pushes = FFI_EFFECT[i.a]
        if i.a == "STRCMP":
            # an operand that is not a string literal is the address of an array and is on the stack
            _, _, left, right = module.tables[i.b:i.b + 4]
            pops = (left < 0) + (right < 0)
        elif i.a == "XCALL":
            pops, pushes = ext_effect(module.tables, i)
        return pops, pushes
    if op == "vm":
        return VM_EFFECT[i.a]
    return 0, 0


def _frame_reserved(module: Module, i: Ins, proc_max: int) -> int:
    """Cells that a service reserves for the frame of a call that is being built (0 for any other instruction)."""
    if i.op != "ffi":
        return 0
    if i.a == "FNEW":
        return value_of(i.b)
    if i.a == "FNEWS":
        return value_of(module.tables[i.b + 1])
    if i.a == "FNEWP":
        return proc_max         # the routine is chosen at run time: the largest frame that a call can make
    return 0


def scan_routine(module: Module, fn: Function, entry_labels: Set[str], roots: Set[str],
                 sizes: Optional[Dict[str, int]] = None, proc_max: int = 0) -> RoutineScan:
    """Deepest stack of one routine and its transfers to other routines (`roots`: labels of non-local gotos).

    `sizes` maps the label of a routine to the cells of the frame that its caller reserves for it. A frame is reserved
    before the arguments are evaluated and the call consumes the one reserved last, so the cells held at a call are the
    cells reserved so far minus the frame of the callee."""
    code = fn.code
    sizes = sizes or {}
    idx = {i.a: n for n, i in enumerate(code) if i.op == "label"}
    out = RoutineScan(fn.name)
    best: Dict[int, Tuple[int, int]] = {}
    work: List[Tuple[int, int, int]] = [(0, 0, 0)] + [(idx[r], 0, 0) for r in sorted(roots) if r in idx]

    def leave(label: str, depth: int, is_call: bool, held: int) -> None:
        if label not in entry_labels:
            raise ValueError(f"{fn.name}: transfer to unknown label {label}")
        out.edges.append(Edge(label, depth, is_call, held))

    while work:
        pos, depth, held = work.pop()
        while pos < len(code):
            seen = best.get(pos)
            if seen is not None and seen[0] >= depth and seen[1] >= held:
                break
            best[pos] = (depth, held) if seen is None else (max(seen[0], depth), max(seen[1], held))
            i = code[pos]
            op = i.op
            if op in ("jmp", "jz"):
                if op == "jz":
                    depth -= 1
                if i.a in idx:
                    work.append((idx[i.a], depth, held))
                else:
                    leave(i.a, depth, False, held)
                if op == "jmp":
                    break
            elif op in ("ret", "retv", "halt"):
                break
            elif op == "call":
                callee = sizes.get(i.a, 0)
                held = max(held - callee, 0)
                leave(i.a, depth, True, held)
                depth -= int(i.b or 0)
            else:
                pops, pushes = _effect(module, i)
                depth += pushes - pops
                held += _frame_reserved(module, i, proc_max)
                out.peak_cells = max(out.peak_cells, held)
            if depth > _DEPTH_LIMIT or depth < 0:
                raise ValueError(f"{fn.name}: the stack depth is {depth} after '{i!r}'; the IR is not consistent")
            out.peak = max(out.peak, depth)
            pos += 1
    return out


def _components(nodes: List[int], succ: Dict[int, List[int]]) -> List[List[int]]:
    """Strongly connected components (iterative Tarjan); callees come before their callers."""
    index: Dict[int, int] = {}
    low: Dict[int, int] = {}
    on: Set[int] = set()
    stack: List[int] = []
    out: List[List[int]] = []
    counter = 0
    for root in nodes:
        if root in index:
            continue
        index[root] = low[root] = counter
        counter += 1
        stack.append(root)
        on.add(root)
        todo: List[Tuple[int, int]] = [(root, 0)]
        while todo:
            v, k = todo.pop()
            if k < len(succ[v]):
                todo.append((v, k + 1))
                w = succ[v][k]
                if w not in index:
                    index[w] = low[w] = counter
                    counter += 1
                    stack.append(w)
                    on.add(w)
                    todo.append((w, 0))
                elif w in on:
                    low[v] = min(low[v], index[w])
                continue
            if low[v] == index[v]:
                comp = []
                while True:
                    w = stack.pop()
                    on.discard(w)
                    comp.append(w)
                    if w == v:
                        break
                out.append(comp)
            if todo:
                parent = todo[-1][0]
                low[parent] = min(low[parent], low[v])
    return out


def analyze(module: Module) -> StackRequirement:
    """Stack requirements of `module` (unpacked IR, the main routine first)."""
    fns = module.functions
    entry_labels = {fn.label for fn in fns}
    by_label = {fn.label: n for n, fn in enumerate(fns)}
    roots = {i.b.label for fn in fns for i in fn.code if i.op == "ffi" and isinstance(i.b, LabelArg)}
    # cells of the frame of each routine; a call through a procedural parameter reserves the largest of them and runs
    # `dispatch`, which has no frame of its own
    own = [0 if fn.label == "dispatch" else value_of(fn.frame) for fn in fns]
    proc_max = max(own[1:], default=0)
    sizes = {fn.label: (proc_max if fn.label == "dispatch" else own[n]) for n, fn in enumerate(fns)}
    scans = [scan_routine(module, fn, entry_labels, roots, sizes, proc_max) for fn in fns]
    succ = {n: sorted({by_label[e.target] for e in s.edges}) for n, s in enumerate(scans)}

    # only what the main routine can reach counts
    reach: Set[int] = set()
    todo = [0]
    while todo:
        n = todo.pop()
        if n not in reach:
            reach.add(n)
            todo.extend(succ[n])

    slots: Dict[int, int] = {}
    frames: Dict[int, int] = {}
    cells: Dict[int, int] = {}
    # a file object is held while the routine that declares the file variable is active, and its entry is taken again
    # after the routine returns
    finit = [sum(1 for i in fn.code if i.op == "ffi" and i.a == "FINIT") for fn in fns]
    files: Dict[int, int] = {}
    groups: List[RecursiveGroup] = []
    for comp in _components(sorted(reach), succ):
        members = set(comp)
        cyclic = len(comp) > 1 or comp[0] in succ[comp[0]]
        fixed_s = fixed_f = fixed_c = fixed_x = 0
        level_s = level_f = level_c = level_x = 0
        for m in comp:
            fixed_x = max(fixed_x, finit[m])
            fixed_s = max(fixed_s, scans[m].peak)
            fixed_c = max(fixed_c, own[m] + scans[m].peak_cells)
            for e in scans[m].edges:
                g = by_label[e.target]
                if g in members:
                    if e.is_call:
                        level_s = max(level_s, e.depth)
                        level_c = max(level_c, e.held + sizes[e.target])
                        level_x = max(level_x, finit[g])
                        level_f = 1
                else:
                    fixed_s = max(fixed_s, e.depth + slots[g])
                    fixed_f = max(fixed_f, int(e.is_call) + frames[g])
                    fixed_c = max(fixed_c, own[m] + e.held + cells[g])
                    fixed_x = max(fixed_x, finit[m] + files[g])
        for m in comp:
            slots[m], frames[m], cells[m], files[m] = fixed_s, fixed_f, fixed_c, fixed_x
        if cyclic and level_f:
            groups.append(RecursiveGroup(sorted(scans[m].name for m in comp), level_s, level_f, level_c, level_x))
    local_files = {fns[n].name: finit[n] for n in sorted(reach) if n and finit[n]}
    return StackRequirement(slots[0], frames[0], groups, cells[0], FILE_RESERVED + files[0], local_files)


def requirement_or_none(module: Module) -> Optional[StackRequirement]:
    """`analyze`, or None when the IR is not consistent enough to be scanned (the verifier says why)."""
    try:
        return analyze(module)
    except (ValueError, KeyError, IndexError):
        return None
