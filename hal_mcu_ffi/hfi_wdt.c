// hfi_wdt.c
// Pascal module `hal_wdt`: the watchdog of the HAL. The early warning raises a flag that the program polls.
#include "hfi.h"

#if HFI_WITH_WDT

static hfi_counter_t g_warning;

static void warning_callback(void *arg) {
    (void)arg;
    hfi_counter_add(&g_warning);
}

// function hal_wdt_init(timeout_ms, window_ms: integer; pause_in_sleep, pause_in_debug: boolean): integer
HFI_FN(hal_wdt_init) {
    HFI_B(pause_debug);
    HFI_B(pause_sleep);
    HFI_U(window);
    HFI_U(timeout);
    hal_wdt_config_t cfg = {
        .timeout_ms = timeout, .window_ms = window, .pause_in_sleep = pause_sleep, .pause_in_debug = pause_debug};
    hfi_ret(thread, hal_wdt_init(&cfg));
}

// function hal_wdt_feed: integer
HFI_FN(hal_wdt_feed) {
    hfi_ret(thread, hal_wdt_feed());
}

// function hal_wdt_stop: integer
HFI_FN(hal_wdt_stop) {
    hfi_ret(thread, hal_wdt_stop());
}

// function hal_wdt_get_limits(var min_ms, max_ms: integer): integer
HFI_FN(hal_wdt_get_limits) {
    HFI_I(max_addr);
    HFI_I(min_addr);
    uint32_t lo = 0, hi = 0;
    hal_status_t st = hal_wdt_get_limits(&lo, &hi);
    hfi_put_u32(min_addr, lo);
    hfi_put_u32(max_addr, hi);
    hfi_ret(thread, st);
}

// function hal_wdt_set_early_warning(lead_ms: integer): integer
// Like the HAL function, it is called before hal_wdt_init.
HFI_FN(hal_wdt_set_early_warning) {
    HFI_U(lead);
    hfi_counter_take(&g_warning);
    hfi_ret(thread, hal_wdt_set_early_warning(lead, warning_callback, NULL));
}

// function hal_wdt_warning: integer
HFI_FN(hal_wdt_warning) {
    pas_push_int(thread, (int32_t)hfi_counter_take(&g_warning));
}

// function hal_wdt_start(timeout_ms: integer): integer
HFI_FN(hal_wdt_start) {
    HFI_U(timeout);
    hfi_ret(thread, hal_wdt_start(timeout));
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_wdt", hal_wdt_init,
          "function hal_wdt_init(timeout_ms, window_ms: integer; pause_in_sleep, pause_in_debug: boolean): integer"),
    HFI_E("hal_wdt", hal_wdt_feed, "function hal_wdt_feed: integer"),
    HFI_E("hal_wdt", hal_wdt_stop, "function hal_wdt_stop: integer"),
    HFI_E("hal_wdt", hal_wdt_get_limits, "function hal_wdt_get_limits(var min_ms, max_ms: integer): integer"),
    HFI_E("hal_wdt", hal_wdt_set_early_warning, "function hal_wdt_set_early_warning(lead_ms: integer): integer"),
    HFI_E("hal_wdt", hal_wdt_warning, "function hal_wdt_warning: integer"),
    HFI_E("hal_wdt", hal_wdt_start, "function hal_wdt_start(timeout_ms: integer): integer"),
};

void hfi_register_wdt(void) {
    HFI_REGISTER(k_entries);
}

#endif
