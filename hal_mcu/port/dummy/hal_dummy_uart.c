#include "dummy_chan.h"
#include "dummy_common.h"
#include "hal_dummy.h"

#include <stdio.h>
#include <stdlib.h>

#if HAL_ENABLE_UART

// Simulated UART ports. Every port is a byte channel to the host (see dummy_chan.h): port 0 is
// wired to stdin/stdout, port 1 to a pseudo terminal, the other ports are loopbacks. The
// environment variable HAL_DUMMY_UART<n> selects another backend for port n.

typedef struct {
    bool init;
    hal_uart_config_t cfg;
    dummy_chan_t chan;
    uint32_t errors;
    hal_uart_event_cb_t cb;
    void *cb_arg;
    pthread_mutex_t lock;
} uart_t;

static uart_t g_uart[HAL_UART_COUNT];
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static const char *default_spec(uint8_t port) {
    switch (port) {
        case 0:
            return "stdio";
        case 1:
            return "pty";
        default:
            return "loop";
    }
}

static const char *backend_spec(uint8_t port) {
    char name[32];
    const char *env;
    snprintf(name, sizeof name, "HAL_DUMMY_UART%u", (unsigned)port);
    env = getenv(name);
    return (env != NULL && env[0] != '\0') ? env : default_spec(port);
}

static bool pin_valid_or_special(hal_pin_t pin) {
    return pin == HAL_PIN_NONE || pin == HAL_PIN_DEFAULT || pin < (hal_pin_t)HAL_DUMMY_PIN_COUNT;
}

// Calls the registered event callback inside the emulated interrupt context.
static void fire(uart_t *u, uint8_t port, hal_uart_event_t event) {
    hal_uart_event_cb_t cb;
    void *arg;
    pthread_mutex_lock(&u->lock);
    cb = u->cb;
    arg = u->cb_arg;
    pthread_mutex_unlock(&u->lock);
    if (cb != NULL) {
        dummy_isr_enter();
        cb(port, event, arg);
        dummy_isr_exit();
    }
}

static void add_errors(uart_t *u, uint32_t flags) {
    pthread_mutex_lock(&u->lock);
    u->errors |= flags;
    pthread_mutex_unlock(&u->lock);
}

// Notification from the byte channel: translates its events to UART events.
static void on_chan_event(void *arg, int event) {
    uart_t *u = (uart_t *)arg;
    uint8_t port = (uint8_t)(u - g_uart);
    if (event == DUMMY_CHAN_EV_RX) {
        if (dummy_chan_take_overflow(&u->chan) > 0u) {
            add_errors(u, HAL_UART_ERR_RX_BUFFER);
            fire(u, port, HAL_UART_EVENT_ERROR);
        }
        fire(u, port, HAL_UART_EVENT_RX_READY);
    } else if (event == DUMMY_CHAN_EV_IDLE) {
        fire(u, port, HAL_UART_EVENT_RX_IDLE);
    }
}

static uart_t *get_ready(uint8_t port) {
    return (port < HAL_UART_COUNT && g_uart[port].init) ? &g_uart[port] : NULL;
}

hal_status_t hal_uart_init(const hal_uart_config_t *cfg) {
    uart_t *u;
    dummy_chan_tty_t tty;
    size_t rx_size;
    hal_status_t s;
    if (cfg == NULL || cfg->port >= HAL_UART_COUNT || cfg->baud == 0u ||
        (cfg->data_bits != 0u && (cfg->data_bits < 5u || cfg->data_bits > 8u)) ||
        (unsigned)cfg->parity > (unsigned)HAL_UART_PARITY_ODD || (unsigned)cfg->stop > (unsigned)HAL_UART_STOP_2 ||
        (unsigned)cfg->flow > (unsigned)HAL_UART_FLOW_RTSCTS || !pin_valid_or_special(cfg->tx_pin) ||
        !pin_valid_or_special(cfg->rx_pin)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (cfg->flow == HAL_UART_FLOW_RTSCTS &&
        (!pin_valid_or_special(cfg->rts_pin) || !pin_valid_or_special(cfg->cts_pin))) {
        return HAL_ERR_INVALID_ARG;
    }
    if (cfg->rs485 && cfg->rs485_de_pin >= (hal_pin_t)HAL_DUMMY_PIN_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    rx_size = (cfg->rx_buffer_size == 0u) ? (size_t)HAL_UART_RX_BUF_DEFAULT : cfg->rx_buffer_size;
    if (rx_size < (size_t)HAL_UART_RX_BUF_MIN) {
        return HAL_ERR_INVALID_ARG;
    }
    u = &g_uart[cfg->port];
    pthread_mutex_lock(&g_lock);
    if (u->init) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_STATE;
    }
    memset(&tty, 0, sizeof tty);
    tty.baud = cfg->baud;
    tty.data_bits = cfg->data_bits;
    tty.parity = (uint8_t)cfg->parity;
    tty.stop_bits = (cfg->stop == HAL_UART_STOP_2) ? 2u : 1u;
    tty.flow_rtscts = (cfg->flow == HAL_UART_FLOW_RTSCTS);
    s = dummy_chan_open(&u->chan, backend_spec(cfg->port), rx_size, &tty);
    if (s == HAL_OK) {
        u->cfg = *cfg;
        u->cfg.rx_buffer_size = rx_size;
        u->errors = 0;
        u->cb = NULL;
        u->cb_arg = NULL;
        pthread_mutex_init(&u->lock, NULL);
        dummy_chan_set_notify(&u->chan, on_chan_event, u);
        u->init = true;
        DUMMY_TRACE("uart", "port %u open on %s at %u baud", (unsigned)cfg->port, dummy_chan_name(&u->chan),
                    (unsigned)cfg->baud);
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_uart_deinit(uint8_t port) {
    uart_t *u = get_ready(port);
    if (u == NULL) {
        return (port < HAL_UART_COUNT) ? HAL_ERR_INVALID_STATE : HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    dummy_chan_close(&u->chan);
    pthread_mutex_destroy(&u->lock);
    u->init = false;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_uart_set_baud(uint8_t port, uint32_t baud) {
    uart_t *u = get_ready(port);
    hal_status_t s;
    if (port >= HAL_UART_COUNT || baud == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (u == NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    s = dummy_chan_set_baud(&u->chan, baud);
    if (s == HAL_OK) {
        u->cfg.baud = baud;
    }
    return s;
}

// Marks the DE pin of an RS-485 transceiver in the trace; the pin itself is not simulated here.
static void rs485_trace(const uart_t *u, bool transmit) {
    if (u->cfg.rs485) {
        DUMMY_TRACE("uart", "RS-485 DE pin %u %s", (unsigned)u->cfg.rs485_de_pin,
                    (transmit != u->cfg.rs485_de_active_low) ? "high" : "low");
    }
}

hal_status_t hal_uart_write(uint8_t port, const void *data, size_t len, uint32_t timeout_ms) {
    uart_t *u = get_ready(port);
    hal_status_t s;
    if (port >= HAL_UART_COUNT || (data == NULL && len > 0u)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (u == NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    if (len == 0u) {
        return HAL_OK;
    }
    rs485_trace(u, true);
    s = dummy_chan_write(&u->chan, data, len, timeout_ms);
    rs485_trace(u, false);
    if (s == HAL_OK) {
        fire(u, port, HAL_UART_EVENT_TX_DONE);
    }
    return s;
}

hal_status_t hal_uart_write_nb(uint8_t port, const void *data, size_t len, size_t *written) {
    uart_t *u = get_ready(port);
    hal_status_t s;
    if (port >= HAL_UART_COUNT || written == NULL || (data == NULL && len > 0u)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (u == NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    if (u->cfg.tx_buffer_size == 0u) {
        *written = 0;
        return HAL_ERR_NOT_SUPPORTED;
    }
    s = dummy_chan_write_nb(&u->chan, data, len, written);
    if (s == HAL_OK && *written > 0u) {
        fire(u, port, HAL_UART_EVENT_TX_DONE);
    }
    return s;
}

hal_status_t hal_uart_read(uint8_t port, void *buf, size_t len, size_t *read_len, uint32_t timeout_ms) {
    uart_t *u = get_ready(port);
    if (port >= HAL_UART_COUNT || read_len == NULL || (buf == NULL && len > 0u)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (u == NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    *read_len = (len == 0u) ? 0u : dummy_chan_read(&u->chan, buf, len, timeout_ms);
    return HAL_OK;
}

hal_status_t hal_uart_available(uint8_t port, size_t *count) {
    uart_t *u = get_ready(port);
    if (port >= HAL_UART_COUNT || count == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (u == NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    *count = dummy_chan_available(&u->chan);
    return HAL_OK;
}

hal_status_t hal_uart_flush(uint8_t port) {
    uart_t *u = get_ready(port);
    if (port >= HAL_UART_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    if (u == NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    dummy_chan_clear(&u->chan);
    return HAL_OK;
}

hal_status_t hal_uart_tx_wait(uint8_t port, uint32_t timeout_ms) {
    (void)timeout_ms;
    if (port >= HAL_UART_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    // Writes complete before they return, so the transmitter is always empty here.
    return (g_uart[port].init) ? HAL_OK : HAL_ERR_INVALID_STATE;
}

hal_status_t hal_uart_rx_clear(uint8_t port) {
    return hal_uart_flush(port);
}

hal_status_t hal_uart_get_errors(uint8_t port, uint32_t *flags) {
    uart_t *u = get_ready(port);
    if (port >= HAL_UART_COUNT || flags == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (u == NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    if (dummy_chan_take_overflow(&u->chan) > 0u) {
        add_errors(u, HAL_UART_ERR_RX_BUFFER);
    }
    pthread_mutex_lock(&u->lock);
    *flags = u->errors;
    u->errors = 0;
    pthread_mutex_unlock(&u->lock);
    return HAL_OK;
}

hal_status_t hal_uart_set_callback(uint8_t port, hal_uart_event_cb_t cb, void *arg) {
    uart_t *u = get_ready(port);
    if (port >= HAL_UART_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    if (u == NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    pthread_mutex_lock(&u->lock);
    u->cb = cb;
    u->cb_arg = arg;
    pthread_mutex_unlock(&u->lock);
    return HAL_OK;
}

hal_status_t hal_uart_send_break(uint8_t port, uint32_t duration_us) {
    uart_t *u = get_ready(port);
    hal_status_t s;
    if (port >= HAL_UART_COUNT || duration_us == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (u == NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    s = dummy_chan_send_break(&u->chan, duration_us);
    if (s == HAL_OK && u->chan.kind == DUMMY_CHAN_LOOP) {
        // On a loopback the receiver of the same port sees the break.
        add_errors(u, HAL_UART_ERR_BREAK);
        fire(u, port, HAL_UART_EVENT_BREAK);
    }
    return s;
}

// ---------------------------------------------------------------------------------------------
// Simulation controls (hal_dummy.h)
// ---------------------------------------------------------------------------------------------

hal_status_t hal_dummy_uart_inject(uint8_t port, const void *data, size_t len, size_t *stored) {
    uart_t *u = get_ready(port);
    size_t n;
    if (port >= HAL_UART_COUNT || (data == NULL && len > 0u)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (u == NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    n = dummy_chan_inject(&u->chan, data, len);
    if (stored != NULL) {
        *stored = n;
    }
    return HAL_OK;
}

hal_status_t hal_dummy_uart_raise_errors(uint8_t port, uint32_t flags) {
    uart_t *u = get_ready(port);
    if (port >= HAL_UART_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    if (u == NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    add_errors(u, flags);
    fire(u, port, HAL_UART_EVENT_ERROR);
    return HAL_OK;
}

#endif // HAL_ENABLE_UART
