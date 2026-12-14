// hfi_pwm.c
// Pascal module `hal_pwm`: the PWM group of the HAL. A PWM output is a handle.
#include "hfi.h"

#if HFI_WITH_PWM

#define PWM_MAX 16

static bool g_used[PWM_MAX];
static hal_pwm_t g_pwm[PWM_MAX];

static hal_pwm_t *pwm_of(int32_t handle) {
    int i = hfi_slot_find(g_used, PWM_MAX, handle);
    return i < 0 ? NULL : &g_pwm[i];
}

// Takes a slot, runs the initialisation, and stores the handle (0 on failure).
static hal_status_t pwm_new(int32_t handle_addr, hal_status_t (*init)(hal_pwm_t *, const int32_t *), const int32_t *a) {
    pas_ext_put_int(handle_addr, 0);
    int i = hfi_slot_alloc(g_used, PWM_MAX);
    if (i < 0) {
        return HAL_ERR_NO_MEM;
    }
    memset(&g_pwm[i], 0, sizeof g_pwm[i]);
    hal_status_t st = init(&g_pwm[i], a);
    if (st == HAL_OK) {
        pas_ext_put_int(handle_addr, i + 1);
    } else {
        g_used[i] = false;
    }
    return st;
}

// An argument that does not fit the type of the HAL parameter is an error, not a wrapped value.
static bool bits_fit(int32_t bits) {
    return bits >= 0 && bits <= UINT8_MAX;
}

static hal_status_t init_plain(hal_pwm_t *p, const int32_t *a) {
    if (!bits_fit(a[2])) {
        return HAL_ERR_INVALID_ARG;
    }
    return hal_pwm_init(p, (hal_pin_t)a[0], (uint32_t)a[1], (uint8_t)a[2]);
}

static hal_status_t init_complementary(hal_pwm_t *p, const int32_t *a) {
    if (!bits_fit(a[3])) {
        return HAL_ERR_INVALID_ARG;
    }
    return hal_pwm_complementary_init(p, (hal_pin_t)a[0], (hal_pin_t)a[1], (uint32_t)a[2], (uint8_t)a[3],
                                      (uint32_t)a[4]);
}

// function hal_pwm_init(pin: integer; freq_hz: uint32; resolution_bits: integer; var handle: integer): integer
HFI_FN(hal_pwm_init) {
    HFI_I(handle_addr);
    int32_t a[3];
    a[2] = pas_pop_int(thread);
    a[1] = pas_pop_int(thread);
    a[0] = pas_pop_int(thread);
    hfi_ret(thread, pwm_new(handle_addr, init_plain, a));
}

// function hal_pwm_complementary_init(pin_high, pin_low: integer; freq_hz: uint32; resolution_bits: integer;
//                                     dead_time_ns: uint32; var handle: integer): integer
HFI_FN(hal_pwm_complementary_init) {
    HFI_I(handle_addr);
    int32_t a[5];
    a[4] = pas_pop_int(thread);
    a[3] = pas_pop_int(thread);
    a[2] = pas_pop_int(thread);
    a[1] = pas_pop_int(thread);
    a[0] = pas_pop_int(thread);
    hfi_ret(thread, pwm_new(handle_addr, init_complementary, a));
}

// function hal_pwm_set_duty(handle: integer; duty: uint32): integer
HFI_FN(hal_pwm_set_duty) {
    HFI_U(duty);
    HFI_I(handle);
    hal_pwm_t *p = pwm_of(handle);
    hfi_ret(thread, p == NULL ? HAL_ERR_INVALID_ARG : hal_pwm_set_duty(p, duty));
}

// function hal_pwm_set_freq(handle: integer; freq_hz: uint32): integer
HFI_FN(hal_pwm_set_freq) {
    HFI_U(freq);
    HFI_I(handle);
    hal_pwm_t *p = pwm_of(handle);
    hfi_ret(thread, p == NULL ? HAL_ERR_INVALID_ARG : hal_pwm_set_freq(p, freq));
}

// function hal_pwm_set_invert(handle: integer; invert: boolean): integer
HFI_FN(hal_pwm_set_invert) {
    HFI_B(invert);
    HFI_I(handle);
    hal_pwm_t *p = pwm_of(handle);
    hfi_ret(thread, p == NULL ? HAL_ERR_INVALID_ARG : hal_pwm_set_invert(p, invert));
}

// function hal_pwm_start(handle: integer): integer
HFI_FN(hal_pwm_start) {
    HFI_I(handle);
    hal_pwm_t *p = pwm_of(handle);
    hfi_ret(thread, p == NULL ? HAL_ERR_INVALID_ARG : hal_pwm_start(p));
}

// function hal_pwm_stop(handle: integer): integer
HFI_FN(hal_pwm_stop) {
    HFI_I(handle);
    hal_pwm_t *p = pwm_of(handle);
    hfi_ret(thread, p == NULL ? HAL_ERR_INVALID_ARG : hal_pwm_stop(p));
}

// function hal_pwm_deinit(handle: integer): integer
HFI_FN(hal_pwm_deinit) {
    HFI_I(handle);
    hal_pwm_t *p = pwm_of(handle);
    if (p == NULL) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_status_t st = hal_pwm_deinit(p);
    g_used[handle - 1] = false;
    hfi_ret(thread, st);
}

// function hal_pwm_max_duty(handle: integer): uint32
HFI_FN(hal_pwm_max_duty) {
    HFI_I(handle);
    hal_pwm_t *p = pwm_of(handle);
    pas_push_int(thread, p == NULL ? 0 : (int32_t)p->max_duty);
}

// function hal_pwm_set_percent(handle, percent: integer): integer
HFI_FN(hal_pwm_set_percent) {
    HFI_I(percent);
    HFI_I(handle);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (percent < 0 || percent > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_pwm_t *p = pwm_of(handle);
    hfi_ret(thread, p == NULL ? HAL_ERR_INVALID_ARG : hal_pwm_set_percent(p, (uint8_t)percent));
}

// function hal_pwm_set_pulse_us(handle: integer; pulse_us: uint32): integer
HFI_FN(hal_pwm_set_pulse_us) {
    HFI_U(pulse);
    HFI_I(handle);
    hal_pwm_t *p = pwm_of(handle);
    hfi_ret(thread, p == NULL ? HAL_ERR_INVALID_ARG : hal_pwm_set_pulse_us(p, pulse));
}

// function hal_pwm_tone(handle: integer; freq_hz: uint32): integer
HFI_FN(hal_pwm_tone) {
    HFI_U(freq);
    HFI_I(handle);
    hal_pwm_t *p = pwm_of(handle);
    hfi_ret(thread, p == NULL ? HAL_ERR_INVALID_ARG : hal_pwm_tone(p, freq));
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E(
        "hal_pwm", hal_pwm_init,
        "function hal_pwm_init(pin: integer; freq_hz: uint32; resolution_bits: integer; var handle: integer): integer"),
    HFI_E("hal_pwm", hal_pwm_complementary_init,
          "function hal_pwm_complementary_init(pin_high, pin_low: integer; freq_hz: uint32; resolution_bits: integer; "
          "dead_time_ns: uint32; var handle: integer): integer"),
    HFI_E("hal_pwm", hal_pwm_set_duty, "function hal_pwm_set_duty(handle: integer; duty: uint32): integer"),
    HFI_E("hal_pwm", hal_pwm_set_freq, "function hal_pwm_set_freq(handle: integer; freq_hz: uint32): integer"),
    HFI_E("hal_pwm", hal_pwm_set_invert, "function hal_pwm_set_invert(handle: integer; invert: boolean): integer"),
    HFI_E("hal_pwm", hal_pwm_start, "function hal_pwm_start(handle: integer): integer"),
    HFI_E("hal_pwm", hal_pwm_stop, "function hal_pwm_stop(handle: integer): integer"),
    HFI_E("hal_pwm", hal_pwm_deinit, "function hal_pwm_deinit(handle: integer): integer"),
    HFI_E("hal_pwm", hal_pwm_max_duty, "function hal_pwm_max_duty(handle: integer): uint32"),
    HFI_E("hal_pwm", hal_pwm_set_percent, "function hal_pwm_set_percent(handle, percent: integer): integer"),
    HFI_E("hal_pwm", hal_pwm_set_pulse_us, "function hal_pwm_set_pulse_us(handle: integer; pulse_us: uint32): integer"),
    HFI_E("hal_pwm", hal_pwm_tone, "function hal_pwm_tone(handle: integer; freq_hz: uint32): integer"),
};

void hfi_register_pwm(void) {
    HFI_REGISTER(k_entries);
}

#endif
