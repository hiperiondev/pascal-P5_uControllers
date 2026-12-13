// ext_demo.c
// Host functions of the modules `demo` and `ffi_print`. The Pascal declarations are in include/demo.inc.
#include <ctype.h>
#include <stdio.h>
#include <tgmath.h>

#include "ext_demo.h"
#include "ffi_print.h"
#include "vm.h"
#include "pas_rt.h"

// function twice(x: integer): integer
static void demo_twice(vm_thread_t **thread, uint32_t arg) {
    (void)arg;
    int32_t x = pas_pop_int(thread);
    pas_push_int(thread, 2 * x);
}

// function hyp(a, b: real): real
static void demo_hyp(vm_thread_t **thread, uint32_t arg) {
    (void)arg;
    pas_real_t b = pas_pop_real(thread);
    pas_real_t a = pas_pop_real(thread);
    pas_push_real(thread, sqrt(a * a + b * b));
}

// procedure scale(var x: real; k: real)
static void demo_scale(vm_thread_t **thread, uint32_t arg) {
    (void)arg;
    pas_real_t k = pas_pop_real(thread);
    int32_t x = pas_pop_int(thread);
    pas_real_t v = pas_ext_get_real(x);
    pas_ext_put_real(x, v * k);
}

// procedure swap(var a, b: integer)
static void demo_swap(vm_thread_t **thread, uint32_t arg) {
    (void)arg;
    int32_t pb = pas_pop_int(thread);
    int32_t pa = pas_pop_int(thread);
    int32_t a = pas_ext_get_int(pa);
    int32_t b = pas_ext_get_int(pb);
    pas_ext_put_int(pa, b);
    pas_ext_put_int(pb, a);
}

// procedure say(var first: char; n: integer): writes the n characters that start at `first`, followed by a new line
static void demo_say(vm_thread_t **thread, uint32_t arg) {
    (void)arg;
    int32_t n = pas_pop_int(thread);
    int32_t first = pas_pop_int(thread);
    char buf[256];
    if (n < 0 || n >= (int32_t)sizeof buf) {
        pas_trap(TRAP_RANGE);
        return;
    }
    if (pas_ext_get_chars(first, (uint32_t)n, buf) != 0)
        return;
    buf[n] = '\0';
    printf("%s\n", buf);
}

// procedure upcase(var first: char; n: integer): converts the n characters that start at `first` to upper case
static void demo_upcase(vm_thread_t **thread, uint32_t arg) {
    (void)arg;
    int32_t n = pas_pop_int(thread);
    int32_t first = pas_pop_int(thread);
    char buf[256];
    if (n < 0 || n >= (int32_t)sizeof buf) {
        pas_trap(TRAP_RANGE);
        return;
    }
    if (pas_ext_get_chars(first, (uint32_t)n, buf) != 0)
        return;
    for (int32_t i = 0; i < n; i++)
        buf[i] = (char)toupper((unsigned char)buf[i]);
    pas_ext_put_chars(first, (uint32_t)n, buf);
}

// procedure fail: ends the program with a run-time error
static void demo_fail(vm_thread_t **thread, uint32_t arg) {
    (void)thread;
    (void)arg;
    pas_trap(TRAP_EXTERNAL);
}

// procedure leak(x: integer): does not pop its argument, which breaks the contract of its declaration
static void demo_leak(vm_thread_t **thread, uint32_t arg) {
    (void)thread;
    (void)arg;
}

// A raw VM foreign function of the kind that a VM library offers: it pops two 32-bit FLOAT values and returns their
// product as a FLOAT. It is registered with the signature "rr", so that Pascal reals of any width reach it as FLOATs.
static vm_value_t vm_fmul(vm_thread_t **thread, uint8_t fn, uint32_t arg) {
    (void)fn;
    (void)arg;
    vm_value_t b = (*thread)->stack[--(*thread)->sp];
    vm_value_t a = (*thread)->stack[--(*thread)->sp];
    vm_value_t r;
    r.type = VM_VAL_FLOAT;
    r.number.real = a.number.real * b.number.real;
    return r;
}

static const pas_ext_entry_t k_entries[] = {
    PAS_EXT_DECL("demo", "twice", demo_twice, "function twice(x: integer): integer"),
    PAS_EXT_DECL("demo", "hyp", demo_hyp, "function hyp(a, b: real): real"),
    PAS_EXT_DECL("demo", "scale", demo_scale, "procedure scale(var x: real; k: real)"),
    PAS_EXT_DECL("demo", "swap", demo_swap, "procedure swap(var a, b: integer)"),
    PAS_EXT_DECL("demo", "say", demo_say, "procedure say(var first: char; n: integer)"),
    PAS_EXT_DECL("demo", "upcase", demo_upcase, "procedure upcase(var first: char; n: integer)"),
    PAS_EXT_DECL("demo", "fail", demo_fail, "procedure fail"),
    PAS_EXT_DECL("demo", "leak", demo_leak, "procedure leak(x: integer)"),
    // the foreign function of the VM, as it is: it pops one value and prints it
    PAS_EXT_VMFFI("ffi_print", "print", ffi_print, 0, 0),
    // a raw VM function with real arguments, through the signature adapter
    {"vmreal", "fmul", NULL, vm_fmul, 0, 0, "rr", "function fmul(a, b: real): real"},
};

void ext_demo_register(void) {
    pas_ext_register(k_entries, sizeof k_entries / sizeof *k_entries);
}
