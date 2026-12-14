# Groups of runtime services

ISO 7185 predefines routines that are not part of the core of the language. In this project every one of them is a
runtime service (a foreign function of the VM, `CALL_FOREIGN`), and the services are grouped by functionality. A
program needs a group only when its code calls a service of that group. `p5c` records which groups a program needs in
the header of the image, and `runvm` binds only those groups. A runner can also be built without the groups that its
programs never use, so their code and data are not part of the executable.

The core is not a group, every program has it: variables, frames, range checks, integer arithmetic (`+ - * div mod`),
sets, calls and returns, packed code, and external routines.

## The groups

| Group | Identifier | Services | Predefined routines and operations |
|-------|-----------|----------|-------------------------------------|
| `math` | 0 | `SQRT SIN COS EXP LN ARCTAN` | `sqrt`, `sin`, `cos`, `exp`, `ln`, `arctan` |
| `real` | 1 | `TOREAL UTOREAL LTOREAL TRUNC ROUND RDIV RCONST RADD RSUB RMUL NEGR RELR ABSR SQRR` | the type `real`: `trunc`, `round`, `/`, real constants, `+ - *` and comparison of reals, `abs` and `sqr` of a real, the conversion of an integer, `uint32` or 64-bit integer operand to real |
| `arith` | 2 | `ABSI SQRI ODD UADD USUB UMUL UDIV UMOD USQR UCMP LCONST LADD LSUB LMUL LDIV LMOD LNEG LABS LSQR LCMP LODD LCONV` | `abs` and `sqr` of an integer, `odd`, the checked arithmetic and the comparison of `uint32`, and the constants, arithmetic, comparison and conversions of `int64_t` and `uint64_t` (64-bit mode only) |
| `ordinal` | 3 | `CHR SUCC PRED` | `chr`, `succ`, `pred`, with their range checks (`ord` is the identity: it needs no service) |
| `heap` | 4 | `NEW NEWT DISPOSE DISPT` | `new(p)`, `new(p, c1, ...)`, `dispose(p)`, `dispose(p, c1, ...)`, with the merging, splitting and reuse of disposed blocks and the check of variant tags |
| `pack` | 5 | `PACK UNPACK` | `pack`, `unpack` |
| `file` | 6 | `FINIT STDFILE EXTFILE RESET REWRITE GET PUT EOF FBGET FBSET FBADDR FBREF FILEPUT FILEGET` | file objects: `reset`, `rewrite`, `get`, `put`, `eof`, the buffer variable `f^`, typed files (`file of T`), the standard files and files bound to host files |
| `text` | 7 | `EOLN PAGE WR_INT WR_UINT WR_CHAR WR_BOOL WR_STR WR_ARR WR_NL RD_INT RD_UINT RD_CHAR RD_LN WR_LONG RD_LONG` | `read`, `readln`, `write`, `writeln`, `page`, `eoln` on integers, `uint32`, 64-bit integers, characters, booleans, strings and packed arrays of characters |
| `realio` | 8 | `WR_REAL RD_REAL` | the real format of `write` (`x:w:f`, floating point) and `read` of a real |

`text` uses the code of `file`, and `realio` the one of `text`. The groups that a group uses are added to the set that
the compiler records, so a program that writes a real declares `file`, `text` and `realio`.

`realio` is the part of the real support that needs a text file. It is a group of its own so that a program that
computes with reals and never reads or writes one does not carry the formatting and the parsing of reals, and a
program that writes text never carries them either. A real needs `real` only when the program calls one of its
services: `read(x); write(x:8:2)` needs `realio`, `text` and `file`, and no `real`.

What the compiler counts is the code that it generates, after the optimizer and the packer. A construction can bring in
a group that its source does not name: the optimizer turns `x * x` of a variable into `SQRI`, so such a program needs
`arith`, and the conversion between `integer` and `uint32` is a range check of the core. The services of the 64-bit integers are
in the runner only when it is built with `PAS_REAL64`; the others of the group answer `TRAP_GROUP`.

## Where the groups are defined

`ffi_pascal/ffi_abi.h` is the contract. It has `enum pas_group` (the identifier of a group is its bit in the mask),
`PAS_GRP_<NAME>_SERVICES` (the services of the group) and `PAS_GRP_<NAME>_REQUIRES` (the groups it uses). The compiler
reads these definitions (`p5c/vmisa.py`: `GROUP_ID`, `GROUP_SERVICES`, `GROUP_REQUIRES`, `group_mask`), and the runtime
builds its tables from them, so a service belongs to the same group on both sides.

| File | Content |
|------|---------|
| `ffi_pascal/pas_group.h`, `pas_group.c` | the registry: the groups built into the runtime, the binding of the groups of a program, the route of every service |
| `ffi_pascal/grp_math.c`, `grp_real.c`, `grp_arith.c`, `grp_ordinal.c`, `grp_pack.c` | one group each |
| `ffi_pascal/grp_heap.c` | `heap`, with the disposed blocks and the variant tags that it keeps |
| `ffi_pascal/pas_file.h`, `pas_file.c` | `file`, the table of file objects |
| `ffi_pascal/pas_text.c` | `text` |
| `ffi_pascal/grp_realio.c` | `realio` |
| `ffi_pascal/ffi_pascal.c` | the core; it also owns the arena that the runtime allocates the buffer variables of files from (`pas_arena_alloc`) |

## What the compiler does

`codegen.py` collects the services that the final code calls (the ones inside an `FFI_BATCH` included), turns them into
the set of groups and writes it in the image header (`image_bytes`). `p5c` prints the set at the end of a compilation
and stores it in `<base>.report.json` under `groups`:

```
Service groups of the runtime that the program needs: file, text, realio
Program image: 1204 bytes (header 36, code 322, batches 618, tables 228, strings 0)
```

`-q` turns the message off.

## What the runtime does

`ffi_pascal_init()` closes the set of the image over `PAS_GRP_<NAME>_REQUIRES`, routes the services of those groups to
the group (`pas_group_route[]`), and runs the initialisation of each group (the file table, the free blocks of the heap).
The core dispatches the services that it implements itself; any other service goes through the route table. A service
whose group the image does not declare raises the run-time error `Service group not declared` (`TRAP_GROUP`). The groups
shut down in the reverse order when the program ends.

`runvm` reads the set from the header before it runs anything, and refuses an image that needs a group that this
runner was built without (exit status 2):

```
runvm: prog.bin needs the service groups heap pack, which this runner was built without (rebuild it with `make -C runtime PAS_GROUPS="..."`)
```

## Building a runner with fewer groups

```sh
make -C runtime PAS_GROUPS="file text"                       # only the writing and reading of text
make -C runtime PAS_GROUPS="math real realio file text"      # reals and text, without heap, pack and the integer functions
```

`PAS_GROUPS` lists the groups of the runner (default: all of them). The groups that are left out are compiled with
`-DPAS_WITH_<NAME>=0`, which removes their code and their data. `text` needs `file`, and `realio` needs `text`; the
build stops with an error otherwise. Without `file` no program can use `input` or `output`, so `PAS_GROUPS=""` builds a
runner for programs that do no input or output at all.

## Tests

`python3 tests/groups.py [--real64] [-j N]` compiles the valid programs of `standard_tests/`, `tests/extra/` and
`tests/bench/`, builds a runner with exactly the groups of each distinct set (19 sets for the 127 programs), and checks
that every program behaves there as on the full runner. It then builds, for each group, a runner without it, and checks
that the runner refuses the programs that need the group and names it. `tests/unit.py` (`GroupTests`) checks the
contract between the header and the compiler, the group of each predefined routine, the closure over the groups a group
uses, the header and the report of an image, and the run-time error for a group that the image does not declare.
