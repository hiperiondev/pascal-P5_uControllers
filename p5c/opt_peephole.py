"""Local rewrites of the IR: peephole patterns, constant folding, algebraic simplification and comparison inversion.

Every rule looks at the end of the instruction list that is being built and rewrites it when a pattern matches; the
rules are tried again after each rewrite, so the result of one can feed another. All of them preserve the run-time
checks of the program: a check disappears only when its operand is a constant (or a value of a known range) that
passes it, and an operation is folded only when its result is inside the Pascal range, so the run time still reports
an overflow or a division by zero.

Rules, in the order they are tried:

    fusions of services          B2I+I2B, NOT+NOT, AV+ADDO, AV+LDI, SLINK+FNEW, STF+FENTER, the store and reload of a
                                 function result, v := v + k
    constant folding             NEGC, ADDC, SUBC, MULC, DIVC and MODC of two constants, ODD, ABSI, SQRI, CHR, SUCC and PRED of a
                                 constant, a comparison of two constants that is converted (B2I) or tested (jz)
    constant operands            `x op k` takes the constant in the argument of the service (ADDK, SUBK, MULK, DIVK,
                                 MODK); `k + x` and `k * x` are commuted first, whatever `x` computes
    strength reduction           `x * x` of a variable is `sqr x`; `x <> 0` is the conversion of `x` to a BOOL
    redundant checks             a range check that a previous check or the range of the value already implies
"""
from typing import List

from .ir import Ins, Module, value_of
from .opt_common import INVERSE_COMPARISON, MAXINT, Stats, is_int32, is_ins, operand_start

# checked arithmetic services and the form that takes a constant second operand
CONSTANT_FORM = {"ADDC": "ADDK", "SUBC": "SUBK", "MULC": "MULK", "DIVC": "DIVK", "MODC": "MODK"}
# services that give the same result for `a op b` and `b op a`
COMMUTATIVE = ("ADDC", "MULC")
# integer comparisons of the VM and what they compute
COMPARE = {
    "LT": lambda a, b: a < b, "LTE": lambda a, b: a <= b, "GT": lambda a, b: a > b, "GTE": lambda a, b: a >= b,
    "EQU": lambda a, b: a == b,
}


def _ffi_loc(i: Ins):
    return value_of(i.b)


def _constant_operand(k: int, service: str) -> bool:
    """True when `service` has a form that takes the constant `k` as its second operand."""
    if service not in CONSTANT_FORM:
        return False
    if service == "DIVC":
        return k != 0
    if service == "MODC":
        return k > 0
    return True


def _signed_step(i: Ins) -> int:
    return i.b if i.a == "ADDK" else -i.b


def _fold_binary(service: str, a: int, b: int):
    """Result of the checked service on two constants; None when it is not defined or leaves the Pascal range."""
    if service == "ADDC":
        r = a + b
    elif service == "SUBC":
        r = a - b
    elif service == "MULC":
        r = a * b
    elif service == "DIVC":
        if b == 0:
            return None
        r = abs(a) // abs(b)
        r = r if (a < 0) == (b < 0) else -r
    elif service == "MODC":
        if b <= 0:
            return None
        r = a % b                       # the remainder of Pascal `mod` is never negative
    else:
        return None
    return r if -MAXINT <= r <= MAXINT else None


def _const_bool_before(out: List[Ins], end: int):
    """(value, start) when `out[start:end]` computes a BOOL that is known at compile time, else None.

    The BOOL is the comparison of two integer constants, or the test of a constant (`I2B`), followed by any number
    of logical negations."""
    k = end
    negations = 0
    while k > 0 and is_ins(out[k - 1], "vm", "NOT"):
        k -= 1
        negations += 1
    if k >= 3 and out[k - 1].op == "vm" and out[k - 1].a in COMPARE and out[k - 2].op == "iconst" \
            and out[k - 3].op == "iconst":
        value = COMPARE[out[k - 1].a](out[k - 3].a, out[k - 2].a)
        start = k - 3
    elif k >= 2 and is_ins(out[k - 1], "ffi", "I2B") and out[k - 2].op == "iconst":
        value = out[k - 2].a != 0
        start = k - 2
    else:
        return None
    return value != bool(negations & 1), start


# ---------------------------------------------------------------------------------------------------------------------
# Rules. Each takes the instructions built so far, the module and the statistics; it returns True after a rewrite.
# ---------------------------------------------------------------------------------------------------------------------

def _bool_round_trip(out: List[Ins], module: Module, st: Stats) -> bool:
    if len(out) >= 2 and is_ins(out[-2], "ffi", "B2I") and is_ins(out[-1], "ffi", "I2B"):
        del out[-2:]
        return True
    return False


def _double_negation(out: List[Ins], module: Module, st: Stats) -> bool:
    if len(out) >= 2 and is_ins(out[-2], "vm", "NOT") and is_ins(out[-1], "vm", "NOT"):
        del out[-2:]
        return True
    return False


def _address_offset(out: List[Ins], module: Module, st: Stats) -> bool:
    if len(out) >= 2 and is_ins(out[-2], "ffi", "AV") and is_ins(out[-1], "ffi", "ADDO"):
        out[-2].b = out[-2].b + out[-1].b
        del out[-1]
        return True
    return False


def _address_load(out: List[Ins], module: Module, st: Stats) -> bool:
    if len(out) >= 2 and is_ins(out[-2], "ffi", "AV") and is_ins(out[-1], "ffi", "LDI"):
        out[-2].a = "LDV"
        out[-2].b = out[-2].b + out[-1].b
        del out[-1]
        return True
    return False


def _frame_creation(out: List[Ins], module: Module, st: Stats) -> bool:
    # the static link and the frame in one service
    if len(out) >= 2 and is_ins(out[-2], "ffi", "SLINK") and is_ins(out[-1], "ffi", "FNEW"):
        out[-2].a = "FNEWS"
        out[-2].b = module.table(value_of(out[-2].b), value_of(out[-1].b))
        del out[-1]
        return True
    return False


def _frame_entry(out: List[Ins], module: Module, st: Stats) -> bool:
    # the last argument and the entry into the frame in one service
    if len(out) >= 2 and is_ins(out[-2], "ffi", "STF") and is_ins(out[-1], "ffi", "FENTER"):
        out[-2].a = "STFENTER"
        del out[-1]
        return True
    return False


def _result_reload(out: List[Ins], module: Module, st: Stats) -> bool:
    # the value that is stored in a local of the frame and loaded again just before the frame is released stays on
    # the stack
    if (len(out) >= 3 and is_ins(out[-3], "ffi", "STV") and is_ins(out[-2], "ffi", "LDV")
            and is_ins(out[-1], "ffi", "FLEAVE") and out[-3].b == out[-2].b and (_ffi_loc(out[-3]) >> 24) == 0):
        del out[-3:-1]
        return True
    return False


def _negated_constant(out: List[Ins], module: Module, st: Stats) -> bool:
    if len(out) >= 2 and is_ins(out[-2], "iconst") and is_ins(out[-1], "ffi", "NEGC"):
        out[-2].a = -out[-2].a
        del out[-1]
        st.folded += 1
        return True
    return False


def _binary_of_constants(out: List[Ins], module: Module, st: Stats) -> bool:
    if (len(out) >= 3 and is_ins(out[-3], "iconst") and is_ins(out[-2], "iconst") and out[-1].op == "ffi"
            and out[-1].a in CONSTANT_FORM):
        r = _fold_binary(out[-1].a, out[-3].a, out[-2].a)
        if r is not None:
            out[-3].a = r
            del out[-2:]
            st.folded += 1
            return True
    return False


def _unary_of_constant(out: List[Ins], module: Module, st: Stats) -> bool:
    if len(out) >= 2 and is_ins(out[-2], "iconst") and out[-1].op == "ffi":
        k, service = out[-2].a, out[-1].a
        if service == "ODD":
            r = k & 1
        elif service == "ABSI":
            r = abs(k)
        elif service == "SQRI":
            r = k * k
        elif service == "CHR":
            if not 0 <= k <= 255:
                return False                    # the run time reports the range error
            r = k
        elif service in ("SUCC", "PRED"):
            r = k + 1 if service == "SUCC" else k - 1
            lo, hi = module.tables[out[-1].b], module.tables[out[-1].b + 1]
            if lo <= hi and not lo <= r <= hi:
                return False                    # the run time reports the range error
        else:
            return False
        if -MAXINT <= r <= MAXINT:
            out[-2].a = r
            del out[-1]
            st.folded += 1
            return True
    return False


def _constant_bool_value(out: List[Ins], module: Module, st: Stats) -> bool:
    """A known BOOL that is converted to an integer is a constant."""
    if out and is_ins(out[-1], "ffi", "B2I"):
        found = _const_bool_before(out, len(out) - 1)
        if found is not None:
            value, start = found
            line = out[-1].line
            del out[start:]
            out.append(Ins("iconst", int(value), 0, line))
            st.folded += 1
            return True
    return False


def _constant_branch(out: List[Ins], module: Module, st: Stats) -> bool:
    """A conditional jump on a BOOL that is known at compile time is a jump or nothing."""
    if out and out[-1].op == "jz":
        found = _const_bool_before(out, len(out) - 1)
        if found is not None:
            value, start = found
            jump = out[-1]
            del out[start:]
            if not value:
                out.append(Ins("jmp", jump.a, 0, jump.line))
            st.branches += 1
            return True
    return False


def _constant_operand_form(out: List[Ins], module: Module, st: Stats) -> bool:
    # an arithmetic service whose second operand is a constant takes it as its argument
    if len(out) >= 2 and is_ins(out[-2], "iconst") and out[-1].op == "ffi" and _constant_operand(out[-2].a, out[-1].a):
        if len(out) >= 3 and is_ins(out[-3], "iconst") and _fold_binary(out[-1].a, out[-3].a, out[-2].a) is None:
            return False            # two constants whose result the run time must check
        out[-1].b = out[-2].a
        out[-1].a = CONSTANT_FORM[out[-1].a]
        del out[-2]
        return True
    return False


def _commuted_constant(out: List[Ins], module: Module, st: Stats) -> bool:
    """`k + x` and `k * x` are `x + k` and `x * k`, whatever `x` computes: the constant becomes the argument."""
    if not (out and out[-1].op == "ffi" and out[-1].a in COMMUTATIVE):
        return False
    end = len(out) - 1
    second = operand_start(module, out, end)
    if second is None or second < 1 or not is_ins(out[second - 1], "iconst"):
        return False
    if end - second == 1 and is_ins(out[second], "iconst"):
        return False                # two constants: folded, or kept for the run-time check
    out[-1].b = out[second - 1].a
    out[-1].a = CONSTANT_FORM[out[-1].a]
    del out[second - 1]
    return True


def _test_against_zero(out: List[Ins], module: Module, st: Stats) -> bool:
    """`x <> 0` is the conversion of the integer to a BOOL: no constant to push and no comparison to run (and a
    conversion that a `jz` follows is dropped by the packer)."""
    if (len(out) >= 3 and is_ins(out[-1], "vm", "NOT") and is_ins(out[-2], "vm", "EQU")
            and is_ins(out[-3], "iconst", 0)):
        out[-3] = Ins("ffi", "I2B", 0, out[-2].line)
        del out[-2:]
        return True
    return False


def _square(out: List[Ins], module: Module, st: Stats) -> bool:
    """The product of a variable by itself is its square."""
    if (len(out) >= 3 and is_ins(out[-1], "ffi", "MULC") and is_ins(out[-2], "ffi", "LDV")
            and is_ins(out[-3], "ffi", "LDV") and out[-2].b == out[-3].b):
        out[-1].a = "SQRI"
        out[-1].b = 0
        del out[-2]
        return True
    return False


def _increment(out: List[Ins], module: Module, st: Stats) -> bool:
    # v := v + k
    if (len(out) >= 3 and is_ins(out[-3], "ffi", "LDV") and out[-2].op == "ffi" and out[-2].a in ("ADDK", "SUBK")
            and is_ins(out[-1], "ffi", "STV") and out[-3].b == out[-1].b and is_int32(_signed_step(out[-2]))):
        step = _signed_step(out[-2])
        loc = out[-1].b
        out[-3].a = "INCV"
        out[-3].b = module.table(loc, step)
        del out[-2:]
        return True
    return False


def _implied_check(out: List[Ins], module: Module, st: Stats) -> bool:
    """A range check that the previous instruction already guarantees: the same or a narrower check before it, or a
    value that is 0 or 1 (`ODD`, `B2I`)."""
    if len(out) < 2 or not is_ins(out[-1], "ffi", "CHK"):
        return False
    t = module.tables
    lo, hi, trap = t[out[-1].b], t[out[-1].b + 1], t[out[-1].b + 2]
    before = out[-2]
    if is_ins(before, "ffi", "CHK"):
        known = (t[before.b], t[before.b + 1])
    elif before.op == "ffi" and before.a in ("ODD", "B2I"):
        known = (0, 1)
    else:
        return False
    if lo <= known[0] and known[1] <= hi:
        del out[-1]
        st.folded += 1
        return True
    return False


RULES = (
    _bool_round_trip, _double_negation, _address_offset, _address_load, _frame_creation, _frame_entry,
    _result_reload, _negated_constant, _binary_of_constants, _unary_of_constant, _constant_bool_value,
    _constant_branch, _commuted_constant, _constant_operand_form, _test_against_zero, _square, _increment,
    _implied_check,
)


def peephole(code: List[Ins], st: Stats, module: Module) -> bool:
    """Apply the rules to every instruction as it is appended; returns True when something changed."""
    out: List[Ins] = []
    changed = False
    for ins in code:
        out.append(ins)
        progress = True
        while progress:
            progress = False
            for rule in RULES:
                if rule(out, module, st):
                    st.peephole += 1
                    changed = progress = True
                    break
    code[:] = out
    return changed


def fold_checks(code: List[Ins], module: Module, st: Stats) -> bool:
    """Drop range checks applied to constants that satisfy them."""
    out: List[Ins] = []
    changed = False
    for ins in code:
        if is_ins(ins, "ffi", "CHK") and out and is_ins(out[-1], "iconst"):
            lo, hi = module.tables[ins.b], module.tables[ins.b + 1]
            if lo <= out[-1].a <= hi:
                st.folded += 1
                changed = True
                continue
        out.append(ins)
    code[:] = out
    return changed


def invert_comparisons(code: List[Ins], st: Stats) -> bool:
    """An integer comparison followed by a logical negation is the opposite comparison."""
    out: List[Ins] = []
    changed = False
    for ins in code:
        if is_ins(ins, "vm", "NOT") and out and is_ins(out[-1], "vm") and out[-1].a in INVERSE_COMPARISON:
            out[-1].a = INVERSE_COMPARISON[out[-1].a]
            st.peephole += 1
            changed = True
            continue
        out.append(ins)
    code[:] = out
    return changed
