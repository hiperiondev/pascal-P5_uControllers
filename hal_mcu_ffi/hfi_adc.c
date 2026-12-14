// hfi_adc.c
// Pascal module `hal_adc`: the ADC group of the HAL. A converter channel is a handle.
#include "hfi.h"

#if HFI_WITH_ADC

#define ADC_MAX 16

static bool g_used[ADC_MAX];
static hal_adc_t g_adc[ADC_MAX];

static hal_adc_t *adc_of(int32_t handle) {
    int i = hfi_slot_find(g_used, ADC_MAX, handle);
    return i < 0 ? NULL : &g_adc[i];
}

// function hal_adc_init(pin, resolution_bits: integer; full_scale_mv: uint32; reference: integer;
//                       sample_time_ns: uint32; var handle: integer): integer
HFI_FN(hal_adc_init) {
    HFI_I(handle_addr);
    HFI_U(sample_ns);
    HFI_I(reference);
    HFI_U(full_scale);
    HFI_I(bits);
    HFI_I(pin);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (bits < 0 || bits > UINT8_MAX || !hfi_enum_fits(reference, HAL_ADC_REF_EXTERNAL)) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    pas_ext_put_int(handle_addr, 0);
    int i = hfi_slot_alloc(g_used, ADC_MAX);
    if (i < 0) {
        hfi_ret(thread, HAL_ERR_NO_MEM);
        return;
    }
    hal_adc_config_t cfg = {.pin = (hal_pin_t)pin,
                            .resolution_bits = (uint8_t)bits,
                            .full_scale_mv = full_scale,
                            .reference = (hal_adc_ref_t)reference,
                            .sample_time_ns = sample_ns};
    memset(&g_adc[i], 0, sizeof g_adc[i]);
    hal_status_t st = hal_adc_init(&cfg, &g_adc[i]);
    if (st == HAL_OK) {
        pas_ext_put_int(handle_addr, i + 1);
    } else {
        g_used[i] = false;
    }
    hfi_ret(thread, st);
}

// function hal_adc_deinit(handle: integer): integer
HFI_FN(hal_adc_deinit) {
    HFI_I(handle);
    hal_adc_t *a = adc_of(handle);
    if (a == NULL) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_status_t st = hal_adc_deinit(a);
    g_used[handle - 1] = false;
    hfi_ret(thread, st);
}

// function hal_adc_read_raw(handle: integer; var raw: uint32): integer
HFI_FN(hal_adc_read_raw) {
    HFI_I(raw_addr);
    HFI_I(handle);
    hal_adc_t *a = adc_of(handle);
    uint32_t raw = 0;
    hal_status_t st = a == NULL ? HAL_ERR_INVALID_ARG : hal_adc_read_raw(a, &raw);
    hfi_put_u32(raw_addr, raw);
    hfi_ret(thread, st);
}

// function hal_adc_read_mv(handle: integer; var mv: uint32): integer
HFI_FN(hal_adc_read_mv) {
    HFI_I(mv_addr);
    HFI_I(handle);
    hal_adc_t *a = adc_of(handle);
    uint32_t mv = 0;
    hal_status_t st = a == NULL ? HAL_ERR_INVALID_ARG : hal_adc_read_mv(a, &mv);
    hfi_put_u32(mv_addr, mv);
    hfi_ret(thread, st);
}

// function hal_adc_read_mv_cal(handle: integer; var mv: uint32): integer
HFI_FN(hal_adc_read_mv_cal) {
    HFI_I(mv_addr);
    HFI_I(handle);
    hal_adc_t *a = adc_of(handle);
    uint32_t mv = 0;
    hal_status_t st = a == NULL ? HAL_ERR_INVALID_ARG : hal_adc_read_mv_cal(a, &mv);
    hfi_put_u32(mv_addr, mv);
    hfi_ret(thread, st);
}

// function hal_adc_read_avg(handle, samples: integer; var raw: uint32): integer
HFI_FN(hal_adc_read_avg) {
    HFI_I(raw_addr);
    HFI_I(samples);
    HFI_I(handle);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (samples < 0 || samples > UINT16_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_adc_t *a = adc_of(handle);
    uint32_t raw = 0;
    hal_status_t st = a == NULL ? HAL_ERR_INVALID_ARG : hal_adc_read_avg(a, (uint16_t)samples, &raw);
    hfi_put_u32(raw_addr, raw);
    hfi_ret(thread, st);
}

// function hal_adc_read_burst(handle: integer; var samples: integer; count: integer; sample_rate_hz: uint32): integer
HFI_FN(hal_adc_read_burst) {
    HFI_U(rate);
    HFI_I(count);
    HFI_I(samples);
    HFI_I(handle);
    if (count < 0 || count > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    hal_adc_t *a = adc_of(handle);
    uint16_t raw[HFI_BUF_MAX] = {0};
    int32_t cells[HFI_BUF_MAX];
    hal_status_t st = a == NULL ? HAL_ERR_INVALID_ARG : hal_adc_read_burst(a, raw, (size_t)count, rate);
    for (int32_t i = 0; i < count; i++) {
        cells[i] = raw[i];
    }
    HFI_TRY(hfi_put_ints(samples, count, cells));
    hfi_ret(thread, st);
}

// function hal_adc_read_temp_cdeg(var cdeg: integer): integer
HFI_FN(hal_adc_read_temp_cdeg) {
    HFI_I(addr);
    int32_t v = 0;
    hal_status_t st = hal_adc_read_temp_cdeg(&v);
    pas_ext_put_int(addr, v);
    hfi_ret(thread, st);
}

// function hal_adc_read_vref_mv(var mv: uint32): integer
HFI_FN(hal_adc_read_vref_mv) {
    HFI_I(addr);
    uint32_t v = 0;
    hal_status_t st = hal_adc_read_vref_mv(&v);
    hfi_put_u32(addr, v);
    hfi_ret(thread, st);
}

// function hal_adc_read_vdd_mv(var mv: uint32): integer
HFI_FN(hal_adc_read_vdd_mv) {
    HFI_I(addr);
    uint32_t v = 0;
    hal_status_t st = hal_adc_read_vdd_mv(&v);
    hfi_put_u32(addr, v);
    hfi_ret(thread, st);
}

// function hal_adc_read_vbat_mv(var mv: uint32): integer
HFI_FN(hal_adc_read_vbat_mv) {
    HFI_I(addr);
    uint32_t v = 0;
    hal_status_t st = hal_adc_read_vbat_mv(&v);
    hfi_put_u32(addr, v);
    hfi_ret(thread, st);
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_adc", hal_adc_init,
          "function hal_adc_init(pin, resolution_bits: integer; full_scale_mv: uint32; reference: integer; "
          "sample_time_ns: uint32; var handle: integer): integer"),
    HFI_E("hal_adc", hal_adc_deinit, "function hal_adc_deinit(handle: integer): integer"),
    HFI_E("hal_adc", hal_adc_read_raw, "function hal_adc_read_raw(handle: integer; var raw: uint32): integer"),
    HFI_E("hal_adc", hal_adc_read_mv, "function hal_adc_read_mv(handle: integer; var mv: uint32): integer"),
    HFI_E("hal_adc", hal_adc_read_mv_cal, "function hal_adc_read_mv_cal(handle: integer; var mv: uint32): integer"),
    HFI_E("hal_adc", hal_adc_read_avg, "function hal_adc_read_avg(handle, samples: integer; var raw: uint32): integer"),
    HFI_E("hal_adc", hal_adc_read_burst,
          "function hal_adc_read_burst(handle: integer; var samples: integer; count: integer; sample_rate_hz: uint32): "
          "integer"),
    HFI_E("hal_adc", hal_adc_read_temp_cdeg, "function hal_adc_read_temp_cdeg(var cdeg: integer): integer"),
    HFI_E("hal_adc", hal_adc_read_vref_mv, "function hal_adc_read_vref_mv(var mv: uint32): integer"),
    HFI_E("hal_adc", hal_adc_read_vdd_mv, "function hal_adc_read_vdd_mv(var mv: uint32): integer"),
    HFI_E("hal_adc", hal_adc_read_vbat_mv, "function hal_adc_read_vbat_mv(var mv: uint32): integer"),
};

void hfi_register_adc(void) {
    HFI_REGISTER(k_entries);
}

#endif
