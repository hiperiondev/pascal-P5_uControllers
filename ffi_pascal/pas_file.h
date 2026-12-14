/**
 * @file pas_file.h
 * @brief File objects of the Pascal runtime, shared by the groups `file`, `text` and `realio`.
 *
 * A file variable of a Pascal program holds the handle of a file object of this table. Files other than input and
 * output live in memory: `rewrite` empties the file, `reset` reads it back. Text files hold bytes, typed files hold
 * cells together with the real/integer tag of every cell. The group `file` owns the table; the text groups use the
 * functions declared here to read and write the bytes of a text file.
 *
 * @author Emiliano Gonzalez - LU3VEA
 */
#ifndef PAS_FILE_H
#define PAS_FILE_H

#include "pas_rt.h"

#if PAS_WITH_FILE

/** @brief Mode of a file object. */
enum { MODE_CLOSED = 0, MODE_READ = 1, MODE_WRITE = 2 };

/** @brief A file object. */
typedef struct {
    int used;
    int mode;
    int text;
    int esize;       /**< cells per element of a typed file */
    int opened_once; /**< rewrite has been executed at least once */
    int bufref;      /**< the buffer variable is referenced by a VAR parameter */
    int32_t owner;   /**< cell of the file variable that the object was created for (0 for input and output) */
    uint32_t serial; /**< serial of the frame that held `owner` then (see pas_frame_serial_of()) */
    int bufsize;     /**< cells reserved for the buffer variable */
    FILE *stream;    /**< standard input or output, or the host stream of a bound text file */
    uint8_t *tb;     /**< text contents */
    size_t tlen, tcap, tpos;
    pas_cell_t *cb; /**< typed contents, one entry per cell */
    uint8_t *cd;
    size_t clen, ccap, cpos;
    uint32_t bufcell; /**< first memory cell of the buffer variable f^ (esize cells for a typed file) */
    int stale;        /**< the buffer variable does not yet hold the component at cpos */
    char *host;       /**< name of the bound host file, NULL for an internal file */
    int dirty;        /**< typed contents not yet written to the host file */
} pas_file_t;

/** @brief Buffer variable of a file object. */
#define PAS_FILE_BUF(f) pas_mem[(f)->bufcell]
/** @brief Definedness of the buffer variable of a file object. */
#define PAS_FILE_BUFDEF(f) pas_def[(f)->bufcell]

/**
 * @brief File object of a handle.
 * @param h Handle held by a file variable.
 * @return The file object, or NULL after raising TRAP_UNDEFINED when the handle names no file.
 */
pas_file_t *pas_file_of(int32_t h);

/**
 * @brief Checks the mode of a file.
 * @param f File object.
 * @param mode MODE_READ or MODE_WRITE.
 * @return 1 when the file is in that mode; otherwise 0 after raising TRAP_NOTWRITE or TRAP_NOTREAD.
 */
int pas_file_need_mode(pas_file_t *f, int mode);

/**
 * @brief Releases the file objects that belong to a block of dynamic variables.
 *
 * The objects of the file components of a dynamic variable (created when `new` runs) are taken by a later file
 * variable once the variable is disposed.
 *
 * @param lo First cell of the block.
 * @param hi First cell after the block.
 */
void pas_file_release_range(uint32_t lo, uint32_t hi);

/**
 * @brief Next byte of a text file in read mode, without consuming it.
 * @param f File object.
 * @return The byte, -1 at the end of the file.
 */
int pas_file_peek(pas_file_t *f);

/**
 * @brief Appends bytes to a text file in write mode.
 * @param f File object.
 * @param s Bytes to write.
 * @param n Number of bytes.
 */
void pas_file_put(pas_file_t *f, const char *s, size_t n);

#endif /* PAS_WITH_FILE */

#if PAS_WITH_TEXT

/**
 * @brief Checks a field width.
 * @param w Width, INT32_MIN when the program gave none.
 * @return 1 when the width is valid; otherwise 0 after raising TRAP_WIDTH.
 */
int pas_text_need_width(int32_t w);
/** @brief Writes `count` blanks to a text file. */
void pas_text_put_blanks(pas_file_t *f, size_t count);
/** @brief Writes `count` zeros to a text file. */
void pas_text_put_zeros(pas_file_t *f, size_t count);
/** @brief Number of blanks that bring a text of `n` characters to the field width `w` (INT32_MIN: no width). */
size_t pas_text_pad_for(size_t n, int32_t w);
/** @brief Writes `n` characters right-aligned in a field of width `w` (INT32_MIN: no width). */
void pas_text_put_padded(pas_file_t *f, const char *s, size_t n, int32_t w);
/** @brief Skips the blanks, tabs and line ends in front of the read position of a text file. */
void pas_text_skip_blanks(pas_file_t *f);

#endif /* PAS_WITH_TEXT */

#endif /* PAS_FILE_H */
