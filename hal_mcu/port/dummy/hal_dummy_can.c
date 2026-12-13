#include "dummy_common.h"
#include "hal_dummy.h"

#if HAL_ENABLE_CAN

// Simulated CAN controllers. All controllers of the port sit on one virtual bus:
//  - A frame sent in NORMAL mode is delivered to every other initialized controller whose acceptance
//    filters let it pass, and it is shown to the observer set with hal_dummy_can_set_bus_hook.
//  - A frame needs an acknowledge from another node (another controller that is not in LISTEN_ONLY
//    mode, or the virtual node of hal_dummy_can_set_virtual_node, which is present by default).
//    Without one the send fails with HAL_ERR_IO and the transmit error counter grows by 8.
//  - LOOPBACK mode delivers the frame to the sender only; LISTEN_ONLY never transmits.
//  - Error counters drive the node state: 128 or more is ERROR_PASSIVE, 256 or more (transmit
//    counter) is BUS_OFF, which blocks the controller until hal_can_recover.
// Receive callbacks run in the emulated interrupt context.

#define CAN_RX_DEPTH      64u
#define CAN_FILTER_COUNT  8u
#define CAN_STD_ID_MAX    0x7FFu
#define CAN_EXT_ID_MAX    0x1FFFFFFFu
#define CAN_PASSIVE_LIMIT 128u
#define CAN_BUS_OFF_LIMIT 256u
#define CAN_NACK_PENALTY  8u
#define CAN_BITRATE_MIN   10000u
#define CAN_BITRATE_MAX   1000000u
#define CAN_FD_RATE_MAX   8000000u

typedef struct {
    uint32_t id;
    uint32_t mask;
    bool extended;
} can_filter_t;

typedef struct {
    bool init;
    hal_can_config_t cfg;
    hal_can_frame_t queue[CAN_RX_DEPTH];
    size_t head;
    size_t count;
    can_filter_t filters[CAN_FILTER_COUNT];
    size_t filter_count;
    uint32_t tx_errors;
    uint32_t rx_errors;
    hal_can_rx_cb_t cb;
    void *cb_arg;
} can_ctrl_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cond;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static can_ctrl_t g_ctrl[HAL_CAN_COUNT];
static bool g_virtual_node = true;
static hal_dummy_can_bus_hook_t g_hook;
static void *g_hook_arg;

static void module_init(void) {
    dummy_cond_init(&g_cond);
}

static bool dlc_ok(uint8_t dlc, bool fd) {
    if (dlc <= 8u) {
        return true;
    }
#if HAL_CAN_MAX_DATA >= 64
    if (fd) {
        return dlc == 12u || dlc == 16u || dlc == 20u || dlc == 24u || dlc == 32u || dlc == 48u || dlc == 64u;
    }
#else
    (void)fd;
#endif
    return false;
}

// Checks the fields of a frame that do not depend on a controller.
static bool frame_ok(const hal_can_frame_t *f) {
    if (f->id > (f->extended ? CAN_EXT_ID_MAX : CAN_STD_ID_MAX)) {
        return false;
    }
    if (!dlc_ok(f->dlc, f->fd)) {
        return false;
    }
    if (f->remote && (f->fd || f->dlc > 8u)) {
        return false;
    }
    if (f->brs && !f->fd) {
        return false;
    }
    return true;
}

static hal_can_state_t state_of(const can_ctrl_t *c) {
    if (c->tx_errors >= CAN_BUS_OFF_LIMIT) {
        return HAL_CAN_STATE_BUS_OFF;
    }
    if (c->tx_errors >= CAN_PASSIVE_LIMIT || c->rx_errors >= CAN_PASSIVE_LIMIT) {
        return HAL_CAN_STATE_ERROR_PASSIVE;
    }
    return HAL_CAN_STATE_ACTIVE;
}

static bool accepts(const can_ctrl_t *c, const hal_can_frame_t *f) {
    if (c->filter_count == 0u) {
        return true;
    }
    for (size_t i = 0; i < c->filter_count; i++) {
        const can_filter_t *flt = &c->filters[i];
        if (flt->extended == f->extended && (f->id & flt->mask) == (flt->id & flt->mask)) {
            return true;
        }
    }
    return false;
}

// Places a frame in the receive queue of a controller if it passes the filters. Returns true if the frame was
// stored. A frame that needs FD on a controller without FD is dropped. The lock must be held.
static bool push_rx(can_ctrl_t *c, const hal_can_frame_t *f) {
    size_t tail;
    if (!c->init || (f->fd && c->cfg.fd_bitrate == 0u) || !accepts(c, f)) {
        return false;
    }
    if (c->count >= CAN_RX_DEPTH) {
        return false;
    }
    tail = (c->head + c->count) % CAN_RX_DEPTH;
    c->queue[tail] = *f;
    c->count++;
    if (c->rx_errors > 0u) {
        c->rx_errors--;
    }
    return true;
}

typedef struct {
    hal_can_rx_cb_t cb;
    void *arg;
    uint8_t port;
} can_notice_t;

static void fire(const can_notice_t *notes, size_t n) {
    for (size_t i = 0; i < n; i++) {
        dummy_isr_enter();
        notes[i].cb(notes[i].port, notes[i].arg);
        dummy_isr_exit();
    }
}

// Delivers a frame to the controller @p only, or to every controller except @p skip when @p only is -1.
// Fills the callbacks to run after the lock is released.
static size_t deliver(const hal_can_frame_t *f, int skip, int only, can_notice_t *notes) {
    size_t n = 0;
    for (int i = 0; i < (int)HAL_CAN_COUNT; i++) {
        bool target = (only >= 0) ? (i == only) : (i != skip);
        if (target && push_rx(&g_ctrl[i], f) && g_ctrl[i].cb != NULL) {
            notes[n].cb = g_ctrl[i].cb;
            notes[n].arg = g_ctrl[i].cb_arg;
            notes[n].port = (uint8_t)i;
            n++;
        }
    }
    pthread_cond_broadcast(&g_cond);
    return n;
}

hal_status_t hal_can_init(const hal_can_config_t *cfg) {
    can_ctrl_t *c;
    pthread_once(&g_once, module_init);
    if (cfg == NULL || cfg->port >= HAL_CAN_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    if (cfg->bitrate < CAN_BITRATE_MIN || cfg->bitrate > CAN_BITRATE_MAX) {
        return HAL_ERR_INVALID_ARG;
    }
    if (cfg->fd_bitrate != 0u && (cfg->fd_bitrate < cfg->bitrate || cfg->fd_bitrate > CAN_FD_RATE_MAX)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (cfg->mode != HAL_CAN_MODE_NORMAL && cfg->mode != HAL_CAN_MODE_LISTEN_ONLY &&
        cfg->mode != HAL_CAN_MODE_LOOPBACK) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    c = &g_ctrl[cfg->port];
    if (c->init) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_STATE;
    }
    memset(c, 0, sizeof *c);
    c->cfg = *cfg;
    c->init = true;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_can_deinit(uint8_t port) {
    if (port >= HAL_CAN_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    memset(&g_ctrl[port], 0, sizeof g_ctrl[port]);
    pthread_cond_broadcast(&g_cond);
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_can_send(uint8_t port, const hal_can_frame_t *frame, uint32_t timeout_ms) {
    can_ctrl_t *c;
    can_notice_t notes[HAL_CAN_COUNT];
    size_t n = 0;
    bool acked = false;
    hal_dummy_can_bus_hook_t hook = NULL;
    void *hook_arg = NULL;
    hal_status_t s = HAL_OK;
    (void)timeout_ms;
    if (port >= HAL_CAN_COUNT || frame == NULL || !frame_ok(frame)) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    c = &g_ctrl[port];
    if (!c->init || c->cfg.mode == HAL_CAN_MODE_LISTEN_ONLY || state_of(c) == HAL_CAN_STATE_BUS_OFF) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_STATE;
    }
    if (frame->fd && c->cfg.fd_bitrate == 0u) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_ARG;
    }
    if (c->cfg.mode == HAL_CAN_MODE_LOOPBACK) {
        // The frame stays inside the controller: no bus, no acknowledge.
        n = deliver(frame, -1, (int)port, notes);
    } else {
        acked = g_virtual_node;
        for (int i = 0; i < (int)HAL_CAN_COUNT && !acked; i++) {
            if (i != port && g_ctrl[i].init && g_ctrl[i].cfg.mode == HAL_CAN_MODE_NORMAL &&
                g_ctrl[i].cfg.bitrate == c->cfg.bitrate && state_of(&g_ctrl[i]) != HAL_CAN_STATE_BUS_OFF) {
                acked = true;
            }
        }
        if (acked) {
            if (c->tx_errors > 0u) {
                c->tx_errors--;
            }
            n = deliver(frame, (int)port, -1, notes);
            hook = g_hook;
            hook_arg = g_hook_arg;
        } else {
            c->tx_errors += CAN_NACK_PENALTY;
            s = HAL_ERR_IO;
        }
    }
    pthread_mutex_unlock(&g_lock);
    DUMMY_TRACE("can", "port %u send id 0x%x dlc %u: %s", (unsigned)port, (unsigned)frame->id, (unsigned)frame->dlc,
                hal_status_str(s));
    if (hook != NULL) {
        hook(frame, hook_arg);
    }
    fire(notes, n);
    return s;
}

hal_status_t hal_can_receive(uint8_t port, hal_can_frame_t *frame, uint32_t timeout_ms) {
    can_ctrl_t *c;
    uint64_t deadline = dummy_deadline_ms(timeout_ms);
    hal_status_t s = HAL_OK;
    if (port >= HAL_CAN_COUNT || frame == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    c = &g_ctrl[port];
    while (c->init && c->count == 0u) {
        if (timeout_ms == 0u || dummy_cond_wait_until(&g_cond, &g_lock, deadline)) {
            break;
        }
    }
    if (!c->init) {
        s = HAL_ERR_INVALID_STATE;
    } else if (c->count == 0u) {
        s = HAL_ERR_TIMEOUT;
    } else {
        *frame = c->queue[c->head];
        c->head = (c->head + 1u) % CAN_RX_DEPTH;
        c->count--;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_can_add_filter(uint8_t port, uint32_t id, uint32_t mask, bool extended) {
    can_ctrl_t *c;
    hal_status_t s = HAL_OK;
    if (port >= HAL_CAN_COUNT || id > (extended ? CAN_EXT_ID_MAX : CAN_STD_ID_MAX)) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    c = &g_ctrl[port];
    if (!c->init) {
        s = HAL_ERR_INVALID_STATE;
    } else if (c->filter_count >= CAN_FILTER_COUNT) {
        s = HAL_ERR_NO_MEM;
    } else {
        c->filters[c->filter_count].id = id;
        c->filters[c->filter_count].mask = mask;
        c->filters[c->filter_count].extended = extended;
        c->filter_count++;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_can_clear_filters(uint8_t port) {
    hal_status_t s = HAL_OK;
    if (port >= HAL_CAN_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_ctrl[port].init) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        g_ctrl[port].filter_count = 0;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_can_get_status(uint8_t port, hal_can_status_t *status) {
    can_ctrl_t *c;
    hal_status_t s = HAL_OK;
    if (port >= HAL_CAN_COUNT || status == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    c = &g_ctrl[port];
    if (!c->init) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        status->state = state_of(c);
        status->tx_errors = c->tx_errors;
        status->rx_errors = c->rx_errors;
        status->rx_pending = (uint32_t)c->count;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_can_recover(uint8_t port) {
    can_ctrl_t *c;
    hal_status_t s = HAL_OK;
    if (port >= HAL_CAN_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    c = &g_ctrl[port];
    if (!c->init || state_of(c) != HAL_CAN_STATE_BUS_OFF) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        c->tx_errors = 0;
        c->rx_errors = 0;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_can_set_rx_callback(uint8_t port, hal_can_rx_cb_t cb, void *arg) {
    hal_status_t s = HAL_OK;
    if (port >= HAL_CAN_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_ctrl[port].init) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        g_ctrl[port].cb = cb;
        g_ctrl[port].cb_arg = arg;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

// ---------------------------------------------------------------------------------------------
// Simulation controls
// ---------------------------------------------------------------------------------------------

hal_status_t hal_dummy_can_inject(const hal_can_frame_t *frame) {
    can_notice_t notes[HAL_CAN_COUNT];
    size_t n;
    if (frame == NULL || !frame_ok(frame)) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_once(&g_once, module_init);
    pthread_mutex_lock(&g_lock);
    n = deliver(frame, -1, -1, notes);
    pthread_mutex_unlock(&g_lock);
    fire(notes, n);
    return HAL_OK;
}

void hal_dummy_can_set_bus_hook(hal_dummy_can_bus_hook_t hook, void *arg) {
    pthread_mutex_lock(&g_lock);
    g_hook = hook;
    g_hook_arg = arg;
    pthread_mutex_unlock(&g_lock);
}

void hal_dummy_can_set_virtual_node(bool present) {
    pthread_mutex_lock(&g_lock);
    g_virtual_node = present;
    pthread_mutex_unlock(&g_lock);
}

hal_status_t hal_dummy_can_add_errors(uint8_t port, uint32_t tx_errors, uint32_t rx_errors) {
    hal_status_t s = HAL_OK;
    if (port >= HAL_CAN_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_ctrl[port].init) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        g_ctrl[port].tx_errors += tx_errors;
        g_ctrl[port].rx_errors += rx_errors;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

#endif // HAL_ENABLE_CAN
