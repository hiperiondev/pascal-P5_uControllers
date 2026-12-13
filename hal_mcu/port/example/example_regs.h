/**
 * @file    example_regs.h
 * @brief   Register map of the fictional EX32 microcontroller used by the example port.
 *
 * @details
 * A real port includes the register definitions of the vendor (CMSIS device header, SDK, or a
 * header written from the reference manual). This file plays that role for the EX32. Every
 * peripheral is a structure of 32-bit registers placed at a fixed address.
 *
 * With EXAMPLE_HOST_BUILD defined, the peripherals are ordinary structures in memory instead of
 * fixed addresses, so the whole example port compiles and links on a PC. Nothing simulates the
 * hardware in that mode: the build proves that the code is well formed, it does not run it.
 */

#ifndef EXAMPLE_REGS_H
#define EXAMPLE_REGS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "hal_port_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Register of a peripheral: 32 bits wide and always read from the hardware. */
typedef volatile uint32_t ex_reg_t;

/* ---- GPIO --------------------------------------------------------------- */

/** GPIO port: one bit per pin in every register. */
typedef struct {
    ex_reg_t DIR;       /**< 1 = output. */
    ex_reg_t OUT;       /**< Output latch. */
    ex_reg_t IN;        /**< Pin level (read only). */
    ex_reg_t PULLUP;    /**< 1 = pull-up enabled. */
    ex_reg_t PULLDOWN;  /**< 1 = pull-down enabled. */
    ex_reg_t OPENDRAIN; /**< 1 = open-drain output. */
    ex_reg_t ANALOG;    /**< 1 = pin connected to the analog block, digital input disabled. */
    ex_reg_t IRQ_RISE;  /**< 1 = interrupt on rising edge. */
    ex_reg_t IRQ_FALL;  /**< 1 = interrupt on falling edge. */
    ex_reg_t IRQ_HIGH;  /**< 1 = interrupt while high. */
    ex_reg_t IRQ_LOW;   /**< 1 = interrupt while low. */
    ex_reg_t IRQ_EN;    /**< 1 = interrupt enabled. */
    ex_reg_t IRQ_STAT;  /**< 1 = interrupt pending; writing 1 clears it. */
    ex_reg_t HOLD;      /**< 1 = output state frozen through sleep. */
    ex_reg_t WAKE_EN;   /**< 1 = pin can wake the chip from sleep. */
} ex_gpio_regs_t;

/* ---- UART --------------------------------------------------------------- */

#define EX_UART_STATUS_RXNE  (1u << 0)                   /**< Receive data register not empty. */
#define EX_UART_STATUS_TXE   (1u << 1)                   /**< Transmit data register empty. */
#define EX_UART_STATUS_TC    (1u << 2)                   /**< Transmission complete. */
#define EX_UART_STATUS_ORE   (1u << 3)                   /**< Overrun error. */
#define EX_UART_STATUS_FE    (1u << 4)                   /**< Framing error. */
#define EX_UART_STATUS_PE    (1u << 5)                   /**< Parity error. */
#define EX_UART_STATUS_BRK   (1u << 6)                   /**< Break detected. */
#define EX_UART_STATUS_IDLE  (1u << 7)                   /**< Receive line idle. */
#define EX_UART_CTRL_EN      (1u << 0)                   /**< Peripheral enable. */
#define EX_UART_CTRL_PEN     (1u << 1)                   /**< Parity enable. */
#define EX_UART_CTRL_PODD    (1u << 2)                   /**< Odd parity (even when clear). */
#define EX_UART_CTRL_STOP2   (1u << 3)                   /**< Two stop bits. */
#define EX_UART_CTRL_BRK     (1u << 4)                   /**< Hold the line in the break state. */
#define EX_UART_CTRL_BITS(n) (((uint32_t)(n) - 5u) << 8) /**< Data bits, 5 to 8. */
#define EX_UART_IRQ_RX       (1u << 0)                   /**< Receive interrupt enable. */
#define EX_UART_IRQ_TXE      (1u << 1)                   /**< Transmit register empty interrupt enable. */
#define EX_UART_IRQ_TC       (1u << 2)                   /**< Transmission complete interrupt enable. */
#define EX_UART_IRQ_ERR      (1u << 3)                   /**< Error interrupt enable. */
#define EX_UART_IRQ_IDLE     (1u << 4)                   /**< Idle line interrupt enable. */

/** UART. */
typedef struct {
    ex_reg_t DATA;   /**< Write: byte to send. Read: received byte. */
    ex_reg_t STATUS; /**< EX_UART_STATUS_* flags; error and idle flags clear when written with 1. */
    ex_reg_t BAUD;   /**< Divisor: peripheral clock / baud rate. */
    ex_reg_t CTRL;   /**< EX_UART_CTRL_* bits. */
    ex_reg_t IRQ_EN; /**< EX_UART_IRQ_* bits. */
} ex_uart_regs_t;

/* ---- SPI ---------------------------------------------------------------- */

#define EX_SPI_CTRL_EN     (1u << 0) /**< Peripheral enable. */
#define EX_SPI_CTRL_MASTER (1u << 1) /**< Master mode. */
#define EX_SPI_CTRL_CPOL   (1u << 2) /**< Clock idles high. */
#define EX_SPI_CTRL_CPHA   (1u << 3) /**< Sample on the second edge. */
#define EX_SPI_CTRL_LSB    (1u << 4) /**< Least significant bit first. */
#define EX_SPI_STATUS_BUSY (1u << 0) /**< Transfer in progress. */
#define EX_SPI_STATUS_RXNE (1u << 1) /**< Received byte available. */

/** SPI controller. */
typedef struct {
    ex_reg_t CTRL;   /**< EX_SPI_CTRL_* bits. */
    ex_reg_t STATUS; /**< EX_SPI_STATUS_* flags. */
    ex_reg_t DATA;   /**< Write starts a byte transfer; read returns the byte received. */
    ex_reg_t CLKDIV; /**< Clock divisor: SCK = peripheral clock / (2 * (CLKDIV + 1)). */
} ex_spi_regs_t;

/* ---- I2C ---------------------------------------------------------------- */

#define EX_I2C_CMD_START      (1u << 0) /**< Generate a start (or repeated start) and send ADDR. */
#define EX_I2C_CMD_STOP       (1u << 1) /**< Generate a stop. */
#define EX_I2C_CMD_WRITE      (1u << 2) /**< Send the byte in DATA. */
#define EX_I2C_CMD_READ       (1u << 3) /**< Receive a byte into DATA. */
#define EX_I2C_CMD_NACK       (1u << 4) /**< Answer the received byte with NACK (last byte of a read). */
#define EX_I2C_STATUS_DONE    (1u << 0) /**< Last command finished. */
#define EX_I2C_STATUS_NACK    (1u << 1) /**< The addressed device did not acknowledge. */
#define EX_I2C_STATUS_BUSY    (1u << 2) /**< Bus busy. */
#define EX_I2C_STATUS_ARBLOST (1u << 3) /**< Arbitration lost. */

/** I2C master controller. */
typedef struct {
    ex_reg_t CTRL;    /**< Bit 0 enables the peripheral. */
    ex_reg_t CLKDIV;  /**< Clock divisor. */
    ex_reg_t ADDR;    /**< 7-bit device address in bits 7..1, read flag in bit 0. */
    ex_reg_t DATA;    /**< Data byte. */
    ex_reg_t CMD;     /**< EX_I2C_CMD_* bits; writing starts the command. */
    ex_reg_t STATUS;  /**< EX_I2C_STATUS_* flags; writing 1 clears DONE, NACK and ARBLOST. */
    ex_reg_t RECOVER; /**< Writing 1 clocks nine pulses on SCL and generates a stop. */
} ex_i2c_regs_t;

/* ---- ADC ---------------------------------------------------------------- */

#define EX_ADC_CTRL_EN      (1u << 0) /**< Peripheral enable. */
#define EX_ADC_CTRL_START   (1u << 1) /**< Start a conversion. */
#define EX_ADC_CTRL_REF_VDD (0u << 4) /**< Reference: supply voltage. */
#define EX_ADC_CTRL_REF_INT (1u << 4) /**< Reference: internal 1.2 V bandgap. */
#define EX_ADC_STATUS_EOC   (1u << 0) /**< End of conversion. */
#define EX_ADC_CHAN_TEMP    8u        /**< Channel number of the internal temperature sensor. */
#define EX_ADC_CHAN_VREF    9u        /**< Channel number of the internal reference. */
#define EX_ADC_CHAN_VBAT    10u       /**< Channel number of the battery divider (VBAT / 2). */

/** 12-bit ADC. */
typedef struct {
    ex_reg_t CTRL;   /**< EX_ADC_CTRL_* bits. */
    ex_reg_t CHAN;   /**< Input channel. */
    ex_reg_t SMPL;   /**< Sample time in ADC clock cycles. */
    ex_reg_t DATA;   /**< Result (right aligned). */
    ex_reg_t STATUS; /**< EX_ADC_STATUS_* flags. */
} ex_adc_regs_t;

/* ---- PWM ---------------------------------------------------------------- */

#define EX_PWM_CTRL_EN  (1u << 0) /**< Channel output enable. */
#define EX_PWM_CTRL_INV (1u << 1) /**< Inverted polarity. */

/** One PWM channel. */
typedef struct {
    ex_reg_t CTRL;   /**< EX_PWM_CTRL_* bits. */
    ex_reg_t PERIOD; /**< Counter top: period in counter ticks minus one. */
    ex_reg_t DUTY;   /**< Compare value: high time in counter ticks. */
} ex_pwm_chan_regs_t;

/** PWM block: four channels sharing one 48 MHz counter clock. */
typedef struct {
    ex_pwm_chan_regs_t CH[4];
} ex_pwm_regs_t;

/* ---- Free-running timer ----------------------------------------------------- */

#define EX_TIM_SLOTS 8u /**< Compare slots used by the software timers. */

/** 1 MHz free-running 64-bit counter with compare slots. */
typedef struct {
    ex_reg_t CNT_LO;            /**< Low word; reading it latches the high word. */
    ex_reg_t CNT_HI;            /**< High word latched by the last read of CNT_LO. */
    ex_reg_t CMP[EX_TIM_SLOTS]; /**< Compare value (low 32 bits) of each slot. */
    ex_reg_t CMP_EN;            /**< 1 = slot enabled. */
    ex_reg_t STAT;              /**< 1 = slot matched; writing 1 clears it. */
} ex_tim_regs_t;

/* ---- Interrupt controller --------------------------------------------------- */

#define EX_NVIC_LINES 32u /**< Number of interrupt lines. */
#define EX_IRQ_GPIO0  0u  /**< Line of GPIO port 0. */
#define EX_IRQ_GPIO1  1u  /**< Line of GPIO port 1. */
#define EX_IRQ_UART0  2u  /**< Line of UART 0. */
#define EX_IRQ_UART1  3u  /**< Line of UART 1. */
#define EX_IRQ_SPI0   4u  /**< Line of the SPI controller. */
#define EX_IRQ_TIM    5u  /**< Line of the timer compare slots. */
#define EX_IRQ_WDT    6u  /**< Line of the watchdog early warning. */
#define EX_IRQ_DMA    7u  /**< Line of the DMA controller. */
#define EX_IRQ_CAN0   8u  /**< Line of the CAN controller. */
#define EX_IRQ_RTC    9u  /**< Line of the real-time clock alarm. */
#define EX_IRQ_USB    10u /**< Line of the USB device. */

/** Interrupt controller. */
typedef struct {
    ex_reg_t ENABLE_SET;  /**< Writing 1 enables a line. */
    ex_reg_t ENABLE_CLR;  /**< Writing 1 disables a line. */
    ex_reg_t PENDING_SET; /**< Writing 1 raises a line by software. */
    ex_reg_t PENDING_CLR; /**< Writing 1 clears a pending line. */
    ex_reg_t PRIORITY[8]; /**< Two bits of priority per line, sixteen lines per register. */
} ex_nvic_regs_t;

/* ---- Watchdog ---------------------------------------------------------------- */

#define EX_WDT_KEY_UNLOCK       0x5A5A0001u /**< Value that unlocks the configuration registers. */
#define EX_WDT_KEY_FEED         0xA5A5A5A5u /**< Value that reloads the counter. */
#define EX_WDT_CTRL_EN          (1u << 0)   /**< Watchdog running. */
#define EX_WDT_CTRL_PAUSE_SLEEP (1u << 1)   /**< Counter stops during sleep. */
#define EX_WDT_CTRL_PAUSE_DEBUG (1u << 2)   /**< Counter stops while the debugger halts the CPU. */

/** Watchdog (counts in 1 ms ticks). */
typedef struct {
    ex_reg_t KEY;  /**< Write EX_WDT_KEY_UNLOCK before changing CTRL, LOAD or WINDOW; write EX_WDT_KEY_FEED to feed. */
    ex_reg_t CTRL; /**< EX_WDT_CTRL_* bits. */
    ex_reg_t LOAD; /**< Timeout in milliseconds. */
    ex_reg_t WINDOW; /**< Earliest feed time in milliseconds after a reload; 0 = no window. */
    ex_reg_t WARN;   /**< Early warning interrupt this many milliseconds before the reset; 0 = off. */
} ex_wdt_regs_t;

/* ---- Flash controller ------------------------------------------------------------ */

#define EX_FLASH_CMD_ERASE   1u        /**< Erase the page that contains ADDR. */
#define EX_FLASH_CMD_PROGRAM 2u        /**< Program the word in DATA at ADDR. */
#define EX_FLASH_STATUS_BUSY (1u << 0) /**< Operation in progress. */
#define EX_FLASH_STATUS_ERR  (1u << 1) /**< Last operation failed. */

/** Flash controller. */
typedef struct {
    ex_reg_t KEY;    /**< Write 0x45584B31 before each command. */
    ex_reg_t ADDR;   /**< Byte address. */
    ex_reg_t DATA;   /**< Word to program. */
    ex_reg_t CMD;    /**< EX_FLASH_CMD_*; writing starts the operation. */
    ex_reg_t STATUS; /**< EX_FLASH_STATUS_* flags. */
} ex_flash_regs_t;

/* ---- Random number generator ---------------------------------------------------- */

#define EX_RNG_STATUS_READY (1u << 0) /**< A random word is available. */

/** True random number generator. */
typedef struct {
    ex_reg_t CTRL;   /**< Bit 0 enables the generator. */
    ex_reg_t STATUS; /**< EX_RNG_STATUS_READY flag. */
    ex_reg_t DATA;   /**< Random word; reading it clears READY. */
} ex_rng_regs_t;

/* ---- System controller ------------------------------------------------------------ */

#define EX_SYS_RESET_POWER_ON  (1u << 0)   /**< Reset flag: power on. */
#define EX_SYS_RESET_PIN       (1u << 1)   /**< Reset flag: external pin. */
#define EX_SYS_RESET_SOFT      (1u << 2)   /**< Reset flag: software request. */
#define EX_SYS_RESET_WDT       (1u << 3)   /**< Reset flag: watchdog. */
#define EX_SYS_RESET_BROWNOUT  (1u << 4)   /**< Reset flag: brown-out. */
#define EX_SYS_RESET_WAKE      (1u << 5)   /**< Reset flag: wake-up from deep sleep. */
#define EX_SYS_RESET_LOCKUP    (1u << 6)   /**< Reset flag: CPU lockup. */
#define EX_SYS_SLEEP_WFI       0u          /**< SLEEP_MODE: CPU halted, everything else running. */
#define EX_SYS_SLEEP_LIGHT     1u          /**< SLEEP_MODE: clocks gated, RAM and registers kept. */
#define EX_SYS_SLEEP_DEEP      2u          /**< SLEEP_MODE: only retained registers and wake sources kept. */
#define EX_SYS_SLEEP_HIBERNATE 3u          /**< SLEEP_MODE: only wake pins kept. */
#define EX_SYS_WAKE_NONE       0u          /**< WAKE_SRC: no wake-up. */
#define EX_SYS_WAKE_PIN        1u          /**< WAKE_SRC: wake pin. */
#define EX_SYS_WAKE_TIMER      2u          /**< WAKE_SRC: wake timer. */
#define EX_SYS_WAKE_RTC        3u          /**< WAKE_SRC: RTC alarm. */
#define EX_SYS_RESET_KEY       0x52455354u /**< Value written to RESET to restart the chip. */

/** System controller. */
typedef struct {
    ex_reg_t RESET_FLAGS;  /**< EX_SYS_RESET_* flags of the last reset; writing 1 clears them. */
    ex_reg_t RESET;        /**< Writing EX_SYS_RESET_KEY restarts the chip. */
    ex_reg_t UID[4];       /**< 128-bit unique identifier. */
    ex_reg_t SLEEP_MODE;   /**< EX_SYS_SLEEP_* of the next WFI. */
    ex_reg_t WAKE_TIMER;   /**< Wake-up timer in milliseconds; 0 = off. */
    ex_reg_t WAKE_SRC;     /**< EX_SYS_WAKE_* source of the last wake-up. */
    ex_reg_t WAKE_PIN_POL; /**< For each wake pin, 1 = rising edge or high level, 0 = falling edge or low level. */
    ex_reg_t CLK_DIV;      /**< CPU clock divisor: the CPU runs at EX_SYSCLK_HZ / (CLK_DIV + 1). */
    ex_reg_t RETAINED[4];  /**< Registers kept through reset and deep sleep. */
} ex_sys_regs_t;

/* ---- Optional peripherals (present only on chips that have them) -------------------- */

/** DAC. */
typedef struct {
    ex_reg_t CTRL; /**< Bit 0 enables the output. */
    ex_reg_t DATA; /**< 12-bit output value. */
} ex_dac_regs_t;

/** Pulse counter. */
typedef struct {
    ex_reg_t CTRL;  /**< Bit 0 enable, bits 2..1 edge selection (0 rising, 1 falling, 2 both), bit 3 pull-up. */
    ex_reg_t COUNT; /**< Edge count; writing 0 resets it. */
    ex_reg_t FILT;  /**< Glitch filter in peripheral clock cycles. */
} ex_cnt_regs_t;

/** Real-time clock (counts seconds). */
typedef struct {
    ex_reg_t CTRL;  /**< Bit 0 enable, bit 1 alarm interrupt enable. */
    ex_reg_t TIME;  /**< Seconds since the Unix epoch. */
    ex_reg_t ALARM; /**< Alarm time in seconds since the Unix epoch. */
    ex_reg_t CAL;   /**< Calibration in parts per million, two's complement. */
    ex_reg_t VALID; /**< Bit 0 set once the time has been written. */
    ex_reg_t STAT;  /**< Bit 0 alarm matched; writing 1 clears it. */
} ex_rtc_regs_t;

/** DMA controller (one memory-to-memory channel). */
typedef struct {
    ex_reg_t CTRL;   /**< Bit 0 starts the transfer, bit 1 enables the end interrupt. */
    ex_reg_t SRC;    /**< Source address. */
    ex_reg_t DST;    /**< Destination address. */
    ex_reg_t LEN;    /**< Length in 32-bit words. */
    ex_reg_t STATUS; /**< Bit 0 busy, bit 1 done (write 1 to clear). */
} ex_dma_regs_t;

/** CAN controller (classic frames). */
typedef struct {
    ex_reg_t CTRL;       /**< Bit 0 enable, bits 2..1 mode (0 normal, 1 listen only, 2 loopback). */
    ex_reg_t BITTIME;    /**< Bit timing: prescaler in bits 15..0, segments in bits 31..16. */
    ex_reg_t TX_ID;      /**< Identifier; bit 31 set for 29-bit identifiers, bit 30 for remote frames. */
    ex_reg_t TX_DLC;     /**< Data length. */
    ex_reg_t TX_DATA[2]; /**< Data bytes. */
    ex_reg_t TX_CMD;     /**< Writing 1 sends the frame. */
    ex_reg_t RX_ID;      /**< Identifier of the frame at the head of the receive FIFO. */
    ex_reg_t RX_DLC;     /**< Length of that frame. */
    ex_reg_t RX_DATA[2]; /**< Data of that frame. */
    ex_reg_t RX_POP;     /**< Writing 1 removes the frame at the head of the FIFO. */
    ex_reg_t STATUS;     /**< Bit 0 TX busy, bit 1 RX not empty, bits 3..2 error state, bit 4 TX error. */
    ex_reg_t FILTER[8];  /**< Acceptance filter: identifier in bits 28..0, bit 30 extended frames only, bit 31 valid. */
    ex_reg_t MASK[8];    /**< Acceptance mask of each filter. */
    ex_reg_t TEC;        /**< Transmit error counter. */
    ex_reg_t REC;        /**< Receive error counter. */
} ex_can_regs_t;

/** I2S controller. */
typedef struct {
    ex_reg_t CTRL;   /**< Bit 0 enable, bit 1 transmit, bit 2 receive, bit 3 slave. */
    ex_reg_t RATE;   /**< Sample rate divisor. */
    ex_reg_t FMT;    /**< Bits per sample in bits 7..0, channel count in bits 15..8. */
    ex_reg_t TX;     /**< Transmit FIFO. */
    ex_reg_t RX;     /**< Receive FIFO. */
    ex_reg_t STATUS; /**< Bit 0 transmit FIFO has room, bit 1 receive FIFO has data. */
} ex_i2s_regs_t;

/** USB device (CDC endpoints). */
typedef struct {
    ex_reg_t CTRL;   /**< Bit 0 attach to the bus. */
    ex_reg_t STATUS; /**< Bit 0 configured, bit 1 DTR (host opened the port), bit 2 IN buffer has room, bit 3 OUT data
                        available. */
    ex_reg_t IN;     /**< Byte sent to the host. */
    ex_reg_t OUT;    /**< Byte received from the host. */
} ex_usb_regs_t;

/* ---- Placement of the peripherals ------------------------------------------------------ */

#ifdef EXAMPLE_HOST_BUILD
/** Peripherals are plain structures in memory (see example_regs.c). */
#define EX_PERIPH(type, name, address) (&ex_host_##name)
/** Array of identical peripherals; the name decays to a pointer to the first one. */
#define EX_PERIPH_ARRAY(type, name, address) (ex_host_##name)
extern ex_gpio_regs_t ex_host_gpio[2];
extern ex_uart_regs_t ex_host_uart[2];
extern ex_spi_regs_t ex_host_spi0;
extern ex_i2c_regs_t ex_host_i2c0;
extern ex_adc_regs_t ex_host_adc;
extern ex_pwm_regs_t ex_host_pwm;
extern ex_tim_regs_t ex_host_tim;
extern ex_nvic_regs_t ex_host_nvic;
extern ex_wdt_regs_t ex_host_wdt;
extern ex_flash_regs_t ex_host_flashc;
extern ex_rng_regs_t ex_host_rng;
extern ex_sys_regs_t ex_host_sys;
extern ex_dac_regs_t ex_host_dac;
extern ex_cnt_regs_t ex_host_cnt;
extern ex_rtc_regs_t ex_host_rtc;
extern ex_dma_regs_t ex_host_dma;
extern ex_can_regs_t ex_host_can;
extern ex_i2s_regs_t ex_host_i2s;
extern ex_usb_regs_t ex_host_usb;
/** Backing store of the flash on the host: the HAL region followed by the hal_nvm area. */
extern uint8_t ex_host_flash_mem[];
/** Address of a byte of the flash (HAL region first, hal_nvm area after it) in the memory of the program. */
#define EX_FLASH_PTR(offset) (&ex_host_flash_mem[(offset)])
#else
/** Peripherals sit at fixed addresses. */
#define EX_PERIPH(type, name, address)       ((type *)(uintptr_t)(address))
/** Array of identical peripherals starting at the given address. */
#define EX_PERIPH_ARRAY(type, name, address) ((type *)(uintptr_t)(address))
/** Address of a byte of the flash (HAL region first, hal_nvm area after it) in the memory of the program. */
#define EX_FLASH_PTR(offset)                 ((const volatile uint8_t *)(uintptr_t)(EX_FLASH_BASE + (offset)))
#endif

#define EX_GPIO(n) (&EX_PERIPH_ARRAY(ex_gpio_regs_t, gpio, 0x40010000u)[(n)]) /**< GPIO port n. */
#define EX_UART(n) (&EX_PERIPH_ARRAY(ex_uart_regs_t, uart, 0x40020000u)[(n)]) /**< UART n. */
#define EX_SPI0    EX_PERIPH(ex_spi_regs_t, spi0, 0x40030000u)                /**< SPI controller. */
#define EX_I2C0    EX_PERIPH(ex_i2c_regs_t, i2c0, 0x40040000u)                /**< I2C controller. */
#define EX_ADC     EX_PERIPH(ex_adc_regs_t, adc, 0x40050000u)                 /**< ADC. */
#define EX_PWM     EX_PERIPH(ex_pwm_regs_t, pwm, 0x40060000u)                 /**< PWM block. */
#define EX_TIM     EX_PERIPH(ex_tim_regs_t, tim, 0x40070000u)                 /**< Free-running timer. */
#define EX_NVIC    EX_PERIPH(ex_nvic_regs_t, nvic, 0xE000E100u)               /**< Interrupt controller. */
#define EX_WDT     EX_PERIPH(ex_wdt_regs_t, wdt, 0x40080000u)                 /**< Watchdog. */
#define EX_FLASHC  EX_PERIPH(ex_flash_regs_t, flashc, 0x40090000u)            /**< Flash controller. */
#define EX_RNG     EX_PERIPH(ex_rng_regs_t, rng, 0x400A0000u)                 /**< Random number generator. */
#define EX_SYS     EX_PERIPH(ex_sys_regs_t, sys, 0x400B0000u)                 /**< System controller. */
#define EX_DAC     EX_PERIPH(ex_dac_regs_t, dac, 0x400C0000u)                 /**< DAC. */
#define EX_CNT     EX_PERIPH(ex_cnt_regs_t, cnt, 0x400D0000u)                 /**< Pulse counter. */
#define EX_RTC     EX_PERIPH(ex_rtc_regs_t, rtc, 0x400E0000u)                 /**< Real-time clock. */
#define EX_DMA     EX_PERIPH(ex_dma_regs_t, dma, 0x400F0000u)                 /**< DMA controller. */
#define EX_CAN     EX_PERIPH(ex_can_regs_t, can, 0x40100000u)                 /**< CAN controller. */
#define EX_I2S     EX_PERIPH(ex_i2s_regs_t, i2s, 0x40110000u)                 /**< I2S controller. */
#define EX_USB     EX_PERIPH(ex_usb_regs_t, usb, 0x40120000u)                 /**< USB device. */

#ifdef __cplusplus
}
#endif

#endif /* EXAMPLE_REGS_H */
