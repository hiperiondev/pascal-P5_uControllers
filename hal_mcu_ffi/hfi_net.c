// hfi_net.c
// Pascal module `hal_net`: the sockets of the HAL. A socket is a handle; an IPv4 address is one integer.
#include "hfi.h"

#if HFI_WITH_NET

#define SOCK_MAX 8

static bool g_used[SOCK_MAX];
static hal_net_socket_t g_sock[SOCK_MAX];

static hal_net_socket_t *sock_of(int32_t handle) {
    int i = hfi_slot_find(g_used, SOCK_MAX, handle);
    return i < 0 ? NULL : &g_sock[i];
}

// function hal_net_resolve(var host: char; n: integer; var addr: integer; timeout_ms: uint32): integer
HFI_FN(hal_net_resolve) {
    HFI_U(timeout);
    HFI_I(addr_a);
    HFI_I(n);
    HFI_I(host_a);
    char host[HFI_STR_MAX];
    HFI_TRY(hfi_get_string(host_a, n, host, sizeof host));
    hal_ipv4_t ip = {0, 0, 0, 0};
    hal_status_t st = hal_net_resolve(host, &ip, timeout);
    pas_ext_put_int(addr_a, hfi_ip_pack(ip));
    hfi_ret(thread, st);
}

// function hal_net_socket_open(proto: integer; var handle: integer): integer
HFI_FN(hal_net_socket_open) {
    HFI_I(handle_a);
    HFI_I(proto);
    pas_ext_put_int(handle_a, 0);
    int i = hfi_slot_alloc(g_used, SOCK_MAX);
    if (i < 0) {
        hfi_ret(thread, HAL_ERR_NO_MEM);
        return;
    }
    memset(&g_sock[i], 0, sizeof g_sock[i]);
    hal_status_t st = hal_net_socket_open((hal_net_proto_t)proto, &g_sock[i]);
    if (st == HAL_OK) {
        pas_ext_put_int(handle_a, i + 1);
    } else {
        g_used[i] = false;
    }
    hfi_ret(thread, st);
}

// function hal_net_socket_close(handle: integer): integer
HFI_FN(hal_net_socket_close) {
    HFI_I(handle);
    hal_net_socket_t *s = sock_of(handle);
    if (s == NULL) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_status_t st = hal_net_socket_close(s);
    g_used[handle - 1] = false;
    hfi_ret(thread, st);
}

// function hal_net_connect(handle, addr, port: integer; timeout_ms: uint32): integer
HFI_FN(hal_net_connect) {
    HFI_U(timeout);
    HFI_I(port);
    HFI_I(addr);
    HFI_I(handle);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT16_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_net_socket_t *s = sock_of(handle);
    hfi_ret(thread, s == NULL ? HAL_ERR_INVALID_ARG : hal_net_connect(s, hfi_ip_unpack(addr), (uint16_t)port, timeout));
}

// function hal_net_bind(handle, port: integer): integer
HFI_FN(hal_net_bind) {
    HFI_I(port);
    HFI_I(handle);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT16_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_net_socket_t *s = sock_of(handle);
    hfi_ret(thread, s == NULL ? HAL_ERR_INVALID_ARG : hal_net_bind(s, (uint16_t)port));
}

// function hal_net_listen(handle, backlog: integer): integer
HFI_FN(hal_net_listen) {
    HFI_I(backlog);
    HFI_I(handle);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (backlog < 0 || backlog > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_net_socket_t *s = sock_of(handle);
    hfi_ret(thread, s == NULL ? HAL_ERR_INVALID_ARG : hal_net_listen(s, (uint8_t)backlog));
}

// function hal_net_accept(listen_handle: integer; var client_handle, client_addr: integer; timeout_ms: uint32): integer
HFI_FN(hal_net_accept) {
    HFI_U(timeout);
    HFI_I(addr_a);
    HFI_I(client_a);
    HFI_I(handle);
    pas_ext_put_int(client_a, 0);
    pas_ext_put_int(addr_a, 0);
    hal_net_socket_t *l = sock_of(handle);
    if (l == NULL) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    int i = hfi_slot_alloc(g_used, SOCK_MAX);
    if (i < 0) {
        hfi_ret(thread, HAL_ERR_NO_MEM);
        return;
    }
    memset(&g_sock[i], 0, sizeof g_sock[i]);
    hal_ipv4_t ip = {0, 0, 0, 0};
    hal_status_t st = hal_net_accept(l, &g_sock[i], &ip, timeout);
    if (st == HAL_OK) {
        pas_ext_put_int(client_a, i + 1);
        pas_ext_put_int(addr_a, hfi_ip_pack(ip));
    } else {
        g_used[i] = false;
    }
    hfi_ret(thread, st);
}

// function hal_net_send(handle: integer; var data: char; n: integer; var sent: integer; timeout_ms: uint32): integer
HFI_FN(hal_net_send) {
    HFI_U(timeout);
    HFI_I(sent_a);
    HFI_I(n);
    HFI_I(data);
    HFI_I(handle);
    hal_net_socket_t *s = sock_of(handle);
    uint8_t buf[HFI_BUF_MAX];
    HFI_TRY(hfi_get_bytes(data, n, buf));
    size_t sent = 0;
    hal_status_t st = s == NULL ? HAL_ERR_INVALID_ARG : hal_net_send(s, buf, (size_t)n, &sent, timeout);
    hfi_put_u32(sent_a, (uint32_t)sent);
    hfi_ret(thread, st);
}

// function hal_net_sendto(handle: integer; var data: char; n, addr, port: integer; var sent: integer): integer
HFI_FN(hal_net_sendto) {
    HFI_I(sent_a);
    HFI_I(port);
    HFI_I(addr);
    HFI_I(n);
    HFI_I(data);
    HFI_I(handle);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (port < 0 || port > UINT16_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hal_net_socket_t *s = sock_of(handle);
    uint8_t buf[HFI_BUF_MAX];
    HFI_TRY(hfi_get_bytes(data, n, buf));
    size_t sent = 0;
    hal_status_t st =
        s == NULL ? HAL_ERR_INVALID_ARG : hal_net_sendto(s, buf, (size_t)n, hfi_ip_unpack(addr), (uint16_t)port, &sent);
    hfi_put_u32(sent_a, (uint32_t)sent);
    hfi_ret(thread, st);
}

// function hal_net_recv(handle: integer; var buf: char; n: integer; var got: integer; timeout_ms: uint32): integer
HFI_FN(hal_net_recv) {
    HFI_U(timeout);
    HFI_I(got_a);
    HFI_I(n);
    HFI_I(data);
    HFI_I(handle);
    if (n < 0 || n > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    hal_net_socket_t *s = sock_of(handle);
    uint8_t buf[HFI_BUF_MAX];
    size_t got = 0;
    hal_status_t st = s == NULL ? HAL_ERR_INVALID_ARG : hal_net_recv(s, buf, (size_t)n, &got, timeout);
    HFI_TRY(hfi_put_bytes(data, (int32_t)got, buf));
    hfi_put_u32(got_a, (uint32_t)got);
    hfi_ret(thread, st);
}

// function hal_net_recvfrom(handle: integer; var buf: char; n: integer; var got, src_addr, src_port: integer;
//                           timeout_ms: uint32): integer
HFI_FN(hal_net_recvfrom) {
    HFI_U(timeout);
    HFI_I(port_a);
    HFI_I(src_a);
    HFI_I(got_a);
    HFI_I(n);
    HFI_I(data);
    HFI_I(handle);
    if (n < 0 || n > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    hal_net_socket_t *s = sock_of(handle);
    uint8_t buf[HFI_BUF_MAX];
    size_t got = 0;
    hal_ipv4_t ip = {0, 0, 0, 0};
    uint16_t port = 0;
    hal_status_t st = s == NULL ? HAL_ERR_INVALID_ARG : hal_net_recvfrom(s, buf, (size_t)n, &got, &ip, &port, timeout);
    HFI_TRY(hfi_put_bytes(data, (int32_t)got, buf));
    hfi_put_u32(got_a, (uint32_t)got);
    pas_ext_put_int(src_a, hfi_ip_pack(ip));
    pas_ext_put_int(port_a, port);
    hfi_ret(thread, st);
}

// function hal_net_is_connected(handle: integer; var connected: boolean): integer
HFI_FN(hal_net_is_connected) {
    HFI_I(addr);
    HFI_I(handle);
    hal_net_socket_t *s = sock_of(handle);
    bool connected = false;
    hal_status_t st = s == NULL ? HAL_ERR_INVALID_ARG : hal_net_is_connected(s, &connected);
    hfi_put_bool(addr, connected);
    hfi_ret(thread, st);
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_net", hal_net_resolve,
          "function hal_net_resolve(var host: char; n: integer; var addr: integer; timeout_ms: uint32): integer"),
    HFI_E("hal_net", hal_net_socket_open, "function hal_net_socket_open(proto: integer; var handle: integer): integer"),
    HFI_E("hal_net", hal_net_socket_close, "function hal_net_socket_close(handle: integer): integer"),
    HFI_E("hal_net", hal_net_connect,
          "function hal_net_connect(handle, addr, port: integer; timeout_ms: uint32): integer"),
    HFI_E("hal_net", hal_net_bind, "function hal_net_bind(handle, port: integer): integer"),
    HFI_E("hal_net", hal_net_listen, "function hal_net_listen(handle, backlog: integer): integer"),
    HFI_E("hal_net", hal_net_accept,
          "function hal_net_accept(listen_handle: integer; var client_handle, client_addr: integer; timeout_ms: "
          "uint32): integer"),
    HFI_E("hal_net", hal_net_send,
          "function hal_net_send(handle: integer; var data: char; n: integer; var sent: integer; timeout_ms: uint32): "
          "integer"),
    HFI_E("hal_net", hal_net_sendto,
          "function hal_net_sendto(handle: integer; var data: char; n, addr, port: integer; var sent: integer): "
          "integer"),
    HFI_E("hal_net", hal_net_recv,
          "function hal_net_recv(handle: integer; var buf: char; n: integer; var got: integer; timeout_ms: uint32): "
          "integer"),
    HFI_E("hal_net", hal_net_recvfrom,
          "function hal_net_recvfrom(handle: integer; var buf: char; n: integer; var got, src_addr, src_port: integer; "
          "timeout_ms: uint32): integer"),
    HFI_E("hal_net", hal_net_is_connected,
          "function hal_net_is_connected(handle: integer; var connected: boolean): integer"),
};

void hfi_register_net(void) {
    HFI_REGISTER(k_entries);
}

#endif
