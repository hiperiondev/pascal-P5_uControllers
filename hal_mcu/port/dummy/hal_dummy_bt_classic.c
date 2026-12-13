#include "dummy_common.h"
#include "hal_dummy.h"

#include <stdio.h>
#include <stdlib.h>

#if HAL_ENABLE_BT_CLASSIC

// Simulated Bluetooth classic radio with the Serial Port Profile (SPP). The paired host is virtual.
//  - HAL_DUMMY_BT_SPP=echo (default): about 500 ms after hal_bt_spp_init a host connects and echoes every
//    byte that the application writes. Bytes written are therefore read back by hal_bt_spp_read.
//  - HAL_DUMMY_BT_SPP=none: no host connects by itself. The test code decides with hal_dummy_bt_spp_sim_*:
//    hal_dummy_bt_spp_sim_connect opens the link, hal_dummy_bt_spp_sim_send gives the application bytes to
//    read and hal_dummy_bt_spp_sim_recv takes what the application has written.
// Both buffers hold 4096 bytes. A write waits (up to its timeout) for the link and for space in the buffer.

#define BT_BUF_BYTES  4096u
#define BT_NAME_MAX   31u
#define BT_CONNECT_MS 500u

typedef struct {
    uint8_t data[BT_BUF_BYTES];
    size_t head;
    size_t count;
} bt_ring_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cond;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static bool g_init;
static bool g_connected;
static bool g_echo;
static bool g_echo_pending;
static bool g_quit;
static bool g_thread_live;
static pthread_t g_thread;
static char g_name[BT_NAME_MAX + 1];
static bt_ring_t g_rx; // Bytes for the application.
static bt_ring_t g_tx; // Bytes from the application to the virtual host (only without echo).

static void module_init(void) {
    dummy_cond_init(&g_cond);
}

static size_t ring_put(bt_ring_t *r, const uint8_t *p, size_t len) {
    size_t room = BT_BUF_BYTES - r->count;
    size_t n = (len < room) ? len : room;
    for (size_t i = 0; i < n; i++) {
        r->data[(r->head + r->count + i) % BT_BUF_BYTES] = p[i];
    }
    r->count += n;
    return n;
}

static size_t ring_get(bt_ring_t *r, uint8_t *p, size_t len) {
    size_t n = (len < r->count) ? len : r->count;
    for (size_t i = 0; i < n; i++) {
        p[i] = r->data[(r->head + i) % BT_BUF_BYTES];
    }
    r->head = (r->head + n) % BT_BUF_BYTES;
    r->count -= n;
    return n;
}

static void ring_clear(bt_ring_t *r) {
    r->head = 0;
    r->count = 0;
}

static void *connect_thread(void *unused) {
    uint64_t at = dummy_deadline_ms(BT_CONNECT_MS);
    (void)unused;
    pthread_mutex_lock(&g_lock);
    while (!g_quit && g_echo_pending) {
        if (dummy_cond_wait_until(&g_cond, &g_lock, at)) {
            break;
        }
    }
    if (!g_quit && g_echo_pending) {
        g_connected = true;
        DUMMY_TRACE("bt", "SPP host connected");
        pthread_cond_broadcast(&g_cond);
    }
    g_echo_pending = false;
    pthread_mutex_unlock(&g_lock);
    return NULL;
}

hal_status_t hal_bt_spp_init(const char *device_name) {
    const char *mode = getenv("HAL_DUMMY_BT_SPP");
    hal_status_t s = HAL_OK;
    pthread_once(&g_once, module_init);
    if (device_name == NULL || device_name[0] == '\0' || strlen(device_name) > BT_NAME_MAX) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (g_init) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        snprintf(g_name, sizeof g_name, "%s", device_name);
        ring_clear(&g_rx);
        ring_clear(&g_tx);
        g_connected = false;
        g_quit = false;
        g_echo = (mode == NULL || mode[0] == '\0' || strcmp(mode, "echo") == 0);
        g_echo_pending = g_echo;
        g_init = true;
        if (g_echo) {
            if (pthread_create(&g_thread, NULL, connect_thread, NULL) == 0) {
                g_thread_live = true;
            } else {
                g_init = false;
                g_echo_pending = false;
                s = HAL_ERR_NO_MEM;
            }
        }
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_bt_spp_deinit(void) {
    pthread_mutex_lock(&g_lock);
    g_quit = true;
    g_echo_pending = false;
    g_init = false;
    g_connected = false;
    pthread_cond_broadcast(&g_cond);
    if (g_thread_live) {
        pthread_mutex_unlock(&g_lock);
        pthread_join(g_thread, NULL);
        pthread_mutex_lock(&g_lock);
        g_thread_live = false;
    }
    g_quit = false;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_bt_spp_connected(bool *connected) {
    if (connected == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    *connected = g_init && g_connected;
    pthread_mutex_unlock(&g_lock);
    return g_init ? HAL_OK : HAL_ERR_INVALID_STATE;
}

hal_status_t hal_bt_spp_write(const void *data, size_t len, uint32_t timeout_ms) {
    const uint8_t *p = (const uint8_t *)data;
    uint64_t deadline = dummy_deadline_ms(timeout_ms);
    hal_status_t s = HAL_OK;
    if (data == NULL && len > 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        s = HAL_ERR_INVALID_STATE;
    }
    while (s == HAL_OK && len > 0u) {
        bt_ring_t *dst = g_echo ? &g_rx : &g_tx;
        size_t n;
        if (!g_connected || dst->count == BT_BUF_BYTES) {
            // Wait for the link or for the other side to take bytes.
            if (timeout_ms == 0u || dummy_cond_wait_until(&g_cond, &g_lock, deadline)) {
                s = HAL_ERR_TIMEOUT;
            } else if (!g_init) {
                s = HAL_ERR_INVALID_STATE;
            }
            continue;
        }
        n = ring_put(dst, p, len);
        p += n;
        len -= n;
        pthread_cond_broadcast(&g_cond);
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_bt_spp_read(void *buf, size_t len, size_t *read_len, uint32_t timeout_ms) {
    uint64_t deadline = dummy_deadline_ms(timeout_ms);
    hal_status_t s = HAL_OK;
    if ((buf == NULL && len > 0u) || read_len == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    *read_len = 0;
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        s = HAL_ERR_INVALID_STATE;
    } else if (len > 0u) {
        while (g_rx.count == 0u && g_init && timeout_ms > 0u) {
            if (dummy_cond_wait_until(&g_cond, &g_lock, deadline)) {
                break;
            }
        }
        *read_len = ring_get(&g_rx, (uint8_t *)buf, len);
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_bt_spp_available(size_t *count) {
    hal_status_t s = HAL_OK;
    if (count == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    *count = g_rx.count;
    if (!g_init) {
        s = HAL_ERR_INVALID_STATE;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_dummy_bt_spp_sim_connect(bool connected) {
    hal_status_t s = HAL_OK;
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        g_echo_pending = false;
        g_connected = connected;
        if (!connected) {
            ring_clear(&g_rx);
            ring_clear(&g_tx);
        }
        pthread_cond_broadcast(&g_cond);
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_dummy_bt_spp_sim_send(const void *data, size_t len, size_t *stored) {
    size_t n = 0;
    hal_status_t s = HAL_OK;
    if (data == NULL && len > 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_init || !g_connected) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        n = ring_put(&g_rx, (const uint8_t *)data, len);
        pthread_cond_broadcast(&g_cond);
    }
    pthread_mutex_unlock(&g_lock);
    if (stored != NULL) {
        *stored = n;
    }
    return s;
}

hal_status_t hal_dummy_bt_spp_sim_recv(void *buf, size_t len, size_t *read_len) {
    if ((buf == NULL && len > 0u) || read_len == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    *read_len = ring_get(&g_tx, (uint8_t *)buf, len);
    pthread_cond_broadcast(&g_cond);
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

#endif // HAL_ENABLE_BT_CLASSIC
