// grp_real.c
// Group `real`: the type real. Conversion between real and integer (`trunc`, `round`, and the integer or `uint32`
// operand that becomes a real), the arithmetic and comparison of reals, `/`, real constants, and `abs` and `sqr` of a
// real. The real format of `write` and `read` is in the group `realio`, the functions of `math` in the group `math`.
#include <tgmath.h> // trunc, round, fabs: the float or the double version, as the type of the real says

#include "pas_rt.h"

#if PAS_WITH_REAL

static void real_call(vm_thread_t **thread, uint8_t fn, uint32_t arg) {
    switch (fn) {
        case FFI_TOREAL:
            PAS_RET_REAL(thread, (pas_real_t)pas_pop_int(thread));
        case FFI_UTOREAL:
            PAS_RET_REAL(thread, (pas_real_t)(uint32_t)pas_pop_int(thread));
#ifdef PAS_REAL64
        case FFI_LTOREAL: {
            int64_t v = pas_pop_i64(thread);
            PAS_RET_REAL(thread, arg ? (pas_real_t)(uint64_t)v : (pas_real_t)v);
        }
#endif
        case FFI_RADD:
        case FFI_RSUB:
        case FFI_RMUL: {
            pas_real_t b = pas_pop_real(thread), a = pas_pop_real(thread);
            PAS_RET_REAL(thread, pas_real_checked(fn == FFI_RADD ? a + b : fn == FFI_RSUB ? a - b : a * b));
        }
        case FFI_RCONST: {
            // the table holds the bits of the constant: one word for a float, the low and the high word for a double
            const int32_t *t = pas_table(arg);
#ifdef PAS_REAL64
            uint64_t bits = ((uint64_t)(uint32_t)t[1] << 32) | (uint32_t)t[0];
#else
            uint32_t bits = (uint32_t)t[0];
#endif
            pas_real_t d;
            memcpy(&d, &bits, sizeof d);
            PAS_RET_REAL(thread, d);
        }
        case FFI_TRUNC:
        case FFI_ROUND: {
            pas_real_t r = pas_pop_real(thread);
            pas_real_t d = fn == FFI_TRUNC ? trunc(r) : round(r);
            // the integer range is -maxint..maxint, so INT32_MIN is out of range as it is for the integer operations
            if (!(d > -2147483648.0 && d <= 2147483647.0)) {
                pas_trap(TRAP_REALBIG);
                PAS_RET_INT(thread, 0);
            }
            PAS_RET_INT(thread, (int32_t)d);
        }
        case FFI_ABSR:
            PAS_RET_REAL(thread, fabs(pas_pop_real(thread)));
        case FFI_NEGR:
            PAS_RET_REAL(thread, -pas_pop_real(thread));
        case FFI_SQRR: {
            pas_real_t r = pas_pop_real(thread);
            PAS_RET_REAL(thread, pas_real_checked(r * r));
        }
        case FFI_RDIV: {
            pas_real_t b = pas_pop_real(thread), a = pas_pop_real(thread);
            if (b == 0.0) {
                pas_trap(TRAP_ZERODIV);
                PAS_RET_REAL(thread, 0);
            }
            PAS_RET_REAL(thread, pas_real_checked(a / b));
        }
        case FFI_RELR: {
            pas_real_t b = pas_pop_real(thread), a = pas_pop_real(thread);
            int r = 0;
            switch (arg) {
                case 0:
                    r = a < b;
                    break;
                case 1:
                    r = a <= b;
                    break;
                case 2:
                    r = a > b;
                    break;
                case 3:
                    r = a >= b;
                    break;
                case 4:
                    r = a == b;
                    break;
                default:
                    r = a != b;
                    break;
            }
            PAS_RET_BOOL(thread, r);
        }
        default:
            pas_trap(TRAP_GROUP);
            return;
    }
}

static const uint8_t k_services[] = {PAS_GRP_REAL_SERVICES};

const pas_group_t pas_group_real = {PAS_GRP_REAL, "real", k_services, sizeof k_services, real_call, NULL, NULL};

#endif
