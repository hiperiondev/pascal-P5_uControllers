// hfi_rtc.c
// Pascal module `hal_rtc`: the real-time clock of the HAL. A date and time travels as seven integers (year, month, day,
// hour, minute, second, weekday). The alarm raises a flag that the program polls.
#include "hfi.h"

#if HFI_WITH_RTC

static hfi_counter_t g_alarm;

static void alarm_callback(void *arg) {
    (void)arg;
    hfi_counter_add(&g_alarm);
}

// Pops the seven integers of a date and time. Returns false when one of them does not fit the type of its field.
static bool pop_datetime(vm_thread_t **thread, hal_datetime_t *dt) {
    int32_t v[7];
    for (int i = 6; i >= 0; i--) {
        v[i] = pas_pop_int(thread);
    }
    bool fits = v[0] >= 0 && v[0] <= UINT16_MAX;
    for (int i = 1; i < 7; i++) {
        fits = fits && v[i] >= 0 && v[i] <= UINT8_MAX;
    }
    if (!fits) {
        return false;
    }
    dt->year = (uint16_t)v[0];
    dt->month = (uint8_t)v[1];
    dt->day = (uint8_t)v[2];
    dt->hour = (uint8_t)v[3];
    dt->minute = (uint8_t)v[4];
    dt->second = (uint8_t)v[5];
    dt->weekday = (uint8_t)v[6];
    return true;
}

// function hal_rtc_init: integer
HFI_FN(hal_rtc_init) {
    hfi_ret(thread, hal_rtc_init());
}

// function hal_rtc_get(var year, month, day, hour, minute, second, weekday: integer): integer
HFI_FN(hal_rtc_get) {
    int32_t addr[7];
    for (int i = 6; i >= 0; i--) {
        addr[i] = pas_pop_int(thread);
    }
    hal_datetime_t dt = {0};
    hal_status_t st = hal_rtc_get(&dt);
    int32_t v[7] = {dt.year, dt.month, dt.day, dt.hour, dt.minute, dt.second, dt.weekday};
    for (int i = 0; i < 7; i++) {
        pas_ext_put_int(addr[i], v[i]);
    }
    hfi_ret(thread, st);
}

// function hal_rtc_set(year, month, day, hour, minute, second, weekday: integer): integer
HFI_FN(hal_rtc_set) {
    hal_datetime_t dt = {0};
    if (!pop_datetime(thread, &dt)) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_rtc_set(&dt));
}

// function hal_rtc_is_valid(var valid: boolean): integer
HFI_FN(hal_rtc_is_valid) {
    HFI_I(addr);
    bool valid = false;
    hal_status_t st = hal_rtc_is_valid(&valid);
    hfi_put_bool(addr, valid);
    hfi_ret(thread, st);
}

// function hal_rtc_set_alarm(year, month, day, hour, minute, second, weekday: integer): integer
HFI_FN(hal_rtc_set_alarm) {
    hal_datetime_t dt = {0};
    if (!pop_datetime(thread, &dt)) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_counter_take(&g_alarm);
    hfi_ret(thread, hal_rtc_set_alarm(&dt, alarm_callback, NULL));
}

// function hal_rtc_set_alarm_in(seconds: uint32): integer
HFI_FN(hal_rtc_set_alarm_in) {
    HFI_U(seconds);
    hfi_counter_take(&g_alarm);
    hfi_ret(thread, hal_rtc_set_alarm_in(seconds, alarm_callback, NULL));
}

// function hal_rtc_alarm_fired: uint32
HFI_FN(hal_rtc_alarm_fired) {
    pas_push_int(thread, (int32_t)hfi_counter_take(&g_alarm));
}

// function hal_rtc_cancel_alarm: integer
HFI_FN(hal_rtc_cancel_alarm) {
    hfi_ret(thread, hal_rtc_cancel_alarm());
}

// function hal_rtc_set_calibration(ppm: integer): integer
HFI_FN(hal_rtc_set_calibration) {
    HFI_I(ppm);
    hfi_ret(thread, hal_rtc_set_calibration(ppm));
}

// function hal_rtc_get_unix(var hi, lo: uint32): integer
HFI_FN(hal_rtc_get_unix) {
    HFI_I(lo);
    HFI_I(hi);
    uint64_t t = 0;
    hal_status_t st = hal_rtc_get_unix(&t);
    hfi_put_u64(hi, lo, t);
    hfi_ret(thread, st);
}

// function hal_rtc_set_unix(seconds: uint32): integer
HFI_FN(hal_rtc_set_unix) {
    HFI_U(seconds);
    hfi_ret(thread, hal_rtc_set_unix(seconds));
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_rtc", hal_rtc_init, "function hal_rtc_init: integer"),
    HFI_E("hal_rtc", hal_rtc_get,
          "function hal_rtc_get(var year, month, day, hour, minute, second, weekday: integer): integer"),
    HFI_E("hal_rtc", hal_rtc_set,
          "function hal_rtc_set(year, month, day, hour, minute, second, weekday: integer): integer"),
    HFI_E("hal_rtc", hal_rtc_is_valid, "function hal_rtc_is_valid(var valid: boolean): integer"),
    HFI_E("hal_rtc", hal_rtc_set_alarm,
          "function hal_rtc_set_alarm(year, month, day, hour, minute, second, weekday: integer): integer"),
    HFI_E("hal_rtc", hal_rtc_set_alarm_in, "function hal_rtc_set_alarm_in(seconds: uint32): integer"),
    HFI_E("hal_rtc", hal_rtc_alarm_fired, "function hal_rtc_alarm_fired: uint32"),
    HFI_E("hal_rtc", hal_rtc_cancel_alarm, "function hal_rtc_cancel_alarm: integer"),
    HFI_E("hal_rtc", hal_rtc_set_calibration, "function hal_rtc_set_calibration(ppm: integer): integer"),
    HFI_E("hal_rtc", hal_rtc_get_unix, "function hal_rtc_get_unix(var hi, lo: uint32): integer"),
    HFI_E("hal_rtc", hal_rtc_set_unix, "function hal_rtc_set_unix(seconds: uint32): integer"),
};

void hfi_register_rtc(void) {
    HFI_REGISTER(k_entries);
}

#endif
