/**
 * @file pas_types.h
 * @brief Width of the arithmetic of the Pascal runtime: the types of a memory cell and of a real.
 *
 * The runtime does all of its arithmetic in 32 bits, like the VM: integers are `int32_t`, reals are IEEE
 * single-precision floats (the FLOAT of the VM) and a memory cell has 32 bits. Defining `PAS_REAL64`
 * (`make -C runtime REAL64=1`) selects the optional 64-bit arithmetic of Pascal-P5 instead: reals are IEEE doubles and
 * a memory cell has 64 bits. A program must be compiled for the same width as the runner that executes it
 * (`p5c --real64`); the image header records the width and the loader of `runvm` refuses a program of the other width.
 *
 * @author Emiliano Gonzalez - LU3VEA
 */
#ifndef PAS_TYPES_H
#define PAS_TYPES_H

#include <stdint.h>

#ifdef PAS_REAL64
/** @brief Number of bits of a real. */
#define PAS_REAL_BITS 64
/** @brief One memory cell: holds an integer, a character, a boolean, an address, a set word or the bits of an IEEE
 * double. */
typedef int64_t pas_cell_t;
/** @brief The unsigned type of the width of a memory cell. */
typedef uint64_t pas_ucell_t;
/** @brief A Pascal real: an IEEE double. */
typedef double pas_real_t;
#else
/** @brief Number of bits of a real. */
#define PAS_REAL_BITS 32
/** @brief One memory cell: holds an integer, a character, a boolean, an address, a set word or the bits of an IEEE
 * float. */
typedef int32_t pas_cell_t;
/** @brief The unsigned type of the width of a memory cell. */
typedef uint32_t pas_ucell_t;
/** @brief A Pascal real: an IEEE single-precision float, the FLOAT of the VM. */
typedef float pas_real_t;
#endif

/** @brief Number of bytes of a memory cell and of a real. */
#define PAS_CELL_BYTES ((int)sizeof(pas_cell_t))

_Static_assert(sizeof(pas_real_t) == sizeof(pas_cell_t), "a real must fill exactly one memory cell");

#endif /* PAS_TYPES_H */
