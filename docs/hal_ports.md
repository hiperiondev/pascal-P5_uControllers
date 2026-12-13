# Ports of the HAL

`hal_mcu/hal_mcu.h` is a hardware abstraction layer for microcontrollers: GPIO, serial buses, timers, storage,
radios and the rest of what a program needs from a chip. The header is the contract; a *port* is an implementation of
it for one platform. The ports live in `hal_mcu/port/`.

## The two ports of the project

| Port | Platform | Use |
|------|----------|-----|
| `dummy` | Linux | run and test programs on a computer; the whole HAL is present |
| `example` | EX32, a fictional chip | the model to copy for a new chip; builds on a computer only to prove compile, link and API coverage |

Their READMEs describe the files, the build and the behaviour: `hal_mcu/port/dummy/README.md` and
`hal_mcu/port/example/README.md`.

## Rules that every port follows

1. **One header selects the port.** `hal_mcu.h` includes `hal_port_config.h`; the include path picks the port.
2. **Everything is declared.** A function stays declared when the platform cannot do it, and the port defines it
   returning `HAL_ERR_NOT_SUPPORTED`. The `HAL_HAS_*` macros tell the application at compile time which functions
   work; the return code tells it at run time.
3. **The groups are independent.** A group (`gpio`, `uart`, `wifi`, `usb_cdc`, ...) is a `.c` file that does not call
   the functions of another group. The few things that groups share are in a support file (`dummy_common`,
   `dummy_chan`, `example_common`). A port can therefore be built with only the groups that the program uses.
4. **A function never fails silently.** An argument that is `NULL` or out of range returns `HAL_ERR_INVALID_ARG`; a
   peripheral used before its init returns `HAL_ERR_INVALID_STATE`; a resource that is taken returns `HAL_ERR_BUSY`.
5. **Interrupt context.** Functions that the header marks ISR-safe may be called from a handler. A callback that the
   header documents as running in interrupt context is called from the handler of the port.

## Writing a port for a new chip

Start from the example port. In order:

1. `hal_port_config.h`: copy `hal_mcu/hal_port_config_template.h`, set the capabilities and counts.
2. The support layer: time base, interrupt masking, the helpers that several groups need.
3. The groups the application uses, simplest first (GPIO, UART, timer, system). The rest can return
   `HAL_ERR_NOT_SUPPORTED` until they are needed.
4. `make check` in the copy: every declared function must be defined.

What a port must decide, and where the example shows one answer:

| Question | See |
|----------|-----|
| Who owns an interrupt line, and how an application attaches to a free one | `hal_example_irq.c` |
| Ring buffers between an interrupt and the application | `hal_example_uart.c` |
| Software timers on hardware compare slots | `hal_example_timer.c` |
| Flash that stalls the CPU while it is written | `hal_example_flash.c` |
| Key-value storage without EEPROM | `hal_example_nvm.c` |
| Reset cause, sleep and wake sources | `hal_example_sys.c` |
| A radio that is an external module | `hal_example_wifi.c`, `hal_example_ble.c`, `hal_example_bt_classic.c` |

## Tests

`make -C hal_mcu/port/dummy test` runs the programs of `hal_mcu/port/dummy/tests/`: one for the groups that touch
the host (storage, clocks, entropy), one for the communication groups, one for the simulated peripherals, one for
the byte channels over a real pseudo terminal and pipes, and one that goes through the chain of resets.
`make -C hal_mcu/port/dummy check-independence` verifies rule 3. `make -C hal_mcu/port/example check` verifies that
the example port compiles in both configurations and defines every function of the contract.

## Using the HAL from Pascal

A Pascal program reaches the HAL through `hal_mcu_ffi/`, which builds a runner linked with the port of your choice:
`make -C hal_mcu_ffi PORT=dummy`. The adapter uses only `hal_mcu.h`, so a new port needs no change there. See
`docs/hal_ffi.md`.
