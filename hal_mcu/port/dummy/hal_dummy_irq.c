#include "dummy_common.h"
#include "hal_dummy.h"

#if HAL_ENABLE_IRQ

// Interrupt emulation. Masking interrupts takes a global recursive lock: every callback that the
// port dispatches "in interrupt context" (GPIO, UART, timers of the hardware groups, ...) first
// takes the same lock, so a thread inside a critical section is never preempted by a callback.
// The vector table below belongs to the application: vectors are raised with
// hal_dummy_irq_trigger. Priorities are stored but do not preempt (callbacks never nest across threads).

typedef struct {
    bool enabled;
    bool pending;
    hal_irq_handler_t handler;
    void *arg;
    uint8_t priority;
} vector_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static vector_t g_vec[HAL_DUMMY_IRQ_COUNT];

hal_irq_state_t hal_irq_save(void) {
    return (hal_irq_state_t)dummy_crit_enter();
}

void hal_irq_restore(hal_irq_state_t state) {
    dummy_crit_exit((uint32_t)state);
}

bool hal_in_isr(void) {
    return dummy_in_isr();
}

// Runs the handler of a vector if it is enabled, has a handler and a request is pending.
static void dispatch_if_ready(hal_irq_num_t irq) {
    hal_irq_handler_t h = NULL;
    void *arg = NULL;
    pthread_mutex_lock(&g_lock);
    if (g_vec[irq].enabled && g_vec[irq].pending && g_vec[irq].handler != NULL) {
        g_vec[irq].pending = false;
        h = g_vec[irq].handler;
        arg = g_vec[irq].arg;
    }
    pthread_mutex_unlock(&g_lock);
    if (h != NULL) {
        DUMMY_TRACE("irq", "vector %u dispatched", (unsigned)irq);
        dummy_isr_call(h, arg);
    }
}

hal_status_t hal_irq_enable(hal_irq_num_t irq) {
    if (irq >= (hal_irq_num_t)HAL_DUMMY_IRQ_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    g_vec[irq].enabled = true;
    pthread_mutex_unlock(&g_lock);
    dispatch_if_ready(irq);
    return HAL_OK;
}

hal_status_t hal_irq_disable(hal_irq_num_t irq) {
    if (irq >= (hal_irq_num_t)HAL_DUMMY_IRQ_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    g_vec[irq].enabled = false;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_irq_attach(hal_irq_num_t irq, hal_irq_handler_t handler, void *arg) {
    if (irq >= (hal_irq_num_t)HAL_DUMMY_IRQ_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    g_vec[irq].handler = handler;
    g_vec[irq].arg = arg;
    pthread_mutex_unlock(&g_lock);
    dispatch_if_ready(irq);
    return HAL_OK;
}

hal_status_t hal_irq_clear_pending(hal_irq_num_t irq) {
    if (irq >= (hal_irq_num_t)HAL_DUMMY_IRQ_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    g_vec[irq].pending = false;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_irq_set_priority(hal_irq_num_t irq, uint8_t priority) {
    if (irq >= (hal_irq_num_t)HAL_DUMMY_IRQ_COUNT || priority >= (uint8_t)HAL_IRQ_PRIORITY_LEVELS) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    g_vec[irq].priority = priority;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

// ---------------------------------------------------------------------------------------------
// Simulation controls (hal_dummy.h)
// ---------------------------------------------------------------------------------------------

hal_status_t hal_dummy_irq_trigger(hal_irq_num_t irq) {
    if (irq >= (hal_irq_num_t)HAL_DUMMY_IRQ_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    g_vec[irq].pending = true;
    pthread_mutex_unlock(&g_lock);
    dispatch_if_ready(irq);
    return HAL_OK;
}

#endif // HAL_ENABLE_IRQ
