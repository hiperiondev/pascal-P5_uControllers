#include "example_common.h"

uint64_t ex_time_us(void) {
    // Reading the low word latches the high word, so the two reads always belong together.
    uint32_t lo = EX_TIM->CNT_LO;
    uint32_t hi = EX_TIM->CNT_HI;
    return ((uint64_t)hi << 32) | lo;
}

void ex_delay_us(uint32_t us) {
    uint64_t end = ex_time_us() + us;
    while (ex_time_us() < end) {
    }
}

uint32_t ex_irq_save(void) {
#if defined(__arm__)
    // Cortex-M style: read PRIMASK and then mask all configurable interrupts.
    uint32_t primask;
    __asm__ volatile("mrs %0, primask\n\tcpsid i" : "=r"(primask)::"memory");
    return primask;
#else
    // On the host build there are no interrupts to mask.
    return 0;
#endif
}

void ex_irq_restore(uint32_t state) {
#if defined(__arm__)
    __asm__ volatile("msr primask, %0" ::"r"(state) : "memory");
#else
    (void)state;
#endif
}

bool ex_in_isr(void) {
#if defined(__arm__)
    uint32_t ipsr;
    __asm__ volatile("mrs %0, ipsr" : "=r"(ipsr));
    return (ipsr & 0x1FFu) != 0u;
#else
    return false;
#endif
}

void ex_nvic_enable(uint32_t line) {
    EX_NVIC->ENABLE_SET = 1u << line;
}

void ex_nvic_disable(uint32_t line) {
    EX_NVIC->ENABLE_CLR = 1u << line;
}

hal_status_t ex_wait_reg(const volatile uint32_t *reg, uint32_t mask, uint32_t value, uint32_t timeout_us) {
    uint64_t end = ex_time_us() + timeout_us;
    while ((*reg & mask) != value) {
        if (ex_time_us() >= end) {
            return HAL_ERR_TIMEOUT;
        }
    }
    return HAL_OK;
}

void ex_pin_write(uint32_t pin, bool level) {
    ex_gpio_regs_t *p = EX_GPIO(pin >> 5);
    uint32_t bit = 1u << (pin & 31u);
    uint32_t state = ex_irq_save();
    p->OUT = level ? (p->OUT | bit) : (p->OUT & ~bit);
    ex_irq_restore(state);
}

void ex_pin_output(uint32_t pin, bool level) {
    ex_gpio_regs_t *p = EX_GPIO(pin >> 5);
    uint32_t bit = 1u << (pin & 31u);
    ex_pin_write(pin, level);
    p->OPENDRAIN &= ~bit;
    p->DIR |= bit;
}

void ex_pin_input(uint32_t pin) {
    uint32_t bit = 1u << (pin & 31u);
    ex_gpio_regs_t *p = EX_GPIO(pin >> 5);
    uint32_t state = ex_irq_save();
    p->DIR &= ~bit;
    p->PULLUP &= ~bit;
    p->PULLDOWN &= ~bit;
    ex_irq_restore(state);
}

bool ex_pin_read(uint32_t pin) {
    return (EX_GPIO(pin >> 5)->IN & (1u << (pin & 31u))) != 0u;
}

#define EX_FLASH_UNLOCK_KEY    0x45584B31u
#define EX_FLASH_OP_TIMEOUT_US 100000u

// Runs one flash command and waits for it to finish. On a real chip that fetches code from this same flash,
// the CPU stalls while the controller works, so no special handling of the caller is needed here; a chip that
// does not stall would require this function to run from RAM.
static hal_status_t flash_command(uint32_t cmd, uint32_t offset) {
    ex_flash_regs_t *f = EX_FLASHC;
    f->KEY = EX_FLASH_UNLOCK_KEY;
    f->ADDR = EX_FLASH_BASE + offset;
    f->CMD = cmd;
    if (ex_wait_reg(&f->STATUS, EX_FLASH_STATUS_BUSY, 0u, EX_FLASH_OP_TIMEOUT_US) != HAL_OK) {
        return HAL_ERR_TIMEOUT;
    }
    return ((f->STATUS & EX_FLASH_STATUS_ERR) != 0u) ? HAL_ERR_IO : HAL_OK;
}

hal_status_t ex_flash_erase_page(uint32_t offset) {
    return flash_command(EX_FLASH_CMD_ERASE, offset);
}

hal_status_t ex_flash_program_word(uint32_t offset, uint32_t word) {
    EX_FLASHC->DATA = word;
    return flash_command(EX_FLASH_CMD_PROGRAM, offset);
}
