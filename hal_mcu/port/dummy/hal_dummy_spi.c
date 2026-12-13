#include "dummy_common.h"
#include "hal_dummy.h"

#include <stdlib.h>

#if HAL_ENABLE_SPI

// Simulated SPI buses. A master transfer is delivered to the virtual device attached to the chip
// select of the transfer (hal_dummy_spi_attach). A chip select without a virtual device behaves
// as if MOSI were wired to MISO, so the master reads back what it sent. A bus configured as a
// slave exchanges data with hal_dummy_spi_slave_exchange, which plays the role of the master.
// Transfers complete without simulating the duration of the clock cycles.

#define SPI_VDEV_MAX     8
#define SPI_CLOCK_MIN_HZ 1000u
#define SPI_CLOCK_MAX_HZ 50000000u

typedef struct {
    bool used;
    hal_pin_t cs;
    hal_dummy_spi_device_t dev;
} vdev_t;

// Per-device settings kept behind hal_spi_dev_t::priv.
typedef struct {
    uint32_t clock_hz;
    uint8_t mode;
    bool cs_active_low;
    hal_spi_bit_order_t bit_order;
    uint8_t dummy_byte;
    uint32_t timeout_ms;
} dev_priv_t;

typedef struct {
    bool armed;
    const uint8_t *tx;
    uint8_t *rx;
    size_t len;
    size_t done;
    bool finished;
} slave_xfer_t;

typedef struct {
    bool master;
    bool slave;
    hal_spi_bus_config_t cfg;
    hal_spi_slave_config_t scfg;
    uint32_t dev_count;
    const hal_spi_dev_t *selected;
    bool async_busy;
    vdev_t vdev[SPI_VDEV_MAX];
    slave_xfer_t sl;
    pthread_mutex_t lock;
    pthread_mutex_t xlock;
    pthread_cond_t cond;
} bus_t;

static bus_t g_bus[HAL_SPI_COUNT];
static pthread_once_t g_once = PTHREAD_ONCE_INIT;

static void module_init(void) {
    for (size_t i = 0; i < HAL_SPI_COUNT; i++) {
        pthread_mutex_init(&g_bus[i].lock, NULL);
        pthread_mutex_init(&g_bus[i].xlock, NULL);
        dummy_cond_init(&g_bus[i].cond);
    }
}

static bus_t *bus_get(uint8_t bus) {
    pthread_once(&g_once, module_init);
    return (bus < HAL_SPI_COUNT) ? &g_bus[bus] : NULL;
}

static bool pin_ok(hal_pin_t pin) {
    return pin == HAL_PIN_NONE || pin == HAL_PIN_DEFAULT || pin < (hal_pin_t)HAL_DUMMY_PIN_COUNT;
}

static vdev_t *find_vdev(bus_t *b, hal_pin_t cs) {
    for (size_t i = 0; i < SPI_VDEV_MAX; i++) {
        if (b->vdev[i].used && b->vdev[i].cs == cs) {
            return &b->vdev[i];
        }
    }
    return NULL;
}

hal_status_t hal_spi_bus_init(const hal_spi_bus_config_t *cfg) {
    bus_t *b;
    hal_status_t s = HAL_OK;
    if (cfg == NULL || (b = bus_get(cfg->bus)) == NULL || !pin_ok(cfg->sck_pin) || !pin_ok(cfg->mosi_pin) ||
        !pin_ok(cfg->miso_pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&b->lock);
    if (b->master || b->slave) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        b->master = true;
        b->cfg = *cfg;
        b->dev_count = 0;
        b->selected = NULL;
    }
    pthread_mutex_unlock(&b->lock);
    return s;
}

hal_status_t hal_spi_bus_deinit(uint8_t bus) {
    bus_t *b = bus_get(bus);
    hal_status_t s = HAL_OK;
    if (b == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&b->lock);
    if (!b->master) {
        s = HAL_ERR_INVALID_STATE;
    } else if (b->dev_count > 0u) {
        s = HAL_ERR_BUSY;
    } else {
        b->master = false;
    }
    pthread_mutex_unlock(&b->lock);
    return s;
}

hal_status_t hal_spi_dev_init(hal_spi_dev_t *dev, const hal_spi_dev_config_t *cfg) {
    bus_t *b;
    dev_priv_t *p;
    hal_status_t s = HAL_OK;
    if (dev == NULL || cfg == NULL || (b = bus_get(cfg->bus)) == NULL || cfg->mode > 3u ||
        cfg->clock_hz < SPI_CLOCK_MIN_HZ || !pin_ok(cfg->cs_pin) || cfg->cs_pin == HAL_PIN_DEFAULT ||
        (unsigned)cfg->bit_order > (unsigned)HAL_SPI_BIT_ORDER_LSB) {
        return HAL_ERR_INVALID_ARG;
    }
    p = (dev_priv_t *)malloc(sizeof *p);
    if (p == NULL) {
        return HAL_ERR_NO_MEM;
    }
    p->clock_hz = (cfg->clock_hz > SPI_CLOCK_MAX_HZ) ? SPI_CLOCK_MAX_HZ : cfg->clock_hz;
    p->mode = cfg->mode;
    p->cs_active_low = cfg->cs_active_low;
    p->bit_order = cfg->bit_order;
    p->dummy_byte = cfg->dummy_byte;
    p->timeout_ms = cfg->timeout_ms;
    pthread_mutex_lock(&b->lock);
    if (!b->master) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        b->dev_count++;
    }
    pthread_mutex_unlock(&b->lock);
    if (s != HAL_OK) {
        free(p);
        return s;
    }
    dev->bus = cfg->bus;
    dev->cs_pin = cfg->cs_pin;
    dev->priv = p;
    return HAL_OK;
}

hal_status_t hal_spi_dev_deinit(hal_spi_dev_t *dev) {
    bus_t *b;
    if (dev == NULL || dev->priv == NULL || (b = bus_get(dev->bus)) == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&b->lock);
    if (b->selected == dev) {
        b->selected = NULL;
    }
    if (b->dev_count > 0u) {
        b->dev_count--;
    }
    pthread_mutex_unlock(&b->lock);
    free(dev->priv);
    dev->priv = NULL;
    return HAL_OK;
}

// Runs one transfer against the virtual device (or the loopback) of the chip select of @p dev.
static hal_status_t run_transfer(bus_t *b, hal_spi_dev_t *dev, const void *tx, void *rx, size_t len, bool chained) {
    const dev_priv_t *p = (const dev_priv_t *)dev->priv;
    vdev_t *vd;
    hal_dummy_spi_device_t d;
    bool have_dev;
    uint8_t *txbuf = NULL;
    uint8_t *rxbuf = NULL;
    const uint8_t *txp = (const uint8_t *)tx;
    uint8_t *rxp = (uint8_t *)rx;
    if (len == 0u) {
        return HAL_OK;
    }
    if (txp == NULL) {
        txbuf = (uint8_t *)malloc(len);
        if (txbuf == NULL) {
            return HAL_ERR_NO_MEM;
        }
        memset(txbuf, p->dummy_byte, len);
        txp = txbuf;
    }
    if (rxp == NULL) {
        rxbuf = (uint8_t *)malloc(len);
        if (rxbuf == NULL) {
            free(txbuf);
            return HAL_ERR_NO_MEM;
        }
        rxp = rxbuf;
    }
    pthread_mutex_lock(&b->lock);
    vd = find_vdev(b, dev->cs_pin);
    have_dev = (vd != NULL);
    if (have_dev) {
        d = vd->dev;
    }
    pthread_mutex_unlock(&b->lock);
    if (have_dev) {
        if (!chained && d.on_select != NULL) {
            d.on_select(d.ctx);
        }
        if (d.on_transfer != NULL) {
            memset(rxp, 0xFF, len);
            d.on_transfer(d.ctx, txp, rxp, len);
        } else {
            memset(rxp, 0xFF, len);
        }
        if (!chained && d.on_deselect != NULL) {
            d.on_deselect(d.ctx);
        }
    } else {
        memmove(rxp, txp, len);
    }
    DUMMY_TRACE("spi", "bus %u cs %u: %zu bytes at %u Hz mode %u", (unsigned)dev->bus, (unsigned)dev->cs_pin, len,
                (unsigned)p->clock_hz, (unsigned)p->mode);
    free(txbuf);
    free(rxbuf);
    return HAL_OK;
}

hal_status_t hal_spi_transfer(hal_spi_dev_t *dev, const void *tx, void *rx, size_t len) {
    bus_t *b;
    hal_status_t s;
    bool chained;
    if (dev == NULL || dev->priv == NULL || (b = bus_get(dev->bus)) == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&b->lock);
    if (!b->master) {
        pthread_mutex_unlock(&b->lock);
        return HAL_ERR_INVALID_STATE;
    }
    if ((b->selected != NULL && b->selected != dev) || b->async_busy) {
        pthread_mutex_unlock(&b->lock);
        return HAL_ERR_BUSY;
    }
    chained = (b->selected == dev);
    pthread_mutex_unlock(&b->lock);
    pthread_mutex_lock(&b->xlock);
    s = run_transfer(b, dev, tx, rx, len, chained);
    pthread_mutex_unlock(&b->xlock);
    return s;
}

hal_status_t hal_spi_select(hal_spi_dev_t *dev) {
    bus_t *b;
    vdev_t *vd;
    hal_dummy_spi_device_t d;
    bool have_dev = false;
    if (dev == NULL || dev->priv == NULL || (b = bus_get(dev->bus)) == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&b->xlock);
    pthread_mutex_lock(&b->lock);
    if (!b->master) {
        pthread_mutex_unlock(&b->lock);
        pthread_mutex_unlock(&b->xlock);
        return HAL_ERR_INVALID_STATE;
    }
    if ((b->selected != NULL && b->selected != dev) || b->async_busy) {
        pthread_mutex_unlock(&b->lock);
        pthread_mutex_unlock(&b->xlock);
        return HAL_ERR_BUSY;
    }
    b->selected = dev;
    vd = find_vdev(b, dev->cs_pin);
    if (vd != NULL) {
        d = vd->dev;
        have_dev = true;
    }
    pthread_mutex_unlock(&b->lock);
    if (have_dev && d.on_select != NULL) {
        d.on_select(d.ctx);
    }
    pthread_mutex_unlock(&b->xlock);
    return HAL_OK;
}

hal_status_t hal_spi_deselect(hal_spi_dev_t *dev) {
    bus_t *b;
    vdev_t *vd;
    hal_dummy_spi_device_t d;
    bool have_dev = false;
    if (dev == NULL || dev->priv == NULL || (b = bus_get(dev->bus)) == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&b->xlock);
    pthread_mutex_lock(&b->lock);
    if (b->selected != dev) {
        pthread_mutex_unlock(&b->lock);
        pthread_mutex_unlock(&b->xlock);
        return HAL_ERR_INVALID_STATE;
    }
    b->selected = NULL;
    vd = find_vdev(b, dev->cs_pin);
    if (vd != NULL) {
        d = vd->dev;
        have_dev = true;
    }
    pthread_mutex_unlock(&b->lock);
    if (have_dev && d.on_deselect != NULL) {
        d.on_deselect(d.ctx);
    }
    pthread_mutex_unlock(&b->xlock);
    return HAL_OK;
}

// ---------------------------------------------------------------------------------------------
// Background transfers
// ---------------------------------------------------------------------------------------------

typedef struct {
    bus_t *b;
    hal_spi_dev_t *dev;
    const void *tx;
    void *rx;
    size_t len;
    hal_xfer_cb_t cb;
    void *arg;
} async_job_t;

static void *async_thread(void *p) {
    async_job_t *job = (async_job_t *)p;
    hal_status_t s;
    bool chained;
    pthread_mutex_lock(&job->b->lock);
    chained = (job->b->selected == job->dev);
    pthread_mutex_unlock(&job->b->lock);
    pthread_mutex_lock(&job->b->xlock);
    s = run_transfer(job->b, job->dev, job->tx, job->rx, job->len, chained);
    pthread_mutex_unlock(&job->b->xlock);
    pthread_mutex_lock(&job->b->lock);
    job->b->async_busy = false;
    pthread_mutex_unlock(&job->b->lock);
    if (job->cb != NULL) {
        dummy_isr_enter();
        job->cb(s, job->arg);
        dummy_isr_exit();
    }
    free(job);
    return NULL;
}

hal_status_t hal_spi_transfer_async(hal_spi_dev_t *dev, const void *tx, void *rx, size_t len, hal_xfer_cb_t cb,
                                    void *arg) {
    bus_t *b;
    async_job_t *job;
    pthread_t th;
    pthread_attr_t attr;
    if (dev == NULL || dev->priv == NULL || cb == NULL || (b = bus_get(dev->bus)) == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    job = (async_job_t *)malloc(sizeof *job);
    if (job == NULL) {
        return HAL_ERR_NO_MEM;
    }
    pthread_mutex_lock(&b->lock);
    if (!b->master) {
        pthread_mutex_unlock(&b->lock);
        free(job);
        return HAL_ERR_INVALID_STATE;
    }
    if (b->async_busy || (b->selected != NULL && b->selected != dev)) {
        pthread_mutex_unlock(&b->lock);
        free(job);
        return HAL_ERR_BUSY;
    }
    b->async_busy = true;
    pthread_mutex_unlock(&b->lock);
    job->b = b;
    job->dev = dev;
    job->tx = tx;
    job->rx = rx;
    job->len = len;
    job->cb = cb;
    job->arg = arg;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&th, &attr, async_thread, job) != 0) {
        pthread_attr_destroy(&attr);
        pthread_mutex_lock(&b->lock);
        b->async_busy = false;
        pthread_mutex_unlock(&b->lock);
        free(job);
        return HAL_ERR_NO_MEM;
    }
    pthread_attr_destroy(&attr);
    return HAL_OK;
}

// ---------------------------------------------------------------------------------------------
// Slave mode
// ---------------------------------------------------------------------------------------------

hal_status_t hal_spi_slave_init(const hal_spi_slave_config_t *cfg) {
    bus_t *b;
    hal_status_t s = HAL_OK;
    if (cfg == NULL || (b = bus_get(cfg->bus)) == NULL || cfg->mode > 3u || !pin_ok(cfg->sck_pin) ||
        !pin_ok(cfg->mosi_pin) || !pin_ok(cfg->miso_pin) || !pin_ok(cfg->cs_pin) ||
        (unsigned)cfg->bit_order > (unsigned)HAL_SPI_BIT_ORDER_LSB) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&b->lock);
    if (b->master || b->slave) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        b->slave = true;
        b->scfg = *cfg;
        memset(&b->sl, 0, sizeof b->sl);
    }
    pthread_mutex_unlock(&b->lock);
    return s;
}

hal_status_t hal_spi_slave_deinit(uint8_t bus) {
    bus_t *b = bus_get(bus);
    hal_status_t s = HAL_OK;
    if (b == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&b->lock);
    if (!b->slave) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        b->slave = false;
        b->sl.armed = false;
        pthread_cond_broadcast(&b->cond);
    }
    pthread_mutex_unlock(&b->lock);
    return s;
}

hal_status_t hal_spi_slave_transfer(uint8_t bus, const void *tx, void *rx, size_t len, size_t *transferred,
                                    uint32_t timeout_ms) {
    bus_t *b = bus_get(bus);
    uint64_t deadline;
    hal_status_t s = HAL_OK;
    if (b == NULL || len == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    deadline = dummy_deadline_ms(timeout_ms);
    pthread_mutex_lock(&b->lock);
    if (!b->slave) {
        pthread_mutex_unlock(&b->lock);
        return HAL_ERR_INVALID_STATE;
    }
    b->sl.armed = true;
    b->sl.finished = false;
    b->sl.tx = (const uint8_t *)tx;
    b->sl.rx = (uint8_t *)rx;
    b->sl.len = len;
    b->sl.done = 0;
    pthread_cond_broadcast(&b->cond);
    while (!b->sl.finished && b->slave) {
        if (dummy_cond_wait_until(&b->cond, &b->lock, deadline)) {
            break;
        }
    }
    if (!b->sl.finished) {
        s = HAL_ERR_TIMEOUT;
    }
    b->sl.armed = false;
    if (transferred != NULL) {
        *transferred = b->sl.finished ? b->sl.done : 0u;
    }
    pthread_mutex_unlock(&b->lock);
    return s;
}

// ---------------------------------------------------------------------------------------------
// Simulation controls (hal_dummy.h)
// ---------------------------------------------------------------------------------------------

hal_status_t hal_dummy_spi_attach(uint8_t bus, hal_pin_t cs_pin, const hal_dummy_spi_device_t *dev) {
    bus_t *b = bus_get(bus);
    hal_status_t s = HAL_ERR_NO_MEM;
    if (b == NULL || dev == NULL || !pin_ok(cs_pin) || cs_pin == HAL_PIN_DEFAULT) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&b->lock);
    if (find_vdev(b, cs_pin) != NULL) {
        s = HAL_ERR_BUSY;
    } else {
        for (size_t i = 0; i < SPI_VDEV_MAX; i++) {
            if (!b->vdev[i].used) {
                b->vdev[i].used = true;
                b->vdev[i].cs = cs_pin;
                b->vdev[i].dev = *dev;
                s = HAL_OK;
                break;
            }
        }
    }
    pthread_mutex_unlock(&b->lock);
    return s;
}

hal_status_t hal_dummy_spi_detach(uint8_t bus, hal_pin_t cs_pin) {
    bus_t *b = bus_get(bus);
    vdev_t *vd;
    hal_status_t s = HAL_ERR_NOT_FOUND;
    if (b == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&b->lock);
    vd = find_vdev(b, cs_pin);
    if (vd != NULL) {
        memset(vd, 0, sizeof *vd);
        s = HAL_OK;
    }
    pthread_mutex_unlock(&b->lock);
    return s;
}

hal_status_t hal_dummy_spi_slave_exchange(uint8_t bus, const void *mosi, void *miso, size_t len, size_t *transferred,
                                          uint32_t timeout_ms) {
    bus_t *b = bus_get(bus);
    uint64_t deadline;
    size_t n;
    if (b == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    deadline = dummy_deadline_ms(timeout_ms);
    pthread_mutex_lock(&b->lock);
    if (!b->slave) {
        pthread_mutex_unlock(&b->lock);
        return HAL_ERR_INVALID_STATE;
    }
    while (!b->sl.armed) {
        if (dummy_cond_wait_until(&b->cond, &b->lock, deadline)) {
            break;
        }
    }
    if (!b->sl.armed) {
        pthread_mutex_unlock(&b->lock);
        return HAL_ERR_TIMEOUT;
    }
    n = (len < b->sl.len) ? len : b->sl.len;
    for (size_t i = 0; i < n; i++) {
        if (b->sl.rx != NULL) {
            b->sl.rx[i] = (mosi != NULL) ? ((const uint8_t *)mosi)[i] : 0u;
        }
        if (miso != NULL) {
            ((uint8_t *)miso)[i] = (b->sl.tx != NULL) ? b->sl.tx[i] : 0u;
        }
    }
    b->sl.done = n;
    b->sl.finished = true;
    b->sl.armed = false;
    pthread_cond_broadcast(&b->cond);
    pthread_mutex_unlock(&b->lock);
    if (transferred != NULL) {
        *transferred = n;
    }
    return HAL_OK;
}

#endif // HAL_ENABLE_SPI
