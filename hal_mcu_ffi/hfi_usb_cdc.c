// hfi_usb_cdc.c
// Pascal module `hal_usb_cdc`: the USB serial device of the HAL.
#include "hfi.h"

#if HFI_WITH_USB_CDC

// function hal_usb_cdc_init: integer
HFI_FN(hal_usb_cdc_init) {
    hfi_ret(thread, hal_usb_cdc_init());
}

// function hal_usb_cdc_deinit: integer
HFI_FN(hal_usb_cdc_deinit) {
    hfi_ret(thread, hal_usb_cdc_deinit());
}

// function hal_usb_cdc_connected(var connected: boolean): integer
HFI_FN(hal_usb_cdc_connected) {
    HFI_I(addr);
    bool connected = false;
    hal_status_t st = hal_usb_cdc_connected(&connected);
    hfi_put_bool(addr, connected);
    hfi_ret(thread, st);
}

// function hal_usb_cdc_write(var data: char; n: integer; timeout_ms: uint32): integer
HFI_FN(hal_usb_cdc_write) {
    HFI_U(timeout);
    HFI_I(n);
    HFI_I(data);
    uint8_t buf[HFI_BUF_MAX];
    HFI_TRY(hfi_get_bytes(data, n, buf));
    hfi_ret(thread, hal_usb_cdc_write(buf, (size_t)n, timeout));
}

// function hal_usb_cdc_read(var buf: char; n: integer; var got: integer; timeout_ms: uint32): integer
HFI_FN(hal_usb_cdc_read) {
    HFI_U(timeout);
    HFI_I(got_addr);
    HFI_I(n);
    HFI_I(data);
    if (n < 0 || n > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    uint8_t buf[HFI_BUF_MAX];
    size_t got = 0;
    hal_status_t st = hal_usb_cdc_read(buf, (size_t)n, &got, timeout);
    HFI_TRY(hfi_put_bytes(data, (int32_t)got, buf));
    hfi_put_u32(got_addr, (uint32_t)got);
    hfi_ret(thread, st);
}

// function hal_usb_cdc_available(var count: integer): integer
HFI_FN(hal_usb_cdc_available) {
    HFI_I(addr);
    size_t count = 0;
    hal_status_t st = hal_usb_cdc_available(&count);
    hfi_put_u32(addr, (uint32_t)count);
    hfi_ret(thread, st);
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_usb_cdc", hal_usb_cdc_init, "function hal_usb_cdc_init: integer"),
    HFI_E("hal_usb_cdc", hal_usb_cdc_deinit, "function hal_usb_cdc_deinit: integer"),
    HFI_E("hal_usb_cdc", hal_usb_cdc_connected, "function hal_usb_cdc_connected(var connected: boolean): integer"),
    HFI_E("hal_usb_cdc", hal_usb_cdc_write,
          "function hal_usb_cdc_write(var data: char; n: integer; timeout_ms: uint32): integer"),
    HFI_E("hal_usb_cdc", hal_usb_cdc_read,
          "function hal_usb_cdc_read(var buf: char; n: integer; var got: integer; timeout_ms: uint32): integer"),
    HFI_E("hal_usb_cdc", hal_usb_cdc_available, "function hal_usb_cdc_available(var count: integer): integer"),
};

void hfi_register_usb_cdc(void) {
    HFI_REGISTER(k_entries);
}

#endif
