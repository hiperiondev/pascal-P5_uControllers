// hfi_counter.c
// Pascal module `hal_counter`: the pulse and quadrature counters of the HAL. A counter is a handle.
#include "hfi.h"

#if HFI_WITH_COUNTER

#define COUNTER_MAX 8

static bool g_used[COUNTER_MAX];
static hal_counter_t g_counter[COUNTER_MAX];

static hal_counter_t *counter_of(int32_t handle) {
    int i = hfi_slot_find(g_used, COUNTER_MAX, handle);
    return i < 0 ? NULL : &g_counter[i];
}

// function hal_counter_init(pin, pin_b, mode: integer; glitch_filter_ns: uint32; pull_up: boolean;
//                           var handle: integer): integer
HFI_FN(hal_counter_init) {
    HFI_I(handle_addr);
    HFI_B(pull_up);
    HFI_U(glitch);
    HFI_I(mode);
    HFI_I(pin_b);
    HFI_I(pin);
    pas_ext_put_int(handle_addr, 0);
    // a value that is not an enumerator of the HAL type is an error
    if (!hfi_enum_fits(mode, HAL_COUNTER_QUADRATURE)) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    int i = hfi_slot_alloc(g_used, COUNTER_MAX);
    if (i < 0) {
        hfi_ret(thread, HAL_ERR_NO_MEM);
        return;
    }
    hal_counter_config_t cfg = {.pin = (hal_pin_t)pin,
                                .pin_b = (hal_pin_t)pin_b,
                                .mode = (hal_counter_mode_t)mode,
                                .glitch_filter_ns = glitch,
                                .pull_up = pull_up};
    memset(&g_counter[i], 0, sizeof g_counter[i]);
    hal_status_t st = hal_counter_init(&g_counter[i], &cfg);
    if (st == HAL_OK) {
        pas_ext_put_int(handle_addr, i + 1);
    } else {
        g_used[i] = false;
    }
    hfi_ret(thread, st);
}

// function hal_counter_read(handle: integer; var count: integer): integer
HFI_FN(hal_counter_read) {
    HFI_I(count_addr);
    HFI_I(handle);
    hal_counter_t *c = counter_of(handle);
    int32_t count = 0;
    hal_status_t st = c == NULL ? HAL_ERR_INVALID_ARG : hal_counter_read(c, &count);
    pas_ext_put_int(count_addr, count);
    hfi_ret(thread, st);
}

// function hal_counter_reset(handle: integer): integer
HFI_FN(hal_counter_reset) {
    HFI_I(handle);
    hal_counter_t *c = counter_of(handle);
    hfi_ret(thread, c == NULL ? HAL_ERR_INVALID_ARG : hal_counter_reset(c));
}

// function hal_counter_deinit(handle: integer): integer
HFI_FN(hal_counter_deinit) {
    HFI_I(handle);
    hal_counter_t *c = counter_of(handle);
    if (c == NULL) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_status_t st = hal_counter_deinit(c);
    g_used[handle - 1] = false;
    hfi_ret(thread, st);
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_counter", hal_counter_init,
          "function hal_counter_init(pin, pin_b, mode: integer; glitch_filter_ns: uint32; pull_up: boolean; var "
          "handle: integer): integer"),
    HFI_E("hal_counter", hal_counter_read, "function hal_counter_read(handle: integer; var count: integer): integer"),
    HFI_E("hal_counter", hal_counter_reset, "function hal_counter_reset(handle: integer): integer"),
    HFI_E("hal_counter", hal_counter_deinit, "function hal_counter_deinit(handle: integer): integer"),
};

void hfi_register_counter(void) {
    HFI_REGISTER(k_entries);
}

#endif
