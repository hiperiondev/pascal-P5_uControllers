#include "dummy_common.h"
#include "hal_dummy.h"

#include <stdlib.h>

#if HAL_ENABLE_DMA

// Simulated memory-to-memory DMA with one channel. Like most DMA engines it moves 32-bit words:
// source, destination and length must be multiples of four (HAL_ERR_ALIGN otherwise) and the two
// areas must not overlap. A transfer in the background runs on a helper thread and reports its end
// to the callback in the emulated interrupt context.

#define DMA_WORD 4u

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static bool g_busy;

typedef struct {
    void *dst;
    const void *src;
    size_t len;
    hal_xfer_cb_t cb;
    void *arg;
} job_t;

static hal_status_t check(const void *dst, const void *src, size_t len) {
    uintptr_t d = (uintptr_t)dst;
    uintptr_t s = (uintptr_t)src;
    if (len > 0u && (dst == NULL || src == NULL)) {
        return HAL_ERR_INVALID_ARG;
    }
    if ((d % DMA_WORD) != 0u || (s % DMA_WORD) != 0u || (len % DMA_WORD) != 0u) {
        return HAL_ERR_ALIGN;
    }
    if (len > 0u && d < s + len && s < d + len) {
        return HAL_ERR_INVALID_ARG;
    }
    return HAL_OK;
}

static bool claim(void) {
    bool ok;
    pthread_mutex_lock(&g_lock);
    ok = !g_busy;
    g_busy = true;
    pthread_mutex_unlock(&g_lock);
    return ok;
}

static void release(void) {
    pthread_mutex_lock(&g_lock);
    g_busy = false;
    pthread_mutex_unlock(&g_lock);
}

hal_status_t hal_dma_memcpy(void *dst, const void *src, size_t len, uint32_t timeout_ms) {
    hal_status_t s = check(dst, src, len);
    (void)timeout_ms;
    if (s != HAL_OK) {
        return s;
    }
    if (!claim()) {
        return HAL_ERR_BUSY;
    }
    if (len > 0u) {
        memcpy(dst, src, len);
    }
    release();
    return HAL_OK;
}

static void *job_thread(void *p) {
    job_t *job = (job_t *)p;
    if (job->len > 0u) {
        memcpy(job->dst, job->src, job->len);
    }
    release();
    if (job->cb != NULL) {
        dummy_isr_enter();
        job->cb(HAL_OK, job->arg);
        dummy_isr_exit();
    }
    free(job);
    return NULL;
}

hal_status_t hal_dma_memcpy_async(void *dst, const void *src, size_t len, hal_xfer_cb_t cb, void *arg) {
    job_t *job;
    pthread_t th;
    pthread_attr_t attr;
    hal_status_t s = check(dst, src, len);
    if (s != HAL_OK) {
        return s;
    }
    if (cb == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    job = (job_t *)malloc(sizeof *job);
    if (job == NULL) {
        return HAL_ERR_NO_MEM;
    }
    if (!claim()) {
        free(job);
        return HAL_ERR_BUSY;
    }
    job->dst = dst;
    job->src = src;
    job->len = len;
    job->cb = cb;
    job->arg = arg;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&th, &attr, job_thread, job) != 0) {
        pthread_attr_destroy(&attr);
        release();
        free(job);
        return HAL_ERR_NO_MEM;
    }
    pthread_attr_destroy(&attr);
    return HAL_OK;
}

#endif // HAL_ENABLE_DMA
