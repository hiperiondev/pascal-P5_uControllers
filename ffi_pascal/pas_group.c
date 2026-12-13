// pas_group.c
// Registry of the groups of runtime services: which groups this runtime was built with, and the binding of the
// groups that a program needs (see pas_group.h).
#include <string.h>

#include "pas_group.h"

pas_group_call_t pas_group_route[256];

// Groups built into this runtime, indexed by identifier.
static const pas_group_t *const k_groups[PAS_GRP_COUNT] = {
#if PAS_WITH_MATH
    [PAS_GRP_MATH] = &pas_group_math,
#endif
#if PAS_WITH_REAL
    [PAS_GRP_REAL] = &pas_group_real,
#endif
#if PAS_WITH_ARITH
    [PAS_GRP_ARITH] = &pas_group_arith,
#endif
#if PAS_WITH_ORDINAL
    [PAS_GRP_ORDINAL] = &pas_group_ordinal,
#endif
#if PAS_WITH_HEAP
    [PAS_GRP_HEAP] = &pas_group_heap,
#endif
#if PAS_WITH_PACK
    [PAS_GRP_PACK] = &pas_group_pack,
#endif
#if PAS_WITH_FILE
    [PAS_GRP_FILE] = &pas_group_file,
#endif
#if PAS_WITH_TEXT
    [PAS_GRP_TEXT] = &pas_group_text,
#endif
#if PAS_WITH_REALIO
    [PAS_GRP_REALIO] = &pas_group_realio,
#endif
};

// Groups that each group uses, whether or not it is built.
static const uint32_t k_requires[PAS_GRP_COUNT] = {
    [PAS_GRP_MATH] = PAS_GRP_MATH_REQUIRES,     [PAS_GRP_REAL] = PAS_GRP_REAL_REQUIRES,
    [PAS_GRP_ARITH] = PAS_GRP_ARITH_REQUIRES,   [PAS_GRP_ORDINAL] = PAS_GRP_ORDINAL_REQUIRES,
    [PAS_GRP_HEAP] = PAS_GRP_HEAP_REQUIRES,     [PAS_GRP_PACK] = PAS_GRP_PACK_REQUIRES,
    [PAS_GRP_FILE] = PAS_GRP_FILE_REQUIRES,     [PAS_GRP_TEXT] = PAS_GRP_TEXT_REQUIRES,
    [PAS_GRP_REALIO] = PAS_GRP_REALIO_REQUIRES,
};

static const char *const k_names[PAS_GRP_COUNT] = {
    [PAS_GRP_MATH] = "math",       [PAS_GRP_REAL] = "real", [PAS_GRP_ARITH] = "arith",
    [PAS_GRP_ORDINAL] = "ordinal", [PAS_GRP_HEAP] = "heap", [PAS_GRP_PACK] = "pack",
    [PAS_GRP_FILE] = "file",       [PAS_GRP_TEXT] = "text", [PAS_GRP_REALIO] = "realio",
};

// Bits that stand for a group.
#define KNOWN_BITS ((1u << PAS_GRP_COUNT) - 1u)

static uint32_t g_bound; // groups bound by the last pas_group_bind()
// Order in which the groups were initialised, so that they shut down in the reverse order.
static int g_order[PAS_GRP_COUNT];
static int g_norder;

uint32_t pas_group_closure(uint32_t mask) {
    mask &= KNOWN_BITS;
    for (uint32_t before = 0; before != mask;) {
        before = mask;
        for (int g = 0; g < PAS_GRP_COUNT; g++)
            if (mask & PAS_BIT(g))
                mask |= k_requires[g];
    }
    return mask;
}

uint32_t pas_group_built(void) {
    uint32_t built = 0;
    for (int g = 0; g < PAS_GRP_COUNT; g++)
        if (k_groups[g])
            built |= PAS_BIT(g);
    return built;
}

uint32_t pas_group_missing(uint32_t mask) {
    return (pas_group_closure(mask) & ~pas_group_built()) | (mask & ~KNOWN_BITS);
}

const char *pas_group_name(int id) {
    return (id >= 0 && id < PAS_GRP_COUNT) ? k_names[id] : "?";
}

void pas_group_bind(uint32_t mask, FILE *in, FILE *out) {
    pas_group_unbind();
    mask = pas_group_closure(mask);
    // a group is initialised after the groups it requires
    int order[PAS_GRP_COUNT];
    int n = 0;
    for (uint32_t done = 0; done != mask;) {
        for (int g = 0; g < PAS_GRP_COUNT; g++) {
            if ((mask & PAS_BIT(g)) && !(done & PAS_BIT(g)) && (k_requires[g] & ~done) == 0) {
                done |= PAS_BIT(g);
                order[n++] = g;
            }
        }
    }
    for (int i = 0; i < n; i++) {
        const pas_group_t *grp = k_groups[order[i]];
        if (!grp)
            continue;
        for (uint32_t s = 0; s < grp->nservices; s++)
            pas_group_route[grp->services[s]] = grp->call;
        if (grp->init)
            grp->init(in, out);
        g_bound |= PAS_BIT(order[i]);
        g_order[g_norder++] = order[i];
    }
}

void pas_group_unbind(void) {
    while (g_norder > 0) {
        const pas_group_t *grp = k_groups[g_order[--g_norder]];
        if (grp && grp->shutdown)
            grp->shutdown();
    }
    memset(pas_group_route, 0, sizeof pas_group_route);
    g_bound = 0;
}
