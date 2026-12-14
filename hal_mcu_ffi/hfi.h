/**
 * @file hfi.h
 * @brief Support layer shared by the modules of hal_mcu_ffi: argument access, handles, events.
 *
 * hal_mcu_ffi lets a Pascal program call the functions of `hal_mcu.h` as `external` routines (see
 * `docs/external.md`). Each hardware group of the HAL is one host module, `hal_<group>`, implemented in
 * `hfi_<group>.c`. A module calls only functions declared in `hal_mcu.h`, so it works with every port of the HAL:
 * the port is chosen when the runner is linked.
 *
 * Conventions that every module follows (the Pascal side is described in `docs/hal_ffi.md`):
 * - A function returns the `hal_status_t` as an integer (0 is success, a negative value is an error). Values that the
 *   C function returns through a pointer arrive in `var` parameters of the Pascal routine.
 * - `bool` is a Pascal boolean, a `uint32_t` is a Pascal `uint32` (the value is the bit pattern of the 32-bit cell read
 *   as unsigned), every other integer is a Pascal `integer`. A 64-bit value travels as two `uint32` words, the high
 *   word first.
 * - A string and a block of bytes are an unpacked `array of char` passed with `var first: char` and a length, as in the
 *   module `strs`. A byte is the code of a character, 0 to 255. At most HFI_BUF_MAX bytes travel in one call.
 * - An object that the HAL keeps in a structure (an SPI device, a timer, a socket, ...) is a handle: a positive
 *   integer that the adapter maps to a slot of a static table. 0 is never a valid handle.
 * - A callback cannot call Pascal. Where the HAL notifies through a callback, the adapter registers its own callback
 *   and the program polls: a counter that is read and cleared (`hal_gpio_irq_count`) or a queue that is read one entry
 *   at a time (`hal_wifi_event_next`).
 *
 * @author Emiliano Gonzalez - LU3VEA
 */
#ifndef HFI_H
#define HFI_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "hal_mcu.h"
#include "pas_ext.h"
#include "pas_rt.h"

/**
 * @brief Largest block of bytes that one call moves between the Pascal memory and the HAL.
 *
 * Every adapter that moves a block keeps buffers of this size on the C stack, so a small target defines a smaller
 * value (`-DHFI_BUF_MAX=<bytes>`).
 */
#ifndef HFI_BUF_MAX
#define HFI_BUF_MAX 1024
#endif
_Static_assert(HFI_BUF_MAX >= 1, "HFI_BUF_MAX is at least one byte");

/**
 * @brief Longest string argument (names, namespaces, keys, host names, passwords), terminator not counted.
 *
 * A small target defines a smaller value (`-DHFI_STR_MAX=<characters>`).
 */
#ifndef HFI_STR_MAX
#define HFI_STR_MAX 96
#endif
_Static_assert(HFI_STR_MAX >= 1, "HFI_STR_MAX is at least one character");

/**
 * @name Critical sections
 *
 * Callbacks of the HAL run in interrupt context (or in a thread that stands for it) while the Pascal program runs in
 * the main loop, so the data that both sides use is changed with the interrupts masked. A build without the interrupt
 * group has no interrupts to mask.
 * @{
 */
#if HAL_ENABLE_IRQ
#define HFI_CRIT_ENTER() hal_irq_state_t hfi_crit_state_ = hal_irq_save()
#define HFI_CRIT_EXIT()  hal_irq_restore(hfi_crit_state_)
#else
#define HFI_CRIT_ENTER() ((void)0)
#define HFI_CRIT_EXIT()  ((void)0)
#endif
/** @} */

/**
 * @name Selection of the groups
 *
 * `HFI_WITH_<GROUP>` is 1 when the module of the group is built. It defaults to the `HAL_ENABLE_<GROUP>` macro of the
 * port, and the Makefile sets it from the variable `HFI_GROUPS`.
 * @{
 */
#ifndef HFI_WITH_GPIO
#define HFI_WITH_GPIO HAL_ENABLE_GPIO
#endif
#ifndef HFI_WITH_UART
#define HFI_WITH_UART HAL_ENABLE_UART
#endif
#ifndef HFI_WITH_SPI
#define HFI_WITH_SPI HAL_ENABLE_SPI
#endif
#ifndef HFI_WITH_I2C
#define HFI_WITH_I2C HAL_ENABLE_I2C
#endif
#ifndef HFI_WITH_ADC
#define HFI_WITH_ADC HAL_ENABLE_ADC
#endif
#ifndef HFI_WITH_DAC
#define HFI_WITH_DAC HAL_ENABLE_DAC
#endif
#ifndef HFI_WITH_PWM
#define HFI_WITH_PWM HAL_ENABLE_PWM
#endif
#ifndef HFI_WITH_TIMER
#define HFI_WITH_TIMER HAL_ENABLE_TIMER
#endif
#ifndef HFI_WITH_COUNTER
#define HFI_WITH_COUNTER HAL_ENABLE_COUNTER
#endif
#ifndef HFI_WITH_IRQ
#define HFI_WITH_IRQ HAL_ENABLE_IRQ
#endif
#ifndef HFI_WITH_WDT
#define HFI_WITH_WDT HAL_ENABLE_WDT
#endif
#ifndef HFI_WITH_NVM
#define HFI_WITH_NVM HAL_ENABLE_NVM
#endif
#ifndef HFI_WITH_FLASH
#define HFI_WITH_FLASH HAL_ENABLE_FLASH
#endif
#ifndef HFI_WITH_RTC
#define HFI_WITH_RTC HAL_ENABLE_RTC
#endif
#ifndef HFI_WITH_CAN
#define HFI_WITH_CAN HAL_ENABLE_CAN
#endif
#ifndef HFI_WITH_RNG
#define HFI_WITH_RNG HAL_ENABLE_RNG
#endif
#ifndef HFI_WITH_I2S
#define HFI_WITH_I2S HAL_ENABLE_I2S
#endif
#ifndef HFI_WITH_USB_CDC
#define HFI_WITH_USB_CDC HAL_ENABLE_USB_CDC
#endif
#ifndef HFI_WITH_DMA
#define HFI_WITH_DMA HAL_ENABLE_DMA
#endif
#ifndef HFI_WITH_ONEWIRE
#define HFI_WITH_ONEWIRE HAL_ENABLE_ONEWIRE
#endif
#ifndef HFI_WITH_WIFI
#define HFI_WITH_WIFI HAL_ENABLE_WIFI
#endif
#ifndef HFI_WITH_NET
#define HFI_WITH_NET HAL_ENABLE_NET
#endif
#ifndef HFI_WITH_BLE
#define HFI_WITH_BLE HAL_ENABLE_BLE
#endif
#ifndef HFI_WITH_BT_CLASSIC
#define HFI_WITH_BT_CLASSIC HAL_ENABLE_BT_CLASSIC
#endif
#ifndef HFI_WITH_SYS
#define HFI_WITH_SYS HAL_ENABLE_SYS
#endif
/** @} */

/**
 * @name Writing a native routine
 *
 * `HFI_FN(hal_x_y)` opens the native function `h_hal_x_y`, the adapter of the HAL function `hal_x_y`. `HFI_I`,
 * `HFI_U` and `HFI_B` pop one argument, so the arguments are popped from the last to the first. `HFI_TRY` leaves the
 * function when a memory access raised a Pascal run-time error. `HFI_E` is the registry entry of a function.
 * @{
 */
#define HFI_FN(sym) static void h_##sym(vm_thread_t **thread, uint32_t arg __attribute__((unused)))
#define HFI_I(v)    int32_t v = pas_pop_int(thread)
#define HFI_U(v)    uint32_t v = (uint32_t)pas_pop_int(thread)
#define HFI_B(v)    bool v = pas_pop_int(thread) != 0
#define HFI_TRY(expr)                                                                                                  \
    do {                                                                                                               \
        if ((expr) != HAL_OK)                                                                                          \
            return;                                                                                                    \
    } while (0)
#define HFI_E(module, sym, heading) PAS_EXT_DECL(module, #sym, h_##sym, heading)
/** @} */

/** @brief Pops an argument that the HAL takes as `uint32_t`. */
static inline uint32_t hfi_pop_u32(vm_thread_t **thread) {
    return (uint32_t)pas_pop_int(thread);
}

/** @brief Pops a Pascal boolean. */
static inline bool hfi_pop_bool(vm_thread_t **thread) {
    return pas_pop_int(thread) != 0;
}

/** @brief Pushes the status that a Pascal function returns. */
static inline void hfi_ret(vm_thread_t **thread, hal_status_t status) {
    pas_push_int(thread, (int32_t)status);
}

/**
 * @brief Copies @p n characters of a Pascal array into a C buffer.
 * @param addr First cell, as received for a `var` parameter.
 * @param n    Number of bytes, 0 to HFI_BUF_MAX. With 0 nothing is read and @p addr is not checked.
 * @param buf  Destination of at least @p n bytes.
 * @return HAL_OK, or HAL_ERR_INVALID_ARG after a Pascal run-time error was raised (the count is out of range or the
 *         address is invalid). The caller returns without pushing a result.
 */
hal_status_t hfi_get_bytes(int32_t addr, int32_t n, uint8_t *buf);

/**
 * @brief Copies bytes of a C buffer into a Pascal array of characters.
 * @return HAL_OK, or HAL_ERR_INVALID_ARG after a Pascal run-time error was raised.
 */
hal_status_t hfi_put_bytes(int32_t addr, int32_t n, const uint8_t *buf);

/**
 * @brief Reads a string argument (`var first: char; n: integer`) into a NUL-terminated C string.
 * @param addr First cell of the characters.
 * @param n    Length. With 0 the string is absent and @p out stays unused.
 * @param out  Buffer of @p cap bytes.
 * @param cap  Size of @p out; a string that does not fit (n >= cap) raises a Pascal run-time error.
 * @return HAL_OK, or HAL_ERR_INVALID_ARG after a Pascal run-time error was raised.
 */
hal_status_t hfi_get_string(int32_t addr, int32_t n, char *out, size_t cap);

/**
 * @brief Reads @p count integers from consecutive cells of a Pascal array.
 * @return HAL_OK, or HAL_ERR_INVALID_ARG after a Pascal run-time error was raised.
 */
hal_status_t hfi_get_ints(int32_t addr, int32_t count, int32_t *out);

/**
 * @brief Writes @p count integers into consecutive cells of a Pascal array.
 * @return HAL_OK, or HAL_ERR_INVALID_ARG after a Pascal run-time error was raised.
 */
hal_status_t hfi_put_ints(int32_t addr, int32_t count, const int32_t *values);

/**
 * @brief Tells whether an integer argument is a valid value of an enumeration of the HAL.
 *
 * The enumerations of the HAL start at zero and have no gaps, so a value is valid when it lies between zero and the
 * last enumerator. An adapter rejects any other value with ::HAL_ERR_INVALID_ARG instead of passing it to the port.
 *
 * @param v    The value that the Pascal program passed.
 * @param last The last enumerator of the type.
 * @return true when `v` is an enumerator of the type.
 */
static inline bool hfi_enum_fits(int32_t v, int32_t last) {
    return v >= 0 && v <= last;
}

/** @brief Stores a boolean into a `var` parameter. */
static inline void hfi_put_bool(int32_t addr, bool v) {
    pas_ext_put_int(addr, v ? 1 : 0);
}

/** @brief Stores an unsigned value into a `var` parameter of type `uint32` (or `integer`). */
static inline void hfi_put_u32(int32_t addr, uint32_t v) {
    pas_ext_put_int(addr, (int32_t)v);
}

/**
 * @brief Splits a 64-bit value into the two `uint32` words that Pascal receives.
 * @param addr_hi Address of the `uint32` that receives bits 63 to 32.
 * @param addr_lo Address of the `uint32` that receives bits 31 to 0.
 */
static inline void hfi_put_u64(int32_t addr_hi, int32_t addr_lo, uint64_t v) {
    pas_ext_put_int(addr_hi, (int32_t)(uint32_t)(v >> 32));
    pas_ext_put_int(addr_lo, (int32_t)(uint32_t)v);
}

/** @brief Joins the two integers of a 64-bit argument. */
static inline uint64_t hfi_join_u64(int32_t hi, int32_t lo) {
    return ((uint64_t)(uint32_t)hi << 32) | (uint32_t)lo;
}

#if HAL_ENABLE_WIFI || HAL_ENABLE_NET
/** @brief Packs an address into the integer of Pascal: `a * 2^24 + b * 2^16 + c * 2^8 + d`. */
static inline int32_t hfi_ip_pack(hal_ipv4_t ip) {
    return (int32_t)(((uint32_t)ip.a << 24) | ((uint32_t)ip.b << 16) | ((uint32_t)ip.c << 8) | ip.d);
}

/** @brief Unpacks the integer of Pascal into an address. */
static inline hal_ipv4_t hfi_ip_unpack(int32_t v) {
    hal_ipv4_t ip;
    ip.a = (uint8_t)((uint32_t)v >> 24);
    ip.b = (uint8_t)((uint32_t)v >> 16);
    ip.c = (uint8_t)((uint32_t)v >> 8);
    ip.d = (uint8_t)v;
    return ip;
}
#endif

/**
 * @brief Takes a free slot of a table.
 * @param used Flags of the slots.
 * @param n    Number of slots.
 * @return Index of the slot (now marked as used), or -1 when the table is full.
 */
int hfi_slot_alloc(bool *used, int n);

/**
 * @brief Index of the slot of a handle.
 * @return The index, or -1 when the handle is not a used slot.
 */
int hfi_slot_find(const bool *used, int n, int32_t handle);

/** @brief A count of events that a callback raises and the program reads. */
typedef struct {
    volatile uint32_t count; /**< Events since the last read. */
} hfi_counter_t;

/** @brief Adds one event. Called from the callback. */
void hfi_counter_add(hfi_counter_t *c);

/** @brief Returns the count and clears it. */
uint32_t hfi_counter_take(hfi_counter_t *c);

/** @brief A queue of fixed-size entries that a callback fills and the program empties. */
typedef struct {
    uint8_t *slots;         /**< Storage of `capacity` entries. */
    uint16_t entry_size;    /**< Size of one entry in bytes. */
    uint16_t capacity;      /**< Number of entries. */
    volatile uint16_t head; /**< Next entry to write. */
    volatile uint16_t tail; /**< Next entry to read. */
    volatile uint32_t lost; /**< Entries dropped because the queue was full. */
} hfi_queue_t;

/**
 * @brief Defines the storage and the queue structure of a static queue.
 *
 * One slot always stays empty to tell a full queue from an empty one, so a queue of `n` slots holds `n - 1` entries and
 * `n` is at least 2.
 */
#define HFI_QUEUE(name, type, n)                                                                                       \
    _Static_assert((n) >= 2, "a queue has at least two slots: it holds one entry less than it has slots");             \
    static type name##_slots[n];                                                                                       \
    static hfi_queue_t name = {(uint8_t *)name##_slots, sizeof(type), (n), 0, 0, 0}

/** @brief Appends an entry; when the queue is full the entry is dropped and counted in `lost`. */
void hfi_queue_push(hfi_queue_t *q, const void *entry);

/** @brief Removes the oldest entry. @return true if there was one. */
bool hfi_queue_pop(hfi_queue_t *q, void *entry);

/** @brief Empties the queue. */
void hfi_queue_clear(hfi_queue_t *q);

/** @brief A ring of bytes that a callback fills and the program empties. */
typedef struct {
    uint8_t *buf;           /**< Storage of `size` bytes. */
    uint16_t size;          /**< Capacity in bytes. */
    volatile uint16_t head; /**< Next byte to write. */
    volatile uint16_t tail; /**< Next byte to read. */
    volatile uint32_t lost; /**< Bytes dropped because the ring was full. */
} hfi_ring_t;

/** @brief Appends bytes; the ones that do not fit are dropped and counted in `lost`. */
void hfi_ring_put(hfi_ring_t *r, const uint8_t *data, size_t n);

/** @brief Removes up to @p max bytes. @return The number of bytes removed. */
size_t hfi_ring_get(hfi_ring_t *r, uint8_t *out, size_t max);

/** @brief Number of bytes waiting. */
size_t hfi_ring_count(hfi_ring_t *r);

/** @brief Registers the entries of a module (shortcut for pas_ext_register). */
#define HFI_REGISTER(entries) pas_ext_register((entries), sizeof(entries) / sizeof((entries)[0]))

#endif /* HFI_H */
