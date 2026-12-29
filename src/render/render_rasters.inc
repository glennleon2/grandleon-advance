/* Per-line registers: captions, mosaic, scrolls, the iris and wipes. Part of render.c. */

/* The caption is source BG3, so it takes the GBA layer that shows only the
   map's BG3, which it replaces. The map's other planes keep their layers:
   scene 87 holds BG2's low half on GBA BG3, which shows the room inside the
   closing FE window behind "THE END". Without such a layer the caption takes
   GBA BG3. */
static unsigned caption_host_layer(void)
{
    enum { CAPTION_FALLBACK_LAYER = 3, SOURCE_BG3 = 2 };

    for (unsigned i = 0; i < layer_count; i++) {
        unsigned last = layer_merged[i] ? 1u : 0u;
        if ((field_layers[i].source[0] >> 1) == SOURCE_BG3 &&
            (field_layers[i].source[last] >> 1) == SOURCE_BG3) {
            return i;
        }
    }
    return CAPTION_FALLBACK_LAYER;
}

/* Original caption BG3 replaces the map's third source plane. Native field
   tiles occupy at most32KiB, leaving characterblock3 and screen26/27 free.
   The existing menu scratch stages the map and the letters' tiles, 4 KiB each;
   no second plane is kept. Only the rows in view are set. */
enum { CAPTION_PAGES_STACKED = 2, CAPTION_SCREEN_LEFT = 8, CAPTION_SCREEN_TOP = 32 };

static uint16_t caption_view;

static void caption_compose_view(const WorldState *w, unsigned x, unsigned y)
{
    enum { PAGE_PIXELS = 256, PAGE_ROWS = 32, SCREEN_WIDTH = 240 };

    uint16_t *map = (uint16_t *)(void *)menu_cache;
    uint32_t *tiles = menu_cache + FIELD_CAPTION_TILES / 2;
    unsigned first = y / 8;
    unsigned row;
    FieldCaptionTiles set;
    memset(map, 0, FIELD_CAPTION_TILES * sizeof(*map));
    memset(tiles, 0, FIELD_CAPTION_TILE_WORDS * sizeof(*tiles));
    field_caption_tiles_begin(&set, tiles);
    if (w->events.system[0xbe9] == CAPTION_PAGES_STACKED) {
        for (row = 0; row < FIELD_CAPTION_VIEW_ROWS; row++) {
            field_caption_compose(&w->caption, (first + row) % FIELD_CAPTION_ROWS, map, &set);
        }
    } else {
        unsigned page;
        for (page = 0; page < 2; page++) {
            unsigned left = (page * PAGE_PIXELS - x) % (2 * PAGE_PIXELS);
            if (left >= SCREEN_WIDTH && left <= PAGE_PIXELS) {
                continue;
            }
            for (row = 0; row < FIELD_CAPTION_VIEW_ROWS; row++) {
                field_caption_compose(&w->caption, page * PAGE_ROWS + (first + row) % PAGE_ROWS,
                                      map, &set);
            }
        }
    }
    platform_queue_copy(tiles, (volatile void *)0x0600C000, set.count * FIELD_CAPTION_TILE_WORDS);
    platform_queue_copy(map, (volatile void *)0x0600D000, FIELD_CAPTION_TILES / 2);
}

static __attribute__((noinline)) void caption_registers(const WorldState *w)
{
    enum { GBA_SCREEN_512X256 = 1, GBA_SCREEN_256X512 = 2 };

    const uint8_t *system = w->events.system;
    unsigned i, host, size, x, y, view;
    if (!w->caption.enabled || w->battle.phase || w->scene->world_map) {
        return;
    }
    /* Screen-space256x224 captions use the same central crop as sequences. */
    x = (system[0x1d8f] | (unsigned)system[0x1d90] << 8) + CAPTION_SCREEN_LEFT;
    y = (system[0x1d91] | (unsigned)system[0x1d92] << 8) + CAPTION_SCREEN_TOP;
    view = (y / 8 % 64) | (x / 8 % 64) << 6 | (unsigned)system[0xbe9] << 12;
    if (!caption_loaded || caption_revision != w->caption.revision ||
        caption_view != (uint16_t)view) {
        caption_compose_view(w, x, y);
        caption_revision = w->caption.revision;
        caption_view = (uint16_t)view;
    }
    caption_loaded = 1;
    host = caption_host_layer();
    for (i = 0; i < layer_count; i++) {
        unsigned k;
        for (k = 0; k < 1u + layer_merged[i]; k++) {
            if ((field_layers[i].source[k] >> 1) == 2) {
                g_video.dispcnt &= (uint16_t)~(0x100u << i);
            }
        }
    }
    g_video.dispcnt |= (uint16_t)(0x100u << host);
    /* C0:0670 ORs $1D86 into BG3SC: 1 (64x32, the second page to the right) unless
       29's high bit stored 2 in $0BE9 (32x64, the second page below; C0:3EA6,
       C0:0AF6). The plane keeps the source VRAM word order, which the GBA's
       512x256 and 256x512 screens share. */
    size =
        w->events.system[0xbe9] == CAPTION_PAGES_STACKED ? GBA_SCREEN_256X512 : GBA_SCREEN_512X256;
    g_video.bgcnt[host] = (uint16_t)((3u << 2) | (26u << 8) | (size << 14));
    g_video.scroll[host][0] = (uint16_t)x;
    g_video.scroll[host][1] = (uint16_t)y;
}

static __attribute__((noinline)) void world_mosaic_registers(const WorldState *w)
{
    unsigned i, k, mosaic;
    if (!w->scene->world_map || !w->ambient.active) {
        return;
    }
    mosaic = w->ambient.direct_page[OW_MOSAIC];
    g_video.mosaic = (uint16_t)((mosaic >> 4) | ((mosaic >> 4) << 4));
    for (i = 0; i < layer_count; i++) {
        for (k = 0; k < 1u + layer_merged[i]; k++) {
            if (mosaic & (1u << (video->bg[i].source[k] >> 1))) {
                g_video.bgcnt[i] |= 0x40;
            }
        }
    }
    if (layer_count < 4 && (mosaic & 4)) {
        g_video.bgcnt[3] |= 0x40;
    }
    /* The world's wave/shake raster restates display registers at VBlank.
       Preserve the same mosaic in that row as in the ordinary shadow. */
    if (g_video.raster == wave_rows[0] || g_video.raster == wave_rows[1]) {
        uint32_t *row = wave_rows[wave_page];
        row[2] = g_video.bgcnt[0] | (uint32_t)g_video.bgcnt[1] << 16;
        row[3] = g_video.bgcnt[2] | (uint32_t)g_video.bgcnt[3] << 16;
        row[19] = g_video.mosaic;
    }
}

/* HDMA mode 0A: the program gives BG3 a scroll for every line (battle_layer_motion.c).
   DMA0 writes the host layer's two scroll registers, restarted from a row of the frame's
   registers as the windows are, which these programs do not open. */
static __attribute__((noinline)) void fx_bg_line_scroll(const WorldState *w)
{
    enum { FIRST_SCROLL_WORD = 4 };

    const CtBattleProgram *program = &w->battle.script.program;
    if (fx_bg_host == 0xff || stage_on || program->raster_mode != CT_PROGRAM_LINE_SCROLL ||
        g_video.raster) {
        return;
    }
    const int16_t (*table)[2] = battle_layer_lines(program);
    int left = w->camera_x - w->battle.arena_x;
    int top = w->camera_y - w->battle.arena_y;
    fx_win_page ^= 1;
    uint32_t *row = fx_win_rows[fx_win_page];
    uint32_t *lines = fx_win_lines[fx_win_page];
    text_raster_row(row);
    for (int line = 0; line < VIDEO_RASTER_LINES; ++line) {
        int source = line + top;
        source = source < 0                          ? 0
                 : source >= CT_PROGRAM_SCROLL_LINES ? CT_PROGRAM_SCROLL_LINES - 1
                                                     : source;
        lines[line] = (uint32_t)((table[source][0] + left) & 511) |
                      (uint32_t)((table[source][1] + top) & 511) << 16;
    }
    row[FIRST_SCROLL_WORD + fx_bg_host] = lines[0];
    g_video.raster = row;
    g_video.raster_lines = lines + 1;
    g_video.raster_first = (uint8_t)(FIRST_SCROLL_WORD + fx_bg_host);
    g_video.raster_width = 1;
}

static __attribute__((noinline)) void field_raster_registers(const WorldState *w)
{
    const uint8_t *s = w->events.system;
    const uint16_t *window = (g_video.dispcnt & 0x2000) ? g_video.win0h : 0;
    uint32_t *row, *lines;
    unsigned i, j, mask = 0, first = 8, last = 0, width;
    int top;
    int8_t offsets[16];
    if (w->scene->world_map) {
        world_mosaic_registers(w);
        return;
    }
    if (!video || (!s[0x1df9] && !w->sequence.stage) || g_video.raster || g_video.affine_window) {
        return;
    }
    for (i = 0; i < layer_count; i++) {
        if (field_wave_layer(w, i) && (g_video.dispcnt & (0x100u << i))) {
            if (field_layers[i].pad == FIELD_SEQUENCE_BG1_COPY &&
                (!w->sequence.stage || (w->sequence.stage == 1 && w->sequence.remaining >= 31))) {
                continue;
            }
            mask |= 1u << (4 + i);
            if (first == 8) {
                first = 4 + i;
            }
            last = 4 + i;
        }
    }
    if (!mask) {
        return;
    }
    top = field_wave_offsets(w, first - 4, offsets);
    /* One waved layer whose lines all fall inside field_wave_line's clamp repeats
       the 16-line table down the whole view: the HBlank interrupt writes its
       scroll (as for an effect's BG3 wave), and DMA0 keeps only the window's
       lines, instead of a raster of up to 13 words a line rebuilt every frame.
       Battles never wave a field layer, so the effect's wave pages are free. */
    if (!(mask & (mask - 1)) && top >= 0 && top + 160 <= FIELD_WAVE_LAST_LINE) {
        static unsigned page;
        unsigned layer = first - 4;
        int8_t *wave = fx_wave_pages[page ^= 1];
        for (i = 0; i < FIELD_WAVE_PERIOD; i++) {
            wave[i] = offsets[i];
        }
        platform_scroll_wave_publish(layer, g_video.scroll[layer][0], wave, FIELD_WAVE_PERIOD - 1u,
                                     (unsigned)top);
        return;
    }
    wave_page ^= 1;
    row = wave_rows[wave_page];
    lines = window ? menu_cache + FIELD_WAVE_AT + wave_page * FIELD_WAVE_PAGE
                   : &gate_lines[wave_page][0][0];
    if (window) {
        last = 16;
    }
    width = last - first + 1;
    text_raster_row(row);
    for (i = 0; i <= 160; i++) {
        unsigned line = field_wave_line(top + (int)i);
        for (j = first; j <= last; j++) {
            uint32_t value = row[j];
            if (mask & (1u << j)) {
                value = (value & 0xffff0000u) | ((g_video.scroll[j - 4][0] + offsets[line]) & 255);
            } else if (j == 16) {
                value = window[i];
            }
            if (i) {
                lines[(i - 1) * width + j - first] = value;
            } else {
                row[j] = value;
            }
        }
    }
    g_video.raster = row;
    g_video.raster_lines = lines;
    g_video.raster_first = (uint8_t)first;
    g_video.raster_width = (uint8_t)width;
}

/* Out of IWRAM: this runs its body only when the area changes. */
static __attribute__((noinline)) void obj_area_update(const WorldState *w)
{
    battle_actor_style_update(w);
    /* The party's OBJ colours 13-15 are the equipped weapon's in the field too, so
       a scene that draws a sword outside a fight shows it. */
    if (!w->battle.phase && !w->scene->world_map) {
        battle_field_weapons((EventVm *)&w->events);
    }
    unsigned end = w->battle.phase ? OBJ_TILE_END : ambient_tile_end;
    if (obj_tile_end != end) {
        ++mask_ownership;
        obj_tile_end = end;
        obj_cache_count = 0;
        dissolve_vram_valid = 0;
        gato_song_loaded = 0;
        cyclone_loaded = 0;
        effect_palette = 255;
        crossbow_frame = 255;
        icon_slots_forget();
        actor_palettes = field_actor_palettes(w);
    }
    /* The OBJ area shrinks and grows with each effect; the HUD's art
       sits above it and stays valid, so load it once per battle, on the
       battle's first frame even when the area keeps its size. */
    if (w->battle.phase && !hud_loaded) {
        battle_hud_load(w);
    }
    hud_loaded = w->battle.phase != 0;
    actor_palettes = field_actor_palettes(w);
}

/* Out of IWRAM: the portal iris is rare, and render_frame has no room to spare. */
/* The view that puts the Gate's round opening where the stage shows its swirl, whose
   sprites stand on one row under the opening's centre. */
static __attribute__((noinline)) void stage_iris_view(const WorldState *w, int *camera_x,
                                                      int *camera_y)
{
    enum { CENTRE_X = 0x13a, GATE_FOOT = 192 };

    int foot_x = w->events.system[CENTRE_X];
    int x = foot_x;
    int y = GATE_FOOT;

    field_to_screen(w, &x, &y);
    *camera_x = foot_x - x;
    *camera_y = GATE_FOOT - y;
}

static __attribute__((noinline)) void iris_registers(const WorldState *w)
{
    unsigned i;
    uint16_t *lines;
    unsigned inside = 0x30;
    int y;
    iris_page ^= 1;
    lines = iris_lines[iris_page];
    quad_lines_kept = 0;
    /* Preserve the original224-line carry/clipping rules before cropping
       the source window to the GBA camera. Sourceedges are inclusive;
       GBA WIN0H stores leftinclusive/rightexclusive. */
    field_iris_build(iris_source, w->events.system[0x13a], w->events.system[0x13b], w->iris_radius);
    /* The circle is placed on the original's screen, which can start anywhere in the room. */
    int camera_x = w->camera_x - event_source_camera(&w->events, 0);
    int camera_y = w->camera_y - event_source_camera(&w->events, 1);
    if (stage_on) {
        stage_iris_view(w, &camera_x, &camera_y);
    }
    for (y = 0; y < 160; y++) {
        int sy = y + camera_y, left, right;
        lines[y] = 0;
        if (sy < 0 || sy >= 224) {
            continue;
        }
        left = (iris_source[sy] & 255) - camera_x;
        right = (iris_source[sy] >> 8) - camera_x;
        if (left > right || right < 0 || left >= 240) {
            continue;
        }
        if (left < 0) {
            left = 0;
        }
        if (right >= 240) {
            right = 239;
        }
        lines[y] = (uint16_t)((left << 8) | (right + 1));
    }
    lines[160] = 0;
    /* OriginalW12SEL masksBG1/BG2 inside the gate. BG3, OBJs and
       color math remain visible, including the scrolling portal layer. */
    for (i = 0; i < layer_count; i++) {
        if ((video->bg[i].source[0] >> 1) == 2) {
            inside |= 1u << i;
        }
    }
    g_video.dispcnt |= 0x2000;
    g_video.winin = (uint16_t)inside;
    g_video.winout = 0x3f;
    g_video.win0v = 160;
    g_video.win0h = lines;
}

/* Out of IWRAM, like the iris: a rare transition. */
static __attribute__((noinline)) void wipe_registers(const WorldState *w)
{
    uint16_t *lines;
    iris_page ^= 1;
    lines = iris_lines[iris_page];
    quad_lines_kept = 0;
    field_wipe_build(lines, w->wipe_edges, w->events.system[0x13c]);
    g_video.dispcnt |= 0x2000;
    g_video.win0v = 160;
    g_video.win0h = lines;
    /* Source W2 hides the room and sprites, leaving the room's backdrop. */
    g_video.winin = 0x3f;
    g_video.winout = 0x20;
}
