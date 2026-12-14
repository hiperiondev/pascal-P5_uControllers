// hfi.c
// Support layer of hal_mcu_ffi: access to the Pascal memory, handle tables, event counters and queues.
#include "hfi.h"

hal_status_t hfi_get_bytes(int32_t addr, int32_t n, uint8_t *buf) {
    if (n < 0 || n > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return HAL_ERR_INVALID_ARG;
    }
    if (n == 0) {
        return HAL_OK;
    }
    return pas_ext_get_chars(addr, (uint32_t)n, (char *)buf) == 0 ? HAL_OK : HAL_ERR_INVALID_ARG;
}

hal_status_t hfi_put_bytes(int32_t addr, int32_t n, const uint8_t *buf) {
    if (n < 0 || n > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return HAL_ERR_INVALID_ARG;
    }
    if (n == 0) {
        return HAL_OK;
    }
    return pas_ext_put_chars(addr, (uint32_t)n, (const char *)buf) == 0 ? HAL_OK : HAL_ERR_INVALID_ARG;
}

hal_status_t hfi_get_string(int32_t addr, int32_t n, char *out, size_t cap) {
    if (n < 0 || (size_t)n >= cap) {
        pas_trap(TRAP_RANGE);
        return HAL_ERR_INVALID_ARG;
    }
    if (n == 0) {
        out[0] = '\0';
        return HAL_OK;
    }
    if (pas_ext_get_chars(addr, (uint32_t)n, out) != 0) {
        return HAL_ERR_INVALID_ARG;
    }
    out[n] = '\0';
    return HAL_OK;
}

hal_status_t hfi_get_ints(int32_t addr, int32_t count, int32_t *out) {
    if (count < 0 || count > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return HAL_ERR_INVALID_ARG;
    }
    // the first and the last cell are checked before any cell is read, so a bad address stops the call at once
    if (count > 0 && (!pas_valid(addr) || !pas_valid(addr + count - 1)))
        return HAL_ERR_INVALID_ARG;
    for (int32_t i = 0; i < count; i++) {
        out[i] = pas_ext_get_int(addr + i);
    }
    return HAL_OK;
}

hal_status_t hfi_put_ints(int32_t addr, int32_t count, const int32_t *values) {
    if (count < 0 || count > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return HAL_ERR_INVALID_ARG;
    }
    if (count > 0 && (!pas_valid(addr) || !pas_valid(addr + count - 1)))
        return HAL_ERR_INVALID_ARG;
    for (int32_t i = 0; i < count; i++) {
        pas_ext_put_int(addr + i, values[i]);
    }
    return HAL_OK;
}

int hfi_slot_alloc(bool *used, int n) {
    for (int i = 0; i < n; i++) {
        if (!used[i]) {
            used[i] = true;
            return i;
        }
    }
    return -1;
}

int hfi_slot_find(const bool *used, int n, int32_t handle) {
    int i = (int)handle - 1;
    return (handle >= 1 && i < n && used[i]) ? i : -1;
}

void hfi_counter_add(hfi_counter_t *c) {
    HFI_CRIT_ENTER();
    c->count++;
    HFI_CRIT_EXIT();
}

uint32_t hfi_counter_take(hfi_counter_t *c) {
    HFI_CRIT_ENTER();
    uint32_t n = c->count;
    c->count = 0;
    HFI_CRIT_EXIT();
    return n;
}

void hfi_queue_push(hfi_queue_t *q, const void *entry) {
    HFI_CRIT_ENTER();
    uint16_t next = (uint16_t)((q->head + 1u) % q->capacity);
    if (next == q->tail) {
        q->lost++;
    } else {
        memcpy(q->slots + (size_t)q->head * q->entry_size, entry, q->entry_size);
        q->head = next;
    }
    HFI_CRIT_EXIT();
}

bool hfi_queue_pop(hfi_queue_t *q, void *entry) {
    bool got = false;
    HFI_CRIT_ENTER();
    if (q->tail != q->head) {
        memcpy(entry, q->slots + (size_t)q->tail * q->entry_size, q->entry_size);
        q->tail = (uint16_t)((q->tail + 1u) % q->capacity);
        got = true;
    }
    HFI_CRIT_EXIT();
    return got;
}

void hfi_queue_clear(hfi_queue_t *q) {
    HFI_CRIT_ENTER();
    q->head = 0;
    q->tail = 0;
    HFI_CRIT_EXIT();
}

void hfi_ring_put(hfi_ring_t *r, const uint8_t *data, size_t n) {
    HFI_CRIT_ENTER();
    for (size_t i = 0; i < n; i++) {
        uint16_t next = (uint16_t)((r->head + 1u) % r->size);
        if (next == r->tail) {
            r->lost += (uint32_t)(n - i);
            break;
        }
        r->buf[r->head] = data[i];
        r->head = next;
    }
    HFI_CRIT_EXIT();
}

size_t hfi_ring_get(hfi_ring_t *r, uint8_t *out, size_t max) {
    size_t n = 0;
    HFI_CRIT_ENTER();
    while (n < max && r->tail != r->head) {
        out[n++] = r->buf[r->tail];
        r->tail = (uint16_t)((r->tail + 1u) % r->size);
    }
    HFI_CRIT_EXIT();
    return n;
}

size_t hfi_ring_count(hfi_ring_t *r) {
    HFI_CRIT_ENTER();
    size_t n = (size_t)((r->head + r->size - r->tail) % r->size);
    HFI_CRIT_EXIT();
    return n;
}
