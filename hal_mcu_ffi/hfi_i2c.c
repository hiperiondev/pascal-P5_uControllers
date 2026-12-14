// hfi_i2c.c
// Pascal module `hal_i2c`: the I2C group of the HAL. The slave side keeps the received bytes in a ring and answers
// reads with a reply that the program sets.
#include "hfi.h"

#if HFI_WITH_I2C

#define I2C_MAX 4

_Static_assert(HAL_I2C_COUNT <= I2C_MAX, "the slave tables of the adapter must cover every I2C port of the HAL");
#define I2C_RX_RING 256

typedef struct {
    uint8_t rx_storage[I2C_RX_RING];
    hfi_ring_t rx;
    uint8_t reply[HFI_BUF_MAX];
    volatile uint16_t reply_len;
} i2c_slave_t;

static i2c_slave_t g_slave[I2C_MAX];

static void on_receive(void *arg, const uint8_t *data, size_t len) {
    hfi_ring_put(&((i2c_slave_t *)arg)->rx, data, len);
}

static size_t on_request(void *arg, uint8_t *buf, size_t max) {
    i2c_slave_t *s = arg;
    HFI_CRIT_ENTER();
    size_t n = s->reply_len < max ? s->reply_len : max;
    memcpy(buf, s->reply, n);
    HFI_CRIT_EXIT();
    return n;
}

// function hal_i2c_init(port, sda_pin, scl_pin: integer; freq_hz: uint32; internal_pullup: boolean): integer
HFI_FN(hal_i2c_init) {
    HFI_B(pullup);
    HFI_U(freq);
    HFI_I(scl);
    HFI_I(sda);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_i2c_config_t cfg = {.port = (uint8_t)port,
                            .sda_pin = (hal_pin_t)sda,
                            .scl_pin = (hal_pin_t)scl,
                            .freq_hz = freq,
                            .internal_pullup = pullup};
    hfi_ret(thread, hal_i2c_init(&cfg));
}

// function hal_i2c_deinit(port: integer): integer
HFI_FN(hal_i2c_deinit) {
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_i2c_deinit((uint8_t)port));
}

// function hal_i2c_write(port, addr: integer; var data: char; n: integer; timeout_ms: uint32): integer
HFI_FN(hal_i2c_write) {
    HFI_U(timeout);
    HFI_I(n);
    HFI_I(data);
    HFI_I(addr);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX || addr < 0 || addr > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint8_t buf[HFI_BUF_MAX];
    HFI_TRY(hfi_get_bytes(data, n, buf));
    hfi_ret(thread, hal_i2c_write((uint8_t)port, (uint8_t)addr, buf, (size_t)n, timeout));
}

// function hal_i2c_read(port, addr: integer; var data: char; n: integer; timeout_ms: uint32): integer
HFI_FN(hal_i2c_read) {
    HFI_U(timeout);
    HFI_I(n);
    HFI_I(data);
    HFI_I(addr);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX || addr < 0 || addr > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    if (n < 0 || n > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    uint8_t buf[HFI_BUF_MAX] = {0};
    hal_status_t st = hal_i2c_read((uint8_t)port, (uint8_t)addr, buf, (size_t)n, timeout);
    HFI_TRY(hfi_put_bytes(data, n, buf));
    hfi_ret(thread, st);
}

// function hal_i2c_write_read(port, addr: integer; var tx: char; tx_n: integer; var rx: char; rx_n: integer;
//                             timeout_ms: uint32): integer
HFI_FN(hal_i2c_write_read) {
    HFI_U(timeout);
    HFI_I(rx_n);
    HFI_I(rx);
    HFI_I(tx_n);
    HFI_I(tx);
    HFI_I(addr);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX || addr < 0 || addr > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    if (rx_n < 0 || rx_n > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    uint8_t out[HFI_BUF_MAX], in[HFI_BUF_MAX] = {0};
    HFI_TRY(hfi_get_bytes(tx, tx_n, out));
    hal_status_t st = hal_i2c_write_read((uint8_t)port, (uint8_t)addr, out, (size_t)tx_n, in, (size_t)rx_n, timeout);
    HFI_TRY(hfi_put_bytes(rx, rx_n, in));
    hfi_ret(thread, st);
}

// function hal_i2c_probe(port, addr: integer; timeout_ms: uint32): integer
HFI_FN(hal_i2c_probe) {
    HFI_U(timeout);
    HFI_I(addr);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX || addr < 0 || addr > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_i2c_probe((uint8_t)port, (uint8_t)addr, timeout));
}

// function hal_i2c_recover(port: integer): integer
HFI_FN(hal_i2c_recover) {
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_i2c_recover((uint8_t)port));
}

// function hal_i2c_scan(port: integer; var found: char; max: integer; var count: integer; timeout_ms: uint32): integer
HFI_FN(hal_i2c_scan) {
    HFI_U(timeout);
    HFI_I(count_addr);
    HFI_I(max);
    HFI_I(found);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    if (max < 0 || max > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    uint8_t buf[HFI_BUF_MAX] = {0};
    size_t count = 0;
    hal_status_t st = hal_i2c_scan((uint8_t)port, buf, (size_t)max, &count, timeout);
    HFI_TRY(hfi_put_bytes(found, (int32_t)count, buf));
    hfi_put_u32(count_addr, (uint32_t)count);
    hfi_ret(thread, st);
}

// function hal_i2c_slave_init(port, sda_pin, scl_pin: integer; freq_hz: uint32; internal_pullup: boolean;
//                             address: integer): integer
HFI_FN(hal_i2c_slave_init) {
    HFI_I(address);
    HFI_B(pullup);
    HFI_U(freq);
    HFI_I(scl);
    HFI_I(sda);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX || address < 0 || address > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    if (port < 0 || port >= I2C_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    i2c_slave_t *s = &g_slave[port];
    s->rx.buf = s->rx_storage;
    s->rx.size = I2C_RX_RING;
    s->rx.head = 0;
    s->rx.tail = 0;
    s->rx.lost = 0;
    s->reply_len = 0;
    hal_i2c_slave_config_t cfg = {.port = (uint8_t)port,
                                  .sda_pin = (hal_pin_t)sda,
                                  .scl_pin = (hal_pin_t)scl,
                                  .freq_hz = freq,
                                  .internal_pullup = pullup,
                                  .address = (uint8_t)address,
                                  .on_receive = on_receive,
                                  .on_request = on_request,
                                  .arg = s};
    hfi_ret(thread, hal_i2c_slave_init(&cfg));
}

// function hal_i2c_slave_deinit(port: integer): integer
HFI_FN(hal_i2c_slave_deinit) {
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_i2c_slave_deinit((uint8_t)port));
}

// function hal_i2c_slave_read(port: integer; var buf: char; max: integer; var got: integer): integer
HFI_FN(hal_i2c_slave_read) {
    HFI_I(got_addr);
    HFI_I(max);
    HFI_I(data);
    HFI_I(port);
    if (port < 0 || port >= I2C_MAX || max < 0 || max > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    uint8_t buf[HFI_BUF_MAX];
    size_t got = hfi_ring_get(&g_slave[port].rx, buf, (size_t)max);
    HFI_TRY(hfi_put_bytes(data, (int32_t)got, buf));
    hfi_put_u32(got_addr, (uint32_t)got);
    hfi_ret(thread, HAL_OK);
}

// function hal_i2c_slave_set_reply(port: integer; var data: char; n: integer): integer
HFI_FN(hal_i2c_slave_set_reply) {
    HFI_I(n);
    HFI_I(data);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (n < 0 || n > UINT16_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    if (port < 0 || port >= I2C_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint8_t buf[HFI_BUF_MAX];
    HFI_TRY(hfi_get_bytes(data, n, buf));
    HFI_CRIT_ENTER();
    memcpy(g_slave[port].reply, buf, (size_t)n);
    g_slave[port].reply_len = (uint16_t)n;
    HFI_CRIT_EXIT();
    hfi_ret(thread, HAL_OK);
}

// function hal_i2c_read_reg(port, addr, reg: integer; var data: char; n: integer; timeout_ms: uint32): integer
HFI_FN(hal_i2c_read_reg) {
    HFI_U(timeout);
    HFI_I(n);
    HFI_I(data);
    HFI_I(reg);
    HFI_I(addr);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX || addr < 0 || addr > UINT8_MAX || reg < 0 || reg > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    if (n < 0 || n > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    uint8_t buf[HFI_BUF_MAX] = {0};
    hal_status_t st = hal_i2c_read_reg((uint8_t)port, (uint8_t)addr, (uint8_t)reg, buf, (size_t)n, timeout);
    HFI_TRY(hfi_put_bytes(data, n, buf));
    hfi_ret(thread, st);
}

// function hal_i2c_write_reg8(port, addr, reg, value: integer; timeout_ms: uint32): integer
HFI_FN(hal_i2c_write_reg8) {
    HFI_U(timeout);
    HFI_I(value);
    HFI_I(reg);
    HFI_I(addr);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX || addr < 0 || addr > UINT8_MAX || reg < 0 || reg > UINT8_MAX || value < 0 ||
        value > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_i2c_write_reg8((uint8_t)port, (uint8_t)addr, (uint8_t)reg, (uint8_t)value, timeout));
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_i2c", hal_i2c_init,
          "function hal_i2c_init(port, sda_pin, scl_pin: integer; freq_hz: uint32; internal_pullup: boolean): integer"),
    HFI_E("hal_i2c", hal_i2c_deinit, "function hal_i2c_deinit(port: integer): integer"),
    HFI_E("hal_i2c", hal_i2c_write,
          "function hal_i2c_write(port, addr: integer; var data: char; n: integer; timeout_ms: uint32): integer"),
    HFI_E("hal_i2c", hal_i2c_read,
          "function hal_i2c_read(port, addr: integer; var data: char; n: integer; timeout_ms: uint32): integer"),
    HFI_E("hal_i2c", hal_i2c_write_read,
          "function hal_i2c_write_read(port, addr: integer; var tx: char; tx_n: integer; var rx: char; rx_n: integer; "
          "timeout_ms: uint32): integer"),
    HFI_E("hal_i2c", hal_i2c_probe, "function hal_i2c_probe(port, addr: integer; timeout_ms: uint32): integer"),
    HFI_E("hal_i2c", hal_i2c_recover, "function hal_i2c_recover(port: integer): integer"),
    HFI_E("hal_i2c", hal_i2c_scan,
          "function hal_i2c_scan(port: integer; var found: char; max: integer; var count: integer; timeout_ms: "
          "uint32): integer"),
    HFI_E("hal_i2c", hal_i2c_slave_init,
          "function hal_i2c_slave_init(port, sda_pin, scl_pin: integer; freq_hz: uint32; internal_pullup: boolean; "
          "address: integer): integer"),
    HFI_E("hal_i2c", hal_i2c_slave_deinit, "function hal_i2c_slave_deinit(port: integer): integer"),
    HFI_E("hal_i2c", hal_i2c_slave_read,
          "function hal_i2c_slave_read(port: integer; var buf: char; max: integer; var got: integer): integer"),
    HFI_E("hal_i2c", hal_i2c_slave_set_reply,
          "function hal_i2c_slave_set_reply(port: integer; var data: char; n: integer): integer"),
    HFI_E(
        "hal_i2c", hal_i2c_read_reg,
        "function hal_i2c_read_reg(port, addr, reg: integer; var data: char; n: integer; timeout_ms: uint32): integer"),
    HFI_E("hal_i2c", hal_i2c_write_reg8,
          "function hal_i2c_write_reg8(port, addr, reg, value: integer; timeout_ms: uint32): integer"),
};

void hfi_register_i2c(void) {
    HFI_REGISTER(k_entries);
}

#endif
