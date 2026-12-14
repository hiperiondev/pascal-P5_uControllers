// grp_heap.c
// Group `heap`: dynamic variables. `new` and `dispose`, with and without the constants that select a variant. The
// group keeps the disposed blocks, which a later `new` reuses (adjacent blocks merge and a block that is larger than
// the request is split), and the records that were allocated with explicit variant tags, so that the checks of ISO 7185
// on them can be made.
#include "pas_rt.h"
#include "pas_file.h"

#if PAS_WITH_HEAP

// Disposed blocks. The size cell of a block is the cell before its first cell; a block together with its size cell
// takes `size + 1` cells of the arena.
typedef struct {
    uint32_t addr;
    uint32_t size;
} free_block_t;
static free_block_t *g_free = NULL;
static uint32_t g_nfree = 0;
static uint32_t g_capfree = 0;

static pas_tagblk_t *g_tagblks = NULL;
static uint32_t g_ntagblks = 0, g_captagblks = 0;

pas_tagblk_t *pas_tagblk_of(uint32_t addr) {
    for (uint32_t i = 0; i < g_ntagblks; i++)
        if (g_tagblks[i].addr == addr)
            return &g_tagblks[i];
    return NULL;
}

// Removes the entry `i` of the list of disposed blocks.
static void free_remove(uint32_t i) {
    g_free[i] = g_free[--g_nfree];
}

uint32_t pas_heap_alloc(uint32_t size) {
    // best fit: the smallest disposed block that holds the request
    uint32_t best = g_nfree;
    for (uint32_t i = 0; i < g_nfree; i++) {
        if (g_free[i].size >= size && (best == g_nfree || g_free[i].size < g_free[best].size)) {
            best = i;
            if (g_free[i].size == size)
                break;
        }
    }
    if (best == g_nfree)
        return pas_arena_alloc(size);
    uint32_t a = g_free[best].addr;
    uint32_t have = g_free[best].size;
    free_remove(best);
    // the rest of a larger block (at least a size cell and one cell) stays free
    if (have >= size + 2) {
        uint32_t rest = a + size + 1;
        uint32_t rest_size = have - size - 1;
        pas_mem[rest - 1] = (int32_t)rest_size;
        pas_def[rest - 1] = 1;
        pas_mem[a - 1] = (int32_t)size;
        if (g_nfree == g_capfree) {
            g_capfree = g_capfree ? g_capfree * 2 : 64;
            g_free = pas_xrealloc(g_free, g_capfree * sizeof *g_free);
        }
        g_free[g_nfree].addr = rest;
        g_free[g_nfree].size = rest_size;
        g_nfree++;
    }
    memset(&pas_def[a], CELL_UNDEF, size);
    pas_def[a - 1] = 1;
    return a;
}

static void heap_free(uint32_t addr) {
    uint32_t size = (uint32_t)pas_mem[addr - 1];
    // merge the block with the disposed blocks that touch it
    for (uint32_t i = 0; i < g_nfree;) {
        if (g_free[i].addr + g_free[i].size + 1 == addr) {
            // the disposed block ends where this one starts
            size += g_free[i].size + 1;
            addr = g_free[i].addr;
            free_remove(i);
            i = 0;
        } else if (addr + size + 1 == g_free[i].addr) {
            // the disposed block starts where this one ends
            size += g_free[i].size + 1;
            free_remove(i);
            i = 0;
        } else {
            i++;
        }
    }
    pas_mem[addr - 1] = (int32_t)size;
    memset(&pas_def[addr], CELL_DEAD, size);
    if (g_nfree == g_capfree) {
        g_capfree = g_capfree ? g_capfree * 2 : 64;
        g_free = pas_xrealloc(g_free, g_capfree * sizeof *g_free);
    }
    g_free[g_nfree].addr = addr;
    g_free[g_nfree].size = size;
    g_nfree++;
}

static void heap_init(FILE *in, FILE *out) {
    (void)in;
    (void)out;
    for (uint32_t i = 0; i < g_ntagblks; i++)
        free(g_tagblks[i].tags);
    g_nfree = 0;
    g_ntagblks = 0;
}

static void heap_shutdown(void) {
    for (uint32_t i = 0; i < g_ntagblks; i++)
        free(g_tagblks[i].tags);
    free(g_free);
    free(g_tagblks);
    g_free = NULL;
    g_tagblks = NULL;
    g_nfree = g_capfree = 0;
    g_ntagblks = g_captagblks = 0;
}

static void heap_call(vm_thread_t **thread, uint8_t fn, uint32_t arg) {
    switch (fn) {
        case FFI_NEW:
            PAS_RET_INT(thread, (int32_t)pas_heap_alloc(arg));
        case FFI_NEWT: {
            // table: cells, number of tags, then (tag field offset, tag value, variant) for every tag
            const int32_t *t = pas_table(arg);
            uint32_t a = pas_heap_alloc((uint32_t)t[0]);
            if (a && t[1] > 0) {
                if (g_ntagblks == g_captagblks) {
                    g_captagblks = g_captagblks ? g_captagblks * 2 : 16;
                    g_tagblks = pas_xrealloc(g_tagblks, g_captagblks * sizeof *g_tagblks);
                }
                pas_tagblk_t *tb = &g_tagblks[g_ntagblks++];
                tb->addr = a;
                tb->ntags = t[1];
                tb->tags = pas_xrealloc(NULL, (size_t)t[1] * sizeof *tb->tags);
                for (int i = 0; i < tb->ntags; i++) {
                    tb->tags[i] = t[4 + 3 * i];
                    if (t[2 + 3 * i] >= 0) {
                        pas_mem[a + t[2 + 3 * i]] = t[3 + 3 * i];
                        pas_def[a + t[2 + 3 * i]] = CELL_INT;
                    }
                }
            }
            PAS_RET_INT(thread, (int32_t)a);
        }
        case FFI_DISPOSE:
        case FFI_DISPT: {
            // DISPT table: number of tags, tags...
            const int32_t *t = fn == FFI_DISPT ? pas_table(arg) : NULL;
            int32_t a = pas_pop_int(thread);
            if (a == 0) {
                pas_trap(TRAP_DISPNIL);
                return;
            }
            if (!pas_valid(a))
                return;
            if (pas_def[a] == CELL_DEAD) {
                pas_trap(TRAP_DEADPTR);
                return;
            }
            uint32_t size = (uint32_t)pas_mem[a - 1];
            if (pas_ref_in((uint32_t)a, (uint32_t)a + size, 1)) {
                pas_trap(TRAP_DISPWITH);
                return;
            }
            if (pas_ref_in((uint32_t)a, (uint32_t)a + size, 0)) {
                pas_trap(TRAP_DISPVARREF);
                return;
            }
            pas_tagblk_t *tb = pas_tagblk_of((uint32_t)a);
            int ntags = t ? t[0] : 0;
            if ((tb != NULL) != (ntags > 0) || (tb && tb->ntags != ntags)) {
                pas_trap(TRAP_TAGMISMATCH);
                return;
            }
            for (int i = 0; tb && i < ntags; i++)
                if (tb->tags[i] != t[1 + i]) {
                    pas_trap(TRAP_TAGMISMATCH);
                    return;
                }
            if (tb) {
                free(tb->tags);
                *tb = g_tagblks[--g_ntagblks];
            }
#if PAS_WITH_FILE
            pas_file_release_range((uint32_t)a, (uint32_t)a + size);
#endif
            heap_free((uint32_t)a);
            return;
        }
        default:
            pas_trap(TRAP_GROUP);
            return;
    }
}

static const uint8_t k_services[] = {PAS_GRP_HEAP_SERVICES};

const pas_group_t pas_group_heap = {PAS_GRP_HEAP, "heap",    k_services,   sizeof k_services,
                                    heap_call,    heap_init, heap_shutdown};

#endif
