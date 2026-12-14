// hfi_dma.c
// Pascal module `hal_dma`: the memory-to-memory DMA of the HAL. The Pascal memory is not the memory that the DMA
// engine sees, so the data goes through staging buffers of the adapter. An asynchronous copy is polled.
#include "hfi.h"

#if HFI_WITH_DMA

typedef enum { ASYNC_IDLE, ASYNC_PENDING, ASYNC_DONE } async_state_t;

static uint8_t g_src[HFI_BUF_MAX];
static uint8_t g_dst[HFI_BUF_MAX];
static volatile int g_state;
static volatile hal_status_t g_result;

static void async_done(hal_status_t status, void *arg) {
    (void)arg;
    g_result = status;
    __atomic_store_n(&g_state, ASYNC_DONE, __ATOMIC_SEQ_CST);
}

// function hal_dma_memcpy(var dst: char; var src: char; n: integer; timeout_ms: uint32): integer
HFI_FN(hal_dma_memcpy) {
    HFI_U(timeout);
    HFI_I(n);
    HFI_I(src);
    HFI_I(dst);
    uint8_t in[HFI_BUF_MAX] = {0};
    uint8_t out[HFI_BUF_MAX] = {0};
    HFI_TRY(hfi_get_bytes(src, n, in));
    hal_status_t st = hal_dma_memcpy(out, in, (size_t)n, timeout);
    HFI_TRY(hfi_put_bytes(dst, n, out));
    hfi_ret(thread, st);
}

// function hal_dma_memcpy_async(var src: char; n: integer): integer
HFI_FN(hal_dma_memcpy_async) {
    HFI_I(n);
    HFI_I(src);
    if (__atomic_load_n(&g_state, __ATOMIC_SEQ_CST) == ASYNC_PENDING) {
        hfi_ret(thread, HAL_ERR_BUSY);
        return;
    }
    HFI_TRY(hfi_get_bytes(src, n, g_src));
    __atomic_store_n(&g_state, ASYNC_PENDING, __ATOMIC_SEQ_CST);
    hal_status_t st = hal_dma_memcpy_async(g_dst, g_src, (size_t)n, async_done, NULL);
    if (st != HAL_OK) {
        __atomic_store_n(&g_state, ASYNC_IDLE, __ATOMIC_SEQ_CST);
    }
    hfi_ret(thread, st);
}

// function hal_dma_async_status: integer
HFI_FN(hal_dma_async_status) {
    int state = __atomic_load_n(&g_state, __ATOMIC_SEQ_CST);
    hfi_ret(thread, state == ASYNC_PENDING ? HAL_ERR_BUSY : (state == ASYNC_DONE ? g_result : HAL_ERR_INVALID_STATE));
}

// function hal_dma_async_fetch(var dst: char; n: integer): integer
HFI_FN(hal_dma_async_fetch) {
    HFI_I(n);
    HFI_I(dst);
    if (__atomic_load_n(&g_state, __ATOMIC_SEQ_CST) != ASYNC_DONE) {
        hfi_ret(thread, HAL_ERR_INVALID_STATE);
        return;
    }
    HFI_TRY(hfi_put_bytes(dst, n, g_dst));
    __atomic_store_n(&g_state, ASYNC_IDLE, __ATOMIC_SEQ_CST);
    hfi_ret(thread, g_result);
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_dma", hal_dma_memcpy,
          "function hal_dma_memcpy(var dst: char; var src: char; n: integer; timeout_ms: uint32): integer"),
    HFI_E("hal_dma", hal_dma_memcpy_async, "function hal_dma_memcpy_async(var src: char; n: integer): integer"),
    HFI_E("hal_dma", hal_dma_async_status, "function hal_dma_async_status: integer"),
    HFI_E("hal_dma", hal_dma_async_fetch, "function hal_dma_async_fetch(var dst: char; n: integer): integer"),
};

void hfi_register_dma(void) {
    HFI_REGISTER(k_entries);
}

#endif
