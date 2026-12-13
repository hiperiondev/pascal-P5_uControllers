/**
 * @file    dummy_chan.h
 * @brief   Private byte channel used by the serial-like groups of the dummy port (UART, USB CDC).
 *
 * @details
 * A channel connects a simulated serial peripheral with something on the Linux host. The
 * backend is chosen with a specification string:
 *  - `"stdio"`: standard input is the receive line and standard output is the transmit line.
 *  - `"pty"`: a new pseudo terminal; its slave side name is printed on stderr so that any
 *    terminal program (picocom, minicom, screen) can attach to it.
 *  - `"loop"`: everything written is received back (the TX line is wired to the RX line).
 *  - an absolute path (`"/dev/ttyUSB0"`, `"/dev/pts/5"`, a FIFO): the file is opened read/write.
 *    When it is a terminal, the line parameters (baud rate, data bits, parity, stop bits, flow
 *    control) are applied to it.
 *
 * A receive thread moves the incoming bytes into a ring buffer of the size chosen at open time;
 * bytes that do not fit are counted as overflow. The channel reports "data received" and "line
 * idle" events to an optional notification function, which runs on the receive thread.
 */

#ifndef DUMMY_CHAN_H
#define DUMMY_CHAN_H

#include "dummy_common.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Event reported when bytes were appended to the receive buffer. */
#define DUMMY_CHAN_EV_RX 0

/** Event reported when the line stayed quiet for a few milliseconds after data was received. */
#define DUMMY_CHAN_EV_IDLE 1

/** Backend kinds of a channel. */
typedef enum {
    DUMMY_CHAN_NONE,  /**< Not open. */
    DUMMY_CHAN_STDIO, /**< Standard input and output of the process. */
    DUMMY_CHAN_PTY,   /**< Pseudo terminal created by the channel. */
    DUMMY_CHAN_LOOP,  /**< Transmit line wired to the receive line. */
    DUMMY_CHAN_DEVICE /**< Host file or terminal device. */
} dummy_chan_kind_t;

/** Line parameters applied to a host terminal device. */
typedef struct {
    uint32_t baud;     /**< Baud rate; 0 leaves the device speed untouched. */
    uint8_t data_bits; /**< 5 to 8 data bits; 0 means 8. */
    uint8_t parity;    /**< 0 none, 1 even, 2 odd. */
    uint8_t stop_bits; /**< 1 or 2; 0 means 1. */
    bool flow_rtscts;  /**< true enables RTS/CTS hardware flow control. */
} dummy_chan_tty_t;

/** Notification function; runs on the receive thread (or on the thread that injects data). */
typedef void (*dummy_chan_notify_fn)(void *arg, int event);

/** State of a channel. The fields are private to dummy_chan.c. */
typedef struct {
    dummy_chan_kind_t kind;
    int fd_in;
    int fd_out;
    int wake_pipe[2];
    pthread_t thread;
    bool thread_started;
    bool running;
    bool eof;
    bool hup;
    pthread_mutex_t lock;
    pthread_mutex_t write_lock;
    pthread_cond_t cond;
    uint8_t *ring;
    size_t cap;
    size_t head;
    size_t count;
    uint32_t overflow;
    dummy_chan_notify_fn notify;
    void *notify_arg;
    char name[128];
} dummy_chan_t;

/**
 * @brief Opens a channel.
 * @param[out] c      Channel to initialize.
 * @param[in]  spec   Backend specification (see the file description); NULL or empty means "loop".
 * @param[in]  rx_cap Size of the receive ring buffer in bytes (at least 1).
 * @param[in]  tty    Line parameters for terminal devices; may be NULL.
 * @return HAL_OK, HAL_ERR_INVALID_ARG for a bad specification, HAL_ERR_NOT_FOUND if a device
 *         does not exist, HAL_ERR_IO for other host errors, HAL_ERR_NO_MEM without memory.
 */
hal_status_t dummy_chan_open(dummy_chan_t *c, const char *spec, size_t rx_cap, const dummy_chan_tty_t *tty);

/**
 * @brief Closes a channel and releases its resources. Safe on a channel that is not open.
 * @param[in,out] c Channel.
 */
void dummy_chan_close(dummy_chan_t *c);

/**
 * @brief Registers the notification function. NULL removes it.
 * @param[in,out] c   Channel.
 * @param[in]     fn  Notification function.
 * @param[in]     arg Argument passed to @p fn.
 */
void dummy_chan_set_notify(dummy_chan_t *c, dummy_chan_notify_fn fn, void *arg);

/**
 * @brief Sends bytes and waits until the host accepted all of them.
 * @param[in,out] c          Channel.
 * @param[in]     data       Bytes to send.
 * @param[in]     len        Number of bytes.
 * @param[in]     timeout_ms Maximum time for the whole transmission.
 * @return HAL_OK, HAL_ERR_TIMEOUT if the host did not accept everything in time, HAL_ERR_IO on a
 *         host error (for example a closed pipe).
 */
hal_status_t dummy_chan_write(dummy_chan_t *c, const void *data, size_t len, uint32_t timeout_ms);

/**
 * @brief Sends as many bytes as the host accepts right now, without waiting.
 * @param[in,out] c       Channel.
 * @param[in]     data    Bytes to send.
 * @param[in]     len     Number of bytes offered.
 * @param[out]    written Number of bytes accepted (may be 0).
 * @return HAL_OK or HAL_ERR_IO.
 */
hal_status_t dummy_chan_write_nb(dummy_chan_t *c, const void *data, size_t len, size_t *written);

/**
 * @brief Reads up to @p len received bytes; waits for the first byte at most @p timeout_ms.
 * @param[in,out] c          Channel.
 * @param[out]    buf        Destination.
 * @param[in]     len        Capacity of @p buf.
 * @param[in]     timeout_ms Maximum wait for the first byte; 0 does not wait.
 * @return Number of bytes copied (0 if nothing arrived in time).
 */
size_t dummy_chan_read(dummy_chan_t *c, void *buf, size_t len, uint32_t timeout_ms);

/** @brief Number of received bytes waiting in the ring buffer. */
size_t dummy_chan_available(dummy_chan_t *c);

/** @brief Discards the received bytes that are waiting in the ring buffer. */
void dummy_chan_clear(dummy_chan_t *c);

/** @brief Returns and clears the number of received bytes that were dropped for lack of space. */
uint32_t dummy_chan_take_overflow(dummy_chan_t *c);

/**
 * @brief Appends bytes to the receive ring buffer as if they had arrived from the line.
 * @param[in,out] c    Channel.
 * @param[in]     data Bytes to add.
 * @param[in]     len  Number of bytes.
 * @return Number of bytes stored; the rest is counted as overflow.
 */
size_t dummy_chan_inject(dummy_chan_t *c, const void *data, size_t len);

/** @brief true while the other end of the channel is present (not closed, not at end of file). */
bool dummy_chan_connected(dummy_chan_t *c);

/**
 * @brief Changes the baud rate of a host terminal device.
 * @param[in,out] c    Channel.
 * @param[in]     baud Baud rate.
 * @return HAL_OK (also for backends without a line speed), HAL_ERR_INVALID_ARG for a rate the
 *         host terminal does not support.
 */
hal_status_t dummy_chan_set_baud(dummy_chan_t *c, uint32_t baud);

/**
 * @brief Generates a break condition on the line.
 * @param[in,out] c           Channel.
 * @param[in]     duration_us Duration in microseconds.
 * @return HAL_OK. Terminal devices send a real break; other backends only wait the duration.
 */
hal_status_t dummy_chan_send_break(dummy_chan_t *c, uint32_t duration_us);

/** @brief Name of the backend, for messages (for example "pty /dev/pts/3"). */
const char *dummy_chan_name(const dummy_chan_t *c);

#ifdef __cplusplus
}
#endif

#endif /* DUMMY_CHAN_H */
