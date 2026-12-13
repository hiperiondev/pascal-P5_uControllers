#include "dummy_common.h"
#include "hal_dummy.h"

#include <arpa/inet.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>

#if HAL_ENABLE_NET

// TCP and UDP sockets over the network of the host (BSD sockets). The socket is the one of the operating
// system, kept non-blocking; every timeout is implemented with poll. @c priv of a socket holds the file
// descriptor plus one, so that NULL means "closed". Name resolution uses getaddrinfo in a helper thread so
// that the timeout of hal_net_resolve is respected. The group does not depend on the WiFi group: the host
// network is always the active interface.

static int fd_of(const hal_net_socket_t *s) {
    return (s != NULL && s->priv != NULL) ? (int)((intptr_t)s->priv - 1) : -1;
}

static void set_fd(hal_net_socket_t *s, int fd) {
    s->priv = (void *)((intptr_t)fd + 1);
}

static hal_ipv4_t ipv4_of(const struct in_addr *a) {
    hal_ipv4_t r;
    memcpy(&r, &a->s_addr, 4);
    return r;
}

static void fill_sockaddr(struct sockaddr_in *sa, hal_ipv4_t addr, uint16_t port) {
    memset(sa, 0, sizeof *sa);
    sa->sin_family = AF_INET;
    sa->sin_port = htons(port);
    memcpy(&sa->sin_addr.s_addr, &addr, 4);
}

// Waits for the events on a descriptor until the deadline. Returns the events that happened, 0 on timeout, -1 on error.
static int wait_fd(int fd, short events, uint64_t deadline_us) {
    for (;;) {
        struct pollfd p = {fd, events, 0};
        uint64_t now = dummy_mono_us();
        int ms = (deadline_us > now) ? (int)((deadline_us - now + 999u) / 1000u) : 0;
        int rc = poll(&p, 1, ms);
        if (rc < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        return (rc == 0) ? 0 : p.revents;
    }
}

static hal_status_t errno_status(int e) {
    switch (e) {
        case EADDRINUSE:
            return HAL_ERR_BUSY;
        case EAGAIN:
            return HAL_ERR_TIMEOUT;
        case ENOMEM:
        case ENOBUFS:
        case EMFILE:
        case ENFILE:
            return HAL_ERR_NO_MEM;
        default:
            return HAL_ERR_IO;
    }
}

// ---------------------------------------------------------------------------------------------
// Name resolution
// ---------------------------------------------------------------------------------------------

typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t cond;
    char host[256];
    bool done;
    bool ok;
    bool abandoned;
    hal_ipv4_t addr;
} resolve_job_t;

static void *resolve_thread(void *p) {
    resolve_job_t *job = (resolve_job_t *)p;
    struct addrinfo hints;
    struct addrinfo *res = NULL;
    bool ok = false;
    hal_ipv4_t addr = {0, 0, 0, 0};
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    if (getaddrinfo(job->host, NULL, &hints, &res) == 0 && res != NULL) {
        addr = ipv4_of(&((const struct sockaddr_in *)(const void *)res->ai_addr)->sin_addr);
        ok = true;
    }
    if (res != NULL) {
        freeaddrinfo(res);
    }
    pthread_mutex_lock(&job->lock);
    job->ok = ok;
    job->addr = addr;
    job->done = true;
    pthread_cond_broadcast(&job->cond);
    if (job->abandoned) {
        pthread_mutex_unlock(&job->lock);
        pthread_mutex_destroy(&job->lock);
        pthread_cond_destroy(&job->cond);
        free(job);
        return NULL;
    }
    pthread_mutex_unlock(&job->lock);
    return NULL;
}

hal_status_t hal_net_resolve(const char *hostname, hal_ipv4_t *addr, uint32_t timeout_ms) {
    struct in_addr literal;
    resolve_job_t *job;
    pthread_t th;
    pthread_attr_t attr;
    uint64_t deadline = dummy_deadline_ms(timeout_ms);
    hal_status_t s;
    if (hostname == NULL || addr == NULL || hostname[0] == '\0' || strlen(hostname) >= sizeof job->host) {
        return HAL_ERR_INVALID_ARG;
    }
    if (inet_pton(AF_INET, hostname, &literal) == 1) {
        *addr = ipv4_of(&literal);
        return HAL_OK;
    }
    job = (resolve_job_t *)calloc(1, sizeof *job);
    if (job == NULL) {
        return HAL_ERR_NO_MEM;
    }
    pthread_mutex_init(&job->lock, NULL);
    dummy_cond_init(&job->cond);
    snprintf(job->host, sizeof job->host, "%s", hostname);
    pthread_attr_init(&attr);
    pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
    if (pthread_create(&th, &attr, resolve_thread, job) != 0) {
        pthread_attr_destroy(&attr);
        pthread_mutex_destroy(&job->lock);
        pthread_cond_destroy(&job->cond);
        free(job);
        return HAL_ERR_NO_MEM;
    }
    pthread_attr_destroy(&attr);
    pthread_mutex_lock(&job->lock);
    while (!job->done) {
        if (dummy_cond_wait_until(&job->cond, &job->lock, deadline)) {
            break;
        }
    }
    if (job->done) {
        s = job->ok ? HAL_OK : HAL_ERR_NOT_FOUND;
        if (job->ok) {
            *addr = job->addr;
        }
        pthread_mutex_unlock(&job->lock);
        pthread_mutex_destroy(&job->lock);
        pthread_cond_destroy(&job->cond);
        free(job);
    } else {
        // The helper thread still runs; it frees the job when it finishes.
        job->abandoned = true;
        pthread_mutex_unlock(&job->lock);
        s = HAL_ERR_TIMEOUT;
    }
    return s;
}

// ---------------------------------------------------------------------------------------------
// Sockets
// ---------------------------------------------------------------------------------------------

hal_status_t hal_net_socket_open(hal_net_proto_t proto, hal_net_socket_t *sock) {
    int fd;
    int one = 1;
    if (sock == NULL || (proto != HAL_NET_TCP && proto != HAL_NET_UDP)) {
        return HAL_ERR_INVALID_ARG;
    }
    fd = socket(AF_INET, (proto == HAL_NET_TCP) ? SOCK_STREAM : SOCK_DGRAM, 0);
    if (fd < 0) {
        return errno_status(errno);
    }
    fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK);
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    if (proto == HAL_NET_TCP) {
        setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    }
    sock->proto = proto;
    set_fd(sock, fd);
    return HAL_OK;
}

hal_status_t hal_net_socket_close(hal_net_socket_t *sock) {
    int fd;
    if (sock == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    fd = fd_of(sock);
    if (fd < 0) {
        return HAL_ERR_INVALID_STATE;
    }
    close(fd);
    sock->priv = NULL;
    return HAL_OK;
}

hal_status_t hal_net_connect(hal_net_socket_t *sock, hal_ipv4_t addr, uint16_t port, uint32_t timeout_ms) {
    struct sockaddr_in sa;
    int fd = fd_of(sock);
    int rc;
    if (sock == NULL || port == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (fd < 0) {
        return HAL_ERR_INVALID_STATE;
    }
    fill_sockaddr(&sa, addr, port);
    rc = connect(fd, (const struct sockaddr *)&sa, sizeof sa);
    if (rc == 0) {
        return HAL_OK;
    }
    if (errno == EINPROGRESS) {
        int ev = wait_fd(fd, POLLOUT, dummy_deadline_ms(timeout_ms));
        int err = 0;
        socklen_t len = sizeof err;
        if (ev < 0) {
            return HAL_ERR_IO;
        }
        if (ev == 0) {
            return HAL_ERR_TIMEOUT;
        }
        if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &err, &len) != 0 || err != 0) {
            return errno_status(err);
        }
        return HAL_OK;
    }
    return (errno == EISCONN) ? HAL_ERR_INVALID_STATE : errno_status(errno);
}

hal_status_t hal_net_bind(hal_net_socket_t *sock, uint16_t port) {
    struct sockaddr_in sa;
    int one = 1;
    int fd = fd_of(sock);
    if (sock == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (fd < 0) {
        return HAL_ERR_INVALID_STATE;
    }
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    fill_sockaddr(&sa, HAL_IPV4(0, 0, 0, 0), port);
    return (bind(fd, (const struct sockaddr *)&sa, sizeof sa) == 0) ? HAL_OK : errno_status(errno);
}

hal_status_t hal_net_listen(hal_net_socket_t *sock, uint8_t backlog) {
    int fd = fd_of(sock);
    if (sock == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (fd < 0 || sock->proto != HAL_NET_TCP) {
        return HAL_ERR_INVALID_STATE;
    }
    return (listen(fd, (backlog == 0u) ? 1 : (int)backlog) == 0) ? HAL_OK : errno_status(errno);
}

hal_status_t hal_net_accept(hal_net_socket_t *listen_sock, hal_net_socket_t *client_sock, hal_ipv4_t *client_addr,
                            uint32_t timeout_ms) {
    struct sockaddr_in sa;
    socklen_t len = sizeof sa;
    int lfd = fd_of(listen_sock);
    int cfd;
    int ev;
    int one = 1;
    if (listen_sock == NULL || client_sock == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (lfd < 0 || listen_sock->proto != HAL_NET_TCP) {
        return HAL_ERR_INVALID_STATE;
    }
    ev = wait_fd(lfd, POLLIN, dummy_deadline_ms(timeout_ms));
    if (ev < 0) {
        return HAL_ERR_IO;
    }
    if (ev == 0) {
        return HAL_ERR_TIMEOUT;
    }
    cfd = accept(lfd, (struct sockaddr *)&sa, &len);
    if (cfd < 0) {
        return errno_status(errno);
    }
    fcntl(cfd, F_SETFL, fcntl(cfd, F_GETFL, 0) | O_NONBLOCK);
    fcntl(cfd, F_SETFD, FD_CLOEXEC);
    setsockopt(cfd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one);
    client_sock->proto = HAL_NET_TCP;
    set_fd(client_sock, cfd);
    if (client_addr != NULL) {
        *client_addr = ipv4_of(&sa.sin_addr);
    }
    return HAL_OK;
}

hal_status_t hal_net_send(hal_net_socket_t *sock, const void *data, size_t len, size_t *sent, uint32_t timeout_ms) {
    const uint8_t *p = (const uint8_t *)data;
    size_t done = 0;
    uint64_t deadline = dummy_deadline_ms(timeout_ms);
    int fd = fd_of(sock);
    hal_status_t s = HAL_OK;
    if (sent != NULL) {
        *sent = 0;
    }
    if (sock == NULL || (data == NULL && len > 0u)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (fd < 0) {
        return HAL_ERR_INVALID_STATE;
    }
    while (done < len) {
        ssize_t n = send(fd, p + done, len - done, MSG_NOSIGNAL);
        if (n > 0) {
            done += (size_t)n;
            if (sock->proto == HAL_NET_UDP) {
                break;
            }
            continue;
        }
        if (n < 0 && errno == EINTR) {
            continue;
        }
        if (n < 0 && errno == EAGAIN) {
            int ev = wait_fd(fd, POLLOUT, deadline);
            if (ev > 0) {
                continue;
            }
            s = (ev == 0) ? HAL_ERR_TIMEOUT : HAL_ERR_IO;
            break;
        }
        s = (errno == EPIPE || errno == ECONNRESET || errno == ENOTCONN) ? HAL_ERR_INVALID_STATE : errno_status(errno);
        break;
    }
    if (sent != NULL) {
        *sent = done;
    }
    // A partial write is reported through @p sent; only a send that moved nothing is an error.
    return (done > 0u || len == 0u) ? HAL_OK : s;
}

hal_status_t hal_net_sendto(hal_net_socket_t *sock, const void *data, size_t len, hal_ipv4_t addr, uint16_t port,
                            size_t *sent) {
    struct sockaddr_in sa;
    ssize_t n;
    int fd = fd_of(sock);
    if (sent != NULL) {
        *sent = 0;
    }
    if (sock == NULL || (data == NULL && len > 0u) || port == 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (fd < 0 || sock->proto != HAL_NET_UDP) {
        return HAL_ERR_INVALID_STATE;
    }
    fill_sockaddr(&sa, addr, port);
    n = sendto(fd, data, len, MSG_NOSIGNAL, (const struct sockaddr *)&sa, sizeof sa);
    if (n < 0) {
        return errno_status(errno);
    }
    if (sent != NULL) {
        *sent = (size_t)n;
    }
    return HAL_OK;
}

hal_status_t hal_net_recv(hal_net_socket_t *sock, void *buf, size_t len, size_t *read_len, uint32_t timeout_ms) {
    return hal_net_recvfrom(sock, buf, len, read_len, NULL, NULL, timeout_ms);
}

hal_status_t hal_net_recvfrom(hal_net_socket_t *sock, void *buf, size_t len, size_t *read_len, hal_ipv4_t *src_addr,
                              uint16_t *src_port, uint32_t timeout_ms) {
    struct sockaddr_in sa;
    socklen_t sl = sizeof sa;
    int fd = fd_of(sock);
    int ev;
    ssize_t n;
    if (read_len != NULL) {
        *read_len = 0;
    }
    if (sock == NULL || read_len == NULL || (buf == NULL && len > 0u)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (fd < 0) {
        return HAL_ERR_INVALID_STATE;
    }
    if (len == 0u) {
        return HAL_OK;
    }
    ev = wait_fd(fd, POLLIN, dummy_deadline_ms(timeout_ms));
    if (ev < 0) {
        return HAL_ERR_IO;
    }
    if (ev == 0) {
        return HAL_OK;
    }
    memset(&sa, 0, sizeof sa);
    n = recvfrom(fd, buf, len, 0, (struct sockaddr *)&sa, &sl);
    if (n < 0) {
        if (errno == EAGAIN || errno == EINTR) {
            return HAL_OK;
        }
        return (errno == ECONNRESET) ? HAL_OK : errno_status(errno);
    }
    *read_len = (size_t)n;
    if (src_addr != NULL) {
        *src_addr = ipv4_of(&sa.sin_addr);
    }
    if (src_port != NULL) {
        *src_port = ntohs(sa.sin_port);
    }
    return HAL_OK;
}

hal_status_t hal_net_is_connected(hal_net_socket_t *sock, bool *connected) {
    struct sockaddr_in sa;
    socklen_t sl = sizeof sa;
    struct pollfd p;
    int fd = fd_of(sock);
    if (sock == NULL || connected == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (fd < 0) {
        return HAL_ERR_INVALID_STATE;
    }
    *connected = false;
    if (getpeername(fd, (struct sockaddr *)&sa, &sl) != 0) {
        return HAL_OK;
    }
    *connected = true;
    if (sock->proto == HAL_NET_TCP) {
        p.fd = fd;
        p.events = POLLIN;
        p.revents = 0;
        if (poll(&p, 1, 0) > 0) {
            char c;
            if ((p.revents & (POLLERR | POLLHUP)) != 0 ||
                ((p.revents & POLLIN) != 0 && recv(fd, &c, 1, MSG_PEEK | MSG_DONTWAIT) == 0)) {
                *connected = false;
            }
        }
    }
    return HAL_OK;
}

#endif // HAL_ENABLE_NET
