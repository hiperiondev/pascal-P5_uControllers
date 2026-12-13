#include "example_at.h"

#include <stdlib.h>

#if HAL_ENABLE_UART

#define AT_LINE_MAX  160u
#define AT_RX_BUFFER 512u

static unsigned g_users;

hal_status_t ex_at_open(void) {
    hal_status_t s = HAL_OK;
    if (g_users == 0u) {
        hal_uart_config_t cfg;
        memset(&cfg, 0, sizeof cfg);
        cfg.port = EX_MODULE_UART;
        cfg.tx_pin = HAL_PIN_DEFAULT;
        cfg.rx_pin = HAL_PIN_DEFAULT;
        cfg.rts_pin = HAL_PIN_NONE;
        cfg.cts_pin = HAL_PIN_NONE;
        cfg.baud = EX_MODULE_BAUD;
        cfg.data_bits = 8;
        cfg.parity = HAL_UART_PARITY_NONE;
        cfg.stop = HAL_UART_STOP_1;
        cfg.flow = HAL_UART_FLOW_NONE;
        cfg.rx_buffer_size = AT_RX_BUFFER;
        cfg.rs485_de_pin = HAL_PIN_NONE;
        s = hal_uart_init(&cfg);
    }
    if (s == HAL_OK) {
        g_users++;
    }
    return s;
}

void ex_at_close(void) {
    if (g_users > 0u && --g_users == 0u) {
        (void)hal_uart_deinit(EX_MODULE_UART);
    }
}

// Reads one line (without the line ending) into @p line. Returns HAL_ERR_TIMEOUT if the time runs out.
static hal_status_t read_line(char *line, size_t size, uint64_t end_us) {
    size_t n = 0;
    for (;;) {
        uint8_t c;
        size_t got = 0;
        if (ex_time_us() >= end_us) {
            return HAL_ERR_TIMEOUT;
        }
        if (hal_uart_read(EX_MODULE_UART, &c, 1u, &got, 10u) != HAL_OK || got == 0u) {
            continue;
        }
        if (c == '\n') {
            line[n] = '\0';
            return HAL_OK;
        }
        if (c != '\r' && n + 1u < size) {
            line[n++] = (char)c;
        }
    }
}

hal_status_t ex_at_cmd(const char *cmd, char *resp, size_t resp_size, uint32_t timeout_ms) {
    char line[AT_LINE_MAX];
    size_t used = 0;
    uint64_t end_us = ex_time_us() + (uint64_t)timeout_ms * 1000u;
    hal_status_t s;
    if (cmd == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (resp != NULL && resp_size > 0u) {
        resp[0] = '\0';
    }
    (void)hal_uart_rx_clear(EX_MODULE_UART); // Lines left over from an earlier command do not belong to this one.
    s = hal_uart_write(EX_MODULE_UART, cmd, strlen(cmd), timeout_ms);
    if (s == HAL_OK) {
        s = hal_uart_write(EX_MODULE_UART, "\r\n", 2u, timeout_ms);
    }
    if (s != HAL_OK) {
        return s;
    }
    for (;;) {
        s = read_line(line, sizeof line, end_us);
        if (s != HAL_OK) {
            return s;
        }
        if (strcmp(line, "OK") == 0 || strcmp(line, "SEND OK") == 0) {
            return HAL_OK;
        }
        if (strcmp(line, "ERROR") == 0 || strcmp(line, "FAIL") == 0) {
            return HAL_ERR_IO;
        }
        if (line[0] == '\0' || strcmp(line, cmd) == 0) {
            continue; // Blank lines and the echo of the command carry no information.
        }
        if (resp != NULL && resp_size > 0u) {
            size_t len = strlen(line);
            if (used + len + 2u <= resp_size) {
                memcpy(resp + used, line, len);
                used += len;
                resp[used++] = '\n';
                resp[used] = '\0';
            }
        }
    }
}

#else

hal_status_t ex_at_open(void) {
    return HAL_ERR_NOT_SUPPORTED;
}

void ex_at_close(void) {
}

hal_status_t ex_at_cmd(const char *cmd, char *resp, size_t resp_size, uint32_t timeout_ms) {
    (void)cmd;
    (void)resp;
    (void)resp_size;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

#endif // HAL_ENABLE_UART

#if HAL_ENABLE_WIFI
bool ex_parse_ipv4(const char *text, hal_ipv4_t *ip) {
    unsigned long part[4];
    char *end;
    if (text == NULL || ip == NULL) {
        return false;
    }
    for (int i = 0; i < 4; i++) {
        part[i] = strtoul(text, &end, 10);
        if (end == text || part[i] > 255u || (i < 3 && *end != '.')) {
            return false;
        }
        text = end + 1;
    }
    ip->a = (uint8_t)part[0];
    ip->b = (uint8_t)part[1];
    ip->c = (uint8_t)part[2];
    ip->d = (uint8_t)part[3];
    return true;
}
#endif // HAL_ENABLE_WIFI
