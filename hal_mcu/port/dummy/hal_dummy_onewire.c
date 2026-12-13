#include "dummy_common.h"
#include "hal_dummy.h"

#include <stdlib.h>

#if HAL_ENABLE_ONEWIRE

// Simulated 1-Wire bus. Every bus that is initialized has the same HAL_DUMMY_ONEWIRE_DEVICES virtual
// DS18B20 temperature sensors attached; the bus master protocol is followed bit by bit:
//   reset (presence pulse), ROM commands READ ROM 0x33, MATCH ROM 0x55, SKIP ROM 0xCC, SEARCH ROM 0xF0 and
//   ALARM SEARCH 0xEC, and function commands CONVERT T 0x44, READ SCRATCHPAD 0xBE, WRITE SCRATCHPAD 0x4E,
//   COPY SCRATCHPAD 0x48, RECALL E2 0xB8 and READ POWER SUPPLY 0xB4.
// A temperature conversion takes the time that the configured resolution needs (94, 188, 375 or 750 ms);
// reading a bit while it runs returns 0 and afterwards 1, as on a real device. Several devices that
// answer at the same time produce the wired AND of their bits, which is what makes the search work.
// The bus and device state is kept in memory only. The pin number is not used for anything else.

#define OW_FAMILY_DS18B20 0x28u
#define OW_POWER_ON_RAW   0x0550 // 85 degrees C, the value of a device that has not converted yet.
#define OW_MAX_BUS        8u

typedef enum {
    OW_IDLE,          // Waiting for a reset, or the sequence has ended.
    OW_ROM_CMD,       // Collecting the ROM command byte.
    OW_MATCH_ROM,     // Collecting the 64 bits of the ROM to select.
    OW_SEARCH,        // Running the search procedure.
    OW_FUNC_CMD,      // Collecting the function command byte.
    OW_WRITE_SCRATCH, // Collecting TH, TL and the configuration register.
    OW_OUTPUT         // The devices send bytes from the output buffer.
} ow_mode_t;

typedef struct {
    uint8_t rom[8];
    int32_t temp_mc; // Temperature that the next conversion measures.
    uint8_t scratch[9];
    bool converting;
    uint64_t done_us;
    bool alarm;
} ow_dev_t;

typedef struct {
    ow_mode_t mode;
    uint8_t active;   // Bit mask of the devices that take part in the current sequence.
    uint8_t byte_val; // Byte being collected, least significant bit first.
    uint8_t byte_bits;
    uint8_t buf[8]; // Bytes collected by the current command.
    uint8_t buf_len;
    uint8_t search_pos;
    uint8_t search_phase; // 0: send the bit, 1: send its complement, 2: receive the master's choice.
    bool alarm_search;
    uint8_t out[9];
    uint8_t out_len;
    uint8_t out_pos; // Index of the next bit to send.
    bool out_is_power;
    bool out_is_convert; // Read bits report the conversion state.
} ow_bus_t;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static ow_dev_t g_dev[HAL_DUMMY_ONEWIRE_DEVICES];
static bool g_dev_init;

static uint8_t crc8(const uint8_t *data, size_t len) {
    uint8_t crc = 0;
    for (size_t i = 0; i < len; i++) {
        uint8_t b = data[i];
        for (int k = 0; k < 8; k++) {
            uint8_t mix = (uint8_t)((crc ^ b) & 1u);
            crc >>= 1;
            if (mix) {
                crc ^= 0x8Cu;
            }
            b >>= 1;
        }
    }
    return crc;
}

static void refresh_scratch_crc(ow_dev_t *d) {
    d->scratch[8] = crc8(d->scratch, 8);
}

// Creates the virtual devices on first use. The lock must be held.
static void devices_init(void) {
    if (g_dev_init) {
        return;
    }
    for (size_t i = 0; i < HAL_DUMMY_ONEWIRE_DEVICES; i++) {
        ow_dev_t *d = &g_dev[i];
        memset(d, 0, sizeof *d);
        d->rom[0] = OW_FAMILY_DS18B20;
        d->rom[1] = 0xD0u;
        d->rom[2] = 0x5Au;
        d->rom[3] = 0x11u;
        d->rom[4] = (uint8_t)(0x20u + i);
        d->rom[5] = 0x00u;
        d->rom[6] = (uint8_t)(0xA0u + i);
        d->rom[7] = crc8(d->rom, 7);
        d->temp_mc = (i == 0u) ? 25000 : 21500;
        d->scratch[0] = (uint8_t)(OW_POWER_ON_RAW & 0xFF);
        d->scratch[1] = (uint8_t)(OW_POWER_ON_RAW >> 8);
        d->scratch[2] = 0x4Bu; // TH
        d->scratch[3] = 0x46u; // TL
        d->scratch[4] = 0x7Fu; // 12 bit resolution
        d->scratch[5] = 0xFFu;
        d->scratch[6] = 0x0Cu;
        d->scratch[7] = 0x10u;
        refresh_scratch_crc(d);
    }
    g_dev_init = true;
}

static uint32_t conversion_ms(const ow_dev_t *d) {
    switch ((d->scratch[4] >> 5) & 3u) {
        case 0:
            return 94;
        case 1:
            return 188;
        case 2:
            return 375;
        default:
            return 750;
    }
}

// Completes a conversion whose time has passed. The lock must be held.
static void dev_update(ow_dev_t *d) {
    int32_t raw;
    int32_t temp_c;
    if (!d->converting || dummy_mono_us() < d->done_us) {
        return;
    }
    d->converting = false;
    // The temperature register has 1/16 degree units; lower resolutions leave the low bits at zero.
    raw = (d->temp_mc * 16 + ((d->temp_mc >= 0) ? 500 : -500)) / 1000;
    switch ((d->scratch[4] >> 5) & 3u) {
        case 0:
            raw &= ~7;
            break;
        case 1:
            raw &= ~3;
            break;
        case 2:
            raw &= ~1;
            break;
        default:
            break;
    }
    d->scratch[0] = (uint8_t)(raw & 0xFF);
    d->scratch[1] = (uint8_t)((raw >> 8) & 0xFF);
    refresh_scratch_crc(d);
    temp_c = raw / 16;
    d->alarm = temp_c > (int8_t)d->scratch[2] || temp_c < (int8_t)d->scratch[3];
}

static void devices_update(void) {
    for (size_t i = 0; i < HAL_DUMMY_ONEWIRE_DEVICES; i++) {
        dev_update(&g_dev[i]);
    }
}

static bool rom_bit(const ow_dev_t *d, unsigned pos) {
    return ((d->rom[pos / 8u] >> (pos % 8u)) & 1u) != 0u;
}

// Feeds one bit to a byte collector; returns true when a whole byte is complete (in b->byte_val).
static bool collect(ow_bus_t *b, bool bit) {
    if (bit) {
        b->byte_val = (uint8_t)(b->byte_val | (1u << b->byte_bits));
    }
    b->byte_bits++;
    if (b->byte_bits == 8u) {
        b->byte_bits = 0;
        return true;
    }
    return false;
}

static void collect_reset(ow_bus_t *b) {
    b->byte_val = 0;
    b->byte_bits = 0;
}

// Starts sending @p len bytes (already in b->out).
static void start_output(ow_bus_t *b, uint8_t len) {
    b->mode = OW_OUTPUT;
    b->out_len = len;
    b->out_pos = 0;
}

static void set_idle(ow_bus_t *b) {
    b->mode = OW_IDLE;
}

static void run_rom_command(ow_bus_t *b, uint8_t cmd) {
    uint8_t all = (uint8_t)((1u << HAL_DUMMY_ONEWIRE_DEVICES) - 1u);
    b->buf_len = 0;
    b->out_is_power = false;
    b->out_is_convert = false;
    switch (cmd) {
        case 0x33: { // READ ROM: the devices answer together, so the result is the AND of all ROMs.
            for (unsigned i = 0; i < 8u; i++) {
                uint8_t v = 0xFFu;
                for (size_t k = 0; k < HAL_DUMMY_ONEWIRE_DEVICES; k++) {
                    v &= g_dev[k].rom[i];
                }
                b->out[i] = v;
            }
            b->active = all;
            start_output(b, 8);
            break;
        }
        case 0x55:
            b->mode = OW_MATCH_ROM;
            break;
        case 0xCC:
            b->active = all;
            b->mode = OW_FUNC_CMD;
            break;
        case 0xF0:
        case 0xEC: {
            b->alarm_search = (cmd == 0xEC);
            b->active = 0;
            for (size_t k = 0; k < HAL_DUMMY_ONEWIRE_DEVICES; k++) {
                if (!b->alarm_search || g_dev[k].alarm) {
                    b->active = (uint8_t)(b->active | (1u << k));
                }
            }
            b->search_pos = 0;
            b->search_phase = 0;
            b->mode = OW_SEARCH;
            break;
        }
        default:
            set_idle(b);
            break;
    }
}

static void run_function_command(ow_bus_t *b, uint8_t cmd) {
    b->buf_len = 0;
    b->out_is_power = false;
    b->out_is_convert = false;
    switch (cmd) {
        case 0x44: { // CONVERT T: sample the temperature now, finish after the conversion time.
            for (size_t k = 0; k < HAL_DUMMY_ONEWIRE_DEVICES; k++) {
                if ((b->active >> k) & 1u) {
                    dev_update(&g_dev[k]);
                    g_dev[k].converting = true;
                    g_dev[k].done_us = dummy_mono_us() + (uint64_t)conversion_ms(&g_dev[k]) * 1000u;
                }
            }
            b->out_is_convert = true;
            b->out[0] = 0xFFu;
            start_output(b, 1);
            break;
        }
        case 0xBE: { // READ SCRATCHPAD
            for (unsigned i = 0; i < 9u; i++) {
                uint8_t v = 0xFFu;
                for (size_t k = 0; k < HAL_DUMMY_ONEWIRE_DEVICES; k++) {
                    if ((b->active >> k) & 1u) {
                        dev_update(&g_dev[k]);
                        v &= g_dev[k].scratch[i];
                    }
                }
                b->out[i] = v;
            }
            start_output(b, 9);
            break;
        }
        case 0x4E:
            b->mode = OW_WRITE_SCRATCH;
            break;
        case 0x48:
        case 0xB8:
            // Copy to and recall from the non volatile memory: the scratchpad is kept as it is.
            set_idle(b);
            break;
        case 0xB4: // READ POWER SUPPLY: the devices are powered from the bus pin of the host, so they send 1.
            b->out_is_power = true;
            b->out[0] = 0xFFu;
            start_output(b, 1);
            break;
        default:
            set_idle(b);
            break;
    }
}

hal_status_t hal_onewire_init(hal_onewire_t *ow, hal_pin_t pin) {
    ow_bus_t *b;
    if (ow == NULL || pin >= HAL_DUMMY_PIN_COUNT) {
        return HAL_ERR_INVALID_ARG;
    }
    if (ow->priv != NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    b = (ow_bus_t *)calloc(1, sizeof *b);
    if (b == NULL) {
        return HAL_ERR_NO_MEM;
    }
    pthread_mutex_lock(&g_lock);
    devices_init();
    pthread_mutex_unlock(&g_lock);
    ow->pin = pin;
    ow->priv = b;
    return HAL_OK;
}

hal_status_t hal_onewire_deinit(hal_onewire_t *ow) {
    if (ow == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    free(ow->priv);
    ow->priv = NULL;
    return HAL_OK;
}

hal_status_t hal_onewire_reset(hal_onewire_t *ow, bool *presence) {
    ow_bus_t *b;
    if (ow == NULL || presence == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (ow->priv == NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    b = (ow_bus_t *)ow->priv;
    pthread_mutex_lock(&g_lock);
    memset(b, 0, sizeof *b);
    b->mode = OW_ROM_CMD;
    collect_reset(b);
    pthread_mutex_unlock(&g_lock);
    *presence = true;
    return HAL_OK;
}

hal_status_t hal_onewire_write_bit(hal_onewire_t *ow, bool bit) {
    ow_bus_t *b;
    if (ow == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (ow->priv == NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    b = (ow_bus_t *)ow->priv;
    pthread_mutex_lock(&g_lock);
    switch (b->mode) {
        case OW_ROM_CMD:
            if (collect(b, bit)) {
                uint8_t cmd = b->byte_val;
                collect_reset(b);
                run_rom_command(b, cmd);
            }
            break;
        case OW_MATCH_ROM:
            if (collect(b, bit)) {
                b->buf[b->buf_len++] = b->byte_val;
                collect_reset(b);
                if (b->buf_len == 8u) {
                    b->active = 0;
                    for (size_t k = 0; k < HAL_DUMMY_ONEWIRE_DEVICES; k++) {
                        if (memcmp(g_dev[k].rom, b->buf, 8) == 0) {
                            b->active = (uint8_t)(b->active | (1u << k));
                        }
                    }
                    b->buf_len = 0;
                    b->mode = (b->active != 0u) ? OW_FUNC_CMD : OW_IDLE;
                }
            }
            break;
        case OW_SEARCH:
            if (b->search_phase != 2u) {
                set_idle(b);
            } else {
                // Devices whose ROM bit differs from the master's choice leave the search.
                for (size_t k = 0; k < HAL_DUMMY_ONEWIRE_DEVICES; k++) {
                    if (((b->active >> k) & 1u) && rom_bit(&g_dev[k], b->search_pos) != bit) {
                        b->active = (uint8_t)(b->active & ~(1u << k));
                    }
                }
                b->search_pos++;
                b->search_phase = 0;
                if (b->search_pos == 64u) {
                    b->mode = (b->active != 0u) ? OW_FUNC_CMD : OW_IDLE;
                }
            }
            break;
        case OW_FUNC_CMD:
            if (collect(b, bit)) {
                uint8_t cmd = b->byte_val;
                collect_reset(b);
                run_function_command(b, cmd);
            }
            break;
        case OW_WRITE_SCRATCH:
            if (collect(b, bit)) {
                b->buf[b->buf_len++] = b->byte_val;
                collect_reset(b);
                if (b->buf_len == 3u) {
                    for (size_t k = 0; k < HAL_DUMMY_ONEWIRE_DEVICES; k++) {
                        if ((b->active >> k) & 1u) {
                            g_dev[k].scratch[2] = b->buf[0];
                            g_dev[k].scratch[3] = b->buf[1];
                            g_dev[k].scratch[4] = (uint8_t)((b->buf[2] & 0x60u) | 0x1Fu);
                            refresh_scratch_crc(&g_dev[k]);
                        }
                    }
                    set_idle(b);
                }
            }
            break;
        case OW_OUTPUT:
        case OW_IDLE:
        default:
            // The master is writing while no device listens: the bits are lost.
            break;
    }
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

hal_status_t hal_onewire_read_bit(hal_onewire_t *ow, bool *bit) {
    ow_bus_t *b;
    bool v = true;
    if (ow == NULL || bit == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (ow->priv == NULL) {
        return HAL_ERR_INVALID_STATE;
    }
    b = (ow_bus_t *)ow->priv;
    pthread_mutex_lock(&g_lock);
    if (b->mode == OW_SEARCH && b->search_phase < 2u) {
        // The participating devices put their bit (phase 0) and its complement (phase 1) on the line together.
        for (size_t k = 0; k < HAL_DUMMY_ONEWIRE_DEVICES; k++) {
            if ((b->active >> k) & 1u) {
                bool r = rom_bit(&g_dev[k], b->search_pos);
                v = v && ((b->search_phase == 0u) ? r : !r);
            }
        }
        b->search_phase++;
    } else if (b->mode == OW_OUTPUT && b->out_is_convert) {
        // While any addressed device is converting, the line is held low.
        devices_update();
        for (size_t k = 0; k < HAL_DUMMY_ONEWIRE_DEVICES; k++) {
            if (((b->active >> k) & 1u) && g_dev[k].converting) {
                v = false;
            }
        }
    } else if (b->mode == OW_OUTPUT && b->out_pos < (unsigned)b->out_len * 8u) {
        v = ((b->out[b->out_pos / 8u] >> (b->out_pos % 8u)) & 1u) != 0u;
        b->out_pos++;
        if (b->out_pos == (unsigned)b->out_len * 8u) {
            set_idle(b);
        }
    }
    pthread_mutex_unlock(&g_lock);
    *bit = v;
    return HAL_OK;
}

hal_status_t hal_dummy_onewire_set_temperature(uint8_t index, int32_t millicelsius) {
    if (index >= HAL_DUMMY_ONEWIRE_DEVICES || millicelsius < -55000 || millicelsius > 125000) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    devices_init();
    g_dev[index].temp_mc = millicelsius;
    pthread_mutex_unlock(&g_lock);
    return HAL_OK;
}

#endif // HAL_ENABLE_ONEWIRE
