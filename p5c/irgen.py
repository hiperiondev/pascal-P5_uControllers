"""Translation of the typed syntax tree into IR (see ir.py)."""
from typing import List

from . import nodes as N
from .ir import Function, Ins, Module
from .irgen_stmt import StmtGen
from . import ptypes as T
from .layout import file_cells


class IRGenerator(StmtGen):
    """Walks every routine of a program and produces an IR module."""

    def generate(self) -> Module:
        prog = self.program
        # an external routine is a host function: it has no frame, no label and no code
        routines: List[N.Routine] = [prog.main] + [r for r in prog.all_routines if not r.sym.externl]
        for i, r in enumerate(routines):
            self.rlabels[r] = f"R{i}_{r.name}"
            self.assign_frame(r)
        taken = [r for r in routines if r.address_taken]
        for i, r in enumerate(taken):
            r.proc_id = i
        self.proc_sizes = self.module.table(*[self.frames[r] for r in taken]) if taken else 0
        self.dispatch_label = "dispatch"
        for r in routines:
            self.gen_routine(r, r is prog.main)
        if taken:
            self.gen_dispatch(taken)
        self.gen_imports(prog.main)
        self.module.main_frame = self.frames[prog.main]
        return self.module

    def gen_imports(self, main: N.Routine) -> None:
        """Bind every external routine that the program calls, before the main program runs: a host function that
        is not registered stops the program at its start, not at the first call."""
        if not self.imports:
            return
        fn = next(f for f in self.module.functions if f.label == self.rlabels[main])
        line = main.line
        binds = [Ins("ffi", "XIMPORT", table, line) for table in self.imports]
        fn.code[1:1] = binds        # after the label of the main program

    def gen_dispatch(self, taken: List[N.Routine]) -> None:
        """Code that continues a call through a procedural value in the routine whose number is the
        only local of the running VM frame (a binary search over the numbers)."""
        self.routine = None
        self.code = []
        self.line = 0
        self.place(self.dispatch_label)

        def search(lo: int, hi: int) -> None:
            if lo == hi:
                self.emit("jmp", self.rlabels[taken[lo]])
                return
            mid = (lo + hi + 1) // 2
            upper = self.new_label("dispatch")
            self.emit("local", 0)
            self.iconst(mid)
            self.vm("LT")
            self.emit("jz", upper)
            search(lo, mid - 1)
            self.place(upper)
            search(mid, hi)

        search(0, len(taken) - 1)
        fn = Function("dispatch", self.dispatch_label)
        fn.code = self.code
        self.module.functions.append(fn)

    def bind_external_files(self) -> None:
        """Create the predeclared files prd and prr, open them, and bind every file of the program
        heading (other than input and output) to the host file of the same name."""
        main = self.program.main
        if self.program.check_var_blocks:
            self.ffi("SETOPT", 1)
        host_files = [f for f in self.program.std_files if f.name in ("prd", "prr")]
        for f in self.program.std_files:
            self.ffi("AV", f.off)
            if f.name in ("input", "output"):
                self.ffi("STDFILE", 0 if f.name == "input" else 1)
                self.ffi("STI", 0)
            else:
                self.ffi("FINIT", 0)
        bound = [(f.off, f.name) for f in host_files]
        bound += [(v.off, v.name) for v in main.locals
                  if v.name in self.program.header and v.idtype is not None and v.idtype.form == T.FILES]
        for off, name in bound:
            self.ffi("AV", off)
            self.ffi("EXTFILE", self.module.string(name))
        # prd is open for reading and prr for writing from the start of the program
        for f in host_files:
            self.ffi("LDV", f.off)
            self.ffi("RESET" if f.name == "prd" else "REWRITE", 0)

    def gen_routine(self, r: N.Routine, is_main: bool) -> None:
        self.routine = r
        self.code = []
        self.frame_next = r.base_size
        self.frame_max = r.base_size
        self.line = r.line
        self.with_depth = 0
        label = self.rlabels[r]
        self.place(label)
        # create the file objects held by the variables of the block
        for v in r.locals:
            handles: list = []
            file_cells(v.idtype, v.off, handles)
            for off, esize in handles:
                self.ffi("AV", off)
                self.ffi("FINIT", esize)
        if is_main:
            self.bind_external_files()
        if r.body is not None:
            self.gen_stmt(r.body)
        self.line = r.end_line or self.line
        if is_main:
            self.emit("halt")
        elif r.result is not None:
            self.ffi("LDV", self.loc(r.result))
            self.ffi("FLEAVE")
            self.emit("retv")
        else:
            self.ffi("FLEAVE")
            self.emit("ret")
        self.frames[r].value = self.frame_max
        fn = Function(r.name, label)
        fn.frame = self.frames[r]
        fn.code = self.code
        self.module.functions.append(fn)
