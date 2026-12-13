#include "example_common.h"

#if HAL_ENABLE_USB_CDC

// USB CDC serial port of the EX32 family. The base chip has no USB device (HAL_HAS_USB_CDC is 0), so the
// functions report HAL_ERR_NOT_SUPPORTED. The branch under HAL_HAS_USB_CDC shows a chip whose USB device
// handles enumeration in hardware and exposes two byte-wide endpoints; the port only moves bytes.
//
// Received bytes are collected by the interrupt handler into a ring buffer, so that the application can
// read at its own pace and hal_usb_cdc_available can tell how many bytes wait. Transmission is polled.
// "Connected" means that the host has configured the device and opened the port (DTR is set), which is
// what a program on the host needs before it can see the data.

#if HAL_HAS_USB_CDC

#define USB_CTRL_ATTACH       (1u << 0)
#define USB_STATUS_CONFIGURED (1u << 0)
#define USB_STATUS_DTR        (1u << 1)
#define USB_STATUS_IN_ROOM    (1u << 2)
#define USB_STATUS_OUT_DATA   (1u << 3)
#define USB_RX_RING           512u

static uint8_t g_ring[USB_RX_RING];
static volatile size_t g_head;
static volatile size_t g_tail;
static bool g_init;

static bool is_connected(void) {
    uint32_t want = USB_STATUS_CONFIGURED | USB_STATUS_DTR;
    return (EX_USB->STATUS & want) == want;
}

static size_t ring_count(void) {
    return (g_head + USB_RX_RING - g_tail) % USB_RX_RING;
}

hal_status_t hal_usb_cdc_init(void) {
    if (g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    g_head = 0;
    g_tail = 0;
    ex_nvic_enable(EX_IRQ_USB);
    EX_USB->CTRL = USB_CTRL_ATTACH;
    g_init = true;
    return HAL_OK;
}

hal_status_t hal_usb_cdc_deinit(void) {
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    ex_nvic_disable(EX_IRQ_USB);
    EX_USB->CTRL = 0; // Detach: the host sees the device disappear.
    g_init = false;
    return HAL_OK;
}

hal_status_t hal_usb_cdc_connected(bool *connected) {
    if (connected == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    *connected = is_connected();
    return HAL_OK;
}

hal_status_t hal_usb_cdc_write(const void *data, size_t len, uint32_t timeout_ms) {
    const uint8_t *in = (const uint8_t *)data;
    uint64_t end;
    if (data == NULL && len > 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    end = ex_time_us() + (uint64_t)timeout_ms * 1000u;
    for (size_t i = 0; i < len; i++) {
        // The port waits for room, and gives up when the host goes away or the time is over.
        while ((EX_USB->STATUS & USB_STATUS_IN_ROOM) == 0u) {
            if (!is_connected()) {
                return HAL_ERR_IO;
            }
            if (ex_time_us() >= end) {
                return HAL_ERR_TIMEOUT;
            }
        }
        EX_USB->IN = in[i];
    }
    return HAL_OK;
}

hal_status_t hal_usb_cdc_read(void *buf, size_t len, size_t *read_len, uint32_t timeout_ms) {
    uint8_t *out = (uint8_t *)buf;
    size_t n = 0;
    uint64_t end;
    if ((buf == NULL && len > 0u) || read_len == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    end = ex_time_us() + (uint64_t)timeout_ms * 1000u;
    // Wait for at least one byte, then return what is there without waiting for the rest.
    while (ring_count() == 0u && len > 0u) {
        if (ex_time_us() >= end) {
            *read_len = 0;
            return HAL_ERR_TIMEOUT;
        }
    }
    while (n < len && g_tail != g_head) {
        out[n++] = g_ring[g_tail];
        g_tail = (g_tail + 1u) % USB_RX_RING;
    }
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
    *count = ring_count();
    return HAL_OK;
}

// Moves the bytes of the OUT endpoint into the ring. Bytes that do not fit are dropped: the host has no
// flow control on a CDC port that nobody reads.
void USB_IRQHandler(void) {
    while ((EX_USB->STATUS & USB_STATUS_OUT_DATA) != 0u) {
        uint8_t b = (uint8_t)EX_USB->OUT;
        size_t next = (g_head + 1u) % USB_RX_RING;
        if (next != g_tail) {
            g_ring[g_head] = b;
            g_head = next;
        }
    }
}

#else

hal_status_t hal_usb_cdc_init(void) {
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_usb_cdc_deinit(void) {
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_usb_cdc_connected(bool *connected) {
    (void)connected;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_usb_cdc_write(const void *data, size_t len, uint32_t timeout_ms) {
    (void)data;
    (void)len;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_usb_cdc_read(void *buf, size_t len, size_t *read_len, uint32_t timeout_ms) {
    (void)buf;
    (void)len;
    (void)read_len;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_usb_cdc_available(size_t *count) {
    (void)count;
    return HAL_ERR_NOT_SUPPORTED;
}

#endif // HAL_HAS_USB_CDC

#endif // HAL_ENABLE_USB_CDC
