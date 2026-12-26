/* Part of render.c (the overworld story scenes' lights and swaying layers):
   included there, never compiled alone. The SNES adds a fixed colour to the
   pixels inside a colour window. Here BG3, which these scenes leave off, is
   one solid tile of that colour, and WIN0/WIN1 show it, added to the picture,
   only inside the light. Two shapes on a line, joined or kept apart, always
   leave at most two spans, so the two windows hold every case. */
enum {
    LIGHT_PALETTE_ROW = 15, /* as the recording's clouds: a spare BG row */
    LIGHT_COLOUR = LIGHT_PALETTE_ROW * 16 + 1,
    LIGHT_BG = 3,
    LIGHT_BG_BIT = 1 << LIGHT_BG,
    WINDOW_BLEND = 0x20,
    WINDOW_OBJ = 0x10,
    WINDOW_ALL = 0x3F,
    LIGHT_ROWS_AT = FIELD_WAVE_AT + 2 * FIELD_WAVE_PAGE,
    RASTER_SCROLL_WORD = 4,
    RASTER_WINDOW_WORD = 16,
    RASTER_WINDOW_AREA_WORD = 17,
    RASTER_BLEND_WORD = 20,
    RASTER_BRIGHTNESS_WORD = 21
};

/* After the wave raster's two pages in menu_cache: both lights' edges and the
   circle a light is cut from, which two lights of one size share. `built` and
   `circled` tell what the rows were built for; they lie beside them, so
   whatever else uses the memory spoils both. */
typedef struct LightRows {
    uint16_t edges[WORLD_LIGHTS][FIELD_IRIS_LINES];
    WorldLight built[WORLD_LIGHTS];
    uint32_t circled;
    uint16_t circle[FIELD_IRIS_LINES];
} LightRows;

typedef char LightRowsFit[(LIGHT_ROWS_AT * 4 + sizeof(LightRows) <= sizeof(menu_cache)) ? 1 : -1];
static const uint32_t light_tile[8] = {0x11111111, 0x11111111, 0x11111111, 0x11111111,
                                       0x11111111, 0x11111111, 0x11111111, 0x11111111};

/* The light layer: every cell of BG3's map shows the solid tile. */
static void light_layer_load(void)
{
    enum { MAP_WORDS = 1024, SOLID_CELL = LIGHT_PALETTE_ROW << 12 };

    platform_fill32(SOLID_CELL * 0x10001u, menu_cache, MAP_WORDS);
    platform_queue_copy(light_tile, (volatile void *)CLOUD_CHARS, sizeof(light_tile) / 4);
    platform_queue_copy(menu_cache, (volatile void *)(0x06000000u + CLOUD_SCREEN * 0x800u),
                        MAP_WORDS);
}

/* Half-open screen span of one line's edges; first == end when empty. */
typedef struct LightSpan {
    int16_t first, end;
} LightSpan;

static inline __attribute__((always_inline)) LightSpan light_span(unsigned edges)
{
    int first = (int)(edges & 0xFF) - WORLD_AMBIENT_VIEW_X;
    int end = (int)(edges >> 8) + 1 - WORLD_AMBIENT_VIEW_X;
    LightSpan span = {0, 0};

    if ((edges & 0xFF) > edges >> 8 || end <= 0 || first >= 240) {
        return span;
    }
    span.first = (int16_t)(first < 0 ? 0 : first);
    span.end = (int16_t)(end > 240 ? 240 : end);
    return span;
}

static inline __attribute__((always_inline)) uint32_t light_window(int first, int end)
{
    return first < end ? (uint32_t)(first << 8 | end) : 0;
}

/* WIN0H and WIN1H for one line of two shapes: the parts in either, or with
   `apart` (WOBJLOG's XOR) the parts in only one. */
static inline __attribute__((always_inline)) uint32_t light_windows(LightSpan a, LightSpan b,
                                                                    int apart)
{
    if (a.first >= a.end || b.first >= b.end) {
        return light_window(a.first, a.end) | light_window(b.first, b.end) << 16;
    }
    if (a.first > b.first) {
        LightSpan swap = a;
        a = b;
        b = swap;
    }
    if (b.first >= a.end) {
        return light_window(a.first, a.end) | light_window(b.first, b.end) << 16;
    }
    if (!apart) {
        return light_window(a.first, a.end > b.end ? a.end : b.end);
    }
    return light_window(a.first, b.first) |
           light_window(a.end < b.end ? a.end : b.end, a.end > b.end ? a.end : b.end) << 16;
}

/* Which GBA layers the scene's colour math reaches. */
static unsigned light_targets(unsigned math)
{
    unsigned lit = 0;
    unsigned i;

    for (i = 0; i < layer_count; i++) {
        unsigned other = video->bg[i].source[1];

        /* A layer that also holds a map the light misses counts as missed:
           Zeal's land shares its layer with the clouds' few front cells. */
        if ((math & (1u << (video->bg[i].source[0] >> 1))) &&
            (other == 0xFF || (math & (1u << (other >> 1))))) {
            lit |= 1u << i;
        }
    }
    return lit;
}

/* The light stands just in front of the layers it reaches. A layer it does
   not reach stays whole in front of it, as Zeal's land does while a beam
   crosses only the clouds behind: BG3 loses a tie to a lower layer number. */
static unsigned light_priority(unsigned lit)
{
    unsigned priority = 0;
    unsigned i;

    for (i = 0; i < layer_count; i++) {
        unsigned own = g_video.bgcnt[i] & 3u;
        if (!(lit & (1u << i)) && (g_video.dispcnt & (0x100u << i)) && own > priority) {
            priority = own;
        }
    }
    return lit ? priority : 0;
}

/* BLDALPHA of the light at a strength of 0-31. */
static unsigned light_alpha(unsigned level, int halved)
{
    enum { FULL = 16, HALF = 8, LEVELS = 31 };

    if (halved) {
        return level * HALF / LEVELS | HALF << 8;
    }
    return (level * FULL + LEVELS / 2) / LEVELS | FULL << 8;
}

/* Registers that hold for the whole frame. `mask` hides the map inside the
   shape (W12SEL) instead of lighting it. */
static void light_registers(const WorldState *w, int mask)
{
    unsigned math = world_ambient_color_math(&w->ambient);
    unsigned below = light_targets(math);
    uint16_t colour = w->ambient.effects.levels == WORLD_LEVELS_FOOT
                          ? 0x7FFF
                          : world_ambient_fixed_color(&w->ambient);

    g_video.dispcnt |= 0x6000;
    g_video.win0v = 160;
    if (mask) {
        g_video.winin = WINDOW_OBJ * 0x101;
        g_video.winout = WINDOW_ALL & ~LIGHT_BG_BIT;
        return;
    }
    if (palette[LIGHT_COLOUR] != colour) {
        palette[LIGHT_COLOUR] = colour;
        palette_dirty = 1;
    }
    g_video.dispcnt |= 0x100 << LIGHT_BG;
    g_video.bgcnt[LIGHT_BG] =
        (uint16_t)(2u << 2 | CLOUD_SCREEN << 8 | 1u << 14 | light_priority(below));
    g_video.winin = WINDOW_ALL * 0x101;
    g_video.winout = WINDOW_ALL & ~(LIGHT_BG_BIT | WINDOW_BLEND);
    g_video.bldcnt = (uint16_t)(LIGHT_BG_BIT | 0x40 | (0x07 | 0x10 | 0x20) << 8);
    g_video.bldalpha = (uint16_t)light_alpha(31, (math & 0x40) != 0);
}

/* One raster page from the frame's registers; `lines` holds rows 1-160. */
static void effect_raster_begin(uint32_t **row, uint32_t **lines, unsigned first, unsigned width)
{
    wave_page ^= 1;
    *row = wave_rows[wave_page];
    *lines = width == 1 ? wave_lines[wave_page]
                        : menu_cache + FIELD_WAVE_AT + wave_page * FIELD_WAVE_PAGE;
    text_raster_row(*row);
    (*row)[RASTER_WINDOW_AREA_WORD] = 160u * 0x10001u;
    g_video.raster = *row;
    g_video.raster_lines = *lines;
    g_video.raster_first = (uint8_t)first;
    g_video.raster_width = (uint8_t)width;
}

/* The GBA layer that shows an SNES background's cells of low priority, which
   hold the skies and seas these scenes move, or -1. */
static int effect_layer(unsigned bg)
{
    unsigned i;

    for (i = 0; i < layer_count; i++) {
        if (video->bg[i].source[0] == bg * 2) {
            return (int)i;
        }
    }
    return -1;
}

static int light_same(const WorldLight *a, const WorldLight *b)
{
    return a->shape == b->shape && a->radius == b->radius && a->x == b->x && a->y == b->y &&
           a->length == b->length;
}

/* The light's edges, built again only when it moves or grows. */
static const uint16_t *light_edges(const WorldLight *light, unsigned index)
{
    enum { CIRCLE_BUILT = 0x4C490000 };

    LightRows *rows = (LightRows *)(void *)(menu_cache + LIGHT_ROWS_AT);

    if (!light_same(&rows->built[index], light)) {
        uint32_t circle = CIRCLE_BUILT | (uint32_t)(light->x & 0xFF) << 8 | light->radius;

        if (light->radius && rows->circled != circle) {
            world_light_circle((uint8_t)light->x, light->radius, rows->circle);
            rows->circled = circle;
        }
        world_light_rows(light, rows->edges[index], rows->circle);
        rows->built[index] = *light;
    }
    return rows->edges[index];
}

/* What each window-only raster page was built for. The dissolve's lights switch
   between two pictures every frame, one a page, and rarely change. */
typedef struct LightPage {
    WorldLight light[WORLD_LIGHTS];
    uint8_t apart, built;
} LightPage;

static LightPage light_pages[2];

/* The pages' memory also carries the mist and shake rasters of other worlds. */
static void light_pages_forget(void)
{
    light_pages[0].built = light_pages[1].built = 0;
}

/* Whether page `index` already holds these windows; if not, it is to be filled. */
static int light_page_ready(unsigned index, const WorldLight *first, const WorldLight *second,
                            int apart)
{
    static const WorldLight none;
    LightPage *page = &light_pages[index];

    first = first ? first : &none;
    second = second ? second : &none;
    if (page->built && page->apart == (apart != 0) && light_same(&page->light[0], first) &&
        light_same(&page->light[1], second)) {
        return 1;
    }
    page->light[0] = *first;
    page->light[1] = *second;
    page->apart = apart != 0;
    page->built = 1;
    return 0;
}

/* A scene with a shaped light: its windows, and with them its swaying BG1 or
   the light's own falling strength. */
static __attribute__((noinline, optimize("O2"))) void
light_raster(const WorldState *w, const WorldLight *first, const WorldLight *second)
{
    enum { XOR = 0x08 };

    const WorldAmbient *a = &w->ambient;
    const uint16_t *first_edges, *second_edges;
    int apart = a->direct_page[OW_COLOR_WINDOW_LOGIC] & XOR;
    int fading = a->effects.levels == WORLD_LEVELS_FOOT && (a->direct_page[OW_HDMA_ENABLE] & 0x04);
    int sway = a->effects.sway ? effect_layer(0) : -1;
    unsigned from = sway >= 0 ? RASTER_SCROLL_WORD + (unsigned)sway : RASTER_WINDOW_WORD;
    unsigned to = fading ? RASTER_BLEND_WORD : RASTER_WINDOW_WORD;
    unsigned width = to - from + 1;
    uint32_t *row, *lines;
    unsigned rows = 160;
    unsigned y, i;

    light_registers(w, world_ambient_map_masked(a));
    effect_raster_begin(&row, &lines, from, width);
    if (width == 1 && light_page_ready(wave_page, first, second, apart)) {
        /* Only row 0 lies outside the page. */
        rows = 0;
    }
    first_edges = first ? light_edges(first, 0) : 0;
    second_edges = second ? light_edges(second, 1) : 0;
    for (y = 0; y <= rows; y++) {
        unsigned line = y + WORLD_AMBIENT_VIEW_Y;
        uint32_t *out = y ? lines + (y - 1) * width : row + from;
        unsigned first_line, second_line;

        if (y && width > 1) {
            for (i = 0; i < width; i++) {
                out[i] = row[from + i];
            }
        }
        first_line = first ? first_edges[line] : WORLD_LIGHT_EMPTY;
        second_line = second ? second_edges[line] : WORLD_LIGHT_EMPTY;
        out[RASTER_WINDOW_WORD - from] =
            first_line == second_line && (apart || first_line == WORLD_LIGHT_EMPTY)
                ? 0
                : light_windows(light_span(first_line), light_span(second_line), apart);
        if (fading) {
            out[RASTER_BLEND_WORD - from] =
                g_video.bldcnt |
                light_alpha(world_light_level(WORLD_LEVELS_FOOT, a->effects.level_line, line), 0)
                    << 16;
        }
        if (sway >= 0) {
            int rise = world_ambient_sway(a, line);
            out[0] = g_video.scroll[sway][0] | (uint32_t)((g_video.scroll[sway][1] + rise) & 255)
                                                   << 16;
        }
    }
}

/* C6:E072's ramp: a level subtracted from every colour, darkest at the top.
   The GBA can only scale colours down. The map's middle tones, around 16 of
   31, are scaled as the subtraction leaves them. */
static void shade_raster(const WorldState *w)
{
    enum { DARKEN = 0xC0 };

    const WorldAmbient *a = &w->ambient;
    uint32_t *row, *lines;
    unsigned y;

    g_video.bldcnt = (uint16_t)(DARKEN | ((1u << layer_count) - 1) | WINDOW_BLEND);
    effect_raster_begin(&row, &lines, RASTER_BRIGHTNESS_WORD, 1);
    for (y = 0; y <= 160; y++) {
        unsigned level =
            world_light_level(WORLD_LEVELS_SHADE, a->effects.level_line, y + WORLD_AMBIENT_VIEW_Y);
        uint32_t *out = y ? lines + y - 1 : row + RASTER_BRIGHTNESS_WORD;
        *out = level < 16 ? level : 16;
    }
}

/* BG1's sway in a scene without a light. */
static void sway_raster(const WorldState *w, unsigned layer)
{
    const WorldAmbient *a = &w->ambient;
    uint32_t *row, *lines;
    unsigned y;

    effect_raster_begin(&row, &lines, RASTER_SCROLL_WORD + layer, 1);
    for (y = 0; y <= 160; y++) {
        unsigned line = y + WORLD_AMBIENT_VIEW_Y;
        unsigned down = (unsigned)(g_video.scroll[layer][1] + world_ambient_sway(a, line)) & 255;
        uint32_t *out = y ? lines + y - 1 : row + RASTER_SCROLL_WORD + layer;
        *out = g_video.scroll[layer][0] | down << 16;
    }
}

/* A map only on the sub screen is added to what the main screen shows, as the
   Ocean Palace's shape is added to the dark sea it rises from. */
static __attribute__((noinline)) void add_sub_screen(const WorldState *w, unsigned math)
{
    enum { ADD_SUB_SCREEN = 0x02, MAPS = 0x03 };

    const WorldAmbient *a = &w->ambient;
    unsigned added = world_ambient_sub_layers(a) & ~world_ambient_main_layers(a) & MAPS;
    unsigned first = 0;
    unsigned i;

    if (!(world_ambient_color_control(a) & ADD_SUB_SCREEN) || !added || !(math & MAPS) ||
        (math & 0x84)) {
        return;
    }
    for (i = 0; i < layer_count; i++) {
        if (added & (1u << (video->bg[i].source[0] >> 1))) {
            first |= 1u << i;
        }
    }
    g_video.bldcnt = (uint16_t)(first | 0x40 | ((0x07u | 0x10 | 0x20) & ~first) << 8);
    g_video.bldalpha = (math & 0x40) ? 0x0808 : 0x1010;
}

/* The storm over the Last Village's sea. On the SNES its BG3 covers BG1 and is
   added to BG2, which swells behind it and shows nowhere else: BG1 is hidden
   inside the storm's outline and BG2 outside it. */
static void storm_raster(const WorldState *w, unsigned swell)
{
    const WorldAmbient *a = &w->ambient;
    unsigned from = RASTER_SCROLL_WORD + swell;
    unsigned width = RASTER_WINDOW_WORD - from + 1;
    int across = g_video.scroll[LIGHT_BG][0] & 255;
    uint32_t *row, *lines;
    unsigned y, i;

    g_video.dispcnt |= 0x2000;
    g_video.win0v = 160;
    g_video.winin = (uint16_t)(1u << swell | LIGHT_BG_BIT | WINDOW_OBJ | WINDOW_BLEND);
    g_video.winout = (uint16_t)(WINDOW_ALL & ~(1u << swell | LIGHT_BG_BIT));
    g_video.bldcnt = (uint16_t)(LIGHT_BG_BIT | 0x40 | (1u << swell | WINDOW_OBJ) << 8);
    g_video.bldalpha = 0x1010;
    effect_raster_begin(&row, &lines, from, width);
    for (y = 0; y <= 160; y++) {
        int move = world_ambient_swell(a, y + WORLD_AMBIENT_VIEW_Y);
        unsigned outline = ct_world_storm_outline[(g_video.scroll[LIGHT_BG][1] + y) & 255];
        int first = (int)(outline >> 8) - across;
        int end = (int)(outline & 0xFF) - across;
        uint32_t *out = y ? lines + (y - 1) * width : row + from;

        if (y) {
            for (i = 0; i < width; i++) {
                out[i] = row[from + i];
            }
        }
        out[0] = ((unsigned)(g_video.scroll[swell][0] + move) & 255) |
                 (uint32_t)((unsigned)(g_video.scroll[swell][1] + move) & 255) << 16;
        out[RASTER_WINDOW_WORD - from] = light_window(first < 0 ? 0 : first, end > 240 ? 240 : end);
    }
}

/* The frame's story effect, if any. Returns 0 when it has none, or when
   something else (a curtain) already owns the windows. */
static __attribute__((noinline)) int story_effect_registers(const WorldState *w)
{
    enum { SUBTRACT_FROM_MAP = 0x80 };

    const WorldAmbient *a = &w->ambient;
    const WorldLight *first = world_ambient_light(a, 0);
    const WorldLight *second = world_ambient_light(a, 1);
    int sea;

    if (g_video.dispcnt & 0x6000) {
        return 0;
    }
    if (first || second) {
        light_raster(w, first, second);
        return 1;
    }
    if (a->effects.levels == WORLD_LEVELS_SHADE &&
        (world_ambient_color_math(a) & SUBTRACT_FROM_MAP) &&
        (a->direct_page[OW_HDMA_ENABLE] & 0x02)) {
        shade_raster(w);
        return 1;
    }
    sea = effect_layer(0);
    if (sea < 0) {
        return 0;
    }
    if (a->effects.swell && effect_layer(1) >= 0) {
        storm_raster(w, (unsigned)effect_layer(1));
        return 1;
    }
    if (a->effects.sway) {
        sway_raster(w, (unsigned)sea);
        return 1;
    }
    return 0;
}
