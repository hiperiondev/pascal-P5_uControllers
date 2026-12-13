#include "dummy_common.h"
#include "hal_dummy.h"

#if HAL_ENABLE_WDT

// Simulated watchdog. A thread waits for the timeout; when the application does not feed the
// watchdog in time, the simulated microcontroller resets (see dummy_reset: the process restarts,
// or exits with HAL_DUMMY_RESET=exit). Feeding earlier than the window also resets. The pause options of
// the configuration have no effect because the simulated CPU never stops under a debugger.

#define WDT_MIN_MS  4u
#define WDT_MAX_MS  32768u
#define WDT_STEP_MS 4u

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cond;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static pthread_t g_thread;
static bool g_running;
static bool g_quit;
static bool g_warned;
static uint32_t g_timeout_ms;
static uint32_t g_window_ms;
static uint64_t g_last_feed_us;
static uint32_t g_lead_ms;
static hal_wdt_cb_t g_early_cb;
static void *g_early_arg;

static void module_init(void) {
    dummy_cond_init(&g_cond);
}

static void *watch_thread(void *unused) {
    (void)unused;
    pthread_mutex_lock(&g_lock);
    while (!g_quit) {
        uint64_t reset_at = g_last_feed_us + (uint64_t)g_timeout_ms * 1000u;
        uint64_t warn_at = (g_lead_ms > 0u && g_early_cb != NULL) ? reset_at - (uint64_t)g_lead_ms * 1000u : 0u;
        uint64_t now = dummy_mono_us();
        if (now >= reset_at) {
            pthread_mutex_unlock(&g_lock);
            DUMMY_TRACE("wdt", "timeout: resetting the system");
            dummy_reset(DUMMY_RESET_WATCHDOG, DUMMY_WAKE_NONE);
        }
        if (warn_at != 0u && !g_warned && now >= warn_at) {
            hal_wdt_cb_t cb = g_early_cb;
            void *arg = g_early_arg;
            g_warned = true;
            pthread_mutex_unlock(&g_lock);
            dummy_isr_enter();
            cb(arg);
            dummy_isr_exit();
            pthread_mutex_lock(&g_lock);
            continue;
        }
        dummy_cond_wait_until(&g_cond, &g_lock, (warn_at != 0u && !g_warned) ? warn_at : reset_at);
    }
    pthread_mutex_unlock(&g_lock);
    return NULL;
}

hal_status_t hal_wdt_init(const hal_wdt_config_t *cfg) {
    uint32_t timeout;
    hal_status_t s = HAL_OK;
    if (cfg == NULL || cfg->timeout_ms == 0u || cfg->timeout_ms > WDT_MAX_MS) {
        return HAL_ERR_INVALID_ARG;
    }
    timeout = (cfg->timeout_ms < WDT_MIN_MS) ? WDT_MIN_MS : cfg->timeout_ms;
    timeout = ((timeout + WDT_STEP_MS - 1u) / WDT_STEP_MS) * WDT_STEP_MS;
    if (cfg->window_ms != 0u && cfg->window_ms >= timeout) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_once(&g_once, module_init);
    pthread_mutex_lock(&g_lock);
    if (g_running) {
        s = HAL_ERR_INVALID_STATE;
    } else if (g_lead_ms >= timeout) {
        s = HAL_ERR_INVALID_ARG;
    } else {
        g_timeout_ms = timeout;
        g_window_ms = cfg->window_ms;
        g_last_feed_us = dummy_mono_us();
        g_quit = false;
        g_warned = false;
        if (pthread_create(&g_thread, NULL, watch_thread, NULL) != 0) {
            s = HAL_ERR_NO_MEM;
        } else {
            g_running = true;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_wdt_feed(void) {
    uint64_t now = dummy_mono_us();
    bool too_early = false;
    pthread_mutex_lock(&g_lock);
    if (!g_running) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_STATE;
    }
    if (g_window_ms != 0u && (now - g_last_feed_us) < (uint64_t)g_window_ms * 1000u) {
        too_early = true;
    } else {
        g_last_feed_us = now;
        g_warned = false;
        pthread_cond_broadcast(&g_cond);
    }
    pthread_mutex_unlock(&g_lock);
    if (too_early) {
        DUMMY_TRACE("wdt", "fed inside the closed window: resetting the system");
        dummy_reset(DUMMY_RESET_WATCHDOG, DUMMY_WAKE_NONE);
    }
    return HAL_OK;
}

hal_status_t hal_wdt_stop(void) {
    pthread_mutex_lock(&g_lock);
    if (!g_running) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_STATE;
    }
    g_quit = true;
    pthread_cond_broadcast(&g_cond);
    pthread_mutex_unlock(&g_lock);
    pthread_join(g_thread, NULL);
    pthread_mutex_lock(&g_lock);
    g_running = false;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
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
    hal_status_t s = HAL_OK;
    if (lead_ms == 0u || cb == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_once(&g_once, module_init);
    pthread_mutex_lock(&g_lock);
    if (g_running) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        g_lead_ms = lead_ms;
        g_early_cb = cb;
        g_early_arg = arg;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

#endif // HAL_ENABLE_WDT
