# Run-time ABI

`ffi_pascal/ffi_abi.h` defines every service (`enum ffi_fn`) and trap (`enum ffi_trap`) with its
stack effect. The compiler reads the numbers from that header (`p5c/vmisa.py`), so both sides
always agree. A service is called with `CALL_FOREIGN fn,arg,0`. A service that produces a value
pushes it on the VM stack itself (`pas_push_int`, `pas_push_bool`, `pas_push_real` in `pas_rt.h`),
so no `GET_RETVAL` follows the call. The value returned by `ffi_pascal_call` is a constant empty
value that the VM stores in `ret_val`; the IR instruction `retval` still emits `GET_RETVAL`.

The services of the predefined routines that are not part of the core of the language are split into groups, which a
program needs only when it calls one of their services (see `docs/groups.md`): `math`, `real`, `arith`, `ordinal`,
`heap`, `pack`, `file`, `text` and `realio`. `ffi_abi.h` lists the services of each group. A service of a group that the
image does not declare raises `TRAP_GROUP`.

Kinds of service: memory access and frames (`LDV`, `STV`, `FNEW`, `FENTER`, `FLEAVE`, `STF`, `STFC`,
`STFV`, ...), checks (`CHK`, `TRAP`, `VCHK`, `VWCHK`, `TAGSET`), arithmetic with overflow
detection, reals, sets, heap (`NEW`, `NEWT`, `DISPOSE`, `DISPT`), files (`RESET`, `REWRITE`,
`GET`, `PUT`, `FBGET`, `FBSET`, `FBADDR`, `FBREF`, `EOF`, `EOLN`, `PAGE`), text input/output and
`PACK`/`UNPACK`.

Services for procedural parameters, non-local jumps and fused operations:

| Service | Purpose |
|---------|---------|
| `FNEWP` | allocate the frame of a routine called through a formal parameter (size from a table) |
| `GOTOX` | `goto` to a label of an enclosing routine (`depth << 24 | code address`) |
| `STRCMP` | relational comparison of strings (table: length, relation, literal indices) |
| `AXV`, `LDXV` | address / load of an element of a directly addressed array with index check |
| `FORNEXT` | step and test of a `for` loop control variable |
| `UNDEFV` | mark a variable undefined (control variable after a `for` loop) |
| `ADDK`, `SUBK`, `MULK`, `DIVK`, `MODK` | checked arithmetic with the constant operand in the argument |
| `INCV` | add a constant to a variable (table: location, constant) |

`TAGSET`, `NEWT` and `DISPT` tables carry, for each tag, the offset, the value and the variant it
selects, so that a change of variant is checked by variant instead of by tag value.

Unsigned services (`UADD`, `USUB`, `UMUL`, `UDIV`, `UMOD`, `USQR`, `UCMP`, `UTOREAL`, `WR_UINT`, `RD_UINT`, numbered 143
to 152) work on the type `uint32`, whose value is the bit pattern of a 32-bit cell read as unsigned. The arithmetic
services trap with `TRAP_OVERFLOW` when the result leaves 0..4294967295 and with the division traps for a zero divisor.
`UCMP` takes the relation (0 to 5, in the order of `ICMP`) as its argument and pushes a boolean. `UADD`, `USUB`, `UMUL`,
`UDIV`, `UMOD`, `USQR` and `UCMP` are in the group `arith`, `UTOREAL` in `real`, `WR_UINT` and `RD_UINT` in `text`.

The services of the 64-bit integers `int64_t` and `uint64_t` (numbered 153 to 167) exist only in a runner built with
`PAS_REAL64`; `p5c` emits them only with `--real64`, and another runner answers them with `TRAP_GROUP`. A 64-bit value
travels on the stack as a FLOAT slot that holds its 64 bits, as a 64-bit real does, and a memory cell holds the same bits
(`pas_slot_bits()` and `pas_push_bits()` move them between the two without converting the value; `pas_pop_i64()` and
`pas_push_i64()` read and write an integer). The argument `unsigned` of a service is 0 for `int64_t` and 1 for `uint64_t`.

| Service | Number | Stack effect and meaning |
|---------|--------|--------------------------|
| `LCONST` | 153 | `( -- v )`: the argument is a table entry with the low and the high word of the constant |
| `LADD LSUB LMUL` | 154 to 156 | `( a b -- r )`; `TRAP_OVERFLOW` when the result does not fit the type |
| `LDIV LMOD` | 157, 158 | `( a b -- r )`; `LDIV` truncates toward zero and traps with `TRAP_ZERODIV` and, for `INT64_MIN div -1`, `TRAP_OVERFLOW`; `LMOD` is never negative and traps with `TRAP_MODDIV` when the divisor is not positive |
| `LNEG LABS` | 159, 160 | `( a -- r )` on `int64_t`; `TRAP_OVERFLOW` for `INT64_MIN` |
| `LSQR` | 161 | `( a -- a*a )`; `TRAP_OVERFLOW` when it does not fit |
| `LCMP` | 162 | `( a b -- BOOL )`; the argument is the relation (0 to 5, in the order of `ICMP`) plus 8 for the unsigned order |
| `LODD` | 163 | `( a -- INT )` |
| `LCONV` | 164 | `( v -- w )`; the argument is `source kind * 4 + target kind`, a kind being 0 `integer`, 1 `uint32`, 2 `int64_t`, 3 `uint64_t`; `TRAP_RANGE` when `w` does not exist in the target type (the range of `integer` is `-maxint..maxint`) |
| `LTOREAL` | 165 | `( a -- r )`, group `real` |
| `WR_LONG` | 166 | `( f v w -- )`, group `text`; the default width is 20 |
| `RD_LONG` | 167 | `( f -- v )`, group `text`; `TRAP_BADINT` without digits, `TRAP_READRANGE` when the value does not fit (`uint64_t` accepts no sign) |

All of them except `LTOREAL`, `WR_LONG` and `RD_LONG` are in the group `arith`.

Ordinal services: `CHR` (range 0..255), `SUCC` and `PRED` (the argument is a table entry `lo, hi`; `lo > hi` means that
the result has no range to check). They are in the group `ordinal`.

New services: `RADD`, `RSUB`, `RMUL` and `RCONST` (real arithmetic and constants; the
table of `RCONST` holds the bits of the real: one word for a 32-bit float, the low and the high word for a 64-bit double), `EXTFILE` (bind a file to a host
file), `FNEWS` and `STFENTER` (the fused forms of `SLINK`+`FNEW` and `STF`+`FENTER`), `INSETC`
(membership in constant ranges), `SETOPT` (run-time options) and `WITHRESET` (release the `with`
records that a `goto` left). `FBADDR` is dispatched like the other file services.

Reference tracking for the checks of ISO 7185: VAR parameters (`STFV`, only with option `i`,
see `SETOPT`) and `with` records (`WITHREF`, `WITHEND`, `WITHRESET`) register the cells they refer to;
changing a tag, assigning a variant field, disposing of a block or passing a file buffer while such a reference is live traps with
the message of the reference interpreter. Records allocated with explicit tags (`NEWT`) are
remembered so that `DISPT`, tag assignment and whole-record copies can be checked.

## External routines

| Service | Purpose |
|---------|---------|
| `XCALL` | call the host function that a table entry names; the stack effect (arguments popped, result pushed) comes from the entry |
| `XIMPORT` | bind that host function before the program runs; `TRAP_EXTERNAL` when it is not registered |

The table entry is (module string index, symbol string index, number of arguments, 1 for a function). The host
functions are registered by name in `ffi_pascal/pas_ext.h`; see `docs/external.md`. `XCALL` is packed into `FFI_BATCH`
like the other services that can trap. An entry that wraps a VM function with real arguments carries a signature; with 64-bit reals the runtime converts those arguments to 32-bit FLOAT values before the call (a 32-bit real already is one). `TRAP_EXTERNAL` also reports a host function whose effect on the stack differs
from its declaration.

## Temporary sets

A set that is being evaluated travels on the VM stack as the handle of a slot of a pool of temporary sets. A
service that creates a set (`SETEMPTY`, `SETLD`, `SETUNION`, `SETINTER`, `SETDIFF`) takes a free slot and the service
that consumes it (the binary operations, `SETIN`, the comparisons, `SETST`, `SETSTF`) gives the slot back; `SETADD`,
`SETRANGE` and `SETCHK` leave the handle on the stack. A slot stays reserved until its set is consumed, so a set that
waits on the stack while a called routine builds hundreds of sets of its own (`[1, 2, f(x)]`) keeps its contents. The
pool grows on demand. The checking runner (`-DPAS_CHECK_EFFECTS`) stops when a handle is used after it was released.
A `goto` that leaves a routine in the middle of such an expression abandons the handles that were on the stack; they
stay reserved until the program ends.

## Output formats

`WR_REAL` computes at most 1100 fraction digits (a double has at most 1074 significant ones, a float at most 149) and writes any further
digit that `write(x:w:f)` asks for as a zero, so the width and the fraction can be as large as an `integer`. `WR_ARR`
writes a packed array of characters of any length. A real is written from the exact value of the float (or double), so with 32-bit reals the digits beyond the seventh significant one
show the rounding of the float. `read` of a real keeps every digit of the text and rounds it once, to the nearest float (nearest double with 64-bit reals).

## Limits that the runner enforces

The VM does not check the depth of its value stack, so `runvm` stops a program with the run-time error `Stack overflow`
when no free slot remains after an instruction, and a batch does the same after each of its steps: one slot always stays
free and no push ever writes outside the stack (see `docs/vm-findings.md`). `p5c` reports the sizes that a program needs
(`docs/compiler.md`, "VM resources"); build the runner with `make -C runtime STACK_SIZE=<slots> CALL_DEPTH=<frames> MEM_CELLS=<cells>` (`p5c` also reports `PAS_MEM_CELLS`, the cells of Pascal memory that the frames need; `runvm --stats` prints the cells that a run used in frames and in the heap). The frame records and the return records of the runtime are arrays of `VM_THREAD_MAX_CALL_DEPTH` entries. The loader of `runvm` checks the version and every length of an image against the size of
the file, and refuses (status 2) an image whose main frame does not fit in the program memory. The tables that the
runtime keeps for `with` records, `VAR` references, heap blocks and sets grow on demand; when the host has no memory
left the process ends with status 2 and the message `*** Runtime error: host memory exhausted`.

## Packed services (`FFI_BATCH`)

At `-O1` and above, `p5c/pack.py` groups the consecutive services of a basic block, together with the
jump that ends it, into one `FFI_BATCH` call. Its argument is the byte offset of the batch in the *stream of the batches*
of the image, which holds the number of steps followed by the steps, and which the runtime runs in a loop. Every number
of the stream is written in base 128, least significant group first, a byte with its high bit set announcing another
one. A step is the number of its service (one byte; no service number exceeds 255) and its argument as a *code*: the
code 0 stands for `INT_MIN` (the default width of `write`, the most common constant that needs 32 bits) and any other code
`c` stands for the zigzag number `c - 1` (`(z >> 1) ^ -(z & 1)`), so that a small number of either sign, a variable, the
index of a table or a code address below 8192 takes one or two bytes and only the largest 32-bit values take five
(`vmisa.encode_batch` and `decode_batch` are the two directions of the format). The code generator writes the stream once
the addresses of the labels are known, and a batch that is identical to one already in the stream shares its bytes. The loop
stops when a step raises a trap. A
batch may span several source lines: the code generator records the line of every step in the `.map` file, and the
runtime reports the line of the step that trapped (`ffi_pascal_trap_step`). A step that cannot trap (`NEVER_TRAP`)
takes the line of the nearest trapping step, so the stack check after it reports the same line as the reference.
A batch ends after a jump, a call or a return.

Micro-services that exist for the packer:

| Service | Purpose |
|---------|---------|
| `PUSHK` | push a constant |
| `ICMP` | integer comparison; the argument selects the relation |
| `IAND`, `IOR` | bitwise and / or of two booleans |
| `BNOT`, `LNOT` | boolean negation / `1 - x` |
| `JZ` | pop an integer; jump to the argument if it is zero |
| `JMP` | jump to the argument |
| `RETVAL` | push the value stored in `ret_val` |
| `LOCAL` | push local number `arg` of the running routine |
| `CALLS` | call the routine at the address in the low 24 bits of the argument; the high 8 bits are its number of locals |
| `RETS`, `RETSV` | return from a procedure / from a function (the value is the result that `RETVAL` pushes) |

## Calls

The VM never runs a Pascal call. `CALLS` pushes a record (return address, base of the VM stack of the caller, number of
locals) on a stack that the runtime keeps, sets the base of the callee to the current top of the VM stack and jumps to
the routine. `RETS` and `RETSV` drop what the routine left on the VM stack and its locals, pop the record and continue
after the call. `GOTOX` pops the records of the routines it leaves and gives back the frames that the calls in progress had
reserved for calls that were not entered yet (a call whose arguments are still being evaluated). A program image is limited to 16 MiB of code,
because a code address shares its 32-bit argument with the number of locals. The depth of the call chain is bounded by
`frame_alloc`, which reports a stack overflow, and by the record stack (`TRAP_STACK`).

`-O0` emits no batches. Building the runner with `-DPAS_CHECK_EFFECTS` compares the real stack
depth change of every service and micro-step with `FFI_EFFECT` (see `tests/abi_check.py`).

## Image format

Little endian: `"P5VM"`, version (5), code length, number of tables, number of strings, size of
the main frame, number of bits of a real (32 or 64), the set of the groups of services that the code uses (bit `g` for
the group of identifier `g` of `enum pas_group`), length of the stream of the batches, then the code, the stream of the
batches (see "Packed services"), the int32 tables and the strings (length in base 128 + bytes); the header is 36 bytes.
The loader refuses an image whose width of real differs from the one of the runner (`runvm` has 32 bits, `runvm64` has 64 bits)
and an image that declares a group that the runner was built without.
The `.map` file starts with the line `# source <absolute path of the Pascal source>` followed by lines `pc line`, or `pc:step line` for a step of a batch that lies on another line than the previous one.
