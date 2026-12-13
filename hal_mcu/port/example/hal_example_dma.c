#include "example_common.h"

#if HAL_ENABLE_DMA

// DMA of the EX32 family. The base chip has none (HAL_HAS_DMA is 0): the memory-to-memory copy functions
// report HAL_ERR_NOT_SUPPORTED and the application falls back to memcpy. The branch under HAL_HAS_DMA
// shows a chip with one memory-to-memory channel that moves 32-bit words. Addresses and length must be
// multiples of 4, and the source and destination blocks must not overlap.
//
// Peripheral DMA (UART, SPI, ADC) is not part of the HAL contract; a port may still use this controller
// internally to speed those drivers up.

#if HAL_HAS_DMA

#define DMA_CTRL_START  (1u << 0)
#define DMA_CTRL_IRQ    (1u << 1)
#define DMA_STATUS_BUSY (1u << 0)
#define DMA_STATUS_DONE (1u << 1)

static volatile bool g_async;
static hal_xfer_cb_t g_cb;
static void *g_cb_arg;

static hal_status_t check(const void *dst, const void *src, size_t len) {
    uintptr_t d = (uintptr_t)dst;
    uintptr_t s = (uintptr_t)src;
    if (dst == NULL || src == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (((d | s | len) & 3u) != 0u) {
        return HAL_ERR_ALIGN;
    }
    if (d < s + len && s < d + len) {
        return HAL_ERR_INVALID_ARG; // Overlapping blocks: the result of a block copy would be undefined.
    }
    return HAL_OK;
}

static void start(void *dst, const void *src, size_t len, bool irq) {
    EX_DMA->SRC = (uint32_t)(uintptr_t)src;
    EX_DMA->DST = (uint32_t)(uintptr_t)dst;
    EX_DMA->LEN = (uint32_t)(len / 4u);
    EX_DMA->STATUS = DMA_STATUS_DONE; // Clear a stale completion flag.
    EX_DMA->CTRL = DMA_CTRL_START | (irq ? DMA_CTRL_IRQ : 0u);
}

hal_status_t hal_dma_memcpy(void *dst, const void *src, size_t len, uint32_t timeout_ms) {
    hal_status_t s = check(dst, src, len);
    uint32_t state;
    if (s != HAL_OK || len == 0u) {
        return s;
    }
    state = ex_irq_save();
    if ((EX_DMA->STATUS & DMA_STATUS_BUSY) != 0u || g_async) {
        ex_irq_restore(state);
        return HAL_ERR_BUSY;
    }
    start(dst, src, len, false);
    ex_irq_restore(state);
    s = ex_wait_reg(&EX_DMA->STATUS, DMA_STATUS_DONE, DMA_STATUS_DONE, timeout_ms * 1000u);
    EX_DMA->STATUS = DMA_STATUS_DONE;
    return s;
}

hal_status_t hal_dma_memcpy_async(void *dst, const void *src, size_t len, hal_xfer_cb_t cb, void *arg) {
    hal_status_t s = check(dst, src, len);
    uint32_t state;
    if (s != HAL_OK) {
        return s;
    }
    if (len == 0u) {
        if (cb != NULL) {
            cb(HAL_OK, arg);
        }
        return HAL_OK;
    }
    state = ex_irq_save();
    if ((EX_DMA->STATUS & DMA_STATUS_BUSY) != 0u || g_async) {
        ex_irq_restore(state);
        return HAL_ERR_BUSY;
    }
    g_cb = cb;
    g_cb_arg = arg;
    g_async = true;
    ex_nvic_enable(EX_IRQ_DMA);
    start(dst, src, len, true);
    ex_irq_restore(state);
    return HAL_OK;
}

void DMA_IRQHandler(void) {
    hal_xfer_cb_t cb = g_cb;
    void *arg = g_cb_arg;
    EX_DMA->STATUS = DMA_STATUS_DONE;
    if (!g_async) {
        return; // A blocking copy is polling the flag itself.
    }
    g_async = false;
    ex_nvic_disable(EX_IRQ_DMA);
    if (cb != NULL) {
        cb(HAL_OK, arg);
    }
}

#else

hal_status_t hal_dma_memcpy(void *dst, const void *src, size_t len, uint32_t timeout_ms) {
    (void)dst;
    (void)src;
    (void)len;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_dma_memcpy_async(void *dst, const void *src, size_t len, hal_xfer_cb_t cb, void *arg) {
    (void)dst;
    (void)src;
    (void)len;
    (void)cb;
    (void)arg;
    return HAL_ERR_NOT_SUPPORTED;
}

#endif // HAL_HAS_DMA

#endif // HAL_ENABLE_DMA
