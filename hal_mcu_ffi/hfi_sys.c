// hfi_sys.c
// Pascal module `hal_sys`: initialisation, reset, identification, sleep and retained registers of the HAL.
#include "hfi.h"

#if HFI_WITH_SYS

// function hal_init: integer
HFI_FN(hal_init) {
    hfi_ret(thread, hal_init());
}

// procedure hal_system_reset
HFI_FN(hal_system_reset) {
    hal_system_reset();
}

// function hal_system_get_reset_cause(var cause: integer): integer
HFI_FN(hal_system_get_reset_cause) {
    HFI_I(addr);
    hal_reset_cause_t cause = HAL_RESET_UNKNOWN;
    hal_status_t st = hal_system_get_reset_cause(&cause);
    pas_ext_put_int(addr, (int32_t)cause);
    hfi_ret(thread, st);
}

// function hal_system_get_uid(var uid: char; var len: integer): integer
HFI_FN(hal_system_get_uid) {
    HFI_I(len_a);
    HFI_I(uid_a);
    int32_t cap = pas_ext_get_int(len_a);
    if (cap < 0 || cap > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    uint8_t buf[HFI_BUF_MAX] = {0};
    size_t len = (size_t)cap;
    hal_status_t st = hal_system_get_uid(buf, &len);
    int32_t stored = len > (size_t)cap ? cap : (int32_t)len;
    HFI_TRY(hfi_put_bytes(uid_a, st == HAL_OK ? stored : 0, buf));
    hfi_put_u32(len_a, (uint32_t)len);
    hfi_ret(thread, st);
}

// function hal_system_get_info(var flash_bytes, ram_bytes: uint32; var cores: integer): integer
HFI_FN(hal_system_get_info) {
    HFI_I(cores_a);
    HFI_I(ram_a);
    HFI_I(flash_a);
    hal_system_info_t info = {0};
    hal_status_t st = hal_system_get_info(&info);
    hfi_put_u32(flash_a, info.flash_bytes);
    hfi_put_u32(ram_a, info.ram_bytes);
    pas_ext_put_int(cores_a, info.cores);
    hfi_ret(thread, st);
}

// function hal_system_cpu_freq_hz: uint32
HFI_FN(hal_system_cpu_freq_hz) {
    pas_push_int(thread, (int32_t)hal_system_cpu_freq_hz());
}

// function hal_system_set_cpu_freq_hz(hz: uint32): integer
HFI_FN(hal_system_set_cpu_freq_hz) {
    HFI_U(hz);
    hfi_ret(thread, hal_system_set_cpu_freq_hz(hz));
}

// function hal_core_id: integer
HFI_FN(hal_core_id) {
    pas_push_int(thread, hal_core_id());
}

// function hal_sleep_wakeup_pin(pin, edge: integer): integer
HFI_FN(hal_sleep_wakeup_pin) {
    HFI_I(edge);
    HFI_I(pin);
    if (!hfi_enum_fits(edge, HAL_WAKE_LOW)) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_sleep_wakeup_pin((hal_pin_t)pin, (hal_wake_edge_t)edge));
}

// function hal_sleep_wakeup_timer(ms: uint32): integer
HFI_FN(hal_sleep_wakeup_timer) {
    HFI_U(ms);
    hfi_ret(thread, hal_sleep_wakeup_timer(ms));
}

// function hal_system_sleep(mode: integer): integer
HFI_FN(hal_system_sleep) {
    HFI_I(mode);
    if (!hfi_enum_fits(mode, HAL_SLEEP_HIBERNATE)) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_system_sleep((hal_sleep_mode_t)mode));
}

// function hal_system_get_wake_source(var source: integer): integer
HFI_FN(hal_system_get_wake_source) {
    HFI_I(addr);
    hal_wake_source_t src = HAL_WAKE_SRC_NONE;
    hal_status_t st = hal_system_get_wake_source(&src);
    pas_ext_put_int(addr, (int32_t)src);
    hfi_ret(thread, st);
}

// function hal_system_retained_get(index: integer; var value: uint32): integer
HFI_FN(hal_system_retained_get) {
    HFI_I(addr);
    HFI_I(index);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (index < 0 || index > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint32_t v = 0;
    hal_status_t st = hal_system_retained_get((uint8_t)index, &v);
    hfi_put_u32(addr, v);
    hfi_ret(thread, st);
}

// function hal_system_retained_set(index: integer; value: uint32): integer
HFI_FN(hal_system_retained_set) {
    HFI_U(value);
    HFI_I(index);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (index < 0 || index > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_system_retained_set((uint8_t)index, value));
}

// function hal_system_jump(address: uint32): integer
HFI_FN(hal_system_jump) {
    HFI_U(address);
    hfi_ret(thread, hal_system_jump((uintptr_t)address));
}

// function hal_crc32_update(crc: uint32; var data: char; n: integer): uint32
HFI_FN(hal_crc32_update) {
    HFI_I(n);
    HFI_I(data);
    HFI_U(crc);
    uint8_t buf[HFI_BUF_MAX];
    HFI_TRY(hfi_get_bytes(data, n, buf));
    pas_push_int(thread, (int32_t)hal_crc32_update(crc, buf, (size_t)n));
}

// function hal_crc16_ccitt_update(crc: integer; var data: char; n: integer): integer
HFI_FN(hal_crc16_ccitt_update) {
    HFI_I(n);
    HFI_I(data);
    HFI_I(crc);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (crc < 0 || crc > UINT16_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint8_t buf[HFI_BUF_MAX];
    HFI_TRY(hfi_get_bytes(data, n, buf));
    pas_push_int(thread, hal_crc16_ccitt_update((uint16_t)crc, buf, (size_t)n));
}

// function hal_crc16_modbus_update(crc: integer; var data: char; n: integer): integer
HFI_FN(hal_crc16_modbus_update) {
    HFI_I(n);
    HFI_I(data);
    HFI_I(crc);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (crc < 0 || crc > UINT16_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint8_t buf[HFI_BUF_MAX];
    HFI_TRY(hfi_get_bytes(data, n, buf));
    pas_push_int(thread, hal_crc16_modbus_update((uint16_t)crc, buf, (size_t)n));
}

// function hal_crc8_update(crc: integer; var data: char; n, poly: integer): integer
HFI_FN(hal_crc8_update) {
    HFI_I(poly);
    HFI_I(n);
    HFI_I(data);
    HFI_I(crc);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (crc < 0 || crc > UINT8_MAX || poly < 0 || poly > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint8_t buf[HFI_BUF_MAX];
    HFI_TRY(hfi_get_bytes(data, n, buf));
    pas_push_int(thread, hal_crc8_update((uint8_t)crc, buf, (size_t)n, (uint8_t)poly));
}

// function hal_crc8_maxim_update(crc: integer; var data: char; n: integer): integer
HFI_FN(hal_crc8_maxim_update) {
    HFI_I(n);
    HFI_I(data);
    HFI_I(crc);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (crc < 0 || crc > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint8_t buf[HFI_BUF_MAX];
    HFI_TRY(hfi_get_bytes(data, n, buf));
    pas_push_int(thread, hal_crc8_maxim_update((uint8_t)crc, buf, (size_t)n));
}

// The bit operations of the HAL take and return a 32-bit word as a `uint32`.

// function hal_bit_and(a, b: uint32): uint32
HFI_FN(hal_bit_and) {
    HFI_U(b);
    HFI_U(a);
    pas_push_int(thread, (int32_t)hal_bit_and(a, b));
}

// function hal_bit_or(a, b: uint32): uint32
HFI_FN(hal_bit_or) {
    HFI_U(b);
    HFI_U(a);
    pas_push_int(thread, (int32_t)hal_bit_or(a, b));
}

// function hal_bit_xor(a, b: uint32): uint32
HFI_FN(hal_bit_xor) {
    HFI_U(b);
    HFI_U(a);
    pas_push_int(thread, (int32_t)hal_bit_xor(a, b));
}

// function hal_bit_not(v: uint32): uint32
HFI_FN(hal_bit_not) {
    HFI_U(v);
    pas_push_int(thread, (int32_t)hal_bit_not(v));
}

// function hal_bit_shl(v, n: uint32): uint32
HFI_FN(hal_bit_shl) {
    HFI_U(n);
    HFI_U(v);
    pas_push_int(thread, (int32_t)hal_bit_shl(v, n));
}

// function hal_bit_shr(v, n: uint32): uint32
HFI_FN(hal_bit_shr) {
    HFI_U(n);
    HFI_U(v);
    pas_push_int(thread, (int32_t)hal_bit_shr(v, n));
}

// function hal_bit_sar(v, n: uint32): uint32
HFI_FN(hal_bit_sar) {
    HFI_U(n);
    HFI_U(v);
    pas_push_int(thread, (int32_t)hal_bit_sar(v, n));
}

// function hal_bit_rol(v, n: uint32): uint32
HFI_FN(hal_bit_rol) {
    HFI_U(n);
    HFI_U(v);
    pas_push_int(thread, (int32_t)hal_bit_rol(v, n));
}

// function hal_bit_ror(v, n: uint32): uint32
HFI_FN(hal_bit_ror) {
    HFI_U(n);
    HFI_U(v);
    pas_push_int(thread, (int32_t)hal_bit_ror(v, n));
}

// function hal_bit_test(v, bit: uint32): boolean
HFI_FN(hal_bit_test) {
    HFI_U(bit);
    HFI_U(v);
    pas_push_int(thread, hal_bit_test(v, bit) ? 1 : 0);
}

// function hal_bit_set(v, bit: uint32): uint32
HFI_FN(hal_bit_set) {
    HFI_U(bit);
    HFI_U(v);
    pas_push_int(thread, (int32_t)hal_bit_set(v, bit));
}

// function hal_bit_clear(v, bit: uint32): uint32
HFI_FN(hal_bit_clear) {
    HFI_U(bit);
    HFI_U(v);
    pas_push_int(thread, (int32_t)hal_bit_clear(v, bit));
}

// function hal_bit_toggle(v, bit: uint32): uint32
HFI_FN(hal_bit_toggle) {
    HFI_U(bit);
    HFI_U(v);
    pas_push_int(thread, (int32_t)hal_bit_toggle(v, bit));
}

// function hal_bit_extract(v, pos, width: uint32): uint32
HFI_FN(hal_bit_extract) {
    HFI_U(width);
    HFI_U(pos);
    HFI_U(v);
    pas_push_int(thread, (int32_t)hal_bit_extract(v, pos, width));
}

// function hal_bit_insert(v, field, pos, width: uint32): uint32
HFI_FN(hal_bit_insert) {
    HFI_U(width);
    HFI_U(pos);
    HFI_U(field);
    HFI_U(v);
    pas_push_int(thread, (int32_t)hal_bit_insert(v, field, pos, width));
}

// function hal_bit_count(v: uint32): uint32
HFI_FN(hal_bit_count) {
    HFI_U(v);
    pas_push_int(thread, (int32_t)hal_bit_count(v));
}

// function hal_status_str(status: integer; var s: char; cap: integer): integer
HFI_FN(hal_status_str) {
    HFI_I(cap);
    HFI_I(s_a);
    HFI_I(status);
    const char *text = hal_status_str((hal_status_t)status);
    int32_t n = (int32_t)strlen(text);
    HFI_TRY(hfi_put_bytes(s_a, n < cap ? n : (cap < 0 ? 0 : cap), (const uint8_t *)text));
    pas_push_int(thread, n);
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_sys", hal_init, "function hal_init: integer"),
    HFI_E("hal_sys", hal_system_reset, "procedure hal_system_reset"),
    HFI_E("hal_sys", hal_system_get_reset_cause, "function hal_system_get_reset_cause(var cause: integer): integer"),
    HFI_E("hal_sys", hal_system_get_uid, "function hal_system_get_uid(var uid: char; var len: integer): integer"),
    HFI_E("hal_sys", hal_system_get_info,
          "function hal_system_get_info(var flash_bytes, ram_bytes: uint32; var cores: integer): integer"),
    HFI_E("hal_sys", hal_system_cpu_freq_hz, "function hal_system_cpu_freq_hz: uint32"),
    HFI_E("hal_sys", hal_system_set_cpu_freq_hz, "function hal_system_set_cpu_freq_hz(hz: uint32): integer"),
    HFI_E("hal_sys", hal_core_id, "function hal_core_id: integer"),
    HFI_E("hal_sys", hal_sleep_wakeup_pin, "function hal_sleep_wakeup_pin(pin, edge: integer): integer"),
    HFI_E("hal_sys", hal_sleep_wakeup_timer, "function hal_sleep_wakeup_timer(ms: uint32): integer"),
    HFI_E("hal_sys", hal_system_sleep, "function hal_system_sleep(mode: integer): integer"),
    HFI_E("hal_sys", hal_system_get_wake_source, "function hal_system_get_wake_source(var source: integer): integer"),
    HFI_E("hal_sys", hal_system_retained_get,
          "function hal_system_retained_get(index: integer; var value: uint32): integer"),
    HFI_E("hal_sys", hal_system_retained_set,
          "function hal_system_retained_set(index: integer; value: uint32): integer"),
    HFI_E("hal_sys", hal_system_jump, "function hal_system_jump(address: uint32): integer"),
    HFI_E("hal_sys", hal_crc32_update, "function hal_crc32_update(crc: uint32; var data: char; n: integer): uint32"),
    HFI_E("hal_sys", hal_crc16_ccitt_update,
          "function hal_crc16_ccitt_update(crc: integer; var data: char; n: integer): integer"),
    HFI_E("hal_sys", hal_crc16_modbus_update,
          "function hal_crc16_modbus_update(crc: integer; var data: char; n: integer): integer"),
    HFI_E("hal_sys", hal_crc8_update,
          "function hal_crc8_update(crc: integer; var data: char; n, poly: integer): integer"),
    HFI_E("hal_sys", hal_crc8_maxim_update,
          "function hal_crc8_maxim_update(crc: integer; var data: char; n: integer): integer"),
    HFI_E("hal_sys", hal_bit_and, "function hal_bit_and(a, b: uint32): uint32"),
    HFI_E("hal_sys", hal_bit_or, "function hal_bit_or(a, b: uint32): uint32"),
    HFI_E("hal_sys", hal_bit_xor, "function hal_bit_xor(a, b: uint32): uint32"),
    HFI_E("hal_sys", hal_bit_not, "function hal_bit_not(v: uint32): uint32"),
    HFI_E("hal_sys", hal_bit_shl, "function hal_bit_shl(v, n: uint32): uint32"),
    HFI_E("hal_sys", hal_bit_shr, "function hal_bit_shr(v, n: uint32): uint32"),
    HFI_E("hal_sys", hal_bit_sar, "function hal_bit_sar(v, n: uint32): uint32"),
    HFI_E("hal_sys", hal_bit_rol, "function hal_bit_rol(v, n: uint32): uint32"),
    HFI_E("hal_sys", hal_bit_ror, "function hal_bit_ror(v, n: uint32): uint32"),
    HFI_E("hal_sys", hal_bit_test, "function hal_bit_test(v, bit: uint32): boolean"),
    HFI_E("hal_sys", hal_bit_set, "function hal_bit_set(v, bit: uint32): uint32"),
    HFI_E("hal_sys", hal_bit_clear, "function hal_bit_clear(v, bit: uint32): uint32"),
    HFI_E("hal_sys", hal_bit_toggle, "function hal_bit_toggle(v, bit: uint32): uint32"),
    HFI_E("hal_sys", hal_bit_extract, "function hal_bit_extract(v, pos, width: uint32): uint32"),
    HFI_E("hal_sys", hal_bit_insert, "function hal_bit_insert(v, field, pos, width: uint32): uint32"),
    HFI_E("hal_sys", hal_bit_count, "function hal_bit_count(v: uint32): uint32"),
    HFI_E("hal_sys", hal_status_str, "function hal_status_str(status: integer; var s: char; cap: integer): integer"),
};

void hfi_register_sys(void) {
    HFI_REGISTER(k_entries);
}

#endif
