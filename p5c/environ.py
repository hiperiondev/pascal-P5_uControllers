"""The standard (predeclared) environment of a Pascal program."""
from .symtab import Ident, Scope, TYPES, KONST, VARS, PROC, FUNC
from . import ptypes as T

# Standard procedures and functions (ISO 7185 level 0).
STD_PROCS = ("get", "put", "reset", "rewrite", "read", "readln", "write", "writeln", "page",
             "new", "dispose", "pack", "unpack")
STD_FUNCS = ("abs", "sqr", "trunc", "round", "ord", "chr", "odd", "pred", "succ", "eof", "eoln",
             "sin", "cos", "exp", "ln", "sqrt", "arctan")


# Order in which the reference compiler enters the predeclared names; it fixes the shape of the
# name tree that the spelling correction walks.
ENTRY_ORDER = (
    "integer", "real", "char", "boolean", "text", "false", "true", "input", "output", "prd", "prr",
    "get", "put", "reset", "rewrite", "read", "write", "pack", "unpack", "new", "readln", "writeln",
    "abs", "sqr", "trunc", "odd", "ord", "chr", "pred", "succ", "eof", "eoln",
    "sin", "cos", "exp", "sqrt", "ln", "arctan", "maxint", "round", "page", "dispose", "uint32",
    "int8_t", "int16_t", "int32_t", "uint8_t", "uint16_t", "uint32_t", "int64_t", "uint64_t",
)


def make_standard_scope(wide: bool = False) -> Scope:
    """Build the outermost scope that holds the predeclared identifiers.

    `wide` is the 64-bit mode (`--real64`): only then do the types `int64_t` and `uint64_t` exist."""
    sc = Scope()
    sc.kind = "block"
    made = {}

    types = [("integer", T.INTPTR), ("real", T.REALPTR), ("char", T.CHARPTR),
             ("boolean", T.BOOLPTR), ("text", T.TEXTPTR), ("uint32", T.UINTPTR),
             # the fixed-width integers of <stdint.h>: int32_t is `integer` and uint32_t is `uint32`
             ("int8_t", T.INT8PTR), ("int16_t", T.INT16PTR), ("int32_t", T.INTPTR),
             ("uint8_t", T.UINT8PTR), ("uint16_t", T.UINT16PTR), ("uint32_t", T.UINTPTR)]
    if wide:
        types += [("int64_t", T.I64PTR), ("uint64_t", T.U64PTR)]
    for name, ty in types:
        i = Ident(name, TYPES)
        i.idtype = ty
        made[name] = i
    # boolean enumeration constants
    for idx, name in enumerate(("false", "true")):
        i = Ident(name, KONST)
        i.idtype = T.BOOLPTR
        i.value = idx
        T.BOOLPTR.consts.append(i)
        made[name] = i
    i = Ident("maxint", KONST)
    i.idtype = T.INTPTR
    i.value = T.MAXINT
    made["maxint"] = i
    # `input`, `output`, `prd` and `prr` are text files of the standard environment. A cell of the main
    # program frame holds the handle of each one that the program uses, so that it can be passed as a
    # VAR parameter; `prd` and `prr` are bound to the host files of the same name.
    for name in ("input", "output", "prd", "prr"):
        i = Ident(name, VARS)
        i.idtype = T.TEXTPTR
        i.vlev = 1
        i.key = name
        made[name] = i
    for name in STD_PROCS:
        i = Ident(name, PROC)
        i.pfdeckind = "standard"
        i.key = name
        made[name] = i
    for name in STD_FUNCS:
        i = Ident(name, FUNC)
        i.pfdeckind = "standard"
        i.key = name
        made[name] = i
    for name in ENTRY_ORDER:
        if name in made:
            sc.enter(made[name])
    return sc


def dummy_idents():
    """Entries returned for undeclared identifiers: their type is erroneous (None), which
    silences the follow-up errors the missing declaration would otherwise cause."""
    u = {}
    for klass in (TYPES, KONST, VARS, PROC, FUNC, "field"):
        i = Ident("<undeclared>", klass)
        i.idtype = None
        i.pfdeckind = "declared"
        i.erroneous = True
        u[klass] = i
    return u
