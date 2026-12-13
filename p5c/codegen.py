"""Code generation: IR to VM bytecode, program image and debug map."""
import struct
from typing import Dict, List, Optional, Tuple

from .ir import Batch, Function, Ins, LabelArg, LabelRef, Module, value_of
from .vmisa import FFI, OPS, decode_batch, encode, encode_batch, group_mask, varint

SERVICE_NAME = {number: name for name, number in FFI.items()}

# code addresses share a 32-bit service argument with the number of locals of a call (FFI_CALLS)
MAX_CODE = 1 << 24
MAGIC = b"P5VM"
VERSION = 5
HEADER_BYTES = 36           # magic and the eight 32-bit words that follow it


def _resolve(entry, img: "CodeImage") -> int:
    """Value of a table entry: a number, a deferred number or the address of a label."""
    return img.labels[entry.label] + entry.high if isinstance(entry, LabelRef) else value_of(entry)


class CodeImage:
    """The result of code generation."""

    def __init__(self) -> None:
        self.module_tables: List[int] = []
        self.code = bytearray()
        self.line_map: List[Tuple[int, int, int]] = []     # (pc, step of a batch, source line)
        self.labels: Dict[str, int] = {}
        self.listing: List[str] = []
        self.items: List[Tuple[int, Ins]] = []             # (address, instruction) of every encoded instruction
        self.groups = 0                                    # set of the groups of services that the code uses


def _size(ins: Ins) -> int:
    op = ins.op
    if op == "iconst":
        return OPS["PUSH_INT"].size()
    if op in ("ffi", "call", "ret", "retv", "local"):
        return OPS["CALL_FOREIGN"].size()    # routine calls are runtime services (CALLS, RETS, RETSV, LOCAL)
    if op == "vm":
        return 1
    if op in ("jmp",):
        return OPS["GOTO"].size()
    if op == "jz":
        return OPS["GOTOZ"].size()
    if op == "retval":
        return 1
    if op == "halt":
        return OPS["HALT"].size()
    if op == "label":
        return 0
    raise ValueError(f"unknown IR op {op}")


def _batch_listing(module: Module, offset: int) -> List[str]:
    """Lines that show the steps of a batch in the listing."""
    return [f"{'':6}    . {SERVICE_NAME[service]} {arg - (1 << 32) if arg >= (1 << 31) else arg}"
            for service, arg in decode_batch(module.batch_stream, offset)]


def _services_used(flat: List[Ins]) -> List[str]:
    """Names of the services that the code calls, those inside a packed batch included."""
    used = set()
    for ins in flat:
        if ins.op != "ffi":
            continue
        if isinstance(ins.b, Batch):
            used.add(ins.a)
            used.update(SERVICE_NAME[service] for service, _ in ins.b.steps)
        else:
            used.add(ins.a)
    return sorted(used)


def _write_batches(module: Module, flat: List[Ins], labels: Dict[str, int]) -> None:
    """Write every batch into the stream of the image (the code addresses are known) and remember its offset."""
    for ins in flat:
        if ins.op == "ffi" and isinstance(ins.b, Batch):
            steps = [(service, labels[arg.label] + arg.high if isinstance(arg, LabelRef) else value_of(arg))
                     for service, arg in ins.b.steps]
            ins.b.offset = module.batch(encode_batch(steps))


def generate(module: Module, functions: Optional[List[Function]] = None) -> CodeImage:
    """Lay out the functions one after another and encode them.

    `functions` replaces the functions of the module when the code has been packed (see pack.py)."""
    flat: List[Ins] = [i for fn in (functions if functions is not None else module.functions) for i in fn.code]
    img = CodeImage()
    img.groups = group_mask(_services_used(flat))
    pc = 0
    for ins in flat:
        if ins.op == "label":
            img.labels[ins.a] = pc
        pc += _size(ins)
    if pc > MAX_CODE:
        raise ValueError(f"the program code has {pc} bytes; a call can address at most {MAX_CODE} bytes of code")
    _write_batches(module, flat, img.labels)
    last_line = None
    for ins in flat:
        if ins.op == "label":
            continue
        here = len(img.code)
        if ins.line and ins.line != last_line:
            img.line_map.append((here, 0, ins.line))
            last_line = ins.line
        if ins.steps is not None:
            # a batch may span source lines: record the line of every step that starts a new one
            for k, line in enumerate(ins.steps[1:], 1):
                if line and line != last_line:
                    img.line_map.append((here, k, line))
                    last_line = line
        op = ins.op
        if op == "iconst":
            img.code += encode("PUSH_INT", ins.a)
        elif op == "ffi":
            arg = ins.b.offset if isinstance(ins.b, Batch) else ins.b
            if isinstance(arg, LabelArg):
                arg = (arg.depth << 24) | img.labels[arg.label]
            img.code += encode("CALL_FOREIGN", FFI[ins.a], value_of(arg) & 0xFFFFFFFF, 0)
        elif op == "vm":
            img.code += encode(ins.a)
        elif op == "jmp":
            img.code += encode("GOTO", img.labels[ins.a])
        elif op == "jz":
            img.code += encode("GOTOZ", img.labels[ins.a])
        elif op == "call":
            img.code += encode("CALL_FOREIGN", FFI["CALLS"], (int(ins.b or 0) << 24) | img.labels[ins.a], 0)
        elif op == "local":
            img.code += encode("CALL_FOREIGN", FFI["LOCAL"], ins.a, 0)
        elif op == "ret":
            img.code += encode("CALL_FOREIGN", FFI["RETS"], 0, 0)
        elif op == "retv":
            img.code += encode("CALL_FOREIGN", FFI["RETSV"], 0, 0)
        elif op == "retval":
            img.code += encode("GET_RETVAL")
        elif op == "halt":
            img.code += encode("HALT", 0)
        img.items.append((here, ins))
        img.listing.append(f"{here:6d}  {ins!r}" + (f"    ; line {ins.line}" if ins.line else ""))
        if op == "ffi" and ins.a == "BATCH":
            img.listing.extend(_batch_listing(module, ins.b.offset))
    img.module_tables = [_resolve(t, img) for t in module.tables]
    return img


def image_bytes(module: Module, img: CodeImage) -> bytes:
    """Serialize the program: header (with the width of a real and the set of groups of services that the code uses),
    code, stream of the batches, constant tables and strings (see docs/runtime-abi.md, "Image format")."""
    out = bytearray(MAGIC)
    out += struct.pack("<IIIIIIII", VERSION, len(img.code), len(module.tables), len(module.strings),
                       value_of(module.main_frame), module.real_bits, img.groups, len(module.batch_stream))
    out += img.code
    out += module.batch_stream
    for t in img.module_tables:
        out += struct.pack("<I", t & 0xFFFFFFFF)
    for s in module.strings:
        out += varint(len(s)) + s
    return bytes(out)


def map_text(img: CodeImage, source: str = "") -> str:
    """Debug map: an optional `# source <path>` line, then one `pc line` pair per line of code. A step of a batch that
    starts a new source line is written `pc:step line`."""
    head = f"# source {source}\n" if source else ""
    return head + "".join(f"{pc} {line}\n" if step == 0 else f"{pc}:{step} {line}\n" for pc, step, line in img.line_map)
