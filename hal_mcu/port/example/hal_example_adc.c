#include "example_common.h"

#if HAL_ENABLE_ADC

// ADC of the EX32: one 12-bit converter shared by eight external channels (pins 0 to 7 of port 0) and three
// internal ones (temperature sensor, bandgap reference, battery divider). Two references exist: the supply
// voltage and the internal 1.2 V bandgap. The converter is shared, so a conversion is started with the
// interrupts masked to keep the channel selection and the start bit together.
//
// A lower resolution than 12 bits is obtained by shifting the result right. A channel that was configured
// by hal_adc_init has its pin switched to analog mode.

#define ADC_MAX_BITS              12u
#define ADC_VDD_MV                3300u
#define ADC_BANDGAP_MV            1200u
#define ADC_CONVERSION_TIMEOUT_US 10000u
// Typical values of the temperature sensor: 25 degrees C reads 1800 counts with the supply as reference
// and the slope is 5.33 counts per degree, that is 18.76 hundredths of a degree per count.
#define ADC_TEMP_25C_COUNTS          1800
#define ADC_TEMP_CDEG_PER_COUNT_X100 1876

// Converts one channel and returns the 12-bit result.
static hal_status_t convert(uint32_t chan, bool internal_ref, uint32_t *raw12) {
    uint32_t state = ex_irq_save();
    hal_status_t s;
    EX_ADC->CTRL = EX_ADC_CTRL_EN | (internal_ref ? EX_ADC_CTRL_REF_INT : EX_ADC_CTRL_REF_VDD);
    EX_ADC->CHAN = chan;
    EX_ADC->CTRL |= EX_ADC_CTRL_START;
    s = ex_wait_reg(&EX_ADC->STATUS, EX_ADC_STATUS_EOC, EX_ADC_STATUS_EOC, ADC_CONVERSION_TIMEOUT_US);
    if (s == HAL_OK) {
        *raw12 = EX_ADC->DATA & 0xFFFu;
    }
    ex_irq_restore(state);
    return s;
}

hal_status_t hal_adc_init(const hal_adc_config_t *cfg, hal_adc_t *adc) {
    uint8_t bits;
    uint32_t full_scale;
    if (cfg == NULL || adc == NULL || cfg->pin >= EX_ADC_CHANNELS) {
        return HAL_ERR_INVALID_ARG;
    }
    switch (cfg->reference) {
        case HAL_ADC_REF_DEFAULT:
        case HAL_ADC_REF_VDD:
            full_scale = ADC_VDD_MV;
            break;
        case HAL_ADC_REF_INTERNAL:
            full_scale = ADC_BANDGAP_MV;
            break;
        default:
            return HAL_ERR_NOT_SUPPORTED; // There is no external reference pin on the EX32.
    }
    bits = (cfg->resolution_bits == 0u || cfg->resolution_bits > ADC_MAX_BITS) ? ADC_MAX_BITS : cfg->resolution_bits;
    if (bits < 2u) {
        return HAL_ERR_INVALID_ARG;
    }
    EX_GPIO(0)->ANALOG |= 1u << cfg->pin;
    // The structure reports what the port really obtained, which may differ from the request.
    adc->pin = cfg->pin;
    adc->resolution_bits = bits;
    adc->full_scale_mv = full_scale;
    adc->max_raw = (1u << bits) - 1u;
    adc->priv = (void *)(uintptr_t)((cfg->reference == HAL_ADC_REF_INTERNAL) ? 1u : 0u);
    return HAL_OK;
}

hal_status_t hal_adc_read_raw(const hal_adc_t *adc, uint32_t *raw) {
    uint32_t v;
    hal_status_t s;
    if (adc == NULL || raw == NULL || adc->max_raw == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    s = convert(adc->pin, adc->priv != NULL, &v);
    if (s == HAL_OK) {
        *raw = v >> (ADC_MAX_BITS - adc->resolution_bits);
    }
    return s;
}

hal_status_t hal_adc_deinit(hal_adc_t *adc) {
    if (adc == NULL || adc->max_raw == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    EX_GPIO(0)->ANALOG &= ~(1u << adc->pin);
    adc->max_raw = 0;
    return HAL_OK;
}

hal_status_t hal_adc_read_burst(const hal_adc_t *adc, uint16_t *buf, size_t count, uint32_t sample_rate_hz) {
    uint32_t period_us;
    uint64_t next;
    if (adc == NULL || buf == NULL || count == 0u || sample_rate_hz == 0u || adc->max_raw == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    period_us = 1000000u / sample_rate_hz;
    next = ex_time_us();
    for (size_t i = 0; i < count; i++) {
        uint32_t raw;
        hal_status_t s;
        while (ex_time_us() < next) {
        }
        s = hal_adc_read_raw(adc, &raw);
        if (s != HAL_OK) {
            return s;
        }
        buf[i] = (uint16_t)raw;
        next += period_us;
    }
    return HAL_OK;
}

hal_status_t hal_adc_read_mv_cal(const hal_adc_t *adc, uint32_t *mv) {
    (void)adc;
    (void)mv;
    return HAL_ERR_NOT_SUPPORTED; // HAL_HAS_ADC_CAL is 0: the chip has no factory calibration data.
}

hal_status_t hal_adc_read_temp_cdeg(int32_t *cdeg) {
    uint32_t raw;
    hal_status_t s;
    if (cdeg == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    s = convert(EX_ADC_CHAN_TEMP, false, &raw);
    if (s == HAL_OK) {
        *cdeg = 2500 + (((int32_t)raw - ADC_TEMP_25C_COUNTS) * ADC_TEMP_CDEG_PER_COUNT_X100) / 100;
    }
    return s;
}

hal_status_t hal_adc_read_vref_mv(uint32_t *mv) {
    if (mv == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    *mv = ADC_BANDGAP_MV;
    return HAL_OK;
}

hal_status_t hal_adc_read_vdd_mv(uint32_t *mv) {
    uint32_t raw;
    hal_status_t s;
    if (mv == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    // The bandgap is known to be 1.2 V, so the supply follows from what the converter reads for it.
    s = convert(EX_ADC_CHAN_VREF, false, &raw);
    if (s == HAL_OK) {
        *mv = (raw == 0u) ? 0u : (ADC_BANDGAP_MV * 4095u) / raw;
    }
    return s;
}

hal_status_t hal_adc_read_vbat_mv(uint32_t *mv) {
    uint32_t raw;
    uint32_t vdd;
    hal_status_t s;
    if (mv == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    s = hal_adc_read_vdd_mv(&vdd);
    if (s != HAL_OK) {
        return s;
    }
    s = convert(EX_ADC_CHAN_VBAT, false, &raw);
    if (s == HAL_OK) {
        *mv = (2u * raw * vdd) / 4095u; // The channel sees VBAT / 2.
    }
    return s;
}

#endif // HAL_ENABLE_ADC
