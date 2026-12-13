#include "dummy_common.h"
#include "dummy_chan.h"
#include "hal_dummy.h"

#include <stdlib.h>

#if HAL_ENABLE_USB_CDC

// Simulated USB CDC device. The "host" side is a byte channel: by default a pseudo terminal whose
// path is printed on the standard error (open it with any terminal program), or the standard streams,
// a loop back, or a host device chosen with HAL_DUMMY_USB_CDC. The host counts as connected while
// something keeps the other end of the channel open.

#define USB_RX_BYTES 4096u

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static dummy_chan_t g_chan;
static bool g_init;

static const char *backend_spec(void) {
    const char *env = getenv("HAL_DUMMY_USB_CDC");
    return (env != NULL && env[0] != '\0') ? env : "pty";
}

hal_status_t hal_usb_cdc_init(void) {
    hal_status_t s = HAL_OK;
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        s = dummy_chan_open(&g_chan, backend_spec(), USB_RX_BYTES, NULL);
        if (s == HAL_OK) {
            g_init = true;
            DUMMY_TRACE("usb", "CDC device up on %s", g_chan.name);
        }
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_usb_cdc_deinit(void) {
    pthread_mutex_lock(&g_lock);
    if (g_init) {
        dummy_chan_close(&g_chan);
        g_init = false;
    }
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_usb_cdc_connected(bool *connected) {
    if (connected == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    *connected = dummy_chan_connected(&g_chan);
    return HAL_OK;
}

hal_status_t hal_usb_cdc_write(const void *data, size_t len, uint32_t timeout_ms) {
    if (data == NULL && len > 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    if (len == 0u) {
        return HAL_OK;
    }
    return dummy_chan_write(&g_chan, data, len, timeout_ms);
}

hal_status_t hal_usb_cdc_read(void *buf, size_t len, size_t *read_len, uint32_t timeout_ms) {
    size_t n;
    if ((buf == NULL && len > 0u) || read_len == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    n = (len == 0u) ? 0u : dummy_chan_read(&g_chan, buf, len, timeout_ms);
    *read_len = n;
    return HAL_OK;
}

hal_status_t hal_usb_cdc_available(size_t *count) {
    if (count == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    *count = dummy_chan_available(&g_chan);
    return HAL_OK;
}

hal_status_t hal_dummy_usb_cdc_inject(const void *data, size_t len, size_t *stored) {
    size_t n;
    if (data == NULL && len > 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    n = (len == 0u) ? 0u : dummy_chan_inject(&g_chan, data, len);
    if (stored != NULL) {
        *stored = n;
    }
    return HAL_OK;
}

#endif // HAL_ENABLE_USB_CDC
