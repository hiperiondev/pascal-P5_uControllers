#include "test_util.h"

// This program restarts itself (simulated resets re-execute the process) and checks, in each phase, the
// reset cause and the data that must survive: retained word 0 holds a marker and word 1 the number of
// failures found by the earlier phases. The Makefile runs it with HAL_DUMMY_RESET=exit, so the program
// removes that variable to get real restarts.

#define MARKER 0xC0FFEEu

static void raise_pin(void *arg) {
    (void)arg;
    hal_dummy_gpio_set_external(7, HAL_DUMMY_PIN_HIGH);
}

static void carry_failures(void) {
    uint32_t earlier = 0;
    CHECK_OK(hal_system_retained_get(1, &earlier));
    g_failures += (int)earlier;
}

static void save_failures(void) {
    hal_system_retained_set(1, (uint32_t)g_failures);
}

int main(void) {
    hal_reset_cause_t cause = HAL_RESET_UNKNOWN;
    hal_wake_source_t src = HAL_WAKE_SRC_NONE;
    uint32_t marker = 0;
    CHECK_OK(hal_init());
    CHECK_OK(hal_system_get_reset_cause(&cause));

    if (cause == HAL_RESET_POWER_ON) {
        uint8_t uid[32];
        size_t uid_len = sizeof uid;
        hal_system_info_t info;
        hal_timer_t timer = {NULL};
        TEST_SECTION("sys: power on");
        CHECK_OK(hal_system_get_uid(uid, &uid_len));
        CHECK(uid_len > 0 && uid_len <= 16);
        uid_len = 4;
        CHECK_OK(hal_system_get_uid(uid, &uid_len));
        CHECK(uid_len == 4);
        CHECK_OK(hal_system_get_info(&info));
        CHECK(info.cores == 1 && info.ram_bytes > 0 && info.flash_bytes > 0);
        CHECK(hal_system_cpu_freq_hz() > 0);
        CHECK_OK(hal_system_set_cpu_freq_hz(48000000));
        CHECK(hal_system_cpu_freq_hz() == 48000000u);
        CHECK_ST(hal_system_set_cpu_freq_hz(5), HAL_ERR_INVALID_ARG);
        CHECK(hal_core_id() == 0);
        CHECK_ST(hal_system_jump(0x1000), HAL_ERR_NOT_SUPPORTED);
        CHECK_ST(hal_system_retained_get(HAL_RETAINED_WORDS, &marker), HAL_ERR_INVALID_ARG);
        CHECK_OK(hal_system_retained_set(0, MARKER));
        CHECK_OK(hal_system_get_wake_source(&src));
        CHECK(src == HAL_WAKE_SRC_NONE);
        // Sleep: IDLE returns quickly, LIGHT wakes by timer and by pin, DEEP without a source is refused.
        CHECK_OK(hal_system_sleep(HAL_SLEEP_IDLE));
        CHECK_ST(hal_system_sleep(HAL_SLEEP_DEEP), HAL_ERR_INVALID_STATE);
        CHECK_ST(hal_system_sleep(HAL_SLEEP_HIBERNATE), HAL_ERR_INVALID_STATE);
        CHECK_OK(hal_sleep_wakeup_timer(40));
        {
            uint64_t t0 = hal_time_us();
            CHECK_OK(hal_system_sleep(HAL_SLEEP_LIGHT));
            CHECK(hal_time_us() - t0 >= 35000);
        }
        CHECK_OK(hal_system_get_wake_source(&src));
        CHECK(src == HAL_WAKE_SRC_TIMER);
        CHECK_OK(hal_gpio_init(7, HAL_GPIO_INPUT, HAL_GPIO_PULL_DOWN));
        CHECK_OK(hal_sleep_wakeup_pin(7, HAL_WAKE_RISING));
        CHECK_ST(hal_sleep_wakeup_pin(HAL_DUMMY_PIN_COUNT, HAL_WAKE_RISING), HAL_ERR_INVALID_ARG);
        CHECK_OK(hal_timer_start(&timer, HAL_TIMER_ONESHOT, 40000, raise_pin, NULL));
        CHECK_OK(hal_system_sleep(HAL_SLEEP_LIGHT));
        CHECK_OK(hal_system_get_wake_source(&src));
        CHECK(src == HAL_WAKE_SRC_PIN);
        // From here on the process restarts.
        unsetenv("HAL_DUMMY_RESET");
        CHECK_OK(hal_sleep_wakeup_timer(50));
        save_failures();
        printf("  deep sleep, expecting a restart\n");
        fflush(stdout);
        hal_system_sleep(HAL_SLEEP_DEEP);
        printf("  FAIL: deep sleep returned\n");
        return 1;
    }

    if (cause == HAL_RESET_WAKEUP) {
        TEST_SECTION("sys: after deep sleep");
        carry_failures();
        CHECK_OK(hal_system_get_wake_source(&src));
        CHECK(src == HAL_WAKE_SRC_TIMER);
        CHECK_OK(hal_system_retained_get(0, &marker));
        CHECK(marker == MARKER);
        // Let the watchdog expire.
        CHECK_OK(hal_wdt_start(100));
        save_failures();
        printf("  watchdog not fed, expecting a restart\n");
        fflush(stdout);
        hal_delay_ms(2000);
        printf("  FAIL: watchdog did not reset\n");
        return 1;
    }

    if (cause == HAL_RESET_WATCHDOG) {
        TEST_SECTION("sys: after watchdog reset");
        carry_failures();
        CHECK_OK(hal_system_retained_get(0, &marker));
        CHECK(marker == MARKER);
        save_failures();
        printf("  software reset, expecting a restart\n");
        fflush(stdout);
        hal_system_reset();
    }

    if (cause == HAL_RESET_SOFTWARE) {
        TEST_SECTION("sys: after software reset");
        carry_failures();
        CHECK_OK(hal_system_retained_get(0, &marker));
        CHECK(marker == MARKER);
        CHECK_OK(hal_system_get_wake_source(&src));
        CHECK(src == HAL_WAKE_SRC_NONE);
        return test_finish();
    }

    printf("  FAIL: unexpected reset cause %d\n", (int)cause);
    return 1;
}
