#include "dummy_common.h"
#include "hal_dummy.h"

#include <stdlib.h>

#if HAL_ENABLE_RTC

// Simulated real-time clock. It starts from the host clock when hal_rtc_init is called and then runs
// by itself on the monotonic clock, like a hardware RTC: changing the host clock afterwards does not
// move it, and hal_rtc_set changes only the RTC. The drift calibration scales the elapsed time in
// parts per million. One alarm is supported; a thread waits for it and calls the callback in the
// emulated interrupt context.

#define RTC_PPM_LIMIT     1000
#define RTC_VALID_FROM_YR 2020

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cond;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static bool g_init;
static bool g_valid;
static int64_t g_base_unix_us;
static uint64_t g_base_mono_us;
static int32_t g_ppm;

static bool g_alarm_active;
static bool g_alarm_thread_live;
static bool g_alarm_quit;
static uint64_t g_alarm_unix;
static hal_rtc_alarm_cb_t g_alarm_cb;
static void *g_alarm_arg;
static pthread_t g_alarm_thread;

static void module_init(void) {
    dummy_cond_init(&g_cond);
}

// Current RTC time in microseconds since the Unix epoch. The lock must be held.
static int64_t now_unix_us(void) {
    double elapsed = (double)(dummy_mono_us() - g_base_mono_us);
    return g_base_unix_us + (int64_t)(elapsed * (1.0 + (double)g_ppm / 1e6));
}

// Moves the time reference to "now" so that a parameter change does not alter the current time. The lock must be held.
static void rebase(void) {
    g_base_unix_us = now_unix_us();
    g_base_mono_us = dummy_mono_us();
}

hal_status_t hal_rtc_init(void) {
    struct timespec ts;
    hal_datetime_t dt;
    pthread_once(&g_once, module_init);
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        clock_gettime(CLOCK_REALTIME, &ts);
        g_base_unix_us = (int64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;
        g_base_mono_us = dummy_mono_us();
        g_ppm = 0;
        g_valid = hal_datetime_from_unix((uint64_t)ts.tv_sec, &dt) == HAL_OK && dt.year >= RTC_VALID_FROM_YR;
        g_init = true;
    }
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_rtc_get(hal_datetime_t *dt) {
    int64_t us;
    if (dt == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_STATE;
    }
    us = now_unix_us();
    pthread_mutex_unlock(&g_lock);
    return hal_datetime_from_unix((uint64_t)(us / 1000000), dt);
}

hal_status_t hal_rtc_set(const hal_datetime_t *dt) {
    uint64_t unix_s;
    hal_status_t s = hal_datetime_to_unix(dt, &unix_s);
    if (s != HAL_OK) {
        return s;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_STATE;
    }
    g_base_unix_us = (int64_t)unix_s * 1000000;
    g_base_mono_us = dummy_mono_us();
    g_valid = true;
    pthread_cond_broadcast(&g_cond);
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_rtc_is_valid(bool *valid) {
    if (valid == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_STATE;
    }
    *valid = g_valid;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

// ---------------------------------------------------------------------------------------------
// Alarm
// ---------------------------------------------------------------------------------------------

static void *alarm_thread(void *unused) {
    (void)unused;
    pthread_mutex_lock(&g_lock);
    while (!g_alarm_quit && g_alarm_active) {
        int64_t remaining_us = (int64_t)g_alarm_unix * 1000000 - now_unix_us();
        if (remaining_us <= 0) {
            hal_rtc_alarm_cb_t cb = g_alarm_cb;
            void *arg = g_alarm_arg;
            g_alarm_active = false;
            pthread_mutex_unlock(&g_lock);
            DUMMY_TRACE("rtc", "alarm fired");
            dummy_wake_signal(DUMMY_WAKE_RTC);
            if (cb != NULL) {
                dummy_isr_enter();
                cb(arg);
                dummy_isr_exit();
            }
            return NULL;
        }
        // The wait is bounded so a changed time or calibration is noticed.
        dummy_cond_wait_until(&g_cond, &g_lock,
                              dummy_mono_us() + (uint64_t)((remaining_us > 500000) ? 500000 : remaining_us));
    }
    pthread_mutex_unlock(&g_lock);
    return NULL;
}

// Stops the alarm thread and waits for it. The lock must be held; it is released while joining.
static void stop_alarm_locked(void) {
    if (g_alarm_thread_live) {
        g_alarm_quit = true;
        g_alarm_active = false;
        pthread_cond_broadcast(&g_cond);
        pthread_mutex_unlock(&g_lock);
        pthread_join(g_alarm_thread, NULL);
        pthread_mutex_lock(&g_lock);
        g_alarm_thread_live = false;
        g_alarm_quit = false;
    }
    g_alarm_active = false;
}

hal_status_t hal_rtc_set_alarm(const hal_datetime_t *dt, hal_rtc_alarm_cb_t cb, void *arg) {
    uint64_t target;
    hal_status_t s = hal_datetime_to_unix(dt, &target);
    if (s != HAL_OK) {
        return s;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_STATE;
    }
    if ((int64_t)target * 1000000 <= now_unix_us()) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_ARG;
    }
    stop_alarm_locked();
    g_alarm_unix = target;
    g_alarm_cb = cb;
    g_alarm_arg = arg;
    g_alarm_active = true;
    if (pthread_create(&g_alarm_thread, NULL, alarm_thread, NULL) != 0) {
        g_alarm_active = false;
        s = HAL_ERR_NO_MEM;
    } else {
        g_alarm_thread_live = true;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_rtc_cancel_alarm(void) {
    pthread_mutex_lock(&g_lock);
    stop_alarm_locked();
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_rtc_set_calibration(int32_t ppm) {
    if (ppm < -RTC_PPM_LIMIT || ppm > RTC_PPM_LIMIT) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_STATE;
    }
    rebase();
    g_ppm = ppm;
    pthread_cond_broadcast(&g_cond);
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

#endif // HAL_ENABLE_RTC
