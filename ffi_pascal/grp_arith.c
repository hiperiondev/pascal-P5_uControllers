// grp_arith.c
// Group `arith`: `abs` and `sqr` of an integer, `odd`, and the checked arithmetic and the comparison of `uint32`
// (the unsigned 32-bit type; its value is the bit pattern of the 32-bit cell read as unsigned), and, in 64-bit mode,
// the integer types `int64_t` and `uint64_t` (the constants, the checked arithmetic, the comparison and the conversions
// between the integer types). The versions of `abs` and `sqr` for reals belong to the group `real`.
#include "pas_rt.h"

#if PAS_WITH_ARITH

// Pushes the result of a `uint32` operation, or raises `trap` and pushes 0 when `bad` is set.
static void put_uint(vm_thread_t **thread, int bad, uint32_t v, int trap) {
    if (bad) {
        pas_trap(trap);
        v = 0;
    }
    pas_push_int(thread, (int32_t)v);
}

#ifdef PAS_REAL64
// ---- int64_t and uint64_t. A value is the 64-bit pattern of a cell; the type tells how to read it.

// Kinds of integer type of FFI_LCONV.
enum { KIND_INT = 0, KIND_UINT = 1, KIND_I64 = 2, KIND_U64 = 3 };

// Sign and magnitude of an integer: the value is `neg ? -mag : mag`.
typedef struct {
    int neg;
    uint64_t mag;
} wide_t;

// Reads the operand of a conversion that has the given kind.
static wide_t wide_read(vm_thread_t **thread, int kind) {
    wide_t w = {0, 0};
    switch (kind) {
        case KIND_INT: {
            int32_t v = pas_pop_int(thread);
            w.neg = v < 0;
            w.mag = v < 0 ? (uint64_t)0 - (uint64_t)(int64_t)v : (uint64_t)v;
            break;
        }
        case KIND_UINT:
            w.mag = (uint32_t)pas_pop_int(thread);
            break;
        case KIND_I64: {
            int64_t v = pas_pop_i64(thread);
            w.neg = v < 0;
            w.mag = v < 0 ? (uint64_t)0 - (uint64_t)v : (uint64_t)v;
            break;
        }
        default:
            w.mag = (uint64_t)pas_pop_i64(thread);
            break;
    }
    return w;
}

// Pushes `w` as a value of the given kind, or raises TRAP_RANGE (and pushes 0) when the kind cannot hold it.
static void wide_write(vm_thread_t **thread, wide_t w, int kind) {
    int ok;
    switch (kind) {
        case KIND_INT:
            // the range of `integer` is -maxint..maxint
            ok = w.mag <= (uint64_t)INT32_MAX;
            pas_push_int(thread, ok ? (int32_t)(w.neg ? -(int64_t)w.mag : (int64_t)w.mag) : 0);
            break;
        case KIND_UINT:
            ok = (!w.neg || w.mag == 0) && w.mag <= UINT32_MAX;
            pas_push_int(thread, ok ? (int32_t)(uint32_t)w.mag : 0);
            break;
        case KIND_I64:
            ok = w.neg ? w.mag <= (uint64_t)1 << 63 : w.mag <= (uint64_t)INT64_MAX;
            pas_push_i64(thread, ok ? (int64_t)(w.neg ? (uint64_t)0 - w.mag : w.mag) : 0);
            break;
        default:
            ok = !w.neg || w.mag == 0;
            pas_push_i64(thread, ok ? (int64_t)w.mag : 0);
            break;
    }
    if (!ok)
        pas_trap(TRAP_RANGE);
}

// Pushes the result of a 64-bit operation, or raises `trap` and pushes 0 when `bad` is set.
static void put_wide(vm_thread_t **thread, int bad, uint64_t v, int trap) {
    if (bad) {
        pas_trap(trap);
        v = 0;
    }
    pas_push_i64(thread, (int64_t)v);
}

// Arithmetic of int64_t (arg 0) and uint64_t (arg 1).
static void wide_arith(vm_thread_t **thread, uint8_t fn, uint32_t arg) {
    int uns = (int)(arg & 1);
    if (fn == FFI_LNEG || fn == FFI_LABS) {
        int64_t a = pas_pop_i64(thread);
        if (a == INT64_MIN) {
            put_wide(thread, 1, 0, TRAP_OVERFLOW);
            return;
        }
        put_wide(thread, 0, (uint64_t)(fn == FFI_LNEG ? -a : (a < 0 ? -a : a)), TRAP_OVERFLOW);
        return;
    }
    if (fn == FFI_LSQR) {
        uint64_t a = (uint64_t)pas_pop_i64(thread), r = 0;
        int bad;
        if (uns) {
            bad = __builtin_mul_overflow(a, a, &r);
        } else {
            int64_t sr = 0;
            bad = __builtin_mul_overflow((int64_t)a, (int64_t)a, &sr);
            r = (uint64_t)sr;
        }
        put_wide(thread, bad, r, TRAP_OVERFLOW);
        return;
    }
    uint64_t ub = (uint64_t)pas_pop_i64(thread), ua = (uint64_t)pas_pop_i64(thread), r = 0;
    int64_t sa = (int64_t)ua, sb = (int64_t)ub, sr = 0;
    int bad = 0;
    switch (fn) {
        case FFI_LADD:
            bad = uns ? __builtin_add_overflow(ua, ub, &r) : __builtin_add_overflow(sa, sb, &sr);
            break;
        case FFI_LSUB:
            bad = uns ? __builtin_sub_overflow(ua, ub, &r) : __builtin_sub_overflow(sa, sb, &sr);
            break;
        case FFI_LMUL:
            bad = uns ? __builtin_mul_overflow(ua, ub, &r) : __builtin_mul_overflow(sa, sb, &sr);
            break;
        case FFI_LDIV:
            if (ub == 0) {
                put_wide(thread, 1, 0, TRAP_ZERODIV);
                return;
            }
            if (uns)
                r = ua / ub;
            else if (sa == INT64_MIN && sb == -1)
                bad = 1;
            else
                sr = sa / sb;
            break;
        default: // FFI_LMOD: the divisor must be positive, the result is not negative
            if (uns ? ub == 0 : sb <= 0) {
                put_wide(thread, 1, 0, TRAP_MODDIV);
                return;
            }
            if (uns) {
                r = ua % ub;
            } else {
                sr = sa % sb;
                if (sr < 0)
                    sr += sb;
            }
            break;
    }
    put_wide(thread, bad, uns ? r : (uint64_t)sr, TRAP_OVERFLOW);
}

// Comparison of two 64-bit integers: arg = relation | (unsigned << 3).
static void wide_compare(vm_thread_t **thread, uint32_t arg) {
    uint64_t ub = (uint64_t)pas_pop_i64(thread), ua = (uint64_t)pas_pop_i64(thread);
    int lt, eq = ua == ub;
    if (arg & 8)
        lt = ua < ub;
    else
        lt = (int64_t)ua < (int64_t)ub;
    switch (arg & 7) {
        case 0:
            PAS_RET_BOOL(thread, lt);
        case 1:
            PAS_RET_BOOL(thread, lt || eq);
        case 2:
            PAS_RET_BOOL(thread, !lt && !eq);
        case 3:
            PAS_RET_BOOL(thread, !lt);
        case 4:
            PAS_RET_BOOL(thread, eq);
        default:
            PAS_RET_BOOL(thread, !eq);
    }
}
#endif

static void arith_call(vm_thread_t **thread, uint8_t fn, uint32_t arg) {
    switch (fn) {
        case FFI_ABSI: {
            int32_t a = pas_pop_int(thread);
            PAS_RET_INT(thread, a < 0 ? pas_checked_sub(0, a) : a);
        }
        case FFI_SQRI: {
            int32_t a = pas_pop_int(thread);
            PAS_RET_INT(thread, pas_checked_mul(a, a));
        }
        case FFI_ODD:
            PAS_RET_INT(thread, pas_pop_int(thread) & 1);
        case FFI_UADD:
        case FFI_USUB:
        case FFI_UMUL: {
            uint32_t b = (uint32_t)pas_pop_int(thread), a = (uint32_t)pas_pop_int(thread), r = 0;
            int bad;
            if (fn == FFI_UADD)
                bad = __builtin_add_overflow(a, b, &r);
            else if (fn == FFI_USUB)
                bad = __builtin_sub_overflow(a, b, &r);
            else
                bad = __builtin_mul_overflow(a, b, &r);
            put_uint(thread, bad, r, TRAP_OVERFLOW);
            return;
        }
        case FFI_UDIV:
        case FFI_UMOD: {
            uint32_t b = (uint32_t)pas_pop_int(thread), a = (uint32_t)pas_pop_int(thread);
            put_uint(thread, b == 0, b == 0 ? 0 : (fn == FFI_UDIV ? a / b : a % b),
                     fn == FFI_UDIV ? TRAP_ZERODIV : TRAP_MODDIV);
            return;
        }
        case FFI_USQR: {
            uint32_t a = (uint32_t)pas_pop_int(thread), r = 0;
            int bad = __builtin_mul_overflow(a, a, &r);
            put_uint(thread, bad, r, TRAP_OVERFLOW);
            return;
        }
        case FFI_UCMP: {
            uint32_t b = (uint32_t)pas_pop_int(thread), a = (uint32_t)pas_pop_int(thread);
            switch (arg) {
                case 0:
                    PAS_RET_BOOL(thread, a < b);
                case 1:
                    PAS_RET_BOOL(thread, a <= b);
                case 2:
                    PAS_RET_BOOL(thread, a > b);
                case 3:
                    PAS_RET_BOOL(thread, a >= b);
                case 4:
                    PAS_RET_BOOL(thread, a == b);
                default:
                    PAS_RET_BOOL(thread, a != b);
            }
        }
#ifdef PAS_REAL64
        case FFI_LCONST: {
            // the table holds the low and the high word of the constant
            const int32_t *t = pas_table(arg);
            pas_push_i64(thread, (int64_t)(((uint64_t)(uint32_t)t[1] << 32) | (uint32_t)t[0]));
            return;
        }
        case FFI_LADD:
        case FFI_LSUB:
        case FFI_LMUL:
        case FFI_LDIV:
        case FFI_LMOD:
        case FFI_LNEG:
        case FFI_LABS:
        case FFI_LSQR:
            wide_arith(thread, fn, arg);
            return;
        case FFI_LCMP:
            wide_compare(thread, arg);
            return;
        case FFI_LODD:
            PAS_RET_INT(thread, (int32_t)(pas_pop_i64(thread) & 1));
        case FFI_LCONV: {
            wide_t w = wide_read(thread, (int)(arg >> 2) & 3);
            wide_write(thread, w, (int)arg & 3);
            return;
        }
#endif
        default:
            pas_trap(TRAP_GROUP);
            return;
    }
}

static const uint8_t k_services[] = {PAS_GRP_ARITH_SERVICES};

const pas_group_t pas_group_arith = {PAS_GRP_ARITH, "arith", k_services, sizeof k_services, arith_call, NULL, NULL};

#endif
