// grp_pack.c
// Group `pack`: the standard procedures `pack` and `unpack`.
#include "pas_rt.h"

#if PAS_WITH_PACK

static void pack_call(vm_thread_t **thread, uint8_t fn, uint32_t arg) {
    if (fn != FFI_PACK && fn != FFI_UNPACK) {
        pas_trap(TRAP_GROUP);
        return;
    }
    // table: lo of the unpacked array, hi, lo of the packed array, hi, cells per element
    const int32_t *t = pas_table(arg);
    int32_t first, apack, aunpack;
    if (fn == FFI_PACK) {
        apack = pas_pop_int(thread);
        first = pas_pop_int(thread);
        aunpack = pas_pop_int(thread);
    } else {
        first = pas_pop_int(thread);
        aunpack = pas_pop_int(thread);
        apack = pas_pop_int(thread);
    }
    int32_t n = t[3] - t[2] + 1;
    if (first < t[0] || first > t[1]) {
        pas_trap(TRAP_RANGE);
        return;
    }
    if (first + n - 1 > t[1]) {
        pas_trap(fn == FFI_PACK ? TRAP_PACK : TRAP_UNPACK);
        return;
    }
    int32_t es = t[4];
    int32_t src = fn == FFI_PACK ? aunpack + (first - t[0]) * es : apack;
    int32_t dst = fn == FFI_PACK ? apack : aunpack + (first - t[0]) * es;
    if (pas_valid(src) && pas_valid(dst)) {
        for (int32_t i = 0; i < n * es; i++)
            if (pas_def[src + i] == CELL_UNDEF) {
                pas_trap(TRAP_UNDEFINED);
                return;
            }
        memmove(&pas_mem[dst], &pas_mem[src], (size_t)n * es * sizeof pas_mem[0]);
        memmove(&pas_def[dst], &pas_def[src], (size_t)n * es);
    }
}

static const uint8_t k_services[] = {PAS_GRP_PACK_SERVICES};

const pas_group_t pas_group_pack = {PAS_GRP_PACK, "pack", k_services, sizeof k_services, pack_call, NULL, NULL};

#endif
