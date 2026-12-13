#include "example_common.h"

#if HAL_ENABLE_FLASH

// Raw flash of the EX32. One region (number 0) maps the last 16 KiB of the program flash. Pages of 1 KiB
// are erased as a unit and words of 4 bytes are programmed one at a time. A programmed bit cannot go back
// to 1 without erasing the page, so a write on top of old data does not produce the requested bytes; the
// port reads every word back and reports HAL_ERR_IO in that case.
//
// The flash controller does the work. While it works the CPU stalls on this chip, so the helpers
// ex_flash_erase_page and ex_flash_program_word can run from flash. A chip whose CPU keeps fetching code
// from the flash being written must place those helpers in RAM with HAL_RAMFUNC and mask interrupts
// whose handlers live in flash.
//
// Reads are plain memory reads: the flash is mapped in the address space.

static bool in_range(uint32_t offset, size_t len) {
    return offset <= EX_FLASH_BYTES && len <= (size_t)(EX_FLASH_BYTES - offset);
}

hal_status_t hal_flash_get_info(uint8_t region, hal_flash_info_t *info) {
    if (info == NULL || region >= HAL_FLASH_REGIONS) {
        return HAL_ERR_INVALID_ARG;
    }
    info->size = EX_FLASH_BYTES;
    info->erase_size = EX_FLASH_ERASE_BYTES;
    info->write_size = EX_FLASH_WRITE_BYTES;
    info->erased_value = 0xFFu;
    info->read_only = false;
    return HAL_OK;
}

hal_status_t hal_flash_read(uint8_t region, uint32_t offset, void *data, size_t len) {
    uint8_t *out = (uint8_t *)data;
    if (region >= HAL_FLASH_REGIONS || (data == NULL && len > 0u) || !in_range(offset, len)) {
        return HAL_ERR_INVALID_ARG;
    }
    for (size_t i = 0; i < len; i++) {
        out[i] = *EX_FLASH_PTR(offset + (uint32_t)i);
    }
    return HAL_OK;
}

hal_status_t hal_flash_write(uint8_t region, uint32_t offset, const void *data, size_t len) {
    const uint8_t *in = (const uint8_t *)data;
    if (region >= HAL_FLASH_REGIONS || (data == NULL && len > 0u) || !in_range(offset, len)) {
        return HAL_ERR_INVALID_ARG;
    }
    if ((offset % EX_FLASH_WRITE_BYTES) != 0u || (len % EX_FLASH_WRITE_BYTES) != 0u) {
        return HAL_ERR_ALIGN;
    }
    for (size_t i = 0; i < len; i += EX_FLASH_WRITE_BYTES) {
        // The word is built byte by byte so that the buffer needs no alignment.
        uint32_t word =
            (uint32_t)in[i] | ((uint32_t)in[i + 1u] << 8) | ((uint32_t)in[i + 2u] << 16) | ((uint32_t)in[i + 3u] << 24);
        uint32_t at = offset + (uint32_t)i;
        hal_status_t s = ex_flash_program_word(at, word);
        if (s != HAL_OK) {
            return s;
        }
        for (uint32_t b = 0; b < EX_FLASH_WRITE_BYTES; b++) {
            if (*EX_FLASH_PTR(at + b) != in[i + b]) {
                return HAL_ERR_IO; // The target was not erased.
            }
        }
    }
    return HAL_OK;
}

hal_status_t hal_flash_erase(uint8_t region, uint32_t offset, size_t len) {
    if (region >= HAL_FLASH_REGIONS || !in_range(offset, len)) {
        return HAL_ERR_INVALID_ARG;
    }
    if ((offset % EX_FLASH_ERASE_BYTES) != 0u || (len % EX_FLASH_ERASE_BYTES) != 0u) {
        return HAL_ERR_ALIGN;
    }
    for (size_t i = 0; i < len; i += EX_FLASH_ERASE_BYTES) {
        hal_status_t s = ex_flash_erase_page(offset + (uint32_t)i);
        if (s != HAL_OK) {
            return s;
        }
    }
    return HAL_OK;
}

#endif // HAL_ENABLE_FLASH
