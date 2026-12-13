#include "example_common.h"

#if HAL_ENABLE_ONEWIRE

// 1-Wire master of the EX32, bit-banged on a GPIO pin. The pin is used as an open-drain line: the port
// pulls it low by switching the pin to output with a 0 latched, and releases it by switching the pin back
// to input so that the external 4.7 kOhm pull-up raises the line. The 1 MHz time base gives the 1 us
// resolution that standard-speed timing needs.
//
// Every bit is timing critical, so interrupts stay masked while a bit is on the wire. The longest
// masked stretch is the reset pulse, 480 us, which is too long for some systems: a UART-based
// implementation avoids it and is a good alternative where interrupt latency matters.

// Standard-speed timing, in microseconds (Maxim application note 126).
#define OW_RESET_LOW_US    480u
#define OW_RESET_SAMPLE_US 70u
#define OW_RESET_END_US    410u
#define OW_WRITE1_LOW_US   6u
#define OW_WRITE1_HIGH_US  64u
#define OW_WRITE0_LOW_US   60u
#define OW_WRITE0_HIGH_US  10u
#define OW_READ_LOW_US     6u
#define OW_READ_SAMPLE_US  9u
#define OW_READ_END_US     55u

static ex_gpio_regs_t *port_of(hal_pin_t pin) {
    return EX_GPIO(pin >> 5);
}

static uint32_t bit_of(hal_pin_t pin) {
    return 1u << (pin & 31u);
}

static void line_low(hal_pin_t pin) {
    port_of(pin)->OUT &= ~bit_of(pin);
    port_of(pin)->DIR |= bit_of(pin);
}

static void line_release(hal_pin_t pin) {
    port_of(pin)->DIR &= ~bit_of(pin);
}

static bool line_level(hal_pin_t pin) {
    return (port_of(pin)->IN & bit_of(pin)) != 0u;
}

hal_status_t hal_onewire_init(hal_onewire_t *ow, hal_pin_t pin) {
    if (ow == NULL || pin >= EX_PIN_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    line_release(pin);
    port_of(pin)->PULLUP &= ~bit_of(pin); // The external resistor is the pull-up.
    ow->pin = pin;
    ow->priv = ow; // Marks the bus as initialised.
    return HAL_OK;
}

hal_status_t hal_onewire_deinit(hal_onewire_t *ow) {
    if (ow == NULL || ow->priv == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    line_release(ow->pin);
    ow->priv = NULL;
    return HAL_OK;
}

hal_status_t hal_onewire_reset(hal_onewire_t *ow, bool *presence) {
    uint32_t state;
    bool present;
    if (ow == NULL || ow->priv == NULL || presence == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    state = ex_irq_save();
    line_low(ow->pin);
    ex_delay_us(OW_RESET_LOW_US);
    line_release(ow->pin);
    ex_delay_us(OW_RESET_SAMPLE_US);
    present = !line_level(ow->pin); // A device holds the line low in its presence pulse.
    ex_delay_us(OW_RESET_END_US);
    ex_irq_restore(state);
    *presence = present;
    return HAL_OK;
}

hal_status_t hal_onewire_write_bit(hal_onewire_t *ow, bool bit) {
    uint32_t state;
    if (ow == NULL || ow->priv == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    state = ex_irq_save();
    line_low(ow->pin);
    ex_delay_us(bit ? OW_WRITE1_LOW_US : OW_WRITE0_LOW_US);
    line_release(ow->pin);
    ex_delay_us(bit ? OW_WRITE1_HIGH_US : OW_WRITE0_HIGH_US);
    ex_irq_restore(state);
    return HAL_OK;
}

hal_status_t hal_onewire_read_bit(hal_onewire_t *ow, bool *bit) {
    uint32_t state;
    bool level;
    if (ow == NULL || ow->priv == NULL || bit == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    state = ex_irq_save();
    line_low(ow->pin);
    ex_delay_us(OW_READ_LOW_US);
    line_release(ow->pin);
    ex_delay_us(OW_READ_SAMPLE_US);
    level = line_level(ow->pin); // The device keeps the line low for a 0 and lets it rise for a 1.
    ex_delay_us(OW_READ_END_US);
    ex_irq_restore(state);
    *bit = level;
    return HAL_OK;
}

#endif // HAL_ENABLE_ONEWIRE
