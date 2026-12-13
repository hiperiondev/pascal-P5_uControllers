/**
 * @file    example_common.h
 * @brief   Support layer shared by the groups of the example port.
 *
 * @details
 * The hardware groups of a port are independent: the UART code never calls a function of the SPI
 * code. What they have in common (time, critical sections, interrupt line control) lives here.
 * Every function of this file talks to the registers directly and none of them is a HAL function.
 */

#ifndef EXAMPLE_COMMON_H
#define EXAMPLE_COMMON_H

#include <string.h>

#include "example_regs.h"
#include "hal_mcu.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Reads the free-running timer.
 * @return Microseconds since reset.
 */
uint64_t ex_time_us(void);

/**
 * @brief Waits for a number of microseconds by polling the timer.
 * @param[in] us Time to wait.
 */
void ex_delay_us(uint32_t us);

/**
 * @brief Disables interrupts and returns the previous state.
 * @return State to give to ex_irq_restore.
 */
uint32_t ex_irq_save(void);

/**
 * @brief Restores the interrupt state saved by ex_irq_save.
 * @param[in] state Value returned by ex_irq_save.
 */
void ex_irq_restore(uint32_t state);

/**
 * @brief Tells whether the CPU is running an interrupt handler.
 * @return true inside an interrupt handler.
 */
bool ex_in_isr(void);

/**
 * @brief Enables an interrupt line of the interrupt controller.
 * @param[in] line Line number (EX_IRQ_*).
 */
void ex_nvic_enable(uint32_t line);

/**
 * @brief Disables an interrupt line of the interrupt controller.
 * @param[in] line Line number (EX_IRQ_*).
 */
void ex_nvic_disable(uint32_t line);

/**
 * @brief Drives a pin that is already an output.
 * @param[in] pin   Pin number (0 .. EX_PIN_COUNT - 1).
 * @param[in] level New output level.
 */
void ex_pin_write(uint32_t pin, bool level);

/**
 * @brief Makes a pin a push-pull output with the given initial level.
 * @param[in] pin   Pin number (0 .. EX_PIN_COUNT - 1).
 * @param[in] level Initial output level.
 */
void ex_pin_output(uint32_t pin, bool level);

/**
 * @brief Makes a pin a plain input (no pull resistor).
 * @param[in] pin Pin number (0 .. EX_PIN_COUNT - 1).
 */
void ex_pin_input(uint32_t pin);

/**
 * @brief Reads the level of a pin.
 * @param[in] pin Pin number (0 .. EX_PIN_COUNT - 1).
 * @return true if the pin is high.
 */
bool ex_pin_read(uint32_t pin);

/**
 * @brief Erases one page of the flash.
 * @param[in] offset Byte offset of the page from the start of the flash (a multiple of EX_FLASH_ERASE_BYTES).
 * @return HAL_OK, HAL_ERR_TIMEOUT or HAL_ERR_IO.
 */
hal_status_t ex_flash_erase_page(uint32_t offset);

/**
 * @brief Programs one 32-bit word of the flash.
 * @param[in] offset Byte offset from the start of the flash (a multiple of EX_FLASH_WRITE_BYTES).
 * @param[in] word   Value to program; bits that are already 0 cannot return to 1.
 * @return HAL_OK, HAL_ERR_TIMEOUT or HAL_ERR_IO.
 */
hal_status_t ex_flash_program_word(uint32_t offset, uint32_t word);

/**
 * @brief Waits until a register has the wanted bits, or until the timeout expires.
 * @param[in] reg        Register to poll.
 * @param[in] mask       Bits to examine.
 * @param[in] value      Wanted value of the examined bits.
 * @param[in] timeout_us Maximum wait in microseconds.
 * @return HAL_OK, or HAL_ERR_TIMEOUT.
 */
hal_status_t ex_wait_reg(const volatile uint32_t *reg, uint32_t mask, uint32_t value, uint32_t timeout_us);

#ifdef __cplusplus
}
#endif

#endif /* EXAMPLE_COMMON_H */
