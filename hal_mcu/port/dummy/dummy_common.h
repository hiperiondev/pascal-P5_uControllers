/**
 * @file    dummy_common.h
 * @brief   Private support layer shared by the hardware groups of the dummy port.
 *
 * @details
 * The groups of the dummy port (GPIO, UART, SPI, ...) are independent of each other: no group
 * calls a function that belongs to another group. They share only this small support layer,
 * which offers:
 *  - a monotonic time base and condition variables that use it,
 *  - the emulation of the interrupt context (a global lock plus a per-thread flag),
 *  - the simulated system reset (the process re-executes itself) and the retained words,
 *  - the registry of wake-up sources used by the sleep emulation,
 *  - the data directory used by the file backed groups (NVM, flash),
 *  - the optional trace output (environment variable HAL_DUMMY_TRACE).
 *
 * This header must be the first include of every source file of the port, because it enables
 * the POSIX feature macros before any system header is read.
 */

#ifndef DUMMY_COMMON_H
#define DUMMY_COMMON_H

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <time.h>

#include "hal_mcu.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Wake-up source codes. They have the same values as hal_wake_source_t. */
#define DUMMY_WAKE_NONE  0
#define DUMMY_WAKE_PIN   1
#define DUMMY_WAKE_TIMER 2
#define DUMMY_WAKE_RTC   3
#define DUMMY_WAKE_OTHER 4

/** Wake-up edge codes. They have the same values as hal_wake_edge_t. */
#define DUMMY_EDGE_RISING  0
#define DUMMY_EDGE_FALLING 1
#define DUMMY_EDGE_HIGH    2
#define DUMMY_EDGE_LOW     3

/** Reset cause codes. They have the same values as hal_reset_cause_t. */
#define DUMMY_RESET_UNKNOWN  0
#define DUMMY_RESET_POWER_ON 1
#define DUMMY_RESET_EXTERNAL 2
#define DUMMY_RESET_SOFTWARE 3
#define DUMMY_RESET_WATCHDOG 4
#define DUMMY_RESET_BROWNOUT 5
#define DUMMY_RESET_WAKEUP   6

/** Maximum number of pins that can be armed as wake-up sources at the same time. */
#define DUMMY_WAKE_PINS_MAX 8

/** Capacity of the retained word array (never smaller than one so the array is valid C). */
#define DUMMY_RETAINED_MAX ((HAL_RETAINED_WORDS) > 0 ? (HAL_RETAINED_WORDS) : 1)

/* ---- Time ------------------------------------------------------------------ */

/**
 * @brief Raw monotonic clock in microseconds (CLOCK_MONOTONIC).
 * @return Microseconds since an unspecified point; use only for differences and deadlines.
 */
uint64_t dummy_mono_us(void);

/**
 * @brief Microseconds since the simulated boot (the first use of the support layer).
 * @return Monotonic time that starts near zero when the process (or its re-executed image) starts.
 */
uint64_t dummy_boot_us(void);

/**
 * @brief Absolute deadline on the raw monotonic clock.
 * @param[in] timeout_ms Time from now in milliseconds.
 * @return The value of dummy_mono_us() at which the timeout expires (saturated, never wraps).
 */
uint64_t dummy_deadline_ms(uint32_t timeout_ms);

/**
 * @brief Sleeps the calling thread.
 * @param[in] us Microseconds to sleep; interrupted sleeps are resumed until the time has elapsed.
 */
void dummy_sleep_us(uint64_t us);

/**
 * @brief Initializes a condition variable that measures time with the monotonic clock.
 * @param[out] cond Condition variable to initialize.
 */
void dummy_cond_init(pthread_cond_t *cond);

/**
 * @brief Waits on a condition variable until it is signalled or the deadline passes.
 * @param[in] cond        Condition variable (initialized with dummy_cond_init).
 * @param[in] mutex       Mutex held by the caller.
 * @param[in] abs_mono_us Deadline as a dummy_mono_us() value.
 * @return true if the deadline passed, false if the wait ended for another reason.
 */
bool dummy_cond_wait_until(pthread_cond_t *cond, pthread_mutex_t *mutex, uint64_t abs_mono_us);

/* ---- Interrupt context emulation -------------------------------------------- */

/**
 * @brief Enters the emulated interrupt context: takes the global interrupt lock and sets the
 *        per-thread "in ISR" flag. Calls nest.
 */
void dummy_isr_enter(void);

/** @brief Leaves the emulated interrupt context entered with dummy_isr_enter. */
void dummy_isr_exit(void);

/**
 * @brief Tells whether the calling thread runs inside the emulated interrupt context.
 * @return true inside a callback dispatched with dummy_isr_enter.
 */
bool dummy_in_isr(void);

/**
 * @brief Masks the emulated interrupts (takes the global interrupt lock).
 * @return Nesting depth of the calling thread before the call (0 when it was not masked).
 */
uint32_t dummy_crit_enter(void);

/**
 * @brief Unmasks the emulated interrupts (releases the global interrupt lock once).
 * @param[in] state Value returned by the matching dummy_crit_enter; unused for the unlock itself.
 */
void dummy_crit_exit(uint32_t state);

/** Signature of a callback that is dispatched in the emulated interrupt context. */
typedef void (*dummy_isr_fn_t)(void *arg);

/**
 * @brief Runs a callback inside the emulated interrupt context.
 * @param[in] fn  Callback; nothing happens when it is NULL.
 * @param[in] arg Argument passed to the callback.
 */
void dummy_isr_call(dummy_isr_fn_t fn, void *arg);

/* ---- Reset, retained words and boot information -------------------------------- */

/**
 * @brief Performs a simulated reset of the microcontroller. It never returns.
 * @param[in] cause    Reset cause (DUMMY_RESET_*) reported after the restart.
 * @param[in] wake_src Wake-up source (DUMMY_WAKE_*) reported after the restart.
 * @details With HAL_DUMMY_RESET=exit the process exits with status 0. In every other case the
 *          process executes its own image again with the same arguments; the retained words
 *          survive the restart and the wake-up source and the cause are reported through
 *          dummy_boot_reset_cause() and dummy_boot_wake_source().
 */
void dummy_reset(int cause, int wake_src) __attribute__((noreturn));

/** @brief Cause of the reset that started this image (DUMMY_RESET_POWER_ON on a cold start). */
int dummy_boot_reset_cause(void);

/** @brief Wake-up source reported by the reset that started this image (DUMMY_WAKE_NONE if none). */
int dummy_boot_wake_source(void);

/**
 * @brief Reads a retained word.
 * @param[in]  index Word index (0 .. DUMMY_RETAINED_MAX - 1).
 * @param[out] value Word value.
 * @return true on success, false if @p index is out of range or @p value is NULL.
 */
bool dummy_retained_get(uint32_t index, uint32_t *value);

/**
 * @brief Writes a retained word.
 * @param[in] index Word index (0 .. DUMMY_RETAINED_MAX - 1).
 * @param[in] value New value.
 * @return true on success, false if @p index is out of range.
 */
bool dummy_retained_set(uint32_t index, uint32_t value);

/* ---- Wake-up source registry (sleep emulation) -------------------------------- */

/** @brief Forgets every armed wake-up source and any pending wake-up signal. */
void dummy_wake_clear(void);

/**
 * @brief Arms a pin as a wake-up source.
 * @param[in] pin  Pin number.
 * @param[in] edge Edge or level (DUMMY_EDGE_*).
 * @return true if the pin was armed, false when the registry is full.
 */
bool dummy_wake_pin_arm(uint32_t pin, int edge);

/** @brief Number of armed wake-up pins. */
size_t dummy_wake_pin_count(void);

/**
 * @brief Reports a pin level change; wakes the sleeping thread if the pin is armed for that edge.
 * @param[in] pin       Pin that changed.
 * @param[in] old_level Level before the change.
 * @param[in] new_level Level after the change.
 */
void dummy_wake_pin_event(uint32_t pin, bool old_level, bool new_level);

/**
 * @brief Signals a wake-up event; the first signal after dummy_wake_clear wins.
 * @param[in] source Wake-up source (DUMMY_WAKE_*).
 */
void dummy_wake_signal(int source);

/**
 * @brief Blocks until a wake-up signal arrives or the deadline passes.
 * @param[in] abs_mono_us Deadline as a dummy_mono_us() value; 0 means "no deadline".
 * @return The source that woke the thread, or DUMMY_WAKE_NONE if the deadline passed first.
 */
int dummy_wake_wait(uint64_t abs_mono_us);

/* ---- Files ------------------------------------------------------------------------ */

/**
 * @brief Returns the data directory of the port.
 * @return HAL_DUMMY_DIR if set, else `$HOME/.hal_dummy`, else `/tmp/hal_dummy-<uid>`. The
 *         directory is created on first use. NULL if it cannot be created.
 */
const char *dummy_data_dir(void);

/**
 * @brief Creates a directory and all its missing parents.
 * @param[in] path Directory path.
 * @return 0 on success (or if it already exists), -1 on error with errno set.
 */
int dummy_mkdir_p(const char *path);

/* ---- Trace -------------------------------------------------------------------------- */

/**
 * @brief Tells whether trace output is enabled for a group.
 * @param[in] group Group name, e.g. "gpio".
 * @return true if HAL_DUMMY_TRACE is "all" or lists the group (comma separated).
 */
bool dummy_trace_on(const char *group);

/**
 * @brief Prints one trace line on stderr with the simulated time and the group name.
 * @param[in] group Group name.
 * @param[in] fmt   printf-style format.
 */
void dummy_trace(const char *group, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

/** Prints a trace line only when tracing is enabled for the group. */
#define DUMMY_TRACE(group, ...)                                                                                        \
    do {                                                                                                               \
        if (dummy_trace_on(group)) {                                                                                   \
            dummy_trace((group), __VA_ARGS__);                                                                         \
        }                                                                                                              \
    } while (0)

#ifdef __cplusplus
}
#endif

#endif /* DUMMY_COMMON_H */
