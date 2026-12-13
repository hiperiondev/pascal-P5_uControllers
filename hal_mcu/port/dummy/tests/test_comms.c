#include "test_util.h"

#include <arpa/inet.h>
#include <unistd.h>

// ---------------------------------------------------------------------------------------------
// CAN
// ---------------------------------------------------------------------------------------------

static volatile int g_can_cb;
static volatile int g_can_cb_isr;
static volatile int g_can_hook;

static void can_cb(uint8_t port, void *arg) {
    (void)port;
    (void)arg;
    g_can_cb++;
    g_can_cb_isr = dummy_in_isr();
}

static void can_hook(const hal_can_frame_t *f, void *arg) {
    (void)f;
    (void)arg;
    g_can_hook++;
}

static void test_can(void) {
    hal_can_config_t c0 = {0, 0, 1, 500000, 0, HAL_CAN_MODE_NORMAL};
    hal_can_config_t c1 = {1, 2, 3, 500000, 2000000, HAL_CAN_MODE_NORMAL};
    hal_can_frame_t tx = {0x123, false, false, false, false, 3, {1, 2, 3}};
    hal_can_frame_t rx;
    hal_can_status_t st;
    TEST_SECTION("can");
    CHECK_ST(hal_can_send(0, &tx, 10), HAL_ERR_INVALID_STATE);
    CHECK_OK(hal_can_init(&c0));
    CHECK_ST(hal_can_init(&c0), HAL_ERR_INVALID_STATE);
    CHECK_OK(hal_can_init(&c1));
    hal_dummy_can_set_bus_hook(can_hook, NULL);
    CHECK_OK(hal_can_set_rx_callback(1, can_cb, NULL));
    CHECK_OK(hal_can_send(0, &tx, 10));
    CHECK_OK(hal_can_receive(1, &rx, 100));
    CHECK(rx.id == 0x123 && rx.dlc == 3 && rx.data[2] == 3);
    CHECK(g_can_cb == 1 && g_can_cb_isr == 1 && g_can_hook == 1);
    CHECK_ST(hal_can_receive(0, &rx, 0), HAL_ERR_TIMEOUT);
    // Filters: only 0x200..0x2FF pass.
    CHECK_OK(hal_can_add_filter(1, 0x200, 0x700, false));
    tx.id = 0x123;
    CHECK_OK(hal_can_send(0, &tx, 10));
    CHECK_ST(hal_can_receive(1, &rx, 0), HAL_ERR_TIMEOUT);
    tx.id = 0x234;
    CHECK_OK(hal_can_send(0, &tx, 10));
    CHECK_OK(hal_can_receive(1, &rx, 0));
    CHECK_OK(hal_can_clear_filters(1));
    // Frame validation.
    tx.dlc = 9;
    CHECK_ST(hal_can_send(0, &tx, 10), HAL_ERR_INVALID_ARG);
    tx.dlc = 3;
    tx.id = 0x800;
    CHECK_ST(hal_can_send(0, &tx, 10), HAL_ERR_INVALID_ARG);
    tx.id = 0x1FFFFFFF;
    tx.extended = true;
    CHECK_OK(hal_can_send(0, &tx, 10));
    CHECK_OK(hal_can_receive(1, &rx, 0));
    CHECK(rx.extended && rx.id == 0x1FFFFFFFu);
    // FD only on a controller configured with an FD rate.
    tx = (hal_can_frame_t){0x10, false, false, true, true, 12, {0}};
    CHECK_ST(hal_can_send(0, &tx, 10), HAL_ERR_INVALID_ARG);
    CHECK_OK(hal_can_send(1, &tx, 10));
    CHECK_ST(hal_can_receive(0, &rx, 0), HAL_ERR_TIMEOUT);
    // Injection from an external node reaches every controller.
    tx = (hal_can_frame_t){0x55, false, false, false, false, 1, {9}};
    CHECK_OK(hal_dummy_can_inject(&tx));
    CHECK_OK(hal_can_receive(0, &rx, 0));
    CHECK_OK(hal_can_receive(1, &rx, 0));
    CHECK_OK(hal_can_deinit(0));
    CHECK_OK(hal_can_deinit(1));
    hal_dummy_can_set_bus_hook(NULL, NULL);

    // A single node with nobody to acknowledge fails and accumulates errors up to bus-off.
    hal_dummy_can_set_virtual_node(false);
    CHECK_OK(hal_can_init(&c0));
    tx = (hal_can_frame_t){0x1, false, false, false, false, 0, {0}};
    CHECK_ST(hal_can_send(0, &tx, 10), HAL_ERR_IO);
    CHECK_OK(hal_can_get_status(0, &st));
    CHECK(st.tx_errors == 8 && st.state == HAL_CAN_STATE_ACTIVE);
    CHECK_OK(hal_dummy_can_add_errors(0, 120, 0));
    CHECK_OK(hal_can_get_status(0, &st));
    CHECK(st.state == HAL_CAN_STATE_ERROR_PASSIVE);
    CHECK_OK(hal_dummy_can_add_errors(0, 200, 0));
    CHECK_OK(hal_can_get_status(0, &st));
    CHECK(st.state == HAL_CAN_STATE_BUS_OFF);
    CHECK_ST(hal_can_send(0, &tx, 10), HAL_ERR_INVALID_STATE);
    CHECK_OK(hal_can_recover(0));
    CHECK_OK(hal_can_get_status(0, &st));
    CHECK(st.state == HAL_CAN_STATE_ACTIVE && st.tx_errors == 0);
    CHECK_ST(hal_can_recover(0), HAL_ERR_INVALID_STATE);
    CHECK_OK(hal_can_deinit(0));
    hal_dummy_can_set_virtual_node(true);

    // Loopback keeps the frame inside the controller; listen-only cannot send.
    c0.mode = HAL_CAN_MODE_LOOPBACK;
    CHECK_OK(hal_can_init(&c0));
    CHECK_OK(hal_can_send(0, &tx, 10));
    CHECK_OK(hal_can_receive(0, &rx, 0));
    CHECK_OK(hal_can_deinit(0));
    c0.mode = HAL_CAN_MODE_LISTEN_ONLY;
    CHECK_OK(hal_can_init(&c0));
    CHECK_ST(hal_can_send(0, &tx, 10), HAL_ERR_INVALID_STATE);
    CHECK_OK(hal_can_deinit(0));
}

// ---------------------------------------------------------------------------------------------
// 1-Wire
// ---------------------------------------------------------------------------------------------

static uint8_t crc8(const uint8_t *d, size_t n) {
    uint8_t crc = 0;
    for (size_t i = 0; i < n; i++) {
        uint8_t b = d[i];
        for (int k = 0; k < 8; k++) {
            uint8_t mix = (uint8_t)((crc ^ b) & 1u);
            crc >>= 1;
            if (mix) {
                crc ^= 0x8Cu;
            }
            b >>= 1;
        }
    }
    return crc;
}

// Standard 1-Wire search step. Returns true if a device was found.
static bool ow_search(hal_onewire_t *ow, uint8_t rom[8], int *last_disc, bool *last_flag) {
    int id_bit_number = 1;
    int last_zero = 0;
    int rom_byte_number = 0;
    uint8_t rom_byte_mask = 1;
    bool presence = false;
    if (*last_flag) {
        return false;
    }
    hal_onewire_reset(ow, &presence);
    if (!presence) {
        return false;
    }
    hal_onewire_write_byte(ow, 0xF0);
    do {
        bool id_bit;
        bool cmp_id_bit;
        bool dir;
        hal_onewire_read_bit(ow, &id_bit);
        hal_onewire_read_bit(ow, &cmp_id_bit);
        if (id_bit && cmp_id_bit) {
            return false;
        }
        if (id_bit != cmp_id_bit) {
            dir = id_bit;
        } else {
            if (id_bit_number < *last_disc) {
                dir = (rom[rom_byte_number] & rom_byte_mask) != 0;
            } else {
                dir = (id_bit_number == *last_disc);
            }
            if (!dir) {
                last_zero = id_bit_number;
            }
        }
        if (dir) {
            rom[rom_byte_number] |= rom_byte_mask;
        } else {
            rom[rom_byte_number] &= (uint8_t)~rom_byte_mask;
        }
        hal_onewire_write_bit(ow, dir);
        id_bit_number++;
        rom_byte_mask = (uint8_t)(rom_byte_mask << 1);
        if (rom_byte_mask == 0) {
            rom_byte_number++;
            rom_byte_mask = 1;
        }
    } while (rom_byte_number < 8);
    *last_disc = last_zero;
    if (last_zero == 0) {
        *last_flag = true;
    }
    return true;
}

static void test_onewire(void) {
    hal_onewire_t ow = {0, NULL};
    uint8_t roms[4][8];
    int found = 0;
    int last_disc = 0;
    bool last_flag = false;
    uint8_t rom[8] = {0};
    bool presence = false;
    TEST_SECTION("onewire");
    CHECK_ST(hal_onewire_init(&ow, 9999), HAL_ERR_INVALID_ARG);
    CHECK_OK(hal_onewire_init(&ow, 5));
    CHECK_OK(hal_onewire_reset(&ow, &presence));
    CHECK(presence);
    while (found < 4 && ow_search(&ow, rom, &last_disc, &last_flag)) {
        memcpy(roms[found++], rom, 8);
    }
    CHECK(found == HAL_DUMMY_ONEWIRE_DEVICES);
    for (int i = 0; i < found; i++) {
        CHECK(roms[i][0] == 0x28 && crc8(roms[i], 8) == 0);
    }
    CHECK(found < 2 || memcmp(roms[0], roms[1], 8) != 0);
    // Temperature of the second device: start a conversion, wait for it, read the scratchpad.
    CHECK_OK(hal_dummy_onewire_set_temperature(1, 23500));
    CHECK_ST(hal_dummy_onewire_set_temperature(HAL_DUMMY_ONEWIRE_DEVICES, 0), HAL_ERR_INVALID_ARG);
    CHECK_OK(hal_onewire_reset(&ow, &presence));
    CHECK_OK(hal_onewire_write_byte(&ow, 0x55));
    for (int i = 0; i < 8; i++) {
        CHECK_OK(hal_onewire_write_byte(&ow, roms[1][i]));
    }
    CHECK_OK(hal_onewire_write_byte(&ow, 0x44));
    {
        bool bit = true;
        int polls = 0;
        CHECK_OK(hal_onewire_read_bit(&ow, &bit));
        CHECK(!bit);
        while (!bit && polls < 200) {
            dummy_sleep_us(10000);
            hal_onewire_read_bit(&ow, &bit);
            polls++;
        }
        CHECK(bit);
        CHECK(polls >= 60);
    }
    CHECK_OK(hal_onewire_reset(&ow, &presence));
    CHECK_OK(hal_onewire_write_byte(&ow, 0x55));
    for (int i = 0; i < 8; i++) {
        CHECK_OK(hal_onewire_write_byte(&ow, roms[1][i]));
    }
    CHECK_OK(hal_onewire_write_byte(&ow, 0xBE));
    {
        uint8_t sp[9];
        for (int i = 0; i < 9; i++) {
            CHECK_OK(hal_onewire_read_byte(&ow, &sp[i]));
        }
        CHECK(crc8(sp, 9) == 0);
        CHECK(((int16_t)(sp[0] | (sp[1] << 8))) == 376); // 23.5 degrees in 1/16 steps
    }
    CHECK_OK(hal_onewire_deinit(&ow));
    CHECK_ST(hal_onewire_reset(&ow, &presence), HAL_ERR_INVALID_STATE);
}

// ---------------------------------------------------------------------------------------------
// USB CDC and I2S
// ---------------------------------------------------------------------------------------------

static void test_usb_i2s(void) {
    uint8_t buf[16];
    size_t n = 0;
    size_t stored = 0;
    bool connected = false;
    TEST_SECTION("usb_cdc");
    setenv("HAL_DUMMY_USB_CDC", "loop", 1);
    CHECK_ST(hal_usb_cdc_write("x", 1, 10), HAL_ERR_INVALID_STATE);
    CHECK_OK(hal_usb_cdc_init());
    CHECK_OK(hal_usb_cdc_connected(&connected));
    CHECK(connected);
    CHECK_OK(hal_usb_cdc_write("hello", 5, 100));
    CHECK_OK(hal_usb_cdc_read(buf, sizeof buf, &n, 500));
    CHECK(n == 5 && memcmp(buf, "hello", 5) == 0);
    CHECK_OK(hal_dummy_usb_cdc_inject("abc", 3, &stored));
    CHECK(stored == 3);
    CHECK_OK(hal_usb_cdc_available(&n));
    CHECK(n == 3);
    CHECK_OK(hal_usb_cdc_read(buf, sizeof buf, &n, 0));
    CHECK(n == 3);
    CHECK_OK(hal_usb_cdc_read(buf, sizeof buf, &n, 20));
    CHECK(n == 0);
    CHECK_OK(hal_usb_cdc_deinit());

    TEST_SECTION("i2s");
    {
        hal_i2s_config_t cfg = {
            0,           HAL_I2S_DIR_DUPLEX, false,           HAL_I2S_FMT_PHILIPS, 16000,           16,
            1,           HAL_PIN_DEFAULT,    HAL_PIN_DEFAULT, HAL_PIN_DEFAULT,     HAL_PIN_DEFAULT, false,
            HAL_PIN_NONE};
        int16_t samples[160];
        uint64_t t0;
        uint64_t t1;
        int peak = 0;
        CHECK_OK(hal_i2s_init(&cfg));
        t0 = dummy_mono_us();
        CHECK_OK(hal_i2s_read(0, samples, sizeof samples, &n, 1000));
        t1 = dummy_mono_us();
        CHECK(n == sizeof samples);
        CHECK(t1 - t0 >= 9000 && t1 - t0 < 100000); // 160 samples at 16 kHz take 10 ms
        for (size_t i = 0; i < 160; i++) {
            int a = samples[i] < 0 ? -samples[i] : samples[i];
            if (a > peak) {
                peak = a;
            }
        }
        CHECK(peak > 7000 && peak < 9000);
        CHECK_OK(hal_i2s_write(0, samples, sizeof samples, &n, 1000));
        CHECK(n == sizeof samples);
        CHECK_ST(hal_i2s_write(0, samples, sizeof samples, &n, 0), HAL_ERR_TIMEOUT);
        CHECK_OK(hal_i2s_deinit(0));
        cfg.bits = 12;
        CHECK_ST(hal_i2s_init(&cfg), HAL_ERR_INVALID_ARG);
    }
}

// ---------------------------------------------------------------------------------------------
// Bluetooth classic and BLE
// ---------------------------------------------------------------------------------------------

static void test_bt(void) {
    uint8_t buf[16];
    size_t n = 0;
    bool connected = false;
    TEST_SECTION("bt_classic");
    unsetenv("HAL_DUMMY_BT_SPP");
    CHECK_ST(hal_bt_spp_init(NULL), HAL_ERR_INVALID_ARG);
    CHECK_OK(hal_bt_spp_init("dummy-spp"));
    CHECK_OK(hal_bt_spp_connected(&connected));
    CHECK(!connected);
    CHECK_OK(hal_bt_spp_write("ping", 4, 2000)); // waits for the host to connect
    CHECK_OK(hal_bt_spp_connected(&connected));
    CHECK(connected);
    CHECK_OK(hal_bt_spp_read(buf, sizeof buf, &n, 500));
    CHECK(n == 4 && memcmp(buf, "ping", 4) == 0);
    CHECK_OK(hal_bt_spp_deinit());
    setenv("HAL_DUMMY_BT_SPP", "none", 1);
    CHECK_OK(hal_bt_spp_init("dummy-spp"));
    CHECK_ST(hal_bt_spp_write("x", 1, 30), HAL_ERR_TIMEOUT);
    CHECK_OK(hal_dummy_bt_spp_sim_connect(true));
    CHECK_OK(hal_dummy_bt_spp_sim_send("hi", 2, NULL));
    CHECK_OK(hal_bt_spp_available(&n));
    CHECK(n == 2);
    CHECK_OK(hal_bt_spp_read(buf, sizeof buf, &n, 0));
    CHECK(n == 2 && buf[0] == 'h');
    CHECK_OK(hal_bt_spp_write("out", 3, 10));
    CHECK_OK(hal_dummy_bt_spp_sim_recv(buf, sizeof buf, &n));
    CHECK(n == 3 && memcmp(buf, "out", 3) == 0);
    CHECK_OK(hal_dummy_bt_spp_sim_connect(false));
    CHECK_OK(hal_bt_spp_deinit());
}

static volatile int g_ble_connected;
static volatile int g_ble_disconnected;
static volatile int g_ble_subscribed;
static volatile int g_ble_scan_done;
static volatile int g_ble_results;
static volatile int g_ble_written;
static uint8_t g_ble_wr[8];
static size_t g_ble_wr_len;
static volatile int g_ble_notified;
static hal_ble_addr_t g_ble_first;

static void ble_event(hal_ble_event_t ev, void *arg) {
    (void)arg;
    if (ev == HAL_BLE_EVENT_CONNECTED) {
        g_ble_connected++;
    } else if (ev == HAL_BLE_EVENT_DISCONNECTED) {
        g_ble_disconnected++;
    } else if (ev == HAL_BLE_EVENT_SUBSCRIBE) {
        g_ble_subscribed++;
    } else if (ev == HAL_BLE_EVENT_SCAN_DONE) {
        g_ble_scan_done++;
    }
}

static void ble_write(uint16_t handle, const uint8_t *data, size_t len, void *arg) {
    (void)handle;
    (void)arg;
    g_ble_wr_len = len;
    memcpy(g_ble_wr, data, len);
    g_ble_written++;
}

static void ble_notify_hook(uint16_t handle, const uint8_t *data, size_t len, void *arg) {
    (void)handle;
    (void)data;
    (void)len;
    (void)arg;
    g_ble_notified++;
}

static void ble_scan(const hal_ble_scan_result_t *r, void *arg) {
    (void)arg;
    if (g_ble_results == 0) {
        g_ble_first = r->addr;
    }
    g_ble_results++;
}

static void test_ble(void) {
    hal_ble_char_t chars[2] = {
        {hal_ble_uuid16(0xFF01), HAL_BLE_PROP_WRITE, 0, 8},
        {hal_ble_uuid16(0xFF02), (hal_ble_char_prop_t)(HAL_BLE_PROP_READ | HAL_BLE_PROP_NOTIFY), 0, 8},
    };
    hal_ble_service_t svc = {hal_ble_uuid16(0xFF00), chars, 2};
    hal_ble_adv_params_t adv = {"dummy", 100, true, NULL, 0};
    hal_ble_adv_params_t too_big = {"a-name-that-is-long-enough-to-overflow", 100, true, (const uint8_t *)"0123456789",
                                    10};
    bool connected = false;
    TEST_SECTION("ble");
    CHECK_ST(hal_ble_start_advertising(&adv), HAL_ERR_INVALID_STATE);
    CHECK_OK(hal_ble_init("dummy-ble"));
    CHECK_OK(hal_ble_set_event_callback(ble_event, NULL));
    CHECK_OK(hal_ble_set_write_callback(ble_write, NULL));
    hal_dummy_ble_sim_set_notify_hook(ble_notify_hook, NULL);
    CHECK_OK(hal_ble_add_service(&svc));
    CHECK(chars[0].handle >= 0x10 && chars[1].handle > chars[0].handle);
    CHECK_ST(hal_ble_start_advertising(&too_big), HAL_ERR_INVALID_ARG);
    CHECK_ST(hal_dummy_ble_sim_central_connect(), HAL_ERR_INVALID_STATE);
    CHECK_OK(hal_ble_start_advertising(&adv));
    CHECK_OK(hal_dummy_ble_sim_central_connect());
    CHECK(g_ble_connected == 1);
    CHECK_OK(hal_ble_get_connected(&connected, NULL));
    CHECK(connected);
    CHECK_ST(hal_ble_notify(chars[1].handle, "x", 1), HAL_ERR_INVALID_STATE); // nobody subscribed yet
    CHECK_OK(hal_dummy_ble_sim_central_subscribe(chars[1].handle, true));
    CHECK_ST(hal_dummy_ble_sim_central_subscribe(chars[0].handle, true), HAL_ERR_NOT_SUPPORTED);
    CHECK_OK(hal_ble_notify(chars[1].handle, "x", 1));
    CHECK(g_ble_notified == 1);
    CHECK_OK(hal_dummy_ble_sim_central_write(chars[0].handle, "abc", 3));
    CHECK(g_ble_written == 1 && g_ble_wr_len == 3 && memcmp(g_ble_wr, "abc", 3) == 0);
    CHECK_ST(hal_dummy_ble_sim_central_write(chars[1].handle, "abc", 3), HAL_ERR_NOT_SUPPORTED);
    CHECK_ST(hal_dummy_ble_sim_central_write(0x7777, "abc", 3), HAL_ERR_NOT_FOUND);
    CHECK_OK(hal_dummy_ble_sim_central_disconnect());
    CHECK(g_ble_disconnected == 1);

    // Central role: scan, then connect to what was found.
    CHECK_OK(hal_ble_scan_start(450, ble_scan, NULL));
    dummy_sleep_us(700000);
    CHECK(g_ble_results >= 3);
    CHECK(g_ble_scan_done == 1);
    CHECK_OK(hal_ble_connect(&g_ble_first, 1000));
    CHECK_OK(hal_ble_get_connected(&connected, NULL));
    CHECK(connected);
    CHECK_ST(hal_ble_connect(&g_ble_first, 1000), HAL_ERR_BUSY);
    CHECK_OK(hal_ble_disconnect());
    {
        hal_ble_addr_t unknown = {{9, 9, 9, 9, 9, 9}, true};
        CHECK_ST(hal_ble_connect(&unknown, 1000), HAL_ERR_NOT_FOUND);
    }
    CHECK_OK(hal_ble_deinit());
}

// ---------------------------------------------------------------------------------------------
// WiFi and sockets
// ---------------------------------------------------------------------------------------------

static volatile int g_wifi_got_ip;
static volatile int g_wifi_disc;
static volatile int g_wifi_ap_join;
static volatile int g_wifi_in_isr = 0;

static void wifi_event(hal_wifi_event_t ev, void *arg) {
    (void)arg;
    g_wifi_in_isr |= dummy_in_isr();
    if (ev == HAL_WIFI_EVENT_GOT_IP) {
        g_wifi_got_ip++;
    } else if (ev == HAL_WIFI_EVENT_DISCONNECTED) {
        g_wifi_disc++;
    } else if (ev == HAL_WIFI_EVENT_AP_STA_CONNECTED) {
        g_wifi_ap_join++;
    }
}

static void wait_for(volatile int *flag, int want, int max_ms) {
    for (int i = 0; i < max_ms / 10 && *flag < want; i++) {
        dummy_sleep_us(10000);
    }
}

static void test_wifi(void) {
    hal_wifi_scan_result_t res[8];
    size_t found = 0;
    hal_wifi_sta_config_t sta;
    hal_wifi_ap_config_t ap;
    hal_wifi_status_t status;
    uint8_t mac[HAL_WIFI_MAC_LEN];
    bool saw_open = false;
    TEST_SECTION("wifi");
    setenv("HAL_DUMMY_WIFI_SSID", "MyLab", 1);
    CHECK_ST(hal_wifi_scan(res, 8, &found, 500), HAL_ERR_INVALID_STATE);
    CHECK_OK(hal_wifi_init(HAL_WIFI_MODE_STA));
    CHECK_OK(hal_wifi_set_event_callback(wifi_event, NULL));
    CHECK_OK(hal_wifi_scan(res, 8, &found, 500));
    CHECK(found == 4);
    for (size_t i = 0; i < found; i++) {
        saw_open = saw_open || (strcmp(res[i].ssid, "DummyNet-Open") == 0 && res[i].security == HAL_WIFI_SEC_OPEN);
    }
    CHECK(saw_open);
    CHECK_OK(hal_wifi_scan(res, 2, &found, 500));
    CHECK(found == 2);
    CHECK_ST(hal_wifi_scan(res, 8, &found, 10), HAL_ERR_TIMEOUT);
    memset(&sta, 0, sizeof sta);
    snprintf(sta.ssid, sizeof sta.ssid, "DummyNet-Open");
    CHECK_OK(hal_wifi_connect(&sta));
    CHECK_OK(hal_wifi_get_status(&status));
    CHECK(status.state == HAL_WIFI_STATE_CONNECTING);
    wait_for(&g_wifi_got_ip, 1, 2000);
    CHECK(g_wifi_got_ip == 1);
    CHECK_OK(hal_wifi_get_status(&status));
    CHECK(status.state == HAL_WIFI_STATE_CONNECTED && strcmp(status.ssid, "DummyNet-Open") == 0);
    CHECK(!hal_ipv4_is_unset(status.ip));
    CHECK_OK(hal_wifi_get_mac(mac));
    CHECK(memcmp(mac, status.mac, HAL_WIFI_MAC_LEN) == 0);
    CHECK_OK(hal_wifi_disconnect());
    wait_for(&g_wifi_disc, 1, 500);
    CHECK(g_wifi_disc == 1);
    CHECK_OK(hal_wifi_get_status(&status));
    CHECK(status.state == HAL_WIFI_STATE_DISCONNECTED);
    // A secured network needs a real password; an unknown one is reported as a failed connection.
    snprintf(sta.ssid, sizeof sta.ssid, "DummyNet-WPA2");
    snprintf(sta.password, sizeof sta.password, "short");
    CHECK_OK(hal_wifi_connect(&sta));
    wait_for(&g_wifi_disc, 2, 2000);
    CHECK(g_wifi_disc == 2);
    snprintf(sta.ssid, sizeof sta.ssid, "NoSuchNetwork");
    CHECK_OK(hal_wifi_connect(&sta));
    wait_for(&g_wifi_disc, 3, 2000);
    CHECK(g_wifi_disc == 3);
    snprintf(sta.ssid, sizeof sta.ssid, "MyLab");
    snprintf(sta.password, sizeof sta.password, "longenoughpw");
    sta.use_static_ip = true;
    sta.ip = HAL_IPV4(10, 1, 2, 3);
    sta.gateway = HAL_IPV4(10, 1, 2, 1);
    sta.netmask = HAL_IPV4(255, 255, 255, 0);
    CHECK_OK(hal_wifi_connect(&sta));
    wait_for(&g_wifi_got_ip, 2, 2000);
    CHECK_OK(hal_wifi_get_status(&status));
    CHECK(status.state == HAL_WIFI_STATE_CONNECTED && status.ip.a == 10 && status.ip.d == 3);
    CHECK_ST(hal_wifi_start_ap(&(hal_wifi_ap_config_t){"ap", "", HAL_WIFI_SEC_OPEN, 1, 0, false, {0, 0, 0, 0}}),
             HAL_ERR_INVALID_STATE);
    CHECK_ST(hal_wifi_set_hostname("bad name"), HAL_ERR_INVALID_ARG);
    CHECK_OK(hal_wifi_set_hostname("my-mcu"));
    CHECK(g_wifi_in_isr == 0);
    CHECK_OK(hal_wifi_deinit());
    CHECK_OK(hal_wifi_get_status(&status));
    CHECK(status.state == HAL_WIFI_STATE_DOWN);

    CHECK_OK(hal_wifi_init(HAL_WIFI_MODE_STA_AP));
    memset(&ap, 0, sizeof ap);
    snprintf(ap.ssid, sizeof ap.ssid, "mcu-ap");
    ap.security = HAL_WIFI_SEC_WPA2_PSK;
    snprintf(ap.password, sizeof ap.password, "short");
    CHECK_ST(hal_wifi_start_ap(&ap), HAL_ERR_INVALID_ARG);
    snprintf(ap.password, sizeof ap.password, "password123");
    CHECK_OK(hal_wifi_start_ap(&ap));
    CHECK_OK(hal_wifi_get_status(&status));
    CHECK(status.state == HAL_WIFI_STATE_AP_UP && status.ip.d == 1);
    CHECK_OK(hal_dummy_wifi_sim_ap_client(true));
    wait_for(&g_wifi_ap_join, 1, 500);
    CHECK(g_wifi_ap_join == 1);
    CHECK_OK(hal_dummy_wifi_sim_ap_client(false));
    CHECK_ST(hal_dummy_wifi_sim_ap_client(false), HAL_ERR_INVALID_STATE);
    CHECK_OK(hal_wifi_stop_ap());
    CHECK_ST(hal_dummy_wifi_sim_ap_client(true), HAL_ERR_INVALID_STATE);
    CHECK_OK(hal_wifi_deinit());
}

static void test_net(void) {
    hal_net_socket_t srv = {HAL_NET_TCP, NULL};
    hal_net_socket_t cli = {HAL_NET_TCP, NULL};
    hal_net_socket_t acc = {HAL_NET_TCP, NULL};
    hal_net_socket_t u1 = {HAL_NET_UDP, NULL};
    hal_net_socket_t u2 = {HAL_NET_UDP, NULL};
    hal_ipv4_t lo = HAL_IPV4(127, 0, 0, 1);
    hal_ipv4_t peer = {0, 0, 0, 0};
    hal_ipv4_t ip = {0, 0, 0, 0};
    uint16_t sport = 0;
    uint8_t buf[32];
    size_t n = 0;
    bool connected = false;
    uint16_t port = (uint16_t)(30000u + (unsigned)getpid() % 20000u);
    TEST_SECTION("net");
    CHECK_OK(hal_net_resolve("127.0.0.1", &ip, 100));
    CHECK(ip.a == 127 && ip.d == 1);
    CHECK_OK(hal_net_resolve("localhost", &ip, 3000));
    CHECK(ip.a == 127);
    CHECK_ST(hal_net_resolve("no-such-host.invalid", &ip, 5000), HAL_ERR_NOT_FOUND);
    // TCP
    CHECK_OK(hal_net_socket_open(HAL_NET_TCP, &srv));
    CHECK_OK(hal_net_bind(&srv, port));
    CHECK_OK(hal_net_listen(&srv, 2));
    CHECK_ST(hal_net_accept(&srv, &acc, &peer, 20), HAL_ERR_TIMEOUT);
    CHECK_OK(hal_net_socket_open(HAL_NET_TCP, &cli));
    CHECK_OK(hal_net_connect(&cli, lo, port, 1000));
    CHECK_OK(hal_net_accept(&srv, &acc, &peer, 1000));
    CHECK(peer.a == 127);
    CHECK_OK(hal_net_send(&cli, "hello", 5, &n, 1000));
    CHECK(n == 5);
    CHECK_OK(hal_net_recv(&acc, buf, sizeof buf, &n, 1000));
    CHECK(n == 5 && memcmp(buf, "hello", 5) == 0);
    CHECK_OK(hal_net_recv(&acc, buf, sizeof buf, &n, 20));
    CHECK(n == 0);
    CHECK_OK(hal_net_is_connected(&acc, &connected));
    CHECK(connected);
    CHECK_OK(hal_net_socket_close(&cli));
    dummy_sleep_us(50000);
    CHECK_OK(hal_net_is_connected(&acc, &connected));
    CHECK(!connected);
    CHECK_OK(hal_net_socket_close(&acc));
    CHECK_OK(hal_net_socket_close(&srv));
    CHECK_ST(hal_net_socket_close(&srv), HAL_ERR_INVALID_STATE);
    CHECK_OK(hal_net_socket_open(HAL_NET_TCP, &cli));
    CHECK_ST(hal_net_connect(&cli, lo, port, 1000), HAL_ERR_IO); // nobody listens any more
    CHECK_OK(hal_net_socket_close(&cli));
    // UDP
    CHECK_OK(hal_net_socket_open(HAL_NET_UDP, &u1));
    CHECK_OK(hal_net_socket_open(HAL_NET_UDP, &u2));
    CHECK_OK(hal_net_bind(&u1, (uint16_t)(port + 1)));
    CHECK_OK(hal_net_sendto(&u2, "dgram", 5, lo, (uint16_t)(port + 1), &n));
    CHECK(n == 5);
    CHECK_OK(hal_net_recvfrom(&u1, buf, sizeof buf, &n, &peer, &sport, 1000));
    CHECK(n == 5 && memcmp(buf, "dgram", 5) == 0 && peer.a == 127 && sport != 0);
    CHECK_ST(hal_net_sendto(&srv, "x", 1, lo, port, &n), HAL_ERR_INVALID_STATE);
    CHECK_OK(hal_net_socket_close(&u1));
    CHECK_OK(hal_net_socket_close(&u2));
}

int main(void) {
    test_can();
    test_onewire();
    test_usb_i2s();
    test_bt();
    test_ble();
    test_wifi();
    test_net();
    return test_finish();
}
