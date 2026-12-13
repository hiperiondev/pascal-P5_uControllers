/**
 * @file    hal_port_config.h
 * @brief   Capabilities of the example port (a fictional 32-bit microcontroller called "EX32").
 *
 * @details
 * This file is the filled-in version of hal_port_config_template.h. It shows how a real port
 * describes its chip: the peripherals that exist, how many instances there are, and the
 * limits of the HAL features. It must not include vendor headers.
 *
 * The EX32 has GPIO, two UARTs, one SPI, one I2C, an ADC with an internal temperature sensor,
 * PWM, a free-running timer, an interrupt controller with priorities, a watchdog, flash,
 * non-volatile storage built on flash, a true random number generator, retained registers and
 * sleep modes. It has no DAC, RTC, CAN, I2S, USB, DMA, pulse counter or radio.
 *
 * Defining EXAMPLE_ENABLE_ALL turns every optional peripheral on. The sources of the example
 * port then compile their "peripheral present" branches too, which is how those branches are
 * kept honest. A real port has no such switch: it simply states what the chip has.
 */

#ifndef HAL_PORT_CONFIG_H
#define HAL_PORT_CONFIG_H

#ifdef EXAMPLE_ENABLE_ALL
/** Value of the capabilities that the EX32 does not have, forced to "present" by EXAMPLE_ENABLE_ALL. */
#define EX_OPTIONAL 1
#else
/** Value of the capabilities that the EX32 does not have. */
#define EX_OPTIONAL 0
#endif

/* ---- Identification ------------------------------------------------------ */

/** Readable name of the port. */
#define HAL_PORT_NAME "EX32 (example port)"

/* ---- Peripherals that exist (1 = yes, 0 = no) ---------------------------- */

#define HAL_HAS_DAC            EX_OPTIONAL
#define HAL_HAS_RTC            EX_OPTIONAL
#define HAL_HAS_CAN            EX_OPTIONAL
#define HAL_HAS_CAN_FD         0
#define HAL_HAS_RNG            1
#define HAL_HAS_I2S            EX_OPTIONAL
#define HAL_HAS_USB_CDC        EX_OPTIONAL
#define HAL_HAS_DMA            EX_OPTIONAL
#define HAL_HAS_COUNTER        EX_OPTIONAL
#define HAL_HAS_QUADRATURE     0
#define HAL_HAS_FLASH          1
#define HAL_HAS_WIFI           EX_OPTIONAL
#define HAL_HAS_WIFI_AP        0
#define HAL_HAS_WIFI_STA_AP    0
#define HAL_HAS_NET_SOCKETS    EX_OPTIONAL
#define HAL_HAS_BLE            EX_OPTIONAL
#define HAL_HAS_BLE_PERIPHERAL EX_OPTIONAL
#define HAL_HAS_BLE_CENTRAL    0
#define HAL_HAS_BT_CLASSIC     EX_OPTIONAL

/* ---- Optional functions inside a peripheral ------------------------------- */

#define HAL_HAS_WDT_STOP          1
#define HAL_HAS_WDT_WINDOW        1
#define HAL_HAS_WDT_EARLY_WARNING 1
#define HAL_HAS_RESET_CAUSE       1
#define HAL_HAS_SLEEP_WAKEUP      1
#define HAL_HAS_RETAINED          1
#define HAL_HAS_ADC_INTERNAL      1
#define HAL_HAS_ADC_CAL           0
#define HAL_HAS_IRQ_PRIORITY      1
#define HAL_HAS_GPIO_PORT         1
#define HAL_HAS_GPIO_HOLD         1
#define HAL_HAS_UART_RS485        0
#define HAL_HAS_SPI_SLAVE         0
#define HAL_HAS_SPI_ASYNC         0
#define HAL_HAS_I2C_SLAVE         0
#define HAL_HAS_PWM_COMPLEMENTARY 0
#define HAL_HAS_RTC_ALARM         EX_OPTIONAL
#define HAL_HAS_UART_FLOW_CONTROL 0

/* ---- Number of instances -------------------------------------------------- */

#define HAL_UART_COUNT      2
#define HAL_SPI_COUNT       1
#define HAL_I2C_COUNT       1
#define HAL_CAN_COUNT       EX_OPTIONAL
#define HAL_I2S_COUNT       EX_OPTIONAL
#define HAL_DAC_CHANNELS    EX_OPTIONAL
#define HAL_GPIO_PORT_COUNT 2
#define HAL_DMA_CHANNELS    EX_OPTIONAL
#define HAL_CORE_COUNT      1

/* ---- Behavior and limits --------------------------------------------------- */

#define HAL_TIMER_CB_IN_ISR     1
#define HAL_NVM_KEY_MAX         15
#define HAL_UART_RX_BUF_DEFAULT 128
#define HAL_UART_RX_BUF_MIN     16
#define HAL_RETAINED_WORDS      4
#define HAL_FLASH_REGIONS       1
#define HAL_IRQ_PRIORITY_LEVELS 4

/* ---- Chip constants used only by this port --------------------------------- */

/** Number of GPIO pins; pin p belongs to port p / 32. */
#define EX_PIN_COUNT 64
/** Number of ADC input channels; ADC channel k is pin k of port 0. */
#define EX_ADC_CHANNELS 8
/** Number of PWM channels; channel k drives pin 16 + k of port 0. */
#define EX_PWM_CHANNELS 4
/** Size of the flash controlled by the HAL, in bytes (the bootloader and the program live elsewhere). */
#define EX_FLASH_BYTES 16384u
/** Address of the HAL flash region in the chip address space. */
#define EX_FLASH_BASE 0x08040000u
/** UART that connects the optional external radio module (Wi-Fi, Bluetooth). */
#define EX_MODULE_UART 1u
/** Baud rate of that UART. */
#define EX_MODULE_BAUD 115200u
/** Input pin that follows the link LED (STATE) output of the radio module: high while a peer is connected. */
#define EX_MODULE_STATE_PIN 24u
/** Total program and data flash of the chip, in bytes. */
#define EX_CHIP_FLASH_BYTES 327680u
/** Total RAM of the chip, in bytes. */
#define EX_CHIP_RAM_BYTES 65536u
/** Size of the flash area that follows the HAL region and is reserved for hal_nvm (two pages), in bytes. */
#define EX_NVM_BYTES 2048u
/** Erase granularity of the flash, in bytes. */
#define EX_FLASH_ERASE_BYTES 1024u
/** Programming granularity of the flash, in bytes. */
#define EX_FLASH_WRITE_BYTES 4u
/** System clock after reset, in Hz. */
#define EX_SYSCLK_HZ 48000000u

#endif /* HAL_PORT_CONFIG_H */
