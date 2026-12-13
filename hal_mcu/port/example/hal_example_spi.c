#include "example_common.h"

#if HAL_ENABLE_SPI

// SPI master of the EX32. The controller moves one byte at a time. The chip select is an ordinary GPIO
// pin that the port drives itself, so one bus can serve several devices. Slave mode and asynchronous
// transfers are not available on this chip (HAL_HAS_SPI_SLAVE and HAL_HAS_SPI_ASYNC are 0): their functions
// exist and return HAL_ERR_NOT_SUPPORTED, as the HAL contract requires.
//
// hal_spi_dev_t::priv holds a pointer to the configuration of the device, taken from a small static pool.

#define SPI_MAX_DEVICES        4u
#define SPI_DEFAULT_TIMEOUT_MS 100u

typedef struct {
    bool used;
    hal_spi_dev_config_t cfg;
} spi_dev_t;

static bool g_bus_init;
static spi_dev_t g_devs[SPI_MAX_DEVICES];
static const hal_spi_dev_t *g_selected; // Device whose chip select is currently asserted.

static void cs_set(const spi_dev_t *d, bool active) {
    if (d->cfg.cs_pin != HAL_PIN_NONE) {
        ex_pin_write(d->cfg.cs_pin, d->cfg.cs_active_low ? !active : active);
    }
}

// Programs the controller for the clock rate and mode of a device.
static void apply(const spi_dev_t *d) {
    uint32_t half =
        (EX_SYSCLK_HZ + 2u * d->cfg.clock_hz - 1u) / (2u * d->cfg.clock_hz); // Rounded up: never faster than requested.
    uint32_t ctrl = EX_SPI_CTRL_EN | EX_SPI_CTRL_MASTER;
    if ((d->cfg.mode & 2u) != 0u) {
        ctrl |= EX_SPI_CTRL_CPOL;
    }
    if ((d->cfg.mode & 1u) != 0u) {
        ctrl |= EX_SPI_CTRL_CPHA;
    }
    if (d->cfg.bit_order == HAL_SPI_BIT_ORDER_LSB) {
        ctrl |= EX_SPI_CTRL_LSB;
    }
    EX_SPI0->CLKDIV = (half == 0u) ? 0u : half - 1u;
    EX_SPI0->CTRL = ctrl;
}

hal_status_t hal_spi_bus_init(const hal_spi_bus_config_t *cfg) {
    if (cfg == NULL || cfg->bus >= HAL_SPI_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    if (g_bus_init) {
        return HAL_ERR_INVALID_STATE;
    }
    // The SPI pins of the EX32 are fixed; sck_pin, mosi_pin and miso_pin are not used.
    EX_SPI0->CTRL = EX_SPI_CTRL_EN | EX_SPI_CTRL_MASTER;
    g_bus_init = true;
    return HAL_OK;
}

hal_status_t hal_spi_bus_deinit(uint8_t bus) {
    if (bus >= HAL_SPI_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    EX_SPI0->CTRL = 0;
    g_bus_init = false;
    return HAL_OK;
}

hal_status_t hal_spi_dev_init(hal_spi_dev_t *dev, const hal_spi_dev_config_t *cfg) {
    if (dev == NULL || cfg == NULL || cfg->bus >= HAL_SPI_COUNT || cfg->clock_hz == 0u || cfg->mode > 3u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_bus_init) {
        return HAL_ERR_INVALID_STATE;
    }
    for (size_t i = 0; i < SPI_MAX_DEVICES; i++) {
        if (!g_devs[i].used) {
            g_devs[i].used = true;
            g_devs[i].cfg = *cfg;
            dev->bus = cfg->bus;
            dev->cs_pin = cfg->cs_pin;
            dev->priv = &g_devs[i];
            if (cfg->cs_pin != HAL_PIN_NONE) {
                if (cfg->cs_pin >= EX_PIN_COUNT) {
                    g_devs[i].used = false;
                    return HAL_ERR_INVALID_ARG;
                }
                ex_pin_output(cfg->cs_pin, cfg->cs_active_low); // Idle level of the chip select.
            }
            return HAL_OK;
        }
    }
    return HAL_ERR_NO_MEM;
}

hal_status_t hal_spi_dev_deinit(hal_spi_dev_t *dev) {
    if (dev == NULL || dev->priv == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    ((spi_dev_t *)dev->priv)->used = false;
    dev->priv = NULL;
    return HAL_OK;
}

// Exchanges @p len bytes; the chip select must already be handled by the caller.
static hal_status_t exchange(const spi_dev_t *d, const uint8_t *tx, uint8_t *rx, size_t len) {
    uint32_t timeout_us = ((d->cfg.timeout_ms == 0u) ? SPI_DEFAULT_TIMEOUT_MS : d->cfg.timeout_ms) * 1000u;
    apply(d);
    for (size_t i = 0; i < len; i++) {
        EX_SPI0->DATA = (tx != NULL) ? tx[i] : d->cfg.dummy_byte;
        if (ex_wait_reg(&EX_SPI0->STATUS, EX_SPI_STATUS_RXNE, EX_SPI_STATUS_RXNE, timeout_us) != HAL_OK) {
            return HAL_ERR_TIMEOUT;
        }
        {
            uint8_t b = (uint8_t)EX_SPI0->DATA;
            if (rx != NULL) {
                rx[i] = b;
            }
        }
    }
    return HAL_OK;
}

hal_status_t hal_spi_transfer(hal_spi_dev_t *dev, const void *tx, void *rx, size_t len) {
    const spi_dev_t *d;
    hal_status_t s;
    bool own_cs;
    if (dev == NULL || dev->priv == NULL || (len > 0u && tx == NULL && rx == NULL)) {
        return HAL_ERR_INVALID_ARG;
    }
    d = (const spi_dev_t *)dev->priv;
    own_cs = (g_selected != dev); // Inside hal_spi_select the chip select stays asserted between transfers.
    if (own_cs) {
        cs_set(d, true);
    }
    s = exchange(d, (const uint8_t *)tx, (uint8_t *)rx, len);
    if (own_cs) {
        cs_set(d, false);
    }
    return s;
}

hal_status_t hal_spi_select(hal_spi_dev_t *dev) {
    if (dev == NULL || dev->priv == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (g_selected != NULL) {
        return HAL_ERR_BUSY;
    }
    g_selected = dev;
    cs_set((const spi_dev_t *)dev->priv, true);
    return HAL_OK;
}

hal_status_t hal_spi_deselect(hal_spi_dev_t *dev) {
    if (dev == NULL || dev->priv == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (g_selected != dev) {
        return HAL_ERR_INVALID_STATE;
    }
    cs_set((const spi_dev_t *)dev->priv, false);
    g_selected = NULL;
    return HAL_OK;
}

hal_status_t hal_spi_transfer_async(hal_spi_dev_t *dev, const void *tx, void *rx, size_t len, hal_xfer_cb_t cb,
                                    void *arg) {
    (void)dev;
    (void)tx;
    (void)rx;
    (void)len;
    (void)cb;
    (void)arg;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_spi_slave_init(const hal_spi_slave_config_t *cfg) {
    (void)cfg;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_spi_slave_deinit(uint8_t bus) {
    (void)bus;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_spi_slave_transfer(uint8_t bus, const void *tx, void *rx, size_t len, size_t *transferred,
                                    uint32_t timeout_ms) {
    (void)bus;
    (void)tx;
    (void)rx;
    (void)len;
    (void)transferred;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

#endif // HAL_ENABLE_SPI
