#include "example_common.h"

#if HAL_ENABLE_I2C

// I2C master of the EX32. The controller executes one command at a time (start + address, write byte,
// read byte, stop) and reports DONE, NACK or ARBLOST. Everything a transaction needs is built from those
// commands. Slave mode does not exist on this chip (HAL_HAS_I2C_SLAVE is 0).

static bool g_init;

// Waits for the command in progress. Returns HAL_OK, HAL_ERR_IO for a NACK, HAL_ERR_BUSY for lost
// arbitration or HAL_ERR_TIMEOUT.
static hal_status_t wait_done(uint32_t timeout_us) {
    uint64_t end = ex_time_us() + timeout_us;
    for (;;) {
        uint32_t st = EX_I2C0->STATUS;
        if ((st & EX_I2C_STATUS_NACK) != 0u) {
            EX_I2C0->STATUS = EX_I2C_STATUS_NACK | EX_I2C_STATUS_DONE;
            return HAL_ERR_IO;
        }
        if ((st & EX_I2C_STATUS_ARBLOST) != 0u) {
            EX_I2C0->STATUS = EX_I2C_STATUS_ARBLOST | EX_I2C_STATUS_DONE;
            return HAL_ERR_BUSY;
        }
        if ((st & EX_I2C_STATUS_DONE) != 0u) {
            EX_I2C0->STATUS = EX_I2C_STATUS_DONE;
            return HAL_OK;
        }
        if (ex_time_us() >= end) {
            return HAL_ERR_TIMEOUT;
        }
    }
}

// Start (or repeated start) with the address and the direction bit.
static hal_status_t start(uint8_t addr, bool read, uint32_t timeout_us) {
    EX_I2C0->ADDR = (uint32_t)((addr << 1) | (read ? 1u : 0u));
    EX_I2C0->CMD = EX_I2C_CMD_START;
    return wait_done(timeout_us);
}

static void stop(void) {
    EX_I2C0->CMD = EX_I2C_CMD_STOP;
    (void)wait_done(1000u);
}

static hal_status_t write_bytes(const uint8_t *p, size_t len, uint32_t timeout_us) {
    for (size_t i = 0; i < len; i++) {
        hal_status_t s;
        EX_I2C0->DATA = p[i];
        EX_I2C0->CMD = EX_I2C_CMD_WRITE;
        s = wait_done(timeout_us);
        if (s != HAL_OK) {
            return s;
        }
    }
    return HAL_OK;
}

static hal_status_t read_bytes(uint8_t *p, size_t len, uint32_t timeout_us) {
    for (size_t i = 0; i < len; i++) {
        hal_status_t s;
        // The last byte is answered with NACK so the device releases the bus.
        EX_I2C0->CMD = EX_I2C_CMD_READ | ((i + 1u == len) ? EX_I2C_CMD_NACK : 0u);
        s = wait_done(timeout_us);
        if (s != HAL_OK) {
            return s;
        }
        p[i] = (uint8_t)EX_I2C0->DATA;
    }
    return HAL_OK;
}

hal_status_t hal_i2c_init(const hal_i2c_config_t *cfg) {
    uint32_t div;
    if (cfg == NULL || cfg->port >= HAL_I2C_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    if (cfg->freq_hz != 100000u && cfg->freq_hz != 400000u && cfg->freq_hz != 1000000u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    // The pins of the EX32 I2C are fixed; the internal pull-up request is accepted and applied by the pin block.
    div = EX_SYSCLK_HZ / (4u * cfg->freq_hz);
    EX_I2C0->CLKDIV = (div == 0u) ? 0u : div - 1u;
    EX_I2C0->CTRL = 1u;
    g_init = true;
    return HAL_OK;
}

hal_status_t hal_i2c_deinit(uint8_t port) {
    if (port >= HAL_I2C_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    EX_I2C0->CTRL = 0;
    g_init = false;
    return HAL_OK;
}

static hal_status_t check(uint8_t port, uint8_t addr) {
    if (port >= HAL_I2C_COUNT || addr > 0x7Fu) {
        return HAL_ERR_INVALID_ARG;
    }
    return g_init ? HAL_OK : HAL_ERR_INVALID_STATE;
}

hal_status_t hal_i2c_write(uint8_t port, uint8_t addr, const void *data, size_t len, uint32_t timeout_ms) {
    hal_status_t s = check(port, addr);
    uint32_t t = timeout_ms * 1000u;
    if (s != HAL_OK || (data == NULL && len > 0u)) {
        return (s != HAL_OK) ? s : HAL_ERR_INVALID_ARG;
    }
    s = start(addr, false, t);
    if (s == HAL_OK) {
        s = write_bytes((const uint8_t *)data, len, t);
    }
    stop();
    return s;
}

hal_status_t hal_i2c_read(uint8_t port, uint8_t addr, void *data, size_t len, uint32_t timeout_ms) {
    hal_status_t s = check(port, addr);
    uint32_t t = timeout_ms * 1000u;
    if (s != HAL_OK || data == NULL || len == 0u) {
        return (s != HAL_OK) ? s : HAL_ERR_INVALID_ARG;
    }
    s = start(addr, true, t);
    if (s == HAL_OK) {
        s = read_bytes((uint8_t *)data, len, t);
    }
    stop();
    return s;
}

hal_status_t hal_i2c_write_read(uint8_t port, uint8_t addr, const void *tx, size_t tx_len, void *rx, size_t rx_len,
                                uint32_t timeout_ms) {
    hal_status_t s = check(port, addr);
    uint32_t t = timeout_ms * 1000u;
    if (s != HAL_OK || (tx == NULL && tx_len > 0u) || rx == NULL || rx_len == 0u) {
        return (s != HAL_OK) ? s : HAL_ERR_INVALID_ARG;
    }
    s = start(addr, false, t);
    if (s == HAL_OK) {
        s = write_bytes((const uint8_t *)tx, tx_len, t);
    }
    if (s == HAL_OK) {
        s = start(addr, true, t); // Repeated start: the bus is not released between the two phases.
    }
    if (s == HAL_OK) {
        s = read_bytes((uint8_t *)rx, rx_len, t);
    }
    stop();
    return s;
}

hal_status_t hal_i2c_probe(uint8_t port, uint8_t addr, uint32_t timeout_ms) {
    hal_status_t s = check(port, addr);
    if (s != HAL_OK) {
        return s;
    }
    s = start(addr, false, timeout_ms * 1000u);
    stop();
    return s;
}

hal_status_t hal_i2c_recover(uint8_t port) {
    if (port >= HAL_I2C_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    EX_I2C0->RECOVER = 1u;
    return ex_wait_reg(&EX_I2C0->STATUS, EX_I2C_STATUS_BUSY, 0u, 10000u);
}

hal_status_t hal_i2c_slave_init(const hal_i2c_slave_config_t *cfg) {
    (void)cfg;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_i2c_slave_deinit(uint8_t port) {
    (void)port;
    return HAL_ERR_NOT_SUPPORTED;
}

#endif // HAL_ENABLE_I2C
