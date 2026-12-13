#include "test_util.h"

#include <ctype.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <termios.h>
#include <unistd.h>

// Tests of the serial backends that need another process or a terminal on the other side: the
// pseudo terminal of the USB CDC device and the standard streams of UART 0.

static void test_pty(void) {
    int pipefd[2];
    int saved_err;
    char line[256] = {0};
    char path[128] = {0};
    ssize_t got;
    int slave;
    uint8_t buf[16];
    size_t n = 0;
    bool connected = true;
    TEST_SECTION("usb_cdc on a pseudo terminal");
    unsetenv("HAL_DUMMY_USB_CDC");
    CHECK(pipe(pipefd) == 0);
    saved_err = dup(STDERR_FILENO);
    dup2(pipefd[1], STDERR_FILENO);
    CHECK_OK(hal_usb_cdc_init());
    dup2(saved_err, STDERR_FILENO);
    close(saved_err);
    close(pipefd[1]);
    got = read(pipefd[0], line, sizeof line - 1);
    close(pipefd[0]);
    CHECK(got > 0);
    {
        const char *p = strstr(line, "/dev/");
        CHECK(p != NULL);
        if (p != NULL) {
            sscanf(p, "%127s", path);
        }
    }
    CHECK_OK(hal_usb_cdc_connected(&connected));
    CHECK(connected); // a fresh pseudo terminal counts as connected until the other side hangs up
    slave = open(path, O_RDWR | O_NOCTTY);
    CHECK(slave >= 0);
    if (slave >= 0) {
        struct termios t;
        tcgetattr(slave, &t);
        cfmakeraw(&t);
        tcsetattr(slave, TCSANOW, &t);
        CHECK(write(slave, "ping", 4) == 4);
        CHECK_OK(hal_usb_cdc_read(buf, sizeof buf, &n, 500));
        CHECK(n == 4 && memcmp(buf, "ping", 4) == 0);
        CHECK_OK(hal_usb_cdc_write("pong", 4, 500));
        {
            uint8_t back[8] = {0};
            ssize_t r = 0;
            for (int i = 0; i < 50 && r < 4; i++) {
                ssize_t k;
                k = read(slave, back + r, (size_t)(4 - r));
                if (k > 0) {
                    r += k;
                }
            }
            CHECK(r == 4 && memcmp(back, "pong", 4) == 0);
        }
        close(slave);
        dummy_sleep_us(100000);
        CHECK_OK(hal_usb_cdc_connected(&connected));
        CHECK(!connected);
    }
    CHECK_OK(hal_usb_cdc_deinit());
}

static void test_stdio(void) {
    int to_child[2];
    int from_child[2];
    pid_t pid;
    TEST_SECTION("uart 0 on the standard streams");
    CHECK(pipe(to_child) == 0 && pipe(from_child) == 0);
    fflush(stdout);
    pid = fork();
    if (pid == 0) {
        hal_uart_config_t cfg = {0,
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
        uint8_t buf[8];
        size_t n = 0;
        dup2(to_child[0], STDIN_FILENO);
        dup2(from_child[1], STDOUT_FILENO);
        close(to_child[1]);
        close(from_child[0]);
        if (hal_uart_init(&cfg) != HAL_OK) {
            _exit(2);
        }
        if (hal_uart_read(0, buf, 4, &n, 2000) != HAL_OK || n == 0) {
            _exit(3);
        }
        for (size_t i = 0; i < n; i++) {
            buf[i] = (uint8_t)toupper(buf[i]);
        }
        hal_uart_write(0, buf, n, 1000);
        hal_uart_flush(0);
        _exit(0);
    } else {
        char out[8] = {0};
        int status = 0;
        ssize_t r = 0;
        close(to_child[0]);
        close(from_child[1]);
        CHECK(write(to_child[1], "abcd", 4) == 4);
        for (int i = 0; i < 100 && r < 4; i++) {
            struct timespec ts = {0, 20000000};
            ssize_t k = read(from_child[0], out + r, (size_t)(4 - r));
            if (k > 0) {
                r += k;
            } else if (k == 0) {
                break;
            } else {
                nanosleep(&ts, NULL);
            }
        }
        CHECK(r == 4 && memcmp(out, "ABCD", 4) == 0);
        close(to_child[1]);
        close(from_child[0]);
        waitpid(pid, &status, 0);
        CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }
}

int main(void) {
    test_pty();
    test_stdio();
    return test_finish();
}
