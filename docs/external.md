# External routines: host functions as Pascal routines

A Pascal program can call functions written in C (the host) as if they were ordinary procedures and functions. The
program declares them with the directive `external`, normally in an include file, and the runner provides them from a
registry of host functions. The VM and `stack_vm/` are not modified: a call is one runtime service (`XCALL`).

```pascal
program demo(output);
var r: real;
{$include 'demo.inc'}              { declares: function hyp(a, b: real): real; external 'demo'; }
begin
  r := hyp(3.0, 4.0);
  writeln(r: 5: 1)
end.
```

## Enabling the extension: option `x`

`external` is not ISO 7185, so it is accepted only after `{$x+}`. Without it the compiler behaves as before and reports
`external` as an error. The include files of the project start with `{$x+}`, so including one enables it.

## Declaring a host function

```pascal
function  name(parameters): type; external 'module' ['symbol'];
procedure name(parameters);       external 'module' ['symbol'];
```

`module` and `symbol` are strings; the runner looks the pair up in its registry. When `symbol` is left out it is the
name of the routine in lower case. The declaration has no body and no `forward`.

| Parameter | Passed as | Host function reads it with |
|-----------|-----------|-----------------------------|
| `integer`, subrange, `char`, `boolean`, enumeration (by value) | an INT stack value | `pas_pop_int()` |
| `uint32`, `uint32_t` (by value) | the bit pattern of the word, as an INT stack value | `(uint32_t)pas_pop_int()` |
| `int8_t`, `int16_t`, `int32_t`, `uint8_t`, `uint16_t` (by value) | an INT stack value | `pas_pop_int()` |
| `real` (by value; an integer argument is converted) | a real (`pas_real_t`: a 32-bit float, a 64-bit double with `--real64`) | `pas_pop_real()` |
| any `var` parameter (a `var x: uint32` needs a `uint32` variable) | the address of the variable (its first cell) | `pas_pop_int()`, then `pas_ext_get_*()` / `pas_ext_put_*()` |
| pointer (by value) | the address | `pas_pop_int()` |

`int64_t` and `uint64_t` cannot cross the boundary: the compiler rejects (error 399) a parameter or a result of those types.

The result of a function is an integer, `uint32`, character, boolean, enumeration, subrange, pointer or real, pushed with
`pas_push_int()` (a `uint32_t` is pushed as `(int32_t)value`) or `pas_push_real()`. The compiler rejects (error 399) arrays, records and sets passed by value, files,
and procedural or functional parameters; an array or record is passed with `var`. An external routine cannot be passed
as a parameter either: call it from a routine of the program and pass that one.

The arguments are on the stack in the order of the declaration, so the host function pops the last one first.

Data of a Pascal program is stored one value per cell (32 bits, or 64 bits with `--real64`, plus a defined flag), so the address of an array is the
address of its first cell, element `i` is at `address + i - low bound`, and a character buffer is not a `char *`: copy
it with `pas_ext_get_chars()` and `pas_ext_put_chars()`. A packed array element cannot be passed with `var` (ISO error
197); declare the buffer as an unpacked `array [1..n] of char`, pass `buffer[1]`, and fill it from a packed string with
`unpack`.

## Include files

`{$include 'name'}` or `(*$include 'name'*)` on a line of its own is replaced by the lines of the file. The file is
searched in the directory of the file that includes it, then in the directories of `-I DIR` (repeatable), then in the
`include/` directory of the project. Includes may nest up to 16 levels; a file cannot include itself. An include file
cannot end inside a comment. A directive that shares its line with other text is an error.

Errors inside an include file are reported with the name of that file and the line inside it. The debug map and the
run-time errors keep the line numbers of the main file.

Include the routines after the `var` part of the program, where routine declarations start (ISO 7185 fixes the order
const, type, var, procedures). An include file with routines therefore uses only the predefined types or types that the
program declared before it.

Remember that a comment ends at the first `}` (or `*)`), so an include directive written inside a `{ }` comment ends
that comment.

## Binding and checks

- **At the start of the program** the runner binds every external routine that the program calls. A routine that no
  module registered stops the program before it runs, with `*** Runtime error [n]: External routine error` and the
  line `runtime error: the external routine 'module.symbol' is not registered in this runner` on the error output.
- **After every call** the runner checks that the host function left the VM stack as the declaration says (arguments
  removed, one result for a function) and stops the program otherwise. It cannot check the types of the arguments:
  keep the declaration and the C function together (see `include/demo.inc` and `ffi_pascal/ext_demo.c`).
- **The stack size** that `p5c` prints at the end of a compilation counts the arguments that wait on the stack. An
  external call creates no frame and no VM call.
- A host function raises a Pascal run-time error with `pas_trap(TRAP_EXTERNAL)` (or another `TRAP_*` of
  `ffi_abi.h`); the program stops at the line of the call.

## Writing a module

```c
#include "pas_rt.h"

// function twice(x: integer): integer
static void my_twice(vm_thread_t **thread, uint32_t arg) {
    (void)arg;
    int32_t x = pas_pop_int(thread);
    pas_push_int(thread, 2 * x);
}

static const pas_ext_entry_t k_entries[] = {
    PAS_EXT_NATIVE("mymodule", "twice", my_twice),
};

void mymodule_register(void) {
    pas_ext_register(k_entries, sizeof k_entries / sizeof *k_entries);
}
```

1. Put the file in `ffi_pascal/` (or anywhere) and add it to `SRC` in `runtime/Makefile`.
2. Call `mymodule_register()` in `runtime/runvm.c`, before `ffi_pascal_init()`, next to `ext_demo_register()`.
3. Write the declarations in an include file, for example `include/mymodule.inc`.
4. Add the source to the lists of `tests/stackcheck.py` and `tests/abi_check.py`, which build the runner themselves.

Helpers for the data of the Pascal memory (`ffi_pascal/pas_ext.h`): `pas_ext_get_int`, `pas_ext_put_int`,
`pas_ext_get_real`, `pas_ext_put_real`, `pas_ext_get_chars`, `pas_ext_put_chars`. They raise the Pascal run-time error
for a nil or undefined address, so the host function only has to return when one of them reports a problem.
When a module and a symbol are registered twice, the first registration wins.

## Using an existing VM foreign function

A function with the prototype of `vm_foreign_function_t` (`stack_vm/vm_ffis/ffi_print.c`, for example) is registered
as it is:

```c
PAS_EXT_VMFFI("ffi_print", "print", ffi_print, 0, 0)   // module, symbol, function, fn, arg
```

and declared as `procedure print(n: integer); external 'ffi_print';`. The function pops its arguments as it does in the
VM. For a Pascal function, the value it returns becomes the result: INT, UINT and BOOL become an integer and FLOAT
becomes a real.

With the default 32-bit reals a Pascal real on the stack is the FLOAT that a VM function reads, so it takes reals as they
are. With `--real64` a Pascal real on the stack carries the 64 bits of a double, while a VM function reads a 32-bit FLOAT.
To serve both widths, register a function that takes reals with a signature, one character per argument in the order of
the declaration (`r` for a real, `i` or `a` for anything that is passed unchanged):

```c
PAS_EXT_VMFFI_SIG("vmreal", "fmul", vm_fmul, 0, 0, "rr")
```

With 64-bit reals the runtime converts the `r` arguments to FLOAT values before the call; with 32-bit reals there is
nothing to convert. A FLOAT result becomes a real. The length of the signature must equal the number of arguments of the
routine; the runtime checks it when it binds the call. A value read back from such a function has the precision of a float.

Output of such a function that goes to `stdout` is ordered with the output of the program, because both use the same
stream.

## Generated include files

An entry built with `PAS_EXT_DECL(module, symbol, fn, "function twice(x: integer): integer")` carries its Pascal
heading. The runner writes the include file of a module from those headings, so the C file is the only place that
describes the routine:

```
runtime/runvm --emit-inc strs > include/strs.inc
```

The file starts with `{$x+}` and has one declaration for each entry of the module that has a heading; the symbol is
written only when it differs from the name of the routine. `tests/unit.py` checks that the installed `strs.inc` and
`vmreal.inc` are what the runner generates.

## Modules that the runner provides

| Module | Include file | Routines |
|--------|--------------|----------|
| `demo` | `include/demo.inc` | examples and error cases for the tests |
| `ffi_print` | `include/demo.inc` | the VM function `ffi_print` |
| `vmreal` | `include/vmreal.inc` | `fmul`, a raw VM function with real arguments |
| `strs` | `include/strs.inc` | `trimlen`, `pos`, `compare`, `assign`, `lower`, `upper`, `fill` |
| `hal_gpio`, `hal_uart`, ... `hal_sys` | `hal_mcu_ffi/include/hal_<group>.inc` | the hardware abstraction layer, one module for each group; only in the runner of `hal_mcu_ffi` (see `docs/hal_ffi.md`) |

`strs` works on unpacked `array of char` buffers passed as `s[1]` with their length (at most 4096 characters), with
1-based positions: `pos(pat[1], 5, s[1], 16)` is the position of `pat` in `s`, or 0.

## Libraries of the VM (`lib_entry`)

The libraries of the VM keep their objects (strings, for example) in the VM heap, and the heap releases an object with
the frame that created it. The frames of a Pascal program are the frames of its routines, so a Pascal variable cannot
hold such an object. A library is therefore not called directly: it is offered as a native module that does the same
work on the memory of the program, as `strs` does for `libstring`. A library whose objects must live as long as the
program is wrapped the same way, keeping the object in the module and giving the program an integer handle.
