// ext_str.c
// Host module `strs`: string routines on character buffers of the Pascal memory. Declarations: include/strs.inc.
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "ext_str.h"
#include "pas_rt.h"

#ifndef STR_MAX
#define STR_MAX 4096
#endif

// Reads n characters at addr; returns -1 after raising a run-time error.
static int load(int32_t addr, int32_t n, char *buf) {
    if (n < 0 || n > STR_MAX) {
        pas_trap(TRAP_RANGE);
        return -1;
    }
    return pas_ext_get_chars(addr, (uint32_t)n, buf);
}

// function trimlen(var s: char; n: integer): integer
static void str_trimlen(vm_thread_t **thread, uint32_t arg) {
    (void)arg;
    int32_t n = pas_pop_int(thread);
    int32_t s = pas_pop_int(thread);
    char buf[STR_MAX];
    if (load(s, n, buf) != 0)
        return;
    while (n > 0 && buf[n - 1] == ' ')
        n--;
    pas_push_int(thread, n);
}

// function pos(var pat: char; m: integer; var s: char; n: integer): integer
static void str_pos(vm_thread_t **thread, uint32_t arg) {
    (void)arg;
    int32_t n = pas_pop_int(thread);
    int32_t s = pas_pop_int(thread);
    int32_t m = pas_pop_int(thread);
    int32_t pat = pas_pop_int(thread);
    char a[STR_MAX], b[STR_MAX];
    if (load(pat, m, a) != 0 || load(s, n, b) != 0)
        return;
    int32_t found = 0;
    for (int32_t i = 0; i + m <= n && !found; i++)
        if (memcmp(b + i, a, (size_t)m) == 0)
            found = i + 1;
    pas_push_int(thread, found);
}

// function compare(var a: char; m: integer; var b: char; n: integer): integer
static void str_compare(vm_thread_t **thread, uint32_t arg) {
    (void)arg;
    int32_t n = pas_pop_int(thread);
    int32_t pb = pas_pop_int(thread);
    int32_t m = pas_pop_int(thread);
    int32_t pa = pas_pop_int(thread);
    char a[STR_MAX], b[STR_MAX];
    if (load(pa, m, a) != 0 || load(pb, n, b) != 0)
        return;
    int32_t k = m < n ? m : n, r = 0;
    for (int32_t i = 0; i < k && r == 0; i++)
        r = (unsigned char)a[i] < (unsigned char)b[i] ? -1 : (unsigned char)a[i] > (unsigned char)b[i];
    if (r == 0)
        r = m < n ? -1 : m > n;
    pas_push_int(thread, r);
}

// procedure assign(var d: char; dn: integer; var s: char; sn: integer): copies s into d, cut or padded with blanks
static void str_assign(vm_thread_t **thread, uint32_t arg) {
    (void)arg;
    int32_t sn = pas_pop_int(thread);
    int32_t s = pas_pop_int(thread);
    int32_t dn = pas_pop_int(thread);
    int32_t d = pas_pop_int(thread);
    char src[STR_MAX], dst[STR_MAX];
    if (load(s, sn, src) != 0)
        return;
    if (dn < 0 || dn > STR_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    memset(dst, ' ', (size_t)dn);
    memcpy(dst, src, (size_t)(sn < dn ? sn : dn));
    pas_ext_put_chars(d, (uint32_t)dn, dst);
}

// Shared body of lower and upper: arg is 0 for lower case and 1 for upper case.
static void str_case(vm_thread_t **thread, uint32_t arg) {
    int32_t n = pas_pop_int(thread);
    int32_t s = pas_pop_int(thread);
    char buf[STR_MAX];
    if (load(s, n, buf) != 0)
        return;
    for (int32_t i = 0; i < n; i++)
        buf[i] = (char)(arg ? toupper((unsigned char)buf[i]) : tolower((unsigned char)buf[i]));
    pas_ext_put_chars(s, (uint32_t)n, buf);
}

// procedure fill(var s: char; n: integer; c: char)
static void str_fill(vm_thread_t **thread, uint32_t arg) {
    (void)arg;
    int32_t c = pas_pop_int(thread);
    int32_t n = pas_pop_int(thread);
    int32_t s = pas_pop_int(thread);
    char buf[STR_MAX];
    if (n < 0 || n > STR_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    memset(buf, (int)(unsigned char)c, (size_t)n);
    pas_ext_put_chars(s, (uint32_t)n, buf);
}

static const pas_ext_entry_t k_entries[] = {
    PAS_EXT_DECL("strs", "trimlen", str_trimlen, "function trimlen(var s: char; n: integer): integer"),
    PAS_EXT_DECL("strs", "pos", str_pos, "function pos(var pat: char; m: integer; var s: char; n: integer): integer"),
    PAS_EXT_DECL("strs", "compare", str_compare,
                 "function compare(var a: char; m: integer; var b: char; n: integer): integer"),
    PAS_EXT_DECL("strs", "assign", str_assign, "procedure assign(var d: char; dn: integer; var s: char; sn: integer)"),
    {"strs", "lower", str_case, NULL, 0, 0, NULL, "procedure lower(var s: char; n: integer)"},
    {"strs", "upper", str_case, NULL, 0, 1, NULL, "procedure upper(var s: char; n: integer)"},
    PAS_EXT_DECL("strs", "fill", str_fill, "procedure fill(var s: char; n: integer; c: char)"),
};

void ext_str_register(void) {
    pas_ext_register(k_entries, sizeof k_entries / sizeof *k_entries);
}
