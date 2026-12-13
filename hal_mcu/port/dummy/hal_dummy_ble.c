#include "dummy_common.h"
#include "hal_dummy.h"

#include <stdio.h>
#include <stdlib.h>

#if HAL_ENABLE_BLE

// Simulated Bluetooth Low Energy radio with a single link (HAL_BLE_MAX_CONN is 1).
//  - Peripheral role: services and characteristics get handles from 0x0010 (a service takes one handle,
//    each characteristic two, plus one more if it can notify). A simulated central device is driven
//    from the application or test code with the hal_dummy_ble_sim_* functions; the notifications that
//    the application sends are delivered to the observer of hal_dummy_ble_sim_set_notify_hook.
//    Advertising stops when a central connects.
//  - Central role: a scan reports a fixed set of simulated advertisers (one every 100 ms) and the
//    connection to any of them succeeds.
// Callbacks run in the context of the calling thread or of the scan thread, never in interrupt context.

#define BLE_FIRST_HANDLE  0x0010u
#define BLE_MAX_SERVICES  4u
#define BLE_MAX_CHARS     16u
#define BLE_NAME_MAX      31u
#define BLE_ADV_FLAGS_LEN 3u
#define BLE_INTERVAL_MIN  20u
#define BLE_INTERVAL_MAX  10240u
#define BLE_SCAN_STEP_MS  100u
#define BLE_CONNECT_MS    100u
#define BLE_NOTIFY_MAX    512u

typedef struct {
    hal_ble_char_t *def;
    uint8_t *value;
    size_t value_len;
    bool subscribed;
} ble_char_t;

typedef struct {
    const char *name;
    uint8_t addr_last;
    int8_t rssi;
    bool with_manuf;
} sim_adv_t;

static const sim_adv_t k_advs[] = {
    {"DummyBeacon", 0x01, -48, false},
    {"DummySensor", 0x02, -62, true},
    {NULL, 0x03, -81, true},
};
#define BLE_ADV_COUNT (sizeof k_advs / sizeof k_advs[0])

typedef enum { BLE_ROLE_NONE, BLE_ROLE_PERIPHERAL, BLE_ROLE_CENTRAL } ble_role_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cond;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;

static bool g_init;
static char g_name[BLE_NAME_MAX + 1];
static size_t g_service_count;
static ble_char_t g_chars[BLE_MAX_CHARS];
static size_t g_char_count;
static uint16_t g_next_handle = BLE_FIRST_HANDLE;
static bool g_advertising;
static bool g_connectable;
static ble_role_t g_link = BLE_ROLE_NONE;
static hal_ble_addr_t g_peer;
static hal_ble_event_cb_t g_event_cb;
static void *g_event_arg;
static hal_ble_write_cb_t g_write_cb;
static void *g_write_arg;
static hal_dummy_ble_notify_hook_t g_notify_hook;
static void *g_notify_arg;

static bool g_scanning;
static bool g_scan_quit;
static bool g_scan_thread_live;
static pthread_t g_scan_thread;
static uint32_t g_scan_ms;
static hal_ble_scan_cb_t g_scan_cb;
static void *g_scan_cb_arg;

static void module_init(void) {
    dummy_cond_init(&g_cond);
}

static void fire_event(hal_ble_event_t ev) {
    hal_ble_event_cb_t cb;
    void *arg;
    pthread_mutex_lock(&g_lock);
    cb = g_event_cb;
    arg = g_event_arg;
    pthread_mutex_unlock(&g_lock);
    DUMMY_TRACE("ble", "event %d", (int)ev);
    if (cb != NULL) {
        cb(ev, arg);
    }
}

static ble_char_t *find_char(uint16_t handle) {
    for (size_t i = 0; i < g_char_count; i++) {
        if (g_chars[i].def->handle == handle) {
            return &g_chars[i];
        }
    }
    return NULL;
}

static void clear_services(void) {
    for (size_t i = 0; i < g_char_count; i++) {
        free(g_chars[i].value);
    }
    memset(g_chars, 0, sizeof g_chars);
    g_char_count = 0;
    g_service_count = 0;
    g_next_handle = BLE_FIRST_HANDLE;
}

// Stops the scan thread and waits for it (unless called from the scan thread itself). The lock must be held;
// it is released while joining.
static void stop_scan_locked(void) {
    if (g_scan_thread_live) {
        g_scan_quit = true;
        pthread_cond_broadcast(&g_cond);
        if (pthread_equal(pthread_self(), g_scan_thread)) {
            // Called from a scan callback: the thread ends by itself and is collected later.
            return;
        }
        pthread_mutex_unlock(&g_lock);
        pthread_join(g_scan_thread, NULL);
        pthread_mutex_lock(&g_lock);
        g_scan_thread_live = false;
        g_scan_quit = false;
    }
    g_scanning = false;
}

static void build_scan_result(size_t i, hal_ble_scan_result_t *r) {
    const sim_adv_t *a = &k_advs[i];
    uint8_t n = 0;
    memset(r, 0, sizeof *r);
    r->addr.addr[0] = 0xC2;
    r->addr.addr[3] = 0xCE;
    r->addr.addr[5] = a->addr_last;
    r->addr.is_public = false;
    r->rssi_dbm = a->rssi;
    r->adv_data[n++] = 2;
    r->adv_data[n++] = 0x01;
    r->adv_data[n++] = 0x06;
    if (a->name != NULL) {
        size_t len = strlen(a->name);
        r->adv_data[n++] = (uint8_t)(len + 1u);
        r->adv_data[n++] = 0x09;
        memcpy(&r->adv_data[n], a->name, len);
        n = (uint8_t)(n + len);
    }
    if (a->with_manuf) {
        r->adv_data[n++] = 4;
        r->adv_data[n++] = 0xFF;
        r->adv_data[n++] = 0xFF;
        r->adv_data[n++] = 0xFF;
        r->adv_data[n++] = a->addr_last;
    }
    r->adv_data_len = n;
}

static void *scan_thread(void *unused) {
    uint64_t end;
    size_t i = 0;
    (void)unused;
    pthread_mutex_lock(&g_lock);
    end = dummy_deadline_ms(g_scan_ms);
    while (!g_scan_quit && dummy_mono_us() < end) {
        hal_ble_scan_cb_t cb = g_scan_cb;
        void *arg = g_scan_cb_arg;
        hal_ble_scan_result_t res;
        if (dummy_cond_wait_until(&g_cond, &g_lock, dummy_mono_us() + (uint64_t)BLE_SCAN_STEP_MS * 1000u) &&
            !g_scan_quit) {
            build_scan_result(i % BLE_ADV_COUNT, &res);
            i++;
            pthread_mutex_unlock(&g_lock);
            if (cb != NULL) {
                cb(&res, arg);
            }
            fire_event(HAL_BLE_EVENT_SCAN_RESULT);
            pthread_mutex_lock(&g_lock);
        }
    }
    g_scanning = false;
    pthread_mutex_unlock(&g_lock);
    fire_event(HAL_BLE_EVENT_SCAN_DONE);
    return NULL;
}

hal_status_t hal_ble_init(const char *device_name) {
    pthread_once(&g_once, module_init);
    if (device_name != NULL && strlen(device_name) > BLE_NAME_MAX) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (g_init) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_STATE;
    }
    snprintf(g_name, sizeof g_name, "%s", (device_name != NULL) ? device_name : "");
    g_init = true;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_ble_deinit(void) {
    pthread_mutex_lock(&g_lock);
    stop_scan_locked();
    clear_services();
    g_init = false;
    g_advertising = false;
    g_link = BLE_ROLE_NONE;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_ble_add_service(hal_ble_service_t *svc) {
    hal_status_t s = HAL_OK;
    if (svc == NULL || (svc->chars == NULL && svc->char_count > 0u)) {
        return HAL_ERR_INVALID_ARG;
    }
    for (size_t i = 0; i < svc->char_count; i++) {
        if (svc->chars[i].max_len == 0u || svc->chars[i].props == 0) {
            return HAL_ERR_INVALID_ARG;
        }
    }
    pthread_mutex_lock(&g_lock);
    if (!g_init || g_advertising || g_link != BLE_ROLE_NONE) {
        s = HAL_ERR_INVALID_STATE;
    } else if (g_service_count >= BLE_MAX_SERVICES || g_char_count + svc->char_count > BLE_MAX_CHARS) {
        s = HAL_ERR_NO_MEM;
    } else {
        size_t first = g_char_count;
        uint16_t handle = g_next_handle;
        handle++; // Service declaration.
        for (size_t i = 0; i < svc->char_count && s == HAL_OK; i++) {
            hal_ble_char_t *def = &svc->chars[i];
            ble_char_t *c = &g_chars[g_char_count];
            c->value = (uint8_t *)calloc(1, def->max_len);
            if (c->value == NULL) {
                s = HAL_ERR_NO_MEM;
                break;
            }
            handle++; // Characteristic declaration.
            def->handle = handle++;
            if ((def->props & (HAL_BLE_PROP_NOTIFY | HAL_BLE_PROP_INDICATE)) != 0) {
                handle++; // Client characteristic configuration descriptor.
            }
            c->def = def;
            c->value_len = 0;
            c->subscribed = false;
            g_char_count++;
        }
        if (s != HAL_OK) {
            for (size_t i = first; i < g_char_count; i++) {
                free(g_chars[i].value);
                memset(&g_chars[i], 0, sizeof g_chars[i]);
            }
            g_char_count = first;
        } else {
            g_next_handle = handle;
            g_service_count++;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_ble_start_advertising(const hal_ble_adv_params_t *params) {
    size_t size = BLE_ADV_FLAGS_LEN;
    hal_status_t s = HAL_OK;
    if (params == NULL || params->interval_ms < BLE_INTERVAL_MIN || params->interval_ms > BLE_INTERVAL_MAX ||
        (params->manuf_data == NULL && params->manuf_data_len > 0u)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (params->name != NULL) {
        size += 2u + strlen(params->name);
    }
    if (params->manuf_data_len > 0u) {
        size += 2u + params->manuf_data_len;
    }
    if (size > HAL_BLE_ADV_DATA_MAX) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        s = HAL_ERR_INVALID_STATE;
    } else if (g_advertising) {
        s = HAL_ERR_BUSY;
    } else if (g_link != BLE_ROLE_NONE) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        g_advertising = true;
        g_connectable = params->connectable;
    }
    pthread_mutex_unlock(&g_lock);
    DUMMY_TRACE("ble", "advertising %s", (s == HAL_OK) ? "on" : "refused");
    return s;
}

hal_status_t hal_ble_stop_advertising(void) {
    hal_status_t s = HAL_OK;
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        s = HAL_ERR_INVALID_STATE;
    }
    g_advertising = false;
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_ble_notify(uint16_t char_handle, const void *data, size_t len) {
    ble_char_t *c;
    hal_dummy_ble_notify_hook_t hook = NULL;
    void *hook_arg = NULL;
    uint8_t copy[BLE_NOTIFY_MAX];
    hal_status_t s = HAL_OK;
    if (data == NULL && len > 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    c = g_init ? find_char(char_handle) : NULL;
    if (!g_init || g_link != BLE_ROLE_PERIPHERAL) {
        s = HAL_ERR_INVALID_STATE;
    } else if (c == NULL) {
        s = HAL_ERR_NOT_FOUND;
    } else if ((c->def->props & (HAL_BLE_PROP_NOTIFY | HAL_BLE_PROP_INDICATE)) == 0) {
        s = HAL_ERR_NOT_SUPPORTED;
    } else if (len > c->def->max_len || len > sizeof copy) {
        s = HAL_ERR_INVALID_ARG;
    } else if (!c->subscribed) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        if (len > 0u) {
            memcpy(c->value, data, len);
            memcpy(copy, data, len);
        }
        c->value_len = len;
        hook = g_notify_hook;
        hook_arg = g_notify_arg;
    }
    pthread_mutex_unlock(&g_lock);
    if (s == HAL_OK && hook != NULL) {
        hook(char_handle, copy, len, hook_arg);
    }
    return s;
}

hal_status_t hal_ble_disconnect(void) {
    bool was;
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_STATE;
    }
    was = (g_link != BLE_ROLE_NONE);
    g_link = BLE_ROLE_NONE;
    for (size_t i = 0; i < g_char_count; i++) {
        g_chars[i].subscribed = false;
    }
    pthread_mutex_unlock(&g_lock);
    if (!was) {
        return HAL_ERR_INVALID_STATE;
    }
    fire_event(HAL_BLE_EVENT_DISCONNECTED);
    return HAL_OK;
}

hal_status_t hal_ble_get_connected(bool *connected, hal_ble_addr_t *peer_addr) {
    if (connected == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    *connected = (g_link != BLE_ROLE_NONE);
    if (*connected && peer_addr != NULL) {
        *peer_addr = g_peer;
    }
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_ble_scan_start(uint32_t duration_ms, hal_ble_scan_cb_t cb, void *arg) {
    hal_status_t s = HAL_OK;
    if (cb == NULL || duration_ms == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        s = HAL_ERR_INVALID_STATE;
    } else if (g_scanning) {
        s = HAL_ERR_BUSY;
    } else {
        // A finished scan leaves a thread that still has to be collected.
        stop_scan_locked();
        g_scanning = true;
        g_scan_ms = duration_ms;
        g_scan_cb = cb;
        g_scan_cb_arg = arg;
        if (pthread_create(&g_scan_thread, NULL, scan_thread, NULL) != 0) {
            g_scanning = false;
            s = HAL_ERR_NO_MEM;
        } else {
            g_scan_thread_live = true;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_ble_scan_stop(void) {
    hal_status_t s = HAL_OK;
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        stop_scan_locked();
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_ble_connect(const hal_ble_addr_t *addr, uint32_t timeout_ms) {
    bool known = false;
    hal_status_t s = HAL_OK;
    if (addr == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    for (size_t i = 0; i < BLE_ADV_COUNT; i++) {
        hal_ble_scan_result_t r;
        build_scan_result(i, &r);
        known =
            known || (memcmp(r.addr.addr, addr->addr, HAL_WIFI_MAC_LEN) == 0 && r.addr.is_public == addr->is_public);
    }
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        s = HAL_ERR_INVALID_STATE;
    } else if (g_link != BLE_ROLE_NONE) {
        s = HAL_ERR_BUSY;
    } else if (!known) {
        s = HAL_ERR_NOT_FOUND;
    } else {
        stop_scan_locked();
    }
    pthread_mutex_unlock(&g_lock);
    if (s != HAL_OK) {
        return s;
    }
    if (timeout_ms < BLE_CONNECT_MS) {
        dummy_sleep_us((uint64_t)timeout_ms * 1000u);
        return HAL_ERR_TIMEOUT;
    }
    dummy_sleep_us((uint64_t)BLE_CONNECT_MS * 1000u);
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        g_link = BLE_ROLE_CENTRAL;
        g_peer = *addr;
        g_advertising = false;
    }
    pthread_mutex_unlock(&g_lock);
    if (s == HAL_OK) {
        fire_event(HAL_BLE_EVENT_CONNECTED);
    }
    return s;
}

hal_status_t hal_ble_set_event_callback(hal_ble_event_cb_t cb, void *arg) {
    pthread_mutex_lock(&g_lock);
    g_event_cb = cb;
    g_event_arg = arg;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_ble_set_write_callback(hal_ble_write_cb_t cb, void *arg) {
    pthread_mutex_lock(&g_lock);
    g_write_cb = cb;
    g_write_arg = arg;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

// ---------------------------------------------------------------------------------------------
// Simulated central device
// ---------------------------------------------------------------------------------------------

hal_status_t hal_dummy_ble_sim_central_connect(void) {
    hal_status_t s = HAL_OK;
    pthread_once(&g_once, module_init);
    pthread_mutex_lock(&g_lock);
    if (!g_init || !g_advertising || !g_connectable) {
        s = HAL_ERR_INVALID_STATE;
    } else if (g_link != BLE_ROLE_NONE) {
        s = HAL_ERR_BUSY;
    } else {
        g_link = BLE_ROLE_PERIPHERAL;
        g_advertising = false;
        memset(&g_peer, 0, sizeof g_peer);
        g_peer.addr[0] = 0x02;
        g_peer.addr[3] = 0xCE;
        g_peer.addr[5] = 0x01;
        g_peer.is_public = false;
    }
    pthread_mutex_unlock(&g_lock);
    if (s == HAL_OK) {
        fire_event(HAL_BLE_EVENT_CONNECTED);
    }
    return s;
}

hal_status_t hal_dummy_ble_sim_central_disconnect(void) {
    hal_status_t s = HAL_OK;
    pthread_mutex_lock(&g_lock);
    if (!g_init || g_link != BLE_ROLE_PERIPHERAL) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        g_link = BLE_ROLE_NONE;
        for (size_t i = 0; i < g_char_count; i++) {
            g_chars[i].subscribed = false;
        }
    }
    pthread_mutex_unlock(&g_lock);
    if (s == HAL_OK) {
        fire_event(HAL_BLE_EVENT_DISCONNECTED);
    }
    return s;
}

hal_status_t hal_dummy_ble_sim_central_write(uint16_t char_handle, const void *data, size_t len) {
    ble_char_t *c;
    hal_ble_write_cb_t cb = NULL;
    void *arg = NULL;
    uint8_t *copy = NULL;
    hal_status_t s = HAL_OK;
    if (data == NULL && len > 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    c = g_init ? find_char(char_handle) : NULL;
    if (!g_init || g_link != BLE_ROLE_PERIPHERAL) {
        s = HAL_ERR_INVALID_STATE;
    } else if (c == NULL) {
        s = HAL_ERR_NOT_FOUND;
    } else if ((c->def->props & (HAL_BLE_PROP_WRITE | HAL_BLE_PROP_WRITE_NO_RSP)) == 0) {
        s = HAL_ERR_NOT_SUPPORTED;
    } else if (len > c->def->max_len) {
        s = HAL_ERR_INVALID_ARG;
    } else {
        copy = (uint8_t *)malloc(len + 1u);
        if (copy == NULL) {
            s = HAL_ERR_NO_MEM;
        } else {
            if (len > 0u) {
                memcpy(copy, data, len);
                memcpy(c->value, data, len);
            }
            c->value_len = len;
            cb = g_write_cb;
            arg = g_write_arg;
        }
    }
    pthread_mutex_unlock(&g_lock);
    if (s == HAL_OK) {
        if (cb != NULL) {
            cb(char_handle, copy, len, arg);
        }
        fire_event(HAL_BLE_EVENT_WRITE);
    }
    free(copy);
    return s;
}

hal_status_t hal_dummy_ble_sim_central_subscribe(uint16_t char_handle, bool enable) {
    ble_char_t *c;
    hal_status_t s = HAL_OK;
    pthread_mutex_lock(&g_lock);
    c = g_init ? find_char(char_handle) : NULL;
    if (!g_init || g_link != BLE_ROLE_PERIPHERAL) {
        s = HAL_ERR_INVALID_STATE;
    } else if (c == NULL) {
        s = HAL_ERR_NOT_FOUND;
    } else if ((c->def->props & (HAL_BLE_PROP_NOTIFY | HAL_BLE_PROP_INDICATE)) == 0) {
        s = HAL_ERR_NOT_SUPPORTED;
    } else {
        c->subscribed = enable;
    }
    pthread_mutex_unlock(&g_lock);
    if (s == HAL_OK) {
        fire_event(HAL_BLE_EVENT_SUBSCRIBE);
    }
    return s;
}

void hal_dummy_ble_sim_set_notify_hook(hal_dummy_ble_notify_hook_t hook, void *arg) {
    pthread_mutex_lock(&g_lock);
    g_notify_hook = hook;
    g_notify_arg = arg;
    pthread_mutex_unlock(&g_lock);
}

#endif // HAL_ENABLE_BLE
