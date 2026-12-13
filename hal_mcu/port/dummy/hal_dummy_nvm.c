#include "dummy_common.h"
#include "hal_dummy.h"

#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#if HAL_ENABLE_NVM

// Non-volatile key-value storage on the host file system. The layout is
//   <data dir>/nvm/<namespace>/<key>
// where each file holds one type byte ('U' for a 32-bit integer, 'B' for a blob) followed by the
// value (four bytes, little endian, for an integer). Writes go to a temporary file that is flushed
// and renamed, so a value is never half written. Namespaces and keys are limited to
// HAL_NVM_KEY_MAX characters from [A-Za-z0-9_.-] and cannot start with a dot.

#define NVM_DEFAULT_NS "default"
#define NVM_BLOB_MAX   (1024u * 1024u)
#define NVM_TYPE_U32   'U'
#define NVM_TYPE_BLOB  'B'

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static bool g_init;
static char g_root[480];

static bool name_ok(const char *s) {
    size_t n = strlen(s);
    if (n == 0u || n > (size_t)HAL_NVM_KEY_MAX || s[0] == '.') {
        return false;
    }
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '.' ||
                  c == '-';
        if (!ok) {
            return false;
        }
    }
    return true;
}

static const char *ns_of(const char *ns) {
    return (ns == NULL || ns[0] == '\0') ? NVM_DEFAULT_NS : ns;
}

// Builds "<root>/<ns>[/<key>]"; returns false for invalid names or a path that does not fit.
static bool make_path(char *out, size_t size, const char *ns, const char *key) {
    int n;
    ns = ns_of(ns);
    if (!name_ok(ns) || (key != NULL && !name_ok(key))) {
        return false;
    }
    if (key != NULL) {
        n = snprintf(out, size, "%s/%s/%s", g_root, ns, key);
    } else {
        n = snprintf(out, size, "%s/%s", g_root, ns);
    }
    return n > 0 && (size_t)n < size;
}

hal_status_t hal_nvm_init(void) {
    const char *dir = dummy_data_dir();
    struct stat st;
    char path[512];
    hal_status_t s = HAL_OK;
    if (dir == NULL) {
        return HAL_ERR_IO;
    }
    pthread_mutex_lock(&g_lock);
    snprintf(g_root, sizeof g_root, "%s/nvm", dir);
    // A file in the place of the storage directory is damaged storage: it is formatted away.
    if (stat(g_root, &st) == 0 && !S_ISDIR(st.st_mode)) {
        unlink(g_root);
    }
    if (dummy_mkdir_p(g_root) != 0) {
        s = HAL_ERR_IO;
    } else {
        snprintf(path, sizeof path, "%s/%s", g_root, NVM_DEFAULT_NS);
        if (dummy_mkdir_p(path) != 0) {
            s = HAL_ERR_IO;
        } else {
            g_init = true;
        }
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

// Writes a typed value atomically. The lock must be held.
static hal_status_t store(const char *ns, const char *key, char type, const void *data, size_t len) {
    char path[512];
    char tmp[560];
    int fd;
    bool ok;
    if (!make_path(path, sizeof path, ns, key)) {
        return HAL_ERR_INVALID_ARG;
    }
    {
        char dir[512];
        make_path(dir, sizeof dir, ns, NULL);
        if (dummy_mkdir_p(dir) != 0) {
            return HAL_ERR_IO;
        }
    }
    snprintf(tmp, sizeof tmp, "%s~", path);
    fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
    if (fd < 0) {
        return HAL_ERR_IO;
    }
    ok = write(fd, &type, 1) == 1 && (len == 0u || write(fd, data, len) == (ssize_t)len) && fsync(fd) == 0;
    close(fd);
    if (!ok || rename(tmp, path) != 0) {
        unlink(tmp);
        return HAL_ERR_IO;
    }
    return HAL_OK;
}

// Reads a value; allocates the payload. The lock must be held.
static hal_status_t load(const char *ns, const char *key, char expect, uint8_t **payload, size_t *len) {
    char path[512];
    struct stat st;
    int fd;
    uint8_t *buf;
    char type;
    if (!make_path(path, sizeof path, ns, key)) {
        return HAL_ERR_INVALID_ARG;
    }
    fd = open(path, O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        return (errno == ENOENT) ? HAL_ERR_NOT_FOUND : HAL_ERR_IO;
    }
    if (fstat(fd, &st) != 0 || st.st_size < 1 || read(fd, &type, 1) != 1) {
        close(fd);
        return HAL_ERR_IO;
    }
    if (type != expect) {
        close(fd);
        return HAL_ERR_INVALID_STATE;
    }
    *len = (size_t)st.st_size - 1u;
    buf = (uint8_t *)malloc(*len + 1u);
    if (buf == NULL) {
        close(fd);
        return HAL_ERR_NO_MEM;
    }
    if (*len > 0u && read(fd, buf, *len) != (ssize_t)*len) {
        free(buf);
        close(fd);
        return HAL_ERR_IO;
    }
    close(fd);
    *payload = buf;
    return HAL_OK;
}

hal_status_t hal_nvm_erase(const char *ns, const char *key) {
    char path[512];
    hal_status_t s = HAL_OK;
    if (key == NULL || !make_path(path, sizeof path, ns, key)) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        s = HAL_ERR_INVALID_STATE;
    } else if (unlink(path) != 0) {
        s = (errno == ENOENT) ? HAL_ERR_NOT_FOUND : HAL_ERR_IO;
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_nvm_erase_all(const char *ns) {
    char path[512];
    DIR *d;
    struct dirent *e;
    hal_status_t s = HAL_OK;
    if (!make_path(path, sizeof path, ns, NULL)) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    if (!g_init) {
        pthread_mutex_unlock(&g_lock);
        return HAL_ERR_INVALID_STATE;
    }
    d = opendir(path);
    if (d != NULL) {
        while ((e = readdir(d)) != NULL) {
            char file[1100];
            if (e->d_name[0] == '.') {
                continue;
            }
            snprintf(file, sizeof file, "%s/%s", path, e->d_name);
            if (unlink(file) != 0) {
                s = HAL_ERR_IO;
            }
        }
        closedir(d);
    }
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_nvm_set_u32(const char *ns, const char *key, uint32_t value) {
    uint8_t b[4];
    hal_status_t s;
    if (key == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    b[0] = (uint8_t)value;
    b[1] = (uint8_t)(value >> 8);
    b[2] = (uint8_t)(value >> 16);
    b[3] = (uint8_t)(value >> 24);
    pthread_mutex_lock(&g_lock);
    s = g_init ? store(ns, key, NVM_TYPE_U32, b, sizeof b) : HAL_ERR_INVALID_STATE;
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_nvm_get_u32(const char *ns, const char *key, uint32_t *value) {
    uint8_t *p = NULL;
    size_t n = 0;
    hal_status_t s;
    if (key == NULL || value == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    s = g_init ? load(ns, key, NVM_TYPE_U32, &p, &n) : HAL_ERR_INVALID_STATE;
    pthread_mutex_unlock(&g_lock);
    if (s == HAL_OK) {
        if (n == 4u) {
            *value = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
        } else {
            s = HAL_ERR_IO;
        }
        free(p);
    }
    return s;
}

hal_status_t hal_nvm_set_blob(const char *ns, const char *key, const void *data, size_t len) {
    hal_status_t s;
    if (key == NULL || (data == NULL && len > 0u)) {
        return HAL_ERR_INVALID_ARG;
    }
    if (len > NVM_BLOB_MAX) {
        return HAL_ERR_NO_MEM;
    }
    pthread_mutex_lock(&g_lock);
    s = g_init ? store(ns, key, NVM_TYPE_BLOB, data, len) : HAL_ERR_INVALID_STATE;
    pthread_mutex_unlock(&g_lock);
    return s;
}

hal_status_t hal_nvm_get_blob(const char *ns, const char *key, void *data, size_t *len) {
    uint8_t *p = NULL;
    size_t n = 0;
    hal_status_t s;
    if (key == NULL || len == NULL) {
        return HAL_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_lock);
    s = g_init ? load(ns, key, NVM_TYPE_BLOB, &p, &n) : HAL_ERR_INVALID_STATE;
    pthread_mutex_unlock(&g_lock);
    if (s != HAL_OK) {
        return s;
    }
    if (data == NULL) {
        *len = n;
    } else if (*len < n) {
        *len = n;
        s = HAL_ERR_OVERFLOW;
    } else {
        memcpy(data, p, n);
        *len = n;
    }
    free(p);
    return s;
}

hal_status_t hal_nvm_commit(void) {
    // Every write is flushed before it returns, so there is nothing cached to commit.
    return g_init ? HAL_OK : HAL_ERR_INVALID_STATE;
}

#endif // HAL_ENABLE_NVM
