/**
 * @file pas_rt.h
 * @brief Internal interface shared by the modules of the Pascal runtime.
 */
#ifndef PAS_RT_H
#define PAS_RT_H

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ffi_pascal.h"
#include "pas_ext.h"
#include "pas_group.h"
#include "pas_types.h"

/**
 * @brief Number of cells of the runtime memory.
 *
 * A cell takes 5 bytes (9 with PAS_REAL64): the value and a byte that tells whether it is defined. The default is 64M
 * cells (the pages that a program does not touch are never committed). A runner for a small target defines
 * PAS_MEM_CELLS with the number of cells that `p5c` reports (`make -C runtime MEM_CELLS=<cells>`), or PAS_MEM_LOG2 for
 * a power of two.
 */
#ifndef PAS_MEM_CELLS
#ifndef PAS_MEM_LOG2
#define PAS_MEM_LOG2 26
#endif
#define PAS_MEM_CELLS (1u << PAS_MEM_LOG2)
#endif
/** @brief Number of cells of a set value (256 members). */
#define PAS_SET_WORDS 8

/** @brief State of a cell. */
enum { CELL_UNDEF = 0, CELL_INT = 1, CELL_DEAD = 2, CELL_REAL = 3 };

extern pas_cell_t pas_mem[PAS_MEM_CELLS];
extern uint8_t pas_def[PAS_MEM_CELLS];

/** @brief Raises a run-time error unless one is already pending. */
void pas_trap(int code);
/** @brief Converts a stack value to an integer. */
int32_t pas_as_int(vm_value_t v);
/** @brief Converts a stack value to a real (an INT converts to the nearest real). */
pas_real_t pas_as_real(vm_value_t v);

/**
 * @name Stack access
 *
 * A service reads its operands from the VM stack and pushes its result onto it directly: nothing is built
 * in a temporary `vm_value_t` and nothing is copied. A real travels as a VM_VAL_FLOAT value. With 32-bit reals it is
 * the `number.real` of the VM. With 64-bit reals (`PAS_REAL64`) its payload (the `lib_obj` words) holds the bits of
 * the double, because the VM keeps FLOAT values in 32 bits: the VM only copies such a value. In both widths every
 * operation on a real is a runtime service. Only the fields that belong to the type of a value are written; the VM
 * never reads the others.
 * @{
 */

/** @brief Integer held by a stack slot. */
static inline int32_t pas_slot_int(const vm_value_t *v) {
    return v->type == VM_VAL_INT ? v->number.integer : pas_as_int(*v);
}

/** @brief Pops an integer. */
static inline int32_t pas_pop_int(vm_thread_t **thread) {
    return pas_slot_int(&(*thread)->stack[--(*thread)->sp]);
}

/** @brief Reads the integer on top of the stack without popping it. */
static inline int32_t pas_top_int(vm_thread_t **thread) {
    return pas_slot_int(&(*thread)->stack[(*thread)->sp - 1]);
}

/** @brief Pops a real (an INT operand converts to the nearest real). */
static inline pas_real_t pas_pop_real(vm_thread_t **thread) {
    return pas_as_real((*thread)->stack[--(*thread)->sp]);
}

/** @brief Pushes an INT value. */
static inline void pas_push_int(vm_thread_t **thread, int32_t v) {
    vm_value_t *slot = &(*thread)->stack[(*thread)->sp++];
    slot->type = VM_VAL_INT;
    slot->number.integer = v;
}

/** @brief Pushes a BOOL value. */
static inline void pas_push_bool(vm_thread_t **thread, int v) {
    vm_value_t *slot = &(*thread)->stack[(*thread)->sp++];
    slot->type = VM_VAL_BOOL;
    slot->number.boolean = v != 0;
}

/** @brief Pushes a real as a FLOAT value. */
static inline void pas_push_real(vm_thread_t **thread, pas_real_t d) {
    vm_value_t *slot = &(*thread)->stack[(*thread)->sp++];
    slot->type = VM_VAL_FLOAT;
#ifdef PAS_REAL64
    uint64_t bits;
    memcpy(&bits, &d, sizeof bits);
    slot->lib_obj.heap_ref = (uint32_t)bits;
    slot->lib_obj.lib_idx = (uint32_t)(bits >> 32);
#else
    slot->number.real = d;
#endif
}

/** @brief Converts the text of a real constant to the nearest real (a float or a double, as `pas_real_t` is). */
static inline pas_real_t pas_strtor(const char *text) {
#ifdef PAS_REAL64
    return strtod(text, NULL);
#else
    return strtof(text, NULL);
#endif
}

/**
 * @brief Checks the result of a real operation.
 * @param r Result.
 * @return `r` when it is finite; otherwise 0 after raising TRAP_REALBIG, because the operation overflowed the real
 *         range (or its operand was outside the domain of the operation).
 */
static inline pas_real_t pas_real_checked(pas_real_t r) {
    if (!isfinite(r)) {
        pas_trap(TRAP_REALBIG);
        return 0;
    }
    return r;
}

/** @brief Returns the bits of a real as the content of a memory cell. */
static inline pas_cell_t pas_real_to_cell(pas_real_t d) {
    pas_cell_t bits;
    memcpy(&bits, &d, sizeof bits);
    return bits;
}

/** @brief Returns the real whose bits a memory cell holds. */
static inline pas_real_t pas_cell_to_real(pas_cell_t bits) {
    pas_real_t d;
    memcpy(&d, &bits, sizeof d);
    return d;
}

/** @brief Bits of the FLOAT stack value `v` as the content of a memory cell (no conversion of the value). */
static inline pas_cell_t pas_slot_bits(const vm_value_t *v) {
#ifdef PAS_REAL64
    return (pas_cell_t)(((uint64_t)v->lib_obj.lib_idx << 32) | v->lib_obj.heap_ref);
#else
    pas_cell_t bits;
    memcpy(&bits, &v->number.real, sizeof bits);
    return bits;
#endif
}

/** @brief Pushes a FLOAT stack value that holds the bits `bits` of a memory cell (no conversion of the value). */
static inline void pas_push_bits(vm_thread_t **thread, pas_cell_t bits) {
    vm_value_t *slot = &(*thread)->stack[(*thread)->sp++];
    slot->type = VM_VAL_FLOAT;
#ifdef PAS_REAL64
    slot->lib_obj.heap_ref = (uint32_t)bits;
    slot->lib_obj.lib_idx = (uint32_t)((uint64_t)bits >> 32);
#else
    memcpy(&slot->number.real, &bits, sizeof bits);
#endif
}

#ifdef PAS_REAL64
/**
 * @name 64-bit integers
 *
 * A value of `int64_t` or `uint64_t` travels on the VM stack as a FLOAT slot that holds its 64 bits, the way a 64-bit
 * real does, and a memory cell holds the same bits (the cell is marked as CELL_REAL, which only means "all the bits of
 * the cell"). Nothing converts the value on its way, so every bit pattern survives. An INT slot read as a 64-bit
 * integer is sign-extended.
 * @{
 */
/** @brief Pops a 64-bit integer. */
static inline int64_t pas_pop_i64(vm_thread_t **thread) {
    const vm_value_t *v = &(*thread)->stack[--(*thread)->sp];
    return v->type == VM_VAL_FLOAT ? (int64_t)pas_slot_bits(v) : (int64_t)pas_slot_int(v);
}

/** @brief Pushes a 64-bit integer. */
static inline void pas_push_i64(vm_thread_t **thread, int64_t v) {
    pas_push_bits(thread, (pas_cell_t)v);
}
/** @} */
#endif

/** @brief Pushes the INT result of a service and returns from it. */
#define PAS_RET_INT(thread, v)                                                                                         \
    do {                                                                                                               \
        pas_push_int(thread, v);                                                                                       \
        return;                                                                                                        \
    } while (0)
/** @brief Pushes the BOOL result of a service and returns from it. */
#define PAS_RET_BOOL(thread, v)                                                                                        \
    do {                                                                                                               \
        pas_push_bool(thread, v);                                                                                      \
        return;                                                                                                        \
    } while (0)
/** @brief Pushes the real result of a service and returns from it. */
#define PAS_RET_REAL(thread, v)                                                                                        \
    do {                                                                                                               \
        pas_push_real(thread, v);                                                                                      \
        return;                                                                                                        \
    } while (0)
/** @} */

/**
 * @name Checked integer arithmetic
 *
 * Integer arithmetic stays in 32 bits: the overflow of every operation is detected from the 32-bit result. The integer
 * range of the reference implementation is symmetric: -maxint..maxint, so INT32_MIN is an overflow too. An overflow
 * raises TRAP_OVERFLOW and the operation returns 0.
 * @{
 */
static inline int32_t pas_checked_result(int overflow, int32_t r) {
    if (overflow || r == INT32_MIN) {
        pas_trap(TRAP_OVERFLOW);
        return 0;
    }
    return r;
}

/** @brief a + b, checked. */
static inline int32_t pas_checked_add(int32_t a, int32_t b) {
    int32_t r;
    int overflow = __builtin_add_overflow(a, b, &r);
    return pas_checked_result(overflow, r);
}

/** @brief a - b, checked. */
static inline int32_t pas_checked_sub(int32_t a, int32_t b) {
    int32_t r;
    int overflow = __builtin_sub_overflow(a, b, &r);
    return pas_checked_result(overflow, r);
}

/** @brief a * b, checked. */
static inline int32_t pas_checked_mul(int32_t a, int32_t b) {
    int32_t r;
    int overflow = __builtin_mul_overflow(a, b, &r);
    return pas_checked_result(overflow, r);
}

/** @brief a div b, checked; `b` must not be zero. */
static inline int32_t pas_checked_div(int32_t a, int32_t b) {
    if (b == -1)
        return pas_checked_sub(0, a);
    return pas_checked_result(0, a / b);
}
/** @} */

/** @brief Returns a constant table. */
const int32_t *pas_table(uint32_t idx);
/** @brief Returns a string literal. */
const char *pas_string(uint32_t idx, uint32_t *len);
/**
 * @brief Allocates a block of the arena; returns its first cell, or 0 after raising TRAP_HEAP.
 *
 * The arena grows downwards from the top of the program memory. A block is preceded by one cell that holds its size.
 * The runtime uses it for the buffer variables of files; the group `heap` also hands out the dynamic variables of
 * `new` from it.
 */
uint32_t pas_arena_alloc(uint32_t size);
/** @brief True when a reference lies in the cell range [lo, hi): a VAR parameter (`with` = 0) or a `with` record (1).
 */
int pas_ref_in(uint32_t lo, uint32_t hi, int with);

/** @brief Heap record allocated with explicit variant tags (`new(p, c1, ...)`). */
typedef struct {
    uint32_t addr; /**< first cell of the record */
    int ntags;     /**< number of tags */
    int32_t *tags; /**< the tag values, `ntags` entries (owned by the heap group) */
} pas_tagblk_t;

#if PAS_WITH_HEAP
/** @brief Allocates a dynamic variable of `size` cells, reusing a disposed block of the same size when there is one. */
uint32_t pas_heap_alloc(uint32_t size);
/** @brief The tag record that starts at `addr`, or NULL when the block was not allocated with explicit tags. */
pas_tagblk_t *pas_tagblk_of(uint32_t addr);
#else
#define pas_tagblk_of(addr) ((pas_tagblk_t *)NULL)
#endif

/** @brief Value of pas_frame_serial_of() for a cell that no active frame holds. */
#define PAS_NO_FRAME UINT32_MAX

/**
 * @brief Serial number of the activation whose frame holds a cell.
 *
 * Every frame that is entered gets a number that no other frame of the run has, so a number that is stored together
 * with the address of a cell tells later whether the frame that held the cell then is still the one that holds it.
 * @param cell Address of a cell of Pascal memory.
 * @return The serial of the frame, or PAS_NO_FRAME when no active frame holds the cell.
 */
uint32_t pas_frame_serial_of(uint32_t cell);

/** @brief Checks that an address designates a live cell range; traps otherwise. */
int pas_valid(int32_t addr);

/**
 * @brief Resizes a block of host memory; it never returns NULL.
 *
 * The runtime cannot continue a program whose bookkeeping tables have no room left, so when the host has no
 * memory the function writes `*** Runtime error: host memory exhausted` on the standard error output and ends
 * the process with status 2.
 *
 * @param p Block to resize, or NULL to allocate a new one.
 * @param n New size in bytes; it must not be zero.
 * @return The resized block.
 */
void *pas_xrealloc(void *p, size_t n);

#endif /* PAS_RT_H */
