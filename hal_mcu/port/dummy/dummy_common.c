#include "dummy_common.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

// ---------------------------------------------------------------------------------------------
// Boot state: filled once from the environment that a simulated reset leaves behind.
// ---------------------------------------------------------------------------------------------

static pthread_once_t g_boot_once = PTHREAD_ONCE_INIT;
static uint64_t g_boot_us;
static int g_boot_cause = DUMMY_RESET_POWER_ON;
static int g_boot_wake = DUMMY_WAKE_NONE;
static uint32_t g_retained[DUMMY_RETAINED_MAX];
static pthread_mutex_t g_retained_lock = PTHREAD_MUTEX_INITIALIZER;

static void boot_init(void) {
    const char *s;
    g_boot_us = dummy_mono_us();
    s = getenv("HAL_DUMMY_RESET_CAUSE");
    if (s != NULL) {
        g_boot_cause = atoi(s);
        unsetenv("HAL_DUMMY_RESET_CAUSE");
    }
    s = getenv("HAL_DUMMY_WAKE_SRC");
    if (s != NULL) {
        g_boot_wake = atoi(s);
        unsetenv("HAL_DUMMY_WAKE_SRC");
    }
    s = getenv("HAL_DUMMY_RETAINED");
    if (s != NULL) {
        for (size_t i = 0; i < DUMMY_RETAINED_MAX && *s != '\0'; i++) {
            char *end = NULL;
            g_retained[i] = (uint32_t)strtoul(s, &end, 16);
            if (end == s) {
                break;
            }
            s = (*end == ',') ? end + 1 : end;
        }
        unsetenv("HAL_DUMMY_RETAINED");
    }
}

static void boot_once(void) {
    pthread_once(&g_boot_once, boot_init);
}

// ---------------------------------------------------------------------------------------------
// Time
// ---------------------------------------------------------------------------------------------

uint64_t dummy_mono_us(void) {
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000u + (uint64_t)ts.tv_nsec / 1000u;
}

uint64_t dummy_boot_us(void) {
    boot_once();
    return dummy_mono_us() - g_boot_us;
}

uint64_t dummy_deadline_ms(uint32_t timeout_ms) {
    return dummy_mono_us() + (uint64_t)timeout_ms * 1000u;
}

void dummy_sleep_us(uint64_t us) {
    struct timespec ts;
    uint64_t target = dummy_mono_us() + us;
    ts.tv_sec = (time_t)(target / 1000000u);
    ts.tv_nsec = (long)((target % 1000000u) * 1000u);
    while (clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &ts, NULL) == EINTR) {
    }
}

void dummy_cond_init(pthread_cond_t *cond) {
    pthread_condattr_t attr;
    pthread_condattr_init(&attr);
    pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    pthread_cond_init(cond, &attr);
    pthread_condattr_destroy(&attr);
}

bool dummy_cond_wait_until(pthread_cond_t *cond, pthread_mutex_t *mutex, uint64_t abs_mono_us) {
    struct timespec ts;
    ts.tv_sec = (time_t)(abs_mono_us / 1000000u);
    ts.tv_nsec = (long)((abs_mono_us % 1000000u) * 1000u);
    return pthread_cond_timedwait(cond, mutex, &ts) == ETIMEDOUT;
}

// ---------------------------------------------------------------------------------------------
// Interrupt context emulation
// ---------------------------------------------------------------------------------------------

static pthread_once_t g_isr_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t g_isr_lock;
static __thread uint32_t t_isr_depth;
static __thread uint32_t t_crit_depth;

static void isr_init(void) {
    pthread_mutexattr_t attr;
    pthread_mutexattr_init(&attr);
    pthread_mutexattr_settype(&attr, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&g_isr_lock, &attr);
    pthread_mutexattr_destroy(&attr);
}

void dummy_isr_enter(void) {
    pthread_once(&g_isr_once, isr_init);
    pthread_mutex_lock(&g_isr_lock);
    t_isr_depth++;
}

void dummy_isr_exit(void) {
    if (t_isr_depth > 0u) {
        t_isr_depth--;
        pthread_mutex_unlock(&g_isr_lock);
    }
}

bool dummy_in_isr(void) {
    return t_isr_depth > 0u;
}

uint32_t dummy_crit_enter(void) {
    uint32_t before = t_crit_depth;
    pthread_once(&g_isr_once, isr_init);
    pthread_mutex_lock(&g_isr_lock);
    t_crit_depth++;
    return before;
}

void dummy_crit_exit(uint32_t state) {
    (void)state;
    if (t_crit_depth > 0u) {
        t_crit_depth--;
        pthread_mutex_unlock(&g_isr_lock);
    }
}

void dummy_isr_call(dummy_isr_fn_t fn, void *arg) {
    if (fn == NULL) {
        return;
    }
    dummy_isr_enter();
    fn(arg);
    dummy_isr_exit();
}

// ---------------------------------------------------------------------------------------------
// Reset and retained words
// ---------------------------------------------------------------------------------------------

int dummy_boot_reset_cause(void) {
    boot_once();
    return g_boot_cause;
}

int dummy_boot_wake_source(void) {
    boot_once();
    return g_boot_wake;
}

bool dummy_retained_get(uint32_t index, uint32_t *value) {
    boot_once();
    if (value == NULL || index >= DUMMY_RETAINED_MAX) {
        return false;
    }
    pthread_mutex_lock(&g_retained_lock);
    *value = g_retained[index];
    pthread_mutex_unlock(&g_retained_lock);
    return true;
}

bool dummy_retained_set(uint32_t index, uint32_t value) {
    boot_once();
    if (index >= DUMMY_RETAINED_MAX) {
        return false;
    }
    pthread_mutex_lock(&g_retained_lock);
    g_retained[index] = value;
    pthread_mutex_unlock(&g_retained_lock);
    return true;
}

// Reads the command line of this process into a NULL terminated argument vector.
static char **read_argv(char *storage, size_t storage_size, char **argv, size_t argv_size) {
    int fd = open("/proc/self/cmdline", O_RDONLY | O_CLOEXEC);
    ssize_t n;
    size_t count = 0;
    size_t start = 0;
    if (fd < 0) {
        return NULL;
    }
    n = read(fd, storage, storage_size - 1u);
    close(fd);
    if (n <= 0) {
        return NULL;
    }
    storage[n] = '\0';
    for (size_t i = 0; i < (size_t)n && count + 1u < argv_size; i++) {
        if (storage[i] == '\0') {
            argv[count++] = &storage[start];
            start = i + 1u;
        }
    }
    argv[count] = NULL;
    return (count > 0u) ? argv : NULL;
}

void dummy_reset(int cause, int wake_src) {
    char value[16];
    const char *mode;
    boot_once();
    fflush(NULL);
    mode = getenv("HAL_DUMMY_RESET");
    if (mode != NULL && strcmp(mode, "exit") == 0) {
        fprintf(stderr, "[hal_dummy] system reset (cause %d): exiting because HAL_DUMMY_RESET=exit\n", cause);
        fflush(stderr);
        _exit(0);
    }
    fprintf(stderr, "[hal_dummy] system reset (cause %d): restarting the image\n", cause);
    fflush(stderr);
    snprintf(value, sizeof value, "%d", cause);
    setenv("HAL_DUMMY_RESET_CAUSE", value, 1);
    snprintf(value, sizeof value, "%d", wake_src);
    setenv("HAL_DUMMY_WAKE_SRC", value, 1);
    if (HAL_RETAINED_WORDS > 0) {
        char words[DUMMY_RETAINED_MAX * 9u + 1u];
        size_t pos = 0;
        pthread_mutex_lock(&g_retained_lock);
        for (size_t i = 0; i < DUMMY_RETAINED_MAX; i++) {
            pos += (size_t)snprintf(&words[pos], sizeof words - pos, "%s%x", (i == 0u) ? "" : ",", g_retained[i]);
        }
        pthread_mutex_unlock(&g_retained_lock);
        setenv("HAL_DUMMY_RETAINED", words, 1);
    }
    {
        static char storage[8192];
        static char *argv[256];
        char **av = read_argv(storage, sizeof storage, argv, sizeof argv / sizeof argv[0]);
        if (av != NULL) {
            execv("/proc/self/exe", av);
        }
    }
    fprintf(stderr, "[hal_dummy] cannot restart the image (%s)\n", strerror(errno));
    _exit(1);
}

// ---------------------------------------------------------------------------------------------
// Wake-up source registry
// ---------------------------------------------------------------------------------------------

typedef struct {
    uint32_t pin;
    int edge;
} wake_pin_t;

static pthread_once_t g_wake_once = PTHREAD_ONCE_INIT;
static pthread_mutex_t g_wake_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_wake_cond;
static wake_pin_t g_wake_pins[DUMMY_WAKE_PINS_MAX];
static size_t g_wake_pin_count;
static int g_wake_signalled = DUMMY_WAKE_NONE;

static void wake_init(void) {
    dummy_cond_init(&g_wake_cond);
}

void dummy_wake_clear(void) {
    pthread_once(&g_wake_once, wake_init);
    pthread_mutex_lock(&g_wake_lock);
    g_wake_pin_count = 0;
    g_wake_signalled = DUMMY_WAKE_NONE;
    pthread_mutex_unlock(&g_wake_lock);
}

bool dummy_wake_pin_arm(uint32_t pin, int edge) {
    bool ok = true;
    pthread_once(&g_wake_once, wake_init);
    pthread_mutex_lock(&g_wake_lock);
    for (size_t i = 0; i < g_wake_pin_count; i++) {
        if (g_wake_pins[i].pin == pin) {
            g_wake_pins[i].edge = edge;
            pthread_mutex_unlock(&g_wake_lock);
            return true;
        }
    }
    if (g_wake_pin_count < DUMMY_WAKE_PINS_MAX) {
        g_wake_pins[g_wake_pin_count].pin = pin;
        g_wake_pins[g_wake_pin_count].edge = edge;
        g_wake_pin_count++;
    } else {
        ok = false;
    }
    pthread_mutex_unlock(&g_wake_lock);
    return ok;
}

size_t dummy_wake_pin_count(void) {
    size_t n;
    pthread_mutex_lock(&g_wake_lock);
    n = g_wake_pin_count;
    pthread_mutex_unlock(&g_wake_lock);
    return n;
}

void dummy_wake_signal(int source) {
    pthread_once(&g_wake_once, wake_init);
    pthread_mutex_lock(&g_wake_lock);
    if (g_wake_signalled == DUMMY_WAKE_NONE) {
        g_wake_signalled = source;
    }
    pthread_cond_broadcast(&g_wake_cond);
    pthread_mutex_unlock(&g_wake_lock);
}

void dummy_wake_pin_event(uint32_t pin, bool old_level, bool new_level) {
    bool hit = false;
    pthread_once(&g_wake_once, wake_init);
    pthread_mutex_lock(&g_wake_lock);
    for (size_t i = 0; i < g_wake_pin_count && !hit; i++) {
        if (g_wake_pins[i].pin != pin) {
            continue;
        }
        switch (g_wake_pins[i].edge) {
            case DUMMY_EDGE_RISING:
                hit = !old_level && new_level;
                break;
            case DUMMY_EDGE_FALLING:
                hit = old_level && !new_level;
                break;
            case DUMMY_EDGE_HIGH:
                hit = new_level;
                break;
            default:
                hit = !new_level;
                break;
        }
    }
    if (hit && g_wake_signalled == DUMMY_WAKE_NONE) {
        g_wake_signalled = DUMMY_WAKE_PIN;
        pthread_cond_broadcast(&g_wake_cond);
    }
    pthread_mutex_unlock(&g_wake_lock);
}

int dummy_wake_wait(uint64_t abs_mono_us) {
    int src;
    pthread_once(&g_wake_once, wake_init);
    pthread_mutex_lock(&g_wake_lock);
    while (g_wake_signalled == DUMMY_WAKE_NONE) {
        if (abs_mono_us == 0u) {
            pthread_cond_wait(&g_wake_cond, &g_wake_lock);
        } else if (dummy_cond_wait_until(&g_wake_cond, &g_wake_lock, abs_mono_us)) {
            break;
        }
    }
    src = g_wake_signalled;
    pthread_mutex_unlock(&g_wake_lock);
    return src;
}

// ---------------------------------------------------------------------------------------------
// Files
// ---------------------------------------------------------------------------------------------

int dummy_mkdir_p(const char *path) {
    char buf[512];
    size_t len;
    if (path == NULL || path[0] == '\0') {
        errno = EINVAL;
        return -1;
    }
    len = strlen(path);
    if (len >= sizeof buf) {
        errno = ENAMETOOLONG;
        return -1;
    }
    memcpy(buf, path, len + 1u);
    for (size_t i = 1; i <= len; i++) {
        if (buf[i] == '/' || buf[i] == '\0') {
            char saved = buf[i];
            buf[i] = '\0';
            if (mkdir(buf, 0755) != 0 && errno != EEXIST) {
                return -1;
            }
            buf[i] = saved;
        }
    }
    return 0;
}

static pthread_once_t g_dir_once = PTHREAD_ONCE_INIT;
static char g_dir[400];
static bool g_dir_ok;

static void dir_init(void) {
    const char *env = getenv("HAL_DUMMY_DIR");
    const char *home = getenv("HOME");
    if (env != NULL && env[0] != '\0') {
        snprintf(g_dir, sizeof g_dir, "%s", env);
    } else if (home != NULL && home[0] != '\0') {
        snprintf(g_dir, sizeof g_dir, "%s/.hal_dummy", home);
    } else {
        snprintf(g_dir, sizeof g_dir, "/tmp/hal_dummy-%u", (unsigned)getuid());
    }
    g_dir_ok = (dummy_mkdir_p(g_dir) == 0);
}

const char *dummy_data_dir(void) {
    pthread_once(&g_dir_once, dir_init);
    return g_dir_ok ? g_dir : NULL;
}

// ---------------------------------------------------------------------------------------------
// Trace
// ---------------------------------------------------------------------------------------------

static pthread_once_t g_trace_once = PTHREAD_ONCE_INIT;
static const char *g_trace_spec;

static void trace_init(void) {
    g_trace_spec = getenv("HAL_DUMMY_TRACE");
}

bool dummy_trace_on(const char *group) {
    const char *p;
    size_t glen;
    pthread_once(&g_trace_once, trace_init);
    if (g_trace_spec == NULL || g_trace_spec[0] == '\0') {
        return false;
    }
    if (strcmp(g_trace_spec, "all") == 0) {
        return true;
    }
    glen = strlen(group);
    p = g_trace_spec;
    while (*p != '\0') {
        const char *comma = strchr(p, ',');
        size_t tlen = (comma != NULL) ? (size_t)(comma - p) : strlen(p);
        if (tlen == glen && strncmp(p, group, glen) == 0) {
            return true;
        }
        if (comma == NULL) {
            break;
        }
        p = comma + 1;
    }
    return false;
}

void dummy_trace(const char *group, const char *fmt, ...) {
    char line[256];
    va_list ap;
    uint64_t t = dummy_boot_us();
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    fprintf(stderr, "[%4u.%03u hal_dummy:%s] %s\n", (unsigned)(t / 1000000u), (unsigned)((t / 1000u) % 1000u), group,
            line);
}
