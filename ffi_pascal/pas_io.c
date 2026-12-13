// pas_io.c
// Pascal files: text files, typed files and the standard input and output.
//
// Files other than input and output live in memory: `rewrite` empties the file,
// `reset` reads it back. Text files hold bytes, typed files hold cells together
// with the real/integer tag of every cell.
//
// A file that the program header names (other than input and output) is bound to the host file of the
// same name (see FFI_EXTFILE): a text file is read and written through the host stream, a typed file is
// loaded when it is reset and written back when it is reset again or when the program ends.
#include <ctype.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "pas_rt.h"

#define BUF(f)    pas_mem[(f)->bufcell]
#define BUFDEF(f) pas_def[(f)->bufcell]

enum { MODE_CLOSED = 0, MODE_READ = 1, MODE_WRITE = 2 };

typedef struct {
    int used;
    int mode;
    int text;
    int esize;       // cells per element of a typed file
    int opened_once; // rewrite has been executed at least once
    int bufref;      // the buffer variable is referenced by a VAR parameter
    FILE *stream;    // standard input or output
    uint8_t *tb;     // text contents
    size_t tlen, tcap, tpos;
    pas_cell_t *cb; // typed contents, one entry per cell
    uint8_t *cd;
    size_t clen, ccap, cpos;
    uint32_t bufcell; // first memory cell of the buffer variable f^ (esize cells for a typed file)
    int stale;        // the buffer variable does not yet hold the component at cpos
    char *host;       // name of the bound host file, NULL for an internal file
    int dirty;        // typed contents not yet written to the host file
} pfile_t;

#define MAX_FILES 4096
static pfile_t g_files[MAX_FILES];
static int g_nfiles = 3;
static FILE *g_out;

void pas_io_init(FILE *in, FILE *out) {
    pas_io_shutdown();
    memset(g_files, 0, sizeof g_files);
    g_nfiles = 3;
    g_out = out;
    g_files[1].used = 1;
    g_files[1].text = 1;
    g_files[1].mode = MODE_READ;
    g_files[1].stream = in;
    g_files[1].opened_once = 1;
    g_files[1].bufcell = pas_heap_alloc(1);
    g_files[2].used = 1;
    g_files[2].text = 1;
    g_files[2].mode = MODE_WRITE;
    g_files[2].stream = out;
    g_files[2].opened_once = 1;
    g_files[2].bufcell = pas_heap_alloc(1);
}

static void host_close(pfile_t *f);

void pas_io_shutdown(void) {
    for (int i = 0; i < MAX_FILES; i++) {
        if (g_files[i].used && g_files[i].host)
            host_close(&g_files[i]);
        free(g_files[i].host);
        free(g_files[i].tb);
        free(g_files[i].cb);
        free(g_files[i].cd);
    }
    memset(g_files, 0, sizeof g_files);
}

void pas_io_flush(void) {
    if (g_out)
        fflush(g_out);
}

static pfile_t *file_of(int32_t h) {
    if (h <= 0 || h >= MAX_FILES || !g_files[h].used) {
        pas_trap(TRAP_UNDEFINED);
        return NULL;
    }
    return &g_files[h];
}

// ----------------------------------------------------------------------------- text helpers
// Returns the next byte of a text file in read mode without consuming it, -1 at the end.
static int tpeek(pfile_t *f) {
    if (f->tpos < f->tlen)
        return f->tb[f->tpos];
    if (f->stream) {
        int c = fgetc(f->stream);
        if (c == EOF)
            return -1;
        if (f->tlen == f->tcap) {
            f->tcap = f->tcap ? f->tcap * 2 : 256;
            f->tb = pas_xrealloc(f->tb, f->tcap);
        }
        f->tb[f->tlen++] = (uint8_t)c;
        return c;
    }
    return -1;
}

static void tput(pfile_t *f, const char *s, size_t n) {
    if (f->stream) {
        fwrite(s, 1, n, f->stream);
        return;
    }
    if (f->tlen + n > f->tcap) {
        f->tcap = (f->tlen + n) * 2 + 64;
        f->tb = pas_xrealloc(f->tb, f->tcap);
    }
    memcpy(f->tb + f->tlen, s, n);
    f->tlen += n;
}

static void cput(pfile_t *f, pas_cell_t v, uint8_t tag) {
    if (f->clen == f->ccap) {
        f->ccap = f->ccap ? f->ccap * 2 : 64;
        f->cb = pas_xrealloc(f->cb, f->ccap * sizeof *f->cb);
        f->cd = pas_xrealloc(f->cd, f->ccap);
    }
    f->cb[f->clen] = v;
    f->cd[f->clen] = tag;
    f->clen++;
}

// Pushes a file component: a real when its tag says so, an integer otherwise.
static void push_celltag(vm_thread_t **thread, pas_cell_t v, uint8_t tag) {
    if (tag == CELL_REAL)
        pas_push_real(thread, pas_cell_to_real(v));
    else
        pas_push_int(thread, (int32_t)v);
}

// ----------------------------------------------------------------------------- host files
// Typed contents on disk: for every cell one tag byte followed by the value of the cell (little endian, PAS_CELL_BYTES
// bytes: 4 with 32-bit reals, 8 with 64-bit reals).
static void host_close(pfile_t *f) {
    if (f->text) {
        if (f->stream && f->stream != stdin && f->stream != stdout) {
            fclose(f->stream);
            f->stream = NULL;
        }
        return;
    }
    if (!f->dirty || !f->host)
        return;
    FILE *h = fopen(f->host, "wb");
    if (h) {
        for (size_t i = 0; i < f->clen; i++) {
            uint8_t rec[1 + PAS_CELL_BYTES];
            pas_ucell_t v = (pas_ucell_t)f->cb[i];
            rec[0] = f->cd[i];
            for (int k = 0; k < PAS_CELL_BYTES; k++)
                rec[1 + k] = (uint8_t)(v >> (8 * k));
            fwrite(rec, 1, sizeof rec, h);
        }
        fclose(h);
    }
    f->dirty = 0;
}

// Opens the host file of a bound file for reading (`reset`) or writing (`rewrite`).
static void host_open(pfile_t *f, int reading) {
    if (f->text) {
        if (f->stream)
            fclose(f->stream);
        f->stream = fopen(f->host, reading ? "rb" : "wb");
        free(f->tb);
        f->tb = NULL;
        f->tlen = f->tcap = f->tpos = 0;
        return;
    }
    if (!reading)
        return;
    f->clen = f->cpos = 0;
    FILE *h = fopen(f->host, "rb");
    if (!h)
        return;
    uint8_t rec[1 + PAS_CELL_BYTES];
    while (fread(rec, 1, sizeof rec, h) == sizeof rec) {
        pas_ucell_t v = 0;
        for (int k = 0; k < PAS_CELL_BYTES; k++)
            v |= (pas_ucell_t)rec[1 + k] << (8 * k);
        cput(f, (pas_cell_t)v, rec[0]);
    }
    fclose(h);
}

// Makes the buffer variable of a typed file in read mode hold the component at the read position; it is
// undefined at the end of the file.
static void typed_sync(pfile_t *f) {
    if (f->text || !f->stale)
        return;
    f->stale = 0;
    size_t n = f->esize > 0 ? (size_t)f->esize : 1;
    if (f->mode == MODE_READ && f->cpos + n <= f->clen) {
        for (size_t i = 0; i < n; i++) {
            pas_mem[f->bufcell + i] = f->cb[f->cpos + i];
            pas_def[f->bufcell + i] = f->cd[f->cpos + i];
        }
    } else {
        memset(&pas_def[f->bufcell], CELL_UNDEF, n);
    }
}

static int need_mode(pfile_t *f, int mode) {
    if (f->mode != mode) {
        pas_trap(mode == MODE_WRITE ? TRAP_NOTWRITE : TRAP_NOTREAD);
        return 0;
    }
    return 1;
}

static int need_width(int32_t w) {
    if (w == INT32_MIN)
        return 1;
    if (w < 1) {
        pas_trap(TRAP_WIDTH);
        return 0;
    }
    return 1;
}

// Writes `count` blanks.
static void put_blanks(pfile_t *f, size_t count) {
    char pad[64];
    memset(pad, ' ', sizeof pad);
    while (count > 0) {
        size_t k = count < sizeof pad ? count : sizeof pad;
        tput(f, pad, k);
        count -= k;
    }
}

// Writes `count` zeros.
static void put_zeros(pfile_t *f, size_t count) {
    char zeros[64];
    memset(zeros, '0', sizeof zeros);
    while (count > 0) {
        size_t k = count < sizeof zeros ? count : sizeof zeros;
        tput(f, zeros, k);
        count -= k;
    }
}

// Number of blanks that bring a text of `n` characters to the field width `w` (INT32_MIN: no width).
static size_t pad_for(size_t n, int32_t w) {
    return (w != INT32_MIN && w > 0 && (size_t)w > n) ? (size_t)w - n : 0;
}

static void put_padded(pfile_t *f, const char *s, size_t n, int32_t w) {
    put_blanks(f, pad_for(n, w));
    tput(f, s, n);
}

// A real is formatted through a double, which holds a float exactly. A double has at most 1074 significant fraction
// digits, so every further digit that a program asks for is a zero that is written without being computed.
#define MAX_COMPUTED_FRACTION 1100
// Sign, 309 integer digits, the point, the computed fraction digits and the terminator.
#define REAL_TEXT_MAX (1 + 309 + 1 + MAX_COMPUTED_FRACTION + 1)

static void write_real(pfile_t *f, pas_real_t r, int32_t w, int32_t frac) {
    char tmp[REAL_TEXT_MAX];
    if (frac == INT32_MIN) {
        int32_t width = (w == INT32_MIN) ? 22 : w;
        int prec = width - 8;
        if (prec < 1)
            prec = 1;
        if (prec > 20)
            prec = 20;
        int n = snprintf(tmp, sizeof tmp, "% .*e", prec - 1 > 0 ? prec - 1 : 0, r);
        put_padded(f, tmp, (size_t)n, width);
        return;
    }
    int32_t computed = frac < MAX_COMPUTED_FRACTION ? frac : MAX_COMPUTED_FRACTION;
    size_t extra = (size_t)(frac - computed);
    size_t n = (size_t)snprintf(tmp, sizeof tmp, "%.*f", computed, r);
    if (n >= sizeof tmp)
        n = sizeof tmp - 1;
    put_blanks(f, pad_for(n + extra, w));
    tput(f, tmp, n);
    put_zeros(f, extra);
}

// ----------------------------------------------------------------------------- reading numbers
static void skip_blanks(pfile_t *f) {
    for (;;) {
        int c = tpeek(f);
        if (c == ' ' || c == '\t' || c == '\n' || c == '\r')
            f->tpos++;
        else
            break;
    }
}

static int32_t read_int(pfile_t *f) {
    skip_blanks(f);
    int c = tpeek(f);
    if (c < 0) {
        pas_trap(TRAP_ENDFILE);
        return 0;
    }
    int neg = 0;
    if (c == '+' || c == '-') {
        neg = c == '-';
        f->tpos++;
        c = tpeek(f);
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
        c = tpeek(f);
    }
    if (!neg && v > (uint32_t)INT32_MAX) {
        pas_trap(TRAP_READRANGE);
        return 0;
    }
    return (int32_t)(neg ? 0u - v : v);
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
        c = tpeek(f);
    }
    return c;
}

static pas_real_t read_real(pfile_t *f) {
    numtext_t nt = {NULL, 0, 0};
    pas_real_t value = 0;
    skip_blanks(f);
    int c = tpeek(f);
    if (c < 0) {
        pas_trap(TRAP_ENDFILE);
        return 0;
    }
    if (c == '+' || c == '-') {
        numtext_put(&nt, (char)c);
        f->tpos++;
        c = tpeek(f);
    }
    if (c < '0' || c > '9') {
        pas_trap(TRAP_BADREAL);
        goto done;
    }
    c = numtext_digits(f, &nt, c);
    if (c == '.') {
        numtext_put(&nt, '.');
        f->tpos++;
        c = tpeek(f);
        if (c < '0' || c > '9') {
            pas_trap(TRAP_BADREAL);
            goto done;
        }
        c = numtext_digits(f, &nt, c);
    }
    if (c == 'e' || c == 'E') {
        numtext_put(&nt, 'e');
        f->tpos++;
        c = tpeek(f);
        if (c == '+' || c == '-') {
            numtext_put(&nt, (char)c);
            f->tpos++;
            c = tpeek(f);
        }
        if (c < '0' || c > '9') {
            pas_trap(TRAP_BADREAL);
            goto done;
        }
        numtext_digits(f, &nt, c);
    }
    value = pas_strtor(nt.text);
done:
    free(nt.text);
    return value;
}

// ----------------------------------------------------------------------------- dispatch
void pas_io_call(vm_thread_t **thread, uint8_t fn, uint32_t arg) {
    switch (fn) {
        case FFI_FINIT: {
            int32_t a = pas_pop_int(thread);
            if (!pas_valid(a))
                return;
            if (g_nfiles >= MAX_FILES) {
                pas_trap(TRAP_HEAP);
                return;
            }
            pfile_t *f = &g_files[g_nfiles];
            memset(f, 0, sizeof *f);
            f->used = 1;
            f->bufcell = pas_heap_alloc(arg > 1 ? arg : 1);
            f->text = arg == 0;
            f->esize = (int)arg;
            pas_mem[a] = g_nfiles++;
            pas_def[a] = CELL_INT;
            return;
        }
        case FFI_EXTFILE: {
            int32_t a = pas_pop_int(thread);
            if (!pas_valid(a))
                return;
            pfile_t *f = file_of((int32_t)pas_mem[a]);
            uint32_t len;
            const char *name = pas_string(arg, &len);
            if (f && !f->host) {
                f->host = pas_xrealloc(NULL, (size_t)len + 1);
                memcpy(f->host, name, len);
                f->host[len] = 0;
            }
            return;
        }
        case FFI_STDFILE:
            PAS_RET_INT(thread, arg == 0 ? 1 : 2);
        case FFI_RESET:
        case FFI_REWRITE: {
            pfile_t *f = file_of(pas_pop_int(thread));
            if (!f)
                return;
            if (f->bufref) {
                pas_trap(TRAP_FILEBUFREF);
                return;
            }
            if (f == &g_files[1] || f == &g_files[2])
                return;
            if (fn == FFI_RESET) {
                if (!f->opened_once && !f->host) {
                    pas_trap(TRAP_RESETCLOSED);
                    return;
                }
                if (f->host) {
                    host_close(f);
                    host_open(f, 1);
                } else if (f->mode == MODE_WRITE && f->text && f->tlen > 0 && f->tb[f->tlen - 1] != '\n') {
                    // a text file is always terminated by an end of line, so an unfinished last line is closed
                    tput(f, "\n", 1);
                }
                f->mode = MODE_READ;
                f->tpos = 0;
                f->cpos = 0;
                f->stale = 1;
                BUFDEF(f) = 0;
            } else {
                f->mode = MODE_WRITE;
                f->opened_once = 1;
                if (f->host)
                    host_open(f, 0);
                f->tlen = f->clen = 0;
                f->tpos = f->cpos = 0;
                f->dirty = f->host != NULL;
                f->stale = 0;
                memset(&pas_def[f->bufcell], CELL_UNDEF, f->esize > 1 ? (size_t)f->esize : 1);
            }
            return;
        }
        case FFI_GET: {
            pfile_t *f = file_of(pas_pop_int(thread));
            if (!f || !need_mode(f, MODE_READ))
                return;
            if (f->bufref) {
                pas_trap(TRAP_FILEBUFREF);
                return;
            }
            if (f->text) {
                if (tpeek(f) < 0)
                    pas_trap(TRAP_ENDFILE);
                else
                    f->tpos++;
            } else if (f->cpos >= f->clen) {
                pas_trap(TRAP_ENDFILE);
            } else {
                f->cpos += f->esize > 1 ? (size_t)f->esize : 1;
                f->stale = 1;
            }
            if (f->text)
                BUFDEF(f) = 0;
            return;
        }
        case FFI_PUT: {
            pfile_t *f = file_of(pas_pop_int(thread));
            if (!f || !need_mode(f, MODE_WRITE))
                return;
            if (f->bufref) {
                pas_trap(TRAP_FILEBUFREF);
                return;
            }
            size_t n = f->text || f->esize < 1 ? 1 : (size_t)f->esize;
            size_t defined = 0;
            for (size_t i = 0; i < n; i++)
                defined += pas_def[f->bufcell + i] != CELL_UNDEF;
            if (!defined) {
                pas_trap(TRAP_FILEBUF);
                return;
            }
            if (f->text) {
                char c = (char)BUF(f);
                tput(f, &c, 1);
            } else {
                for (size_t i = 0; i < n; i++) {
                    uint8_t d = pas_def[f->bufcell + i];
                    cput(f, pas_mem[f->bufcell + i],
                         d == CELL_REAL    ? CELL_REAL
                         : d == CELL_UNDEF ? CELL_UNDEF
                                           : CELL_INT);
                }
                f->dirty = f->host != NULL;
            }
            memset(&pas_def[f->bufcell], CELL_UNDEF, n);
            return;
        }
        case FFI_FBGET: {
            pfile_t *f = file_of(pas_pop_int(thread));
            if (!f)
                PAS_RET_INT(thread, 0);
            if (f->text) {
                if (f->mode == MODE_READ && BUFDEF(f) == 0) {
                    int c = tpeek(f);
                    if (c < 0) {
                        pas_trap(TRAP_FILEBUF);
                        PAS_RET_INT(thread, 0);
                    }
                    PAS_RET_INT(thread, c == '\n' ? ' ' : c);
                }
            } else {
                typed_sync(f);
            }
            if (BUFDEF(f) == CELL_UNDEF || !BUFDEF(f)) {
                pas_trap(TRAP_FILEBUF);
                PAS_RET_INT(thread, 0);
            }
            push_celltag(thread, BUF(f), BUFDEF(f));
            return;
        }
        case FFI_FBSET: {
            vm_value_t v = vm_pop(thread);
            pfile_t *f = file_of(pas_pop_int(thread));
            if (!f)
                return;
            if (v.type == VM_VAL_FLOAT) {
                BUF(f) = pas_real_to_cell(pas_as_real(v));
                BUFDEF(f) = CELL_REAL;
                f->stale = 0;
            } else {
                BUF(f) = pas_as_int(v);
                // The buffer of a text file is written by the write procedures only: assigning to
                // it leaves it undefined, so a following put reports an undefined buffer.
                BUFDEF(f) = f->text ? 0 : CELL_INT;
                f->stale = 0;
            }
            return;
        }
        case FFI_FBADDR: {
            pfile_t *f = file_of(pas_pop_int(thread));
            if (f && f->text && f->mode == MODE_READ && BUFDEF(f) == 0) {
                pas_trap(TRAP_FILEBUF);
                PAS_RET_INT(thread, 0);
            }
            if (f && !f->text && f->mode == MODE_READ)
                typed_sync(f);
            PAS_RET_INT(thread, f ? (int32_t)f->bufcell : 0);
        }
        case FFI_FBREF: {
            pfile_t *f = file_of(pas_pop_int(thread));
            if (f)
                f->bufref = (int)arg;
            return;
        }
        case FFI_EOF:
        case FFI_EOLN: {
            pfile_t *f = file_of(pas_pop_int(thread));
            if (!f)
                PAS_RET_BOOL(thread, 1);
            if (f->mode == MODE_CLOSED) {
                pas_trap(TRAP_NOTREAD);
                PAS_RET_BOOL(thread, 1);
            }
            if (f->mode == MODE_WRITE)
                PAS_RET_BOOL(thread, fn == FFI_EOF);
            if (fn == FFI_EOF) {
                if (f->text)
                    PAS_RET_BOOL(thread, tpeek(f) < 0);
                PAS_RET_BOOL(thread, f->cpos >= f->clen);
            }
            int c = tpeek(f);
            if (c < 0) {
                pas_trap(TRAP_EOFFILE);
                PAS_RET_BOOL(thread, 1);
            }
            PAS_RET_BOOL(thread, c == '\n');
        }
        case FFI_PAGE: {
            pfile_t *f = file_of(pas_pop_int(thread));
            if (f && need_mode(f, MODE_WRITE))
                tput(f, "\f", 1);
            return;
        }
        case FFI_WR_INT: {
            int32_t w = pas_pop_int(thread);
            int32_t v = pas_pop_int(thread);
            pfile_t *f = file_of(pas_pop_int(thread));
            if (!f || !need_mode(f, MODE_WRITE) || !need_width(w))
                return;
            char tmp[32];
            int n = snprintf(tmp, sizeof tmp, "%d", v);
            put_padded(f, tmp, (size_t)n, w == INT32_MIN ? 11 : w);
            return;
        }
        case FFI_WR_REAL: {
            int32_t frac = pas_pop_int(thread);
            int32_t w = pas_pop_int(thread);
            pas_real_t v = pas_pop_real(thread);
            pfile_t *f = file_of(pas_pop_int(thread));
            if (!f || !need_mode(f, MODE_WRITE) || !need_width(w))
                return;
            if (frac != INT32_MIN && frac < 1) {
                pas_trap(TRAP_FRACTION);
                return;
            }
            write_real(f, v, w, frac);
            return;
        }
        case FFI_WR_CHAR: {
            int32_t w = pas_pop_int(thread);
            int32_t v = pas_pop_int(thread);
            pfile_t *f = file_of(pas_pop_int(thread));
            if (!f || !need_mode(f, MODE_WRITE) || !need_width(w))
                return;
            char c = (char)v;
            put_padded(f, &c, 1, w == INT32_MIN ? 1 : w);
            return;
        }
        case FFI_WR_BOOL: {
            int32_t w = pas_pop_int(thread);
            int32_t v = pas_pop_int(thread);
            pfile_t *f = file_of(pas_pop_int(thread));
            if (!f || !need_mode(f, MODE_WRITE) || !need_width(w))
                return;
            const char *s = v ? "true" : "false";
            put_padded(f, s, strlen(s), w == INT32_MIN ? 5 : w);
            return;
        }
        case FFI_WR_STR: {
            int32_t w = pas_pop_int(thread);
            pfile_t *f = file_of(pas_pop_int(thread));
            uint32_t len;
            const char *s = pas_string(arg, &len);
            if (!f || !need_mode(f, MODE_WRITE) || !need_width(w))
                return;
            put_padded(f, s, len, w == INT32_MIN ? 0 : w);
            return;
        }
        case FFI_WR_ARR: {
            // arg = number of characters of the packed array
            int32_t w = pas_pop_int(thread);
            int32_t a = pas_pop_int(thread);
            pfile_t *f = file_of(pas_pop_int(thread));
            if (!f || !need_mode(f, MODE_WRITE) || !need_width(w) || !pas_valid(a))
                return;
            if (arg > 0 && !pas_valid((int32_t)((uint32_t)a + arg - 1)))
                return;
            for (uint32_t i = 0; i < arg; i++) {
                if (pas_def[a + i] == CELL_UNDEF) {
                    pas_trap(TRAP_UNDEFINED);
                    return;
                }
            }
            put_blanks(f, pad_for(arg, w == INT32_MIN ? 0 : w));
            char chunk[256];
            for (uint32_t done = 0; done < arg;) {
                uint32_t k = arg - done < sizeof chunk ? arg - done : (uint32_t)sizeof chunk;
                for (uint32_t i = 0; i < k; i++)
                    chunk[i] = (char)pas_mem[a + done + i];
                tput(f, chunk, k);
                done += k;
            }
            return;
        }
        case FFI_WR_NL: {
            pfile_t *f = file_of(pas_pop_int(thread));
            if (f && need_mode(f, MODE_WRITE))
                tput(f, "\n", 1);
            return;
        }
        case FFI_RD_INT:
        case FFI_RD_REAL:
        case FFI_RD_CHAR: {
            pfile_t *f = file_of(pas_pop_int(thread));
            if (!f || !need_mode(f, MODE_READ))
                PAS_RET_INT(thread, 0);
            if (fn == FFI_RD_INT)
                PAS_RET_INT(thread, read_int(f));
            if (fn == FFI_RD_REAL)
                PAS_RET_REAL(thread, read_real(f));
            int c = tpeek(f);
            if (c < 0) {
                pas_trap(TRAP_ENDFILE);
                PAS_RET_INT(thread, 0);
            }
            f->tpos++;
            PAS_RET_INT(thread, c == '\n' ? ' ' : c);
        }
        case FFI_RD_LN: {
            pfile_t *f = file_of(pas_pop_int(thread));
            if (!f || !need_mode(f, MODE_READ))
                return;
            for (;;) {
                int c = tpeek(f);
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
        case FFI_FILEPUT: {
            vm_value_t v = vm_pop(thread);
            pfile_t *f = file_of(pas_pop_int(thread));
            if (!f || !need_mode(f, MODE_WRITE))
                return;
            if (v.type == VM_VAL_FLOAT) {
                cput(f, pas_real_to_cell(pas_as_real(v)), CELL_REAL);
            } else {
                cput(f, pas_as_int(v), CELL_INT);
            }
            f->dirty = f->host != NULL;
            return;
        }
        case FFI_FILEGET: {
            pfile_t *f = file_of(pas_pop_int(thread));
            if (!f || !need_mode(f, MODE_READ))
                PAS_RET_INT(thread, 0);
            if (f->cpos >= f->clen) {
                pas_trap(TRAP_ENDFILE);
                PAS_RET_INT(thread, 0);
            }
            push_celltag(thread, f->cb[f->cpos], f->cd[f->cpos]);
            f->cpos++;
            f->stale = 1;
            return;
        }
        default:
            return;
    }
}
