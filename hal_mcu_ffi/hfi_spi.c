// hfi_spi.c
// Pascal module `hal_spi`: the SPI group of the HAL. A device is a handle; an asynchronous transfer works on staging
// buffers of the adapter and is polled.
#include "hfi.h"

#if HFI_WITH_SPI

#define SPI_DEV_MAX 8

typedef enum { ASYNC_IDLE, ASYNC_PENDING, ASYNC_DONE } async_state_t;

typedef struct {
    hal_spi_dev_t dev;
    uint8_t tx[HFI_BUF_MAX];
    uint8_t rx[HFI_BUF_MAX];
    volatile int state;
    volatile hal_status_t result;
} spi_slot_t;

static bool g_used[SPI_DEV_MAX];
static spi_slot_t g_slot[SPI_DEV_MAX];

static spi_slot_t *slot_of(int32_t handle) {
    int i = hfi_slot_find(g_used, SPI_DEV_MAX, handle);
    return i < 0 ? NULL : &g_slot[i];
}

static void async_done(hal_status_t status, void *arg) {
    spi_slot_t *s = arg;
    s->result = status;
    __atomic_store_n(&s->state, ASYNC_DONE, __ATOMIC_SEQ_CST);
}

// function hal_spi_bus_init(bus, sck_pin, mosi_pin, miso_pin: integer): integer
HFI_FN(hal_spi_bus_init) {
    HFI_I(miso);
    HFI_I(mosi);
    HFI_I(sck);
    HFI_I(bus);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (bus < 0 || bus > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_spi_bus_config_t cfg = {
        .bus = (uint8_t)bus, .sck_pin = (hal_pin_t)sck, .mosi_pin = (hal_pin_t)mosi, .miso_pin = (hal_pin_t)miso};
    hfi_ret(thread, hal_spi_bus_init(&cfg));
}

// function hal_spi_bus_deinit(bus: integer): integer
HFI_FN(hal_spi_bus_deinit) {
    HFI_I(bus);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (bus < 0 || bus > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_spi_bus_deinit((uint8_t)bus));
}

// function hal_spi_dev_init(bus, cs_pin: integer; clock_hz: uint32; mode: integer; cs_active_low: boolean;
//                           bit_order, dummy_byte: integer; timeout_ms: uint32; var handle: integer): integer
HFI_FN(hal_spi_dev_init) {
    HFI_I(handle_addr);
    HFI_U(timeout);
    HFI_I(dummy);
    HFI_I(order);
    HFI_B(cs_low);
    HFI_I(mode);
    HFI_U(clock);
    HFI_I(cs);
    HFI_I(bus);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (bus < 0 || bus > UINT8_MAX || mode < 0 || mode > UINT8_MAX || dummy < 0 || dummy > UINT8_MAX ||
        !hfi_enum_fits(order, HAL_SPI_BIT_ORDER_LSB)) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    pas_ext_put_int(handle_addr, 0);
    int i = hfi_slot_alloc(g_used, SPI_DEV_MAX);
    if (i < 0) {
        hfi_ret(thread, HAL_ERR_NO_MEM);
        return;
    }
    hal_spi_dev_config_t cfg = {.bus = (uint8_t)bus,
                                .cs_pin = (hal_pin_t)cs,
                                .clock_hz = clock,
                                .mode = (uint8_t)mode,
                                .cs_active_low = cs_low,
                                .bit_order = (hal_spi_bit_order_t)order,
                                .dummy_byte = (uint8_t)dummy,
                                .timeout_ms = timeout};
    memset(&g_slot[i], 0, sizeof g_slot[i]);
    hal_status_t st = hal_spi_dev_init(&g_slot[i].dev, &cfg);
    if (st == HAL_OK) {
        pas_ext_put_int(handle_addr, i + 1);
    } else {
        g_used[i] = false;
    }
    hfi_ret(thread, st);
}

// function hal_spi_dev_deinit(handle: integer): integer
HFI_FN(hal_spi_dev_deinit) {
    HFI_I(handle);
    spi_slot_t *s = slot_of(handle);
    if (s == NULL) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    // the completion callback of a pending transfer keeps a pointer to the slot, so the slot stays in use until it ends
    if (__atomic_load_n(&s->state, __ATOMIC_SEQ_CST) == ASYNC_PENDING) {
        hfi_ret(thread, HAL_ERR_BUSY);
        return;
    }
    hal_status_t st = hal_spi_dev_deinit(&s->dev);
    g_used[handle - 1] = false;
    hfi_ret(thread, st);
}

// function hal_spi_transfer(handle: integer; var tx: char; var rx: char; n: integer): integer
HFI_FN(hal_spi_transfer) {
    HFI_I(n);
    HFI_I(rx);
    HFI_I(tx);
    HFI_I(handle);
    spi_slot_t *s = slot_of(handle);
    if (s == NULL) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint8_t in[HFI_BUF_MAX] = {0};
    uint8_t out[HFI_BUF_MAX] = {0};
    HFI_TRY(hfi_get_bytes(tx, n, out));
    hal_status_t st = hal_spi_transfer(&s->dev, out, in, (size_t)n);
    HFI_TRY(hfi_put_bytes(rx, n, in));
    hfi_ret(thread, st);
}

// function hal_spi_write(handle: integer; var tx: char; n: integer): integer
HFI_FN(hal_spi_write) {
    HFI_I(n);
    HFI_I(tx);
    HFI_I(handle);
    spi_slot_t *s = slot_of(handle);
    if (s == NULL) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint8_t out[HFI_BUF_MAX];
    HFI_TRY(hfi_get_bytes(tx, n, out));
    hfi_ret(thread, hal_spi_write(&s->dev, out, (size_t)n));
}

// function hal_spi_read(handle: integer; var rx: char; n: integer): integer
HFI_FN(hal_spi_read) {
    HFI_I(n);
    HFI_I(rx);
    HFI_I(handle);
    spi_slot_t *s = slot_of(handle);
    if (s == NULL) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint8_t in[HFI_BUF_MAX] = {0};
    if (n < 0 || n > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    hal_status_t st = hal_spi_read(&s->dev, in, (size_t)n);
    HFI_TRY(hfi_put_bytes(rx, n, in));
    hfi_ret(thread, st);
}

// function hal_spi_select(handle: integer): integer
HFI_FN(hal_spi_select) {
    HFI_I(handle);
    spi_slot_t *s = slot_of(handle);
    hfi_ret(thread, s == NULL ? HAL_ERR_INVALID_ARG : hal_spi_select(&s->dev));
}

// function hal_spi_deselect(handle: integer): integer
HFI_FN(hal_spi_deselect) {
    HFI_I(handle);
    spi_slot_t *s = slot_of(handle);
    hfi_ret(thread, s == NULL ? HAL_ERR_INVALID_ARG : hal_spi_deselect(&s->dev));
}

// function hal_spi_transfer_async(handle: integer; var tx: char; n: integer): integer
HFI_FN(hal_spi_transfer_async) {
    HFI_I(n);
    HFI_I(tx);
    HFI_I(handle);
    spi_slot_t *s = slot_of(handle);
    if (s == NULL) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    if (__atomic_load_n(&s->state, __ATOMIC_SEQ_CST) == ASYNC_PENDING) {
        hfi_ret(thread, HAL_ERR_BUSY);
        return;
    }
    HFI_TRY(hfi_get_bytes(tx, n, s->tx));
    __atomic_store_n(&s->state, ASYNC_PENDING, __ATOMIC_SEQ_CST);
    hal_status_t st = hal_spi_transfer_async(&s->dev, s->tx, s->rx, (size_t)n, async_done, s);
    if (st != HAL_OK) {
        __atomic_store_n(&s->state, ASYNC_IDLE, __ATOMIC_SEQ_CST);
    }
    hfi_ret(thread, st);
}

// function hal_spi_async_status(handle: integer): integer
HFI_FN(hal_spi_async_status) {
    HFI_I(handle);
    spi_slot_t *s = slot_of(handle);
    if (s == NULL) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    int state = __atomic_load_n(&s->state, __ATOMIC_SEQ_CST);
    hfi_ret(thread, state == ASYNC_PENDING ? HAL_ERR_BUSY : (state == ASYNC_DONE ? s->result : HAL_ERR_INVALID_STATE));
}

// function hal_spi_async_fetch(handle: integer; var rx: char; n: integer): integer
HFI_FN(hal_spi_async_fetch) {
    HFI_I(n);
    HFI_I(rx);
    HFI_I(handle);
    spi_slot_t *s = slot_of(handle);
    if (s == NULL) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    if (__atomic_load_n(&s->state, __ATOMIC_SEQ_CST) != ASYNC_DONE) {
        hfi_ret(thread, HAL_ERR_INVALID_STATE);
        return;
    }
    HFI_TRY(hfi_put_bytes(rx, n, s->rx));
    __atomic_store_n(&s->state, ASYNC_IDLE, __ATOMIC_SEQ_CST);
    hfi_ret(thread, s->result);
}

// function hal_spi_slave_init(bus, sck_pin, mosi_pin, miso_pin, cs_pin, mode, bit_order: integer): integer
HFI_FN(hal_spi_slave_init) {
    HFI_I(order);
    HFI_I(mode);
    HFI_I(cs);
    HFI_I(miso);
    HFI_I(mosi);
    HFI_I(sck);
    HFI_I(bus);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (bus < 0 || bus > UINT8_MAX || mode < 0 || mode > UINT8_MAX || !hfi_enum_fits(order, HAL_SPI_BIT_ORDER_LSB)) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_spi_slave_config_t cfg = {.bus = (uint8_t)bus,
                                  .sck_pin = (hal_pin_t)sck,
                                  .mosi_pin = (hal_pin_t)mosi,
                                  .miso_pin = (hal_pin_t)miso,
                                  .cs_pin = (hal_pin_t)cs,
                                  .mode = (uint8_t)mode,
                                  .bit_order = (hal_spi_bit_order_t)order};
    hfi_ret(thread, hal_spi_slave_init(&cfg));
}

// function hal_spi_slave_deinit(bus: integer): integer
HFI_FN(hal_spi_slave_deinit) {
    HFI_I(bus);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (bus < 0 || bus > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_spi_slave_deinit((uint8_t)bus));
}

// function hal_spi_slave_transfer(bus: integer; var tx: char; var rx: char; n: integer; var transferred: integer;
//                                 timeout_ms: uint32): integer
HFI_FN(hal_spi_slave_transfer) {
    HFI_U(timeout);
    HFI_I(done_addr);
    HFI_I(n);
    HFI_I(rx);
    HFI_I(tx);
    HFI_I(bus);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (bus < 0 || bus > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint8_t in[HFI_BUF_MAX] = {0};
    uint8_t out[HFI_BUF_MAX] = {0};
    HFI_TRY(hfi_get_bytes(tx, n, out));
    size_t done = 0;
    hal_status_t st = hal_spi_slave_transfer((uint8_t)bus, out, in, (size_t)n, &done, timeout);
    HFI_TRY(hfi_put_bytes(rx, (int32_t)done, in));
    hfi_put_u32(done_addr, (uint32_t)done);
    hfi_ret(thread, st);
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_spi", hal_spi_bus_init, "function hal_spi_bus_init(bus, sck_pin, mosi_pin, miso_pin: integer): integer"),
    HFI_E("hal_spi", hal_spi_bus_deinit, "function hal_spi_bus_deinit(bus: integer): integer"),
    HFI_E("hal_spi", hal_spi_dev_init,
          "function hal_spi_dev_init(bus, cs_pin: integer; clock_hz: uint32; mode: integer; cs_active_low: boolean; "
          "bit_order, dummy_byte: integer; timeout_ms: uint32; var handle: integer): integer"),
    HFI_E("hal_spi", hal_spi_dev_deinit, "function hal_spi_dev_deinit(handle: integer): integer"),
    HFI_E("hal_spi", hal_spi_transfer,
          "function hal_spi_transfer(handle: integer; var tx: char; var rx: char; n: integer): integer"),
    HFI_E("hal_spi", hal_spi_write, "function hal_spi_write(handle: integer; var tx: char; n: integer): integer"),
    HFI_E("hal_spi", hal_spi_read, "function hal_spi_read(handle: integer; var rx: char; n: integer): integer"),
    HFI_E("hal_spi", hal_spi_select, "function hal_spi_select(handle: integer): integer"),
    HFI_E("hal_spi", hal_spi_deselect, "function hal_spi_deselect(handle: integer): integer"),
    HFI_E("hal_spi", hal_spi_transfer_async,
          "function hal_spi_transfer_async(handle: integer; var tx: char; n: integer): integer"),
    HFI_E("hal_spi", hal_spi_async_status, "function hal_spi_async_status(handle: integer): integer"),
    HFI_E("hal_spi", hal_spi_async_fetch,
          "function hal_spi_async_fetch(handle: integer; var rx: char; n: integer): integer"),
    HFI_E("hal_spi", hal_spi_slave_init,
          "function hal_spi_slave_init(bus, sck_pin, mosi_pin, miso_pin, cs_pin, mode, bit_order: integer): integer"),
    HFI_E("hal_spi", hal_spi_slave_deinit, "function hal_spi_slave_deinit(bus: integer): integer"),
    HFI_E("hal_spi", hal_spi_slave_transfer,
          "function hal_spi_slave_transfer(bus: integer; var tx: char; var rx: char; n: integer; var transferred: "
          "integer; timeout_ms: uint32): integer"),
};

void hfi_register_spi(void) {
    HFI_REGISTER(k_entries);
}

#endif
