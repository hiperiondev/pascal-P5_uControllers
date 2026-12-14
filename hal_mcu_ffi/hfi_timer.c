// hfi_timer.c
// Pascal module `hal_timer`: time, delays and the hardware timers of the HAL. A timer is a handle; its expirations
// are counted and read with hal_timer_fired.
#include "hfi.h"

#if HFI_WITH_TIMER

#define TIMER_MAX 8

typedef struct {
    hal_timer_t timer;
    hfi_counter_t fired;
} timer_slot_t;

static bool g_used[TIMER_MAX];
static timer_slot_t g_timer[TIMER_MAX];

static timer_slot_t *timer_of(int32_t handle) {
    int i = hfi_slot_find(g_used, TIMER_MAX, handle);
    return i < 0 ? NULL : &g_timer[i];
}

static void timer_callback(void *arg) {
    hfi_counter_add(&((timer_slot_t *)arg)->fired);
}

// procedure hal_time_us(var hi, lo: uint32)
HFI_FN(hal_time_us) {
    HFI_I(lo);
    HFI_I(hi);
    hfi_put_u64(hi, lo, hal_time_us());
}

// function hal_millis: uint32
HFI_FN(hal_millis) {
    pas_push_int(thread, (int32_t)hal_millis());
}

// procedure hal_delay_us(us: uint32)
HFI_FN(hal_delay_us) {
    HFI_U(us);
    hal_delay_us(us);
}

// procedure hal_delay_ms(ms: uint32)
HFI_FN(hal_delay_ms) {
    HFI_U(ms);
    hal_delay_ms(ms);
}

// function hal_timer_create(var handle: integer): integer
HFI_FN(hal_timer_create) {
    HFI_I(handle_addr);
    int i = hfi_slot_alloc(g_used, TIMER_MAX);
    if (i < 0) {
        pas_ext_put_int(handle_addr, 0);
        hfi_ret(thread, HAL_ERR_NO_MEM);
        return;
    }
    memset(&g_timer[i], 0, sizeof g_timer[i]);
    pas_ext_put_int(handle_addr, i + 1);
    hfi_ret(thread, HAL_OK);
}

// function hal_timer_start(handle, mode: integer; period_us: uint32): integer
HFI_FN(hal_timer_start) {
    HFI_U(period);
    HFI_I(mode);
    HFI_I(handle);
    timer_slot_t *t = timer_of(handle);
    if (t == NULL || !hfi_enum_fits(mode, HAL_TIMER_PERIODIC)) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_counter_take(&t->fired);
    hfi_ret(thread, hal_timer_start(&t->timer, (hal_timer_mode_t)mode, period, timer_callback, t));
}

// function hal_timer_stop(handle: integer): integer
HFI_FN(hal_timer_stop) {
    HFI_I(handle);
    timer_slot_t *t = timer_of(handle);
    hfi_ret(thread, t == NULL ? HAL_ERR_INVALID_ARG : hal_timer_stop(&t->timer));
}

// function hal_timer_fired(handle: integer): uint32
HFI_FN(hal_timer_fired) {
    HFI_I(handle);
    timer_slot_t *t = timer_of(handle);
    pas_push_int(thread, t == NULL ? 0 : (int32_t)hfi_counter_take(&t->fired));
}

// function hal_timer_destroy(handle: integer): integer
HFI_FN(hal_timer_destroy) {
    HFI_I(handle);
    timer_slot_t *t = timer_of(handle);
    if (t == NULL) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_status_t st = hal_timer_stop(&t->timer);
    g_used[handle - 1] = false;
    hfi_ret(thread, st);
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_timer", hal_time_us, "procedure hal_time_us(var hi, lo: uint32)"),
    HFI_E("hal_timer", hal_millis, "function hal_millis: uint32"),
    HFI_E("hal_timer", hal_delay_us, "procedure hal_delay_us(us: uint32)"),
    HFI_E("hal_timer", hal_delay_ms, "procedure hal_delay_ms(ms: uint32)"),
    HFI_E("hal_timer", hal_timer_create, "function hal_timer_create(var handle: integer): integer"),
    HFI_E("hal_timer", hal_timer_start, "function hal_timer_start(handle, mode: integer; period_us: uint32): integer"),
    HFI_E("hal_timer", hal_timer_stop, "function hal_timer_stop(handle: integer): integer"),
    HFI_E("hal_timer", hal_timer_fired, "function hal_timer_fired(handle: integer): uint32"),
    HFI_E("hal_timer", hal_timer_destroy, "function hal_timer_destroy(handle: integer): integer"),
};

void hfi_register_timer(void) {
    HFI_REGISTER(k_entries);
}

#endif
