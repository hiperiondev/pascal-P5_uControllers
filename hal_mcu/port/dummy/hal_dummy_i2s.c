#include "dummy_common.h"
#include "hal_dummy.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#if HAL_ENABLE_I2S

// Simulated I2S controller. Audio moves in real time: a write or read of N frames takes N / sample rate
// seconds, like a DMA engine that has to wait for the bit clock.
//  - Receive: a 440 Hz sine wave at a quarter of full scale (the same on every channel).
//  - Transmit: samples are discarded, or appended to the file named by HAL_DUMMY_I2S_OUT (raw, in the
//    sample format that was configured), which can be imported as raw audio in an editor.
// Samples are int16_t for 16 bits and left-aligned int32_t for 24 and 32 bits.

#define I2S_TONE_HZ    440.0
#define I2S_TONE_LEVEL 0.25
#define I2S_RATE_MIN   8000u
#define I2S_RATE_MAX   192000u
#define I2S_PI         3.14159265358979323846

typedef struct {
    bool init;
    hal_i2s_config_t cfg;
    uint64_t phase_frames; // Frames produced so far, to keep the tone continuous.
    uint64_t rx_next_us;   // Time at which the next received frame is available.
    uint64_t tx_next_us;   // Time at which the transmitter can take the next frame.
    FILE *out;
} i2s_ctrl_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static i2s_ctrl_t g_ctrl[HAL_I2S_COUNT];

static size_t frame_bytes(const hal_i2s_config_t *c) {
    return (size_t)c->channels * ((c->bits == 16u) ? 2u : 4u);
}

hal_status_t hal_i2s_init(const hal_i2s_config_t *cfg) {
    i2s_ctrl_t *c;
    const char *path;
    hal_status_t s = HAL_OK;
    if (cfg == NULL || cfg->port >= HAL_I2S_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    if (cfg->direction != HAL_I2S_DIR_TX && cfg->direction != HAL_I2S_DIR_RX && cfg->direction != HAL_I2S_DIR_DUPLEX) {
        return HAL_ERR_INVALID_ARG;
    }
    if (cfg->format != HAL_I2S_FMT_PHILIPS && cfg->format != HAL_I2S_FMT_MSB_JUSTIFIED &&
        cfg->format != HAL_I2S_FMT_LSB_JUSTIFIED) {
        return HAL_ERR_INVALID_ARG;
    }
    if (cfg->sample_rate_hz < I2S_RATE_MIN || cfg->sample_rate_hz > I2S_RATE_MAX) {
        return HAL_ERR_INVALID_ARG;
    }
    if ((cfg->bits != 16u && cfg->bits != 24u && cfg->bits != 32u) || (cfg->channels != 1u && cfg->channels != 2u)) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    c = &g_ctrl[cfg->port];
    if (c->init) {
        s = HAL_ERR_INVALID_STATE;
    } else {
        memset(c, 0, sizeof *c);
        c->cfg = *cfg;
        c->rx_next_us = dummy_mono_us();
        c->tx_next_us = c->rx_next_us;
        path = getenv("HAL_DUMMY_I2S_OUT");
        if (path != NULL && path[0] != '\0' && cfg->direction != HAL_I2S_DIR_RX) {
            c->out = fopen(path, "wb");
            if (c->out == NULL) {
                s = HAL_ERR_IO;
            }
        }
        c->init = (s == HAL_OK);
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_i2s_deinit(uint8_t port) {
    i2s_ctrl_t *c;
    if (port >= HAL_I2S_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    c = &g_ctrl[port];
    if (c->out != NULL) {
        fclose(c->out);
    }
    memset(c, 0, sizeof *c);
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_i2s_write(uint8_t port, const void *data, size_t len, size_t *written, uint32_t timeout_ms) {
    i2s_ctrl_t *c;
    size_t fb;
    size_t frames;
    uint64_t now;
    uint64_t span_us;
    uint64_t finish_us;
    uint64_t limit_us;
    if (written != NULL) {
        *written = 0;
    }
    if (port >= HAL_I2S_COUNT || (data == NULL && len > 0u)) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    c = &g_ctrl[port];
    if (!c->init || c->cfg.direction == HAL_I2S_DIR_RX) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_STATE;
    }
    fb = frame_bytes(&c->cfg);
    frames = len / fb;
    now = dummy_mono_us();
    if (c->tx_next_us < now) {
        c->tx_next_us = now;
    }
    // Only the frames that fit in the timeout are accepted, like a transmit FIFO that drains at the sample rate.
    limit_us = now + (uint64_t)timeout_ms * 1000u;
    span_us = ((uint64_t)frames * 1000000u) / c->cfg.sample_rate_hz;
    if (c->tx_next_us + span_us > limit_us) {
        uint64_t room = (limit_us > c->tx_next_us) ? (limit_us - c->tx_next_us) : 0u;
        frames = (size_t)((room * c->cfg.sample_rate_hz) / 1000000u);
        span_us = ((uint64_t)frames * 1000000u) / c->cfg.sample_rate_hz;
    }
    finish_us = c->tx_next_us + span_us;
    c->tx_next_us = finish_us;
    if (c->out != NULL && frames > 0u) {
        fwrite(data, fb, frames, c->out);
        fflush(c->out);
    }
    pthread_mutex_unlock(&g_lock);
    if (finish_us > now) {
        dummy_sleep_us(finish_us - now);
    }
    if (written != NULL) {
        *written = frames * fb;
    }
    // Nothing accepted within the timeout is a timeout; a partial write is reported through @p written.
    return (frames == 0u && len >= fb) ? HAL_ERR_TIMEOUT : HAL_OK;
}

hal_status_t hal_i2s_read(uint8_t port, void *data, size_t len, size_t *read_len, uint32_t timeout_ms) {
    i2s_ctrl_t *c;
    size_t fb;
    size_t frames;
    uint64_t now;
    uint64_t finish_us;
    uint64_t limit_us;
    uint64_t first;
    if (read_len != NULL) {
        *read_len = 0;
    }
    if (port >= HAL_I2S_COUNT || (data == NULL && len > 0u) || read_len == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    c = &g_ctrl[port];
    if (!c->init || c->cfg.direction == HAL_I2S_DIR_TX) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_STATE;
    }
    fb = frame_bytes(&c->cfg);
    frames = len / fb;
    now = dummy_mono_us();
    // Frames that "arrived" while nobody was reading are lost: the microphone keeps running.
    if (c->rx_next_us < now) {
        uint64_t lost = ((now - c->rx_next_us) * c->cfg.sample_rate_hz) / 1000000u;
        c->phase_frames += lost;
        c->rx_next_us = now;
    }
    limit_us = now + (uint64_t)timeout_ms * 1000u;
    if (c->rx_next_us + ((uint64_t)frames * 1000000u) / c->cfg.sample_rate_hz > limit_us) {
        uint64_t room = (limit_us > c->rx_next_us) ? (limit_us - c->rx_next_us) : 0u;
        frames = (size_t)((room * c->cfg.sample_rate_hz) / 1000000u);
    }
    first = c->phase_frames;
    for (size_t i = 0; i < frames; i++) {
        double v =
            I2S_TONE_LEVEL * sin(2.0 * I2S_PI * I2S_TONE_HZ * (double)(first + i) / (double)c->cfg.sample_rate_hz);
        for (uint8_t ch = 0; ch < c->cfg.channels; ch++) {
            if (c->cfg.bits == 16u) {
                int16_t sample = (int16_t)lrint(v * 32767.0);
                memcpy((uint8_t *)data + (i * c->cfg.channels + ch) * 2u, &sample, 2u);
            } else {
                int32_t sample = (int32_t)lrint(v * 2147483647.0);
                memcpy((uint8_t *)data + (i * c->cfg.channels + ch) * 4u, &sample, 4u);
            }
        }
    }
    c->phase_frames += frames;
    finish_us = c->rx_next_us + ((uint64_t)frames * 1000000u) / c->cfg.sample_rate_hz;
    c->rx_next_us = finish_us;
    pthread_mutex_unlock(&g_lock);
    if (finish_us > now) {
        dummy_sleep_us(finish_us - now);
    }
    *read_len = frames * fb;
    return HAL_OK;
}

#endif // HAL_ENABLE_I2S
