// pas_text.c
// Group `text`: text files. `read`, `readln`, `write`, `writeln`, `page` and `eoln` on integers, `uint32`, characters,
// booleans, strings and packed arrays of characters. The real format of `write` and `read` is in the group `realio`.
#include <ctype.h>
#include <stdlib.h>
#include <string.h>

#include "pas_file.h"

#if PAS_WITH_TEXT

typedef pas_file_t pfile_t;

int pas_text_need_width(int32_t w) {
    if (w == INT32_MIN)
        return 1;
    if (w < 1) {
        pas_trap(TRAP_WIDTH);
        return 0;
    }
    return 1;
}

// Writes `count` blanks.
void pas_text_put_blanks(pfile_t *f, size_t count) {
    char pad[64];
    memset(pad, ' ', sizeof pad);
    while (count > 0) {
        size_t k = count < sizeof pad ? count : sizeof pad;
        pas_file_put(f, pad, k);
        count -= k;
    }
}

// Writes `count` zeros.
void pas_text_put_zeros(pfile_t *f, size_t count) {
    char zeros[64];
    memset(zeros, '0', sizeof zeros);
    while (count > 0) {
        size_t k = count < sizeof zeros ? count : sizeof zeros;
        pas_file_put(f, zeros, k);
        count -= k;
    }
}

// Number of blanks that bring a text of `n` characters to the field width `w` (INT32_MIN: no width).
size_t pas_text_pad_for(size_t n, int32_t w) {
    return (w != INT32_MIN && w > 0 && (size_t)w > n) ? (size_t)w - n : 0;
}

void pas_text_put_padded(pfile_t *f, const char *s, size_t n, int32_t w) {
    pas_text_put_blanks(f, pas_text_pad_for(n, w));
    pas_file_put(f, s, n);
}

void pas_text_skip_blanks(pfile_t *f) {
    for (;;) {
        int c = pas_file_peek(f);
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
            f->tpos++;
        else
            break;
    }
}

// Reads an unsigned decimal number that fits in 32 bits; a sign is not accepted.
static uint32_t read_uint(pfile_t *f) {
    pas_text_skip_blanks(f);
    int c = pas_file_peek(f);
    if (c < 0) {
        pas_trap(TRAP_ENDFILE);
        return 0;
    }
    if (c == '+') {
        f->tpos++;
        c = pas_file_peek(f);
    }
    if (c < '0' || c > '9') {
        pas_trap(TRAP_BADINT);
        return 0;
    }
    uint64_t v = 0;
    while (c >= '0' && c <= '9') {
        v = v * 10 + (uint64_t)(c - '0');
        if (v > UINT32_MAX) {
            pas_trap(TRAP_READRANGE);
            return 0;
        }
        f->tpos++;
        c = pas_file_peek(f);
    }
    return (uint32_t)v;
}

static int32_t read_int(pfile_t *f) {
    pas_text_skip_blanks(f);
    int c = pas_file_peek(f);
    if (c < 0) {
        pas_trap(TRAP_ENDFILE);
        return 0;
    }
    int neg = 0;
    if (c == '+' || c == '-') {
        neg = c == '-';
        f->tpos++;
        c = pas_file_peek(f);
    }
    if (c < '0' || c > '9') {
        pas_trap(TRAP_BADINT);
        return 0;
    }
    // The magnitude is accumulated in 32 bits: it may reach 2147483648 for a negative number and no further.
    uint32_t v = 0;
    while (c >= '0' && c <= '9') {
        uint32_t digit = (uint32_t)(c - '0');
        if (v > (UINT32_C(2147483648) - digit) / 10) {
            pas_trap(TRAP_READRANGE);
            return 0;
        }
        v = v * 10 + digit;
        f->tpos++;
        c = pas_file_peek(f);
    }
    if (!neg && v > (uint32_t)INT32_MAX) {
        pas_trap(TRAP_READRANGE);
        return 0;
    }
    return (int32_t)(neg ? 0u - v : v);
}

#ifdef PAS_REAL64
// Reads a decimal number of int64_t (`uns` 0) or of uint64_t (`uns` 1; a sign `-` is not accepted).
static int64_t read_long(pfile_t *f, int uns) {
    pas_text_skip_blanks(f);
    int c = pas_file_peek(f);
    if (c < 0) {
        pas_trap(TRAP_ENDFILE);
        return 0;
    }
    int neg = 0;
    if (c == '+' || (c == '-' && !uns)) {
        neg = c == '-';
        f->tpos++;
        c = pas_file_peek(f);
    }
    if (c < '0' || c > '9') {
        pas_trap(TRAP_BADINT);
        return 0;
    }
    // The magnitude of an int64_t may reach 2^63 for a negative number and no further.
    uint64_t limit = uns ? UINT64_MAX : neg ? (uint64_t)1 << 63 : (uint64_t)INT64_MAX;
    uint64_t v = 0;
    while (c >= '0' && c <= '9') {
        uint64_t digit = (uint64_t)(c - '0');
        if (v > (limit - digit) / 10) {
            pas_trap(TRAP_READRANGE);
            return 0;
        }
        v = v * 10 + digit;
        f->tpos++;
        c = pas_file_peek(f);
    }
    return (int64_t)(neg ? (uint64_t)0 - v : v);
}
#endif

static void text_call(vm_thread_t **thread, uint8_t fn, uint32_t arg) {
    switch (fn) {
        case FFI_EOLN: {
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f)
                PAS_RET_BOOL(thread, 1);
            if (f->mode == MODE_CLOSED) {
                pas_trap(TRAP_NOTREAD);
                PAS_RET_BOOL(thread, 1);
            }
            if (f->mode == MODE_WRITE)
                PAS_RET_BOOL(thread, 0);
            int c = pas_file_peek(f);
            if (c < 0) {
                pas_trap(TRAP_EOFFILE);
                PAS_RET_BOOL(thread, 1);
            }
            PAS_RET_BOOL(thread, c == '\n');
        }
        case FFI_PAGE: {
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (f && pas_file_need_mode(f, MODE_WRITE))
                pas_file_put(f, "\f", 1);
            return;
        }
        case FFI_WR_INT: {
            int32_t w = pas_pop_int(thread);
            int32_t v = pas_pop_int(thread);
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f || !pas_file_need_mode(f, MODE_WRITE) || !pas_text_need_width(w))
                return;
            char tmp[32];
            int n = snprintf(tmp, sizeof tmp, "%d", v);
            pas_text_put_padded(f, tmp, (size_t)n, w == INT32_MIN ? 11 : w);
            return;
        }
        case FFI_WR_UINT: {
            int32_t w = pas_pop_int(thread);
            uint32_t v = (uint32_t)pas_pop_int(thread);
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f || !pas_file_need_mode(f, MODE_WRITE) || !pas_text_need_width(w))
                return;
            char tmp[32];
            int n = snprintf(tmp, sizeof tmp, "%u", v);
            pas_text_put_padded(f, tmp, (size_t)n, w == INT32_MIN ? 11 : w);
            return;
        }
#ifdef PAS_REAL64
        case FFI_WR_LONG: {
            int32_t w = pas_pop_int(thread);
            int64_t v = pas_pop_i64(thread);
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f || !pas_file_need_mode(f, MODE_WRITE) || !pas_text_need_width(w))
                return;
            char tmp[32];
            int n = arg ? snprintf(tmp, sizeof tmp, "%llu", (unsigned long long)v)
                        : snprintf(tmp, sizeof tmp, "%lld", (long long)v);
            pas_text_put_padded(f, tmp, (size_t)n, w == INT32_MIN ? 20 : w);
            return;
        }
        case FFI_RD_LONG: {
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f || !pas_file_need_mode(f, MODE_READ)) {
                pas_push_i64(thread, 0);
                return;
            }
            pas_push_i64(thread, read_long(f, (int)arg & 1));
            return;
        }
#endif
        case FFI_WR_CHAR: {
            int32_t w = pas_pop_int(thread);
            int32_t v = pas_pop_int(thread);
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f || !pas_file_need_mode(f, MODE_WRITE) || !pas_text_need_width(w))
                return;
            char c = (char)v;
            pas_text_put_padded(f, &c, 1, w == INT32_MIN ? 1 : w);
            return;
        }
        case FFI_WR_BOOL: {
            int32_t w = pas_pop_int(thread);
            int32_t v = pas_pop_int(thread);
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f || !pas_file_need_mode(f, MODE_WRITE) || !pas_text_need_width(w))
                return;
            const char *s = v ? "true" : "false";
            pas_text_put_padded(f, s, strlen(s), w == INT32_MIN ? 5 : w);
            return;
        }
        case FFI_WR_STR: {
            int32_t w = pas_pop_int(thread);
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            uint32_t len;
            const char *s = pas_string(arg, &len);
            if (!f || !pas_file_need_mode(f, MODE_WRITE) || !pas_text_need_width(w))
                return;
            pas_text_put_padded(f, s, len, w == INT32_MIN ? 0 : w);
            return;
        }
        case FFI_WR_ARR: {
            // arg = number of characters of the packed array
            int32_t w = pas_pop_int(thread);
            int32_t a = pas_pop_int(thread);
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f || !pas_file_need_mode(f, MODE_WRITE) || !pas_text_need_width(w) || !pas_valid(a))
                return;
            if (arg > 0 && !pas_valid((int32_t)((uint32_t)a + arg - 1)))
                return;
            for (uint32_t i = 0; i < arg; i++) {
                if (pas_def[a + i] == CELL_UNDEF) {
                    pas_trap(TRAP_UNDEFINED);
                    return;
                }
            }
            pas_text_put_blanks(f, pas_text_pad_for(arg, w == INT32_MIN ? 0 : w));
            char chunk[256];
            for (uint32_t done = 0; done < arg;) {
                uint32_t k = arg - done < sizeof chunk ? arg - done : (uint32_t)sizeof chunk;
                for (uint32_t i = 0; i < k; i++)
                    chunk[i] = (char)pas_mem[a + done + i];
                pas_file_put(f, chunk, k);
                done += k;
            }
            return;
        }
        case FFI_WR_NL: {
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (f && pas_file_need_mode(f, MODE_WRITE))
                pas_file_put(f, "\n", 1);
            return;
        }
        case FFI_RD_INT:
        case FFI_RD_UINT:
        case FFI_RD_CHAR: {
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f || !pas_file_need_mode(f, MODE_READ))
                PAS_RET_INT(thread, 0);
            if (fn == FFI_RD_INT)
                PAS_RET_INT(thread, read_int(f));
            if (fn == FFI_RD_UINT)
                PAS_RET_INT(thread, (int32_t)read_uint(f));
            int c = pas_file_peek(f);
            if (c < 0) {
                pas_trap(TRAP_ENDFILE);
                PAS_RET_INT(thread, 0);
            }
            f->tpos++;
            PAS_RET_INT(thread, c == '\n' ? ' ' : c);
        }
        case FFI_RD_LN: {
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f || !pas_file_need_mode(f, MODE_READ))
                return;
            for (;;) {
                int c = pas_file_peek(f);
                if (c < 0) {
                    pas_trap(TRAP_ENDFILE);
                    break;
                }
                f->tpos++;
                if (c == '\n')
                    break;
            }
            return;
        }
        default:
            pas_trap(TRAP_GROUP);
            return;
    }
}

static const uint8_t k_services[] = {PAS_GRP_TEXT_SERVICES};

const pas_group_t pas_group_text = {PAS_GRP_TEXT, "text", k_services, sizeof k_services, text_call, NULL, NULL};

#endif
