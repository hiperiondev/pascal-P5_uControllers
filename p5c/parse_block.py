"""Blocks, routine declarations, parameter lists and the program heading."""
from typing import List, Optional, Set

from . import nodes as N
from . import ptypes as T
from .environ import dummy_idents, make_standard_scope
from .parse_stmt import StmtParser
from .parser_base import BLOCKBEG, STATBEG
from .symtab import BLOCK, FUNC, PROC, TYPES, VARS, Ident, Scope


class Parser(StmtParser):
    """Complete Pascal parser: produces the typed syntax tree of a program."""

    def __init__(self, text, filename, diags, real_bits=32):
        super().__init__(text, filename, diags, real_bits)
        self.scopes: List[Scope] = []
        self.dummies = dummy_idents()
        self.fwptr: list = []
        self.scopen = 0
        self.in_typepart = False
        self.found_scope: Optional[Scope] = None
        self.stmt_stack: List[int] = []
        self.stmt_counter = 0
        self.cur_routine: Optional[N.Routine] = None
        self.all_routines: List[N.Routine] = []
        self.fsys_now: Set[str] = set()

    # ------------------------------------------------------------ program
    def parse_program(self) -> N.Program:
        self.scopes.append(make_standard_scope(self.lex.real_bits == 64))
        check_var_blocks = self.lex.options.get("i", False)
        check_variants = self.lex.options.get("v", True)
        main = N.Routine(None, 1, None)
        main.line = self.tok.line
        self.cur_routine = main
        self.push_scope(BLOCK)
        name = ""
        header: List[str] = []
        if self.sy == "progsy":
            self.insymbol()
            if self.sy != "ident":
                self.error(2)
            else:
                name = self.tok.text
                self.insymbol()
            header_error = False
            if self.sy not in {"lparent", "semicolon"}:
                self.error(14)
                header_error = True
            if self.sy == "lparent":
                while True:
                    self.insymbol()
                    if self.sy == "ident":
                        if self.tok.val in header:
                            self.error(240, f"'{self.tok.text}' appears twice in the program heading")
                        header.append(self.tok.val)
                        self.insymbol()
                    else:
                        self.error(2)
                    if self.sy != "comma":
                        break
                if self.sy == "rparent":
                    self.insymbol()
                else:
                    self.error(4)
                    if self.sy == "semicolon":
                        self.insymbol()
            if self.sy == "semicolon":
                self.insymbol()
            elif not header_error:
                self.error(14)
        else:
            self.error(3, "the source must start with 'program <name>;'")
        fsys = BLOCKBEG | STATBEG
        while True:
            self.block(fsys, "period", main)
            if self.sy != "period":
                self.error(21)
            if self.sy == "period" or self.at_eof:
                break
        prog = N.Program(name, main, self.file)
        prog.header = header
        prog.check_var_blocks = check_var_blocks
        prog.check_variants = check_variants
        prog.std_files = [i for i in (self.scopes[0].lookup(n) for n in ("input", "output", "prd", "prr")) if i and i.uses]
        prog.all_routines = self.all_routines
        return prog

    # ------------------------------------------------------------ block
    def block(self, fsys: Set[str], fsy: str, routine: N.Routine) -> None:
        saved_stack, self.stmt_stack = self.stmt_stack, []
        saved_routine, self.cur_routine = self.cur_routine, routine
        while True:
            if self.sy == "labelsy":
                self.insymbol()
                self.labeldeclaration(fsys)
            if self.sy == "constsy":
                self.insymbol()
                self.constdeclaration(fsys)
            if self.sy == "typesy":
                self.insymbol()
                self.typedeclaration(fsys)
            if self.sy == "varsy":
                self.insymbol()
                self.vardeclaration(fsys)
            while self.sy in ("procsy", "funcsy"):
                lsy = self.sy
                self.insymbol()
                self.procdeclaration(lsy, fsys)
            if self.sy != "beginsy":
                self.perror(18, fsys | {"ident"}, fsys)
            if self.sy in STATBEG or self.at_eof:
                break
        if self.sy == "beginsy":
            routine.line = self.tok.line
            self.insymbol()
        else:
            self.error(17)
        stmts: List[N.Stmt] = []
        while True:
            stmts.extend(self.body(fsys | {"casesy"}))
            if self.sy != fsy:
                self.error(6)
                self.skip(fsys)
            if self.sy == fsy or self.sy in BLOCKBEG or self.at_eof:
                break
        routine.body = N.Compound(stmts, routine.line)
        self.stmt_stack = saved_stack
        self.cur_routine = saved_routine

    def body(self, fsys: Set[str]) -> List[N.Stmt]:
        self.stmt_stack.append(self.next_stmt_id())
        stmts = self.statement_sequence(fsys)
        self.stmt_stack.pop()
        if self.sy == "endsy":
            self.cur_routine.end_line = self.tok.line
            self.insymbol()
        else:
            self.error(13)
        scope = self.scopes[-1]
        for name, info in scope.labels.items():
            if not info.defined and not info.reported:
                info.reported = True
                self.error(168, f"label {name} was declared (line {info.line}) but never defined in the block",
                           hint="put '" + name + ":' in front of a statement of this block")
        return stmts

    def finish_block(self, routine: N.Routine) -> None:
        """Checks that need the whole block: function results."""
        sym = routine.sym
        if sym is not None and sym.klass == FUNC and not sym.assigned_result:
            self.error(193, f"function '{sym.text}' never assigns a value to its name",
                       hint=f"assign the result with '{sym.text} := ...' before the function ends")

    # ------------------------------------------------------------ routines
    def procdeclaration(self, fsy: str, fsys: Set[str]) -> None:
        klass = PROC if fsy == "procsy" else FUNC
        forw = False
        lcp: Optional[Ident] = None
        if self.sy == "ident":
            ex = self.searchsection(self.tok.val)
            if ex is not None:
                if ex.klass == klass:
                    forw = ex.forwdecl and ex.pfkind == "actual"
                if not forw:
                    self.error(160, f"'{self.tok.text}' was already declared in this block and not as 'forward'")
            if forw:
                lcp = ex
            else:
                lcp = Ident(self.tok.val, klass, self.tok.text, self.tok.line)
                lcp.pfdeckind = "declared"
                self.enterid(lcp)
            self.insymbol()
        else:
            self.error(2)
            lcp = Ident("<error>", klass)
            lcp.assigned_result = True
        parent = self.cur_routine
        if forw and lcp.routine is not None:
            routine = lcp.routine
        else:
            routine = N.Routine(lcp, self.level + 1, parent)
            routine.line = self.tok.line
            lcp.routine = routine
            parent.routines.append(routine)
            self.all_routines.append(routine)
        self.push_scope(BLOCK, lcp)
        saved_routine, self.cur_routine = self.cur_routine, routine
        self.fsys_now = fsys
        if forw:
            # the parameters were declared in the forward heading: reuse them
            for p in lcp.pflist:
                self.scopes[-1].enter(p)
            if self.sy == "lparent":
                self.error(119)
                self.parameterlist({"semicolon"} if klass == PROC else {"semicolon", "colon"}, routine, discard=True)
            params = lcp.pflist
        else:
            params = self.parameterlist({"semicolon"} if klass == PROC else {"semicolon", "colon"}, routine)
            lcp.pflist = params
            routine.params = params
        if klass == FUNC:
            if self.sy == "colon":
                if forw:
                    self.error(122)
                self.insymbol()
                if self.sy == "ident":
                    t = self.searchid({TYPES})
                    lsp = t.idtype
                    if lsp is not None and lsp.form not in (T.SCALAR, T.SUBRANGE, T.POINTER):
                        self.error(120, f"a function cannot return {T.type_name(lsp)}")
                        lsp = None
                    if not forw:
                        lcp.idtype = lsp
                    self.insymbol()
                else:
                    self.error(2)
                    self.skip(fsys | {"semicolon"})
            elif not forw:
                self.error(123, f"function '{lcp.text}' needs a result type: 'function {lcp.text}(...): type'")
            if not forw or routine.result is None:
                r = Ident(lcp.name, VARS, lcp.text, lcp.line)
                r.idtype = lcp.idtype
                r.is_result = True
                r.vlev = self.level
                r.routine = routine
                routine.result = r
        if self.sy == "semicolon":
            self.insymbol()
        else:
            self.error(14)
        self.scopen += 1
        if self.sy == "ident" and self.tok.val == "external" and self.lex.options.get("x", False):
            self.external_directive(lcp, forw, fsys)
        elif self.sy == "ident" and self.tok.val == "forward":
            if forw:
                self.error(161)
            else:
                lcp.forwdecl = True
            self.insymbol()
            if self.sy == "semicolon":
                self.insymbol()
            else:
                self.error(14)
            if self.sy not in fsys:
                self.error(6)
                self.skip(fsys)
        else:
            lcp.forwdecl = False
            lcp.body_defined = True
            while True:
                self.block(fsys, "semicolon", routine)
                if self.sy == "semicolon":
                    self.insymbol()
                    self.finish_block(routine)
                    if self.sy not in {"beginsy", "procsy", "funcsy"}:
                        self.error(6)
                        self.skip(fsys)
                else:
                    self.error(14)
                if self.sy in {"beginsy", "procsy", "funcsy"} or self.at_eof:
                    break
        self.cur_routine = saved_routine
        self.pop_scope()

    def external_directive(self, lcp: Ident, forw: bool, fsys: Set[str]) -> None:
        """`external 'module' ['symbol'];` after a routine heading (option `x`): the routine is a host function
        registered under `module` and `symbol` (default: the name of the routine) and has no body."""
        self.insymbol()
        names: List[str] = []
        while self.sy == "stringconst" and len(names) < 2:
            names.append(str(self.tok.val))
            self.insymbol()
        if not names:
            self.error(2, "the module name of an external routine is missing",
                       "write: external 'module' ['symbol']; the names are strings")
        if forw:
            self.error(399, f"'{lcp.text}' was declared 'forward' and cannot be external",
                       "declare the routine only once, with 'external'")
        lcp.externl = True
        lcp.ext_module = names[0] if names else ""
        lcp.ext_name = names[1] if len(names) > 1 else lcp.text.lower()
        lcp.forwdecl = False
        lcp.body_defined = True
        for p in lcp.pflist:
            if p.klass in (PROC, FUNC):
                self.error(399, f"parameter '{p.text}' of the external routine '{lcp.text}' is a routine",
                           "an external routine cannot take procedural or functional parameters")
            elif p.vkind != "formal" and p.idtype is not None and p.idtype.form in (T.ARRAYS, T.RECORDS, T.POWER):
                self.error(399, f"parameter '{p.text}' of the external routine '{lcp.text}' is a "
                           f"{T.type_name(p.idtype)} passed by value",
                           "declare it as a var parameter: the host function receives its address")
            elif p.idtype is not None and T.contains_file(p.idtype):
                self.error(399, f"parameter '{p.text}' of the external routine '{lcp.text}' contains a file",
                           "files cannot be passed to external routines")
            elif p.idtype is not None and T.is_wide(p.idtype):
                self.error(399, f"parameter '{p.text}' of the external routine '{lcp.text}' is a 64-bit integer",
                           "host functions read integers as 32-bit values; pass an integer or a uint32")
        if lcp.klass == FUNC and T.is_wide(lcp.idtype):
            self.error(399, f"the external function '{lcp.text}' returns a 64-bit integer",
                       "host functions return integers as 32-bit values; return an integer or a uint32")
        if self.sy == "semicolon":
            self.insymbol()
        else:
            self.error(14)
        if self.sy not in fsys:
            self.error(6)
            self.skip(fsys)

    def parameterlist(self, fsy: Set[str], routine: N.Routine, discard: bool = False) -> List[Ident]:
        fsys = self.fsys_now | fsy
        plist: List[Ident] = []
        if self.sy not in fsy | {"lparent"}:
            self.error(7)
            self.skip(fsys | {"lparent"})
        if self.sy != "lparent":
            return plist
        self.insymbol()
        if self.sy not in {"ident", "varsy", "procsy", "funcsy"}:
            self.error(7)
            self.skip(fsys | {"ident", "rparent"})
        level = self.level
        while self.sy in {"ident", "varsy", "procsy", "funcsy"}:
            if self.sy in ("procsy", "funcsy"):
                klass = PROC if self.sy == "procsy" else FUNC
                self.insymbol()
                lcp: Optional[Ident] = None
                if self.sy == "ident":
                    lcp = Ident(self.tok.val, klass, self.tok.text, self.tok.line)
                    lcp.pfkind = "formal"
                    lcp.vlev = level
                    self.enter_param(lcp, discard)
                    self.insymbol()
                else:
                    self.error(2)
                    lcp = Ident("<error>", klass)
                    lcp.pfkind = "formal"
                # parameters of the parameter routine are parsed in a scope of their own
                self.push_scope(BLOCK, lcp)
                sub = N.Routine(lcp, level + 1, routine)
                lcp.pflist = self.parameterlist({"comma", "semicolon", "rparent", "colon"}, sub)
                if klass == FUNC:
                    if self.sy == "colon":
                        self.insymbol()
                        if self.sy == "ident":
                            t = self.searchid({TYPES})
                            lsp = t.idtype
                            if lsp is not None and lsp.form not in (T.SCALAR, T.SUBRANGE, T.POINTER):
                                self.error(120)
                                lsp = None
                            lcp.idtype = lsp
                            self.insymbol()
                        else:
                            self.error(2)
                    else:
                        self.error(123)
                self.pop_scope()
                plist.append(lcp)
                if self.sy not in fsys | {"comma", "semicolon", "rparent"}:
                    self.error(7)
                    self.skip(fsys | {"comma", "semicolon", "rparent"})
            else:
                kind = "actual"
                if self.sy == "varsy":
                    kind = "formal"
                    self.insymbol()
                names: List[Ident] = []
                while True:
                    if self.sy == "ident":
                        v = Ident(self.tok.val, VARS, self.tok.text, self.tok.line)
                        v.vkind = kind
                        v.vlev = level
                        v.is_param = True
                        v.routine = routine
                        names.append(v)
                        self.enter_param(v, discard)
                        self.insymbol()
                    else:
                        self.error(2)
                    if self.sy not in {"comma", "colon"} | fsys:
                        self.error(7)
                        self.skip(fsys | {"comma", "semicolon", "rparent"})
                    if self.sy != "comma":
                        break
                    self.insymbol()
                if self.sy == "colon":
                    self.insymbol()
                    lsp = None
                    if self.sy == "ident":
                        t = self.searchid({TYPES})
                        lsp = t.idtype
                        if lsp is not None and kind == "actual" and T.contains_file(lsp):
                            self.error(121, "a file cannot be passed by value; use a var parameter")
                        self.insymbol()
                    else:
                        self.error(2)
                    for v in names:
                        v.idtype = lsp
                    if self.sy not in fsys | {"semicolon", "rparent"}:
                        self.error(7)
                        self.skip(fsys | {"semicolon", "rparent"})
                else:
                    self.error(5)
                plist.extend(names)
            if self.sy == "semicolon":
                self.insymbol()
                if self.sy not in fsys | {"ident", "varsy", "procsy", "funcsy"}:
                    self.error(7)
                    self.skip(fsys | {"ident", "rparent"})
        if self.sy == "rparent":
            self.insymbol()
            if self.sy not in fsys:
                self.error(6)
                self.skip(fsys)
        else:
            self.error(4)
        return plist

    def enter_param(self, ident: Ident, discard: bool) -> None:
        if not discard:
            self.enterid(ident)
