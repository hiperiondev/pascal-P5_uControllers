#ifndef TEST_UTIL_H
#define TEST_UTIL_H

#include "dummy_common.h"
#include "hal_dummy.h"

#include <stdio.h>
#include <stdlib.h>

// Minimal check framework for the dummy port tests: every failed check is printed and counted; the
// program ends with a non-zero status if any check failed.

static int g_checks;
static int g_failures;

#define CHECK(cond)                                                                                                    \
    do {                                                                                                               \
        g_checks++;                                                                                                    \
        if (!(cond)) {                                                                                                 \
            g_failures++;                                                                                              \
            printf("  FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                                                   \
        }                                                                                                              \
    } while (0)

#define CHECK_OK(expr)                                                                                                 \
    do {                                                                                                               \
        hal_status_t st_ = (expr);                                                                                     \
        g_checks++;                                                                                                    \
        if (st_ != HAL_OK) {                                                                                           \
            g_failures++;                                                                                              \
            printf("  FAIL %s:%d: %s returned %s\n", __FILE__, __LINE__, #expr, hal_status_str(st_));                  \
        }                                                                                                              \
    } while (0)

#define CHECK_ST(expr, want)                                                                                           \
    do {                                                                                                               \
        hal_status_t st_ = (expr);                                                                                     \
        g_checks++;                                                                                                    \
        if (st_ != (want)) {                                                                                           \
            g_failures++;                                                                                              \
            printf("  FAIL %s:%d: %s returned %s, expected %s\n", __FILE__, __LINE__, #expr, hal_status_str(st_),      \
                   hal_status_str(want));                                                                              \
        }                                                                                                              \
    } while (0)

#define TEST_SECTION(name) printf(" - %s\n", name)

static int test_finish(void) {
    printf("%d checks, %d failures\n", g_checks, g_failures);
    return (g_failures == 0) ? 0 : 1;
}

#endif // TEST_UTIL_H
