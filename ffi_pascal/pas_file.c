// pas_file.c
// Group `file`: file objects. `reset`, `rewrite`, `get`, `put`, `eof`, the buffer variable, typed files, the standard
// files input and output, and the binding of a file to a host file.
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

#include "pas_file.h"

#if PAS_WITH_FILE

#define BUF(f)    PAS_FILE_BUF(f)
#define BUFDEF(f) PAS_FILE_BUFDEF(f)

typedef pas_file_t pfile_t;

// Number of file objects of the table (handle 0 is never a file, 1 is `input`, 2 is `output`). The default is far above
// what a program needs; a small target defines PAS_MAX_FILES with the figure that `p5c` reports
// (`make -C runtime MAX_FILES=<n>`), because the table is static memory: about 128 bytes for each entry.
#ifndef PAS_MAX_FILES
#define PAS_MAX_FILES 4096
#endif
#define MAX_FILES PAS_MAX_FILES
_Static_assert(PAS_MAX_FILES >= 3, "the file table holds at least the handles 0, 1 (input) and 2 (output)");
static pfile_t g_files[MAX_FILES];
static int g_nfiles = 3;

static void host_close(pfile_t *f);

static void file_init(FILE *in, FILE *out) {
    memset(g_files, 0, sizeof g_files);
    g_nfiles = 3;
    g_files[1].used = 1;
    g_files[1].text = 1;
    g_files[1].mode = MODE_READ;
    g_files[1].stream = in;
    g_files[1].opened_once = 1;
    g_files[1].bufcell = pas_arena_alloc(1);
    g_files[2].used = 1;
    g_files[2].text = 1;
    g_files[2].mode = MODE_WRITE;
    g_files[2].stream = out;
    g_files[2].opened_once = 1;
    g_files[2].bufcell = pas_arena_alloc(1);
}

static void file_shutdown(void) {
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

// A released object keeps its entry, which the next FINIT takes: the owner is no cell of any frame and the serial
// matches no frame.
void pas_file_release_range(uint32_t lo, uint32_t hi) {
    for (int i = 3; i < g_nfiles; i++) {
        pfile_t *f = &g_files[i];
        if (f->used && f->serial == PAS_NO_FRAME && (uint32_t)f->owner >= lo && (uint32_t)f->owner < hi) {
            f->owner = 0;
            f->serial = PAS_NO_FRAME - 1;
        }
    }
}

pfile_t *pas_file_of(int32_t h) {
    if (h <= 0 || h >= MAX_FILES || !g_files[h].used) {
        pas_trap(TRAP_UNDEFINED);
        return NULL;
    }
    return &g_files[h];
}

// ----------------------------------------------------------------------------- text helpers
// Returns the next byte of a text file in read mode without consuming it, -1 at the end.
int pas_file_peek(pfile_t *f) {
    if (f->tpos < f->tlen)
        return f->tb[f->tpos];
    if (f->stream) {
        int c = fgetc(f->stream);
        if (c == EOF)
            return -1;
        // the bytes already consumed are not needed again: the buffer restarts, so it holds only the lookahead
        f->tlen = f->tpos = 0;
        if (f->tlen == f->tcap) {
            f->tcap = f->tcap ? f->tcap * 2 : 256;
            f->tb = pas_xrealloc(f->tb, f->tcap);
        }
        f->tb[f->tlen++] = (uint8_t)c;
        return c;
    }
    return -1;
}

void pas_file_put(pfile_t *f, const char *s, size_t n) {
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
        pas_push_bits(thread, v);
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

// Opens the host file of a bound file for reading (`reset`) or writing (`rewrite`). A text file that cannot be created
// for writing raises TRAP_EXTERNAL and the function returns 0; a file that cannot be read reads as an empty file.
static int host_open(pfile_t *f, int reading) {
    if (f->text) {
        if (f->stream)
            fclose(f->stream);
        f->stream = fopen(f->host, reading ? "rb" : "wb");
        free(f->tb);
        f->tb = NULL;
        f->tlen = f->tcap = f->tpos = 0;
        if (!f->stream && !reading) {
            pas_trap(TRAP_EXTERNAL);
            return 0;
        }
        return 1;
    }
    if (!reading)
        return 1;
    f->clen = f->cpos = 0;
    FILE *h = fopen(f->host, "rb");
    if (!h)
        return 1;
    uint8_t rec[1 + PAS_CELL_BYTES];
    while (fread(rec, 1, sizeof rec, h) == sizeof rec) {
        pas_ucell_t v = 0;
        for (int k = 0; k < PAS_CELL_BYTES; k++)
            v |= (pas_ucell_t)rec[1 + k] << (8 * k);
        cput(f, (pas_cell_t)v, rec[0]);
    }
    fclose(h);
    return 1;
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

int pas_file_need_mode(pfile_t *f, int mode) {
    if (f->mode != mode) {
        pas_trap(mode == MODE_WRITE ? TRAP_NOTWRITE : TRAP_NOTREAD);
        return 0;
    }
    return 1;
}

// ----------------------------------------------------------------------------- dispatch
static void file_call(vm_thread_t **thread, uint8_t fn, uint32_t arg) {
    switch (fn) {
        case FFI_FINIT: {
            int32_t a = pas_pop_int(thread);
            if (!pas_valid(a))
                return;
            // A file object whose variable cell is no longer held by the frame that created it belongs to a routine
            // that has returned: its entry is released and taken again. The table therefore holds as many entries as
            // the active routines have file variables, not one for every call.
            int slot = 0;
            for (int i = 3; i < g_nfiles && slot == 0; i++)
                if (!g_files[i].used || pas_frame_serial_of((uint32_t)g_files[i].owner) != g_files[i].serial)
                    slot = i;
            if (slot == 0) {
                if (g_nfiles >= MAX_FILES) {
                    pas_trap(TRAP_HEAP);
                    return;
                }
                slot = g_nfiles++;
            }
            pfile_t *f = &g_files[slot];
            uint32_t cells = arg > 1 ? arg : 1;
            uint32_t bufcell = f->used && (uint32_t)f->bufsize == cells ? f->bufcell : 0;
            if (f->used) {
                host_close(f);
                free(f->host);
                free(f->tb);
                free(f->cb);
                free(f->cd);
            }
            memset(f, 0, sizeof *f);
            f->used = 1;
            f->owner = a;
            f->serial = pas_frame_serial_of((uint32_t)a);
            f->bufsize = (int)cells;
            f->bufcell = bufcell ? bufcell : pas_arena_alloc(cells);
            if (f->bufcell == 0) {
                f->used = 0;
                return;
            }
            memset(&pas_def[f->bufcell], CELL_UNDEF, cells);
            f->text = arg == 0;
            f->esize = (int)arg;
            pas_mem[a] = slot;
            pas_def[a] = CELL_INT;
            return;
        }
        case FFI_EXTFILE: {
            int32_t a = pas_pop_int(thread);
            if (!pas_valid(a))
                return;
            pfile_t *f = pas_file_of((int32_t)pas_mem[a]);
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
            pfile_t *f = pas_file_of(pas_pop_int(thread));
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
                    pas_file_put(f, "\n", 1);
                }
                f->mode = MODE_READ;
                f->tpos = 0;
                f->cpos = 0;
                f->stale = 1;
                BUFDEF(f) = 0;
            } else {
                f->mode = MODE_WRITE;
                f->opened_once = 1;
                if (f->host && !host_open(f, 0))
                    return;
                f->tlen = f->clen = 0;
                f->tpos = f->cpos = 0;
                f->dirty = f->host != NULL;
                f->stale = 0;
                memset(&pas_def[f->bufcell], CELL_UNDEF, f->esize > 1 ? (size_t)f->esize : 1);
            }
            return;
        }
        case FFI_GET: {
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f || !pas_file_need_mode(f, MODE_READ))
                return;
            if (f->bufref) {
                pas_trap(TRAP_FILEBUFREF);
                return;
            }
            if (f->text) {
                if (pas_file_peek(f) < 0)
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
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f || !pas_file_need_mode(f, MODE_WRITE))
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
                pas_file_put(f, &c, 1);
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
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f)
                PAS_RET_INT(thread, 0);
            if (f->text) {
                if (f->mode == MODE_READ && BUFDEF(f) == 0) {
                    int c = pas_file_peek(f);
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
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f)
                return;
            if (v.type == VM_VAL_FLOAT) {
                BUF(f) = pas_slot_bits(&v);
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
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (f && f->text && f->mode == MODE_READ && BUFDEF(f) == 0) {
                pas_trap(TRAP_FILEBUF);
                PAS_RET_INT(thread, 0);
            }
            if (f && !f->text && f->mode == MODE_READ)
                typed_sync(f);
            PAS_RET_INT(thread, f ? (int32_t)f->bufcell : 0);
        }
        case FFI_FBREF: {
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (f)
                f->bufref = (int)arg;
            return;
        }
        case FFI_EOF: {
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f)
                PAS_RET_BOOL(thread, 1);
            if (f->mode == MODE_CLOSED) {
                pas_trap(TRAP_NOTREAD);
                PAS_RET_BOOL(thread, 1);
            }
            if (f->mode == MODE_WRITE)
                PAS_RET_BOOL(thread, 1);
            if (f->text)
                PAS_RET_BOOL(thread, pas_file_peek(f) < 0);
            PAS_RET_BOOL(thread, f->cpos >= f->clen);
        }
        case FFI_FILEPUT: {
            vm_value_t v = vm_pop(thread);
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f || !pas_file_need_mode(f, MODE_WRITE))
                return;
            if (v.type == VM_VAL_FLOAT) {
                cput(f, pas_slot_bits(&v), CELL_REAL);
            } else {
                cput(f, pas_as_int(v), CELL_INT);
            }
            f->dirty = f->host != NULL;
            return;
        }
        case FFI_FILEGET: {
            pfile_t *f = pas_file_of(pas_pop_int(thread));
            if (!f || !pas_file_need_mode(f, MODE_READ))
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
            pas_trap(TRAP_GROUP);
            return;
    }
}

static const uint8_t k_services[] = {PAS_GRP_FILE_SERVICES};

const pas_group_t pas_group_file = {PAS_GRP_FILE, "file",    k_services,   sizeof k_services,
                                    file_call,    file_init, file_shutdown};

#endif
