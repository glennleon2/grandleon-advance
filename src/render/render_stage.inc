/* Part of render.c (the boss stages: Magus and the Dream Devourer): included there, never compiled
 * alone. */
/* ------------------------------------------------------- boss stage -- */
/* Magus's room: scene 172, the fight's own art. Mode1, and one affine layer does
   two jobs: HBlank DMA restates BG2CNT with its row, so BG2 is the wall above the
   floor line (char block 0 past the scene's tiles, screen 4, wrapping) and the disc
   below it (char block 1, screen 3, no wrap). BG1 is the statue, its flames and candle
   posts, seen past the wall at one source pixel per GBA pixel and hazed by alpha over
   a warm backdrop, and the flat floor. BG0 is only ever the effect layer, so an effect
   takes nothing from the room. The blue flames were BG tiles standing on the floor, so
   they become one shared affine OBJ, sized by depth. */
enum { STAGE_WALL_OUTER_LEFT = 1, STAGE_WALL_OUTER_RIGHT = 28 };

enum {
    STAGE_SCENE = STAGE_ROOM_SCENE,
    STAGE_SCREEN = 3,
    STAGE_WALL_SCREEN = 4,
    STAGE_CELLS = 17,
    STAGE_FIRST_CELL = 7,
    STAGE_FLAMES = 7,
    STAGE_FLAME_TILES = GATO_SONG_TILES,
    STAGE_FLAME_ROWS = 19,
    STAGE_CANDLE_ROWS = 14, /* field cell rows above this go far */
    STAGE_FAR_LEFT = 10,
    STAGE_FAR_RIGHT = 20,
    STAGE_ARCH_FIRST = 6,
    STAGE_ARCH_CELLS = 5,
    STAGE_BASE_FIRST = 16,
    STAGE_LIT_TILES = 224,
    STAGE_LIT_CELLS = 32,
    STAGE_SHIFT_TILES = 4,
    STAGE_SHIFT_FIRST = STAGE_LIT_TILES + STAGE_LIT_CELLS - STAGE_SHIFT_TILES,
    STAGE_STAND_LEFT = 13,
    STAGE_STAND_TOP = 10,
    STAGE_STAND_W = 32,
    STAGE_STAND_H = 56,
    STAGE_STAND_INVERSE = 301,
    STAGE_STAND_RAISE = 14,
    STAGE_STAND_BANK = 6,
    STAGE_STAND_TILES = 152,
    STAGE_FAR_BOTTOM = 20, /* the opening past the wall */
    STAGE_WALL_BLANK = 144,
    STAGE_WALL_LAST = 255,
    STAGE_HAZE_COLOUR = 10 | (2 << 5) | (4 << 10),
    STAGE_HAZE_ALPHA = 13 | (3 << 8),
    STAGE_FLAME_LARGEST = 256,
    STAGE_ROWS_AT = 9000 / 4,
    STAGE_WIN_ROW = 14,
    STAGE_WIN_AT = STAGE_ROWS_AT + 2 * 161 * STAGE_ROW_WORDS,
    STAGE_WALL_CNT = 2u | (STAGE_WALL_SCREEN << 8) | (1u << 13) | (1u << 14),
    STAGE_FLOOR_CNT = 2u | (1u << 2) | (STAGE_SCREEN << 8) | (1u << 14)
};

#define STAGE_CHARS ((volatile uint32_t *)0x06004000u)
typedef char
    StageWidePagesFit[(STAGE_WIN_AT + 2 * 160 * STAGE_WIN_ROW) * 4 <= sizeof(menu_cache) ? 1 : -1];

/* The stage's true shape edges (battle_window_true_edges) for the SNES lines on screen, in
   its scratch below the raster rows; 0 when no line needs one. */
enum { STAGE_EDGES_AT = 1024 };

typedef char StageEdgesFit[(STAGE_EDGES_AT * 4 + 224 * 8) <= STAGE_ROWS_AT * 4 ? 1 : -1];

/* The view shows SNES columns ox to ox+239. A row clamped at column 0 or 255 has its true
   end at or past it, so while the view lies inside the SNES screen (0 <= ox <= 16) the
   true end is off the view on that side and clips to the same edge the pin gives: no
   line needs one. Farther out, only a shape clamped at the edge the viewport crosses
   can change the displayed span. Only Magus's views go that far: on the other stages the
   shapes keep the edges the flat arena gives them. */
enum { STAGE_VIEW_INSIDE_MOST = 256 - 240 };

static __attribute__((noinline))
const int16_t (*stage_true_edges(const CtBattleProgram *p, int ox, int oy, unsigned clip))[4]
{
    int16_t (*edges)[4] = (int16_t (*)[4])(void *)(menu_cache + STAGE_EDGES_AT);
    int first = oy < 0 ? 0 : oy, last = oy + (int)clip > 224 ? 224 : oy + (int)clip;
    if ((ox >= 0 && ox <= STAGE_VIEW_INSIDE_MOST) || stage_camera.room != CT_STAGE_MAGUS) {
        return 0;
    }
    if (first >= last || !battle_window_true_edges(p, edges, first, last, ox)) {
        return 0;
    }
    return (const int16_t (*)[4])edges;
}

/* CE/EA7E clamps an offscreen ray to a single edge pixel. The wider stage
   would stretch that degenerate interval into an illuminated border strip. */
static __attribute__((noinline, optimize("O2")))
const uint8_t (*stage_lightning_spans(const uint8_t (*buf)[4], int top, unsigned clip))[4]
{
    enum { SNES_LINES = 224, PAIR_MASK = 0xffff, PAIR_BITS = 16, EMPTY_PAIR = 0xff };

    uint32_t *out = menu_cache + STAGE_EDGES_AT;
    const uint32_t *source = (const uint32_t *)(const void *)buf;
    int first = top < 0 ? 0 : top;
    int last = top + (int)clip;
    if (last > SNES_LINES) {
        last = SNES_LINES;
    }
    for (int line = first; line < last; ++line) {
        uint32_t source_pairs = source[line];
        unsigned window_one = source_pairs & PAIR_MASK;
        unsigned window_two = source_pairs >> PAIR_BITS;
        if (window_one == 0 || window_one == PAIR_MASK) {
            window_one = EMPTY_PAIR;
        }
        if (window_two == 0 || window_two == PAIR_MASK) {
            window_two = EMPTY_PAIR;
        }
        out[line] = window_one | window_two << PAIR_BITS;
    }
    return (const uint8_t (*)[4])(const void *)out;
}

static __attribute__((noinline)) void stage_effect_window_lines(const CtBattleScript *script,
                                                                int ox, int oy, unsigned mode,
                                                                uint32_t *lines, unsigned clip)
{
    enum { MAGUS_LIGHTNING_II = 0x9f };

    const CtBattleProgram *program = &script->program;
    const uint8_t (*buf)[4] = program->win[program->clock & 1];
    const int16_t (*wide)[4] = 0;
    if (script->kind == CT_SCRIPT_ENEMY_TECH && script->selector == MAGUS_LIGHTNING_II &&
        program->radial) {
        buf = stage_lightning_spans(buf, oy, clip);
    } else {
        wide = stage_true_edges(program, ox, oy, clip);
    }
    fx_window_lines_stage(buf, ox, oy, mode, lines, clip, wide);
}

static uint32_t stage_flame_tiles[4 * 8];
static uint16_t stage_flame_cells[9];
/* The room's seven flames at their original angles, moved out to the disc's rim
   (texture pixels from its centre). The south stays open: the party came that way. */
static const int8_t stage_flame_x[STAGE_FLAMES] = {0, -47, 47, -60, 60, -30, 30},
                    stage_flame_y[STAGE_FLAMES] = {-66, -47, -47, 0, 0, 59, 59};
/* Where the room's own flames stood: effects that start there move to the rim. */
static int16_t stage_origin_x[STAGE_FLAMES], stage_origin_y[STAGE_FLAMES];
static uint8_t stage_origin_count;
static int16_t stage_flame_sx[STAGE_FLAMES], stage_flame_sy[STAGE_FLAMES],
    stage_flame_pa[STAGE_FLAMES], stage_flame_lift[STAGE_FLAMES];
static uint8_t stage_flame_count, stage_flame_left, stage_flame_top;
static uint8_t stage_page, stage_flame_stale, stage_wide_page;
/* The raster rows' and the wide stream's two pages each: the camera build (stage_cam_serial)
   and BG0/BG1 scroll each holds. A frame writes the page not on screen, as a late
   frame's VBlank restarts the stream from the one last presented: rewriting that one
   tore Lightning's scrolling bolts along a scanline. */
static uint32_t stage_cam_serial, stage_rows_cam[2], stage_rows_scroll[2][2], stage_wide_cam[2],
    stage_wide_scroll[2][2];
/* The shake each page's rows hold, and the camera's now, as STAGE_SHAKE_KEY: a shake
   alone patches two words a row. */
#define STAGE_SHAKE_KEY(x, y) ((uint16_t)(((x) & 255) | ((y) & 255) << 8))
static uint16_t stage_rows_shake[2], stage_wide_shake[2], stage_shake_key;
static uint32_t stage_flame_key;

/* The side candlestands, as OBJs above the wall so the inner pillars never hide them: the
   top 16x32 of a stand (candles, bowl, stem; both stands share it), BG1 cells 10-11 and
   18-19 from row STAGE_CANDLE_ROWS-2, in their BG1 place. BG1 keeps its copy below. */
enum {
    STAGE_STAND_OBJ_TILES = GATO_SONG_TILES + 4,
    STAGE_STAND_TILE_WORDS = 64,
    STAGE_STAND_TILE_AT = STAGE_ROWS_AT - STAGE_STAND_TILE_WORDS
};

typedef char StageStandTilesFit[(STAGE_EDGES_AT * 4 + 224 * 8 <= STAGE_STAND_TILE_AT * 4) ? 1 : -1];
static uint16_t stage_stand_cells[8];
static uint32_t stage_stand_key, stage_stand_uploads;
static uint32_t stage_committed_uploads, stage_stand_committed, stage_flame_committed;

#include "render_stage_room.inc"

/* The stage a scene's fight is shown on, or -1. */
static int stage_scene_room(const WorldState *w)
{
    if (!settings_bosses_3d(w->events.system)) {
        return -1;
    }
    if (w->scene->id == STAGE_SCENE && layer_count == 4) {
        return CT_STAGE_MAGUS;
    }
    if (w->scene->id == CT_DREAM_BATTLE_SCENE && layer_count == 2) {
        return CT_STAGE_ECLIPSE;
    }
    return lavos_stage_room(w->scene->id, w->events.global);
}

/* Whether the scene shows its stage now: Magus's room only while it fights, and the others
   always, also in the scenes around their fights. */
static int stage_shown(const WorldState *w)
{
    return w->battle.phase ? stage_scene_room(w) >= 0 : stage_scene_room(w) > CT_STAGE_MAGUS;
}

/* The room's texture and maps are in VRAM: the next frame is the stage's. */
static uint8_t stage_shadow_loaded;
/* Schala's size on the Devourer's shell, which leans away: smaller at her height, by a step
   of the size table at a time as the fight's view takes over from the scene's. */
static uint8_t stage_schala_size = CT_STAGE_SIZE_NATURAL;

static void stage_schala_update(void)
{
    enum { STEPS = CT_STAGE_SIZE_NATURAL };

    stage_schala_size =
        (uint8_t)((stage_camera.scene * STEPS + STAGE_SCENE_FULL - 1) / STAGE_SCENE_FULL);
}

static void stage_begin(enum CtStageRoom room)
{
    /* The opening holds the wide shot, straight on (battle_stage.c HOLD). */
    stage_camera_begin(&stage_camera, room);
    stage_on = 1;
    stage_shadow_loaded = 0;
    stage_page = 0;
    fx_plan_key = 0;
    /* No page holds this fight's rows yet (stage_camera_begin marks the camera moved). */
    ++stage_cam_serial;
    stage_rows_cam[0] = stage_rows_cam[1] = stage_wide_cam[0] = stage_wide_cam[1] = 0;
}

/* ---------------------------------------------- the Dream Devourer's stage -- */
/* Scene 592. BG1 is the Devourer's shell, leaning back; BG2 is the affine floor and, above
   the floor line, the sky, in one 8bpp texture. tools/eclipse_stage_assets.py draws both.
   The texture goes to char block 1, which this scene leaves free, over the scene's first
   flat frames; the shell's tiles and map replace the flat arena's in the VBlank that
   raises it. */
enum {
    ECLIPSE_SHELL_SCREEN = 28,
    ECLIPSE_FLOOR_SCREEN = 30,
    ECLIPSE_SHELL_CNT = 3u | (ECLIPSE_SHELL_SCREEN << 8),
    ECLIPSE_FLOOR_CNT = 3u | (1u << 2) | (ECLIPSE_FLOOR_SCREEN << 8) | (1u << 14)
};

static uint8_t eclipse_shell_due;

/* The water's colours, turned `step` places: its crests move outward. */
static void eclipse_swirl_palette(unsigned step)
{
    static const uint8_t banks[CT_ECLIPSE_SWIRL_ROWS] = {3, 5, 6};
    const uint16_t *colours = ct_eclipse_swirl_colours;

    for (unsigned row = 0; row < CT_ECLIPSE_SWIRL_ROWS; ++row) {
        uint16_t *to = palette + banks[row] * 16 + 1;
        for (unsigned i = 0; i < CT_ECLIPSE_SWIRL_STEPS; ++i) {
            to[step] = *colours++;
            step = step + 1 == CT_ECLIPSE_SWIRL_STEPS ? 0 : step + 1;
        }
        to[CT_ECLIPSE_SWIRL_STEPS] = *colours++;
    }
    palette_dirty = 1;
}

/* The next step of the floor's colours. An action's first frame loads its graphics, so a
   step due then waits for the next frame. */
static void eclipse_swirl_tick(const WorldState *w)
{
    enum { FRAMES_A_STEP = 6 };

    static uint8_t frames, step, acting;
    int action_starts = w->battle.action && !acting;

    acting = w->battle.action != 0;
    if (w->battle.paused || (frames < FRAMES_A_STEP && ++frames < FRAMES_A_STEP) || action_starts) {
        return;
    }
    frames = 0;
    step = (uint8_t)(step + 1 == CT_ECLIPSE_SWIRL_STEPS ? 0 : step + 1);
    eclipse_swirl_palette(step);
}

/* The stage's own colours, in CGRAM rows effects fade with the rest of the arena. */
static void eclipse_colours(int shown)
{
    eclipse_colours_shown = (uint8_t)shown;
    if (shown) {
        memcpy(palette + ECLIPSE_SKY_BANK * 16, ct_eclipse_sky_colours,
               sizeof(ct_eclipse_sky_colours));
        eclipse_swirl_palette(0);
        return;
    }
    for (unsigned at = ECLIPSE_FIRST_BANK * 16; at < (ECLIPSE_LAST_BANK + 1) * 16; ++at) {
        palette[at] = palette_row_colour(video->palette_rows, at);
    }
    palette_dirty = 1;
}

/* Runs after a flat frame of the scene is drawn: copies a part of the texture and, once it
   is whole, raises the stage, so the next frame is the stage's. */
static __attribute__((noinline)) void eclipse_prepare(const WorldState *w)
{
    enum { CELLS_A_FRAME = 64, CELL_WORDS = 16 };

    enum { FLOOR_MAP_WORDS = 256 };

    unsigned count = ct_eclipse_floor_tile_count - (unsigned)eclipse_tiles_ready;

    if (stage_on || stage_scene_room(w) != CT_STAGE_ECLIPSE) {
        return;
    }
    /* Hide the field only while preparing the enabled perspective stage. */
    g_video.dispcnt = 0;
    g_video.raster = 0;
    g_video.raster_width = 0;
    if (count) {
        if (count > CELLS_A_FRAME) {
            count = CELLS_A_FRAME;
        }
        platform_copy32(ct_eclipse_floor_tiles + eclipse_tiles_ready * CELL_WORDS,
                        STAGE_CHARS + eclipse_tiles_ready * CELL_WORDS, count * CELL_WORDS);
        eclipse_tiles_ready = (uint8_t)(eclipse_tiles_ready + count);
        return;
    }
    /* No flat layer reads this screen. */
    platform_copy32(ct_eclipse_floor_map,
                    (volatile void *)(0x06000000u + ECLIPSE_FLOOR_SCREEN * 0x800u),
                    FLOOR_MAP_WORDS);
    eclipse_colours(1);
    eclipse_shell_due = 1;
    stage_begin(CT_STAGE_ECLIPSE);
}

/* The stage's first frame: its shell arrives with its registers, at the same VBlank. */
static void eclipse_shell_upload(void)
{
    enum { TILE_WORDS = 8 };

    if (eclipse_shell_due) {
        eclipse_shell_due = 0;
        platform_queue_copy(ct_eclipse_shell_tiles, (volatile void *)0x06000000u,
                            ct_eclipse_shell_tile_count * (unsigned)TILE_WORDS);
        platform_queue_copy(ct_eclipse_shell_map,
                            (volatile void *)(0x06000000u + ECLIPSE_SHELL_SCREEN * 0x800u),
                            ct_eclipse_shell_map_cells / 2u);
    }
}

/* The flat arena's tiles and screens return with its registers. This frame's stream_map
   draws the screens anew, into the space after the stage's row pages. */
static void eclipse_release(const WorldState *w)
{
    enum { ROW_PAGES = 2, SCREEN_WORDS = 512, FLAT_LAYERS = 2 };

    uint32_t *screens = menu_cache + STAGE_ROWS_AT + ROW_PAGES * 161 * STAGE_ECLIPSE_ROW_WORDS;

    eclipse_tiles_ready = 0;
    eclipse_colours(0);
    eclipse_shell_due = 0;
    if (w->scene->id == CT_DREAM_BATTLE_SCENE) {
        platform_queue_tiles(dream_field_tile_indices(w->scene->id), video->tiles,
                             (volatile void *)0x06000000u, ct_eclipse_shell_tile_count);
        for (unsigned layer = 0; layer < FLAT_LAYERS; ++layer) {
            drawn_x0[layer] = drawn_x1[layer] = drawn_y0[layer] = drawn_y1[layer] = 0;
        }
        memset(screens, 0, FLAT_LAYERS * SCREEN_WORDS * sizeof(*screens));
        resume_screens = (volatile uint16_t *)screens;
        platform_queue_copy(screens, BG_SCREEN(0), FLAT_LAYERS * SCREEN_WORDS);
    }
}

/* A field load is about to replace the stage's VRAM and colours. A room that still shows its
   stage raises it again from the start. */
static __attribute__((noinline)) void stage_forget(void)
{
    stage_on = 0;
    eclipse_tiles_ready = 0;
    eclipse_colours_shown = 0;
    eclipse_shell_due = 0;
    stage_own_tiles = 0;
    /* Magus's room counts these again when it is built; no other stage has them. */
    stage_flame_count = stage_origin_count = stage_lit_count = 0;
    memset(stage_stand_cells, 0, sizeof(stage_stand_cells));
    battle_window_model_shrink(0);
    battle_window_host_shapes(0);
    battle_script_point_map = 0;
}

/* The party's shadows in a stage's fight: one 32x8 ellipse a member, on the floor under the
   feet however high a leap takes them, smaller with depth and with height. They follow every
   other object in OAM at the actors' weakest priority, so nothing on the floor is hidden.
   In Magus's room the colour is the flames' first, the room's own black, which fades with the
   floor. The Devourer's arena shows status icons in those tiles and has no such palette:
   there a picture of half the width, in the last two tiles and the HUD's near-black, is
   drawn twice as wide. In the last room of the fight in 1999 A.D. the enemy and its two bits
   hang before the vortex with no floor drawn, so they cast one as well. So do the two beside
   the shell: its head is a part of it and lies in its shadow. */
enum {
    STAGE_SHADOW_TILES = POPUP_TILES +
        CT_BATTLE_POPUP_TILES, /* the last icon slot: this room shows no icons */
    STAGE_SHADOW_TILE_COUNT = 4,
    STAGE_SHADOW_SMALL_TILES = STAGE_SHADOW_TILES + ICON_CELL_TILES,
    STAGE_SHADOW_SMALL_TILE_COUNT = 2,
    STAGE_SHADOW_WIDTH = 32,
    STAGE_SHADOW_HEIGHT = 8,
    STAGE_SHADOW_LEAST_WIDTH = 12,
    STAGE_SHADOW_LIFT_SHIFT = 3,
    STAGE_SHADOW_NATURAL_STEP = 256,
    STAGE_SHADOW_PRIORITY = 2,
    STAGE_SHADOW_SHELL_PRIORITY = 1, /* over the shell's own shadow, which is on BG1 */
    STAGE_SHADOW_BESIDE_UP = 4,      /* their pictures reach below their feet */
    STAGE_SHADOW_MEMBERS = 3,
    STAGE_SHADOW_CASTERS = 6
};

/* A member's shadow as last placed, kept while the member and the camera hold still. */
typedef struct StageShadow {
    int16_t x, y, ground; /* feet and floor row in the field */
    int16_t step;         /* the affine step, 8.8 */
    uint16_t attribute0, attribute1;
    uint8_t generation, shown;
} StageShadow;

_Static_assert(STAGE_SHADOW_SMALL_TILES + STAGE_SHADOW_SMALL_TILE_COUNT <= 1024,
               "shadow past OBJ VRAM");
static StageShadow stage_shadow[STAGE_SHADOW_CASTERS];
/* The units that cast one: the party, then the last room's enemy and bits. */
static const uint8_t stage_shadow_units[STAGE_SHADOW_CASTERS] = {0, 1, 2, 3, 7, 9};
/* Eight rows of 32 pixels in colour 1, tile by tile. */
static const uint32_t stage_shadow_art[STAGE_SHADOW_TILE_COUNT * 8] = {
    0x00000000, 0x00000000, 0x11100000, 0x11111000, 0x11111000, 0x11100000, 0x00000000, 0x00000000,
    0x11000000, 0x11111100, 0x11111111, 0x11111111, 0x11111111, 0x11111111, 0x11111100, 0x11000000,
    0x00000011, 0x00111111, 0x11111111, 0x11111111, 0x11111111, 0x11111111, 0x00111111, 0x00000011,
    0x00000000, 0x00000000, 0x00000111, 0x00011111, 0x00011111, 0x00000111, 0x00000000, 0x00000000};
/* The Devourer's: eight rows of 16 pixels in the window palette's near-black, colour 2. */
static const uint32_t stage_shadow_small_art[STAGE_SHADOW_SMALL_TILE_COUNT * 8] = {
    0x22000000, 0x22222000, 0x22222220, 0x22222222, 0x22222222, 0x22222220, 0x22222000, 0x22000000,
    0x00000022, 0x00022222, 0x02222222, 0x22222222, 0x22222222, 0x02222222, 0x00022222, 0x00000022};

/* On the fight's first stage frame: outside a fight actors may hold these tiles. */
static __attribute__((noinline)) void stage_shadow_load(void)
{
    memset(stage_shadow, 0, sizeof(stage_shadow));
    if (stage_camera.room == CT_STAGE_MAGUS) {
        platform_queue_copy(stage_shadow_art, OBJ_TILES + STAGE_SHADOW_TILES * 32,
                            STAGE_SHADOW_TILE_COUNT * 8);
    } else {
        platform_queue_copy(stage_shadow_small_art, OBJ_TILES + STAGE_SHADOW_SMALL_TILES * 32,
                            STAGE_SHADOW_SMALL_TILE_COUNT * 8);
    }
    stage_shadow_loaded = 1;
}

static __attribute__((noinline)) void stage_load(void)
{
    platform_video_blank(); /* the fight's opening cut: backdrop only while VRAM is rebuilt */
    stage_build_floor();
    stage_build_maps();
    stage_stand_haze_init();
    stage_lit_bind_frames();
    stage_begin(CT_STAGE_MAGUS);
    stage_flame_stale = 1;
    stage_lit_uploads = g_background_animation_debug[3] - 1u;
    palette_sprite[STAGE_FLAME_PALETTE] = 0xffffffffu;
}

static __attribute__((noinline)) void stage_release(const WorldState *w)
{
    stage_on = 0;
    battle_window_model_shrink(0);
    battle_window_host_shapes(0);
    g_video.raster = 0;
    if (stage_camera.room == CT_STAGE_ECLIPSE) {
        eclipse_release(w);
        return;
    }
    if (stage_own_tiles) {
        loaded = 0; /* the next frame loads the room's tiles again */
    }
    if (video) {
        palette[0] = palette_row_colour(video->palette_rows, 0);
        palette_dirty = 1;
    }
    memset(drawn_x0, 0, sizeof(drawn_x0));
    memset(drawn_x1, 0, sizeof(drawn_x1));
    memset(drawn_y0, 0, sizeof(drawn_y0));
    memset(drawn_y1, 0, sizeof(drawn_y1));
    palette_sprite[STAGE_FLAME_PALETTE] = 0xffffffffu;
}

/* The fight's opening (this fight only): the attract demo's curtain (C3/01E4, the field's
   FF92-95 wipe) closes over the field from the right, the stage loads behind it (the closed
   curtain and the load both show the backdrop), and it opens again over the stage from the
   left over the held wide shot. The edges reuse the iris scratch, idle in a fight. */
enum { STAGE_CURTAIN = 32 };

static uint8_t stage_curtain_close, stage_curtain_open, stage_curtain_seed;
static const uint16_t *stage_curtain_lines;

#include "render_stage_effects.inc"

static STAGE_HOT void stage_flames(void)
{
    static uint16_t seen[16], made[16];
    static uint8_t seen_bldy = 0xFF, seen_bank = 0xFF;
    unsigned k;
    if (!stage_flame_count) {
        return;
    }
    /* The tile animation is slow; a quarter of the frames loses nothing. */
    if ((stage_flame_stale & 1) || stage_flame_committed != stage_committed_uploads) {
        uint32_t key = 0;
        stage_flame_committed = stage_committed_uploads;
        for (k = 0; k < 9; k++) {
            key = key * 31u +
                  ((const volatile uint32_t *)0x06000000u)[(stage_flame_cells[k] & 0x3FF) * 8u + 3];
        }
        if (key != stage_flame_key) {
            stage_flame_stale |= 2;
        }
        stage_flame_key = key;
    }
    if (stage_flame_stale) {
        /* A row at a time: the three cells' rows as one 96-bit nibble strip, read from the
           art's left edge. Same pixels as stage_flame_pixel, without 512 calls. */
        unsigned y, word = stage_flame_left >> 3, shift = (stage_flame_left & 7) * 4u;
        for (y = 0; y < 16; y++) {
            unsigned art = stage_flame_top + y, cy = art >> 3, py = art & 7, c;
            uint32_t row[4];
            for (c = 0; c < 3; c++) {
                uint16_t e = stage_flame_cells[cy * 3 + c];
                uint32_t v =
                    e ? ((const volatile uint32_t *)0x06000000u)[(e & 0x3FF) * 8u +
                                                                 ((e & 0x800) ? 7 - py : py)]
                      : 0;
                if (e & 0x400) {
                    v = (v >> 16) | (v << 16);
                    v = ((v & 0xFF00FF00u) >> 8) | ((v & 0x00FF00FFu) << 8);
                    v = ((v & 0xF0F0F0F0u) >> 4) | ((v & 0x0F0F0F0Fu) << 4);
                }
                row[c] = v;
            }
            row[3] = 0;
            /* A shift by 32 in two parts, as one is undefined when the art starts on a cell. */
            stage_flame_tiles[(y >> 3) * 16 + (y & 7)] =
                row[word] >> shift | row[word + 1] << 1 << (31 - shift);
            stage_flame_tiles[(y >> 3) * 16 + 8 + (y & 7)] =
                row[word + 1] >> shift | row[word + 2] << 1 << (31 - shift);
        }
        platform_queue_copy(stage_flame_tiles, OBJ_TILES + STAGE_FLAME_TILES * 32, 4 * 8);
    }
    /* The flames' colours are rebaked only when their bank or the BLDY changes (and nothing
       else has rewritten the OBJ palette since). */
    {
        for (k = 0; k < 16 && palette[stage_flame_bank * 16u + k] == seen[k] &&
                    palette[256 + STAGE_FLAME_PALETTE * 16 + k] == made[k];
             k++)
            ;
        if (!(k == 16 && seen_bldy == stage_flame_bldy && seen_bank == stage_flame_bank)) {
            for (k = 0; k < 16; k++) {
                seen[k] = palette[stage_flame_bank * 16u + k];
            }
            seen_bldy = stage_flame_bldy;
            seen_bank = stage_flame_bank;
            k = 0;
        }
    }
    for (; k < 16; k++) {
        uint16_t c = palette[stage_flame_bank * 16u + k];
        /* BLDY cannot pick these OBJs out from the actors: bake it, as BG art gets it. */
        if (stage_flame_bldy) {
            unsigned y = stage_flame_bldy & 31, dark = stage_flame_bldy & 0x40, ch, out = 0;
            for (ch = 0; ch < 15; ch += 5) {
                unsigned v = (c >> ch) & 31;
                v = dark ? v - (v * y >> 4) : v + ((31 - v) * y >> 4);
                out |= v << ch;
            }
            c = (uint16_t)out;
        }
        made[k] = c;
        if (palette[256 + STAGE_FLAME_PALETTE * 16 + k] != c) {
            palette[256 + STAGE_FLAME_PALETTE * 16 + k] = c;
            palette_dirty = 1;
        }
    }
    stage_stand_colours(palette + 256 + STAGE_STAND_PALETTE * 16, palette, stage_flame_bldy);
    stage_stands();
    for (k = 0; k < stage_flame_count; k++) {
        int x, y, pa;
        unsigned first = oam_count;
        /* Each projection divides; a still camera keeps last frame's answers. */
        if (stage_camera.moved || (stage_flame_stale & 1)) {
            pa = stage_project_disc(&stage_camera, stage_flame_x[k], stage_flame_y[k], &x, &y);
            if (pa < STAGE_FLAME_LARGEST) {
                pa = STAGE_FLAME_LARGEST;
            }
            if (pa > 512) {
                pa = 512;
            }
            stage_flame_sx[k] = (int16_t)x;
            stage_flame_sy[k] = (int16_t)y;
            stage_flame_pa[k] = (int16_t)pa;
            stage_flame_lift[k] = (int16_t)(2048 / pa);
        }
        x = stage_flame_sx[k];
        y = stage_flame_sy[k];
        /* Around the art's centre, 8 art rows (scaled) above its base, and never
           past 1:1, so no double-size OBJ: those cost twice the scanline's sprite
           time and the flames, last in OAM, were the ones to lose out. Behind
           every actor OAM already holds. */
        oam_add(x - 8, y - stage_flame_lift[k] - 8, 1, STAGE_FLAME_TILES, 2, STAGE_FLAME_PALETTE,
                0xff, 0, 0);
        if (oam_count != first) {
            oam[first * 4] |= 0x0100;
            oam[first * 4 + 1] |= (uint16_t)(k << 9);
        }
    }
    stage_flame_stale = 0;
}

/* A combatant bigger or smaller for its depth: each of its OBJs becomes affine,
   and moves away from or toward its feet. An affine OBJ has no flip bits, so a
   flip is a matrix of its own: one per size and flip after the flames'. Natural
   size stays an ordinary OBJ, pixel for pixel. */
enum { STAGE_SIZE_MATRICES = STAGE_FLAMES, STAGE_SIZE_SLOTS = 32 - STAGE_SIZE_MATRICES };

/* A piece starts exactly at its unscaled edge scaled about the feet, and is drawn over an
   even number of pixels no smaller than its size asks for (stage_piece_side). So wherever in it
   the next piece begins, its art reaches that far: many pieces are part blank, with the next
   one laid over the blank part, and nothing shows between them. A mirrored piece has its
   blank part on the other side and is held at its far edge. Matrices are given out per
   frame, shared by pieces of the same size and flip. */
static int16_t stage_size_pa[STAGE_SIZE_SLOTS], stage_size_pd[STAGE_SIZE_SLOTS];

enum { STAGE_RECIPROCALS = 160 };

static uint16_t stage_reciprocal[STAGE_RECIPROCALS]; /* 65535/n, filled at stage load */
static unsigned stage_size_used;

static int stage_size_matrix(int pa, int pd)
{
    unsigned k;
    for (k = 0; k < stage_size_used; k++) {
        if (stage_size_pa[k] == pa && stage_size_pd[k] == pd) {
            return (int)k;
        }
    }
    if (stage_size_used == STAGE_SIZE_SLOTS) {
        return -1;
    }
    stage_size_pa[stage_size_used] = (int16_t)pa;
    stage_size_pd[stage_size_used] = (int16_t)pd;
    return (int)stage_size_used++;
}

/* One side of a piece: the pixel at its drawn middle. `step` becomes its matrix's part, 256
   for each pixel of art over each on screen, by a reciprocal table: no library division. */
static __attribute__((noinline, optimize("Os"), section(".fast_stage"), target("arm"))) int
stage_piece_side(int at, int side, int foot, int scale, int mirrored, int *step)
{
    enum { ROUND_UP = 511, HALF_SHIFT = 9 };

    int half = (side * scale + ROUND_UP) >> HALF_SHIFT;

    *step = side * stage_reciprocal[half * 2] >> 8;
    at -= foot;
    if (mirrored) {
        *step = -*step;
        at += side;
        half = -1 - half;
    }
    return foot + (at * scale >> 8) + half;
}

/* Whether a side needs the double-size box: it is enlarged, or mirrored at its own size,
   which is drawn a pixel further on. */
static inline __attribute__((always_inline)) int stage_side_outgrows(int step)
{
    return (unsigned)(step + 256) < 512;
}

/* The size of a fighter of the core's room. Its Bits come among the party to strike, and a
   scanline has no sprite time for a fourth enlarged fighter: the last one's legs would be
   cut off. So no enemy there is drawn above natural size. */
static __attribute__((noinline)) unsigned stage_core_size(const WorldState *w, unsigned actor,
                                                          unsigned size)
{
    for (unsigned member = 0; member < 3; ++member) {
        const CtBattleUnit *unit = w->battle.units + member;

        if (unit->present && unit->actor == actor) {
            return size;
        }
    }
    return size > CT_STAGE_SIZE_NATURAL ? CT_STAGE_SIZE_NATURAL : size;
}

static __attribute__((noinline, optimize("O2"), section(".fast_stage"), target("arm"))) void
stage_size_actors(const WorldState *w, unsigned first)
{
    uint8_t known[EVENT_MAX_ACTORS];
    int16_t foot_x[EVENT_MAX_ACTORS], foot_y[EVENT_MAX_ACTORS];
    unsigned i;
    memset(known, 0xff, sizeof(known));
    stage_size_used = 0;
    if (!stage_reciprocal[1]) {
        unsigned r_;
        for (r_ = 1; r_ < STAGE_RECIPROCALS; r_++) {
            stage_reciprocal[r_] = (uint16_t)(65535u / r_);
        }
    }
    for (i = first; i < oam_count; i++) {
        unsigned actor = oam_info[i].actor, a0 = oam[i * 4], a1 = oam[i * 4 + 1], size, width,
                 height;
        int x, y, scale, pa, pd, m, twice;
        if (actor >= EVENT_MAX_ACTORS) {
            continue;
        }
        if (known[actor] == 0xff) {
            const EventActor *a = w->events.actors + actor;
            const StagePoint *p = stage_point(a->x, a->y);
            known[actor] = p->size;
            if (stage_camera.room == CT_STAGE_LAVOS_CORE) {
                known[actor] = (uint8_t)stage_core_size(w, actor, p->size);
            }
            foot_x[actor] = p->sx;
            foot_y[actor] = p->sy;
            if (a->sprite == 256 + CT_DREAM_SCHALA) {
                enum { MIDDLE = 8 }; /* she floats: scaled about her middle */

                known[actor] = stage_schala_size;
                foot_y[actor] -= MIDDLE;
            }
        }
        size = known[actor];
        scale = stage_size_scale(size);
        if (scale == STAGE_NATURAL_SCALE) {
            continue;
        }
        width = obj_w[a0 >> 14][a1 >> 14];
        height = obj_h[a0 >> 14][a1 >> 14];
        x = (int)(a1 & 511);
        if (x >= 256) {
            x -= 512;
        }
        y = (int)(a0 & 255);
        if (y >= 160) {
            y -= 256;
        }
        x = stage_piece_side(x, (int)width, foot_x[actor], scale, a1 & 0x1000, &pa);
        y = stage_piece_side(y, (int)height, foot_y[actor], scale, a1 & 0x2000, &pd);
        m = stage_size_matrix(pa, pd);
        if (m < 0) {
            continue; /* out of matrices: this piece stays 1:1 */
        }
        /* Double size only where it is needed: it costs twice the scanline's sprite time. */
        twice = stage_side_outgrows(pa) || stage_side_outgrows(pd);
        x -= (int)width >> !twice;
        y -= (int)height >> !twice;
        oam[i * 4] = (uint16_t)((a0 & 0xFC00) | (twice ? 0x0300 : 0x0100) | ((unsigned)y & 255));
        oam[i * 4 + 1] = (uint16_t)((a1 & 0xC000) | ((unsigned)(STAGE_SIZE_MATRICES + m) << 9) |
                                    ((unsigned)x & 511));
    }
}

static __attribute__((noinline)) void stage_shadow_place(StageShadow *shadow)
{
    /* 32 * stage_size_scale / STAGE_FRONT_SCALE, about, the nearest member's size: a division is a
     * library call. */
    static const uint8_t widths[CT_STAGE_SIZES] = {22, 24, 24, 27, STAGE_SHADOW_WIDTH, 18};
    const StagePoint *feet = stage_point(shadow->x, shadow->y);
    /* A member who stands has the floor's row already: only a leap projects a point more. */
    int under = stage_floor_under(&stage_camera, shadow->ground);
    int row = (under == shadow->y ? feet : stage_point(shadow->x, under))->sy +
              stage_hover(&stage_camera, under);
    int lift = row - feet->sy;
    const int beside = shadow > stage_shadow + STAGE_SHADOW_MEMBERS &&
                       stage_camera.room == CT_STAGE_LAVOS_SHELL;
    /* The last room's enemy is as broad as the whole ellipse at its distance, and so are the
     * two beside the shell. */
    int width = beside || shadow == stage_shadow + STAGE_SHADOW_MEMBERS ? STAGE_SHADOW_WIDTH
                                                                       : widths[feet->size];
    int x = feet->sx - STAGE_SHADOW_WIDTH / 2;
    int y = row - STAGE_SHADOW_HEIGHT / 2 - 1;

    if (beside) {
        y -= STAGE_SHADOW_BESIDE_UP;
    }
    if (lift > 0) {
        width -= lift >> STAGE_SHADOW_LIFT_SHIFT;
    }
    if (width < STAGE_SHADOW_LEAST_WIDTH) {
        width = STAGE_SHADOW_LEAST_WIDTH;
    }
    shadow->step = width < STAGE_SHADOW_WIDTH
                       ? (int16_t)(STAGE_SHADOW_WIDTH * stage_reciprocal[width] >> 8)
                       : STAGE_SHADOW_NATURAL_STEP;
    shadow->shown =
        x > -STAGE_SHADOW_WIDTH && x < CTA_SCREEN_W && y > -STAGE_SHADOW_HEIGHT && y < CTA_SCREEN_H;
    shadow->attribute0 = (uint16_t)(((unsigned)y & 255) | (1u << 14)); /* wide */
    shadow->attribute1 = (uint16_t)(((unsigned)x & 511) | (1u << 14)); /* 32x8 */
    if (stage_camera.room != CT_STAGE_MAGUS) {
        /* 16x8 in a double-size box, 32x16 about the same centre. */
        shadow->attribute0 =
            (uint16_t)(((unsigned)(y - STAGE_SHADOW_HEIGHT / 2) & 255) | 0x0300 | (1u << 14));
        shadow->attribute1 = (uint16_t)((unsigned)x & 511);
    }
    shadow->generation = stage_point_generation;
}

/* Sample two dark colours after the scene's colour math. A local
   highlight on a single actor or a window should leave the floor alone. */
static int stage_floor_white(void)
{
    enum { WATER = 5 * 16, BRIGHT = 24 };
    unsigned row = stage_camera.room == CT_STAGE_LAVOS_SHELL ? WATER : 0;
    for (unsigned i = 2; i <= 5; i += 3) {
        unsigned c = faded[row + i];
        if ((c & 31) < BRIGHT || ((c >> 5) & 31) < BRIGHT || ((c >> 10) & 31) < BRIGHT) {
            return 0;
        }
    }
    return 1;
}

static __attribute__((noinline, optimize("O2"))) void stage_shadows(const WorldState *w)
{
    enum { AFFINE = 0x0100, NO_ACTOR_TAG = 0xff };

    int small = stage_camera.room != CT_STAGE_MAGUS;
    unsigned look = small ? STAGE_SHADOW_SMALL_TILES | (WINDOW_PALETTE << 12)
                          : STAGE_SHADOW_TILES | (STAGE_FLAME_PALETTE << 12);

    if (!w->battle.phase || battle_core_falls(&w->battle)) {
        stage_shadow_loaded = 0;
        return;
    }
    if (!stage_shadow_loaded) {
        stage_shadow_load();
    }
    const int shell = stage_camera.room == CT_STAGE_LAVOS_SHELL;
    unsigned casters = shell || stage_camera.room == CT_STAGE_LAVOS_CORE ? STAGE_SHADOW_CASTERS
                                                                         : STAGE_SHADOW_MEMBERS;
    for (unsigned caster = 0; caster < casters; ++caster) {
        const CtBattleUnit *unit = w->battle.units + stage_shadow_units[caster];
        StageShadow *shadow = stage_shadow + caster;
        const EventActor *actor = w->events.actors + unit->actor;

        if ((shell && caster == STAGE_SHADOW_MEMBERS) || !unit->present ||
            unit->actor >= w->events.actor_count || !actor->defined || !actor->visible ||
            actor->dead || !actor->positioned) {
            shadow->generation = 0;
            continue;
        }
        /* The fixed position is the floor's; the pixel position adds the leap. */
        int ground = (actor->fixed_y + 1) >> 4;
        if (shadow->generation != stage_point_generation || shadow->x != actor->x ||
            shadow->y != actor->y || shadow->ground != ground) {
            shadow->x = actor->x;
            shadow->y = actor->y;
            shadow->ground = (int16_t)ground;
            stage_shadow_place(shadow);
        }
        if (!shadow->shown || oam_count >= OAM_LIMIT ||
            (small && stage_size_used >= STAGE_SIZE_SLOTS)) {
            continue;
        }
        unsigned attribute0 = shadow->attribute0, attribute1 = shadow->attribute1;
        /* A matrix of its own: looking for an equal one costs more than the slot is worth. */
        if ((small || shadow->step != STAGE_SHADOW_NATURAL_STEP) &&
            stage_size_used < STAGE_SIZE_SLOTS) {
            unsigned matrix = stage_size_used++;
            stage_size_pa[matrix] = (int16_t)(shadow->step >> small);
            stage_size_pd[matrix] = shadow->step;
            attribute0 |= AFFINE;
            attribute1 |= (STAGE_SIZE_MATRICES + matrix) << 9;
        }
        /* No mask: it covers nothing and nothing is cut out of it. */
        oam_info[oam_count].mask = 0;
        oam_info[oam_count].actor = NO_ACTOR_TAG;
        uint16_t *entry = oam + oam_count++ * 4;
        entry[0] = (uint16_t)attribute0;
        entry[1] = (uint16_t)attribute1;
        unsigned priority = shell && caster >= STAGE_SHADOW_MEMBERS ? STAGE_SHADOW_SHELL_PRIORITY
                                                                   : STAGE_SHADOW_PRIORITY;
        entry[2] = (uint16_t)(look | (priority << 10));
    }
}

/* OAM's sort moves objects; the matrices stay at their fixed slots. */
static STAGE_HOT void stage_matrices(void)
{
    unsigned k;
    for (k = 0; k < stage_size_used; k++) {
        unsigned m = (STAGE_SIZE_MATRICES + k) * 16;
        oam_sorted[m + 3] = (uint16_t)stage_size_pa[k];
        oam_sorted[m + 7] = 0;
        oam_sorted[m + 11] = 0;
        oam_sorted[m + 15] = (uint16_t)stage_size_pd[k];
    }
    for (k = 0; k < stage_flame_count; k++) {
        oam_sorted[k * 16 + 3] = (uint16_t)stage_flame_pa[k];
        oam_sorted[k * 16 + 7] = 0;
        oam_sorted[k * 16 + 11] = 0;
        oam_sorted[k * 16 + 15] = (uint16_t)stage_flame_pa[k];
    }
}

/* The two scroll words of a wide page's 160 lines, four lines a turn: a shake changes them
   every frame. */
static void stage_scroll_rows(uint32_t *wide, const uint32_t scroll[2])
{
    enum { LINES = 160, LINES_PER_TURN = 4 };

    const uint32_t bg0 = scroll[0], bg1 = scroll[1];

    for (unsigned turn = LINES / LINES_PER_TURN; turn; --turn) {
        wide[STAGE_ROW_BG0] = bg0;
        wide[STAGE_ROW_BG1] = bg1;
        wide[STAGE_WIN_ROW + STAGE_ROW_BG0] = bg0;
        wide[STAGE_WIN_ROW + STAGE_ROW_BG1] = bg1;
        wide[2 * STAGE_WIN_ROW + STAGE_ROW_BG0] = bg0;
        wide[2 * STAGE_WIN_ROW + STAGE_ROW_BG1] = bg1;
        wide[3 * STAGE_WIN_ROW + STAGE_ROW_BG0] = bg0;
        wide[3 * STAGE_WIN_ROW + STAGE_ROW_BG1] = bg1;
        wide += LINES_PER_TURN * STAGE_WIN_ROW;
    }
}

/* A wide page that holds this camera's rows with another shake or scroll: its own
   reference points are moved (stage_shake_lines) and its scroll words rewritten. It needs
   nothing from the rows page, which an effect's windows leave alone (stage_registers).
   `copied`: the page was just copied from the rows page, so it holds that page's shake
   and scroll words, whatever they are now. In the cartridge: the bank has no room. */
static __attribute__((noinline, target("arm"), optimize("O2"))) void
stage_wide_patch(uint32_t *wide, unsigned p, const uint32_t scroll[2], unsigned copied)
{
    if (copied) {
        stage_wide_cam[p] = stage_cam_serial;
        stage_wide_shake[p] = stage_rows_shake[stage_page];
        stage_wide_scroll[p][0] = stage_rows_scroll[stage_page][0];
        stage_wide_scroll[p][1] = stage_rows_scroll[stage_page][1];
    }
    if (stage_wide_shake[p] != stage_shake_key) {
        stage_shake_lines(&stage_camera, wide + STAGE_ROW_AFFINE, STAGE_WIN_ROW, 1, 160,
                          (int8_t)stage_wide_shake[p], (int8_t)(stage_wide_shake[p] >> 8));
    }
    if (stage_wide_scroll[p][0] != scroll[0] || stage_wide_scroll[p][1] != scroll[1]) {
        stage_scroll_rows(wide, scroll);
    }
    stage_wide_scroll[p][0] = scroll[0];
    stage_wide_scroll[p][1] = scroll[1];
    stage_wide_shake[p] = stage_shake_key;
}

/* The wide stream's page for this frame (the one not on screen): the raster rows with four
   more words a line, up to WIN0H/WIN1H, which the caller fills. Copied from the rows page
   only for another camera build; then a new scroll or shake moves only its own scroll words
   and reference points (Dark Matter's shake moves them every frame, and copying all 160
   lines had cost about 35,000). */
static __attribute__((noinline, target("arm"), optimize("O2"))) void
stage_copy_wide(uint32_t *wide, const uint32_t *rows)
{
    /* BG2CNT through BG2Y, then the four words for BG3's unused affine registers. */
    for (unsigned line = 0; line < 160; ++line) {
        __asm__ volatile("ldmia %[src]!, {r2-r10}\n\t"
                         "stmia %[dst], {r2-r10}"
                         : [src] "+&r"(rows)
                         : [dst] "r"(wide)
                         : "r2", "r3", "r4", "r5", "r6", "r7", "r8", "r9", "r10", "memory");
        wide[STAGE_ROW_WORDS] = 0;
        wide[STAGE_ROW_WORDS + 1] = 0;
        wide[STAGE_ROW_WORDS + 2] = 0;
        wide[STAGE_ROW_WORDS + 3] = 0;
        wide += STAGE_WIN_ROW;
    }
}

static STAGE_HOT uint32_t *stage_wide(const uint32_t *rows, const uint32_t scroll[2])
{
    unsigned page = stage_wide_page ^= 1u;
    unsigned copied = stage_wide_cam[page] != stage_cam_serial;
    uint32_t *wide = menu_cache + STAGE_WIN_AT + page * 160 * STAGE_WIN_ROW;
    if (copied) {
        stage_copy_wide(wide, rows + STAGE_ROW_WORDS);
    }
    stage_wide_patch(wide, page, scroll, copied);
    return wide;
}

/* Prepare the next inactive window page after a camera has settled. This runs
   after mandatory drawing, and only with enough scanlines to finish before VBlank. */
static __attribute__((target("arm"))) __attribute__((noinline)) void stage_wide_prefetch(void)
{
    enum { STABLE_FRAMES = 4, COPY_SCANLINES = 48 };

    static uint32_t camera_serial;
    static unsigned stable_frames;
    unsigned page = stage_wide_page ^ 1u;
    uint32_t scroll[2];
    if (g_video.raster_width != STAGE_ROW_WORDS) {
        return;
    }
    if (camera_serial != stage_cam_serial) {
        camera_serial = stage_cam_serial;
        stable_frames = 0;
        return;
    }
    if (stable_frames < STABLE_FRAMES) {
        ++stable_frames;
        return;
    }
    if (stage_wide_cam[page] == stage_cam_serial || platform_lines_left() < COPY_SCANLINES) {
        return;
    }
    scroll[0] = g_video.scroll[0][0] | (uint32_t)g_video.scroll[0][1] << 16;
    scroll[1] = g_video.scroll[1][0] | (uint32_t)g_video.scroll[1][1] << 16;
    stage_wide(menu_cache + STAGE_ROWS_AT + stage_page * 161 * STAGE_ROW_WORDS, scroll);
}

/* Scroll changes can reuse the other page only if its affine rows have the
   same camera and shake. Keep the copied rows and their tags together. */
static __attribute__((noinline)) uint32_t *stage_scroll_page(uint32_t *pages)
{
    enum { PAGE = VIDEO_RASTER_LINES * STAGE_ROW_WORDS };

    unsigned next = stage_page ^ 1u;
    uint32_t *to = pages + next * PAGE;
    if (stage_rows_cam[next] != stage_cam_serial || stage_rows_shake[next] != stage_shake_key) {
        platform_copy32(pages + stage_page * PAGE, to, PAGE);
        stage_rows_cam[next] = stage_cam_serial;
        stage_rows_shake[next] = stage_shake_key;
        stage_rows_scroll[next][0] = stage_rows_scroll[stage_page][0];
        stage_rows_scroll[next][1] = stage_rows_scroll[stage_page][1];
    }
    stage_page = (uint8_t)next;
    return to;
}

/* The same camera with another shake: the other rows page (this one is on screen) takes
   these rows if it has another camera's, and its reference points are moved. Outside the
   bank, which has no room for it; the work is stage_shake_lines's, in the cartridge too. */
static __attribute__((noinline)) void stage_shake_page(uint32_t *pages)
{
    unsigned next = stage_page ^ 1u;
    uint32_t *to = pages + next * 161 * STAGE_ROW_WORDS;
    if (stage_rows_cam[next] != stage_cam_serial) {
        memcpy(to, pages + stage_page * 161 * STAGE_ROW_WORDS, 161 * STAGE_ROW_WORDS * 4);
        stage_rows_cam[next] = stage_cam_serial;
        stage_rows_scroll[next][0] = stage_rows_scroll[stage_page][0];
        stage_rows_scroll[next][1] = stage_rows_scroll[stage_page][1];
        stage_rows_shake[next] = stage_rows_shake[stage_page];
    }
    stage_shake_lines(&stage_camera, to + STAGE_ROW_AFFINE, STAGE_ROW_WORDS, 0, 161,
                      (int8_t)stage_rows_shake[next], (int8_t)(stage_rows_shake[next] >> 8));
    stage_rows_shake[next] = stage_shake_key;
    stage_page = (uint8_t)next;
}

/* Line 0's reference points for a frame whose rows page still holds an older shake (an
   effect's windows are on and the page was left alone): row0 takes them directly. */
static __attribute__((noinline)) void stage_row0_shake(uint32_t *row, const uint32_t *rows)
{
    uint32_t line[STAGE_ROW_WORDS];
    unsigned i;
    for (i = 0; i < STAGE_ROW_WORDS; i++) {
        line[i] = rows[i];
    }
    stage_shake_lines(&stage_camera, line + STAGE_ROW_AFFINE, STAGE_ROW_WORDS, 0, 1,
                      (int8_t)stage_rows_shake[stage_page],
                      (int8_t)(stage_rows_shake[stage_page] >> 8));
    row[8 + 2] = line[STAGE_ROW_X];
    row[8 + 3] = line[STAGE_ROW_Y];
}

/* The effect's shake for this frame. The geyser's cylinder is projected again, as it is
   after any change to the rows. */
/* Half the program's shake, never less than a pixel in its direction (so a one-pixel
   shake still shows), and taken every
   other frame: each change re-patches the rows (about 20,000 cycles), and a full shake
   changed every frame. */
static int stage_shake_half(int s)
{
    return s > 1 ? s / 2 : s < -1 ? s / 2 : s;
}

static uint8_t stage_lines_move; /* the effect moves BG3 by the line in this frame */

static __attribute__((noinline)) void stage_shake_set(const WorldState *w)
{
    int sx = 0, sy = 0;
    if (w->battle.script.on) {
        sx = stage_shake_half(w->battle.script.program.shake_x);
        sy = stage_shake_half(w->battle.script.program.shake_y);
    }
    if ((stage_camera.frame & 1) && (sx | sy) && (stage_camera.shake_x | stage_camera.shake_y)) {
        sx = stage_camera.shake_x;
        sy = stage_camera.shake_y;
    }
    if (stage_camera.shake_x != sx || stage_camera.shake_y != sy) {
        stage_camera.shake_x = (int8_t)sx;
        stage_camera.shake_y = (int8_t)sy;
        stage_geyser_projected = 0;
    }
    stage_shake_key = STAGE_SHAKE_KEY(sx, sy);
    stage_lines_move = (uint8_t)fx_bg_stage_moves(w);
    if (stage_lines_move) {
        /* The page on screen holds the last frame's lines: these go to the other one. */
        stage_rows_scroll[stage_page][0] = UINT32_MAX;
    }
}

/* The Devourer's registers. Its rows stream four words a line where Magus's stream nine,
   and an effect's windows go to the screen from their own table (window_lines): each word
   a line costs the frame about 1,100 cycles of DMA from EWRAM, and Magus's wide page a
   copy besides. */
/* A scene's own window (the blast that throws Magus back), one word a line for the stage's
   window stream. Returns 0 when the scene has none. */
static const uint32_t *stage_scene_window(void)
{
    enum { WINDOW_0 = 0x2000, LINES = 161 };

    const uint16_t *source = g_video.win0h;
    uint32_t *lines;

    if (!source || !(g_video.dispcnt & WINDOW_0)) {
        return 0;
    }
    fx_win_page ^= 1;
    lines = fx_win_lines[fx_win_page];
    for (unsigned i = 0; i < LINES; ++i) {
        lines[i] = source[i];
    }
    g_video.win0h = 0;
    return lines;
}

static __attribute__((noinline)) void eclipse_registers(const uint32_t *fx)
{
    enum { WORDS = STAGE_ECLIPSE_ROW_WORDS, PAGE = 161 * WORDS, AFFINE_WORD = 8, WINDOW_WORD = 16 };

    enum { LAYERS = 0x0F07, MODE_1 = 1, SHELL_AND_FLOOR = 0x0600, EFFECT_LAYER = 0x0100 };

    uint32_t *pages = menu_cache + STAGE_ROWS_AT;
    uint32_t *row = stage_row0[stage_row_page ^= 1];
    int effect_layer = fx_bg_host == 0 || (fx_tint_layer && fx_tint_index == 0);

    stage_schala_update();
    if (stage_camera.moved) {
        stage_page ^= 1;
        stage_build_rows(&stage_camera, pages + stage_page * PAGE, 0, 0);
        stage_camera.moved = 0;
        stage_rows_cam[stage_page] = ++stage_cam_serial;
        stage_rows_shake[stage_page] = stage_shake_key;
    } else if (stage_rows_shake[stage_page] != stage_shake_key) {
        const uint32_t *shown = pages + stage_page * PAGE;
        unsigned next = stage_page ^ 1u;
        if (stage_rows_cam[next] != stage_cam_serial) {
            memcpy(pages + next * PAGE, shown, PAGE * sizeof(*pages));
            stage_rows_cam[next] = stage_cam_serial;
            stage_rows_shake[next] = stage_rows_shake[stage_page];
        }
        stage_shake_lines(&stage_camera, pages + next * PAGE, WORDS, 0, 161,
                          (int8_t)stage_rows_shake[next], (int8_t)(stage_rows_shake[next] >> 8));
        stage_rows_shake[next] = stage_shake_key;
        stage_page = (uint8_t)next;
    }

    g_video.dispcnt = (uint16_t)((g_video.dispcnt & ~LAYERS) | MODE_1 | SHELL_AND_FLOOR |
                                 (effect_layer ? EFFECT_LAYER : 0));
    if (!effect_layer) {
        g_video.bgcnt[0] = 0;
        g_video.scroll[0][0] = g_video.scroll[0][1] = 0;
    }
    if (!(fx_tint_layer && fx_tint_index == 1)) {
        g_video.bgcnt[1] = ECLIPSE_SHELL_CNT;
        g_video.scroll[1][0] =
            (uint16_t)((stage_shell_x(&stage_camera) + stage_camera.shake_x) & 511);
        g_video.scroll[1][1] =
            (uint16_t)((stage_shell_y(&stage_camera) + stage_camera.shake_y) & 255);
    }
    g_video.bgcnt[2] = ECLIPSE_FLOOR_CNT;
    g_video.bgcnt[3] = 0;
    if (stage_camera.scene == STAGE_SCENE_FULL) {
        /* The Gate's swirl stands behind the room and shows only through its opening. */
        enum { PRIORITY = 3, ROOM_PRIORITY = 2 };

        g_video.bgcnt[1] = (uint16_t)((g_video.bgcnt[1] & ~PRIORITY) | ROOM_PRIORITY);
        g_video.bgcnt[2] = (uint16_t)((g_video.bgcnt[2] & ~PRIORITY) | ROOM_PRIORITY);
    }

    const uint32_t *rows = pages + stage_page * PAGE;
    row[0] = g_video.dispcnt;
    row[1] = 0x0008;
    row[2] = g_video.bgcnt[0] | (uint32_t)g_video.bgcnt[1] << 16;
    row[3] = g_video.bgcnt[2];
    for (unsigned i = 0; i < 4; ++i) {
        row[4 + i] = g_video.scroll[i][0] | (uint32_t)g_video.scroll[i][1] << 16;
        row[AFFINE_WORD + i] = rows[i];
        row[AFFINE_WORD + WORDS + i] = 0;
    }
    if (fx) {
        for (unsigned i = WINDOW_WORD; i < VIDEO_RASTER_WORDS; ++i) {
            row[i] = fx[i];
        }
        row[0] = (fx[0] & 0xFFFFu & ~LAYERS) | (g_video.dispcnt & LAYERS);
        g_video.window_lines = fx_win_lines[fx_win_page] + 1;
    } else {
        const uint32_t *window = stage_scene_window();
        row[WINDOW_WORD] = window ? window[0] : 0;
        g_video.window_lines = window ? window + 1 : 0;
        row[17] = g_video.win0v;
        row[18] = g_video.winin | (uint32_t)g_video.winout << 16;
        row[19] = g_video.mosaic;
        row[20] = g_video.bldcnt | (uint32_t)g_video.bldalpha << 16;
        row[21] = g_video.bldy;
    }
    g_video.raster = row;
    g_video.raster_lines = rows + WORDS;
    g_video.raster_first = AFFINE_WORD;
    g_video.raster_width = WORDS;
}

/* The flames' palette follows the frame's brightness blend. `fx` is an effect's row 0, or
   null. In the cartridge: it runs once a frame, and the bank has no room. */
static __attribute__((noinline)) void stage_flame_blend(const uint32_t *fx)
{
    enum { KIND = 0xC0, BRIGHTEN = 0x80, DARKEN = 0xC0, DARKENED = 0x40, FULL = 16 };

    unsigned kind = (fx ? (unsigned)fx[20] : g_video.bldcnt) & KIND;
    unsigned level = (fx ? (unsigned)fx[21] : g_video.bldy) & 31;
    unsigned bake = 0;

    if (level > FULL) {
        level = FULL;
    }
    if (kind == BRIGHTEN) {
        bake = level;
    } else if (kind == DARKEN && level) {
        bake = DARKENED | level;
    }
    if (stage_flame_bldy != bake) {
        stage_flame_bldy = (uint8_t)bake;
        palette_dirty = 1;
    }
}

/* An effect's line motion, in the frame's first row and in its line stream: the one that
   restates BG0's scroll, or the windows' stream where no window is open. The page of the
   first kind then holds no single scroll. */
static __attribute__((noinline)) void stage_effect_motion(const WorldState *w)
{
    enum { BG0_SCROLL_WORD = 4 };

    uint32_t *row = stage_row0[stage_row_page];

    if (!stage_lines_move) {
        return;
    }
    if (stage_restates_bg0()) {
        unsigned stride = g_video.raster_width;
        uint32_t *lines = menu_cache + (g_video.raster_lines - menu_cache);
        fx_bg_stage_lines(w, row + BG0_SCROLL_WORD, lines + STAGE_ROW_BG0, stride);
        if (stride == STAGE_ROW_WORDS) {
            stage_rows_scroll[stage_page][0] = UINT32_MAX;
        } else {
            stage_wide_scroll[stage_wide_page][0] = UINT32_MAX;
        }
    } else if (!g_video.window_lines) {
        uint32_t *lines = fx_win_lines[fx_win_page ^= 1];
        fx_bg_stage_lines(w, row + BG0_SCROLL_WORD, lines, 1);
        g_video.window_lines = lines;
        g_video.window_lines_word = BG0_SCROLL_WORD;
    }
}

static __attribute__((noinline)) void stage_finish_registers(const WorldState *w)
{
    stage_effect_motion(w);
    stage_matrices();
}

static void lavos_registers(const WorldState *w, const uint32_t *fx);

/* The registers of the stages whose fights leave the bank's functions alone. */
static __attribute__((noinline)) void stage_other_registers(const WorldState *w, const uint32_t *fx)
{
    if (stage_camera.room == CT_STAGE_ECLIPSE) {
        eclipse_registers(fx);
    } else {
        lavos_registers(w, fx);
    }
    stage_finish_registers(w);
}

static STAGE_HOT void stage_registers(const WorldState *w)
{
    const uint32_t *fx =
        g_video.raster == fx_win_rows[0] || g_video.raster == fx_win_rows[1] ? g_video.raster : 0;
    uint32_t *pages = menu_cache + STAGE_ROWS_AT, *rows, *row;
    int far_x, far_y, moved = 0;
    unsigned i;
    uint32_t scroll[2];
    stage_shake_set(w);
    if (stage_camera.room != CT_STAGE_MAGUS) {
        stage_other_registers(w, fx);
        return;
    }
    row = stage_row0[stage_row_page ^= 1];
    if (stage_camera.moved) {
        stage_page ^= 1;
        stage_build_rows(&stage_camera, pages + stage_page * 161 * STAGE_ROW_WORDS, STAGE_WALL_CNT,
                         STAGE_FLOOR_CNT);
        stage_camera.moved = 0;
        stage_geyser_projected = 0;
        stage_rows_cam[stage_page] = ++stage_cam_serial;
        stage_rows_scroll[stage_page][0] = stage_rows_scroll[stage_page][1] = 0xffffffffu;
        stage_rows_shake[stage_page] = stage_shake_key;
        moved = 1;
    } else if (stage_rows_shake[stage_page] != stage_shake_key && !fx) {
        /* While an effect's windows are on the screen reads the wide page, which follows a
           shake by itself; the rows page catches up on the first frame without them. */
        stage_shake_page(pages);
        moved = 1;
    }
    rows = pages + stage_page * 161 * STAGE_ROW_WORDS;
    far_x = stage_far_x(&stage_camera);
    far_y = stage_statue_y(&stage_camera);
    g_video.dispcnt =
        (uint16_t)((g_video.dispcnt & ~0x0F07u) | 1u | 0x0600u |
                   (fx_bg_host == 0 || (fx_tint_layer && fx_tint_index == 0) ? 0x0100u : 0));
    if (fx_bg_host != 0 && !(fx_tint_layer && fx_tint_index == 0)) {
        g_video.bgcnt[0] = 0;
        g_video.scroll[0][0] = g_video.scroll[0][1] = 0;
    }
    if (!(fx_tint_layer && fx_tint_index == 1)) {
        /* 64 cells wide (screens 29-30): a pan shows empty floor past a near pillar, not
           the other side's pillar wrapping round. */
        g_video.bgcnt[1] = (uint16_t)(3u | (29u << 8) | (1u << 14));
        g_video.scroll[1][0] = (uint16_t)(far_x & 511);
        g_video.scroll[1][1] = (uint16_t)(far_y & 255);
    }
    g_video.bgcnt[2] = (uint16_t)STAGE_FLOOR_CNT;
    g_video.bgcnt[3] = 0;
    /* The stream restates the scroll words, so they change with the shake. */
    scroll[0] = g_video.scroll[0][0] | (uint32_t)g_video.scroll[0][1] << 16;
    scroll[1] = g_video.scroll[1][0] | (uint32_t)g_video.scroll[1][1] << 16;
    if (!fx && (scroll[0] != stage_rows_scroll[stage_page][0] ||
                scroll[1] != stage_rows_scroll[stage_page][1])) {
        if (!moved) {
            rows = stage_scroll_page(pages);
        }
        stage_rows_scroll[stage_page][0] = scroll[0];
        stage_rows_scroll[stage_page][1] = scroll[1];
        for (i = 0; i < 161; i++) {
            rows[i * STAGE_ROW_WORDS + STAGE_ROW_BG0] = scroll[0];
            rows[i * STAGE_ROW_WORDS + STAGE_ROW_BG1] = scroll[1];
        }
    }
    if (!g_video.bldcnt && !g_video.bldy) {
        g_video.bldcnt = 0x2042;
        g_video.bldalpha = STAGE_HAZE_ALPHA;
    }
    row[0] = g_video.dispcnt;
    row[1] = 0x0008;
    row[2] = g_video.bgcnt[0] | (uint32_t)g_video.bgcnt[1] << 16;
    row[3] = rows[STAGE_ROW_CNT];
    if (fx || (g_video.bldcnt & 0x80) || stage_flame_bldy) {
        stage_flame_blend(fx);
    }
    for (i = 0; i < 4; i++) {
        row[4 + i] = g_video.scroll[i][0] | (uint32_t)g_video.scroll[i][1] << 16;
    }
    for (i = 0; i < 4; i++) {
        row[8 + i] = rows[5 + i];
    }
    if (stage_rows_shake[stage_page] != stage_shake_key) {
        stage_row0_shake(row, rows);
    }
    row[12] = row[13] = row[14] = row[15] = 0;
    row[16] = 0;
    row[17] = g_video.win0v | (uint32_t)0 << 16;
    row[18] = g_video.winin | (uint32_t)g_video.winout << 16;
    row[19] = g_video.mosaic;
    row[20] = g_video.bldcnt | (uint32_t)g_video.bldalpha << 16;
    row[21] = g_video.bldy;
    g_video.raster_first = 3;
    if (!fx && stage_curtain_open && stage_curtain_lines) {
        /* The opening curtain: WIN0 per line through the wide stream, the stage inside it. */
        uint32_t *wide = stage_wide(rows, scroll);
        const uint16_t *lines = stage_curtain_lines;
        for (i = 0; i < 160; i++) {
            wide[i * STAGE_WIN_ROW + 13] = lines[i + 1 < 160 ? i + 1 : 159];
        }
        row[0] |= 0x2000;
        row[16] = lines[0];
        row[17] = 160;
        row[18] = 0x3fu | (0x20u << 16);
        g_video.raster_lines = wide;
        g_video.raster_width = STAGE_WIN_ROW;
    } else if (fx) {
        /* A program's windows reach further down the registers: a wider stream. */
        uint32_t *wide = stage_wide(rows, scroll);
        const uint32_t *lines = fx_win_lines[fx_win_page] + 1;
        for (i = 0; i < 160; i++) {
            wide[i * STAGE_WIN_ROW + 13] = lines[i];
        }
        row[0] = fx[0] & 0xF0F8u;
        row[0] |= g_video.dispcnt & 0x0F07u;
        for (i = 16; i < 22; i++) {
            row[i] = fx[i];
        }
        g_video.raster_lines = wide;
        g_video.raster_width = STAGE_WIN_ROW;
    } else {
        g_video.raster_lines = rows + STAGE_ROW_WORDS;
        g_video.raster_width = STAGE_ROW_WORDS;
    }
    g_video.raster = row;
    stage_finish_registers(w);
}
