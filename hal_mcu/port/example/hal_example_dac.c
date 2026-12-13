#include "example_common.h"

#if HAL_ENABLE_DAC

// DAC of the EX32 family. The base EX32 has no DAC (HAL_HAS_DAC is 0), so by default every function reports
// HAL_ERR_NOT_SUPPORTED, exactly as the HAL contract demands for a missing capability. The branch under
// HAL_HAS_DAC shows the same functions for a family member that has a single 12-bit DAC: the output
// value is written left-aligned to a 12-bit register, so a lower resolution is a shift.

#if HAL_HAS_DAC

#define DAC_NATIVE_BITS 12u

static uint8_t g_bits; // 0 = channel not initialised.

hal_status_t hal_dac_init(uint8_t channel, uint8_t resolution_bits) {
    if (channel >= HAL_DAC_CHANNELS) {
        return HAL_ERR_INVALID_ARG;
    }
    if (resolution_bits == 0u) {
        resolution_bits = DAC_NATIVE_BITS;
    }
    // The port accepts the resolutions that are a plain shift of the native one.
    if (resolution_bits < 8u || resolution_bits > DAC_NATIVE_BITS) {
        return HAL_ERR_NOT_SUPPORTED;
    }
    g_bits = resolution_bits;
    EX_DAC->DATA = 0;
    EX_DAC->CTRL = 1u;
    return HAL_OK;
}

hal_status_t hal_dac_write(uint8_t channel, uint32_t value) {
    uint32_t max;
    if (channel >= HAL_DAC_CHANNELS) {
        return HAL_ERR_INVALID_ARG;
    }
    if (g_bits == 0u) {
        return HAL_ERR_INVALID_STATE;
    }
    max = (1u << g_bits) - 1u;
    if (value > max) {
        value = max; // The contract limits the value instead of failing.
    }
    EX_DAC->DATA = value << (DAC_NATIVE_BITS - g_bits);
    return HAL_OK;
}

hal_status_t hal_dac_deinit(uint8_t channel) {
    if (channel >= HAL_DAC_CHANNELS) {
        return HAL_ERR_INVALID_ARG;
    }
    EX_DAC->CTRL = 0;
    g_bits = 0;
    return HAL_OK;
}

#else

hal_status_t hal_dac_init(uint8_t channel, uint8_t resolution_bits) {
    (void)channel;
    (void)resolution_bits;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_dac_write(uint8_t channel, uint32_t value) {
    (void)channel;
    (void)value;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_dac_deinit(uint8_t channel) {
    (void)channel;
    return HAL_ERR_NOT_SUPPORTED;
}

#endif // HAL_HAS_DAC

#endif // HAL_ENABLE_DAC
