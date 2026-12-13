#include "example_common.h"

#if HAL_ENABLE_I2S

// I2S of the EX32 family. The base chip has none (HAL_HAS_I2S is 0), so the functions report
// HAL_ERR_NOT_SUPPORTED. The branch under HAL_HAS_I2S shows a chip with one I2S controller that
// supports the Philips format only. Samples travel through hardware FIFOs one sample per register
// access: 16-bit samples occupy the low half of the word, 24 and 32-bit samples use the whole word
// left-aligned, which is the layout the HAL contract asks for.
//
// The controller divides the peripheral clock by the RATE register to make the sample rate, so the
// requested rate must give an integer divisor; otherwise HAL_ERR_INVALID_ARG is returned.

#if HAL_HAS_I2S

#define I2S_CTRL_EN        (1u << 0)
#define I2S_CTRL_TX        (1u << 1)
#define I2S_CTRL_RX        (1u << 2)
#define I2S_CTRL_SLAVE     (1u << 3)
#define I2S_STATUS_TX_ROOM (1u << 0)
#define I2S_STATUS_RX_DATA (1u << 1)

static bool g_init;
static hal_i2s_dir_t g_dir;
static uint8_t g_sample_bytes;

static hal_status_t check_port(uint8_t port) {
    if (port >= HAL_I2S_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    return g_init ? HAL_OK : HAL_ERR_INVALID_STATE;
}

hal_status_t hal_i2s_init(const hal_i2s_config_t *cfg) {
    uint32_t ctrl = I2S_CTRL_EN;
    if (cfg == NULL || cfg->port >= HAL_I2S_COUNT || cfg->sample_rate_hz == 0u ||
        (cfg->bits != 16u && cfg->bits != 24u && cfg->bits != 32u) || (cfg->channels != 1u && cfg->channels != 2u)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (cfg->format != HAL_I2S_FMT_PHILIPS || cfg->use_mclk) {
        return HAL_ERR_NOT_SUPPORTED;
    }
    if (g_init) {
        return HAL_ERR_INVALID_STATE;
    }
    if ((EX_SYSCLK_HZ % cfg->sample_rate_hz) != 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    if (cfg->direction != HAL_I2S_DIR_RX) {
        ctrl |= I2S_CTRL_TX;
    }
    if (cfg->direction != HAL_I2S_DIR_TX) {
        ctrl |= I2S_CTRL_RX;
    }
    if (cfg->slave) {
        ctrl |= I2S_CTRL_SLAVE;
    }
    // The pins are fixed on this chip: the pin fields of the configuration are not used.
    EX_I2S->RATE = EX_SYSCLK_HZ / cfg->sample_rate_hz;
    EX_I2S->FMT = (uint32_t)cfg->bits | ((uint32_t)cfg->channels << 8);
    EX_I2S->CTRL = ctrl;
    g_dir = cfg->direction;
    g_sample_bytes = (cfg->bits == 16u) ? 2u : 4u;
    g_init = true;
    return HAL_OK;
}

hal_status_t hal_i2s_deinit(uint8_t port) {
    hal_status_t s = check_port(port);
    if (s != HAL_OK) {
        return s;
    }
    EX_I2S->CTRL = 0;
    g_init = false;
    return HAL_OK;
}

hal_status_t hal_i2s_write(uint8_t port, const void *data, size_t len, size_t *written, uint32_t timeout_ms) {
    hal_status_t s = check_port(port);
    const uint8_t *in = (const uint8_t *)data;
    size_t done = 0;
    if (written != NULL) {
        *written = 0;
    }
    if (s != HAL_OK) {
        return s;
    }
    if ((data == NULL && len > 0u) || g_dir == HAL_I2S_DIR_RX) {
        return (g_dir == HAL_I2S_DIR_RX) ? HAL_ERR_INVALID_STATE : HAL_ERR_INVALID_ARG;
    }
    if ((len % g_sample_bytes) != 0u) {
        return HAL_ERR_ALIGN;
    }
    while (done < len) {
        uint32_t word = 0;
        s = ex_wait_reg(&EX_I2S->STATUS, I2S_STATUS_TX_ROOM, I2S_STATUS_TX_ROOM, timeout_ms * 1000u);
        if (s != HAL_OK) {
            break;
        }
        for (uint8_t b = 0; b < g_sample_bytes; b++) {
            word |= (uint32_t)in[done + b] << (8u * b); // Native (little-endian) sample order.
        }
        EX_I2S->TX = word;
        done += g_sample_bytes;
    }
    if (written != NULL) {
        *written = done;
    }
    // A timeout after some samples were accepted is a partial write, not an error.
    return (done > 0u || s == HAL_OK) ? HAL_OK : s;
}

hal_status_t hal_i2s_read(uint8_t port, void *data, size_t len, size_t *read_len, uint32_t timeout_ms) {
    hal_status_t s = check_port(port);
    uint8_t *out = (uint8_t *)data;
    size_t done = 0;
    if (read_len != NULL) {
        *read_len = 0;
    }
    if (s != HAL_OK) {
        return s;
    }
    if ((data == NULL && len > 0u) || g_dir == HAL_I2S_DIR_TX) {
        return (g_dir == HAL_I2S_DIR_TX) ? HAL_ERR_INVALID_STATE : HAL_ERR_INVALID_ARG;
    }
    if ((len % g_sample_bytes) != 0u) {
        return HAL_ERR_ALIGN;
    }
    while (done < len) {
        uint32_t word;
        s = ex_wait_reg(&EX_I2S->STATUS, I2S_STATUS_RX_DATA, I2S_STATUS_RX_DATA, timeout_ms * 1000u);
        if (s != HAL_OK) {
            break;
        }
        word = EX_I2S->RX;
        for (uint8_t b = 0; b < g_sample_bytes; b++) {
            out[done + b] = (uint8_t)(word >> (8u * b));
        }
        done += g_sample_bytes;
    }
    if (read_len != NULL) {
        *read_len = done;
    }
    return (done > 0u || s == HAL_OK) ? HAL_OK : s;
}

#else

hal_status_t hal_i2s_init(const hal_i2s_config_t *cfg) {
    (void)cfg;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_i2s_deinit(uint8_t port) {
    (void)port;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_i2s_write(uint8_t port, const void *data, size_t len, size_t *written, uint32_t timeout_ms) {
    (void)port;
    (void)data;
    (void)len;
    (void)written;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

hal_status_t hal_i2s_read(uint8_t port, void *data, size_t len, size_t *read_len, uint32_t timeout_ms) {
    (void)port;
    (void)data;
    (void)len;
    (void)read_len;
    (void)timeout_ms;
    return HAL_ERR_NOT_SUPPORTED;
}

#endif // HAL_HAS_I2S

#endif // HAL_ENABLE_I2S
