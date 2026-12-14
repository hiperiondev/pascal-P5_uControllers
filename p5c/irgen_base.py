"""Shared state and helpers of the IR generator: emission, frames, variable access."""
from typing import List, Optional

from . import nodes as N
from . import ptypes as T
from .ir import Deferred, Ins, Module
from .layout import Unsupported, cells, is_real
from .symtab import Ident
from .vmisa import TRAP

INT_DEFAULT = -2147483648     # "no width" / "no fraction" marker understood by the runtime


def wrap32(n: int) -> int:
    """The signed 32-bit value with the bit pattern of `n`: a uint32 value of 2**31 or more is held as a negative
    number on the VM stack and in the cells."""
    return n - (1 << 32) if n > T.MAXINT else n


class GenBase:
    """Emission and storage helpers shared by the expression and statement generators."""

    def __init__(self, program: N.Program, module: Module):
        self.program = program
        self.module = module
        self.routine: Optional[N.Routine] = None
        self.code: List[Ins] = []
        self.line = 0
        self.with_depth = 0
        self.label_count = 0
        self.frame_next = 1        # first free cell of the frame of the routine being generated
        self.frame_max = 1         # cells that the frame needs: the most that the temporaries of one statement reach
        self.frames = {}           # Routine -> Deferred frame size
        self.rlabels = {}          # Routine -> code label
        self.goto_labels = {}      # LabelInfo -> IR label
        self.imports = {}          # table index of every external routine that is called -> (module, symbol)

    # ---------------------------------------------------------------- emission
    def emit(self, op: str, a=None, b=0, line: Optional[int] = None) -> Ins:
        ins = Ins(op, a, b, self.line if line is None else line)
        self.code.append(ins)
        return ins

    def ffi(self, name: str, arg=0, line: Optional[int] = None) -> Ins:
        return self.emit("ffi", name, arg, line)

    def iconst(self, n: int) -> None:
        """Push the integer `n`; a uint32 constant above maxint is pushed as its 32-bit pattern."""
        self.emit("iconst", wrap32(int(n)))

    def vm(self, name: str) -> None:
        self.emit("vm", name)

    def new_label(self, hint: str = "L") -> str:
        self.label_count += 1
        return f".{hint}{self.label_count}"

    def place(self, label: str) -> None:
        self.emit("label", label)

    def set_line(self, node) -> None:
        ln = getattr(node, "eline", 0)
        if ln:
            self.line = ln

    def unsupported(self, message: str, hint: str = "") -> "Unsupported":
        return Unsupported(message, self.line, hint)

    # ---------------------------------------------------------------- frames
    def assign_params(self, params) -> int:
        """Give the parameters their cells, starting at cell 1; returns the first free cell.

        A procedural parameter holds two cells: the number of the routine in the dispatch table and the
        frame of the block that encloses that routine (its static link). The parameters of its heading
        get cells by the same rule, because a call through the parameter fills them."""
        pos = 1
        for p in params:
            p.off = pos
            if p.klass in ("proc", "func"):
                self.assign_params(p.pflist)
                pos += 2
            else:
                pos += 1 if p.vkind == "formal" else cells(p.idtype)
        return pos

    def assign_frame(self, r: N.Routine) -> None:
        """Give every parameter, result, local and with-slot of a routine its cell offset."""
        pos = self.assign_params(r.params)
        if r.result is not None:
            r.result.off = pos
            pos += 1
        for v in r.locals:
            v.off = pos
            pos += cells(v.idtype)
        if r is self.program.main:
            for f in self.program.std_files:
                f.off = pos
                pos += 1
        for s in r.with_slots:
            s.off = pos
            pos += 1
        self.frames[r] = Deferred(pos)
        r.base_size = pos

    # ---------------------------------------------------------------- variables
    def var_depth(self, sym: Ident) -> int:
        return self.routine.level - sym.vlev

    def is_std_file(self, e) -> Optional[int]:
        """0 for `input`, 1 for `output` when the expression names a predeclared file."""
        if isinstance(e, N.VarRef) and e.sym.key in ("input", "output"):
            return 0 if e.sym.key == "input" else 1
        return None

    def loc(self, sym: Ident) -> int:
        """Operand of the LDV/STV/AV services for a variable."""
        if not hasattr(sym, "off"):
            raise self.unsupported(f"'{sym.text}' has no storage (not a variable of an enclosing block)")
        return (self.var_depth(sym) << 24) | sym.off

    def new_temp(self) -> int:
        """Reserve one temporary cell of the frame. The temporaries of a statement are released when the statement
        ends (`gen_stmt`), so sibling statements share the same cells and the frame is as large as the most that one
        chain of nested statements needs."""
        off = self.frame_next
        self.frame_next += 1
        if self.frame_next > self.frame_max:
            self.frame_max = self.frame_next
        return off

    # ---------------------------------------------------------------- range checks
    def range_table(self, t: Optional[T.Type], trap: int) -> Optional[int]:
        """Table entry (lo, hi, trap) for a subrange type, None if no check is needed."""
        if t is None or t.form != T.SUBRANGE:
            return None
        return self.module.table(t.min, t.max, trap)

    def const_int(self, e: N.Expr) -> Optional[int]:
        """The value of an integer expression made only of constants, else None.

        The result is computed with the rules of the checked run-time services: an operation whose result leaves
        the Pascal range (`-maxint..maxint`) or divides by zero is not folded, so the run time reports it."""
        if isinstance(e, N.Const):
            if (isinstance(e.value, int) and not isinstance(e.value, bool) and not is_real(e.ty)
                    and not T.is_wide(e.ty)):
                return int(e.value)
            return None
        if isinstance(e, N.Unary) and e.op == "neg" and not is_real(e.ty):
            v = self.const_int(e.operand)
            return None if v is None or not -T.MAXINT <= -v <= T.MAXINT else -v
        if isinstance(e, N.Binary) and e.mode == "int" and e.op in ("add", "sub", "mul", "idiv", "imod"):
            a, b = self.const_int(e.left), self.const_int(e.right)
            if a is None or b is None:
                return None
            if e.op == "add":
                r = a + b
            elif e.op == "sub":
                r = a - b
            elif e.op == "mul":
                r = a * b
            elif e.op == "idiv":
                if b == 0:
                    return None
                r = abs(a) // abs(b) * (1 if (a < 0) == (b < 0) else -1)
            else:
                if b <= 0:
                    return None
                r = a % b
            return r if -T.MAXINT <= r <= T.MAXINT else None
        return None

    def static_range(self, e: N.Expr):
        if isinstance(e, N.Const) and isinstance(e.value, int):
            return (e.value, e.value)
        return T.bounds(e.ty)

    def check_value(self, target: Optional[T.Type], value: N.Expr, trap: int = TRAP["RANGE"]) -> None:
        """Emit a range check for a value about to be stored into `target`."""
        tb = T.bounds(target) if target is not None and target.form == T.SUBRANGE else None
        if tb is None:
            return
        vb = self.static_range(value)
        if vb is not None and tb[0] <= vb[0] and vb[1] <= tb[1]:
            return
        self.ffi("CHK", self.module.table(tb[0], tb[1], trap))
