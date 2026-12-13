"""Assembly output: the code of the program as VM mnemonics, in the syntax of the assembler of `stack_vm/`.

The text is written from the same instructions that `codegen.py` encoded, so every line is one instruction of the
image, in the same order and at the same address. It uses the directives `.equ` and `.label`, the mnemonics of the VM
and numeric operands, and keeps everything else (addresses, source lines, the steps of a packed batch) in `;`
comments, so the assembler of the VM accepts the file and produces the code of the image.

A Pascal operation that the VM cannot express is a service of the runtime. It is called with the VM instruction
`CALL_FOREIGN service argument 0`; the services are named by `.equ FFI_<NAME> <number>` (the numbers of
`ffi_pascal/ffi_abi.h`). The services of a packed basic block are one `CALL_FOREIGN FFI_BATCH offset 0`; the steps of
the batch are listed under it in comments, because they are bytes of the stream of the batches of the image and not
instructions.
"""
import re
from typing import Any, Dict, List, Optional, Tuple

from .ir import Batch, Function, Ins, LabelArg, LabelRef, Module, value_of
from .vmisa import FFI

SERVICE_NAME = {number: name for name, number in FFI.items()}
COMMENT_COLUMN = 44
# services whose argument is an index of the constant tables that names a host function: (module, symbol, ...)
EXTERNAL_SERVICES = ("XIMPORT", "XCALL")
# IR instructions that the code generator encodes as a call of a service
IMPLICIT_SERVICE = {"call": "CALLS", "local": "LOCAL", "ret": "RETS", "retv": "RETSV"}


def _label_names(labels: Dict[str, int]) -> Dict[str, str]:
    """Name of every label of the code in the syntax of the assembler: letters, digits and `_`, not starting with a
    digit. Two labels that become the same name get a number."""
    names: Dict[str, str] = {}
    used = set()
    for label in labels:
        name = re.sub(r"[^A-Za-z0-9_]", "_", label)
        if not re.match(r"[A-Za-z_]", name):
            name = "L_" + name
        if name.startswith("_"):
            name = "L" + name
        unique, k = name, 1
        while unique in used:
            k += 1
            unique = f"{name}_{k}"
        used.add(unique)
        names[label] = unique
    return names


def _string_text(module: Module, index: int) -> str:
    return module.strings[index].decode("latin-1")


def _external(module: Module, table: int) -> str:
    """`module.symbol` of the host function that an entry of the constant tables names."""
    return f"{_string_text(module, value_of(module.tables[table]))}.{_string_text(module, value_of(module.tables[table + 1]))}"


class _Writer:
    """Writes the instructions of one image."""

    def __init__(self, module: Module, img: Any, functions: List[Function], source: str, source_lines: List[str]):
        self.module = module
        self.img = img
        self.functions = functions
        self.source = source
        self.source_lines = source_lines
        self.names = _label_names(img.labels)
        self.step_line = {(pc, step): line for pc, step, line in img.line_map}
        self.entry_of: Dict[int, List[Function]] = {}
        for fn in functions:
            if fn.label in img.labels:
                self.entry_of.setdefault(img.labels[fn.label], []).append(fn)
        self.label_at: Dict[int, List[str]] = {}
        for label, pc in img.labels.items():
            self.label_at.setdefault(pc, []).append(label)
        self.out: List[str] = []

    # ---- operands -------------------------------------------------------------------------------------------------

    def address(self, label: str, high: int = 0) -> str:
        """Operand that is the address of a label. `high` is what a service keeps above the 24 bits of the address (the
        locals of a call, the depth of a jump): the assembler of the VM adds a number to a label only in the last
        operand of a line, and the argument of a service is not, so such an operand is written as a number."""
        return str(self.img.labels[label] | high) if high else self.names[label]

    def service_operand(self, ins: Ins) -> Tuple[str, str]:
        """(operand, comment) of the argument of a `CALL_FOREIGN` that the instruction `ins` makes."""
        arg = ins.b.offset if isinstance(ins.b, Batch) else ins.b
        if isinstance(arg, LabelArg):
            return self.address(arg.label, arg.depth << 24), f"{self.names[arg.label]}, depth {arg.depth}"
        number = value_of(arg)
        note = ""
        if ins.a in EXTERNAL_SERVICES:
            note = _external(self.module, number)
        elif number < 0:
            note = str(number)
        return str(number & 0xFFFFFFFF), note

    def instruction(self, ins: Ins) -> Tuple[str, str]:
        """(text, comment) of one IR instruction in assembly."""
        op = ins.op
        if op == "iconst":
            return f"PUSH_INT {ins.a}", ""
        if op == "vm":
            return str(ins.a), ""
        if op == "jmp":
            return f"GOTO {self.address(ins.a)}", ""
        if op == "jz":
            return f"GOTOZ {self.address(ins.a)}", ""
        if op == "retval":
            return "GET_RETVAL", ""
        if op == "halt":
            return "HALT 0", ""
        if op == "call":
            depth = int(ins.b or 0)
            note = f"{self.names[ins.a]}, {depth} locals" if depth else ""
            return f"CALL_FOREIGN FFI_CALLS {self.address(ins.a, depth << 24)} 0", note
        if op == "local":
            return f"CALL_FOREIGN FFI_LOCAL {ins.a} 0", ""
        if op == "ret":
            return "CALL_FOREIGN FFI_RETS 0 0", ""
        if op == "retv":
            return "CALL_FOREIGN FFI_RETSV 0 0", ""
        if op == "ffi":
            operand, note = self.service_operand(ins)
            if ins.a == "BATCH":
                note = f"{len(ins.b.steps)} steps"
            return f"CALL_FOREIGN FFI_{ins.a} {operand} 0", note
        raise ValueError(f"unknown IR op {op}")

    # ---- the batches ----------------------------------------------------------------------------------------------

    def step_text(self, service: int, arg: Any) -> str:
        name = SERVICE_NAME[service]
        if isinstance(arg, LabelRef):
            high = f" depth {arg.high >> 24}" if arg.high else ""
            return f"{name} -> {self.names[arg.label]}{high}"
        number = value_of(arg)
        if name in EXTERNAL_SERVICES:
            return f"{name} {number}  {_external(self.module, number)}"
        return f"{name} {number}"

    def batch(self, pc: int, batch: Batch) -> None:
        for k, (service, arg) in enumerate(batch.steps):
            line = self.step_line.get((pc, k)) if k else None
            marker = f"   (line {line})" if line else ""
            self.out.append(f"{'':4};{k + 1:5}  {self.step_text(service, arg)}{marker}")

    # ---- the file -------------------------------------------------------------------------------------------------

    def header(self) -> None:
        img, module = self.img, self.module
        used = {ins.a if ins.op == "ffi" else IMPLICIT_SERVICE[ins.op]
                for _, ins in img.items if ins.op == "ffi" or ins.op in IMPLICIT_SERVICE}
        self.out += [
            f"; Assembly of {self.source}",
            f"; Generated by p5c from the code of the image: {len(img.code)} bytes, {len(img.items)} instructions, "
            f"{module.real_bits}-bit reals, main frame of {value_of(module.main_frame)} cells.",
            "; One line is one instruction of the stack VM (stack_vm/vm), at the address that the comment shows.",
            "; CALL_FOREIGN service argument 0 calls a service of the Pascal runtime (ffi_pascal/ffi_abi.h); the",
            "; services are the constants FFI_<name>. FFI_BATCH runs the steps that are listed under it in comments.",
            "",
        ]
        self.out += [f".equ FFI_{name} {FFI[name]}" for name in sorted(used, key=lambda n: FFI[n])]
        self.out.append("")

    def routine_header(self, pc: int) -> None:
        for fn in self.entry_of.get(pc, []):
            self.out += ["", f"; ---- {fn.name}"]

    def code(self) -> None:
        img = self.img
        end = len(img.code)
        previous_line: Optional[int] = None
        for pc, ins in img.items:
            self.routine_header(pc)
            for label in self.label_at.get(pc, []):
                self.out.append(f".label {self.names[label]}")
            line = self.step_line.get((pc, 0))
            if line and line != previous_line:
                text = self.source_lines[line - 1].strip() if 0 < line <= len(self.source_lines) else ""
                self.out.append(f"    ; line {line}: {text}" if text else f"    ; line {line}")
                previous_line = line
            text, note = self.instruction(ins)
            comment = f"; {pc:5d}" + (f"  {note}" if note else "")
            self.out.append(f"    {text}".ljust(COMMENT_COLUMN) + comment)
            if ins.op == "ffi" and ins.a == "BATCH":
                self.batch(pc, ins.b)
        for label in self.label_at.get(end, []):
            self.out.append(f"; label {self.names[label]} is at the end of the code ({end})")

    def strings(self) -> None:
        if not self.module.strings:
            return
        self.out += ["", f"; ---- strings of the image ({len(self.module.strings)}), read by the runtime by index"]
        for k, s in enumerate(self.module.strings):
            self.out.append(f"; {k:5d}  {s.decode('latin-1')!r}")


def render_asm(module: Module, img: Any, functions: Optional[List[Function]], source: str, source_text: str) -> str:
    """Assembly text of the code image `img` of `module`.

    `functions` are the routines in the order of the code (the packed ones when the code was packed); `source` is the
    name of the Pascal file and `source_text` its text, whose lines are quoted above the code they produced."""
    writer = _Writer(module, img, list(functions if functions is not None else module.functions), source,
                     source_text.split("\n"))
    writer.header()
    writer.code()
    writer.strings()
    return "\n".join(writer.out) + "\n"
