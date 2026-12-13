#include "dummy_common.h"
#include "hal_dummy.h"

#if HAL_ENABLE_TIMER

// Time and timers backed by the Linux monotonic clock. Software timers are served by one
// scheduler thread; callbacks run in that thread (task context, HAL_TIMER_CB_IN_ISR is 0). A timer
// keeps its slot until hal_timer_stop, also after a one-shot timer has fired.

#define TIMER_SLOTS   16
#define SPIN_LIMIT_US 50u

typedef struct {
    bool used;
    bool active;
    bool running;
    const hal_timer_t *owner;
    hal_timer_mode_t mode;
    uint32_t period_us;
    uint64_t next_us;
    hal_timer_cb_t cb;
    void *arg;
} slot_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_wake;
static pthread_cond_t g_done;
static pthread_once_t g_once = PTHREAD_ONCE_INIT;
static pthread_t g_sched;
static bool g_sched_started;
static slot_t g_slot[TIMER_SLOTS];

uint64_t hal_time_us(void) {
    return dummy_boot_us();
}

void hal_delay_us(uint32_t us) {
    if (us < SPIN_LIMIT_US) {
        uint64_t end = dummy_mono_us() + us;
        while (dummy_mono_us() < end) {
        }
    } else {
        dummy_sleep_us(us);
    }
}

void hal_delay_ms(uint32_t ms) {
    dummy_sleep_us((uint64_t)ms * 1000u);
}

// ---------------------------------------------------------------------------------------------
// Scheduler thread
// ---------------------------------------------------------------------------------------------

static void *scheduler(void *unused) {
    (void)unused;
    pthread_mutex_lock(&g_lock);
    for (;;) {
        uint64_t earliest = 0;
        uint64_t now;
        bool any = false;
        for (size_t i = 0; i < TIMER_SLOTS; i++) {
            if (g_slot[i].used && g_slot[i].active && (!any || g_slot[i].next_us < earliest)) {
                earliest = g_slot[i].next_us;
                any = true;
            }
        }
        if (!any) {
            pthread_cond_wait(&g_wake, &g_lock);
            continue;
        }
        now = dummy_mono_us();
        if (earliest > now) {
            dummy_cond_wait_until(&g_wake, &g_lock, earliest);
            continue;
        }
        for (size_t i = 0; i < TIMER_SLOTS; i++) {
            slot_t *s = &g_slot[i];
            if (s->used && s->active && s->next_us <= now) {
                hal_timer_cb_t cb = s->cb;
                void *arg = s->arg;
                if (s->mode == HAL_TIMER_PERIODIC) {
                    s->next_us += s->period_us;
                    if (s->next_us <= now) {
                        // A slow callback must not make the timer fire in a burst to catch up.
                        s->next_us = now + s->period_us;
                    }
                } else {
                    s->active = false;
                }
                s->running = true;
                pthread_mutex_unlock(&g_lock);
                cb(arg);
                pthread_mutex_lock(&g_lock);
                s->running = false;
                pthread_cond_broadcast(&g_done);
            }
        }
    }
    return NULL;
}

static void module_init(void) {
    dummy_cond_init(&g_wake);
    dummy_cond_init(&g_done);
}

static slot_t *slot_of(const hal_timer_t *t) {
    slot_t *s = (slot_t *)t->priv;
    if (s != NULL && s >= &g_slot[0] && s < &g_slot[TIMER_SLOTS] && s->used && s->owner == t) {
        return s;
    }
    return NULL;
}

hal_status_t hal_timer_start(hal_timer_t *t, hal_timer_mode_t mode, uint32_t period_us, hal_timer_cb_t cb, void *arg) {
    slot_t *s;
    if (t == NULL || cb == NULL || period_us == 0u || (unsigned)mode > (unsigned)HAL_TIMER_PERIODIC) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_once(&g_once, module_init);
    pthread_mutex_lock(&g_lock);
    s = slot_of(t);
    if (s == NULL) {
        for (size_t i = 0; i < TIMER_SLOTS; i++) {
            if (!g_slot[i].used) {
                s = &g_slot[i];
                break;
            }
        }
    }
    if (s == NULL) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_BUSY;
    }
    if (!g_sched_started) {
        if (pthread_create(&g_sched, NULL, scheduler, NULL) != 0) {
            pthread_mutex_unlock(&g_lock);
            return HAL_ERR_NO_MEM;
        }
        pthread_detach(g_sched);
        g_sched_started = true;
    }
    s->used = true;
    s->active = true;
    s->owner = t;
    s->mode = mode;
    s->period_us = period_us;
    s->next_us = dummy_mono_us() + period_us;
    s->cb = cb;
    s->arg = arg;
    t->priv = s;
    pthread_cond_broadcast(&g_wake);
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_timer_stop(hal_timer_t *t) {
    slot_t *s;
    if (t == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_once(&g_once, module_init);
    pthread_mutex_lock(&g_lock);
    s = slot_of(t);
    if (s == NULL) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_STATE;
    }
    s->active = false;
    // Wait for a callback that is running on the scheduler thread, unless the caller is that callback.
    while (s->running && !pthread_equal(pthread_self(), g_sched)) {
        pthread_cond_wait(&g_done, &g_lock);
    }
    s->used = false;
    s->owner = NULL;
    t->priv = NULL;
    pthread_cond_broadcast(&g_wake);
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

#endif // HAL_ENABLE_TIMER
