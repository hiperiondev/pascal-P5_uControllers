#include "example_common.h"

#if HAL_ENABLE_IRQ

// Interrupt services of the EX32. The interrupt controller has 32 lines with two bits of priority each
// (HAL_IRQ_PRIORITY_LEVELS is 4). Global masking uses the CPU mask register through ex_irq_save and
// ex_irq_restore, which nest because the previous state is returned to the caller.
//
// The lines that a HAL group uses for itself (GPIO, UART, timer, watchdog and the optional peripherals) are
// owned by that group: the application cannot attach a handler to them, because the group's own handler
// is already installed in the vector table. The remaining lines are free. Each free line has a vector
// that runs the handler registered with hal_irq_attach, so the application never edits the vector table.

typedef struct {
    hal_irq_handler_t handler;
    void *arg;
} irq_slot_t;

static irq_slot_t g_irq[EX_NVIC_LINES];

// Lines that belong to a HAL group. The SPI controller is polled, so its line is free.
static uint32_t owned_lines(void) {
    uint32_t m = (1u << EX_IRQ_GPIO0) | (1u << EX_IRQ_GPIO1) | (1u << EX_IRQ_UART0) | (1u << EX_IRQ_UART1) |
                 (1u << EX_IRQ_TIM) | (1u << EX_IRQ_WDT);
#if HAL_HAS_DMA
    m |= 1u << EX_IRQ_DMA;
#endif
#if HAL_HAS_CAN
    m |= 1u << EX_IRQ_CAN0;
#endif
#if HAL_HAS_RTC_ALARM
    m |= 1u << EX_IRQ_RTC;
#endif
#if HAL_HAS_USB_CDC
    m |= 1u << EX_IRQ_USB;
#endif
    return m;
}

hal_irq_state_t hal_irq_save(void) {
    return ex_irq_save();
}

void hal_irq_restore(hal_irq_state_t state) {
    ex_irq_restore(state);
}

bool hal_in_isr(void) {
    return ex_in_isr();
}

hal_status_t hal_irq_enable(hal_irq_num_t irq) {
    if (irq >= EX_NVIC_LINES) {
        return HAL_ERR_INVALID_ARG;
    }
    ex_nvic_enable(irq);
    return HAL_OK;
}

hal_status_t hal_irq_disable(hal_irq_num_t irq) {
    if (irq >= EX_NVIC_LINES) {
        return HAL_ERR_INVALID_ARG;
    }
    ex_nvic_disable(irq);
    return HAL_OK;
}

hal_status_t hal_irq_attach(hal_irq_num_t irq, hal_irq_handler_t handler, void *arg) {
    uint32_t state;
    if (irq >= EX_NVIC_LINES) {
        return HAL_ERR_INVALID_ARG;
    }
    if ((owned_lines() & (1u << irq)) != 0u) {
        return HAL_ERR_BUSY;
    }
    // The handler and its argument change together, so the line is disabled while they are written.
    state = ex_irq_save();
    ex_nvic_disable(irq);
    g_irq[irq].handler = handler;
    g_irq[irq].arg = arg;
    ex_irq_restore(state);
    return HAL_OK;
}

hal_status_t hal_irq_clear_pending(hal_irq_num_t irq) {
    if (irq >= EX_NVIC_LINES) {
        return HAL_ERR_INVALID_ARG;
    }
    EX_NVIC->PENDING_CLR = 1u << irq;
    return HAL_OK;
}

hal_status_t hal_irq_set_priority(hal_irq_num_t irq, uint8_t priority) {
    uint32_t reg;
    uint32_t shift;
    uint32_t state;
    if (irq >= EX_NVIC_LINES || priority >= HAL_IRQ_PRIORITY_LEVELS) {
        return HAL_ERR_INVALID_ARG;
    }
    reg = irq / 16u;
    shift = (irq % 16u) * 2u;
    state = ex_irq_save(); // Read-modify-write of a register shared by sixteen lines.
    EX_NVIC->PRIORITY[reg] = (EX_NVIC->PRIORITY[reg] & ~(3u << shift)) | ((uint32_t)priority << shift);
    ex_irq_restore(state);
    return HAL_OK;
}

// Runs the handler registered for a free line.
static void dispatch(uint32_t line) {
    irq_slot_t *s = &g_irq[line];
    if (s->handler != NULL) {
        s->handler(s->arg);
    } else {
        // Nobody is listening: mask the line so that a level-sensitive source cannot keep the CPU busy.
        ex_nvic_disable(line);
    }
}

// Vectors of the free lines. The names match the vector table of the EX32 start-up code.
void SPI0_IRQHandler(void) {
    dispatch(EX_IRQ_SPI0);
}

#define EX_FREE_VECTOR(name, line)                                                                                     \
    void name(void) {                                                                                                  \
        dispatch(line);                                                                                                \
    }

EX_FREE_VECTOR(EXT0_IRQHandler, 11u)
EX_FREE_VECTOR(EXT1_IRQHandler, 12u)
EX_FREE_VECTOR(EXT2_IRQHandler, 13u)
EX_FREE_VECTOR(EXT3_IRQHandler, 14u)

#endif // HAL_ENABLE_IRQ
