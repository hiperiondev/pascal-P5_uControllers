// grp_ordinal.c
// Group `ordinal`: `chr`, `succ` and `pred`, with the range checks of ISO 7185. `ord` is the identity on the ordinal
// value of its operand, so the compiler emits no service for it.
#include "pas_rt.h"

#if PAS_WITH_ORDINAL

// Raises TRAP_RANGE when `v` lies outside the range that the table entry `t` (lo, hi) describes; lo > hi describes no
// range.
static void check_range(const int32_t *t, int32_t v) {
    if (t[0] <= t[1] && (v < t[0] || v > t[1]))
        pas_trap(TRAP_RANGE);
}

static void ordinal_call(vm_thread_t **thread, uint8_t fn, uint32_t arg) {
    switch (fn) {
        case FFI_CHR: {
            int32_t v = pas_pop_int(thread);
            if (v < 0 || v > 255)
                pas_trap(TRAP_RANGE);
            PAS_RET_INT(thread, v);
        }
        case FFI_SUCC:
        case FFI_PRED: {
            const int32_t *t = pas_table(arg);
            int32_t a = pas_pop_int(thread);
            int32_t r = fn == FFI_SUCC ? pas_checked_add(a, 1) : pas_checked_sub(a, 1);
            check_range(t, r);
            PAS_RET_INT(thread, r);
        }
        default:
            pas_trap(TRAP_GROUP);
            return;
    }
}

static const uint8_t k_services[] = {PAS_GRP_ORDINAL_SERVICES};

const pas_group_t pas_group_ordinal = {PAS_GRP_ORDINAL, "ordinal", k_services, sizeof k_services,
                                       ordinal_call,    NULL,      NULL};

#endif
