"""Instruction packing: the back-end step that turns a basic block into one VM instruction.

Every VM instruction costs far more than a runtime service: the VM decodes it, switches on it and calls out
to the runtime. A Pascal operation is a service (`LDV`, `ADDC`, `STV`, ...), so unpacked code spends nearly all
of its time in VM dispatch. The packer groups the consecutive services of a basic block, together with the
jump that ends it, into one `ffi BATCH` instruction: its `Batch` lists the services, the code generator writes
them as a table of the image and the runtime runs them in a loop (`FFI_BATCH` in ffi_abi.h). The VM then executes one instruction per basic block and keeps
only the control flow: calls, returns and the jumps that a batch does not end with.

What a batch contains
    * every service except `GOTOX` (it rebuilds the VM frames);
    * `iconst`, the comparisons and the logical operations of the VM, written as the services `PUSHK`, `ICMP`,
      `IAND`, `IOR`, `BNOT` and `LNOT`;
    * `retval` (service `RETVAL`) and `local` (service `LOCAL`);
    * a final `jmp` or `jz` (services `JMP` and `JZ`, whose argument is the address of the label), `call` (service
      `CALLS`), `ret` (service `RETS`) or `retv` (service `RETSV`).

Where a batch ends
    * at a label (a jump may enter there) or a `halt`;
    * after a jump, a call or a return (it is the last step of its batch).

A batch may span several source lines. The code generator records the line of every step in the debug map and the
runner asks the runtime which step of the batch raised a run-time error, so an error is reported at the line of the
step that raised it.

The packed code does exactly what the unpacked code does, in the same order, and stops at the first run-time error.
"""
from typing import Dict, List, Optional, Tuple

from .ir import Batch, Function, Ins, LabelArg, LabelRef, Module
from .vmisa import FFI

# services that never raise a run-time error (except a stack overflow, which any service that pushes can raise)
NEVER_TRAP = frozenset({
    "NOP", "STV", "AV", "SLINK", "STF", "FENTER", "FLEAVE", "STFENTER", "UNDEFV", "B2I", "I2B", "ODD", "TOREAL", "UTOREAL", "UCMP",
    "NEGR", "ABSR", "SQRR", "RADD", "RSUB", "RMUL", "RCONST", "RELR", "INSETC", "SETEMPTY", "SETUNION", "SETINTER",
    "SETDIFF", "SETIN", "SETEQ", "SETNE", "SETLE", "SETGE", "STDFILE", "LCONST", "PUSHK", "ICMP", "IAND", "IOR", "BNOT", "LNOT",
    "JZ", "JMP", "RETVAL", "RETS", "RETSV", "LOCAL",
})
# steps that transfer control: the batch ends with them
ENDS_BATCH = frozenset({"JZ", "JMP", "CALLS", "RETS", "RETSV"})
# services that stay VM instructions of their own
UNPACKABLE = frozenset({"GOTOX", "BATCH"})
# relation number of each VM comparison (see FFI_ICMP)
RELATION = {"LT": 0, "LTE": 1, "GT": 2, "GTE": 3, "EQU": 4}
NOT_EQUAL = 5
# VM logical instructions and the services that replace them
LOGIC = {"NOT": "BNOT", "AND": "IAND", "OR": "IOR"}


class PackStats:
    """What the packer did, for the build report."""

    def __init__(self) -> None:
        self.batches = 0
        self.packed_steps = 0
        self.instructions_before = 0
        self.instructions_after = 0

    def as_dict(self) -> Dict[str, int]:
        return dict(self.__dict__)


class _Step:
    """One step of a batch and the IR instructions it stands for."""
    __slots__ = ("service", "arg", "source", "line")

    def __init__(self, service: str, arg, source: List[Ins]):
        self.service = service
        self.arg = arg
        self.source = source
        self.line = source[0].line


def _step_at(code: List[Ins], i: int) -> Optional[_Step]:
    """The step that starts at `code[i]`, or None when that instruction cannot be packed."""
    ins = code[i]
    op = ins.op
    if op == "iconst":
        if (ins.a == 1 and i + 2 < len(code) and code[i + 1].op == "vm" and code[i + 1].a == "SWAP"
                and code[i + 2].op == "vm" and code[i + 2].a == "SUB"):
            return _Step("LNOT", 0, code[i:i + 3])       # `not` of a boolean held as 0/1: 1 - x
        return _Step("PUSHK", ins.a, [ins])
    if op == "ffi":
        if ins.a in UNPACKABLE or isinstance(ins.b, LabelArg):
            return None
        return _Step(ins.a, ins.b, [ins])
    if op == "vm":
        if ins.a == "EQU" and i + 1 < len(code) and code[i + 1].op == "vm" and code[i + 1].a == "NOT":
            return _Step("ICMP", NOT_EQUAL, code[i:i + 2])
        if ins.a in RELATION:
            return _Step("ICMP", RELATION[ins.a], [ins])
        if ins.a in LOGIC:
            return _Step(LOGIC[ins.a], 0, [ins])
        return None
    if op == "retval":
        return _Step("RETVAL", 0, [ins])
    if op == "call":
        return _Step("CALLS", LabelRef(ins.a, int(ins.b or 0) << 24), [ins])
    if op == "ret":
        return _Step("RETS", 0, [ins])
    if op == "retv":
        return _Step("RETSV", 0, [ins])
    if op == "local":
        return _Step("LOCAL", ins.a, [ins])
    if op in ("jmp", "jz"):
        return _Step("JMP" if op == "jmp" else "JZ", LabelRef(ins.a), [ins])
    return None


def _step_lines(steps: List[_Step]) -> List[int]:
    """Source line that a run-time error of each step is reported at.

    A step that can raise an error has its own line. A step that cannot (it can only overflow the VM stack) takes the
    line of the last step before it that can, or of the first one after it when no step before it can."""
    traps = [s.service not in NEVER_TRAP for s in steps]
    lines: List[int] = []
    last = next((s.line for s, t in zip(steps, traps) if t), None)
    for s, t in zip(steps, traps):
        if t:
            last = s.line
        lines.append(last if last is not None else s.line)
    return lines


def _emit(steps: List[_Step], module: Module, out: List[Ins], stats: PackStats) -> None:
    """Append the instructions for a finished run of steps."""
    if not steps:
        return
    if len(steps) == 1:
        out.extend(steps[0].source)
        return
    lines = _step_lines(steps)
    batch = Ins("ffi", "BATCH", Batch([(FFI[s.service], s.arg) for s in steps]), lines[0])
    batch.steps = lines
    out.append(batch)
    stats.batches += 1
    stats.packed_steps += len(steps)


def pack_function(fn: Function, module: Module, stats: PackStats) -> Function:
    """Return `fn` with its basic blocks packed."""
    code = fn.code
    out: List[Ins] = []
    run: List[_Step] = []
    i = 0
    while i < len(code):
        step = _step_at(code, i)
        if step is None:
            _emit(run, module, out, stats)
            run = []
            out.append(code[i])
            i += 1
            continue
        i += len(step.source)
        if step.service == "JZ" and run and run[-1].service == "I2B":
            # a jump on an INT tests it against 0, so the conversion to BOOL is not needed
            step.source = run.pop().source + step.source
        run.append(step)
        if step.service in ENDS_BATCH:
            _emit(run, module, out, stats)
            run = []
    _emit(run, module, out, stats)
    packed = Function(fn.name, fn.label)
    packed.code = out
    return packed


def pack_module(module: Module) -> Tuple[List[Function], PackStats]:
    """Pack every function; the module itself keeps its unpacked code. Returns the packed functions."""
    stats = PackStats()
    stats.instructions_before = sum(len(f.code) for f in module.functions)
    packed = [pack_function(f, module, stats) for f in module.functions]
    stats.instructions_after = sum(len(f.code) for f in packed)
    return packed, stats
