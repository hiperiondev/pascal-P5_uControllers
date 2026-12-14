"""Expressions, variable selectors and calls of user-defined routines."""
from typing import List, Optional, Set

from . import nodes as N
from . import ptypes as T
from .parser_base import FACBEG
from .symtab import FIELD, FUNC, KONST, PROC, VARS, Ident
from .parse_decl import DeclParser

SELECTSYS = frozenset({"arrow", "period", "lbrack"})


def is_int(t: Optional[T.Type]) -> bool:
    return T.host_type(t) is T.INTPTR


def is_uint(t: Optional[T.Type]) -> bool:
    """True for uint32 and its subranges."""
    return T.host_type(t) is T.UINTPTR


def is_wide(t: Optional[T.Type]) -> bool:
    """True for int64_t and uint64_t (64-bit mode)."""
    return T.host_type(t) in (T.I64PTR, T.U64PTR)


def is_integral(t: Optional[T.Type]) -> bool:
    """True for the integer types: integer, uint32, int64_t, uint64_t and their subranges (int8_t, uint8_t, int16_t,
    uint16_t and the subranges that a program declares)."""
    return T.host_type(t) in T.INTEGRAL_HOSTS


# VM operand class (the `mode` of a Binary node) of each integral host type
INT_MODE = {T.INTPTR: "int", T.UINTPTR: "uint", T.I64PTR: "i64", T.U64PTR: "u64"}


def is_real(t: Optional[T.Type]) -> bool:
    return t is T.REALPTR


def is_bool(t: Optional[T.Type]) -> bool:
    return T.host_type(t) is T.BOOLPTR


def is_char(t: Optional[T.Type]) -> bool:
    return T.host_type(t) is T.CHARPTR


def is_numeric(t: Optional[T.Type]) -> bool:
    return is_integral(t) or is_real(t)


def simple_scalar(t: Optional[T.Type]) -> bool:
    """Ordinal types: integer, char, boolean, enumerations and their subranges."""
    return T.is_ordinal(t)


class ExprParser(DeclParser):
    """Expression grammar with the type rules of ISO 7185."""

    # ------------------------------------------------------------ helpers
    def bad(self, line: int = 0) -> N.Expr:
        return N.Expr(None, "expr", line)

    def to_real(self, e: N.Expr) -> N.Expr:
        if is_real(e.ty):
            return e
        if isinstance(e, N.Const):
            return N.Const(float(e.value), T.REALPTR, e.line)
        return N.ToReal(e, e.line)

    def convert(self, e: N.Expr, host: T.Type) -> N.Expr:
        """An integral value as the integral host type `host` (integer, uint32, int64_t or uint64_t). A constant is
        converted now and must fit; any other value is checked when the program runs."""
        if T.host_type(e.ty) is host:
            return e
        if isinstance(e, N.Const) and isinstance(e.value, int):
            lo, hi = T.bounds(host)
            if not lo <= e.value <= hi:
                if host is T.UINTPTR and e.value < 0:
                    self.error(203, f"the constant {e.value} is negative and does not fit in uint32")
                elif host is T.INTPTR and e.value > T.MAXINT:
                    self.error(203, f"the constant {e.value} is larger than maxint and does not fit in integer")
                else:
                    self.error(203, f"the constant {e.value} does not fit in {T.type_name(host)} "
                               f"({lo}..{hi})")
                return e
            return N.Const(e.value, host, e.line)
        return N.Conv(e, host, e.line)

    def to_uint(self, e: N.Expr) -> N.Expr:
        """An integer value as a uint32: a constant must not be negative, any other value is checked when it runs."""
        return self.convert(e, T.UINTPTR)

    def to_int(self, e: N.Expr) -> N.Expr:
        """A uint32 value as an integer: a constant must not exceed maxint, any other value is checked when it runs."""
        return self.convert(e, T.INTPTR)

    def coerce(self, target: Optional[T.Type], e: N.Expr) -> N.Expr:
        """`e` converted to the integral host type of `target` when both are integral and the host types differ (for
        example an integer assigned to a uint32 or an int64_t); any other combination is returned as it is."""
        if target is None or e.ty is None:
            return e
        if is_integral(target) and is_integral(e.ty):
            return self.convert(e, T.host_type(target))
        return e

    def operand_host(self, l: N.Expr, r: N.Expr):
        """Convert the operands of an integral operation to their common type (the usual arithmetic conversions);
        returns (left, right, host type)."""
        h = T.arith_type(T.host_type(l.ty), T.host_type(r.ty))
        return self.convert(l, h), self.convert(r, h), h

    # ------------------------------------------------------------ selectors
    def variable_ref(self, lcp: Ident, scope_kind: str, with_slot) -> N.Expr:
        if lcp.klass == FIELD and with_slot is not None:
            return N.Field(N.WithRef(with_slot, with_slot.expr.ty, self.tok.line), lcp, lcp.idtype, self.tok.line)
        e = N.VarRef(lcp, self.tok.line)
        return e

    def selector(self, fsys: Set[str], base: N.Expr) -> N.Expr:
        """Parse [index], .field and ^ selectors applied to `base`."""
        if self.sy not in SELECTSYS | fsys:
            self.error(59)
            self.skip(SELECTSYS | fsys)
        while self.sy in SELECTSYS:
            line = self.tok.line
            if self.sy == "lbrack":
                while True:
                    ty = base.ty
                    if ty is not None and ty.form != T.ARRAYS:
                        self.error(138, f"a variable of type {T.type_name(ty)} cannot be indexed")
                        base = self.bad(line)
                        base.indexed_nonarray = True
                        ty = None
                    self.insymbol()
                    idx = self.expression(fsys | {"comma", "rbrack"})
                    if ty is not None and idx.ty is not None:
                        idx = self.coerce(ty.inxtype, idx)
                        if not T.comptypes(ty.inxtype, idx.ty) or T.host_type(idx.ty) is T.REALPTR:
                            self.error(139, f"the index has type {T.type_name(idx.ty)}, but the array "
                                       f"is indexed by {T.type_name(ty.inxtype)}")
                        res = N.Index(base, idx, ty.aeltype, line)
                        res.packed = ty.packed
                        base = res
                    elif ty is not None:
                        base = N.Index(base, idx, ty.aeltype, line)
                        base.packed = ty.packed
                    else:
                        broken = getattr(base, "indexed_nonarray", False)
                        base = self.bad(line)
                        base.kind = "varbl"
                        base.indexed_nonarray = broken
                    if self.sy != "comma":
                        break
                if self.sy == "rbrack":
                    self.insymbol()
                else:
                    self.error(12)
            elif self.sy == "period":
                ty = base.ty
                if ty is not None and ty.form != T.RECORDS:
                    self.error(140, f"a variable of type {T.type_name(ty)} has no fields")
                    ty = None
                self.insymbol()
                if self.sy == "ident":
                    if ty is not None:
                        fld = ty.fields.get(self.tok.val)
                        if fld is None:
                            self.error(152, f"the record has no field named '{self.tok.text}'",
                                       hint="the fields are: " + ", ".join(f.text for f in ty.field_order))
                            base = self.bad(line)
                            base.kind = "varbl"
                        else:
                            res = N.Field(base, fld, fld.idtype, line)
                            res.packed = ty.packed
                            res.is_tag = fld.tagfield
                            base = res
                    else:
                        base = self.bad(line)
                        base.kind = "varbl"
                    self.insymbol()
                else:
                    self.error(2)
            else:  # arrow
                ty = base.ty
                if ty is not None:
                    if ty.form == T.POINTER:
                        res = N.Deref(base, ty.eltype, line)
                        base = res
                    elif ty.form == T.FILES:
                        base = N.FileBuf(base, ty.filtype, line)
                    else:
                        self.error(141, f"'^' needs a pointer or a file, not {T.type_name(ty)}")
                        base = self.bad(line)
                        base.kind = "varbl"
                else:
                    base = self.bad(line)
                    base.kind = "varbl"
                self.insymbol()
            if self.sy not in fsys | SELECTSYS:
                self.error(6)
                self.skip(fsys | SELECTSYS)
        return base

    # ------------------------------------------------------------ factors
    def factor(self, fsys: Set[str]) -> N.Expr:
        result: N.Expr = self.bad(self.tok.line)
        if self.sy not in FACBEG:
            self.error(58)
            self.skip(fsys | FACBEG)
            result = self.bad(self.tok.line)
        while self.sy in FACBEG:
            line = self.tok.line
            if self.sy == "ident":
                result = self.factor_ident(fsys)
            elif self.sy == "intconst":
                result = N.Const(self.tok.val, T.int_const_type(self.tok.val), line)
                self.insymbol()
            elif self.sy == "realconst":
                result = N.Const(self.tok.val, T.REALPTR, line)
                self.insymbol()
            elif self.sy == "stringconst":
                s = self.tok.val
                if len(s) == 1:
                    result = N.Const(ord(s), T.CHARPTR, line)
                else:
                    result = N.Const(s, T.make_string_type(len(s)), line)
                self.insymbol()
            elif self.sy == "lparent":
                self.insymbol()
                result = self.expression(fsys | {"rparent"})
                if self.sy == "rparent":
                    self.insymbol()
                else:
                    self.error(4)
            elif self.sy == "notsy":
                self.insymbol()
                operand = self.factor(fsys)
                if operand.ty is not None and not is_bool(operand.ty):
                    self.error(135, f"'not' needs a boolean operand, found {T.type_name(operand.ty)}")
                    result = self.bad(line)
                else:
                    result = N.Unary("not", operand, operand.ty, line)
                    if isinstance(operand, N.Const):
                        result = N.Const(1 - operand.value, T.BOOLPTR, line)
            elif self.sy == "lbrack":
                result = self.set_constructor(fsys)
            elif self.sy == "nilsy":
                result = N.Const(0, T.NILPTR, line)
                self.insymbol()
            if self.sy not in fsys:
                self.error(6)
                self.skip(fsys | FACBEG)
        return result

    def factor_ident(self, fsys: Set[str]) -> N.Expr:
        line = self.tok.line
        lcp = self.searchid({KONST, VARS, FIELD, FUNC})
        scope = self.found_scope
        tok = self.tok
        self.insymbol()
        if lcp.klass == FUNC:
            e = self.call_function(fsys, lcp, tok)
            return e
        if lcp.klass == KONST:
            ty = lcp.idtype
            v = lcp.value
            return N.Const(v, ty, line)
        # variable or field
        if lcp.klass == FIELD:
            slot = scope.with_ref if scope is not None else None
            if slot is not None:
                base = N.Field(N.WithRef(slot, slot.expr.ty, line), lcp, lcp.idtype, line)
                base.is_tag = lcp.tagfield
                rec = slot.expr.ty
                base.packed = rec.packed if rec is not None else False
            else:
                base = N.VarRef(self.dummies[VARS], line)
        else:
            base = N.VarRef(lcp, line)
            self.note_use(lcp)
        if lcp.idtype is None and lcp.erroneous:
            base = self.bad(line)
            base.kind = "varbl"
        return self.selector(fsys, base)

    def note_modified(self, v: Ident) -> None:
        """A variable of an enclosing block is assigned from a nested routine."""
        if v.klass == VARS and 0 < v.vlev < self.level and not v.is_result:
            v.mod_in_proc = True

    def note_use(self, v: Ident) -> None:
        """Record that a variable is used from `cur_routine` (for nested-routine analysis)."""
        if v.klass == VARS and v.vlev != 0 and v.routine is not None and v.routine is not self.cur_routine:
            v.nonlocal_users += 1
            self.cur_routine.uses_nonlocals = True

    def set_constructor(self, fsys: Set[str]) -> N.Expr:
        line = self.tok.line
        self.insymbol()
        lsp = T.Type(T.POWER, T.SET_SIZE)
        items = []
        ok = True
        if self.sy == "rbrack":
            self.insymbol()
            return N.SetCtor(items, lsp, line)
        while True:
            lo = self.expression(fsys | {"comma", "range", "rbrack"})
            hi = None
            self.check_set_member(lsp, lo)
            if lo.ty is not None and not simple_scalar(lo.ty):
                ok = False
            if self.sy == "range":
                self.insymbol()
                hi = self.expression(fsys | {"comma", "rbrack"})
                self.check_set_member(lsp, hi)
            items.append((lo, hi))
            if self.sy != "comma":
                break
            self.insymbol()
        if self.sy == "rbrack":
            self.insymbol()
        else:
            self.error(12)
        if not ok:
            lsp = None
        return N.SetCtor(items, lsp, line)

    def check_set_member(self, lsp: T.Type, e: N.Expr) -> None:
        t = e.ty
        if t is None:
            return
        if T.host_type(t) is T.REALPTR:
            self.error(109, "set members cannot be real numbers")
            return
        if not simple_scalar(t):
            self.error(136, f"set members must be ordinal values, found {T.type_name(t)}")
            return
        h = T.host_type(t)
        if lsp.elset is None:
            lsp.elset = h
        elif not T.comptypes(lsp.elset, h):
            self.error(137, f"set members have different types ({T.type_name(lsp.elset)} and {T.type_name(h)})")

    # ------------------------------------------------------------ terms and expressions
    def term(self, fsys: Set[str]) -> N.Expr:
        left = self.factor(fsys | {"mulop"})
        while self.sy == "mulop":
            lop = self.op
            line = self.tok.line
            self.insymbol()
            right = self.factor(fsys | {"mulop"})
            left = self.arith(lop, left, right, line)
        return left

    def simple_expression(self, fsys: Set[str]) -> N.Expr:
        signed = None
        line = self.tok.line
        if self.sy == "addop" and self.op in ("plus", "minus"):
            signed = self.op
            self.insymbol()
        left = self.term(fsys | {"addop"})
        if signed:
            if not is_numeric(left.ty):
                self.error(134, f"a sign can only be applied to integers and reals, found {T.type_name(left.ty)}")
                left = self.bad(line)
            elif signed == "minus" and T.host_type(left.ty) in (T.UINTPTR, T.U64PTR, T.I64PTR) \
                    and isinstance(left, N.Const) and self.lex.real_bits == 64:
                # a constant that only a 64-bit type holds: -3000000000, -9223372036854775808
                value = -left.value
                if value < T.INT64_MIN:
                    self.error(203, f"the constant {value} does not fit in int64_t")
                    left = self.bad(line)
                else:
                    left = N.Const(value, T.INTPTR if -T.MAXINT <= value else T.I64PTR, line)
            elif signed == "minus" and T.host_type(left.ty) in (T.UINTPTR, T.U64PTR):
                self.error(134, f"a {T.type_name(T.host_type(left.ty))} value cannot be negated",
                           hint="subtract it from 0 in a signed expression, or convert it with ord() first"
                           if is_uint(left.ty) else "assign it to an int64_t variable first")
                left = self.bad(line)
            elif signed == "minus":
                h = T.REALPTR if is_real(left.ty) else T.host_type(left.ty)
                if isinstance(left, N.Const):
                    left = N.Const(-left.value, left.ty if is_real(left.ty) else h, line)
                else:
                    left = N.Unary("neg", left, h, line)
        while self.sy == "addop":
            lop = self.op
            line = self.tok.line
            self.insymbol()
            right = self.term(fsys | {"addop"})
            left = self.arith(lop, left, right, line)
        return left

    def arith(self, lop: str, l: N.Expr, r: N.Expr, line: int) -> N.Expr:
        """Type check and build an arithmetic, logical or set operation."""
        lt, rt = l.ty, r.ty
        if lt is None or rt is None:
            return self.bad(line)
        name = {"mul": "mul", "rdiv": "rdiv", "idiv": "idiv", "imod": "imod", "andop": "and",
                "plus": "add", "minus": "sub", "orop": "or"}[lop]
        sym = {"mul": "*", "rdiv": "/", "idiv": "div", "imod": "mod", "andop": "and", "plus": "+",
               "minus": "-", "orop": "or"}[lop]
        mode = None
        ty = None
        if lop in ("mul", "plus", "minus"):
            if is_int(lt) and is_int(rt):
                mode, ty = "int", T.INTPTR
            elif is_integral(lt) and is_integral(rt):
                l, r, ty = self.operand_host(l, r)
                mode = INT_MODE[ty]
            elif is_numeric(lt) and is_numeric(rt):
                mode, ty = "real", T.REALPTR
                l, r = self.to_real(l), self.to_real(r)
            elif lt.form == T.POWER and rt.form == T.POWER:
                if T.comptypes(lt, rt):
                    mode, ty = "set", lt if lt.elset is not None else rt
                else:
                    self.error(129, f"the operands of '{sym}' are sets of different types")
                    return self.bad(line)
        elif lop == "rdiv":
            if is_numeric(lt) and is_numeric(rt):
                mode, ty = "real", T.REALPTR
                l, r = self.to_real(l), self.to_real(r)
        elif lop in ("idiv", "imod"):
            if is_int(lt) and is_int(rt):
                mode, ty = "int", T.INTPTR
            elif is_integral(lt) and is_integral(rt):
                l, r, ty = self.operand_host(l, r)
                mode = INT_MODE[ty]
        elif lop in ("andop", "orop"):
            if is_bool(lt) and is_bool(rt):
                mode, ty = "bool", T.BOOLPTR
        if mode is None:
            self.error(134, f"operator '{sym}' cannot be applied to {T.type_name(lt)} and {T.type_name(rt)}",
                       hint=self.operator_hint(lop))
            return self.bad(line)
        return N.Binary(name, l, r, mode, ty, line)

    @staticmethod
    def operator_hint(lop: str) -> str:
        return {"idiv": "'div' works on integers; use '/' for real division",
                "imod": "'mod' works on integers only",
                "rdiv": "'/' works on integers and reals",
                "andop": "'and' works on boolean operands", "orop": "'or' works on boolean operands",
                "mul": "'*' works on integers (int8_t ... uint64_t), reals and sets",
                "plus": "'+' works on integers (int8_t ... uint64_t), reals and sets",
                "minus": "'-' works on integers (int8_t ... uint64_t), reals and sets"}.get(lop, "")

    def expression(self, fsys: Set[str]) -> N.Expr:
        """Parse an expression; the node records the line of the symbol that follows it."""
        e = self._expression(fsys)
        if e is not None:
            e.eline = self.tok.line
        return e

    def _expression(self, fsys: Set[str]) -> N.Expr:
        left = self.simple_expression(fsys | {"relop"})
        if self.sy != "relop":
            return left
        lop = self.op
        line = self.tok.line
        self.insymbol()
        right = self.simple_expression(fsys)
        lt, rt = left.ty, right.ty
        if lt is None or rt is None:
            return self.bad(line)
        names = {"ltop": "lt", "leop": "le", "gtop": "gt", "geop": "ge", "neop": "ne", "eqop": "eq", "inop": "in"}
        if lop == "inop":
            if rt.form == T.POWER:
                if rt.elset is None or T.comptypes(lt, rt.elset):
                    return N.Binary("in", left, right, "set", T.BOOLPTR, line)
                self.error(129, f"the element has type {T.type_name(lt)}, the set has members of type "
                           f"{T.type_name(rt.elset)}")
                return N.Expr(T.BOOLPTR, "expr", line)
            self.error(130, f"the right operand of 'in' must be a set, found {T.type_name(rt)}")
            return N.Expr(T.BOOLPTR, "expr", line)
        name = names[lop]
        if is_real(lt) and is_integral(rt):
            right = self.to_real(right)
            return N.Binary(name, left, right, "real", T.BOOLPTR, line)
        if is_integral(lt) and is_real(rt):
            left = self.to_real(left)
            return N.Binary(name, left, right, "real", T.BOOLPTR, line)
        if is_integral(lt) and is_integral(rt) and not (is_int(lt) and is_int(rt)):
            left, right, h = self.operand_host(left, right)
            return N.Binary(name, left, right, INT_MODE[h], T.BOOLPTR, line)
        if not (T.comptypes(lt, rt) or T.comptypes(rt, lt)):
            self.error(129, f"cannot compare {T.type_name(lt)} with {T.type_name(rt)}",
                       hint=self.operator_hint(lop) or "both sides of a comparison must have the same type")
            return self.bad(line)
        if lt.form in (T.SCALAR, T.SUBRANGE):
            mode = "real" if is_real(lt) else ("int" if is_int(lt) else "ord")
        elif lt.form == T.POINTER:
            mode = "ptr"
            if lop not in ("eqop", "neop"):
                self.error(131, "pointers can only be compared with '=' and '<>'")
                return self.bad(line)
        elif lt.form == T.POWER:
            mode = "set"
            if lop in ("ltop", "gtop"):
                self.error(132, "use '<=' or '>=' for the subset tests of sets")
                return self.bad(line)
        elif lt.form == T.ARRAYS:
            if not T.string_type(lt) and not (lt.conststr or rt.conststr):
                self.error(134, "only strings (packed arrays of char) can be compared")
                return self.bad(line)
            mode = "str"
        elif lt.form == T.FILES:
            self.error(133, "files cannot be compared")
            return self.bad(line)
        else:
            self.error(134, f"values of type {T.type_name(lt)} cannot be compared")
            return self.bad(line)
        return N.Binary(name, left, right, mode, T.BOOLPTR, line)

    # ------------------------------------------------------------ calls
    def call_function(self, fsys: Set[str], lcp: Ident, tok) -> N.Expr:
        line = tok.line
        if lcp.pfdeckind == "standard":
            return self.std_function(fsys, lcp, line)
        args = self.actual_parameters(fsys, lcp)
        return N.FuncCall(lcp, args, lcp.idtype, line)

    def actual_parameters(self, fsys: Set[str], lcp: Ident) -> List:
        """Parse the actual parameter list of a call and check it against the declaration."""
        params = lcp.pflist
        args: List = []
        idx = 0
        if self.sy == "lparent":
            while True:
                self.insymbol()
                if idx >= len(params):
                    self.error(126, f"'{lcp.text}' takes {len(params)} parameter{'s' if len(params) != 1 else ''}, "
                               f"but more are given")
                    self.expression(fsys | {"comma", "rparent"})
                else:
                    p = params[idx]
                    args.append(self.one_actual(fsys, lcp, p))
                idx += 1
                if self.sy not in fsys | {"comma", "rparent"}:
                    self.error(6)
                    self.skip(fsys | {"comma", "rparent"})
                if self.sy != "comma":
                    break
            if self.sy == "rparent":
                self.insymbol()
            else:
                self.error(4)
        if idx < len(params):
            self.error(126, f"'{lcp.text}' needs {len(params)} parameter{'s' if len(params) != 1 else ''}, "
                       f"but {idx} {'is' if idx == 1 else 'are'} given")
        return args

    def one_actual(self, fsys: Set[str], lcp: Ident, p: Ident):
        if p.klass in (PROC, FUNC):
            # procedural parameter: the actual must be a routine identifier
            if self.sy != "ident":
                self.error(2)
                self.skip(fsys | {"comma", "rparent"})
                return None
            a = self.searchid({p.klass})
            self.insymbol()
            if a.pfdeckind == "standard":
                self.error(164, f"the standard routine '{a.text}' cannot be passed as a parameter")
            elif a.externl:
                self.error(399, f"the external routine '{a.text}' cannot be passed as a parameter",
                           "call the external routine from a routine of the program and pass that one")
            elif not a.erroneous:
                self.check_congruent(p, a)
                if a.pfkind != "formal" and a.routine is not None:
                    a.routine.address_taken = True
            if self.sy not in fsys | {"comma", "rparent"}:
                self.error(6)
                self.skip(fsys | {"comma", "rparent"})
            return a
        e = self.expression(fsys | {"comma", "rparent"})
        lsp = p.idtype
        if e.ty is None or lsp is None:
            return e
        if p.vkind == "formal":
            if e.kind != "varbl":
                self.error(154, "a variable (var) parameter needs a variable, not an expression or constant",
                           hint="pass a variable, or declare the parameter without 'var'")
            elif not T.comptypes(lsp, e.ty) or (lsp is not e.ty and not self.same_var_type(lsp, e.ty)):
                self.error(199, f"the variable has type {T.type_name(e.ty)}, but the var parameter "
                           f"'{p.text}' has type {T.type_name(lsp)}")
            else:
                self.check_var_actual(e)
                if isinstance(e, N.VarRef):
                    self.note_modified(e.sym)
                if isinstance(e, N.VarRef) and e.sym.threat:
                    self.error(195, f"'{e.sym.text}' is the control variable of an enclosing for loop "
                               f"and must not be passed as a var parameter")
            return e
        if T.comptypes(lsp, e.ty):
            if lsp.form == T.FILES:
                self.error(121)
            return e
        if is_real(lsp) and is_integral(e.ty):
            return self.to_real(e)
        if is_integral(lsp) and is_integral(e.ty):
            return self.coerce(lsp, e)
        self.error(142, f"parameter '{p.text}' needs {T.type_name(lsp)}, but {T.type_name(e.ty)} is given",
                   hint="the type of an actual parameter must match the declaration")
        return e

    def same_var_type(self, a: T.Type, b: T.Type) -> bool:
        ha, hb = T.host_type(a), T.host_type(b)
        if a.form == T.SUBRANGE or b.form == T.SUBRANGE:
            return ha is hb and a.form == b.form and T.bounds(a) == T.bounds(b)
        return True

    def check_var_actual(self, e: N.Expr) -> None:
        if e.packed:
            self.error(197, "a component of a packed structure cannot be passed as a var parameter")
        elif getattr(e, "is_tag", False):
            self.error(198, "a tag field cannot be passed as a var parameter")

    def check_congruent(self, formal: Ident, actual: Ident) -> None:
        ok = len(formal.pflist) == len(actual.pflist)
        if ok:
            for fp, ap in zip(formal.pflist, actual.pflist):
                if fp.klass != ap.klass or fp.vkind != ap.vkind or not self.same_param_type(fp.idtype, ap.idtype):
                    ok = False
        if not ok:
            self.error(189, f"the parameter list of '{actual.text}' is not congruent with that of "
                       f"the parameter '{formal.text}'")
        elif formal.klass == FUNC and formal.idtype is not actual.idtype:
            self.error(128, f"the result type of '{actual.text}' differs from that of '{formal.text}'")

    @staticmethod
    def same_param_type(a, b) -> bool:
        return a is b or a is None or b is None
