// hfi_rng.c
// Pascal module `hal_rng`: the random number generator of the HAL.
#include "hfi.h"

#if HFI_WITH_RNG

// function hal_rng_get(var buf: char; n: integer): integer
HFI_FN(hal_rng_get) {
    HFI_I(n);
    HFI_I(buf);
    if (n < 0 || n > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    uint8_t bytes[HFI_BUF_MAX] = {0};
    hal_status_t st = hal_rng_get(bytes, (size_t)n);
    HFI_TRY(hfi_put_bytes(buf, n, bytes));
    hfi_ret(thread, st);
}

// function hal_rng_u32(var value: integer): integer
HFI_FN(hal_rng_u32) {
    HFI_I(addr);
    uint32_t v = 0;
    hal_status_t st = hal_rng_u32(&v);
    hfi_put_u32(addr, v);
    hfi_ret(thread, st);
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_rng", hal_rng_get, "function hal_rng_get(var buf: char; n: integer): integer"),
    HFI_E("hal_rng", hal_rng_u32, "function hal_rng_u32(var value: integer): integer"),
};

void hfi_register_rng(void) {
    HFI_REGISTER(k_entries);
}

#endif
