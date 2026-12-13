# hal_mcu_ffi

The HAL of the project (`hal_mcu/hal_mcu.h`) as `external` routines of Pascal. A program compiled with p5c calls
`hal_gpio_write`, `hal_uart_read`, `hal_wifi_connect` and the rest of the HAL (189 primitive functions of `hal_mcu.h` plus its helpers, 263 Pascal routines in all, among them the `hal_bit_*` bit operations), whatever the port
that the runner is linked with. The full description is in `docs/hal_ffi.md`; this file is a map of the directory.

## Quick start

```
make -C hal_mcu_ffi                       # build/hal_mcu_ffi/runvm_hal, with the dummy port (Linux)
python3 -m p5c prog.pas -I hal_mcu_ffi/include -o prog
build/hal_mcu_ffi/runvm_hal --plain prog.bin prog.map
```

A program puts `{$include 'hal_const.inc'}` in its `const` section and `{$include 'hal_gpio.inc'}` (and the include
files of the other groups it uses) after its `var` part.

## Files

| File | Content |
|------|---------|
| `hal_ffi.[ch]` | `hal_ffi_register()`, called by the runner: registers the module of every group that is built |
| `hfi.[ch]` | support layer: access to the Pascal memory, handle tables, event counters, queues and rings |
| `hfi_<group>.c` | the module `hal_<group>` of one hardware group (`hfi_bt_classic.c` is the module `hal_bt`) |
| `gen_const.c` | prints `include/hal_const.inc` for the port it is compiled against |
| `include/` | `hal_<group>.inc` (declarations written by `runvm_hal --emit-inc`) and `hal_const.inc` |
| `Makefile` | builds the runners for a port, regenerates and checks the include files, runs the tests |
| `tests/` | `run_tests.py` and the Pascal programs in `tests/programs/` with their expected output |

## Targets

| Command | Result |
|---------|--------|
| `make` / `make runner64` | `build/hal_mcu_ffi/runvm_hal` / `build/hal_mcu_ffi/runvm64_hal` (the second one runs programs compiled with `--real64`) |
| `make PORT=example` | links with the example port; it proves independence of the port, the result does not drive hardware |
| `make PORT=name PORT_DIR=... PORT_LIB=... PORT_LDLIBS=...` | links with a port of your own |
| `make HFI_GROUPS="gpio uart sys"` | only the listed groups are registered |
| `make inc` | regenerates `include/` from the runner and the port |
| `make check-inc` | fails if the committed `include/` differs from what the runner emits |
| `make test` | compiles and runs the Pascal tests in 32-bit and 64-bit builds |
| `make check-ports` | builds the runner against the dummy port and the example port |

The results of every target go to `build/hal_mcu_ffi/` in the root of the project (`BUILD_ROOT=<dir>` moves the whole
`build/` tree), never to this directory.

## Rules

- The adapter includes `hal_mcu.h` and nothing of any port, and it calls only functions that `hal_mcu.h` declares.
- One module is one group of the HAL, and `hfi_<group>.c` is compiled only when `HAL_ENABLE_<GROUP>` and
  `HFI_WITH_<GROUP>` are 1. The modules do not call each other.
- Nothing outside this directory depends on it. `runtime/runvm.c` and `runtime/Makefile` only have the hooks that let a
  runner be built with extra host modules; the VM is not touched.
