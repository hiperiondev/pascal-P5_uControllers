#include "test_util.h"

// The bit operations of hal_mcu.h are static inline helpers without hardware. Each one is compared, for edge values
// and for a pseudo-random sequence, with a reference that works one bit at a time, so that no result depends on a
// shift of 32 or more or on the sign of a signed shift.

static uint32_t ref_bit(uint32_t v, uint32_t i) {
    return (i < 32u) ? ((v >> i) & 1u) : 0u;
}

static uint32_t ref_shl(uint32_t v, uint32_t n) {
    uint32_t r = 0;
    for (uint32_t i = 0; i < 32u; i++)
        if (i >= n && n < 32u)
            r |= ref_bit(v, i - n) << i;
    return r;
}

static uint32_t ref_shr(uint32_t v, uint32_t n) {
    uint32_t r = 0;
    for (uint32_t i = 0; i < 32u; i++)
        if (n < 32u && i + n < 32u)
            r |= ref_bit(v, i + n) << i;
    return r;
}

static uint32_t ref_sar(uint32_t v, uint32_t n) {
    uint32_t r = 0;
    for (uint32_t i = 0; i < 32u; i++) {
        uint32_t src = (n >= 32u || i + n > 31u) ? 31u : i + n;
        r |= ref_bit(v, src) << i;
    }
    return r;
}

static uint32_t ref_rol(uint32_t v, uint32_t n) {
    uint32_t r = 0;
    for (uint32_t i = 0; i < 32u; i++)
        r |= ref_bit(v, (i + 32u - (n % 32u)) % 32u) << i;
    return r;
}

static uint32_t ref_ror(uint32_t v, uint32_t n) {
    uint32_t r = 0;
    for (uint32_t i = 0; i < 32u; i++)
        r |= ref_bit(v, (i + (n % 32u)) % 32u) << i;
    return r;
}

static uint32_t ref_extract(uint32_t v, uint32_t pos, uint32_t width) {
    uint32_t r = 0;
    for (uint32_t k = 0; k < width && pos + k < 32u && pos < 32u; k++)
        r |= ref_bit(v, pos + k) << k;
    return r;
}

static uint32_t ref_insert(uint32_t v, uint32_t field, uint32_t pos, uint32_t width) {
    for (uint32_t k = 0; k < width && pos < 32u && pos + k < 32u; k++) {
        uint32_t bit = pos + k;
        v = (v & ~(1u << bit)) | (ref_bit(field, k) << bit);
    }
    return v;
}

static uint32_t ref_count(uint32_t v) {
    uint32_t n = 0;
    for (uint32_t i = 0; i < 32u; i++)
        n += ref_bit(v, i);
    return n;
}

static void check_value(uint32_t v, uint32_t w) {
    static const uint32_t counts[] = {0u,  1u,  7u,  8u,  15u,  16u,         31u,
                                      32u, 33u, 63u, 64u, 100u, 0x80000000u, 0xFFFFFFFFu};
    CHECK(hal_bit_and(v, w) == (v & w));
    CHECK(hal_bit_or(v, w) == (v | w));
    CHECK(hal_bit_xor(v, w) == (v ^ w));
    CHECK(hal_bit_not(v) == (uint32_t)~v);
    CHECK(hal_bit_count(v) == ref_count(v));
    for (size_t k = 0; k < sizeof counts / sizeof counts[0]; k++) {
        uint32_t n = counts[k];
        CHECK(hal_bit_shl(v, n) == ref_shl(v, n));
        CHECK(hal_bit_shr(v, n) == ref_shr(v, n));
        CHECK(hal_bit_sar(v, n) == ref_sar(v, n));
        CHECK(hal_bit_rol(v, n) == ref_rol(v, n));
        CHECK(hal_bit_ror(v, n) == ref_ror(v, n));
        CHECK(hal_bit_test(v, n) == (ref_bit(v, n) != 0u));
        CHECK(hal_bit_set(v, n) == (n < 32u ? (v | (1u << n)) : v));
        CHECK(hal_bit_clear(v, n) == (n < 32u ? (v & ~(1u << n)) : v));
        CHECK(hal_bit_toggle(v, n) == (n < 32u ? (v ^ (1u << n)) : v));
        for (size_t m = 0; m < sizeof counts / sizeof counts[0]; m++) {
            uint32_t width = counts[m];
            CHECK(hal_bit_extract(v, n, width) == ref_extract(v, n, width));
            CHECK(hal_bit_insert(v, w, n, width) == ref_insert(v, w, n, width));
        }
    }
}

int main(void) {
    static const uint32_t edge[] = {0u,          1u,          0x80000000u, 0xFFFFFFFFu,
                                    0x12345678u, 0x55555555u, 0xAAAAAAAAu, 0x7FFFFFFFu};
    uint32_t seed = 12345u;

    TEST_SECTION("bit: edge values");
    for (size_t i = 0; i < sizeof edge / sizeof edge[0]; i++)
        for (size_t j = 0; j < sizeof edge / sizeof edge[0]; j++)
            check_value(edge[i], edge[j]);

    TEST_SECTION("bit: pseudo-random values");
    for (int i = 0; i < 200; i++) {
        seed = seed * 1664525u + 1013904223u;
        uint32_t v = seed;
        seed = seed * 1664525u + 1013904223u;
        check_value(v, seed);
    }

    TEST_SECTION("bit: known results");
    CHECK(hal_bit_sar(0x80000000u, 31u) == 0xFFFFFFFFu);
    CHECK(hal_bit_sar(0x40000000u, 31u) == 0u);
    CHECK(hal_bit_rol(0x80000001u, 1u) == 3u);
    CHECK(hal_bit_ror(3u, 1u) == 0x80000001u);
    CHECK(hal_bit_extract(0xABCD1234u, 16u, 8u) == 0xCDu);
    CHECK(hal_bit_insert(0xFFFFFFFFu, 0u, 8u, 8u) == 0xFFFF00FFu);
    CHECK(hal_bit_count(0xF0F0F0F0u) == 16u);
    return test_finish();
}
