"""Intermediate representation: a linear stack code.

The IR is what the optimizer works on and what the code generator turns into VM
bytecode. An instruction is `Ins(op, a, b, line)`:

    iconst n          push the integer n
    ffi NAME arg      call the runtime service NAME (see ffi_abi.h) with argument arg; ffi BATCH runs a list of
                      services (its argument is a `Batch`, see pack.py)
    vm NAME           execute a VM instruction without operands (ADD, LT, DROP, ...)
    label L           define label L
    jmp L             jump to L
    jz L              pop a BOOL, jump to L when it is false
    call L [n]        call the routine at label L; the n values on top of the stack are its locals
    local n           push the local number n of the running VM frame
    ret               return from a procedure
    retv              return from a function (the value is on the stack)
    halt              stop the program

`line` is the source line the instruction belongs to; it feeds the debug map that
turns run-time faults into messages with a line number. A packed `ffi BATCH` also carries `steps`, the source line of
each of its steps, because its steps may belong to different lines.
"""
from typing import Any, Dict, List, Tuple

from .vmisa import FFI


class Ins:
    """One IR instruction."""
    __slots__ = ("op", "a", "b", "line", "steps")

    def __init__(self, op: str, a: Any = None, b: Any = 0, line: int = 0):
        self.op = op
        self.a = a
        self.b = b
        self.line = line
        self.steps: Any = None      # `ffi BATCH` only: the source line of each step of the batch

    def __repr__(self) -> str:
        if self.op == "ffi":
            return f"ffi {self.a} {value_of(self.b)}"
        if self.op in ("label",):
            return f"{self.a}:"
        return f"{self.op} {self.a}" if self.a is not None else self.op


class LabelArg:
    """Operand of a service that names a code address: the address of `label` plus a static depth."""
    __slots__ = ("label", "depth")

    def __init__(self, label: str, depth: int):
        self.label = label
        self.depth = depth


class Batch:
    """The steps of a packed basic block, as `(service number, argument)` pairs.

    The argument of a step is a number, a `Deferred` value or a `LabelRef`. The code generator writes the steps into the
    stream of the batches of the image (`vmisa.encode_batch`) once every label has an address and stores the byte
    offset of the batch in `offset`."""
    __slots__ = ("steps", "offset")

    def __init__(self, steps: List[Tuple[int, Any]]):
        self.steps = steps
        self.offset = -1

    def __repr__(self) -> str:
        return f"<batch of {len(self.steps)} steps>"


class Deferred:
    """A value that is only known when the whole program has been generated (a frame size)."""
    __slots__ = ("value",)

    def __init__(self, value: int = 0):
        self.value = value


class LabelRef:
    """An entry of a constant table that holds the code address of `label` plus `high`; the code generator resolves
    it. `high` carries the bits above the address of a service argument (the locals of a call)."""
    __slots__ = ("label", "high")

    def __init__(self, label: str, high: int = 0):
        self.label = label
        self.high = high

    def __eq__(self, other: object) -> bool:
        return isinstance(other, LabelRef) and other.label == self.label and other.high == self.high

    def __hash__(self) -> int:
        return hash(("label", self.label, self.high))


def value_of(x: Any) -> int:
    """Resolve a possibly deferred operand."""
    return x.value if isinstance(x, Deferred) else x


# (values popped by the service, 1 if it pushes a value onto the stack)
FFI_EFFECT: Dict[str, Tuple[int, int]] = {
    "NOP": (0, 0), "LDV": (0, 1), "LDVU": (0, 1), "STV": (1, 0), "AV": (0, 1), "LDI": (1, 1), "STI": (2, 0),
    "ADDO": (1, 1), "IDX": (2, 1), "LDIU": (1, 1), "COPY": (2, 0), "SLINK": (0, 1), "FNEW": (1, 1),
    "STF": (1, 0), "FENTER": (1, 0), "FLEAVE": (0, 0), "FNEWP": (2, 1), "AXV": (1, 1), "LDXV": (1, 1), "FORNEXT": (0, 1), "UNDEFV": (0, 0), "ADDK": (1, 1), "SUBK": (1, 1), "MULK": (1, 1), "DIVK": (1, 1), "MODK": (1, 1),
    "INCV": (0, 0), "STRCMP": (0, 1), "GOTOX": (0, 0), "FILL": (1, 0), "STFC": (1, 0),
    "CHK": (1, 1), "TRAP": (0, 0), "VCHK": (0, 0), "TAGSET": (2, 0), "STFV": (1, 0), "WITHREF": (1, 1),
    "WITHEND": (0, 0), "VWCHK": (1, 0), "FBADDR": (1, 1),
    "ADDC": (2, 1), "SUBC": (2, 1), "MULC": (2, 1), "DIVC": (2, 1), "MODC": (2, 1), "NEGC": (1, 1),
    "ABSI": (1, 1), "SQRI": (1, 1), "TOREAL": (1, 1), "TRUNC": (1, 1), "ROUND": (1, 1), "ABSR": (1, 1),
    "SQRR": (1, 1), "SQRT": (1, 1), "SIN": (1, 1), "COS": (1, 1), "EXP": (1, 1), "LN": (1, 1),
    "ARCTAN": (1, 1), "CHR": (1, 1), "SUCC": (1, 1), "PRED": (1, 1), "RDIV": (2, 1), "ODD": (1, 1), "B2I": (1, 1), "I2B": (1, 1), "NEGR": (1, 1),
    "RELR": (2, 1), "RADD": (2, 1), "RSUB": (2, 1), "RMUL": (2, 1), "RCONST": (0, 1), "EXTFILE": (1, 0), "SETOPT": (0, 0), "WITHRESET": (0, 0), "INSETC": (1, 1), "FNEWS": (0, 1), "STFENTER": (2, 0),
    "SETEMPTY": (0, 1), "SETADD": (1, 0), "SETRANGE": (2, 0), "SETUNION": (2, 1), "SETINTER": (2, 1),
    "SETDIFF": (2, 1), "SETIN": (2, 1), "SETEQ": (2, 1), "SETNE": (2, 1), "SETLE": (2, 1), "SETGE": (2, 1),
    "SETLD": (1, 1), "SETST": (2, 0), "SETSTF": (1, 0), "SETCHK": (0, 0),
    "NEW": (0, 1), "DISPOSE": (1, 0), "NEWT": (0, 1), "DISPT": (1, 0),
    "FINIT": (1, 0), "RESET": (1, 0), "REWRITE": (1, 0), "GET": (1, 0), "PUT": (1, 0), "FBGET": (1, 1),
    "FBSET": (2, 0), "EOF": (1, 1), "EOLN": (1, 1), "PAGE": (1, 0), "WR_INT": (3, 0), "WR_REAL": (4, 0),
    "WR_CHAR": (3, 0), "WR_BOOL": (3, 0), "WR_STR": (2, 0), "WR_ARR": (3, 0), "WR_NL": (1, 0),
    "RD_INT": (1, 1), "RD_REAL": (1, 1), "RD_CHAR": (1, 1), "RD_LN": (1, 0), "FILEPUT": (2, 0),
    "FILEGET": (1, 1), "STDFILE": (0, 1), "FBREF": (1, 0), "PACK": (3, 0), "UNPACK": (3, 0),
    # services that only appear inside packed code (see pack.py)
    "PUSHK": (0, 1), "ICMP": (2, 1), "IAND": (2, 1), "IOR": (2, 1), "BNOT": (1, 1), "LNOT": (1, 1),
    "JZ": (1, 0), "JMP": (0, 0), "RETVAL": (0, 1),
    # routine calls (see codegen.py): the effect of CALLS and RETS on the VM stack depends on the locals of the routine
    "CALLS": (0, 0), "RETS": (0, 0), "RETSV": (1, 0), "LOCAL": (0, 1),
    # external routines: XCALL takes its real effect from its table entry (see `ext_effect`)
    "XCALL": (0, 0), "XIMPORT": (0, 0),
    # uint32
    "UADD": (2, 1), "USUB": (2, 1), "UMUL": (2, 1), "UDIV": (2, 1), "UMOD": (2, 1), "USQR": (1, 1), "UCMP": (2, 1),
    "UTOREAL": (1, 1), "WR_UINT": (3, 0), "RD_UINT": (1, 1),
    # int64_t and uint64_t (64-bit mode)
    "LCONST": (0, 1), "LADD": (2, 1), "LSUB": (2, 1), "LMUL": (2, 1), "LDIV": (2, 1), "LMOD": (2, 1), "LNEG": (1, 1),
    "LABS": (1, 1), "LSQR": (1, 1), "LCMP": (2, 1), "LODD": (1, 1), "LCONV": (1, 1), "LTOREAL": (1, 1),
    "WR_LONG": (3, 0), "RD_LONG": (1, 1),
}

# services whose result is a VM BOOL (usable directly by `jz`)
FFI_BOOL_RESULT = {"I2B", "RELR", "UCMP", "LCMP", "STRCMP", "FORNEXT", "SETIN", "INSETC", "SETEQ", "SETNE", "SETLE", "SETGE", "EOF", "EOLN",
                   "ICMP", "BNOT"}
# VM instructions that produce a BOOL
VM_BOOL_RESULT = {"LT", "LTE", "GT", "GTE", "EQU", "NOT"}
# VM instructions: (values popped, values pushed)
VM_EFFECT = {"ADD": (2, 1), "SUB": (2, 1), "MUL": (2, 1), "DIV": (2, 1), "MOD": (2, 1), "AND": (2, 1),
             "OR": (2, 1), "LT": (2, 1), "LTE": (2, 1), "GT": (2, 1), "GTE": (2, 1), "EQU": (2, 1),
             "NOT": (1, 1), "DROP": (1, 0), "SWAP": (2, 2)}

def ext_effect(tables, ins: Ins) -> Tuple[int, int]:
    """(values popped, values pushed) by an `XCALL`: its table entry is (module, symbol, arguments, results)."""
    return tables[ins.b + 2], tables[ins.b + 3]


assert all(k in FFI for k in FFI_EFFECT), [k for k in FFI_EFFECT if k not in FFI]


class Function:
    """Code of one routine."""

    def __init__(self, name: str, label: str):
        self.name = name
        self.label = label
        self.code: List[Ins] = []
        self.frame: Any = 0         # cells of the runtime frame of the routine (a `Deferred` until the IR is complete)


class Module:
    """A whole program: the main routine first, then every procedure and function."""

    def __init__(self, filename: str, real_bits: int = 32):
        self.filename = filename
        self.real_bits = real_bits          # width of a Pascal real: 32 (the FLOAT of the VM) or 64 (IEEE double)
        self.functions: List[Function] = []
        self.main_frame = Deferred(1)
        self.strings: List[bytes] = []
        self.tables: List[int] = []
        self.batch_stream = bytearray()     # the packed basic blocks, see `batch`
        self._batch_cache: Dict[bytes, int] = {}
        self._table_cache: Dict[tuple, int] = {}
        self._string_cache: Dict[bytes, int] = {}

    def string(self, s: str) -> int:
        b = s.encode("latin-1", "replace")
        if b not in self._string_cache:
            self._string_cache[b] = len(self.strings)
            self.strings.append(b)
        return self._string_cache[b]

    def table(self, *values: int) -> int:
        """Entry in the constant tables read by the runtime; returns its index."""
        key = tuple(values)
        if key not in self._table_cache:
            self._table_cache[key] = len(self.tables)
            self.tables.extend(values)
        return self._table_cache[key]

    def batch(self, encoded: bytes) -> int:
        """Place the encoded steps of a packed basic block (`vmisa.encode_batch`) in the stream of the batches of the
        image and return their byte offset; a block that is already there is shared."""
        if encoded not in self._batch_cache:
            self._batch_cache[encoded] = len(self.batch_stream)
            self.batch_stream += encoded
        return self._batch_cache[encoded]

    def dump(self) -> str:
        lines: List[str] = []
        for fn in self.functions:
            lines.append(f"; ---- {fn.name}")
            for i in fn.code:
                lines.append(("    " if i.op != "label" else "") + repr(i) + (f"    ; line {i.line}" if i.line and i.op != "label" else ""))
        return "\n".join(lines) + "\n"
