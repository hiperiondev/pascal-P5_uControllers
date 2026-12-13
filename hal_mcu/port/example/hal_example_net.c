#include "example_at.h"

#if HAL_ENABLE_NET

// Sockets of the EX32 family. The EX32 has no TCP/IP stack of its own, so a port for the base chip
// reports HAL_ERR_NOT_SUPPORTED for the whole group (HAL_HAS_NET_SOCKETS is 0).
//
// The branch under HAL_HAS_NET_SOCKETS belongs to a board whose Wi-Fi module runs the stack, which is the
// configuration of hal_example_wifi.c. Name resolution is a single command of such a module and is shown
// here as a worked case. The socket calls would map onto the module's multi-connection commands
// (AT+CIPSTART, AT+CIPSEND and the "+IPD" data notifications), which needs a receive task to sort the
// incoming data into one buffer per socket; that machinery is longer than an example should be, so those
// functions report HAL_ERR_NOT_SUPPORTED here. A chip with its own stack (lwIP, for example) would
// implement them by forwarding to the stack's socket functions one for one, converting the errors to
// HAL_ERR_* codes and the timeouts to the stack's own units.

#if HAL_HAS_NET_SOCKETS

#define NET_RESP_MAX 128u

hal_status_t hal_net_resolve(const char *hostname, hal_ipv4_t *addr, uint32_t timeout_ms) {
    char cmd[96];
    char resp[NET_RESP_MAX];
    const char *p;
    char text[20];
    hal_status_t s;
    if (hostname == NULL || addr == NULL || hostname[0] == '\0' || strlen(hostname) > 64u ||
        strpbrk(hostname, "\",\\\r\n") != NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    snprintf(cmd, sizeof cmd, "AT+CIPDOMAIN=\"%s\"", hostname);
    s = ex_at_cmd(cmd, resp, sizeof resp, timeout_ms);
    if (s != HAL_OK) {
        return (s == HAL_ERR_IO) ? HAL_ERR_NOT_FOUND : s;
    }
    // Answer: +CIPDOMAIN:"<address>"
    p = strchr(resp, '"');
    if (p == NULL || sscanf(p + 1, "%19[0-9.]", text) != 1) {
        return HAL_ERR_IO;
    }
    return ex_parse_ipv4(text, addr) ? HAL_OK : HAL_ERR_IO;
}

hal_status_t hal_net_socket_open(hal_net_proto_t proto, hal_net_socket_t *sock) {
    (void)proto;
    (void)sock;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_socket_close(hal_net_socket_t *sock) {
    (void)sock;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_connect(hal_net_socket_t *sock, hal_ipv4_t addr, uint16_t port, uint32_t timeout_ms) {
    (void)sock;
    (void)addr;
    (void)port;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_bind(hal_net_socket_t *sock, uint16_t port) {
    (void)sock;
    (void)port;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_listen(hal_net_socket_t *sock, uint8_t backlog) {
    (void)sock;
    (void)backlog;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_accept(hal_net_socket_t *listen_sock, hal_net_socket_t *client_sock, hal_ipv4_t *client_addr,
                            uint32_t timeout_ms) {
    (void)listen_sock;
    (void)client_sock;
    (void)client_addr;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_send(hal_net_socket_t *sock, const void *data, size_t len, size_t *sent, uint32_t timeout_ms) {
    (void)sock;
    (void)data;
    (void)len;
    (void)sent;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_sendto(hal_net_socket_t *sock, const void *data, size_t len, hal_ipv4_t addr, uint16_t port,
                            size_t *sent) {
    (void)sock;
    (void)data;
    (void)len;
    (void)addr;
    (void)port;
    (void)sent;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_recv(hal_net_socket_t *sock, void *buf, size_t len, size_t *read_len, uint32_t timeout_ms) {
    (void)sock;
    (void)buf;
    (void)len;
    (void)read_len;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_recvfrom(hal_net_socket_t *sock, void *buf, size_t len, size_t *read_len, hal_ipv4_t *src_addr,
                              uint16_t *src_port, uint32_t timeout_ms) {
    (void)sock;
    (void)buf;
    (void)len;
    (void)read_len;
    (void)src_addr;
    (void)src_port;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_is_connected(hal_net_socket_t *sock, bool *connected) {
    (void)sock;
    (void)connected;
    return HAL_ERR_NOT_SUPPORTED;
}

#else

hal_status_t hal_net_resolve(const char *hostname, hal_ipv4_t *addr, uint32_t timeout_ms) {
    (void)hostname;
    (void)addr;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_socket_open(hal_net_proto_t proto, hal_net_socket_t *sock) {
    (void)proto;
    (void)sock;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_socket_close(hal_net_socket_t *sock) {
    (void)sock;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_connect(hal_net_socket_t *sock, hal_ipv4_t addr, uint16_t port, uint32_t timeout_ms) {
    (void)sock;
    (void)addr;
    (void)port;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_bind(hal_net_socket_t *sock, uint16_t port) {
    (void)sock;
    (void)port;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_listen(hal_net_socket_t *sock, uint8_t backlog) {
    (void)sock;
    (void)backlog;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_accept(hal_net_socket_t *listen_sock, hal_net_socket_t *client_sock, hal_ipv4_t *client_addr,
                            uint32_t timeout_ms) {
    (void)listen_sock;
    (void)client_sock;
    (void)client_addr;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_send(hal_net_socket_t *sock, const void *data, size_t len, size_t *sent, uint32_t timeout_ms) {
    (void)sock;
    (void)data;
    (void)len;
    (void)sent;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_sendto(hal_net_socket_t *sock, const void *data, size_t len, hal_ipv4_t addr, uint16_t port,
                            size_t *sent) {
    (void)sock;
    (void)data;
    (void)len;
    (void)addr;
    (void)port;
    (void)sent;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_recv(hal_net_socket_t *sock, void *buf, size_t len, size_t *read_len, uint32_t timeout_ms) {
    (void)sock;
    (void)buf;
    (void)len;
    (void)read_len;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_recvfrom(hal_net_socket_t *sock, void *buf, size_t len, size_t *read_len, hal_ipv4_t *src_addr,
                              uint16_t *src_port, uint32_t timeout_ms) {
    (void)sock;
    (void)buf;
    (void)len;
    (void)read_len;
    (void)src_addr;
    (void)src_port;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_net_is_connected(hal_net_socket_t *sock, bool *connected) {
    (void)sock;
    (void)connected;
    return HAL_ERR_NOT_SUPPORTED;
}

#endif // HAL_HAS_NET_SOCKETS

#endif // HAL_ENABLE_NET
