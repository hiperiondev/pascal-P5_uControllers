#include "dummy_common.h"
#include "hal_dummy.h"

#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#if HAL_ENABLE_FLASH

// Raw non-volatile memory backed by files in the data directory (<data dir>/flash/regionN.bin).
// The model is a NOR flash: an erased byte reads 0xFF, a write can only clear bits (the result of a
// write is the old content ANDed with the new data, which fails verification if a bit would have to
// become 1) and erasing works on whole sectors. Region 0 is the free data zone, region 1 an
// application slot and region 2 a read-only bootloader area that starts with a signature.

#if HAL_FLASH_REGIONS != 3
#error "The dummy flash model defines exactly three regions"
#endif

#define FLASH_ERASED      0xFFu
#define FLASH_CHUNK       4096u
#define FLASH_BOOT_MARKER "HAL-DUMMY-BOOTLOADER"

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

static uint32_t region_size(uint8_t region) {
    switch (region) {
        case 0:
            return HAL_DUMMY_FLASH0_BYTES;
        case 1:
            return HAL_DUMMY_FLASH1_BYTES;
        default:
            return HAL_DUMMY_FLASH2_BYTES;
    }
}

static bool region_read_only(uint8_t region) {
    return region == 2u;
}

// Opens the backing file of a region, creating it in the erased state when it does not exist.
static int open_region(uint8_t region) {
    const char *dir = dummy_data_dir();
    char path[512];
    struct stat st;
    int fd;
    uint32_t size = region_size(region);
    if (dir == NULL) {
        return -1;
    }
    snprintf(path, sizeof path, "%s/flash", dir);
    if (dummy_mkdir_p(path) != 0) {
        return -1;
    }
    snprintf(path, sizeof path, "%s/flash/region%u.bin", dir, (unsigned)region);
    fd = open(path, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0) {
        return -1;
    }
    if (fstat(fd, &st) != 0) {
        close(fd);
        return -1;
    }
    if ((uint64_t)st.st_size != size) {
        uint8_t blank[FLASH_CHUNK];
        memset(blank, FLASH_ERASED, sizeof blank);
        if (region == 2u) {
            memcpy(blank, FLASH_BOOT_MARKER, sizeof FLASH_BOOT_MARKER);
        }
        if (ftruncate(fd, 0) != 0) {
            close(fd);
            return -1;
        }
        for (uint32_t off = 0; off < size; off += FLASH_CHUNK) {
            if (pwrite(fd, blank, FLASH_CHUNK, (off_t)off) != (ssize_t)FLASH_CHUNK) {
                close(fd);
                return -1;
            }
            memset(blank, FLASH_ERASED, sizeof FLASH_BOOT_MARKER);
        }
    }
    return fd;
}

static bool range_ok(uint8_t region, uint32_t offset, size_t len) {
    uint32_t size = region_size(region);
    return offset <= size && len <= (size_t)(size - offset);
}

hal_status_t hal_flash_get_info(uint8_t region, hal_flash_info_t *info) {
    if (region >= HAL_FLASH_REGIONS || info == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    info->size = region_size(region);
    info->erase_size = HAL_DUMMY_FLASH_ERASE_BYTES;
    info->write_size = HAL_DUMMY_FLASH_WRITE_BYTES;
    info->erased_value = FLASH_ERASED;
    info->read_only = region_read_only(region);
    return HAL_OK;
}

hal_status_t hal_flash_read(uint8_t region, uint32_t offset, void *data, size_t len) {
    int fd;
    hal_status_t s = HAL_OK;
    if (region >= HAL_FLASH_REGIONS || (data == NULL && len > 0u) || !range_ok(region, offset, len)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (len == 0u) {
        return HAL_OK;
    }
    pthread_mutex_lock(&g_lock);
    fd = open_region(region);
    if (fd < 0) {
        s = HAL_ERR_IO;
    } else {
        if (pread(fd, data, len, (off_t)offset) != (ssize_t)len) {
            s = HAL_ERR_IO;
        }
        close(fd);
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_flash_write(uint8_t region, uint32_t offset, const void *data, size_t len) {
    int fd;
    uint8_t *old;
    hal_status_t s = HAL_OK;
    if (region >= HAL_FLASH_REGIONS || (data == NULL && len > 0u) || !range_ok(region, offset, len)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (region_read_only(region)) {
        return HAL_ERR_PROTECTED;
    }
    if ((offset % HAL_DUMMY_FLASH_WRITE_BYTES) != 0u || (len % HAL_DUMMY_FLASH_WRITE_BYTES) != 0u) {
        return HAL_ERR_ALIGN;
    }
    if (len == 0u) {
        return HAL_OK;
    }
    old = (uint8_t *)malloc(len);
    if (old == NULL) {
        return HAL_ERR_NO_MEM;
    }
    pthread_mutex_lock(&g_lock);
    fd = open_region(region);
    if (fd < 0) {
        s = HAL_ERR_IO;
    } else {
        if (pread(fd, old, len, (off_t)offset) != (ssize_t)len) {
            s = HAL_ERR_IO;
        } else {
            const uint8_t *src = (const uint8_t *)data;
            bool verified = true;
            for (size_t i = 0; i < len; i++) {
                uint8_t merged = (uint8_t)(old[i] & src[i]);
                if (merged != src[i]) {
                    verified = false;
                }
                old[i] = merged;
            }
            if (pwrite(fd, old, len, (off_t)offset) != (ssize_t)len) {
                s = HAL_ERR_IO;
            } else if (!verified) {
                s = HAL_ERR_IO;
            }
        }
        close(fd);
    }
    pthread_mutex_unlock(&g_lock);
    free(old);
    DUMMY_TRACE("flash", "region %u write %zu bytes at 0x%x: %s", (unsigned)region, len, (unsigned)offset,
                hal_status_str(s));
    return s;
}

hal_status_t hal_flash_erase(uint8_t region, uint32_t offset, size_t len) {
    int fd;
    hal_status_t s = HAL_OK;
    uint8_t blank[FLASH_CHUNK];
    if (region >= HAL_FLASH_REGIONS || !range_ok(region, offset, len)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (region_read_only(region)) {
        return HAL_ERR_PROTECTED;
    }
    if ((offset % HAL_DUMMY_FLASH_ERASE_BYTES) != 0u || (len % HAL_DUMMY_FLASH_ERASE_BYTES) != 0u) {
        return HAL_ERR_ALIGN;
    }
    memset(blank, FLASH_ERASED, sizeof blank);
    pthread_mutex_lock(&g_lock);
    fd = open_region(region);
    if (fd < 0) {
        s = HAL_ERR_IO;
    } else {
        for (size_t done = 0; done < len && s == HAL_OK; done += FLASH_CHUNK) {
            if (pwrite(fd, blank, FLASH_CHUNK, (off_t)(offset + done)) != (ssize_t)FLASH_CHUNK) {
                s = HAL_ERR_IO;
            }
        }
        close(fd);
    }
    pthread_mutex_unlock(&g_lock);
    DUMMY_TRACE("flash", "region %u erase %zu bytes at 0x%x: %s", (unsigned)region, len, (unsigned)offset,
                hal_status_str(s));
    return s;
}

#endif // HAL_ENABLE_FLASH
