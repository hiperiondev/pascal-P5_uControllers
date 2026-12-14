// hfi_uart.c
// Pascal module `hal_uart`: the UART group of the HAL. The events of a port are collected in a bit mask.
#include "hfi.h"

#if HFI_WITH_UART

#define UART_MAX 8

_Static_assert(HAL_UART_COUNT <= UART_MAX, "the event tables of the adapter must cover every UART port of the HAL");

static volatile uint32_t g_events[UART_MAX];

static void event_callback(uint8_t port, hal_uart_event_t event, void *arg) {
    (void)arg;
    if (port < UART_MAX && (unsigned)event < 32u) {
        __atomic_fetch_or(&g_events[port], (uint32_t)1u << (unsigned)event, __ATOMIC_SEQ_CST);
    }
}

// function hal_uart_init(port, tx_pin, rx_pin, rts_pin, cts_pin: integer; baud: uint32;
//                        data_bits, parity, stop, flow, rx_buffer, tx_buffer: integer; rs485: boolean; de_pin: integer;
//                        de_active_low: boolean): integer
HFI_FN(hal_uart_init) {
    HFI_B(de_low);
    HFI_I(de_pin);
    HFI_B(rs485);
    HFI_I(tx_buffer);
    HFI_I(rx_buffer);
    HFI_I(flow);
    HFI_I(stop);
    HFI_I(parity);
    HFI_I(data_bits);
    HFI_U(baud);
    HFI_I(cts);
    HFI_I(rts);
    HFI_I(rx);
    HFI_I(tx);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX || data_bits < 0 || data_bits > UINT8_MAX ||
        !hfi_enum_fits(parity, HAL_UART_PARITY_ODD) || !hfi_enum_fits(stop, HAL_UART_STOP_2) ||
        !hfi_enum_fits(flow, HAL_UART_FLOW_RTSCTS)) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_uart_config_t cfg = {.port = (uint8_t)port,
                             .tx_pin = (hal_pin_t)tx,
                             .rx_pin = (hal_pin_t)rx,
                             .rts_pin = (hal_pin_t)rts,
                             .cts_pin = (hal_pin_t)cts,
                             .baud = baud,
                             .data_bits = (uint8_t)data_bits,
                             .parity = (hal_uart_parity_t)parity,
                             .stop = (hal_uart_stop_t)stop,
                             .flow = (hal_uart_flow_t)flow,
                             .rx_buffer_size = (size_t)(rx_buffer < 0 ? 0 : rx_buffer),
                             .tx_buffer_size = (size_t)(tx_buffer < 0 ? 0 : tx_buffer),
                             .rs485 = rs485,
                             .rs485_de_pin = (hal_pin_t)de_pin,
                             .rs485_de_active_low = de_low};
    hfi_ret(thread, hal_uart_init(&cfg));
}

// function hal_uart_deinit(port: integer): integer
HFI_FN(hal_uart_deinit) {
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_uart_deinit((uint8_t)port));
}

// function hal_uart_set_baud(port: integer; baud: uint32): integer
HFI_FN(hal_uart_set_baud) {
    HFI_U(baud);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_uart_set_baud((uint8_t)port, baud));
}

// function hal_uart_write(port: integer; var data: char; n: integer; timeout_ms: uint32): integer
HFI_FN(hal_uart_write) {
    HFI_U(timeout);
    HFI_I(n);
    HFI_I(data);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint8_t buf[HFI_BUF_MAX];
    HFI_TRY(hfi_get_bytes(data, n, buf));
    hfi_ret(thread, hal_uart_write((uint8_t)port, buf, (size_t)n, timeout));
}

// function hal_uart_write_nb(port: integer; var data: char; n: integer; var written: integer): integer
HFI_FN(hal_uart_write_nb) {
    HFI_I(written_addr);
    HFI_I(n);
    HFI_I(data);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint8_t buf[HFI_BUF_MAX];
    HFI_TRY(hfi_get_bytes(data, n, buf));
    size_t written = 0;
    hal_status_t st = hal_uart_write_nb((uint8_t)port, buf, (size_t)n, &written);
    hfi_put_u32(written_addr, (uint32_t)written);
    hfi_ret(thread, st);
}

// function hal_uart_read(port: integer; var buf: char; n: integer; var got: integer; timeout_ms: uint32): integer
HFI_FN(hal_uart_read) {
    HFI_U(timeout);
    HFI_I(got_addr);
    HFI_I(n);
    HFI_I(data);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    if (n < 0 || n > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    uint8_t buf[HFI_BUF_MAX];
    size_t got = 0;
    hal_status_t st = hal_uart_read((uint8_t)port, buf, (size_t)n, &got, timeout);
    HFI_TRY(hfi_put_bytes(data, (int32_t)got, buf));
    hfi_put_u32(got_addr, (uint32_t)got);
    hfi_ret(thread, st);
}

// function hal_uart_available(port: integer; var count: integer): integer
HFI_FN(hal_uart_available) {
    HFI_I(count_addr);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    size_t count = 0;
    hal_status_t st = hal_uart_available((uint8_t)port, &count);
    hfi_put_u32(count_addr, (uint32_t)count);
    hfi_ret(thread, st);
}

// function hal_uart_flush(port: integer): integer
HFI_FN(hal_uart_flush) {
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_uart_flush((uint8_t)port));
}

// function hal_uart_tx_wait(port: integer; timeout_ms: uint32): integer
HFI_FN(hal_uart_tx_wait) {
    HFI_U(timeout);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_uart_tx_wait((uint8_t)port, timeout));
}

// function hal_uart_rx_clear(port: integer): integer
HFI_FN(hal_uart_rx_clear) {
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_uart_rx_clear((uint8_t)port));
}

// function hal_uart_get_errors(port: integer; var flags: uint32): integer
HFI_FN(hal_uart_get_errors) {
    HFI_I(flags_addr);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint32_t flags = 0;
    hal_status_t st = hal_uart_get_errors((uint8_t)port, &flags);
    hfi_put_u32(flags_addr, flags);
    hfi_ret(thread, st);
}

// function hal_uart_enable_events(port: integer): integer
HFI_FN(hal_uart_enable_events) {
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    if (port < 0 || port >= UART_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    __atomic_store_n(&g_events[port], 0, __ATOMIC_SEQ_CST);
    hfi_ret(thread, hal_uart_set_callback((uint8_t)port, event_callback, NULL));
}

// function hal_uart_disable_events(port: integer): integer
HFI_FN(hal_uart_disable_events) {
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_uart_set_callback((uint8_t)port, NULL, NULL));
}

// function hal_uart_events(port: integer): uint32
HFI_FN(hal_uart_events) {
    HFI_I(port);
    uint32_t mask = 0;
    if (port >= 0 && port < UART_MAX) {
        mask = __atomic_exchange_n(&g_events[port], 0, __ATOMIC_SEQ_CST);
    }
    pas_push_int(thread, (int32_t)mask);
}

// function hal_uart_send_break(port: integer; duration_us: uint32): integer
HFI_FN(hal_uart_send_break) {
    HFI_U(duration);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_uart_send_break((uint8_t)port, duration));
}

// function hal_uart_putc(port, c: integer; timeout_ms: uint32): integer
HFI_FN(hal_uart_putc) {
    HFI_U(timeout);
    HFI_I(c);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX || c < 0 || c > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_uart_putc((uint8_t)port, (uint8_t)c, timeout));
}

// function hal_uart_getc(port: integer; var c: integer; timeout_ms: uint32): integer
HFI_FN(hal_uart_getc) {
    HFI_U(timeout);
    HFI_I(c_addr);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint8_t c = 0;
    hal_status_t st = hal_uart_getc((uint8_t)port, &c, timeout);
    hfi_put_u32(c_addr, c);
    hfi_ret(thread, st);
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E(
        "hal_uart", hal_uart_init,
        "function hal_uart_init(port, tx_pin, rx_pin, rts_pin, cts_pin: integer; baud: uint32; data_bits, parity, "
        "stop, flow, rx_buffer, tx_buffer: integer; rs485: boolean; de_pin: integer; de_active_low: boolean): integer"),
    HFI_E("hal_uart", hal_uart_deinit, "function hal_uart_deinit(port: integer): integer"),
    HFI_E("hal_uart", hal_uart_set_baud, "function hal_uart_set_baud(port: integer; baud: uint32): integer"),
    HFI_E("hal_uart", hal_uart_write,
          "function hal_uart_write(port: integer; var data: char; n: integer; timeout_ms: uint32): integer"),
    HFI_E("hal_uart", hal_uart_write_nb,
          "function hal_uart_write_nb(port: integer; var data: char; n: integer; var written: integer): integer"),
    HFI_E("hal_uart", hal_uart_read,
          "function hal_uart_read(port: integer; var buf: char; n: integer; var got: integer; timeout_ms: uint32): "
          "integer"),
    HFI_E("hal_uart", hal_uart_available, "function hal_uart_available(port: integer; var count: integer): integer"),
    HFI_E("hal_uart", hal_uart_flush, "function hal_uart_flush(port: integer): integer"),
    HFI_E("hal_uart", hal_uart_tx_wait, "function hal_uart_tx_wait(port: integer; timeout_ms: uint32): integer"),
    HFI_E("hal_uart", hal_uart_rx_clear, "function hal_uart_rx_clear(port: integer): integer"),
    HFI_E("hal_uart", hal_uart_get_errors, "function hal_uart_get_errors(port: integer; var flags: uint32): integer"),
    HFI_E("hal_uart", hal_uart_enable_events, "function hal_uart_enable_events(port: integer): integer"),
    HFI_E("hal_uart", hal_uart_disable_events, "function hal_uart_disable_events(port: integer): integer"),
    HFI_E("hal_uart", hal_uart_events, "function hal_uart_events(port: integer): uint32"),
    HFI_E("hal_uart", hal_uart_send_break, "function hal_uart_send_break(port: integer; duration_us: uint32): integer"),
    HFI_E("hal_uart", hal_uart_putc, "function hal_uart_putc(port, c: integer; timeout_ms: uint32): integer"),
    HFI_E("hal_uart", hal_uart_getc,
          "function hal_uart_getc(port: integer; var c: integer; timeout_ms: uint32): integer"),
};

void hfi_register_uart(void) {
    HFI_REGISTER(k_entries);
}

#endif
