#include "field_sequence.h"
#include "field_caption.h"
#include "world.h"
#include <string.h>

extern EventVm *world_test_events(void);
uint32_t field_sequence_test_count, field_sequence_test_fail_line;
#define CHECK(c)                                          \
    do {                                                  \
        ++field_sequence_test_count;                      \
        if (!(c)) {                                       \
            if (!field_sequence_test_fail_line)           \
                field_sequence_test_fail_line = __LINE__; \
            failed++;                                     \
        }                                                 \
    } while (0)

static uint32_t hash(const uint16_t *lines)
{
    uint32_t h = 2166136261u;
    unsigned i;
    for (i = 0; i < FIELD_IRIS_LINES; i++) {
        h = (h ^ (lines[i] & 255)) * 16777619u;
        h = (h ^ (lines[i] >> 8)) * 16777619u;
    }
    return h;
}

static const uint32_t source_caption_hashes[] = {
    0x182bfae3u, 0x74308b0au, 0x73bb40d0u, 0x806be13bu, 0x06a48f14u, 0x6c22feedu, 0xc5950240u,
    0x9af32f84u, 0x92f5594cu, 0x78e06959u, 0x3474dce9u, 0x0edea2d4u, 0x631140b3u, 0xee3b5f68u,
    0x5395e27fu, 0x39e9ce04u, 0x7f202f5cu, 0x37516006u, 0x49c585e2u, 0xeea4807cu, 0x25945247u,
    0x80b59cb8u, 0xff35378bu, 0x9230cd37u, 0x4b03b9dcu, 0x33809962u, 0xc1a56d03u, 0xde91e066u,
    0xdfb22d7fu, 0x27d5557fu, 0xf86cb438u, 0xeb78b61fu, 0x6d68a12fu, 0x136da9f4u, 0x33bbae5du,
    0x5f7d6367u, 0x6775d9fcu, 0xe6a8ee6bu, 0x241ff5cdu, 0xe10e8b3eu, 0x220bccbfu, 0xb1acf59eu,
    0x241ff5cdu, 0xe10e8b3eu, 0x220bccbfu, 0xbd1637dau, 0xe6a8ee6bu};
static const uint32_t source_pulse_hashes[] = {
    0xe73bbbe5u, 0xeac21a29u, 0x3a0133f5u, 0x1ef52465u, 0xca49f629u, 0x34c97d29u, 0x0444b00du,
    0xb942b419u, 0x5e0e3095u, 0xe4a19455u, 0x56a7970du, 0x2959e561u, 0x32609445u, 0x1b7e3401u,
    0xb05208fdu, 0x68b1d3e1u, 0x2b3ed69cu, 0x606c7172u, 0xafd820b8u, 0x797f17c2u, 0x21a37d08u,
    0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x21a37d08u,
    0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x21a37d08u,
    0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x21a37d08u,
    0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x21a37d08u,
    0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x21a37d08u, 0x1cf4187du, 0x59d5665cu, 0xb3a71671u,
    0x34b309ceu, 0x4f03d672u, 0xb44e621au, 0xb90639dau, 0x8b88cee2u, 0x480560c6u, 0x7b65b74au,
    0xcca60eb2u, 0x33fbf42au, 0xe775598eu, 0x3c1c6f72u, 0x7f137e7eu, 0xe544da8eu, 0xa5f0bf16u,
    0xa6cc52bau, 0x2818a8feu};

/* Published phase, BG3 X and the 16 offsets FD:C5E2..C6D7 writes. */
static const int32_t source_bg3_wave[][18] = {
    {1, 0, 0, 2, 4, 5, 6, 5, 4, 2, 0, -2, -4, -5, -6, -5, -4, -2},
    {3, 1, 1, 3, 5, 6, 6, 5, 3, 1, -1, -2, -5, -6, -6, -5, -3, -1},
    {6, 1, 3, 5, 6, 6, 5, 3, 1, -1, -2, -5, -6, -6, -5, -3, -1, 2},
    {9, 5, 4, 5, 6, 5, 4, 2, 0, -2, -3, -4, -5, -4, -3, -1, 1, 2},
    {32, 65535, 0, -2, -3, -4, -5, -4, -3, -1, 1, 3, 5, 6, 7, 6, 5, 3},
    {64, 0, 0, 2, 4, 5, 6, 5, 4, 2, 0, -2, -4, -5, -6, -5, -4, -2},
    {0, 4095, 0, 2, 4, 5, 6, 5, 4, 2, 0, -2, -3, -4, -5, -4, -3, -1},
};

uint32_t field_sequence_run_tests(void)
{
    EventVm *v = world_test_events();
    FieldSequence s;
    uint32_t failed = 0;
    unsigned i, limit, step;
    uint16_t guarded[FIELD_IRIS_LINES + 2], *lines = guarded + 1;

    /* Complete448-byte tables from original C3/00AC..01BC execution in
       mode1, including the half-height mirror and offscreen source rows. */
    static const struct {
        uint8_t x, y, r;
        uint32_t hash;
    } source_mode1[] = {{128, 112, 0, 0x926bfb45u},   {128, 112, 1, 0xea296aa8u},
                        {128, 112, 2, 0xdd48edcbu},   {128, 112, 31, 0x57147b91u},
                        {128, 112, 32, 0x044101cau},  {0, 0, 32, 0x1b602a14u},
                        {255, 223, 32, 0x759949b6u},  {127, 0, 255, 0x6f72c80bu},
                        {255, 255, 255, 0xfd64ea1bu}, {128, 112, 255, 0x08e96391u}};

    field_sequence_test_count = field_sequence_test_fail_line = 0;
    for (i = 0; i < sizeof(source_bg3_wave) / sizeof(source_bg3_wave[0]); i++) {
        const int32_t *row = source_bg3_wave[i];
        int8_t offsets[16];
        field_bg3_wave((uint8_t)row[0], (uint16_t)row[1], offsets);
        for (step = 0; step < 16; step++) {
            CHECK(offsets[step] == row[2 + step]);
        }
    }
    guarded[0] = 0x83ae;
    guarded[FIELD_IRIS_LINES + 1] = 0x149b;
    for (i = 0; i < sizeof(source_mode1) / sizeof(source_mode1[0]); i++) {
        s.kind = FIELD_SEQUENCE_COLOR;
        s.x = source_mode1[i].x;
        s.y = source_mode1[i].y;
        s.radius = source_mode1[i].r;
        field_sequence_build(&s, lines);
        CHECK(hash(lines) == source_mode1[i].hash);
        CHECK(guarded[0] == 0x83ae && guarded[FIELD_IRIS_LINES + 1] == 0x149b);
    }
    for (limit = 0; limit < 256; limit++) {
        uint8_t p[3] = {127, 112, (uint8_t)limit};
        memset(v->system, 0, sizeof(v->system));
        field_sequence_reset(&s);
        CHECK(field_sequence_command(&s, v, 0x97, p));
        CHECK(v->system[0x139] == 4);
        for (step = 0; step <= limit; step++) {
            field_sequence_tick(&s, v);
            CHECK(s.kind == FIELD_SEQUENCE_COLOR && s.x == 127 && s.y == 112);
            CHECK(s.radius == (step < limit ? step : (limit - 1) & 255));
            CHECK(v->system[0x13c] == (uint8_t)(step < limit ? step + 1 : limit));
            CHECK(v->system[0x139] == (step < limit ? 4 : 0));
            CHECK(v->system[0x354] == s.radius && v->system[0xbdb] == 0x20 &&
                  v->system[0xbde] == 0x12);
            CHECK(v->system[EVENT_FIELD_TMW] == 0x17 && v->system[EVENT_FIELD_TSW] == 0x17);
        }
        field_sequence_tick(&s, v);
        CHECK(s.kind == FIELD_SEQUENCE_COLOR); /* Retained aperture. */
        CHECK(field_sequence_command(&s, v, 0x98, 0));
        for (step = limit; step; step--) {
            field_sequence_tick(&s, v);
            CHECK(s.radius == step - 1 && v->system[0x13c] == step - 1);
            CHECK(s.kind == FIELD_SEQUENCE_COLOR && v->system[0x139] == 5);
            CHECK(v->system[EVENT_FIELD_TMW] == 0x17 && v->system[EVENT_FIELD_TSW] == 0x17);
        }
        field_sequence_tick(&s, v);
        CHECK(!s.kind && !v->system[0x139]);
        CHECK(!v->system[0xbdb] && v->system[0xbde] == 2 && !(v->system[0x128] & 0x20));
        CHECK(!v->system[EVENT_FIELD_TMW] && !v->system[EVENT_FIELD_TSW]);
        CHECK(v->system[0x121] == 0xe0 && v->system[0x122] == 0xe0);
    }
    for (i = 0; i < 2; i++) {
        static const CtGbaBg base[] = {
            {{5, 0xff}, 0, 0}, {{1, 0xff}, 1, 0}, {{0, 2}, 2, 0}, {{4, 0xff}, 3, 0}};
        const CtGbaBg *layers;
        int position;
        memset(v->system, 0, sizeof(v->system));
        field_sequence_reset(&s);
        CHECK(field_sequence_command(&s, v, 0x99 + i, 0));
        field_sequence_tick(&s, v);
        CHECK(v->system[0x139] == (i ? 10 : 8));
        CHECK(s.kind == (i ? FIELD_SEQUENCE_BG23 : FIELD_SEQUENCE_BG3));
        CHECK(s.x == 124 && s.y == 6 && s.radius == (i ? 39 : 41));
        CHECK(v->system[0xbd9] == (i ? 0x20 : 0) && v->system[0xbda] == (i ? 2 : 3));
        CHECK(v->system[0xbde] == 0x22 && v->system[0x1d8d] == 0 && v->system[0x1d8e] == 1);
        CHECK(v->system[EVENT_FIELD_TMW] == 0x17 && !v->system[EVENT_FIELD_TSW]);
        layers = field_sequence_layers(base, 4, s.kind);
        CHECK(layers != base && layers[0].source[0] == 5 && layers[0].source[1] == 4 &&
              layers[0].priority == 0);
        CHECK(layers[1].source[0] == 1 && layers[1].priority == 1 && layers[2].source[0] == 0 &&
              layers[2].priority == 2);
        CHECK(layers[3].source[0] == 2 && layers[3].source[1] == 0xff && layers[3].priority == 2);
        CHECK(field_sequence_layers(base, 3, s.kind) == base);
        CHECK(field_sequence_scroll(&s, v, 1, 1, &position) && position == 289);
        CHECK(!field_sequence_scroll(&s, v, 1, 0, &position));
        if (i) {
            CHECK(v->system[EVENT_FIELD_TM] == 4 && v->system[EVENT_FIELD_TS] == 0x13);
            CHECK(field_sequence_scroll(&s, v, 2, 0, &position) && position == 8);
            CHECK(field_sequence_scroll(&s, v, 2, 1, &position) && position == 33);
        } else {
            CHECK(field_sequence_scroll(&s, v, 2, 0, &position) && position == 37);
            CHECK(field_sequence_scroll(&s, v, 2, 1, &position) && position == 481);
        }
        field_sequence_tick(&s, v);
        CHECK(!v->system[0x139] && s.kind);
        v->system[0x139] = 6;
        field_sequence_tick(&s, v);
        CHECK(!s.kind);
        CHECK(field_sequence_layers(base, 4, s.kind) == base);
    }
    memset(v->system, 0, sizeof(v->system));
    v->system[0x139] = 0x65;
    CHECK(!field_sequence_command(&s, v, 0x96, 0));
    CHECK(v->system[0x139] == 0x65);
    CHECK(!field_sequence_command(&s, v, 0x97, 0));
    CHECK(v->system[0x139] == 0x65);
    {
        static const CtGbaBg base[] = {
            {{1, 3}, 1, 0}, {{0, 0xff}, 2, 0}, {{2, 0xff}, 2, 0}, {{4, 0xff}, 3, 0}};
        const CtGbaBg *copy = field_sequence_layers(base, 4, FIELD_SEQUENCE_BG1);
        unsigned pulse = 0;
        CHECK(copy != base && copy[0].source[0] == 1 && copy[0].source[1] == 0xff &&
              copy[1].source[0] == 0);
        CHECK(copy[2].source[0] == 2 && copy[2].pad == FIELD_SEQUENCE_BG1_COPY &&
              copy[2].priority == 2);
        CHECK(copy[3].source[0] == 3 && copy[3].pad == FIELD_SEQUENCE_BG1_COPY &&
              copy[3].priority == 1);
        memset(v->system, 0, sizeof(v->system));
        field_sequence_reset(&s);
        v->system[0x139] = 12;
        v->system[0xbd7] = 0x17;
        v->system[0x1d7f] = 0x68;
        CHECK(field_sequence_command(&s, v, 0x9e, 0));
        for (step = 1; step <= 106; step++) {
            field_sequence_tick(&s, v);
            CHECK(field_sequence_blocking(v) == (step < 106));
            CHECK(v->system[0xbd7] == 0x17 && v->system[EVENT_FIELD_TM] == 0x13);
            CHECK(v->system[EVENT_FIELD_TMW] == (step < 106 ? 0x11 : 0));
            CHECK(v->system[EVENT_FIELD_TSW] == (step < 106 ? 0x68 : 0));
            CHECK(v->system[0x1dfb] == (step < 106 ? step : 105));
            if (s.kind == FIELD_SEQUENCE_BG1) {
                CHECK(pulse < 72);
                field_sequence_build(&s, lines);
                CHECK(hash(lines) == source_pulse_hashes[pulse]);
                ++pulse;
            }
        }
        CHECK(pulse == 72 && v->system[0x139] == 13 && !s.kind && !v->system[0xbd9]);
        CHECK(v->system[0x13c] == 1 && !(v->system[0x128] & 32));
        CHECK(s.stage == FIELD_SEQUENCE_PULSE_RESTORE);
        field_sequence_tick(&s, v);
        CHECK(!s.stage && v->system[0x139] == 13 && v->system[0x1dfb] == 105);
    }
    {
        /* The completed world suite's map arena is scratch now; reusing it
           avoids a second permanent caption plane in the ARM test ROM. */
        FieldCaption *caption = (FieldCaption *)(void *)((WorldState *)(void *)v)->tiles;
        uint8_t p[2] = {0, 0};
        unsigned record;
        uint32_t digest;
        for (record = 0; record < FIELD_CAPTION_RECORDS; record++) {
            field_caption_reset(caption);
            memset(v->system, 0, sizeof(v->system));
            p[0] = (uint8_t)record;
            CHECK(field_caption_command(v, 0x29, p) == 1);
            CHECK(field_caption_command(v, 0x32, p) == 2);
            for (step = 0; (v->system[0x154] & 16) && step < 64; step++) {
                field_caption_tick(caption, v);
            }
            CHECK(step < 64);
            digest = 2166136261u;
            for (i = 0; i < FIELD_CAPTION_TILES; i++) {
                digest = (digest ^ caption->tiles[i]) * 16777619u;
            }
            CHECK(digest == source_caption_hashes[record]);
        }
        {
            /* Every record set in the menu font, against test_field_caption_rom.py's model. */
            enum { COMPOSED_CAPTIONS_DIGEST = 0xb78f5d0au, VIEW_ROWS = FIELD_CAPTION_VIEW_ROWS };

            uint16_t *map = (uint16_t *)(void *)(caption + 1);
            uint32_t *tiles = (uint32_t *)(void *)(map + FIELD_CAPTION_TILES);
            digest = 2166136261u;
            for (record = 0; record < FIELD_CAPTION_RECORDS; record++) {
                FieldCaptionTiles set;
                field_caption_reset(caption);
                memset(v->system, 0, sizeof(v->system));
                p[0] = (uint8_t)record;
                field_caption_command(v, 0x29, p);
                field_caption_command(v, 0x32, p);
                for (step = 0; (v->system[0x154] & 16) && step < 64; step++) {
                    field_caption_tick(caption, v);
                }
                memset(map, 0, FIELD_CAPTION_TILES * sizeof(*map));
                memset(tiles, 0, FIELD_CAPTION_TILE_WORDS * sizeof(*tiles));
                field_caption_tiles_begin(&set, tiles);
                for (i = 0; i < VIEW_ROWS; i++) {
                    field_caption_compose(caption, i, map, &set);
                }
                CHECK(set.count > 1 && set.count < FIELD_CAPTION_VIDEO_TILES);
                for (i = 0; i < FIELD_CAPTION_TILES; i++) {
                    digest = (digest ^ map[i]) * 16777619u;
                }
                for (i = 0; i < set.count * FIELD_CAPTION_TILE_WORDS * 4; i++) {
                    digest = (digest ^ ((uint8_t *)tiles)[i]) * 16777619u;
                }
            }
            CHECK(digest == COMPOSED_CAPTIONS_DIGEST);
        }
        p[0] = 47;
        CHECK(!field_caption_command(v, 0x29, p));
        memset(v->system, 0, sizeof(v->system));
        memset(caption->tiles, 17, sizeof(caption->tiles));
        CHECK(field_caption_command(v, 0x2a, p) == 2 && field_caption_command(v, 0x2b, p) == 2);
        field_caption_tick(caption, v);
        CHECK(!caption->tiles[0] && caption->tiles[1024] == 17 && v->system[0x146] == 16);
        field_caption_tick(caption, v);
        CHECK(!caption->tiles[1024] && !v->system[0x146]);
        p[0] = 255;
        p[1] = 32;
        CHECK(field_caption_command(v, 0x2c, p) == 2);
        CHECK(v->system[0x1d8f] == 248 && v->system[0x1d90] == 7 && v->system[0x1d91] == 0 &&
              v->system[0x1d92] == 1);
    }
    return failed;
}
