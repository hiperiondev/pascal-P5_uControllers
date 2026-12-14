"""Calls of the standard procedures and functions of ISO 7185."""
from typing import List, Optional, Set

from . import nodes as N
from . import ptypes as T
from .parse_expr import ExprParser, is_bool, is_char, is_integral, is_numeric, is_real, simple_scalar
from .symtab import Ident


class StdParser(ExprParser):
    """Parses and type checks calls of predeclared routines."""

    # ------------------------------------------------------------ functions
    def std_function(self, fsys: Set[str], lcp: Ident, line: int) -> N.Expr:
        key = lcp.key
        arg: Optional[N.Expr] = None
        if key in ("eof", "eoln"):
            if self.sy == "lparent":
                self.insymbol()
                arg = self.expression(fsys | {"rparent"})
                self.close_paren()
            if arg is not None and arg.ty is not None:
                if arg.ty.form != T.FILES or arg.kind != "varbl" or (key == "eoln" and not T.is_text(arg.ty)):
                    self.error(125, f"'{key}' needs a {'text ' if key == 'eoln' else ''}file variable, "
                               f"found {T.type_name(arg.ty)}")
                    return self.bad(line)
            elif arg is not None:
                return self.bad(line)
            return N.StdFunc(key, [arg] if arg is not None else [], T.BOOLPTR, line)
        if self.sy == "lparent":
            self.insymbol()
            arg = self.expression(fsys | {"rparent"})
            if self.sy == "comma":
                self.error(126, f"standard function '{key}' takes exactly one parameter")
                while self.sy == "comma":
                    self.insymbol()
                    self.expression(fsys | {"rparent", "comma"})
        else:
            self.error(9, f"'{key}' must be followed by its parameter in parentheses")
            arg = self.expression(fsys | {"rparent"})
        t = arg.ty
        if t is None:
            self.close_paren()
            return self.bad(line)
        rt: Optional[T.Type] = None
        if key in ("abs", "sqr"):
            if is_integral(t):
                rt = T.host_type(t)
            elif is_real(t):
                rt = T.REALPTR
        elif key in ("trunc", "round"):
            if is_real(t):
                rt = T.INTPTR
        elif key == "ord":
            if simple_scalar(t) or (t.form == T.SCALAR and t is not T.REALPTR):
                rt = T.INTPTR
                arg = self.coerce(T.INTPTR, arg)
        elif key == "chr":
            if is_integral(t):
                rt = T.CHARPTR
                arg = self.coerce(T.INTPTR, arg)
        elif key == "odd":
            if is_integral(t):
                rt = T.BOOLPTR
        elif key in ("succ", "pred"):
            if simple_scalar(t):
                rt = t
        elif key in ("sin", "cos", "exp", "ln", "sqrt", "arctan"):
            if is_numeric(t):
                rt = T.REALPTR
                arg = self.to_real(arg)
        if rt is None:
            self.error(125, f"'{key}' cannot be applied to a value of type {T.type_name(t)}",
                       hint=self.std_func_hint(key))
            self.close_paren()
            return self.bad(line)
        self.close_paren()
        return N.StdFunc(key, [arg], rt, line)

    @staticmethod
    def std_func_hint(key: str) -> str:
        return {"abs": "abs takes an integer or a real", "sqr": "sqr takes an integer or a real",
                "trunc": "trunc takes a real", "round": "round takes a real",
                "ord": "ord takes an ordinal value (an integer type, char, boolean or enumeration)",
                "chr": "chr takes an integer", "odd": "odd takes an integer value (any of the integer types)",
                "succ": "succ takes an ordinal value", "pred": "pred takes an ordinal value"}.get(
                    key, "this function takes an integer or a real")

    def close_paren(self) -> None:
        if self.sy == "rparent":
            self.insymbol()
        else:
            self.error(4)

    # ------------------------------------------------------------ procedures
    def std_procedure(self, fsys: Set[str], lcp: Ident, line: int) -> N.Stmt:
        key = lcp.key
        if key in ("read", "readln"):
            return self.read_call(fsys, key, line)
        if key in ("write", "writeln"):
            return self.write_call(fsys, key, line)
        if key == "page":
            f = None
            if self.sy == "lparent":
                self.insymbol()
                f = self.expression(fsys | {"rparent"})
                self.check_text_file(f)
                self.close_paren()
            return N.StdProc("page", [f], line)
        if key in ("get", "put", "reset", "rewrite"):
            if self.sy != "lparent":
                self.error(9, f"'{key}' needs a file in parentheses")
                return N.StdProc(key, [None], line)
            self.insymbol()
            f = self.expression(fsys | {"rparent"})
            if f.ty is not None and (f.ty.form != T.FILES or f.kind != "varbl"):
                self.error(116, f"'{key}' needs a file variable, found {T.type_name(f.ty)}")
            self.close_paren()
            return N.StdProc(key, [f], line)
        if key in ("new", "dispose"):
            return self.new_dispose(fsys, key, line)
        if key in ("pack", "unpack"):
            return self.pack_call(fsys, key, line)
        self.error(399, f"standard procedure '{key}' is not supported")
        return N.Empty(line)

    def check_text_file(self, f: N.Expr) -> bool:
        if f.ty is not None and (f.ty.form != T.FILES or not T.is_text(f.ty)):
            self.error(116, f"a text file is required here, found {T.type_name(f.ty)}")
            return False
        return f.ty is not None

    def read_call(self, fsys: Set[str], key: str, line: int) -> N.Stmt:
        f: Optional[N.Expr] = None
        args: List[N.Expr] = []
        if self.sy != "lparent":
            if key == "read":
                self.error(116, "read needs at least one variable in parentheses")
            return N.StdProc(key, [None], line)
        self.insymbol()
        first = True
        textfile = True
        ftype: Optional[T.Type] = None
        while True:
            e = self.expression(fsys | {"comma", "rparent"})
            if first and e.ty is not None and e.ty.form == T.FILES:
                f = e
                ftype = e.ty
                textfile = T.is_text(e.ty)
                if e.kind != "varbl":
                    self.error(116, "the file must be a variable")
                if not textfile and key == "readln":
                    self.error(116, "readln is only allowed for text files")
            else:
                if e.ty is not None:
                    if e.kind != "varbl":
                        self.error(154, "read needs variables to store the values into")
                    elif ftype is not None and not textfile:
                        if not T.comptypes(ftype.filtype, e.ty):
                            self.error(129, f"cannot read a {T.type_name(ftype.filtype)} component "
                                       f"into a {T.type_name(e.ty)} variable")
                    elif not (is_integral(e.ty) or is_real(e.ty) or is_char(e.ty)):
                        self.error(116, f"read can only read integers (int8_t ... uint64_t), reals and chars, "
                                   f"not {T.type_name(e.ty)}")
                    else:
                        self.check_assignable_target(e)
                    if ftype is not None and not textfile:
                        self.check_assignable_target(e)
                args.append(e)
            first = False
            if self.sy != "comma":
                break
            self.insymbol()
        self.close_paren()
        if not args and key == "read" and f is not None:
            self.error(116, "read needs at least one variable")
        return N.StdProc(key, [f] + args, line)

    def check_assignable_target(self, e: N.Expr) -> None:
        """Reject writes to for-loop control variables (error 195)."""
        v = e
        if isinstance(v, N.VarRef):
            self.note_modified(v.sym)
        if isinstance(v, N.VarRef) and v.sym.threat:
            self.error(195, f"'{v.sym.text}' is the control variable of an enclosing for loop and must not be changed")

    def write_call(self, fsys: Set[str], key: str, line: int) -> N.Stmt:
        f: Optional[N.Expr] = None
        args: List[N.WriteArg] = []
        if self.sy != "lparent":
            if key == "write":
                self.error(116, "write needs at least one value in parentheses")
            return N.StdProc(key, [None], line)
        self.insymbol()
        first = True
        ftype: Optional[T.Type] = None
        while True:
            e = self.expression(fsys | {"comma", "colon", "rparent"})
            if first and e.ty is not None and e.ty.form == T.FILES:
                f = e
                ftype = e.ty
                if e.kind != "varbl":
                    self.error(116, "the file must be a variable")
                if not T.is_text(e.ty) and key == "writeln":
                    self.error(116, "writeln is only allowed for text files")
            else:
                wa = N.WriteArg(e)
                textfile = ftype is None or T.is_text(ftype)
                t = e.ty
                if t is not None:
                    if not textfile:
                        if is_integral(ftype.filtype) and is_integral(t):
                            # an integer of another width or signedness is converted, with a run-time check
                            wa.expr = self.coerce(ftype.filtype, e)
                        elif not T.comptypes(ftype.filtype, t):
                            self.error(129, f"cannot write a {T.type_name(t)} value to a file of "
                                       f"{T.type_name(ftype.filtype)}")
                    elif not (is_integral(t) or is_real(t) or is_char(t) or is_bool(t) or T.string_type(t)
                              or (t.form == T.ARRAYS and t.conststr)):
                        self.error(116, f"write cannot print a value of type {T.type_name(t)}",
                                   hint="write prints integers (int8_t ... uint64_t), reals, chars, booleans and strings "
                                   "(packed array [1..n] of char)")
                if self.sy == "colon":
                    self.insymbol()
                    wa.width = self.expression(fsys | {"comma", "colon", "rparent"})
                    if wa.width.ty is not None and not is_integral(wa.width.ty):
                        self.error(116, "the field width must be an integer")
                    elif wa.width.ty is not None:
                        wa.width = self.coerce(T.INTPTR, wa.width)
                    if self.sy == "colon":
                        self.insymbol()
                        wa.frac = self.expression(fsys | {"comma", "rparent"})
                        if wa.frac.ty is not None and not is_integral(wa.frac.ty):
                            self.error(116, "the number of fraction digits must be an integer")
                        elif wa.frac.ty is not None:
                            wa.frac = self.coerce(T.INTPTR, wa.frac)
                        if t is not None and not is_real(t):
                            self.error(124, "the second ':' field (fraction digits) is only allowed for reals")
                args.append(wa)
            first = False
            if self.sy != "comma":
                break
            self.insymbol()
        self.close_paren()
        return N.StdProc(key, [f] + args, line)

    def new_dispose(self, fsys: Set[str], key: str, line: int) -> N.Stmt:
        if self.sy != "lparent":
            self.error(9, f"'{key}' needs a pointer variable in parentheses")
            return N.StdProc(key, [None], line)
        self.insymbol()
        p = self.expression(fsys | {"comma", "rparent"})
        tags: List[N.Expr] = []
        if p.ty is not None:
            if p.ty.form != T.POINTER or (key == "new" and p.kind != "varbl"):
                self.error(116, f"'{key}' needs a pointer {'variable' if key == 'new' else 'value'}, "
                           f"found {T.type_name(p.ty)}")
        rec = p.ty.eltype if p.ty is not None and p.ty.form == T.POINTER else None
        cur = rec
        while self.sy == "comma":
            self.insymbol()
            c = self.constant(fsys | {"comma", "rparent"})
            lsp, value = c
            tag = cur.recvar if cur is not None and cur.form == T.RECORDS else None
            if cur is None or tag is None:
                if cur is not None:
                    self.error(158, "this record has no variant part")
            else:
                if lsp is not None and tag.tagtype is not None and not T.comptypes(tag.tagtype, lsp):
                    self.error(116, "the tag constant has the wrong type")
                else:
                    var = next((v for v in tag.variants if value in (v.varval or [])), None)
                    if var is None:
                        self.error(158, f"the record has no variant for the tag value {value}")
                        cur = None
                    else:
                        tags.append(N.Const(value, lsp, line))
                        cur = self.variant_record(var, cur)
        self.close_paren()
        return N.StdProc(key, [p] + tags, line)

    def variant_record(self, var: T.Type, rec: T.Type) -> Optional[T.Type]:
        """Record-like view of a variant used for nested tag constants (None when it has no variants)."""
        sub = var.subvar
        if sub is None:
            return None
        r = T.Type(T.RECORDS, 1)
        r.recvar = sub
        return r

    def pack_call(self, fsys: Set[str], key: str, line: int) -> N.Stmt:
        if self.sy != "lparent":
            self.error(9, f"'{key}' needs three parameters in parentheses")
            return N.StdProc(key, [], line)
        self.insymbol()
        args: List[N.Expr] = []
        while True:
            args.append(self.expression(fsys | {"comma", "rparent"}))
            if self.sy != "comma":
                break
            self.insymbol()
        if len(args) != 3:
            self.error(126, f"'{key}' takes three parameters")
            self.close_paren()
            return N.StdProc(key, args, line)
        a, i, z = (args[0], args[1], args[2]) if key == "pack" else (args[1], args[2], args[0])
        if None not in (a.ty, i.ty, z.ty):
            ok = (a.ty.form == T.ARRAYS and z.ty.form == T.ARRAYS
                  and T.comptypes(a.ty.aeltype, z.ty.aeltype) and T.comptypes(i.ty, a.ty.inxtype))
            if not ok:
                self.error(116, f"'{key}' needs an array, an index and a packed array of the same "
                           f"component type")
        self.close_paren()
        return N.StdProc(key, args, line)
