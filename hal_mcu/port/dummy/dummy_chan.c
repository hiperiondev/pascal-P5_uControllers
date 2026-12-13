#include "dummy_chan.h"

#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>

#define CHAN_WRITE_CHUNK 256u
#define CHAN_IDLE_MS     5

// ---------------------------------------------------------------------------------------------
// Receive ring buffer
// ---------------------------------------------------------------------------------------------

static size_t ring_push(dummy_chan_t *c, const uint8_t *data, size_t len) {
    size_t stored = 0;
    pthread_mutex_lock(&c->lock);
    for (size_t i = 0; i < len; i++) {
        if (c->count < c->cap) {
            c->ring[(c->head + c->count) % c->cap] = data[i];
            c->count++;
            stored++;
        } else {
            c->overflow++;
        }
    }
    if (stored > 0u) {
        pthread_cond_broadcast(&c->cond);
    }
    pthread_mutex_unlock(&c->lock);
    return stored;
}

static void notify_event(dummy_chan_t *c, int event) {
    dummy_chan_notify_fn fn;
    void *arg;
    pthread_mutex_lock(&c->lock);
    fn = c->notify;
    arg = c->notify_arg;
    pthread_mutex_unlock(&c->lock);
    if (fn != NULL) {
        fn(arg, event);
    }
}

// ---------------------------------------------------------------------------------------------
// Terminal configuration
// ---------------------------------------------------------------------------------------------

static speed_t baud_to_speed(uint32_t baud) {
    switch (baud) {
        case 50:
            return B50;
        case 75:
            return B75;
        case 110:
            return B110;
        case 134:
            return B134;
        case 150:
            return B150;
        case 200:
            return B200;
        case 300:
            return B300;
        case 600:
            return B600;
        case 1200:
            return B1200;
        case 1800:
            return B1800;
        case 2400:
            return B2400;
        case 4800:
            return B4800;
        case 9600:
            return B9600;
        case 19200:
            return B19200;
        case 38400:
            return B38400;
        case 57600:
            return B57600;
        case 115200:
            return B115200;
        case 230400:
            return B230400;
        case 460800:
            return B460800;
        case 500000:
            return B500000;
        case 921600:
            return B921600;
        case 1000000:
            return B1000000;
        case 2000000:
            return B2000000;
        case 3000000:
            return B3000000;
        default:
            return B0;
    }
}

static hal_status_t tty_apply(int fd, const dummy_chan_tty_t *p) {
    struct termios t;
    if (!isatty(fd)) {
        return HAL_OK;
    }
    if (tcgetattr(fd, &t) != 0) {
        return HAL_ERR_IO;
    }
    cfmakeraw(&t);
    t.c_cflag |= (tcflag_t)(CLOCAL | CREAD);
    if (p != NULL) {
        t.c_cflag &= (tcflag_t) ~(CSIZE | PARENB | PARODD | CSTOPB | CRTSCTS);
        switch (p->data_bits) {
            case 5:
                t.c_cflag |= CS5;
                break;
            case 6:
                t.c_cflag |= CS6;
                break;
            case 7:
                t.c_cflag |= CS7;
                break;
            default:
                t.c_cflag |= CS8;
                break;
        }
        if (p->parity == 1u) {
            t.c_cflag |= PARENB;
        } else if (p->parity == 2u) {
            t.c_cflag |= PARENB | PARODD;
        }
        if (p->stop_bits == 2u) {
            t.c_cflag |= CSTOPB;
        }
        if (p->flow_rtscts) {
            t.c_cflag |= CRTSCTS;
        }
        if (p->baud != 0u) {
            speed_t sp = baud_to_speed(p->baud);
            if (sp == B0) {
                return HAL_ERR_INVALID_ARG;
            }
            cfsetispeed(&t, sp);
            cfsetospeed(&t, sp);
        }
    }
    t.c_cc[VMIN] = 1;
    t.c_cc[VTIME] = 0;
    return (tcsetattr(fd, TCSANOW, &t) == 0) ? HAL_OK : HAL_ERR_IO;
}

// ---------------------------------------------------------------------------------------------
// Receive thread
// ---------------------------------------------------------------------------------------------

static void *rx_thread(void *arg) {
    dummy_chan_t *c = (dummy_chan_t *)arg;
    struct pollfd pf[2];
    bool idle_pending = false;
    uint8_t buf[512];
    pf[0].fd = c->fd_in;
    pf[0].events = POLLIN;
    pf[1].fd = c->wake_pipe[0];
    pf[1].events = POLLIN;
    while (c->running) {
        int rc = poll(pf, 2, idle_pending ? CHAN_IDLE_MS : -1);
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        if (rc == 0) {
            idle_pending = false;
            notify_event(c, DUMMY_CHAN_EV_IDLE);
            continue;
        }
        if ((pf[1].revents & POLLIN) != 0) {
            break;
        }
        if ((pf[0].revents & POLLIN) != 0) {
            ssize_t n = read(c->fd_in, buf, sizeof buf);
            if (n > 0) {
                pthread_mutex_lock(&c->lock);
                c->hup = false;
                pthread_mutex_unlock(&c->lock);
                ring_push(c, buf, (size_t)n);
                idle_pending = true;
                notify_event(c, DUMMY_CHAN_EV_RX);
                continue;
            }
            if (n == 0 && c->kind != DUMMY_CHAN_PTY) {
                // End of file: the other end is gone for good.
                pthread_mutex_lock(&c->lock);
                c->eof = true;
                c->hup = true;
                pthread_mutex_unlock(&c->lock);
                pf[0].fd = -1;
                continue;
            }
            if (n < 0 && errno != EIO && errno != EAGAIN && errno != EINTR) {
                pf[0].fd = -1;
                continue;
            }
        }
        if ((pf[0].revents & (POLLHUP | POLLERR | POLLIN)) != 0) {
            if (c->kind == DUMMY_CHAN_PTY) {
                // The slave side of the pseudo terminal is closed: wait for it to be opened again.
                pthread_mutex_lock(&c->lock);
                c->hup = true;
                pthread_mutex_unlock(&c->lock);
                dummy_sleep_us(10000);
            } else {
                // The other end of a pipe or file is gone for good.
                pthread_mutex_lock(&c->lock);
                c->eof = true;
                c->hup = true;
                pthread_mutex_unlock(&c->lock);
                pf[0].fd = -1;
            }
        }
    }
    return NULL;
}

// ---------------------------------------------------------------------------------------------
// Open and close
// ---------------------------------------------------------------------------------------------

static hal_status_t open_pty(dummy_chan_t *c) {
    char slave[96];
    struct termios t;
    int m = posix_openpt(O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (m < 0) {
        return HAL_ERR_IO;
    }
    if (grantpt(m) != 0 || unlockpt(m) != 0 || ptsname_r(m, slave, sizeof slave) != 0) {
        close(m);
        return HAL_ERR_IO;
    }
    if (tcgetattr(m, &t) == 0) {
        cfmakeraw(&t);
        tcsetattr(m, TCSANOW, &t);
    }
    c->fd_in = m;
    c->fd_out = m;
    snprintf(c->name, sizeof c->name, "pty %s", slave);
    fprintf(stderr, "[hal_dummy] serial line on pseudo terminal %s\n", slave);
    return HAL_OK;
}

static hal_status_t open_device(dummy_chan_t *c, const char *path, const dummy_chan_tty_t *tty) {
    hal_status_t s;
    int fd = open(path, O_RDWR | O_NOCTTY | O_CLOEXEC);
    if (fd < 0) {
        return (errno == ENOENT || errno == ENODEV) ? HAL_ERR_NOT_FOUND : HAL_ERR_IO;
    }
    s = tty_apply(fd, tty);
    if (s != HAL_OK) {
        close(fd);
        return s;
    }
    c->fd_in = fd;
    c->fd_out = fd;
    snprintf(c->name, sizeof c->name, "device %s", path);
    return HAL_OK;
}

hal_status_t dummy_chan_open(dummy_chan_t *c, const char *spec, size_t rx_cap, const dummy_chan_tty_t *tty) {
    hal_status_t s = HAL_OK;
    if (c == NULL || rx_cap == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    memset(c, 0, sizeof *c);
    c->fd_in = -1;
    c->fd_out = -1;
    c->wake_pipe[0] = -1;
    c->wake_pipe[1] = -1;
    if (spec == NULL || spec[0] == '\0') {
        spec = "loop";
    }
    c->ring = (uint8_t *)malloc(rx_cap);
    if (c->ring == NULL) {
        return HAL_ERR_NO_MEM;
    }
    c->cap = rx_cap;
    pthread_mutex_init(&c->lock, NULL);
    pthread_mutex_init(&c->write_lock, NULL);
    dummy_cond_init(&c->cond);
    if (strcmp(spec, "stdio") == 0) {
        c->kind = DUMMY_CHAN_STDIO;
        c->fd_in = STDIN_FILENO;
        c->fd_out = STDOUT_FILENO;
        snprintf(c->name, sizeof c->name, "stdio");
    } else if (strcmp(spec, "loop") == 0) {
        c->kind = DUMMY_CHAN_LOOP;
        snprintf(c->name, sizeof c->name, "loopback");
    } else if (strcmp(spec, "pty") == 0) {
        c->kind = DUMMY_CHAN_PTY;
        s = open_pty(c);
    } else if (spec[0] == '/') {
        c->kind = DUMMY_CHAN_DEVICE;
        s = open_device(c, spec, tty);
    } else {
        s = HAL_ERR_INVALID_ARG;
    }
    if (s == HAL_OK && c->fd_in >= 0) {
        if (pipe2(c->wake_pipe, O_CLOEXEC) != 0) {
            s = HAL_ERR_IO;
        } else {
            c->running = true;
            if (pthread_create(&c->thread, NULL, rx_thread, c) != 0) {
                c->running = false;
                s = HAL_ERR_NO_MEM;
            } else {
                c->thread_started = true;
            }
        }
    }
    if (s != HAL_OK) {
        dummy_chan_close(c);
    }
    return s;
}

void dummy_chan_close(dummy_chan_t *c) {
    if (c == NULL || c->ring == NULL) {
        return;
    }
    if (c->thread_started) {
        c->running = false;
        if (write(c->wake_pipe[1], "x", 1) < 0) {
            // The receive thread also stops when the pipe is closed below.
        }
        pthread_join(c->thread, NULL);
        c->thread_started = false;
    }
    if (c->kind == DUMMY_CHAN_PTY || c->kind == DUMMY_CHAN_DEVICE) {
        if (c->fd_in >= 0) {
            close(c->fd_in);
        }
    }
    if (c->wake_pipe[0] >= 0) {
        close(c->wake_pipe[0]);
    }
    if (c->wake_pipe[1] >= 0) {
        close(c->wake_pipe[1]);
    }
    pthread_cond_destroy(&c->cond);
    pthread_mutex_destroy(&c->lock);
    pthread_mutex_destroy(&c->write_lock);
    free(c->ring);
    memset(c, 0, sizeof *c);
    c->fd_in = -1;
    c->fd_out = -1;
}

void dummy_chan_set_notify(dummy_chan_t *c, dummy_chan_notify_fn fn, void *arg) {
    pthread_mutex_lock(&c->lock);
    c->notify = fn;
    c->notify_arg = arg;
    pthread_mutex_unlock(&c->lock);
}

// ---------------------------------------------------------------------------------------------
// Transmit
// ---------------------------------------------------------------------------------------------

hal_status_t dummy_chan_write(dummy_chan_t *c, const void *data, size_t len, uint32_t timeout_ms) {
    const uint8_t *p = (const uint8_t *)data;
    uint64_t deadline;
    hal_status_t s = HAL_OK;
    if (c->kind == DUMMY_CHAN_LOOP) {
        ring_push(c, p, len);
        if (len > 0u) {
            notify_event(c, DUMMY_CHAN_EV_RX);
            notify_event(c, DUMMY_CHAN_EV_IDLE);
        }
        return HAL_OK;
    }
    deadline = dummy_deadline_ms(timeout_ms);
    pthread_mutex_lock(&c->write_lock);
    while (len > 0u) {
        struct pollfd pf;
        uint64_t now = dummy_mono_us();
        int wait_ms;
        ssize_t n;
        size_t chunk = (len < CHAN_WRITE_CHUNK) ? len : CHAN_WRITE_CHUNK;
        if (now >= deadline) {
            s = HAL_ERR_TIMEOUT;
            break;
        }
        wait_ms = (int)((deadline - now + 999u) / 1000u);
        pf.fd = c->fd_out;
        pf.events = POLLOUT;
        pf.revents = 0;
        if (poll(&pf, 1, wait_ms) < 0) {
            if (errno == EINTR) {
                continue;
            }
            s = HAL_ERR_IO;
            break;
        }
        if ((pf.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0 && (pf.revents & POLLOUT) == 0) {
            s = HAL_ERR_IO;
            break;
        }
        if ((pf.revents & POLLOUT) == 0) {
            continue;
        }
        n = write(c->fd_out, p, chunk);
        if (n < 0) {
            if (errno == EAGAIN || errno == EINTR) {
                continue;
            }
            s = HAL_ERR_IO;
            break;
        }
        p += n;
        len -= (size_t)n;
    }
    pthread_mutex_unlock(&c->write_lock);
    return s;
}

hal_status_t dummy_chan_write_nb(dummy_chan_t *c, const void *data, size_t len, size_t *written) {
    struct pollfd pf;
    int flags;
    ssize_t n;
    size_t chunk;
    *written = 0;
    if (len == 0u) {
        return HAL_OK;
    }
    if (c->kind == DUMMY_CHAN_LOOP) {
        *written = ring_push(c, (const uint8_t *)data, len);
        if (*written > 0u) {
            notify_event(c, DUMMY_CHAN_EV_RX);
        }
        return HAL_OK;
    }
    pthread_mutex_lock(&c->write_lock);
    pf.fd = c->fd_out;
    pf.events = POLLOUT;
    pf.revents = 0;
    if (poll(&pf, 1, 0) <= 0 || (pf.revents & POLLOUT) == 0) {
        pthread_mutex_unlock(&c->write_lock);
        return ((pf.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0) ? HAL_ERR_IO : HAL_OK;
    }
    chunk = (len < CHAN_WRITE_CHUNK) ? len : CHAN_WRITE_CHUNK;
    flags = fcntl(c->fd_out, F_GETFL);
    fcntl(c->fd_out, F_SETFL, flags | O_NONBLOCK);
    n = write(c->fd_out, data, chunk);
    fcntl(c->fd_out, F_SETFL, flags);
    pthread_mutex_unlock(&c->write_lock);
    if (n < 0) {
        return (errno == EAGAIN || errno == EINTR) ? HAL_OK : HAL_ERR_IO;
    }
    *written = (size_t)n;
    return HAL_OK;
}

// ---------------------------------------------------------------------------------------------
// Receive
// ---------------------------------------------------------------------------------------------

size_t dummy_chan_read(dummy_chan_t *c, void *buf, size_t len, uint32_t timeout_ms) {
    uint8_t *out = (uint8_t *)buf;
    size_t n;
    uint64_t deadline = dummy_deadline_ms(timeout_ms);
    pthread_mutex_lock(&c->lock);
    while (c->count == 0u && timeout_ms != 0u) {
        if (dummy_cond_wait_until(&c->cond, &c->lock, deadline)) {
            break;
        }
    }
    n = (c->count < len) ? c->count : len;
    for (size_t i = 0; i < n; i++) {
        out[i] = c->ring[c->head];
        c->head = (c->head + 1u) % c->cap;
    }
    c->count -= n;
    pthread_mutex_unlock(&c->lock);
    return n;
}

size_t dummy_chan_available(dummy_chan_t *c) {
    size_t n;
    pthread_mutex_lock(&c->lock);
    n = c->count;
    pthread_mutex_unlock(&c->lock);
    return n;
}

void dummy_chan_clear(dummy_chan_t *c) {
    pthread_mutex_lock(&c->lock);
    c->head = 0;
    c->count = 0;
    pthread_mutex_unlock(&c->lock);
}

uint32_t dummy_chan_take_overflow(dummy_chan_t *c) {
    uint32_t n;
    pthread_mutex_lock(&c->lock);
    n = c->overflow;
    c->overflow = 0;
    pthread_mutex_unlock(&c->lock);
    return n;
}

size_t dummy_chan_inject(dummy_chan_t *c, const void *data, size_t len) {
    size_t stored = ring_push(c, (const uint8_t *)data, len);
    if (stored > 0u) {
        notify_event(c, DUMMY_CHAN_EV_RX);
        notify_event(c, DUMMY_CHAN_EV_IDLE);
    }
    return stored;
}

bool dummy_chan_connected(dummy_chan_t *c) {
    bool up;
    pthread_mutex_lock(&c->lock);
    up = !c->hup;
    pthread_mutex_unlock(&c->lock);
    return up;
}

hal_status_t dummy_chan_set_baud(dummy_chan_t *c, uint32_t baud) {
    if (c->kind != DUMMY_CHAN_DEVICE || !isatty(c->fd_in)) {
        return HAL_OK;
    }
    {
        struct termios t;
        speed_t sp = baud_to_speed(baud);
        if (sp == B0) {
            return HAL_ERR_INVALID_ARG;
        }
        if (tcgetattr(c->fd_in, &t) != 0) {
            return HAL_ERR_IO;
        }
        cfsetispeed(&t, sp);
        cfsetospeed(&t, sp);
        return (tcsetattr(c->fd_in, TCSANOW, &t) == 0) ? HAL_OK : HAL_ERR_IO;
    }
}

hal_status_t dummy_chan_send_break(dummy_chan_t *c, uint32_t duration_us) {
    if (c->kind == DUMMY_CHAN_DEVICE && isatty(c->fd_out)) {
        tcsendbreak(c->fd_out, 0);
    }
    dummy_sleep_us(duration_us);
    return HAL_OK;
}

const char *dummy_chan_name(const dummy_chan_t *c) {
    return c->name;
}
