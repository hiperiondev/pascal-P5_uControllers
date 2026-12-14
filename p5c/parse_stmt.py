"""Statements."""
from typing import List, Optional, Set

from . import nodes as N
from . import ptypes as T
from .parse_expr import is_int, is_integral, is_real, simple_scalar
from .parse_std import StdParser
from .parser_base import STATBEG
from .symtab import FIELD, FUNC, KONST, PROC, VARS, WITH, Ident, Scope

# Spellings that introduce the default clause of a case statement (identifiers, not reserved words).
DEFAULT_WORDS = frozenset({"otherwise", "default"})


class StmtParser(StdParser):
    """Statement grammar with the error recovery of the reference compiler."""

    # ------------------------------------------------------------ labels
    def find_label(self, name: str):
        """Label declared in the current block or in an enclosing one."""
        for sc in reversed(self.scopes):
            info = sc.labels.get(name)
            if info is not None:
                return info
        return None

    def implicit_label(self, name: str):
        """A label that was used without declaration is entered so that it is reported only once."""
        from .symtab import LabelInfo
        info = LabelInfo(name, self.tok.line, self.level)
        info.owner_routine = self.cur_routine
        info.line_defined = 0
        info.implicit = True
        self.block_scope().labels[name] = info
        return info

    def define_label(self, name: str):
        info = self.block_scope().labels.get(name)
        if info is None:
            self.error(167, f"label {name} was not declared in the 'label' part of this block",
                       hint="declare the label with 'label " + name + ";' at the start of the block that contains it")
            self.implicit_label(name)
            return None
        if info.defined:
            self.error(165, f"label {name} is defined twice (first on line {info.line_defined})")
            return info
        info.defined = True
        info.line_defined = self.tok.line
        info.def_stack = tuple(self.stmt_stack)
        info.owner_routine = self.cur_routine
        if not info.implicit:
            for gline, gstack, groutine in info.gotos:
                self.check_forward_goto(info, gline, gstack, groutine)
        info.gotos = []
        return info

    def check_forward_goto(self, info, gline: int, gstack: tuple, groutine) -> None:
        """A goto that precedes its label: errors are reported at the label (184, 186)."""
        if groutine is not info.owner_routine:
            if len(info.def_stack) != 1:
                self.error(184, f"label {info.name} is inside a structured statement; a goto from a nested "
                           f"procedure can only reach a label at the outermost level of the block")
            return
        ds = info.def_stack
        if gstack[:len(ds)] != ds:
            self.error(186, f"label {info.name} is not in a statement that encloses the goto on line {gline}",
                       hint="a goto may only jump to a label of the same or of an enclosing statement sequence")

    def check_backward_goto(self, info, gstack: tuple, groutine) -> None:
        """A goto to a label that is already defined (errors 184, 185)."""
        if groutine is not info.owner_routine:
            if len(info.def_stack) != 1:
                self.error(184, f"label {info.name} is inside a structured statement; a goto from a nested "
                           f"procedure can only reach a label at the outermost level of the block")
            return
        ds = info.def_stack
        if gstack[:len(ds)] != ds:
            self.error(185, f"label {info.name} is inside a statement that does not enclose this goto",
                       hint="a goto cannot jump into a structured statement")

    # ------------------------------------------------------------ statement
    def statement(self, fsys: Set[str]) -> N.Stmt:
        label_info = None
        label_name = None
        if self.sy == "intconst":
            label_name = str(self.tok.val)
            label_info = self.define_label(label_name)
            self.insymbol()
            if self.sy == "colon":
                self.insymbol()
            else:
                self.error(5)
        if self.sy not in fsys | {"ident"}:
            self.perror(6, fsys | {"ident"}, fsys)
        stmt: N.Stmt = N.Empty(self.tok.line)
        if self.sy in STATBEG | {"ident"}:
            line = self.tok.line
            if self.sy == "ident":
                stmt = self.ident_statement(fsys)
            elif self.sy == "beginsy":
                self.insymbol()
                stmt = self.compound_statement(fsys, line)
            elif self.sy == "gotosy":
                stmt = self.goto_statement(fsys)
            elif self.sy == "ifsy":
                stmt = self.if_statement(fsys)
            elif self.sy == "casesy":
                stmt = self.case_statement(fsys)
            elif self.sy == "whilesy":
                stmt = self.while_statement(fsys)
            elif self.sy == "repeatsy":
                stmt = self.repeat_statement(fsys)
            elif self.sy == "forsy":
                stmt = self.for_statement(fsys)
            elif self.sy == "withsy":
                stmt = self.with_statement(fsys)
            if self.sy not in {"semicolon", "endsy", "elsesy", "untilsy"}:
                self.error(6)
                self.skip(fsys)
        # The reference compiler stamps the code of a statement with the line of the symbol
        # that follows it, which is the line a run-time error is reported on.
        stmt.eline = self.tok.line
        if label_name is not None:
            n = N.Labeled(label_name, stmt, stmt.line)
            n.info = label_info
            return n
        return stmt

    def ident_statement(self, fsys: Set[str]) -> N.Stmt:
        line = self.tok.line
        lcp = self.searchid({VARS, FIELD, FUNC, PROC})
        scope = self.found_scope
        tok = self.tok
        self.insymbol()
        if lcp.klass == PROC:
            return self.call_procedure(fsys, lcp, line)
        if lcp.klass == FUNC:
            target = self.function_result_target(lcp, tok)
        elif lcp.klass == FIELD:
            slot = scope.with_ref if scope is not None else None
            if slot is not None:
                target = N.Field(N.WithRef(slot, slot.expr.ty, line), lcp, lcp.idtype, line)
                target.is_tag = lcp.tagfield
                rec = slot.expr.ty
                target.packed = rec.packed if rec is not None else False
            else:
                target = self.bad(line)
                target.kind = "varbl"
        else:
            target = N.VarRef(lcp, line)
            self.note_use(lcp)
            if lcp.erroneous:
                target = self.bad(line)
                target.kind = "varbl"
        target = self.selector(fsys | {"becomes"}, target)
        if isinstance(target, N.VarRef):
            self.note_modified(target.sym)
        if isinstance(target, N.VarRef) and target.sym.threat:
            self.error(195, f"'{target.sym.text}' is the control variable of an enclosing for loop "
                       f"and must not be assigned")
        if self.sy == "becomes":
            if getattr(target, "indexed_nonarray", False):
                self.error(400, "the address of an indexed non-array variable cannot be formed")
            self.insymbol()
            value = self.expression(fsys)
            return self.make_assignment(target, value, line)
        self.error(51)
        return N.Empty(line)

    def function_result_target(self, lcp: Ident, tok) -> N.Expr:
        """Target of an assignment to a function identifier. ISO 7185 6.8.2.2 allows it anywhere in the
        block of the function, nested routines included."""
        line = tok.line
        if lcp.pfdeckind == "standard":
            self.error(150, f"'{lcp.text}' is a standard function; it cannot be assigned to", tok=tok)
        elif lcp.pfkind == "formal":
            self.error(151, f"'{lcp.text}' is a function parameter; it cannot be assigned to", tok=tok)
        else:
            rt = self.cur_routine
            while rt is not None and rt.sym is not lcp:
                rt = rt.parent
            if rt is None or rt.result is None:
                self.error(177, f"'{lcp.text}' can only be assigned inside the body of the function itself", tok=tok)
            else:
                lcp.assigned_result = True
                return N.VarRef(rt.result, line)
        e = self.bad(line)
        e.kind = "varbl"
        return e

    def make_assignment(self, target: N.Expr, value: N.Expr, line: int) -> N.Stmt:
        lt, rt = target.ty, value.ty
        if lt is None or rt is None:
            return N.Empty(line)
        if T.comptypes(lt, rt):
            if lt.form == T.FILES:
                self.error(146, "files cannot be assigned")
                return N.Empty(line)
            return N.Assign(target, value, line)
        if is_real(lt) and is_integral(rt):
            return N.Assign(target, self.to_real(value), line)
        if is_integral(lt) and is_integral(rt):
            return N.Assign(target, self.coerce(lt, value), line)
        self.error(129, f"cannot assign a value of type {T.type_name(rt)} to a variable of type "
                   f"{T.type_name(lt)}", hint=self.assign_hint(lt, rt))
        return N.Empty(line)

    @staticmethod
    def assign_hint(lt: T.Type, rt: T.Type) -> str:
        if is_int(lt) and is_real(rt):
            return "use trunc() or round() to convert a real to an integer"
        return "the expression must have the type of the variable (integers may be assigned to reals)"

    def call_procedure(self, fsys: Set[str], lcp: Ident, line: int) -> N.Stmt:
        if lcp.pfdeckind == "standard":
            return self.std_procedure(fsys, lcp, line)
        args = self.actual_parameters(fsys, lcp)
        return N.ProcCall(lcp, args, line)

    # ------------------------------------------------------------ structured statements
    def compound_statement(self, fsys: Set[str], line: int) -> N.Stmt:
        self.stmt_stack.append(self.next_stmt_id())
        stmts: List[N.Stmt] = self.statement_sequence(fsys)
        self.stmt_stack.pop()
        if self.sy == "endsy":
            self.insymbol()
        else:
            self.error(13)
        return N.Compound(stmts, line)

    def next_stmt_id(self) -> int:
        self.stmt_counter += 1
        return self.stmt_counter

    def statement_sequence(self, fsys: Set[str]) -> List[N.Stmt]:
        stmts: List[N.Stmt] = []
        while True:
            while True:
                stmts.append(self.statement(fsys | {"semicolon", "endsy"}))
                if self.sy not in STATBEG:
                    break
            if self.sy != "semicolon":
                break
            self.insymbol()
        return stmts

    def goto_statement(self, fsys: Set[str]) -> N.Stmt:
        line = self.tok.line
        self.insymbol()
        g = N.Goto("", line)
        if self.sy == "intconst":
            name = str(self.tok.val)
            g.label = name
            info = self.find_label(name)
            if info is None:
                self.error(167, f"label {name} was not declared in the 'label' part of a block",
                           hint="declare the label with 'label " + name + ";' at the start of the block")
                info = self.implicit_label(name)
            g.info = info
            info.referenced = True
            gstack = tuple(self.stmt_stack)
            if info.defined:
                if not info.implicit:
                    self.check_backward_goto(info, gstack, self.cur_routine)
            else:
                info.gotos.append((line, gstack, self.cur_routine))
            self.insymbol()
        else:
            self.error(15)
        return g

    def condition(self, fsys: Set[str]) -> N.Expr:
        e = self.expression(fsys)
        if e.ty is not None and T.host_type(e.ty) is not T.BOOLPTR:
            self.error(144, f"the condition must be boolean, found {T.type_name(e.ty)}",
                       hint="use a comparison such as 'x <> 0' to build a boolean")
            return self.bad(e.line)
        return e

    def if_statement(self, fsys: Set[str]) -> N.Stmt:
        line = self.tok.line
        self.insymbol()
        cond = self.condition(fsys | {"elsesy", "thensy"})
        if self.sy == "thensy":
            self.insymbol()
        else:
            self.error(52)
        self.stmt_stack.append(self.next_stmt_id())
        then = self.statement(fsys | {"elsesy"})
        self.stmt_stack.pop()
        els = None
        if self.sy == "elsesy":
            self.insymbol()
            self.stmt_stack.append(self.next_stmt_id())
            els = self.statement(fsys)
            self.stmt_stack.pop()
        return N.If(cond, then, els, line)

    def at_default_clause(self) -> bool:
        """True when the current symbol starts the default clause of a case statement.

        The clause is introduced by the word `otherwise` or `default`, optionally followed by a colon. The words
        are not reserved: a constant that has one of these names is an ordinary case label."""
        if self.sy != "ident" or self.tok.val not in DEFAULT_WORDS:
            return False
        ident, _ = self.search_tree({KONST}, False)
        return ident is None

    def case_statement(self, fsys: Set[str]) -> N.Stmt:
        line = self.tok.line
        self.insymbol()
        sel = self.expression(fsys | {"ofsy", "comma", "colon"})
        lsp = sel.ty
        if lsp is not None and not (simple_scalar(lsp) and T.host_type(lsp) is not T.REALPTR):
            self.error(144, f"the case selector must be an ordinal value, found {T.type_name(lsp)}")
            lsp = None
        elif lsp is not None and T.is_wide(lsp):
            self.error(144, f"the case selector cannot be {T.type_name(lsp)}",
                       hint="assign it to an integer or uint32 variable first (checked), or use if statements")
            lsp = None
        if self.sy == "ofsy":
            self.insymbol()
        else:
            self.error(8)
        arms = []
        seen = set()
        default: Optional[N.Stmt] = None
        while True:
            labels: List[int] = []
            body: N.Stmt = N.Empty(self.tok.line)
            if self.at_default_clause():
                self.insymbol()
                if self.sy == "colon":
                    self.insymbol()
                self.stmt_stack.append(self.next_stmt_id())
                default = self.statement(fsys | {"semicolon"})
                self.stmt_stack.pop()
                if self.sy == "semicolon":
                    self.insymbol()
                if self.sy != "endsy":
                    self.error(13, f"the default clause is the last element of a case statement, found "
                               f"{self.describe()}",
                               hint="a case statement has one default clause, after the last label list")
                    self.skip(fsys | {"endsy"})
                break
            if self.sy not in {"semicolon", "endsy"}:
                while True:
                    lsp3, value = self.constant(fsys | {"comma", "colon"})
                    if lsp is not None and lsp3 is not None:
                        if T.comptypes(lsp, lsp3) or self.label_fits(lsp, lsp3, value):
                            if value in seen:
                                self.error(156, f"the case label {T.const_text(value, lsp)} appears twice")
                            seen.add(value)
                            labels.append(value)
                        else:
                            self.error(147, f"the case label has type {T.type_name(lsp3)}, the selector "
                                       f"has type {T.type_name(lsp)}")
                    if self.sy != "comma":
                        break
                    self.insymbol()
                if self.sy == "colon":
                    self.insymbol()
                else:
                    self.error(5)
                self.stmt_stack.append(self.next_stmt_id())
                body = self.statement(fsys | {"semicolon"})
                self.stmt_stack.pop()
                arms.append((labels, body))
            if self.sy != "semicolon":
                break
            self.insymbol()
        end_line = self.tok.line
        if self.sy == "endsy":
            self.insymbol()
        else:
            self.error(13)
        node = N.Case(sel, arms, line, default)
        node.end_line = end_line
        return node

    @staticmethod
    def label_fits(selector: T.Type, label: T.Type, value: int) -> bool:
        """True when an integer label and a uint32 selector (or the other way round) are compatible: the label
        must lie in the range of the selector."""
        if not (is_integral(selector) and is_integral(label)):
            return False
        lo, hi = T.bounds(T.host_type(selector))
        return lo <= value <= hi

    def while_statement(self, fsys: Set[str]) -> N.Stmt:
        line = self.tok.line
        self.insymbol()
        cond = self.condition(fsys | {"dosy"})
        if self.sy == "dosy":
            self.insymbol()
        else:
            self.error(54)
        self.stmt_stack.append(self.next_stmt_id())
        body = self.statement(fsys)
        self.stmt_stack.pop()
        return N.While(cond, body, line)

    def repeat_statement(self, fsys: Set[str]) -> N.Stmt:
        line = self.tok.line
        self.insymbol()
        self.stmt_stack.append(self.next_stmt_id())
        stmts = self.statement_sequence(fsys | {"untilsy"})
        self.stmt_stack.pop()
        if self.sy == "untilsy":
            self.insymbol()
            cond = self.condition(fsys)
        else:
            self.error(53)
            cond = self.bad(line)
        return N.Repeat(stmts, cond, line)

    def for_statement(self, fsys: Set[str]) -> N.Stmt:
        line = self.tok.line
        self.insymbol()
        var: Optional[N.VarRef] = None
        lcp: Optional[Ident] = None
        if self.sy == "ident":
            lcp = self.searchid({VARS})
            ty = lcp.idtype
            if lcp.vlev != self.level or lcp.vkind == "formal" or lcp.routine is not self.cur_routine:
                if lcp.vkind == "formal":
                    self.error(155, f"'{lcp.text}' is a var parameter and cannot be a for-loop control variable")
                else:
                    self.error(183, f"'{lcp.text}' is not a local variable of this block")
            elif lcp.threat or lcp.mod_in_proc:
                why = ("is already the control variable of an enclosing for loop" if lcp.threat
                       else "is modified by a procedure and cannot be a for-loop control variable")
                self.error(195, f"'{lcp.text}' {why}")
            var = N.VarRef(lcp, line)
            if ty is not None and not (simple_scalar(ty) and T.host_type(ty) is not T.REALPTR):
                self.error(143, f"the control variable must be an ordinal type, not {T.type_name(ty)}")
                ty = None
            elif ty is not None and T.is_wide(ty):
                self.error(143, f"the control variable cannot be {T.type_name(ty)}",
                           hint="use an integer variable, or a while loop for a 64-bit counter")
                ty = None
            self.insymbol()
        else:
            self.error(2)
            self.skip(fsys | {"becomes", "tosy", "downtosy", "dosy"})
            ty = None
        start = stop = self.bad(line)
        if self.sy == "becomes":
            self.insymbol()
            start = self.expression(fsys | {"tosy", "downtosy", "dosy"})
            start = self.check_for_bound(ty, start)
        else:
            self.error(51)
            self.skip(fsys | {"tosy", "downtosy", "dosy"})
        down = False
        if self.sy in ("tosy", "downtosy"):
            down = self.sy == "downtosy"
            self.insymbol()
            stop = self.expression(fsys | {"dosy"})
            stop = self.check_for_bound(ty, stop)
        else:
            self.error(55)
            self.skip(fsys | {"dosy"})
        if self.sy == "dosy":
            self.insymbol()
        else:
            self.error(54)
        saved = lcp.threat if lcp is not None else False
        if lcp is not None:
            lcp.threat = True
        self.stmt_stack.append(self.next_stmt_id())
        body = self.statement(fsys)
        self.stmt_stack.pop()
        if lcp is not None:
            lcp.threat = saved
        return N.For(var, start, stop, down, body, line)

    def check_for_bound(self, ty: Optional[T.Type], e: N.Expr) -> N.Expr:
        """Check the type of a bound of a `for` loop; an integer bound of a uint32 variable (or the other way round)
        is converted."""
        if ty is None or e.ty is None:
            return e
        if is_integral(ty) and is_integral(e.ty) and T.host_type(ty) is not T.host_type(e.ty):
            return self.coerce(ty, e)
        if not T.comptypes(ty, e.ty) or T.host_type(e.ty) is T.REALPTR:
            self.error(145, f"the loop bound has type {T.type_name(e.ty)}, the control variable has "
                       f"type {T.type_name(ty)}")
        return e

    def with_statement(self, fsys: Set[str]) -> N.Stmt:
        line = self.tok.line
        self.insymbol()
        slots: List[N.WithSlot] = []
        pushed = 0
        while True:
            if self.sy == "ident":
                lcp = self.searchid({VARS, FIELD})
                scope = self.found_scope
                self.insymbol()
                if lcp.klass == FIELD:
                    slot = scope.with_ref if scope is not None else None
                    if slot is not None:
                        base: N.Expr = N.Field(N.WithRef(slot, slot.expr.ty, line), lcp, lcp.idtype, line)
                    else:
                        base = self.bad(line)
                        base.kind = "varbl"
                else:
                    base = N.VarRef(lcp, line)
                    self.note_use(lcp)
                    if lcp.erroneous:
                        base = self.bad(line)
                        base.kind = "varbl"
            else:
                self.error(2)
                base = self.bad(line)
                base.kind = "varbl"
            base = self.selector(fsys | {"comma", "dosy"}, base)
            if base.ty is not None:
                if base.ty.form == T.RECORDS:
                    slot = N.WithSlot(base)
                    slots.append(slot)
                    sc = Scope(WITH)
                    sc.names = dict(base.ty.fields)
                    sc.with_ref = slot
                    self.scopes.append(sc)
                    pushed += 1
                    self.cur_routine.with_slots.append(slot)
                else:
                    self.error(140, f"'with' needs a record variable, found {T.type_name(base.ty)}")
            if self.sy != "comma":
                break
            self.insymbol()
        if self.sy == "dosy":
            self.insymbol()
        else:
            self.error(54)
        self.stmt_stack.append(self.next_stmt_id())
        body = self.statement(fsys)
        self.stmt_stack.pop()
        for _ in range(pushed):
            self.scopes.pop()
        return N.With(slots, body, line)
