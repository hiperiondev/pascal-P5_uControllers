// hfi_bt_classic.c
// Pascal module `hal_bt`: the Bluetooth classic serial profile (SPP) of the HAL.
#include "hfi.h"

#if HFI_WITH_BT_CLASSIC

// function hal_bt_spp_init(var name: char; n: integer): integer
HFI_FN(hal_bt_spp_init) {
    HFI_I(n);
    HFI_I(name_a);
    char name[HFI_STR_MAX];
    HFI_TRY(hfi_get_string(name_a, n, name, sizeof name));
    hfi_ret(thread, hal_bt_spp_init(name));
}

// function hal_bt_spp_deinit: integer
HFI_FN(hal_bt_spp_deinit) {
    hfi_ret(thread, hal_bt_spp_deinit());
}

// function hal_bt_spp_connected(var connected: boolean): integer
HFI_FN(hal_bt_spp_connected) {
    HFI_I(addr);
    bool connected = false;
    hal_status_t st = hal_bt_spp_connected(&connected);
    hfi_put_bool(addr, connected);
    hfi_ret(thread, st);
}

// function hal_bt_spp_write(var data: char; n: integer; timeout_ms: uint32): integer
HFI_FN(hal_bt_spp_write) {
    HFI_U(timeout);
    HFI_I(n);
    HFI_I(data);
    uint8_t buf[HFI_BUF_MAX];
    HFI_TRY(hfi_get_bytes(data, n, buf));
    hfi_ret(thread, hal_bt_spp_write(buf, (size_t)n, timeout));
}

// function hal_bt_spp_read(var buf: char; n: integer; var got: integer; timeout_ms: uint32): integer
HFI_FN(hal_bt_spp_read) {
    HFI_U(timeout);
    HFI_I(got_a);
    HFI_I(n);
    HFI_I(data);
    if (n < 0 || n > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    uint8_t buf[HFI_BUF_MAX];
    size_t got = 0;
    hal_status_t st = hal_bt_spp_read(buf, (size_t)n, &got, timeout);
    HFI_TRY(hfi_put_bytes(data, (int32_t)got, buf));
    hfi_put_u32(got_a, (uint32_t)got);
    hfi_ret(thread, st);
}

// function hal_bt_spp_available(var count: integer): integer
HFI_FN(hal_bt_spp_available) {
    HFI_I(addr);
    size_t count = 0;
    hal_status_t st = hal_bt_spp_available(&count);
    hfi_put_u32(addr, (uint32_t)count);
    hfi_ret(thread, st);
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_bt", hal_bt_spp_init, "function hal_bt_spp_init(var name: char; n: integer): integer"),
    HFI_E("hal_bt", hal_bt_spp_deinit, "function hal_bt_spp_deinit: integer"),
    HFI_E("hal_bt", hal_bt_spp_connected, "function hal_bt_spp_connected(var connected: boolean): integer"),
    HFI_E("hal_bt", hal_bt_spp_write,
          "function hal_bt_spp_write(var data: char; n: integer; timeout_ms: uint32): integer"),
    HFI_E("hal_bt", hal_bt_spp_read,
          "function hal_bt_spp_read(var buf: char; n: integer; var got: integer; timeout_ms: uint32): integer"),
    HFI_E("hal_bt", hal_bt_spp_available, "function hal_bt_spp_available(var count: integer): integer"),
};

void hfi_register_bt_classic(void) {
    HFI_REGISTER(k_entries);
}

#endif
