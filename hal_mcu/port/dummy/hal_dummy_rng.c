#include "dummy_common.h"
#include "hal_dummy.h"

#include <fcntl.h>
#include <sys/random.h>
#include <unistd.h>

#if HAL_ENABLE_RNG

// Random bytes come from the entropy source of the Linux kernel (getrandom), which is seeded from
// the hardware and environment noise of the host. It is suitable for keys and nonces.

hal_status_t hal_rng_get(void *buf, size_t len) {
    uint8_t *p = (uint8_t *)buf;
    if (buf == NULL && len > 0u) {
        return HAL_ERR_INVALID_ARG;
    }
    while (len > 0u) {
        ssize_t n = getrandom(p, len, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN) {
                return HAL_ERR_BUSY;
            }
            return HAL_ERR_IO;
        }
        p += n;
        len -= (size_t)n;
    }
    return HAL_OK;
}

#endif // HAL_ENABLE_RNG
