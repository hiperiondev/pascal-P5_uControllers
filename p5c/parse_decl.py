"""Declarations: labels, constants, types, variables, procedures and functions."""
from typing import List, Optional, Set, Tuple

from . import ptypes as T
from .symtab import (BLOCK, FIELD, FUNC, KONST, PROC, RECORD, TYPES, VARS, Ident, LabelInfo, Scope)
from .respell import match
from .parser_base import (CONSTBEG, SIMPTYPEBEG, TYPEBEG, TYPEDELS, ParserBase)


class DeclParser(ParserBase):
    """Parses the declaration part of a block."""

    # ------------------------------------------------------------ scopes
    def push_scope(self, kind: str = BLOCK, owner: Optional[Ident] = None) -> Scope:
        sc = Scope(kind, owner)
        self.scopes.append(sc)
        self.scopen += 1
        return sc

    def pop_scope(self) -> Scope:
        return self.scopes.pop()

    @property
    def level(self) -> int:
        """Nesting level of the block being compiled (0 = predeclared, 1 = program)."""
        return sum(1 for s in self.scopes if s.kind == BLOCK) - 1

    def enterid(self, ident: Ident) -> None:
        """Declare an identifier in the innermost scope.

        Error 242 reports a name that the enclosing scopes already used with another meaning since
        the current scope was opened; error 101 reports a second declaration in the same scope."""
        if len(self.scopes) > 1:
            for sc in reversed(self.scopes[:-1]):
                outer = sc.names.get(ident.name)
                if outer is not None:
                    if outer.lastuse >= self.scopen:
                        self.error(242, f"'{ident.text}' was already used in this block with the meaning of an "
                                   f"outer declaration; it cannot be redeclared here",
                                   hint="declare the name before its first use or choose another name")
                    break
        prev = self.scopes[-1].enter(ident)
        if prev is not None:
            self.error(101, f"'{ident.text}' is already declared in this block (line {prev.line})",
                       hint="every name may be declared only once per block; choose another name")
        ident.lastuse = self.scopen
        ident.line = self.tok.line

    def search_tree(self, classes: Set[str], respell: bool) -> Tuple[Optional[Ident], bool]:
        """Walk the name trees from the innermost scope outwards.

        Returns the identifier found and whether a name of the wrong class was met on the way.
        With `respell` a name matches when it resembles the one that was written."""
        name = self.tok.val
        wrong_class = False
        for sc in reversed(self.scopes):
            if sc.root is None:
                # the fields of a record or `with` scope are not kept in a tree
                for ident in sc.names.values():
                    if (match(ident.name, name) if respell else ident.name == name):
                        if ident.klass in classes:
                            self.found_scope = sc
                            return ident, wrong_class
                        wrong_class = True
                continue
            node = sc.root
            while node is not None:
                if (match(node.name, name) if respell else node.name == name):
                    if node.klass in classes:
                        self.found_scope = sc
                        return node, wrong_class
                    wrong_class = True
                    node = node.rlink
                elif node.name < name:
                    node = node.rlink
                else:
                    node = node.llink
        return None, wrong_class

    def searchid(self, classes: Set[str], prterr: bool = True) -> Ident:
        """Find the identifier in the current symbol.

        A name of the wrong class is reported (103). When the name is nowhere (104) the names
        that resemble it are tried; if none does, a placeholder of the required class with an
        erroneous type is declared so that later uses of the name raise no further errors."""
        self.found_scope = None
        ident, wrong = self.search_tree(classes, False)
        if wrong and prterr:
            self.error(103, f"'{self.tok.text}' is a {self.class_word_of(self.tok.val)}, but "
                       f"{self.expect_word(classes)} is required here")
        if ident is not None:
            ident.lastuse = self.scopen
            ident.uses += 1
            return ident
        if not prterr:
            return self.dummies[self.dummy_class(classes)]
        self.error(104, f"'{self.tok.text}' has not been declared",
                   hint="declare it in the const/type/var part, check its spelling, or declare it before its use")
        ident, wrong = self.search_tree(classes, True)
        if wrong:
            self.error(103, f"'{self.tok.text}' is a {self.class_word_of(self.tok.val)}, but "
                       f"{self.expect_word(classes)} is required here")
        if ident is None:
            klass = self.dummy_class(classes)
            ident = Ident(self.tok.val, klass, self.tok.text, self.tok.line)
            ident.erroneous = True
            if klass == FUNC:
                ident.assigned_result = True
            self.enterid(ident)
        return ident

    @staticmethod
    def dummy_class(classes: Set[str]) -> str:
        for k in (TYPES, VARS, FIELD, KONST, PROC):
            if k in classes:
                return k
        return FUNC

    def class_word_of(self, name: str) -> str:
        for sc in reversed(self.scopes):
            ident = sc.names.get(name)
            if ident is not None:
                return self.class_word(ident.klass)
        return "name"

    def block_scope(self) -> Scope:
        """Innermost scope of a block."""
        for sc in reversed(self.scopes):
            if sc.kind == BLOCK:
                return sc
        return self.scopes[0]

    def searchsection(self, name: str) -> Optional[Ident]:
        return self.scopes[-1].names.get(name)

    @staticmethod
    def class_word(klass: str) -> str:
        return {TYPES: "type", KONST: "constant", VARS: "variable", FIELD: "record field",
                PROC: "procedure", FUNC: "function"}.get(klass, klass)

    def expect_word(self, classes: Set[str]) -> str:
        words = [self.class_word(k) for k in (TYPES, KONST, VARS, FIELD, PROC, FUNC) if k in classes]
        return "a " + " or ".join(words) if words else "another kind of name"

    # ------------------------------------------------------------ labels
    def labeldeclaration(self, fsys: Set[str]) -> None:
        while True:
            if self.sy == "intconst":
                self.declare_label(str(self.tok.val))
                self.insymbol()
            else:
                self.error(15, f"labels are unsigned integers, found {self.describe()}")
            if self.sy not in fsys | {"comma", "semicolon"}:
                self.error(6)
                self.skip(fsys | {"comma", "semicolon"})
            if self.sy != "comma":
                break
            self.insymbol()
        if self.sy == "semicolon":
            self.insymbol()
        else:
            self.error(14)

    def declare_label(self, name: str) -> None:
        scope = self.scopes[-1]
        if int(name) > 9999:
            self.error(261, f"label {name} is larger than 9999")
        if name in scope.labels:
            self.error(166, f"label {name} is declared twice in this block")
            return
        scope.labels[name] = LabelInfo(name, self.tok.line, self.level)
        self.cur_routine.labels.append(scope.labels[name])

    # ------------------------------------------------------------ constants
    def constant(self, fsys: Set[str]) -> Tuple[Optional[T.Type], object]:
        """Parse a constant; returns (type, value). Strings of one character are chars."""
        lsp: Optional[T.Type] = None
        value: object = 0
        self.test(CONSTBEG, fsys, 50)
        if self.sy in CONSTBEG:
            if self.sy == "stringconst":
                s = self.tok.val
                if len(s) == 1:
                    lsp, value = T.CHARPTR, ord(s)
                else:
                    lsp, value = T.make_string_type(len(s)), s
                self.insymbol()
            else:
                sign = 0
                if self.sy == "addop":
                    sign = 1 if self.op == "plus" else -1
                    self.insymbol()
                if self.sy == "ident":
                    lcp = self.searchid({KONST})
                    lsp = lcp.idtype
                    value = lcp.value if lcp.value is not None else 0
                    if sign:
                        if lsp is T.INTPTR or lsp is T.REALPTR:
                            if sign < 0:
                                value = -value
                        elif lsp is not None:
                            self.error(105, "a sign can be applied only to integer and real constants")
                    self.insymbol()
                elif self.sy == "intconst":
                    lsp, value = T.INTPTR, (-self.tok.val if sign < 0 else self.tok.val)
                    self.insymbol()
                elif self.sy == "realconst":
                    lsp, value = T.REALPTR, (-self.tok.val if sign < 0 else self.tok.val)
                    self.insymbol()
                else:
                    self.error(106 if sign else 50)
                    self.skip(fsys)
            if self.sy not in fsys:
                self.error(6)
                self.skip(fsys)
        return lsp, value

    def constdeclaration(self, fsys: Set[str]) -> None:
        if self.sy != "ident":
            self.error(2)
            self.skip(fsys | {"ident"})
        while self.sy == "ident":
            lcp = Ident(self.tok.val, KONST, self.tok.text, self.tok.line)
            self.insymbol()
            if self.sy == "relop" and self.op == "eqop":
                self.insymbol()
            else:
                self.error(16)
            lsp, value = self.constant(fsys | {"semicolon"})
            lcp.idtype, lcp.value = lsp, value
            self.enterid(lcp)
            if self.sy == "semicolon":
                self.insymbol()
                if self.sy not in fsys | {"ident"}:
                    self.error(6)
                    self.skip(fsys | {"ident"})
            else:
                self.error(14)

    # ------------------------------------------------------------ types
    def simpletype(self, fsys: Set[str]) -> Optional[T.Type]:
        lsp: Optional[T.Type] = None
        if self.sy not in SIMPTYPEBEG:
            self.error(1)
            self.skip(fsys | SIMPTYPEBEG)
        if self.sy not in SIMPTYPEBEG:
            return None
        if self.sy == "lparent":
            lsp = T.Type(T.SCALAR, 1)
            lsp.declared = True
            n = 0
            while True:
                self.insymbol()
                if self.sy == "ident":
                    lcp = Ident(self.tok.val, KONST, self.tok.text, self.tok.line)
                    lcp.idtype, lcp.value = lsp, n
                    n += 1
                    lsp.consts.append(lcp)
                    self.enterid(lcp)
                    self.insymbol()
                else:
                    self.error(2)
                if self.sy not in fsys | {"comma", "rparent"}:
                    self.error(6)
                    self.skip(fsys | {"comma", "rparent"})
                if self.sy != "comma":
                    break
            if self.sy == "rparent":
                self.insymbol()
            else:
                self.error(4)
        else:
            if self.sy == "ident":
                lcp = self.searchid({TYPES, KONST})
                if lcp.klass == KONST:
                    self.insymbol()
                    lsp = self.subrange_from(lcp.idtype, lcp.value, fsys)
                else:
                    if getattr(lcp, "incomplete", False):
                        self.error(243, f"type '{lcp.text}' is used inside its own declaration",
                                   hint="use a pointer (^) to refer to a type that is still being defined")
                    self.insymbol()
                    lsp = lcp.idtype
            else:
                lsp1, lo = self.constant(fsys | {"range"})
                lsp = self.subrange_from(lsp1, lo, fsys)
        if self.sy not in fsys:
            self.error(6)
            self.skip(fsys)
        return lsp

    def subrange_from(self, host: Optional[T.Type], lo, fsys: Set[str]) -> Optional[T.Type]:
        """Parse '..' high-bound after the low bound `lo` of type `host`."""
        if self.sy == "range":
            self.insymbol()
        else:
            self.error(30)
        hi_t, hi = self.constant(fsys)
        hh = T.host_type(host)
        if hh is T.REALPTR:
            self.error(109)
        if hh is not T.host_type(hi_t):
            self.error(107, f"the bounds have different types ({T.type_name(host)} and {T.type_name(hi_t)})")
        if hh is T.REALPTR:
            return None
        if host is None or isinstance(lo, (str, float)) or isinstance(hi, (str, float)):
            if host is not None and hh is not None and hh.form != T.SCALAR:
                self.error(148)
            return None
        if hh.form != T.SCALAR:
            self.error(148)
            return None
        t = T.Type(T.SUBRANGE, hh.size)
        t.rangetype = hh
        t.min, t.max = lo, hi
        if lo > hi:
            self.error(102, f"low bound {T.const_text(lo, hh)} is greater than high bound {T.const_text(hi, hh)}")
            t.max = t.min
        return t

    def typ(self, fsys: Set[str]) -> Optional[T.Type]:
        lsp: Optional[T.Type] = None
        if self.sy not in TYPEBEG:
            self.perror(10, fsys | TYPEBEG | {"ident"}, fsys | TYPEBEG)
        if self.sy not in TYPEBEG:
            return None
        if self.sy in SIMPTYPEBEG:
            lsp = self.simpletype(fsys)
        elif self.sy == "arrow":
            lsp = T.Type(T.POINTER, T.PTR_SIZE)
            self.insymbol()
            if self.sy == "ident":
                if self.in_typepart:
                    # resolved at the end of the type part, so that later declarations count
                    self.fwptr.append((lsp, self.tok.val, self.tok.text, self.tok.line, self.tok.col))
                else:
                    lcp = self.searchid({TYPES})
                    lsp.eltype = lcp.idtype
                self.insymbol()
            else:
                self.error(2)
        else:
            packed = False
            if self.sy == "packedsy":
                packed = True
                self.insymbol()
                if self.sy not in TYPEDELS:
                    self.error(10, "'packed' must be followed by array, record, set or file")
                    self.skip(fsys | TYPEDELS)
            if self.sy == "arraysy":
                lsp = self.array_type(fsys, packed)
            elif self.sy == "recordsy":
                lsp = self.record_type(fsys, packed)
            elif self.sy == "setsy":
                lsp = self.set_type(fsys, packed)
            elif self.sy == "filesy":
                lsp = self.file_type(fsys, packed)
        if self.sy not in fsys:
            self.error(6)
            self.skip(fsys)
        return lsp

    def array_type(self, fsys: Set[str], packed: bool) -> Optional[T.Type]:
        self.insymbol()
        if self.sy == "lbrack":
            self.insymbol()
        else:
            self.error(11)
        dims: List[Optional[T.Type]] = []
        while True:
            lsp2 = self.simpletype(fsys | {"comma", "rbrack", "ofsy"})
            if lsp2 is not None:
                if lsp2.form in (T.SCALAR, T.SUBRANGE):
                    if T.host_type(lsp2) is T.REALPTR:
                        self.error(109)
                        lsp2 = None
                    elif lsp2 is T.INTPTR:
                        self.error(149)
                        lsp2 = None
                else:
                    self.error(113)
                    lsp2 = None
            dims.append(lsp2)
            if self.sy != "comma":
                break
            self.insymbol()
        if self.sy == "rbrack":
            self.insymbol()
        else:
            self.error(12)
        if self.sy == "ofsy":
            self.insymbol()
        else:
            self.error(8)
        elt = self.typ(fsys)
        cur = elt
        for ix in reversed(dims):
            a = T.Type(T.ARRAYS, 1)
            a.packed = packed
            a.aeltype = cur
            a.inxtype = ix
            b = T.bounds(ix)
            n = (b[1] - b[0] + 1) if b else 1
            a.size = n * T.type_size(cur)
            if b and (n > 1 << 24 or a.size > 1 << 30):
                self.error(245, f"array of {n} elements is too large")
            cur = a
        return cur

    def record_type(self, fsys: Set[str], packed: bool) -> T.Type:
        self.insymbol()
        rec = T.Type(T.RECORDS, 0)
        rec.disjoint = self.lex.options.get("u", False)
        rec.packed = packed
        sc = self.push_scope(RECORD)
        sc.record_type = rec
        rec.recvar = self.fieldlist((fsys - {"semicolon"}) | {"endsy"}, rec)
        self.pop_scope()
        if self.sy == "endsy":
            self.insymbol()
        else:
            self.error(13)
        rec.size = sum(T.type_size(f.idtype) for f in rec.field_order) + 1
        return rec

    def set_type(self, fsys: Set[str], packed: bool) -> Optional[T.Type]:
        self.insymbol()
        if self.sy == "ofsy":
            self.insymbol()
        else:
            self.error(8)
        lsp1 = self.simpletype(fsys)
        if lsp1 is not None:
            if lsp1.form not in (T.SCALAR, T.SUBRANGE):
                self.error(115)
                lsp1 = None
            elif T.host_type(lsp1) is T.REALPTR:
                self.error(114)
                lsp1 = None
            else:
                b = T.bounds(lsp1)
                if b and (b[0] < 0 or b[1] > T.SET_LIMIT - 1):
                    self.error(169, "set members must be in the range 0..255")
        lsp = T.Type(T.POWER, T.SET_SIZE)
        lsp.elset = lsp1
        lsp.packed = packed
        return lsp

    def file_type(self, fsys: Set[str], packed: bool) -> T.Type:
        self.insymbol()
        if self.sy == "ofsy":
            self.insymbol()
        else:
            self.error(8)
        lsp1 = self.typ(fsys)
        if T.contains_file(lsp1):
            self.error(190, "the components of a file cannot be or contain files")
            lsp1 = None
        lsp = T.Type(T.FILES, T.type_size(lsp1) + 1)
        lsp.filtype = lsp1
        lsp.packed = packed
        return lsp

    # ------------------------------------------------------------ records
    def fieldlist(self, fsys: Set[str], rec: T.Type) -> Optional[T.Type]:
        """Parse a field list; fields are added to `rec` and the current record scope."""
        if self.sy not in fsys | {"ident", "casesy"}:
            self.error(19)
            self.skip(fsys | {"ident", "casesy"})
        while self.sy == "ident":
            names: List[Ident] = []
            while True:
                if self.sy == "ident":
                    f = Ident(self.tok.val, FIELD, self.tok.text, self.tok.line)
                    names.append(f)
                    self.enterid(f)
                    self.insymbol()
                else:
                    self.error(2)
                if self.sy not in {"comma", "colon"}:
                    self.error(6)
                    self.skip(fsys | {"comma", "colon", "semicolon", "casesy"})
                if self.sy != "comma":
                    break
                self.insymbol()
            if self.sy == "colon":
                self.insymbol()
            else:
                self.error(5)
            lsp = self.typ(fsys | {"casesy", "semicolon"})
            for f in names:
                f.idtype = lsp
                f.index = len(rec.field_order)
                rec.field_order.append(f)
                rec.fields[f.name] = f
            if self.sy == "semicolon":
                self.insymbol()
                if self.sy not in fsys | {"ident", "endsy", "semicolon", "casesy", "rparent"}:
                    self.error(19)
                    self.skip(fsys | {"ident", "casesy"})
        if self.sy != "casesy":
            return None
        return self.variant_part(fsys, rec)

    def variant_part(self, fsys: Set[str], rec: T.Type) -> Optional[T.Type]:
        tag = T.Type(T.TAGFLD, 1)
        self.insymbol()
        tagtype: Optional[T.Type] = None
        have_tag = self.sy == "ident"
        if self.sy == "ident":
            # either 'tagname : typename' or just 'typename'
            name = self.tok.val
            found = None
            for sc in reversed(self.scopes):
                found = sc.names.get(name)
                if found is not None and found.klass == TYPES:
                    break
                found = None
            if found is not None and found.klass == TYPES and not self.peek_colon():
                tagtype = found.idtype
                self.insymbol()
            else:
                f = Ident(self.tok.val, FIELD, self.tok.text, self.tok.line)
                f.tagfield = True
                self.insymbol()
                if self.sy == "colon":
                    self.insymbol()
                else:
                    self.error(5)
                if self.sy == "ident":
                    lcp1 = self.searchid({TYPES})
                    tagtype = lcp1.idtype
                    self.insymbol()
                else:
                    self.error(2)
                    self.skip(fsys | {"ofsy", "lparent"})
                f.idtype = tagtype
                f.index = len(rec.field_order)
                self.enterid(f)
                rec.field_order.append(f)
                rec.fields[f.name] = f
                tag.tagfieldp = f
        else:
            self.error(2)
            self.skip(fsys | {"ofsy", "lparent"})
        if tagtype is not None:
            if tagtype.form not in (T.SCALAR, T.SUBRANGE) or T.host_type(tagtype) is T.REALPTR:
                self.error(110 if tagtype.form not in (T.SCALAR, T.SUBRANGE) else 159)
                tagtype = None
        tag.tagtype = tagtype
        if self.sy == "ofsy":
            self.insymbol()
        else:
            self.error(8)
        seen = set()
        tag_values: List[int] = []
        while True:
            var = T.Type(T.VARIANT, 1)
            if self.sy not in fsys | {"semicolon"}:
                consts = []
                while True:
                    lsp3, lv = self.constant(fsys | {"comma", "colon", "lparent"})
                    if tagtype is not None and lsp3 is not None and not T.comptypes(tagtype, lsp3):
                        self.error(111)
                    elif tagtype is not None and lsp3 is not None:
                        b = T.bounds(tagtype)
                        if b and not (b[0] <= lv <= b[1]):
                            self.error(244, f"the constant {T.const_text(lv, tagtype)} is outside "
                                       f"the range of the tag type")
                    if lv in seen:
                        self.error(178, f"variant {lv} is already used in this record")
                    seen.add(lv)
                    tag_values.append(lv)
                    consts.append(lv)
                    if self.sy != "comma":
                        break
                    self.insymbol()
                var.varval = consts
                if self.sy == "colon":
                    self.insymbol()
                else:
                    self.error(5)
                if self.sy == "lparent":
                    self.insymbol()
                else:
                    self.error(9)
                start = len(rec.field_order)
                var.subvar = self.fieldlist(fsys | {"rparent", "semicolon"}, rec)
                var.fields = {f.name: f for f in rec.field_order[start:]}
                for f in rec.field_order[start:]:
                    f.variant = var
                if self.sy == "rparent":
                    self.insymbol()
                    if self.sy not in fsys | {"semicolon"}:
                        self.error(6)
                        self.skip(fsys | {"semicolon"})
                else:
                    self.error(4)
            tag.variants.append(var)
            if self.sy != "semicolon":
                break
            self.insymbol()
        if have_tag:
            self.check_tag_coverage(tagtype, tag_values)
        return tag

    def check_tag_coverage(self, tagtype: Optional[T.Type], values: List[int]) -> None:
        """Error 200 unless the variant constants, in ascending order, run through the whole tag type
        without a gap or a repetition."""
        b = T.bounds(tagtype) if tagtype is not None else None
        low, high = b if b is not None else (-T.MAXINT, T.MAXINT)
        for v in sorted(values):
            if low > high:
                break
            if v != low:
                self.error(200, "the variant constants must cover every value of the tag type exactly once")
                return
            low += 1
        if low <= high:
            self.error(200, "the variant constants must cover every value of the tag type exactly once")

    def peek_colon(self) -> bool:
        """True if the symbol after the current identifier is ':' (used by the variant parser)."""
        save = (self.lex.pos, self.lex.line, self.lex.line_start)
        derr = len(self.diags.items)
        t = self.lex.next()
        self.lex.pos, self.lex.line, self.lex.line_start = save
        del self.diags.items[derr:]
        return t.sy == "colon"

    # ------------------------------------------------------------ type declarations
    def typedeclaration(self, fsys: Set[str]) -> None:
        if self.sy != "ident":
            self.error(2)
            self.skip(fsys | {"ident"})
        while self.sy == "ident":
            lcp = Ident(self.tok.val, TYPES, self.tok.text, self.tok.line)
            self.insymbol()
            if self.sy == "relop" and self.op == "eqop":
                self.insymbol()
            else:
                self.error(16)
            lcp.incomplete = True
            self.enterid(lcp)
            self.in_typepart = True
            lsp = self.typ(fsys | {"semicolon"})
            self.in_typepart = False
            lcp.idtype = lsp
            lcp.incomplete = False
            if self.sy == "semicolon":
                self.insymbol()
                if self.sy not in fsys | {"ident"}:
                    self.error(6)
                    self.skip(fsys | {"ident"})
            else:
                self.error(14)
        self.resolve_forward_pointers()

    def resolve_forward_pointers(self) -> None:
        for lsp, name, text, line, col in self.fwptr:
            found = None
            for sc in reversed(self.scopes):
                f = sc.names.get(name)
                if f is not None and f.klass == TYPES:
                    found = f
                    break
            if found is not None:
                lsp.eltype = found.idtype
            else:
                self.diags.error("semantic", f"Unsatisfied forward reference: the pointer type refers "
                                 f"to '{text}', which is not declared as a type in this type part",
                                 self.loc_at(line, col), "declare the type in the same 'type' part", 117)
        self.fwptr = []

    def loc_at(self, line: int, col: int):
        from .diagnostics import Loc
        return Loc(self.file, line, col)

    # ------------------------------------------------------------ variables
    def vardeclaration(self, fsys: Set[str]) -> None:
        routine = self.cur_routine
        while True:
            names: List[Ident] = []
            while True:
                if self.sy == "ident":
                    v = Ident(self.tok.val, VARS, self.tok.text, self.tok.line)
                    v.vlev = self.level
                    v.owner = routine.sym
                    names.append(v)
                    self.enterid(v)
                    self.insymbol()
                else:
                    self.error(2)
                if self.sy not in {"comma", "colon"} | TYPEDELS:
                    self.error(6)
                    self.skip(fsys | {"comma", "colon", "semicolon"} | TYPEDELS)
                if self.sy != "comma":
                    break
                self.insymbol()
            if self.sy == "colon":
                self.insymbol()
            else:
                self.error(5)
            lsp = self.typ(fsys | {"semicolon"} | TYPEDELS)
            for v in names:
                v.idtype = lsp
                v.routine = routine
                routine.locals.append(v)
            if self.sy == "semicolon":
                self.insymbol()
                if self.sy not in fsys | {"ident"}:
                    self.error(6)
                    self.skip(fsys | {"ident"})
            else:
                self.error(14)
            if not (self.sy == "ident" or self.sy in TYPEDELS):
                break
