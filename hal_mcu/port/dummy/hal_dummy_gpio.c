#include "dummy_common.h"
#include "hal_dummy.h"

#if HAL_ENABLE_GPIO

// Simulated GPIO: a table of pins. Each pin has a configuration, an output latch and an
// "external drive" that models whatever is wired to it (a button, a sensor output, ...).

typedef struct {
    hal_gpio_mode_t mode;
    hal_gpio_pull_t pull;
    bool out_level;
    hal_dummy_pin_drive_t ext;
    hal_gpio_irq_t irq;
    hal_gpio_isr_cb_t cb;
    void *cb_arg;
    bool irq_enabled;
    bool held;
    bool held_level;
} pin_state_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pin_state_t g_pins[HAL_DUMMY_PIN_COUNT];

static bool pin_ok(hal_pin_t pin) {
    return pin < (hal_pin_t)HAL_DUMMY_PIN_COUNT;
}

// Level of the latch as seen on the pad (the held value while the pin is held).
static bool latch_level(const pin_state_t *p) {
    return p->held ? p->held_level : p->out_level;
}

// Voltage level on the pad, derived from the configuration and the external drive.
static bool pad_level(const pin_state_t *p) {
    bool released_level;
    switch (p->mode) {
        case HAL_GPIO_OUTPUT:
            return latch_level(p);
        case HAL_GPIO_OUTPUT_OD:
            if (!latch_level(p)) {
                return false;
            }
            break;
        default:
            break;
    }
    if (p->ext == HAL_DUMMY_PIN_HIGH) {
        released_level = true;
    } else if (p->ext == HAL_DUMMY_PIN_LOW) {
        released_level = false;
    } else {
        released_level = (p->pull == HAL_GPIO_PULL_UP);
    }
    return released_level;
}

// Tells whether a level change fires the interrupt configured on a pin.
static bool irq_matches(const pin_state_t *p, bool old_level, bool new_level) {
    switch (p->irq) {
        case HAL_GPIO_IRQ_RISING:
            return !old_level && new_level;
        case HAL_GPIO_IRQ_FALLING:
            return old_level && !new_level;
        case HAL_GPIO_IRQ_ANY:
            return old_level != new_level;
        case HAL_GPIO_IRQ_LOW_LEVEL:
            return !new_level && old_level;
        case HAL_GPIO_IRQ_HIGH_LEVEL:
            return new_level && !old_level;
        default:
            return false;
    }
}

bool hal_gpio_is_valid(hal_pin_t pin) {
    return pin_ok(pin);
}

hal_status_t hal_gpio_config(const hal_gpio_config_t *cfg) {
    pin_state_t *p;
    if (cfg == NULL || !pin_ok(cfg->pin) || (unsigned)cfg->mode > (unsigned)HAL_GPIO_ANALOG ||
        (unsigned)cfg->pull > (unsigned)HAL_GPIO_PULL_DOWN) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    p = &g_pins[cfg->pin];
    p->mode = cfg->mode;
    p->pull = cfg->pull;
    p->out_level = cfg->initial_level;
    if (cfg->mode != HAL_GPIO_INPUT) {
        p->irq = HAL_GPIO_IRQ_NONE;
        p->cb = NULL;
        p->irq_enabled = false;
    }
    pthread_mutex_unlock(&g_lock);
    DUMMY_TRACE("gpio", "pin %u configured: mode %d pull %d level %d", (unsigned)cfg->pin, (int)cfg->mode,
                (int)cfg->pull, (int)cfg->initial_level);
    return HAL_OK;
}

hal_status_t hal_gpio_deinit(hal_pin_t pin) {
    if (!pin_ok(pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    {
        pin_state_t keep_ext = g_pins[pin];
        memset(&g_pins[pin], 0, sizeof g_pins[pin]);
        g_pins[pin].ext = keep_ext.ext;
    }
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_gpio_write(hal_pin_t pin, bool level) {
    pin_state_t *p;
    hal_status_t s = HAL_OK;
    if (!pin_ok(pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    p = &g_pins[pin];
    if (p->mode != HAL_GPIO_OUTPUT && p->mode != HAL_GPIO_OUTPUT_OD) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        p->out_level = level;
    }
    pthread_mutex_unlock(&g_lock);
    if (s == HAL_OK) {
        DUMMY_TRACE("gpio", "pin %u <- %d", (unsigned)pin, (int)level);
    }
    return s;
}

hal_status_t hal_gpio_read(hal_pin_t pin, bool *level) {
    hal_status_t s = HAL_OK;
    if (level == NULL || !pin_ok(pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (g_pins[pin].mode == HAL_GPIO_ANALOG) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        *level = pad_level(&g_pins[pin]);
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_gpio_attach_irq(hal_pin_t pin, hal_gpio_irq_t edge, hal_gpio_isr_cb_t cb, void *arg) {
    pin_state_t *p;
    hal_status_t s = HAL_OK;
    if (!pin_ok(pin) || cb == NULL || edge == HAL_GPIO_IRQ_NONE || (unsigned)edge > (unsigned)HAL_GPIO_IRQ_HIGH_LEVEL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    p = &g_pins[pin];
    if (p->mode != HAL_GPIO_INPUT) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        p->irq = edge;
        p->cb = cb;
        p->cb_arg = arg;
        p->irq_enabled = true;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_gpio_detach_irq(hal_pin_t pin) {
    if (!pin_ok(pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    g_pins[pin].irq = HAL_GPIO_IRQ_NONE;
    g_pins[pin].cb = NULL;
    g_pins[pin].irq_enabled = false;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_gpio_irq_set_enabled(hal_pin_t pin, bool enabled) {
    pin_state_t *p;
    hal_gpio_isr_cb_t cb = NULL;
    void *arg = NULL;
    hal_status_t s = HAL_OK;
    if (!pin_ok(pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    p = &g_pins[pin];
    if (p->irq == HAL_GPIO_IRQ_NONE || p->cb == NULL) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        bool was_enabled = p->irq_enabled;
        p->irq_enabled = enabled;
        // A level interrupt that is still asserted fires as soon as it is enabled again.
        if (enabled && !was_enabled) {
            bool level = pad_level(p);
            if ((p->irq == HAL_GPIO_IRQ_LOW_LEVEL && !level) || (p->irq == HAL_GPIO_IRQ_HIGH_LEVEL && level)) {
                cb = p->cb;
                arg = p->cb_arg;
            }
        }
    }
    pthread_mutex_unlock(&g_lock);
    dummy_isr_call(cb, arg);
    return s;
}

hal_status_t hal_gpio_hold(hal_pin_t pin, bool hold) {
    pin_state_t *p;
    hal_status_t s = HAL_OK;
    if (!pin_ok(pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    p = &g_pins[pin];
    if (hold) {
        if (p->mode != HAL_GPIO_OUTPUT && p->mode != HAL_GPIO_OUTPUT_OD) {
            s = HAL_ERR_INVALID_STATE;
        } else if (!p->held) {
            p->held = true;
            p->held_level = p->out_level;
        }
    } else {
        p->held = false;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_gpio_write_port(uint8_t port, uint32_t mask, uint32_t value) {
    hal_status_t s = HAL_OK;
    if (port >= HAL_GPIO_PORT_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    for (uint32_t n = 0; n < 32u && s == HAL_OK; n++) {
        if ((mask & HAL_BIT(n)) != 0u) {
            uint32_t pin = (uint32_t)port * 32u + n;
            if (pin >= (uint32_t)HAL_DUMMY_PIN_COUNT) {
                s = HAL_ERR_INVALID_ARG;
            } else if (g_pins[pin].mode != HAL_GPIO_OUTPUT && g_pins[pin].mode != HAL_GPIO_OUTPUT_OD) {
                s = HAL_ERR_INVALID_STATE;
            }
        }
    }
    if (s == HAL_OK) {
        for (uint32_t n = 0; n < 32u; n++) {
            if ((mask & HAL_BIT(n)) != 0u) {
                g_pins[(uint32_t)port * 32u + n].out_level = (value & HAL_BIT(n)) != 0u;
            }
        }
    }
    pthread_mutex_unlock(&g_lock);
    if (s == HAL_OK) {
        DUMMY_TRACE("gpio", "port %u mask 0x%08x <- 0x%08x", (unsigned)port, (unsigned)mask, (unsigned)(value & mask));
    }
    return s;
}

hal_status_t hal_gpio_read_port(uint8_t port, uint32_t *value) {
    uint32_t v = 0;
    if (value == NULL || port >= HAL_GPIO_PORT_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    for (uint32_t n = 0; n < 32u; n++) {
        uint32_t pin = (uint32_t)port * 32u + n;
        if (pin < (uint32_t)HAL_DUMMY_PIN_COUNT && g_pins[pin].mode != HAL_GPIO_ANALOG && pad_level(&g_pins[pin])) {
            v |= HAL_BIT(n);
        }
    }
    pthread_mutex_unlock(&g_lock);
    *value = v;
    return HAL_OK;
}

// ---------------------------------------------------------------------------------------------
// Simulation controls (hal_dummy.h)
// ---------------------------------------------------------------------------------------------

hal_status_t hal_dummy_gpio_set_external(hal_pin_t pin, hal_dummy_pin_drive_t drive) {
    pin_state_t *p;
    bool old_level;
    bool new_level;
    hal_gpio_isr_cb_t cb = NULL;
    void *arg = NULL;
    if (!pin_ok(pin) || (unsigned)drive > (unsigned)HAL_DUMMY_PIN_HIGH) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    p = &g_pins[pin];
    old_level = pad_level(p);
    p->ext = drive;
    new_level = pad_level(p);
    if (p->mode == HAL_GPIO_INPUT && p->irq_enabled && p->cb != NULL && irq_matches(p, old_level, new_level)) {
        cb = p->cb;
        arg = p->cb_arg;
    }
    pthread_mutex_unlock(&g_lock);
    DUMMY_TRACE("gpio", "pin %u driven externally: %s", (unsigned)pin,
                (drive == HAL_DUMMY_PIN_HIGH)  ? "high"
                : (drive == HAL_DUMMY_PIN_LOW) ? "low"
                                               : "floating");
    if (old_level != new_level) {
        dummy_wake_pin_event((uint32_t)pin, old_level, new_level);
    }
    dummy_isr_call(cb, arg);
    return HAL_OK;
}

hal_status_t hal_dummy_gpio_get_output(hal_pin_t pin, bool *level) {
    hal_status_t s = HAL_OK;
    if (level == NULL || !pin_ok(pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (g_pins[pin].mode != HAL_GPIO_OUTPUT && g_pins[pin].mode != HAL_GPIO_OUTPUT_OD) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        *level = pad_level(&g_pins[pin]);
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

#endif // HAL_ENABLE_GPIO
