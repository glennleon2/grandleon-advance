/* Part of world_ambient.c (the era scripts' story effects): included there,
   never compiled alone. Routines of banks C2 and C6 that op 34 and op 4E
   call: the lights that HDMA channels 1 and 2 shape, the layers channels
   1-3 sway, the graphics a scene loads, and a few objects' motion. */

enum { HDMA_CHANNEL_1 = 0x02, HDMA_CHANNEL_2 = 0x04, HDMA_CHANNEL_3 = 0x08 };

/* What op 03 sends to VRAM next, by the routine that unpacked it. */
enum {
    BUFFER_NONE,
    BUFFER_RECORDING_TILES,
    BUFFER_RECORDING_MAP,
    BUFFER_RECORDING_OBJECTS,
    BUFFER_WRECK,
    BUFFER_OMEN,
    BUFFER_STORM_TILES,
    BUFFER_STORM_MAP
};

enum { SWELL_ANGLE_STEP = 16, SWAY_ANGLE_STEP = 8 };

static void hdma_start(unsigned channel)
{
    wr(OW_HDMA_ENABLE, rd(OW_HDMA_ENABLE) | channel);
}

/* The window table of one light starts empty. */
static void light_start(unsigned index)
{
    A->effects.light[index].shape = WORLD_LIGHT_NONE;
    A->effects.levels = WORLD_LEVELS_NONE;
    if (A->cloud_mode != WORLD_CLOUDS_LIGHT) {
        A->cloud_mode = WORLD_CLOUDS_LIGHT;
        ++A->cloud_serial;
    }
    hdma_start(index ? HDMA_CHANNEL_2 : HDMA_CHANNEL_1);
}

/* The running object is the light: +14/+18 its centre, +22 its radius and
   +24 a beam's length. `frame` is the object's count of tables built. */
static void light_draw(unsigned index, WorldLightShape shape, unsigned frame)
{
    WorldLight *light = &A->effects.light[index];

    obw(frame, ob(frame) + 1);
    light->shape = (uint8_t)shape;
    light->radius = (uint8_t)ob(0x22);
    light->x = (int16_t)ob16(0x14);
    light->y = (int16_t)ob16(0x18);
    light->length = (uint16_t)ob16(0x24);
}

/* C2:7CD8/7D5E: BG2 swells by a sine whose strength (+22) the script raises
   as it goes. Each line repeats what the line below it did a frame before, so
   the renderer needs how long ago each raise was. Both routines keep the same
   angle; the vertical one speaks for the pair. */
static void swell_step(void)
{
    WorldEffects *e = &A->effects;
    unsigned i;

    for (i = 0; i < WORLD_SWELL_STEPS; i++) {
        if (e->swell_age[i] < 0xFF) {
            e->swell_age[i]++;
        }
    }
    while (e->swell_strength < ob(0x22) && e->swell_strength < WORLD_SWELL_STEPS) {
        e->swell_age[e->swell_strength++] = 0;
    }
    obw16(0x24, ob16(0x24) + SWELL_ANGLE_STEP);
    e->swell_angle = (uint16_t)ob16(0x24);
}

/* C6:E101: an explosion on the dome's lower edge, on a random line and side. */
static void place_on_dome_edge(void)
{
    enum { DOME_LINE = 0x80, SPRITE_DROP = 8 };

    const WorldLight *dome = &A->effects.light[1];
    unsigned side = random_byte();
    unsigned reach = ob(0x22);
    unsigned line = (random_byte() * reach + 0x80) >> 8;
    unsigned width;

    if (line >= reach && line) {
        line = reach - 1;
    }
    /* The dome's lower half holds every second line of its circle. */
    width = world_light_half_width(dome->radius, line * 2 + 2);
    obw16(0x18, DOME_LINE + SPRITE_DROP + line);
    obw16(0x14, side & 0x80 ? (unsigned)dome->x + width : (unsigned)dome->x - width);
}

/* C2:7A0C and C2:7A31: a random place in a 256x256 square. */
static void place_in_square(unsigned x, unsigned y)
{
    obw16(0x14, random_byte() + x);
    obw16(0x18, random_byte() + y);
}

/* C6:E694: a random place over the sea, 64 pixels in from the view's edge. */
static void place_over_sea(void)
{
    obw16(0x14, rd16(OW_BG2_COLUMN) * 8 + (random_byte() & 0x7F) + 0x40);
    obw16(0x18, (random_byte() & 0x3F) + 0x60);
}

/* C6:E2B5: BG3 follows the camera and drifts by the object's velocity, which
   gains $0.0DDB and $0.0800 a frame. */
static void accelerate_clouds(void)
{
    enum { GAIN_X = 0x0DDB, GAIN_Y = 0x0800 };

    uint32_t x = ((uint32_t)rd16(OW_BG3_SCROLL_X) << 16 | ob16(0x12)) + ob32(0x1A);
    uint32_t y = ((uint32_t)rd16(OW_BG3_SCROLL_Y) << 16 | ob16(0x16)) + ob32(0x1E);

    obw16(0x12, x);
    obw16(0x16, y);
    wr16(OW_BG3_SCROLL_X, (x >> 16) + rd16(OW_CAMERA_STEP_X));
    wr16(OW_BG3_SCROLL_Y, (y >> 16) + rd16(OW_CAMERA_STEP_Y));
    wr16(OW_CAMERA_STEP_X, 0);
    wr16(OW_CAMERA_STEP_Y, 0);
    obw32(0x1A, ob32(0x1A) + GAIN_X);
    obw32(0x1E, ob32(0x1E) + GAIN_Y);
}

/* The lights and swaying layers. Returns 0 for any other routine. */
static int light_native(unsigned routine)
{
    enum { FOOT_FIRST_LINE = 112, SHADE_CLIMB = 8 };

    WorldEffects *e = &A->effects;

    switch (routine) {
    case 0xC6E000:
    case 0xC6E318:
    case 0xC6E448:
        light_start(0);
        return 1;
    case 0xC27957:
    case 0xC6E340:
    case 0xC6E470:
        light_start(1);
        return 1;
    case 0xC27911:
        light_draw(0, WORLD_LIGHT_DISC, 0x24);
        return 1;
    case 0xC27981:
        light_draw(1, WORLD_LIGHT_DOME, 0x24);
        return 1;
    case 0xC6E368:
        light_draw(0, WORLD_LIGHT_OVAL, 0x24);
        return 1;
    case 0xC6E391:
        light_draw(1, WORLD_LIGHT_OVAL, 0x24);
        return 1;
    case 0xC6E498:
        light_draw(0, WORLD_LIGHT_BEAM, 0x26);
        return 1;
    case 0xC6E4BE:
        light_draw(1, WORLD_LIGHT_BEAM, 0x26);
        return 1;
    case 0xC6E072:
        e->levels = WORLD_LEVELS_SHADE;
        e->level_line = 0;
        hdma_start(HDMA_CHANNEL_1);
        return 1;
    case 0xC6E568:
        e->level_line = (uint16_t)(e->level_line + SHADE_CLIMB);
        return 1;
    case 0xC6E170:
        e->levels = WORLD_LEVELS_FOOT;
        e->level_line = FOOT_FIRST_LINE;
        hdma_start(HDMA_CHANNEL_2);
        return 1;
    case 0xC6E1FF:
        e->level_line = (uint16_t)ob16(0x22);
        return 1;
    case 0xC6E595:
        obw16(0x22, 0);
        hdma_start(HDMA_CHANNEL_3);
        return 1;
    case 0xC6E5C5:
        e->sway = 1;
        e->sway_angle = (uint16_t)ob16(0x22);
        obw16(0x22, ob16(0x22) + SWAY_ANGLE_STEP);
        obw16(0x24, ob16(0x24) + 1);
        return 1;
    case 0xC27C56:
        obw16(0x26, 0);
        hdma_start(HDMA_CHANNEL_1);
        return 1;
    case 0xC27C97:
        obw16(0x26, 0);
        e->swell = 1;
        hdma_start(HDMA_CHANNEL_2);
        return 1;
    case 0xC27CD8:
        return 1;
    case 0xC27D5E:
        swell_step();
        return 1;
    }
    return 0;
}

/* Motion, placement and graphics. Returns 0 for any other routine. */
static int story_effect_native(unsigned routine)
{
    enum { STORM_TILES = 0x6C, STORM_MAP = 0x0F };

    switch (routine) {
    case 0xC6E101:
        place_on_dome_edge();
        return 1;
    case 0xC6E2B5:
        accelerate_clouds();
        return 1;
    case 0xC6E694:
        place_over_sea();
        return 1;
    case 0xC6E77F:
        obw32(0x1E, ob32(0x1E) + ob32(0x22));
        return 1;
    case 0xC27A0C:
        place_in_square(0x220, 0x38);
        return 1;
    case 0xC27A31:
        place_in_square(0xE0, (unsigned)-0x48);
        return 1;
    case 0xC6E64A:
        A->data_buffer = BUFFER_WRECK;
        return 1;
    case 0xC6E66F:
        A->palette_buffer = PALETTE_BUFFER_WRECK;
        return 1;
    case 0xC27B5A:
        A->data_buffer = BUFFER_OMEN;
        return 1;
    case 0xC27B9F:
        /* The Black Omen's glow rows: palette_word reads them in place. */
        return 1;
    case 0xC27BD8:
        A->effects.dither = 1;
        return 1;
    case 0xC27AFC:
        if (rd16(OW_SCRATCH + 0x08) != STORM_TILES) {
            return 0;
        }
        A->data_buffer = BUFFER_STORM_TILES;
        return 1;
    case 0xC27B20:
        if (rd16(OW_SCRATCH + 0x08) != STORM_MAP) {
            return 0;
        }
        A->data_buffer = BUFFER_STORM_MAP;
        return 1;
    }
    return 0;
}

static int effect_native(unsigned routine)
{
    return light_native(routine) || story_effect_native(routine);
}

/* C2:1CF5, op 03: what the last unpacking left, sent to its VRAM address. */
static int effect_upload(unsigned destination)
{
    enum { OBJECTS = 0x0000, WRECK_OBJECTS = 0x1000, CLOUD_TILES = 0x7000, CLOUD_MAP = 0x7800 };

    static const uint16_t destinations[] = {[BUFFER_WRECK] = WRECK_OBJECTS,
                                            [BUFFER_OMEN] = OBJECTS,
                                            [BUFFER_STORM_TILES] = CLOUD_TILES,
                                            [BUFFER_STORM_MAP] = CLOUD_MAP};

    if (A->data_buffer < BUFFER_WRECK || destinations[A->data_buffer] != destination) {
        return 0;
    }
    switch (A->data_buffer) {
    case BUFFER_WRECK:
        A->obj_mode = WORLD_OBJ_WRECK;
        ++A->obj_serial;
        break;
    case BUFFER_OMEN:
        A->omen_tile = 1;
        ++A->obj_serial;
        break;
    case BUFFER_STORM_MAP:
        /* The tiles, sent just before, show nothing without their map. */
        A->cloud_mode = WORLD_CLOUDS_STORM;
        ++A->cloud_serial;
        break;
    default:
        break;
    }
    return 1;
}
