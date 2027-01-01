/* The field layers: streamed maps, the stage's projected points and background animation. Part of
 * render.c. */

/* entries: metatile -> group number; quads: group*4+corner -> screen entry. */
typedef struct Source {
    const uint16_t *map, *entries, *quads, *original;
    uint16_t width, height;
} Source;

static const CtGbaScene *video;
static const CtGbaBg *field_layers;
static const CtOpeningScene *loaded;
static uint32_t field_load_serial;
static uint8_t vram_mode, layer_count, layer_merged[4];
static uint8_t caption_loaded;
static uint16_t caption_revision;
static Source sources[4][2];

/* Initial views use precomposed ROM maps. Only script-mutated cells need
   this cache now; keep that working set bounded rather than reserving24KiB. */
enum { PAIR_CACHE = 256 };

static uint32_t pair_cache_keys[PAIR_CACHE];
static uint16_t pair_cache_entries[PAIR_CACHE];
static int drawn_x0[4], drawn_y0[4], drawn_x1[4], drawn_y1[4];
static uint32_t drawn_revision;
/* Naming resumes into these saved map rings before their VBlank restore. */
static volatile uint16_t *resume_screens;
static uint8_t fx_field_map_mask, fx_field_map_wanted;
static volatile uint16_t *fx_field_map_saved(unsigned layer);
static void fx_field_map_borrow(unsigned layer);
static void fx_field_maps_publish(void);
static void fx_tint_map_upload(unsigned screen);
static uint8_t map_changed;

static __attribute__((noinline)) volatile uint16_t *field_screen(unsigned i)
{
    if (fx_field_map_mask & (1u << i)) {
        return fx_field_map_saved(i);
    }
    return resume_screens ? resume_screens + i * 1024 : BG_SCREEN(i);
}

enum { BG_ANIMATIONS = 64 };

static uint16_t background_phases[BG_ANIMATIONS];
/* The timed animations hold their phases from tick `background_checked` until
   `background_due`. */
static uint32_t background_checked, background_due;
volatile uint32_t g_background_animation_debug[4];
static void background_palette(const WorldState *w);
static uint8_t stage_on;
/* The stage's own tiles replaced the room's, whose tile animations have nothing to change. */
static uint8_t stage_own_tiles;
/* The Devourer's stage (render_stage.inc): cells of its floor in VRAM, and whether its sky
   and water hold CGRAM rows 3 to 6, which the live page then leaves alone. */
static uint8_t eclipse_tiles_ready, eclipse_colours_shown;

enum { ECLIPSE_FIRST_BANK = 3, ECLIPSE_SKY_BANK = 4, ECLIPSE_LAST_BANK = 6 };

static __attribute__((noinline)) void fx_pool_tiles_changed(unsigned first, unsigned count);
static __attribute__((noinline)) void fx_pair_colours_follow(unsigned banks);
static const CtGbaScene *fx_pair_colours_video;
static void stream_shake_edges(const WorldState *w);

/* Source tile DMA becomes small native tile uploads at VBlank. Dynamic
   tiles have private slots, including tiles blank in the initial pose. */
static __attribute__((noinline, optimize("O2"))) void background_animation(WorldState *w)
{
    unsigned i, uploads = 0;
    background_palette(w);
    if (!video) {
        return;
    }
    if (!stage_on) {
        stream_shake_edges(w);
    }
    const uint32_t tick = w->background_frame;
    const int timed = tick < background_checked || tick >= background_due;
    if (timed) {
        background_checked = tick;
        background_due = UINT32_MAX;
    }
    const unsigned animations = stage_own_tiles ? 0 : video->animation_count;
    for (i = 0; i < animations && i < BG_ANIMATIONS; i++) {
        const CtGbaAnim *a = video->animations + i;
        unsigned f, k;
        if (a->drivers[0]) {
            const uint8_t *phase = w->events.system + CT_FIELD_TILE_PHASES - 1;
            f = phase[a->drivers[0]] & (a->first_count - 1);
            if (a->drivers[1]) {
                f += phase[a->drivers[1]] * a->first_count;
            }
            f &= a->frame_count - 1;
        } else {
            unsigned left;
            if (!timed) {
                continue;
            }
            f = field_animation_hold(a->durations, a->frame_count, tick, &left);
            if (left < background_due - tick) {
                background_due = tick + left;
            }
        }
        if (background_phases[i] == f) {
            continue;
        }
        background_phases[i] = (uint16_t)f;
        for (k = 0; k < a->tile_count;) {
            unsigned n = 1;
            while (k + n < a->tile_count && a->destinations[k + n] == a->destinations[k] + n) {
                ++n;
            }
            fx_pool_tiles_changed(a->destinations[k], n);
            platform_queue_copy(a->tiles + (f * a->tile_count + k) * 8,
                                (volatile void *)(0x06000000u + a->destinations[k] * 32u), n * 8);
            k += n;
            ++uploads;
        }
    }
    g_background_animation_debug[0] = w->background_frame;
    g_background_animation_debug[1] = video->animation_count;
    g_background_animation_debug[2] = uploads;
    g_background_animation_debug[3] += uploads;
    for (i = 0; i < 3; i++) {
        w->tile_damage[i][0] = w->tile_damage[i][1] = 0xffff;
        w->tile_damage[i][2] = w->tile_damage[i][3] = 0;
    }
}

/* Unfaded BG (0..255) and OBJ (256..511) palettes, and the faded copy the
   VBlank uploads (palette fades keep the hardware color math available). */
static uint16_t palette[512] __attribute__((aligned(4))), faded[512] __attribute__((aligned(4)));
static uint8_t palette_dirty, faded_level = 0xff;
static uint16_t faded_flash = 0xffff;
/* An effect with CD/2D4A's COLDATA bands (Frog Squash, Aura Whirl) keeps its BG3
   colours in a private bank for the band raster and leaves the field CGRAM live. So
   does one whose picture shows beside the room's lights (fx_lights_kept). */
static uint16_t fx_bg_key = 0xffff;
/* FE's subtracting colour (COLDATA | CGADSUB << 8) whose exact paths failed. */
static uint16_t field_tint_fallback_key;
static uint8_t fx_bg_banded;
/* CGRAM 24-31 hold an effect picture's colours, not the room's. */
static uint8_t fx_bg_colours_loaded;

static int fx_bg_colour(unsigned i)
{
    return fx_bg_colours_loaded && !fx_bg_banded && i >= 24 && i < 32;
}

/* Original scenes use the shared tile dictionary and palette animation records.
   DS route scenes have a dictionary of their own and never index those tables. */
static unsigned original_video_index(void)
{
    /* The last answer stands until the scene changes: the division is slow, and a frame
       asks several times. */
    static const CtGbaScene *asked;
    static uint16_t answer = CT_OPENING_SCENE_COUNT;

    if (video != asked) {
        uintptr_t offset = (uintptr_t)video - (uintptr_t)ct_gba_scenes;
        asked = video;
        answer = offset < sizeof(ct_gba_scenes) && offset % sizeof(*video) == 0
                     ? (uint16_t)(offset / sizeof(*video))
                     : CT_OPENING_SCENE_COUNT;
    }
    return answer;
}

/* Logical tile number -> entry of the scene's tile dictionary. */
static const uint16_t *field_tile_indices(const CtOpeningScene *scene, unsigned index)
{
    return index < CT_OPENING_SCENE_COUNT ? ct_bg_tile_indices[index]
                                          : dream_field_tile_indices(scene->id);
}

static const CtMapPalette *field_palette_record(void)
{
    unsigned index = original_video_index();
    return index < CT_OPENING_SCENE_COUNT ? ct_map_palettes + index : 0;
}

_Static_assert(!((offsetof(WorldState, events) + offsetof(EventVm, system)) & 3),
               "The live CGRAM page is read by words");

/* The first background colour a hit holds for a boss drawn on the arena
   (battle_body_flash_show); CT_TINT_BODY_END while none does. */
static uint8_t body_flash_first = CT_TINT_BODY_END;
static uint16_t body_flash_shown;

/* Tiles of merged layers have palette rows of their own, whose colours copy the map's. */
static void merged_colours_follow(void)
{
    const CtMapPalette *map = field_palette_record();

    for (unsigned i = 0; map && i < map->binding_count; i++) {
        const CtPaletteBinding *b = map->bindings + i;
        if (!fx_bg_colour(b->destination)) {
            palette[b->destination] = palette[b->source];
        }
    }
}

static __attribute__((optimize("O2"))) void background_palette(const WorldState *w)
{
    int changed = 0;
    /* Overworld CGRAM belongs to the world ambient engine. Field event
       palette seeds describe interior maps and do not initialize its colours. */
    if (w->scene->world_map) {
        return;
    }
    /* The live CGRAM page includes literal writes and 2E ramps. A subsequent
       room load clears the mask and restores its own base palette. */
    const EventVm *v = &w->events;
    /* A byte of marks at a time: none, all eight (four colour pairs as words), or each. */
    for (unsigned m = 0; m < 16; m++) {
        unsigned marks = v->system[0x3a00 + m], i = m * 8;
        if (!marks || (m == 3 && fx_bg_colour(24))) {
            continue; /* 24-31: the effect's, while it shows */
        }
        if (i + 8 > body_flash_first && i < CT_TINT_BODY_END) {
            continue;
        }
        if (eclipse_colours_shown && m / 2 >= ECLIPSE_FIRST_BANK && m / 2 <= ECLIPSE_LAST_BANK) {
            continue;
        }
        const PlatformWord *src = (const PlatformWord *)(const void *)(v->system + 0x2200 + i * 2);
        PlatformWord *to = (PlatformWord *)(void *)(palette + i);
        if (!((src[0] ^ to[0]) | (src[1] ^ to[1]) | (src[2] ^ to[2]) | (src[3] ^ to[3]))) {
            continue;
        }
        if (marks == 0xFF) {
            for (unsigned k = 0; k < 4; k++) {
                uint32_t c = src[k];
                if (to[k] != c) {
                    to[k] = c;
                    changed |= 1 << m;
                }
            }
            continue;
        }
        for (; marks; marks >>= 1, i++) {
            if (marks & 1) {
                uint16_t c = (uint16_t)(v->system[0x2200 + i * 2] | v->system[0x2201 + i * 2] << 8);
                if (palette[i] != c) {
                    palette[i] = c;
                    changed |= 1 << m;
                }
            }
        }
    }
    if (changed) {
        merged_colours_follow();
        fx_pair_colours_follow((unsigned)changed);
        palette_dirty = 1;
    }
}

static uint16_t oam[512] __attribute__((aligned(4))), oam_sorted[512] __attribute__((aligned(4)));
static uint16_t iris_source[224], iris_lines[2][161];
/* The FE quad's cropped window lines stay in their page while its four vertices
   do not move (a beam held for thousands of frames). Every other writer of the
   pages clears quad_lines_kept. */
static uint8_t quad_lines_kept, quad_lines_page, quad_lines_whole, quad_lines_lit;
static uint8_t quad_lines_xy[8];
static unsigned iris_page;
static unsigned oam_count;

/* Every OBJ emitted this frame: where its opaque pixels come from (origin
   mx,my), the screen rectangle it covers, its own GBA priority and its actor.
   `mask` is zero for non-actor objects; for an actor piece it is the piece's
   list of ct_obj_tile_pool IDs, or, tagged with bit 0, a dissolving piece's
   live 4bpp rows. Tiles run row by row across the piece either way. */
typedef struct OamInfo {
    const void *mask;
    int16_t x0, y0, x1, y1, mx, my;
    uint8_t priority, actor;
    uint16_t extent;
} OamInfo;

typedef char OamInfoFootprint[sizeof(OamInfo) == 20 ? 1 : -1];
extern const uint8_t ct_obj_piece_extents[][4];
static OamInfo oam_info[OAM_LIMIT];
/* The boss stage (src/battle/battle_stage.c) replaces the field's camera subtraction. */
static uint8_t stage_flame_bank;
/* A windowed tint with no layer left for it (stage, effect layer showing): inside the
   tinted region the scenery layers hide and the backdrop takes the tint colour, which
   the characters (and the effect layer, when the program says) are added onto. On this
   dark room a full fixed-colour add saturates to nearly that colour anyway. */
static uint8_t stage_backdrop_tint;
static uint8_t stage_flame_bldy; /* an effect's BLDY on the BGs: 0-16, 0x40 set to darken */

/* Slot 9 is the stage's heal numbers; the side candlestands' OBJs take 8. */
enum { STAGE_FLAME_PALETTE = 10, STAGE_STAND_PALETTE = 8 };

static void stage_stand_colours(uint16_t *to, const uint16_t *from, unsigned bldy);
static CtStageCamera stage_camera;

/* Projecting divides, and actors and effects ask for the same few points all frame.
   Cleared whenever the camera or the hover moves. */
typedef struct StagePoint {
    int16_t wx, wy, sx, sy;
    uint8_t size, valid;
} StagePoint;

enum { STAGE_POINT_CACHE = 256 };

static StagePoint stage_points[STAGE_POINT_CACHE];
static uint8_t stage_point_generation = 1;

static inline __attribute__((always_inline)) unsigned stage_point_slot(int world_x, int world_y)
{
    unsigned hash = (unsigned)world_x ^ ((unsigned)world_x >> 4) ^ ((unsigned)world_y << 1) ^
                    ((unsigned)world_y >> 3);
    return hash & (STAGE_POINT_CACHE - 1);
}

static void stage_points_clear(void)
{
    if (!++stage_point_generation) {
        memset(stage_points, 0, sizeof(stage_points));
        stage_point_generation = 1;
    }
}

static void stage_point_forget(int world_x, int world_y)
{
    StagePoint *point = stage_points + stage_point_slot(world_x, world_y);
    if (point->wx == world_x && point->wy == world_y) {
        point->valid = 0;
    }
}

/* Magus's feet this frame: his own placement, which everything on him follows. */
static int16_t stage_boss_x, stage_boss_y;
static uint8_t stage_boss_on, stage_boss_actor;

enum { STAGE_EFFECT_UNIT_REACH = 64 };

enum { STAGE_MODEL_SHRINK = 128 }; /* /256: Magus's 3-D triangles on the stage */
#ifdef CTA_VERIFY_STAGE_POINTS
volatile uint32_t g_stage_point_checks[2];
#endif

static __attribute__((noinline)) void stage_point_fill(StagePoint *point, int world_x, int world_y)
{
    int screen_x, screen_y;
    int boss = stage_boss_on && world_x == stage_boss_x && world_y == stage_boss_y;
    if (boss) {
        stage_project_boss(&stage_camera, world_x, world_y, &screen_x, &screen_y);
        point->size = 0;
    } else {
        point->size = (uint8_t)stage_project(&stage_camera, world_x, world_y, &screen_x, &screen_y);
    }
    point->wx = (int16_t)world_x;
    point->wy = (int16_t)world_y;
    point->sx = (int16_t)screen_x;
    point->sy = (int16_t)screen_y;
    point->valid = stage_point_generation;
}

/* In the cartridge, not a work bank: field_to_screen calls it while the frame's window
   or mask code may hold the work bank. */
static __attribute__((noinline)) const StagePoint *stage_point(int world_x, int world_y)
{
    StagePoint *point = stage_points + stage_point_slot(world_x, world_y);

    if (point->valid != stage_point_generation || point->wx != world_x || point->wy != world_y) {
        stage_point_fill(point, world_x, world_y);
    }
#ifdef CTA_VERIFY_STAGE_POINTS
    {
        int screen_x, screen_y;
        unsigned size;
        int boss = stage_boss_on && world_x == stage_boss_x && world_y == stage_boss_y;
        if (boss) {
            stage_project_boss(&stage_camera, world_x, world_y, &screen_x, &screen_y);
            size = 0;
        } else {
            size = stage_project(&stage_camera, world_x, world_y, &screen_x, &screen_y);
        }
        ++g_stage_point_checks[0];
        if (point->sx != screen_x || point->sy != screen_y || point->size != size) {
            ++g_stage_point_checks[1];
        }
    }
#endif
    return point;
}

/* The combatants' feet this frame, gathered once (stage_update). */
static int16_t stage_unit_x[11], stage_unit_y[11];
static unsigned stage_unit_count;
/* The screen shift that puts the arena-space windows and effect layer on the target:
   where the stage draws it, less where the flat arena would. */
static int16_t stage_effect_dx, stage_effect_dy;

static inline __attribute__((always_inline)) void stage_anchor_point(const StagePoint *point,
                                                                     int dx, int dy, int *x, int *y)
{
    if (point->size != CT_STAGE_SIZE_NATURAL) {
        int scale = stage_size_scale(point->size);
        dx = dx * scale >> 8;
        dy = dy * scale >> 8;
    }
    *x = point->sx + dx;
    *y = point->sy + dy;
}

/* A point on the stage that belongs to no combatant. In Magus's room the perspective grows
   without bound toward the viewer, so a point nearer than the front seat goes on at natural
   size. The Devourer's arena limits every point itself. */
static void stage_bare_point(int world_x, int world_y, int *x, int *y)
{
    enum { FRONT_SEATS_Y = 208 };

    int past = stage_camera.room == CT_STAGE_MAGUS && world_y > FRONT_SEATS_Y
                   ? world_y - FRONT_SEATS_Y
                   : 0;
    const StagePoint *point = stage_point(world_x, world_y - past);

    *x = point->sx;
    *y = point->sy + past;
}

/* A weighted sum over its total weight, to the nearest pixel: the total is reduced to the
   reciprocal table's range, which keeps it to under half a percent, for a tenth of the
   division routine's cost. */
static inline __attribute__((always_inline)) int stage_weighted_mean(int sum, unsigned total)
{
    enum { TABLE_MOST = 255, HALF = 1 << 15 };

    while (total > TABLE_MOST * 16) {
        total >>= 4;
        sum >>= 4;
    }
    while (total > TABLE_MOST) {
        total >>= 1;
        sum >>= 1;
    }
    return (sum * (int)ct_battle_window_reciprocal[total] + HALF) >> 16;
}

/* A point on the stage, drawn between the places the combatants in reach give it, each
   counting by how near it is. An effect on a combatant is that one's; one that travels
   between two passes over without the jump of following the nearest alone. Past half the
   reach the bare stage takes over evenly. */
static __attribute__((noinline, optimize("O2"))) void
stage_blend_anchors(const int16_t *unit_x, const int16_t *unit_y, unsigned count, int *x, int *y)
{
    enum {
        WEIGHT_SHIFT = 12,
        BARE_FROM = STAGE_EFFECT_UNIT_REACH / 2,
        BARE_SPAN = STAGE_EFFECT_UNIT_REACH - BARE_FROM
    };

    const int from_x = *x, from_y = *y;
    int sum_x = 0, sum_y = 0, nearest = STAGE_EFFECT_UNIT_REACH;
    unsigned total = 0;

    for (unsigned i = 0; i < count; ++i) {
        int dx = from_x - unit_x[i];
        int place_x, place_y, weight;

        /* Most combatants are out of reach across alone. */
        if ((unsigned)(dx + STAGE_EFFECT_UNIT_REACH) > 2 * STAGE_EFFECT_UNIT_REACH) {
            continue;
        }
        int dy = from_y - unit_y[i];
        int distance = __builtin_abs(dx) + __builtin_abs(dy);
        if (distance >= STAGE_EFFECT_UNIT_REACH) {
            continue;
        }
        const StagePoint *point = stage_point(unit_x[i], unit_y[i]);
        if (!distance) {
            *x = point->sx;
            *y = point->sy;
            return;
        }
        if (distance < nearest) {
            nearest = distance;
        }
        weight = (STAGE_EFFECT_UNIT_REACH - distance) * ct_battle_window_reciprocal[distance + 1] >>
                 WEIGHT_SHIFT;
        weight = weight * weight + 1;
        stage_anchor_point(point, dx, dy, &place_x, &place_y);
        sum_x += (place_x - from_x) * weight;
        sum_y += (place_y - from_y) * weight;
        total += (unsigned)weight;
    }
    if (!total) {
        stage_bare_point(from_x, from_y, x, y);
        return;
    }
    int own_x = from_x + stage_weighted_mean(sum_x, total);
    int own_y = from_y + stage_weighted_mean(sum_y, total);
    if (nearest > BARE_FROM) {
        int bare_x, bare_y;

        stage_bare_point(from_x, from_y, &bare_x, &bare_y);
        own_x = bare_x + (own_x - bare_x) * (STAGE_EFFECT_UNIT_REACH - nearest) / BARE_SPAN;
        own_y = bare_y + (own_y - bare_y) * (STAGE_EFFECT_UNIT_REACH - nearest) / BARE_SPAN;
    }
    *x = own_x;
    *y = own_y;
}

/* On the stage a point is drawn relative to the combatants it is near (within 64 field
   pixels): their projected feet plus the offset, at their size. So an effect on a target
   stays centred on it however the staging moved the target. */
static __attribute__((noinline)) void field_to_screen(const WorldState *w, int *x, int *y)
{
    if (stage_on) {
        stage_blend_anchors(stage_unit_x, stage_unit_y, stage_unit_count, x, y);
        return;
    }
    *x -= w->camera_x;
    *y -= w->camera_y;
}

/* A combatant's own feet are its place, whoever else stands in reach: what
   stage_blend_anchors gives for them, without weighing the others. */
static int stage_combatant_place(int *x, int *y)
{
    for (unsigned i = 0; i < stage_unit_count; ++i) {
        if (stage_unit_x[i] == *x && stage_unit_y[i] == *y) {
            const StagePoint *point = stage_point(*x, *y);

            *x = point->sx;
            *y = point->sy;
            return 1;
        }
    }
    return 0;
}

/* Dactyl Nest and Tyranno Lair place the red star at row 48 (82 AB,
   8B x 02). Keep the seven-pixel light in the sky above the party after
   the handheld crop. Its scripted flight retains its original travel. */
static int field_actor_y(const WorldState *w, const EventActor *actor)
{
    enum { NEST = 295, LAIR = 301, STAR = 7 + 0xAB, SKY_INSET = 32 };
    if (actor->sprite == STAR && (w->scene->id == NEST || w->scene->id == LAIR)) {
        return actor->y + SKY_INSET;
    }
    return actor->y;
}

static __attribute__((noinline)) int actor_outside_view(const WorldState *w, const EventActor *a,
                                                        const CtOpeningSprite *s)
{
    int x = a->x - s->anchor_x - w->camera_x;
    int y = field_actor_y(w, a) - s->anchor_y - w->camera_y;
    return x + s->width < 0 || x >= CTA_SCREEN_W || y + s->height < 0 || y >= CTA_SCREEN_H;
}

static __attribute__((noinline)) void actor_to_screen(const WorldState *w, const EventActor *actor,
                                                      int *x, int *y)
{
    *x = actor->x;
    *y = field_actor_y(w, actor);
    if (!stage_on || !stage_combatant_place(x, y)) {
        field_to_screen(w, x, y);
    }
    if (w->scene->id == CT_DREAM_BATTLE_SCENE && w->battle.phase &&
        actor->sprite == 256 + CT_DREAM_SCHALA) {
        /* Schala's separate cell sits on the boss's background art. */
        enum { ECLIPSE_SCHALA_DROP = 10 };

        *y += ECLIPSE_SCHALA_DROP;
    }
}

static int wrap_cell(int n, int size)
{
    while (n < 0) {
        n += size;
    }
    while (n >= size) {
        n -= size;
    }
    return n;
}

/* Map queries run while the field bank owns loading and field drawing. */
static __attribute__((section(".fast_field"), target("arm"))) uint16_t source_entry(const Source *s,
                                                                                    int cx, int cy)
{
    int mx = cx >> 1, my = cy >> 1;
    while (mx < 0) {
        mx += s->width;
    }
    while (my < 0) {
        my += s->height;
    }
    while (mx >= s->width) {
        mx -= s->width;
    }
    while (my >= s->height) {
        my -= s->height;
    }
    return s->quads[s->entries[s->map[my * s->width + mx]] * 4 + ((cy & 1) << 1) + (cx & 1)];
}

/* Two SNES sub-layers in one GBA layer: overlapping chips use the composite
   tile the extractor generated; a combination it never saw shows the front. */
static __attribute__((section(".fast_field"), target("arm"))) uint16_t composite(uint16_t front,
                                                                                 uint16_t back)
{
    uint32_t key = (uint32_t)front << 16 | back;
    const uint32_t *keys = video->pair_keys;
    unsigned lo = 0, hi = video->pair_count,
             slot = (front ^ (back << 3) ^ (front >> 6) ^ (back >> 5)) & (PAIR_CACHE - 1);
    uint16_t entry;
    if (pair_cache_keys[slot] == key) {
        return pair_cache_entries[slot];
    }
    while (lo < hi) {
        unsigned mid = (lo + hi) >> 1;
        if (keys[mid] < key) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    entry = lo < video->pair_count && keys[lo] == key ? video->pair_entries[lo] : front;
    pair_cache_keys[slot] = key;
    pair_cache_entries[slot] = entry;
    return entry;
}

/* C0:9521: a layer with its own scroll raises no row updates, so it repeats what the
   room load copied (C0:794E). A layer over 16 metatiles wide gets a 64x32 tilemap, which
   holds its first 32 rows only. Bit n of the mask marks GBA layer n. */
static uint8_t fixed_row_layers;

static int layer_row(unsigned layer, int cy)
{
    enum { TILEMAP_ROWS = 32 };

    return fixed_row_layers & (1u << layer) ? cy & (TILEMAP_ROWS - 1) : cy;
}

/* Whether the map header gives a wide source layer its own scroll ($1D35). */
static int layer_repeats_rows(const WorldState *w, unsigned bg)
{
    enum { DETACHED_BG2 = 0x10, NARROW_WIDTH = 16 };

    if (!bg || w->scene->world_map || video->map_w[bg] <= NARROW_WIDTH) {
        return 0;
    }
    return (w->scene->scroll[0] & (DETACHED_BG2 << (bg - 1))) || w->scene->scroll[bg];
}

/* One row of a source layer, read from left to right. */
typedef struct SourceRow {
    const uint16_t *first, *end, *metatile;
    const uint16_t *cells; /* The metatile's two screen entries in this row. */
    const Source *source;
    unsigned corner;
} SourceRow;

static inline __attribute__((always_inline)) void source_row_metatile(SourceRow *r)
{
    r->cells = r->source->quads + r->source->entries[*r->metatile] * 4 + r->corner;
}

static inline __attribute__((always_inline)) void source_row_start(SourceRow *r, const Source *s,
                                                                   int cx, int cy)
{
    r->source = s;
    r->corner = ((unsigned)cy & 1) << 1;
    r->first = s->map + wrap_cell(cy >> 1, s->height) * s->width;
    r->end = r->first + s->width;
    r->metatile = r->first + wrap_cell(cx >> 1, s->width);
    source_row_metatile(r);
}

/* The entry at `cx`; calls step through consecutive columns. */
static inline __attribute__((always_inline)) uint16_t source_row_next(SourceRow *r, int cx)
{
    unsigned right = (unsigned)cx & 1;
    uint16_t entry = r->cells[right];

    if (right) {
        if (++r->metatile == r->end) {
            r->metatile = r->first;
        }
        source_row_metatile(r);
    }
    return entry;
}

static __attribute__((noinline, optimize("O2"), section(".fast_field"), target("arm"))) void
draw_cells_slow(unsigned i, int x0, int x1, int y0, int y1)
{
    volatile uint16_t *screen = field_screen(i);
    unsigned merged = layer_merged[i] != 0;

    if (x0 >= x1) {
        return;
    }
    for (int cy = y0; cy < y1; cy++) {
        volatile uint16_t *row = screen + ((unsigned)cy & 31) * 32;
        int source_row = layer_row(i, cy);
        SourceRow front, back;
        source_row_start(&front, &sources[i][0], x0, source_row);
        source_row_start(&back, &sources[i][merged], x0, source_row);
        for (int cx = x0; cx < x1; cx++) {
            uint16_t e = source_row_next(&front, cx);
            if (merged) {
                uint16_t b = source_row_next(&back, cx);
                if (!e) {
                    e = b;
                } else if (b) {
                    e = composite(e, b);
                }
            }
            row[(unsigned)cx & 31] = e;
        }
    }
}

void render_field_plane_map(unsigned plane, int column, int row, uint16_t map[32 * 32])
{
    enum { CELLS = 32 };

    platform_frame_bank(PLATFORM_BANK_FIELD);
    memset(map, 0, CELLS * CELLS * sizeof *map);
    for (unsigned i = 0; i < layer_count; i++) {
        for (unsigned k = 0; k < 1u + layer_merged[i]; k++) {
            if (field_layers[i].source[k] >> 1 != plane) {
                continue;
            }
            for (int at = 0; at < CELLS * CELLS; at++) {
                uint16_t entry = source_entry(&sources[i][k], column + at % CELLS, row + at / CELLS);
                if (entry) {
                    map[at] = entry;
                }
            }
        }
    }
}

static unsigned field_art_source(const CtGbaBg *layer, unsigned index)
{
    unsigned source = layer->source[index];
    return layer->pad == FIELD_SEQUENCE_BG1_COPY ? source & 1 : source;
}

static __attribute__((noinline)) int field_wave_layer(const WorldState *w, unsigned layer)
{
    if (w->scene->world_map || w->battle.phase || w->caption.enabled) {
        return 0;
    }
    if (field_layers[layer].pad == FIELD_SEQUENCE_BG1_COPY) {
        return 1;
    }
    return w->events.system[0x1df9] && (field_layers[layer].source[0] >> 1) == 2 &&
           (!layer_merged[layer] || (field_layers[layer].source[1] >> 1) == 2);
}

static __attribute__((noinline)) void draw_cells(unsigned i, int x0, int x1, int y0, int y1)
{
    int y, x, width = video->screen_w[i], height = video->screen_h[i];
    const uint16_t *initial = video->screen_maps[i];
    volatile uint16_t *screen = field_screen(i);
    if (field_layers != video->bg || !initial || !width || !height) {
        draw_cells_slow(i, x0, x1, y0, y1);
        return;
    }
    for (y = y0; y < y1; y++) {
        unsigned row = (unsigned)wrap_cell(layer_row(i, y), height);
        for (x = x0; x < x1;) {
            int sx = wrap_cell(x, width), dx = x & 31, n = x1 - x;
            if (n > width - sx) {
                n = width - sx;
            }
            if (n > 32 - dx) {
                n = 32 - dx;
            }
            screen_map_copy(initial, row, (unsigned)sx, screen + ((unsigned)y & 31) * 32 + dx,
                            (unsigned)n);
            x += n;
        }
    }
    if (!map_changed) {
        return;
    }
    /* Check once per16px metatile; script-mutated cells still use the
       original compositor, while unchanged cells come straight from ROM. */
    for (y = y0 >> 1; y <= (y1 - 1) >> 1; y++) {
        for (x = x0 >> 1; x <= (x1 - 1) >> 1; x++) {
            unsigned k, changed = 0;
            for (k = 0; k < 1u + layer_merged[i]; k++) {
                const Source *s = &sources[i][k];
                int source_row = layer_row(i, y * 2) >> 1;
                unsigned at = (unsigned)(wrap_cell(source_row, s->height) * s->width +
                                         wrap_cell(x, s->width));
                if (s->map != s->original && s->map[at] != s->original[at]) {
                    changed = 1;
                }
            }
            if (changed) {
                int left = x * 2, top = y * 2, right = left + 2, bottom = top + 2;
                if (left < x0) {
                    left = x0;
                }
                if (top < y0) {
                    top = y0;
                }
                if (right > x1) {
                    right = x1;
                }
                if (bottom > y1) {
                    bottom = y1;
                }
                draw_cells_slow(i, left, right, top, bottom);
            }
        }
    }
}

/* Called only per layer/axis, outside the streamed-cell loops. Keep this
   small coordinator in ROM so fast RAM remains available to the pixel,
   OBJ and audio loops. noinline also prevents copies into IWRAM callers. */
static __attribute__((noinline)) int background_position(const WorldState *w, unsigned layer,
                                                         unsigned axis)
{
    unsigned bg = field_layers[layer].source[0] >> 1;
    int camera = axis ? w->camera_y : w->camera_x;
    int fixed;
    /* C0:75E9 copies BG1 from the coarse camera origin and resets BG2's
       fine scroll. Keep the handheld crop relative to the field camera. */
    if (field_layers[layer].pad == FIELD_SEQUENCE_BG1_COPY) {
        return camera - (w->events.system[0x1d93 + axis * 3] & 7);
    }
    if ((!layer_merged[layer] || (field_layers[layer].source[1] >> 1) == bg) &&
        (w->sequence.kind == FIELD_SEQUENCE_BG3 || w->sequence.kind == FIELD_SEQUENCE_BG23) &&
        field_sequence_scroll(&w->sequence, &w->events, bg, axis, &fixed)) {
        return fixed;
    }
    if (w->scene->world_map && w->ambient.active && bg < 2) {
        unsigned reg = axis ? OW_BG1_SCROLL_Y : OW_BG1_SCROLL_X;
        int base =
            (int)(axis ? world_ambient_camera_y(&w->ambient) : world_ambient_camera_x(&w->ambient));
        int value = (int)world_ambient_word(&w->ambient, reg + bg * 2);
        /* Each register wraps at the map's $600x$400 on its own; take the
           layers' offset as the shortest one, so a wrap moves no layer. */
        int span = axis ? 0x400 : 0x600, offset = (value - base) % span;
        if (offset >= span / 2) {
            offset -= span;
        } else if (offset < -span / 2) {
            offset += span;
        }
        return camera + offset;
    }
    if (bg && (w->events.system[0x1d35] & (1u << bg))) {
        /* The Mountain of Woe mask is centred on (128,128) in its
           detached 16 by 16 metatile map. Crop it about the LCD centre. */
        enum { WOE_FIRST = 392, WOE_LAST = 394, MASK_CENTRE = 128 };
        if (bg == 2 && w->scene->id >= WOE_FIRST && w->scene->id <= WOE_LAST) {
            return w->background_scroll[bg][axis] + MASK_CENTRE - (axis ? 80 : 120);
        }
        fixed = w->background_scroll[bg][axis] +
                ((w->events.system[0x1d36] & (1u << bg))
                     ? 0
                     : camera - w->background_scroll[0][axis] - w->background_origin[axis]);
    }
    /* C0/A397, C0/93F5: map header bit $40 is the half-camera mode. BG2's counter
       steps on every other pixel of its motion, so a sky or moon drifts behind
       the map. Halve the SNES view's position; the crop stays added once. */
    else if (bg == 1 && (w->scene->scroll[0] & 0x40)) {
        int crop = axis ? 12 : 8,
            moved = camera + w->background_scroll[1][axis] - w->background_scroll[0][axis] - crop;
        fixed = moved / 2 + crop;
    } else {
        fixed = camera + w->background_scroll[bg][axis] - w->background_scroll[0][axis];
    }
    return fixed;
}

/* Keep the 32x32 rings holding exactly the visible 31x21 cells: only the
   columns/rows the camera uncovered are drawn, the way GBA field engines
   stream metatiles. Map edits (original E4/E5 copies) redraw the view. */
static IWRAM void stream_map(const WorldState *w)
{
    unsigned i;
    map_changed = w->changed_tiles;
    for (i = 0; i < layer_count; i++) {
        if (drawn_revision != w->tile_revision) {
            unsigned k;
            for (k = 0; k < 1u + layer_merged[i]; k++) {
                unsigned bg = field_art_source(field_layers + i, k) >> 1;
                if (w->scene->world_map || !video->maps[bg]) {
                    sources[i][k].map = w->tile_map[bg];
                }
            }
        }
        int x = background_position(w, i, 0), y = background_position(w, i, 1);
        int x0 = x >> 3, y0 = y >> 3, x1 = ((x + 239) >> 3) + 1, y1 = ((y + 159) >> 3) + 1;
        /* Every authored wave plane repeats at 32 cells. Load the full
           signed displacement, including ADC carry, into the same ring. */
        if (field_wave_layer(w, i)) {
            x0 = (x - 6) >> 3;
            x1 = ((x + 246) >> 3) + 1;
        }
        if (x0 >= drawn_x1[i] || x1 <= drawn_x0[i] || y0 >= drawn_y1[i] || y1 <= drawn_y0[i]) {
            draw_cells(i, x0, x1, y0, y1);
        } else {
            int left = x0 > drawn_x0[i] ? x0 : drawn_x0[i],
                right = x1 < drawn_x1[i] ? x1 : drawn_x1[i];
            if (x0 < drawn_x0[i]) {
                draw_cells(i, x0, drawn_x0[i], y0, y1);
            }
            if (x1 > drawn_x1[i]) {
                draw_cells(i, drawn_x1[i], x1, y0, y1);
            }
            if (y0 < drawn_y0[i]) {
                draw_cells(i, left, right, y0, drawn_y0[i]);
            }
            if (y1 > drawn_y1[i]) {
                draw_cells(i, left, right, drawn_y1[i], y1);
            }
            if (drawn_revision != w->tile_revision) {
                unsigned k;
                /* E4/E5 usually change only the Telepod's few apparatus
                   cells. Patch those cells, rather than rebuilding every
                   visible ring and missing a presentation deadline. */
                for (k = 0; k < 1u + layer_merged[i]; k++) {
                    unsigned bg = field_art_source(field_layers + i, k) >> 1;
                    const uint16_t *damage = w->tile_damage[bg];
                    int left = (int)damage[0] * 2, top = (int)damage[1] * 2;
                    int right = (int)damage[2] * 2, bottom = (int)damage[3] * 2;
                    if (left < x0) {
                        left = x0;
                    }
                    if (top < y0) {
                        top = y0;
                    }
                    if (right > x1) {
                        right = x1;
                    }
                    if (bottom > y1) {
                        bottom = y1;
                    }
                    if (left < right && top < bottom) {
                        draw_cells(i, left, right, top, bottom);
                    }
                }
            }
        }
        drawn_x0[i] = x0;
        drawn_x1[i] = x1;
        drawn_y0[i] = y0;
        drawn_y1[i] = y1;
    }
    drawn_revision = w->tile_revision;
}

static int arena_shaken(const WorldState *w)
{
    const CtBattleScript *script = &w->battle.script;

    return w->battle.phase && script->on && (script->program.shake_x || script->program.shake_y);
}

/* The cells of a layer an effect's shake shows: its left, top, right and bottom, the
   last two exclusive. */
static void shaken_view(const WorldState *w, unsigned layer, int view[4])
{
    enum { TILE_SHIFT = 3 };

    const CtBattleProgram *program = &w->battle.script.program;
    int shaken = arena_shaken(w);
    int x = background_position(w, layer, 0) + (shaken ? program->shake_x : 0);
    int y = background_position(w, layer, 1) + (shaken ? program->shake_y : 0);

    view[0] = x >> TILE_SHIFT;
    view[1] = y >> TILE_SHIFT;
    view[2] = ((x + CTA_SCREEN_W - 1) >> TILE_SHIFT) + 1;
    view[3] = ((y + CTA_SCREEN_H - 1) >> TILE_SHIFT) + 1;
}

enum { SHAKE_RING_CELLS = 32 };

/* The cells the rings hold while an effect shakes the arena, as their left, top, right and
   bottom: the streamed view and the strips the shake has shown. They stay while they fit
   the ring and no map changes, so a shake that swings back finds them drawn. */
static struct {
    int16_t drawn[4], held[4];
    uint32_t revision;
} shake_cells[4];
static uint8_t shake_was_on;

/* A loaded room or changed layer list draws the rings anew. */
static __attribute__((noinline)) void shake_cells_reset(void)
{
    memset(shake_cells, 0, sizeof(shake_cells));
}

/* Follow the streamed view. A view that moves during a shake leaves the held cells in the
   ring while both fit there; with `shaking` clear, the drawn view alone counts. */
static void shake_cells_follow(unsigned layer, int shaking)
{
    const int16_t drawn[4] = {(int16_t)drawn_x0[layer], (int16_t)drawn_y0[layer],
                              (int16_t)drawn_x1[layer], (int16_t)drawn_y1[layer]};
    int16_t *held = shake_cells[layer].held, *last = shake_cells[layer].drawn;
    int moved = 0, fits = shaking && held[0] != held[2];

    for (unsigned side = 0; side < 2; side++) {
        int first = drawn[side] < held[side] ? drawn[side] : held[side];
        int end = drawn[side + 2] > held[side + 2] ? drawn[side + 2] : held[side + 2];
        fits &= end - first <= SHAKE_RING_CELLS;
        moved |= (last[side] ^ drawn[side]) | (last[side + 2] ^ drawn[side + 2]);
    }
    if (shake_cells[layer].revision != drawn_revision || (moved && !fits)) {
        memcpy(held, drawn, sizeof(drawn));
    }
    if (moved) {
        memcpy(last, drawn, sizeof(drawn));
    }
    shake_cells[layer].revision = drawn_revision;
}

/* Draw the cells a layer's ring lacks for the shaken view. */
static void shake_layer_edges(const WorldState *w, unsigned layer)
{
    int view[4], area[4], kept[4];
    int16_t *held = shake_cells[layer].held;

    shake_cells_follow(layer, 1);
    shaken_view(w, layer, view);
    for (unsigned side = 0; side < 2; side++) {
        kept[side] = held[side];
        kept[side + 2] = held[side + 2];
        area[side] = view[side] < held[side] ? view[side] : held[side];
        area[side + 2] = view[side + 2] > held[side + 2] ? view[side + 2] : held[side + 2];
    }
    if (area[2] - area[0] > SHAKE_RING_CELLS || area[3] - area[1] > SHAKE_RING_CELLS) {
        /* The new strips take the ring cells of those across the view: hold the view alone. */
        for (unsigned side = 0; side < 2; side++) {
            area[side] = view[side];
            area[side + 2] = view[side + 2];
            kept[side] = view[side] > held[side] ? view[side] : held[side];
            kept[side + 2] = view[side + 2] < held[side + 2] ? view[side + 2] : held[side + 2];
        }
    }
    if (area[0] < kept[0]) {
        draw_cells(layer, area[0], kept[0], area[1], area[3]);
    }
    if (area[2] > kept[2]) {
        draw_cells(layer, kept[2], area[2], area[1], area[3]);
    }
    if (area[1] < kept[1]) {
        draw_cells(layer, kept[0], kept[2], area[1], kept[1]);
    }
    if (area[3] > kept[3]) {
        draw_cells(layer, kept[0], kept[2], kept[3], area[3]);
    }
    for (unsigned side = 0; side < 4; side++) {
        held[side] = (int16_t)area[side];
    }
}

/* CD:0B51/CD:06C4 shift the displayed arena after the base view is
   streamed. Prepare the exposed strips without evicting compositor cells. */
static __attribute__((noinline)) void stream_shake_edges(const WorldState *w)
{
    if (battle_magus_stage(&w->events)) {
        return;
    }
    int shaken = arena_shaken(w);

    if (!shaken && !shake_was_on) {
        return;
    }
    shake_was_on = (uint8_t)shaken;
    for (unsigned layer = 0; layer < layer_count; layer++) {
        shake_layer_edges(w, layer);
    }
}
