/* Small battle sprites: damage numbers, status icons, bowstrings and Cyclone. Part of render.c. */

static unsigned battle_popup_glyphs(const CtBattleUnit *unit, uint8_t glyphs[POPUP_MAX_DIGITS])
{
    unsigned count = 0;
    unsigned value = unit->popup_value;

    if (unit->popup_kind == POPUP_MISS_KIND) {
        glyphs[count++] = CT_BATTLE_POPUP_MISS + 2;
        glyphs[count++] = CT_BATTLE_POPUP_MISS + 2;
        glyphs[count++] = CT_BATTLE_POPUP_MISS + 1;
        glyphs[count++] = CT_BATTLE_POPUP_MISS;
    } else {
        do {
            glyphs[count++] = (uint8_t)(value % 10);
            value /= 10;
        } while (value && count < POPUP_MAX_DIGITS);
    }
    return count;
}

/* How far a number moves to stay on the picture. A number over a tall enemy can rise past
   the top of the screen, which the SNES's 224 lines still showed. The highest point of its
   arc stays below the panels or the message box; its sides stay between the edges. */
static void battle_popup_fit(const CtBattle *battle, int panels_on_top, unsigned width, int *x,
                             int *y)
{
    enum { MARGIN = 2, ARC_TOP = -31, BOX_BOTTOM = 18, SCREEN_WIDTH = 240 };

    int top = panels_on_top ? 160 - BATTLE_FIELD_H : battle->box ? BOX_BOTTOM : 0;
    int right = SCREEN_WIDTH - MARGIN - (int)width;

    if (*y + ARC_TOP < top + MARGIN) {
        *y = top + MARGIN - ARC_TOP;
    }
    *x = *x < MARGIN ? MARGIN : *x > right ? right : *x;
}

static __attribute__((noinline)) void battle_popups(const WorldState *w)
{
    unsigned i;

    if (!w->battle.phase) {
        return;
    }
    for (i = 0; i < BATTLE_UNITS; i++) {
        const CtBattleUnit *unit = w->battle.units + i;
        uint8_t glyphs[POPUP_MAX_DIGITS];
        unsigned count, palette_index;
        int x, y;

        /* Most units show none, so that is asked first. */
        if (!unit->popup || !unit->present || unit->hidden) {
            continue;
        }
        palette_index =
            unit->popup_kind == POPUP_HEAL_KIND ? POPUP_HEAL_PALETTE : POPUP_DAMAGE_PALETTE;
        count = battle_popup_glyphs(unit, glyphs);
        x = unit->popup_x;
        y = unit->popup_y;
        field_to_screen(w, &x, &y);
        x -= (int)(count * POPUP_PIXELS) / 2;
        battle_popup_fit(&w->battle, battle_hud_top(&w->events), count * POPUP_PIXELS, &x, &y);
        y += ct_battle_popup_dy[0][POPUP_LIFETIME - unit->popup];
        while (count) {
            unsigned tile = POPUP_TILES + glyphs[--count] * CT_BATTLE_POPUP_GLYPH_TILES;

            oam_add(x, y, POPUP_OBJECT_ATTRIBUTE, tile, 0, palette_index, POPUP_NO_ACTOR, 0, 0);
            x += POPUP_PIXELS;
        }
    }
}

/* CF/EE2C's status icons: one 16x16 OBJ a unit, at its feet plus the
   CC:F6D4 frame record's offsets. The art is SNES OBJ tiles 1A0-1DF
   (D1:3900) in colours 13-15 of SNES OBJ palette 2 or 3 (D1:38F0, D1:38F8).
   CF/EDB8 draws icons only while no action is open, so they borrow what
   only actions use: palette 15, with palette 3's colours moved to 10-12,
   and the Gato song and crossbow tiles plus the four after the numbers,
   into which each needed cell is decoded when it changes. */
enum {
    ICON_SLOTS = 5,
    ICON_PALETTE = 15,
    ICON_EFFECT_PALETTE = 5, /* effect_palette's value while palette 15 holds the icons */
    ICON_FRAMES = 0xF6D4,    /* CC:F6D4 + code + 4 * frame: x, y, tile, attribute */
    ICON_ART = 0x3900,       /* D1:3900: SNES OBJ tile 1A0 onwards, 4bpp planar */
    ICON_ART_FIRST = 0x1A0,
    ICON_COLOURS = 0x38F0, /* D1:38F0: two sets of four colours, the first unused */
    ICON_SET_BYTES = 8,
    ICON_INK = 13,
    ICON_SECOND_INK = 10,
    ICON_SECOND_SET = 0x02,  /* attribute bit: SNES palette 3, not 2 */
    ICON_NAME_TABLE = 0x100, /* attribute bit 0: the second OBJ name table */
    ICON_CELL_TILES = 4,
};

_Static_assert(POPUP_TILES + CT_BATTLE_POPUP_TILES + ICON_CELL_TILES <= 1024,
               "icon slot past OBJ VRAM");
static const uint16_t icon_slot_tiles[ICON_SLOTS] = {
    GATO_SONG_TILES,
    GATO_SONG_TILES + 4,
    GATO_SONG_TILES + 8,
    CROSSBOW_TILES,
    POPUP_TILES + CT_BATTLE_POPUP_TILES,
};
static uint8_t icon_slot_code[ICON_SLOTS]; /* the SNES tile code each slot holds; 0 none */

static void icon_slots_forget(void)
{
    memset(icon_slot_code, 0, sizeof icon_slot_code);
}

/* One SNES 4bpp planar tile as GBA rows; a palette 3 pixel moves to 10-12. */
static void icon_tile_decode(uint32_t *rows, const uint8_t *planes, unsigned ink_shift)
{
    unsigned row, x;
    for (row = 0; row < 8; row++) {
        uint32_t word = 0;
        for (x = 0; x < 8; x++) {
            unsigned bit = 7 - x;
            unsigned colour = (planes[row * 2] >> bit & 1) | (planes[row * 2 + 1] >> bit & 1) << 1 |
                              (planes[16 + row * 2] >> bit & 1) << 2 |
                              (planes[17 + row * 2] >> bit & 1) << 3;
            if (colour) {
                colour -= ink_shift;
            }
            word |= (uint32_t)colour << (x * 4);
        }
        rows[row] = word;
    }
}

/* Decodes a cell into the frame's mask staging, which the VBlank queue copies. */
static int icon_cell_load(unsigned code, unsigned attribute, unsigned slot)
{
    unsigned k, ink_shift = attribute & ICON_SECOND_SET ? ICON_INK - ICON_SECOND_INK : 0;
    uint32_t *rows;
    if (mask_used + ICON_CELL_TILES > MASK_TILES) {
        return 0;
    }
    rows = mask_staging + mask_used * 8;
    mask_used += ICON_CELL_TILES;
    for (k = 0; k < ICON_CELL_TILES; k++) {
        unsigned tile = ICON_NAME_TABLE + code + (k & 1) + (k >> 1) * 16;
        icon_tile_decode(rows + k * 8, ct_battle_bank_d1 + ICON_ART + (tile - ICON_ART_FIRST) * 32,
                         ink_shift);
    }
    platform_queue_copy(rows, OBJ_TILES + icon_slot_tiles[slot] * 32, ICON_CELL_TILES * 8);
    icon_slot_code[slot] = (uint8_t)code;
    gato_song_loaded = 0;
    crossbow_frame = 255;
    return 1;
}

/* The slot holding `code`, loading it into one this frame has not used. */
static int icon_slot(unsigned code, unsigned attribute, unsigned *used)
{
    unsigned slot;
    for (slot = 0; slot < ICON_SLOTS; slot++) {
        if (icon_slot_code[slot] == code) {
            *used |= 1u << slot;
            return (int)slot;
        }
    }
    for (slot = 0; slot < ICON_SLOTS; slot++) {
        if (!(*used & 1u << slot) && icon_cell_load(code, attribute, slot)) {
            *used |= 1u << slot;
            return (int)slot;
        }
    }
    return -1;
}

static void icon_palette_load(void)
{
    unsigned k;
    uint16_t *colours = palette + 256 + ICON_PALETTE * 16;
    if (effect_palette == ICON_EFFECT_PALETTE) {
        return;
    }
    memset(colours, 0, 32);
    for (k = 1; k < 4; k++) {
        colours[ICON_INK + k - 1] = ct_battle_u16(ct_battle_bank_d1 + ICON_COLOURS + k * 2);
        colours[ICON_SECOND_INK + k - 1] =
            ct_battle_u16(ct_battle_bank_d1 + ICON_COLOURS + ICON_SET_BYTES + k * 2);
    }
    palette_dirty = 1;
    effect_palette = ICON_EFFECT_PALETTE;
}

static __attribute__((noinline)) void battle_status_icons(const WorldState *w)
{
    const CtBattle *b = &w->battle;
    unsigned seat, used = 0;
    if (!b->phase || !b->icons_shown ||
        (stage_on && stage_camera.room == CT_STAGE_MAGUS)) { /* its flames are in these tiles */
        return;
    }
    for (seat = 0; seat < BATTLE_UNITS; seat++) {
        const CtBattleUnit *u = b->units + seat;
        const uint8_t *record;
        int x, y, slot;
        if (!b->icon_code[seat] || !u->present || u->hidden || b->icon_frame[seat] >= 4) {
            continue;
        }
        record = ct_battle_bank_cc + ICON_FRAMES + b->icon_code[seat] + b->icon_frame[seat] * 4;
        slot = icon_slot(record[2], record[3], &used);
        if (slot < 0) {
            continue;
        }
        icon_palette_load();
        x = w->events.actors[u->actor].x + (int8_t)record[0];
        y = w->events.actors[u->actor].y + (int8_t)record[1];
        field_to_screen(w, &x, &y);
        oam_add(x, y, 1, icon_slot_tiles[slot], 1, ICON_PALETTE, 0xff, 0, 0);
    }
}

/* CD:6E83/7164 emit a moving bolt and the target's expanding impact ring.
   Stream one original16x16 cell into four reserved tiles. Palette15 is free
   in battle;14 belongs to the HUD. The effect never aliases death tiles. */
static __attribute__((noinline)) void battle_crossbow(const WorldState *w)
{
    int x, y, frame;
    unsigned first;
    if (!w->battle.phase) {
        return;
    }
    frame = battle_anim_crossbow_effect(&w->battle.animation, &x, &y);
    if (frame < 0) {
        return;
    }
    if (crossbow_frame != (unsigned)frame) {
        platform_queue_copy(ct_battle_crossbow_tiles[frame], OBJ_TILES + CROSSBOW_TILES * 32, 32);
        icon_slots_forget();
        crossbow_frame = (uint8_t)frame;
    }
    if (effect_palette != ct_battle_crossbow_frame_palette[frame]) {
        memcpy(palette + 256 + 15 * 16,
               ct_battle_crossbow_palettes[ct_battle_crossbow_frame_palette[frame]], 32);
        palette_dirty = 1;
        effect_palette = ct_battle_crossbow_frame_palette[frame];
    }
    /* Original OBJ priority3 maps above the field BGs, below the HUD. */
    first = oam_count;
    field_to_screen(w, &x, &y);
    oam_add(x, y, 1, CROSSBOW_TILES, 1, 15, 0xff, 0, 0);
    if (oam_count != first) {
        oam[first * 4 + 1] |= battle_anim_crossbow_flip(&w->battle.animation, frame);
    }
}

/* Gato's five note objects share three resident original cells. Independent
   positions need only five OAM entries;12tiles and one palette replace five
   copies or a software effect framebuffer. Bow uses the next four tiles. */
/* Cyclone's whirl: four 16x16 OBJs per 32x32 frame, flipped per cell, in
   front of the victims (73 03) on palette 15. */
static __attribute__((noinline)) void battle_cyclone(const WorldState *w)
{
    const CtBattle *b = &w->battle;
    int x, y, frame;
    unsigned k;
    if (!b->phase || !b->action || b->actor >= 3) {
        return;
    }
    frame = battle_anim_cyclone_effect(&b->animation, w->events.actors + b->units[b->actor].actor,
                                       &x, &y);
    if (frame < 0) {
        return;
    }
    if (!cyclone_loaded) {
        platform_queue_copy(ct_battle_cyclone_tiles, OBJ_TILES + DISSOLVE_TILES * 32,
                            sizeof ct_battle_cyclone_tiles / 4);
        cyclone_loaded = 1;
        dissolve_vram_valid = 0;
    }
    if (effect_palette != 3) {
        memcpy(palette + 256 + 15 * 16, ct_battle_cyclone_palette, 32);
        palette_dirty = 1;
        effect_palette = 3;
    }
    field_to_screen(w, &x, &y);
    for (k = 0; k < 4; k++) {
        unsigned cell = ct_battle_cyclone_frames[frame][k][0],
                 flip = ct_battle_cyclone_frames[frame][k][1], first = oam_count;
        oam_add(x + (int)(k & 1) * 16, y + (int)(k >> 1) * 16, 1, DISSOLVE_TILES + cell * 4, 1, 15,
                0xff, 0, 0);
        if (oam_count != first) {
            oam[first * 4 + 1] |= (uint16_t)(((flip & 1) ? 0x1000 : 0) | ((flip & 2) ? 0x2000 : 0));
        }
    }
}

/* The animation scripts' effect objects (CF/EDB8-EEEB): each live object's
   frame ($A2C0 & 3F) laid at its point plus its record's offsets, one 16x16
   OBJ per cell. A cell names the SNES OBJ tiles code, code+1, code+16 and
   code+17 of the six sheets the action staged at code C0 (CD/1323, CD/1314);
   they are packed into four consecutive tiles, a cell of the actors' OBJ
   pool keyed by the two sheets and the code. SNES OBJ palette 0 is GBA
   palette 15. Objects hide while numbers are up (CF/EDB8's $A3D1 gate). */
static uint8_t fx_palette_rev;
