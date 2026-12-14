// grp_realio.c
// Group `realio`: the real format of `write` and `read`. `write(x:w:f)` of a real and `read` of a real on a text file.
// It uses the text files of the group `text`.
#include <stdlib.h>
#include <string.h>

#include "pas_file.h"

#if PAS_WITH_REALIO

typedef pas_file_t pfile_t;

// A real is formatted through a double, which holds a float exactly. A double has at most 1074 significant fraction
// digits and a float at most 149, so every further digit that a program asks for is a zero that is written without
// being computed.
#ifdef PAS_REAL64
#define MAX_COMPUTED_FRACTION 1100
// Sign, 309 integer digits, the point, the computed fraction digits and the terminator.
#define REAL_TEXT_MAX (1 + 309 + 1 + MAX_COMPUTED_FRACTION + 1)
#else
// A float has at most 149 fraction digits and 39 integer digits.
#define MAX_COMPUTED_FRACTION 160
#define REAL_TEXT_MAX         (1 + 39 + 1 + MAX_COMPUTED_FRACTION + 1)
#endif

// A float holds fewer decimal digits than a double, so the floating-point format of a real of 32 bits is written from
// the shortest decimal text that reads back as the same float; the digits that follow are zeros, not the expansion of
// the binary fraction of the float. The fixed format keeps the exact value of the float.
static double real_for_exp(pas_real_t r) {
#ifdef PAS_REAL64
    return r;
#else
    char digits[32];
    if (!isfinite(r))
        return r;
    for (int prec = 0; prec < 9; prec++) {
        snprintf(digits, sizeof digits, "%.*e", prec, (double)r);
        if (strtof(digits, NULL) == r)
            break;
    }
    return strtod(digits, NULL);
#endif
}

static void write_real(pfile_t *f, pas_real_t value, int32_t w, int32_t frac) {
    char tmp[REAL_TEXT_MAX];
    double r = value;
    if (frac == INT32_MIN) {
        int32_t width = (w == INT32_MIN) ? 22 : w;
        int prec = width - 8;
        if (prec < 1)
            prec = 1;
        if (prec > 20)
            prec = 20;
        int n = snprintf(tmp, sizeof tmp, "% .*e", prec - 1 > 0 ? prec - 1 : 0, real_for_exp(value));
        pas_text_put_padded(f, tmp, (size_t)n, width);
        return;
    }
    int32_t computed = frac < MAX_COMPUTED_FRACTION ? frac : MAX_COMPUTED_FRACTION;
    size_t extra = (size_t)(frac - computed);
    size_t n = (size_t)snprintf(tmp, sizeof tmp, "%.*f", computed, r);
    if (n >= sizeof tmp)
        n = sizeof tmp - 1;
    pas_text_put_blanks(f, pas_text_pad_for(n + extra, w));
    pas_file_put(f, tmp, n);
    pas_text_put_zeros(f, extra);
}

// Text of a number that is being read; it grows with the digits of the number, so that none is lost.
typedef struct {
    char *text;
    size_t len, cap;
} numtext_t;

static void numtext_put(numtext_t *nt, char c) {
    if (nt->len + 2 > nt->cap) {
        nt->cap = nt->cap ? nt->cap * 2 : 64;
        nt->text = pas_xrealloc(nt->text, nt->cap);
    }
    nt->text[nt->len++] = c;
    nt->text[nt->len] = 0;
}

// Moves the decimal digits that follow in the file into `nt`.
static int numtext_digits(pfile_t *f, numtext_t *nt, int c) {
    while (c >= '0' && c <= '9') {
        numtext_put(nt, (char)c);
        f->tpos++;
        c = pas_file_peek(f);
    }
    return c;
}

static pas_real_t read_real(pfile_t *f) {
    numtext_t nt = {NULL, 0, 0};
    pas_real_t value = 0;
    pas_text_skip_blanks(f);
    int c = pas_file_peek(f);
    if (c < 0) {
        pas_trap(TRAP_ENDFILE);
        return 0;
    }
    if (c == '+' || c == '-') {
        numtext_put(&nt, (char)c);
        f->tpos++;
        c = pas_file_peek(f);
    }
    if (c < '0' || c > '9') {
        pas_trap(TRAP_BADREAL);
        goto done;
    }
    c = numtext_digits(f, &nt, c);
    if (c == '.') {
        numtext_put(&nt, '.');
        f->tpos++;
        c = pas_file_peek(f);
        if (c < '0' || c > '9') {
            pas_trap(TRAP_BADREAL);
            goto done;
        }
        c = numtext_digits(f, &nt, c);
    }
    if (c == 'e' || c == 'E') {
        numtext_put(&nt, 'e');
        f->tpos++;
        c = pas_file_peek(f);
        if (c == '+' || c == '-') {
            numtext_put(&nt, (char)c);
            f->tpos++;
            c = pas_file_peek(f);
        }
        if (c < '0' || c > '9') {
            pas_trap(TRAP_BADREAL);
            goto done;
        }
        numtext_digits(f, &nt, c);
    }
    // a numeral beyond the range of the real type raises the overflow error of the real operations
    value = pas_real_checked(pas_strtor(nt.text));
done:
    free(nt.text);
    return value;
}

static void realio_call(vm_thread_t **thread, uint8_t fn, uint32_t arg) {
    (void)arg;
    switch (fn) {
        case FFI_WR_REAL: {
            int32_t frac = pas_pop_int(thread);
            int32_t w = pas_pop_int(thread);
            pas_real_t v = pas_pop_real(thread);
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f || !pas_file_need_mode(f, MODE_WRITE) || !pas_text_need_width(w))
                return;
            if (frac != INT32_MIN && frac < 1) {
                pas_trap(TRAP_FRACTION);
                return;
            }
            write_real(f, v, w, frac);
            return;
        }
        case FFI_RD_REAL: {
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f || !pas_file_need_mode(f, MODE_READ))
                PAS_RET_INT(thread, 0);
            PAS_RET_REAL(thread, read_real(f));
        }
        default:
            pas_trap(TRAP_GROUP);
            return;
    }
}

static const uint8_t k_services[] = {PAS_GRP_REALIO_SERVICES};

const pas_group_t pas_group_realio = {PAS_GRP_REALIO, "realio", k_services, sizeof k_services, realio_call, NULL, NULL};

#endif
