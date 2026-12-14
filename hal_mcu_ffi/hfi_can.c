// hfi_can.c
// Pascal module `hal_can`: the CAN group of the HAL. The flags of a frame travel in one integer (see
// hal_can_flag_*): bit 0 extended, bit 1 remote, bit 2 FD, bit 3 bit-rate switch. A controller that the program asks
// to notify counts the received frames.
#include "hfi.h"

#if HFI_WITH_CAN

#define CAN_MAX 8

_Static_assert(HAL_CAN_COUNT <= CAN_MAX, "the receive counters of the adapter must cover every CAN port of the HAL");
#define FLAG_EXT 1
#define FLAG_RTR 2
#define FLAG_FD  4
#define FLAG_BRS 8

static hfi_counter_t g_rx[CAN_MAX];

static void rx_callback(uint8_t port, void *arg) {
    (void)arg;
    if (port < CAN_MAX) {
        hfi_counter_add(&g_rx[port]);
    }
}

// function hal_can_init(port, tx_pin, rx_pin: integer; bitrate, fd_bitrate: uint32; mode: integer): integer
HFI_FN(hal_can_init) {
    HFI_I(mode);
    HFI_U(fd_bitrate);
    HFI_U(bitrate);
    HFI_I(rx);
    HFI_I(tx);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX || !hfi_enum_fits(mode, HAL_CAN_MODE_LOOPBACK)) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_can_config_t cfg = {.port = (uint8_t)port,
                            .tx_pin = (hal_pin_t)tx,
                            .rx_pin = (hal_pin_t)rx,
                            .bitrate = bitrate,
                            .fd_bitrate = fd_bitrate,
                            .mode = (hal_can_mode_t)mode};
    hfi_ret(thread, hal_can_init(&cfg));
}

// function hal_can_deinit(port: integer): integer
HFI_FN(hal_can_deinit) {
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_can_deinit((uint8_t)port));
}

// function hal_can_send(port: integer; id: uint32; flags: integer; var data: char; dlc: integer;
//                       timeout_ms: uint32): integer
HFI_FN(hal_can_send) {
    HFI_U(timeout);
    HFI_I(dlc);
    HFI_I(data);
    HFI_I(flags);
    HFI_U(id);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (dlc < 0 || dlc > UINT8_MAX || port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    if (dlc < 0 || dlc > HAL_CAN_MAX_DATA) {
        pas_trap(TRAP_RANGE);
        return;
    }
    hal_can_frame_t f = {0};
    f.id = id;
    f.extended = (flags & FLAG_EXT) != 0;
    f.remote = (flags & FLAG_RTR) != 0;
    f.fd = (flags & FLAG_FD) != 0;
    f.brs = (flags & FLAG_BRS) != 0;
    f.dlc = (uint8_t)dlc;
    HFI_TRY(hfi_get_bytes(data, dlc, f.data));
    hfi_ret(thread, hal_can_send((uint8_t)port, &f, timeout));
}

// function hal_can_receive(port: integer; var id: uint32; var flags, dlc: integer; var data: char; cap: integer;
//                          timeout_ms: uint32): integer
HFI_FN(hal_can_receive) {
    HFI_U(timeout);
    HFI_I(cap);
    HFI_I(data);
    HFI_I(dlc_addr);
    HFI_I(flags_addr);
    HFI_I(id_addr);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_can_frame_t f = {0};
    hal_status_t st = hal_can_receive((uint8_t)port, &f, timeout);
    int32_t flags =
        (f.extended ? FLAG_EXT : 0) | (f.remote ? FLAG_RTR : 0) | (f.fd ? FLAG_FD : 0) | (f.brs ? FLAG_BRS : 0);
    hfi_put_u32(id_addr, f.id);
    pas_ext_put_int(flags_addr, flags);
    pas_ext_put_int(dlc_addr, f.dlc);
    int32_t n = cap < f.dlc ? cap : f.dlc;
    HFI_TRY(hfi_put_bytes(data, n < 0 ? 0 : n, f.data));
    hfi_ret(thread, st);
}

// function hal_can_add_filter(port: integer; id, mask: uint32; extended: boolean): integer
HFI_FN(hal_can_add_filter) {
    HFI_B(ext);
    HFI_U(mask);
    HFI_U(id);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_can_add_filter((uint8_t)port, id, mask, ext));
}

// function hal_can_clear_filters(port: integer): integer
HFI_FN(hal_can_clear_filters) {
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_can_clear_filters((uint8_t)port));
}

// function hal_can_get_status(port: integer; var state: integer; var tx_errors, rx_errors, rx_pending: uint32): integer
HFI_FN(hal_can_get_status) {
    HFI_I(pending_addr);
    HFI_I(rxe_addr);
    HFI_I(txe_addr);
    HFI_I(state_addr);
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_can_status_t s = {0};
    hal_status_t st = hal_can_get_status((uint8_t)port, &s);
    pas_ext_put_int(state_addr, (int32_t)s.state);
    hfi_put_u32(txe_addr, s.tx_errors);
    hfi_put_u32(rxe_addr, s.rx_errors);
    hfi_put_u32(pending_addr, s.rx_pending);
    hfi_ret(thread, st);
}

// function hal_can_recover(port: integer): integer
HFI_FN(hal_can_recover) {
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_can_recover((uint8_t)port));
}

// function hal_can_enable_rx_count(port: integer): integer
HFI_FN(hal_can_enable_rx_count) {
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    if (port < 0 || port >= CAN_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_counter_take(&g_rx[port]);
    hfi_ret(thread, hal_can_set_rx_callback((uint8_t)port, rx_callback, NULL));
}

// function hal_can_disable_rx_count(port: integer): integer
HFI_FN(hal_can_disable_rx_count) {
    HFI_I(port);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_can_set_rx_callback((uint8_t)port, NULL, NULL));
}

// function hal_can_rx_count(port: integer): uint32
HFI_FN(hal_can_rx_count) {
    HFI_I(port);
    pas_push_int(thread, (port >= 0 && port < CAN_MAX) ? (int32_t)hfi_counter_take(&g_rx[port]) : 0);
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_can", hal_can_init,
          "function hal_can_init(port, tx_pin, rx_pin: integer; bitrate, fd_bitrate: uint32; mode: integer): integer"),
    HFI_E("hal_can", hal_can_deinit, "function hal_can_deinit(port: integer): integer"),
    HFI_E("hal_can", hal_can_send,
          "function hal_can_send(port: integer; id: uint32; flags: integer; var data: char; dlc: integer; timeout_ms: "
          "uint32): integer"),
    HFI_E("hal_can", hal_can_receive,
          "function hal_can_receive(port: integer; var id: uint32; var flags, dlc: integer; var data: char; cap: "
          "integer; timeout_ms: uint32): integer"),
    HFI_E("hal_can", hal_can_add_filter,
          "function hal_can_add_filter(port: integer; id, mask: uint32; extended: boolean): integer"),
    HFI_E("hal_can", hal_can_clear_filters, "function hal_can_clear_filters(port: integer): integer"),
    HFI_E("hal_can", hal_can_get_status,
          "function hal_can_get_status(port: integer; var state: integer; var tx_errors, rx_errors, rx_pending: "
          "uint32): integer"),
    HFI_E("hal_can", hal_can_recover, "function hal_can_recover(port: integer): integer"),
    HFI_E("hal_can", hal_can_enable_rx_count, "function hal_can_enable_rx_count(port: integer): integer"),
    HFI_E("hal_can", hal_can_disable_rx_count, "function hal_can_disable_rx_count(port: integer): integer"),
    HFI_E("hal_can", hal_can_rx_count, "function hal_can_rx_count(port: integer): uint32"),
};

void hfi_register_can(void) {
    HFI_REGISTER(k_entries);
}

#endif
