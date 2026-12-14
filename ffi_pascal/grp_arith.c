// grp_arith.c
// Group `arith`: `abs` and `sqr` of an integer, `odd`, and the checked arithmetic and the comparison of `uint32`
// (the unsigned 32-bit type; its value is the bit pattern of the 32-bit cell read as unsigned). The versions of `abs`
// and `sqr` for reals belong to the group `real`.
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
        default:
            pas_trap(TRAP_GROUP);
            return;
    }
}

static const uint8_t k_services[] = {PAS_GRP_ARITH_SERVICES};

const pas_group_t pas_group_arith = {PAS_GRP_ARITH, "arith", k_services, sizeof k_services, arith_call, NULL, NULL};

#endif
