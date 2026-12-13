#include "example_at.h"

#if HAL_ENABLE_BLE

// Bluetooth Low Energy of the EX32 family. The EX32 has no BLE radio. A board that needs it carries an
// HM-10 style module on UART EX_MODULE_UART (the commands below follow the command set of that family). Such a module
// hides the whole BLE stack and exposes one fixed GATT service with one characteristic that behaves like a serial port,
// plus a few text commands (valid only while no peer is connected). Without a module (HAL_HAS_BLE is 0) every function
// reports HAL_ERR_NOT_SUPPORTED.
//
// A transparent module cannot offer what the HAL contract describes for the peripheral role: services
// and characteristics defined by the application, write callbacks per characteristic and events. Those
// functions report HAL_ERR_NOT_SUPPORTED here. A chip with a native BLE controller and stack would
// implement them on top of the stack's GATT server API, and the central role (HAL_HAS_BLE_CENTRAL) on top
// of its GAP scanner and client. What the module can do is shown: switch on, advertise, report the
// connection and drop it.
//
// Advertising interval: the module takes one digit that selects a fixed table of intervals, so the
// requested interval is rounded up to the next entry of that table.

#if HAL_HAS_BLE

#define BLE_CMD_TIMEOUT_MS 1500u

static bool g_init;
static bool g_adv;

// Intervals selectable with AT+ADVI, in milliseconds (digits 0 to 9, then A to F).
static const uint16_t g_adv_table[16] = {100,  152,  211,  318,  417,  546,  760,  852,
                                         1022, 1285, 2000, 3000, 4000, 5000, 6000, 7000};

static hal_status_t cmd(const char *text) {
    return ex_at_cmd(text, NULL, 0, BLE_CMD_TIMEOUT_MS);
}

hal_status_t hal_ble_init(const char *device_name) {
    char text[40];
    hal_status_t s;
    if (g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    if (device_name != NULL && (strlen(device_name) > 12u || strpbrk(device_name, "\r\n") != NULL)) {
        return HAL_ERR_INVALID_ARG; // The module keeps at most twelve characters of name.
    }
    s = ex_at_open();
    if (s != HAL_OK) {
        return s;
    }
    ex_pin_input(EX_MODULE_STATE_PIN);
    if (device_name != NULL) {
        snprintf(text, sizeof text, "AT+NAME%s", device_name);
        s = cmd(text);
        if (s != HAL_OK) {
            ex_at_close();
            return s;
        }
    }
    g_init = true;
    return HAL_OK;
}

hal_status_t hal_ble_deinit(void) {
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    if (g_adv) {
        (void)hal_ble_stop_advertising();
    }
    g_init = false;
    ex_at_close();
    return HAL_OK;
}

hal_status_t hal_ble_start_advertising(const hal_ble_adv_params_t *params) {
    char text[24];
    unsigned digit = 0;
    hal_status_t s;
    if (params == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    if (params->manuf_data_len > 0u) {
        return HAL_ERR_NOT_SUPPORTED; // The advertising packet of the module cannot be changed.
    }
    while (digit < 15u && g_adv_table[digit] < params->interval_ms) {
        digit++;
    }
    snprintf(text, sizeof text, "AT+ADVI%X", digit);
    s = cmd(text);
    if (s == HAL_OK) {
        s = cmd(params->connectable ? "AT+ADTY0" : "AT+ADTY3"); // 0: connectable, 3: broadcast only.
    }
    if (s == HAL_OK) {
        s = cmd("AT+RESET"); // The module applies the settings and starts advertising when it restarts.
    }
    g_adv = (s == HAL_OK);
    return s;
}

hal_status_t hal_ble_stop_advertising(void) {
    hal_status_t s;
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    s = cmd("AT+SLEEP"); // The module stops advertising and goes to sleep.
    if (s == HAL_OK) {
        g_adv = false;
    }
    return s;
}

hal_status_t hal_ble_disconnect(void) {
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    // The command set of the module drops the link when it receives "AT" while connected. The text goes
    // to the module, not to the peer, and firmware versions differ: check the command reference of the
    // module that the board carries.
    return hal_uart_write(EX_MODULE_UART, "AT", 2u, BLE_CMD_TIMEOUT_MS);
}

hal_status_t hal_ble_get_connected(bool *connected, hal_ble_addr_t *peer_addr) {
    if (connected == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    *connected = ex_pin_read(EX_MODULE_STATE_PIN);
    if (peer_addr != NULL) {
        memset(peer_addr, 0, sizeof *peer_addr); // The module does not report the address of the peer.
    }
    return HAL_OK;
}

hal_status_t hal_ble_add_service(hal_ble_service_t *svc) {
    (void)svc;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_notify(uint16_t char_handle, const void *data, size_t len) {
    (void)char_handle;
    (void)data;
    (void)len;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_scan_start(uint32_t duration_ms, hal_ble_scan_cb_t cb, void *arg) {
    (void)duration_ms;
    (void)cb;
    (void)arg;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_scan_stop(void) {
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_connect(const hal_ble_addr_t *addr, uint32_t timeout_ms) {
    (void)addr;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_set_event_callback(hal_ble_event_cb_t cb, void *arg) {
    (void)cb;
    (void)arg;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_set_write_callback(hal_ble_write_cb_t cb, void *arg) {
    (void)cb;
    (void)arg;
    return HAL_ERR_NOT_SUPPORTED;
}

#else

hal_status_t hal_ble_init(const char *device_name) {
    (void)device_name;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_deinit(void) {
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_add_service(hal_ble_service_t *svc) {
    (void)svc;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_start_advertising(const hal_ble_adv_params_t *params) {
    (void)params;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_stop_advertising(void) {
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_notify(uint16_t char_handle, const void *data, size_t len) {
    (void)char_handle;
    (void)data;
    (void)len;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_disconnect(void) {
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_get_connected(bool *connected, hal_ble_addr_t *peer_addr) {
    (void)connected;
    (void)peer_addr;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_scan_start(uint32_t duration_ms, hal_ble_scan_cb_t cb, void *arg) {
    (void)duration_ms;
    (void)cb;
    (void)arg;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_scan_stop(void) {
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_connect(const hal_ble_addr_t *addr, uint32_t timeout_ms) {
    (void)addr;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_set_event_callback(hal_ble_event_cb_t cb, void *arg) {
    (void)cb;
    (void)arg;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_ble_set_write_callback(hal_ble_write_cb_t cb, void *arg) {
    (void)cb;
    (void)arg;
    return HAL_ERR_NOT_SUPPORTED;
}

#endif // HAL_HAS_BLE

#endif // HAL_ENABLE_BLE
