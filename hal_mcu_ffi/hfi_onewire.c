// hfi_onewire.c
// Pascal module `hal_onewire`: the 1-Wire master of the HAL. A bus is a handle.
#include "hfi.h"

#if HFI_WITH_ONEWIRE

#define OW_MAX 4

static bool g_used[OW_MAX];
static hal_onewire_t g_ow[OW_MAX];

static hal_onewire_t *ow_of(int32_t handle) {
    int i = hfi_slot_find(g_used, OW_MAX, handle);
    return i < 0 ? NULL : &g_ow[i];
}

// function hal_onewire_init(pin: integer; var handle: integer): integer
HFI_FN(hal_onewire_init) {
    HFI_I(handle_addr);
    HFI_I(pin);
    pas_ext_put_int(handle_addr, 0);
    int i = hfi_slot_alloc(g_used, OW_MAX);
    if (i < 0) {
        hfi_ret(thread, HAL_ERR_NO_MEM);
        return;
    }
    memset(&g_ow[i], 0, sizeof g_ow[i]);
    hal_status_t st = hal_onewire_init(&g_ow[i], (hal_pin_t)pin);
    if (st == HAL_OK) {
        pas_ext_put_int(handle_addr, i + 1);
    } else {
        g_used[i] = false;
    }
    hfi_ret(thread, st);
}

// function hal_onewire_deinit(handle: integer): integer
HFI_FN(hal_onewire_deinit) {
    HFI_I(handle);
    hal_onewire_t *ow = ow_of(handle);
    if (ow == NULL) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_status_t st = hal_onewire_deinit(ow);
    g_used[handle - 1] = false;
    hfi_ret(thread, st);
}

// function hal_onewire_reset(handle: integer; var presence: boolean): integer
HFI_FN(hal_onewire_reset) {
    HFI_I(addr);
    HFI_I(handle);
    hal_onewire_t *ow = ow_of(handle);
    bool presence = false;
    hal_status_t st = ow == NULL ? HAL_ERR_INVALID_ARG : hal_onewire_reset(ow, &presence);
    hfi_put_bool(addr, presence);
    hfi_ret(thread, st);
}

// function hal_onewire_write_bit(handle: integer; bit: boolean): integer
HFI_FN(hal_onewire_write_bit) {
    HFI_B(bit);
    HFI_I(handle);
    hal_onewire_t *ow = ow_of(handle);
    hfi_ret(thread, ow == NULL ? HAL_ERR_INVALID_ARG : hal_onewire_write_bit(ow, bit));
}

// function hal_onewire_read_bit(handle: integer; var bit: boolean): integer
HFI_FN(hal_onewire_read_bit) {
    HFI_I(addr);
    HFI_I(handle);
    hal_onewire_t *ow = ow_of(handle);
    bool bit = false;
    hal_status_t st = ow == NULL ? HAL_ERR_INVALID_ARG : hal_onewire_read_bit(ow, &bit);
    hfi_put_bool(addr, bit);
    hfi_ret(thread, st);
}

// function hal_onewire_write_byte(handle, value: integer): integer
HFI_FN(hal_onewire_write_byte) {
    HFI_I(value);
    HFI_I(handle);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (value < 0 || value > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_onewire_t *ow = ow_of(handle);
    hfi_ret(thread, ow == NULL ? HAL_ERR_INVALID_ARG : hal_onewire_write_byte(ow, (uint8_t)value));
}

// function hal_onewire_read_byte(handle: integer; var value: integer): integer
HFI_FN(hal_onewire_read_byte) {
    HFI_I(addr);
    HFI_I(handle);
    hal_onewire_t *ow = ow_of(handle);
    uint8_t value = 0;
    hal_status_t st = ow == NULL ? HAL_ERR_INVALID_ARG : hal_onewire_read_byte(ow, &value);
    pas_ext_put_int(addr, value);
    hfi_ret(thread, st);
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_onewire", hal_onewire_init, "function hal_onewire_init(pin: integer; var handle: integer): integer"),
    HFI_E("hal_onewire", hal_onewire_deinit, "function hal_onewire_deinit(handle: integer): integer"),
    HFI_E("hal_onewire", hal_onewire_reset,
          "function hal_onewire_reset(handle: integer; var presence: boolean): integer"),
    HFI_E("hal_onewire", hal_onewire_write_bit,
          "function hal_onewire_write_bit(handle: integer; bit: boolean): integer"),
    HFI_E("hal_onewire", hal_onewire_read_bit,
          "function hal_onewire_read_bit(handle: integer; var bit: boolean): integer"),
    HFI_E("hal_onewire", hal_onewire_write_byte, "function hal_onewire_write_byte(handle, value: integer): integer"),
    HFI_E("hal_onewire", hal_onewire_read_byte,
          "function hal_onewire_read_byte(handle: integer; var value: integer): integer"),
};

void hfi_register_onewire(void) {
    HFI_REGISTER(k_entries);
}

#endif
