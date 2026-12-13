# Dummy port (Linux)

Implementation of the whole HAL for a Linux host. A program written for the HAL runs on a computer, with no board,
and the same binary logic can later be rebuilt with the port of a real chip.

The port follows one rule. A group that has a counterpart in the operating system uses it:

| Group | Backed by |
|-------|-----------|
| UART, USB CDC | stdio, a pseudo terminal (the path is printed on stderr), an internal loop or a device file such as `/dev/ttyUSB0` |
| NET | BSD sockets |
| NVM, FLASH | files in the data directory |
| RTC, TIMER, SYS (time, UID, sizes) | the host clocks and the machine identity |
| RNG | `getrandom` |
| DMA | a copy in another thread |
| WIFI | the addresses of a host network interface, plus a simulated list of networks |

A group that only exists inside a microcontroller is simulated with values that correspond to the real function:
GPIO, ADC, DAC, PWM, SPI, I2C, CAN, I2S, 1-Wire (two DS18B20 temperature sensors), BLE, Bluetooth SPP, pulse
counter, interrupts, watchdog. The simulation can be driven from a test or a program with the functions of
`hal_dummy.h` (inject a received byte, set the voltage of an ADC pin, connect a BLE central, ...).

## Files

- `hal_port_config.h`: capabilities of the port. Everything is present: 64 pins in two GPIO ports, 4 UARTs, 2 SPI,
  2 I2C, 2 CAN, 1 I2S, 16 ADC channels, 3 flash regions, 16 retained words, 8 interrupt priority levels.
- `hal_dummy_<group>.c`: one file per group. Each file needs only `dummy_common` and, for the byte channels,
  `dummy_chan`. `make check-independence` verifies that no group calls a function of another group.
- `dummy_common.[ch]`: monotonic time base, emulation of the interrupt context, simulated reset and retained words, registry of wake-up sources, data directory, tracing.
- `dummy_chan.[ch]`: the byte channel used by the UART and USB CDC groups.
- `hal_dummy.h`: the simulation interface, documented function by function.
- `tests/`: the test programs.

## Build

```
make -C hal_mcu/port/dummy                         # build/hal_mcu/port/dummy/libhal_dummy.a (build/ in the project root)
make -C hal_mcu/port/dummy GROUPS="gpio uart sys"  # only the listed groups
make -C hal_mcu/port/dummy test                    # build and run the tests
make -C hal_mcu/port/dummy check-independence      # no group uses another group
```

An application is compiled with `-I hal_mcu/port/dummy -I hal_mcu`, linked with `libhal_dummy.a` and with
`-pthread -lm`.

## Environment variables

| Variable | Meaning |
|----------|---------|
| `HAL_DUMMY_DIR` | data directory of the NVM and flash files (default `$HOME/.hal_dummy`) |
| `HAL_DUMMY_TRACE` | `all` or a comma separated list of groups (`gpio,pwm`) to trace on stderr |
| `HAL_DUMMY_RESET` | `restart` (default) re-executes the program on a reset; `exit` ends it |
| `HAL_DUMMY_UART0` .. `HAL_DUMMY_UART3` | backend of a UART: `stdio`, `pty`, `loop` or a device path |
| `HAL_DUMMY_USB_CDC` | backend of the USB CDC device: `pty` (default), `stdio`, `loop` or a path |
| `HAL_DUMMY_WIFI_IFACE` | host network interface that provides the Wi-Fi addresses |
| `HAL_DUMMY_WIFI_SSID` | SSID of one more simulated network in the scan results |
| `HAL_DUMMY_BT_SPP` | `echo` (default) simulates a paired host that echoes the data; `none` leaves it to the program |
| `HAL_DUMMY_I2S_OUT` | file that receives the samples written to the I2S transmitter |

## Behaviour worth knowing

- **Reset.** `hal_system_reset`, a watchdog expiry and a wake-up from deep sleep re-execute the program image. The
  reset cause and the retained words are handed to the new image through the environment, so the application sees
  what it would see on a chip. With `HAL_DUMMY_RESET=exit` the program ends instead.
- **Sleep.** `HAL_SLEEP_IDLE` returns after about a millisecond. `HAL_SLEEP_DEEP` and `HAL_SLEEP_HIBERNATE` without a
  wake pin or timer return `HAL_ERR_INVALID_STATE`, so that the process does not block forever.
- **Interrupt context.** Callbacks that the HAL documents as running in interrupt context run under a global lock,
  and `hal_in_isr` returns true inside them, so code written for an interrupt handler behaves the same here.
  `hal_irq_save` takes the same lock, which gives the same mutual exclusion as masking interrupts on a chip.
- **Pins.** Pin `n` is the number `n`; GPIO port `p` covers pins `p * 32` to `p * 32 + 31`; ADC channel `k` is pin `k`.
- **Flash.** Region 0 is the data zone, region 1 an application slot and region 2 a read-only bootloader area. A
  write can only clear bits and is verified, as on a real flash.
- **CAN.** All controllers share one virtual bus that has an acknowledging node, so a lone controller can send in
  normal mode. A frame that nobody acknowledges adds to the error counters and ends in error passive and bus-off.
