#include "example_at.h"

#if HAL_ENABLE_BT_CLASSIC

// Bluetooth serial port (SPP) of the EX32 family. The EX32 has no Bluetooth radio. A board that needs it
// carries an HC-05 style module on UART EX_MODULE_UART. Such a module is a transparent bridge: once a
// phone or computer connects to it, every byte written to the UART travels over the radio and every byte
// that arrives over the radio comes out of the UART. The link LED output (STATE) of the module is wired
// to the pin EX_MODULE_STATE_PIN and is high while a peer is connected.
//
// The name that the module announces is stored in the module and set once at production with its own
// configuration mode; sending configuration commands from here would put text into the data stream of a
// connected peer. The device name given to hal_bt_spp_init is therefore not used.
//
// Without a module (HAL_HAS_BT_CLASSIC is 0) every function reports HAL_ERR_NOT_SUPPORTED.

#if HAL_HAS_BT_CLASSIC

static bool g_init;

hal_status_t hal_bt_spp_init(const char *device_name) {
    hal_status_t s;
    (void)device_name;
    if (g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    s = ex_at_open(); // The same UART setup as for the command channel of the Wi-Fi module.
    if (s != HAL_OK) {
        return s;
    }
    ex_pin_input(EX_MODULE_STATE_PIN);
    g_init = true;
    return HAL_OK;
}

hal_status_t hal_bt_spp_deinit(void) {
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    ex_at_close();
    g_init = false;
    return HAL_OK;
}

hal_status_t hal_bt_spp_connected(bool *connected) {
    if (connected == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    *connected = ex_pin_read(EX_MODULE_STATE_PIN);
    return HAL_OK;
}

hal_status_t hal_bt_spp_write(const void *data, size_t len, uint32_t timeout_ms) {
    if (data == NULL && len > 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    // Without a peer the module would swallow or reject the bytes: report it instead.
    if (!ex_pin_read(EX_MODULE_STATE_PIN)) {
        return HAL_ERR_INVALID_STATE;
    }
    return hal_uart_write(EX_MODULE_UART, data, len, timeout_ms);
}

hal_status_t hal_bt_spp_read(void *buf, size_t len, size_t *read_len, uint32_t timeout_ms) {
    if ((buf == NULL && len > 0u) || read_len == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    return hal_uart_read(EX_MODULE_UART, buf, len, read_len, timeout_ms);
}

hal_status_t hal_bt_spp_available(size_t *count) {
    if (count == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    return hal_uart_available(EX_MODULE_UART, count);
}

#else

hal_status_t hal_bt_spp_init(const char *device_name) {
    (void)device_name;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_bt_spp_deinit(void) {
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_bt_spp_connected(bool *connected) {
    (void)connected;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_bt_spp_write(const void *data, size_t len, uint32_t timeout_ms) {
    (void)data;
    (void)len;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_bt_spp_read(void *buf, size_t len, size_t *read_len, uint32_t timeout_ms) {
    (void)buf;
    (void)len;
    (void)read_len;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_bt_spp_available(size_t *count) {
    (void)count;
    return HAL_ERR_NOT_SUPPORTED;
}

#endif // HAL_HAS_BT_CLASSIC

#endif // HAL_ENABLE_BT_CLASSIC
