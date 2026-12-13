#include "test_util.h"

static volatile int g_dma_done;
static volatile int g_alarm_fired;
static volatile int g_alarm_in_isr;

static void dma_cb(hal_status_t st, void *arg) {
    (void)arg;
    if (st == HAL_OK) {
        g_dma_done = 1;
    }
}

static void alarm_cb(void *arg) {
    (void)arg;
    g_alarm_in_isr = dummy_in_isr();
    g_alarm_fired = 1;
}

static void test_nvm(void) {
    uint32_t v = 0;
    uint8_t blob[5] = {1, 2, 3, 4, 5};
    uint8_t back[8];
    size_t len = sizeof back;
    TEST_SECTION("nvm");
    CHECK_ST(hal_nvm_set_u32("app", "boots", 1), HAL_ERR_INVALID_STATE);
    CHECK_OK(hal_nvm_init());
    CHECK_OK(hal_nvm_erase_all("app"));
    CHECK_ST(hal_nvm_get_u32("app", "boots", &v), HAL_ERR_NOT_FOUND);
    CHECK_OK(hal_nvm_set_u32("app", "boots", 0xDEADBEEFu));
    CHECK_OK(hal_nvm_get_u32("app", "boots", &v));
    CHECK(v == 0xDEADBEEFu);
    CHECK_OK(hal_nvm_set_u32(NULL, "x", 7));
    CHECK_OK(hal_nvm_get_u32("default", "x", &v));
    CHECK(v == 7u);
    CHECK_OK(hal_nvm_set_blob("app", "cfg", blob, sizeof blob));
    CHECK_OK(hal_nvm_get_blob("app", "cfg", back, &len));
    CHECK(len == 5u && memcmp(back, blob, 5) == 0);
    len = 0;
    CHECK_OK(hal_nvm_get_blob("app", "cfg", NULL, &len));
    CHECK(len == 5u);
    len = 2;
    CHECK_ST(hal_nvm_get_blob("app", "cfg", back, &len), HAL_ERR_OVERFLOW);
    CHECK(len == 5u);
    CHECK_ST(hal_nvm_get_u32("app", "cfg", &v), HAL_ERR_INVALID_STATE);
    CHECK_ST(hal_nvm_set_u32("app", "this_key_is_way_too_long", 1), HAL_ERR_INVALID_ARG);
    CHECK_ST(hal_nvm_set_u32("app", "bad/key", 1), HAL_ERR_INVALID_ARG);
    CHECK_ST(hal_nvm_set_u32("app", "..", 1), HAL_ERR_INVALID_ARG);
    CHECK_OK(hal_nvm_erase("app", "boots"));
    CHECK_ST(hal_nvm_erase("app", "boots"), HAL_ERR_NOT_FOUND);
    CHECK_OK(hal_nvm_erase_all("app"));
    CHECK_ST(hal_nvm_get_blob("app", "cfg", back, &len), HAL_ERR_NOT_FOUND);
    CHECK_OK(hal_nvm_commit());
}

static void test_flash(void) {
    hal_flash_info_t info;
    uint8_t buf[16];
    uint8_t data[8] = {0x12, 0x34, 0x56, 0x78, 0x9A, 0xBC, 0xDE, 0xF0};
    TEST_SECTION("flash");
    CHECK_OK(hal_flash_get_info(0, &info));
    CHECK(info.size == HAL_DUMMY_FLASH0_BYTES && info.erase_size == HAL_DUMMY_FLASH_ERASE_BYTES &&
          info.erased_value == 0xFFu);
    CHECK(!info.read_only);
    CHECK_OK(hal_flash_get_info(2, &info));
    CHECK(info.read_only);
    CHECK_ST(hal_flash_get_info(3, &info), HAL_ERR_INVALID_ARG);
    CHECK_OK(hal_flash_erase(0, 0, 2 * HAL_DUMMY_FLASH_ERASE_BYTES));
    CHECK_OK(hal_flash_read(0, 0, buf, sizeof buf));
    for (size_t i = 0; i < sizeof buf; i++) {
        CHECK(buf[i] == 0xFFu);
    }
    CHECK_OK(hal_flash_write(0, 8, data, sizeof data));
    CHECK_OK(hal_flash_read(0, 8, buf, sizeof data));
    CHECK(memcmp(buf, data, sizeof data) == 0);
    // Writing over written data can only clear bits: a 0 -> 1 change fails and leaves the AND result.
    CHECK_ST(hal_flash_write(0, 8, data, 0), HAL_OK);
    {
        uint8_t ones[4] = {0xFF, 0xFF, 0xFF, 0xFF};
        CHECK_ST(hal_flash_write(0, 8, ones, 4), HAL_ERR_IO);
        CHECK_OK(hal_flash_read(0, 8, buf, 4));
        CHECK(memcmp(buf, data, 4) == 0);
    }
    CHECK_ST(hal_flash_write(0, 9, data, 4), HAL_ERR_ALIGN);
    CHECK_ST(hal_flash_write(0, 8, data, 3), HAL_ERR_ALIGN);
    CHECK_ST(hal_flash_erase(0, 4, HAL_DUMMY_FLASH_ERASE_BYTES), HAL_ERR_ALIGN);
    CHECK_ST(hal_flash_write(0, HAL_DUMMY_FLASH0_BYTES - 4, data, 8), HAL_ERR_INVALID_ARG);
    CHECK_ST(hal_flash_write(2, 0, data, 4), HAL_ERR_PROTECTED);
    CHECK_ST(hal_flash_erase(2, 0, HAL_DUMMY_FLASH_ERASE_BYTES), HAL_ERR_PROTECTED);
    CHECK_OK(hal_flash_read(2, 0, buf, 8));
    CHECK_OK(hal_flash_erase(0, 0, HAL_DUMMY_FLASH_ERASE_BYTES));
    CHECK_OK(hal_flash_read(0, 8, buf, 4));
    CHECK(buf[0] == 0xFFu);
}

static void test_rtc(void) {
    hal_datetime_t a;
    hal_datetime_t b;
    hal_datetime_t when;
    bool valid = false;
    TEST_SECTION("rtc");
    CHECK_ST(hal_rtc_get(&a), HAL_ERR_INVALID_STATE);
    CHECK_OK(hal_rtc_init());
    CHECK_OK(hal_rtc_is_valid(&valid));
    CHECK(valid);
    CHECK_OK(hal_rtc_get(&a));
    CHECK(a.year >= 2020 && a.month >= 1 && a.month <= 12);
    when = (hal_datetime_t){2030, 1, 15, 12, 30, 0, 2};
    CHECK_OK(hal_rtc_set(&when));
    CHECK_OK(hal_rtc_get(&b));
    CHECK(b.year == 2030 && b.month == 1 && b.day == 15 && b.hour == 12 && b.minute == 30);
    CHECK_ST(hal_rtc_set_calibration(5000), HAL_ERR_INVALID_ARG);
    CHECK_OK(hal_rtc_set_calibration(100));
    // An alarm in the past is refused; one in the near future calls back in interrupt context.
    when = (hal_datetime_t){2020, 1, 1, 0, 0, 0, 3};
    CHECK_ST(hal_rtc_set_alarm(&when, alarm_cb, NULL), HAL_ERR_INVALID_ARG);
    when = (hal_datetime_t){2030, 1, 15, 12, 30, 2, 2};
    CHECK_OK(hal_rtc_set_alarm(&when, alarm_cb, NULL));
    dummy_sleep_us(2800000);
    CHECK(g_alarm_fired == 1);
    CHECK(g_alarm_in_isr == 1);
    when = (hal_datetime_t){2031, 1, 1, 0, 0, 0, 3};
    CHECK_OK(hal_rtc_set_alarm(&when, alarm_cb, NULL));
    CHECK_OK(hal_rtc_cancel_alarm());
}

static void test_rng_dma(void) {
    uint8_t a[32] = {0};
    uint8_t b[32] = {0};
    uint32_t src[64];
    uint32_t dst[64];
    uint32_t r = 0;
    TEST_SECTION("rng");
    CHECK_OK(hal_rng_get(a, sizeof a));
    CHECK_OK(hal_rng_get(b, sizeof b));
    CHECK(memcmp(a, b, sizeof a) != 0);
    CHECK_OK(hal_rng_u32(&r));
    CHECK_ST(hal_rng_get(NULL, 4), HAL_ERR_INVALID_ARG);
    TEST_SECTION("dma");
    for (uint32_t i = 0; i < 64; i++) {
        src[i] = i * 3u + 1u;
        dst[i] = 0;
    }
    CHECK_OK(hal_dma_memcpy(dst, src, sizeof src, 100));
    CHECK(memcmp(dst, src, sizeof src) == 0);
    CHECK_ST(hal_dma_memcpy((uint8_t *)dst + 1, src, 8, 100), HAL_ERR_ALIGN);
    CHECK_ST(hal_dma_memcpy(dst, src, 6, 100), HAL_ERR_ALIGN);
    CHECK_ST(hal_dma_memcpy(src + 1, src, 16, 100), HAL_ERR_INVALID_ARG);
    memset(dst, 0, sizeof dst);
    CHECK_OK(hal_dma_memcpy_async(dst, src, sizeof src, dma_cb, NULL));
    for (int i = 0; i < 100 && !g_dma_done; i++) {
        dummy_sleep_us(10000);
    }
    CHECK(g_dma_done == 1);
    CHECK(memcmp(dst, src, sizeof src) == 0);
}

int main(void) {
    test_nvm();
    test_flash();
    test_rtc();
    test_rng_dma();
    return test_finish();
}
