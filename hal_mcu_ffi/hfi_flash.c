// hfi_flash.c
// Pascal module `hal_flash`: the flash regions of the HAL.
#include "hfi.h"

#if HFI_WITH_FLASH

// function hal_flash_get_info(region: integer; var size, erase_size, write_size, erased_value: uint32;
//                             var read_only: boolean): integer
HFI_FN(hal_flash_get_info) {
    HFI_I(ro_addr);
    HFI_I(erased_addr);
    HFI_I(write_addr);
    HFI_I(erase_addr);
    HFI_I(size_addr);
    HFI_I(region);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (region < 0 || region > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_flash_info_t info = {0};
    hal_status_t st = hal_flash_get_info((uint8_t)region, &info);
    hfi_put_u32(size_addr, info.size);
    hfi_put_u32(erase_addr, info.erase_size);
    hfi_put_u32(write_addr, info.write_size);
    hfi_put_u32(erased_addr, info.erased_value);
    hfi_put_bool(ro_addr, info.read_only);
    hfi_ret(thread, st);
}

// function hal_flash_read(region: integer; offset: uint32; var data: char; n: integer): integer
HFI_FN(hal_flash_read) {
    HFI_I(n);
    HFI_I(data);
    HFI_U(offset);
    HFI_I(region);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (region < 0 || region > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    if (n < 0 || n > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    uint8_t buf[HFI_BUF_MAX] = {0};
    hal_status_t st = hal_flash_read((uint8_t)region, offset, buf, (size_t)n);
    HFI_TRY(hfi_put_bytes(data, n, buf));
    hfi_ret(thread, st);
}

// function hal_flash_write(region: integer; offset: uint32; var data: char; n: integer): integer
HFI_FN(hal_flash_write) {
    HFI_I(n);
    HFI_I(data);
    HFI_U(offset);
    HFI_I(region);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (region < 0 || region > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint8_t buf[HFI_BUF_MAX];
    HFI_TRY(hfi_get_bytes(data, n, buf));
    hfi_ret(thread, hal_flash_write((uint8_t)region, offset, buf, (size_t)n));
}

// function hal_flash_erase(region: integer; offset, n: uint32): integer
HFI_FN(hal_flash_erase) {
    HFI_U(n);
    HFI_U(offset);
    HFI_I(region);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (region < 0 || region > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_flash_erase((uint8_t)region, offset, n));
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_flash", hal_flash_get_info,
          "function hal_flash_get_info(region: integer; var size, erase_size, write_size, erased_value: uint32; var "
          "read_only: boolean): integer"),
    HFI_E("hal_flash", hal_flash_read,
          "function hal_flash_read(region: integer; offset: uint32; var data: char; n: integer): integer"),
    HFI_E("hal_flash", hal_flash_write,
          "function hal_flash_write(region: integer; offset: uint32; var data: char; n: integer): integer"),
    HFI_E("hal_flash", hal_flash_erase, "function hal_flash_erase(region: integer; offset, n: uint32): integer"),
};

void hfi_register_flash(void) {
    HFI_REGISTER(k_entries);
}

#endif
