#include "example_common.h"

#if HAL_ENABLE_CAN

// CAN of the EX32 family. The base chip has no CAN controller (HAL_HAS_CAN is 0), so the functions report
// HAL_ERR_NOT_SUPPORTED. The branch under HAL_HAS_CAN shows a chip with one classic CAN 2.0 controller:
// one transmit mailbox, a hardware receive FIFO, eight acceptance filters and error counters. CAN FD is
// not available (HAL_HAS_CAN_FD is 0), so a frame with the fd flag or a configuration with an fd_bitrate
// returns HAL_ERR_NOT_SUPPORTED.
//
// The bit time is built from 16 time quanta: one synchronisation quantum, thirteen for the propagation
// and first phase segment, and two for the second phase segment (sample point at 87.5 percent). The
// bit rate must divide the peripheral clock by sixteen exactly; for 48 MHz that covers 125, 250, 500 and
// 1000 kbit/s, and any other rate returns HAL_ERR_INVALID_ARG.

#if HAL_HAS_CAN

#define CAN_CTRL_EN             (1u << 0)
#define CAN_CTRL_MODE(n)        ((uint32_t)(n) << 1)
#define CAN_STATUS_TX_BUSY      (1u << 0)
#define CAN_STATUS_RX_NOT_EMPTY (1u << 1)
#define CAN_STATUS_STATE_SHIFT  2u
#define CAN_STATUS_STATE_MASK   (3u << CAN_STATUS_STATE_SHIFT)
#define CAN_ID_EXTENDED         (1u << 31)
#define CAN_ID_REMOTE           (1u << 30)
#define CAN_ID_MASK             0x1FFFFFFFu
#define CAN_FILTER_VALID        (1u << 31)
#define CAN_FILTER_EXT          (1u << 30)
#define CAN_FILTERS             8u
#define CAN_TQ_PER_BIT          16u
#define CAN_SEGMENTS            ((13u | (2u << 8)) << 16)

static bool g_init;
static uint32_t g_filters_used;
static hal_can_rx_cb_t g_rx_cb;
static void *g_rx_arg;

static hal_status_t check_port(uint8_t port) {
    if (port >= HAL_CAN_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    return g_init ? HAL_OK : HAL_ERR_INVALID_STATE;
}

hal_status_t hal_can_init(const hal_can_config_t *cfg) {
    uint32_t prescaler;
    uint32_t mode;
    if (cfg == NULL || cfg->port >= HAL_CAN_COUNT || cfg->bitrate == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (cfg->fd_bitrate != 0u) {
        return HAL_ERR_NOT_SUPPORTED;
    }
    if (g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    if ((EX_SYSCLK_HZ % (cfg->bitrate * CAN_TQ_PER_BIT)) != 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    prescaler = EX_SYSCLK_HZ / (cfg->bitrate * CAN_TQ_PER_BIT);
    switch (cfg->mode) {
        case HAL_CAN_MODE_NORMAL:
            mode = 0;
            break;
        case HAL_CAN_MODE_LISTEN_ONLY:
            mode = 1;
            break;
        case HAL_CAN_MODE_LOOPBACK:
            mode = 2;
            break;
        default:
            return HAL_ERR_INVALID_ARG;
    }
    // The pins of the controller are fixed on this chip: tx_pin and rx_pin are not used.
    EX_CAN->BITTIME = (prescaler - 1u) | CAN_SEGMENTS;
    for (uint32_t i = 0; i < CAN_FILTERS; i++) {
        EX_CAN->FILTER[i] = 0;
    }
    g_filters_used = 0;
    EX_CAN->CTRL = CAN_CTRL_EN | CAN_CTRL_MODE(mode);
    g_init = true;
    return HAL_OK;
}

hal_status_t hal_can_deinit(uint8_t port) {
    hal_status_t s = check_port(port);
    if (s != HAL_OK) {
        return s;
    }
    ex_nvic_disable(EX_IRQ_CAN0);
    EX_CAN->CTRL = 0;
    g_rx_cb = NULL;
    g_init = false;
    return HAL_OK;
}

hal_status_t hal_can_send(uint8_t port, const hal_can_frame_t *frame, uint32_t timeout_ms) {
    hal_status_t s = check_port(port);
    uint32_t id;
    uint32_t data[2] = {0, 0};
    if (s != HAL_OK) {
        return s;
    }
    if (frame == NULL || frame->dlc > 8u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (frame->fd) {
        return HAL_ERR_NOT_SUPPORTED;
    }
    if (frame->id > (frame->extended ? CAN_ID_MASK : 0x7FFu)) {
        return HAL_ERR_INVALID_ARG;
    }
    // The single mailbox must be free before it is rewritten.
    s = ex_wait_reg(&EX_CAN->STATUS, CAN_STATUS_TX_BUSY, 0u, timeout_ms * 1000u);
    if (s != HAL_OK) {
        return s;
    }
    id = frame->id | (frame->extended ? CAN_ID_EXTENDED : 0u) | (frame->remote ? CAN_ID_REMOTE : 0u);
    for (uint8_t i = 0; i < frame->dlc; i++) {
        data[i / 4u] |= (uint32_t)frame->data[i] << (8u * (i % 4u));
    }
    EX_CAN->TX_ID = id;
    EX_CAN->TX_DLC = frame->dlc;
    EX_CAN->TX_DATA[0] = data[0];
    EX_CAN->TX_DATA[1] = data[1];
    EX_CAN->TX_CMD = 1u;
    // Wait for the frame to leave the mailbox, so that an error on the bus is reported to the caller.
    s = ex_wait_reg(&EX_CAN->STATUS, CAN_STATUS_TX_BUSY, 0u, timeout_ms * 1000u);
    if (s != HAL_OK) {
        return s;
    }
    return ((EX_CAN->STATUS & (1u << 4)) != 0u) ? HAL_ERR_IO : HAL_OK;
}

hal_status_t hal_can_receive(uint8_t port, hal_can_frame_t *frame, uint32_t timeout_ms) {
    hal_status_t s = check_port(port);
    uint32_t id;
    uint32_t data[2];
    if (s != HAL_OK) {
        return s;
    }
    if (frame == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    s = ex_wait_reg(&EX_CAN->STATUS, CAN_STATUS_RX_NOT_EMPTY, CAN_STATUS_RX_NOT_EMPTY, timeout_ms * 1000u);
    if (s != HAL_OK) {
        return s;
    }
    id = EX_CAN->RX_ID;
    data[0] = EX_CAN->RX_DATA[0];
    data[1] = EX_CAN->RX_DATA[1];
    memset(frame, 0, sizeof *frame);
    frame->extended = (id & CAN_ID_EXTENDED) != 0u;
    frame->remote = (id & CAN_ID_REMOTE) != 0u;
    frame->id = id & CAN_ID_MASK;
    frame->dlc = (uint8_t)((EX_CAN->RX_DLC > 8u) ? 8u : EX_CAN->RX_DLC);
    for (uint8_t i = 0; i < frame->dlc; i++) {
        frame->data[i] = (uint8_t)(data[i / 4u] >> (8u * (i % 4u)));
    }
    EX_CAN->RX_POP = 1u;
    return HAL_OK;
}

hal_status_t hal_can_add_filter(uint8_t port, uint32_t id, uint32_t mask, bool extended) {
    hal_status_t s = check_port(port);
    if (s != HAL_OK) {
        return s;
    }
    if (id > (extended ? CAN_ID_MASK : 0x7FFu) || mask > CAN_ID_MASK) {
        return HAL_ERR_INVALID_ARG;
    }
    if (g_filters_used >= CAN_FILTERS) {
        return HAL_ERR_NO_MEM;
    }
    // The mask is written first: a filter becomes active only when its valid bit is set.
    EX_CAN->MASK[g_filters_used] = mask;
    EX_CAN->FILTER[g_filters_used] = id | CAN_FILTER_VALID | (extended ? CAN_FILTER_EXT : 0u);
    g_filters_used++;
    return HAL_OK;
}

hal_status_t hal_can_clear_filters(uint8_t port) {
    hal_status_t s = check_port(port);
    if (s != HAL_OK) {
        return s;
    }
    for (uint32_t i = 0; i < CAN_FILTERS; i++) {
        EX_CAN->FILTER[i] = 0; // With no valid filter the controller accepts every frame.
    }
    g_filters_used = 0;
    return HAL_OK;
}

hal_status_t hal_can_get_status(uint8_t port, hal_can_status_t *status) {
    hal_status_t s = check_port(port);
    uint32_t st;
    if (s != HAL_OK) {
        return s;
    }
    if (status == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    st = EX_CAN->STATUS;
    switch ((st & CAN_STATUS_STATE_MASK) >> CAN_STATUS_STATE_SHIFT) {
        case 0:
            status->state = HAL_CAN_STATE_ACTIVE;
            break;
        case 1:
            status->state = HAL_CAN_STATE_ERROR_PASSIVE;
            break;
        default:
            status->state = HAL_CAN_STATE_BUS_OFF;
            break;
    }
    status->tx_errors = EX_CAN->TEC;
    status->rx_errors = EX_CAN->REC;
    // The hardware does not report the FIFO depth, only whether it is empty.
    status->rx_pending = ((st & CAN_STATUS_RX_NOT_EMPTY) != 0u) ? 1u : 0u;
    return HAL_OK;
}

hal_status_t hal_can_recover(uint8_t port) {
    hal_status_t s = check_port(port);
    uint32_t ctrl;
    if (s != HAL_OK) {
        return s;
    }
    // Disabling and enabling the controller starts the bus-off recovery sequence of the standard.
    ctrl = EX_CAN->CTRL;
    EX_CAN->CTRL = ctrl & ~CAN_CTRL_EN;
    EX_CAN->CTRL = ctrl;
    return HAL_OK;
}

hal_status_t hal_can_set_rx_callback(uint8_t port, hal_can_rx_cb_t cb, void *arg) {
    hal_status_t s = check_port(port);
    uint32_t state;
    if (s != HAL_OK) {
        return s;
    }
    state = ex_irq_save();
    g_rx_cb = cb;
    g_rx_arg = arg;
    if (cb != NULL) {
        ex_nvic_enable(EX_IRQ_CAN0);
    } else {
        ex_nvic_disable(EX_IRQ_CAN0);
    }
    ex_irq_restore(state);
    return HAL_OK;
}

// The line is high while the receive FIFO holds a frame; the callback must empty it with
// hal_can_receive(port, frame, 0), which lowers the line again.
void CAN0_IRQHandler(void) {
    if (g_rx_cb != NULL) {
        g_rx_cb(0, g_rx_arg);
    }
}

#else

hal_status_t hal_can_init(const hal_can_config_t *cfg) {
    (void)cfg;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_can_deinit(uint8_t port) {
    (void)port;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_can_send(uint8_t port, const hal_can_frame_t *frame, uint32_t timeout_ms) {
    (void)port;
    (void)frame;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_can_receive(uint8_t port, hal_can_frame_t *frame, uint32_t timeout_ms) {
    (void)port;
    (void)frame;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_can_add_filter(uint8_t port, uint32_t id, uint32_t mask, bool extended) {
    (void)port;
    (void)id;
    (void)mask;
    (void)extended;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_can_clear_filters(uint8_t port) {
    (void)port;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_can_get_status(uint8_t port, hal_can_status_t *status) {
    (void)port;
    (void)status;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_can_recover(uint8_t port) {
    (void)port;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_can_set_rx_callback(uint8_t port, hal_can_rx_cb_t cb, void *arg) {
    (void)port;
    (void)cb;
    (void)arg;
    return HAL_ERR_NOT_SUPPORTED;
}

#endif // HAL_HAS_CAN

#endif // HAL_ENABLE_CAN
