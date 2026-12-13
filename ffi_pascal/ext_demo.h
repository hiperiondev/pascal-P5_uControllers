/**
 * @file ext_demo.h
 * @brief Host functions of the modules `demo` and `ffi_print`, used by the tests and as a model for new modules.
 *
 * The Pascal declarations of these functions are in `include/demo.inc`. To add a module of your own: write its
 * functions with the signature of pas_ext_fn_t, list them in an array of pas_ext_entry_t, register the array with
 * pas_ext_register() before the program runs (see `runtime/runvm.c`) and declare the routines in an include file.
 *
 * @author Emiliano Gonzalez - LU3VEA
 */
#ifndef EXT_DEMO_H
#define EXT_DEMO_H

/**
 * @brief Registers the modules `demo` and `ffi_print`.
 *
 * `demo` has `twice`, `hyp`, `scale`, `swap`, `say`, `upcase`, `fail` and `leak`. `ffi_print` has `print`, the foreign
 * function `ffi_print` of the VM registered without changes.
 */
void ext_demo_register(void);

#endif /* EXT_DEMO_H */
