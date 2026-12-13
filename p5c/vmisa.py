"""Instruction set of the stack VM and the binary interface of the Pascal runtime.

Every opcode is one byte. The two top bits are modifiers (0x40 = indirect operand);
the code generator never emits a modifier because the VM clears them after the first
execution of an instruction. Operands follow the opcode in little-endian order.

The identifiers of the runtime services (`FFI`), of the run-time errors (`TRAP`) and of the groups of services
(`GROUP_ID`, `GROUP_SERVICES`, `GROUP_REQUIRES`) are read from `ffi_pascal/ffi_abi.h`, so the compiler and the runtime
cannot drift apart.

The services of the predefined routines that are not part of the core of the language belong to groups. The compiler
records in the image the set of groups that the code of the program uses (`group_mask`), and the runtime binds only
those.
"""
import os
import re
import struct
from dataclasses import dataclass
from typing import Dict, Iterable, List, Tuple

_SIZES = {"u8": 1, "u16": 2, "u32": 4, "i32": 4, "f32": 4}


@dataclass(frozen=True)
class Op:
    """One VM instruction: mnemonic, opcode and operand kinds."""
    name: str
    code: int
    operands: Tuple[str, ...] = ()

    def size(self) -> int:
        return 1 + sum(_SIZES[k] for k in self.operands)


_TABLE = [
    Op("PUSH_NULL", 0x00), Op("PUSH_NULL_N", 0x01, ("u8",)), Op("PUSH_TRUE", 0x02), Op("PUSH_FALSE", 0x03),
    Op("PUSH_INT", 0x04, ("i32",)), Op("PUSH_UINT", 0x05, ("u32",)), Op("PUSH_0", 0x06), Op("PUSH_1", 0x07),
    Op("PUSH_CHAR", 0x08, ("u8",)), Op("PUSH_FLOAT", 0x09, ("f32",)),
    Op("ADD", 0x1A), Op("SUB", 0x1B), Op("MUL", 0x1C), Op("DIV", 0x1D), Op("MOD", 0x1E), Op("OR", 0x1F),
    Op("AND", 0x20), Op("LT", 0x21), Op("LTE", 0x22), Op("GT", 0x23), Op("GTE", 0x24), Op("EQU", 0x27),
    Op("NOT", 0x28), Op("GOTO", 0x2B, ("u32",)), Op("GOTOZ", 0x2C, ("u32",)),
    Op("CALL", 0x2D, ("u8", "u32")), Op("RETURN", 0x2E), Op("RETURN_VALUE", 0x2F),
    Op("CALL_FOREIGN", 0x30, ("u8", "u32", "u32")), Op("GET_LOCAL_FF", 0x33, ("u8",)), Op("GET_RETVAL", 0x36), Op("TO_TYPE", 0x37, ("u8",)),
    Op("DROP", 0x38), Op("SWAP", 0x39), Op("HALT", 0x3A, ("u8",)),
]
OPS: Dict[str, Op] = {op.name: op for op in _TABLE}


def _read_abi() -> Tuple[Dict[str, int], Dict[str, int]]:
    text = _abi_text()
    ffi, trap = {}, {}
    for m in re.finditer(r"^\s*(FFI|TRAP)_([A-Z0-9_]+)\s*=\s*(\d+)\s*,?", text, re.M):
        (ffi if m.group(1) == "FFI" else trap)[m.group(2)] = int(m.group(3))
    return ffi, trap


def _abi_text() -> str:
    here = os.path.dirname(os.path.abspath(__file__))
    path = os.path.join(here, "..", "ffi_pascal", "ffi_abi.h")
    with open(path, encoding="utf-8") as fh:
        return fh.read()


def _read_groups(ffi: Dict[str, int]) -> Tuple[Dict[str, int], Dict[str, List[str]], Dict[str, List[str]]]:
    """Groups of services: identifier (the bit of the group mask), services and required groups of each group."""
    text = _abi_text()
    ids = {m.group(1).lower(): int(m.group(2))
           for m in re.finditer(r"^\s*PAS_GRP_([A-Z0-9]+)\s*=\s*(\d+)\s*,?", text, re.M)}
    services: Dict[str, List[str]] = {}
    for m in re.finditer(r"^#define\s+PAS_GRP_([A-Z0-9]+)_SERVICES\s+((?:[^\n]*\\\n)*[^\n]*)", text, re.M):
        services[m.group(1).lower()] = re.findall(r"FFI_([A-Z0-9_]+)", m.group(2))
    requires: Dict[str, List[str]] = {}
    for m in re.finditer(r"^#define\s+PAS_GRP_([A-Z0-9]+)_REQUIRES\s+([^\n]*)", text, re.M):
        requires[m.group(1).lower()] = [g.lower() for g in re.findall(r"PAS_GRP_([A-Z0-9]+)", m.group(2))]
    owner: Dict[str, str] = {}
    for group, names in services.items():
        for name in names:
            assert name in ffi, f"group {group} lists the unknown service {name}"
            assert name not in owner, f"service {name} is in the groups {owner[name]} and {group}"
            owner[name] = group
    assert set(ids) == set(services) == set(requires), "every group needs an identifier, services and requirements"
    return ids, services, requires


FFI, TRAP = _read_abi()
assert max(FFI.values()) < 256, "the number of a service is the first byte of a step of a batch"
GROUP_ID, GROUP_SERVICES, GROUP_REQUIRES = _read_groups(FFI)
# the group that each service belongs to; the services of the core are not in this table
GROUP_OF: Dict[str, str] = {name: group for group, names in GROUP_SERVICES.items() for name in names}


INT_MIN32 = -(1 << 31)


def varint(n: int) -> bytes:
    """`n` (0 <= n < 2**32) in base 128, least significant group first; the high bit of a byte says that another follows."""
    out = bytearray()
    while n >= 0x80:
        out.append((n & 0x7F) | 0x80)
        n >>= 7
    out.append(n)
    return bytes(out)


def read_varint(data, pos: int) -> Tuple[int, int]:
    """(value, position after it) of the `varint` at `pos`."""
    value = shift = 0
    while True:
        byte = data[pos]
        pos += 1
        value |= (byte & 0x7F) << shift
        if byte < 0x80:
            return value, pos
        shift += 7


def argument_code(arg: int) -> int:
    """Number that stands for the 32-bit argument of a step in the stream of the batches.

    Small values of either sign are small numbers (zigzag: 0, -1, 1, -2, ... are 1, 2, 3, 4, ...), and 0 stands for
    INT_MIN, the default field width of `write` and the most common constant that needs 32 bits."""
    arg &= 0xFFFFFFFF
    signed = arg - (1 << 32) if arg >= (1 << 31) else arg
    if signed == INT_MIN32:
        return 0
    return (((signed << 1) ^ (signed >> 31)) & 0xFFFFFFFF) + 1


def argument_of(code: int) -> int:
    """The unsigned 32-bit argument that `code` (see `argument_code`) stands for."""
    if code == 0:
        return 0x80000000
    zigzag = code - 1
    return ((zigzag >> 1) ^ -(zigzag & 1)) & 0xFFFFFFFF


def encode_batch(steps: Iterable[Tuple[int, int]]) -> bytes:
    """Bytes of a packed basic block in the stream of the batches (the layout that `FFI_BATCH` reads, see `ffi_abi.h`).

    The number of steps comes first, in base 128. A step is the number of its service (one byte) and its argument as
    `argument_code`, in base 128: one or two bytes for almost every step (a variable, a small constant, the index of a
    table), up to five for a 32-bit constant."""
    steps = list(steps)
    out = bytearray(varint(len(steps)))
    for service, arg in steps:
        out.append(service)
        out += varint(argument_code(arg))
    return bytes(out)


def decode_batch(stream, offset: int) -> List[Tuple[int, int]]:
    """The `(service number, argument)` steps of the batch that starts at byte `offset` of the stream (the inverse of
    `encode_batch`). The argument is the unsigned 32-bit value that the service receives."""
    count, pos = read_varint(stream, offset)
    steps = []
    for _ in range(count):
        service = stream[pos]
        code, pos = read_varint(stream, pos + 1)
        steps.append((service, argument_of(code)))
    return steps


def group_mask(services: Iterable[str]) -> int:
    """Set of the groups that the given services need, as the bits of the image header: the groups that own them and,
    transitively, the groups that those use."""
    wanted = {GROUP_OF[name] for name in services if name in GROUP_OF}
    pending = list(wanted)
    while pending:
        for needed in GROUP_REQUIRES[pending.pop()]:
            if needed not in wanted:
                wanted.add(needed)
                pending.append(needed)
    return sum(1 << GROUP_ID[g] for g in wanted)


def group_names(mask: int) -> List[str]:
    """Names of the groups in a group mask, in the order of their identifiers."""
    return [g for g, i in sorted(GROUP_ID.items(), key=lambda kv: kv[1]) if mask & (1 << i)]


def encode(op: str, *operands) -> bytes:
    """Encode one instruction."""
    d = OPS[op]
    out = bytearray([d.code])
    for kind, v in zip(d.operands, operands):
        if kind == "u8":
            out += struct.pack("<B", v)
        elif kind == "u16":
            out += struct.pack("<H", v)
        elif kind == "u32":
            out += struct.pack("<I", v & 0xFFFFFFFF)
        elif kind == "i32":
            out += struct.pack("<i", v)
        else:
            out += struct.pack("<f", v)
    return bytes(out)
