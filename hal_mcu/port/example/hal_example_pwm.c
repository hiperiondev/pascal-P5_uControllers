#include "example_common.h"

#if HAL_ENABLE_PWM

// PWM of the EX32: four channels (pins 16 to 19 of port 0), each with its own period and duty registers,
// counting a 48 MHz clock. The output pin is taken over by the PWM block when the channel is enabled.
//
// The resolution is limited by the frequency: a period of N counter ticks gives at most log2(N) bits. If
// the request asks for more, the port lowers it and reports the real value in hal_pwm_t::resolution_bits.
// Complementary outputs with dead time do not exist on this chip.

#define PWM_FIRST_PIN  16u
#define PWM_MAX_PERIOD 0xFFFFFFu

static bool g_used[EX_PWM_CHANNELS];

static uint32_t period_ticks(uint32_t freq_hz) {
    return EX_SYSCLK_HZ / freq_hz;
}

static uint8_t bits_for(uint32_t ticks, uint8_t wanted) {
    uint8_t possible = 0;
    while (possible < 31u && (1u << (possible + 1u)) <= ticks) {
        possible++;
    }
    return (wanted == 0u || wanted > possible) ? possible : wanted;
}

static hal_status_t check_freq(uint32_t freq_hz) {
    uint32_t ticks;
    if (freq_hz == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    ticks = period_ticks(freq_hz);
    return (ticks < 4u || ticks > PWM_MAX_PERIOD) ? HAL_ERR_INVALID_ARG : HAL_OK;
}

// Programs the period and keeps the duty ratio of the channel.
static void program(hal_pwm_t *p, uint32_t duty) {
    ex_pwm_chan_regs_t *ch = &EX_PWM->CH[p->channel];
    uint32_t ticks = period_ticks(p->freq_hz);
    ch->PERIOD = ticks - 1u;
    ch->DUTY = (uint32_t)(((uint64_t)duty * ticks) / ((uint64_t)p->max_duty + 1u));
}

hal_status_t hal_pwm_init(hal_pwm_t *p, hal_pin_t pin, uint32_t freq_hz, uint8_t resolution_bits) {
    uint8_t ch;
    hal_status_t s = check_freq(freq_hz);
    if (p == NULL || s != HAL_OK || pin < PWM_FIRST_PIN || pin >= PWM_FIRST_PIN + EX_PWM_CHANNELS) {
        return HAL_ERR_INVALID_ARG;
    }
    ch = (uint8_t)(pin - PWM_FIRST_PIN);
    if (g_used[ch]) {
        return HAL_ERR_BUSY;
    }
    g_used[ch] = true;
    memset(p, 0, sizeof *p);
    p->pin = pin;
    p->pin_low = HAL_PIN_NONE;
    p->channel = ch;
    p->freq_hz = freq_hz;
    p->resolution_bits = bits_for(period_ticks(freq_hz), resolution_bits);
    p->max_duty = (1u << p->resolution_bits) - 1u;
    program(p, 0);
    EX_PWM->CH[ch].CTRL = 0;
    return HAL_OK;
}

hal_status_t hal_pwm_complementary_init(hal_pwm_t *p, hal_pin_t pin_high, hal_pin_t pin_low, uint32_t freq_hz,
                                        uint8_t resolution_bits, uint32_t dead_time_ns) {
    (void)p;
    (void)pin_high;
    (void)pin_low;
    (void)freq_hz;
    (void)resolution_bits;
    (void)dead_time_ns;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_pwm_set_duty(hal_pwm_t *p, uint32_t duty) {
    if (p == NULL || p->max_duty == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    program(p, (duty > p->max_duty) ? p->max_duty : duty);
    return HAL_OK;
}

hal_status_t hal_pwm_set_freq(hal_pwm_t *p, uint32_t freq_hz) {
    ex_pwm_chan_regs_t *ch;
    uint32_t duty_ratio_num;
    hal_status_t s = check_freq(freq_hz);
    if (p == NULL || p->max_duty == 0u || s != HAL_OK) {
        return HAL_ERR_INVALID_ARG;
    }
    ch = &EX_PWM->CH[p->channel];
    // The duty ratio is preserved in units of the current resolution.
    duty_ratio_num = (uint32_t)(((uint64_t)ch->DUTY * (p->max_duty + 1u)) / (ch->PERIOD + 1u));
    p->freq_hz = freq_hz;
    p->resolution_bits = bits_for(period_ticks(freq_hz), p->resolution_bits);
    p->max_duty = (1u << p->resolution_bits) - 1u;
    program(p, (duty_ratio_num > p->max_duty) ? p->max_duty : duty_ratio_num);
    return HAL_OK;
}

hal_status_t hal_pwm_set_invert(hal_pwm_t *p, bool invert) {
    if (p == NULL || p->max_duty == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (invert) {
        EX_PWM->CH[p->channel].CTRL |= EX_PWM_CTRL_INV;
    } else {
        EX_PWM->CH[p->channel].CTRL &= ~EX_PWM_CTRL_INV;
    }
    return HAL_OK;
}

hal_status_t hal_pwm_start(hal_pwm_t *p) {
    if (p == NULL || p->max_duty == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    EX_PWM->CH[p->channel].CTRL |= EX_PWM_CTRL_EN;
    return HAL_OK;
}

hal_status_t hal_pwm_stop(hal_pwm_t *p) {
    if (p == NULL || p->max_duty == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    EX_PWM->CH[p->channel].CTRL &= ~EX_PWM_CTRL_EN;
    return HAL_OK;
}

hal_status_t hal_pwm_deinit(hal_pwm_t *p) {
    if (p == NULL || p->max_duty == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    EX_PWM->CH[p->channel].CTRL = 0;
    g_used[p->channel] = false;
    p->max_duty = 0;
    return HAL_OK;
}

#endif // HAL_ENABLE_PWM
