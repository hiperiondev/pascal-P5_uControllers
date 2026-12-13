/**
 * @file pas_ext.h
 * @brief Host functions that a Pascal program calls as `external` routines.
 *
 * A program declares a host function with the directive `external 'module' ['symbol']` (compiler option `x`).
 * The compiler turns every call into the service FFI_XCALL, and binds each routine that the program calls when the
 * program starts (FFI_XIMPORT). The runtime finds the function by the pair (module, symbol) in the registry that
 * this file defines; a pair that nobody registered stops the program before it runs, with TRAP_EXTERNAL.
 *
 * A host function reads its arguments from the VM stack, the last argument on top, and pushes its result when the
 * routine is a function. A scalar argument (integer, character, boolean, enumeration, subrange) arrives as an INT
 * stack value and a real as the `pas_real_t` (a 32-bit float; a double with PAS_REAL64) read by pas_pop_real(); the
 * argument of a VAR parameter is the address of a cell of the Pascal memory, which pas_ext_get_int(),
 * pas_ext_put_int() and the other helpers below read and write.
 * The function must leave the stack exactly as its declaration says: the arguments removed and, for a function, one
 * result pushed. The runtime checks this after every call and stops the program with TRAP_EXTERNAL otherwise.
 *
 * An existing VM foreign function (`vm_foreign_function_t`) can be registered as it is, with PAS_EXT_VMFFI().
 *
 * @author Emiliano Gonzalez - LU3VEA
 */
#ifndef PAS_EXT_H
#define PAS_EXT_H

#include <stdio.h>
#include <stddef.h>
#include <stdint.h>

#include "pas_types.h"
#include "vm.h"

/**
 * @brief A native host function.
 * @param thread VM thread; the function pops its arguments from the stack of the thread and pushes its result.
 * @param arg The constant stored in the registry entry (see pas_ext_entry_t::arg).
 */
typedef void (*pas_ext_fn_t)(vm_thread_t **thread, uint32_t arg);

/**
 * @brief One host function of the registry.
 *
 * Exactly one of `fn` and `vmffi` is set; use PAS_EXT_NATIVE() and PAS_EXT_VMFFI() to build an entry.
 */
typedef struct {
    const char *module;          /**< Module name, the first string of the `external` directive. */
    const char *symbol;          /**< Symbol name, the second string of the directive (the routine name by default). */
    pas_ext_fn_t fn;             /**< Native function, or NULL when the entry wraps a VM foreign function. */
    vm_foreign_function_t vmffi; /**< VM foreign function that the entry wraps, or NULL. */
    uint8_t vmfn;                /**< Value passed as `fn` to `vmffi`. */
    uint32_t arg;                /**< Value passed as `arg` to `fn` or to `vmffi`. */
    const char *sig;  /**< Types of the arguments of a VM foreign function, or NULL (see PAS_EXT_VMFFI_SIG). */
    const char *decl; /**< Pascal heading of the routine without `external`, or NULL (see PAS_EXT_DECL). */
} pas_ext_entry_t;

/** @brief Entry for a native function `fn` registered as `symbol` of `module`. */
#define PAS_EXT_NATIVE(module, symbol, fn)                                                                             \
    { module, symbol, fn, NULL, 0, 0, NULL, NULL }

/**
 * @brief Entry for an existing VM foreign function.
 *
 * The function is called with `fn_id` and `arg` as its `fn` and `arg` parameters. It pops its arguments from the stack
 * as the VM does. For a Pascal function, the value that it returns is pushed as the result of the routine: an INT,
 * UINT or BOOL becomes an integer and a FLOAT becomes a real. With 32-bit reals (the default) a VM foreign function
 * reads a Pascal real argument as the FLOAT of the VM. With 64-bit reals (PAS_REAL64) it would see the 64 bits of a
 * double, not a 32-bit float, so register it with PAS_EXT_VMFFI_SIG() or wrap it in a native function.
 */
#define PAS_EXT_VMFFI(module, symbol, ffi, fn_id, arg)                                                                 \
    { module, symbol, NULL, ffi, fn_id, arg, NULL, NULL }

/**
 * @brief Entry for a VM foreign function that takes real arguments.
 *
 * `sig` has one character per argument, in the order of the Pascal declaration: `r` for a real, anything else (`i`,
 * `a`) for a value that is passed unchanged. With 64-bit reals (PAS_REAL64) the runtime converts, before the call,
 * every `r` argument from the 64-bit real of Pascal to the 32-bit FLOAT value that the VM function expects; with
 * 32-bit reals a real already is that FLOAT value and nothing is converted. A FLOAT result becomes a real. The length
 * of `sig` must equal the number of arguments of the routine, which the runtime checks when it binds the call.
 */
#define PAS_EXT_VMFFI_SIG(module, symbol, ffi, fn_id, arg, sig)                                                        \
    { module, symbol, NULL, ffi, fn_id, arg, sig, NULL }

/**
 * @brief Entry for a native function that carries its Pascal heading, for pas_ext_emit_inc().
 *
 * `decl` is the heading as it is written in Pascal without the directive, for example
 * `"function twice(x: integer): integer"`.
 */
#define PAS_EXT_DECL(module, symbol, fn, decl)                                                                         \
    { module, symbol, fn, NULL, 0, 0, NULL, decl }

/**
 * @brief Adds host functions to the registry.
 * @param entries Entries to add. The array must stay valid while the program runs.
 * @param n Number of entries. When a module and symbol are registered more than once, the first entry wins.
 */
void pas_ext_register(const pas_ext_entry_t *entries, size_t n);

/**
 * @brief Writes the include file of a module: `{$x+}` and one `external` declaration for each entry that has a heading.
 * @param out Destination.
 * @param module Name of the module.
 * @return Number of declarations written; 0 when the module has none (nothing is written then).
 */
int pas_ext_emit_inc(FILE *out, const char *module);

/**
 * @brief Prepares the binding of the external routines of a program.
 * @param tables Number of entries of the constant tables of the program image.
 */
void pas_ext_init(uint32_t tables);

/** @brief Releases the memory of the bindings. The registry itself is kept. */
void pas_ext_shutdown(void);

/**
 * @brief Runs FFI_XIMPORT: binds the host function named by a table entry.
 * @param thread VM thread.
 * @param arg Index of the table entry (module string, symbol string, arguments, results).
 */
void pas_ext_import(vm_thread_t **thread, uint32_t arg);

/**
 * @brief Runs FFI_XCALL: calls the host function named by a table entry.
 * @param thread VM thread.
 * @param arg Index of the table entry (module string, symbol string, arguments, results).
 */
void pas_ext_call(vm_thread_t **thread, uint32_t arg);

/**
 * @brief Reads an integer (or character, boolean, enumeration) from a cell of the Pascal memory.
 * @param addr Address of the cell, as received for a VAR parameter.
 * @return The value; raises a run-time error and returns 0 when the address is invalid or the cell is undefined.
 */
int32_t pas_ext_get_int(int32_t addr);

/**
 * @brief Stores an integer into a cell of the Pascal memory and marks the cell as defined.
 * @param addr Address of the cell.
 * @param v Value to store. A run-time error is raised when the address is invalid.
 */
void pas_ext_put_int(int32_t addr, int32_t v);

/**
 * @brief Reads a real from a cell of the Pascal memory.
 * @param addr Address of the cell.
 * @return The value; raises a run-time error and returns 0 when the address is invalid or the cell is undefined.
 */
pas_real_t pas_ext_get_real(int32_t addr);

/**
 * @brief Stores a real into a cell of the Pascal memory and marks the cell as defined.
 * @param addr Address of the cell.
 * @param v Value to store. A run-time error is raised when the address is invalid.
 */
void pas_ext_put_real(int32_t addr, pas_real_t v);

/**
 * @brief Copies the characters of a Pascal array into a C buffer.
 *
 * A Pascal array of characters uses one cell per character, so the address received for a VAR parameter of an array
 * type, or for its first element, is the address of the first cell.
 *
 * @param addr Address of the first cell.
 * @param n Number of characters to copy.
 * @param buf Destination, at least `n` bytes long.
 * @return 0 when the characters were copied; -1 after raising a run-time error (invalid address or undefined cell).
 */
int pas_ext_get_chars(int32_t addr, uint32_t n, char *buf);

/**
 * @brief Copies characters from a C buffer into a Pascal array.
 * @param addr Address of the first cell.
 * @param n Number of characters to store.
 * @param buf Source, at least `n` bytes long.
 * @return 0 when the characters were stored; -1 after raising a run-time error (invalid address).
 */
int pas_ext_put_chars(int32_t addr, uint32_t n, const char *buf);

#endif /* PAS_EXT_H */
