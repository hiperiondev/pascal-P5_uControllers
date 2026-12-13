# Ports of the HAL

`hal_mcu/hal_mcu.h` is the contract between an application and a microcontroller. A *port* is the code that
fulfils the contract for one platform. This directory holds the ports that come with the project:

| Directory | Platform | Purpose |
|-----------|----------|---------|
| `dummy/` | Linux (POSIX) | runs the whole HAL on a computer: real operating-system services where the operating system has the function, simulated hardware where only a microcontroller has it. Used to develop and test applications without a board. |
| `example/` | EX32, a fictional microcontroller | shows how a port for a real chip is written: registers, interrupts, what to do for a missing peripheral. It builds on a computer only to prove that it compiles, links and covers the whole API. |

See `docs/hal_ports.md` for the rules that every port follows and for the steps to write a new one.

## Selecting a port

`hal_mcu.h` includes `"hal_port_config.h"`. The file that is found is the one of the port, so the port is selected
with the include path of the compiler:

```
cc -I hal_mcu/port/dummy -I hal_mcu app.c build/hal_mcu/port/dummy/libhal_dummy.a -pthread -lm
```

The application includes only `hal_mcu.h`. Nothing outside the port directory includes a header of the port, except
the optional simulation interface of the dummy port (`hal_dummy.h`).

## Contents of a port

| File | Content |
|------|---------|
| `hal_port_config.h` | the capabilities (`HAL_HAS_*`), the counts (`HAL_UART_COUNT`, ...) and the limits of the platform. `hal_mcu/hal_port_config_template.h` is the starting point. |
| one `.c` file per hardware group | the definitions of the functions of that group (`hal_<group>_*`). The groups do not call each other, so a port can leave a group out when the application does not use it. |

## The rule for a missing capability

A function of the contract is always declared. When the platform cannot do what the function does
(`HAL_HAS_x` is 0), the port still defines it and returns `HAL_ERR_NOT_SUPPORTED`. The `static inline` helpers of the
header need no porting.
