#include "example_common.h"

#if HAL_ENABLE_SYS

// System services of the EX32: reset, reset cause, identifier, frequency, sleep modes with wake sources,
// retained registers and the jump to another application.
//
// Reset cause: the controller keeps flags of every reset since they were last cleared, so the port reads
// them once, keeps the decoded cause in RAM and clears the flags. The cause then stays available for the
// whole run, even when the application asks for it several times.
//
// Wake sources: only the pins of GPIO port 0 can wake the chip, and the controller has one polarity bit
// per pin, so rising and high are the same request, and so are falling and low. The sources are valid for
// the next sleep only. The wake timer counts milliseconds.
//
// Sleep: the chip sleeps with the CPU mask set, so a wake-up that happens between the configuration and
// the WFI instruction is not lost. DEEP and HIBERNATE wake with a reset; the cause is then
// HAL_RESET_WAKEUP and hal_system_get_wake_source tells which source did it.

#define SYS_UID_BYTES    16u
#define SYS_WAKE_PINS    32u
#define SYS_CLK_DIV_MAX  15u
#define SYS_VTOR_ADDR    0xE000ED08u
#define SYS_VECTOR_ALIGN 256u

static bool g_cause_read;
static hal_reset_cause_t g_cause = HAL_RESET_UNKNOWN;
static uint32_t g_wake_pin_mask;
static bool g_wake_timer_armed;

static void wait_for_interrupt(void) {
#if defined(__arm__)
    __asm__ volatile("wfi" ::: "memory");
#endif
}

// Decodes and clears the reset flags the first time they are needed.
static void load_cause(void) {
    uint32_t f;
    if (g_cause_read) {
        return;
    }
    f = EX_SYS->RESET_FLAGS;
    EX_SYS->RESET_FLAGS = f;
    // Several flags can be set at once; the most specific explanation comes first.
    if ((f & EX_SYS_RESET_WAKE) != 0u) {
        g_cause = HAL_RESET_WAKEUP;
    } else if ((f & EX_SYS_RESET_WDT) != 0u) {
        g_cause = HAL_RESET_WATCHDOG;
    } else if ((f & EX_SYS_RESET_LOCKUP) != 0u) {
        g_cause = HAL_RESET_LOCKUP;
    } else if ((f & EX_SYS_RESET_BROWNOUT) != 0u) {
        g_cause = HAL_RESET_BROWNOUT;
    } else if ((f & EX_SYS_RESET_SOFT) != 0u) {
        g_cause = HAL_RESET_SOFTWARE;
    } else if ((f & EX_SYS_RESET_PIN) != 0u) {
        g_cause = HAL_RESET_EXTERNAL;
    } else if ((f & EX_SYS_RESET_POWER_ON) != 0u) {
        g_cause = HAL_RESET_POWER_ON;
    } else {
        g_cause = HAL_RESET_UNKNOWN;
    }
    g_cause_read = true;
}

hal_status_t hal_init(void) {
    // Clocks and the time base are already running when the application starts; the only job left is to
    // capture the reset cause before anything else clears it.
    load_cause();
    return HAL_OK;
}

HAL_NORETURN void hal_system_reset(void) {
    (void)ex_irq_save();
    EX_SYS->RESET = EX_SYS_RESET_KEY;
    for (;;) {
        // The controller resets the chip within a few clock cycles.
    }
}

hal_status_t hal_system_get_reset_cause(hal_reset_cause_t *cause) {
    if (cause == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    load_cause();
    *cause = g_cause;
    return HAL_OK;
}

hal_status_t hal_system_get_uid(uint8_t *buf, size_t *len) {
    if (buf == NULL || len == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (*len < SYS_UID_BYTES) {
        *len = SYS_UID_BYTES;
        return HAL_ERR_OVERFLOW;
    }
    for (uint32_t w = 0; w < 4u; w++) {
        uint32_t v = EX_SYS->UID[w];
        for (uint32_t b = 0; b < 4u; b++) {
            buf[w * 4u + b] = (uint8_t)(v >> (8u * b));
        }
    }
    *len = SYS_UID_BYTES;
    return HAL_OK;
}

hal_status_t hal_system_get_info(hal_system_info_t *info) {
    if (info == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    info->flash_bytes = EX_CHIP_FLASH_BYTES;
    info->ram_bytes = EX_CHIP_RAM_BYTES;
    info->cores = HAL_CORE_COUNT;
    return HAL_OK;
}

uint32_t hal_system_cpu_freq_hz(void) {
    return EX_SYSCLK_HZ / (EX_SYS->CLK_DIV + 1u);
}

hal_status_t hal_system_set_cpu_freq_hz(uint32_t hz) {
    uint32_t div;
    if (hz == 0u || hz > EX_SYSCLK_HZ) {
        return HAL_ERR_INVALID_ARG;
    }
    // The smallest divisor that does not exceed the request.
    div = (EX_SYSCLK_HZ + hz - 1u) / hz - 1u;
    if (div > SYS_CLK_DIV_MAX) {
        return HAL_ERR_INVALID_ARG;
    }
    // The 1 MHz time base and the peripheral clocks come from the undivided clock, so the HAL timers,
    // delays and baud rates keep their values when the CPU is slowed down.
    EX_SYS->CLK_DIV = div;
    return HAL_OK;
}

uint8_t hal_core_id(void) {
    return 0;
}

hal_status_t hal_sleep_wakeup_pin(hal_pin_t pin, hal_wake_edge_t edge) {
    uint32_t bit;
    bool high;
    uint32_t state;
    if (pin >= EX_PIN_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    if (pin >= SYS_WAKE_PINS) {
        return HAL_ERR_NOT_SUPPORTED; // Only the pins of port 0 stay alive in sleep.
    }
    switch (edge) {
        case HAL_WAKE_RISING:
        case HAL_WAKE_HIGH:
            high = true;
            break;
        case HAL_WAKE_FALLING:
        case HAL_WAKE_LOW:
            high = false;
            break;
        default:
            return HAL_ERR_INVALID_ARG;
    }
    bit = 1u << pin;
    state = ex_irq_save();
    EX_SYS->WAKE_PIN_POL = high ? (EX_SYS->WAKE_PIN_POL | bit) : (EX_SYS->WAKE_PIN_POL & ~bit);
    EX_GPIO(0)->WAKE_EN |= bit;
    g_wake_pin_mask |= bit;
    ex_irq_restore(state);
    return HAL_OK;
}

hal_status_t hal_sleep_wakeup_timer(uint32_t ms) {
    if (ms == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    EX_SYS->WAKE_TIMER = ms;
    g_wake_timer_armed = true;
    return HAL_OK;
}

hal_status_t hal_system_sleep(hal_sleep_mode_t mode) {
    uint32_t hw_mode;
    uint32_t state;
    bool deep = false;
    switch (mode) {
        case HAL_SLEEP_IDLE:
            hw_mode = EX_SYS_SLEEP_WFI;
            break;
        case HAL_SLEEP_LIGHT:
            hw_mode = EX_SYS_SLEEP_LIGHT;
            break;
        case HAL_SLEEP_DEEP:
            hw_mode = EX_SYS_SLEEP_DEEP;
            deep = true;
            break;
        case HAL_SLEEP_HIBERNATE:
            hw_mode = EX_SYS_SLEEP_HIBERNATE;
            deep = true;
            break;
        default:
            return HAL_ERR_INVALID_ARG;
    }
    // The chip would never wake without a source; refuse instead of hanging.
    if (deep && g_wake_pin_mask == 0u && !g_wake_timer_armed) {
        return HAL_ERR_INVALID_STATE;
    }
    state = ex_irq_save();
    EX_SYS->SLEEP_MODE = hw_mode;
    wait_for_interrupt();
    // Only reached after a wake-up that does not reset the chip.
    EX_SYS->SLEEP_MODE = EX_SYS_SLEEP_WFI;
    EX_GPIO(0)->WAKE_EN &= ~g_wake_pin_mask;
    g_wake_pin_mask = 0;
    EX_SYS->WAKE_TIMER = 0;
    g_wake_timer_armed = false;
    ex_irq_restore(state);
    return HAL_OK;
}

hal_status_t hal_system_get_wake_source(hal_wake_source_t *src) {
    if (src == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    switch (EX_SYS->WAKE_SRC) {
        case EX_SYS_WAKE_PIN:
            *src = HAL_WAKE_SRC_PIN;
            break;
        case EX_SYS_WAKE_TIMER:
            *src = HAL_WAKE_SRC_TIMER;
            break;
        case EX_SYS_WAKE_RTC:
            *src = HAL_WAKE_SRC_RTC;
            break;
        case EX_SYS_WAKE_NONE:
            *src = HAL_WAKE_SRC_NONE;
            break;
        default:
            *src = HAL_WAKE_SRC_OTHER;
            break;
    }
    return HAL_OK;
}

hal_status_t hal_system_retained_get(uint8_t index, uint32_t *value) {
    if (value == NULL || index >= HAL_RETAINED_WORDS) {
        return HAL_ERR_INVALID_ARG;
    }
    *value = EX_SYS->RETAINED[index];
    return HAL_OK;
}

hal_status_t hal_system_retained_set(uint8_t index, uint32_t value) {
    if (index >= HAL_RETAINED_WORDS) {
        return HAL_ERR_INVALID_ARG;
    }
    EX_SYS->RETAINED[index] = value;
    return HAL_OK;
}

hal_status_t hal_system_jump(uintptr_t vector_table_addr) {
#if defined(__arm__)
    uint32_t sp;
    uint32_t entry;
    if ((vector_table_addr % SYS_VECTOR_ALIGN) != 0u) {
        return HAL_ERR_ALIGN;
    }
    sp = ((const volatile uint32_t *)vector_table_addr)[0];
    entry = ((const volatile uint32_t *)vector_table_addr)[1];
    (void)ex_irq_save();
    EX_NVIC->ENABLE_CLR = 0xFFFFFFFFu;
    EX_NVIC->PENDING_CLR = 0xFFFFFFFFu;
    *(volatile uint32_t *)SYS_VTOR_ADDR = (uint32_t)vector_table_addr;
    __asm__ volatile("msr msp, %0\n\tbx %1" ::"r"(sp), "r"(entry) : "memory");
    return HAL_ERR_INVALID_STATE; // Not reached.
#else
    (void)vector_table_addr;
    (void)SYS_VTOR_ADDR;
    return HAL_ERR_NOT_SUPPORTED; // Only an ARM core can load a stack pointer and branch like this.
#endif
}

#endif // HAL_ENABLE_SYS
