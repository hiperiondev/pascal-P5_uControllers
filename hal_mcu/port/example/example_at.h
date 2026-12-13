/**
 * @file example_at.h
 * @brief Command channel to the optional external radio module of the EX32 example port.
 *
 * The EX32 has no radio of its own. Boards that need Wi-Fi or Bluetooth carry a separate module on the
 * UART number EX_MODULE_UART. Wi-Fi modules of the ESP-AT kind accept text commands ("AT+CWJAP=...")
 * and answer with text lines that end with OK or ERROR. This file holds the small amount of code that
 * the radio groups share: opening the UART, sending one command and collecting its answer.
 *
 * The groups that use it stay independent of each other: each one calls ex_at_open and ex_at_close, and
 * the UART stays open while at least one of them needs it.
 */
#ifndef EXAMPLE_AT_H
#define EXAMPLE_AT_H

#include <stdio.h>

#include "example_common.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * @brief Opens the UART of the radio module, or counts one more user of it.
 * @return HAL_OK, or the error of hal_uart_init. HAL_ERR_NOT_SUPPORTED if the UART group is disabled.
 */
hal_status_t ex_at_open(void);

/**
 * @brief Drops one user of the radio module UART; the last user closes it.
 */
void ex_at_close(void);

/**
 * @brief Sends one command and collects the answer.
 * @param[in]  cmd        Command without the line ending, for example "AT+CWMODE=1".
 * @param[out] resp       Buffer for the answer lines that precede the final status line; may be NULL.
 * @param[in]  resp_size  Size of @p resp in bytes. The answer is cut when it does not fit.
 * @param[in]  timeout_ms Time to wait for the final status line.
 * @return HAL_OK when the module answered OK, HAL_ERR_IO when it answered ERROR or FAIL,
 *         HAL_ERR_TIMEOUT when no final status line arrived in time.
 */
hal_status_t ex_at_cmd(const char *cmd, char *resp, size_t resp_size, uint32_t timeout_ms);

#if HAL_ENABLE_WIFI
/**
 * @brief Parses a dotted IPv4 address.
 * @param[in]  text Text such as "192.168.1.20".
 * @param[out] ip   Address.
 * @return true if the text is a valid address.
 */
bool ex_parse_ipv4(const char *text, hal_ipv4_t *ip);
#endif

#ifdef __cplusplus
}
#endif

#endif /* EXAMPLE_AT_H */
