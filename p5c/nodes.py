"""Abstract syntax tree produced by the parser.

Expression nodes are typed: `ty` is the Pascal type (None for an erroneous
expression) and `kind` tells whether the node denotes a constant ('cst'), a
variable that can be assigned or passed by reference ('varbl') or a computed
value ('expr'). Every node records the source line of the statement it belongs
to, which the back end keeps in the debug map and uses for run-time errors.
"""
from typing import Any, List, Optional, Tuple

from .symtab import Ident
from .ptypes import Type


class Node:
    line = 0
    eline = 0          # line of the symbol that follows the construct (where run-time errors are reported)


# ------------------------------------------------------------------ expressions
class Expr(Node):
    ty: Optional[Type] = None
    kind = "expr"                    # cst | varbl | expr
    packed = False                   # designates a component of a packed structure
    is_tag = False                   # designates the tag field of a variant record
    value: Any = None                # constant value for kind == 'cst'

    def __init__(self, ty: Optional[Type] = None, kind: str = "expr", line: int = 0):
        self.ty = ty
        self.kind = kind
        self.line = line


class Const(Expr):
    """A constant: integer, real, character, boolean, enumeration, string, nil or set."""

    def __init__(self, value: Any, ty: Optional[Type], line: int = 0):
        super().__init__(ty, "cst", line)
        self.value = value


class VarRef(Expr):
    """A variable, value parameter, var parameter or the result variable of a function."""

    def __init__(self, sym: Ident, line: int = 0):
        super().__init__(sym.idtype, "varbl", line)
        self.sym = sym


class WithRef(Expr):
    """The record designated by an enclosing 'with' statement (slot is its index)."""

    def __init__(self, slot: "WithSlot", ty: Optional[Type], line: int = 0):
        super().__init__(ty, "varbl", line)
        self.slot = slot


class WithSlot:
    """Hidden variable that holds the record reference of one 'with' variable."""

    def __init__(self, expr: Expr):
        self.expr = expr
        self.slot = -1


class Field(Expr):
    def __init__(self, base: Expr, fld: Ident, ty: Optional[Type], line: int = 0):
        super().__init__(ty, "varbl", line)
        self.base = base
        self.fld = fld


class Index(Expr):
    def __init__(self, base: Expr, index: Expr, ty: Optional[Type], line: int = 0):
        super().__init__(ty, "varbl", line)
        self.base = base
        self.index = index


class Deref(Expr):
    def __init__(self, base: Expr, ty: Optional[Type], line: int = 0):
        super().__init__(ty, "varbl", line)
        self.base = base


class FileBuf(Expr):
    """The buffer variable f^ of a file."""

    def __init__(self, base: Expr, ty: Optional[Type], line: int = 0):
        super().__init__(ty, "varbl", line)
        self.base = base


class FuncCall(Expr):
    """Call of a user-defined function."""

    def __init__(self, sym: Ident, args: List[Any], ty: Optional[Type], line: int = 0):
        super().__init__(ty, "expr", line)
        self.sym = sym
        self.args = args


class StdFunc(Expr):
    """Call of a standard function (abs, sqr, sqrt, ...)."""

    def __init__(self, name: str, args: List[Expr], ty: Optional[Type], line: int = 0):
        super().__init__(ty, "expr", line)
        self.name = name
        self.args = args


class Unary(Expr):
    def __init__(self, op: str, operand: Expr, ty: Optional[Type], line: int = 0):
        super().__init__(ty, "expr", line)
        self.op = op                 # 'neg' | 'not'
        self.operand = operand


class Binary(Expr):
    """A binary operation. `mode` names the operand class the operator works on."""

    def __init__(self, op: str, left: Expr, right: Expr, mode: str, ty: Optional[Type], line: int = 0):
        super().__init__(ty, "expr", line)
        self.op = op                 # add sub mul rdiv idiv imod and or lt le gt ge eq ne in
        self.left = left
        self.right = right
        self.mode = mode             # int | uint | i64 | u64 | real | bool | set | ptr | str | ord (enumerations, chars, booleans)


class ToReal(Expr):
    """Conversion of an integer of any type (`integer`, `uint32`, `int64_t`, `uint64_t`) to real."""

    def __init__(self, operand: Expr, line: int = 0):
        from .ptypes import REALPTR
        super().__init__(REALPTR, "expr", line)
        self.operand = operand


class Conv(Expr):
    """Conversion between two integer types (`integer`, `uint32`, `int64_t`, `uint64_t`, in any direction); the value
    must fit in the target type, which the run time checks."""

    def __init__(self, operand: Expr, ty: Optional[Type], line: int = 0):
        super().__init__(ty, "expr", line)
        self.operand = operand
        self.eline = operand.eline


class SetCtor(Expr):
    """A set constructor [a, b..c]; `items` holds (low, high or None) pairs."""

    def __init__(self, items: List[Tuple[Expr, Optional[Expr]]], ty: Optional[Type], line: int = 0):
        super().__init__(ty, "expr", line)
        self.items = items


# ------------------------------------------------------------------ statements
class Stmt(Node):
    pass


class Empty(Stmt):
    def __init__(self, line: int = 0):
        self.line = line


class Assign(Stmt):
    def __init__(self, target: Expr, value: Expr, line: int = 0):
        self.target = target
        self.value = value
        self.line = line


class ProcCall(Stmt):
    def __init__(self, sym: Ident, args: List[Any], line: int = 0):
        self.sym = sym
        self.args = args
        self.line = line


class StdProc(Stmt):
    """Call of a standard procedure; `args` depends on the procedure."""

    def __init__(self, name: str, args: List[Any], line: int = 0):
        self.name = name
        self.args = args
        self.line = line


class WriteArg:
    """Argument of write/writeln with its optional field width and fraction digits."""

    def __init__(self, expr: Expr, width: Optional[Expr] = None, frac: Optional[Expr] = None):
        self.expr = expr
        self.width = width
        self.frac = frac


class If(Stmt):
    def __init__(self, cond: Expr, then: Stmt, els: Optional[Stmt], line: int = 0):
        self.cond = cond
        self.then = then
        self.els = els
        self.line = line


class While(Stmt):
    def __init__(self, cond: Expr, body: Stmt, line: int = 0):
        self.cond = cond
        self.body = body
        self.line = line


class Repeat(Stmt):
    def __init__(self, body: List[Stmt], cond: Expr, line: int = 0):
        self.body = body
        self.cond = cond
        self.line = line


class For(Stmt):
    def __init__(self, var: Optional[VarRef], start: Expr, stop: Expr, down: bool, body: Stmt, line: int = 0):
        self.var = var
        self.start = start
        self.stop = stop
        self.down = down
        self.body = body
        self.line = line


class Case(Stmt):
    def __init__(self, sel: Expr, arms: List[Tuple[List[int], Stmt]], line: int = 0,
                 default: Optional[Stmt] = None):
        self.sel = sel
        self.arms = arms
        self.default = default      # statement run when no label matches; None: run-time error
        self.line = line


class Goto(Stmt):
    def __init__(self, label: str, line: int = 0):
        self.label = label
        self.line = line
        self.info = None             # symtab.LabelInfo


class Labeled(Stmt):
    def __init__(self, label: str, stmt: Stmt, line: int = 0):
        self.label = label
        self.stmt = stmt
        self.line = line
        self.info = None


class Compound(Stmt):
    def __init__(self, stmts: List[Stmt], line: int = 0):
        self.stmts = stmts
        self.line = line


class With(Stmt):
    def __init__(self, slots: List[WithSlot], body: Stmt, line: int = 0):
        self.slots = slots
        self.body = body
        self.line = line


# ------------------------------------------------------------------ declarations
class Routine:
    """A procedure or function (or the main program) with its declarations and body."""

    def __init__(self, sym: Optional[Ident], level: int, parent: Optional["Routine"]):
        self.sym = sym
        self.level = level
        self.parent = parent
        self.params: List[Ident] = []
        self.locals: List[Ident] = []
        self.routines: List["Routine"] = []
        self.body: Optional[Compound] = None
        self.labels: List[Any] = []
        self.with_slots: List[WithSlot] = []
        self.result: Optional[Ident] = None
        self.line = 0
        self.end_line = 0
        self.uses_nonlocals = False
        self.address_taken = False          # passed as an actual procedural parameter
        self.proc_id = -1                   # number in the dispatch table of procedural values
        self.name = sym.text if sym else "main"


class Program:
    def __init__(self, name: str, main: Routine, filename: str):
        self.name = name
        self.main = main
        self.file = filename
        self.file_vars: List[Ident] = []      # program parameters (files)
        self.header: List[str] = []           # names of the program parameters
        self.check_variants = True             # option v: check the active variant on field access
        self.check_var_blocks = False          # option i: track the blocks referenced by VAR parameters
        self.std_files: List[Ident] = []      # input, output, prd and prr when the program uses them
        self.all_routines: List[Routine] = []
