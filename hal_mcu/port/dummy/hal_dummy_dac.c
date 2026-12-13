#include "dummy_common.h"
#include "hal_dummy.h"

#if HAL_ENABLE_DAC

// Simulated DAC: each channel keeps the raw value written and converts it to a voltage against
// a 3.3 V reference. Resolutions from 6 to 12 bits are accepted.

#define DAC_VREF_MV  3300u
#define DAC_MIN_BITS 6u
#define DAC_MAX_BITS 12u

typedef struct {
    bool enabled;
    uint8_t bits;
    uint32_t raw;
} channel_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static channel_t g_ch[HAL_DAC_CHANNELS > 0 ? HAL_DAC_CHANNELS : 1];

hal_status_t hal_dac_init(uint8_t channel, uint8_t resolution_bits) {
    hal_status_t s = HAL_OK;
    if (channel >= HAL_DAC_CHANNELS || resolution_bits < DAC_MIN_BITS || resolution_bits > DAC_MAX_BITS) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (g_ch[channel].enabled) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        g_ch[channel].enabled = true;
        g_ch[channel].bits = resolution_bits;
        g_ch[channel].raw = 0;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_dac_write(uint8_t channel, uint32_t value) {
    hal_status_t s = HAL_OK;
    uint32_t max;
    if (channel >= HAL_DAC_CHANNELS) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_ch[channel].enabled) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        max = (1u << g_ch[channel].bits) - 1u;
        g_ch[channel].raw = (value > max) ? max : value;
    }
    pthread_mutex_unlock(&g_lock);
    if (s == HAL_OK) {
        DUMMY_TRACE("dac", "channel %u <- %u", (unsigned)channel, (unsigned)value);
    }
    return s;
}

hal_status_t hal_dac_deinit(uint8_t channel) {
    hal_status_t s = HAL_OK;
    if (channel >= HAL_DAC_CHANNELS) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_ch[channel].enabled) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        memset(&g_ch[channel], 0, sizeof g_ch[channel]);
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

// ---------------------------------------------------------------------------------------------
// Simulation controls (hal_dummy.h)
// ---------------------------------------------------------------------------------------------

hal_status_t hal_dummy_dac_get(uint8_t channel, uint32_t *raw, uint32_t *mv) {
    hal_status_t s = HAL_OK;
    if (channel >= HAL_DAC_CHANNELS) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_ch[channel].enabled) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        uint32_t max = (1u << g_ch[channel].bits) - 1u;
        if (raw != NULL) {
            *raw = g_ch[channel].raw;
        }
        if (mv != NULL) {
            *mv = (uint32_t)(((uint64_t)g_ch[channel].raw * DAC_VREF_MV + max / 2u) / max);
        }
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

#endif // HAL_ENABLE_DAC
