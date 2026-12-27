/* Field windows and what blends inside them. Part of render.c. */

/* The ordinary room layout already separates its authored main and sub
   stacks. Use the live CGADSUB selection for real subscreen pixels. */
static int field_window_subscreen(const WorldState *w, unsigned *outside)
{
    const uint8_t *s = w->events.system;
    unsigned main = s[0xbd7], sub = s[0xbd8], math = s[0xbe0];
    const CtDreamRouteProgram *ds = dream_route_program(w->scene->id);
    const uint8_t *map = ds ? ds->map_data : event_scene_display_seeds[w->scene->id & 511];
    unsigned seed_main = ds ? (map[4] & 7) | ((map[4] & 8) << 1) : map[0];
    unsigned seed_sub = ds ? ((map[4] & 0x70) >> 4) | ((map[4] & 0x80) >> 3) : map[1];
    if (!video || !(sub & 0x17) || (main & sub) || (math & 0x80) || main != seed_main ||
        sub != seed_sub || (g_video.bldcnt & 0xc0) != 0x40) {
        return 0;
    }
    unsigned primary = render_field_plane_mask(main & 7),
             first = render_field_plane_mask(main & math & 7);
    unsigned second = render_field_plane_mask(sub & 7) | (sub & 0x10);
    if ((primary & second) || (first & render_field_plane_mask(main & ~math & 7))) {
        return 0;
    }
    g_video.bldcnt = (uint16_t)(0x40 | first | (second << 8));
    g_video.bldalpha = (math & 0x40) ? 0x0808 : 0x1010;
    /* Outside the color window the source shows only its main screen.
       Keep the handheld's dialogue layer if it shares the OBJ slot. */
    *outside &= ~(second & (event_dialogue_boxed(&w->events) ? 0x0f : 0x1f));
    return 1;
}

/* The window's bounding box: x0, y0, x1, y1 (empty when y0 >= y1). */
static __attribute__((optimize("O2"))) void field_window_box(const uint16_t *lines, int box[4])
{
    box[0] = 240;
    box[1] = 160;
    box[2] = 0;
    box[3] = 0;
    for (int y = 0; y < 160; y++) {
        if (!lines[y]) {
            continue;
        }
        int left = lines[y] >> 8, right = lines[y] & 255;
        if (left < box[0]) {
            box[0] = left;
        }
        if (right > box[2]) {
            box[2] = right;
        }
        if (y < box[1]) {
            box[1] = y;
        }
        box[3] = y + 1;
    }
}

/* The palette rows a field layer shows inside a screen box. */
static unsigned field_layer_rows(const WorldState *w, unsigned layer, const int box[4])
{
    const volatile uint16_t *screen = BG_SCREEN(layer);
    int sx = background_position(w, layer, 0), sy = background_position(w, layer, 1);
    unsigned rows = 0;
    for (int y = (box[1] + sy) >> 3; y <= (box[3] - 1 + sy) >> 3; y++) {
        for (int x = (box[0] + sx) >> 3; x <= (box[2] - 1 + sx) >> 3; x++) {
            uint16_t entry = screen[32 * (y & 31) + (x & 31)];
            if (entry & 1023) {
                rows |= 1u << (entry >> 12);
            }
        }
    }
    return rows;
}

/* SNES colour math adds the sub screen and clamps each channel at 31 before
   master brightness ($0119, INIDISP) scales the sum. The port scales the
   palettes first and the GBA blend clamps afterwards, so a sub screen added
   over a bright main screen stays full white while everything else dims
   (scene 423's beam as the screen fades back to the Ocean Palace). Each sub
   colour channel is capped at the scaled headroom above the darkest main
   colour under the window: exact for that colour, never brighter than the
   uncapped blend. The next flush rebuilds the uncapped palette. */
static __attribute__((noinline)) void field_sub_headroom(const WorldState *w, const uint16_t *lines)
{
    enum { CHANNEL_MAX = 31, FULL_BRIGHTNESS = 15, ROW_COLOURS = 16 };

    unsigned brightness = w->events.system[0x119] & 15;
    unsigned first = g_video.bldcnt & 0x3f, second = (g_video.bldcnt >> 8) & 0x0f;
    unsigned main_rows = 0, sub_rows = 0, low[3] = {CHANNEL_MAX, CHANNEL_MAX, CHANNEL_MAX}, cap[3];
    int box[4];
    if (brightness == FULL_BRIGHTNESS || !second) {
        return;
    }
    field_window_box(lines, box);
    if (box[1] >= box[3]) {
        return;
    }
    for (unsigned i = 0; i < layer_count; i++) {
        if (first & (1u << i)) {
            main_rows |= field_layer_rows(w, i, box);
        } else if (second & (1u << i)) {
            sub_rows |= field_layer_rows(w, i, box);
        }
    }
    if (!sub_rows || (!main_rows && !(first & 0x20))) {
        return;
    }
    for (unsigned row = 0; row < 16; row++) {
        if (!(main_rows & (1u << row))) {
            continue;
        }
        for (unsigned c = 1; c < ROW_COLOURS; c++) {
            uint16_t colour = faded[row * ROW_COLOURS + c];
            for (unsigned k = 0; k < 3; k++) {
                unsigned v = (colour >> (5 * k)) & CHANNEL_MAX;
                if (v < low[k]) {
                    low[k] = v;
                }
            }
        }
    }
    if (first & 0x20) {
        for (unsigned k = 0; k < 3; k++) {
            unsigned v = (faded[0] >> (5 * k)) & CHANNEL_MAX;
            if (v < low[k]) {
                low[k] = v;
            }
        }
    }
    /* faded is already scaled, so the scaled headroom is 31*b/15 less the darkest. */
    for (unsigned k = 0; k < 3; k++) {
        unsigned top = CHANNEL_MAX * brightness / FULL_BRIGHTNESS;
        cap[k] = low[k] < top ? top - low[k] : 0;
    }
    for (unsigned row = 0; row < 16; row++) {
        if (!(sub_rows & (1u << row))) {
            continue;
        }
        uint16_t *colours = faded + row * ROW_COLOURS;
        for (unsigned c = 1; c < ROW_COLOURS; c++) {
            unsigned out = 0;
            for (unsigned k = 0; k < 3; k++) {
                unsigned v = (colours[c] >> (5 * k)) & CHANNEL_MAX;
                out |= (v < cap[k] ? v : cap[k]) << (5 * k);
            }
            colours[c] = (uint16_t)out;
        }
        platform_queue_copy(colours, (volatile void *)(0x05000000u + row * ROW_COLOURS * 2u),
                            ROW_COLOURS / 2u);
    }
    palette_dirty = 1;
}

/* Whether an OBJ's box meets the window on any of its lines. */
static int field_obj_in_window(const OamInfo *part, const uint16_t *lines, const int box[4])
{
    int left = part->x0 < box[0] ? box[0] : part->x0, right = part->x1 > box[2] ? box[2] : part->x1;
    int top = part->y0 < box[1] ? box[1] : part->y0, bottom = part->y1 > box[3] ? box[3] : part->y1;
    if (left >= right) {
        return 0;
    }
    for (int y = top; y < bottom; y++) {
        if (lines[y] && (lines[y] >> 8) < right && (lines[y] & 255) > left) {
            return 1;
        }
    }
    return 0;
}

/* Whether two OBJs' boxes overlap. */
static int field_obj_boxes_meet(const OamInfo *a, const OamInfo *b)
{
    return a->x0 < b->x1 && b->x0 < a->x1 && a->y0 < b->y1 && b->y0 < a->y1;
}

/* Whether every line of an OBJ's box on screen lies inside the window. */
static int field_obj_inside_window(const OamInfo *part, const uint16_t *lines)
{
    int left = part->x0 < 0 ? 0 : part->x0, right = part->x1 > 240 ? 240 : part->x1;
    int top = part->y0 < 0 ? 0 : part->y0, bottom = part->y1 > 160 ? 160 : part->y1;
    for (int y = top; y < bottom; y++) {
        if ((int)(lines[y] >> 8) > left || (int)(lines[y] & 255) < right) {
            return 0;
        }
    }
    return 1;
}

/* The window copies of the previous update (field_wave_window_copy): their keys, and
   the commit serial they were drawn for. A copy whose piece, place, mask slot and
   window lines are unchanged is still in VRAM, so only its OAM entry is written. */
enum { FIELD_WAVE_COPIES = 8 };

static uint32_t field_wave_copy_keys[2][FIELD_WAVE_COPIES], field_wave_copy_serial;
static uint8_t field_wave_copy_count[2], field_wave_copy_page;

/* Puts a semi-transparent copy of OAM entry i's pixels inside the window in front of
   it (field_wave_blend_objects), in 4bpp mask tiles from the mask area's next free
   tile. The piece itself stays as it was and is no longer an actor's for the
   per-pixel mix. Its rows were found by field_wave_blend_objects. */
static void field_wave_window_copy(unsigned i, const uint16_t *lines, int reuse)
{
    enum { SEMI_TRANSPARENT = 0x0400, TILE = 0x03FF, NO_ACTOR = 0xFF };

    const OamInfo *part = oam_info + i;
    const uint16_t *ids;
    const uint32_t *masked;
    unsigned across = (unsigned)(part->x1 - part->x0) / 8,
             down = (unsigned)(part->y1 - part->y0) / 8, tiles = across * down;
    unsigned first = obj_tile_end - MASK_TILES + mask_used, page = field_wave_copy_page;
    uint32_t key = 2166136261u;
    (void)field_obj_piece_rows(oam + i * 4, part, tiles, &ids, &masked);
    key = (key ^ (uint32_t)(uintptr_t)(masked ? (const void *)masked : (const void *)ids)) *
          16777619u;
    key = (key ^ ((uint32_t)(uint16_t)part->x0 | (uint32_t)(uint16_t)part->y0 << 16)) * 16777619u;
    key = (key ^ (tiles | first << 8 | across << 20)) * 16777619u;
    for (int y = part->y0 < 0 ? 0 : part->y0; y < part->y1 && y < 160; y++) {
        key = (key ^ lines[y]) * 16777619u;
    }
    int drawn = 0;
    if (reuse && !masked) {
        for (unsigned k = 0; k < field_wave_copy_count[page ^ 1]; k++) {
            if (field_wave_copy_keys[page ^ 1][k] == key) {
                drawn = 1;
                break;
            }
        }
    }
    if (!drawn) {
        uint32_t *staged = mask_staging + mask_used * 8;
        for (unsigned cell = 0; cell < tiles; cell++) {
            const uint32_t *pixels = masked ? masked + cell * 8 : ct_obj_tile_pool + ids[cell] * 8;
            int x = part->x0 + (int)(cell % across) * 8, top = part->y0 + (int)(cell / across) * 8;
            for (unsigned r = 0; r < 8; r++) {
                int y = top + (int)r;
                staged[cell * 8 + r] =
                    (unsigned)y < 160 ? pixels[r] & nibble8[field_obj_span(lines[y], x)] : 0;
            }
        }
        platform_queue_copy(staged, OBJ_TILES + first * 32, tiles * 8);
    }
    if (field_wave_copy_count[page] < FIELD_WAVE_COPIES) {
        field_wave_copy_keys[page][field_wave_copy_count[page]++] = key;
    }
    mask_used += tiles;
    memmove(oam + (i + 1) * 4, oam + i * 4, (oam_count - i) * 4 * sizeof oam[0]);
    memmove(oam_info + i + 1, oam_info + i, (oam_count - i) * sizeof oam_info[0]);
    ++oam_count;
    oam[i * 4] |= SEMI_TRANSPARENT;
    oam[i * 4 + 2] = (uint16_t)((oam[i * 4 + 2] & ~TILE) | first);
    oam_info[i + 1].actor = NO_ACTOR;
}

/* The wavy sub screen added to the party's OBJs inside a colour window by the GBA's
   own blend, where it can (field_rgb_wave_objects mixes the rest). field_window_subscreen
   puts the sub-screen layer under the main layers as the second target. Here the main
   layers step back one priority and the sub-screen layer takes their old place, in
   front of them and behind the OBJs; it is the first target over the main layers and
   a second target under the OBJs. The OBJs the SNES adds to (palettes 4-7,
   field_obj_tint_eligible) become semi-transparent, so each takes the sub-screen pixel
   beneath it, as C0's colour math does; any other OBJ stays opaque in front of it.
   Outside the window the layer is hidden and colour effects are off, but a
   semi-transparent OBJ blends whatever the window says, so a piece across the window's
   edge gets a semi-transparent copy of its pixels inside the window, in mask tiles,
   just in front of it in OAM; the GBA shows only the front OBJ's pixel and blends it
   with the layer beneath, so inside the window the copy blends and outside the piece
   shows plain. Without mask tiles or OAM entries to spare it returns 0 and
   field_rgb_wave_objects mixes every piece per pixel. This holds while
   no order changes: one sub-screen layer, every other shown layer a first target at
   priority 2 or less, no OBJ at a priority a main layer steps onto, and every OBJ in
   the window in front of the sub-screen layer. Where the sub-screen layer is
   transparent the SNES adds the fixed colour; the GBA blends the OBJ with the layer
   behind instead (shows the main layer plain, as before). Returns 0, changing
   nothing, when it does not hold. */
static __attribute__((noinline)) int field_wave_blend_objects(const WorldState *w,
                                                              const uint16_t *lines)
{
    enum {
        PRIORITY = 0x0C00,
        OBJ_MODE = 0x0C00,
        SEMI_TRANSPARENT = 0x0400,
        HIDDEN = 0x0200,
        AFFINE = 0x0300,
        BPP8 = 0x2000
    };

    enum { WORDS = (OAM_LIMIT + 31) / 32 };

    unsigned first = g_video.bldcnt & 15, second = (g_video.bldcnt >> 8) & 0x3f;
    unsigned shown = (g_video.dispcnt >> 8) & 15, layer = 0, front = 3, steps = 0, i, need = 0,
             copies = 0;
    uint32_t blended[WORDS] = {0}, whole[WORDS] = {0};
    int box[4];
    if (!second || (second & ~15u) || (second & (second - 1))) {
        return 0;
    }
    while (!(second & (1u << layer))) {
        ++layer;
    }
    if (!(first & shown) || (shown & ~first & ~second)) {
        return 0;
    }
    for (i = 0; i < 4; i++) {
        if (first & shown & (1u << i)) {
            unsigned priority = g_video.bgcnt[i] & 3;
            if (priority == 3) {
                return 0;
            }
            if (priority < front) {
                front = priority;
            }
            steps |= 1u << (priority + 1);
        }
    }
    field_window_box(lines, box);
    if (box[1] >= box[3]) {
        return 0;
    }
    /* Every check first, with room for every copy: nothing changes unless all hold.
       The order checks come first: they are cheap and decide most declines. */
    for (i = 0; i < oam_count; i++) {
        const uint16_t *obj = oam + i * 4;
        unsigned priority = (obj[2] & PRIORITY) >> 10;
        if ((obj[0] & AFFINE) == HIDDEN) {
            continue;
        }
        if (steps & (1u << priority)) {
            return 0;
        }
        if (priority > front && field_obj_in_window(oam_info + i, lines, box)) {
            return 0;
        }
    }
    for (i = 0; i < oam_count; i++) {
        const uint16_t *obj = oam + i * 4;
        const OamInfo *part = oam_info + i;
        if ((obj[0] & AFFINE) == HIDDEN || !field_obj_in_window(part, lines, box)) {
            continue;
        }
        if (!field_obj_tint_eligible(&w->events, part->actor)) {
            continue;
        }
        if (obj[0] & OBJ_MODE) {
            return 0;
        }
        blended[i / 32] |= 1u << (i & 31);
        if (field_obj_inside_window(part, lines)) {
            whole[i / 32] |= 1u << (i & 31);
            continue;
        }
        const uint16_t *ids;
        const uint32_t *masked;
        unsigned tiles = (unsigned)(part->x1 - part->x0) / 8 * (unsigned)(part->y1 - part->y0) / 8;
        if ((obj[0] & BPP8) || !field_obj_piece_rows(obj, part, tiles, &ids, &masked)) {
            return 0;
        }
        need += tiles;
        ++copies;
    }
    if (mask_used + need > MASK_TILES || oam_count + copies > OAM_LIMIT) {
        return 0;
    }
    {
        int reuse = field_wave_copy_serial + 1 == g_present_debug[0];
        field_wave_copy_page ^= 1;
        field_wave_copy_count[field_wave_copy_page] = 0;
        field_wave_copy_serial = g_present_debug[0];
        for (i = oam_count; i-- > 0;) {
            if (!(blended[i / 32] & (1u << (i & 31)))) {
                continue;
            }
            if (whole[i / 32] & (1u << (i & 31))) {
                oam[i * 4] |= SEMI_TRANSPARENT;
            } else {
                field_wave_window_copy(i, lines, reuse);
            }
        }
    }
    for (i = 0; i < 4; i++) {
        if (first & shown & (1u << i)) {
            g_video.bgcnt[i] = (uint16_t)(g_video.bgcnt[i] + 1);
        }
    }
    g_video.bgcnt[layer] = (uint16_t)((g_video.bgcnt[layer] & ~3u) | front);
    g_video.bldcnt = (uint16_t)(0x40 | second | ((first | second) << 8));
    return 1;
}

/* The OBJs under the tint layer take its colour from the hardware. One the SNES
   leaves untinted steps in front, to priority 0, unless a field cell drawn in front
   of it covers it (then it keeps its place and takes the colour). OBJs the SNES
   tints (palettes 4-7 with CGADSUB and TM naming OBJs) stay under the layer, except
   where one overlaps a raised OBJ later in OAM: the SNES draws it in front, so it
   steps up too, and so on until no such pair is left. field_tint_objects then
   colours those raised ones through their palette rows. */
static void field_tint_layer_objects(const WorldState *w, const uint16_t *lines)
{
    const uint8_t *s = w->events.system;
    unsigned math = (s[0xbe0] & s[0xbd7] & 0x10) != 0, i, j, changed;
    uint32_t tinted[(OAM_LIMIT + 31) / 32] = {0};
    int box[4];
    field_window_box(lines, box);
    for (i = 0; i < oam_count; i++) {
        uint16_t *obj = oam + i * 4;
        if ((obj[0] & 0x0300) == 0x0200 || !(obj[2] & 0x0C00) ||
            !field_obj_in_window(oam_info + i, lines, box)) {
            continue;
        }
        if (math && field_obj_tint_eligible(&w->events, oam_info[i].actor)) {
            tinted[i / 32] |= 1u << (i & 31);
        } else if (!fx_obj_behind_field(obj, fx_bg_host)) {
            obj[2] &= (uint16_t)~0x0C00;
        }
    }
    do {
        changed = 0;
        for (i = 0; i < oam_count; i++) {
            if (!(tinted[i / 32] & (1u << (i & 31))) || !(oam[i * 4 + 2] & 0x0C00)) {
                continue;
            }
            for (j = i + 1; j < oam_count; j++) {
                if (!(oam[j * 4 + 2] & 0x0C00) && (oam[j * 4] & 0x0300) != 0x0200 &&
                    field_obj_boxes_meet(oam_info + i, oam_info + j)) {
                    oam[i * 4 + 2] &= (uint16_t)~0x0C00;
                    changed = 1;
                    break;
                }
            }
        }
    } while (changed);
}

/* The units' sprites under colour math that is a GBA layer. A windowed tint covers
   every OBJ behind it, so the units it must leave alone step in front of it unless
   scenery or an effect's BG3 covers them; so does every sprite over a BG3 that only
   lights the arena from the sub screen.
   A glow shows inside an OBJ window: copies of the lit units'
   sprites, which are not drawn themselves. */
static __attribute__((noinline)) void fx_math_objects(const WorldState *w, unsigned first,
                                                      unsigned last)
{
    enum { PRIORITY = 0x0C00, OBJ_WINDOW = 0x0800, HIDDEN = 0x0200, AFFINE_BITS = 0x0300 };

    int glow = (g_video.dispcnt & 0x8000) && fx_sprite_glow(w);
    const CtBattleProgram *program = &w->battle.script.program;
    int effect_layer = fx_bg_host != 0xff && !stage_on;
    int low = effect_layer && !fx_bg_behind(w) && (program->bg3_low || !(program->layers & 4));
    int covers = effect_layer && !low && fx_bg_in_front(w);
    if (!w->battle.phase || (!glow && !fx_tint_layer && !low)) {
        return;
    }
    uint32_t units = 0, lit = 0;
    for (unsigned seat = 0; seat < BATTLE_UNITS; seat++) {
        const CtBattleUnit *unit = w->battle.units + seat;
        if (unit->present && unit->actor < 32) {
            units |= 1u << unit->actor;
            lit |= (uint32_t)w->battle.script.unit[seat].lit << unit->actor;
        }
    }
    if (!fx_math_on_sprites(w)) {
        lit = 0;
    }
    for (unsigned k = first; k < last; k++) {
        unsigned actor_index = oam_info[k].actor;
        uint16_t *obj = oam + k * 4;
        if ((obj[0] & AFFINE_BITS) == HIDDEN) {
            continue;
        }
        int is_unit = actor_index < 32 && (units >> actor_index & 1u);
        if (fx_tint_layer && actor_index >= FX_OBJ_TAG && (actor_index & FX_OBJ_UNLIT)) {
            obj[2] &= (uint16_t)~PRIORITY;
            continue;
        }
        int is_lit = is_unit && (lit >> actor_index & 1u);
        /* A lit unit stays behind the layer that glows on it. */
        if (low && !(glow && is_lit) && !fx_obj_behind_field(obj, fx_bg_host)) {
            obj[2] &= (uint16_t)~PRIORITY;
        }
        if (!is_unit) {
            continue;
        }
        if (is_lit) {
            if (glow && oam_count < OAM_LIMIT) {
                memcpy(oam + oam_count * 4, obj, 8);
                oam[oam_count * 4] |= OBJ_WINDOW;
                oam_info[oam_count++] = oam_info[k];
            }
        } else if (fx_tint_layer && !(covers && fx_obj_behind_effect(obj)) &&
                   !fx_obj_behind_field(obj, fx_bg_host)) {
            obj[2] &= (uint16_t)~PRIORITY;
        }
    }
}

/* Half of `front` minus `behind` in each channel, no less than 0: CGADSUB C4. The channels
   are spread over a word with a spare bit above each, which a borrow clears. */
static uint16_t fx_half_difference(uint16_t front, uint16_t behind)
{
    enum { CHANNELS = 0x03E07C1F, SPARE = 0x04008020, HALVES = 0x01E03C0F, CHANNEL_BITS = 5 };

    uint32_t level = (((front | (uint32_t)front << 16) & CHANNELS) | SPARE) -
                     ((behind | (uint32_t)behind << 16) & CHANNELS);
    uint32_t kept = level & SPARE;
    level = (level & (kept - (kept >> CHANNEL_BITS))) >> 1 & HALVES;
    return (uint16_t)(level | level >> 16);
}

enum { FX_SCENE_COLUMNS = 8, FX_SCENE_ROWS = 8 };

/* The palette entry the arena shows at each point of a grid, kept while nothing that
   decides it changes. `settled`: read again after the VBlank that uploads the maps. */
static struct {
    uint32_t revision, uploads;
    uint16_t control[FX_FIELD_LAYERS], scroll[FX_FIELD_LAYERS][2];
    uint8_t layers, settled;
    uint8_t entry[FX_SCENE_ROWS * FX_SCENE_COLUMNS];
} fx_scene;

/* The palette entry a field layer shows at a screen point; 0 where it is clear. */
static unsigned fx_layer_entry(unsigned layer, unsigned x, unsigned y)
{
    enum { CELL_MASK = 7, RING_MASK = 31, FLIP_X = 0x400, FLIP_Y = 0x800, TILE_MASK = 0x3FF };

    unsigned control = g_video.bgcnt[layer];
    const volatile uint16_t *map =
        (const volatile uint16_t *)(0x06000000u + (control >> 8 & 31) * 0x800u);
    const volatile uint32_t *tiles =
        (const volatile uint32_t *)(0x06000000u + (control >> 2 & 3) * 0x4000u);

    x += g_video.scroll[layer][0];
    y += g_video.scroll[layer][1];
    unsigned cell = map[(y >> 3 & RING_MASK) * 32 + (x >> 3 & RING_MASK)];
    unsigned column = (cell & FLIP_X ? ~x : x) & CELL_MASK;
    unsigned row = (cell & FLIP_Y ? ~y : y) & CELL_MASK;
    unsigned pixel = tiles[(cell & TILE_MASK) * 8 + row] >> column * 4 & 15;
    return pixel ? (cell >> 12) * 16 + pixel : 0;
}

/* Read the grid's entries, the front layer first. The effect's picture is no part of the
   scene, nor are the room's lights, whose SNES layer it holds. */
static __attribute__((noinline)) void fx_scene_read(const WorldState *w)
{
    enum { LEFT = 36, TOP = 44, STEP_X = 23, STEP_Y = 13, DEEP_COLOUR = 0x80, PRIORITIES = 4 };

    uint8_t order[FX_FIELD_LAYERS];
    unsigned layers = 0, count = 0;
    int same = fx_scene.revision == w->tile_revision &&
               fx_scene.uploads == g_background_animation_debug[3];

    for (unsigned layer = 0; layer < layer_count; layer++) {
        if (layer != fx_bg_host && !(fx_room_lights >> layer & 1u) &&
            !(g_video.bgcnt[layer] & DEEP_COLOUR)) {
            layers |= 1u << layer;
        }
        same &= fx_scene.control[layer] == g_video.bgcnt[layer] &&
                fx_scene.scroll[layer][0] == g_video.scroll[layer][0] &&
                fx_scene.scroll[layer][1] == g_video.scroll[layer][1];
        fx_scene.control[layer] = g_video.bgcnt[layer];
        fx_scene.scroll[layer][0] = g_video.scroll[layer][0];
        fx_scene.scroll[layer][1] = g_video.scroll[layer][1];
    }
    same &= layers == fx_scene.layers;
    if (same && fx_scene.settled) {
        return;
    }
    fx_scene.settled = (uint8_t)same;
    fx_scene.layers = (uint8_t)layers;
    fx_scene.revision = w->tile_revision;
    fx_scene.uploads = g_background_animation_debug[3];
    for (unsigned priority = 0; priority < PRIORITIES; priority++) {
        for (unsigned layer = 0; layer < layer_count; layer++) {
            if ((layers >> layer & 1u) && (g_video.bgcnt[layer] & 3) == priority) {
                order[count++] = (uint8_t)layer;
            }
        }
    }
    uint8_t *entry = fx_scene.entry;
    for (unsigned row = 0, y = TOP; row < FX_SCENE_ROWS; row++, y += STEP_Y) {
        for (unsigned column = 0, x = LEFT; column < FX_SCENE_COLUMNS; column++, x += STEP_X) {
            unsigned shown = 0;
            for (unsigned k = 0; k < count && !shown; k++) {
                shown = fx_layer_entry(order[k], x, y);
            }
            *entry++ = (uint8_t)shown;
        }
    }
}

/* The field's mean colour over the grid. Clear points count as black. */
static uint16_t fx_scene_mean(const WorldState *w)
{
    enum { POINTS_SHIFT = 6, RED = 0x1F, GREEN = 0x3E0, BLUE = 0x7C00, BLUE_UP = 6 };
    _Static_assert(FX_SCENE_ROWS * FX_SCENE_COLUMNS == 1 << POINTS_SHIFT, "a mean by shifts");

    uint32_t red_blue = 0, green = 0;

    fx_scene_read(w);
    for (unsigned k = 0; k < FX_SCENE_ROWS * FX_SCENE_COLUMNS; k++) {
        if (fx_scene.entry[k]) {
            unsigned colour = faded[fx_scene.entry[k]];
            red_blue += (colour & RED) | (colour & BLUE) << BLUE_UP;
            green += colour & GREEN;
        }
    }
    return (uint16_t)((red_blue & 0xFFFF) >> POINTS_SHIFT | (green >> POINTS_SHIFT & GREEN) |
                      (red_blue >> (16 + POINTS_SHIFT)) << 10);
}

/* Whether the effect's BG3 is inside its windows at a screen point. */
static int fx_bg_window_open(int x, int y)
{
    enum { HEIGHT = 160, REGIONS = 18 };

    const uint32_t *row = fx_win_rows[fx_win_page];
    if (g_video.raster != row) {
        return 1;
    }
    if (y < 0 || y >= HEIGHT) {
        return 0;
    }
    uint32_t spans = fx_win_lines[fx_win_page][y];
    unsigned open = row[REGIONS] >> 16; /* outside; the two windows are its low bytes */
    for (int window = 1; window >= 0; window--) {
        unsigned span = spans >> window * 16 & 0xFFFF;
        if (x >= (int)(span >> 8) && x < (int)(span & 255)) {
            open = row[REGIONS] >> window * 8;
        }
    }
    return open >> fx_bg_host & 1;
}

/* The domes of effects 21, 38 and 81 show BG3 minus the scene behind it, halved. The
   GBA cannot subtract one layer from another, so BG3 takes the difference from the
   arena's mean colour, and each sprite piece inside takes its own difference in a
   spare OBJ palette, in front of BG3. */
static __attribute__((noinline)) void fx_invert_colours(const WorldState *w, unsigned first,
                                                        unsigned last)
{
    enum {
        FIRST_COLOUR = 24,
        LAST_COLOUR = 32,
        ROW = 16,
        PRIORITY = 0x0C00,
        PALETTE_SHIFT = 12,
        HIDDEN = 0x200,
        AFFINE_BITS = 0x300,
        NONE = 0xFF
    };

    if (!fx_bg_shows_inverted(w)) {
        return;
    }
    uint16_t front = faded[FIRST_COLOUR + 1], mean = fx_scene_mean(w);
    uint8_t inverted[ROW];
    memset(inverted, NONE, sizeof(inverted));
    for (unsigned k = first; k < last; k++) {
        uint16_t *obj = oam + k * 4;
        const OamInfo *info = oam_info + k;
        unsigned row = obj[2] >> PALETTE_SHIFT, slot = 0;
        if ((obj[0] & AFFINE_BITS) == HIDDEN ||
            !fx_bg_window_open((info->x0 + info->x1) / 2, (info->y0 + info->y1) / 2)) {
            continue;
        }
        if (inverted[row] == NONE) {
            while (slot < actor_palettes && palette_stamp[slot] == obj_stamp) {
                slot++;
            }
            if (slot == actor_palettes) {
                continue;
            }
            palette_sprite[slot] = 0xffffffffu;
            palette_stamp[slot] = obj_stamp;
            for (unsigned i = 0; i < ROW; i++) {
                faded[256 + slot * ROW + i] = fx_half_difference(front, faded[256 + row * ROW + i]);
            }
            inverted[row] = (uint8_t)slot;
        }
        obj[2] =
            (uint16_t)((obj[2] & ~(PRIORITY | 0xF000)) | (unsigned)inverted[row] << PALETTE_SHIFT);
    }
    for (unsigned i = FIRST_COLOUR; i < LAST_COLOUR; i++) {
        faded[i] = fx_half_difference(faded[i], mean);
    }
}

/* The field colour window as a tint layer (field_tint_layer_wanted): the solid
   layer on top at priority 0, the first blend target over every other layer, OBJ
   and the backdrop, shown only inside the window. */
static void field_tint_layer_registers(const WorldState *w, const uint16_t *lines,
                                       unsigned *outside)
{
    unsigned layer = fx_tint_index, i;
    volatile uint32_t *tile = FX_BG_CHARS + FX_TINT_TILE * 8;
    /* The 8bpp window atlas shares this character block: restate the tile. */
    for (i = 0; i < 8; i++) {
        tile[i] = 0x77777777u;
    }
    g_video.dispcnt |= (uint16_t)(0x100u << layer);
    g_video.bgcnt[layer] = (uint16_t)((2u << 2) | ((unsigned)fx_tint_screen << 8));
    g_video.scroll[layer][0] = g_video.scroll[layer][1] = 0;
    g_video.bldcnt = (uint16_t)((1u << layer) | 0x40 | ((0x3Fu & ~(1u << layer)) << 8));
    g_video.bldalpha = fx_tint_blend.bldalpha;
    g_video.bldy = 0;
    *outside &= ~(1u << layer);
    field_tint_layer_objects(w, lines);
}

/* Polygon colour windows run only during scripted field effects. Keep
   their setup in ROM so audio and sprite loops retain the fast-RAM budget. */
/* A window's corners, given in the source's 256x224 screen, moved to where the stage
   shows the points of the room they lie on. */
static __attribute__((noinline)) void
stage_quad_corners(const WorldState *w, const uint8_t source[8], uint8_t corners[8])
{
    enum { CROP_X = 8, CROP_Y = 32, LAST_COLUMN = 255, LAST_LINE = 223 };

    for (unsigned i = 0; i < 8; i += 2) {
        int x = source[i] - CROP_X + w->camera_x;
        int y = source[i + 1] - CROP_Y + w->camera_y;
        field_to_screen(w, &x, &y);
        x += CROP_X;
        y += CROP_Y;
        corners[i] = (uint8_t)(x < 0 ? 0 : x > LAST_COLUMN ? LAST_COLUMN : x);
        corners[i + 1] = (uint8_t)(y < 0 ? 0 : y > LAST_LINE ? LAST_LINE : y);
    }
}

/* A quad's inclusive source edges, cropped to the view, as one WIN0H word a line. Returns
   bit 0 when every line is the whole screen and bit 1 when any line is lit. */
static __attribute__((noinline, optimize("O2"))) unsigned
field_quad_crop(uint16_t lines[161], const uint16_t source[FIELD_IRIS_LINES])
{
    enum { CROP_X = 8, CROP_Y = 32, VIEW_LINES = 160, WHOLE = 240, QUAD_WHOLE = 1, QUAD_LIT = 2 };

    unsigned differs = 0, any = 0;

    for (unsigned y = 0; y < VIEW_LINES; ++y) {
        unsigned span = source[y + CROP_Y];
        int left = (int)(span & 255) - CROP_X;
        int right = (int)(span >> 8) - CROP_X;
        unsigned line = 0;
        if (left < 0) {
            left = 0;
        }
        if (right >= WHOLE) {
            right = WHOLE - 1;
        }
        if (left <= right && right >= 0 && left < WHOLE) {
            line = (unsigned)left << 8 | (unsigned)(right + 1);
        }
        lines[y] = (uint16_t)line;
        differs |= line ^ WHOLE;
        any |= line;
    }
    lines[VIEW_LINES] = 0;
    return (differs ? 0u : QUAD_WHOLE) | (any ? QUAD_LIT : 0u);
}

static __attribute__((noinline)) void field_quad_registers(const WorldState *w)
{
    unsigned i;
    /* The stage shows a scene's window with its tint layer alone. */
    if (stage_on && !field_tint_window) {
        return;
    }
    if (w->battle.phase || w->sequence.kind >= FIELD_SEQUENCE_BG3 ||
        !(w->events.system[0xbdb] & 0x20) || w->events.system[0xbde] != 0x12) {
        field_rgb_loaded = 0;
    }
    if (!w->battle.phase && w->sequence.kind >= FIELD_SEQUENCE_BG3) {
        const uint8_t *s = w->events.system;
        unsigned main = w->sequence.kind == FIELD_SEQUENCE_BG1 ? s[EVENT_FIELD_TM] : s[0xbd7];
        unsigned sub = s[0xbd8], secondary = 0, primary = 0;
        int crop_x = 8, crop_y = 32;
        uint16_t *lines;
        unsigned inside = 0x3f, outside = 0x3f;
        int y;
        if (w->sequence.kind == FIELD_SEQUENCE_BG1 && video && field_layers != video->bg) {
            crop_x = w->camera_x - (s[0x1d0a] * 8 + (s[0x1d93] & 7));
            crop_y = w->camera_y - (s[0x1d0e] * 8 + (s[0x1d96] & 7));
        }
        iris_page ^= 1;
        lines = iris_lines[iris_page];
        quad_lines_kept = 0;
        field_sequence_build(&w->sequence, iris_source);
        for (y = 0; y < 160; y++) {
            int source_y = y + crop_y;
            if (source_y < 0 || source_y >= FIELD_IRIS_LINES) {
                lines[y] = 0;
                continue;
            }
            unsigned span = iris_source[source_y];
            int l = (int)(span & 255) - crop_x, r = (int)(span >> 8) - crop_x;
            if (l < 0) {
                l = 0;
            }
            if (r > 239) {
                r = 239;
            }
            lines[y] = (uint16_t)(l > r || r < 0 || l >= 240 ? 0 : (l << 8) | (r + 1));
        }
        lines[160] = 0;
        for (i = 0; i < layer_count; i++) {
            unsigned k;
            for (k = 0; k < 1u + layer_merged[i]; k++) {
                unsigned bg = field_layers[i].source[k] >> 1, bit = 1u << bg;
                unsigned mask = main & bit ? s[EVENT_FIELD_TMW] : s[EVENT_FIELD_TSW];
                unsigned selection = bg < 2 ? s[0xbd9] >> (bg * 4) : s[0xbda];
                if (main & bit) {
                    primary |= 1u << i;
                }
                if (sub & bit) {
                    secondary |= 1u << i;
                }
                if (!(mask & bit)) {
                    continue;
                }
                if (!(selection & 2)) {
                    continue;
                }
                /* SNES TMW/TSW mask the selected area. GBA WININ/WINOUT
                   instead enable the layers that should remain visible. */
                if (selection & 1) {
                    outside &= ~(1u << i);
                } else {
                    inside &= ~(1u << i);
                }
            }
        }
        if (w->sequence.kind == FIELD_SEQUENCE_BG23 && main == 4 && sub == 0x13) {
            /* FF9A's BG3-only main screen adds the separate BG1/BG2/OBJ
               stack. Where the circle masks all main planes, show backdrop. */
            for (i = 0; i < layer_count; i++) {
                if (primary & (1u << i)) {
                    g_video.bgcnt[i] &= (uint16_t)~3;
                } else if (field_layers == video->bg) {
                    g_video.bgcnt[i] |= 1;
                }
            }
            g_video.bldcnt = (uint16_t)(0x40 | primary | ((secondary | 0x10) << 8));
            g_video.bldalpha = 0x1010;
            if (!(primary & inside)) {
                inside &= ~(secondary | 0x10);
            }
            if (!(primary & outside)) {
                outside &= ~(secondary | 0x10);
            }
        }
        g_video.dispcnt |= 0x2000;
        g_video.win0v = 160;
        g_video.win0h = lines;
        g_video.winin = (uint16_t)inside;
        g_video.winout = (uint16_t)outside;
        return;
    }
    if (!w->battle.phase && (w->events.system[0xbdb] & 0x20) && w->events.system[0xbde] == 0x12) {
        const uint8_t *s = w->events.system;
        uint16_t *lines;
        int whole, lit;
        unsigned fixed = s[0x121], amount = fixed & 31, targets, inside = 0x3f, outside = 0x1f;
        const uint8_t *xy = s + 0x360;
        uint8_t staged_xy[8];
        int quad = w->sequence.kind != FIELD_SEQUENCE_COLOR;
        if (stage_on) {
            stage_quad_corners(w, xy, staged_xy);
            xy = staged_xy;
        }
        unsigned moved = 0;
        for (unsigned y = 0; y < 8; y++) {
            moved |= quad_lines_xy[y] ^ xy[y];
        }
        if (quad && quad_lines_kept && quad_lines_page == iris_page && !moved) {
            lines = iris_lines[iris_page];
            whole = quad_lines_whole;
            lit = quad_lines_lit;
        } else {
            iris_page ^= 1;
            lines = iris_lines[iris_page];
            if (quad) {
                field_quad_build(iris_source, xy);
            } else {
                field_sequence_build(&w->sequence, iris_source);
            }
            /* FE vertices are source SCREEN coordinates, independent of the
               scrolling field origin. Center-crop256x224 onto240x160. */
            unsigned cover = field_quad_crop(lines, iris_source);
            whole = (int)(cover & 1);
            lit = (int)(cover >> 1);
            quad_lines_kept = (uint8_t)quad;
            quad_lines_page = (uint8_t)iris_page;
            quad_lines_whole = (uint8_t)whole;
            quad_lines_lit = (uint8_t)lit;
            memcpy(quad_lines_xy, xy, sizeof quad_lines_xy);
        }
        targets = render_field_plane_mask(s[0xbe0] & 7) | (s[0xbe0] & 0x20);
        CtTint tint = {(uint8_t)((fixed & 0x20) ? amount : 0),
                       (uint8_t)((fixed & 0x40) ? amount : 0),
                       (uint8_t)((fixed & 0x80) ? amount : 0), (uint8_t)(s[0xbe0] >> 7), 0};
        int composed = 0, alpha = 0, layered = field_tint_window && fx_tint_layer;
        unsigned tinted = 0;
        if (layered) {
            field_tint_layer_registers(w, lines, &outside);
        }
        if (!layered && s[0x119] && s[0xbd8]) {
            composed = field_rgb_backgrounds(w, &tint, lines);
            if (!composed) {
                alpha = field_window_subscreen(w, &outside);
            }
            if (alpha) {
                field_sub_headroom(w, lines);
            }
            if (alpha && s[0x1df9] && s[0x119] == 15) {
                unsigned sub = (g_video.bldcnt >> 8) & 15;
                if (!field_wave_blend_objects(w, lines)) {
                    field_rgb_wave_objects(w, &tint, lines, sub);
                }
            }
        }
        if (!layered && s[0x119] && amount && !alpha && !composed) {
            tinted = field_tint_backgrounds(w, &tint, targets, whole, &inside, &outside);
            targets &= ~tinted;
            if (!tinted && !s[0xbd8]) {
                composed = field_rgb_backgrounds(w, &tint, lines);
            }
        }
        if (amount && (s[0xbe0] & s[0xbd7] & 0x10) && !s[0xbd8] && s[0x119] == 15 &&
            !w->scene->world_map) {
            field_tint_objects(w, &tint, lines, layered);
        }
        if (!composed) {
            field_rgb_loaded = 0;
        }
        g_video.dispcnt |= 0x2000;
        g_video.win0v = 160;
        g_video.win0h = lines;
        g_video.winin = (uint16_t)inside;
        g_video.winout = (uint16_t)outside;
        if (layered) {
            /* field_tint_layer_registers set the blend. */
        } else if (composed || !s[0x119]) {
            g_video.bldcnt = g_video.bldy = 0;
            if (composed) {
                field_rgb_raster(lines);
            }
        } else if (!alpha) {
            g_video.bldcnt = (uint16_t)(targets | ((s[0xbe0] & 0x80) ? 0xc0 : 0x80));
            g_video.bldy = (uint16_t)((amount * 16) / 31);
            /* Nothing exact took a lit subtracting window: from the next frame the
               tint layer shows it with a fitted blend that keeps the hue. */
            if (lit && !tinted && amount && (s[0xbe0] & 0x80)) {
                field_tint_fallback_key = (uint16_t)(fixed | s[0xbe0] << 8);
            }
        }
    }
}
