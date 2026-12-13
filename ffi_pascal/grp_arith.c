// grp_arith.c
// Group `arith`: `abs` and `sqr` of an integer and `odd`. The versions of `abs` and `sqr` for reals belong to the
// group `real`.
#include "pas_rt.h"

#if PAS_WITH_ARITH

static void arith_call(vm_thread_t **thread, uint8_t fn, uint32_t arg) {
    (void)arg;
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
        default:
            pas_trap(TRAP_GROUP);
            return;
    }
}

static const uint8_t k_services[] = {PAS_GRP_ARITH_SERVICES};

const pas_group_t pas_group_arith = {PAS_GRP_ARITH, "arith", k_services, sizeof k_services, arith_call, NULL, NULL};

#endif
