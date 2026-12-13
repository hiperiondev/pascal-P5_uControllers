#include "example_common.h"

#if HAL_ENABLE_RTC

// Real-time clock of the EX32 family. The base chip has no RTC (HAL_HAS_RTC is 0), so the functions report
// HAL_ERR_NOT_SUPPORTED; a port for such a chip may instead build the clock on the system time base or on
// an external RTC chip over I2C. The branch under HAL_HAS_RTC shows an internal RTC that counts seconds
// since the Unix epoch and has one alarm. The clock keeps running on the backup supply, and VALID tells
// whether anybody has set the time since the backup supply was lost.

#if HAL_HAS_RTC

#define RTC_CTRL_EN        (1u << 0)
#define RTC_CTRL_ALARM_IRQ (1u << 1)
#define RTC_CAL_LIMIT_PPM  1000

static hal_rtc_alarm_cb_t g_cb;
static void *g_cb_arg;

hal_status_t hal_rtc_init(void) {
    EX_RTC->CTRL |= RTC_CTRL_EN; // Do not touch TIME: the clock may already hold a valid time.
    return HAL_OK;
}

hal_status_t hal_rtc_get(hal_datetime_t *dt) {
    if (dt == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    return hal_datetime_from_unix(EX_RTC->TIME, dt);
}

hal_status_t hal_rtc_set(const hal_datetime_t *dt) {
    uint64_t unix_s;
    hal_status_t s;
    if (dt == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    s = hal_datetime_to_unix(dt, &unix_s);
    if (s != HAL_OK) {
        return s;
    }
    if (unix_s > 0xFFFFFFFFu) {
        return HAL_ERR_INVALID_ARG; // The counter is 32 bits wide.
    }
    EX_RTC->TIME = (uint32_t)unix_s;
    EX_RTC->VALID = 1u;
    return HAL_OK;
}

hal_status_t hal_rtc_is_valid(bool *valid) {
    if (valid == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    *valid = (EX_RTC->VALID & 1u) != 0u;
    return HAL_OK;
}

hal_status_t hal_rtc_set_alarm(const hal_datetime_t *dt, hal_rtc_alarm_cb_t cb, void *arg) {
    uint64_t when;
    hal_status_t s;
    uint32_t state;
    if (dt == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    s = hal_datetime_to_unix(dt, &when);
    if (s != HAL_OK) {
        return s;
    }
    if (when > 0xFFFFFFFFu || when <= EX_RTC->TIME) {
        return HAL_ERR_INVALID_ARG; // An alarm in the past would never ring.
    }
    state = ex_irq_save();
    g_cb = cb;
    g_cb_arg = arg;
    EX_RTC->STAT = 1u;
    EX_RTC->ALARM = (uint32_t)when;
    EX_RTC->CTRL |= RTC_CTRL_ALARM_IRQ;
    ex_nvic_enable(EX_IRQ_RTC);
    ex_irq_restore(state);
    return HAL_OK;
}

hal_status_t hal_rtc_cancel_alarm(void) {
    uint32_t state = ex_irq_save();
    EX_RTC->CTRL &= ~RTC_CTRL_ALARM_IRQ;
    EX_RTC->STAT = 1u;
    g_cb = NULL;
    ex_irq_restore(state);
    return HAL_OK;
}

hal_status_t hal_rtc_set_calibration(int32_t ppm) {
    if (ppm < -RTC_CAL_LIMIT_PPM || ppm > RTC_CAL_LIMIT_PPM) {
        return HAL_ERR_INVALID_ARG;
    }
    EX_RTC->CAL = (uint32_t)ppm; // Two's complement, as the register expects.
    return HAL_OK;
}

// The alarm fires once: the interrupt is disabled before the callback runs.
void RTC_IRQHandler(void) {
    hal_rtc_alarm_cb_t cb = g_cb;
    EX_RTC->STAT = 1u;
    EX_RTC->CTRL &= ~RTC_CTRL_ALARM_IRQ;
    if (cb != NULL) {
        cb(g_cb_arg);
    }
}

#else

hal_status_t hal_rtc_init(void) {
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_rtc_get(hal_datetime_t *dt) {
    (void)dt;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_rtc_set(const hal_datetime_t *dt) {
    (void)dt;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_rtc_is_valid(bool *valid) {
    (void)valid;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_rtc_set_alarm(const hal_datetime_t *dt, hal_rtc_alarm_cb_t cb, void *arg) {
    (void)dt;
    (void)cb;
    (void)arg;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_rtc_cancel_alarm(void) {
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_rtc_set_calibration(int32_t ppm) {
    (void)ppm;
    return HAL_ERR_NOT_SUPPORTED;
}

#endif // HAL_HAS_RTC

#endif // HAL_ENABLE_RTC
