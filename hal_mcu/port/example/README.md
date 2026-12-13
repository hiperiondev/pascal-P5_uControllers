# Example port: the EX32

A port for a microcontroller that does not exist, written to be read. It answers the questions that come up when a
port is written for a real chip:

- how the registers of a peripheral are declared and used (`example_regs.h`),
- how interrupt handlers reach the HAL (`UART0_IRQHandler`, `TIM_IRQHandler`, the table of `hal_irq_attach`),
- how the contract is met when the chip has less than the HAL offers (the `#else` branches that return
  `HAL_ERR_NOT_SUPPORTED`),
- how peripherals that the chip lacks are provided by an external module (Wi-Fi and Bluetooth over a UART),
- how `hal_nvm` is built on a flash without EEPROM.

## The EX32

A 32-bit core at 48 MHz with 320 KiB of flash and 64 KiB of RAM. Peripherals: 2 UARTs, 1 SPI master, 1 I2C master,
2 GPIO ports (64 pins), an 8-channel 12-bit ADC with temperature, bandgap and battery inputs, 4 PWM channels, a 1 MHz
64-bit time base with 8 compare slots, a 32-line interrupt controller with 4 priority levels, a watchdog with window
and early warning, a flash controller, a random number generator and a system controller (reset cause, sleep modes,
wake sources, 4 retained registers, unique identifier).

Optional peripherals, present when `EXAMPLE_ENABLE_ALL` is defined: DAC, pulse counter, RTC with alarm, DMA, CAN, I2S,
USB device, Wi-Fi, Bluetooth classic, BLE. They stand for the members of the family that have them. Without the
definition the same files compile to the functions of a chip without them.

## Files

| File | Content |
|------|---------|
| `hal_port_config.h` | the capabilities and counts of the chip, and the constants of its memory map |
| `example_regs.h` | the registers of every peripheral, with the bits that the port uses |
| `example_regs.c` | the registers as plain variables, for the build on a computer |
| `example_common.[ch]` | time, interrupt masking, small helpers: read this first |
| `example_at.[ch]` | the text command channel to the external radio module |
| `hal_example_<group>.c` | the definitions of one group; what each file teaches is in its first comment |

Reading order for a first port: `hal_example_gpio.c`, `hal_example_uart.c` (interrupts and buffers),
`hal_example_timer.c`, `hal_example_flash.c`, `hal_example_nvm.c`, `hal_example_sys.c`.

## Build check

```
make -C hal_mcu/port/example check
```

compiles every file twice (`EXAMPLE_HOST_BUILD`, then with `-DEXAMPLE_ENABLE_ALL` too) with `-Werror`, links each
configuration and runs `check_api.py`, which fails if any function declared in `hal_mcu.h` has no definition. The
result cannot be run: `EXAMPLE_HOST_BUILD` replaces the register addresses with variables in memory and nothing
simulates what the hardware would do. For a real chip the register addresses are real and the flag is not set.

## Using it as a starting point for a new chip

1. Copy this directory, rename the files, and replace `example_regs.h` with the register definitions of the chip (or
   include the ones of the vendor).
2. Fill in `hal_port_config.h` from `hal_mcu/hal_port_config_template.h`.
3. Rewrite the groups one at a time. A group can start as the file with all its functions returning
   `HAL_ERR_NOT_SUPPORTED` (the `#else` branches show how) and be filled in when the application needs it.
4. Keep `make check`: it catches a function that was forgotten.
