#include "dummy_common.h"
#include "hal_dummy.h"

#if HAL_ENABLE_PWM

// Simulated PWM. The hardware model has PWM_TIMERS timers with two channels each. The channels of
// one timer share frequency and resolution, as in real microcontrollers: a channel that asks for a
// different frequency than its sibling gets HAL_ERR_BUSY. A complementary pair takes a whole timer
// (both channels). Timers count at PWM_CLOCK_HZ; the resolution is reduced when the requested
// frequency does not leave room for the requested number of bits. Dead time has a granularity of one
// timer clock tick and a maximum of PWM_DEAD_TIME_MAX_TICKS ticks.

#define PWM_TIMERS              4
#define PWM_CH_PER_TIMER        2
#define PWM_CHANNELS            (PWM_TIMERS * PWM_CH_PER_TIMER)
#define PWM_CLOCK_HZ            48000000u
#define PWM_MAX_BITS            16u
#define PWM_DEAD_TIME_MAX_TICKS 1023u

typedef struct {
    bool used;
    bool reserved;
    bool complementary;
    hal_pin_t pin;
    hal_pin_t pin_low;
    uint32_t duty;
    bool inverted;
    bool running;
    uint32_t dead_time_ns;
} channel_t;

typedef struct {
    uint32_t freq_hz;
    uint8_t bits;
    uint8_t bits_wanted;
    channel_t ch[PWM_CH_PER_TIMER];
} pwm_timer_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pwm_timer_t g_timer[PWM_TIMERS];

static bool pin_ok(hal_pin_t pin) {
    return pin < (hal_pin_t)HAL_DUMMY_PIN_COUNT;
}

static size_t used_count(const pwm_timer_t *t) {
    size_t n = 0;
    for (size_t k = 0; k < PWM_CH_PER_TIMER; k++) {
        if (t->ch[k].used) {
            n++;
        }
    }
    return n;
}

// Highest resolution (at most @p wanted bits) that a timer can deliver at @p freq_hz; 0 if the
// frequency is unreachable.
static uint8_t usable_bits(uint32_t freq_hz, uint8_t wanted) {
    uint8_t bits = wanted;
    while (bits > 0u && (uint64_t)freq_hz * ((uint64_t)1u << bits) > PWM_CLOCK_HZ) {
        bits--;
    }
    return bits;
}

static uint32_t max_duty_of(uint8_t bits) {
    return (1u << bits) - 1u;
}

static bool pin_in_use(hal_pin_t pin) {
    for (size_t i = 0; i < PWM_TIMERS; i++) {
        for (size_t k = 0; k < PWM_CH_PER_TIMER; k++) {
            const channel_t *c = &g_timer[i].ch[k];
            if (c->used && !c->reserved && (c->pin == pin || (c->complementary && c->pin_low == pin))) {
                return true;
            }
        }
    }
    return false;
}

static void fill_handle(hal_pwm_t *p, const pwm_timer_t *t, size_t timer_index, size_t k) {
    const channel_t *c = &t->ch[k];
    p->pin = c->pin;
    p->pin_low = c->complementary ? c->pin_low : HAL_PIN_NONE;
    p->channel = (uint8_t)(timer_index * PWM_CH_PER_TIMER + k);
    p->freq_hz = t->freq_hz;
    p->resolution_bits = t->bits;
    p->max_duty = max_duty_of(t->bits);
    p->dead_time_ns = c->dead_time_ns;
    p->priv = (void *)c;
}

hal_status_t hal_pwm_init(hal_pwm_t *p, hal_pin_t pin, uint32_t freq_hz, uint8_t resolution_bits) {
    uint8_t bits;
    hal_status_t s = HAL_ERR_BUSY;
    if (p == NULL || !pin_ok(pin) || freq_hz == 0u || resolution_bits == 0u || resolution_bits > PWM_MAX_BITS) {
        return HAL_ERR_INVALID_ARG;
    }
    bits = usable_bits(freq_hz, resolution_bits);
    if (bits == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (pin_in_use(pin)) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_BUSY;
    }
    for (size_t i = 0; i < PWM_TIMERS && s != HAL_OK; i++) {
        pwm_timer_t *t = &g_timer[i];
        size_t used = used_count(t);
        bool shareable = used == 1u && !t->ch[0].complementary && !t->ch[1].complementary && t->freq_hz == freq_hz &&
                         t->bits == bits;
        if (used == 0u || shareable) {
            for (size_t k = 0; k < PWM_CH_PER_TIMER; k++) {
                if (!t->ch[k].used) {
                    memset(&t->ch[k], 0, sizeof t->ch[k]);
                    t->ch[k].used = true;
                    t->ch[k].pin = pin;
                    t->ch[k].pin_low = HAL_PIN_NONE;
                    t->ch[k].running = true;
                    if (used == 0u) {
                        t->freq_hz = freq_hz;
                        t->bits = bits;
                        t->bits_wanted = resolution_bits;
                    }
                    fill_handle(p, t, i, k);
                    s = HAL_OK;
                    break;
                }
            }
        }
    }
    pthread_mutex_unlock(&g_lock);
    if (s == HAL_OK) {
        DUMMY_TRACE("pwm", "pin %u: %u Hz, %u bits", (unsigned)pin, (unsigned)freq_hz, (unsigned)bits);
    }
    return s;
}

hal_status_t hal_pwm_complementary_init(hal_pwm_t *p, hal_pin_t pin_high, hal_pin_t pin_low, uint32_t freq_hz,
                                        uint8_t resolution_bits, uint32_t dead_time_ns) {
    uint8_t bits;
    uint64_t ticks;
    hal_status_t s = HAL_ERR_BUSY;
    if (p == NULL || !pin_ok(pin_high) || !pin_ok(pin_low) || pin_high == pin_low || freq_hz == 0u ||
        resolution_bits == 0u || resolution_bits > PWM_MAX_BITS) {
        return HAL_ERR_INVALID_ARG;
    }
    bits = usable_bits(freq_hz, resolution_bits);
    // Dead time rounds up to whole timer clock ticks.
    ticks = ((uint64_t)dead_time_ns * PWM_CLOCK_HZ + 999999999u) / 1000000000u;
    if (bits == 0u || ticks > PWM_DEAD_TIME_MAX_TICKS) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (pin_in_use(pin_high) || pin_in_use(pin_low)) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_BUSY;
    }
    for (size_t i = 0; i < PWM_TIMERS && s != HAL_OK; i++) {
        pwm_timer_t *t = &g_timer[i];
        if (used_count(t) == 0u) {
            channel_t *c = &t->ch[0];
            memset(t->ch, 0, sizeof t->ch);
            c->used = true;
            c->complementary = true;
            c->pin = pin_high;
            c->pin_low = pin_low;
            c->running = true;
            c->dead_time_ns = (uint32_t)((ticks * 1000000000u + PWM_CLOCK_HZ - 1u) / PWM_CLOCK_HZ);
            // The second channel of the timer generates the complementary output.
            t->ch[1].used = true;
            t->ch[1].reserved = true;
            t->ch[1].complementary = true;
            t->freq_hz = freq_hz;
            t->bits = bits;
            t->bits_wanted = resolution_bits;
            fill_handle(p, t, i, 0);
            s = HAL_OK;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

// Finds the channel behind a handle and its timer; returns NULL if the handle is not valid.
static channel_t *lookup(const hal_pwm_t *p, pwm_timer_t **timer_out) {
    size_t ti;
    if (p == NULL || p->priv == NULL || p->channel >= PWM_CHANNELS) {
        return NULL;
    }
    ti = p->channel / PWM_CH_PER_TIMER;
    if (p->priv != (void *)&g_timer[ti].ch[p->channel % PWM_CH_PER_TIMER] || !((const channel_t *)p->priv)->used) {
        return NULL;
    }
    *timer_out = &g_timer[ti];
    return (channel_t *)p->priv;
}

hal_status_t hal_pwm_set_duty(hal_pwm_t *p, uint32_t duty) {
    pwm_timer_t *t;
    channel_t *c;
    hal_status_t s = HAL_OK;
    pthread_mutex_lock(&g_lock);
    c = lookup(p, &t);
    if (c == NULL) {
        s = HAL_ERR_INVALID_ARG;
    } else {
        uint32_t max = max_duty_of(t->bits);
        c->duty = (duty > max) ? max : duty;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_pwm_set_freq(hal_pwm_t *p, uint32_t freq_hz) {
    pwm_timer_t *t;
    channel_t *c;
    hal_status_t s = HAL_OK;
    uint8_t bits;
    if (p == NULL || freq_hz == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    c = lookup(p, &t);
    if (c == NULL) {
        s = HAL_ERR_INVALID_ARG;
    } else {
        bits = usable_bits(freq_hz, t->bits_wanted);
        if (bits == 0u) {
            s = HAL_ERR_INVALID_ARG;
        } else if (used_count(t) > 1u && !t->ch[0].complementary && t->freq_hz != freq_hz) {
            // The sibling channel needs the current frequency.
            s = HAL_ERR_BUSY;
        } else {
            t->freq_hz = freq_hz;
            t->bits = bits;
            for (size_t k = 0; k < PWM_CH_PER_TIMER; k++) {
                t->ch[k].duty = 0;
            }
            p->freq_hz = freq_hz;
            p->resolution_bits = bits;
            p->max_duty = max_duty_of(bits);
        }
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_pwm_set_invert(hal_pwm_t *p, bool invert) {
    pwm_timer_t *t;
    channel_t *c;
    hal_status_t s = HAL_OK;
    pthread_mutex_lock(&g_lock);
    c = lookup(p, &t);
    if (c == NULL) {
        s = HAL_ERR_INVALID_ARG;
    } else {
        c->inverted = invert;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

static hal_status_t set_running(hal_pwm_t *p, bool running) {
    pwm_timer_t *t;
    channel_t *c;
    hal_status_t s = HAL_OK;
    pthread_mutex_lock(&g_lock);
    c = lookup(p, &t);
    if (c == NULL) {
        s = HAL_ERR_INVALID_ARG;
    } else {
        c->running = running;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_pwm_start(hal_pwm_t *p) {
    return set_running(p, true);
}

hal_status_t hal_pwm_stop(hal_pwm_t *p) {
    return set_running(p, false);
}

hal_status_t hal_pwm_deinit(hal_pwm_t *p) {
    pwm_timer_t *t;
    channel_t *c;
    hal_status_t s = HAL_OK;
    pthread_mutex_lock(&g_lock);
    c = lookup(p, &t);
    if (c == NULL) {
        s = HAL_ERR_INVALID_ARG;
    } else if (c->complementary) {
        memset(t->ch, 0, sizeof t->ch);
    } else {
        memset(c, 0, sizeof *c);
    }
    pthread_mutex_unlock(&g_lock);
    if (s == HAL_OK) {
        p->priv = NULL;
    }
    return s;
}

// ---------------------------------------------------------------------------------------------
// Simulation controls (hal_dummy.h)
// ---------------------------------------------------------------------------------------------

hal_status_t hal_dummy_pwm_get(hal_pin_t pin, hal_dummy_pwm_state_t *state) {
    hal_status_t s = HAL_ERR_NOT_FOUND;
    if (state == NULL || !pin_ok(pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    for (size_t i = 0; i < PWM_TIMERS && s != HAL_OK; i++) {
        for (size_t k = 0; k < PWM_CH_PER_TIMER; k++) {
            const channel_t *c = &g_timer[i].ch[k];
            if (c->used && !c->reserved && c->pin == pin) {
                state->pin = c->pin;
                state->pin_low = c->complementary ? c->pin_low : HAL_PIN_NONE;
                state->freq_hz = g_timer[i].freq_hz;
                state->duty = c->duty;
                state->max_duty = max_duty_of(g_timer[i].bits);
                state->dead_time_ns = c->dead_time_ns;
                state->inverted = c->inverted;
                state->running = c->running;
                s = HAL_OK;
                break;
            }
        }
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

#endif // HAL_ENABLE_PWM
