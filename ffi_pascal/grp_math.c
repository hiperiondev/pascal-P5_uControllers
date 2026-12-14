// grp_math.c
// Group `math`: the transcendental functions of ISO 7185 on reals: sin, cos, arctan, exp, ln and sqrt.
#include <tgmath.h> // sqrt, sin, ... pick the float or the double version from the type of the real

#include "pas_rt.h"

#if PAS_WITH_MATH

static void math_call(vm_thread_t **thread, uint8_t fn, uint32_t arg) {
    (void)arg;
    switch (fn) {
        case FFI_SQRT: {
            pas_real_t r = pas_pop_real(thread);
            if (r < 0) {
                pas_trap(TRAP_SQRT);
                PAS_RET_REAL(thread, 0);
            }
            PAS_RET_REAL(thread, sqrt(r));
        }
        case FFI_SIN:
            PAS_RET_REAL(thread, sin(pas_pop_real(thread)));
        case FFI_COS:
            PAS_RET_REAL(thread, cos(pas_pop_real(thread)));
        case FFI_EXP:
            PAS_RET_REAL(thread, pas_real_checked(exp(pas_pop_real(thread))));
        case FFI_LN: {
            pas_real_t r = pas_pop_real(thread);
            if (r <= 0) {
                pas_trap(TRAP_LN);
                PAS_RET_REAL(thread, 0);
            }
            PAS_RET_REAL(thread, log(r));
        }
        case FFI_ARCTAN:
            PAS_RET_REAL(thread, atan(pas_pop_real(thread)));
        default:
            pas_trap(TRAP_GROUP);
            return;
    }
}

static const uint8_t k_services[] = {PAS_GRP_MATH_SERVICES};

const pas_group_t pas_group_math = {PAS_GRP_MATH, "math", k_services, sizeof k_services, math_call, NULL, NULL};

#endif
