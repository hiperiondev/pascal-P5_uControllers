/**
 * @file hal_ffi.h
 * @brief Entry point of hal_mcu_ffi: makes the functions of `hal_mcu.h` callable from Pascal.
 *
 * The runner calls hal_ffi_register() once, before the program starts. After that a Pascal program that includes
 * the declaration files of `hal_mcu_ffi/include` (for example `{$include 'hal_gpio.inc'}`) calls the HAL as ordinary
 * routines. The adapter only uses the public contract of `hal_mcu.h`, so the same runner source works with every port
 * of the HAL; the port is chosen when the runner is linked (see the Makefile of this directory).
 *
 * @author Emiliano Gonzalez - LU3VEA
 */
#ifndef HAL_FFI_H
#define HAL_FFI_H

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Registers the host modules of every hardware group that was built.
 *
 * Each group of the HAL is a module of its own, named `hal_<group>`: `hal_gpio`, `hal_uart`, `hal_spi`, `hal_i2c`,
 * `hal_adc`, `hal_dac`, `hal_pwm`, `hal_timer`, `hal_counter`, `hal_irq`, `hal_wdt`, `hal_nvm`, `hal_flash`,
 * `hal_rtc`, `hal_can`, `hal_rng`, `hal_i2s`, `hal_usb_cdc`, `hal_dma`, `hal_onewire`, `hal_wifi`, `hal_net`,
 * `hal_ble`, `hal_bt` and `hal_sys`. A group that the port leaves out (`HAL_ENABLE_<GROUP>` is 0) or that the build
 * excludes (`HFI_WITH_<GROUP>` is 0) registers nothing, and a program that declares its routines gets the run-time
 * error "External routine error" when it calls them.
 *
 * Calling it more than once is harmless: a module and symbol that are already registered keep their first entry.
 */
void hal_ffi_register(void);

#ifdef __cplusplus
}
#endif

#endif /* HAL_FFI_H */
