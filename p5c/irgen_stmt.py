"""Statement translation."""
from typing import Callable, Optional

from . import nodes as N
from . import ptypes as T
from .irgen_base import INT_DEFAULT, wrap32
from .irgen_expr import ExprGen
from .ir import LabelArg
from .layout import SET_CELLS, cells, field_offset, file_cells, is_aggregate, is_real, is_set
from .vmisa import TRAP

# Up to this many cells a record, array or set component of a file is moved by straight-line code.
STRAIGHT_CELLS = 6


class StmtGen(ExprGen):
    """Generates code for statements."""

    def gen_stmt(self, s: N.Stmt) -> None:
        self.set_line(s)
        m = getattr(self, "st_" + type(s).__name__, None)
        if m is None:
            raise self.unsupported(f"statement {type(s).__name__} is not supported")
        mark = self.frame_next
        m(s)
        # the temporary cells of the statement are dead once it has run (each one is written before it is read), so the
        # next statement reuses them: the frame of a routine, which is memory of the microcontroller for as long as the
        # routine is active, only holds the temporaries of the deepest nesting
        self.frame_next = mark

    # ---------------------------------------------------------------- simple statements
    def st_Empty(self, s) -> None:
        pass

    def st_Compound(self, s: N.Compound) -> None:
        for x in s.stmts:
            self.gen_stmt(x)

    def st_ProcCall(self, s: N.ProcCall) -> None:
        self.after_call(self.gen_call(s.sym, s.args, s.line))

    def store_to(self, target: N.Expr, value: Callable[[], None]) -> None:
        """Store the value produced by `value()` into a scalar or set designator."""
        if isinstance(target, N.FileBuf) and not (is_set(target.ty) or is_aggregate(target.ty)):
            self.gen_file(target.base)
            value()
            self.ffi("FBSET")
            return
        if is_set(target.ty):
            self.gen_addr(target)
            value()
            self.ffi("SETST", 0)
            return
        if isinstance(target, N.VarRef) and target.sym.vkind != "formal":
            value()
            self.ffi("STV", self.loc(target.sym))
            return
        if isinstance(target, N.Field) and target.fld.tagfield and target.base.ty.recvar is not None:
            rec = target.base.ty
            vs, ve = self.tag_span(rec, target.fld)
            self.gen_addr(target.base)
            value()
            self.ffi("TAGSET", self.module.table(field_offset(rec, target.fld.name), vs, ve,
                                                 *self.variant_groups(rec.recvar)))
            return
        if isinstance(target, N.Field) and target.fld.variant is not None:
            rec = target.base.ty
            vs, ve = self.variant_span(rec)
            members = [f for f in rec.field_order if f.variant is target.fld.variant]
            fs = min(field_offset(rec, f.name) for f in members)
            fe = max(field_offset(rec, f.name) + cells(f.idtype) for f in members)
            self.gen_addr(target.base)
            self.ffi("VWCHK", self.module.table(vs, ve, fs, fe))
        self.gen_addr(target)
        value()
        self.ffi("STI", 0)

    @staticmethod
    def variant_groups(tag: T.Type):
        """(lowest tag value, count, group of each value...): values that select the same variant share a
        group number, and 0 stands for a value that no variant names. The table is empty (count 0) when
        the tag type is too large to list."""
        b = T.bounds(tag.tagtype) if tag.tagtype is not None else None
        if b is None or b[1] - b[0] >= 4096:
            return (0, 0)
        groups = [0] * (b[1] - b[0] + 1)
        for n, var in enumerate(tag.variants, 1):
            for v in var.varval or []:
                if b[0] <= v <= b[1]:
                    groups[v - b[0]] = n
        return (b[0], len(groups), *groups)

    def tag_span(self, rec: T.Type, tagfield) -> tuple:
        """Offsets (start, end) of the cells of the variants that the tag field `tagfield` selects."""
        pending = [rec.recvar]
        while pending:
            tag = pending.pop()
            if tag is None:
                continue
            if tag.tagfieldp is tagfield:
                names = [n for v in tag.variants for n in v.fields]
                if not names:
                    return 0, 0
                return (min(field_offset(rec, n) for n in names),
                        max(field_offset(rec, n) + cells(rec.fields[n].idtype) for n in names))
            pending.extend(v.subvar for v in tag.variants)
        return self.variant_span(rec)

    def variant_span(self, rec: T.Type):
        """Offsets (start, end) of the cells that belong to the variant part of a record."""
        members = [f for f in rec.field_order if f.variant is not None]
        if not members:
            return 0, 0
        return (min(field_offset(rec, f.name) for f in members),
                max(field_offset(rec, f.name) + cells(f.idtype) for f in members))

    def st_Assign(self, s: N.Assign) -> None:
        t, v = s.target, s.value
        if is_aggregate(t.ty):
            self.assign_aggregate(t, v)
            return
        if is_set(t.ty):
            def val():
                self.gen_expr(v)
                el = t.ty.elset
                b = T.bounds(el) if el is not None else None
                if b is not None and el.form == T.SUBRANGE:
                    self.ffi("SETCHK", self.module.table(b[0], b[1]))
            self.store_to(t, val)
            return

        def val():
            self.gen_operand(v, is_real(t.ty))
            self.check_value(t.ty, v)
        self.store_to(t, val)

    def assign_aggregate(self, t: N.Expr, v: N.Expr) -> None:
        if isinstance(v, N.Const) and isinstance(v.value, str):
            for i, ch in enumerate(v.value):
                self.gen_addr(t)
                self.iconst(ord(ch))
                self.ffi("STI", i)
            return
        self.gen_addr(t)
        self.gen_addr(v)
        saved = self.line
        if isinstance(t, N.Deref):
            self.line = t.line or saved
        self.ffi("COPY", cells(t.ty))
        self.line = saved

    # ---------------------------------------------------------------- control flow
    def st_If(self, s: N.If) -> None:
        else_l, end_l = self.new_label("else"), self.new_label("endif")
        self.set_line(s.cond)
        self.gen_bool(s.cond)
        self.emit("jz", else_l if s.els is not None else end_l)
        self.gen_stmt(s.then)
        if s.els is not None:
            self.emit("jmp", end_l)
            self.place(else_l)
            self.gen_stmt(s.els)
        self.place(end_l)

    def st_While(self, s: N.While) -> None:
        top, end = self.new_label("while"), self.new_label("wend")
        # the condition is tested before the first iteration and again at the bottom of the loop, so that one
        # iteration is a single basic block (the bottom test jumps back when the condition holds)
        self.set_line(s.cond)
        self.gen_bool(s.cond)
        self.emit("jz", end)
        self.place(top)
        self.gen_stmt(s.body)
        self.set_line(s.cond)
        self.gen_bool(s.cond)
        self.vm("NOT")
        self.emit("jz", top)
        self.place(end)

    def st_Repeat(self, s: N.Repeat) -> None:
        top = self.new_label("repeat")
        self.place(top)
        for x in s.body:
            self.gen_stmt(x)
        self.set_line(s.cond)
        self.gen_bool(s.cond)
        self.emit("jz", top)

    def st_For(self, s: N.For) -> None:
        v = s.var
        if v is None:
            return
        if not isinstance(v, N.VarRef) or v.sym.vkind == "formal":
            raise self.unsupported("the control variable of a for statement must be a variable of its block")
        end, top = self.new_label("fend"), self.new_label("ftop")
        start = self.static_value(s.start, v.ty)
        stop = self.static_value(s.stop, v.ty)
        # the loop counts with signed comparisons, so the bounds of a uint32 variable must not exceed maxint
        unsigned = T.host_type(v.ty) is T.UINTPTR
        start = None if unsigned and start is not None and start > T.MAXINT else start
        stop = None if unsigned and stop is not None and stop > T.MAXINT else stop
        # A bound that is not a constant is evaluated once and kept in a temporary cell.
        t0 = t1 = None
        self.set_line(s.start)
        if start is None:
            t0 = self.new_temp()
            self.gen_expr(s.start)
            self.check_value(v.ty, s.start)
            self.check_loop_bound(unsigned)
            self.ffi("STV", t0)
        self.set_line(s.stop)
        if stop is None:
            t1 = self.new_temp()
            self.gen_expr(s.stop)
            self.check_value(v.ty, s.stop)
            self.check_loop_bound(unsigned)
            self.ffi("STV", t1)

        def push_start() -> None:
            self.iconst(start) if start is not None else self.ffi("LDV", t0)

        def push_stop() -> None:
            self.iconst(stop) if stop is not None else self.ffi("LDV", t1)

        # the loop is skipped when the first value already passes the limit
        if start is not None and stop is not None:
            if (start < stop) if s.down else (start > stop):
                self.emit("jmp", end)
        else:
            push_start()
            push_stop()
            self.vm("GTE" if s.down else "LTE")
            self.emit("jz", end)
        self.store_to(v, push_start)
        self.place(top)
        self.gen_stmt(s.body)
        self.set_line(s.stop)
        self.ffi("FORNEXT", self.module.table(self.loc(v.sym), 1 if stop is None else 0,
                                              (t1 if stop is None else stop), -1 if s.down else 1))
        self.emit("jz", top)
        self.place(end)
        # the control variable is undefined after the loop
        self.ffi("UNDEFV", self.loc(v.sym))

    def check_loop_bound(self, unsigned: bool) -> None:
        """A bound of the loop of a uint32 variable must lie in 0..maxint."""
        if unsigned:
            self.ffi("CHK", self.module.table(0, T.MAXINT, TRAP["RANGE"]))

    def static_value(self, e: N.Expr, target: Optional[T.Type]) -> Optional[int]:
        """The value of a constant ordinal expression that needs no run-time check, else None."""
        value = self.const_int(e)
        if value is None:
            return None
        tb = T.bounds(target) if target is not None and target.form == T.SUBRANGE else None
        if tb is not None and not tb[0] <= value <= tb[1]:
            return None
        return value

    def st_Case(self, s: N.Case) -> None:
        tmp = self.new_temp()
        end, other = self.new_label("cend"), self.new_label("cother")
        self.set_line(s.sel)
        self.gen_expr(s.sel)
        self.ffi("STV", tmp)
        arm_labels = [self.new_label("arm") for _ in s.arms]
        targets = sorted((wrap32(value), lab) for (labels, _), lab in zip(s.arms, arm_labels) for value in labels)

        def compare(items) -> None:
            for value, lab in items:
                self.ffi("LDV", tmp)
                self.iconst(value)
                self.vm("EQU")
                self.vm("NOT")
                self.emit("jz", lab)
            self.emit("jmp", other)

        def search(items) -> None:
            # a binary search keeps the number of tests per selection logarithmic
            if len(items) <= 4:
                compare(items)
                return
            mid = len(items) // 2
            upper = self.new_label("csplit")
            self.ffi("LDV", tmp)
            self.iconst(items[mid][0])
            self.vm("LT")
            self.emit("jz", upper)
            search(items[:mid])
            self.place(upper)
            search(items[mid:])

        search(targets)
        self.place(other)
        if s.default is None:
            self.ffi("TRAP", TRAP["RANGE"], getattr(s, "end_line", self.line))
        else:
            self.gen_stmt(s.default)
        self.emit("jmp", end)
        for (_, body), lab in zip(s.arms, arm_labels):
            self.place(lab)
            self.gen_stmt(body)
            self.emit("jmp", end)
        self.place(end)

    def label_for(self, info) -> str:
        if info not in self.goto_labels:
            self.goto_labels[info] = self.new_label("user" + str(info.name))
        return self.goto_labels[info]

    def st_Goto(self, s: N.Goto) -> None:
        info = s.info
        if info is None:
            return
        owner = getattr(info, "owner_routine", None)
        if owner is not None and owner is not self.routine:
            # the label belongs to an enclosing routine: leave the frames of the routines in between
            self.ffi("GOTOX", LabelArg(self.label_for(info), self.routine.level - owner.level))
            return
        self.emit("jmp", self.label_for(info))

    def st_Labeled(self, s: N.Labeled) -> None:
        if s.info is not None:
            self.place(self.label_for(s.info))
            # a goto may have left `with` statements: release the records of the ones that are not open here
            self.ffi("WITHRESET", self.with_depth)
        self.gen_stmt(s.stmt)

    def st_With(self, s: N.With) -> None:
        for slot in s.slots:
            self.gen_addr(slot.expr)
            self.ffi("WITHREF")
            self.ffi("STV", slot.off)
        self.with_depth += len(s.slots)
        self.gen_stmt(s.body)
        self.with_depth -= len(s.slots)
        self.ffi("WITHEND", len(s.slots))

    # ---------------------------------------------------------------- standard procedures
    def st_StdProc(self, s: N.StdProc) -> None:
        n = s.name
        last = [a.expr if isinstance(a, N.WriteArg) else a for a in s.args if a is not None]
        last = [a for a in last if getattr(a, "eline", 0)]
        if last:
            self.set_line(last[-1])
        if n in ("write", "writeln"):
            self.std_write(s)
        elif n in ("read", "readln"):
            self.std_read(s)
        elif n in ("get", "put", "reset", "rewrite", "page"):
            self.gen_file(s.args[0])
            self.ffi(n.upper())
        elif n == "new":
            p = s.args[0]
            size = cells(p.ty.eltype)
            tags = [t.value for t in s.args[1:]]
            if tags:
                pairs = self.tag_cells(p.ty.eltype, tags)
                tab = self.module.table(size, len(tags), *pairs)
                self.store_to(p, lambda: self.ffi("NEWT", tab))
            else:
                self.store_to(p, lambda: self.ffi("NEW", size))
            # create the file objects held by the new variable
            handles: list = []
            file_cells(p.ty.eltype, 0, handles)
            for off, esize in handles:
                self.gen_expr(p)
                if off:
                    self.ffi("ADDO", off)
                self.ffi("FINIT", esize)
        elif n == "dispose":
            self.gen_expr(s.args[0])
            tags = [t.value for t in s.args[1:]]
            if tags:
                pt = s.args[0].ty
                reps = self.tag_variants(pt.eltype, tags) if pt is not None and pt.eltype is not None else tags
                self.ffi("DISPT", self.module.table(len(reps), *reps))
            else:
                self.ffi("DISPOSE")
        elif n in ("pack", "unpack"):
            self.std_pack(s)
        else:
            raise self.unsupported(f"standard procedure '{n}' is not supported")

    def tag_cells(self, rec: T.Type, tags) -> list:
        """(offset of the tag field, value, variant) of every explicit tag of `new(p, c1, c2, ...)`.

        The variant is the lowest tag value that selects the same variant as `value`: allocation and
        disposal agree when their tags select the same variants."""
        out = []
        tag = rec.recvar
        for value in tags:
            if tag is None:
                break
            off = field_offset(rec, tag.tagfieldp.name) if tag.tagfieldp is not None else -1
            var = next((v for v in tag.variants if value in (v.varval or [])), None)
            out.extend([off, value, min(var.varval) if var is not None else value])
            tag = var.subvar if var is not None else None
        return out

    def tag_variants(self, rec: T.Type, tags) -> list:
        """The variant of every tag of `dispose(p, c1, c2, ...)` (see tag_cells)."""
        return self.tag_cells(rec, tags)[2::3]

    def std_pack(self, s: N.StdProc) -> None:
        if s.name == "pack":
            a, i, z = s.args
        else:
            z, a, i = s.args
        ab, zb = T.bounds(a.ty.inxtype), T.bounds(z.ty.inxtype)
        tab = self.module.table(ab[0], ab[1], zb[0], zb[1], cells(a.ty.aeltype))
        if s.name == "pack":
            self.gen_addr(a)
            self.gen_expr(i)
            self.gen_addr(z)
            self.ffi("PACK", tab)
        else:
            self.gen_addr(z)
            self.gen_addr(a)
            self.gen_expr(i)
            self.ffi("UNPACK", tab)

    def std_write(self, s: N.StdProc) -> None:
        f = s.args[0]
        textfile = f is None or T.is_text(f.ty)
        self.out_file = f
        for wa in s.args[1:]:
            e = wa.expr
            self.set_line(wa.frac or wa.width or e)
            if not textfile:
                self.write_typed(f, e)
                continue
            self.write_value(f, wa)
        if s.name == "writeln":
            self.gen_file(f, 1)
            self.ffi("WR_NL")

    # ---------------------------------------------------------------- typed files
    def multi_cell(self, t: Optional[T.Type]) -> bool:
        """True for a file component that is held in several cells: a record, an array or a set."""
        return is_aggregate(t) or is_set(t)

    def write_typed(self, f: N.Expr, e: N.Expr) -> None:
        """write(f, e) for a typed file: one component goes to the end of the file."""
        et = f.ty.filtype
        if self.multi_cell(et):
            self.put_cells(f, e, cells(et))
            return
        self.gen_file(f, 1)
        self.gen_operand(e, is_real(et))
        self.check_value(et, e)
        self.ffi("FILEPUT")

    def read_typed(self, f: Optional[N.Expr], target: N.Expr) -> None:
        """read(f, target) for a typed file: one component is moved into the variable."""
        et = f.ty.filtype
        if self.multi_cell(et):
            self.get_cells(f, target, cells(et))
            return

        def val() -> None:
            self.gen_file(f)
            self.ffi("FILEGET")
            tab = self.range_table(target.ty, TRAP["READRANGE"])
            if tab is not None:
                self.ffi("CHK", tab)
        self.store_to(target, val)

    def cell_address(self, e: N.Expr) -> int:
        """Evaluate the address of the cells of `e` once and keep it in a temporary; returns the temporary.

        A set value that is not held in a variable (a constructor or a set operation) is first stored in
        temporary cells, which then hold the cells to move."""
        if is_set(e.ty) and e.kind != "varbl":
            first = self.new_temp()
            for _ in range(SET_CELLS - 1):
                self.new_temp()
            self.ffi("AV", first)
            self.gen_expr(e)
            self.ffi("SETST", 0)
            self.ffi("AV", first)
        else:
            self.gen_addr(e)
        tmp = self.new_temp()
        self.ffi("STV", tmp)
        return tmp

    def cell_loop(self, count: int, body: Callable[[Callable[[], None]], None], addr: int) -> None:
        """Run `body` once per cell. `body` receives a function that pushes the address of the cell.

        Few cells are handled by straight-line code, more by a loop on a temporary counter."""
        if count <= STRAIGHT_CELLS:
            for k in range(count):
                def push_cell(k=k) -> None:
                    self.ffi("LDV", addr)
                    if k:
                        self.iconst(k)
                        self.ffi("ADDC")
                body(push_cell)
            return
        counter = self.new_temp()
        top, end = self.new_label("cells"), self.new_label("cellsend")
        self.iconst(0)
        self.ffi("STV", counter)
        self.place(top)
        self.ffi("LDV", counter)
        self.iconst(count)
        self.vm("LT")
        self.emit("jz", end)

        def push_cell() -> None:
            self.ffi("LDV", addr)
            self.ffi("LDV", counter)
            self.ffi("ADDC")
        body(push_cell)
        self.ffi("LDV", counter)
        self.iconst(1)
        self.ffi("ADDC")
        self.ffi("STV", counter)
        self.emit("jmp", top)
        self.place(end)

    def put_cells(self, f: N.Expr, e: N.Expr, count: int) -> None:
        """Append the `count` cells of the value `e` to the typed file `f`.

        The cells are read without the definedness check: writing a component that is only partly
        assigned is not an error of the writer."""
        if isinstance(e, N.Const) and isinstance(e.value, str):
            for ch in e.value:
                self.gen_file(f, 1)
                self.iconst(ord(ch))
                self.ffi("FILEPUT")
            return
        addr = self.cell_address(e)

        def body(push_cell: Callable[[], None]) -> None:
            self.gen_file(f, 1)
            push_cell()
            self.ffi("LDIU", 0)
            self.ffi("FILEPUT")
        self.cell_loop(count, body, addr)

    def get_cells(self, f: N.Expr, target: N.Expr, count: int) -> None:
        """Move the next component of the typed file `f` into the `count` cells of `target`."""
        addr = self.cell_address(target)

        def body(push_cell: Callable[[], None]) -> None:
            push_cell()
            self.gen_file(f)
            self.ffi("FILEGET")
            self.ffi("STI", 0)
        self.cell_loop(count, body, addr)

    def write_value(self, f, wa: N.WriteArg) -> None:
        e = wa.expr
        t = e.ty

        def width():
            if wa.width is not None:
                self.gen_expr(wa.width)
            else:
                self.iconst(INT_DEFAULT)
        if isinstance(e, N.Const) and isinstance(e.value, str):
            self.gen_file(f, 1)
            width()
            self.ffi("WR_STR", self.module.string(e.value))
        elif t is not None and t.form == T.ARRAYS and t.aeltype is T.CHARPTR:
            self.gen_file(f, 1)
            self.gen_addr(e)
            width()
            b = T.bounds(t.inxtype)
            self.ffi("WR_ARR", b[1] - b[0] + 1)
        elif is_real(t):
            self.gen_file(f, 1)
            self.gen_expr(e)
            width()
            if wa.frac is not None:
                self.gen_expr(wa.frac)
            else:
                self.iconst(INT_DEFAULT)
            self.ffi("WR_REAL")
        else:
            h = T.host_type(t)
            self.gen_file(f, 1)
            self.gen_expr(e)
            width()
            if h is T.I64PTR or h is T.U64PTR:
                self.ffi("WR_LONG", 1 if h is T.U64PTR else 0)
            else:
                self.ffi("WR_CHAR" if h is T.CHARPTR else "WR_BOOL" if h is T.BOOLPTR
                         else "WR_UINT" if h is T.UINTPTR else "WR_INT")

    def std_read(self, s: N.StdProc) -> None:
        f = s.args[0]
        textfile = f is None or T.is_text(f.ty)
        for v in s.args[1:]:
            h = T.host_type(v.ty)
            self.set_line(v)
            if textfile:
                svc = ("RD_REAL" if h is T.REALPTR else "RD_CHAR" if h is T.CHARPTR
                       else "RD_UINT" if h is T.UINTPTR else "RD_INT")

                wide = h is T.I64PTR or h is T.U64PTR
                if wide:
                    svc = "RD_LONG"

                def val(svc=svc, v=v, wide=wide, h=h):
                    self.gen_file(f)
                    self.ffi(svc, 1 if h is T.U64PTR else 0) if wide else self.ffi(svc)
                    tab = self.range_table(v.ty, TRAP["READRANGE"])
                    if tab is not None:
                        self.ffi("CHK", tab)
            else:
                self.read_typed(f, v)
                continue
            self.store_to(v, val)
        if s.name == "readln":
            self.gen_file(f)
            self.ffi("RD_LN")
