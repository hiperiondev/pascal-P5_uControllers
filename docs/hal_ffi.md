# The HAL from Pascal: `hal_mcu_ffi`

`hal_mcu_ffi/` lets a Pascal program compiled with p5c call the functions of `hal_mcu/hal_mcu.h`. The calls are
`external` routines (`docs/external.md`): each hardware group of the HAL is one host module of the runner, named
`hal_<group>`, with an include file of declarations.

The adapter is written only against `hal_mcu.h`. It never includes anything of a port, so the same sources serve every
port: the port is chosen when the runner is linked. The VM (`stack_vm/`) and the contract (`hal_mcu.h`) are not changed.

## Building the runner

```
make -C hal_mcu_ffi                  # build/hal_mcu_ffi/runvm_hal, linked with the dummy port (runs on Linux)
make -C hal_mcu_ffi runner64         # build/hal_mcu_ffi/runvm64_hal, for programs compiled with p5c --real64
make -C hal_mcu_ffi PORT=example     # links with the example port (EXAMPLE_HOST_BUILD): proves that it links
make -C hal_mcu_ffi HFI_GROUPS="gpio uart timer sys"   # only these modules are registered
make -C hal_mcu_ffi PORT=myport PORT_DIR=/path/to/port PORT_LIB=/path/to/libhal_myport.a PORT_LDLIBS="-lm"
```

`PORT_DIR` is the directory with the `hal_port_config.h` of the port, and `PORT_LIB` the library (or object files)
that implement it. The runners, the port library of the project and the generator of constants are built in `build/` in the
root of the project (`build/hal_mcu_ffi/`, `build/hal_mcu/port/dummy/`; `BUILD_ROOT=<dir>` changes the root). The runner is built by the Makefile of `runtime/`, which gets the adapter through the variables
`EXTRA_SRC`, `EXTRA_INC`, `EXTRA_CFLAGS`, `EXTRA_LIBS` and `EXTRA_HDR`, and `runtime/runvm.c` calls
`hal_ffi_register()` when it is compiled with `-DPAS_WITH_HAL_FFI`. A runner built without that flag is the plain
runner of the project.

A group that the port leaves out (`HAL_ENABLE_<GROUP>` is 0) or that `HFI_GROUPS` leaves out registers nothing. A
program that calls one of its routines stops at start-up with the run-time error "External routine error".

## Using it in a program

```pascal
program blink(output);
const
{$include 'hal_const.inc'}        { constants of the HAL and of the port, in the const section }
  led = 2;
var
  i, st: integer;
{$include 'hal_gpio.inc'}         { declarations of the module hal_gpio (after the var part) }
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

```
python3 -m p5c blink.pas -I hal_mcu_ffi/include -o blink
build/hal_mcu_ffi/runvm_hal --plain blink.bin blink.map
```

The include files in `hal_mcu_ffi/include` are generated and committed:

| File | Content |
|------|---------|
| `hal_<group>.inc` | the `external` declarations of one module, written by `runvm_hal --emit-inc hal_<group>` |
| `hal_const.inc` | the constants of the HAL for the port that was used to generate it (see below) |

`hal_const.inc` goes inside a `const` section; the `.inc` files of the routines go after the `var` part, like the other
include files of the project. Names are those of the C functions, so the Pascal routine `hal_gpio_write` is
`hal_gpio_write` of `hal_mcu.h`. Pascal ignores case, so the constants are in lower case: `HAL_GPIO_OUTPUT` is
`hal_gpio_output`.

`hal_const.inc` holds the status codes, the enumerations, the bit masks and the numbers that depend on the port:
`hal_uart_count`, `hal_spi_count`, `hal_gpio_port_count`, the `hal_has_*` capabilities, the `hal_enable_*` flags and the
limits (`hal_wifi_ssid_max`, `hal_nvm_key_max`, ...). Generate it again for another port with
`make -C hal_mcu_ffi PORT=myport ... inc`: the generator `gen_const.c` is compiled with the `hal_port_config.h` of the
port. Pins have the same meaning as in C: `hal_pin_none` is -1 and `hal_pin_default` is -2.

## How C types become Pascal types

| In C | In Pascal |
|------|-----------|
| `hal_status_t` result | an `integer` function result: 0 is `hal_ok`, negative values are the `hal_err_*` codes |
| value returned through a pointer | a `var` parameter after the arguments |
| `bool` | `boolean` |
| `uint32_t` | `uint32` (0 to 4294967295): a value of 2^31 or more is not negative; a `var` parameter needs a `uint32` variable |
| `uint8_t`, `uint16_t`, enumerations | `integer` |
| `uint64_t` (`hal_time_us`, `hal_rtc_get_unix`) | two `uint32` words, high word first: `hal_time_us(hi, lo)` |
| `const void *data, size_t len` | `var data: char; n: integer`: the first element of an unpacked `array of char` and the count |
| `void *buf, size_t len` plus the length read | `var buf: char; n: integer; var got: integer` |
| string (`const char *`) | `var s: char; n: integer`, not terminated; at most 95 characters |
| configuration structure | its fields as separate arguments, in the order of the structure |
| object that the HAL keeps in a structure (`hal_spi_dev_t`, `hal_adc_t`, `hal_pwm_t`, `hal_timer_t`, `hal_counter_t`, `hal_onewire_t`, `hal_net_socket_t`) | a handle: an `integer` from 1; 0 is never valid |
| `hal_ipv4_t` | an `integer`: `a * 2^24 + b * 2^16 + c * 2^8 + d` |
| array of samples (`hal_adc_read_burst`) | `var samples: integer`, the first of `count` integers |

A byte is the code of a character, 0 to 255 (`chr` and `ord`). One call moves at most `HFI_BUF_MAX` (1024) bytes; a longer block is
the run-time error "Value out of range". A target with little stack builds the adapters with a smaller `-DHFI_BUF_MAX=<bytes>` (and
`-DHFI_STR_MAX=<characters>` for names and keys). With `p5c --real64` every cell is 64 bits wide and everything above is the
same: the tests run in both widths.

Every parameter, `var` parameter and result that the C prototype declares as `uint32_t` (timeouts, frequencies,
masks, identifiers, counters of events, the elapsed time, the words of a CRC) is a `uint32` in Pascal. An `integer`
expression converts to `uint32` when it is passed by value (a negative value is the run-time error "Value out of
range"), but a `var` argument needs the exact type: declare the variable that receives the value as `uint32`. A
`size_t` count, a pin (`hal_pin_none` is -1), a handle and a packed IPv4 address stay `integer`.

An `integer` argument that the C function takes as `uint8_t` or `uint16_t` (a port, a bus, a channel, a device address, a
register, a TCP port) is checked against that range before the call: a value that does not fit is `hal_err_invalid_arg`,
it is never wrapped to another port or address. The same holds for the fields of a date and time (`hal_rtc_set`,
`hal_rtc_set_alarm`), for the bits of a resolution (`hal_pwm_init`) and for every argument that stands for an
enumeration of the HAL (a mode, a pull, an edge, a parity, a security and so on): a value that is not an enumerator
is `hal_err_invalid_arg`. A handle that is not valid, or a table that is full, is reported as `hal_err_invalid_arg` or `hal_err_no_mem`. The
tables have fixed sizes: 16 GPIO interrupt pins, 32 interrupt vectors, 8 SPI devices, 16 ADC channels, 16 PWM outputs, 8 timers, 8 counters, 4 1-Wire buses, 8
sockets, 4 BLE services of up to 8 characteristics, the events of 8 UART ports, the receive counters of 8 CAN
controllers, 4 I2C slave ports and 32 Wi-Fi scan results. A port of the HAL that has more UART, CAN or I2C ports than
its table holds does not build (`_Static_assert` in the adapter). A SPI device cannot be released while an
asynchronous transfer on it is pending: `hal_spi_dev_deinit` returns `hal_err_busy`.

## Callbacks become polling

Pascal cannot be called from C, so the HAL functions that take a callback are wrapped. The adapter registers its own
callback and the program polls what it collected. A count is read and cleared in one call.

| HAL function | Pascal |
|--------------|--------|
| `hal_gpio_attach_irq(pin, edge, cb, arg)` | `hal_gpio_attach_irq(pin, edge)`, then `hal_gpio_irq_count(pin)` |
| `hal_irq_attach(irq, handler, arg)` | `hal_irq_attach(irq)`, then `hal_irq_count(irq)`; `hal_irq_detach(irq)` |
| `hal_timer_start(t, mode, period, cb, arg)` | `hal_timer_create(h)`, `hal_timer_start(h, mode, period_us)`, `hal_timer_fired(h)` |
| `hal_uart_set_callback(port, cb, arg)` | `hal_uart_enable_events(port)`, then `hal_uart_events(port)`: a bit mask; the value of the bit of each event is `hal_uart_evmask_*`, and `(ev div hal_uart_evmask_rx_ready) mod 2` tells whether it is set |
| `hal_wdt_set_early_warning(lead, cb, arg)` | `hal_wdt_set_early_warning(lead_ms)` before `hal_wdt_init`, then `hal_wdt_warning` |
| `hal_rtc_set_alarm(dt, cb, arg)` | `hal_rtc_set_alarm(...)` or `hal_rtc_set_alarm_in(seconds)`, then `hal_rtc_alarm_fired` |
| `hal_can_set_rx_callback(port, cb, arg)` | `hal_can_enable_rx_count(port)`, then `hal_can_rx_count(port)` |
| `hal_spi_transfer_async(dev, tx, rx, n, cb, arg)` | `hal_spi_transfer_async(h, tx, n)`, poll `hal_spi_async_status(h)` (`hal_err_busy` while it runs), then `hal_spi_async_fetch(h, rx, n)` |
| `hal_dma_memcpy_async(dst, src, n, cb, arg)` | `hal_dma_memcpy_async(src, n)`, poll `hal_dma_async_status`, then `hal_dma_async_fetch(dst, n)` |
| `hal_i2c_slave_init` handlers | received bytes: `hal_i2c_slave_read(port, buf, max, got)`; the answer to a read: `hal_i2c_slave_set_reply(port, data, n)` |
| `hal_wifi_set_event_callback` | queue of events, filled from `hal_wifi_init` on: `while hal_wifi_event_next(ev) do ...` |
| `hal_ble_set_event_callback`, `hal_ble_set_write_callback`, `hal_ble_scan_start` callback | queues, filled from `hal_ble_init` on: `hal_ble_event_next`, `hal_ble_write_next`, `hal_ble_scan_next` |

The callbacks run in the context that the port gives them (an interrupt handler on a chip, a thread on the dummy
port); the adapter shares its counters and queues with the program with the interrupts masked (`hal_irq_save`). A queue
that fills up drops the new entries.

BLE services have no Pascal structure. A service is built in four steps: `hal_ble_svc_begin(uuid16, svc)` (or
`hal_ble_svc_begin128(uuid, svc)`), one `hal_ble_svc_char(uuid16, props, max_len)` for each characteristic, and
`hal_ble_svc_commit`. `hal_ble_char_handle(svc, index)` then gives the handle that `hal_ble_notify` and
`hal_ble_write_next` use. `hal_ble_write_next` stores at most 244 bytes of a written value, but `len` is the length
that the peer wrote, so `len` can be larger than the number of bytes that `data` received.

## Static inline helpers

The inline helpers of `hal_mcu.h` that are useful from Pascal are wrapped too, as ordinary routines of the module of
their group: `hal_gpio_toggle`, `hal_gpio_pulse_in_us`, `hal_uart_putc`, `hal_uart_getc`, `hal_spi_write`,
`hal_spi_read`, `hal_i2c_read_reg`, `hal_i2c_write_reg8`, `hal_i2c_scan`, `hal_adc_read_mv`, `hal_adc_read_avg`,
`hal_pwm_set_percent`, `hal_pwm_set_pulse_us`, `hal_pwm_tone`, `hal_millis`, `hal_wdt_start`, `hal_nvm_get_i32`,
`hal_nvm_set_i32`, `hal_nvm_get_str`, `hal_nvm_set_str`, `hal_rtc_get_unix`, `hal_rtc_set_unix`,
`hal_rtc_set_alarm_in`, `hal_rng_u32`, `hal_onewire_read_byte`, `hal_onewire_write_byte`, `hal_status_str` and the CRC
functions. The others have no Pascal routine: the conversions of dates (`hal_datetime_to_unix`,
`hal_datetime_from_unix`, `hal_days_in_month`), the IPv4 test, the UUID constructor, which have no use without the
structures they work on, and `hal_gpio_init`, `hal_gpio_shift_in`, `hal_gpio_shift_out`, `hal_uart_puts`,
`hal_time_ms` (a 64-bit value), `hal_timeout_expired_ms` and `hal_bit_field_mask`.

## Modules

| Module | Group | Routines |
|--------|-------|----------|
| `hal_gpio` | GPIO | 14 |
| `hal_uart` | UART | 17 |
| `hal_spi` | SPI | 15 |
| `hal_i2c` | I2C | 14 |
| `hal_adc` | ADC | 11 |
| `hal_dac` | DAC | 3 |
| `hal_pwm` | PWM | 12 |
| `hal_timer` | TIMER, time and delays | 9 |
| `hal_counter` | COUNTER | 4 |
| `hal_irq` | IRQ | 10 |
| `hal_wdt` | WDT | 7 |
| `hal_nvm` | NVM | 12 |
| `hal_flash` | FLASH | 4 |
| `hal_rtc` | RTC | 11 |
| `hal_can` | CAN | 11 |
| `hal_rng` | RNG | 2 |
| `hal_i2s` | I2S | 4 |
| `hal_usb_cdc` | USB CDC | 6 |
| `hal_dma` | DMA | 4 |
| `hal_onewire` | ONEWIRE | 7 |
| `hal_wifi` | WIFI | 12 |
| `hal_net` | NET | 12 |
| `hal_ble` | BLE | 19 |
| `hal_bt` | BT_CLASSIC (SPP) | 6 |
| `hal_sys` | SYS, CRC, bit operations and status texts | 37 |

The module of the Bluetooth serial profile is `hal_bt`; time, delays and timers are in `hal_timer`, and `hal_sys` also
has the CRC functions, `hal_status_str` and the bit operations.

### Bit operations

Pascal-P5 has no bitwise operators on integers, so `hal_sys` offers the bit helpers of `hal_mcu.h` as routines on 32-bit
words: `hal_bit_and`, `hal_bit_or`, `hal_bit_xor`, `hal_bit_not`, `hal_bit_shl`, `hal_bit_shr` (logical), `hal_bit_sar`
(arithmetic), `hal_bit_rol`, `hal_bit_ror`, `hal_bit_test` (returns a boolean), `hal_bit_set`, `hal_bit_clear`,
`hal_bit_toggle`, `hal_bit_extract`, `hal_bit_insert` and `hal_bit_count`. They are functions of the C helpers, so they
do not depend on the port and cannot fail. A shift count of 32 or more gives 0 (`hal_bit_sar` gives all ones or 0 from the
sign bit), a rotation is taken modulo 32, and a bit index of 32 or more changes nothing. The words are `uint32` values,
so a word with bit 31 set is a value of 2147483648 or more. As with every function, the result is
assigned: `x := hal_bit_and(x, 255);` with `x: uint32`. `hal_mcu_ffi/tests/programs/hal_bits.pas` shows each one.

## Ports and tests

The adapter does not know which port it runs on, but a program can: `hal_const.inc` carries the counts and the
`hal_has_*` capabilities of the port it was generated for, and every function answers `hal_err_not_supported` where the
port cannot do it, as in C.

`make -C hal_mcu_ffi test` builds the runners and runs the Pascal programs of `hal_mcu_ffi/tests/programs/` with the
dummy port, in 32-bit and 64-bit builds. They cover every group, the kinds of argument, the polling of
callbacks and the two run-time errors (a block that is too long, a module that the runner lacks). The
expected output of a program is its `.out` file. The programs rely on the simulated values of the dummy port, so they
check the adapter, not other ports. `make -C hal_mcu_ffi check-inc` verifies that the committed include files are what
the runner emits, and `make -C hal_mcu_ffi check-ports` builds the runner against the dummy port and the example port.
