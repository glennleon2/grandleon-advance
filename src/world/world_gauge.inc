/* The Epoch's time gauge: the screen C2:261D runs while $027C is 8.

   C2:261D fades the world out (script C2:2EC1) and waits $12 frames. C2:2E23
   then saves the world's RAM, C2:6A34 clears VRAM and the object table and
   C2:7389 builds the gauge: the needle (class C2:6AC8), the dial and its
   glow (script C2:74B8), the plane's colour cycle (C2:7504), the swirl
   (class C2:6F85), one label per era (class C2:7143) and the fade-in
   (C2:74AE). The gauge runs until the needle leaves $027C; C2:74B3 fades
   it out over $12 frames, C2:2E72 restores the world and C2:2EC4 fades the
   world back in, $027C returning to 1 after $11 frames.

   The port keeps the world's objects in their slots instead of saving the
   object table: while the gauge shows, only the objects it started run, and
   closing it deletes them. Of the palette staging C2:2E23/2E72 save with
   $0700-$1DFF, the gauge overwrites row 0 (its plane) and the OBJ rows:
   row 0 is kept here, and the OBJ rows are loaded again from the era, the
   Black Omen and the party, as C2:2C93's reload does. */

enum { GAUGE_OFF, GAUGE_WORLD_FADE, GAUGE_SHOWN, GAUGE_CLOSING, GAUGE_WORLD_RETURN };

enum {
    CLASS_GAUGE_NEEDLE = 0x6AC8,
    CLASS_GAUGE_SWIRL = 0x6F85,
    CLASS_GAUGE_LABEL = 0x7143,
    GAUGE_WORLD_FADE_OUT = 0x2EC1,
    GAUGE_WORLD_FADE_IN = 0x2EC4,
    GAUGE_DIAL_SCRIPT = 0x74B8,
    GAUGE_PLANE_CYCLE = 0x7504,
    GAUGE_FADE_IN = 0x74AE,
    GAUGE_FADE_OUT = 0x74B3,
    GAUGE_FADE_FRAMES = 0x12,   /* C2:262E, C2:6A96, C2:6AAE */
    GAUGE_RETURN_FRAMES = 0x11, /* C2:269A */
    GAUGE_ERAS = 7,
    GAUGE_ANGLES = 0x6CB3,  /* the needle's angle for each era */
    GAUGE_CORNERS = 0x6F2D, /* C2:6CC1's three corners, signed x,y */
    GAUGE_CENTRE_X = 0x84,
    GAUGE_CENTRE_Y = 0x70,
    GAUGE_SWIRL_LINES = 224,     /* C2:6F92 fills a line per 4 angle units */
    GAUGE_LABEL_PLACES = 0x71DD, /* x,y of each era's label */
    GAUGE_LABEL_ANIMS = 0x71EB,  /* each label's opening and closing animation */
    GAUGE_LABEL_ATTR = 0xB0,
    GAUGE_ON_TRIP_FLAGS = 0x0A, /* $7F:01F4 bits C2:265E tests */
    GAUGE_UNWINGED_FLAG = 0x02, /* $7F:01F5 */
    GAUGE_FIXED_WHITE = 0xD1    /* C2:73EE: CGRAM entry made white */
};

/* C2:2E23/2E72's copy of the world's plane row, the rows' users ($0B20)
   and the port's row serials. */
static struct {
    uint16_t plane[OW_PALETTE_COLOURS];
    uint8_t users[OW_PALETTE_ROWS];
    uint8_t serial[OW_PALETTE_ROWS];
} gauge_saved;

enum { GAUGE_PLANE_ROW = 0 };

INLINE unsigned gauge_rom(unsigned address)
{
    return ct_world_native_bank[address - CT_WORLD_NATIVE_FIRST];
}

INLINE int gauge_owned(unsigned index)
{
    return (A->gauge_slots[index >> 5] >> (index & 31)) & 1;
}

/* Whether only the gauge's objects run this frame. */
INLINE int gauge_running(void)
{
    return A->gauge_screen == GAUGE_SHOWN || A->gauge_screen == GAUGE_CLOSING;
}

static unsigned gauge_story_byte(unsigned offset)
{
    return A->vehicle_global ? A->vehicle_global[offset] : rd(OW_STORY_FLAGS + offset - 0x1F0);
}

/* C2:747A: the era the Epoch is in, or the last when it is in none. */
static unsigned gauge_start_selection(void)
{
    unsigned i, location = rd16(OW_LOCATION) & 511;
    for (i = 0; i < GAUGE_ERAS; i++) {
        if (world_ambient_vehicle_gauge_world(A, i) == location) {
            return i;
        }
    }
    return GAUGE_ERAS - 1;
}

/* C2:6F33: a signed byte times a signed word, the low word of the product. */
static unsigned gauge_product(int factor, int value)
{
    unsigned magnitude =
        (unsigned)(factor < 0 ? -factor : factor) * (unsigned)(value < 0 ? -value : value);
    return (((factor < 0) != (value < 0)) ? 0u - magnitude : magnitude) & 0xFFFF;
}

/* C2:6CC1's corners: each of C2:6F2D's offsets turned by the needle's angle
   about ($84,$70). The high byte of a 16-bit sum is added to the centre
   with the sum's carry, as the original's ADC does. */
static void gauge_needle_corners(unsigned angle)
{
    int c = world_ambient_sine(angle + 0x100), s = world_ambient_sine(angle);
    unsigned k;
    for (k = 0; k < 3; k++) {
        int dx = (int8_t)gauge_rom(GAUGE_CORNERS + k * 2),
            dy = (int8_t)gauge_rom(GAUGE_CORNERS + k * 2 + 1);
        unsigned across = gauge_product(dx, c), down = gauge_product(dy, s);
        unsigned sum = across + down;
        A->gauge_needle[k * 2] = (uint8_t)((sum >> 8) + GAUGE_CENTRE_X + (sum >> 16));
        across = gauge_product(dx, s);
        down = gauge_product(dy, c);
        sum = (down - across) & 0xFFFF;
        A->gauge_needle[k * 2 + 1] = (uint8_t)((sum >> 8) + GAUGE_CENTRE_Y + (down >= across));
    }
}

/* C2:6AD7/6B5E/6C14, the needle: +22 the era it points at, +18 its angle,
   +14 the angle it turns to, +20 the turn per frame. */
static void gauge_needle_turn_to_era(void)
{
    obw16(0x14, native_word(GAUGE_ANGLES + ob(0x22) * 2));
    obw(0x02, 2);
}

static void gauge_needle_input(void)
{
    enum { PAD_SELECT = 4 };

    unsigned pad = rd16(OW_PAD_PRESSED);
    if ((pad & PAD_SELECT) && world_ambient_gauge_offers_visit(A)) {
        wr16(OW_GAUGE_WORLD, world_ambient_vehicle_gauge_world(A, ob(0x22)) | OW_GAUGE_VISIT);
        wr(OW_SCREEN_MODE, 7);
        return;
    }
    if (pad & (0x10 | 0x100 | 0x800)) {
        obw(0x22, ob(0x22) ? ob(0x22) - 1 : 0);
        obw16(0x20, 0xFFFC);
    } else if (pad & (0x20 | 0x200 | 0x400)) {
        obw(0x22, ob(0x22) + 1 < GAUGE_ERAS ? ob(0x22) + 1 : GAUGE_ERAS - 1);
        obw16(0x20, 4);
    } else if (pad & 0x80) {
        unsigned world = world_ambient_vehicle_gauge_world(A, ob(0x22));
        if (world != (rd16(OW_LOCATION) & 511)) {
            wr16(OW_GAUGE_WORLD, world);
            wr(OW_SCREEN_MODE, 7);
        } else {
            audio(0x18, 1, 0x80, 0);
        }
        return;
    } else if (pad & 8) {
        wr16(OW_GAUGE_WORLD, 0xFFFF);
        wr(OW_SCREEN_MODE, 7);
        return;
    } else {
        return;
    }
    gauge_needle_turn_to_era();
}

static void gauge_needle_turn(void)
{
    unsigned era;
    if (ob16(0x18) != ob16(0x14)) {
        obw16(0x18, ob16(0x18) + ob16(0x20));
        gauge_needle_corners(ob16(0x18));
        return;
    }
    if (world_ambient_vehicle_gauge_world(A, ob(0x22)) != (rd16(OW_LOCATION) & 511)) {
        wr(OW_GAUGE_SELECTION, ob(0x22));
        obw(0x02, 1);
        return;
    }
    /* The Epoch's own era: turn on past it, back from either end. */
    era = ob(0x22);
    if (!(ob16(0x20) & 0x8000)) {
        if (++era >= GAUGE_ERAS) {
            era -= 2;
            obw16(0x20, 0u - ob16(0x20));
        }
    } else if (era) {
        --era;
    } else {
        era = 1;
        obw16(0x20, 0u - ob16(0x20));
    }
    obw(0x22, era);
    obw16(0x14, native_word(GAUGE_ANGLES + era * 2));
}

static void gauge_needle(void)
{
    switch (ob(0x02)) {
    case 0:
        obw(0x02, 1);
        obw(0x22, gauge_start_selection());
        obw16(0x18, native_word(GAUGE_ANGLES + ob(0x22) * 2));
        obw16(0x14, ob16(0x18));
        wr(OW_GAUGE_SELECTION, ob(0x22));
        gauge_needle_corners(ob16(0x18));
        gauge_needle_input();
        if (ob(0x02) == 2) {
            gauge_needle_turn();
        }
        break;
    case 1:
        gauge_needle_input();
        if (ob(0x02) == 2) {
            gauge_needle_turn();
        }
        break;
    default:
        gauge_needle_turn();
        break;
    }
}

/* C2:6F85, the swirl: +18 the angle of the next line C2:7087 adds at the
   bottom as the lines move up one a frame. The lines on screen are the
   previous frame's (SNES HDMA compared over 224 lines), so the top line's
   angle is 4 behind +18 - 224*4. */
static void gauge_swirl(void)
{
    if (!ob(0x02)) {
        obw(0x02, 1);
        obw16(0x18, GAUGE_SWIRL_LINES * 4);
    } else {
        obw16(0x18, ob16(0x18) + 4);
    }
    A->gauge_swirl = (uint16_t)(ob16(0x18) - GAUGE_SWIRL_LINES * 4 - 4);
}

/* C2:7143, an era's label: drawn while the needle rests on its era, opening
   and closing with C2:71EB's animations. */
static void gauge_label(void)
{
    unsigned era = ob(0x22);
    switch (ob(0x02)) {
    case 0:
        obw(0x02, 1);
        obw(0x0F, GAUGE_LABEL_ATTR);
        obw16(0x10, 0);
        obw16(0x14, gauge_rom(GAUGE_LABEL_PLACES + era * 2));
        obw16(0x18, gauge_rom(GAUGE_LABEL_PLACES + era * 2 + 1));
        /* C2:7181 runs in the same frame. */
        /* fall through */
    case 1:
        /* C2:7181: an idle label draws nothing. */
        if (rd(OW_GAUGE_SELECTION) == era) {
            obw(0x02, 2);
            anim_install(gauge_rom(GAUGE_LABEL_ANIMS + era * 2));
            animate();
        }
        break;
    case 2:
        if (!ob(0x0E)) {
            obw(0x02, 3);
        }
        animate();
        break;
    case 3:
        if (rd(OW_GAUGE_SELECTION) != era) {
            obw(0x02, 4);
            anim_install(gauge_rom(GAUGE_LABEL_ANIMS + era * 2 + 1));
        }
        animate();
        break;
    default:
        if (!ob(0x0E)) {
            obw(0x02, 1);
        }
        animate();
        break;
    }
}

/* One of the gauge's classes; 0 when `cls` is not one. */
static int gauge_class(unsigned cls)
{
    switch (cls) {
    case CLASS_GAUGE_NEEDLE:
        gauge_needle();
        return 1;
    case CLASS_GAUGE_SWIRL:
        gauge_swirl();
        return 1;
    case CLASS_GAUGE_LABEL:
        gauge_label();
        return 1;
    default:
        return 0;
    }
}

/* C2:7389's objects, started as C2:048A/04D9 do from the cleared table's
   first record, which every new object copies. */
static void gauge_start_objects(void)
{
    static const uint8_t cleared[OBJ_SIZE];
    uint8_t *previous = obj, *label;
    unsigned era;
    obj = (uint8_t *)(uintptr_t)cleared;
    (void)spawn(CLASS_GAUGE_NEEDLE, 0);
    spawn_script(GAUGE_DIAL_SCRIPT, 0xC2, 0);
    spawn_script(GAUGE_PLANE_CYCLE, 0xC2, 0);
    (void)spawn(CLASS_GAUGE_SWIRL, 0);
    for (era = 0; era < GAUGE_ERAS; era++) {
        label = spawn(CLASS_GAUGE_LABEL, 0);
        if (label) {
            label[0x22] = (uint8_t)era;
        }
    }
    spawn_script(GAUGE_FADE_IN, 0xC2, 0);
    obj = previous;
}

/* C2:2EC1/2EC4: the world's fades, started from the era script's record. */
static void gauge_world_script(unsigned address)
{
    uint8_t *previous = obj;
    obj = object_at(LOW_SLOTS);
    spawn_script(address, 0xC2, 0);
    obj = previous;
}

/* C2:2E23 and C2:7389's palette: the gauge's CGRAM in the staging, entry
   $D1 white (C2:73EE), its source copy at $7E:C000 read by palette_word. */
static void gauge_open(void)
{
    unsigned row;
    audio(0x82, 0, 0xFF, 0); /* C2:2641: the music at full volume */
    memcpy(gauge_saved.plane, A->block.palette_staging[GAUGE_PLANE_ROW], sizeof(gauge_saved.plane));
    memcpy(gauge_saved.users, A->block.palette_users, sizeof(gauge_saved.users));
    memcpy(gauge_saved.serial, A->palette_serial, sizeof(gauge_saved.serial));
    memcpy(A->block.palette_staging[GAUGE_PLANE_ROW],
           ct_world_gauge_palette + GAUGE_PLANE_ROW * OW_PALETTE_COLOURS,
           sizeof(gauge_saved.plane));
    memcpy(A->block.palette_staging[OBJ_PALETTE_ROW],
           ct_world_gauge_palette + OBJ_PALETTE_ROW * OW_PALETTE_COLOURS,
           sizeof(A->block.palette_staging[0]) * (OW_PALETTE_ROWS - OBJ_PALETTE_ROW));
    A->block.palette_staging[GAUGE_FIXED_WHITE >> 4][GAUGE_FIXED_WHITE & 15] = 0xFFFF;
    memset(A->block.palette_users, 0, sizeof(A->block.palette_users));
    for (row = 0; row < OW_PALETTE_ROWS; row++) {
        ++A->palette_serial[row];
    }
    A->gauge_slots[0] = A->gauge_slots[1] = 0;
    A->gauge_screen = GAUGE_SHOWN;
    A->gauge_wait = GAUGE_FADE_FRAMES;
    gauge_start_objects();
}

/* C2:2E72: the gauge's objects go and the world's palette returns. A row
   the world had written is marked changed, so it is shown again. */
static void gauge_close(void)
{
    unsigned index, row;
    for (index = 0; index < OW_OBJECT_COUNT; index++) {
        if (gauge_owned(index)) {
            store16(object_at(index), 0);
        }
    }
    A->gauge_slots[0] = A->gauge_slots[1] = 0;
    memcpy(A->block.palette_staging[GAUGE_PLANE_ROW], gauge_saved.plane, sizeof(gauge_saved.plane));
    load_obj_palettes(A, A->vehicle_global);
    load_party_palettes();
    memcpy(A->block.palette_users, gauge_saved.users, sizeof(gauge_saved.users));
    for (row = 0; row < OW_PALETTE_ROWS; row++) {
        A->palette_serial[row] =
            (uint8_t)(gauge_saved.serial[row] ? gauge_saved.serial[row] + 1 : 0);
    }
    A->sprite_count = 0;
    /* C2:265E: a trip's own script lights the world. */
    if ((gauge_story_byte(0x1F4) & GAUGE_ON_TRIP_FLAGS) ||
        (gauge_story_byte(0x1F5) & GAUGE_UNWINGED_FLAG)) {
        A->gauge_screen = GAUGE_OFF;
        return;
    }
    A->gauge_screen = GAUGE_WORLD_RETURN;
    A->gauge_wait = GAUGE_RETURN_FRAMES;
    gauge_world_script(GAUGE_WORLD_FADE_IN);
    if (rd(OW_PLACE_SIGN)) {
        wr(OW_PLACE_SIGN + 1, rd(OW_PLACE_SIGN + 1) + 1);
    }
}

/* One frame of C2:261D, after the objects have run. */
static void gauge_screen_tick(void)
{
    if (A->gauge_wait) {
        --A->gauge_wait;
    }
    switch (A->gauge_screen) {
    case GAUGE_OFF:
        if (rd(OW_SCREEN_MODE) == 8) {
            gauge_world_script(GAUGE_WORLD_FADE_OUT);
            A->gauge_screen = GAUGE_WORLD_FADE;
            A->gauge_wait = GAUGE_FADE_FRAMES;
        }
        break;
    case GAUGE_WORLD_FADE:
        if (!A->gauge_wait) {
            gauge_open();
        }
        break;
    case GAUGE_SHOWN:
        if (!A->gauge_wait && rd(OW_SCREEN_MODE) != 8) {
            spawn_script(GAUGE_FADE_OUT, 0xC2, 0);
            A->gauge_screen = GAUGE_CLOSING;
            A->gauge_wait = GAUGE_FADE_FRAMES;
        }
        break;
    case GAUGE_CLOSING:
        if (!A->gauge_wait) {
            gauge_close();
        }
        break;
    default:
        if (!A->gauge_wait) {
            wr(OW_SCREEN_MODE, 1);
            A->gauge_screen = GAUGE_OFF;
        }
        break;
    }
}

int world_ambient_gauge_offers_visit(const WorldAmbient *a)
{
    enum { WORLD_1999 = 0x1F7 };

    unsigned selection = a->block.globals[OW_GAUGE_SELECTION - OW_GLOBALS];
    unsigned location = a->location[0] | (a->location[1] & 1u) << 8;
    return a->gauge_screen == GAUGE_SHOWN && location != WORLD_1999 &&
           world_ambient_vehicle_gauge_world(a, selection) == WORLD_1999;
}

int world_ambient_gauge_shown(const WorldAmbient *a)
{
    return a->active && (a->gauge_screen == GAUGE_SHOWN || a->gauge_screen == GAUGE_CLOSING);
}

const uint8_t *world_ambient_gauge_needle(const WorldAmbient *a)
{
    return a->gauge_needle;
}

unsigned world_ambient_gauge_swirl(const WorldAmbient *a)
{
    return a->gauge_swirl;
}
