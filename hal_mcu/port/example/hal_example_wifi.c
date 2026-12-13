#include "example_at.h"

#if HAL_ENABLE_WIFI

// Wi-Fi of the EX32 family. The EX32 has no radio. A board that needs Wi-Fi carries an ESP-AT style module
// on UART EX_MODULE_UART and the port drives it with text commands (see example_at.h); this is the usual
// way to give a small microcontroller a network interface. Without a module (HAL_HAS_WIFI is 0) every
// function reports HAL_ERR_NOT_SUPPORTED.
//
// What the module offers decides what the port can promise: it runs as a station only (HAL_HAS_WIFI_AP is
// 0), so the access point functions report HAL_ERR_NOT_SUPPORTED. The module also sends unsolicited lines
// such as "WIFI DISCONNECT"; this port reads the connection state when it is asked instead of watching the
// UART in the background, so events are raised by the calls that cause them (connect and disconnect) and
// not by the module on its own. A port with a task or an interrupt on the UART could raise them as they
// happen.

#if HAL_HAS_WIFI

#define WIFI_RESP_MAX           1024u
#define WIFI_CMD_MAX            192u
#define WIFI_CONNECT_TIMEOUT_MS 20000u
#define WIFI_CMD_TIMEOUT_MS     2000u

static hal_wifi_state_t g_state = HAL_WIFI_STATE_DOWN;
static hal_wifi_event_cb_t g_cb;
static void *g_cb_arg;
static char g_ssid[HAL_WIFI_SSID_MAX + 1];

static void emit(hal_wifi_event_t ev) {
    if (g_cb != NULL) {
        g_cb(ev, g_cb_arg);
    }
}

// Appends @p text to @p out as a quoted AT string: the characters that the command parser treats
// specially are preceded by a backslash. Returns false if it does not fit.
static bool put_quoted(char *out, size_t size, size_t *pos, const char *text) {
    size_t n = *pos;
    if (n + 1u >= size) {
        return false;
    }
    out[n++] = '"';
    for (; *text != '\0'; text++) {
        if (*text == '"' || *text == ',' || *text == '\\') {
            if (n + 1u >= size) {
                return false;
            }
            out[n++] = '\\';
        }
        if (n + 1u >= size) {
            return false;
        }
        out[n++] = *text;
    }
    if (n + 2u >= size) {
        return false;
    }
    out[n++] = '"';
    out[n] = '\0';
    *pos = n;
    return true;
}

// Finds the first quoted field after @p tag in @p text and copies it, without quotes, to @p out.
static bool quoted_after(const char *text, const char *tag, char *out, size_t size) {
    const char *p = strstr(text, tag);
    const char *q;
    size_t n;
    if (p == NULL) {
        return false;
    }
    p = strchr(p, '"');
    if (p == NULL) {
        return false;
    }
    q = strchr(p + 1, '"');
    if (q == NULL) {
        return false;
    }
    n = (size_t)(q - p - 1);
    if (n + 1u > size) {
        return false;
    }
    memcpy(out, p + 1, n);
    out[n] = '\0';
    return true;
}

// Parses "aa:bb:cc:dd:ee:ff".
static bool parse_mac(const char *text, uint8_t mac[HAL_WIFI_MAC_LEN]) {
    unsigned v[HAL_WIFI_MAC_LEN];
    if (sscanf(text, "%2x:%2x:%2x:%2x:%2x:%2x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) {
        return false;
    }
    for (int i = 0; i < HAL_WIFI_MAC_LEN; i++) {
        mac[i] = (uint8_t)v[i];
    }
    return true;
}

static hal_wifi_security_t map_security(int enc) {
    switch (enc) {
        case 0:
            return HAL_WIFI_SEC_OPEN;
        case 1:
            return HAL_WIFI_SEC_WEP;
        case 2:
            return HAL_WIFI_SEC_WPA_PSK;
        case 5:
            return HAL_WIFI_SEC_WPA2_ENTERPRISE;
        case 6:
        case 7:
            return HAL_WIFI_SEC_WPA3_PSK;
        default:
            return HAL_WIFI_SEC_WPA2_PSK; // 3 (WPA2) and 4 (WPA/WPA2 mixed).
    }
}

hal_status_t hal_wifi_init(hal_wifi_mode_t mode) {
    hal_status_t s;
    if (mode != HAL_WIFI_MODE_STA && mode != HAL_WIFI_MODE_AP && mode != HAL_WIFI_MODE_STA_AP) {
        return HAL_ERR_INVALID_ARG;
    }
    if (mode != HAL_WIFI_MODE_STA) {
        return HAL_ERR_NOT_SUPPORTED;
    }
    if (g_state != HAL_WIFI_STATE_DOWN) {
        return HAL_ERR_INVALID_STATE;
    }
    s = ex_at_open();
    if (s != HAL_OK) {
        return s;
    }
    s = ex_at_cmd("AT+CWMODE=1", NULL, 0, WIFI_CMD_TIMEOUT_MS); // 1 = station.
    if (s != HAL_OK) {
        ex_at_close();
        return s;
    }
    g_state = HAL_WIFI_STATE_DISCONNECTED;
    return HAL_OK;
}

hal_status_t hal_wifi_deinit(void) {
    if (g_state == HAL_WIFI_STATE_DOWN) {
        return HAL_ERR_INVALID_STATE;
    }
    (void)ex_at_cmd("AT+CWQAP", NULL, 0, WIFI_CMD_TIMEOUT_MS);
    g_state = HAL_WIFI_STATE_DOWN;
    ex_at_close();
    return HAL_OK;
}

hal_status_t hal_wifi_scan(hal_wifi_scan_result_t *results, size_t max_results, size_t *found, uint32_t timeout_ms) {
    static char resp[WIFI_RESP_MAX * 4u];
    const char *line;
    size_t n = 0;
    hal_status_t s;
    if ((results == NULL && max_results > 0u) || found == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    *found = 0;
    if (g_state == HAL_WIFI_STATE_DOWN) {
        return HAL_ERR_INVALID_STATE;
    }
    s = ex_at_cmd("AT+CWLAP", resp, sizeof resp, timeout_ms);
    if (s != HAL_OK) {
        return s;
    }
    // One line per network: +CWLAP:(<encryption>,"<ssid>",<rssi>,"<mac>",<channel>)
    for (line = strstr(resp, "+CWLAP:("); line != NULL && n < max_results; line = strstr(line + 1, "+CWLAP:(")) {
        int enc;
        int rssi;
        int channel;
        char ssid[HAL_WIFI_SSID_MAX + 1];
        char mac[24];
        const char *p = line + 8;
        const char *q;
        size_t len;
        if (sscanf(p, "%d", &enc) != 1) {
            continue;
        }
        p = strchr(p, '"');
        q = (p != NULL) ? strchr(p + 1, '"') : NULL;
        if (p == NULL || q == NULL) {
            continue;
        }
        len = (size_t)(q - p - 1);
        if (len > HAL_WIFI_SSID_MAX) {
            len = HAL_WIFI_SSID_MAX;
        }
        memcpy(ssid, p + 1, len);
        ssid[len] = '\0';
        if (sscanf(q + 1, ",%d,\"%17[^\"]\",%d", &rssi, mac, &channel) != 3) {
            continue;
        }
        memset(&results[n], 0, sizeof results[n]);
        memcpy(results[n].ssid, ssid, len + 1u);
        (void)parse_mac(mac, results[n].bssid);
        results[n].rssi_dbm = (int8_t)rssi;
        results[n].channel = (uint8_t)channel;
        results[n].security = map_security(enc);
        n++;
    }
    *found = n;
    emit(HAL_WIFI_EVENT_SCAN_DONE);
    return HAL_OK;
}

hal_status_t hal_wifi_connect(const hal_wifi_sta_config_t *cfg) {
    char cmd[WIFI_CMD_MAX];
    size_t pos;
    hal_status_t s;
    if (cfg == NULL || cfg->ssid[0] == '\0') {
        return HAL_ERR_INVALID_ARG;
    }
    if (g_state == HAL_WIFI_STATE_DOWN) {
        return HAL_ERR_INVALID_STATE;
    }
    if (cfg->use_static_ip) {
        snprintf(cmd, sizeof cmd, "AT+CIPSTA=\"%u.%u.%u.%u\",\"%u.%u.%u.%u\",\"%u.%u.%u.%u\"", cfg->ip.a, cfg->ip.b,
                 cfg->ip.c, cfg->ip.d, cfg->gateway.a, cfg->gateway.b, cfg->gateway.c, cfg->gateway.d, cfg->netmask.a,
                 cfg->netmask.b, cfg->netmask.c, cfg->netmask.d);
        s = ex_at_cmd(cmd, NULL, 0, WIFI_CMD_TIMEOUT_MS);
        if (s != HAL_OK) {
            return s;
        }
    } else {
        s = ex_at_cmd("AT+CWDHCP=1,1", NULL, 0, WIFI_CMD_TIMEOUT_MS); // DHCP on for the station.
        if (s != HAL_OK) {
            return s;
        }
    }
    strcpy(cmd, "AT+CWJAP=");
    pos = strlen(cmd);
    if (!put_quoted(cmd, sizeof cmd, &pos, cfg->ssid)) {
        return HAL_ERR_INVALID_ARG;
    }
    cmd[pos++] = ',';
    cmd[pos] = '\0';
    if (!put_quoted(cmd, sizeof cmd, &pos, cfg->password)) {
        return HAL_ERR_INVALID_ARG;
    }
    g_state = HAL_WIFI_STATE_CONNECTING;
    s = ex_at_cmd(cmd, NULL, 0, WIFI_CONNECT_TIMEOUT_MS);
    if (s != HAL_OK) {
        g_state = HAL_WIFI_STATE_DISCONNECTED;
        emit(HAL_WIFI_EVENT_DISCONNECTED);
        return (s == HAL_ERR_IO) ? HAL_ERR_IO : s;
    }
    strncpy(g_ssid, cfg->ssid, sizeof g_ssid - 1u);
    g_ssid[sizeof g_ssid - 1u] = '\0';
    g_state = HAL_WIFI_STATE_CONNECTED;
    emit(HAL_WIFI_EVENT_CONNECTED);
    emit(HAL_WIFI_EVENT_GOT_IP);
    return HAL_OK;
}

hal_status_t hal_wifi_disconnect(void) {
    hal_status_t s;
    if (g_state == HAL_WIFI_STATE_DOWN) {
        return HAL_ERR_INVALID_STATE;
    }
    s = ex_at_cmd("AT+CWQAP", NULL, 0, WIFI_CMD_TIMEOUT_MS);
    if (s == HAL_OK) {
        g_state = HAL_WIFI_STATE_DISCONNECTED;
        g_ssid[0] = '\0';
        emit(HAL_WIFI_EVENT_DISCONNECTED);
    }
    return s;
}

hal_status_t hal_wifi_start_ap(const hal_wifi_ap_config_t *cfg) {
    (void)cfg;
    return HAL_ERR_NOT_SUPPORTED; // The module is used as a station only.
}

hal_status_t hal_wifi_stop_ap(void) {
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_wifi_get_mac(uint8_t mac[HAL_WIFI_MAC_LEN]) {
    char resp[96];
    char text[24];
    hal_status_t s;
    if (mac == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (g_state == HAL_WIFI_STATE_DOWN) {
        return HAL_ERR_INVALID_STATE;
    }
    s = ex_at_cmd("AT+CIPSTAMAC?", resp, sizeof resp, WIFI_CMD_TIMEOUT_MS);
    if (s != HAL_OK) {
        return s;
    }
    return (quoted_after(resp, "+CIPSTAMAC:", text, sizeof text) && parse_mac(text, mac)) ? HAL_OK : HAL_ERR_IO;
}

hal_status_t hal_wifi_get_status(hal_wifi_status_t *status) {
    char resp[192];
    char text[24];
    hal_status_t s;
    if (status == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    memset(status, 0, sizeof *status);
    status->state = g_state;
    if (g_state == HAL_WIFI_STATE_DOWN) {
        return HAL_OK;
    }
    (void)hal_wifi_get_mac(status->mac);
    if (g_state != HAL_WIFI_STATE_CONNECTED) {
        return HAL_OK;
    }
    strcpy(status->ssid, g_ssid);
    // Address, gateway and mask: +CIPSTA:ip:"..." / +CIPSTA:gateway:"..." / +CIPSTA:netmask:"..."
    s = ex_at_cmd("AT+CIPSTA?", resp, sizeof resp, WIFI_CMD_TIMEOUT_MS);
    if (s == HAL_OK) {
        if (quoted_after(resp, "+CIPSTA:ip", text, sizeof text)) {
            (void)ex_parse_ipv4(text, &status->ip);
        }
        if (quoted_after(resp, "+CIPSTA:gateway", text, sizeof text)) {
            (void)ex_parse_ipv4(text, &status->gateway);
        }
        if (quoted_after(resp, "+CIPSTA:netmask", text, sizeof text)) {
            (void)ex_parse_ipv4(text, &status->netmask);
        }
    }
    // Signal strength: +CWJAP:"<ssid>","<bssid>",<channel>,<rssi>,...
    s = ex_at_cmd("AT+CWJAP?", resp, sizeof resp, WIFI_CMD_TIMEOUT_MS);
    if (s == HAL_OK) {
        int channel;
        int rssi;
        const char *p = strstr(resp, "+CWJAP:");
        const char *q = (p != NULL) ? strrchr(p, '"') : NULL;
        if (q != NULL && sscanf(q + 1, ",%d,%d", &channel, &rssi) == 2) {
            status->rssi_dbm = (int8_t)rssi;
        }
    }
    return HAL_OK;
}

hal_status_t hal_wifi_set_hostname(const char *hostname) {
    char cmd[WIFI_CMD_MAX];
    size_t pos;
    if (hostname == NULL || hostname[0] == '\0') {
        return HAL_ERR_INVALID_ARG;
    }
    if (g_state == HAL_WIFI_STATE_DOWN) {
        return HAL_ERR_INVALID_STATE;
    }
    strcpy(cmd, "AT+CWHOSTNAME=");
    pos = strlen(cmd);
    if (!put_quoted(cmd, sizeof cmd, &pos, hostname)) {
        return HAL_ERR_INVALID_ARG;
    }
    return ex_at_cmd(cmd, NULL, 0, WIFI_CMD_TIMEOUT_MS);
}

hal_status_t hal_wifi_set_event_callback(hal_wifi_event_cb_t cb, void *arg) {
    g_cb = cb;
    g_cb_arg = arg;
    return HAL_OK;
}

#else

hal_status_t hal_wifi_init(hal_wifi_mode_t mode) {
    (void)mode;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_wifi_deinit(void) {
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_wifi_scan(hal_wifi_scan_result_t *results, size_t max_results, size_t *found, uint32_t timeout_ms) {
    (void)results;
    (void)max_results;
    (void)found;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_wifi_connect(const hal_wifi_sta_config_t *cfg) {
    (void)cfg;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_wifi_disconnect(void) {
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_wifi_start_ap(const hal_wifi_ap_config_t *cfg) {
    (void)cfg;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_wifi_stop_ap(void) {
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_wifi_get_status(hal_wifi_status_t *status) {
    (void)status;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_wifi_get_mac(uint8_t mac[HAL_WIFI_MAC_LEN]) {
    (void)mac;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_wifi_set_hostname(const char *hostname) {
    (void)hostname;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_wifi_set_event_callback(hal_wifi_event_cb_t cb, void *arg) {
    (void)cb;
    (void)arg;
    return HAL_ERR_NOT_SUPPORTED;
}

#endif // HAL_HAS_WIFI

#endif // HAL_ENABLE_WIFI
