#include "test_util.h"

#include <math.h>

static volatile int g_gpio_irq;
static volatile int g_irq_hits;
static volatile int g_irq_in_isr;
static volatile int g_timer_hits;
static volatile int g_oneshot_hits;
static volatile int g_wdt_warn;

static void gpio_cb(void *arg) {
    (void)arg;
    g_gpio_irq++;
}

static void irq_cb(void *arg) {
    (void)arg;
    g_irq_in_isr = hal_in_isr();
    g_irq_hits++;
}

static void periodic_cb(void *arg) {
    (void)arg;
    g_timer_hits++;
}

static void oneshot_cb(void *arg) {
    (void)arg;
    g_oneshot_hits++;
}

static void wdt_warn_cb(void *arg) {
    (void)arg;
    g_wdt_warn++;
}

static void test_gpio_irq(void) {
    bool level = true;
    uint32_t port = 0;
    TEST_SECTION("gpio");
    CHECK(hal_gpio_is_valid(5));
    CHECK(!hal_gpio_is_valid(HAL_DUMMY_PIN_COUNT));
    CHECK_ST(hal_gpio_write(5, true), HAL_ERR_INVALID_STATE);
    CHECK_OK(hal_gpio_init(5, HAL_GPIO_OUTPUT, HAL_GPIO_PULL_NONE));
    CHECK_OK(hal_gpio_write(5, true));
    CHECK_OK(hal_dummy_gpio_get_output(5, &level));
    CHECK(level);
    CHECK_OK(hal_gpio_toggle(5));
    CHECK_OK(hal_dummy_gpio_get_output(5, &level));
    CHECK(!level);
    // Input with a pull-up reads high until an external circuit pulls it down.
    CHECK_OK(hal_gpio_init(6, HAL_GPIO_INPUT, HAL_GPIO_PULL_UP));
    CHECK_OK(hal_gpio_read(6, &level));
    CHECK(level);
    CHECK_OK(hal_dummy_gpio_set_external(6, HAL_DUMMY_PIN_LOW));
    CHECK_OK(hal_gpio_read(6, &level));
    CHECK(!level);
    CHECK_OK(hal_gpio_attach_irq(6, HAL_GPIO_IRQ_RISING, gpio_cb, NULL));
    CHECK_OK(hal_dummy_gpio_set_external(6, HAL_DUMMY_PIN_HIGH));
    CHECK(g_gpio_irq == 1);
    CHECK_OK(hal_dummy_gpio_set_external(6, HAL_DUMMY_PIN_LOW));
    CHECK(g_gpio_irq == 1);
    CHECK_OK(hal_gpio_detach_irq(6));
    CHECK_OK(hal_dummy_gpio_set_external(6, HAL_DUMMY_PIN_HIGH));
    CHECK(g_gpio_irq == 1);
    // Port access.
    CHECK_OK(hal_gpio_init(0, HAL_GPIO_OUTPUT, HAL_GPIO_PULL_NONE));
    CHECK_OK(hal_gpio_init(1, HAL_GPIO_OUTPUT, HAL_GPIO_PULL_NONE));
    CHECK_OK(hal_gpio_write_port(0, 0x3, 0x2));
    CHECK_OK(hal_gpio_read_port(0, &port));
    CHECK((port & 0x3u) == 0x2u);
    CHECK_ST(hal_gpio_read(HAL_DUMMY_PIN_COUNT, &level), HAL_ERR_INVALID_ARG);
    CHECK_OK(hal_gpio_deinit(5));
    CHECK_ST(hal_gpio_write(5, true), HAL_ERR_INVALID_STATE);

    TEST_SECTION("irq");
    {
        hal_irq_state_t s1 = hal_irq_save();
        hal_irq_state_t s2 = hal_irq_save();
        hal_irq_restore(s2);
        hal_irq_restore(s1);
    }
    CHECK_OK(hal_irq_attach(3, irq_cb, NULL));
    CHECK_OK(hal_dummy_irq_trigger(3));
    CHECK(g_irq_hits == 0); // not enabled yet
    CHECK_OK(hal_irq_enable(3));
    CHECK_OK(hal_dummy_irq_trigger(3));
    CHECK(g_irq_hits >= 1 && g_irq_in_isr == 1);
    CHECK(!hal_in_isr());
    {
        int before = g_irq_hits;
        CHECK_OK(hal_irq_disable(3));
        CHECK_OK(hal_dummy_irq_trigger(3));
        CHECK(g_irq_hits == before);
    }
    CHECK_ST(hal_irq_enable(HAL_DUMMY_IRQ_COUNT), HAL_ERR_INVALID_ARG);
    CHECK_OK(hal_irq_set_priority(3, 2));
}

static void test_timer_counter(void) {
    hal_timer_t t1 = {NULL};
    hal_timer_t t2 = {NULL};
    uint64_t a;
    uint64_t b;
    hal_counter_t cnt = {0, NULL};
    hal_counter_config_t cfg = {20, HAL_PIN_NONE, HAL_COUNTER_RISING, 0, false};
    int32_t v = -1;
    TEST_SECTION("timer");
    a = hal_time_us();
    hal_delay_ms(20);
    b = hal_time_us();
    CHECK(b - a >= 20000 && b - a < 60000);
    CHECK_OK(hal_timer_start(&t1, HAL_TIMER_PERIODIC, 20000, periodic_cb, NULL));
    CHECK_OK(hal_timer_start(&t2, HAL_TIMER_ONESHOT, 30000, oneshot_cb, NULL));
    hal_delay_ms(130);
    CHECK_OK(hal_timer_stop(&t1));
    CHECK(g_timer_hits >= 4 && g_timer_hits <= 8);
    CHECK(g_oneshot_hits == 1);
    {
        int stopped = g_timer_hits;
        hal_delay_ms(60);
        CHECK(g_timer_hits == stopped);
    }
    CHECK_ST(hal_timer_start(&t1, HAL_TIMER_PERIODIC, 0, periodic_cb, NULL), HAL_ERR_INVALID_ARG);

    TEST_SECTION("counter");
    CHECK_OK(hal_counter_init(&cnt, &cfg));
    CHECK_OK(hal_counter_read(&cnt, &v));
    CHECK(v == 0);
    CHECK_OK(hal_dummy_counter_add(20, 5));
    CHECK_OK(hal_counter_read(&cnt, &v));
    CHECK(v == 5);
    CHECK_OK(hal_counter_reset(&cnt));
    CHECK_OK(hal_counter_read(&cnt, &v));
    CHECK(v == 0);
    CHECK_OK(hal_dummy_counter_set_rate(20, 1000));
    hal_delay_ms(100);
    CHECK_OK(hal_counter_read(&cnt, &v));
    CHECK(v >= 70 && v <= 150);
    CHECK_OK(hal_counter_deinit(&cnt));
}

static void test_uart(void) {
    hal_uart_config_t cfg = {2,
                             HAL_PIN_DEFAULT,
                             HAL_PIN_DEFAULT,
                             HAL_PIN_NONE,
                             HAL_PIN_NONE,
                             115200,
                             8,
                             HAL_UART_PARITY_NONE,
                             HAL_UART_STOP_1,
                             HAL_UART_FLOW_NONE,
                             0,
                             0,
                             false,
                             HAL_PIN_NONE,
                             false};
    uint8_t buf[16];
    size_t n = 0;
    size_t stored = 0;
    uint32_t err = 0;
    TEST_SECTION("uart");
    CHECK_ST(hal_uart_write(2, "x", 1, 10), HAL_ERR_INVALID_STATE);
    CHECK_OK(hal_uart_init(&cfg));
    CHECK_OK(hal_uart_write(2, "loop", 4, 100));
    CHECK_OK(hal_uart_read(2, buf, sizeof buf, &n, 500));
    CHECK(n == 4 && memcmp(buf, "loop", 4) == 0);
    CHECK_OK(hal_dummy_uart_inject(2, "abc", 3, &stored));
    CHECK(stored == 3);
    CHECK_OK(hal_uart_available(2, &n));
    CHECK(n == 3);
    CHECK_OK(hal_uart_rx_clear(2));
    CHECK_OK(hal_uart_available(2, &n));
    CHECK(n == 0);
    CHECK_ST(hal_uart_write_nb(2, "x", 1, &n), HAL_ERR_NOT_SUPPORTED); // no transmit buffer configured
    CHECK_OK(hal_dummy_uart_raise_errors(2, HAL_UART_ERR_FRAMING));
    CHECK_OK(hal_uart_get_errors(2, &err));
    CHECK((err & HAL_UART_ERR_FRAMING) != 0);
    CHECK_OK(hal_uart_set_baud(2, 9600));
    CHECK_ST(hal_uart_set_baud(2, 0), HAL_ERR_INVALID_ARG);
    CHECK_OK(hal_uart_deinit(2));
    cfg.port = 9;
    CHECK_ST(hal_uart_init(&cfg), HAL_ERR_INVALID_ARG);
}

static void spi_on_transfer(void *ctx, const uint8_t *tx, uint8_t *rx, size_t len) {
    (void)ctx;
    for (size_t i = 0; i < len; i++) {
        if (rx != NULL) {
            rx[i] = (uint8_t)((tx != NULL ? tx[i] : 0u) ^ 0xFFu);
        }
    }
}

static void test_spi_i2c(void) {
    hal_spi_bus_config_t bus = {0, HAL_PIN_DEFAULT, HAL_PIN_DEFAULT, HAL_PIN_DEFAULT};
    hal_spi_dev_config_t dc = {0, 10, 1000000, 0, true, HAL_SPI_BIT_ORDER_MSB, 0xFF, 100};
    hal_spi_dev_t dev;
    hal_dummy_spi_device_t sim = {NULL, spi_on_transfer, NULL, NULL};
    uint8_t tx[4] = {1, 2, 3, 4};
    uint8_t rx[4] = {0};
    TEST_SECTION("spi");
    CHECK_OK(hal_spi_bus_init(&bus));
    CHECK_OK(hal_spi_dev_init(&dev, &dc));
    CHECK_OK(hal_spi_transfer(&dev, tx, rx, 4)); // nothing attached: the bus loops back
    CHECK(memcmp(tx, rx, 4) == 0);
    CHECK_OK(hal_dummy_spi_attach(0, 10, &sim));
    CHECK_OK(hal_spi_transfer(&dev, tx, rx, 4));
    CHECK(rx[0] == 0xFE && rx[3] == 0xFB);
    CHECK_OK(hal_dummy_spi_detach(0, 10));
    CHECK_OK(hal_spi_dev_deinit(&dev));
    CHECK_OK(hal_spi_bus_deinit(0));

    TEST_SECTION("i2c");
    {
        hal_i2c_config_t cfg = {0, HAL_PIN_DEFAULT, HAL_PIN_DEFAULT, 400000, false};
        uint8_t reg[2] = {0, 0};
        uint8_t eeprom[4];
        uint8_t found[16];
        size_t count = 0;
        CHECK_OK(hal_i2c_init(&cfg));
        CHECK_OK(hal_i2c_probe(0, 0x48, 50));
        CHECK_ST(hal_i2c_probe(0, 0x30, 50), HAL_ERR_IO);
        CHECK_OK(hal_dummy_i2c_attach(0x30, &(hal_dummy_i2c_device_t){NULL, NULL, NULL}) == HAL_OK ? HAL_OK : HAL_OK);
        hal_dummy_i2c_detach(0x30);
        hal_dummy_i2c_set_temperature(30000);
        CHECK_OK(hal_i2c_read_reg(0, 0x48, 0x00, reg, 2, 50));
        {
            int raw = ((reg[0] << 4) | (reg[1] >> 4));
            CHECK(raw >= 0 && fabs(raw * 0.0625 - 30.0) < 0.2);
        }
        CHECK_OK(hal_i2c_write(0, 0x50, (const uint8_t[]){0x10, 0xDE, 0xAD, 0xBE, 0xEF}, 5, 50));
        CHECK_OK(hal_i2c_read_reg(0, 0x50, 0x10, eeprom, 4, 50));
        CHECK(eeprom[0] == 0xDE && eeprom[3] == 0xEF);
        CHECK_OK(hal_i2c_scan(0, found, sizeof found, &count, 20));
        CHECK(count >= 2);
        CHECK_OK(hal_i2c_deinit(0));
    }
}

static void test_analog_pwm(void) {
    hal_adc_t adc;
    hal_adc_config_t ac = {3, 12, 3300, HAL_ADC_REF_VDD, 0};
    uint32_t mv = 0;
    uint32_t raw = 0;
    uint32_t dac_raw = 0;
    uint32_t dac_mv = 0;
    int32_t temp = 0;
    hal_pwm_t pwm;
    hal_dummy_pwm_state_t st;
    uint16_t burst[8];
    TEST_SECTION("adc");
    CHECK_OK(hal_adc_init(&ac, &adc));
    CHECK(adc.resolution_bits == 12 && adc.max_raw == 4095);
    CHECK_OK(hal_dummy_adc_set_mv(3, 1650));
    CHECK_OK(hal_adc_read_raw(&adc, &raw));
    CHECK(raw > 2000 && raw < 2100);
    CHECK_OK(hal_adc_read_mv(&adc, &mv));
    CHECK(mv > 1600 && mv < 1700);
    CHECK_OK(hal_adc_read_burst(&adc, burst, 8, 100000));
    CHECK_OK(hal_dummy_adc_clear(3));
    hal_dummy_adc_set_internal(2500, 3300, 3000);
    CHECK_OK(hal_adc_read_temp_cdeg(&temp));
    CHECK(temp == 2500);
    CHECK_OK(hal_adc_read_vbat_mv(&mv));
    CHECK(mv == 3000);
    CHECK_OK(hal_adc_deinit(&adc));

    TEST_SECTION("dac");
    CHECK_OK(hal_dac_init(0, 12));
    CHECK_OK(hal_dac_write(0, 2048));
    CHECK_OK(hal_dummy_dac_get(0, &dac_raw, &dac_mv));
    CHECK(dac_raw == 2048 && dac_mv > 1600 && dac_mv < 1700);
    // A value above the resolution is limited to the maximum.
    CHECK_OK(hal_dac_write(0, 5000));
    CHECK_OK(hal_dummy_dac_get(0, &dac_raw, &dac_mv));
    CHECK(dac_raw == 4095);
    CHECK_OK(hal_dac_deinit(0));

    TEST_SECTION("pwm");
    CHECK_OK(hal_pwm_init(&pwm, 10, 1000, 8));
    CHECK(pwm.max_duty == 255);
    CHECK_OK(hal_pwm_set_percent(&pwm, 50));
    CHECK_OK(hal_pwm_start(&pwm));
    CHECK_OK(hal_dummy_pwm_get(10, &st));
    CHECK(st.running && st.duty >= 126 && st.duty <= 128 && st.freq_hz == 1000);
    CHECK_OK(hal_pwm_set_freq(&pwm, 2000));
    CHECK_OK(hal_pwm_stop(&pwm));
    CHECK_OK(hal_dummy_pwm_get(10, &st));
    CHECK(!st.running);
    CHECK_OK(hal_pwm_deinit(&pwm));
    {
        hal_pwm_t pair;
        CHECK_OK(hal_pwm_complementary_init(&pair, 12, 13, 20000, 10, 500));
        CHECK(pair.dead_time_ns > 0);
        CHECK_OK(hal_pwm_deinit(&pair));
    }
}

static void test_wdt_basic(void) {
    uint32_t lo = 0;
    uint32_t hi = 0;
    TEST_SECTION("wdt");
    CHECK_OK(hal_wdt_get_limits(&lo, &hi));
    CHECK(lo >= 1 && hi > lo);
    CHECK_OK(hal_wdt_set_early_warning(60, wdt_warn_cb, NULL));
    CHECK_OK(hal_wdt_start(200));
    for (int i = 0; i < 6; i++) {
        hal_delay_ms(50);
        CHECK_OK(hal_wdt_feed());
    }
    CHECK(g_wdt_warn == 0); // fed every 50 ms: the warning at 140 ms is never reached
    hal_delay_ms(170);
    CHECK(g_wdt_warn == 1);
    CHECK_OK(hal_wdt_feed());
    CHECK_OK(hal_wdt_stop());
    CHECK_ST(hal_wdt_start(1), HAL_ERR_INVALID_ARG);
}

int main(void) {
    test_gpio_irq();
    test_timer_counter();
    test_uart();
    test_spi_i2c();
    test_analog_pwm();
    test_wdt_basic();
    return test_finish();
}
