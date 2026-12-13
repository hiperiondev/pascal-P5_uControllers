#include "dummy_common.h"
#include "hal_dummy.h"

#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#if HAL_ENABLE_SYS

// System services of the simulated microcontroller.
//  - Reset: hal_system_reset re-executes the process (see dummy_reset); the reset cause, the wake-up
//    source and the retained words survive the restart.
//  - Sleep: IDLE and LIGHT stop the calling thread until a wake-up source fires; DEEP and HIBERNATE
//    also do that, and then restart the process with the cause WAKEUP, as a chip that loses its RAM.
//    Wake-up sources are pins (hal_sleep_wakeup_pin, triggered by pin changes seen by the GPIO group),
//    one timer (hal_sleep_wakeup_timer) and RTC alarms. They are valid for one sleep only.
//    IDLE returns after at most one millisecond. LIGHT without pins or timer behaves like IDLE.
//    DEEP and HIBERNATE without a pin or a timer return HAL_ERR_INVALID_STATE instead of blocking the
//    process forever.
//  - Identity: the UID is the machine id of the host, the sizes are those of the host RAM and of the
//    simulated flash regions, and the CPU frequency is a value that can be changed freely.

#define SYS_UID_BYTES     16u
#define SYS_FREQ_MIN_HZ   1000u
#define SYS_FREQ_MAX_HZ   4000000000u
#define SYS_FREQ_FALLBACK 1000000000u
#define SYS_IDLE_SLEEP_US 1000u

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static bool g_init;
static uint32_t g_cpu_hz;
static bool g_timer_armed;
static uint32_t g_timer_ms;
static hal_wake_source_t g_wake_src;

static uint32_t host_cpu_hz(void) {
    FILE *f = fopen("/proc/cpuinfo", "r");
    char line[256];
    double mhz = 0.0;
    if (f != NULL) {
        while (fgets(line, sizeof line, f) != NULL) {
            if (strncmp(line, "cpu MHz", 7) == 0) {
                const char *colon = strchr(line, ':');
                if (colon != NULL) {
                    mhz = atof(colon + 1);
                }
                break;
            }
        }
        fclose(f);
    }
    if (mhz < 1.0) {
        return SYS_FREQ_FALLBACK;
    }
    return (uint32_t)(mhz * 1e6);
}

hal_status_t hal_init(void) {
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        g_cpu_hz = host_cpu_hz();
        g_wake_src = (hal_wake_source_t)dummy_boot_wake_source();
        g_init = true;
    }
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

HAL_NORETURN void hal_system_reset(void) {
    dummy_reset(DUMMY_RESET_SOFTWARE, DUMMY_WAKE_NONE);
}

hal_status_t hal_system_get_reset_cause(hal_reset_cause_t *cause) {
    if (cause == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    *cause = (hal_reset_cause_t)dummy_boot_reset_cause();
    return HAL_OK;
}

// Converts the hexadecimal machine id into bytes. Returns the number of bytes obtained.
static size_t read_machine_id(uint8_t *out, size_t cap) {
    FILE *f = fopen("/etc/machine-id", "r");
    char text[64];
    size_t n = 0;
    if (f == NULL) {
        return 0;
    }
    if (fgets(text, sizeof text, f) != NULL) {
        for (size_t i = 0; text[i] != '\0' && text[i + 1u] != '\0' && n < cap; i += 2u) {
            unsigned v;
            char pair[3] = {text[i], text[i + 1u], '\0'};
            if (sscanf(pair, "%2x", &v) != 1) {
                break;
            }
            out[n++] = (uint8_t)v;
        }
    }
    fclose(f);
    return n;
}

hal_status_t hal_system_get_uid(uint8_t *buf, size_t *len) {
    uint8_t uid[SYS_UID_BYTES];
    size_t n;
    if (buf == NULL || len == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    n = read_machine_id(uid, sizeof uid);
    if (n == 0u) {
        // Without a machine id the host name stands in for the unique number.
        char host[SYS_UID_BYTES + 1];
        memset(host, 0, sizeof host);
        if (gethostname(host, SYS_UID_BYTES) != 0 || host[0] == '\0') {
            return HAL_ERR_NOT_SUPPORTED;
        }
        memcpy(uid, host, SYS_UID_BYTES);
        n = SYS_UID_BYTES;
    }
    if (n > *len) {
        n = *len;
    }
    memcpy(buf, uid, n);
    *len = n;
    return HAL_OK;
}

hal_status_t hal_system_get_info(hal_system_info_t *info) {
    long pages;
    long page_size;
    uint64_t ram;
    if (info == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pages = sysconf(_SC_PHYS_PAGES);
    page_size = sysconf(_SC_PAGESIZE);
    ram = (pages > 0 && page_size > 0) ? (uint64_t)pages * (uint64_t)page_size : 0u;
    info->flash_bytes = (uint32_t)(HAL_DUMMY_FLASH0_BYTES + HAL_DUMMY_FLASH1_BYTES + HAL_DUMMY_FLASH2_BYTES);
    info->ram_bytes = (ram > UINT32_MAX) ? UINT32_MAX : (uint32_t)ram;
    info->cores = HAL_CORE_COUNT;
    return HAL_OK;
}

uint32_t hal_system_cpu_freq_hz(void) {
    uint32_t hz;
    hal_init();
    pthread_mutex_lock(&g_lock);
    hz = g_cpu_hz;
    pthread_mutex_unlock(&g_lock);
    return hz;
}

hal_status_t hal_system_set_cpu_freq_hz(uint32_t hz) {
    if (hz < SYS_FREQ_MIN_HZ || hz > SYS_FREQ_MAX_HZ) {
        return HAL_ERR_INVALID_ARG;
    }
    hal_init();
    pthread_mutex_lock(&g_lock);
    g_cpu_hz = hz;
    pthread_mutex_unlock(&g_lock);
    DUMMY_TRACE("sys", "cpu frequency %u Hz", (unsigned)hz);
    return HAL_OK;
}

uint8_t hal_core_id(void) {
    return 0;
}

hal_status_t hal_sleep_wakeup_pin(hal_pin_t pin, hal_wake_edge_t edge) {
    if (pin >= HAL_DUMMY_PIN_COUNT || (int)edge < (int)HAL_WAKE_RISING || (int)edge > (int)HAL_WAKE_LOW) {
        return HAL_ERR_INVALID_ARG;
    }
    return dummy_wake_pin_arm((uint32_t)pin, (int)edge) ? HAL_OK : HAL_ERR_NO_MEM;
}

hal_status_t hal_sleep_wakeup_timer(uint32_t ms) {
    if (ms == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    g_timer_armed = true;
    g_timer_ms = ms;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_system_sleep(hal_sleep_mode_t mode) {
    bool timer_armed;
    uint32_t timer_ms;
    size_t pins;
    uint64_t deadline = 0;
    int woke;
    hal_wake_source_t src;
    bool restarts;
    if ((int)mode < (int)HAL_SLEEP_IDLE || (int)mode > (int)HAL_SLEEP_HIBERNATE) {
        return HAL_ERR_INVALID_ARG;
    }
    hal_init();
    pthread_mutex_lock(&g_lock);
    timer_armed = g_timer_armed;
    timer_ms = g_timer_ms;
    pthread_mutex_unlock(&g_lock);
    pins = dummy_wake_pin_count();
    restarts = (mode == HAL_SLEEP_DEEP || mode == HAL_SLEEP_HIBERNATE);
    if (restarts && !timer_armed && pins == 0u) {
        return HAL_ERR_INVALID_STATE;
    }
    if (mode == HAL_SLEEP_IDLE || (mode == HAL_SLEEP_LIGHT && !timer_armed && pins == 0u)) {
        deadline = dummy_mono_us() + SYS_IDLE_SLEEP_US;
    } else if (timer_armed) {
        deadline = dummy_deadline_ms(timer_ms);
    }
    DUMMY_TRACE("sys", "sleep mode %d, %zu wake pins, timer %s", (int)mode, pins, timer_armed ? "armed" : "off");
    woke = dummy_wake_wait(deadline);
    if (woke == DUMMY_WAKE_NONE && timer_armed && mode != HAL_SLEEP_IDLE) {
        woke = DUMMY_WAKE_TIMER;
    }
    src = (hal_wake_source_t)woke;
    // The wake-up configuration is valid for one sleep only.
    dummy_wake_clear();
    pthread_mutex_lock(&g_lock);
    g_timer_armed = false;
    g_wake_src = src;
    pthread_mutex_unlock(&g_lock);
    if (restarts) {
        dummy_reset(DUMMY_RESET_WAKEUP, woke);
    }
    return HAL_OK;
}

hal_status_t hal_system_get_wake_source(hal_wake_source_t *src) {
    if (src == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    hal_init();
    pthread_mutex_lock(&g_lock);
    *src = g_wake_src;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_system_retained_get(uint8_t index, uint32_t *value) {
    if (value == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    return dummy_retained_get(index, value) ? HAL_OK : HAL_ERR_INVALID_ARG;
}

hal_status_t hal_system_retained_set(uint8_t index, uint32_t value) {
    return dummy_retained_set(index, value) ? HAL_OK : HAL_ERR_INVALID_ARG;
}

hal_status_t hal_system_jump(uintptr_t vector_table_addr) {
    // There is no vector table to load on a host process.
    (void)vector_table_addr;
    return HAL_ERR_NOT_SUPPORTED;
}

#endif // HAL_ENABLE_SYS
