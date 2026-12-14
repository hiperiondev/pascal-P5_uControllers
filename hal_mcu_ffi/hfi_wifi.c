// hfi_wifi.c
// Pascal module `hal_wifi`: the WiFi group of the HAL. An IPv4 address is one integer (see hfi_ip_pack). The results
// of a scan stay in a table that the program reads by index. The events are queued while the interface is up.
#include "hfi.h"

#if HFI_WITH_WIFI

#define SCAN_MAX    32
#define EVENT_QUEUE 16

static hal_wifi_scan_result_t g_scan[SCAN_MAX];
static size_t g_scan_count;

HFI_QUEUE(g_events, int32_t, EVENT_QUEUE);

static void event_callback(hal_wifi_event_t event, void *arg) {
    (void)arg;
    int32_t e = (int32_t)event;
    hfi_queue_push(&g_events, &e);
}

// Copies at most `cap` characters of a C string into the Pascal memory and stores the length of the string.
static hal_status_t put_text(int32_t addr, int32_t cap, int32_t len_addr, const char *s) {
    int32_t n = (int32_t)strlen(s);
    pas_ext_put_int(len_addr, n);
    return hfi_put_bytes(addr, n < cap ? n : cap, (const uint8_t *)s);
}

// function hal_wifi_init(mode: integer): integer
HFI_FN(hal_wifi_init) {
    HFI_I(mode);
    if (!hfi_enum_fits(mode, HAL_WIFI_MODE_STA_AP)) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_status_t st = hal_wifi_init((hal_wifi_mode_t)mode);
    if (st == HAL_OK) {
        hfi_queue_clear(&g_events);
        hal_wifi_set_event_callback(event_callback, NULL);
    }
    hfi_ret(thread, st);
}

// function hal_wifi_deinit: integer
HFI_FN(hal_wifi_deinit) {
    hfi_ret(thread, hal_wifi_deinit());
}

// function hal_wifi_scan(timeout_ms: uint32; var found: integer): integer
HFI_FN(hal_wifi_scan) {
    HFI_I(found_addr);
    HFI_U(timeout);
    size_t found = 0;
    hal_status_t st = hal_wifi_scan(g_scan, SCAN_MAX, &found, timeout);
    g_scan_count = (st == HAL_OK) ? (found < SCAN_MAX ? found : SCAN_MAX) : 0;
    pas_ext_put_int(found_addr, (int32_t)g_scan_count);
    hfi_ret(thread, st);
}

// function hal_wifi_scan_get(index: integer; var ssid: char; cap: integer; var ssid_len, rssi_dbm, channel,
//                            security: integer; var bssid: char): integer
HFI_FN(hal_wifi_scan_get) {
    HFI_I(bssid_a);
    HFI_I(security_a);
    HFI_I(channel_a);
    HFI_I(rssi_a);
    HFI_I(len_a);
    HFI_I(cap);
    HFI_I(ssid_a);
    HFI_I(index);
    if (index < 0 || (size_t)index >= g_scan_count) {
        hfi_ret(thread, HAL_ERR_NOT_FOUND);
        return;
    }
    const hal_wifi_scan_result_t *r = &g_scan[index];
    HFI_TRY(put_text(ssid_a, cap, len_a, r->ssid));
    pas_ext_put_int(rssi_a, r->rssi_dbm);
    pas_ext_put_int(channel_a, r->channel);
    pas_ext_put_int(security_a, (int32_t)r->security);
    HFI_TRY(hfi_put_bytes(bssid_a, HAL_WIFI_MAC_LEN, r->bssid));
    hfi_ret(thread, HAL_OK);
}

// function hal_wifi_connect(var ssid: char; ssid_n: integer; var password: char; pass_n, channel: integer;
//                           use_static_ip: boolean; ip, gateway, netmask: integer): integer
HFI_FN(hal_wifi_connect) {
    HFI_I(netmask);
    HFI_I(gateway);
    HFI_I(ip);
    HFI_B(use_static);
    HFI_I(channel);
    HFI_I(pass_n);
    HFI_I(pass_a);
    HFI_I(ssid_n);
    HFI_I(ssid_a);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (channel < 0 || channel > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_wifi_sta_config_t cfg;
    memset(&cfg, 0, sizeof cfg);
    if (ssid_n > HAL_WIFI_SSID_MAX || pass_n > HAL_WIFI_PASS_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    HFI_TRY(hfi_get_string(ssid_a, ssid_n, cfg.ssid, sizeof cfg.ssid));
    HFI_TRY(hfi_get_string(pass_a, pass_n, cfg.password, sizeof cfg.password));
    cfg.channel = (uint8_t)channel;
    cfg.use_static_ip = use_static;
    cfg.ip = hfi_ip_unpack(ip);
    cfg.gateway = hfi_ip_unpack(gateway);
    cfg.netmask = hfi_ip_unpack(netmask);
    hfi_ret(thread, hal_wifi_connect(&cfg));
}

// function hal_wifi_disconnect: integer
HFI_FN(hal_wifi_disconnect) {
    hfi_ret(thread, hal_wifi_disconnect());
}

// function hal_wifi_start_ap(var ssid: char; ssid_n: integer; var password: char; pass_n, security, channel,
//                            max_clients: integer; hidden: boolean; ip: integer): integer
HFI_FN(hal_wifi_start_ap) {
    HFI_I(ip);
    HFI_B(hidden);
    HFI_I(max_clients);
    HFI_I(channel);
    HFI_I(security);
    HFI_I(pass_n);
    HFI_I(pass_a);
    HFI_I(ssid_n);
    HFI_I(ssid_a);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (channel < 0 || channel > UINT8_MAX || max_clients < 0 || max_clients > UINT8_MAX ||
        !hfi_enum_fits(security, HAL_WIFI_SEC_WPA2_ENTERPRISE)) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_wifi_ap_config_t cfg;
    memset(&cfg, 0, sizeof cfg);
    if (ssid_n > HAL_WIFI_SSID_MAX || pass_n > HAL_WIFI_PASS_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    HFI_TRY(hfi_get_string(ssid_a, ssid_n, cfg.ssid, sizeof cfg.ssid));
    HFI_TRY(hfi_get_string(pass_a, pass_n, cfg.password, sizeof cfg.password));
    cfg.security = (hal_wifi_security_t)security;
    cfg.channel = (uint8_t)channel;
    cfg.max_clients = (uint8_t)max_clients;
    cfg.hidden = hidden;
    cfg.ip = hfi_ip_unpack(ip);
    hfi_ret(thread, hal_wifi_start_ap(&cfg));
}

// function hal_wifi_stop_ap: integer
HFI_FN(hal_wifi_stop_ap) {
    hfi_ret(thread, hal_wifi_stop_ap());
}

// function hal_wifi_get_status(var state, ip, gateway, netmask, rssi_dbm: integer; var ssid: char; cap: integer; var
//                              ssid_len: integer): integer
HFI_FN(hal_wifi_get_status) {
    HFI_I(len_a);
    HFI_I(cap);
    HFI_I(ssid_a);
    HFI_I(rssi_a);
    HFI_I(mask_a);
    HFI_I(gw_a);
    HFI_I(ip_a);
    HFI_I(state_a);
    hal_wifi_status_t s;
    memset(&s, 0, sizeof s);
    hal_status_t st = hal_wifi_get_status(&s);
    pas_ext_put_int(state_a, (int32_t)s.state);
    pas_ext_put_int(ip_a, hfi_ip_pack(s.ip));
    pas_ext_put_int(gw_a, hfi_ip_pack(s.gateway));
    pas_ext_put_int(mask_a, hfi_ip_pack(s.netmask));
    pas_ext_put_int(rssi_a, s.rssi_dbm);
    HFI_TRY(put_text(ssid_a, cap, len_a, s.ssid));
    hfi_ret(thread, st);
}

// function hal_wifi_get_mac(var mac: char): integer
HFI_FN(hal_wifi_get_mac) {
    HFI_I(mac_a);
    uint8_t mac[HAL_WIFI_MAC_LEN] = {0};
    hal_status_t st = hal_wifi_get_mac(mac);
    HFI_TRY(hfi_put_bytes(mac_a, HAL_WIFI_MAC_LEN, mac));
    hfi_ret(thread, st);
}

// function hal_wifi_set_hostname(var name: char; n: integer): integer
HFI_FN(hal_wifi_set_hostname) {
    HFI_I(n);
    HFI_I(name_a);
    char name[HFI_STR_MAX];
    HFI_TRY(hfi_get_string(name_a, n, name, sizeof name));
    hfi_ret(thread, hal_wifi_set_hostname(name));
}

// function hal_wifi_event_next(var event: integer): boolean
HFI_FN(hal_wifi_event_next) {
    HFI_I(event_a);
    int32_t e = 0;
    bool got = hfi_queue_pop(&g_events, &e);
    if (got) {
        pas_ext_put_int(event_a, e);
    }
    pas_push_bool(thread, got);
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_wifi", hal_wifi_init, "function hal_wifi_init(mode: integer): integer"),
    HFI_E("hal_wifi", hal_wifi_deinit, "function hal_wifi_deinit: integer"),
    HFI_E("hal_wifi", hal_wifi_scan, "function hal_wifi_scan(timeout_ms: uint32; var found: integer): integer"),
    HFI_E("hal_wifi", hal_wifi_scan_get,
          "function hal_wifi_scan_get(index: integer; var ssid: char; cap: integer; var ssid_len, rssi_dbm, channel, "
          "security: integer; var bssid: char): integer"),
    HFI_E("hal_wifi", hal_wifi_connect,
          "function hal_wifi_connect(var ssid: char; ssid_n: integer; var password: char; pass_n, channel: integer; "
          "use_static_ip: boolean; ip, gateway, netmask: integer): integer"),
    HFI_E("hal_wifi", hal_wifi_disconnect, "function hal_wifi_disconnect: integer"),
    HFI_E("hal_wifi", hal_wifi_start_ap,
          "function hal_wifi_start_ap(var ssid: char; ssid_n: integer; var password: char; pass_n, security, channel, "
          "max_clients: integer; hidden: boolean; ip: integer): integer"),
    HFI_E("hal_wifi", hal_wifi_stop_ap, "function hal_wifi_stop_ap: integer"),
    HFI_E("hal_wifi", hal_wifi_get_status,
          "function hal_wifi_get_status(var state, ip, gateway, netmask, rssi_dbm: integer; var ssid: char; cap: "
          "integer; var ssid_len: integer): integer"),
    HFI_E("hal_wifi", hal_wifi_get_mac, "function hal_wifi_get_mac(var mac: char): integer"),
    HFI_E("hal_wifi", hal_wifi_set_hostname, "function hal_wifi_set_hostname(var name: char; n: integer): integer"),
    HFI_E("hal_wifi", hal_wifi_event_next, "function hal_wifi_event_next(var event: integer): boolean"),
};

void hfi_register_wifi(void) {
    HFI_REGISTER(k_entries);
}

#endif
