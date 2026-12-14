# Tests

`python3 tests/standard.py [--only NAMES...] [--jobs N] [--json FILE] [--real64] [-v]` runs every test of
`standard_tests/`:

- invalid programs must be rejected with exactly the (line, error number) pairs of the `.ecp`
  file (test 1860, an unfinished `forward`, has no line and must only be rejected);
- valid programs must compile and print exactly the `.cmp` file when fed with the `.inp` file.

`--opt N` runs the suite at optimization level N (the IR verifier is always on). Result: 428/428 tests pass (80 valid programs, 348 invalid programs, 0 crashes) at levels 0, 1 and 2.

The programs are compiled with the default 32-bit reals and run on `build/runtime/runvm`; `--real64` compiles them with
`p5c --real64` and runs them on `build/runtime/runvm64` (`make -C runtime runvm64`). All 428 tests pass in both widths. Only
one check of `iso7185pat` needs a tolerance that depends on the width: the denormal `4e-45` cannot be a 32-bit real
exactly, so with 32-bit reals the numbers also agree when they differ by less than the spacing of single-precision
denormals (1.5e-45).

`iso7185pat` (the ISO 7185 processor test) prints `... s/b ...` self-check lines. The harness
compares each reported value with the one that follows `s/b` (case-insensitive) instead of comparing
the whole output. A few expected reals were written by hand with five or six significant digits
(some come from a single-precision run), so numbers agree within a relative error of 1e-4.

`python3 tests/bench.py [--opt N] [--real64]` compiles and runs the programs of `tests/bench/` (sieve, bubble sort,
queens, matrix product, Mandelbrot, lists, Collatz, text, recursion, quicksort), compares their
output with the `.out` files and prints the VM steps and the time of each.

`python3 tests/abi_check.py [--only-build] [--real64]` builds `runvm_check` (with 64-bit reals when `--real64` is given)
with `-DPAS_CHECK_EFFECTS` and runs
the standard, extra and benchmark programs with it: the actual stack effect of every service and
every packed micro-step must equal the compiler's `FFI_EFFECT`; `GOTOX`, `RETS`, `RETSV`, `STRCMP` and `XCALL` are not checked there, because their effect depends on the instruction (the runtime checks `XCALL` against its table after every call). The three harnesses take the runner
from the environment variable `P5_RUNVM` when it is set.

`python3 tests/groups.py [--real64] [-j N]` checks the groups of runtime services (`docs/groups.md`): it compiles the valid
programs of `standard_tests/`, `tests/extra/` and `tests/bench/`, builds a runner with exactly the groups of each distinct
set that they use, checks that every program behaves on it as on the full runner, and checks that a runner built without a
group refuses the programs that need it. It runs `gcc` several times (about a minute).

`python3 tests/stackcheck.py [--real64]` compiles the programs of `tests/stack/` (calls with operands, self, mutual and
procedural-parameter recursion, arguments of external routines that wait on the stack), builds the runner with exactly the `VM_THREAD_STACK_SIZE` and
`VM_THREAD_MAX_CALL_DEPTH` (and the `PAS_MEM_CELLS` of the Pascal memory, plus the heap that `runvm --stats` measures on the
reference run) that the compiler reports, checks that the output is the reference output, and checks that a
runner with a smaller stack, call depth or memory stops with `Stack overflow`. The runner is also built with the `PAS_MAX_FILES` that the compiler reports (`tests/stack/files.pas` declares files), and a table with one entry less must end with `Heap exhausted` (`files_local` and `files_rec` declare file variables in routines: the figure is the file variables of the active routines, and a recursive routine adds its entries at every nested call). It runs `gcc` several times.

`python3 tests/extra.py [--real64]` runs `tests/extra/*.pas` (among them `frame_reuse`: many loops, cases and typed files in one routine, which share the temporary cells of the frame, and `case_default`: the `otherwise`/`default` clause of `case`; `heap_reuse` (disposed blocks of different sizes are merged and split), `file_release` (a routine with a local file called far more often than the file table has entries), `real_overflow_trap` (a real result that is not finite) and `trunc_minint_trap` (`trunc` of -2147483648.0); `stdint*` (the types of `<stdint.h>`; the cases named `*_i64*` use the 64-bit types and run only with `--real64`), `uint32`, with the traps of its overflow, subtraction below zero, conversion and division by zero in `uint32_trap_*`, and `const_expr`: constant expressions in `const`, subranges, `case` labels and variants) and compares their output with the `.out` files (with
`--real64`, a case whose output depends on the width of the reals is compared with its `.out64` file instead):
files of records and sets, reals, the precision of a real in each width (`real_width`), the limits of the 32-bit integers
(`int32_limits`), overlaid variants, deep recursion, `goto` out of a `with`,
constant set membership, `input`/`output`/`prr` as files, temporary sets that wait on the stack while a called
routine builds many sets (`setpool`), long packed arrays and very wide fractions (`writearray`), and the stack overflow
of the VM value stack (`stackoverflow`), the code that the optimizer rewrites (`optimizer`: constants on the left of an operator, squares, conditions known at compile time, negated conditions, loops with folded bounds, functions that end through a shared epilogue, jumps over jumps; its output was produced by the compiler at `-O0` before the passes were added, and `optimizer_trap*` check that an overflow and a division by zero are still reported at the line of the operation), external routines (`external`: host functions with integers, reals, `var`
parameters and characters, and the foreign function `ffi_print` of the VM; `external_trap`: an error raised by a host
function is reported at the line of the call in the main file; `external_unbound`: a routine that no module registers
stops the program before it runs; `external_modules`: the generated include files `strs.inc` and `vmreal.inc`,
the string adapter and a VM function with real arguments). The path of the source is replaced by its name in the output of a run-time
error, so the `.out` files do not depend on where the project is.

`python3 tests/unit.py [-v]` tests the phases on their own: the lexer (symbols, comments, located lexical errors), the
diagnostics (format, caret, limit of errors per line, a hint for every error number), the optimizer (constant folding,
decided conditions, constants moved into the service, squares, range checks, jump threading, unreachable code, comparison
inversion, jumps over jumps, copies of return sequences, dead routines), the IR verifier, the stack analysis, the whole pipeline
called phase by phase, include files (expansion, search path, errors, line map, the files generated by `runvm --emit-inc`), the `external` directive and its binding, the width of the reals (the largest real constant, the constants of `RCONST`, the header of the image, an image of the other
width refused by `runvm` and by `runvm64`), the groups of services (the group of each predefined routine, the groups that an image declares, the run-time error for a service of a group that it does not declare), the loader of `runvm` (truncated or damaged images are refused), the assembly output (`<base>.asm` assembled again gives the code of the image, at every optimization level and width of real), the format of the stream of the batches (a byte for the service and one or more for the argument, the round trip of every kind of argument and of the numbers in base 128, the sharing of identical batches, the addresses of the labels written by the code generator), the cells of Pascal memory that the frames hold (chains of calls, frames reserved before the arguments, recursion, calls through a procedural parameter) and the size of the image in the report and the architecture: the lexer and the include expansion
need only the diagnostics, the front end does not import the back end, the optimizer, packer, code generator,
assembly writer, verifier and stack analysis know only the IR (the optimizer also knows its passes, which do not know each other), and only the driver connects the phases.

## Reference programs

The programs of the Pascal-P5 distribution (`sample_programs/`) give the same output as their
`.cmp` files (ignoring the banner and the `Assembling/loading`, `Running` and `program complete`
lines): `basics`, `drystone`, `fbench`, `hello`, `match`, `pascals`, `prime`, `qsort`, `roman` and
`startrek`. `pascals` reads its source from `prd`: copy `pascals.inp` to a file named `prd`.

The reference compiler `pcom.pas` (not part of this repository; it comes with the Pascal-P5 distribution, like `sample_programs/` and
`pint.pas`; preprocessed with `cpp -P -nostdinc -traditional-cpp
-DWRDSIZ32`, and with `(*$l-,p,v-*)` as its first line because it reads fields of inactive
variants) compiles with this compiler and, run on the VM, compiles `hello`, `pascals`,
`startrek`, `iso7185pat` and itself (`-DSELF_COMPILE`) with 0 errors. `prd` must be the source
and `prr` receives the intermediate code.

`python3 tests/fuzz.py [--count N] [--seed S] [--jobs J] [--timeout T] [--keep]` mutates the test
programs (deleted, duplicated or truncated lines, stray characters, swapped characters, deleted or
duplicated tokens) and checks that the compiler never crashes, hangs, reports an internal error or
rejects a program without a `file:line:col` location.

The run-time services were also fuzzed: valid programs of the suite with a changed constant, operator or
identifier were compiled and run with a runner built with `-fsanitize=address,undefined` (`P5_RUNVM` selects it), and
the output of every mutant at `-O0` was compared with its output at `-O2`. To repeat the sanitizer run:

Add `-DPAS_REAL64` to build the runner with 64-bit reals and run the suite with `--real64`.

```sh
gcc -std=gnu2x -O1 -g -fsanitize=address,undefined -DVM_THREAD_STACK_SIZE=400000 -DVM_THREAD_MAX_CALL_DEPTH=100000 \
    -Istack_vm/vm -Iffi_pascal -Istack_vm/vm_ffis -o build/runvm_asan runtime/runvm.c ffi_pascal/ffi_pascal.c \
    ffi_pascal/pas_group.c ffi_pascal/grp_math.c ffi_pascal/grp_real.c ffi_pascal/grp_arith.c ffi_pascal/grp_ordinal.c \
    ffi_pascal/grp_heap.c ffi_pascal/grp_pack.c ffi_pascal/pas_file.c ffi_pascal/pas_text.c ffi_pascal/grp_realio.c \
    ffi_pascal/pas_ext.c ffi_pascal/ext_demo.c ffi_pascal/ext_str.c stack_vm/vm_ffis/ffi_print.c \
    stack_vm/vm/vm.c stack_vm/vm/vm_heap.c -lm
P5_RUNVM=$PWD/build/runvm_asan ASAN_OPTIONS=detect_leaks=0 python3 tests/standard.py
```

## Limitations

- sets with more than 256 members,
- a `goto` out of a routine in the middle of a set expression keeps the temporary sets of that expression reserved
  until the program ends (see `docs/runtime-abi.md`),
- the reference interpreter `pint.pas` does not run: it stores every value as bytes through
  variant records (an integer or a real overlaid with a packed array of bytes), and a cell of
  this memory model holds a whole value, not eight bytes,
- nested variant parts are laid out one after the other instead of overlaying each other,
- `uint32` has no unary minus, cannot index an array or be the base type of a set, and a `for` loop over it needs bounds
  between 0 and `maxint` (`int64_t` and `uint64_t`, available with `--real64`, share these limits and are not allowed as
  `case` selectors, subrange bases or parameters of `external` routines); a 64-bit HAL value (`hal_time_us`) is two `uint32` words,
- the VM has 128 globals and no overflow checks, so the compiler keeps all Pascal data in the
  runtime memory and uses the VM only for control flow.

## Tests of the HAL ports

The ports of `hal_mcu/` have their own tests, independent of the compiler:

- `make -C hal_mcu/port/dummy test` builds the dummy port and runs its six test programs (storage, communication,
  simulated peripherals, byte channels, reset chain, bit operations). Every program exits with status 0 only when all its checks pass.
- `make -C hal_mcu/port/dummy check-independence` fails if a hardware group calls a function of another group.
- `make -C hal_mcu/port/example check` compiles the example port twice with `-Werror`, links it and fails if a
  function declared in `hal_mcu.h` has no definition.

See `docs/hal_ports.md`.

## Tests of the HAL from Pascal

`make -C hal_mcu_ffi test` builds the runners of `hal_mcu_ffi/` (32-bit and 64-bit, linked with the dummy port, and a
runner with only two groups) and runs `hal_mcu_ffi/tests/run_tests.py`. It compiles each program of
`hal_mcu_ffi/tests/programs/` with p5c, runs it on the matching runner and compares its output with the `.out` file; the
two programs that must end with a run-time error also compare the error with their `.err` file.
`hal_argcheck` calls routines with ports, buses, channels and addresses that do not fit a byte and checks that each one is
`hal_err_invalid_arg`. `python3 hal_mcu_ffi/tests/run_tests.py --update` rewrites the expected files. `make -C hal_mcu_ffi check-inc` checks that
the committed include files are what the runner emits, and `make -C hal_mcu_ffi check-ports` links the runner with the
dummy port and with the example port. See `docs/hal_ffi.md`.

## Interactive program on the dummy port

`run_test/` holds a console game in Pascal (`guess.pas`) that uses the HAL only: UART 0 as the console, the RNG, the
millisecond clock, a GPIO pin and the NVM. `make -C run_test` builds the runner of `hal_mcu_ffi/` and compiles the game
with p5c to `build/run_test/guess.bin`; `make -C run_test run` loads that file with `runvm_hal` and plays on the
terminal, and `make -C run_test test` runs `run_test/play_test.py`, which plays the game through the standard input and
output of the runner and checks the answers. See `run_test/README.md`.

## Style

`.clang-format` at the project root describes the style of the C sources (4 spaces, attached
braces). Run `clang-format -i` on every C file that is changed.
