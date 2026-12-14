# Compiler architecture

The compiler is a pipeline; each phase is in its own file and communicates only through the data
structure it hands to the next one.

| Phase | Files | Result |
|-------|-------|--------|
| Include files | `p5c/include.py` | the source with its `{$include}` files pasted in, and the map from its lines to the lines where they were written |
| Lexer | `p5c/lexer.py` | tokens with line, column and spelling |
| Parser | `parser_base.py`, `parse_decl.py`, `parse_expr.py`, `parse_std.py`, `parse_stmt.py`, `parse_block.py` | typed AST (`nodes.py`), symbols (`symtab.py`, `ptypes.py`, `environ.py`), reserved-word respelling (`respell.py`) |
| IR generation | `irgen_base.py`, `irgen_expr.py`, `irgen_stmt.py`, `irgen.py` | stack IR (`ir.py`) |
| Optimizer | `optimizer.py` (pass manager), `opt_common.py`, `opt_peephole.py`, `opt_flow.py` | IR with peephole rewrites, constant folding, decided branches, jump threading, unreachable-code and dead-routine removal |
| Packer | `pack.py` | optimized IR with the services of each basic block grouped into `FFI_BATCH` calls (`-O1` and above) |
| Code generation | `codegen.py`, `vmisa.py` | VM bytecode, image (`.bin`) and line map (`.map`) |
| Assembly output | `asmgen.py` | the code of the image as VM mnemonics (`.asm`) |
| IR verifier | `irverify.py` | checks labels, stack depth and value kinds on every path (`--verify-ir`) |
| Stack analysis | `stackdepth.py` | minimum VM value stack and call depth that the program needs (`vm_resources`) |
| Driver | `driver.py`, `__main__.py` | command line, exit codes, output files (`.bin`, `.map`, `.asm`, `.report.json`) |

## Errors

The parser follows the error recovery of the Pascal-P5 reference compiler, so the same source
produces the same error numbers on the same lines. `diagnostics.py` formats every error with
file, line, column, the source line, a caret and a hint.

Every numbered error has a standard hint (`P5_HINTS` in `diagnostics.py`) that tells how to fix the program; a
diagnostic that carries a hint of its own, written for the situation, uses that one instead. A type that an earlier
error left undefined is written `<unknown type>` in messages.

Each scope is a binary search tree with a duplicate chain, as in the reference compiler. An
unknown identifier is searched again with the fuzzy spelling match of the reference compiler
(`respell.py`), and a placeholder entry is declared so the error is reported once. A misspelled
reserved word is replaced by the word it resembles when the parser expects a symbol at that
point.

Lexical errors are located too: characters outside ASCII are reported as illegal characters, and a
comment that is never closed is reported at the line and column where it was opened. Carets stay
aligned on lines with tabs (a tab counts as four columns).

## Driver and exit codes

`python3 -m p5c FILE [-o BASE] [-O 0|1|2] [-I DIR] [--emit-ir] [--emit-lst] [--verify-ir] [--real64] [-q] [--debug]`.
Exit status: 0 success, 1 the program has errors, 2 the source cannot be read, 3 internal error.
The phases run in a thread with a large stack, so deeply nested sources compile. An exception in
any phase becomes a located `internal error` diagnostic instead of a traceback (`--debug` shows
the traceback). `--verify-ir` runs `irverify.py` after IR generation and after optimization.

## Frames

The frame of a routine holds its parameters, result, locals, `with` slots and the temporary cells that its statements
need (`GenBase.new_temp`): the limits of a `for` loop that are not constants, the selector of a `case`, the address and the
counter that move the cells of a typed file component, the eight cells of a set that is written to a typed file. A frame is
memory of the microcontroller for as long as the routine is active, so the temporaries of a statement are released when
the statement ends (`gen_stmt`), each one is written before it is read, and the next statement reuses the cells. The
frame has the size of the deepest nest of statements, not of the number of statements; a recursive routine with many
loops needs that much less memory per level (`tests/extra/frame_reuse.pas`).

## VM resources

When a compilation succeeds, `p5c` ends by printing the size that the VM must have to run the program without a stack
overflow, and stores it in `<base>.report.json` under `vm_resources` (`-q` turns the message off):

```
VM resources: VM_THREAD_STACK_SIZE >= 12 (value stack slots), VM_THREAD_MAX_CALL_DEPTH >= 7 (call frames), PAS_MEM_CELLS >= 123 (memory cells)
  PAS_MEM_CELLS counts the frames; the heap (blocks of `new`, buffers of files) needs more cells on top
```

A program that declares files adds the line `PAS_MAX_FILES >= n`: the entries of the table of file objects of the runner,
3 (handle 0, `input` and `output`) plus one for each file variable of the main program and of the routines that are
active at the deepest point of the call chain. A file object belongs to the frame that holds its variable: when the
routine returns, its entry is released and the next file variable takes it, so a routine that is called many times
holds its entries only while it runs. A recursive routine with file variables adds its entries at every nested call
(`PAS_MAX_FILES >= n + k * D`). The file components of a dynamic variable get their file objects when `new` creates the
variable and give them back when `dispose` releases it; the figure does not count them, so a program that keeps `m`
dynamic variables with file components alive needs `m` entries more per file component. The message names the routines that declare files and `<base>.report.json` lists them under
`vm_resources.files_per_call` (`min_files` holds the figure for no nested recursive call and
`files_per_recursive_call` the entries of one more nested call). The runner takes the figure with
`make -C runtime MAX_FILES=<n>`; the table is static memory of about 128 bytes an entry, 512 KiB at the default of 4096,
so a small target always sets it (`tests/stackcheck.py` builds the runner with exactly the reported number and checks
that one entry less runs out).

The message ends with `Program image: N bytes (header, code, batches, tables, strings)`, the flash that the program takes
(the same figures are in the report under `image`).

The same message names the groups of runtime services that the program needs (`Service groups of the runtime that the
program needs: file, text`), and `<base>.report.json` lists them under `groups`; `codegen.py` collects them from the
services of the final code and writes them in the header of the image (see `docs/groups.md`).

`stackdepth.py` computes it from the optimized IR, before packing (the packer keeps the order of the steps, so a batch
reaches the same depth as the instructions it replaces):

- each routine is scanned along every path for its deepest stack; the stack depth at each point is unique, which
  `irverify.py` guarantees;
- `call L n` keeps its `n` values below the frame of the callee, so the callee starts above them; a `jmp` or `jz` to
  another routine (the dispatch of a call through a procedural parameter) continues in the same frame;
- the call graph is condensed into strongly connected components and processed callees first; the need of a routine is
  the maximum over its own peak and, for each call, the depth at the call plus the need of the callee;
- the minimum `VM_THREAD_STACK_SIZE` is that peak plus one free slot (see `docs/vm-findings.md`), and the minimum
  `VM_THREAD_MAX_CALL_DEPTH` is the deepest chain of calls plus five frames that the Pascal runtime keeps free;
- the Pascal memory is bounded by the same walk. The runtime reserves the frame of a callee (`FNEW`, `FNEWS`; `FNEWP` for a
  call through a procedural parameter, which reserves the largest frame of the program) before the arguments are
  evaluated, and the call that follows takes the frame reserved last, so the cells held at a call are the cells that
  the routine has reserved so far minus the frame of the callee. The need of a routine is its own frame plus the largest of
  those held cells and, for each call, the held cells plus the need of the callee. The minimum `PAS_MEM_CELLS` is the need
  of the main program plus four cells that stay free (cell 0 and the three that `frame_alloc` keeps between the frames and
  the heap). The heap grows down from the other end of the memory and is not counted: `new` blocks and the buffers of files
  take `size + 1` cells each, and `runvm --stats` prints how many a run used. For a non-recursive program the figure is the
  exact peak (`tests/stackcheck.py` builds a runner with exactly these cells and checks that one cell less overflows);

A recursion has no static depth. The report then has the form `fixed + per_level * D`, where `D` is the number of nested
recursive calls the program makes (N nested activations of a function make `D = N - 1`; a call from the main program is
not counted), `fixed` is the need with no nested recursive call, and `per_level` is the deepest stack that one more
nested call of the cycle adds:

```
VM resources: VM_THREAD_STACK_SIZE >= 5 + 1 * D (value stack slots), VM_THREAD_MAX_CALL_DEPTH >= 6 + 1 * D (call frames), PAS_MEM_CELLS >= 11 + 3 * D (memory cells)
  D is the number of nested recursive calls at run time (N nested activations make D = N - 1);
  recursive routines: f
```

A call through a procedural parameter goes through the routine `dispatch`, which can continue in any routine whose
address the program takes; such a call is therefore treated as possibly recursive. The figures are upper bounds over
every path of the call graph, never below what a run needs; `tests/stackcheck.py` builds the VM with exactly the
reported sizes and checks that the program runs and that a smaller stack or call depth overflows.

## Run-time error lines

The reference interpreter attributes a run-time error to the line of the symbol that follows the
code being checked. The parser records that line in `Node.eline`, and the IR generator uses it
as the line of the check:

- assignments, arithmetic, `ln`, `sqrt`, `chr`, set constructors: the symbol that ends the statement;
- standard procedures and `sqr`, `trunc`, `round`, `abs`, `odd`, `succ`, `pred`: the closing parenthesis;
- pointer dereference and array indexing: the line of the expression itself;
- `case` without a matching label and without a default clause: the `end` of the `case`;
- function result read while undefined: the `end` of the function.

The `.map` file starts with `# source <absolute path>` and holds `pc line` entries (`pc:step line` for a step inside a batch); `runvm` prints a run-time error on stderr as
`file:line: runtime error [P5-N]: message` followed by the source line. Standard output keeps the
reference format `*** Runtime error [N]: message`.

## Assembly output

Every successful compilation writes `<base>.asm` next to `<base>.bin`: the code of the image as mnemonics of the stack VM.
`asmgen.py` writes it from the instructions that `codegen.py` encoded (`CodeImage.items`: address and instruction), so a
line of the file is one instruction of the image, in the same order. The text is in the syntax of the assembler of
`stack_vm/assembler_disassembler`: `.equ`, `.label`, mnemonics, numeric or label operands, and `;` comments. Assembling
it with that assembler gives the code of the image byte for byte.

```
.equ FFI_STV 3                                 ; the services that the code calls, with the numbers of ffi_abi.h
.equ FFI_CALLS 139

; ---- fact                                     ; one header for each routine
.label R1_fact
    ; line 6: if m <= 1 then fact := 1 else ...  ; the source line that the next instructions come from
    CALL_FOREIGN FFI_LDV 1 0                ;   198
    PUSH_INT 1                              ;   208
    LTE                                     ;   213
    GOTOZ L_else2                           ;   214
```

- **Operations of the VM** (`PUSH_INT`, `ADD`, `LT`, `GOTO`, `GOTOZ`, `GET_RETVAL`, `HALT`, ...) are written as they are.
  The comment on the right is the address of the instruction.
- **Services of the runtime.** A Pascal operation that the VM cannot express (variables, calls, files, reals, sets, ...)
  is the instruction `CALL_FOREIGN service argument 0`, where `service` is a constant `FFI_<name>` defined by `.equ`.
  A routine call is `CALL_FOREIGN FFI_CALLS <label> 0`; the comment names the host function of an `XCALL` or `XIMPORT`
  (`hal_uart.hal_uart_write`).
- **Packed basic blocks** (`-O1` and above) are one `CALL_FOREIGN FFI_BATCH <table> 0`. The steps are entries of the
  constant tables of the image, not instructions, so they are listed under the instruction as numbered comments
  (`;  3  STI 0`), with the source line where it changes and the label that a `JZ` or `JMP` step goes to.
- **Labels** are the labels of the code (routines and jump targets), written as names that the assembler accepts
  (`.else1` becomes `L_else1`). An operand that has the number of locals or the depth in the bits above the address
  (`CALLS` with locals, `GOTOX`) is written as a number, because the assembler adds a number to a label only in the last
  operand of a line; the comment gives the label.
- **Strings.** The strings of the image are listed at the end, in comments.

`tests/unit.py` (`AssemblyTests`) assembles the file again and compares the result with the code of the image, at every
optimization level and for both widths of real.

## Memory model

All Pascal data lives in the memory managed by `ffi_pascal` (32-bit cells with a definedness byte
per cell, 64M cells by default; 64-bit cells with `--real64`). A routine call allocates a frame there (`FNEWS`, or `SLINK`
and `FNEW`); cell 0 holds the static link, followed by parameters, the result, locals, `with`
slots and temporaries. The VM stack only carries control flow and expression values. The
variants of a record overlay the same cells, as in Pascal-P5, so a variant field can be read
back through another one; with the compiler option `u` (`{$u}` before `program`) every
variant keeps its own cells and reading a variant that was not written is an undefined access.
Changing a tag field makes the cells of the variants that it selects undefined. Sets are
256-bit values (8 cells of 32 bits used). Reals are IEEE single-precision floats, the FLOAT of the VM: a real cell
holds the bits of the float and a real on the VM stack is a FLOAT value. With `--real64` (the optional 64-bit arithmetic of
Pascal-P5) reals are IEEE doubles: a real cell holds the bits of the double and a real on the VM stack is a FLOAT value that carries the same bits, because the VM keeps its FLOATs in 32 bits. In both widths every real
operation is an FFI service (`RADD`, `RSUB`, `RMUL`, `RDIV`, `RELR`, `RCONST`, ...), never a
native VM float operation, and all integer arithmetic is 32-bit, with the overflow detected from the 32-bit result.

The width is chosen when the program is compiled and recorded in the image. The lexer rejects a real constant that is
too large for the width (error 203: above 3.4028235e38 with 32-bit reals), and `RCONST` takes its constant from a table
of one word (the bits of the float) or of two words (the low and the high word of the double).

## Include files

`{$include 'file'}` (or `(*$include 'file'*)`) on a line of its own is replaced, before the lexer runs, by the lines of
the file; the directive is not interpreted inside comments or strings. The driver gives the parser the expanded text
and the diagnostics the `LineMap` of `p5c/include.py`, which holds for every expanded line the file and line where it
was written, and the line of the main file that holds its code. Diagnostics name the include file and the line inside
it; the `.map` file and the run-time errors use the lines of the main file. A program without directives is compiled as
it is, with no map. See `docs/external.md` for the search path and the rules.

## External routines

A routine declared `external` has no body, frame or label. A call pushes the arguments on the VM stack (scalars by value,
the address of the variable for a `var` parameter) and emits `XCALL` with a table entry (module string, symbol string,
number of arguments, 1 for a function). `XCALL` takes its stack effect from that entry (`ir.ext_effect`), as `STRCMP`
does; the IR verifier and the stack analysis use it. The main program starts with one `XIMPORT` for each external
routine that the program calls, so the runner binds them before the program runs. See `docs/external.md`.

## Compiler options

Options are written as `{$u}`, `{$i}`, `{$v-}` in a comment before `program`; a letter alone
switches the option on and a sign selects it explicitly. Unknown options are ignored.

| Option | Effect |
|--------|--------|
| `u` | the variants of a record occupy separate cells (check of undiscriminated variants) |
| `i` | track the blocks referenced by VAR parameters (`SETOPT`): disposing of such a block, or changing a tag while it is referenced, is an error |
| `v` | check the active variant on every field access (on by default; `{$v-}` removes the check) |
| `x` | accept the directive `external 'module' ['symbol']` after a routine heading (see `docs/external.md`) |

The width of the reals is not a source option: it is the command line option `--real64` (see "Memory model"). It also
selects the runner, `build/runtime/runvm64`, that the program needs.

A letter that is followed by another letter starts a word, not an option: `{$include 'file'}` and `{$ui}` set no option.

## Predeclared files

`input` and `output` are text files whose handles are stored in cells of the main program
frame when the program uses them, so that they can be passed as VAR parameters. `prd` and
`prr` are predeclared text files too: they are bound to the host files of the same name
(`prd` is open for reading and `prr` for writing when the program starts). Any other file of
the program heading is bound to the host file with the name of the variable (`EXTFILE`), and
`reset` and `rewrite` open it. A file variable that is not in the heading lives in memory.
Typed host files store a tag byte and a little-endian value of 4 bytes (8 bytes with `--real64`) for every cell.

Procedural and functional parameters are two frame cells: the routine id and the frame of the
enclosing scope. Routines passed as actual parameters get an id; a call through a formal
parameter builds the frame with `FNEWP` (frame sizes in a table) and jumps through a generated
`dispatch` function that selects the routine by binary search on the id.

A `goto` out of a routine uses `GOTOX`: its argument holds the lexical depth and the code
address; the runtime leaves the intermediate frames (FFI and VM) and resumes at the label.

String comparison uses `STRCMP` (length, relation and literal indices in a table). `case`
statements with more than four labels are compiled to a binary search.

A `case` statement accepts an optional default clause after its last label list, as the `default` of a C `switch`:
`otherwise stmt` or `default stmt`, with an optional `:` after the word and an optional `;` after the statement. It runs
when no label matches. The words are contextual, not reserved: they are a default clause only where a new label list could
start and no constant of that name is visible, so programs that use them as identifiers (`standard_tests/iso7185pat0001.pas`)
still compile. The clause must be the last element of the `case`; a label list after it is error 13. Without a default
clause a selector that matches no label is the run-time error P5-3 (ISO 7185). `parse_stmt.py` builds `Case.default` and
`st_Case` of `irgen_stmt.py` generates the clause where it would otherwise emit the trap.

## Constant expressions

`parse_decl.py` evaluates constant expressions while it parses (`const_expression`, `const_simple`, `const_term`,
`const_factor`, `const_function`, `const_arith`, `const_compare`, `const_int`). They are accepted where ISO 7185 takes a
constant: the right side of a `const` declaration, the bounds of a subrange, the labels of a `case` and the tag
constants of a variant. The grammar is the one of an expression (`+ - * / div mod`, `and`, `or`, `not`, the relational
operators and parentheses over constants, character and string literals and the constants already declared), plus the
functions `abs`, `sqr`, `odd`, `ord`, `chr`, `succ`, `pred`, `trunc` and `round`. The evaluation uses the rules of the
runtime: `div` truncates toward zero, `mod` is never negative, an integer result outside `-maxint..maxint` is error 203
and a division by zero or an operand that is not a constant is error 401 ("Error in constant expression").
`CONSTEXPRBEG` is the set of symbols that start such an expression (`CONSTBEG` plus `(` and `not`). The lower bound of a
subrange may start with a constant identifier but not with a parenthesis, because a `(` at that point opens an
enumeration.

## The type `uint32`

`uint32` is a predeclared scalar type (`T.UINTPTR` in `ptypes.py`, bounds 0..4294967295, one cell). Its value is the bit
pattern of the 32-bit cell read as unsigned, so a value above `maxint` is a negative cell that the services of the
group `arith` interpret as unsigned. The lexer accepts integer literals up to 4294967295 (`int_const_type` gives them
the type `uint32` above `maxint`, error 203 above 4294967295) and `iconst` wraps such a constant to the signed cell.

The parser decides the conversions (`parse_expr.py`: `is_uint`, `is_integral`, `to_uint`, `to_int`, `coerce`). An operand
pair that holds a `uint32` and an `integer` gets the `N.Conv` node on the `integer` side and the node has mode `uint`;
`uint32` with a `real` converts the `uint32` with `ToReal` (`UTOREAL`). The same coercion applies to assignments, value
parameters, array indexes, `for` bounds, `case` labels and the arguments of `ord` and `chr`. `var` parameters keep the
exact type (error 199). `irgen_expr.py` turns the nodes into services:

| Operation | Services |
|-----------|----------|
| `+ - * div mod`, `sqr` | `UADD USUB UMUL UDIV UMOD USQR`: overflow is `TRAP_OVERFLOW`, a zero divisor is `ZERODIV` or `MODDIV` |
| `< <= > >=` | `UCMP` with the relation as argument (`EQU` and `NOT` serve `=` and `<>`) |
| `N.Conv` between `integer` and `uint32` | `CHK 0..maxint`, `TRAP_RANGE` (a constant is converted at compile time) |
| `uint32` to `real` | `UTOREAL` |
| `succ`, `pred` | `UADD`, `USUB` of 1 |
| `write`, `read` | `WR_UINT`, `RD_UINT` |

`abs` of a `uint32` is the identity. Unary minus is an error, and a `uint32` is not allowed as an array index type
(error 149) or as the base of a set (error 169). A `for` loop over a `uint32` variable checks that its bounds are in
0..`maxint` (`check_loop_bound`).

## The fixed-width integer types

The names of `<stdint.h>` are predeclared in `environ.py` (`ENTRY_ORDER`, `make_standard_scope`). `int8_t`, `int16_t`,
`uint8_t` and `uint16_t` are named subranges of `integer` (`T.make_named_range`): the arithmetic is done as `integer` and
the assignment is range checked like that to any subrange. `int32_t` is `integer` and `uint32_t` is `uint32`. `int64_t`
and `uint64_t` (`T.I64PTR`, `T.U64PTR`, one cell) are declared only when the lexer has `real_bits == 64`; without
`--real64` the identifier is undeclared (error 104, with a hint in `searchid`) and the lexer rejects a literal above
4294967295 (error 203). With `--real64` the lexer accepts literals up to 18446744073709551615 and `int_const_type` picks
the first of `integer`, `uint32`, `int64_t`, `uint64_t` that holds the value.

`T.arith_type(a, b)` implements the usual arithmetic conversions over the host types `integer`, `uint32`, `int64_t` and
`uint64_t`: with equal signedness the wider type wins; with different signedness the unsigned type wins unless the signed
one is wider. `parse_expr.py` converts both operands with `convert(e, host)` (`operand_host`), which checks a constant
at compile time (error 203) and otherwise wraps the operand in `N.Conv`; the `N.Binary` node gets the mode `int`, `uint`,
`i64` or `u64` (`INT_MODE`). `irgen_expr.py` turns the nodes into services:

| Operation | Services |
|-----------|----------|
| `+ - * div mod` on `i64` or `u64` | `LADD LSUB LMUL LDIV LMOD`, the argument 0 for `int64_t` and 1 for `uint64_t` |
| comparisons | `LCMP`, relation plus 8 for `uint64_t` |
| unary minus, `abs` | `LNEG`, `LABS` (`int64_t`; `abs` of an unsigned type is the identity) |
| `sqr`, `odd` | `LSQR`, `LODD` |
| `succ`, `pred` | `LADD`, `LSUB` of the constant 1 |
| `N.Conv` with a 64-bit type on either side | `LCONV` with source and target kinds; a conversion between `integer` and `uint32` stays `CHK 0..maxint` |
| 64-bit integer to `real` | `LTOREAL` |
| a 64-bit constant | `LCONST` with a table entry (low word, high word) |
| `write`, `read` | `WR_LONG`, `RD_LONG` |

Unary minus of an unsigned type is an error (134); a negative literal is folded into the signed type that holds it. The
64-bit types are rejected as subrange bases (error 399), array index types (149), set base types (169), `for` control
variables (143), `case` selectors (144), and parameters and results of `external` routines (399, in
`external_directive`). A value written to a typed file of another integer type is converted with `coerce`.

## Optimizer

The optimizer is a pipeline of passes in separate files. `optimizer.py` is the pass manager: it builds the list of passes
of the optimization level, runs them on every routine until none of them changes the code (the output of one pass feeds
the others) and then runs the passes that look at the whole program. `opt_peephole.py` holds the local rewrites,
`opt_flow.py` the control-flow passes and `opt_common.py` what they share (the counters of the report and the analysis
of the shape of the stack). The passes do not import each other; only `optimizer.py` knows them.

Level 0 disables all of them. Level 1 applies the local rewrites and the control-flow cleanup. Level 2 adds the
inversion of conditions, the copy of return sequences and the removal of routines that nothing reaches. Every pass
keeps the run-time checks of the program: a check disappears only when its operand is a constant (or a value of a known
range) that passes it, and an operation is folded only when its result is inside the Pascal range (`-maxint..maxint`),
so the run time still reports an overflow or a division by zero at the line of the operation.

Local rewrites (`opt_peephole.py`, levels 1 and 2):

| Group | Rewrites |
|-------|----------|
| Fusion of services | `SLINK`+`FNEW` to `FNEWS`, `STF`+`FENTER` to `STFENTER`, removal of the store and reload of a function result just before `FLEAVE`, `B2I`+`I2B` removal, removal of two `NOT` in a row, address/load fusion (`AV`+`ADDO`, `AV`+`LDI` to `LDV`), `v := v + k` to `INCV` |
| Constant folding | `NEGC`, `ADDC`, `SUBC`, `MULC`, `DIVC` and `MODC` of two constants (`div` truncates toward zero and `mod` is never negative, as in the runtime; a division by zero is not folded), `ODD`, `ABSI` and `SQRI` of a constant, removal of range checks on constants that are in range |
| Decided conditions | a comparison of two constants, or the test of a constant, followed by any number of `NOT`: converted to an integer it is a constant, tested by `jz` it is a jump or nothing (`if 1 < 2`, `while true`, `repeat ... until false`) |
| Constant operands | `x op k` takes the constant in the argument of the service (`ADDK`, `SUBK`, `MULK`, `DIVK`, `MODK`); `k + x` and `k * x` are commuted first, whatever `x` computes (`operand_start` finds the instructions of `x`), so `2 * (a + b)` needs no push of the 2 |
| Strength reduction | `x * x` of a variable is `SQRI`; `x <> 0` is the conversion of `x` to a BOOL (`I2B`), which the packer drops in front of a `jz` |
| Redundant checks | a range check that the previous check or the range of the value (`ODD`, `B2I` give 0 or 1) already implies |
| Loops | array element access through `AXV`/`LDXV`, `for` loops through `FORNEXT`; the bounds of a `for` loop are folded by the IR generator (`const_int`), so `for i := 1 to n - 1` with a constant `n` has constant bounds: no temporary, no run-time check of the bounds |

Control flow (`opt_flow.py`):

| Pass | Level | Effect |
|------|-------|--------|
| `thread_jumps` | 1 | a jump to a label that is followed by another jump goes straight to the target |
| `remove_unreachable` | 1 | instructions that no path from the start of the routine or from a label that other routines reach (routine entries, targets of a non-local `goto`) can execute are deleted; the labels that the removal leaves unused are deleted too and the blocks around them merge |
| `remove_jump_to_next` | 1 | a jump to the instruction that follows it |
| `invert_comparisons` | 2 | an integer comparison followed by `NOT` is the opposite comparison (reals are not inverted: an overflow can produce a NaN) |
| `invert_branch_over_jump` | 2 | `jz L; jmp M; L:` is one `jz M` on the opposite condition; a BOOL that is not a comparison gets a `NOT`, which costs one step and saves a VM instruction on the path that took the `jmp` |
| `duplicate_returns` | 2 | a jump to a sequence of at most four instructions that ends the routine (`LDV result; FLEAVE; retv`) is replaced by a copy of it; the copy is then simplified in the context of the jump (the store and reload of the result disappear), so the paths of an `if` that assign the result of a function leave the routine directly |
| `remove_dead_routines` | 2 | routines that no `call` or jump reaches |
| `remove_unused_strings` | 1 | the string literals that no remaining instruction names (the argument of `WR_STR` and `EXTFILE`, the literal operands of a `STRCMP` table, the module and symbol of an `XCALL`/`XIMPORT` table) are dropped from the image and the others renumbered: the message of a `if debug then writeln('...')` with `debug` a constant `false`, or of a routine that nothing calls, takes no flash |

A `while` loop is rotated: its condition is tested once before the first iteration and again at the end of the body, so an
iteration runs one jump. The condition code is emitted twice, which costs flash on a small target when the condition is long. The IR generator compiles `not c` in a condition as the VM negation of the BOOL of `c`, so `while not eof(f)`
and `if not (a < b)` need no integer arithmetic and, at level 2, the negation of an integer comparison disappears.

### Optimizations examined and not applied

| Optimization | Why not |
|--------------|---------|
| Keeping a batch going after a `jz` that is not taken (superblocks) | `FFI_BATCH` runs the steps after a taken `JZ` too, so the runtime would have to stop the batch when a jump is taken (a change of the library, not of the VM). Measured on `tests/bench`: 7.6% fewer VM steps (up to 20% on `bubble` and `recur`), but no change in time. It stays a candidate for a target where a VM instruction is much dearer than a service step |
| Inlining of small routines | The locals of a routine live in a frame of the runtime memory, addressed by (depth, cell); an inlined body needs new cells in the frame of the caller, a reset to undefined at every entry, a new depth for every non-local access and its own `with`/`var`-reference bookkeeping. The saving per call is large but the rewrite touches every location operand; it needs a call-site model of the pending frame (`FNEWS ... STFENTER`, arguments that contain calls) that the IR does not have |
| Tail-call elimination | The frame of the caller would be reused, so a recursion that the reference compiler stops with `Stack overflow` would run forever, and the call-depth analysis of `stackdepth.py` would report a different program |
| Common subexpressions, loop-invariant code, register promotion, dead stores | Every access to a variable checks that the cell is defined (a load of an undefined variable is a run-time error of the Pascal program), and the VM has no `DUP`. Removing or reusing a load changes which programs fail; keeping a value on the VM stack for reuse needs a duplicating service |
| Removal of the index check of `a[i]` in a `for i` loop whose bounds lie inside the array | `AXV`, `LDXV` and `IDX` check the index inside the service; an unchecked form is a new service |
| Superinstructions (`STV`+`LDV`, comparison with a constant, `LDV`+`ADDK`) | Each is a new runtime service; the standard suite is dominated by output, where no fusion applies, and the packer already removes the VM dispatch of the fused steps |
| Constant commutation across a call (`2 * f(x)`) | `operand_start` stops at a call: the operand of the multiplication includes the frame construction (`FNEWS` ... `call`), whose extent needs the pending-frame model above |
| Compaction of the constant tables | The only tables that the optimizer orphans are the three words of a range check that it removed (a table is shared by every use of the same range). Dropping them needs a pass that knows which of the services take a table index, and a mistake there corrupts the program; the saving is a few words per program. The batches, which are the bulk of an image, are written by the code generator after the optimizer and the packer, so they never hold an orphan (identical batches share their bytes) |
| Writing the constant tables in base 128 too | They are `int32` arrays that the services read in place (`pas_table`), so the runner would have to expand them into RAM, which trades flash for the memory that a microcontroller lacks most. They are about 30% of the smallest images and under 10% of the others |
| Tail sharing of batches (a batch that ends like another one points into it) | Measured on the programs of the test suites: 0.7% of the stream, not worth a terminator that every batch would have to carry |
| A shorter header | The 36 bytes are about 1% of an image of a few KB; a varint header would save about 20 bytes and the loader of a port would read it byte by byte |

After optimization, `pack.py` replaces runs of services in a basic block by one `FFI_BATCH`
service whose steps are listed in the stream of the batches of the image (see `docs/runtime-abi.md`); this removes about
90% of the VM steps of the benchmarks. The batches are the largest part of an image, so a step takes a byte for its
service and one or two bytes for its argument (a variable, a small constant, the index of a table, a code address), and
five only for the largest 32-bit values; the default field width of `write` has a code of its own, one byte. On the
programs of the test suites a step takes two and a half bytes on average. Identical batches share their bytes.
`codegen.py` writes the stream once the code addresses are known, so a batch holds the final address of its jump. `call`, `ret`, `retv` and `local` are services as well (`CALLS`, `RETS`, `RETSV`, `LOCAL`), so the VM
never runs a Pascal call. `--emit-ir` shows the IR before packing.

Files of records, arrays, strings and sets support `read(f, x)`, `write(f, x)`, `get`, `put` and
the buffer variable `f^`; the buffer is addressed with `FBADDR`.

Membership in a set constructor with constant members (`ch in ['a'..'z', '_']`) is compiled to
one `INSETC` service, without building the set.
