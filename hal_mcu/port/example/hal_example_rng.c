#include "example_common.h"

#if HAL_ENABLE_RNG

// True random number generator of the EX32. The peripheral produces one 32-bit word at a time and sets
// READY when a word is available; reading DATA consumes it. The first word after enabling takes a few
// hundred microseconds. If no word shows up within RNG_WORD_TIMEOUT_US the entropy source is not ready
// and the function returns HAL_ERR_BUSY, so that the caller can try again (the HAL contract).

#if HAL_HAS_RNG

#define RNG_WORD_TIMEOUT_US 2000u

hal_status_t hal_rng_get(void *buf, size_t len) {
    uint8_t *out = (uint8_t *)buf;
    if (buf == NULL && len > 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    EX_RNG->CTRL = 1u;
    while (len > 0u) {
        uint32_t word;
        size_t n = (len < 4u) ? len : 4u;
        if (ex_wait_reg(&EX_RNG->STATUS, EX_RNG_STATUS_READY, EX_RNG_STATUS_READY, RNG_WORD_TIMEOUT_US) != HAL_OK) {
            return HAL_ERR_BUSY;
        }
        word = EX_RNG->DATA;
        for (size_t i = 0; i < n; i++) {
            out[i] = (uint8_t)(word >> (8u * i));
        }
        out += n;
        len -= n;
    }
    return HAL_OK;
}

#else

// A chip without a hardware generator reports it. The HAL does not fake randomness with a pseudo-random
// sequence, because callers use the result for keys and identifiers.
hal_status_t hal_rng_get(void *buf, size_t len) {
    (void)buf;
    (void)len;
    return HAL_ERR_NOT_SUPPORTED;
}

#endif // HAL_HAS_RNG

#endif // HAL_ENABLE_RNG
