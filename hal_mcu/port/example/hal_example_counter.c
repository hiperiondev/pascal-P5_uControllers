#include "example_common.h"

#if HAL_ENABLE_COUNTER

// Pulse counter of the EX32 family. The base chip has none (HAL_HAS_COUNTER is 0), so the functions report
// HAL_ERR_NOT_SUPPORTED. The branch under HAL_HAS_COUNTER shows a chip with one 32-bit hardware counter on
// a fixed input pin. The counter has a glitch filter measured in peripheral clock cycles and counts
// edges only; quadrature decoding is not available (HAL_HAS_QUADRATURE is 0).

#if HAL_HAS_COUNTER

#define CNT_PIN          20u
#define CNT_CTRL_EN      (1u << 0)
#define CNT_CTRL_EDGE(n) ((uint32_t)(n) << 1)
#define CNT_CTRL_PULLUP  (1u << 3)

static bool g_used;

hal_status_t hal_counter_init(hal_counter_t *c, const hal_counter_config_t *cfg) {
    uint32_t edge;
    if (c == NULL || cfg == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (cfg->mode == HAL_COUNTER_QUADRATURE) {
        return HAL_ERR_NOT_SUPPORTED;
    }
    if (cfg->pin != CNT_PIN) {
        return HAL_ERR_INVALID_ARG; // The input is wired to one pin.
    }
    if (g_used) {
        return HAL_ERR_BUSY;
    }
    switch (cfg->mode) {
        case HAL_COUNTER_RISING:
            edge = 0;
            break;
        case HAL_COUNTER_FALLING:
            edge = 1;
            break;
        default:
            edge = 2;
            break;
    }
    // Cycles of the 48 MHz clock, rounded up so that a pulse shorter than requested is always filtered.
    EX_CNT->FILT = (uint32_t)(((uint64_t)cfg->glitch_filter_ns * (EX_SYSCLK_HZ / 1000000u) + 999u) / 1000u);
    EX_CNT->COUNT = 0;
    EX_CNT->CTRL = CNT_CTRL_EN | CNT_CTRL_EDGE(edge) | (cfg->pull_up ? CNT_CTRL_PULLUP : 0u);
    g_used = true;
    c->pin = cfg->pin;
    c->priv = &g_used;
    return HAL_OK;
}

hal_status_t hal_counter_read(const hal_counter_t *c, int32_t *count) {
    if (c == NULL || count == NULL || c->priv == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    *count = (int32_t)EX_CNT->COUNT; // A 32-bit register is read in one access: ISR-safe.
    return HAL_OK;
}

hal_status_t hal_counter_reset(hal_counter_t *c) {
    if (c == NULL || c->priv == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    EX_CNT->COUNT = 0;
    return HAL_OK;
}

hal_status_t hal_counter_deinit(hal_counter_t *c) {
    if (c == NULL || c->priv == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    EX_CNT->CTRL = 0;
    g_used = false;
    c->priv = NULL;
    return HAL_OK;
}

#else

hal_status_t hal_counter_init(hal_counter_t *c, const hal_counter_config_t *cfg) {
    (void)c;
    (void)cfg;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_counter_read(const hal_counter_t *c, int32_t *count) {
    (void)c;
    (void)count;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_counter_reset(hal_counter_t *c) {
    (void)c;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_counter_deinit(hal_counter_t *c) {
    (void)c;
    return HAL_ERR_NOT_SUPPORTED;
}

#endif // HAL_HAS_COUNTER

#endif // HAL_ENABLE_COUNTER
