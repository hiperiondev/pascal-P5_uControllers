// hfi_i2s.c
// Pascal module `hal_i2s`: the I2S group of the HAL.
#include "hfi.h"

#if HFI_WITH_I2S

// function hal_i2s_init(port, direction: integer; slave: boolean; format: integer; sample_rate_hz: uint32;
//                       bits, channels, bclk_pin, ws_pin, data_out_pin, data_in_pin: integer; use_mclk: boolean;
//                       mclk_pin: integer): integer
HFI_FN(hal_i2s_init) {
    HFI_I(mclk);
    HFI_B(use_mclk);
    HFI_I(din);
    HFI_I(dout);
    HFI_I(ws);
    HFI_I(bclk);
    HFI_I(channels);
    HFI_I(bits);
    HFI_U(rate);
    HFI_I(format);
    HFI_B(slave);
    HFI_I(direction);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX || bits < 0 || bits > UINT8_MAX || channels < 0 || channels > UINT8_MAX ||
        !hfi_enum_fits(direction, HAL_I2S_DIR_DUPLEX) || !hfi_enum_fits(format, HAL_I2S_FMT_LSB_JUSTIFIED)) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_i2s_config_t cfg = {.port = (uint8_t)port,
                            .direction = (hal_i2s_dir_t)direction,
                            .slave = slave,
                            .format = (hal_i2s_format_t)format,
                            .sample_rate_hz = rate,
                            .bits = (uint8_t)bits,
                            .channels = (uint8_t)channels,
                            .bclk_pin = (hal_pin_t)bclk,
                            .ws_pin = (hal_pin_t)ws,
                            .data_out_pin = (hal_pin_t)dout,
                            .data_in_pin = (hal_pin_t)din,
                            .use_mclk = use_mclk,
                            .mclk_pin = (hal_pin_t)mclk};
    hfi_ret(thread, hal_i2s_init(&cfg));
}

// function hal_i2s_deinit(port: integer): integer
HFI_FN(hal_i2s_deinit) {
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_i2s_deinit((uint8_t)port));
}

// function hal_i2s_write(port: integer; var data: char; n: integer; var written: integer; timeout_ms: uint32): integer
HFI_FN(hal_i2s_write) {
    HFI_U(timeout);
    HFI_I(written_addr);
    HFI_I(n);
    HFI_I(data);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint8_t buf[HFI_BUF_MAX];
    HFI_TRY(hfi_get_bytes(data, n, buf));
    size_t written = 0;
    hal_status_t st = hal_i2s_write((uint8_t)port, buf, (size_t)n, &written, timeout);
    hfi_put_u32(written_addr, (uint32_t)written);
    hfi_ret(thread, st);
}

// function hal_i2s_read(port: integer; var data: char; n: integer; var got: integer; timeout_ms: uint32): integer
HFI_FN(hal_i2s_read) {
    HFI_U(timeout);
    HFI_I(got_addr);
    HFI_I(n);
    HFI_I(data);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    if (n < 0 || n > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    uint8_t buf[HFI_BUF_MAX];
    size_t got = 0;
    hal_status_t st = hal_i2s_read((uint8_t)port, buf, (size_t)n, &got, timeout);
    HFI_TRY(hfi_put_bytes(data, (int32_t)got, buf));
    hfi_put_u32(got_addr, (uint32_t)got);
    hfi_ret(thread, st);
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_i2s", hal_i2s_init,
          "function hal_i2s_init(port, direction: integer; slave: boolean; format: integer; sample_rate_hz: uint32; "
          "bits, channels, bclk_pin, ws_pin, data_out_pin, data_in_pin: integer; use_mclk: boolean; mclk_pin: "
          "integer): integer"),
    HFI_E("hal_i2s", hal_i2s_deinit, "function hal_i2s_deinit(port: integer): integer"),
    HFI_E("hal_i2s", hal_i2s_write,
          "function hal_i2s_write(port: integer; var data: char; n: integer; var written: integer; timeout_ms: "
          "uint32): integer"),
    HFI_E("hal_i2s", hal_i2s_read,
          "function hal_i2s_read(port: integer; var data: char; n: integer; var got: integer; timeout_ms: uint32): "
          "integer"),
};

void hfi_register_i2s(void) {
    HFI_REGISTER(k_entries);
}

#endif
