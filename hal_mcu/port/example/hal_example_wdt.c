#include "example_common.h"

#if HAL_ENABLE_WDT

// Watchdog of the EX32. It counts milliseconds, can be stopped, has a feed window and can raise an
// interrupt shortly before it resets the chip. Its configuration registers are protected by a key: the
// key must be written immediately before every change of CTRL, LOAD, WINDOW or WARN.
//
// The early warning is requested before the watchdog starts (the HAL contract), so the request is kept
// in RAM until hal_wdt_init writes it to the hardware.

#define WDT_MIN_MS 4u
#define WDT_MAX_MS 32000u

static bool g_running;
static uint32_t g_warn_lead_ms;
static hal_wdt_cb_t g_warn_cb;
static void *g_warn_arg;

static void unlock(void) {
    EX_WDT->KEY = EX_WDT_KEY_UNLOCK;
}

hal_status_t hal_wdt_get_limits(uint32_t *min_ms, uint32_t *max_ms) {
    if (min_ms == NULL || max_ms == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    *min_ms = WDT_MIN_MS;
    *max_ms = WDT_MAX_MS;
    return HAL_OK;
}

hal_status_t hal_wdt_set_early_warning(uint32_t lead_ms, hal_wdt_cb_t cb, void *arg) {
    if (g_running) {
        return HAL_ERR_INVALID_STATE;
    }
    if (lead_ms == 0u || cb == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    g_warn_lead_ms = lead_ms;
    g_warn_cb = cb;
    g_warn_arg = arg;
    return HAL_OK;
}

hal_status_t hal_wdt_init(const hal_wdt_config_t *cfg) {
    uint32_t ctrl = EX_WDT_CTRL_EN;
    uint32_t timeout;
    if (cfg == NULL || cfg->timeout_ms > WDT_MAX_MS) {
        return HAL_ERR_INVALID_ARG;
    }
    if (g_running) {
        return HAL_ERR_INVALID_STATE;
    }
    // A timeout below the hardware minimum is raised to it: the HAL asks never to fall short.
    timeout = (cfg->timeout_ms < WDT_MIN_MS) ? WDT_MIN_MS : cfg->timeout_ms;
    if (cfg->window_ms >= timeout || (g_warn_lead_ms != 0u && g_warn_lead_ms >= timeout)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (cfg->pause_in_sleep) {
        ctrl |= EX_WDT_CTRL_PAUSE_SLEEP;
    }
    if (cfg->pause_in_debug) {
        ctrl |= EX_WDT_CTRL_PAUSE_DEBUG;
    }
    unlock();
    EX_WDT->LOAD = timeout;
    EX_WDT->WINDOW = cfg->window_ms;
    EX_WDT->WARN = g_warn_lead_ms;
    if (g_warn_lead_ms != 0u) {
        ex_nvic_enable(EX_IRQ_WDT);
    }
    unlock();
    EX_WDT->CTRL = ctrl; // Starting is the last step: the counter loads LOAD when CTRL.EN is set.
    g_running = true;
    return HAL_OK;
}

hal_status_t hal_wdt_feed(void) {
    if (!g_running) {
        return HAL_ERR_INVALID_STATE;
    }
    EX_WDT->KEY = EX_WDT_KEY_FEED;
    return HAL_OK;
}

hal_status_t hal_wdt_stop(void) {
    if (!g_running) {
        return HAL_ERR_INVALID_STATE;
    }
    ex_nvic_disable(EX_IRQ_WDT);
    unlock();
    EX_WDT->CTRL = 0;
    g_running = false;
    return HAL_OK;
}

// Early warning: the chip resets when the counter reaches zero, so the callback must be short.
void WDT_IRQHandler(void) {
    if (g_warn_cb != NULL) {
        g_warn_cb(g_warn_arg);
    }
    // The warning is raised once per period; the watchdog has no pending flag to clear on this chip.
    EX_NVIC->PENDING_CLR = 1u << EX_IRQ_WDT;
}

#endif // HAL_ENABLE_WDT
