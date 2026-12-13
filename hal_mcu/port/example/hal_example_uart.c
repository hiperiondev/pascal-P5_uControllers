#include "example_common.h"

#if HAL_ENABLE_UART

// UART of the EX32: two ports with a one-byte data register. The interrupt handler moves received bytes
// into a ring buffer owned by the port and feeds the transmitter from a second ring buffer. The ring
// buffers are static because the HAL has no allocator; they have a fixed maximum size (UART_RING_MAX).
//
// Concurrency: the interrupt handler is the only producer of the receive ring and the only consumer of
// the transmit ring; the application is the opposite. Each index has a single writer, so the rings need
// no lock. The head/tail words are volatile.

#define UART_RING_MAX         256u
#define UART_BAUD_MIN_DIVISOR 16u

typedef struct {
    uint8_t data[UART_RING_MAX];
    size_t size;
    volatile size_t head; // Next byte to write.
    volatile size_t tail; // Next byte to read.
} ring_t;

typedef struct {
    bool init;
    ring_t rx;
    ring_t tx;
    volatile uint32_t errors;
    volatile bool tx_complete;
    hal_uart_event_cb_t cb;
    void *cb_arg;
} uart_t;

static uart_t g_uart[HAL_UART_COUNT];

static size_t ring_count(const ring_t *r) {
    return (r->head + r->size - r->tail) % r->size;
}

static bool ring_push(ring_t *r, uint8_t b) {
    size_t next = (r->head + 1u) % r->size;
    if (next == r->tail) {
        return false;
    }
    r->data[r->head] = b;
    r->head = next;
    return true;
}

static bool ring_pop(ring_t *r, uint8_t *b) {
    if (r->head == r->tail) {
        return false;
    }
    *b = r->data[r->tail];
    r->tail = (r->tail + 1u) % r->size;
    return true;
}

static void notify(uint8_t port, hal_uart_event_t ev) {
    if (g_uart[port].cb != NULL) {
        g_uart[port].cb(port, ev, g_uart[port].cb_arg);
    }
}

hal_status_t hal_uart_init(const hal_uart_config_t *cfg) {
    ex_uart_regs_t *u;
    uart_t *s;
    uint32_t ctrl;
    uint32_t div;
    uint8_t bits;
    size_t rx_size;
    if (cfg == NULL || cfg->port >= HAL_UART_COUNT || cfg->baud == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    bits = (cfg->data_bits == 0u) ? 8u : cfg->data_bits;
    rx_size = (cfg->rx_buffer_size == 0u) ? HAL_UART_RX_BUF_DEFAULT : cfg->rx_buffer_size;
    if (bits < 5u || bits > 8u || rx_size < HAL_UART_RX_BUF_MIN || cfg->parity > HAL_UART_PARITY_ODD ||
        cfg->stop > HAL_UART_STOP_2) {
        return HAL_ERR_INVALID_ARG;
    }
    if (cfg->rs485 || cfg->flow == HAL_UART_FLOW_RTSCTS) {
        return HAL_ERR_NOT_SUPPORTED; // Capabilities HAL_HAS_UART_RS485 and HAL_HAS_UART_FLOW_CONTROL are 0.
    }
    // One slot of a ring is kept empty to tell "full" from "empty", so the buffer needs one more byte.
    if (rx_size + 1u > UART_RING_MAX || cfg->tx_buffer_size + 1u > UART_RING_MAX) {
        return HAL_ERR_NO_MEM;
    }
    div = EX_SYSCLK_HZ / cfg->baud;
    if (div < UART_BAUD_MIN_DIVISOR) {
        return HAL_ERR_INVALID_ARG;
    }
    s = &g_uart[cfg->port];
    if (s->init) {
        return HAL_ERR_INVALID_STATE;
    }
    // Pins: the EX32 has fixed UART pins, so tx_pin and rx_pin are not used. A chip with a pin matrix
    // would route cfg->tx_pin and cfg->rx_pin here.
    memset(s, 0, sizeof *s);
    s->rx.size = rx_size + 1u;
    s->tx.size = (cfg->tx_buffer_size == 0u) ? 0u : cfg->tx_buffer_size + 1u;
    u = EX_UART(cfg->port);
    ctrl = EX_UART_CTRL_EN | EX_UART_CTRL_BITS(bits);
    if (cfg->parity != HAL_UART_PARITY_NONE) {
        ctrl |= EX_UART_CTRL_PEN;
    }
    if (cfg->parity == HAL_UART_PARITY_ODD) {
        ctrl |= EX_UART_CTRL_PODD;
    }
    if (cfg->stop == HAL_UART_STOP_2) {
        ctrl |= EX_UART_CTRL_STOP2;
    }
    u->BAUD = div;
    u->CTRL = ctrl;
    u->STATUS = EX_UART_STATUS_ORE | EX_UART_STATUS_FE | EX_UART_STATUS_PE | EX_UART_STATUS_BRK | EX_UART_STATUS_IDLE;
    u->IRQ_EN = EX_UART_IRQ_RX | EX_UART_IRQ_ERR | EX_UART_IRQ_IDLE;
    s->tx_complete = true;
    s->init = true;
    ex_nvic_enable(EX_IRQ_UART0 + cfg->port);
    return HAL_OK;
}

hal_status_t hal_uart_deinit(uint8_t port) {
    if (port >= HAL_UART_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    ex_nvic_disable(EX_IRQ_UART0 + port);
    EX_UART(port)->IRQ_EN = 0;
    EX_UART(port)->CTRL = 0;
    g_uart[port].init = false;
    return HAL_OK;
}

hal_status_t hal_uart_set_baud(uint8_t port, uint32_t baud) {
    uint32_t div;
    if (port >= HAL_UART_COUNT || baud == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_uart[port].init) {
        return HAL_ERR_INVALID_STATE;
    }
    div = EX_SYSCLK_HZ / baud;
    if (div < UART_BAUD_MIN_DIVISOR) {
        return HAL_ERR_INVALID_ARG;
    }
    EX_UART(port)->BAUD = div;
    return HAL_OK;
}

hal_status_t hal_uart_write(uint8_t port, const void *data, size_t len, uint32_t timeout_ms) {
    const uint8_t *p = (const uint8_t *)data;
    uint64_t end = ex_time_us() + (uint64_t)timeout_ms * 1000u;
    uart_t *s;
    if (port >= HAL_UART_COUNT || (data == NULL && len > 0u)) {
        return HAL_ERR_INVALID_ARG;
    }
    s = &g_uart[port];
    if (!s->init) {
        return HAL_ERR_INVALID_STATE;
    }
    for (size_t i = 0; i < len; i++) {
        if (s->tx.size == 0u) {
            // Without a transmit buffer the call waits for the data register and sends byte by byte.
            if (ex_wait_reg(&EX_UART(port)->STATUS, EX_UART_STATUS_TXE, EX_UART_STATUS_TXE,
                            (uint32_t)(end - ex_time_us())) != HAL_OK) {
                return HAL_ERR_TIMEOUT;
            }
            EX_UART(port)->DATA = p[i];
        } else {
            while (!ring_push(&s->tx, p[i])) {
                if (ex_time_us() >= end) {
                    return HAL_ERR_TIMEOUT;
                }
            }
            s->tx_complete = false;
            EX_UART(port)->IRQ_EN |= EX_UART_IRQ_TXE;
        }
    }
    return HAL_OK;
}

hal_status_t hal_uart_write_nb(uint8_t port, const void *data, size_t len, size_t *written) {
    const uint8_t *p = (const uint8_t *)data;
    size_t n = 0;
    uart_t *s;
    if (port >= HAL_UART_COUNT || (data == NULL && len > 0u) || written == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    s = &g_uart[port];
    if (!s->init) {
        return HAL_ERR_INVALID_STATE;
    }
    if (s->tx.size == 0u) {
        return HAL_ERR_NOT_SUPPORTED;
    }
    while (n < len && ring_push(&s->tx, p[n])) {
        n++;
    }
    if (n > 0u) {
        s->tx_complete = false;
        EX_UART(port)->IRQ_EN |= EX_UART_IRQ_TXE;
    }
    *written = n;
    return HAL_OK;
}

hal_status_t hal_uart_read(uint8_t port, void *buf, size_t len, size_t *read_len, uint32_t timeout_ms) {
    uint8_t *p = (uint8_t *)buf;
    uint64_t end = ex_time_us() + (uint64_t)timeout_ms * 1000u;
    size_t n = 0;
    uart_t *s;
    if (port >= HAL_UART_COUNT || (buf == NULL && len > 0u) || read_len == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    s = &g_uart[port];
    if (!s->init) {
        return HAL_ERR_INVALID_STATE;
    }
    // Wait only for the first byte; then return whatever has arrived.
    while (ring_count(&s->rx) == 0u && ex_time_us() < end) {
    }
    while (n < len && ring_pop(&s->rx, &p[n])) {
        n++;
    }
    *read_len = n;
    return HAL_OK;
}

hal_status_t hal_uart_available(uint8_t port, size_t *count) {
    if (port >= HAL_UART_COUNT || count == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    *count = ring_count(&g_uart[port].rx);
    return HAL_OK;
}

hal_status_t hal_uart_tx_wait(uint8_t port, uint32_t timeout_ms) {
    uint64_t end = ex_time_us() + (uint64_t)timeout_ms * 1000u;
    if (port >= HAL_UART_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    while (!g_uart[port].tx_complete || (EX_UART(port)->STATUS & EX_UART_STATUS_TC) == 0u) {
        if (ex_time_us() >= end) {
            return HAL_ERR_TIMEOUT;
        }
    }
    return HAL_OK;
}

hal_status_t hal_uart_flush(uint8_t port) {
    return hal_uart_tx_wait(port, 1000u);
}

hal_status_t hal_uart_rx_clear(uint8_t port) {
    uint32_t state;
    if (port >= HAL_UART_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    state = ex_irq_save();
    g_uart[port].rx.tail = g_uart[port].rx.head;
    ex_irq_restore(state);
    return HAL_OK;
}

hal_status_t hal_uart_get_errors(uint8_t port, uint32_t *flags) {
    uint32_t state;
    if (port >= HAL_UART_COUNT || flags == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    state = ex_irq_save();
    *flags = g_uart[port].errors;
    g_uart[port].errors = 0;
    ex_irq_restore(state);
    return HAL_OK;
}

hal_status_t hal_uart_set_callback(uint8_t port, hal_uart_event_cb_t cb, void *arg) {
    if (port >= HAL_UART_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    g_uart[port].cb = cb;
    g_uart[port].cb_arg = arg;
    return HAL_OK;
}

hal_status_t hal_uart_send_break(uint8_t port, uint32_t duration_us) {
    if (port >= HAL_UART_COUNT || duration_us == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_uart[port].init) {
        return HAL_ERR_INVALID_STATE;
    }
    EX_UART(port)->CTRL |= EX_UART_CTRL_BRK;
    ex_delay_us(duration_us);
    EX_UART(port)->CTRL &= ~EX_UART_CTRL_BRK;
    return HAL_OK;
}

// Interrupt handler shared by the ports.
static void uart_isr(uint8_t port) {
    ex_uart_regs_t *u = EX_UART(port);
    uart_t *s = &g_uart[port];
    uint32_t st = u->STATUS;
    uint32_t err = 0;
    if ((st & EX_UART_STATUS_ORE) != 0u) {
        err |= HAL_UART_ERR_OVERRUN;
    }
    if ((st & EX_UART_STATUS_FE) != 0u) {
        err |= HAL_UART_ERR_FRAMING;
    }
    if ((st & EX_UART_STATUS_PE) != 0u) {
        err |= HAL_UART_ERR_PARITY;
    }
    if ((st & EX_UART_STATUS_BRK) != 0u) {
        err |= HAL_UART_ERR_BREAK;
    }
    while ((u->STATUS & EX_UART_STATUS_RXNE) != 0u) {
        if (!ring_push(&s->rx, (uint8_t)u->DATA)) {
            err |= HAL_UART_ERR_RX_BUFFER;
        }
    }
    if ((st & EX_UART_STATUS_RXNE) != 0u) {
        notify(port, HAL_UART_EVENT_RX_READY);
    }
    if ((st & EX_UART_STATUS_TXE) != 0u && (u->IRQ_EN & EX_UART_IRQ_TXE) != 0u) {
        uint8_t b;
        if (ring_pop(&s->tx, &b)) {
            u->DATA = b;
        } else {
            u->IRQ_EN = (u->IRQ_EN & ~EX_UART_IRQ_TXE) | EX_UART_IRQ_TC;
        }
    }
    if ((st & EX_UART_STATUS_TC) != 0u && (u->IRQ_EN & EX_UART_IRQ_TC) != 0u) {
        u->IRQ_EN &= ~EX_UART_IRQ_TC;
        s->tx_complete = true;
        notify(port, HAL_UART_EVENT_TX_DONE);
    }
    if (err != 0u) {
        s->errors |= err;
        u->STATUS = EX_UART_STATUS_ORE | EX_UART_STATUS_FE | EX_UART_STATUS_PE | EX_UART_STATUS_BRK;
        notify(port, (err & HAL_UART_ERR_BREAK) != 0u ? HAL_UART_EVENT_BREAK : HAL_UART_EVENT_ERROR);
    }
    if ((st & EX_UART_STATUS_IDLE) != 0u) {
        u->STATUS = EX_UART_STATUS_IDLE;
        notify(port, HAL_UART_EVENT_RX_IDLE);
    }
}

void UART0_IRQHandler(void) {
    uart_isr(0);
}

void UART1_IRQHandler(void) {
    uart_isr(1);
}

#endif // HAL_ENABLE_UART
