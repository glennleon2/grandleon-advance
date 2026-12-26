#include "field_iris.h"
#include "event_vm.h"
#include "world_light.h"

uint32_t iris_test_count, iris_test_fail_line;
#define CHECK(c)                                \
    do {                                        \
        iris_test_count++;                      \
        if (!(c)) {                             \
            if (!iris_test_fail_line)           \
                iris_test_fail_line = __LINE__; \
            failed++;                           \
        }                                       \
    } while (0)

static uint32_t signature(const uint16_t *lines)
{
    uint32_t h = 2166136261u;
    unsigned i;
    for (i = 0; i < FIELD_IRIS_LINES; i++) {
        h = (h ^ (lines[i] & 255u)) * 16777619u;
        h = (h ^ (lines[i] >> 8)) * 16777619u;
    }
    return h;
}

/* The overworld story scenes' lights against the original's window tables, read
   from SNES9x WRAM (the table HDMA channel 1 or 2 plays) on lines 32-191. */
static uint32_t light_failures(uint16_t rows[FIELD_IRIS_LINES])
{
    enum { FIRST_LINE = 32, END_LINE = 192 };

    static uint16_t circle[FIELD_IRIS_LINES];

    static const struct {
        WorldLight light;
        uint32_t hash;
    } tables[] = {{{WORLD_LIGHT_DISC, 19, 128, 112, 0}, 0x3362f82du},
                  {{WORLD_LIGHT_DISC, 5, 128, 192, 0}, 0x5f71fb23u},
                  {{WORLD_LIGHT_DOME, 48, 128, 128, 0}, 0x501c2b8eu},
                  {{WORLD_LIGHT_DOME, 127, 128, 128, 0}, 0x854e8030u},
                  {{WORLD_LIGHT_OVAL, 48, 128, 136, 0}, 0xb3da27a3u},
                  {{WORLD_LIGHT_BEAM, 5, 100, 128, 96}, 0x7da1c5f7u},
                  {{WORLD_LIGHT_BEAM, 1, 128, 0, 112}, 0xed3f7445u}};

    uint32_t failed = 0;
    unsigned i, line;

    for (i = 0; i < sizeof(tables) / sizeof(tables[0]); i++) {
        const WorldLight *light = &tables[i].light;
        uint32_t hash = 2166136261u;

        world_light_circle((uint8_t)light->x, light->radius, circle);
        world_light_rows(light, rows, circle);
        for (line = FIRST_LINE; line < END_LINE; line++) {
            unsigned empty = (rows[line] & 0xFFu) > rows[line] >> 8;
            hash = (hash ^ (empty ? WORLD_LIGHT_EMPTY : rows[line])) * 16777619u;
        }
        CHECK(hash == tables[i].hash);
    }
    /* C6:E170's ramp and C6:E072's, at the lines where each changes. */
    CHECK(world_light_level(WORLD_LEVELS_FOOT, 112, 111) == 31);
    CHECK(world_light_level(WORLD_LEVELS_FOOT, 112, 112) == 16);
    CHECK(world_light_level(WORLD_LEVELS_FOOT, 112, 128) == 8);
    CHECK(world_light_level(WORLD_LEVELS_FOOT, 112, 160) == 0);
    CHECK(world_light_level(WORLD_LEVELS_SHADE, 0, 223) == 31);
    CHECK(world_light_level(WORLD_LEVELS_SHADE, 8, 216) == 30);
    CHECK(world_light_level(WORLD_LEVELS_SHADE, 240, 223) == 1);
    CHECK(world_light_level(WORLD_LEVELS_SHADE, 248, 223) == 0);
    return failed;
}

uint32_t iris_run_tests(void)
{
    uint32_t failed = 0;
    unsigned i, r;
    uint16_t guarded[FIELD_IRIS_LINES + 2], *lines = guarded + 1;

    /* Each full448-byte table comes from unmodified SNES9x WRAM, using
       the last C3/0077 destination at0356 (not the already-flipped0153).
       Both opening and closing checkpoints agree for radius31. */
    static const struct {
        uint8_t radius;
        uint32_t hash;
    } original[] = {{0, 0x926bfb45u},  {1, 0xe115ce8du},  {7, 0x4c41e141u},  {8, 0xc5a35e05u},
                    {15, 0xc2621259u}, {16, 0x33e4c3fdu}, {30, 0xc30f1e75u}, {31, 0xfdf55745u}};

    /* Independent instruction execution of the original C3/00AC..01BC,
       including its MVN fills, also matches all eight live WRAM fixtures.
       These extra cases exercise32px and clipping absent from that route. */
    static const struct {
        uint8_t x, y, radius;
        uint32_t hash;
    } original_leaf[] = {
        {135, 55, 32, 0x2bac1359u},  {0, 0, 16, 0xc525a751u},      {255, 0, 32, 0x061fe372u},
        {0, 223, 32, 0x2953a986u},   {255, 255, 255, 0xfd64ea1bu}, {127, 0, 32, 0x39596ca8u},
        {0, 55, 32, 0x6dbbdc65u},    {255, 55, 32, 0x6072c311u},   {135, 33, 32, 0x61b776e6u},
        {135, 191, 32, 0x59ee5216u}, {255, 255, 254, 0x8698f446u}};

    iris_test_count = iris_test_fail_line = 0;
    guarded[0] = 0x91c3;
    guarded[FIELD_IRIS_LINES + 1] = 0x73a5;
    for (i = 0; i < sizeof(original) / sizeof(original[0]); i++) {
        field_iris_build(lines, 135, 55, original[i].radius);
        CHECK(signature(lines) == original[i].hash);
        CHECK(guarded[0] == 0x91c3 && guarded[FIELD_IRIS_LINES + 1] == 0x73a5);
    }
    field_iris_build(lines, 135, 55, 31);
    CHECK(lines[55] == 0xa668u);
    CHECK(lines[72] == 0xa16du);
    CHECK(lines[23] == 0x0001u && lines[86] == 0x0001u);
    for (i = 0; i < sizeof(original_leaf) / sizeof(original_leaf[0]); i++) {
        field_iris_build(lines, original_leaf[i].x, original_leaf[i].y, original_leaf[i].radius);
        CHECK(signature(lines) == original_leaf[i].hash);
    }
    /* Radius/centres are bytes in the original interpreter. Exercise the
       whole range at the four corners without an emulated64KiB scratch. */
    for (r = 0; r < 256; r++) {
        for (i = 0; i < 4; i++) {
            field_iris_build(lines, (uint8_t)((i & 1) ? 255 : 0), (uint8_t)((i & 2) ? 255 : 0),
                             (uint8_t)r);
            CHECK(guarded[0] == 0x91c3 && guarded[FIELD_IRIS_LINES + 1] == 0x73a5);
        }
    }
    field_iris_build(lines, 0, 0, 16);
    CHECK((lines[0] & 255u) == 0);
    CHECK((lines[0] >> 8) <= 16);
    CHECK(lines[16] == 0x0001u);
    field_iris_build(lines, 255, 255, 1);
    CHECK(signature(lines) == 0x926bfb45u);
    {
        /* Complete224-line hashes from C3/0EFA's original instructions,
           including both windings and the all-flat shifted-fill case. */
        static const struct {
            uint8_t xy[8];
            uint32_t hash;
        } quads[] = {{{20, 20, 20, 180, 200, 180, 200, 20}, 0xcdb76118u},
                     {{20, 20, 200, 20, 200, 180, 20, 180}, 0x7cb74d60u},
                     {{128, 0, 0, 112, 128, 223, 255, 112}, 0x58d1888au},
                     {{0, 0, 0, 223, 255, 223, 255, 0}, 0x494719b5u},
                     {{50, 50, 50, 50, 50, 50, 50, 50}, 0x8474fc45u},
                     {{72, 80, 80, 80, 251, 126, 251, 126}, 0x6857ef15u},
                     {{255, 255, 0, 200, 50, 0, 200, 5}, 0x926bfb45u},
                     {{5, 30, 40, 210, 180, 190, 220, 5}, 0x28a77966u}};

        for (i = 0; i < sizeof(quads) / sizeof(quads[0]); i++) {
            field_quad_build(lines, quads[i].xy);
            CHECK(signature(lines) == quads[i].hash);
            CHECK(guarded[0] == 0x91c3 && guarded[FIELD_IRIS_LINES + 1] == 0x73a5);
        }
    }
    {
        /* The USA ROM's two output pages and accumulator agree on each
           of these visits. See tools/checks/test_field_wipe_rom.py. */
        static const struct {
            uint8_t kind, seed[31];
            uint32_t hash;
        } wipes[] = {{0,
                      {191, 152, 82, 113, 3,   35,  100, 226, 150, 72, 174, 120, 20,  249, 15, 57,
                       147, 68,  91, 203, 183, 137, 53,  60,  152, 71, 170, 111, 184, 139, 51},
                      0x496dbbd7u},
                     {1,
                      {195, 163, 101, 149, 65, 154, 76,  176, 52, 128, 26,  72,  172, 40,  105, 234,
                       239, 246, 195, 159, 85, 191, 151, 249, 11, 42,  115, 254, 213, 191, 151},
                      0x3bedf9ecu},
                     {3,
                      {188, 148, 65,  84,  192, 147, 63,  150, 253, 14, 60,  141, 53,  58, 148, 65,
                       153, 74,  100, 223, 217, 204, 178, 52,  132, 34, 100, 219, 136, 37, 99},
                      0x842be9f7u},
                     {2,
                      {198, 172, 123, 194, 162, 91,  210, 192, 91, 204, 186, 144, 62,  75, 180, 126,
                       23,  73,  103, 228, 227, 225, 223, 145, 67, 161, 93,  212, 125, 23, 73},
                      0x9c39f8a8u}};

        for (i = 0; i < 4; i++) {
            uint8_t edges[FIELD_IRIS_LINES];
            unsigned kind = wipes[i].kind, closing = i & 1, previous = kind < 2 ? 0 : 240 * 160;
            uint32_t hash = 2166136261u;
            for (unsigned y = 0; y < FIELD_IRIS_LINES; y++) {
                edges[y] = (uint8_t)(closing ? 255 : 0);
            }
            for (unsigned step = 0; step <= 31; step++) {
                unsigned visible = 0;
                if (step) {
                    field_wipe_step(edges, (int)closing, wipes[i].seed[step - 1],
                                    event_random_table);
                    for (unsigned y = 0; y < FIELD_IRIS_LINES; y++) {
                        hash = (hash ^ edges[y]) * 16777619u;
                    }
                }
                field_wipe_build(lines, edges, kind);
                CHECK(lines[160] == 0);
                for (unsigned y = 0; y < 160; y++) {
                    unsigned left = lines[y] >> 8, right = lines[y] & 255;
                    CHECK(left <= right && right <= 240);
                    visible += right - left;
                }
                CHECK(kind < 2 ? visible >= previous : visible <= previous);
                if (step == 0) {
                    CHECK(visible == (kind < 2 ? 0u : 240u * 160));
                }
                if (step == 31) {
                    CHECK(visible == (kind < 2 ? 240u * 160 : 0u));
                }
                previous = visible;
            }
            CHECK(hash == wipes[i].hash);
        }
        CHECK(guarded[0] == 0x91c3 && guarded[FIELD_IRIS_LINES + 1] == 0x73a5);
    }
    failed += light_failures(guarded);
    return failed;
}
