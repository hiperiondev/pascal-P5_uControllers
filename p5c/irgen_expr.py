"""Expression translation: values, addresses, conditions and calls."""
import struct

from . import nodes as N
from . import ptypes as T
from .irgen_base import GenBase
from .layout import cells, field_offset, is_aggregate, is_real, is_set


def is_uint(t) -> bool:
    """True for uint32 and its subranges."""
    return T.host_type(t) is T.UINTPTR


def is_wide(t) -> bool:
    """True for `int64_t` and `uint64_t`."""
    return T.host_type(t) in (T.I64PTR, T.U64PTR)


# kind numbers of the integer types in the arguments of the conversion service
INT_KIND = {T.INTPTR: 0, T.UINTPTR: 1, T.I64PTR: 2, T.U64PTR: 3}
from .vmisa import TRAP

CMP_VM = {"lt": "LT", "le": "LTE", "gt": "GT", "ge": "GTE", "eq": "EQU"}
CMP_REL = {"lt": 0, "le": 1, "gt": 2, "ge": 3, "eq": 4, "ne": 5}
SET_CMP = {"eq": "SETEQ", "ne": "SETNE", "le": "SETLE", "ge": "SETGE"}


class ExprGen(GenBase):
    """Generates the code that leaves the value of an expression on the VM stack."""

    # ---------------------------------------------------------------- classification
    def is_native_bool(self, e: N.Expr) -> bool:
        """True when the expression naturally produces a VM BOOL."""
        if isinstance(e, N.Binary):
            return e.op in ("lt", "le", "gt", "ge", "eq", "ne", "in")
        if isinstance(e, N.StdFunc):
            return e.name in ("eof", "eoln")
        return False

    # ---------------------------------------------------------------- conditions
    def gen_bool(self, e: N.Expr) -> None:
        """Leave a VM BOOL on the stack (the form `jz` consumes)."""
        if isinstance(e, N.Unary) and e.op == "not":
            # the negation of a condition is the VM negation of its BOOL, not the arithmetic `1 - x` of an integer
            self.gen_bool(e.operand)
            self.vm("NOT")
        elif self.is_native_bool(e):
            self.gen_native_bool(e)
        else:
            self.gen_expr(e)
            self.ffi("I2B")

    def gen_native_bool(self, e: N.Expr) -> None:
        if isinstance(e, N.StdFunc):
            self.gen_file(e.args[0] if e.args else None)
            self.ffi("EOF" if e.name == "eof" else "EOLN")
            return
        op = e.op
        if op == "in":
            self.gen_expr(e.left)
            ranges = self.constant_ranges(e.right)
            if ranges is not None:
                flat = [len(ranges)] + [v for r in ranges for v in r]
                self.ffi("INSETC", self.module.table(*flat))
                return
            self.gen_expr(e.right)
            self.ffi("SETIN")
            return
        if e.mode == "set":
            self.gen_expr(e.left)
            self.gen_expr(e.right)
            self.ffi(SET_CMP[op])
            return
        if e.mode == "str":
            self.gen_string_compare(e)
            return
        real = e.mode == "real"
        self.gen_operand(e.left, real)
        self.gen_operand(e.right, real)
        if e.mode in ("i64", "u64"):
            self.ffi("LCMP", CMP_REL[op] | (8 if e.mode == "u64" else 0))
        elif e.mode == "uint" and op not in ("eq", "ne"):
            # equality of two bit patterns does not depend on the sign, the order does
            self.ffi("UCMP", CMP_REL[op])
        elif real:
            # the VM comparison instructions do not understand 64-bit reals, so a comparison of reals is a service
            # in both widths
            self.ffi("RELR", CMP_REL[op])
        elif op == "ne":
            self.vm("EQU")
            self.vm("NOT")
        else:
            self.vm(CMP_VM[op])

    def gen_string_compare(self, e: N.Binary) -> None:
        """Compare two strings of the same length: literals are named in the service table, arrays pass
        their address."""
        def literal(side: N.Expr) -> int:
            if isinstance(side, N.Const) and isinstance(side.value, str):
                return self.module.string(side.value)
            return -1

        left, right = literal(e.left), literal(e.right)
        if left < 0:
            self.gen_addr(e.left)
        if right < 0:
            self.gen_addr(e.right)
        rel = ("lt", "le", "gt", "ge", "eq", "ne").index(e.op)
        self.ffi("STRCMP", self.module.table(cells(e.left.ty), rel, left, right))

    def gen_operand(self, e: N.Expr, real: bool) -> None:
        self.gen_expr(e)
        if real and not is_real(e.ty):
            self.to_real(e.ty)

    def to_real(self, t) -> None:
        """Convert the integer on the stack, of type `t`, to real."""
        h = T.host_type(t)
        if h is T.UINTPTR:
            self.ffi("UTOREAL")
        elif h in (T.I64PTR, T.U64PTR):
            self.ffi("LTOREAL", 1 if h is T.U64PTR else 0)
        else:
            self.ffi("TOREAL")

    # ---------------------------------------------------------------- values
    def gen_expr(self, e: N.Expr) -> None:
        """Push the value of `e` (INT, FLOAT or a set handle)."""
        if isinstance(e, N.Const):
            self.gen_const(e)
        elif isinstance(e, N.VarRef) and self.is_std_file(e) is not None:
            self.ffi("STDFILE", self.is_std_file(e))
        elif isinstance(e, (N.VarRef, N.WithRef, N.Field, N.Index, N.Deref)):
            self.gen_load(e)
        elif isinstance(e, N.FileBuf):
            if is_set(e.ty):
                self.gen_addr(e)
                self.ffi("SETLD", 0)
            elif is_aggregate(e.ty):
                raise self.unsupported("an array or record value cannot be used as an operand here")
            else:
                self.gen_file(e.base)
                self.ffi("FBGET")
        elif isinstance(e, N.FuncCall):
            post = self.gen_call(e.sym, e.args, e.line)
            if not e.sym.externl:
                self.emit("retval")             # an external routine pushes its own result
            self.after_call(post)
        elif isinstance(e, N.StdFunc):
            self.gen_std_func(e)
        elif isinstance(e, N.Unary):
            self.gen_unary(e)
        elif isinstance(e, N.Binary):
            self.gen_binary(e)
        elif isinstance(e, N.ToReal):
            self.gen_expr(e.operand)
            self.to_real(e.operand.ty)
        elif isinstance(e, N.Conv):
            self.gen_expr(e.operand)
            src, dst = T.host_type(e.operand.ty), T.host_type(e.ty)
            if src is T.I64PTR or src is T.U64PTR or dst is T.I64PTR or dst is T.U64PTR:
                if src is not dst:
                    self.ffi("LCONV", (INT_KIND[src] << 2) | INT_KIND[dst])
            else:
                # integer <-> uint32: the value must be a number that both types have, 0..maxint
                self.ffi("CHK", self.module.table(0, T.MAXINT, TRAP["RANGE"]))
        elif isinstance(e, N.SetCtor):
            self.gen_setctor(e)
        else:
            raise self.unsupported(f"expression {type(e).__name__} is not supported")

    def gen_const(self, e: N.Const) -> None:
        v = e.value
        if is_wide(e.ty):
            bits = int(v) & 0xFFFFFFFFFFFFFFFF
            lo, hi = struct.unpack("<ii", struct.pack("<Q", bits))
            self.ffi("LCONST", self.module.table(lo, hi))
        elif isinstance(v, float) or is_real(e.ty):
            if self.module.real_bits == 64:
                lo, hi = struct.unpack("<ii", struct.pack("<d", float(v)))
                self.ffi("RCONST", self.module.table(lo, hi))
            else:
                (bits,) = struct.unpack("<i", struct.pack("<f", float(v)))
                self.ffi("RCONST", self.module.table(bits))
        elif isinstance(v, str):
            raise self.unsupported("a string constant can only be written or assigned to a packed array of char")
        elif isinstance(v, (set, frozenset, list)):
            self.ffi("SETEMPTY")
            for x in sorted(v):
                self.iconst(x)
                self.ffi("SETADD")
        else:
            self.iconst(int(v))

    def gen_load(self, e: N.Expr) -> None:
        """Load a scalar or set variable."""
        if is_set(e.ty):
            self.gen_addr(e)
            self.ffi("SETLD", 0)
            return
        if is_aggregate(e.ty):
            raise self.unsupported("an array or record value cannot be used as an operand here")
        if isinstance(e, N.VarRef) and e.sym.vkind != "formal":
            self.ffi("LDV", self.loc(e.sym))
            return
        if isinstance(e, N.Index) and self.is_direct_array(e):
            self.gen_expr(e.index)
            self.ffi("LDXV", self.index_table(e), e.line)
            return
        self.gen_addr(e)
        self.ffi("LDI", 0)

    @staticmethod
    def is_direct_array(e: N.Index) -> bool:
        """True when `e` indexes an array held in a variable of a frame (not through a VAR parameter)."""
        return isinstance(e.base, N.VarRef) and e.base.sym.vkind != "formal" and e.base.ty is not None

    def index_table(self, e: N.Index) -> int:
        """Service table (variable location, low bound, high bound, cells per element)."""
        b = T.bounds(e.base.ty.inxtype)
        return self.module.table(self.loc(e.base.sym), b[0], b[1], cells(e.base.ty.aeltype))

    # ---------------------------------------------------------------- addresses
    def gen_addr(self, e: N.Expr) -> None:
        """Push the cell address of a variable designator."""
        if isinstance(e, N.VarRef):
            if e.sym.vkind == "formal":
                self.ffi("LDVU", self.loc(e.sym))
            else:
                self.ffi("AV", self.loc(e.sym))
        elif isinstance(e, N.WithRef):
            self.ffi("LDVU", (0 << 24) | e.slot.off)
        elif isinstance(e, N.Field):
            self.gen_addr(e.base)
            rec = e.base.ty
            fld = e.fld
            if (self.program.check_variants and fld.variant is not None and rec.recvar is not None
                    and rec.recvar.tagfieldp is not None):
                var = fld.variant
                tag = rec.recvar.tagfieldp
                self.ffi("VCHK", self.module.table(field_offset(rec, tag.name), len(var.varval or []),
                                                   *(var.varval or [])))
            off = field_offset(rec, fld.name)
            if off:
                self.ffi("ADDO", off)
        elif isinstance(e, N.Index):
            if self.is_direct_array(e):
                self.gen_expr(e.index)
                self.ffi("AXV", self.index_table(e), e.line)
                return
            self.gen_addr(e.base)
            self.gen_expr(e.index)
            b = T.bounds(e.base.ty.inxtype)
            self.ffi("IDX", self.module.table(b[0], b[1], cells(e.base.ty.aeltype)), e.line)
        elif isinstance(e, N.Deref):
            saved = self.line
            self.line = e.line or saved
            self.gen_expr(e.base)
            self.ffi("ADDO", 0)
            self.line = saved
        elif isinstance(e, N.FileBuf):
            # the buffer variable lives in the cells that the runtime reserves for the file
            self.gen_file(e.base)
            self.ffi("FBADDR", 0, e.eline or self.line)
        elif isinstance(e, N.FuncCall):
            raise self.unsupported("a function result has no address")
        else:
            raise self.unsupported("this expression has no address")

    def gen_file(self, e, default: int = 0) -> None:
        """Push the handle of the file designated by `e` (a standard file, `default`, when None)."""
        if e is None:
            self.ffi("STDFILE", default)
            return
        std = self.is_std_file(e)
        if std is not None:
            self.ffi("STDFILE", std)
        elif isinstance(e, N.VarRef) and e.sym.vkind != "formal":
            self.ffi("LDV", self.loc(e.sym))
        else:
            self.gen_addr(e)
            self.ffi("LDI", 0)

    # ---------------------------------------------------------------- operators
    def gen_unary(self, e: N.Unary) -> None:
        if e.op == "neg":
            self.gen_expr(e.operand)
            self.ffi("NEGR" if is_real(e.ty) else "LNEG" if is_wide(e.ty) else "NEGC")
        else:
            self.gen_expr(e.operand)
            self.iconst(1)
            self.vm("SWAP")
            self.vm("SUB")

    def gen_binary(self, e: N.Binary) -> None:
        if self.is_native_bool(e):
            self.gen_native_bool(e)
            self.ffi("B2I")
            return
        op, mode = e.op, e.mode
        if mode == "set":
            self.gen_expr(e.left)
            self.gen_expr(e.right)
            self.ffi({"add": "SETUNION", "mul": "SETINTER", "sub": "SETDIFF"}[op])
            return
        if mode == "bool":
            self.gen_expr(e.left)
            self.gen_expr(e.right)
            self.vm("AND" if op == "and" else "OR")
            return
        if op == "rdiv":
            self.gen_operand(e.left, True)
            self.gen_operand(e.right, True)
            self.ffi("RDIV")
            return
        real = mode == "real" or is_real(e.ty)
        if real:
            self.gen_operand(e.left, True)
            self.gen_operand(e.right, True)
            self.ffi({"add": "RADD", "sub": "RSUB", "mul": "RMUL"}[op])
            return
        self.gen_expr(e.left)
        self.gen_expr(e.right)
        if mode in ("i64", "u64"):
            self.ffi({"add": "LADD", "sub": "LSUB", "mul": "LMUL", "idiv": "LDIV", "imod": "LMOD"}[op],
                     1 if mode == "u64" else 0)
            return
        if mode == "uint":
            self.ffi({"add": "UADD", "sub": "USUB", "mul": "UMUL", "idiv": "UDIV", "imod": "UMOD"}[op])
            return
        self.ffi({"add": "ADDC", "sub": "SUBC", "mul": "MULC", "idiv": "DIVC", "imod": "MODC"}[op])

    @staticmethod
    def constant_ranges(e: N.Expr):
        """The (low, high) ranges of a set constructor whose members are all constants, else None."""
        if not isinstance(e, N.SetCtor):
            return None
        out = []
        for lo, hi in e.items:
            if not (isinstance(lo, N.Const) and isinstance(lo.value, int)):
                return None
            if hi is None:
                out.append((lo.value, lo.value))
            elif isinstance(hi, N.Const) and isinstance(hi.value, int):
                out.append((lo.value, hi.value))
            else:
                return None
        return out

    def gen_setctor(self, e: N.SetCtor) -> None:
        self.ffi("SETEMPTY")
        for lo, hi in e.items:
            self.gen_expr(lo)
            if hi is None:
                self.ffi("SETADD")
            else:
                self.gen_expr(hi)
                self.ffi("SETRANGE")

    # ---------------------------------------------------------------- standard functions
    def gen_std_func(self, e: N.StdFunc) -> None:
        n = e.name
        if n in ("eof", "eoln"):
            self.gen_native_bool(e)
            self.ffi("B2I")
            return
        a = e.args[0]
        saved = self.line
        if n in ("abs", "sqr", "trunc", "round", "odd", "succ", "pred"):
            # the reference compiler emits these before it reads the closing parenthesis
            self.line = a.eline or saved
        try:
            self.std_func_body(e, n, a)
        finally:
            self.line = saved

    def std_func_body(self, e: N.StdFunc, n: str, a: N.Expr) -> None:
        if n == "abs":
            self.gen_expr(a)
            h = T.host_type(a.ty)
            if h is T.I64PTR:
                self.ffi("LABS")
            elif h is not T.UINTPTR and h is not T.U64PTR:       # an unsigned value is never negative
                self.ffi("ABSR" if is_real(a.ty) else "ABSI")
        elif n == "sqr":
            self.gen_expr(a)
            h = T.host_type(a.ty)
            if h in (T.I64PTR, T.U64PTR):
                self.ffi("LSQR", 1 if h is T.U64PTR else 0)
            else:
                self.ffi("SQRR" if is_real(a.ty) else "USQR" if is_uint(a.ty) else "SQRI")
        elif n in ("trunc", "round"):
            self.gen_operand(a, True)
            self.ffi("TRUNC" if n == "trunc" else "ROUND")
        elif n == "ord":
            self.gen_expr(a)
        elif n == "chr":
            self.gen_expr(a)
            self.ffi("CHR")
        elif n == "odd":
            self.gen_expr(a)
            self.ffi("LODD" if is_wide(a.ty) else "ODD")
        elif n in ("succ", "pred") and is_wide(a.ty):
            self.gen_expr(a)
            self.ffi("LCONST", self.module.table(1, 0))
            self.ffi("LADD" if n == "succ" else "LSUB", 1 if T.host_type(a.ty) is T.U64PTR else 0)
        elif n in ("succ", "pred") and a.ty is T.UINTPTR:
            self.gen_expr(a)
            self.iconst(1)
            self.ffi("UADD" if n == "succ" else "USUB")
        elif n in ("succ", "pred"):
            self.gen_expr(a)
            b = T.bounds(a.ty)
            checked = b is not None and not (T.host_type(a.ty) is T.INTPTR and a.ty.form != T.SUBRANGE)
            lo, hi = b if checked else (1, 0)        # lo > hi: the result has no range to check
            self.ffi(n.upper(), self.module.table(lo, hi), a.eline or self.line)
        elif n in ("sin", "cos", "exp", "ln", "sqrt", "arctan"):
            self.gen_operand(a, True)
            self.ffi(n.upper())
        else:
            raise self.unsupported(f"standard function '{n}' is not supported")

    # ---------------------------------------------------------------- calls
    def gen_call(self, sym, args, line: int) -> None:
        """Emit a call to a declared procedure or function (the result stays in GET_RETVAL)."""
        self.line = line or self.line
        if sym.externl:
            return self.gen_external_call(sym, args)
        r = getattr(sym, "routine", None)
        through_value = sym.pfkind == "formal"
        if through_value:
            # The routine is known only at run time. Its number stays on the stack below the new frame
            # and selects the routine in the dispatch code after the call instruction.
            self.ffi("LDV", self.loc(sym))
            self.ffi("LDV", self.loc(sym) + 1)
            self.ffi("LDV", self.loc(sym))
            self.ffi("FNEWP", self.proc_sizes)
        else:
            if r is None:
                raise self.unsupported(f"call of '{sym.text}': the routine has no body")
            depth = self.routine.level - (r.level - 1)
            self.ffi("SLINK", depth)
            self.ffi("FNEW", self.frames[r])
        params = sym.pflist
        post = []
        for p, a in zip(params, args):
            if p.klass in ("proc", "func"):
                self.gen_routine_value(a, p)
            elif p.vkind == "formal":
                flag = 1 << 24 if p.idtype is not None and p.idtype.form == T.RECORDS else 0
                if isinstance(a, N.FileBuf):
                    self.gen_file(a.base)
                    self.ffi("FBREF", 1)
                    self.gen_file(a.base)
                    self.ffi("FBADDR", 0, a.eline or self.line)
                    post.append(a.base)
                else:
                    self.gen_addr(a)
                self.ffi("STFV", p.off | flag)
            elif is_set(p.idtype):
                self.gen_expr(a)
                if p.idtype.elset is not None and T.bounds(p.idtype.elset):
                    b = T.bounds(p.idtype.elset)
                    self.ffi("SETCHK", self.module.table(b[0], b[1]))
                self.ffi("SETSTF", p.off)
            elif is_aggregate(p.idtype) and isinstance(a, N.Const) and isinstance(a.value, str):
                for i, ch in enumerate(a.value):
                    self.iconst(ord(ch))
                    self.ffi("STF", p.off + i)
            elif is_aggregate(p.idtype):
                self.gen_addr(a)
                self.ffi("STFC", self.module.table(p.off, cells(p.idtype)))
            else:
                self.gen_operand(a, is_real(p.idtype))
                self.check_value(p.idtype, a)
                self.ffi("STF", p.off)
        self.ffi("FENTER")
        if through_value:
            self.emit("call", self.dispatch_label, 1)
        else:
            self.emit("call", self.rlabels[r])
        return post

    def gen_external_call(self, sym, args) -> list:
        """Call of a host function: the arguments travel on the VM stack (a scalar by value, the address of the
        variable for a VAR parameter) and `XCALL` pops them and pushes the result of a function."""
        for p, a in zip(sym.pflist, args):
            if p.vkind == "formal":
                self.gen_addr(a)
            else:
                self.gen_operand(a, is_real(p.idtype))
                self.check_value(p.idtype, a)
        results = 1 if sym.klass == "func" else 0
        table = self.module.table(self.module.string(sym.ext_module), self.module.string(sym.ext_name),
                                  len(sym.pflist), results)
        self.imports.setdefault(table, (sym.ext_module, sym.ext_name))
        self.ffi("XCALL", table)
        return []

    def gen_routine_value(self, actual, p) -> None:
        """Store a procedural argument into the two cells of parameter `p` of the pending frame."""
        if actual.pfkind == "formal":
            self.ffi("LDV", self.loc(actual))
            self.ffi("STF", p.off)
            self.ffi("LDV", self.loc(actual) + 1)
            self.ffi("STF", p.off + 1)
            return
        ra = actual.routine
        self.iconst(ra.proc_id)
        self.ffi("STF", p.off)
        self.ffi("SLINK", self.routine.level - (ra.level - 1))
        self.ffi("STF", p.off + 1)

    def after_call(self, post) -> None:
        """Release the file buffers that were lent to the callee as VAR parameters."""
        for f in post:
            self.gen_file(f)
            self.ffi("FBREF", 0)
