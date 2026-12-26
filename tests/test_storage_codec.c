#include "platform.h"
#include "storage_codec.h"
#include <string.h>
#define CHECK(value)                               \
    do {                                           \
        ++g_debug[20];                             \
        if (!(value)) {                            \
            ++g_debug[14];                         \
            if (!g_debug[21])                      \
                g_debug[21] = 0x10000u + __LINE__; \
        }                                          \
    } while (0)

void storage_boundary_tests(uint8_t *scratch)
{
    static const uint8_t lz[] = {0x1c, 'a', 1, 0, 0x50, 'b', 'c', 'd', 'e', 'f'};
    static const uint8_t bad_offset[] = {0, 0, 0};
    static const uint8_t bad_length[] = {0xf0, 255, 255, 0};
    static const uint8_t raw[] = {1, 3, 0, 252, 255, 'a', 'b', 'c'};
    static const uint8_t bad_raw[] = {1, 3, 0, 0, 0, 'a', 'b', 'c'};
    static const uint8_t bad_deflate[] = {7};
    static const uint8_t history_match[] = {15, 20, 0, 5, 0x50, 1, 2, 3, 4, 5};
    static const uint16_t word_match[] = {1, 0xf013};
    static const uint16_t word_overlap[] = {1, 0xf001};
    static const uint16_t bad_word[] = {1, 0xffff};
    uint8_t *out = scratch + 16384;
    uint32_t *history = (uint32_t *)(void *)scratch, *words = (uint32_t *)(void *)out;
    unsigned i;
    out[64] = 0xa5;
    CHECK(ct_storage_decode(out, 22, lz, sizeof lz, 0, 0, 0));
    for (i = 0; i < 17; i++) {
        CHECK(out[i] == 'a');
    }
    for (i = 0; i < 5; i++) {
        CHECK(out[17 + i] == "bcdef"[i]);
    }
    CHECK(!ct_storage_decode(out, 16, bad_offset, sizeof bad_offset, 0, 0, 0));
    CHECK(!ct_storage_decode(out, 16, bad_length, sizeof bad_length, 0, 0, 0));
    CHECK(!ct_storage_decode(out, 22, lz, sizeof lz - 1, 0, 0, 0));
    CHECK(ct_storage_inflate(out, 3, raw, sizeof raw));
    for (i = 0; i < 3; i++) {
        CHECK(out[i] == "abc"[i]);
    }
    CHECK(!ct_storage_inflate(out, 3, raw, sizeof raw - 1));
    CHECK(!ct_storage_inflate(out, 3, bad_raw, sizeof bad_raw));
    CHECK(!ct_storage_inflate(out, 3, bad_deflate, sizeof bad_deflate));
    for (i = 0; i < 16384; i++) {
        scratch[i] = (uint8_t)i;
    }
    CHECK(ct_storage_decode(out, 29, history_match, sizeof history_match, scratch, 3, 16384));
    for (i = 0; i < 24; i++) {
        CHECK(out[i] == (uint8_t)((3 - 20 + i % 20) & 16383));
    }
    for (i = 0; i < 5; i++) {
        CHECK(out[24 + i] == i + 1);
    }
    CHECK(!ct_storage_decode(out, 29, history_match, sizeof history_match, scratch, 3, 10));
    platform_frame_bank(PLATFORM_BANK_RECORDED);
    for (i = 0; i < 4096; i++) {
        history[i] = 0x12340000u + i;
    }
    CHECK(ct_storage_word_decode(words, 16, word_match, 2, history, 3, 4096));
    for (i = 0; i < 16; i++) {
        CHECK(words[i] == history[(3 - 20 + i) & 4095]);
    }
    CHECK(!ct_storage_word_decode(words, 16, bad_word, 2, history, 3, 16));
    CHECK(!ct_storage_word_decode(words, 16, word_match, 1, history, 3, 4096));
    CHECK(ct_storage_word_decode(words, 16, word_overlap, 2, history, 1, 4096));
    for (i = 0; i < 16; ++i) {
        CHECK(words[i] == history[(4095 + (i & 1)) & 4095]);
    }
    CHECK(out[64] == 0xa5);
}
