#include "dummy_common.h"
#include "hal_dummy.h"

#include <math.h>

#if HAL_ENABLE_ADC

// Simulated ADC with HAL_DUMMY_ADC_CHANNELS channels (channel k is pin k) and a maximum resolution
// of 12 bits. Without an override each pin shows a slow sine wave around the middle of a 3.3 V
// supply, with a different frequency and phase per pin. hal_dummy_adc_set_mv fixes a pin to a
// voltage. The internal channels (temperature, reference, supply, battery) have typical values.

#define ADC_MAX_BITS     12u
#define ADC_VDD_MV       3300u
#define ADC_INT_REF_MV   1100u
#define ADC_EXT_REF_MV   2500u
#define ADC_BANDGAP_MV   1200u
#define ADC_BURST_MAX_HZ 1000000u

typedef struct {
    bool used;
    bool fixed;
    uint32_t fixed_mv;
} channel_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static channel_t g_ch[HAL_DUMMY_ADC_CHANNELS];
static bool g_int_fixed;
static int32_t g_int_temp_cdeg;
static uint32_t g_int_vdd_mv = ADC_VDD_MV;
static uint32_t g_int_vbat_mv = 3000u;

// Voltage on a pin at simulated time @p t seconds.
static uint32_t pin_mv(uint32_t pin, double t) {
    double v;
    uint32_t fixed_mv = 0;
    bool fixed;
    pthread_mutex_lock(&g_lock);
    fixed = g_ch[pin].fixed;
    if (fixed) {
        fixed_mv = g_ch[pin].fixed_mv;
    }
    pthread_mutex_unlock(&g_lock);
    if (fixed) {
        return fixed_mv;
    }
    v = 1650.0 + 1000.0 * sin(2.0 * 3.14159265358979 * (0.05 + 0.01 * (double)pin) * t + 0.4 * (double)pin);
    return (uint32_t)lround(v);
}

static double sim_time(void) {
    return (double)dummy_boot_us() / 1e6;
}

static uint32_t reference_mv(hal_adc_ref_t ref) {
    switch (ref) {
        case HAL_ADC_REF_INTERNAL:
            return ADC_INT_REF_MV;
        case HAL_ADC_REF_EXTERNAL:
            return ADC_EXT_REF_MV;
        default:
            return ADC_VDD_MV;
    }
}

hal_status_t hal_adc_init(const hal_adc_config_t *cfg, hal_adc_t *adc) {
    uint32_t range;
    uint8_t bits;
    hal_status_t s = HAL_OK;
    if (cfg == NULL || adc == NULL || cfg->pin >= (hal_pin_t)HAL_DUMMY_ADC_CHANNELS ||
        (unsigned)cfg->reference > (unsigned)HAL_ADC_REF_EXTERNAL) {
        return HAL_ERR_INVALID_ARG;
    }
    bits = (cfg->resolution_bits == 0u) ? (uint8_t)ADC_MAX_BITS : cfg->resolution_bits;
    range = reference_mv(cfg->reference);
    if (bits < 6u || bits > ADC_MAX_BITS || cfg->full_scale_mv > range) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (g_ch[cfg->pin].used) {
        s = HAL_ERR_BUSY;
    } else {
        g_ch[cfg->pin].used = true;
    }
    pthread_mutex_unlock(&g_lock);
    if (s != HAL_OK) {
        return s;
    }
    adc->pin = cfg->pin;
    adc->resolution_bits = bits;
    adc->full_scale_mv = range;
    adc->max_raw = (1u << bits) - 1u;
    adc->priv = &g_ch[cfg->pin];
    return HAL_OK;
}

hal_status_t hal_adc_deinit(hal_adc_t *adc) {
    channel_t *ch;
    if (adc == NULL || adc->priv == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    ch = (channel_t *)adc->priv;
    pthread_mutex_lock(&g_lock);
    ch->used = false;
    pthread_mutex_unlock(&g_lock);
    adc->priv = NULL;
    return HAL_OK;
}

// Converts a voltage to a raw code of the channel (clamped to the full scale).
static uint32_t mv_to_raw(const hal_adc_t *adc, uint32_t mv) {
    uint64_t v = (mv > adc->full_scale_mv) ? adc->full_scale_mv : mv;
    return (uint32_t)((v * adc->max_raw + adc->full_scale_mv / 2u) / adc->full_scale_mv);
}

hal_status_t hal_adc_read_raw(const hal_adc_t *adc, uint32_t *raw) {
    if (adc == NULL || raw == NULL || adc->priv == NULL || adc->pin >= (hal_pin_t)HAL_DUMMY_ADC_CHANNELS) {
        return HAL_ERR_INVALID_ARG;
    }
    *raw = mv_to_raw(adc, pin_mv((uint32_t)adc->pin, sim_time()));
    return HAL_OK;
}

hal_status_t hal_adc_read_burst(const hal_adc_t *adc, uint16_t *buf, size_t count, uint32_t sample_rate_hz) {
    double t0;
    if (adc == NULL || buf == NULL || count == 0u || adc->priv == NULL ||
        adc->pin >= (hal_pin_t)HAL_DUMMY_ADC_CHANNELS || sample_rate_hz == 0u || sample_rate_hz > ADC_BURST_MAX_HZ) {
        return HAL_ERR_INVALID_ARG;
    }
    t0 = sim_time();
    for (size_t i = 0; i < count; i++) {
        buf[i] = (uint16_t)mv_to_raw(adc, pin_mv((uint32_t)adc->pin, t0 + (double)i / (double)sample_rate_hz));
    }
    // The capture lasts as long as the samples take at the requested rate.
    dummy_sleep_us((uint64_t)count * 1000000u / sample_rate_hz);
    return HAL_OK;
}

hal_status_t hal_adc_read_mv_cal(const hal_adc_t *adc, uint32_t *mv) {
    uint32_t raw;
    hal_status_t s;
    if (adc == NULL || mv == NULL || adc->max_raw == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    s = hal_adc_read_raw(adc, &raw);
    if (s == HAL_OK) {
        *mv = (uint32_t)(((uint64_t)raw * adc->full_scale_mv + adc->max_raw / 2u) / adc->max_raw);
    }
    return s;
}

hal_status_t hal_adc_read_temp_cdeg(int32_t *cdeg) {
    if (cdeg == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (g_int_fixed) {
        *cdeg = g_int_temp_cdeg;
    } else {
        *cdeg = (int32_t)lround(3500.0 + 100.0 * sin(2.0 * 3.14159265358979 * sim_time() / 120.0));
    }
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_adc_read_vref_mv(uint32_t *mv) {
    if (mv == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    *mv = ADC_BANDGAP_MV;
    return HAL_OK;
}

hal_status_t hal_adc_read_vdd_mv(uint32_t *mv) {
    if (mv == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    *mv = g_int_vdd_mv;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_adc_read_vbat_mv(uint32_t *mv) {
    if (mv == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    *mv = g_int_vbat_mv;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

// ---------------------------------------------------------------------------------------------
// Simulation controls (hal_dummy.h)
// ---------------------------------------------------------------------------------------------

hal_status_t hal_dummy_adc_set_mv(hal_pin_t pin, uint32_t mv) {
    if (pin >= (hal_pin_t)HAL_DUMMY_ADC_CHANNELS) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    g_ch[pin].fixed = true;
    g_ch[pin].fixed_mv = mv;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_dummy_adc_clear(hal_pin_t pin) {
    if (pin >= (hal_pin_t)HAL_DUMMY_ADC_CHANNELS) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    g_ch[pin].fixed = false;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

void hal_dummy_adc_set_internal(int32_t temp_cdeg, uint32_t vdd_mv, uint32_t vbat_mv) {
    pthread_mutex_lock(&g_lock);
    g_int_fixed = true;
    g_int_temp_cdeg = temp_cdeg;
    g_int_vdd_mv = vdd_mv;
    g_int_vbat_mv = vbat_mv;
    pthread_mutex_unlock(&g_lock);
}

#endif // HAL_ENABLE_ADC
