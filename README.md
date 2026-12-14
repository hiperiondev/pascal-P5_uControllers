<div align="center">

# pascal-P5_stack_vm

**An ISO 7185 Pascal compiler for microcontrollers, targeting an unmodified stack virtual machine.**

**English** · [Español](README.es.md)

![Language: ISO 7185 Pascal](https://img.shields.io/badge/language-ISO%207185%20Pascal-blue)
![Compiler: Python 3](https://img.shields.io/badge/compiler-Python%203-3776AB)
![Runtime: C](https://img.shields.io/badge/runtime-C-555555)
![Tests: 428/428](https://img.shields.io/badge/standard%20tests-428%2F428-brightgreen)
![Arithmetic: 32 bit by default](https://img.shields.io/badge/arithmetic-32--bit%20(64--bit%20optional)-orange)

</div>

---

## Table of contents

1. [What is this?](#1-what-is-this)
2. [Features](#2-features)
3. [How it works](#3-how-it-works)
4. [Requirements](#4-requirements)
5. [Quick start](#5-quick-start)
6. [Using the compiler](#6-using-the-compiler)
7. [The Pascal dialect](#7-the-pascal-dialect)
8. [Sizing the target: stack, memory, flash](#8-sizing-the-target-stack-memory-flash)
9. [32-bit and 64-bit arithmetic](#9-32-bit-and-64-bit-arithmetic)
10. [Service groups: pay only for what you use](#10-service-groups-pay-only-for-what-you-use)
11. [The optimizer](#11-the-optimizer)
12. [Diagnostics and run-time errors](#12-diagnostics-and-run-time-errors)
13. [Calling C from Pascal: `external` routines](#13-calling-c-from-pascal-external-routines)
14. [Hardware access: the HAL](#14-hardware-access-the-hal)
15. [Interactive demo: *Guess the number*](#15-interactive-demo-guess-the-number)
16. [Testing](#16-testing)
17. [Repository layout](#17-repository-layout)
18. [Documentation](#18-documentation)
19. [Known limitations](#19-known-limitations)
20. [Contributing and code style](#20-contributing-and-code-style)
21. [License and author](#21-license-and-author)

---

## 1. What is this?

`p5c` compiles **ISO 7185 Pascal** (the dialect of the Pascal-P5 1.4.x reference implementation) to bytecode for
[`stack_vm`](stack_vm/), a small, predictable, stack-based virtual machine designed for scripting languages on
microcontrollers. **The VM is never modified**: everything that Pascal needs and the VM cannot express natively is
provided by a Pascal runtime (`ffi_pascal/`) that plugs into the VM through its foreign-function interface (FFI).

The result of a compilation is a compact **program image** (`.bin`) that you store in the read-only memory of a
microcontroller and execute with a small **runner** (the VM + the Pascal runtime, and optionally the hardware
abstraction layer). For development, the very same image runs unchanged on Linux.

The project is built around one idea: **a Pascal toolchain for chips with very little RAM and flash**. For that reason:

- the compiler tells you, at the end of every compilation, the **exact minimum stack, call depth, memory and flash**
  that the program needs;
- every piece of runtime that a program does not use can be **left out of the runner**;
- arithmetic is **32-bit by default**, like the VM; 64-bit arithmetic is an opt-in;
- the compiler is validated against the **ISO 7185 standard test suite**: 428 of 428 tests pass.

---

## 2. Features

**Compiler (`p5c/`, Python 3, no third-party dependencies)**

- Full **ISO 7185** Pascal as implemented by Pascal-P5 1.4.x, including records with variants, sets, files, pointers,
  procedural and functional parameters, `goto` (also out of a routine) and `with`.
- **Same errors as the reference compiler**: identical error numbers on identical lines, with the file, line, column,
  the source line, a caret and a hint on how to fix it.
- A clean pipeline with **one file per phase**: include files → lexer → parser → stack IR → optimizer → packer → code
  generator → image.
- **Three optimization levels** (`-O0`, `-O1`, `-O2`), all of them keeping every run-time check of the program.
- **Four output files** per compilation: `.bin` (image), `.map` (line map for run-time errors), `.asm` (the code as
  readable VM mnemonics, assemblable with the assembler of `stack_vm/`) and `.report.json` (resources, groups, image size).
- **Resource report**: minimum `VM_THREAD_STACK_SIZE`, `VM_THREAD_MAX_CALL_DEPTH`, `PAS_MEM_CELLS` and `PAS_MAX_FILES`,
  plus the size of the image. Recursive programs get a formula in the recursion depth `D`.
- **Include files**: `{$include 'file'}`, with a search path and located errors inside the included files.
- **Extensions beyond ISO 7185** (all optional, none breaks a standard program):
  - `case` with a default clause (`otherwise` or `default`).
  - `external` routines: call host functions written in C as ordinary Pascal procedures and functions.
  - The predeclared type `uint32` (0 to 4294967295), the type of every unsigned 32-bit value of the HAL, and the fixed-width
    integer types of `<stdint.h>`: `int8_t`, `int16_t`, `int32_t`, `int64_t`, `uint8_t`, `uint16_t`, `uint32_t`, `uint64_t`
    (the 64-bit ones only with `--real64`).
  - Constant expressions in `const` declarations, subranges (`0..n - 1`), `case` labels and variant tags.
  - Bit operations on 32-bit words through the HAL (`hal_bit_and`, `hal_bit_shl`, `hal_bit_rol`, `hal_bit_count`, …).

**Runtime (`ffi_pascal/`, `runtime/`, C)**

- Pascal data lives in a checked memory of cells: **every read of an undefined variable is a run-time error**, as the
  standard requires.
- **Service groups** (`math`, `real`, `arith`, `ordinal`, `heap`, `pack`, `file`, `text`, `realio`): a runner can be built
  with only the groups its programs need.
- A runner can be sized to the byte for a small target (`STACK_SIZE`, `CALL_DEPTH`, `MEM_CELLS`, `MAX_FILES`).
- Optional `--real64` build with IEEE double reals.

**Hardware abstraction layer (`hal_mcu/`, `hal_mcu_ffi/`)**

- A single C header, `hal_mcu.h`, is the contract between an application and a chip: GPIO, UART, SPI, I2C, ADC, DAC,
  PWM, timers, counters, interrupts, watchdog, NVM, flash, RTC, CAN, RNG, I2S, USB CDC, DMA, 1-Wire, Wi-Fi, sockets,
  BLE, Bluetooth SPP and system services.
- **263 Pascal routines** (189 primitive HAL functions plus helpers) in **25 modules**, usable from Pascal.
- A complete **`dummy` port for Linux** (real OS services where they exist, simulated hardware otherwise) so you can
  develop without a board, and an **`example` port** that shows how to write one for a real chip.

---

## 3. How it works

<p align="center"><img src="images/architecture_en.png" alt="Compiler pipeline and runner architecture" width="900"></p>

Key design decisions:

- **The VM only executes control flow.** All Pascal data (variables, frames, arrays, records, sets, files, reals) lives
  in the runtime memory managed by `ffi_pascal/`. Every Pascal operation that the VM cannot express is a *service* called
  through `CALL_FOREIGN`.
- **Batching.** A VM step costs much more than a service call, so the packer groups the services of each basic block
  into a single `FFI_BATCH` call. This removes about 90% of the VM steps of the benchmarks.
- **Pascal calls are services** (`CALLS`, `RETS`, `RETSV`), because the VM's own `CALL`/`RETURN` are slower than a jump.
- **Compiler and runner share one contract**: `ffi_pascal/ffi_abi.h`. The compiler reads the service numbers, groups and
  stack effects from that header, so both sides always agree.

The compiler phases, file by file:

| Phase | Files | Result |
|-------|-------|--------|
| Include files | `p5c/include.py` | Source with `{$include}` expanded + line map |
| Lexer | `p5c/lexer.py` | Tokens with line, column, spelling |
| Parser | `parser_base.py`, `parse_decl.py`, `parse_expr.py`, `parse_std.py`, `parse_stmt.py`, `parse_block.py` | Typed AST, symbol tables |
| IR generation | `irgen_base.py`, `irgen_expr.py`, `irgen_stmt.py`, `irgen.py` | Stack IR |
| Optimizer | `optimizer.py`, `opt_common.py`, `opt_peephole.py`, `opt_flow.py` | Optimized IR |
| Packer | `pack.py` | Services grouped into `FFI_BATCH` calls |
| Code generation | `codegen.py`, `vmisa.py` | `.bin` image and `.map` |
| Assembly output | `asmgen.py` | `.asm` |
| IR verifier | `irverify.py` | Checks labels, stack depth and value kinds (`--verify-ir`) |
| Stack analysis | `stackdepth.py` | Minimum stack, call depth and memory |
| Driver | `driver.py`, `__main__.py` | Command line, exit codes, output files |

---

## 4. Requirements

| Tool | Needed for |
|------|-----------|
| Python 3.8 or later | the compiler `p5c` and the test scripts |
| `gcc` (or another C compiler with GNU C23 extensions, `-std=gnu2x`) and `make` | building the runner |
| A POSIX host (Linux) | running programs on your computer and the dummy HAL port |

`p5c` has no dependencies beyond the Python standard library. No installation is needed: run it from the root of the
project.

---

## 5. Quick start

Everything is run **from the root of the project**.

```sh
# 1. Build the runner (VM + Pascal runtime) -> build/runtime/runvm
make -C runtime

# 2. Write a program
cat > hello.pas <<'EOF'
program hello(output);

function fact(n: integer): integer;
begin
  if n <= 1 then fact := 1 else fact := n * fact(n - 1)
end;

begin
  writeln('Hello, 10! = ', fact(10):1)
end.
EOF

# 3. Compile it -> build/hello.bin, .map, .asm, .report.json
python3 -m p5c hello.pas -o build/hello

# 4. Run it
build/runtime/runvm build/hello.bin build/hello.map
```

The compiler prints what the program needs from the target:

```
VM resources: VM_THREAD_STACK_SIZE >= 5 + 1 * D (value stack slots), VM_THREAD_MAX_CALL_DEPTH >= 6 + 1 * D (call frames), PAS_MEM_CELLS >= 11 + 3 * D (memory cells)
  D is the number of nested recursive calls at run time (N nested activations make D = N - 1);
  recursive routines: fact
  PAS_MEM_CELLS counts the frames; the heap (blocks of `new`, buffers of files) needs more cells on top
Service groups of the runtime that the program needs: file, text
Program image: 194 bytes (header 36, code 62, batches 66, tables 16, strings 14)
```

and the runner prints the output of the program:

```
Hello, 10! = 3628800
```

Run the whole standard test suite (about 10 seconds):

```sh
python3 tests/standard.py
```

> **Where do the files go?** Everything a `Makefile` builds goes to the `build/` directory in the root of the project,
> in a subdirectory named after the directory that was built (`build/runtime/`, `build/hal_mcu_ffi/`, …). Source
> directories stay clean. `make BUILD_ROOT=<dir>` (or the environment variable of the same name, which the test scripts
> also read) uses another directory; `rm -rf build` removes every build result.

---

## 6. Using the compiler

```
python3 -m p5c FILE [-o BASE] [-O 0|1|2] [-I DIR] [--emit-ir] [--emit-lst] [--verify-ir] [--real64] [-q] [--debug]
```

| Option | Meaning |
|--------|---------|
| `-o BASE` | Output base name, without extension (`BASE.bin`, `BASE.map`, `BASE.asm`, `BASE.report.json`) |
| `-O 0\|1\|2` | Optimization level; **2 by default** (see [The optimizer](#11-the-optimizer)) |
| `-I DIR` | Directory searched for `{$include 'file'}`; repeatable |
| `--emit-ir` | Also write the optimized IR to `BASE.ir` |
| `--emit-lst` | Also write a listing of the IR to `BASE.lst` |
| `--verify-ir` | Run the IR verifier after generation and after optimization |
| `--real64` | 64-bit reals; the program must then run on `runvm64` (see [32-bit and 64-bit](#9-32-bit-and-64-bit-arithmetic)) |
| `-q` | Do not print the resources the program needs |
| `--debug` | Let internal compiler errors raise a Python traceback |

**Exit status:** `0` success · `1` the program has errors · `2` the source cannot be read · `3` internal error.

### Files produced

| File | Content |
|------|---------|
| `BASE.bin` | The **program image**: a 36-byte header, code, packed batches, constant tables and strings. This is what you flash. |
| `BASE.map` | Maps code addresses to source lines. Optional at run time; used to locate run-time errors. |
| `BASE.asm` | The code of the image as VM mnemonics, in the syntax of the assembler of `stack_vm/`; assembling it gives the code of the image byte for byte. Each routine has a header and the Pascal source line is quoted as a comment. |
| `BASE.report.json` | Machine-readable report: `vm_resources`, `groups`, `image`, optimizer counters. |

### Running a program

```sh
build/runtime/runvm program.bin [program.map]     # reads stdin, writes stdout
build/runtime/runvm --stats program.bin           # also prints VM steps and memory cells used (stderr)
```

A runner refuses an image that was compiled for another arithmetic width, or that needs a service group the runner was
built without.

---

## 7. The Pascal dialect

The language is **ISO 7185**, the same as the Pascal-P5 reference compiler.

### Program structure

The order of declarations is fixed by the standard: `label`, `const`, `type`, `var`, then routines.

```pascal
program name(input, output);
label ...;
const ...;
type  ...;
var   ...;
{ procedures and functions }
begin
  ...
end.
```

### Extensions beyond ISO 7185

**`case` with a default clause.** As the `default` of a C `switch`; it runs when no label matches.

```pascal
case n of
  1: writeln('one');
  2: writeln('two');
  otherwise writeln('something else')    { or: default ... }
end
```

`otherwise` and `default` are *contextual* words, not reserved words, so existing programs that use them as identifiers
still compile. Without a default clause, a selector that matches no label is the run-time error P5-3, as in the standard.

**`external` routines** call C functions of the host; see [section 13](#13-calling-c-from-pascal-external-routines).

**Constant expressions.** A constant of a `const` declaration, a bound of a subrange, a `case` label and the tag
constant of a variant may be an expression of constants: `+ - * / div mod`, `and`, `or`, `not`, the relational
operators, parentheses and the functions `abs`, `sqr`, `odd`, `ord`, `chr`, `succ`, `pred`, `trunc` and `round`. A value
that cannot be computed (a division by zero, an operand that is not constant) is error 401.

```pascal
const n = 8;
      last = n * 2 - 1;
type  index = 0..n - 1;
      wide  = -n..n;
var   a: array [index] of integer;
```

A subrange whose lower bound starts with `(` is read as an enumeration; write `0 + (a - b)..n` instead of `(a - b)..n`.

**The type `uint32`.** A predeclared scalar type with the values 0 to 4294967295. It occupies one cell and holds the bit
pattern of a 32-bit word, so it is the type of the unsigned values of the HAL (`hal_millis`, the bit operations,
`hal_crc32_update`, the counters of the interrupts, ...). An integer literal up to 4294967295 has the type `uint32` when
it is larger than `maxint`.

- `+ - * div mod`, `sqr`, `abs`, `succ`, `pred`, the comparisons, `read` and `write` (with a field width) work on `uint32`
  with unsigned semantics; an overflow, a result below 0 and a division by zero are run-time errors, as with `integer`.
- An `integer` converts to `uint32` and the other way round wherever a value is assigned, passed by value, compared,
  used as an operand, an index, a `for` bound or a `case` label. The conversion is checked: a negative `integer`
  or a `uint32` above `maxint` is the run-time error "Value out of range" (a constant is checked when it is compiled,
  error 203). A `uint32` mixed with a `real` is converted to `real`.
- A `var` parameter needs the exact type: an `integer` variable cannot be passed to a `var x: uint32`.
- There is no unary minus for `uint32`, and it cannot be the index type of an array or the base type of a set.
  A subrange of `uint32` ends at `maxint` or less, except `0..4294967295`, which is `uint32` itself.
- The control variable and the bounds of a `for` loop over a `uint32` must stay between 0 and `maxint`.

**The fixed-width integer types.** The names of `<stdint.h>` are predeclared identifiers:

| Type | Range | What it is |
|------|-------|------------|
| `int8_t`, `int16_t` | -128..127, -32768..32767 | subranges of `integer` |
| `uint8_t`, `uint16_t` | 0..255, 0..65535 | subranges of `integer` |
| `int32_t` | `-maxint..maxint` | another name of `integer` (`-2147483648` is not a Pascal integer; see below) |
| `uint32_t` | 0..4294967295 | another name of `uint32` (both names stay valid) |
| `int64_t` | -9223372036854775808..9223372036854775807 | a scalar type, only with `--real64` |
| `uint64_t` | 0..18446744073709551615 | a scalar type, only with `--real64` |

- The 64-bit types are optional like the 64-bit reals: in the 32-bit mode (the default) their names are undeclared
  (error P5-104, with a hint to use `--real64` and `runvm64`), no service for them is linked into the runner, and an
  integer literal above 4294967295 is error 203. With `--real64` an integer literal up to 18446744073709551615 is
  accepted; its type is the first of `integer`, `uint32`, `int64_t`, `uint64_t` that holds it.
- Arithmetic follows the usual arithmetic conversions of C, with the checks of Pascal instead of wrap-around. Operands of
  two integer types are converted to a common type: the wider one wins; with the same width the unsigned one wins
  (`integer + uint32` is `uint32`, `int64_t + uint32` is `int64_t`, `int64_t + uint64_t` is `uint64_t`). Narrow types
  compute as `integer`. Every conversion is checked: a value that the target type cannot hold is the run-time error
  "Value out of range", a constant is checked when it is compiled (error 203), and `+ - * div mod` that overflow are
  "Arithmetic overflow". An assignment to an `int8_t`, `int16_t`, `uint8_t` or `uint16_t` variable is range checked
  like the assignment to any subrange.
- `div` truncates toward zero and `mod` is never negative (the divisor must be positive), as in ISO 7185. `abs`, `sqr`,
  `succ`, `pred`, `odd`, the comparisons, `read` and `write` (with a field width) work on every type; `trunc` and `round`
  return an `integer`, and a 64-bit integer mixed with a `real` is converted to `real`.
- Unary minus is an error for the unsigned types. `-3000000000` and `-9223372036854775808` are constants of the signed
  type that holds them (the latter only with `--real64`).
- `int64_t` and `uint64_t` cannot be the base of a subrange (error 399), the index type of an array (error 149), the base
  type of a set (error 169), the control variable of a `for` loop (error 143), the selector of a `case` (error 144) or a
  parameter or result of an `external` routine (error 399). They can be fields, array elements, file components,
  value and `var` parameters and function results. A `var` parameter needs the exact type.
- `int32_t` is `integer`, so its range is `-maxint..maxint`: the value -2147483648 of C's `int32_t` does not exist in
  Pascal, and `int32_t` arithmetic that reaches it is an overflow.

**Bit operations.** ISO 7185 has no `and`/`or`/`shl` on integers, so the HAL module `hal_sys` provides
`hal_bit_and`, `hal_bit_or`, `hal_bit_xor`, `hal_bit_not`, `hal_bit_shl`, `hal_bit_shr`, `hal_bit_sar`, `hal_bit_rol`,
`hal_bit_ror`, `hal_bit_test`, `hal_bit_set`, `hal_bit_clear`, `hal_bit_toggle`, `hal_bit_extract`, `hal_bit_insert`
and `hal_bit_count` on 32-bit words of type `uint32`.

### Compiler options

Written as `{$u}`, `{$i}`, `{$v-}` in a comment before `program`. A letter alone switches the option on; a sign selects it explicitly.

| Option | Effect |
|--------|--------|
| `u` | The variants of a record occupy separate cells (detects reads of an unwritten variant) |
| `i` | Track blocks referenced by `var` parameters (disposing of them, or changing a tag while referenced, is an error) |
| `v` | Check the active variant on every field access (**on by default**; `{$v-}` removes the check) |
| `x` | Accept the `external 'module' ['symbol']` directive |

### Things that behave differently from what you may expect

| Attempt | What happens |
|---------|--------------|
| A `var` section after a routine | Syntax error P5-6; the order is `label`, `const`, `type`, `var`, routines |
| A variable of procedure type | Does not exist; pass the routine as a parameter |
| `f(x)` as a statement, for a function | Compile error; assign the result |
| `(n > 0) and (x[n] = 0)` with `n = 0` | Run-time range error; **there is no short-circuit evaluation** |
| `write(x:0)` or `x:-5` | "Width cannot be < 1" (P5-15) at run time |
| `'abc'` assigned to `packed array [1..5] of char` | Type error P5-129; the literal must be exactly 5 characters |
| `maxint + 1` | "Arithmetic overflow" at run time |
| Reading a `for` variable after the loop | "Undefined location access" |
| `integer` and `uint32` in one expression | The `integer` operand is converted; a negative value is the run-time error "Value out of range" |
| `int64_t` or `uint64_t` without `--real64` | Error P5-104, with a hint to use `--real64` |
| A value outside `int8_t`, `int16_t`, `uint8_t` or `uint16_t` assigned to one | "Value out of range" at run time, as for any subrange |
| An `integer` variable as `var` argument of a `uint32` parameter | Error P5-199; a `var` argument needs the exact type |

---

## 8. Sizing the target: stack, memory, flash

On a microcontroller the decisive question is *how much RAM and flash does my program need?* `p5c` answers it at the end
of every compilation (`-q` silences it; the same figures are in `BASE.report.json` under `vm_resources`).

| Figure | What it is | How to apply it |
|--------|------------|-----------------|
| `VM_THREAD_STACK_SIZE >= n` | Slots of the VM value stack | `make -C runtime STACK_SIZE=<n>` |
| `VM_THREAD_MAX_CALL_DEPTH >= n` | Call frames | `make -C runtime CALL_DEPTH=<n>` |
| `PAS_MEM_CELLS >= n` | Cells of Pascal memory occupied by the frames | `make -C runtime MEM_CELLS=<n>` (or `MEM_LOG2=<n>` for a power of two) |
| `PAS_MAX_FILES >= n` | Entries of the table of file objects (3 + one per file variable of the main program and of the active routines; the file components of live dynamic variables need their own entries, which the figure does not count) | `make -C runtime MAX_FILES=<n>` |
| `Program image: N bytes` | The **flash** the program takes | — |

<p align="center"><img src="images/memory_cell_en.png" alt="A memory cell: 4-byte value plus 1 defined byte (5 bytes), or 8 plus 1 (9 bytes) with --real64" width="640"></p>

How the figures are computed:

- `stackdepth.py` scans every routine along every path for its deepest stack, condenses the call graph into strongly
  connected components and adds the callee needs to the depth at each call. For a **non-recursive program the figure is
  the exact peak**: `tests/stackcheck.py` builds a runner with exactly these sizes and checks that one unit less
  overflows.
- A **recursive** program has no static depth, so the report is `fixed + per_level * D`, where `D` is the number of
  nested recursive calls at run time.
- A call through a procedural parameter is treated as possibly recursive.
- The **heap** (blocks of `new`, buffers of files) is *not* in `PAS_MEM_CELLS`; each block takes `size + 1` cells on top.
  `runvm --stats` shows how many cells a run used.
- A memory **cell takes 5 bytes** (a 32-bit value plus one "defined" byte) — 9 bytes with `--real64`.
- Temporaries of a statement (limits of a `for` loop, the selector of a `case`, …) are released when the statement ends,
  so a frame only holds those of its deepest nest of statements.

The defaults of the runner (400 000 stack slots, 100 000 frames, 64 M cells, 4096 files) are far above what a
microcontroller has. A runner for a small target:

```sh
make -C runtime STACK_SIZE=64 CALL_DEPTH=32 MEM_CELLS=4096 MAX_FILES=4
```

> `MAX_FILES` matters: the file table is static memory of about 128 bytes per entry — 512 KiB at the default of 4096.

---

## 9. 32-bit and 64-bit arithmetic

By default **all arithmetic is 32-bit**, like the VM: integers are 32-bit, reals are IEEE single-precision floats and a
memory cell has 32 bits. The 64-bit arithmetic of Pascal-P5 (IEEE double reals, 64-bit cells) is optional:

```sh
make -C runtime runvm64                                      # build/runtime/runvm64
python3 -m p5c program.pas -o build/program --real64
build/runtime/runvm64 build/program.bin build/program.map
```

- The image header records the width; `runvm` and `runvm64` **refuse an image of the other width**.
- With 32-bit reals the largest real constant is `3.4028235e38` (a larger one is error 203) and a real has about seven
  significant digits. `write` of a 32-bit real without a fixed format writes the shortest decimal text that reads back
  as the same value, followed by zeros (`0.1` is `1.0000000000000e-01`); the fixed format `x:w:f` writes the exact value
  of the float.
- A real operation (`+ - * /`, `sqr`, `exp`) whose result is not finite stops the program with "Real argument to large".
  `trunc` and `round` return `-maxint..maxint`: a real that rounds to -2147483648 is out of range, as for the integer
  operations.
- Typed files store a tag byte plus 4 bytes per cell (8 with `--real64`), so a typed file of one width cannot be read by
  a program of the other.
- Integer arithmetic is 32-bit in both modes, with overflow detected. The same holds for `uint32`, whose value is the
  32-bit pattern of a cell read as unsigned. The 64-bit integer types `int64_t` and `uint64_t` exist only with `--real64`:
  a value travels as a 64-bit slot like a 64-bit real, and the cells and typed files are 8 bytes wide in that mode anyway.

---

## 10. Service groups: pay only for what you use

The predefined routines of ISO 7185 that are not part of the core of the language are runtime services grouped by
functionality. A program needs a group **only if its code calls one of its services**; `p5c` writes the set in the image
header and `runvm` binds only those groups.

<p align="center"><img src="images/service_groups_en.png" alt="Service groups: math, real, arith, ordinal, heap, pack; realio uses text, text uses file; the core is always present" width="760"></p>

| Group | Routines and operations |
|-------|--------------------------|
| `math` | `sqrt`, `sin`, `cos`, `exp`, `ln`, `arctan` |
| `real` | the type `real`: `trunc`, `round`, `/`, real constants, `+ - *` and comparisons of reals, `abs` and `sqr` of a real, a `uint32` or a 64-bit integer converted to real |
| `arith` | `abs` and `sqr` of an integer, `odd`, arithmetic and comparison of `uint32`, the 64-bit integer types |
| `ordinal` | `chr`, `succ`, `pred` (with range checks) |
| `heap` | `new`, `dispose` (disposed blocks are merged and reused, with variant-tag checks) |
| `pack` | `pack`, `unpack` |
| `file` | `reset`, `rewrite`, `get`, `put`, `eof`, the buffer variable `f^`, typed files, standard files |
| `text` | `read`, `readln`, `write`, `writeln` (integers, `uint32`, 64-bit integers, characters, booleans, strings), `page`, `eoln` |
| `realio` | the real format of `write` (`x:w:f`) and `read` of a real |

`text` uses `file`, and `realio` uses `text`. The **core** (variables, frames, range checks, integer `+ - * div mod`, sets,
calls, `external` routines) is in every program.

Build a runner without the groups your programs never use, so their code and data are not in the executable:

```sh
make -C runtime PAS_GROUPS="math real realio file text"   # no heap, no pack/unpack, no integer functions
make -C runtime PAS_GROUPS="file text"                    # only reading and writing text
make -C runtime PAS_GROUPS=""                             # programs that do no input or output at all
```

A runner refuses a program that needs a group it was built without, and tells you which one (exit status 2):

```
runvm: prog.bin needs the service groups heap pack, which this runner was built without (rebuild it with `make -C runtime PAS_GROUPS="..."`)
```

---

## 11. The optimizer

| Level | What it does |
|-------|--------------|
| `-O0` | No optimization |
| `-O1` | Local rewrites (peephole) and control-flow cleanup; services of each basic block packed into `FFI_BATCH` calls |
| `-O2` (default) | Adds condition inversion, copies of return sequences and removal of routines that nothing reaches |

Main rewrites: fusion of services (`SLINK`+`FNEW` → `FNEWS`, …), constant folding, decided conditions (`while true`,
`if 1 < 2`), constant operands in the service (`ADDK`, `MULK`, …), strength reduction (`x * x` → `SQRI`), redundant
range-check removal, array and `for`-loop fast paths, jump threading, unreachable-code removal, loop rotation,
unused-string removal (a message guarded by a constant `false` takes no flash).

**The optimizer never removes a run-time check that could fire.** A check disappears only when its operand is a constant
(or a value of a known range) that passes it, and an operation is folded only when its result is inside the Pascal
range, so overflow and division by zero are still reported at the line of the operation. The whole standard suite
passes at all three levels.

`docs/compiler.md` also lists the optimizations that were examined **and rejected** (inlining, tail calls, common
subexpressions, …) with the reason for each.

Benchmark programs in `tests/bench/` (VM steps at the default level; deterministic):

| Program | VM steps | Program | VM steps |
|---------|---------:|---------|---------:|
| `sieve` | 1 535 017 | `qsort` | 93 258 |
| `collatz` | 654 215 | `recur` | 90 404 |
| `bubble` | 451 919 | `queens` | 41 677 |
| `matmul` | 30 785 | `text` | 25 764 |
| `mandel` | 21 328 | `lists` | 8 005 |

Run them with `python3 tests/bench.py [--opt N] [--real64]`.

---

## 12. Diagnostics and run-time errors

**Compile-time errors** have the form

```
file:line:col: phase error [P5-N]: message
<the source line>
    ^
hint: how to fix it
```

`N` is the error number of the Pascal-P5 reference compiler. Errors inside include files are reported with the name of
the include file and the line inside it. A misspelled identifier is searched again with the fuzzy spelling match of the
reference compiler; a misspelled reserved word is replaced by the word it resembles. An unterminated comment is
reported where it was opened.

**Run-time errors** are printed in two places:

```
*** Runtime error [N]: message                      (on stdout, the reference format)
file:line: runtime error [P5-N]: message            (on stderr, followed by the source line)
```

The line comes from the `.map` file. Run-time error lines follow the reference interpreter (for example, an arithmetic
check is attributed to the symbol that ends the statement).

---

## 13. Calling C from Pascal: `external` routines

A Pascal program can call host functions written in C **without touching the VM**. Each call is one runtime service
(`XCALL`). `external` is not ISO 7185, so it needs `{$x+}` (the include files of the project start with it).

```pascal
program demo(output);
var r: real;
{$include 'demo.inc'}     { function hyp(a, b: real): real; external 'demo'; }
begin
  r := hyp(3.0, 4.0);
  writeln(r: 5: 1)
end.
```

Declaration:

```pascal
function  name(parameters): type; external 'module' ['symbol'];
procedure name(parameters);       external 'module' ['symbol'];
```

| Parameter | Passed as | The C function reads it with |
|-----------|-----------|------------------------------|
| `integer`, subrange, `char`, `boolean`, enumeration | an integer on the stack | `pas_pop_int()` |
| `uint32`, `uint32_t` | the bit pattern of the word on the stack | `(uint32_t)pas_pop_int()` |
| `int8_t`, `int16_t`, `int32_t`, `uint8_t`, `uint16_t` | an integer on the stack | `pas_pop_int()` |
| `real` | a real (`pas_real_t`) | `pas_pop_real()` |
| any `var` parameter | the address of the variable | `pas_pop_int()`, then `pas_ext_get_*()` / `pas_ext_put_*()` |
| pointer | the address | `pas_pop_int()` |

Arrays, records and sets cannot be passed by value (error 399); pass them with `var`.

A host module in C:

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

The runner **binds every external routine before the program runs**: a routine that no module registered stops the
program at start-up with a clear message. After every call it checks that the host function left the VM stack as the
declaration says. Existing VM foreign functions can be reused (`PAS_EXT_VMFFI`), and include files can be generated from
the C code (`runtime/runvm --emit-inc strs > include/strs.inc`).

Modules that come with the runner: `demo`, `ffi_print`, `vmreal`, `strs` (`trimlen`, `pos`, `compare`, `assign`,
`lower`, `upper`, `fill`) and, in the HAL runner, the `hal_*` modules. See [`docs/external.md`](docs/external.md).

---

## 14. Hardware access: the HAL

`hal_mcu/hal_mcu.h` is the **hardware abstraction layer contract**. A *port* implements it for one platform. The adapter
`hal_mcu_ffi/` exposes it to Pascal as `external` routines: **25 modules**, one per hardware group, each with an include
file.

<p align="center"><img src="images/hal_layers_en.png" alt="Layers: Pascal program, image, runner, HAL contract, ports, hardware" width="620"></p>

| Module | Group | Module | Group | Module | Group |
|--------|-------|--------|-------|--------|-------|
| `hal_gpio` | GPIO | `hal_rtc` | RTC | `hal_net` | sockets |
| `hal_uart` | UART | `hal_can` | CAN | `hal_ble` | BLE |
| `hal_spi` | SPI | `hal_rng` | RNG | `hal_bt` | Bluetooth SPP |
| `hal_i2c` | I2C | `hal_i2s` | I2S | `hal_sys` | system, CRC, bit operations |
| `hal_adc` | ADC | `hal_usb_cdc` | USB CDC | `hal_wdt` | watchdog |
| `hal_dac` | DAC | `hal_dma` | DMA | `hal_nvm` | non-volatile storage |
| `hal_pwm` | PWM | `hal_onewire` | 1-Wire | `hal_flash` | flash |
| `hal_timer` | timers, delays | `hal_counter` | pulse counters | `hal_irq` | interrupts |
| `hal_wifi` | Wi-Fi | | | | |

### A Pascal program that blinks an LED

```pascal
program blink(output);
const
{$include 'hal_const.inc'}        { constants of the HAL and of the port }
  led = 2;
var
  i, st: integer;
{$include 'hal_gpio.inc'}         { declarations of the module hal_gpio }
{$include 'hal_timer.inc'}
begin
  if hal_gpio_config(led, hal_gpio_output, hal_gpio_pull_none, hal_gpio_speed_default,
                     hal_gpio_drive_default, false) <> hal_ok then
    writeln('no led');
  for i := 1 to 10 do
  begin
    st := hal_gpio_toggle(led);
    hal_delay_ms(500)
  end
end.
```

```sh
make -C hal_mcu_ffi                                          # build/hal_mcu_ffi/runvm_hal (dummy port, Linux)
python3 -m p5c blink.pas -I hal_mcu_ffi/include -o build/blink
HAL_DUMMY_TRACE=gpio build/hal_mcu_ffi/runvm_hal --plain build/blink.bin build/blink.map
```

```
[   0.000 hal_dummy:gpio] pin 2 configured: mode 1 pull 0 level 0
[   0.000 hal_dummy:gpio] pin 2 <- 1
[   0.500 hal_dummy:gpio] pin 2 <- 0
...
```

### How C types become Pascal types

| In C | In Pascal |
|------|-----------|
| `hal_status_t` result | an `integer` function result: 0 is `hal_ok`, negative values are `hal_err_*` |
| value returned through a pointer | a `var` parameter after the arguments |
| `bool` | `boolean` |
| `uint32_t` | `uint32` (0 to 4294967295) |
| `uint8_t`, `uint16_t`, enumerations | `integer` |
| `uint64_t` (`hal_time_us`) | two `uint32` words, high word first |
| buffer + length | `var data: char; n: integer` (first element of an unpacked `array of char` and the count) |
| configuration structure | its fields as separate arguments |
| objects the HAL keeps in a structure (SPI device, ADC, PWM, timer, …) | a **handle**: an integer from 1 (0 is never valid) |
| `hal_ipv4_t` | an integer: `a·2²⁴ + b·2¹⁶ + c·2⁸ + d` |

Names are those of the C functions, in lower case (`HAL_GPIO_OUTPUT` is `hal_gpio_output`). One call moves at most 1024
bytes.

### Callbacks become polling

Pascal cannot be called from C, so every HAL function that takes a callback is wrapped: the adapter registers its own
callback and the program **polls** what it collected (a count is read and cleared in one call). Examples:
`hal_gpio_attach_irq(pin, edge)` then `hal_gpio_irq_count(pin)`; `hal_timer_start(...)` then `hal_timer_fired(h)`;
`hal_uart_enable_events(port)` then `hal_uart_events(port)`; Wi-Fi and BLE events through
`hal_wifi_event_next` / `hal_ble_event_next`. The full table is in [`docs/hal_ffi.md`](docs/hal_ffi.md).

### Ports

| Port | Platform | Use |
|------|----------|-----|
| `dummy` | Linux | Run and test programs on a computer. UART = stdio / pty / loop / device file; NVM and flash = files; RNG = `getrandom`; sockets = BSD sockets; GPIO, ADC, PWM, SPI, I2C, CAN, BLE, … are simulated, and can be driven from a test through `hal_dummy.h`. |
| `example` | EX32, a fictional chip | The model to copy when writing a port for a real chip; it builds on a computer only to prove it compiles, links and covers the whole API. |

Rules every port follows: one header selects the port (`hal_port_config.h`); **everything is declared** and a function the
chip cannot do returns `HAL_ERR_NOT_SUPPORTED`; hardware groups are **independent** (a port can be built with only the
groups the application uses); a function **never fails silently**. See [`docs/hal_ports.md`](docs/hal_ports.md).

Useful environment variables of the dummy port:

| Variable | Meaning |
|----------|---------|
| `HAL_DUMMY_UART0` … `HAL_DUMMY_UART3` | backend of a UART: `stdio`, `pty`, `loop` or a device path (e.g. `/dev/ttyUSB0`) |
| `HAL_DUMMY_DIR` | data directory of the NVM and flash files (default `$HOME/.hal_dummy`) |
| `HAL_DUMMY_TRACE` | `all` or a list of groups (`gpio,pwm`) to trace on stderr |
| `HAL_DUMMY_RESET` | `restart` (default) re-executes the program on reset; `exit` ends it |

Build the HAL runner with another port or a subset of modules:

```sh
make -C hal_mcu_ffi PORT=example                                      # link with the example port
make -C hal_mcu_ffi HFI_GROUPS="gpio uart timer sys"                 # register only these modules
make -C hal_mcu_ffi PORT=myport PORT_DIR=/path/to/port PORT_LIB=/path/to/libhal_myport.a PORT_LDLIBS="-lm"
make -C hal_mcu_ffi runner64                                          # for programs compiled with --real64
```

The adapter only includes `hal_mcu.h` and nothing of any port, so **a new port needs no change in the adapter**.

---

## 15. Interactive demo: *Guess the number*

`run_test/` holds a real test of the whole chain: a console game in Pascal that uses **only the HAL** — UART 0 as the
console, the RNG for the secret number, the millisecond clock, a GPIO pin as an LED and the NVM to keep the best score
between runs.

<p align="center"><img src="images/guess_flow_en.png" alt="guess.pas is compiled by p5c to guess.bin, which runvm_hal loads and runs on the console" width="900"></p>

```sh
make -C run_test           # builds the runner and compiles guess.pas
make -C run_test run       # play on the console
make -C run_test trace     # play and print the LED (GPIO) trace
make -C run_test test      # an automatic player finds the number by bisection and checks every answer
```

```
=== Guess the number (HAL demo)
I picked a number from 1 to 100.
You have 7 tries. Type q to quit
Try 1/7> 50
Too high.
Try 2/7> 25
Too low. Warm! The LED is on.
Try 3/7> 30
Correct! It was 30.
```

See [`run_test/README.md`](run_test/README.md) for the step-by-step procedure.

---

## 16. Testing

| Command | What it checks |
|---------|----------------|
| `python3 tests/standard.py [--real64] [--opt N] [--jobs N] [-v]` | The **ISO 7185 standard suite**: **428 of 428 pass** (80 valid programs produce the expected output; 348 invalid programs are rejected with exactly the expected errors) at every optimization level, with 32-bit reals and with `--real64` |
| `python3 tests/unit.py` | Unit tests of every phase, the loader of `runvm`, the assembly output (re-assembled and compared byte by byte) and the architecture rules (the front end does not import the back end, …) |
| `python3 tests/extra.py` | Regression programs outside the standard suite: files of records and sets, reals in each width, `int32` limits, `uint32`, the `<stdint.h>` types and constant expressions, overlaid variants, deep recursion, `goto` out of `with`, the optimizer, `external` routines, … |
| `python3 tests/bench.py` | Benchmarks with expected output, VM steps and time |
| `python3 tests/stackcheck.py` | Builds the VM with **exactly** the sizes `p5c` reports, runs the program, and checks that one unit less overflows |
| `python3 tests/groups.py` | Builds a runner with exactly the groups of each program and checks that a runner without a group refuses programs that need it |
| `python3 tests/abi_check.py` | Runs everything on a runner that verifies the stack effect of every service against the compiler's model |
| `python3 tests/fuzz.py` | Fuzzes the compiler: it must never crash, hang or report an error without a location |
| `make -C hal_mcu/port/dummy test` | The dummy HAL port (storage, communication, simulated peripherals, byte channels, reset chain, bit operations) |
| `make -C hal_mcu/port/dummy check-independence` | No hardware group calls another group |
| `make -C hal_mcu/port/example check` | The example port compiles (with `-Werror`) and defines every function of the contract |
| `make -C hal_mcu_ffi test` | Every HAL group from Pascal, in 32-bit and 64-bit builds |
| `make -C hal_mcu_ffi check-inc` / `check-ports` | Committed include files are current; the adapter links with the dummy and example ports |
| `make -C run_test test` | The interactive game, played by a script |

The reference programs of the Pascal-P5 distribution (`basics`, `drystone`, `fbench`, `hello`, `match`, `pascals`,
`prime`, `qsort`, `roman`, `startrek`) give the same output as their reference files, and the reference compiler
`pcom.pas` compiles with `p5c` and, run on the VM, compiles several programs **and itself** with 0 errors.

---

## 17. Repository layout

| Directory | Content |
|-----------|---------|
| `p5c/` | The compiler, one file per phase |
| `stack_vm/` | The virtual machine (**not modified**) with its assembler/disassembler and documentation |
| `ffi_pascal/` | The Pascal runtime: the core, the service groups, the registry of `external` host functions (`ffi_abi.h` is the contract) |
| `runtime/` | `runvm.c` (image loader and runner) and its `Makefile` |
| `include/` | Include files with declarations of host functions (`demo.inc`, `strs.inc`, `vmreal.inc`) |
| `hal_mcu/` | `hal_mcu.h` (the HAL contract), its configuration template and the ports (`port/dummy`, `port/example`) |
| `hal_mcu_ffi/` | The HAL as `external` routines of Pascal: one module per hardware group, include files, tests |
| `run_test/` | The interactive *Guess the number* game on the dummy port |
| `standard_tests/` | The ISO 7185 standard suite (valid programs with `.cmp`/`.inp`; invalid programs with `.ecp`) |
| `tests/` | Test harnesses, benchmarks (`bench/`), regression programs (`extra/`), stack-sizing programs (`stack/`) |
| `docs/` | Technical documentation (see below) |
| `images/` | Diagrams used by the READMEs (PNG, with the editable SVG source), in English and Spanish |
| `manual/` | The complete manual, in PDF, English and Spanish |
| `.clang-format` | Style of the C sources |
| `build/` | Created by `make`; every build result goes here |

---

## 18. Documentation

| Document | Content |
|----------|---------|
| [`manual/p5c Pascal for Microcontrollers Manual.pdf`](manual/p5c%20Pascal%20for%20Microcontrollers%20Manual.pdf) | **Reference manual and programming guide** (English, 102 pages): installation, command line, the dialect, memory and runner sizing, the optimizer, hardware access, programming patterns for microcontrollers |
| [`manual/Manual p5c Pascal para microcontroladores.pdf`](manual/Manual%20p5c%20Pascal%20para%20microcontroladores.pdf) | The same manual in Spanish |
| [`docs/compiler.md`](docs/compiler.md) | Compiler architecture, memory model, VM resources, assembly output, options, optimizer |
| [`docs/runtime-abi.md`](docs/runtime-abi.md) | The run-time ABI: every service, its stack effect and the traps |
| [`docs/groups.md`](docs/groups.md) | Groups of runtime services |
| [`docs/external.md`](docs/external.md) | `external` routines and host modules |
| [`docs/hal_ports.md`](docs/hal_ports.md) | Rules for HAL ports and how to write one |
| [`docs/hal_ffi.md`](docs/hal_ffi.md) | The HAL from Pascal: type mapping, polling, modules |
| [`docs/testing.md`](docs/testing.md) | Every test harness, results and known limitations |
| [`docs/vm-findings.md`](docs/vm-findings.md) | Behaviours of the stack VM that the compiler works around |

---

## 19. Known limitations

- Sets of more than 256 members.
- A `goto` out of a routine in the middle of a set expression keeps the temporary sets of that expression reserved
  until the program ends.
- Nested variant parts are laid out one after the other instead of overlaying each other.
- `uint32` has no unary minus, cannot index an array or be the base type of a set, and a `for` loop over it needs bounds
  between 0 and `maxint`; the same holds for `int64_t` and `uint64_t`, which also cannot be subrange bases, `case` selectors
  or parameters of `external` routines. A 64-bit HAL value (`hal_time_us`) is two `uint32` words.
- The reference interpreter `pint.pas` does not run on this VM: it stores values as bytes through variant records,
  while a cell of this memory model holds a whole value.
- Pascal data lives in runtime memory (a cell takes 5 bytes), because the VM has only 128 globals and no overflow checks.
  The VM is used for control flow only.
- ISO 7185 has no strings of variable length and `p5c` has no conformant arrays; fixed-size `packed array of char` is
  used instead (see the game in `run_test/`).

The complete list, with the reasons, is in [`docs/testing.md`](docs/testing.md).

---

## 20. Contributing and code style

- **C sources** follow the `.clang-format` at the root (4 spaces, attached braces): run `clang-format -i` on every C file
  you change.
- **Do not modify `stack_vm/`.** If a feature is missing, implement it as a runtime service, an `external` routine or a
  library feature, in that order of preference.
- A change must keep the whole standard suite passing at every optimization level and in both arithmetic widths
  (`python3 tests/standard.py`, with and without `--real64`), and the other harnesses of [section 16](#16-testing).
- Architecture rules are enforced by `tests/unit.py`: the lexer and the include expansion need only the diagnostics; the
  front end does not import the back end; the optimizer, packer, code generator, assembly writer, verifier and stack
  analysis know only the IR; only the driver connects the phases.

---

## 21. License and author

Copyright © Emiliano Augusto Gonzalez (Emiliano Gonzalez — LU3VEA).

The stack virtual machine bundled in `stack_vm/` is released under the **MIT License**; see
[`stack_vm/LICENSE`](stack_vm/LICENSE).

---

<div align="center">

**[↑ Back to top](#pascal-p5_stack_vm)** · **[Leer en español](README.es.md)**

</div>
