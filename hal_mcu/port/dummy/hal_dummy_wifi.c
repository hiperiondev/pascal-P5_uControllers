#include "dummy_common.h"
#include "hal_dummy.h"

#include <arpa/inet.h>
#include <ifaddrs.h>
#include <net/if.h>
#include <netinet/in.h>
#include <stdio.h>
#include <stdlib.h>

#if HAL_ENABLE_WIFI

// Simulated WiFi interface. The radio is simulated and the addresses are real:
//  - Scan results come from a fixed list of networks plus, when HAL_DUMMY_WIFI_SSID is set, one more
//    WPA2 network with that name.
//  - Connecting to a network of the list succeeds after a short delay; the interface then takes the IPv4
//    address, netmask, gateway and MAC address of a host network interface (HAL_DUMMY_WIFI_IFACE, or the
//    first one that is up and not a loopback). A static address in the configuration replaces the host one.
//    The password of a secured network must have 8 to 63 characters; its value is not verified further.
//  - Events are delivered from a short-lived helper thread, never from an interrupt context.
//  - hal_dummy_wifi_sim_ap_client reports clients that join or leave the access point.

#define WIFI_SCAN_MS            120u
#define WIFI_ASSOC_MS           150u
#define WIFI_DHCP_MS            100u
#define WIFI_AP_DEFAULT_CLIENTS 4u
#define WIFI_HOSTNAME_MAX       63u
#define WIFI_NET_MAX            4u

typedef struct {
    const char *ssid;
    int8_t rssi;
    uint8_t channel;
    hal_wifi_security_t security;
} wifi_net_t;

static const wifi_net_t k_nets[] = {
    {"DummyNet-Open", -45, 1, HAL_WIFI_SEC_OPEN},
    {"DummyNet-WPA2", -55, 6, HAL_WIFI_SEC_WPA2_PSK},
    {"DummyNet-WPA3", -70, 11, HAL_WIFI_SEC_WPA3_PSK},
};

typedef struct {
    bool init;
    hal_wifi_mode_t mode;
    hal_wifi_state_t sta_state;
    char sta_ssid[HAL_WIFI_SSID_MAX + 1];
    int8_t sta_rssi;
    hal_ipv4_t sta_ip, sta_gw, sta_mask;
    bool ap_up;
    hal_wifi_ap_config_t ap;
    unsigned ap_clients;
    char hostname[WIFI_HOSTNAME_MAX + 1];
    hal_wifi_event_cb_t cb;
    void *cb_arg;
    unsigned gen; // Bumped by every operation that makes pending helper threads obsolete.
} wifi_t;

typedef struct {
    unsigned gen;
    bool success;
    bool static_ip;
    hal_ipv4_t ip, gw, mask;
    char ssid[HAL_WIFI_SSID_MAX + 1];
    int8_t rssi;
} connect_job_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static wifi_t g_w;

// ---------------------------------------------------------------------------------------------
// Host network information
// ---------------------------------------------------------------------------------------------

typedef struct {
    char name[IF_NAMESIZE];
    hal_ipv4_t ip, mask, gw;
    uint8_t mac[HAL_WIFI_MAC_LEN];
} host_net_t;

static hal_ipv4_t ip_from_in(const struct in_addr *a) {
    hal_ipv4_t r;
    memcpy(&r, &a->s_addr, 4);
    return r;
}

static void host_gateway(const char *iface, hal_ipv4_t *gw) {
    FILE *f = fopen("/proc/net/route", "r");
    char line[256];
    if (f == NULL) {
        return;
    }
    while (fgets(line, sizeof line, f) != NULL) {
        char name[64];
        unsigned dest;
        unsigned gate;
        if (sscanf(line, "%63s %x %x", name, &dest, &gate) == 3 && dest == 0u && gate != 0u &&
            strcmp(name, iface) == 0) {
            memcpy(gw, &gate, 4);
            break;
        }
    }
    fclose(f);
}

static void host_mac(const char *iface, uint8_t mac[HAL_WIFI_MAC_LEN]) {
    char path[128];
    char text[64];
    FILE *f;
    snprintf(path, sizeof path, "/sys/class/net/%s/address", iface);
    f = fopen(path, "r");
    if (f == NULL) {
        return;
    }
    if (fgets(text, sizeof text, f) != NULL) {
        unsigned v[HAL_WIFI_MAC_LEN];
        if (sscanf(text, "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6) {
            for (int i = 0; i < HAL_WIFI_MAC_LEN; i++) {
                mac[i] = (uint8_t)v[i];
            }
        }
    }
    fclose(f);
}

// Fills the address data of the host interface to use. Falls back to a private network when the host has none.
static void host_net(host_net_t *h) {
    struct ifaddrs *list = NULL;
    const char *want = getenv("HAL_DUMMY_WIFI_IFACE");
    bool found = false;
    memset(h, 0, sizeof *h);
    h->ip = HAL_IPV4(192, 168, 4, 2);
    h->mask = HAL_IPV4(255, 255, 255, 0);
    h->gw = HAL_IPV4(192, 168, 4, 1);
    h->mac[0] = 0x02;
    h->mac[3] = 0xD0;
    h->mac[5] = 0x01;
    snprintf(h->name, sizeof h->name, "none");
    if (getifaddrs(&list) != 0) {
        return;
    }
    for (struct ifaddrs *p = list; p != NULL && !found; p = p->ifa_next) {
        const struct sockaddr_in *sa;
        const struct sockaddr_in *nm;
        if (p->ifa_addr == NULL || p->ifa_addr->sa_family != AF_INET || (p->ifa_flags & IFF_UP) == 0u) {
            continue;
        }
        if (want != NULL && want[0] != '\0') {
            if (strcmp(p->ifa_name, want) != 0) {
                continue;
            }
        } else if ((p->ifa_flags & IFF_LOOPBACK) != 0u) {
            continue;
        }
        sa = (const struct sockaddr_in *)(const void *)p->ifa_addr;
        nm = (const struct sockaddr_in *)(const void *)p->ifa_netmask;
        snprintf(h->name, sizeof h->name, "%s", p->ifa_name);
        h->ip = ip_from_in(&sa->sin_addr);
        if (nm != NULL) {
            h->mask = ip_from_in(&nm->sin_addr);
        }
        h->gw = HAL_IPV4(0, 0, 0, 0);
        host_gateway(p->ifa_name, &h->gw);
        host_mac(p->ifa_name, h->mac);
        found = true;
    }
    freeifaddrs(list);
}

// ---------------------------------------------------------------------------------------------
// Networks and events
// ---------------------------------------------------------------------------------------------

static size_t net_count(void) {
    const char *extra = getenv("HAL_DUMMY_WIFI_SSID");
    return sizeof k_nets / sizeof k_nets[0] + ((extra != NULL && extra[0] != '\0') ? 1u : 0u);
}

// Describes network @p i of the list (0 .. net_count - 1).
static wifi_net_t net_at(size_t i, char *extra_storage) {
    if (i < sizeof k_nets / sizeof k_nets[0]) {
        return k_nets[i];
    }
    snprintf(extra_storage, HAL_WIFI_SSID_MAX + 1u, "%s", getenv("HAL_DUMMY_WIFI_SSID"));
    return (wifi_net_t){extra_storage, -60, 3, HAL_WIFI_SEC_WPA2_PSK};
}

static void net_bssid(size_t i, uint8_t bssid[HAL_WIFI_MAC_LEN]) {
    static const uint8_t base[HAL_WIFI_MAC_LEN] = {0x02, 0x00, 0x00, 0xD0, 0x00, 0x00};
    memcpy(bssid, base, HAL_WIFI_MAC_LEN);
    bssid[5] = (uint8_t)(0x10u + i);
}

static void fire(hal_wifi_event_t ev) {
    hal_wifi_event_cb_t cb;
    void *arg;
    pthread_mutex_lock(&g_lock);
    cb = g_w.cb;
    arg = g_w.cb_arg;
    pthread_mutex_unlock(&g_lock);
    DUMMY_TRACE("wifi", "event %d", (int)ev);
    if (cb != NULL) {
        cb(ev, arg);
    }
}

typedef struct {
    unsigned gen;
    hal_wifi_event_t ev;
    uint32_t delay_ms;
} event_job_t;

static bool spawn(void *(*fn)(void *), void *job) {
    pthread_t th;
    pthread_attr_t attr;
    int rc;
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    rc = pthread_create(&th, &attr, fn, job);
    pthread_attr_destroy(&attr);
    return rc == 0;
}

static void *event_thread(void *p) {
    event_job_t *job = (event_job_t *)p;
    bool current;
    dummy_sleep_us((uint64_t)job->delay_ms * 1000u);
    pthread_mutex_lock(&g_lock);
    current = (job->gen == g_w.gen);
    pthread_mutex_unlock(&g_lock);
    if (current) {
        fire(job->ev);
    }
    free(job);
    return NULL;
}

// Delivers an event from a helper thread after a delay, unless the interface changes state before.
static void fire_later(hal_wifi_event_t ev, uint32_t delay_ms) {
    event_job_t *job = (event_job_t *)malloc(sizeof *job);
    if (job == NULL) {
        return;
    }
    pthread_mutex_lock(&g_lock);
    job->gen = g_w.gen;
    pthread_mutex_unlock(&g_lock);
    job->ev = ev;
    job->delay_ms = delay_ms;
    if (!spawn(event_thread, job)) {
        free(job);
    }
}

static bool still_current(unsigned gen) {
    bool ok;
    pthread_mutex_lock(&g_lock);
    ok = (gen == g_w.gen) && g_w.init;
    pthread_mutex_unlock(&g_lock);
    return ok;
}

static void *connect_thread(void *p) {
    connect_job_t *job = (connect_job_t *)p;
    dummy_sleep_us((uint64_t)WIFI_ASSOC_MS * 1000u);
    if (still_current(job->gen)) {
        if (!job->success) {
            pthread_mutex_lock(&g_lock);
            g_w.sta_state = HAL_WIFI_STATE_DISCONNECTED;
            g_w.sta_ssid[0] = '\0';
            pthread_mutex_unlock(&g_lock);
            fire(HAL_WIFI_EVENT_DISCONNECTED);
        } else {
            fire(HAL_WIFI_EVENT_CONNECTED);
            dummy_sleep_us((uint64_t)WIFI_DHCP_MS * 1000u);
            if (still_current(job->gen)) {
                host_net_t h;
                host_net(&h);
                pthread_mutex_lock(&g_lock);
                g_w.sta_state = HAL_WIFI_STATE_CONNECTED;
                snprintf(g_w.sta_ssid, sizeof g_w.sta_ssid, "%s", job->ssid);
                g_w.sta_rssi = job->rssi;
                g_w.sta_ip = job->static_ip ? job->ip : h.ip;
                g_w.sta_gw = job->static_ip ? job->gw : h.gw;
                g_w.sta_mask = job->static_ip ? job->mask : h.mask;
                pthread_mutex_unlock(&g_lock);
                fire(HAL_WIFI_EVENT_GOT_IP);
            }
        }
    }
    free(job);
    return NULL;
}

// ---------------------------------------------------------------------------------------------
// Public interface
// ---------------------------------------------------------------------------------------------

hal_status_t hal_wifi_init(hal_wifi_mode_t mode) {
    hal_status_t s = HAL_OK;
    if (mode != HAL_WIFI_MODE_STA && mode != HAL_WIFI_MODE_AP && mode != HAL_WIFI_MODE_STA_AP) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (g_w.init) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        hal_wifi_event_cb_t cb = g_w.cb;
        void *arg = g_w.cb_arg;
        unsigned gen = g_w.gen + 1u;
        memset(&g_w, 0, sizeof g_w);
        g_w.cb = cb;
        g_w.cb_arg = arg;
        g_w.gen = gen;
        g_w.init = true;
        g_w.mode = mode;
        g_w.sta_state = HAL_WIFI_STATE_DISCONNECTED;
        snprintf(g_w.hostname, sizeof g_w.hostname, "dummy-mcu");
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_wifi_deinit(void) {
    pthread_mutex_lock(&g_lock);
    g_w.init = false;
    g_w.gen++;
    g_w.sta_state = HAL_WIFI_STATE_DOWN;
    g_w.ap_up = false;
    g_w.ap_clients = 0;
    g_w.sta_ssid[0] = '\0';
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_wifi_scan(hal_wifi_scan_result_t *results, size_t max_results, size_t *found, uint32_t timeout_ms) {
    size_t total;
    size_t n = 0;
    char extra[HAL_WIFI_SSID_MAX + 1];
    hal_status_t s = HAL_OK;
    if ((results == NULL && max_results > 0u) || found == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    *found = 0;
    pthread_mutex_lock(&g_lock);
    if (!g_w.init || g_w.mode == HAL_WIFI_MODE_AP) {
        s = HAL_ERR_INVALID_STATE;
    }
    pthread_mutex_unlock(&g_lock);
    if (s != HAL_OK) {
        return s;
    }
    dummy_sleep_us((uint64_t)((timeout_ms < WIFI_SCAN_MS) ? timeout_ms : WIFI_SCAN_MS) * 1000u);
    if (timeout_ms < WIFI_SCAN_MS) {
        return HAL_ERR_TIMEOUT;
    }
    total = net_count();
    // The list is already ordered by signal strength, strongest first.
    for (size_t i = 0; i < total && n < max_results; i++) {
        wifi_net_t net = net_at(i, extra);
        hal_wifi_scan_result_t *r = &results[n++];
        memset(r, 0, sizeof *r);
        snprintf(r->ssid, sizeof r->ssid, "%s", net.ssid);
        net_bssid(i, r->bssid);
        r->rssi_dbm = net.rssi;
        r->channel = net.channel;
        r->security = net.security;
    }
    *found = n;
    fire_later(HAL_WIFI_EVENT_SCAN_DONE, 1);
    return HAL_OK;
}

hal_status_t hal_wifi_connect(const hal_wifi_sta_config_t *cfg) {
    connect_job_t *job;
    size_t total = net_count();
    char extra[HAL_WIFI_SSID_MAX + 1];
    bool known = false;
    wifi_net_t net = {NULL, 0, 0, HAL_WIFI_SEC_OPEN};
    bool bssid_set = false;
    hal_status_t s = HAL_OK;
    if (cfg == NULL || cfg->ssid[0] == '\0' || memchr(cfg->ssid, '\0', sizeof cfg->ssid) == NULL ||
        memchr(cfg->password, '\0', sizeof cfg->password) == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (cfg->use_static_ip && (hal_ipv4_is_unset(cfg->ip) || hal_ipv4_is_unset(cfg->netmask))) {
        return HAL_ERR_INVALID_ARG;
    }
    for (int i = 0; i < HAL_WIFI_MAC_LEN; i++) {
        bssid_set = bssid_set || cfg->bssid[i] != 0u;
    }
    for (size_t i = 0; i < total && !known; i++) {
        wifi_net_t cand = net_at(i, extra);
        uint8_t bssid[HAL_WIFI_MAC_LEN];
        net_bssid(i, bssid);
        if (strcmp(cand.ssid, cfg->ssid) == 0 && (!bssid_set || memcmp(bssid, cfg->bssid, HAL_WIFI_MAC_LEN) == 0) &&
            (cfg->channel == 0u || cfg->channel == cand.channel)) {
            known = true;
            net = cand;
        }
    }
    job = (connect_job_t *)calloc(1, sizeof *job);
    if (job == NULL) {
        return HAL_ERR_NO_MEM;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_w.init || g_w.mode == HAL_WIFI_MODE_AP) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        size_t pass_len = strlen(cfg->password);
        bool pass_ok = (net.security == HAL_WIFI_SEC_OPEN) || (pass_len >= 8u && pass_len <= HAL_WIFI_PASS_MAX);
        g_w.gen++;
        g_w.sta_state = HAL_WIFI_STATE_CONNECTING;
        g_w.sta_ssid[0] = '\0';
        job->gen = g_w.gen;
        job->success = known && pass_ok;
        job->static_ip = cfg->use_static_ip;
        job->ip = cfg->ip;
        job->gw = cfg->gateway;
        job->mask = cfg->netmask;
        job->rssi = net.rssi;
        snprintf(job->ssid, sizeof job->ssid, "%s", cfg->ssid);
    }
    pthread_mutex_unlock(&g_lock);
    if (s != HAL_OK || !spawn(connect_thread, job)) {
        free(job);
        return (s != HAL_OK) ? s : HAL_ERR_NO_MEM;
    }
    return HAL_OK;
}

hal_status_t hal_wifi_disconnect(void) {
    bool was_up;
    pthread_mutex_lock(&g_lock);
    if (!g_w.init || g_w.mode == HAL_WIFI_MODE_AP) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_STATE;
    }
    was_up = (g_w.sta_state == HAL_WIFI_STATE_CONNECTED || g_w.sta_state == HAL_WIFI_STATE_CONNECTING);
    g_w.gen++;
    g_w.sta_state = HAL_WIFI_STATE_DISCONNECTED;
    g_w.sta_ssid[0] = '\0';
    g_w.sta_ip = g_w.sta_gw = g_w.sta_mask = HAL_IPV4(0, 0, 0, 0);
    pthread_mutex_unlock(&g_lock);
    if (was_up) {
        fire_later(HAL_WIFI_EVENT_DISCONNECTED, 1);
    }
    return HAL_OK;
}

hal_status_t hal_wifi_start_ap(const hal_wifi_ap_config_t *cfg) {
    size_t ssid_len;
    size_t pass_len;
    hal_status_t s = HAL_OK;
    if (cfg == NULL || memchr(cfg->ssid, '\0', sizeof cfg->ssid) == NULL ||
        memchr(cfg->password, '\0', sizeof cfg->password) == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    ssid_len = strlen(cfg->ssid);
    pass_len = strlen(cfg->password);
    if (ssid_len == 0u || cfg->channel > 13u) {
        return HAL_ERR_INVALID_ARG;
    }
    switch (cfg->security) {
        case HAL_WIFI_SEC_OPEN:
            if (pass_len != 0u) {
                return HAL_ERR_INVALID_ARG;
            }
            break;
        case HAL_WIFI_SEC_WPA_PSK:
        case HAL_WIFI_SEC_WPA2_PSK:
        case HAL_WIFI_SEC_WPA3_PSK:
            if (pass_len < 8u) {
                return HAL_ERR_INVALID_ARG;
            }
            break;
        default:
            return HAL_ERR_NOT_SUPPORTED;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_w.init || g_w.mode == HAL_WIFI_MODE_STA) {
        s = HAL_ERR_INVALID_STATE;
    } else if (g_w.ap_up) {
        s = HAL_ERR_BUSY;
    } else {
        g_w.ap = *cfg;
        if (g_w.ap.channel == 0u) {
            g_w.ap.channel = 6u;
        }
        if (g_w.ap.max_clients == 0u) {
            g_w.ap.max_clients = WIFI_AP_DEFAULT_CLIENTS;
        }
        if (hal_ipv4_is_unset(g_w.ap.ip)) {
            g_w.ap.ip = HAL_IPV4(192, 168, 4, 1);
        }
        g_w.ap_up = true;
        g_w.ap_clients = 0;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_wifi_stop_ap(void) {
    hal_status_t s = HAL_OK;
    pthread_mutex_lock(&g_lock);
    if (!g_w.init || !g_w.ap_up) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        g_w.ap_up = false;
        g_w.ap_clients = 0;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_wifi_get_status(hal_wifi_status_t *status) {
    host_net_t h;
    bool ap_only_view;
    if (status == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    host_net(&h);
    memset(status, 0, sizeof *status);
    pthread_mutex_lock(&g_lock);
    if (!g_w.init) {
        status->state = HAL_WIFI_STATE_DOWN;
    } else {
        // The station state wins; with the station idle, a running access point is what the interface is doing.
        ap_only_view =
            g_w.ap_up && g_w.sta_state != HAL_WIFI_STATE_CONNECTED && g_w.sta_state != HAL_WIFI_STATE_CONNECTING;
        if (ap_only_view) {
            status->state = HAL_WIFI_STATE_AP_UP;
            status->ip = g_w.ap.ip;
            status->netmask = HAL_IPV4(255, 255, 255, 0);
        } else {
            status->state = g_w.sta_state;
            snprintf(status->ssid, sizeof status->ssid, "%s", g_w.sta_ssid);
            status->ip = g_w.sta_ip;
            status->gateway = g_w.sta_gw;
            status->netmask = g_w.sta_mask;
            if (g_w.sta_state == HAL_WIFI_STATE_CONNECTED) {
                status->rssi_dbm = g_w.sta_rssi;
            }
        }
    }
    pthread_mutex_unlock(&g_lock);
    memcpy(status->mac, h.mac, HAL_WIFI_MAC_LEN);
    return HAL_OK;
}

hal_status_t hal_wifi_get_mac(uint8_t mac[HAL_WIFI_MAC_LEN]) {
    host_net_t h;
    bool init;
    if (mac == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    init = g_w.init;
    pthread_mutex_unlock(&g_lock);
    if (!init) {
        return HAL_ERR_INVALID_STATE;
    }
    host_net(&h);
    memcpy(mac, h.mac, HAL_WIFI_MAC_LEN);
    return HAL_OK;
}

hal_status_t hal_wifi_set_hostname(const char *hostname) {
    size_t n;
    hal_status_t s = HAL_OK;
    if (hostname == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    n = strlen(hostname);
    if (n == 0u || n > WIFI_HOSTNAME_MAX || hostname[0] == '-' || hostname[n - 1u] == '-') {
        return HAL_ERR_INVALID_ARG;
    }
    for (size_t i = 0; i < n; i++) {
        char c = hostname[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-';
        if (!ok) {
            return HAL_ERR_INVALID_ARG;
        }
    }
    pthread_mutex_lock(&g_lock);
    if (!g_w.init) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        snprintf(g_w.hostname, sizeof g_w.hostname, "%s", hostname);
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_wifi_set_event_callback(hal_wifi_event_cb_t cb, void *arg) {
    pthread_mutex_lock(&g_lock);
    g_w.cb = cb;
    g_w.cb_arg = arg;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_dummy_wifi_sim_ap_client(bool joined) {
    hal_status_t s = HAL_OK;
    pthread_mutex_lock(&g_lock);
    if (!g_w.init || !g_w.ap_up) {
        s = HAL_ERR_INVALID_STATE;
    } else if (joined) {
        g_w.ap_clients++;
    } else if (g_w.ap_clients == 0u) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        g_w.ap_clients--;
    }
    pthread_mutex_unlock(&g_lock);
    if (s == HAL_OK) {
        fire_later(joined ? HAL_WIFI_EVENT_AP_STA_CONNECTED : HAL_WIFI_EVENT_AP_STA_DISCONNECTED, 1);
    }
    return s;
}

#endif // HAL_ENABLE_WIFI
