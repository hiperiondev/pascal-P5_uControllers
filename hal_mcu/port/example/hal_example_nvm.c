#include "example_common.h"

#if HAL_ENABLE_NVM

// Key-value storage of the EX32, built on two spare flash pages that follow the HAL flash region
// (EX_NVM_BYTES in total). The chip has no EEPROM, so the port keeps the whole store in a RAM image of one
// page and writes the image back to flash after every change (write-through).
//
// Layout of a page:
//   word 0  magic        EX_NVM_MAGIC; programmed last, so an interrupted write leaves the page invalid.
//   word 1  sequence     Grows by one with every write; the valid page with the higher number is current.
//   word 2  used         Bytes of records that follow the header (a multiple of 4).
//   word 3  crc          CRC-32 of the records.
//   ...     records      type, namespace length, key length, reserved, data length (16 bits), reserved,
//                        then namespace, key and data, padded to a multiple of 4 bytes.
//
// The two pages alternate, so a power failure while a page is being written always leaves the previous
// page intact. A change is built in a work copy of the image and replaces the live image only after the
// flash write succeeded; a failed write leaves the live store unchanged.
//
// Limits: the whole store has to fit in one page (NVM_IMAGE_MAX bytes of records), keys have at most
// HAL_NVM_KEY_MAX characters and namespaces at most NVM_NS_MAX.

#define NVM_PAGE_BYTES    EX_FLASH_ERASE_BYTES
#define NVM_HEADER_BYTES  16u
#define NVM_IMAGE_MAX     (NVM_PAGE_BYTES - NVM_HEADER_BYTES)
#define NVM_NS_MAX        15u
#define NVM_RECORD_HEADER 8u
#define NVM_PAGE_COUNT    (EX_NVM_BYTES / NVM_PAGE_BYTES)
#define EX_NVM_MAGIC      0x4E564D31u
#define NVM_DEFAULT_NS    "default"

enum { REC_U32 = 1, REC_BLOB = 2 };

typedef struct {
    uint8_t bytes[NVM_IMAGE_MAX];
    uint32_t used;
} image_t;

static image_t g_live;
static image_t g_work;
static uint32_t g_seq;
static uint32_t g_page; // Page that holds the live image.
static bool g_ready;

static uint32_t crc32(const uint8_t *p, size_t n) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; i++) {
        crc ^= p[i];
        for (int b = 0; b < 8; b++) {
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
        }
    }
    return ~crc;
}

static uint32_t pad4(uint32_t n) {
    return (n + 3u) & ~3u;
}

static uint32_t page_offset(uint32_t page) {
    return EX_FLASH_BYTES + page * NVM_PAGE_BYTES;
}

static uint32_t rd32(uint32_t offset) {
    return (uint32_t)*EX_FLASH_PTR(offset) | ((uint32_t)*EX_FLASH_PTR(offset + 1u) << 8) |
           ((uint32_t)*EX_FLASH_PTR(offset + 2u) << 16) | ((uint32_t)*EX_FLASH_PTR(offset + 3u) << 24);
}

// ---- Records in an image -----------------------------------------------------------------------------

typedef struct {
    uint32_t at;    // Offset of the record in the image.
    uint32_t total; // Size of the whole record.
    uint8_t type;
    const uint8_t *data;
    uint16_t data_len;
} rec_t;

// Decodes the record at @p at. Returns false at the end of the image or if the record is damaged.
static bool rec_at(const image_t *img, uint32_t at, const char *ns, const char *key, rec_t *r, bool *match) {
    const uint8_t *p;
    uint32_t ns_len;
    uint32_t key_len;
    if (at + NVM_RECORD_HEADER > img->used) {
        return false;
    }
    p = &img->bytes[at];
    ns_len = p[1];
    key_len = p[2];
    r->type = p[0];
    r->data_len = (uint16_t)(p[4] | (p[5] << 8));
    r->total = pad4(NVM_RECORD_HEADER + ns_len + key_len + r->data_len);
    if (at + r->total > img->used) {
        return false;
    }
    r->at = at;
    r->data = p + NVM_RECORD_HEADER + ns_len + key_len;
    *match = (ns_len == strlen(ns) && key_len == strlen(key) && memcmp(p + NVM_RECORD_HEADER, ns, ns_len) == 0 &&
              memcmp(p + NVM_RECORD_HEADER + ns_len, key, key_len) == 0);
    return true;
}

static bool find(const image_t *img, const char *ns, const char *key, rec_t *out) {
    uint32_t at = 0;
    rec_t r;
    bool match;
    while (rec_at(img, at, ns, key, &r, &match)) {
        if (match) {
            *out = r;
            return true;
        }
        at += r.total;
    }
    return false;
}

static void remove_rec(image_t *img, const rec_t *r) {
    memmove(&img->bytes[r->at], &img->bytes[r->at + r->total], img->used - r->at - r->total);
    img->used -= r->total;
}

static hal_status_t append(image_t *img, const char *ns, const char *key, uint8_t type, const void *data, size_t len) {
    uint32_t ns_len = (uint32_t)strlen(ns);
    uint32_t key_len = (uint32_t)strlen(key);
    uint32_t total = pad4(NVM_RECORD_HEADER + ns_len + key_len + (uint32_t)len);
    uint8_t *p;
    if (len > 0xFFFFu || img->used + total > NVM_IMAGE_MAX) {
        return HAL_ERR_NO_MEM;
    }
    p = &img->bytes[img->used];
    memset(p, 0, total);
    p[0] = type;
    p[1] = (uint8_t)ns_len;
    p[2] = (uint8_t)key_len;
    p[4] = (uint8_t)(len & 0xFFu);
    p[5] = (uint8_t)(len >> 8);
    memcpy(p + NVM_RECORD_HEADER, ns, ns_len);
    memcpy(p + NVM_RECORD_HEADER + ns_len, key, key_len);
    if (len > 0u) {
        memcpy(p + NVM_RECORD_HEADER + ns_len + key_len, data, len);
    }
    img->used += total;
    return HAL_OK;
}

// ---- Flash page handling -----------------------------------------------------------------------------

// Loads the page if its magic and CRC are valid.
static bool page_valid(uint32_t page, uint32_t *seq, image_t *into) {
    uint32_t base = page_offset(page);
    uint32_t used;
    if (rd32(base) != EX_NVM_MAGIC) {
        return false;
    }
    used = rd32(base + 8u);
    if (used > NVM_IMAGE_MAX || (used % 4u) != 0u) {
        return false;
    }
    for (uint32_t i = 0; i < used; i++) {
        into->bytes[i] = *EX_FLASH_PTR(base + NVM_HEADER_BYTES + i);
    }
    into->used = used;
    if (crc32(into->bytes, used) != rd32(base + 12u)) {
        return false;
    }
    *seq = rd32(base + 4u);
    return true;
}

static hal_status_t program_words(uint32_t offset, const uint8_t *p, uint32_t len) {
    for (uint32_t i = 0; i < len; i += 4u) {
        uint32_t w =
            (uint32_t)p[i] | ((uint32_t)p[i + 1u] << 8) | ((uint32_t)p[i + 2u] << 16) | ((uint32_t)p[i + 3u] << 24);
        hal_status_t s = ex_flash_program_word(offset + i, w);
        if (s != HAL_OK) {
            return s;
        }
    }
    return HAL_OK;
}

// Writes @p img to the page that is not live and makes it the live one.
static hal_status_t persist(const image_t *img) {
    uint32_t page = (g_page + 1u) % NVM_PAGE_COUNT;
    uint32_t base = page_offset(page);
    uint32_t seq = g_seq + 1u;
    uint8_t head[12];
    hal_status_t s = ex_flash_erase_page(base);
    if (s != HAL_OK) {
        return s;
    }
    // Header words 1..3 and the records first; the magic goes last.
    head[0] = (uint8_t)seq;
    head[1] = (uint8_t)(seq >> 8);
    head[2] = (uint8_t)(seq >> 16);
    head[3] = (uint8_t)(seq >> 24);
    head[4] = (uint8_t)img->used;
    head[5] = (uint8_t)(img->used >> 8);
    head[6] = (uint8_t)(img->used >> 16);
    head[7] = (uint8_t)(img->used >> 24);
    {
        uint32_t crc = crc32(img->bytes, img->used);
        head[8] = (uint8_t)crc;
        head[9] = (uint8_t)(crc >> 8);
        head[10] = (uint8_t)(crc >> 16);
        head[11] = (uint8_t)(crc >> 24);
    }
    s = program_words(base + 4u, head, sizeof head);
    if (s == HAL_OK) {
        s = program_words(base + NVM_HEADER_BYTES, img->bytes, img->used);
    }
    if (s == HAL_OK) {
        s = ex_flash_program_word(base, EX_NVM_MAGIC);
    }
    if (s != HAL_OK) {
        return s;
    }
    g_page = page;
    g_seq = seq;
    return HAL_OK;
}

// Applies the change prepared in the work copy.
static hal_status_t commit_work(void) {
    hal_status_t s = persist(&g_work);
    if (s == HAL_OK) {
        g_live = g_work;
    }
    return s;
}

// ---- Public functions --------------------------------------------------------------------------------

static const char *ns_or_default(const char *ns) {
    return (ns == NULL || ns[0] == '\0') ? NVM_DEFAULT_NS : ns;
}

static bool names_ok(const char *ns, const char *key) {
    return key != NULL && key[0] != '\0' && strlen(key) <= HAL_NVM_KEY_MAX && strlen(ns) <= NVM_NS_MAX;
}

hal_status_t hal_nvm_init(void) {
    uint32_t seq[NVM_PAGE_COUNT];
    bool ok[NVM_PAGE_COUNT];
    int best = -1;
    for (uint32_t p = 0; p < NVM_PAGE_COUNT; p++) {
        ok[p] = page_valid(p, &seq[p], &g_work);
        if (ok[p] && (best < 0 || (int32_t)(seq[p] - seq[best]) > 0)) {
            best = (int)p;
        }
    }
    if (best >= 0) {
        (void)page_valid((uint32_t)best, &seq[best], &g_live);
        g_page = (uint32_t)best;
        g_seq = seq[best];
        g_ready = true;
        return HAL_OK;
    }
    // Nothing valid (first start or damaged): format an empty store.
    g_live.used = 0;
    g_page = 0;
    g_seq = 0;
    g_work = g_live;
    g_ready = true;
    {
        hal_status_t s = persist(&g_work);
        if (s != HAL_OK) {
            g_ready = false;
        }
        return s;
    }
}

hal_status_t hal_nvm_set_blob(const char *ns, const char *key, const void *data, size_t len) {
    rec_t r;
    hal_status_t s;
    ns = ns_or_default(ns);
    if (!names_ok(ns, key) || (data == NULL && len > 0u)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_ready) {
        return HAL_ERR_INVALID_STATE;
    }
    g_work = g_live;
    if (find(&g_work, ns, key, &r)) {
        remove_rec(&g_work, &r);
    }
    s = append(&g_work, ns, key, REC_BLOB, data, len);
    return (s == HAL_OK) ? commit_work() : s;
}

hal_status_t hal_nvm_get_blob(const char *ns, const char *key, void *data, size_t *len) {
    rec_t r;
    ns = ns_or_default(ns);
    if (!names_ok(ns, key) || len == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_ready) {
        return HAL_ERR_INVALID_STATE;
    }
    if (!find(&g_live, ns, key, &r) || r.type != REC_BLOB) {
        return HAL_ERR_NOT_FOUND;
    }
    if (data == NULL) {
        *len = r.data_len;
        return HAL_OK;
    }
    if (*len < r.data_len) {
        *len = r.data_len;
        return HAL_ERR_OVERFLOW;
    }
    memcpy(data, r.data, r.data_len);
    *len = r.data_len;
    return HAL_OK;
}

hal_status_t hal_nvm_set_u32(const char *ns, const char *key, uint32_t value) {
    rec_t r;
    hal_status_t s;
    uint8_t le[4];
    ns = ns_or_default(ns);
    if (!names_ok(ns, key)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_ready) {
        return HAL_ERR_INVALID_STATE;
    }
    le[0] = (uint8_t)value;
    le[1] = (uint8_t)(value >> 8);
    le[2] = (uint8_t)(value >> 16);
    le[3] = (uint8_t)(value >> 24);
    g_work = g_live;
    if (find(&g_work, ns, key, &r)) {
        remove_rec(&g_work, &r);
    }
    s = append(&g_work, ns, key, REC_U32, le, sizeof le);
    return (s == HAL_OK) ? commit_work() : s;
}

hal_status_t hal_nvm_get_u32(const char *ns, const char *key, uint32_t *value) {
    rec_t r;
    ns = ns_or_default(ns);
    if (!names_ok(ns, key) || value == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_ready) {
        return HAL_ERR_INVALID_STATE;
    }
    if (!find(&g_live, ns, key, &r) || r.type != REC_U32 || r.data_len != 4u) {
        return HAL_ERR_NOT_FOUND;
    }
    *value =
        (uint32_t)r.data[0] | ((uint32_t)r.data[1] << 8) | ((uint32_t)r.data[2] << 16) | ((uint32_t)r.data[3] << 24);
    return HAL_OK;
}

hal_status_t hal_nvm_erase(const char *ns, const char *key) {
    rec_t r;
    ns = ns_or_default(ns);
    if (!names_ok(ns, key)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_ready) {
        return HAL_ERR_INVALID_STATE;
    }
    g_work = g_live;
    if (!find(&g_work, ns, key, &r)) {
        return HAL_ERR_NOT_FOUND;
    }
    remove_rec(&g_work, &r);
    return commit_work();
}

hal_status_t hal_nvm_erase_all(const char *ns) {
    uint32_t at = 0;
    bool removed = false;
    size_t ns_len;
    ns = ns_or_default(ns);
    ns_len = strlen(ns);
    if (ns_len > NVM_NS_MAX) {
        return HAL_ERR_INVALID_ARG;
    }
    if (!g_ready) {
        return HAL_ERR_INVALID_STATE;
    }
    g_work = g_live;
    while (at + NVM_RECORD_HEADER <= g_work.used) {
        rec_t r;
        bool match;
        // Only the namespace is compared here, so the key argument is the empty string and never matches.
        if (!rec_at(&g_work, at, ns, "", &r, &match)) {
            break;
        }
        if (g_work.bytes[at + 1u] == ns_len && memcmp(&g_work.bytes[at + NVM_RECORD_HEADER], ns, ns_len) == 0) {
            remove_rec(&g_work, &r);
            removed = true;
        } else {
            at += r.total;
        }
    }
    return removed ? commit_work() : HAL_OK;
}

hal_status_t hal_nvm_commit(void) {
    // Every change is already in flash when the setter returns.
    return g_ready ? HAL_OK : HAL_ERR_INVALID_STATE;
}

#endif // HAL_ENABLE_NVM
