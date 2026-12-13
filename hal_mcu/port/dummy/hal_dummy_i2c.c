#include "dummy_common.h"
#include "hal_dummy.h"

#include <math.h>

#if HAL_ENABLE_I2C

// Simulated I2C. All controllers are wired to one virtual bus that holds up to 128 devices:
//  - virtual devices attached with hal_dummy_i2c_attach (a temperature sensor at 0x48 and a
//    256-byte EEPROM at 0x50 exist from the start),
//  - slave devices created with hal_i2c_slave_init on any controller.
// A master transfer to an address without a device is not acknowledged (HAL_ERR_IO).
// Transfers complete without simulating the duration of the clock cycles.

#define I2C_ADDR_MIN 0x08u
#define I2C_ADDR_MAX 0x77u

typedef struct {
    bool used;
    hal_dummy_i2c_device_t dev;
} slot_t;

typedef struct {
    bool master;
    hal_i2c_config_t cfg;
#if HAL_HAS_I2C_SLAVE
    bool slave;
    hal_i2c_slave_config_t scfg;
#endif
} port_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static slot_t g_slot[128];
static port_t g_port[HAL_I2C_COUNT];

// ---------------------------------------------------------------------------------------------
// Built-in device 1: temperature sensor (TMP102-like register map) at 0x48
// ---------------------------------------------------------------------------------------------

typedef struct {
    uint8_t pointer;
    uint16_t config;
    uint16_t t_low;
    uint16_t t_high;
    bool fixed;
    int32_t fixed_mc;
} temp_dev_t;

static temp_dev_t g_temp = {0, 0x60A0u, 0x4B00u, 0x5000u, false, 0};

// Temperature in thousandths of a degree: a slow oscillation around 25 degrees unless fixed.
static int32_t temp_millicelsius(void) {
    double t;
    if (g_temp.fixed) {
        return g_temp.fixed_mc;
    }
    t = (double)dummy_boot_us() / 1e6;
    return (int32_t)lround(25000.0 + 2000.0 * sin(2.0 * 3.14159265358979 * t / 60.0));
}

static bool temp_write(void *ctx, const uint8_t *data, size_t len) {
    (void)ctx;
    if (len == 0u) {
        return true;
    }
    g_temp.pointer = (uint8_t)(data[0] & 0x03u);
    if (len >= 3u) {
        uint16_t v = (uint16_t)(((uint16_t)data[1] << 8) | data[2]);
        switch (g_temp.pointer) {
            case 1:
                g_temp.config = v;
                break;
            case 2:
                g_temp.t_low = v;
                break;
            case 3:
                g_temp.t_high = v;
                break;
            default:
                break;
        }
    }
    return true;
}

static size_t temp_read(void *ctx, uint8_t *buf, size_t max) {
    uint16_t v;
    (void)ctx;
    switch (g_temp.pointer) {
        case 0: {
            int32_t raw = (int32_t)lround((double)temp_millicelsius() * 16.0 / 1000.0);
            v = (uint16_t)((uint16_t)(raw & 0x0FFF) << 4);
            break;
        }
        case 1:
            v = g_temp.config;
            break;
        case 2:
            v = g_temp.t_low;
            break;
        default:
            v = g_temp.t_high;
            break;
    }
    if (max >= 1u) {
        buf[0] = (uint8_t)(v >> 8);
    }
    if (max >= 2u) {
        buf[1] = (uint8_t)(v & 0xFFu);
    }
    return (max < 2u) ? max : 2u;
}

// ---------------------------------------------------------------------------------------------
// Built-in device 2: 24C02-like serial EEPROM (256 bytes, 8-byte pages) at 0x50
// ---------------------------------------------------------------------------------------------

typedef struct {
    uint8_t mem[256];
    uint8_t pointer;
} eeprom_dev_t;

static eeprom_dev_t g_eeprom;

static bool eeprom_write(void *ctx, const uint8_t *data, size_t len) {
    (void)ctx;
    if (len == 0u) {
        return true;
    }
    g_eeprom.pointer = data[0];
    for (size_t i = 1; i < len; i++) {
        g_eeprom.mem[g_eeprom.pointer] = data[i];
        // A write wraps inside its 8-byte page.
        g_eeprom.pointer = (uint8_t)((g_eeprom.pointer & 0xF8u) | ((g_eeprom.pointer + 1u) & 0x07u));
    }
    return true;
}

static size_t eeprom_read(void *ctx, uint8_t *buf, size_t max) {
    (void)ctx;
    for (size_t i = 0; i < max; i++) {
        buf[i] = g_eeprom.mem[g_eeprom.pointer];
        g_eeprom.pointer++;
    }
    return max;
}

static void module_init(void) {
    memset(g_eeprom.mem, 0xFF, sizeof g_eeprom.mem);
    g_slot[0x48].used = true;
    g_slot[0x48].dev.on_write = temp_write;
    g_slot[0x48].dev.on_read = temp_read;
    g_slot[0x50].used = true;
    g_slot[0x50].dev.on_write = eeprom_write;
    g_slot[0x50].dev.on_read = eeprom_read;
}

static void ensure_init(void) {
    pthread_once(&g_once, module_init);
}

// ---------------------------------------------------------------------------------------------
// Bus operations
// ---------------------------------------------------------------------------------------------

static bool pin_ok(hal_pin_t pin) {
    return pin == HAL_PIN_DEFAULT || pin < (hal_pin_t)HAL_DUMMY_PIN_COUNT;
}

static bool addr_ok(uint8_t addr) {
    return addr >= I2C_ADDR_MIN && addr <= I2C_ADDR_MAX;
}

// Copies the device at an address; returns false if the address is not acknowledged.
static bool find_device(uint8_t addr, hal_dummy_i2c_device_t *out) {
    bool found;
    ensure_init();
    pthread_mutex_lock(&g_lock);
    found = g_slot[addr].used;
    if (found) {
        *out = g_slot[addr].dev;
    }
    pthread_mutex_unlock(&g_lock);
    return found;
}

static hal_status_t master_check(uint8_t port, uint8_t addr) {
    if (port >= HAL_I2C_COUNT || !addr_ok(addr)) {
        return HAL_ERR_INVALID_ARG;
    }
    return g_port[port].master ? HAL_OK : HAL_ERR_INVALID_STATE;
}

hal_status_t hal_i2c_init(const hal_i2c_config_t *cfg) {
    hal_status_t s = HAL_OK;
    if (cfg == NULL || cfg->port >= HAL_I2C_COUNT || cfg->freq_hz < 1000u || cfg->freq_hz > 1000000u ||
        !pin_ok(cfg->sda_pin) || !pin_ok(cfg->scl_pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    ensure_init();
    pthread_mutex_lock(&g_lock);
#if HAL_HAS_I2C_SLAVE
    if (g_port[cfg->port].master || g_port[cfg->port].slave) {
#else
    if (g_port[cfg->port].master) {
#endif
        s = HAL_ERR_INVALID_STATE;
    } else {
        g_port[cfg->port].master = true;
        g_port[cfg->port].cfg = *cfg;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_i2c_deinit(uint8_t port) {
    hal_status_t s = HAL_OK;
    if (port >= HAL_I2C_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_port[port].master) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        g_port[port].master = false;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_i2c_write(uint8_t port, uint8_t addr, const void *data, size_t len, uint32_t timeout_ms) {
    hal_dummy_i2c_device_t d;
    hal_status_t s = master_check(port, addr);
    (void)timeout_ms;
    if (s != HAL_OK) {
        return s;
    }
    if (data == NULL && len > 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!find_device(addr, &d)) {
        return HAL_ERR_IO;
    }
    DUMMY_TRACE("i2c", "port %u write %zu bytes to 0x%02x", (unsigned)port, len, (unsigned)addr);
    if (d.on_write != NULL && !d.on_write(d.ctx, (const uint8_t *)data, len)) {
        return HAL_ERR_IO;
    }
    return HAL_OK;
}

static void do_read(const hal_dummy_i2c_device_t *d, void *data, size_t len) {
    size_t n = 0;
    uint8_t *out = (uint8_t *)data;
    if (d->on_read != NULL && len > 0u) {
        n = d->on_read(d->ctx, out, len);
        if (n > len) {
            n = len;
        }
    }
    // Bytes the device does not drive read as ones, because SDA is pulled up.
    for (size_t i = n; i < len; i++) {
        out[i] = 0xFFu;
    }
}

hal_status_t hal_i2c_read(uint8_t port, uint8_t addr, void *data, size_t len, uint32_t timeout_ms) {
    hal_dummy_i2c_device_t d;
    hal_status_t s = master_check(port, addr);
    (void)timeout_ms;
    if (s != HAL_OK) {
        return s;
    }
    if (data == NULL && len > 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!find_device(addr, &d)) {
        return HAL_ERR_IO;
    }
    DUMMY_TRACE("i2c", "port %u read %zu bytes from 0x%02x", (unsigned)port, len, (unsigned)addr);
    do_read(&d, data, len);
    return HAL_OK;
}

hal_status_t hal_i2c_write_read(uint8_t port, uint8_t addr, const void *tx, size_t tx_len, void *rx, size_t rx_len,
                                uint32_t timeout_ms) {
    hal_dummy_i2c_device_t d;
    hal_status_t s = master_check(port, addr);
    (void)timeout_ms;
    if (s != HAL_OK) {
        return s;
    }
    if ((tx == NULL && tx_len > 0u) || (rx == NULL && rx_len > 0u)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!find_device(addr, &d)) {
        return HAL_ERR_IO;
    }
    if (d.on_write != NULL && !d.on_write(d.ctx, (const uint8_t *)tx, tx_len)) {
        return HAL_ERR_IO;
    }
    do_read(&d, rx, rx_len);
    return HAL_OK;
}

hal_status_t hal_i2c_probe(uint8_t port, uint8_t addr, uint32_t timeout_ms) {
    hal_dummy_i2c_device_t d;
    hal_status_t s = master_check(port, addr);
    (void)timeout_ms;
    if (s != HAL_OK) {
        return s;
    }
    return find_device(addr, &d) ? HAL_OK : HAL_ERR_IO;
}

hal_status_t hal_i2c_recover(uint8_t port) {
    if (port >= HAL_I2C_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    return g_port[port].master ? HAL_OK : HAL_ERR_INVALID_STATE;
}

// ---------------------------------------------------------------------------------------------
// Slave mode
// ---------------------------------------------------------------------------------------------

#if HAL_HAS_I2C_SLAVE

static bool slave_on_write(void *ctx, const uint8_t *data, size_t len) {
    port_t *p = (port_t *)ctx;
    if (p->scfg.on_receive != NULL) {
        dummy_isr_enter();
        p->scfg.on_receive(p->scfg.arg, data, len);
        dummy_isr_exit();
    }
    return true;
}

static size_t slave_on_read(void *ctx, uint8_t *buf, size_t max) {
    port_t *p = (port_t *)ctx;
    size_t n = 0;
    if (p->scfg.on_request != NULL) {
        dummy_isr_enter();
        n = p->scfg.on_request(p->scfg.arg, buf, max);
        dummy_isr_exit();
    }
    return n;
}

hal_status_t hal_i2c_slave_init(const hal_i2c_slave_config_t *cfg) {
    hal_status_t s = HAL_OK;
    port_t *p;
    if (cfg == NULL || cfg->port >= HAL_I2C_COUNT || !addr_ok(cfg->address) || cfg->freq_hz < 1000u ||
        cfg->freq_hz > 1000000u || !pin_ok(cfg->sda_pin) || !pin_ok(cfg->scl_pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    ensure_init();
    p = &g_port[cfg->port];
    pthread_mutex_lock(&g_lock);
    if (p->master || p->slave) {
        s = HAL_ERR_INVALID_STATE;
    } else if (g_slot[cfg->address].used) {
        s = HAL_ERR_BUSY;
    } else {
        p->slave = true;
        p->scfg = *cfg;
        g_slot[cfg->address].used = true;
        g_slot[cfg->address].dev.on_write = slave_on_write;
        g_slot[cfg->address].dev.on_read = slave_on_read;
        g_slot[cfg->address].dev.ctx = p;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_i2c_slave_deinit(uint8_t port) {
    hal_status_t s = HAL_OK;
    if (port >= HAL_I2C_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_port[port].slave) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        memset(&g_slot[g_port[port].scfg.address], 0, sizeof g_slot[0]);
        g_port[port].slave = false;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

#else

hal_status_t hal_i2c_slave_init(const hal_i2c_slave_config_t *cfg) {
    (void)cfg;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_i2c_slave_deinit(uint8_t port) {
    (void)port;
    return HAL_ERR_NOT_SUPPORTED;
}

#endif // HAL_HAS_I2C_SLAVE

// ---------------------------------------------------------------------------------------------
// Simulation controls (hal_dummy.h)
// ---------------------------------------------------------------------------------------------

hal_status_t hal_dummy_i2c_attach(uint8_t addr, const hal_dummy_i2c_device_t *dev) {
    hal_status_t s = HAL_OK;
    if (dev == NULL || !addr_ok(addr)) {
        return HAL_ERR_INVALID_ARG;
    }
    ensure_init();
    pthread_mutex_lock(&g_lock);
    if (g_slot[addr].used) {
        s = HAL_ERR_BUSY;
    } else {
        g_slot[addr].used = true;
        g_slot[addr].dev = *dev;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_dummy_i2c_detach(uint8_t addr) {
    hal_status_t s = HAL_ERR_NOT_FOUND;
    if (!addr_ok(addr)) {
        return HAL_ERR_INVALID_ARG;
    }
    ensure_init();
    pthread_mutex_lock(&g_lock);
    if (g_slot[addr].used) {
        memset(&g_slot[addr], 0, sizeof g_slot[addr]);
        s = HAL_OK;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

void hal_dummy_i2c_set_temperature(int32_t millicelsius) {
    g_temp.fixed = true;
    g_temp.fixed_mc = millicelsius;
}

#endif // HAL_ENABLE_I2C
