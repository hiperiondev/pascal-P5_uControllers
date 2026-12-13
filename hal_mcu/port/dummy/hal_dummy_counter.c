#include "dummy_common.h"
#include "hal_dummy.h"

#if HAL_ENABLE_COUNTER

// Simulated pulse counters. Each counter is fed by a simulated pulse source of constant speed
// (1000 pulses per second by default, see hal_dummy_counter_set_rate). The count is computed from
// the elapsed time, so no thread is needed. A pulse has 50 % duty cycle; the glitch filter of the
// counter rejects every pulse whose high time is shorter than the filter time.

#define COUNTER_SLOTS        4
#define COUNTER_DEFAULT_RATE 1000

typedef struct {
    bool used;
    hal_counter_config_t cfg;
    int32_t pulses_per_sec;
    uint64_t since_us;
    int64_t accumulated;
    int64_t zero;
} slot_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static slot_t g_slot[COUNTER_SLOTS];

static bool pin_ok(hal_pin_t pin) {
    return pin < (hal_pin_t)HAL_DUMMY_PIN_COUNT;
}

// Edges that the counter registers per pulse of the source.
static int32_t edges_per_pulse(hal_counter_mode_t mode) {
    switch (mode) {
        case HAL_COUNTER_BOTH:
            return 2;
        case HAL_COUNTER_QUADRATURE:
            return 4;
        default:
            return 1;
    }
}

// Edges per second after the glitch filter, with sign.
static int64_t edge_rate(const slot_t *s) {
    int64_t pps = s->pulses_per_sec;
    int64_t magnitude = (pps < 0) ? -pps : pps;
    if (magnitude != 0 && s->cfg.glitch_filter_ns != 0u && (int64_t)s->cfg.glitch_filter_ns >= 500000000 / magnitude) {
        return 0;
    }
    return pps * edges_per_pulse(s->cfg.mode);
}

// Total edges seen by the counter since it started, including the ones accumulated before the last rate change.
static int64_t raw_count(const slot_t *s) {
    uint64_t elapsed = dummy_mono_us() - s->since_us;
    int64_t rate = edge_rate(s);
    int64_t whole = (int64_t)(elapsed / 1000000u) * rate;
    int64_t frac = ((int64_t)(elapsed % 1000000u) * rate) / 1000000;
    return s->accumulated + whole + frac;
}

static slot_t *slot_of(const hal_counter_t *c) {
    slot_t *s = (slot_t *)c->priv;
    if (s != NULL && s >= &g_slot[0] && s < &g_slot[COUNTER_SLOTS] && s->used) {
        return s;
    }
    return NULL;
}

hal_status_t hal_counter_init(hal_counter_t *c, const hal_counter_config_t *cfg) {
    hal_status_t s = HAL_ERR_BUSY;
    if (c == NULL || cfg == NULL || !pin_ok(cfg->pin) || (unsigned)cfg->mode > (unsigned)HAL_COUNTER_QUADRATURE) {
        return HAL_ERR_INVALID_ARG;
    }
    if (cfg->mode == HAL_COUNTER_QUADRATURE && (!pin_ok(cfg->pin_b) || cfg->pin_b == cfg->pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    for (size_t i = 0; i < COUNTER_SLOTS; i++) {
        if (g_slot[i].used && (g_slot[i].cfg.pin == cfg->pin ||
                               (g_slot[i].cfg.mode == HAL_COUNTER_QUADRATURE && g_slot[i].cfg.pin_b == cfg->pin))) {
            pthread_mutex_unlock(&g_lock);
            return HAL_ERR_BUSY;
        }
    }
    for (size_t i = 0; i < COUNTER_SLOTS; i++) {
        if (!g_slot[i].used) {
            memset(&g_slot[i], 0, sizeof g_slot[i]);
            g_slot[i].used = true;
            g_slot[i].cfg = *cfg;
            g_slot[i].pulses_per_sec = COUNTER_DEFAULT_RATE;
            g_slot[i].since_us = dummy_mono_us();
            c->pin = cfg->pin;
            c->priv = &g_slot[i];
            s = HAL_OK;
            break;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_counter_read(const hal_counter_t *c, int32_t *count) {
    slot_t *s;
    hal_status_t st = HAL_OK;
    if (c == NULL || count == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    s = slot_of(c);
    if (s == NULL) {
        st = HAL_ERR_INVALID_ARG;
    } else {
        *count = (int32_t)(uint32_t)(uint64_t)(raw_count(s) - s->zero);
    }
    pthread_mutex_unlock(&g_lock);
    return st;
}

hal_status_t hal_counter_reset(hal_counter_t *c) {
    slot_t *s;
    hal_status_t st = HAL_OK;
    if (c == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    s = slot_of(c);
    if (s == NULL) {
        st = HAL_ERR_INVALID_ARG;
    } else {
        s->zero = raw_count(s);
    }
    pthread_mutex_unlock(&g_lock);
    return st;
}

hal_status_t hal_counter_deinit(hal_counter_t *c) {
    slot_t *s;
    hal_status_t st = HAL_OK;
    if (c == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    s = slot_of(c);
    if (s == NULL) {
        st = HAL_ERR_INVALID_ARG;
    } else {
        memset(s, 0, sizeof *s);
        c->priv = NULL;
    }
    pthread_mutex_unlock(&g_lock);
    return st;
}

// ---------------------------------------------------------------------------------------------
// Simulation controls (hal_dummy.h)
// ---------------------------------------------------------------------------------------------

static slot_t *slot_of_pin(hal_pin_t pin) {
    for (size_t i = 0; i < COUNTER_SLOTS; i++) {
        if (g_slot[i].used && g_slot[i].cfg.pin == pin) {
            return &g_slot[i];
        }
    }
    return NULL;
}

hal_status_t hal_dummy_counter_set_rate(hal_pin_t pin, int32_t pulses_per_sec) {
    slot_t *s;
    hal_status_t st = HAL_OK;
    pthread_mutex_lock(&g_lock);
    s = slot_of_pin(pin);
    if (s == NULL) {
        st = HAL_ERR_NOT_FOUND;
    } else {
        s->accumulated = raw_count(s);
        s->since_us = dummy_mono_us();
        s->pulses_per_sec =
            (s->cfg.mode == HAL_COUNTER_QUADRATURE || pulses_per_sec >= 0) ? pulses_per_sec : -pulses_per_sec;
    }
    pthread_mutex_unlock(&g_lock);
    return st;
}

hal_status_t hal_dummy_counter_add(hal_pin_t pin, int32_t edges) {
    slot_t *s;
    hal_status_t st = HAL_OK;
    pthread_mutex_lock(&g_lock);
    s = slot_of_pin(pin);
    if (s == NULL) {
        st = HAL_ERR_NOT_FOUND;
    } else {
        s->accumulated += edges;
    }
    pthread_mutex_unlock(&g_lock);
    return st;
}

#endif // HAL_ENABLE_COUNTER
