#include "camera_pan.h"
#include "color_tint.h"
#include "battle_math.h"

uint32_t camera_tint_test_count, camera_tint_test_fail_line;
#define CHECK(c)                                   \
    do {                                           \
        ++camera_tint_test_count;                  \
        if (!(c)) {                                \
            camera_tint_test_fail_line = __LINE__; \
            return 1;                              \
        }                                          \
    } while (0)

static int abs_i(int v)
{
    return v < 0 ? -v : v;
}

/* Run to rest: on each axis the steps rise by at most one, hold each speed
   until the move ends, and fall again without a second rise, so no two speeds
   alternate. */
static int pan_is_smooth(CtCameraPan *p, int tx, int ty, int frames)
{
    int last[2] = {0, 0}, since[2] = {CT_PAN_HOLD, CT_PAN_HOLD}, falling[2] = {0, 0};

    camera_pan_retarget(p, tx, ty, frames);
    for (int f = 0; f < 2000 && !camera_pan_settled(p); f++) {
        int before[2] = {p->axis[0].at, p->axis[1].at};
        camera_pan_step(p, CT_PAN_HOLD);
        for (unsigned i = 0; i < 2; i++) {
            int step = abs_i(p->axis[i].at - before[i]);
            if (step > CT_PAN_SPEED || abs_i(step - last[i]) > 1) {
                return 0;
            }
            if (step > last[i] && falling[i]) {
                return 0;
            }
            if (step != last[i]) {
                if (step && since[i] < CT_PAN_HOLD) {
                    return 0;
                }
                falling[i] |= step < last[i];
                since[i] = 0;
            }
            since[i]++;
            last[i] = step;
        }
    }
    return camera_pan_settled(p) && p->axis[0].at == tx && p->axis[1].at == ty;
}

static int test_pan(void)
{
    enum { TURN_FRAMES = 14, SEEK_FRAMES = 60, SEEK_LENGTH = 50 };

    CtCameraPan p;
    int i;

    camera_pan_reset(&p, 10, 20);
    CHECK(p.axis[0].at == 10 && p.axis[1].at == 20 && camera_pan_settled(&p));
    CHECK(pan_is_smooth(&p, 10, -40, 0));
    CHECK(pan_is_smooth(&p, 200, 90, 0));
    CHECK(pan_is_smooth(&p, 201, 90, 0));
    CHECK(pan_is_smooth(&p, 0, 0, 0));
    CHECK(pan_is_smooth(&p, 300, -200, 0));
    /* Every short distance arrives exactly, at any slant. */
    for (i = 1; i < 120; i++) {
        camera_pan_reset(&p, 0, 0);
        CHECK(pan_is_smooth(&p, i, -i / 3, 0));
    }
    /* A seek with time to spare keeps the source's one pixel a frame. */
    camera_pan_reset(&p, 0, 0);
    camera_pan_retarget(&p, SEEK_LENGTH, 0, SEEK_FRAMES);
    for (i = 1; i <= SEEK_LENGTH; i++) {
        camera_pan_step(&p, CT_PAN_HOLD);
        CHECK(p.axis[0].at == i);
    }
    CHECK(camera_pan_settled(&p));
    /* A new target mid-pan, the opposite way: it slows to a stop, then turns. */
    camera_pan_reset(&p, 0, 0);
    camera_pan_retarget(&p, 100, 0, 0);
    for (i = 0; i < TURN_FRAMES; i++) {
        camera_pan_step(&p, CT_PAN_HOLD);
    }
    CHECK(p.axis[0].speed > 1);
    camera_pan_retarget(&p, -100, 0, 0);
    for (i = 0; i < 2000 && !camera_pan_settled(&p); i++) {
        int before = p.axis[0].speed;
        camera_pan_step(&p, CT_PAN_HOLD);
        CHECK(abs_i(p.axis[0].speed - before) <= 1);
    }
    CHECK(p.axis[0].at == -100);
    /* Minimal framing leaves a fitting formation where it is. */
    CHECK(camera_pan_fit(50, 60, 120, 134) == 50);
    CHECK(camera_pan_fit(50, 40, 120, 134) == 40);
    CHECK(camera_pan_fit(50, 60, 190, 134) == 56);
    return 0;
}

static int test_tint(void)
{
    uint8_t fix[3] = {0, 0, 15}, curve[32];
    CtTint t;
    uint16_t row[16];
    /* The census's cases: fixed colour, and an empty subscreen standing in for it. */
    CHECK(color_tint_plan(&t, fix, 0, 3, 0, 0x33) == CT_TINT_PALETTE && t.b == 15 && !t.r);
    CHECK(color_tint_plan(&t, fix, 2, 3, 1, 0x33) == CT_TINT_PALETTE);
    CHECK(color_tint_plan(&t, fix, 2, 3, 0, 0x33) == CT_TINT_NONE);
    CHECK(color_tint_plan(&t, fix, 0x20, 3, 0, 0x33) == CT_TINT_WINDOW);
    CHECK(color_tint_plan(&t, fix, 0x30, 3, 0, 0x33) == CT_TINT_NONE);
    CHECK(color_tint_plan(&t, fix, 0, 4, 0, 0x33) == CT_TINT_NONE);
    fix[2] = 0;
    CHECK(color_tint_plan(&t, fix, 0, 3, 0, 0x33) == CT_TINT_NONE);
    /* Saturating per channel: a blue tint leaves red and green alone. */
    t.r = t.g = 0;
    t.b = 15;
    t.subtract = t.half = 0;
    CHECK(color_tint_one((uint16_t)(5 | 6 << 5 | 20 << 10), &t) ==
          (uint16_t)(5 | 6 << 5 | 31 << 10));
    t.subtract = 1;
    CHECK(color_tint_one((uint16_t)(5 | 6 << 5 | 10 << 10), &t) == (uint16_t)(5 | 6 << 5));
    color_tint_curve(curve, 10, 0, 1);
    CHECK(curve[0] == 5 && curve[31] == 20);
    {
        /* Original scene 80's neighbors with transparent and opaque BG3.
           The source control changes CGRAM18 without changing opacity. */
        uint16_t primary = 4 | 3 << 5 | 1 << 10, blue = 31 << 10, sub = 31 | 10 << 5 | 31 << 10;
        CHECK(color_tint_subscreen(primary, CT_TINT_TRANSPARENT, blue, 0x57) ==
              (4 | 3 << 5 | 31 << 10));
        CHECK(color_tint_subscreen(primary, sub, blue, 0x17) == (31 | 13 << 5 | 31 << 10));
        CHECK(color_tint_subscreen(primary, sub, blue, 0x57) == (17 | 6 << 5 | 16 << 10));
        CHECK(color_tint_subscreen(primary, 0, blue, 0x57) == (2 | 1 << 5));
        CHECK(color_tint_subscreen(primary, 0, blue, 0x17) == primary);
        CHECK(color_tint_subscreen(28 | 27 << 5 | 28 << 10, CT_TINT_TRANSPARENT, 15 << 10, 0x97) ==
              (28 | 27 << 5 | 13 << 10));
        CHECK(color_tint_mix(8 | 7 << 5 | 6 << 10, 8 | 7 << 5 | 6 << 10, 0x17) ==
              (16 | 14 << 5 | 12 << 10));
    }
    {
        uint32_t indices[2];
        /* An 8bpp OBJ indexes the original row outside, the tinted row
           inside and transparent zero on both sides of the window. */
        color_tint_obj_indices(indices, 0xf5040301u, 0x3cu, 2, 7);
        CHECK(indices[0] == 0x00730021u && indices[1] == 0x2f250074u);
        color_tint_obj_indices(indices, 0x87654321u, 0x81u, 0, 15);
        CHECK(indices[0] == 0x040302f1u && indices[1] == 0xf8070605u);
    }
    /* C1/5E32's rows: 0 is the white hit flash, 1 keeps its D1 colours. */
    color_tint_flash(row, 1, 0);
    CHECK(!row[0] && row[1] == 0x7FFF && row[12] == 0x7FFF && row[15] == 0x7FFF);
    color_tint_flash(row, 2, 0);
    CHECK(row[1] == 0x73FF && row[7] == 0x63DF && row[13] == 0x7FFF);
    {
        /* A body on the arena takes the twelve colours over and over. Its first row turns
           through sixteen colours, its second through colours 1-15. */
        enum { GUARDIAN = 0x60, TYRANNO = 0x59, FIRST_RUN = 0x60 - TYRANNO };
        uint16_t body[CT_TINT_BODY_END - TYRANNO], turned[CT_TINT_BODY_END - TYRANNO];
        color_tint_body_flash(body, GUARDIAN, 2, 0);
        CHECK(body[0] == row[1] && body[11] == row[12] && body[12] == row[1] &&
              body[16] == row[5] && body[24] == row[1]);
        color_tint_body_flash(turned, GUARDIAN, 2, 1);
        CHECK(turned[1] == body[0] && turned[0] == body[15]);
        CHECK(turned[16] == body[16] && turned[18] == body[17] && turned[17] == body[31]);
        color_tint_body_flash(turned, GUARDIAN, 2, CT_TINT_BODY_TURNS);
        for (unsigned i = 0; i < CT_TINT_BODY_END - GUARDIAN; i++) {
            CHECK(turned[i] == body[i]);
        }
        /* A body that starts inside a row turns only the rest of that row at first. */
        color_tint_body_flash(body, TYRANNO, 2, 0);
        color_tint_body_flash(turned, TYRANNO, 2, 1);
        CHECK(body[0] == row[1] && turned[1] == body[0] && turned[0] == body[FIRST_RUN - 1]);
        CHECK(turned[FIRST_RUN] == body[FIRST_RUN] && turned[FIRST_RUN + 2] == body[FIRST_RUN + 1]);
    }
    /* The base page's blue ramp, whole, at half and black. */
    color_tint_flash(row, 1, CT_TINT_FLASH_RAMP + CT_TINT_FLASH_RAMP_FULL);
    CHECK(!row[1] && row[2] == 0x1000 && row[9] == 0x7C00 && row[10] == 0x7000 &&
          row[15] == 0x2000);
    color_tint_flash(row, 1, CT_TINT_FLASH_RAMP + CT_TINT_FLASH_RAMP_FULL / 2);
    CHECK(row[2] == 0x0800 && row[9] == 0x3C00);
    color_tint_flash(row, 1, CT_TINT_FLASH_RAMP);
    CHECK(!row[9]);
    return 0;
}

/* GBA alpha blending of one channel, the solid layer as first target. */
static unsigned blend_channel(unsigned solid, unsigned pixel, unsigned bldalpha)
{
    unsigned value = (solid * (bldalpha & 31) + pixel * ((bldalpha >> 8) & 31)) >> 4;
    return value > 31 ? 31 : value;
}

/* Squared error, over every channel of rows 2-3, of a blend against the SNES curve. */
static unsigned blend_error(const uint16_t *palette, const CtTint *t, const CtTintLayer *layer)
{
    const unsigned amount[3] = {t->r, t->g, t->b};
    unsigned error = 0;
    for (unsigned i = 33; i < 64; i++) {
        if (!(i & 15)) {
            continue;
        }
        for (unsigned channel = 0; channel < 3; channel++) {
            uint8_t curve[32];
            unsigned pixel = (palette[i] >> (channel * 5)) & 31;
            color_tint_curve(curve, amount[channel], t->subtract, t->half);
            int difference =
                (int)blend_channel((layer->solid >> (channel * 5)) & 31, pixel, layer->bldalpha) -
                (int)curve[pixel];
            error += (unsigned)(difference * difference);
        }
    }
    return error;
}

/* color_tint_layer: addition is the exact 16/16 (8/8 half) blend; a subtraction is
   fitted, keeping the hue: FE's -R31 at Giga Mutant leaves green and blue standing
   where BLDY (darkening by the strongest channel) turns everything black. */
static int test_tint_layer(void)
{
    static uint16_t palette[256];
    CtTint t = {16, 16, 0, 0, 0};
    CtTintLayer layer, bldy = {0, 0x0010};
    for (unsigned i = 1; i < 16; i++) {
        palette[32 + i] = (uint16_t)(i * 2 | i * 2 << 5 | i * 2 << 10);
        palette[48 + i] = (uint16_t)(i * 2 | (31 - i * 2) << 5 | i << 10);
        palette[64 + i] = 0x7FFF; /* row 4 is outside the fitted rows */
    }
    color_tint_layer(&layer, &t, palette, 0x0C);
    CHECK(layer.solid == (16 | 16 << 5) && layer.bldalpha == 0x1010);
    CHECK(blend_error(palette, &t, &layer) == 0);
    t.half = 1;
    color_tint_layer(&layer, &t, palette, 0x0C);
    CHECK(layer.bldalpha == 0x0808 && blend_error(palette, &t, &layer) == 0);
    t.r = 31;
    t.g = t.b = 0;
    t.subtract = 1;
    t.half = 0;
    color_tint_layer(&layer, &t, palette, 0x0C);
    CHECK((layer.bldalpha & 31) == 16 && ((layer.bldalpha >> 8) & 31) < 16);
    CHECK(!(layer.solid & 31) && ((layer.solid >> 5) & 31) && (layer.solid >> 10));
    CHECK(blend_error(palette, &t, &layer) * 2 < blend_error(palette, &t, &bldy));
    /* Grey in, cyan out: red falls below green and blue. */
    CHECK(blend_channel(layer.solid & 31, 20, layer.bldalpha) <
          blend_channel((layer.solid >> 5) & 31, 20, layer.bldalpha));
    /* A grey subtraction stays grey. */
    t.r = t.g = t.b = 8;
    color_tint_layer(&layer, &t, palette, 0x04);
    CHECK((layer.solid & 31) == ((layer.solid >> 5) & 31) &&
          (layer.solid & 31) == (layer.solid >> 10));
    return 0;
}

/* Exact fitted colours and EVB from the full histogram sum, including
   empty rows, all 240 colours and mean-offset ties. */
static int test_tint_fit_vectors(void)
{
    static uint16_t palette[256];
    static const unsigned rows[] = {0, 1, 0x5555, 0xffff};
    static const CtTint tints[] = {
        {31, 0, 0, 1, 0}, {8, 8, 8, 1, 0}, {3, 17, 29, 1, 1}, {31, 31, 31, 1, 1}};
    static const uint16_t expected[][2] = {
        {0x0000, 0x0010}, {0x0000, 0x0010}, {0x0000, 0x0010}, {0x0000, 0x0010},
        {0x0180, 0x0310}, {0x0000, 0x0a10}, {0x0004, 0x0310}, {0x0000, 0x0010},
        {0x2140, 0x0610}, {0x0000, 0x0a10}, {0x0004, 0x0310}, {0x0000, 0x0010},
        {0x2960, 0x0510}, {0x0000, 0x0a10}, {0x0005, 0x0210}, {0x0000, 0x0010},
    };
    unsigned vector = 0;

    for (unsigned i = 0; i < 256; i++) {
        palette[i] = (uint16_t)((i * 109 + (i >> 2) * 7) & 0x7fff);
    }
    for (unsigned row = 0; row < sizeof(rows) / sizeof(rows[0]); row++) {
        for (unsigned tint = 0; tint < sizeof(tints) / sizeof(tints[0]); tint++, vector++) {
            CtTintLayer layer;
            color_tint_layer(&layer, tints + tint, palette, rows[row]);
            CHECK(layer.solid == expected[vector][0]);
            CHECK(layer.bldalpha == expected[vector][1]);
        }
    }
    return 0;
}

/* FD/B93B and C1/BDA4: full scale is the timer's last load, so every gauge
   starts empty, even the fastest member's one-tick load. */
static int test_gauge(void)
{
    CtBattleAtb t = {72, 1, 0, 1};
    CHECK(battle_math_atb_fill(&t, 64) == 0);
    t.remaining = 0;
    CHECK(battle_math_atb_fill(&t, 64) == 64);
    t.bar = 0x13;
    t.remaining = 0x13;
    CHECK(battle_math_atb_fill(&t, 64) == 0);
    t.remaining = 1;
    CHECK(battle_math_atb_fill(&t, 64) >= 60);
    t.bar = 36;
    t.remaining = 18;
    CHECK(battle_math_atb_fill(&t, 64) == 32);
    /* A 72-tick load moves the bar on nearly every tick, not every other cell. */
    t.bar = 72;
    t.remaining = 40;
    CHECK(battle_math_atb_fill(&t, 64) == 29);
    t.remaining = 39;
    CHECK(battle_math_atb_fill(&t, 64) == 30);
    return 0;
}

uint32_t camera_tint_run_tests(void)
{
    return (uint32_t)(test_pan() | test_tint() | test_tint_layer() | test_tint_fit_vectors() |
                      test_gauge());
}
