"""Pascal type descriptors and the type compatibility rules of ISO 7185.

A type is described by an object of class Type whose `form` tells what it is:

    scalar    integer, real, char, boolean and declared enumerations
    subrange  a range of a host (ordinal) type
    pointer   pointer to a variable of type `eltype`
    power     set whose members have type `elset`
    arrays    array; `inxtype` is the index type, `aeltype` the component type
    records   record; the fields live in `fields`, `recvar` is the variant part
    files     file of `filtype`
    tagfld    tag field descriptor of a variant part
    variant   one variant of a variant part

`None` denotes an erroneous type; every check treats it as compatible with
everything so that one mistake is reported only once.
"""
from typing import TYPE_CHECKING, Dict, List, Optional

if TYPE_CHECKING:       # symtab imports this module, so the import is only for the annotations
    from .symtab import Ident

SCALAR, SUBRANGE, POINTER, POWER, ARRAYS, RECORDS, FILES, TAGFLD, VARIANT = (
    "scalar", "subrange", "pointer", "power", "arrays", "records", "files", "tagfld", "variant")

# Sizes (in bytes) of the reference Pascal-P5 machine, used only to decide when
# a declaration is too large (error 245).
INT_SIZE, REAL_SIZE, CHAR_SIZE, BOOL_SIZE, SET_SIZE, PTR_SIZE = 4, 8, 1, 1, 32, 4
MAXINT = 2147483647
# Largest value of the type `uint32`.
UINT_MAX = 4294967295
# Range of the 64-bit types `int64_t` and `uint64_t` (available only in 64-bit mode).
INT64_MIN = -(1 << 63)
INT64_MAX = (1 << 63) - 1
UINT64_MAX = (1 << 64) - 1
# Largest number of members of a set.
SET_LIMIT = 256


class Type:
    """A Pascal type."""

    def __init__(self, form: str, size: int = 1):
        self.form = form
        self.size = size
        self.packed = False
        self.conststr = False          # type of a string constant
        # scalar
        self.declared = False           # True for enumerations, False for the standard scalars
        self.name = ""                  # spelling used in messages
        self.consts: List["Ident"] = []  # enumeration constants in declaration order
        # subrange
        self.rangetype: Optional["Type"] = None
        self.min = 0
        self.max = 0
        # pointer
        self.eltype: Optional["Type"] = None
        # power
        self.elset: Optional["Type"] = None
        # arrays
        self.aeltype: Optional["Type"] = None
        self.inxtype: Optional["Type"] = None
        # records
        self.fields: Dict[str, "Ident"] = {}
        self.field_order: List["Ident"] = []
        self.recvar: Optional["Type"] = None
        self.disjoint = False  # variants occupy separate cells (option u)
        # files
        self.filtype: Optional["Type"] = None
        # tag field / variants
        self.tagfieldp: Optional["Ident"] = None
        self.tagtype: Optional["Type"] = None
        self.fstvar: Optional["Type"] = None
        self.nxtvar: Optional["Type"] = None
        self.subvar: Optional["Type"] = None
        self.varval = 0
        self.variants: List["Type"] = []
        # layout information filled by the back end
        self.layout = None

    def __repr__(self) -> str:
        return type_name(self)


def make_scalar(name: str, size: int) -> Type:
    t = Type(SCALAR, size)
    t.name = name
    return t


# Standard types. They are singletons: identity decides compatibility of scalars.
INTPTR = make_scalar("integer", INT_SIZE)
REALPTR = make_scalar("real", REAL_SIZE)
CHARPTR = make_scalar("char", CHAR_SIZE)
# `uint32`: unsigned 32 bits. A value lives in a cell as the bit pattern of the number, so 2**31 and above are the
# patterns that a signed integer reads as negative numbers.
UINTPTR = make_scalar("uint32", INT_SIZE)
# `int64_t` and `uint64_t`: 64-bit integers, declared only when the program is compiled for 64-bit mode (`--real64`).
# A value of these types lives in a memory cell as its 64-bit pattern.
I64PTR = make_scalar("int64_t", 8)
U64PTR = make_scalar("uint64_t", 8)
BOOLPTR = make_scalar("boolean", BOOL_SIZE)
BOOLPTR.declared = True      # false and true are enumeration constants
# The type of `nil`: a pointer that points to nothing.
NILPTR = Type(POINTER, PTR_SIZE)
NILPTR.name = "nil"
# Predeclared type `text`.
TEXTPTR = Type(FILES, 1)
TEXTPTR.filtype = CHARPTR
TEXTPTR.name = "text"


def make_named_range(name: str, lo: int, hi: int) -> Type:
    """A predeclared integer type with a fixed range: a subrange of `integer` that has a name of its own."""
    t = Type(SUBRANGE, INT_SIZE)
    t.rangetype = INTPTR
    t.min, t.max = lo, hi
    t.name = name
    return t


# The fixed-width integer types of C's <stdint.h> that are subranges of `integer`. `int32_t` is `integer` and `uint32_t`
# is `uint32`; `int64_t` and `uint64_t` are I64PTR and U64PTR.
INT8PTR = make_named_range("int8_t", -128, 127)
INT16PTR = make_named_range("int16_t", -32768, 32767)
UINT8PTR = make_named_range("uint8_t", 0, 255)
UINT16PTR = make_named_range("uint16_t", 0, 65535)

# Predeclared integer scalars, in the order of the usual arithmetic conversions (see `arith_type`).
INTEGRAL_HOSTS = (INTPTR, UINTPTR, I64PTR, U64PTR)
# Names of the types that exist only in 64-bit mode.
WIDE_TYPE_NAMES = ("int64_t", "uint64_t")


def int_const_type(value: int) -> Type:
    """Type of an integer constant: integer up to maxint, uint32 up to 4294967295, then int64_t up to its largest value
    and uint64_t above it (only a 64-bit program can write a constant that is larger than 4294967295)."""
    if value <= MAXINT:
        return INTPTR
    if value <= UINT_MAX:
        return UINTPTR
    return I64PTR if value <= INT64_MAX else U64PTR


def is_wide(t: Optional[Type]) -> bool:
    """True for `int64_t`, `uint64_t` and nothing else (these types have no subranges)."""
    return t is I64PTR or t is U64PTR


def is_unsigned_host(h: Optional[Type]) -> bool:
    return h is UINTPTR or h is U64PTR


def arith_type(a: Type, b: Type) -> Type:
    """The type of an operation on two integral types: the usual arithmetic conversions of C. Two types of one sign
    give the wider; with different signs the unsigned type wins unless the signed one is wider (`int64_t` holds every
    `uint32`). `a` and `b` are host types (integer, uint32, int64_t, uint64_t)."""
    if a is b:
        return a
    width = {INTPTR: 32, UINTPTR: 32, I64PTR: 64, U64PTR: 64}
    ua, ub = is_unsigned_host(a), is_unsigned_host(b)
    if ua == ub:
        return a if width[a] >= width[b] else b
    u, s = (a, b) if ua else (b, a)
    return u if width[u] >= width[s] else s


def is_scalar_type(t: Optional[Type]) -> bool:
    return t is not None and t.form in (SCALAR, SUBRANGE)


def host_type(t: Optional[Type]) -> Optional[Type]:
    """The scalar a subrange is based on (the type itself for the others)."""
    while t is not None and t.form == SUBRANGE:
        t = t.rangetype
    return t


def type_name(t: Optional[Type]) -> str:
    """A description of a type for messages."""
    if t is None:
        return "<unknown type>"
    if t.name:
        return t.name
    f = t.form
    if f == SUBRANGE:
        return f"{const_text(t.min, t.rangetype)}..{const_text(t.max, t.rangetype)}"
    if f == SCALAR:
        return "(" + ", ".join(c.name for c in t.consts) + ")"
    if f == POINTER:
        return "^" + (type_name(t.eltype) if t.eltype is not None else "?")
    if f == POWER:
        return "set of " + type_name(t.elset)
    if f == ARRAYS:
        return ("packed " if t.packed else "") + f"array [{type_name(t.inxtype)}] of {type_name(t.aeltype)}"
    if f == RECORDS:
        return "record"
    if f == FILES:
        return "file of " + type_name(t.filtype)
    return f


def const_text(value, ty: Optional[Type]) -> str:
    """Spelling of an ordinal constant of type `ty`."""
    h = host_type(ty)
    if h is not None and h.form == SCALAR:
        if h is CHARPTR:
            return repr(chr(value)) if 32 <= value < 127 else f"chr({value})"
        if h.declared and 0 <= value < len(h.consts):
            return h.consts[value].name
    return str(value)


def bounds(t: Optional[Type]):
    """(min, max) of an ordinal type, or None when it has no bounds."""
    if t is None:
        return None
    if t.form == SUBRANGE:
        return (t.min, t.max)
    if t.form == SCALAR:
        if t is INTPTR:
            return (-MAXINT, MAXINT)
        if t is UINTPTR:
            return (0, UINT_MAX)
        if t is I64PTR:
            return (INT64_MIN, INT64_MAX)
        if t is U64PTR:
            return (0, UINT64_MAX)
        if t is CHARPTR:
            return (0, 255)
        if t.declared:
            return (0, len(t.consts) - 1 if t is not BOOLPTR else 1)
    return None


def is_ordinal(t: Optional[Type]) -> bool:
    return t is not None and ((t.form == SCALAR and t is not REALPTR) or t.form == SUBRANGE)


def string_type(t: Optional[Type]) -> bool:
    """True for a packed array [1..n] of char, the type of a string constant."""
    if t is None or t.form != ARRAYS or not t.packed:
        return False
    if t.aeltype is not CHARPTR:
        return False
    lo = host_type(t.inxtype)
    b = bounds(t.inxtype)
    return (t.inxtype is not None and lo is INTPTR and b is not None and b[0] == 1
            and b[1] > 1)


def make_string_type(length: int) -> Type:
    """The type of a string constant of the given length: packed array [1..length] of char."""
    idx = Type(SUBRANGE, INT_SIZE)
    idx.rangetype = INTPTR
    idx.min, idx.max = 1, length
    t = Type(ARRAYS, length * CHAR_SIZE)
    t.packed = True
    t.conststr = True
    t.aeltype = CHARPTR
    t.inxtype = idx
    return t


def comptypes(a: Optional[Type], b: Optional[Type]) -> bool:
    """Compatibility of two types (ISO 7185 6.4.5)."""
    if a is b:
        return True
    if a is None or b is None:
        return True
    if a.form == b.form:
        f = a.form
        if f == SCALAR:
            return False
        if f == SUBRANGE:
            return comptypes(a.rangetype, b.rangetype)
        if f == POINTER:
            # nil is compatible with every pointer type
            return a is NILPTR or b is NILPTR or a.eltype is b.eltype and a.eltype is not None
        if f == POWER:
            return comptypes(a.elset, b.elset)
        if f == ARRAYS:
            if a.conststr or b.conststr:
                other = b if a.conststr else a
                mine = a if a.conststr else b
                return string_type(other) and other.size == mine.size
            return (comptypes(a.aeltype, b.aeltype) and comptypes(a.inxtype, b.inxtype)
                    and a.packed == b.packed and a.size == b.size)
        if f == RECORDS:
            return same_record(a, b)
        if f == FILES:
            return comptypes(a.filtype, b.filtype)
        return False
    if a.form == SUBRANGE:
        return comptypes(a.rangetype, b)
    if b.form == SUBRANGE:
        return comptypes(a, b.rangetype)
    return False


def string_or_same_bounds(a: Type, b: Type) -> bool:
    ba, bb = bounds(a.inxtype), bounds(b.inxtype)
    if ba is None or bb is None:
        return True
    return ba[1] - ba[0] == bb[1] - bb[0]


def same_record(a: Type, b: Type) -> bool:
    """Records are compatible when their fields have the same names and compatible types."""
    if len(a.field_order) != len(b.field_order) or (a.recvar is None) != (b.recvar is None):
        return False
    for x, y in zip(a.field_order, b.field_order):
        if x.name != y.name or not comptypes(x.idtype, y.idtype):
            return False
    return a.recvar is None or a.recvar is b.recvar


def contains_file(t: Optional[Type]) -> bool:
    """True if a value of type t is or contains a file."""
    if t is None:
        return False
    if t.form == FILES:
        return True
    if t.form == ARRAYS:
        return contains_file(t.aeltype)
    if t.form == RECORDS:
        return any(contains_file(f.idtype) for f in t.field_order) or contains_variant_file(t.recvar)
    return False


def contains_variant_file(v: Optional[Type]) -> bool:
    while v is not None:
        if v.form == TAGFLD:
            if any(contains_variant_file(x) for x in v.variants):
                return True
            return False
        if v.form == VARIANT:
            return False
        v = None
    return False


def type_size(t: Optional[Type]) -> int:
    return 1 if t is None else t.size


def is_text(t: Optional[Type]) -> bool:
    """True for the predeclared type `text`; `file of char` is an ordinary file without lines."""
    return t is not None and t.form == FILES and t is TEXTPTR
