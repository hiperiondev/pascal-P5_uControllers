// hfi_irq.c
// Pascal module `hal_irq`: the interrupt controller of the HAL. A vector that the program attaches counts its
// interrupts, and the program reads the count with hal_irq_count.
#include "hfi.h"

#if HFI_WITH_IRQ

#define IRQ_MAX 32

typedef struct {
    bool used;
    hal_irq_num_t irq;
    hfi_counter_t events;
} irq_slot_t;

static irq_slot_t g_irq[IRQ_MAX];

static irq_slot_t *irq_find(hal_irq_num_t irq) {
    for (int i = 0; i < IRQ_MAX; i++) {
        if (g_irq[i].used && g_irq[i].irq == irq) {
            return &g_irq[i];
        }
    }
    return NULL;
}

static void irq_handler(void *arg) {
    hfi_counter_add(&((irq_slot_t *)arg)->events);
}

// function hal_irq_save: uint32
HFI_FN(hal_irq_save) {
    pas_push_int(thread, (int32_t)hal_irq_save());
}

// procedure hal_irq_restore(state: uint32)
HFI_FN(hal_irq_restore) {
    HFI_U(state);
    hal_irq_restore(state);
}

// function hal_in_isr: boolean
HFI_FN(hal_in_isr) {
    pas_push_bool(thread, hal_in_isr());
}

// function hal_irq_enable(irq: uint32): integer
HFI_FN(hal_irq_enable) {
    HFI_U(irq);
    hfi_ret(thread, hal_irq_enable(irq));
}

// function hal_irq_disable(irq: uint32): integer
HFI_FN(hal_irq_disable) {
    HFI_U(irq);
    hfi_ret(thread, hal_irq_disable(irq));
}

// function hal_irq_attach(irq: uint32): integer
HFI_FN(hal_irq_attach) {
    HFI_U(irq);
    irq_slot_t *e = irq_find(irq);
    for (int i = 0; i < IRQ_MAX && e == NULL; i++) {
        if (!g_irq[i].used) {
            e = &g_irq[i];
        }
    }
    if (e == NULL) {
        hfi_ret(thread, HAL_ERR_NO_MEM);
        return;
    }
    e->irq = irq;
    hfi_counter_take(&e->events);
    hal_status_t st = hal_irq_attach(irq, irq_handler, e);
    if (st == HAL_OK) {
        e->used = true;
    }
    hfi_ret(thread, st);
}

// function hal_irq_detach(irq: uint32): integer
HFI_FN(hal_irq_detach) {
    HFI_U(irq);
    irq_slot_t *e = irq_find(irq);
    hal_status_t st = hal_irq_attach(irq, NULL, NULL);
    if (e != NULL && st == HAL_OK) {
        e->used = false;
    }
    hfi_ret(thread, st);
}

// function hal_irq_count(irq: uint32): uint32
HFI_FN(hal_irq_count) {
    HFI_U(irq);
    irq_slot_t *e = irq_find(irq);
    pas_push_int(thread, e != NULL ? (int32_t)hfi_counter_take(&e->events) : 0);
}

// function hal_irq_clear_pending(irq: uint32): integer
HFI_FN(hal_irq_clear_pending) {
    HFI_U(irq);
    hfi_ret(thread, hal_irq_clear_pending(irq));
}

// function hal_irq_set_priority(irq: uint32; priority: integer): integer
HFI_FN(hal_irq_set_priority) {
    HFI_I(priority);
    HFI_U(irq);
    // an argument that does not fit the type of the HAL parameter is an error, not a wrapped value
    if (priority < 0 || priority > UINT8_MAX) {
        hfi_ret(thread, HAL_ERR_INVALID_ARG);
        return;
    }
    hfi_ret(thread, hal_irq_set_priority(irq, (uint8_t)priority));
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_irq", hal_irq_save, "function hal_irq_save: uint32"),
    HFI_E("hal_irq", hal_irq_restore, "procedure hal_irq_restore(state: uint32)"),
    HFI_E("hal_irq", hal_in_isr, "function hal_in_isr: boolean"),
    HFI_E("hal_irq", hal_irq_enable, "function hal_irq_enable(irq: uint32): integer"),
    HFI_E("hal_irq", hal_irq_disable, "function hal_irq_disable(irq: uint32): integer"),
    HFI_E("hal_irq", hal_irq_attach, "function hal_irq_attach(irq: uint32): integer"),
    HFI_E("hal_irq", hal_irq_detach, "function hal_irq_detach(irq: uint32): integer"),
    HFI_E("hal_irq", hal_irq_count, "function hal_irq_count(irq: uint32): uint32"),
    HFI_E("hal_irq", hal_irq_clear_pending, "function hal_irq_clear_pending(irq: uint32): integer"),
    HFI_E("hal_irq", hal_irq_set_priority, "function hal_irq_set_priority(irq: uint32; priority: integer): integer"),
};

void hfi_register_irq(void) {
    HFI_REGISTER(k_entries);
}

#endif
