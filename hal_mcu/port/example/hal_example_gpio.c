#include "example_common.h"

#if HAL_ENABLE_GPIO

// GPIO of the EX32. Two ports of 32 pins; pin p is bit (p % 32) of port (p / 32). Every register has
// one bit per pin, so a pin is configured by setting or clearing its bit in several registers. These
// read-modify-write sequences run with interrupts masked because an interrupt handler (or another
// task) may modify the same register.
//
// Interrupts: each port has one interrupt line. The handler reads the pending bits, clears them and
// calls the callback attached to every pin that fired.

#define PORT_OF(pin) ((pin) >> 5)
#define BIT_OF(pin)  (1u << ((pin) & 31u))

typedef struct {
    hal_gpio_isr_cb_t cb;
    void *arg;
} gpio_irq_t;

static uint32_t g_configured[2]; // Pins that went through hal_gpio_config.
static gpio_irq_t g_irq[EX_PIN_COUNT];

// Sets or clears the bits of @p mask in a register.
static void reg_update(volatile uint32_t *reg, uint32_t mask, bool set) {
    uint32_t state = ex_irq_save();
    if (set) {
        *reg |= mask;
    } else {
        *reg &= ~mask;
    }
    ex_irq_restore(state);
}

bool hal_gpio_is_valid(hal_pin_t pin) {
    return pin < EX_PIN_COUNT;
}

hal_status_t hal_gpio_config(const hal_gpio_config_t *cfg) {
    ex_gpio_regs_t *p;
    uint32_t bit;
    if (cfg == NULL || !hal_gpio_is_valid(cfg->pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    p = EX_GPIO(PORT_OF(cfg->pin));
    bit = BIT_OF(cfg->pin);
    switch (cfg->mode) {
        case HAL_GPIO_INPUT:
        case HAL_GPIO_OUTPUT:
        case HAL_GPIO_OUTPUT_OD:
        case HAL_GPIO_ANALOG:
            break;
        default:
            return HAL_ERR_INVALID_ARG;
    }
    if (cfg->pull != HAL_GPIO_PULL_NONE && cfg->pull != HAL_GPIO_PULL_UP && cfg->pull != HAL_GPIO_PULL_DOWN) {
        return HAL_ERR_INVALID_ARG;
    }
    // The EX32 has no programmable slew rate or drive strength: speed and drive hints are accepted and ignored.
    // The output latch is loaded before the pin becomes an output, so it never glitches to the wrong level.
    reg_update(&p->OUT, bit, cfg->initial_level);
    reg_update(&p->PULLUP, bit, cfg->pull == HAL_GPIO_PULL_UP && cfg->mode != HAL_GPIO_ANALOG);
    reg_update(&p->PULLDOWN, bit, cfg->pull == HAL_GPIO_PULL_DOWN && cfg->mode != HAL_GPIO_ANALOG);
    reg_update(&p->OPENDRAIN, bit, cfg->mode == HAL_GPIO_OUTPUT_OD);
    reg_update(&p->ANALOG, bit, cfg->mode == HAL_GPIO_ANALOG);
    reg_update(&p->DIR, bit, cfg->mode == HAL_GPIO_OUTPUT || cfg->mode == HAL_GPIO_OUTPUT_OD);
    reg_update(&g_configured[PORT_OF(cfg->pin)], bit, true);
    return HAL_OK;
}

hal_status_t hal_gpio_deinit(hal_pin_t pin) {
    ex_gpio_regs_t *p;
    uint32_t bit;
    if (!hal_gpio_is_valid(pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    p = EX_GPIO(PORT_OF(pin));
    bit = BIT_OF(pin);
    // Back to the reset state: floating digital input without interrupt.
    reg_update(&p->IRQ_EN, bit, false);
    reg_update(&p->DIR, bit, false);
    reg_update(&p->PULLUP, bit, false);
    reg_update(&p->PULLDOWN, bit, false);
    reg_update(&p->OPENDRAIN, bit, false);
    reg_update(&p->ANALOG, bit, false);
    reg_update(&p->HOLD, bit, false);
    reg_update(&g_configured[PORT_OF(pin)], bit, false);
    g_irq[pin].cb = NULL;
    return HAL_OK;
}

hal_status_t hal_gpio_write(hal_pin_t pin, bool level) {
    if (!hal_gpio_is_valid(pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    if ((g_configured[PORT_OF(pin)] & BIT_OF(pin)) == 0u || (EX_GPIO(PORT_OF(pin))->DIR & BIT_OF(pin)) == 0u) {
        return HAL_ERR_INVALID_STATE;
    }
    reg_update(&EX_GPIO(PORT_OF(pin))->OUT, BIT_OF(pin), level);
    return HAL_OK;
}

hal_status_t hal_gpio_read(hal_pin_t pin, bool *level) {
    if (level == NULL || !hal_gpio_is_valid(pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    if ((g_configured[PORT_OF(pin)] & BIT_OF(pin)) == 0u) {
        return HAL_ERR_INVALID_STATE;
    }
    *level = (EX_GPIO(PORT_OF(pin))->IN & BIT_OF(pin)) != 0u;
    return HAL_OK;
}

hal_status_t hal_gpio_attach_irq(hal_pin_t pin, hal_gpio_irq_t edge, hal_gpio_isr_cb_t cb, void *arg) {
    ex_gpio_regs_t *p;
    uint32_t bit;
    if (!hal_gpio_is_valid(pin) || edge < HAL_GPIO_IRQ_NONE || edge > HAL_GPIO_IRQ_HIGH_LEVEL) {
        return HAL_ERR_INVALID_ARG;
    }
    if ((g_configured[PORT_OF(pin)] & BIT_OF(pin)) == 0u) {
        return HAL_ERR_INVALID_STATE;
    }
    if (edge != HAL_GPIO_IRQ_NONE && cb == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    p = EX_GPIO(PORT_OF(pin));
    bit = BIT_OF(pin);
    reg_update(&p->IRQ_EN, bit, false);
    g_irq[pin].cb = cb;
    g_irq[pin].arg = arg;
    reg_update(&p->IRQ_RISE, bit, edge == HAL_GPIO_IRQ_RISING || edge == HAL_GPIO_IRQ_ANY);
    reg_update(&p->IRQ_FALL, bit, edge == HAL_GPIO_IRQ_FALLING || edge == HAL_GPIO_IRQ_ANY);
    reg_update(&p->IRQ_HIGH, bit, edge == HAL_GPIO_IRQ_HIGH_LEVEL);
    reg_update(&p->IRQ_LOW, bit, edge == HAL_GPIO_IRQ_LOW_LEVEL);
    p->IRQ_STAT = bit;
    if (edge != HAL_GPIO_IRQ_NONE) {
        reg_update(&p->IRQ_EN, bit, true);
        ex_nvic_enable(EX_IRQ_GPIO0 + PORT_OF(pin));
    }
    return HAL_OK;
}

hal_status_t hal_gpio_detach_irq(hal_pin_t pin) {
    if (!hal_gpio_is_valid(pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    reg_update(&EX_GPIO(PORT_OF(pin))->IRQ_EN, BIT_OF(pin), false);
    g_irq[pin].cb = NULL;
    return HAL_OK;
}

hal_status_t hal_gpio_irq_set_enabled(hal_pin_t pin, bool enabled) {
    if (!hal_gpio_is_valid(pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (g_irq[pin].cb == NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    EX_GPIO(PORT_OF(pin))->IRQ_STAT = BIT_OF(pin);
    reg_update(&EX_GPIO(PORT_OF(pin))->IRQ_EN, BIT_OF(pin), enabled);
    return HAL_OK;
}

hal_status_t hal_gpio_hold(hal_pin_t pin, bool hold) {
    if (!hal_gpio_is_valid(pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    reg_update(&EX_GPIO(PORT_OF(pin))->HOLD, BIT_OF(pin), hold);
    return HAL_OK;
}

hal_status_t hal_gpio_write_port(uint8_t port, uint32_t mask, uint32_t value) {
    uint32_t state;
    ex_gpio_regs_t *p;
    if (port >= HAL_GPIO_PORT_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    p = EX_GPIO(port);
    state = ex_irq_save();
    p->OUT = (p->OUT & ~mask) | (value & mask);
    ex_irq_restore(state);
    return HAL_OK;
}

hal_status_t hal_gpio_read_port(uint8_t port, uint32_t *value) {
    if (port >= HAL_GPIO_PORT_COUNT || value == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    *value = EX_GPIO(port)->IN;
    return HAL_OK;
}

// Common interrupt handler of a port.
static void port_isr(uint8_t port) {
    ex_gpio_regs_t *p = EX_GPIO(port);
    uint32_t pending = p->IRQ_STAT & p->IRQ_EN;
    p->IRQ_STAT = pending;
    for (uint32_t pin = 0; pending != 0u; pin++, pending >>= 1) {
        if ((pending & 1u) != 0u) {
            gpio_irq_t *h = &g_irq[((uint32_t)port << 5) + pin];
            if (h->cb != NULL) {
                h->cb(h->arg);
            }
        }
    }
}

// Entry points named as the vector table of the chip names them.
void GPIO0_IRQHandler(void) {
    port_isr(0);
}

void GPIO1_IRQHandler(void) {
    port_isr(1);
}

#endif // HAL_ENABLE_GPIO
