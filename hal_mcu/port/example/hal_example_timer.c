#include "example_common.h"

#if HAL_ENABLE_TIMER

// Time base and software timers of the EX32. A free-running 64-bit counter ticks at 1 MHz and gives both the
// time of the system and the delays. Software timers use the compare slots of the same counter: each slot
// compares the low 32 bits, so a period can be at most 2^31 microseconds (about 35 minutes). The compare
// interrupt calls the callback in interrupt context (HAL_TIMER_CB_IN_ISR is 1).
//
// hal_timer_t::priv holds the slot number plus one, so that NULL means "not started".

#define TIMER_MAX_PERIOD_US 0x7FFFFFFFu

typedef struct {
    bool periodic;
    uint32_t period_us;
    hal_timer_cb_t cb;
    void *arg;
} slot_t;

static slot_t g_slot[EX_TIM_SLOTS];

uint64_t hal_time_us(void) {
    return ex_time_us();
}

void hal_delay_us(uint32_t us) {
    ex_delay_us(us);
}

void hal_delay_ms(uint32_t ms) {
    ex_delay_us(ms * 1000u);
}

hal_status_t hal_timer_start(hal_timer_t *t, hal_timer_mode_t mode, uint32_t period_us, hal_timer_cb_t cb, void *arg) {
    uint32_t state;
    if (t == NULL || cb == NULL || period_us == 0u || period_us > TIMER_MAX_PERIOD_US ||
        (mode != HAL_TIMER_ONESHOT && mode != HAL_TIMER_PERIODIC)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (t->priv != NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    state = ex_irq_save();
    for (uint32_t i = 0; i < EX_TIM_SLOTS; i++) {
        if ((EX_TIM->CMP_EN & (1u << i)) == 0u) {
            g_slot[i].periodic = (mode == HAL_TIMER_PERIODIC);
            g_slot[i].period_us = period_us;
            g_slot[i].cb = cb;
            g_slot[i].arg = arg;
            EX_TIM->CMP[i] = (uint32_t)ex_time_us() + period_us;
            EX_TIM->STAT = 1u << i;
            EX_TIM->CMP_EN |= 1u << i;
            t->priv = (void *)(uintptr_t)(i + 1u);
            ex_nvic_enable(EX_IRQ_TIM);
            ex_irq_restore(state);
            return HAL_OK;
        }
    }
    ex_irq_restore(state);
    return HAL_ERR_NO_MEM;
}

hal_status_t hal_timer_stop(hal_timer_t *t) {
    uint32_t slot;
    uint32_t state;
    if (t == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (t->priv == NULL) {
        return HAL_OK; // Stopping a timer that is not running is not an error.
    }
    slot = (uint32_t)(uintptr_t)t->priv - 1u;
    state = ex_irq_save();
    EX_TIM->CMP_EN &= ~(1u << slot);
    EX_TIM->STAT = 1u << slot;
    ex_irq_restore(state);
    t->priv = NULL;
    return HAL_OK;
}

// Compare interrupt: serves every slot that matched.
void TIM_IRQHandler(void) {
    uint32_t matched = EX_TIM->STAT & EX_TIM->CMP_EN;
    EX_TIM->STAT = matched;
    for (uint32_t i = 0; i < EX_TIM_SLOTS; i++) {
        if ((matched & (1u << i)) == 0u) {
            continue;
        }
        if (g_slot[i].periodic) {
            // The next match is computed from the previous one so the period does not drift.
            EX_TIM->CMP[i] += g_slot[i].period_us;
        } else {
            EX_TIM->CMP_EN &= ~(1u << i);
        }
        g_slot[i].cb(g_slot[i].arg);
    }
}

#endif // HAL_ENABLE_TIMER
