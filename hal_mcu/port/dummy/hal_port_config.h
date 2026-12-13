/**
 * @file    hal_port_config.h
 * @brief   Capabilities of the dummy port (Linux / POSIX host).
 *
 * @details
 * The dummy port runs the whole HAL on a Linux host. Every peripheral that has a natural
 * operating-system counterpart (serial lines, sockets, files, clocks, entropy, network
 * interfaces) is mapped onto that counterpart. Every peripheral that only exists inside a
 * microcontroller (GPIO, ADC, PWM, CAN, I2C devices, ...) is simulated with values that
 * correspond to the real function.
 *
 * Pin numbering of this port: a pin is a plain number in the range
 * `0 .. HAL_DUMMY_PIN_COUNT - 1`. GPIO port `p` (see hal_gpio_read_port) covers the pins
 * `p * 32 .. p * 32 + 31`, and bit `n` of a port value is pin `p * 32 + n`. ADC channel `k`
 * is pin `k` (`0 .. HAL_DUMMY_ADC_CHANNELS - 1`).
 *
 * Interrupt vector numbering of this port (hal_irq_num_t): `0 .. HAL_DUMMY_IRQ_COUNT - 1`.
 *
 * Flash regions of this port: region 0 is the free data zone, region 1 is an application
 * slot, region 2 is a read-only bootloader area.
 */

#ifndef HAL_PORT_CONFIG_H
#define HAL_PORT_CONFIG_H

/* ---- Identification ------------------------------------------------------ */

/** Human readable port name. */
#define HAL_PORT_NAME "Dummy (Linux/POSIX host)"

/* ---- Peripherals present (1 = yes, 0 = no) -------------------------------- */

/** A simulated DAC with HAL_DAC_CHANNELS channels exists. */
#define HAL_HAS_DAC 1

/** The real-time clock is backed by the host clock and keeps its own offset. */
#define HAL_HAS_RTC 1

/** Simulated CAN controllers exist (HAL_CAN_COUNT of them, wired to one virtual bus). */
#define HAL_HAS_CAN 1

/** The simulated CAN controllers support CAN FD. */
#define HAL_HAS_CAN_FD 1

/** Random bytes come from the host entropy source (getrandom). */
#define HAL_HAS_RNG 1

/** There is no analog comparator in the simulation. */
#define HAL_HAS_COMPARATOR 0

/** There is no capacitive touch sensing in the simulation. */
#define HAL_HAS_TOUCH 0

/** There is no hardware CRC unit; the software CRC helpers of hal_mcu.h are used. */
#define HAL_HAS_CRC_HW 0

/** A simulated I2S controller exists. */
#define HAL_HAS_I2S 1

/** A USB CDC serial device exists, mapped to a pseudo terminal, stdio or a host device. */
#define HAL_HAS_USB_CDC 1

/** Memory-to-memory copies are available (performed with memcpy on the host). */
#define HAL_HAS_DMA 1

/** Pulse counters exist. */
#define HAL_HAS_COUNTER 1

/** The pulse counters can decode quadrature encoders. */
#define HAL_HAS_QUADRATURE 1

/** Raw non-volatile memory exists, backed by files on the host. */
#define HAL_HAS_FLASH 1

/** A WiFi interface exists (simulated radio, host network interface data). */
#define HAL_HAS_WIFI 1

/** The WiFi interface supports access point mode. */
#define HAL_HAS_WIFI_AP 1

/** The WiFi interface supports station and access point at the same time. */
#define HAL_HAS_WIFI_STA_AP 1

/** TCP/UDP sockets exist, mapped to host BSD sockets. */
#define HAL_HAS_NET_SOCKETS 1

/** A simulated BLE radio exists. */
#define HAL_HAS_BLE 1

/** The simulated BLE stack supports the peripheral role. */
#define HAL_HAS_BLE_PERIPHERAL 1

/** The simulated BLE stack supports the central role. */
#define HAL_HAS_BLE_CENTRAL 1

/** A simulated classic Bluetooth SPP serial profile exists. */
#define HAL_HAS_BT_CLASSIC 1

/** There is no brown-out detector in the simulation. */
#define HAL_HAS_BROWNOUT 0

/** There is no hardware crypto accelerator in the simulation. */
#define HAL_HAS_CRYPTO_HW 0

/** There is no USB host controller in the simulation. */
#define HAL_HAS_USB_HOST 0

/** There is no Ethernet MAC in the simulation (host sockets are used instead). */
#define HAL_HAS_ETH 0

/** There is no SDIO controller in the simulation. */
#define HAL_HAS_SDIO 0

/** There is no QSPI/OSPI interface in the simulation. */
#define HAL_HAS_QSPI 0

/** There is no external memory bus in the simulation. */
#define HAL_HAS_EXT_MEM_BUS 0

/** The simulated MCU has a single core. */
#define HAL_HAS_MULTICORE 0

/** There is no operational amplifier in the simulation. */
#define HAL_HAS_OPAMP 0

/** There is no segment LCD controller in the simulation. */
#define HAL_HAS_SEGMENT_LCD 0

/* ---- Optional functions inside a peripheral ------------------------------- */

/** The watchdog can be stopped. */
#define HAL_HAS_WDT_STOP 1

/** The watchdog supports a window mode. */
#define HAL_HAS_WDT_WINDOW 1

/** The watchdog can call back before it resets the system. */
#define HAL_HAS_WDT_EARLY_WARNING 1

/** The cause of the last reset is available. */
#define HAL_HAS_RESET_CAUSE 1

/** Wake-up sources (pin, timer) can be configured for sleep. */
#define HAL_HAS_SLEEP_WAKEUP 1

/** Retained words survive a simulated reset (the process re-executes itself). */
#define HAL_HAS_RETAINED 1

/** The internal temperature sensor and reference can be measured. */
#define HAL_HAS_ADC_INTERNAL 1

/** The ADC offers a calibrated millivolt read. */
#define HAL_HAS_ADC_CAL 1

/** Interrupt priorities can be configured. */
#define HAL_HAS_IRQ_PRIORITY 1

/** Several pins of a port can be read and written at once. */
#define HAL_HAS_GPIO_PORT 1

/** A pin can hold its level (deep sleep emulation). */
#define HAL_HAS_GPIO_HOLD 1

/** The UART drives an RS-485 direction pin. */
#define HAL_HAS_UART_RS485 1

/** The SPI can work as a slave. */
#define HAL_HAS_SPI_SLAVE 1

/** SPI transfers can run in the background. */
#define HAL_HAS_SPI_ASYNC 1

/** The I2C can work as a slave. */
#define HAL_HAS_I2C_SLAVE 1

/** Complementary PWM outputs with dead time exist. */
#define HAL_HAS_PWM_COMPLEMENTARY 1

/** The RTC supports alarms. */
#define HAL_HAS_RTC_ALARM 1

/** The timers cannot capture external edges (the counter group covers pulse measurement). */
#define HAL_HAS_TIMER_CAPTURE 0

/** Hardware flow control is accepted by serial devices that are real terminals. */
#define HAL_HAS_UART_FLOW_CONTROL 1

/** There is no 9-bit UART mode. */
#define HAL_HAS_UART_9BIT 0

/** The UART cannot wake the system from sleep. */
#define HAL_HAS_UART_WAKEUP 0

/** There is no LIN break detection. */
#define HAL_HAS_UART_LIN 0

/** There is no synchronous UART mode. */
#define HAL_HAS_UART_SYNC 0

/** There is no I2C clock stretching in the simulation. */
#define HAL_HAS_I2C_CLOCK_STRETCH 0

/** The ADC has no differential inputs. */
#define HAL_HAS_ADC_DIFFERENTIAL 0

/** The ADC has no analog watchdog. */
#define HAL_HAS_ADC_WATCHDOG 0

/** The PWM has no center-aligned mode. */
#define HAL_HAS_PWM_CENTER_ALIGNED 0

/** The RTC accepts a drift calibration in parts per million. */
#define HAL_HAS_RTC_CALIBRATION 1

/** The clock cannot be routed to a pin. */
#define HAL_HAS_CLOCK_OUTPUT 0

/* ---- Number of instances -------------------------------------------------- */

/** Number of UART ports (see HAL_DUMMY_UART_DEFAULT_SPEC for their default backends). */
#define HAL_UART_COUNT       4
#define HAL_SPI_COUNT        2
#define HAL_I2C_COUNT        2
#define HAL_CAN_COUNT        2
#define HAL_I2S_COUNT        1
#define HAL_DAC_CHANNELS     2
#define HAL_GPIO_PORT_COUNT  2
#define HAL_COMPARATOR_COUNT 0
#define HAL_TOUCH_CHANNELS   0
#define HAL_DMA_CHANNELS     1
#define HAL_ETH_COUNT        0
#define HAL_SDIO_COUNT       0
#define HAL_QSPI_COUNT       0
#define HAL_OPAMP_COUNT      0
#define HAL_CORE_COUNT       1

/* ---- Behaviour and limits ------------------------------------------------- */

/** Timer callbacks run in a task (thread) context, not in an interrupt context. */
#define HAL_TIMER_CB_IN_ISR 0

/** Maximum length of a non-volatile key, in characters. */
#define HAL_NVM_KEY_MAX 15

/** Default and minimum size of the UART receive buffer, in bytes. */
#define HAL_UART_RX_BUF_DEFAULT 1024
#define HAL_UART_RX_BUF_MIN     16

/** Number of retained 32-bit words. */
#define HAL_RETAINED_WORDS 16

/** Number of flash regions exposed by the port. */
#define HAL_FLASH_REGIONS 3

/** Number of distinct interrupt priority levels (0 is the most urgent). */
#define HAL_IRQ_PRIORITY_LEVELS 8

/** Maximum SSID and WPA passphrase lengths, as defined by 802.11. */
#define HAL_WIFI_SSID_MAX 32
#define HAL_WIFI_PASS_MAX 63

/** Number of simultaneous BLE connections in the peripheral role. */
#define HAL_BLE_MAX_CONN 1

/** Maximum bytes of BLE advertising data (BLE 4.x legacy). */
#define HAL_BLE_ADV_DATA_MAX 31

/* ---- Compiler attributes: the defaults of hal_mcu.h are used -------------- */

/* ---- Sections compiled by this port: all of them -------------------------- */

/* ---- Port specific constants (not part of the HAL contract) --------------- */

/** Number of simulated pins (pin numbers `0 .. HAL_DUMMY_PIN_COUNT - 1`). */
#define HAL_DUMMY_PIN_COUNT 64

/** Number of ADC channels; channel `k` is pin `k`. */
#define HAL_DUMMY_ADC_CHANNELS 16

/** Number of interrupt vectors in the dispatch table. */
#define HAL_DUMMY_IRQ_COUNT 32

/** Size of flash regions 0, 1 and 2 in bytes. */
#define HAL_DUMMY_FLASH0_BYTES (64u * 1024u)
#define HAL_DUMMY_FLASH1_BYTES (256u * 1024u)
#define HAL_DUMMY_FLASH2_BYTES (16u * 1024u)

/** Erase unit of the flash regions in bytes. */
#define HAL_DUMMY_FLASH_ERASE_BYTES 4096u

/** Write unit and alignment of the flash regions in bytes. */
#define HAL_DUMMY_FLASH_WRITE_BYTES 4u

#endif /* HAL_PORT_CONFIG_H */
