/* Part of render.c (the boss stages of the fight in 1999 A.D.): included there, never compiled
 * alone. */
/* ------------------------------------------------------- Lavos's stages -- */
/* Scenes 467, 475 and 479, drawn by tools/lavos_stage_assets.py. BG0 is the effect layer, as
   on every stage. In the first two rooms BG1 is the shell or the body and BG2 is affine: per
   line, HBlank DMA makes it the sky or wall upright (character block 0, after BG1's tiles)
   or the floor in perspective (block 1). In the last room BG2 is the vortex, a text layer,
   and BG1 an era's picture added to it. The rooms are never shown flat: the frame that loads
   one shows the backdrop, and the next is the stage's. */
enum {
    LAVOS_FRONT_SCREEN = 28,
    LAVOS_FLOOR_SCREEN = 29,
    LAVOS_BACK_SCREEN = 30,
    LAVOS_BLOCK_BYTES = 0x4000,
    LAVOS_SCREEN_BYTES = 0x800,
    LAVOS_FRONT_CNT = 3u | (LAVOS_FRONT_SCREEN << 8),
    LAVOS_BACK_CNT = 3u | (LAVOS_BACK_SCREEN << 8) | (1u << 13) | (1u << 14),
    LAVOS_WATER_CNT = 3u | (1u << 2) | (LAVOS_FLOOR_SCREEN << 8) | (1u << 13),
    LAVOS_PIT_CNT = 3u | (1u << 2) | (LAVOS_FLOOR_SCREEN << 8) | (1u << 14),
    LAVOS_VORTEX_CNT = 3u | (LAVOS_FRONT_SCREEN << 8),
    LAVOS_SECOND_VORTEX_CNT = 3u | (LAVOS_FLOOR_SCREEN << 8),
    LAVOS_ERA_CNT = 3u | (1u << 2) | (LAVOS_BACK_SCREEN << 8)
};

#define LAVOS_CHARS(block)   ((volatile uint32_t *)(0x06000000u + (block) * LAVOS_BLOCK_BYTES))
#define LAVOS_SCREEN(screen) ((volatile uint32_t *)(0x06000000u + (screen) * LAVOS_SCREEN_BYTES))

/* What the scene's map changes (E4, E5) have left of the front layer. */
enum LavosFront { LAVOS_FRONT_WHOLE, LAVOS_FRONT_OPENED, LAVOS_FRONT_GONE };

static uint8_t lavos_front;
static uint32_t lavos_front_revision;
static uint8_t lavos_pipe_phase, lavos_sky_step, lavos_frames;
/* The era in VRAM and the one on its way (CtLavosCore.era), the page of the wave's lines and
   what they were made from. */
static uint8_t lavos_era, lavos_era_due, lavos_era_part, lavos_wave_page;
static uint32_t lavos_wave_key;

static int stage_is_lavos(int room)
{
    return room >= CT_STAGE_LAVOS_SHELL && room <= CT_STAGE_LAVOS_CORE;
}

/* Expand a word packet into hidden VRAM. That takes the word expander, as VRAM has no byte
   writes; a fight's own bank goes back after it. */
static void lavos_unpack(const uint32_t *packet, volatile uint32_t *to)
{
    enum { LENGTH_WORD_BYTES = 4 };

    const uint8_t *payload = (const uint8_t *)packet + CT_PACKET_HEADER_BYTES;
    PlatformWorkBank bank = platform_work_bank_loaded();

    platform_work_bank(PLATFORM_WORK_STORAGE);
    ct_storage_expand_words((uint32_t *)(uintptr_t)to, payload,
                            payload + packet[0] - LENGTH_WORD_BYTES);
    platform_work_bank(bank);
}

/* A map cell of BG1, 16 pixels a side, and the one the scripts would copy over it. */
static int lavos_cell_taken(const WorldState *w, unsigned column, unsigned row,
                            unsigned from_column, unsigned from_row)
{
    const uint16_t *cells = w->tile_map[0];
    unsigned width = w->scene->layers[0].width;

    return cells[row * width + column] == cells[from_row * width + from_column];
}

static enum LavosFront lavos_front_now(const WorldState *w)
{
    enum { CLEAR_FROM = 16, BODY_COLUMN = 8, BODY_ROW = 5, MOUTH = 6 };

    if (lavos_cell_taken(w, BODY_COLUMN, BODY_ROW, BODY_COLUMN, BODY_ROW + CLEAR_FROM)) {
        return LAVOS_FRONT_GONE;
    }
    if (stage_camera.room == CT_STAGE_LAVOS_SHELL &&
        lavos_cell_taken(w, MOUTH, MOUTH, CLEAR_FROM, CLEAR_FROM)) {
        return LAVOS_FRONT_OPENED;
    }
    return LAVOS_FRONT_WHOLE;
}

static const uint16_t *lavos_front_map(void)
{
    if (stage_camera.room == CT_STAGE_LAVOS_INNER) {
        return ct_lavos_inner_map;
    }
    return lavos_front == LAVOS_FRONT_OPENED ? ct_lavos_shell_opened_map : ct_lavos_shell_map;
}

static unsigned lavos_front_map_cells(void)
{
    return stage_camera.room == CT_STAGE_LAVOS_INNER ? CT_LAVOS_INNER_MAP_CELLS
                                                     : CT_LAVOS_SHELL_MAP_CELLS;
}

/* The shell or the inner body, with the pictures behind and under it. */
static void lavos_load_floor_room(const WorldState *w)
{
    enum { SCREEN_WORDS = 512, MAP_WORDS = 256, WATER_MAP_WORDS = 64 };

    int shell = stage_camera.room == CT_STAGE_LAVOS_SHELL;

    lavos_unpack(shell ? ct_lavos_shell_block : ct_lavos_inner_block, LAVOS_CHARS(0));
    lavos_unpack(shell ? ct_lavos_shell_floor : ct_lavos_inner_floor, LAVOS_CHARS(1));
    lavos_front = lavos_front_now(w);
    platform_fill32(0, LAVOS_SCREEN(LAVOS_FRONT_SCREEN), SCREEN_WORDS);
    platform_copy32(lavos_front_map(), LAVOS_SCREEN(LAVOS_FRONT_SCREEN),
                    lavos_front_map_cells() / 2);
    platform_copy32(shell ? ct_lavos_shell_back_map : ct_lavos_inner_back_map,
                    LAVOS_SCREEN(LAVOS_BACK_SCREEN), MAP_WORDS);
    platform_copy32(shell ? ct_lavos_shell_floor_map : ct_lavos_inner_floor_map,
                    LAVOS_SCREEN(LAVOS_FLOOR_SCREEN), shell ? WATER_MAP_WORDS : MAP_WORDS);
}

/* The vortex is the room's own front layer, in its own tiles. The second one of its defeat
   has the colours of the rows the eras use. */
static void lavos_load_vortex(void)
{
    enum { SIDE = 32, ROWS_BACK = 3, BANKS_BACK = ROWS_BACK << 12 };

    volatile uint32_t *to = LAVOS_SCREEN(LAVOS_FRONT_SCREEN),
                      *second = LAVOS_SCREEN(LAVOS_FLOOR_SCREEN);

    for (int row = 0; row < SIDE; ++row) {
        for (int column = 0; column < SIDE; column += 2) {
            uint32_t cells = source_entry(&sources[0][0], column, row) |
                             (uint32_t)source_entry(&sources[0][0], column + 1, row) << 16;
            *to++ = cells;
            *second++ = cells - (BANKS_BACK | (uint32_t)BANKS_BACK << 16);
        }
    }
    lavos_era = lavos_era_due = 0;
    lavos_wave_key = UINT32_MAX;
}

/* An era's map and, for the wave to reach past it, its outer rows again. */
static void lavos_era_map(const CtLavosEra *era)
{
    enum { ROWS = 20, LAST_ROW = 31, ROW_WORDS = 16 };

    volatile uint32_t *map = LAVOS_SCREEN(LAVOS_BACK_SCREEN);

    lavos_unpack(era->map, map);
    for (unsigned word = 0; word < ROW_WORDS; ++word) {
        map[ROWS * ROW_WORDS + word] = map[(ROWS - 1) * ROW_WORDS + word];
        map[LAST_ROW * ROW_WORDS + word] = map[word];
    }
}

/* An era's picture, a part a frame from the frame after the program asked for it. Its
   colours are black until the program fades them in, and it shows once it is whole. */
static void lavos_era_tick(const CtLavosCore *core)
{
    enum { TILE_WORDS = 8, PART_WORDS = CT_LAVOS_ERA_PART_TILES * TILE_WORDS };

    if (core->era == lavos_era) {
        return;
    }
    if (core->era != lavos_era_due) {
        lavos_era_due = core->era;
        lavos_era_part = 0;
        return;
    }
    lavos_era = 0;
    if (!core->era) {
        return;
    }
    const CtLavosEra *era = ct_lavos_eras + core->era - 1;
    while (lavos_era_part < CT_LAVOS_ERA_PARTS && !era->tiles[lavos_era_part]) {
        ++lavos_era_part;
    }
    if (lavos_era_part < CT_LAVOS_ERA_PARTS) {
        lavos_unpack(era->tiles[lavos_era_part], LAVOS_CHARS(1) + lavos_era_part * PART_WORDS);
        ++lavos_era_part;
        return;
    }
    lavos_era_map(era);
    lavos_era = core->era;
}

/* Raise the stage of a room just loaded (load_field), in the frame that shows the backdrop. */
static __attribute__((noinline)) void lavos_stage_raise(const WorldState *w)
{
    int room = stage_scene_room(w);

    if (!video || !stage_is_lavos(room)) {
        return;
    }
    stage_begin((enum CtStageRoom)room);
    stage_own_tiles = 1;
    lavos_front_revision = w->tile_revision;
    lavos_front = LAVOS_FRONT_WHOLE;
    if (room == CT_STAGE_LAVOS_CORE) {
        lavos_load_vortex();
    } else {
        lavos_load_floor_room(w);
    }
}

/* The next picture of the pipes' sway, in the tiles of the last. */
static void lavos_pipes_tick(void)
{
    enum { FRAMES_A_PHASE = 8, TILE_BYTES = 32 };

    if (lavos_frames % FRAMES_A_PHASE || lavos_front == LAVOS_FRONT_GONE) {
        return;
    }
    lavos_pipe_phase =
        (uint8_t)(lavos_pipe_phase + 1 == CT_LAVOS_PIPE_PHASES ? 0 : lavos_pipe_phase + 1);
    platform_queue_copy(ct_lavos_inner_pipes + lavos_pipe_phase * ct_lavos_pipes_words,
                        (volatile void *)(0x06000000u + ct_lavos_pipes_first_tile * TILE_BYTES),
                        ct_lavos_pipes_words);
}

/* The storm's light rises and falls, a third of the sky after the other. */
static void lavos_sky_tick(WorldState *w)
{
    enum { FRAMES_A_STEP = 4 };

    if (lavos_frames % FRAMES_A_STEP == 0) {
        lavos_stage_sky(w->events.system, lavos_sky_step);
        lavos_sky_step = (uint8_t)(lavos_sky_step + 1 == LAVOS_SKY_TURN ? 0 : lavos_sky_step + 1);
    }
}

/* The scripts' map changes to the front layer. */
static void lavos_front_tick(const WorldState *w)
{
    if (lavos_front_revision == w->tile_revision) {
        return;
    }
    lavos_front_revision = w->tile_revision;
    enum LavosFront now = lavos_front_now(w);
    if (now != lavos_front) {
        lavos_front = (uint8_t)now;
        platform_queue_copy(lavos_front_map(), LAVOS_SCREEN(LAVOS_FRONT_SCREEN),
                            lavos_front_map_cells() / 2);
    }
}

/* Once a frame. An action's first frame loads its graphics, so what is due waits for the next:
   returns 1 on that frame, for the camera to set out a frame later too. */
static int lavos_stage_tick(WorldState *w)
{
    static uint8_t acting;
    int action_starts = w->battle.action && !acting;

    acting = w->battle.action != 0;
    if (stage_camera.room != CT_STAGE_LAVOS_CORE) {
        lavos_front_tick(w);
    }
    if (w->battle.paused || (action_starts && stage_camera.room != CT_STAGE_LAVOS_CORE)) {
        return action_starts;
    }
    ++lavos_frames;
    if (stage_camera.room == CT_STAGE_LAVOS_CORE) {
        lavos_era_tick(&w->battle.core);
    } else if (stage_camera.room == CT_STAGE_LAVOS_INNER) {
        lavos_pipes_tick();
    } else if (stage_camera.room == CT_STAGE_LAVOS_SHELL) {
        lavos_sky_tick(w);
    }
    return action_starts;
}

/* The rows page for this frame: the camera's rows, the shake, and the two text layers'
   scrolls, which the stream restates. */
static const uint32_t *lavos_rows(void)
{
    enum { LINES = 161, PAGE = LINES * STAGE_ROW_WORDS };

    uint32_t *pages = menu_cache + STAGE_ROWS_AT;
    uint32_t scroll[2];
    int fresh = 0;

    if (stage_camera.moved || stage_camera.drifted) {
        stage_page ^= 1;
        stage_build_rows(&stage_camera, pages + stage_page * PAGE, LAVOS_BACK_CNT,
                         stage_camera.room == CT_STAGE_LAVOS_SHELL ? LAVOS_WATER_CNT
                                                                   : LAVOS_PIT_CNT);
        stage_camera.moved = stage_camera.drifted = 0;
        stage_rows_cam[stage_page] = ++stage_cam_serial;
        stage_rows_scroll[stage_page][0] = stage_rows_scroll[stage_page][1] = UINT32_MAX;
        stage_rows_shake[stage_page] = stage_shake_key;
        fresh = 1;
    } else if (stage_rows_shake[stage_page] != stage_shake_key) {
        stage_shake_page(pages);
        fresh = 1;
    }
    for (unsigned layer = 0; layer < 2; ++layer) {
        scroll[layer] = g_video.scroll[layer][0] | (uint32_t)g_video.scroll[layer][1] << 16;
    }
    if (scroll[0] != stage_rows_scroll[stage_page][0] ||
        scroll[1] != stage_rows_scroll[stage_page][1]) {
        if (!fresh) {
            unsigned next = stage_page ^ 1u;
            if (stage_rows_cam[next] != stage_cam_serial ||
                stage_rows_shake[next] != stage_shake_key) {
                platform_copy32(pages + stage_page * PAGE, pages + next * PAGE, PAGE);
                stage_rows_cam[next] = stage_cam_serial;
                stage_rows_shake[next] = stage_shake_key;
            }
            stage_page = (uint8_t)next;
        }
        uint32_t *line = pages + stage_page * PAGE;
        for (unsigned left = LINES; left; --left, line += STAGE_ROW_WORDS) {
            line[STAGE_ROW_BG0] = scroll[0];
            line[STAGE_ROW_BG1] = scroll[1];
        }
        stage_rows_scroll[stage_page][0] = scroll[0];
        stage_rows_scroll[stage_page][1] = scroll[1];
    }
    return pages + stage_page * PAGE;
}

/* The first line's registers, from the frame's own, and the windows of an effect or scene. */
static uint32_t *lavos_row0(const uint32_t *fx)
{
    enum {
        LAYER_BITS = 0x0F07,
        BG_WORDS = 4,
        SCROLL_WORD = 4,
        AFFINE_WORD = 8,
        WINDOW_WORD = 16,
        NO_FORCED_BLANK = 8
    };

    uint32_t *row = stage_row0[stage_row_page ^= 1];

    row[0] = g_video.dispcnt;
    row[1] = NO_FORCED_BLANK;
    row[2] = g_video.bgcnt[0] | (uint32_t)g_video.bgcnt[1] << 16;
    row[3] = g_video.bgcnt[2];
    for (unsigned i = 0; i < BG_WORDS; ++i) {
        row[SCROLL_WORD + i] = g_video.scroll[i][0] | (uint32_t)g_video.scroll[i][1] << 16;
        row[AFFINE_WORD + i] = row[AFFINE_WORD + BG_WORDS + i] = 0;
    }
    if (fx) {
        for (unsigned i = WINDOW_WORD; i < VIDEO_RASTER_WORDS; ++i) {
            row[i] = fx[i];
        }
        row[0] = (fx[0] & 0xFFFFu & ~LAYER_BITS) | (g_video.dispcnt & LAYER_BITS);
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
    return row;
}

static void lavos_front_scroll(void)
{
    g_video.scroll[1][0] =
        (uint16_t)((lavos_stage_front_x(&stage_camera) + stage_camera.shake_x) & 511);
    g_video.scroll[1][1] =
        (uint16_t)((lavos_stage_front_y(&stage_camera) + stage_camera.shake_y) & 511);
}

/* The rooms add their back layer to the front one, which is black wherever they meet. The
   stage puts the back layer behind the whole body, so there the body only covers it. */
static void lavos_front_covers(uint32_t *row)
{
    enum { BLEND_WORD = 20, FIRST_AND_MODE = 0xFF, FRONT_ADDED = 0x42, SECOND_BGS = 0x2600 };

    if ((row[BLEND_WORD] & FIRST_AND_MODE) == FRONT_ADDED) {
        row[BLEND_WORD] = (row[BLEND_WORD] & 0xFFFF0000u) | SECOND_BGS;
    }
}

static void lavos_floor_registers(const uint32_t *fx)
{
    enum {
        MODE_1 = 1,
        FRONT = 0x0200,
        FLOOR = 0x0400,
        AFFINE_WORD = 8,
        AFFINE_WORDS = 4,
        CNT_WORD = 3
    };

    int gone = lavos_front == LAVOS_FRONT_GONE;

    g_video.dispcnt |= (uint16_t)(MODE_1 | (gone ? 0 : FRONT) | FLOOR);
    if (!(fx_tint_layer && fx_tint_index == 1)) {
        g_video.bgcnt[1] = LAVOS_FRONT_CNT;
        lavos_front_scroll();
    }
    const uint32_t *rows = lavos_rows();
    g_video.bgcnt[2] = (uint16_t)rows[STAGE_ROW_CNT];
    uint32_t *row = lavos_row0(fx);
    lavos_front_covers(row);
    for (unsigned i = 0; i < AFFINE_WORDS; ++i) {
        row[AFFINE_WORD + i] = rows[STAGE_ROW_AFFINE + i];
    }
    g_video.raster = row;
    g_video.raster_lines = rows + STAGE_ROW_WORDS;
    g_video.raster_first = CNT_WORD;
    g_video.raster_width = STAGE_ROW_WORDS;
}

/* An era's lines, each moved by the wave. */
static const uint32_t *lavos_wave_lines(const CtLavosCore *core, int x, int y)
{
    enum { LINES = 161 };

    uint32_t *pages = menu_cache + STAGE_ROWS_AT;
    uint32_t scroll[CT_LAVOS_WAVE_LINES];
    uint32_t key = (uint32_t)(x & 511) | (uint32_t)(y & 511) << 9;

    for (unsigned line = 0; line < CT_LAVOS_WAVE_LINES; ++line) {
        int wave = lavos_core_wave(core, line);
        scroll[line] = (uint32_t)((x + wave) & 511) | (uint32_t)((y + wave) & 511) << 16;
        key = key * 33u + (uint32_t)(wave + 2);
    }
    if (key != lavos_wave_key) {
        lavos_wave_key = key;
        lavos_wave_page ^= 1;
        uint32_t *to = pages + lavos_wave_page * LINES;
        for (unsigned line = 0; line < LINES; ++line) {
            to[line] = scroll[line % CT_LAVOS_WAVE_LINES];
        }
    }
    return pages + lavos_wave_page * LINES;
}

/* Effect 84's circle (op 8A), which opens on the second vortex: the lines of window 0. */
static const uint32_t *lavos_circle_lines(const CtBattleProgram *program, int x, int y)
{
    uint32_t *lines = fx_win_lines[fx_win_page ^= 1];

    fx_window_lines_stage((const uint8_t (*)[4])program->win[program->clock & 1], x, y, 0, lines,
                          161, 0);
    return lines;
}

static void lavos_second_vortex_registers(const WorldState *w, uint32_t *row)
{
    enum {
        SECOND = 0x0200,
        WINDOW_0 = 0x2000,
        ALL = 0x3F,
        NOT_FIRST = ALL & ~4,
        NOT_SECOND = ALL & ~2,
        CENTRE_X = 128,
        CENTRE_Y = 112,
        FULL_HEIGHT = 160,
        WINDOW_WORD = 16
    };

    const CtBattleProgram *program = &w->battle.script.program;

    row[0] |= SECOND;
    row[2] = (row[2] & 0xFFFFu) | (uint32_t)LAVOS_SECOND_VORTEX_CNT << 16;
    row[5] = row[6];
    row[WINDOW_WORD + 1] = FULL_HEIGHT;
    row[WINDOW_WORD + 2] = NOT_FIRST | (uint32_t)NOT_SECOND << 16;
    row[0] |= WINDOW_0;
    row[WINDOW_WORD] = 0;
    if (program->windows) {
        const uint32_t *lines =
            lavos_circle_lines(program, CENTRE_X - CTA_SCREEN_W / 2 + stage_camera.shake_x,
                               CENTRE_Y - LAVOS_VORTEX_ROW + stage_camera.shake_y);
        row[WINDOW_WORD] = lines[0];
        g_video.window_lines = lines + 1;
    }
}

static void lavos_core_registers(const WorldState *w, const uint32_t *fx)
{
    enum {
        VORTEX = 0x0400,
        ERA = 0x0200,
        PAN_DIVISOR = 4,
        ERA_LEFT = 8,
        ERA_SLIDE = 6,
        SCROLL_WORD = 5,
        ADD_ERA = 0x2442,
        FULL = 0x1010
    };

    const CtLavosCore *core = &w->battle.core;
    /* Its colours would count twice in the fade that follows the white. */
    int era = lavos_era && lavos_era == core->era && !core->white && !fx && !g_video.bldcnt;

    g_video.dispcnt |= VORTEX;
    g_video.bgcnt[2] = LAVOS_VORTEX_CNT;
    g_video.scroll[2][0] = (uint16_t)((LAVOS_PICTURE_MIDDLE - CTA_SCREEN_W / 2 +
                                       stage_camera.pan / PAN_DIVISOR + stage_camera.shake_x) &
                                      511);
    g_video.scroll[2][1] =
        (uint16_t)((LAVOS_VORTEX_FIELD_ROW - LAVOS_VORTEX_ROW + stage_camera.shake_y) & 511);
    stage_camera.moved = 0;
    g_video.raster_lines = 0;
    g_video.raster_width = 0;
    if (era) {
        /* The picture lies nearer than the vortex, so the camera slides it further. */
        int slide = stage_camera.pan * 3 / 5;
        slide = slide > ERA_SLIDE ? ERA_SLIDE : slide < -ERA_SLIDE ? -ERA_SLIDE : slide;
        const uint32_t *lines =
            lavos_wave_lines(core, ERA_LEFT + slide + stage_camera.shake_x, stage_camera.shake_y);
        g_video.dispcnt |= ERA;
        g_video.bgcnt[1] = LAVOS_ERA_CNT;
        g_video.scroll[1][0] = (uint16_t)lines[0];
        g_video.scroll[1][1] = (uint16_t)(lines[0] >> 16);
        g_video.bldcnt = ADD_ERA;
        g_video.bldalpha = FULL;
        g_video.raster_lines = lines + 1;
        g_video.raster_first = SCROLL_WORD;
        g_video.raster_width = 1;
    }
    uint32_t *row = lavos_row0(fx);
    if (core->second_vortex) {
        lavos_second_vortex_registers(w, row);
    }
    g_video.raster = row;
}

/* The registers of a frame on one of these stages. `fx` is an effect's row 0, or null. */
static __attribute__((noinline)) void lavos_registers(const WorldState *w, const uint32_t *fx)
{
    enum { LAYER_BITS = 0x0F07, EFFECT_LAYER = 0x0100 };

    int effect_layer = fx_bg_host == 0 || (fx_tint_layer && fx_tint_index == 0);

    g_video.dispcnt =
        (uint16_t)((g_video.dispcnt & ~LAYER_BITS) | (effect_layer ? EFFECT_LAYER : 0));
    if (!effect_layer) {
        g_video.bgcnt[0] = 0;
        g_video.scroll[0][0] = g_video.scroll[0][1] = 0;
    }
    g_video.bgcnt[3] = 0;
    if (stage_camera.room == CT_STAGE_LAVOS_CORE) {
        lavos_core_registers(w, fx);
    } else {
        lavos_floor_registers(fx);
    }
    stage_matrices();
}
