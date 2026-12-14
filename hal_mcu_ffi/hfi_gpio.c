// hfi_gpio.c
// Pascal module `hal_gpio`: the GPIO group of the HAL. Pin interrupts become one counter for each pin.
#include "hfi.h"

#if HFI_WITH_GPIO

#define GPIO_IRQ_MAX 16

typedef struct {
    bool used;
    hal_pin_t pin;
    hfi_counter_t events;
} gpio_irq_t;

static gpio_irq_t g_irq[GPIO_IRQ_MAX];

static gpio_irq_t *irq_find(hal_pin_t pin) {
    for (int i = 0; i < GPIO_IRQ_MAX; i++) {
        if (g_irq[i].used && g_irq[i].pin == pin) {
            return &g_irq[i];
        }
    }
    return NULL;
}

static void irq_callback(void *arg) {
    hfi_counter_add(&((gpio_irq_t *)arg)->events);
}

// function hal_gpio_is_valid(pin: integer): boolean
HFI_FN(hal_gpio_is_valid) {
    HFI_I(pin);
    pas_push_bool(thread, hal_gpio_is_valid((hal_pin_t)pin));
}

// function hal_gpio_config(pin, mode, pull, speed, drive: integer; initial: boolean): integer
HFI_FN(hal_gpio_config) {
    HFI_B(initial);
    HFI_I(drive);
    HFI_I(speed);
    HFI_I(pull);
    HFI_I(mode);
    HFI_I(pin);
    // a value that is not an enumerator of the HAL type is an error
    if (!hfi_enum_fits(mode, HAL_GPIO_ANALOG) || !hfi_enum_fits(pull, HAL_GPIO_PULL_DOWN) ||
        !hfi_enum_fits(speed, HAL_GPIO_SPEED_VERY_HIGH) || !hfi_enum_fits(drive, HAL_GPIO_DRIVE_HIGH)) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_gpio_config_t cfg = {.pin = (hal_pin_t)pin,
                             .mode = (hal_gpio_mode_t)mode,
                             .pull = (hal_gpio_pull_t)pull,
                             .speed = (hal_gpio_speed_t)speed,
                             .drive = (hal_gpio_drive_t)drive,
                             .initial_level = initial};
    hfi_ret(thread, hal_gpio_config(&cfg));
}

// function hal_gpio_deinit(pin: integer): integer
HFI_FN(hal_gpio_deinit) {
    HFI_I(pin);
    hfi_ret(thread, hal_gpio_deinit((hal_pin_t)pin));
}

// function hal_gpio_write(pin: integer; level: boolean): integer
HFI_FN(hal_gpio_write) {
    HFI_B(level);
    HFI_I(pin);
    hfi_ret(thread, hal_gpio_write((hal_pin_t)pin, level));
}

// function hal_gpio_read(pin: integer; var level: boolean): integer
HFI_FN(hal_gpio_read) {
    HFI_I(level_addr);
    HFI_I(pin);
    bool level = false;
    hal_status_t st = hal_gpio_read((hal_pin_t)pin, &level);
    hfi_put_bool(level_addr, level);
    hfi_ret(thread, st);
}

// function hal_gpio_toggle(pin: integer): integer
HFI_FN(hal_gpio_toggle) {
    HFI_I(pin);
    hfi_ret(thread, hal_gpio_toggle((hal_pin_t)pin));
}

// function hal_gpio_attach_irq(pin, edge: integer): integer
HFI_FN(hal_gpio_attach_irq) {
    HFI_I(edge);
    HFI_I(pin);
    if (!hfi_enum_fits(edge, HAL_GPIO_IRQ_HIGH_LEVEL)) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    gpio_irq_t *e = irq_find((hal_pin_t)pin);
    if (e == NULL) {
        for (int i = 0; i < GPIO_IRQ_MAX && e == NULL; i++) {
            if (!g_irq[i].used) {
                e = &g_irq[i];
            }
        }
    }
    if (e == NULL) {
        hfi_ret(thread, HAL_ERR_NO_MEM);
        return;
    }
    e->pin = (hal_pin_t)pin;
    hfi_counter_take(&e->events);
    hal_status_t st = hal_gpio_attach_irq(e->pin, (hal_gpio_irq_t)edge, irq_callback, e);
    if (st == HAL_OK) {
        e->used = true;
    }
    hfi_ret(thread, st);
}

// function hal_gpio_detach_irq(pin: integer): integer
HFI_FN(hal_gpio_detach_irq) {
    HFI_I(pin);
    gpio_irq_t *e = irq_find((hal_pin_t)pin);
    hal_status_t st = hal_gpio_detach_irq((hal_pin_t)pin);
    if (e != NULL && st == HAL_OK) {
        e->used = false;
    }
    hfi_ret(thread, st);
}

// function hal_gpio_irq_set_enabled(pin: integer; enabled: boolean): integer
HFI_FN(hal_gpio_irq_set_enabled) {
    HFI_B(enabled);
    HFI_I(pin);
    hfi_ret(thread, hal_gpio_irq_set_enabled((hal_pin_t)pin, enabled));
}

// function hal_gpio_irq_count(pin: integer): uint32
HFI_FN(hal_gpio_irq_count) {
    HFI_I(pin);
    gpio_irq_t *e = irq_find((hal_pin_t)pin);
    pas_push_int(thread, e != NULL ? (int32_t)hfi_counter_take(&e->events) : 0);
}

// function hal_gpio_hold(pin: integer; hold: boolean): integer
HFI_FN(hal_gpio_hold) {
    HFI_B(hold);
    HFI_I(pin);
    hfi_ret(thread, hal_gpio_hold((hal_pin_t)pin, hold));
}

// function hal_gpio_write_port(port: integer; mask, value: uint32): integer
HFI_FN(hal_gpio_write_port) {
    HFI_U(value);
    HFI_U(mask);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_gpio_write_port((uint8_t)port, mask, value));
}

// function hal_gpio_read_port(port: integer; var value: uint32): integer
HFI_FN(hal_gpio_read_port) {
    HFI_I(value_addr);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint32_t value = 0;
    hal_status_t st = hal_gpio_read_port((uint8_t)port, &value);
    hfi_put_u32(value_addr, value);
    hfi_ret(thread, st);
}

// function hal_gpio_pulse_in_us(pin: integer; level: boolean; timeout_us: uint32; var width_us: uint32): integer
HFI_FN(hal_gpio_pulse_in_us) {
    HFI_I(width_addr);
    HFI_U(timeout_us);
    HFI_B(level);
    HFI_I(pin);
    uint32_t width = 0;
    hal_status_t st = hal_gpio_pulse_in_us((hal_pin_t)pin, level, timeout_us, &width);
    hfi_put_u32(width_addr, width);
    hfi_ret(thread, st);
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_gpio", hal_gpio_is_valid, "function hal_gpio_is_valid(pin: integer): boolean"),
    HFI_E("hal_gpio", hal_gpio_config,
          "function hal_gpio_config(pin, mode, pull, speed, drive: integer; initial: boolean): integer"),
    HFI_E("hal_gpio", hal_gpio_deinit, "function hal_gpio_deinit(pin: integer): integer"),
    HFI_E("hal_gpio", hal_gpio_write, "function hal_gpio_write(pin: integer; level: boolean): integer"),
    HFI_E("hal_gpio", hal_gpio_read, "function hal_gpio_read(pin: integer; var level: boolean): integer"),
    HFI_E("hal_gpio", hal_gpio_toggle, "function hal_gpio_toggle(pin: integer): integer"),
    HFI_E("hal_gpio", hal_gpio_attach_irq, "function hal_gpio_attach_irq(pin, edge: integer): integer"),
    HFI_E("hal_gpio", hal_gpio_detach_irq, "function hal_gpio_detach_irq(pin: integer): integer"),
    HFI_E("hal_gpio", hal_gpio_irq_set_enabled,
          "function hal_gpio_irq_set_enabled(pin: integer; enabled: boolean): integer"),
    HFI_E("hal_gpio", hal_gpio_irq_count, "function hal_gpio_irq_count(pin: integer): uint32"),
    HFI_E("hal_gpio", hal_gpio_hold, "function hal_gpio_hold(pin: integer; hold: boolean): integer"),
    HFI_E("hal_gpio", hal_gpio_write_port, "function hal_gpio_write_port(port: integer; mask, value: uint32): integer"),
    HFI_E("hal_gpio", hal_gpio_read_port, "function hal_gpio_read_port(port: integer; var value: uint32): integer"),
    HFI_E("hal_gpio", hal_gpio_pulse_in_us,
          "function hal_gpio_pulse_in_us(pin: integer; level: boolean; timeout_us: uint32; var width_us: uint32): "
          "integer"),
};

void hfi_register_gpio(void) {
    HFI_REGISTER(k_entries);
}

#endif
