// hfi_ble.c
// Pascal module `hal_ble`: the BLE group of the HAL. A service is declared with a small builder
// (hal_ble_svc_begin, hal_ble_svc_char, hal_ble_svc_commit) and then it is a number. The events, the writes of the
// remote device and the scan results are queued while BLE is up; the program reads them one entry at a time.
#include "hfi.h"

#if HFI_WITH_BLE

#define SVC_MAX        4
#define SVC_CHARS      8
#define WRITE_DATA_MAX 244
#define ADV_MAX        HAL_BLE_ADV_DATA_MAX

typedef struct {
    uint16_t handle;
    uint16_t len;
    uint8_t data[WRITE_DATA_MAX];
} ble_write_t;

typedef struct {
    int8_t rssi;
    uint8_t addr[HAL_WIFI_MAC_LEN];
    uint8_t is_public;
    uint8_t adv_len;
    uint8_t adv[ADV_MAX];
} ble_scan_t;

typedef struct {
    hal_ble_service_t svc;
    hal_ble_char_t chars[SVC_CHARS];
    bool committed;
} ble_service_t;

static ble_service_t g_service[SVC_MAX];
static ble_service_t *g_building;
static uint8_t g_manuf[HAL_BLE_ADV_DATA_MAX];
static char g_adv_name[HFI_STR_MAX];

HFI_QUEUE(g_events, int32_t, 16);
HFI_QUEUE(g_writes, ble_write_t, 8);
HFI_QUEUE(g_scans, ble_scan_t, 16);

static void event_callback(hal_ble_event_t event, void *arg) {
    (void)arg;
    int32_t e = (int32_t)event;
    hfi_queue_push(&g_events, &e);
}

static void write_callback(uint16_t handle, const uint8_t *data, size_t len, void *arg) {
    (void)arg;
    ble_write_t w;
    w.handle = handle;
    w.len = (uint16_t)len;
    memcpy(w.data, data, len < WRITE_DATA_MAX ? len : WRITE_DATA_MAX);
    hfi_queue_push(&g_writes, &w);
}

static void scan_callback(const hal_ble_scan_result_t *r, void *arg) {
    (void)arg;
    ble_scan_t s;
    memset(&s, 0, sizeof s);
    s.rssi = r->rssi_dbm;
    memcpy(s.addr, r->addr.addr, sizeof s.addr);
    s.is_public = r->addr.is_public;
    s.adv_len = r->adv_data_len > ADV_MAX ? ADV_MAX : r->adv_data_len;
    memcpy(s.adv, r->adv_data, s.adv_len);
    hfi_queue_push(&g_scans, &s);
}

static hal_status_t begin_service(hal_ble_uuid_t uuid, int32_t result_addr, vm_thread_t **thread) {
    (void)thread;
    pas_ext_put_int(result_addr, 0);
    if (g_building != NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    for (int i = 0; i < SVC_MAX; i++) {
        if (!g_service[i].committed) {
            memset(&g_service[i], 0, sizeof g_service[i]);
            g_service[i].svc.uuid = uuid;
            g_service[i].svc.chars = g_service[i].chars;
            g_building = &g_service[i];
            pas_ext_put_int(result_addr, i + 1);
            return HAL_OK;
        }
    }
    return HAL_ERR_NO_MEM;
}

static hal_status_t add_char(hal_ble_uuid_t uuid, int32_t props, int32_t max_len) {
    if (g_building == NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    const int32_t all_props = HAL_BLE_PROP_READ | HAL_BLE_PROP_WRITE | HAL_BLE_PROP_WRITE_NO_RSP | HAL_BLE_PROP_NOTIFY |
                              HAL_BLE_PROP_INDICATE;
    if (props < 0 || (props & ~all_props) != 0) {
        return HAL_ERR_INVALID_ARG;
    }
    if (g_building->svc.char_count >= SVC_CHARS || max_len < 0) {
        return HAL_ERR_NO_MEM;
    }
    hal_ble_char_t *c = &g_building->chars[g_building->svc.char_count++];
    c->uuid = uuid;
    c->props = (hal_ble_char_prop_t)props;
    c->max_len = (size_t)max_len;
    return HAL_OK;
}

// function hal_ble_init(var name: char; n: integer): integer
HFI_FN(hal_ble_init) {
    HFI_I(n);
    HFI_I(name_a);
    char name[HFI_STR_MAX];
    HFI_TRY(hfi_get_string(name_a, n, name, sizeof name));
    hal_status_t st = hal_ble_init(name);
    if (st == HAL_OK) {
        hfi_queue_clear(&g_events);
        hfi_queue_clear(&g_writes);
        hfi_queue_clear(&g_scans);
        hal_ble_set_event_callback(event_callback, NULL);
        hal_ble_set_write_callback(write_callback, NULL);
    }
    hfi_ret(thread, st);
}

// function hal_ble_deinit: integer
HFI_FN(hal_ble_deinit) {
    hal_status_t st = hal_ble_deinit();
    for (int i = 0; i < SVC_MAX; i++) {
        g_service[i].committed = false;
    }
    g_building = NULL;
    hfi_ret(thread, st);
}

// function hal_ble_svc_begin(uuid16: integer; var svc: integer): integer
HFI_FN(hal_ble_svc_begin) {
    HFI_I(svc_a);
    HFI_I(uuid);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (uuid < 0 || uuid > UINT16_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, begin_service(hal_ble_uuid16((uint16_t)uuid), svc_a, thread));
}

// function hal_ble_svc_begin128(var uuid: char; var svc: integer): integer
HFI_FN(hal_ble_svc_begin128) {
    HFI_I(svc_a);
    HFI_I(uuid_a);
    hal_ble_uuid_t u;
    memset(&u, 0, sizeof u);
    u.kind = HAL_BLE_UUID128;
    HFI_TRY(hfi_get_bytes(uuid_a, 16, u.value.u128));
    hfi_ret(thread, begin_service(u, svc_a, thread));
}

// function hal_ble_svc_char(uuid16, props, max_len: integer): integer
HFI_FN(hal_ble_svc_char) {
    HFI_I(max_len);
    HFI_I(props);
    HFI_I(uuid);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (uuid < 0 || uuid > UINT16_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, add_char(hal_ble_uuid16((uint16_t)uuid), props, max_len));
}

// function hal_ble_svc_char128(var uuid: char; props, max_len: integer): integer
HFI_FN(hal_ble_svc_char128) {
    HFI_I(max_len);
    HFI_I(props);
    HFI_I(uuid_a);
    hal_ble_uuid_t u;
    memset(&u, 0, sizeof u);
    u.kind = HAL_BLE_UUID128;
    HFI_TRY(hfi_get_bytes(uuid_a, 16, u.value.u128));
    hfi_ret(thread, add_char(u, props, max_len));
}

// function hal_ble_svc_commit: integer
HFI_FN(hal_ble_svc_commit) {
    if (g_building == NULL) {
        hfi_ret(thread, HAL_ERR_INVALID_STATE);
        return;
    }
    hal_status_t st = hal_ble_add_service(&g_building->svc);
    g_building->committed = (st == HAL_OK);
    g_building = NULL;
    hfi_ret(thread, st);
}

// function hal_ble_char_handle(svc, index: integer): integer
HFI_FN(hal_ble_char_handle) {
    HFI_I(index);
    HFI_I(svc);
    int32_t h = -1;
    if (svc >= 1 && svc <= SVC_MAX && g_service[svc - 1].committed && index >= 0 &&
        (size_t)index < g_service[svc - 1].svc.char_count) {
        h = g_service[svc - 1].chars[index].handle;
    }
    pas_push_int(thread, h);
}

// function hal_ble_start_advertising(var name: char; name_n: integer; interval_ms: uint32; connectable: boolean;
//                                    var manuf: char; manuf_n: integer): integer
HFI_FN(hal_ble_start_advertising) {
    HFI_I(manuf_n);
    HFI_I(manuf_a);
    HFI_B(connectable);
    HFI_U(interval);
    HFI_I(name_n);
    HFI_I(name_a);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (manuf_n < 0 || manuf_n > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    if (manuf_n < 0 || manuf_n > HAL_BLE_ADV_DATA_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    HFI_TRY(hfi_get_string(name_a, name_n, g_adv_name, sizeof g_adv_name));
    HFI_TRY(hfi_get_bytes(manuf_a, manuf_n, g_manuf));
    hal_ble_adv_params_t p = {.name = name_n > 0 ? g_adv_name : NULL,
                              .interval_ms = interval,
                              .connectable = connectable,
                              .manuf_data = manuf_n > 0 ? g_manuf : NULL,
                              .manuf_data_len = (uint8_t)manuf_n};
    hfi_ret(thread, hal_ble_start_advertising(&p));
}

// function hal_ble_stop_advertising: integer
HFI_FN(hal_ble_stop_advertising) {
    hfi_ret(thread, hal_ble_stop_advertising());
}

// function hal_ble_notify(handle: integer; var data: char; n: integer): integer
HFI_FN(hal_ble_notify) {
    HFI_I(n);
    HFI_I(data);
    HFI_I(handle);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (handle < 0 || handle > UINT16_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    uint8_t buf[HFI_BUF_MAX];
    HFI_TRY(hfi_get_bytes(data, n, buf));
    hfi_ret(thread, hal_ble_notify((uint16_t)handle, buf, (size_t)n));
}

// function hal_ble_disconnect: integer
HFI_FN(hal_ble_disconnect) {
    hfi_ret(thread, hal_ble_disconnect());
}

// function hal_ble_get_connected(var connected: boolean; var peer: char; var is_public: boolean): integer
HFI_FN(hal_ble_get_connected) {
    HFI_I(public_a);
    HFI_I(peer_a);
    HFI_I(connected_a);
    bool connected = false;
    hal_ble_addr_t addr;
    memset(&addr, 0, sizeof addr);
    hal_status_t st = hal_ble_get_connected(&connected, &addr);
    hfi_put_bool(connected_a, connected);
    HFI_TRY(hfi_put_bytes(peer_a, HAL_WIFI_MAC_LEN, addr.addr));
    hfi_put_bool(public_a, addr.is_public);
    hfi_ret(thread, st);
}

// function hal_ble_scan_start(duration_ms: uint32): integer
HFI_FN(hal_ble_scan_start) {
    HFI_U(duration);
    hfi_queue_clear(&g_scans);
    hfi_ret(thread, hal_ble_scan_start(duration, scan_callback, NULL));
}

// function hal_ble_scan_stop: integer
HFI_FN(hal_ble_scan_stop) {
    hfi_ret(thread, hal_ble_scan_stop());
}

// function hal_ble_scan_next(var rssi_dbm: integer; var addr: char; var is_public: boolean; var adv: char; cap:
//                            integer; var adv_len: integer): boolean
HFI_FN(hal_ble_scan_next) {
    HFI_I(len_a);
    HFI_I(cap);
    HFI_I(adv_a);
    HFI_I(public_a);
    HFI_I(addr_a);
    HFI_I(rssi_a);
    ble_scan_t s;
    bool got = hfi_queue_pop(&g_scans, &s);
    if (got) {
        pas_ext_put_int(rssi_a, s.rssi);
        HFI_TRY(hfi_put_bytes(addr_a, HAL_WIFI_MAC_LEN, s.addr));
        hfi_put_bool(public_a, s.is_public);
        HFI_TRY(hfi_put_bytes(adv_a, cap < s.adv_len ? (cap < 0 ? 0 : cap) : s.adv_len, s.adv));
        pas_ext_put_int(len_a, s.adv_len);
    }
    pas_push_bool(thread, got);
}

// function hal_ble_connect(var addr: char; is_public: boolean; timeout_ms: uint32): integer
HFI_FN(hal_ble_connect) {
    HFI_U(timeout);
    HFI_B(is_public);
    HFI_I(addr_a);
    hal_ble_addr_t addr;
    memset(&addr, 0, sizeof addr);
    HFI_TRY(hfi_get_bytes(addr_a, HAL_WIFI_MAC_LEN, addr.addr));
    addr.is_public = is_public;
    hfi_ret(thread, hal_ble_connect(&addr, timeout));
}

// function hal_ble_event_next(var event: integer): boolean
HFI_FN(hal_ble_event_next) {
    HFI_I(event_a);
    int32_t e = 0;
    bool got = hfi_queue_pop(&g_events, &e);
    if (got) {
        pas_ext_put_int(event_a, e);
    }
    pas_push_bool(thread, got);
}

// function hal_ble_write_next(var handle: integer; var data: char; cap: integer; var len: integer): boolean
HFI_FN(hal_ble_write_next) {
    HFI_I(len_a);
    HFI_I(cap);
    HFI_I(data_a);
    HFI_I(handle_a);
    ble_write_t w;
    bool got = hfi_queue_pop(&g_writes, &w);
    if (got) {
        int32_t stored = w.len > WRITE_DATA_MAX ? WRITE_DATA_MAX : w.len;
        pas_ext_put_int(handle_a, w.handle);
        HFI_TRY(hfi_put_bytes(data_a, cap < stored ? (cap < 0 ? 0 : cap) : stored, w.data));
        pas_ext_put_int(len_a, w.len);
    }
    pas_push_bool(thread, got);
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_ble", hal_ble_init, "function hal_ble_init(var name: char; n: integer): integer"),
    HFI_E("hal_ble", hal_ble_deinit, "function hal_ble_deinit: integer"),
    HFI_E("hal_ble", hal_ble_svc_begin, "function hal_ble_svc_begin(uuid16: integer; var svc: integer): integer"),
    HFI_E("hal_ble", hal_ble_svc_begin128, "function hal_ble_svc_begin128(var uuid: char; var svc: integer): integer"),
    HFI_E("hal_ble", hal_ble_svc_char, "function hal_ble_svc_char(uuid16, props, max_len: integer): integer"),
    HFI_E("hal_ble", hal_ble_svc_char128,
          "function hal_ble_svc_char128(var uuid: char; props, max_len: integer): integer"),
    HFI_E("hal_ble", hal_ble_svc_commit, "function hal_ble_svc_commit: integer"),
    HFI_E("hal_ble", hal_ble_char_handle, "function hal_ble_char_handle(svc, index: integer): integer"),
    HFI_E("hal_ble", hal_ble_start_advertising,
          "function hal_ble_start_advertising(var name: char; name_n: integer; interval_ms: uint32; connectable: "
          "boolean; var manuf: char; manuf_n: integer): integer"),
    HFI_E("hal_ble", hal_ble_stop_advertising, "function hal_ble_stop_advertising: integer"),
    HFI_E("hal_ble", hal_ble_notify, "function hal_ble_notify(handle: integer; var data: char; n: integer): integer"),
    HFI_E("hal_ble", hal_ble_disconnect, "function hal_ble_disconnect: integer"),
    HFI_E("hal_ble", hal_ble_get_connected,
          "function hal_ble_get_connected(var connected: boolean; var peer: char; var is_public: boolean): integer"),
    HFI_E("hal_ble", hal_ble_scan_start, "function hal_ble_scan_start(duration_ms: uint32): integer"),
    HFI_E("hal_ble", hal_ble_scan_stop, "function hal_ble_scan_stop: integer"),
    HFI_E("hal_ble", hal_ble_scan_next,
          "function hal_ble_scan_next(var rssi_dbm: integer; var addr: char; var is_public: boolean; var adv: char; "
          "cap: integer; var adv_len: integer): boolean"),
    HFI_E("hal_ble", hal_ble_connect,
          "function hal_ble_connect(var addr: char; is_public: boolean; timeout_ms: uint32): integer"),
    HFI_E("hal_ble", hal_ble_event_next, "function hal_ble_event_next(var event: integer): boolean"),
    HFI_E("hal_ble", hal_ble_write_next,
          "function hal_ble_write_next(var handle: integer; var data: char; cap: integer; var len: integer): boolean"),
};

void hfi_register_ble(void) {
    HFI_REGISTER(k_entries);
}

#endif
