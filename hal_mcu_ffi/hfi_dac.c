// hfi_dac.c
// Pascal module `hal_dac`: the DAC group of the HAL.
#include "hfi.h"

#if HFI_WITH_DAC

// function hal_dac_init(channel, resolution_bits: integer): integer
HFI_FN(hal_dac_init) {
    HFI_I(bits);
    HFI_I(channel);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (channel < 0 || channel > UINT8_MAX || bits < 0 || bits > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_dac_init((uint8_t)channel, (uint8_t)bits));
}

// function hal_dac_write(channel: integer; value: uint32): integer
HFI_FN(hal_dac_write) {
    HFI_U(value);
    HFI_I(channel);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (channel < 0 || channel > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_dac_write((uint8_t)channel, value));
}

// function hal_dac_deinit(channel: integer): integer
HFI_FN(hal_dac_deinit) {
    HFI_I(channel);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (channel < 0 || channel > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_dac_deinit((uint8_t)channel));
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_dac", hal_dac_init, "function hal_dac_init(channel, resolution_bits: integer): integer"),
    HFI_E("hal_dac", hal_dac_write, "function hal_dac_write(channel: integer; value: uint32): integer"),
    HFI_E("hal_dac", hal_dac_deinit, "function hal_dac_deinit(channel: integer): integer"),
};

void hfi_register_dac(void) {
    HFI_REGISTER(k_entries);
}

#endif
