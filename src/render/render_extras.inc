/* Part of render.c: the Extras pages. Lists carry their title and position in
   the header, a scroll bar at their right, and turn a page with L and R. A
   detail page, and the Dojo's list of techs, puts its tabs in the header between L and R, as the DS
   menus do, then the entry's name, and a picture beside its column where there is one. */
#include "arena.h"
#include "battle_anim.h"

enum {
    EXTRAS_LEFT = 16,
    EXTRAS_RIGHT = 224,
    EXTRAS_CENTRE = 120,
    EXTRAS_HEADER_Y = 8,
    EXTRAS_HEADER_BUTTON_Y = FIELD_TITLE_BUTTON_Y,
    EXTRAS_HEADER_HEIGHT = 24,
    EXTRAS_ROW_X = 23,
    EXTRAS_ROW_Y = 34,
    EXTRAS_ROW_PITCH = 12,
    /* The home page's seven rows, centred in the same window. */
    EXTRAS_HOME_Y = 40,
    EXTRAS_ROW_LETTERS = 31,
    EXTRAS_NAME_Y = 29,
    EXTRAS_RULE_Y = 39,
    EXTRAS_BODY_Y = 42,
    EXTRAS_COLUMN_X = 126,
    EXTRAS_COLUMN_RIGHT = 224,
    EXTRAS_COLUMN_PITCH = 9,
    EXTRAS_PAGE_PITCH = 11,
    EXTRAS_PAGE_Y = 45,
    /* Rows below a heading line. */
    EXTRAS_HEADED_ROW_Y = 44,
    EXTRAS_HEADED_ROW_PITCH = 11,
    /* A symbol after a space stands midway in the room of its two letters. */
    EXTRAS_SYMBOL_SHIFT = 1
};

/* The picture beside a column. */
enum { PICTURE_X = 16, PICTURE_Y = 43, PICTURE_WIDTH = 104, PICTURE_HEIGHT = 88 };

/* Palette entries that a detail page leaves free: a dimmed tab's window, a
   tech's picture above the hand's colours, and an enemy's sixteen colours
   below those that ct_arena_bridge's pixels name. */
enum {
    EXTRAS_DIM_PALETTE = 129,
    EXTRAS_SKILL_PALETTE = 160,
    EXTRAS_BITMAP_PALETTE = 161,
    EXTRAS_BITMAP_COLOURS = 16,
    EXTRAS_FLOOR_PALETTE = EXTRAS_BITMAP_PALETTE + EXTRAS_BITMAP_COLOURS
};

/* Text colours beside the menu's white, gold and grey. Lavender heads a group
   and names the users of a tech, mint marks what the player gains and heads a
   tech's page, rose what an enemy does or gives up, and light blue the MP a
   tech costs. */
enum { EXTRAS_ROSE = 246, EXTRAS_MINT, EXTRAS_LAVENDER, EXTRAS_COST, EXTRAS_FIRE, EXTRAS_WATER };

enum {
    LAVENDER_COLOUR = 0x7EB8,
    COST_BLUE_COLOUR = 0x7F31,
    FIRE_COLOUR = 0x197F,
    WATER_COLOUR = 0x7E8A
};

/* The Atlas map, its markers and the treasure's name below it. */
enum { ATLAS_CENTRE_Y = 72, ATLAS_POINT_INSET = 4, ATLAS_LABEL_Y = 121 };

/* One picture letter with its drop shadow, on the rows of the capitals. */
static void extras_symbol(int x, int y, unsigned symbol, uint8_t ink)
{
    const uint8_t inks[4] = {0, ink, SHADOW, 0};
    const uint32_t *rows = ct_extras_symbols[symbol - CT_EXTRAS_SYMBOL_FIRST];
    for (int row = 0; row < CT_EXTRAS_SYMBOL_ROWS; ++row) {
        uint32_t bits = rows[row];
        for (int column = x; bits; ++column, bits >>= 2) {
            if (bits & 3) {
                pixel(column, y + row, inks[bits & 3]);
            }
        }
    }
}

static void extras_colours(void)
{
    palette[EXTRAS_ROSE] = SHOP_DOWN_COLOUR;
    palette[EXTRAS_MINT] = SHOP_UP_COLOUR;
    palette[EXTRAS_LAVENDER] = LAVENDER_COLOUR;
    palette[EXTRAS_COST] = COST_BLUE_COLOUR;
    palette[EXTRAS_FIRE] = FIRE_COLOUR;
    palette[EXTRAS_WATER] = WATER_COLOUR;
    palette_dirty = 1;
}

/* Expanded text with its picture letters. */
static void extras_text(int x, int y, const char *text, uint8_t ink)
{
    /* Magic, fire, light, water, shadow, heart, note. */
    static const uint8_t symbol_inks[CT_EXTRAS_SYMBOL_COUNT] = {
        GOLD, EXTRAS_FIRE, GOLD, EXTRAS_WATER, EXTRAS_LAVENDER, EXTRAS_ROSE, EXTRAS_MINT,
    };
    char letters[CT_EXTRAS_LINE_BYTES];
    unsigned n = 0;
    while (text[n] && n < sizeof letters - 1) {
        letters[n] = (unsigned char)text[n] < ' ' ? ' ' : text[n];
        ++n;
    }
    letters[n] = 0;
    art_text_colours(x, y, letters, ink, SHADOW);
    for (unsigned i = 0; i < n; ++i) {
        unsigned symbol = (unsigned char)text[i];
        if (symbol && symbol < CT_EXTRAS_SYMBOL_FIRST + CT_EXTRAS_SYMBOL_COUNT) {
            extras_symbol(x + (int)i * CT_UI_FONT_ADVANCE - (i ? EXTRAS_SYMBOL_SHIFT : 0), y,
                          symbol, symbol_inks[symbol - CT_EXTRAS_SYMBOL_FIRST]);
        }
    }
}

/* How many columns each gap between a name's words gives up to make room for `extra`
   letters; 0 when that is not enough. */
static unsigned extras_label_closes(const char *row, unsigned extra)
{
    enum { MOST = 4 }; /* Two of a space's six columns are left. */

    unsigned gaps = 0, wanted = extra * CT_UI_FONT_ADVANCE;

    for (; *row; ++row) {
        if ((unsigned char)*row < ' ') {
            return 0; /* A picture letter keeps to the columns. */
        }
        gaps += *row == ' ';
    }
    return wanted <= gaps * MOST ? (wanted + gaps - 1) / gaps : 0;
}

/* A name in the room of `limit` letters, so no row draws through a border. One a little longer
   closes the gaps between its words; past that it is cut. */
static void extras_label(int x, int y, const CtExtrasState *m, const char *label, unsigned limit,
                         uint8_t ink)
{
    char row[CT_EXTRAS_LINE_BYTES];
    unsigned n = extras_expand(m, label, row);
    if (n > limit) {
        unsigned most = extras_label_closes(row, n - limit);

        if (most) {
            art_text_close(x, y, row, x + (int)limit * CT_UI_FONT_ADVANCE - 1, (int)most, ink);
            return;
        }
        row[limit] = 0;
        row[limit - 1] = row[limit - 2] = row[limit - 3] = '.';
    }
    extras_text(x, y, row, ink);
}

/* "cursor/count" at the header's right edge. */
static void extras_counter(unsigned cursor, unsigned count)
{
    int slash = EXTRAS_RIGHT - (int)(decimal_digits(count) + 1) * CT_UI_FONT_ADVANCE;
    number_right(EXTRAS_RIGHT, EXTRAS_HEADER_Y, count, INK);
    art_text_colours(slash, EXTRAS_HEADER_Y, "/", MUTED, SHADOW);
    number_right(slash, EXTRAS_HEADER_Y, cursor, INK);
}

static void extras_footer(const ButtonLabel *items, unsigned count)
{
    buttons_centred(FIELD_FOOTER_BUTTON_Y, items, count);
}

/* L and R for a list of more than one page, then A where it does something.
   A list with tabs has L and R beside them instead. */
static void extras_list_footer(const char *action, unsigned count, unsigned tabs)
{
    ButtonLabel items[4];
    unsigned n = 0;
    if (tabs < 2 && count > CT_EXTRAS_VISIBLE_ROWS) {
        items[n++] = (ButtonLabel){CT_BUTTON_L, 0};
        items[n++] = (ButtonLabel){CT_BUTTON_R, "Page"};
    }
    if (action) {
        items[n++] = (ButtonLabel){CT_BUTTON_A, action};
    }
    items[n++] = (ButtonLabel){CT_BUTTON_B, "Back"};
    extras_footer(items, n);
}

static void extras_home(const CtExtrasState *m)
{
    static const ButtonLabel footer[] = {{CT_BUTTON_A, "Open"}, {CT_BUTTON_B, "Back"}};
    art_text(EXTRAS_LEFT, EXTRAS_HEADER_Y, "Extras");
    number_right(EXTRAS_RIGHT, EXTRAS_HEADER_Y, m->selected_slot + 1u, INK);
    art_text_right(EXTRAS_RIGHT - 2 * CT_UI_FONT_ADVANCE, EXTRAS_HEADER_Y, "File");
    for (unsigned i = 0; i < CT_EXTRAS_HOME_COUNT; ++i) {
        unsigned section = extras_home_section(i);
        int open = extras_section_unlocked(m, section);
        extras_label(EXTRAS_ROW_X, EXTRAS_HOME_Y + (int)i * EXTRAS_ROW_PITCH, m,
                     open ? ct_extra_labels[section] : "???", EXTRAS_ROW_LETTERS,
                     open ? INK : MUTED);
    }
    art_marker(EXTRAS_ROW_X, EXTRAS_HOME_Y + (int)m->cursor * EXTRAS_ROW_PITCH);
    extras_footer(footer, BUTTON_COUNT_OF(footer));
}

/* The name of a row, or null for one not discovered yet. */
static const char *extras_row_name(const CtExtrasState *m, unsigned slot)
{
    if (m->page == CT_EXTRAS_PAGE_MUSIC) {
        return extras_music_discovered(m, slot) ? ct_music_box_tracks[slot].name : 0;
    }
    return extras_entry_discovered(m, slot) ? extras_entry(m, slot)->name : 0;
}

/* One row of a list, with the marker, and the note of the track that plays. */
static void extras_list_row(const CtExtrasState *m, unsigned row, int y)
{
    enum { NOTE_X = 211 };

    unsigned slot = m->scroll + row, first, end;

    extras_list_range(m, &first, &end);
    if (slot < end) {
        const char *label = extras_row_name(m, slot);
        int plays = m->page == CT_EXTRAS_PAGE_MUSIC && m->playing_slot == slot;
        extras_label(EXTRAS_ROW_X, y, m,
                     plays   ? ct_music_box_tracks[slot].name
                     : label ? label
                             : "???",
                     EXTRAS_ROW_LETTERS,
                     plays   ? EXTRAS_MINT
                     : label ? INK
                             : MUTED);
        if (plays) {
            extras_symbol(NOTE_X, y, CT_EXTRAS_SYMBOL_MUSIC, EXTRAS_MINT);
        }
    }
    if (slot == m->cursor) {
        art_marker(EXTRAS_ROW_X, y);
    }
}

static void extras_list_bar(const CtExtrasState *m, int y, int pitch)
{
    unsigned first, end;

    extras_list_range(m, &first, &end);
    list_scroll_bar(y - 1, CT_EXTRAS_VISIBLE_ROWS * pitch - 2, m->scroll - first,
                    CT_EXTRAS_VISIBLE_ROWS, end - first);
}

static void extras_rows(const CtExtrasState *m, int y, int pitch)
{
    for (unsigned row = 0; row < CT_EXTRAS_VISIBLE_ROWS; ++row) {
        extras_list_row(m, row, y + (int)row * pitch);
    }
    extras_list_bar(m, y, pitch);
}

/* What A does to the marked row, or null. */
static const char *extras_list_action(const CtExtrasState *m)
{
    if (!extras_row_name(m, m->cursor)) {
        return 0;
    }
    if (m->page == CT_EXTRAS_PAGE_MUSIC) {
        return m->cursor == m->playing_slot ? "Stop" : "Play";
    }
    return m->root == CT_EXTRA_THEATER ? "Play" : m->root == CT_EXTRA_TREASURE ? "Open" : "Details";
}

static void extras_music(const CtExtrasState *m)
{
    art_text(EXTRAS_LEFT, EXTRAS_HEADER_Y, ct_extra_labels[CT_EXTRA_MUSIC]);
    extras_rows(m, EXTRAS_ROW_Y, EXTRAS_ROW_PITCH);
    extras_counter(m->cursor + 1u, ct_music_box_track_count);
    extras_list_footer(extras_list_action(m), ct_music_box_track_count, 0);
}

/* A header-high window. Every width of one height shares its rows. */
static CtPortWindow extras_header_window(unsigned x, unsigned width)
{
    return (CtPortWindow){ct_page_windows[0].rows, (uint8_t)x, 0, (uint8_t)width,
                          EXTRAS_HEADER_HEIGHT};
}

/* The page's tabs across the header: the open one lit, the others dimmed,
   with L and R at the ends. */
static void extras_tab_header(const CtExtrasState *m, unsigned count)
{
    enum { TILE = 8, TILES = 28, BUTTON_ROOM = 12, L_X = 12, R_X = 212 };

    const CtFileWindowTheme *dim = &ct_file_window_themes[window_colour | FILE_WINDOW_DIM];
    uint8_t inks[ART_RAMP + CT_PORT_WINDOW_INKS] = {0};
    static const ButtonLabel left = {CT_BUTTON_L, 0}, right = {CT_BUTTON_R, 0};

    platform_copy16(dim->colours, palette + EXTRAS_DIM_PALETTE, CT_FILE_WINDOW_COLOURS);
    for (unsigned i = 0; i < CT_PORT_WINDOW_INKS; ++i) {
        inks[ART_RAMP + i] = (uint8_t)(EXTRAS_DIM_PALETTE + dim->inks[i]);
    }
    for (unsigned tab = 0; tab < count; ++tab) {
        /* Rounded to the nearest tile, so the outer tabs are equal. */
        unsigned first = (TILES * tab + count / 2) / count;
        unsigned next = (TILES * (tab + 1) + count / 2) / count;
        CtPortWindow window = extras_header_window((1 + first) * TILE, (next - first) * TILE);
        int centre = window.x + window.width / 2;
        if (tab == extras_open_tab(m)) {
            port_window(&window, 0);
        } else {
            port_window_remap(&window, window.x, 0, window_colour, inks);
        }
        centre += tab == 0 ? BUTTON_ROOM / 2 : tab + 1 == count ? -BUTTON_ROOM / 2 : 0;
        art_text_colours(art_center(extras_tab_label(m, tab), centre), EXTRAS_HEADER_Y,
                         extras_tab_label(m, tab), tab == extras_open_tab(m) ? INK : MUTED, SHADOW);
    }
    button_place(L_X, EXTRAS_HEADER_BUTTON_Y, &left, INK);
    button_place(R_X, EXTRAS_HEADER_BUTTON_Y, &right, INK);
}

/* Who uses the marked tech, on a line of its own above the rows: three
   names of any length fit there. */
static void extras_tech_heading(const CtExtrasState *m)
{
    enum { USERS = 3, GAP = 2 };

    const CtExtrasEntry *tech = extras_entry(m, m->cursor);
    uint8_t users[USERS];
    unsigned count =
        extras_entry_discovered(m, m->cursor) ? extras_tech_users(tech, users, USERS) : 0;
    unsigned letters = count ? (count - 1) * (GAP + 1) : 0;

    for (unsigned user = 0; user < count; ++user) {
        letters += strlen(m->names[users[user]]);
    }
    int x = EXTRAS_CENTRE - (int)letters * CT_UI_FONT_ADVANCE / 2;
    for (unsigned user = 0; user < count; ++user) {
        if (user) {
            extras_text(x + CT_UI_FONT_ADVANCE, EXTRAS_NAME_Y, "+", MUTED);
            x += (GAP + 1) * CT_UI_FONT_ADVANCE;
        }
        extras_text(x, EXTRAS_NAME_Y, m->names[users[user]], GOLD);
        x += (int)strlen(m->names[users[user]]) * CT_UI_FONT_ADVANCE;
    }
    if (!count) {
        extras_text(art_center("???", EXTRAS_CENTRE), EXTRAS_NAME_Y, "???", MUTED);
    }
    rect(EXTRAS_LEFT, EXTRAS_RULE_Y, EXTRAS_RIGHT - EXTRAS_LEFT, 1, SHADOW);
}

/* The Dojo: its techs by how many members they take. */
static void extras_tech_list(const CtExtrasState *m, unsigned tabs)
{
    extras_tab_header(m, tabs);
    extras_tech_heading(m);
    extras_rows(m, EXTRAS_HEADED_ROW_Y, EXTRAS_HEADED_ROW_PITCH);
    extras_list_footer(extras_list_action(m), extras_entry_count(m), tabs);
}

static void extras_list(const CtExtrasState *m)
{
    unsigned count = extras_entry_count(m);
    unsigned tabs = extras_tab_count(m);
    if (tabs > 1) {
        extras_tech_list(m, tabs);
        return;
    }
    art_text(EXTRAS_LEFT, EXTRAS_HEADER_Y, extras_list_title(m));
    extras_rows(m, EXTRAS_ROW_Y, EXTRAS_ROW_PITCH);
    extras_counter(m->cursor + 1u, count);
    extras_list_footer(extras_list_action(m), count, tabs);
}

/* One laid-out line: its colour letter, then the part a tab sends right.
   The name of such a value is white, or lavender for the user of a tech. */
static void extras_page_line_draw(int x, int right, int y, char *line)
{
    uint8_t ink = *line == CT_EXTRAS_HEADING  ? EXTRAS_LAVENDER
                  : *line == CT_EXTRAS_DANGER ? EXTRAS_ROSE
                  : *line == CT_EXTRAS_GAIN   ? EXTRAS_MINT
                  : *line == CT_EXTRAS_MUTED  ? MUTED
                  : *line == CT_EXTRAS_COST   ? EXTRAS_COST
                                              : INK;
    char *value = line;
    line += ink != INK;
    while (*value && *value != '\t') {
        ++value;
    }
    if (*value) {
        *value++ = 0;
        extras_text(right - (int)strlen(value) * CT_UI_FONT_ADVANCE, y, value, ink);
        ink = ink == EXTRAS_COST ? EXTRAS_LAVENDER : INK;
    }
    extras_text(x, y, line, ink);
}

static void extras_page_bar(const CtExtrasState *m, const CtExtrasEntry *entry)
{
    int pictured = extras_page_pictured(m);
    unsigned rows = extras_page_rows(m);

    list_scroll_bar(pictured ? EXTRAS_BODY_Y : EXTRAS_PAGE_Y,
                    (int)rows * (pictured ? EXTRAS_COLUMN_PITCH : EXTRAS_PAGE_PITCH) - 1,
                    m->detail_line, rows, extras_page_line_count(m, entry));
}

static void extras_page(const CtExtrasState *m, const CtExtrasEntry *entry, int pictured)
{
    char line[CT_EXTRAS_LINE_BYTES];
    int x = pictured ? EXTRAS_COLUMN_X : EXTRAS_LEFT;
    int y = pictured ? EXTRAS_BODY_Y : EXTRAS_PAGE_Y;
    int pitch = pictured ? EXTRAS_COLUMN_PITCH : EXTRAS_PAGE_PITCH;
    unsigned rows = extras_page_rows(m);

    for (unsigned row = 0; row < rows && extras_page_line(m, entry, m->detail_line + row, line);
         ++row) {
        extras_page_line_draw(x, EXTRAS_COLUMN_RIGHT, y + (int)row * pitch, line);
    }
    extras_page_bar(m, entry);
}

/* An unpacked storage picture, or null. The title's idle attract scratch
   holds it, so no image needs memory of its own. */
static const uint8_t *extras_unpack(const uint8_t *data, unsigned size)
{
    render_battle_scratch_release();
    uint8_t *pixels = raster_scratch();
    return size <= RASTER_SCRATCH_BYTES && ct_storage_unpack(pixels, size, data) ? pixels : 0;
}

/* A sixteen-colour picture at its own size about a centre. */
static int extras_bitmap(const CtExtraBitmap *bitmap, int centre_x, int centre_y, int transparent)
{
    unsigned stride = (bitmap->width + 1u) / 2;
    const uint8_t *pixels = extras_unpack(bitmap->data, stride * bitmap->height);
    int left = centre_x - bitmap->width / 2;
    int top = centre_y - bitmap->height / 2;

    if (!pixels) {
        return 0;
    }
    platform_copy16(bitmap->palette, palette + EXTRAS_BITMAP_PALETTE, EXTRAS_BITMAP_COLOURS);
    palette_dirty = 1;
    for (int y = 0; y < bitmap->height; ++y, pixels += stride) {
        for (int x = 0; x < bitmap->width; ++x) {
            unsigned ink = pixels[x / 2] >> ((x & 1) * 4) & 15;
            if (ink || !transparent) {
                pixel(left + x, top + y, (uint8_t)(EXTRAS_BITMAP_PALETTE + ink));
            }
        }
    }
    return 1;
}

static void extras_skill_picture(unsigned skill)
{
    const CtExtraBitmap *bitmap = &ct_extras_skill_bitmaps[skill];
    const uint8_t *pixels = extras_unpack(bitmap->data, (unsigned)bitmap->width * bitmap->height);
    if (!pixels) {
        return;
    }
    platform_copy16(bitmap->palette, palette + EXTRAS_SKILL_PALETTE + 1, CT_EXTRAS_SKILL_COLOURS);
    palette_dirty = 1;
    art_blit(pixels, PICTURE_WIDTH, PICTURE_HEIGHT, PICTURE_X, PICTURE_Y, EXTRAS_SKILL_PALETTE, 0);
}

/* The enemy on the open page, standing as it does while a fight waits. */
static struct {
    CtBattlePose pose;
    uint16_t sprite, frame;
    int16_t x, y;
    uint8_t width, height; /* of the whole idle loop */
} extras_enemy;

enum { EXTRAS_NO_ENEMY = 0xFFFF, ENEMY_SPRITE_BASE = 256, ENEMY_FACING = 1, ENEMY_IDLE_POSES = 4 };

static void extras_enemy_piece(const uint16_t *tiles, const CtGbaPiece *piece)
{
    unsigned size = piece->attr & 3;
    unsigned shape = piece->attr >> 2 & 3;
    int width = obj_w[shape][size];
    int height = obj_h[shape][size];
    int left = extras_enemy.x + piece->x;
    int top = extras_enemy.y + piece->y;

    for (int y = 0; y < height; ++y) {
        int line = top + y;
        if (line < PICTURE_Y || line >= PICTURE_Y + PICTURE_HEIGHT) {
            continue;
        }
        for (int cell = 0; cell < width / 8; ++cell) {
            uint32_t row =
                ct_obj_tile_pool[tiles[piece->tile + y / 8 * (width / 8) + cell] * 8u + (y & 7)];
            for (int x = left + cell * 8; row; ++x, row >>= 4) {
                if (row & 15 && x >= PICTURE_X && x < PICTURE_X + PICTURE_WIDTH) {
                    framebuffer[line * WINDOW_BITMAP_WIDTH + x] =
                        (uint8_t)(EXTRAS_BITMAP_PALETTE + (row & 15));
                }
            }
        }
    }
}

/* One row of a sixteen-pixel piece. */
static inline void extras_carpet_run(uint32_t *out, const uint32_t *in)
{
    out[0] = in[0];
    out[1] = in[1];
    out[2] = in[2];
    out[3] = in[3];
}

/* The Arena's red carpet from its corners and plain middle, about the centre
   of the picture. Sides are multiples of CARPET_PIECE. */
static void extras_carpet(int width, int height)
{
    enum { CARPET_X = 40, CARPET_Y = 64, CARPET_PIECE = 16, CARPET_MIDDLE = 8, CARPET_LAST = 16 };

    int left = PICTURE_X + (PICTURE_WIDTH - width) / 2;
    int top = PICTURE_Y + (PICTURE_HEIGHT - height) / 2;
    for (int y = 0; y < height; ++y) {
        int row = y < CARPET_PIECE             ? y
                  : y >= height - CARPET_PIECE ? y - height + 2 * CARPET_PIECE
                                               : CARPET_MIDDLE + y % CARPET_PIECE;
        const uint8_t *source = ct_arena_bridge + (CARPET_Y + row) * WINDOW_BITMAP_WIDTH + CARPET_X;
        uint8_t *dest = framebuffer + (top + y) * WINDOW_BITMAP_WIDTH + left;
        extras_carpet_run((uint32_t *)dest, (const uint32_t *)source);
        for (int x = CARPET_PIECE; x < width - CARPET_PIECE; x += CARPET_PIECE) {
            extras_carpet_run((uint32_t *)(dest + x), (const uint32_t *)(source + CARPET_MIDDLE));
        }
        extras_carpet_run((uint32_t *)(dest + width - CARPET_PIECE),
                          (const uint32_t *)(source + CARPET_LAST));
    }
}

/* The Arena of the Ages floor right of its left carpet, mirrored about the
   centre of the picture, under a carpet that suits an enemy of this size. */
static void extras_arena_floor(int width, int height)
{
    enum { FLOOR_X = 56, FLOOR_Y = 36, HALF_WORDS = PICTURE_WIDTH / 2 / WINDOW_PIXELS_PER_WORD };

    enum { CARPET_STEP = 16, CARPET_LEAST = 32, WIDEST = 96, TALLEST = 80, MARGIN = 12 };

    for (int y = 0; y < PICTURE_HEIGHT; ++y) {
        const uint32_t *source =
            (const uint32_t *)(ct_arena_bridge + (FLOOR_Y + y) * WINDOW_BITMAP_WIDTH + FLOOR_X);
        uint32_t *right = (uint32_t *)(framebuffer + (PICTURE_Y + y) * WINDOW_BITMAP_WIDTH +
                                       PICTURE_X + PICTURE_WIDTH / 2);
        for (int word = 0; word < HALF_WORDS; ++word) {
            uint32_t pixels = source[word];
            right[word] = pixels;
            pixels = (pixels & 0x00FF00FFu) << 8 | (pixels >> 8 & 0x00FF00FFu);
            right[-1 - word] = pixels << 16 | pixels >> 16;
        }
    }
    width = (width + MARGIN + CARPET_STEP - 1) / CARPET_STEP * CARPET_STEP;
    height = (height + MARGIN + CARPET_STEP - 1) / CARPET_STEP * CARPET_STEP;
    extras_carpet(width < CARPET_LEAST ? CARPET_LEAST
                  : width > WIDEST     ? WIDEST
                                       : width,
                  height < CARPET_LEAST ? CARPET_LEAST
                  : height > TALLEST    ? TALLEST
                                        : height);
}

/* The enemy's frame on the Arena floor, in the cached page. */
static void extras_enemy_draw(void)
{
    const CtGbaSprite *g = ct_gba_sprites + extras_enemy.sprite;
    const uint16_t *tiles =
        ct_obj_tile_indices[extras_enemy.sprite] + g->tile_start[extras_enemy.frame];
    const CtGbaPiece *first = g->pieces + g->piece_start[extras_enemy.frame];
    const CtGbaPiece *piece = g->pieces + g->piece_start[extras_enemy.frame + 1u];

    extras_arena_floor(extras_enemy.width, extras_enemy.height);
    /* The first piece is in front. */
    while (piece != first) {
        extras_enemy_piece(tiles, --piece);
    }
}

/* Move the idle pose on by one frame; true when another picture is due. */
static int extras_enemy_step(void)
{
    const CtOpeningSprite *sprite = ct_opening_sprites + extras_enemy.sprite;
    EventActor actor = {.sprite = sprite->id, .facing = ENEMY_FACING};
    battle_anim_idle_tick(&extras_enemy.pose, &actor);
    if (!actor.animation_mode) {
        return 0;
    }
    unsigned frame = sprite->assembly_frames[actor.animation];
    if (frame == extras_enemy.frame || frame >= sprite->frame_count) {
        return 0;
    }
    extras_enemy.frame = (uint16_t)frame;
    return 1;
}

/* Centre the whole idle loop, so the enemy never shifts as it moves. */
static void extras_enemy_centre(const CtOpeningSprite *sprite)
{
    const uint8_t *still = sprite->frame_bounds + extras_enemy.frame * 4;
    int bounds[4] = {still[0], still[1], still[2], still[3]};
    for (uint8_t i = 0; i < ENEMY_IDLE_POSES; ++i) {
        int pose = battle_anim_entry(sprite->id, CT_BATTLE_IDLE, i, ENEMY_FACING, 0, 1);
        unsigned frame = pose < 0 ? sprite->frame_count : sprite->assembly_frames[pose];
        if (frame >= sprite->frame_count) {
            break;
        }
        const uint8_t *b = sprite->frame_bounds + frame * 4;
        bounds[0] = b[0] < bounds[0] ? b[0] : bounds[0];
        bounds[1] = b[1] < bounds[1] ? b[1] : bounds[1];
        bounds[2] = b[2] > bounds[2] ? b[2] : bounds[2];
        bounds[3] = b[3] > bounds[3] ? b[3] : bounds[3];
    }
    extras_enemy.width = (uint8_t)(bounds[2] - bounds[0]);
    extras_enemy.height = (uint8_t)(bounds[3] - bounds[1]);
    extras_enemy.x = (int16_t)(PICTURE_X + (PICTURE_WIDTH - bounds[0] - bounds[2]) / 2);
    extras_enemy.y = (int16_t)(PICTURE_Y + (PICTURE_HEIGHT - bounds[1] - bounds[3]) / 2);
}

static void extras_enemy_open(unsigned enemy)
{
    extras_enemy.sprite = EXTRAS_NO_ENEMY;
    platform_copy16(ct_arena_bridge_palette, palette + EXTRAS_FLOOR_PALETTE,
                    CT_ARENA_BRIDGE_COLORS);
    palette_dirty = 1;
    for (unsigned i = 0; i < ct_extras_enemy_bitmap_count; ++i) {
        const CtExtraBitmap *bitmap = &ct_extras_enemy_bitmaps[i].bitmap;
        if (ct_extras_enemy_bitmaps[i].enemy_id == enemy) {
            extras_arena_floor(bitmap->width, bitmap->height);
            extras_bitmap(bitmap, PICTURE_X + PICTURE_WIDTH / 2, PICTURE_Y + PICTURE_HEIGHT / 2, 1);
            return;
        }
    }
    unsigned index = sprite_lookup[ENEMY_SPRITE_BASE + visit_enemy_source(enemy)];
    if (index == EXTRAS_NO_ENEMY) {
        extras_arena_floor(0, 0);
        return;
    }
    const CtOpeningSprite *sprite = ct_opening_sprites + index;
    extras_enemy.sprite = (uint16_t)index;
    extras_enemy.frame = ct_opening_animation(sprite, 0)->frames[ENEMY_FACING];
    extras_enemy.pose =
        (CtBattlePose){.window = CT_BATTLE_IDLE, .cursor = 0xFF, .mode = CT_POSE_LOOP};
    (void)extras_enemy_step();
    extras_enemy_centre(sprite);
    platform_copy16(ct_gba_sprites[index].palette, palette + EXTRAS_BITMAP_PALETTE,
                    EXTRAS_BITMAP_COLOURS);
    palette_dirty = 1;
    extras_enemy_draw();
}

static void extras_detail(const CtExtrasState *m, const CtExtrasEntry *entry)
{
    static const ButtonLabel back = {CT_BUTTON_B, "Back"};
    unsigned tabs = extras_tab_count(m);
    int pictured = extras_page_pictured(m);
    char name[CT_EXTRAS_LINE_BYTES];
    int width = (int)extras_expand(m, entry->name, name) * CT_UI_FONT_ADVANCE;

    if (tabs > 1) {
        extras_tab_header(m, tabs);
    } else {
        art_text(EXTRAS_LEFT, EXTRAS_HEADER_Y, ct_extra_labels[m->root]);
        extras_counter(m->cursor + 1u, extras_entry_count(m));
    }
    extras_text(EXTRAS_CENTRE - width / 2, EXTRAS_NAME_Y, name, GOLD);
    rect(EXTRAS_LEFT, EXTRAS_RULE_Y, EXTRAS_RIGHT - EXTRAS_LEFT, 1, SHADOW);
    if (pictured) {
        rect(PICTURE_X - 1, PICTURE_Y - 1, PICTURE_WIDTH + 2, PICTURE_HEIGHT + 2, SHADOW);
        if (m->root == CT_EXTRA_DOJO) {
            extras_skill_picture(entry->discovery_index);
        } else {
            extras_enemy_open(entry->discovery_index);
        }
    }
    extras_page(m, entry, pictured);
    extras_footer(&back, 1);
}

static void extras_atlas_points(const CtExtraAtlasMap *map, unsigned selected)
{
    int left = EXTRAS_CENTRE - map->bitmap.width / 2;
    int top = ATLAS_CENTRE_Y - map->bitmap.height / 2;
    /* The open one is drawn last, over any that share its place. */
    for (unsigned i = 0; i <= map->point_count; ++i) {
        unsigned at = i < map->point_count ? i : selected;
        const CtExtraAtlasPoint *point = map->points + at;
        unsigned x = (point->x + (unsigned)ATLAS_POINT_INSET) * map->bitmap.width / map->map_width;
        unsigned y =
            (point->y + (unsigned)ATLAS_POINT_INSET) * map->bitmap.height / map->map_height;
        if (x < map->bitmap.width && y < map->bitmap.height) {
            rect(left + (int)x - 2, top + (int)y - 2, 5, 5, SHADOW);
            rect(left + (int)x - 1, top + (int)y - 1, 3, 3, at == selected ? GOLD : INK);
        }
    }
}

static void extras_atlas(const CtExtrasState *m)
{
    enum { HEADER_LETTERS = 33 };

    static const ButtonLabel footer[] = {
        {CT_BUTTON_L, 0}, {CT_BUTTON_R, "Treasure"}, {CT_BUTTON_B, "Back"}};
    const CtExtraAtlasMap *map = extras_atlas_map(m, m->cursor);
    int several = map && map->point_count > 1;
    extras_footer(several ? footer : footer + 2, several ? 3 : 1);
    if (!map) {
        return;
    }
    unsigned selected = m->detail_line % map->point_count;
    unsigned counter_at =
        HEADER_LETTERS - decimal_digits(selected + 1) - decimal_digits(map->point_count) - 1;
    extras_label(EXTRAS_LEFT, EXTRAS_HEADER_Y, m, map->entry.name, counter_at, INK);
    extras_counter(selected + 1, map->point_count);
    if (extras_bitmap(&map->bitmap, EXTRAS_CENTRE, ATLAS_CENTRE_Y, 0)) {
        extras_atlas_points(map, selected);
    }
    const char *label = map->points[selected].label;
    extras_label(art_center(label, EXTRAS_CENTRE), ATLAS_LABEL_Y, m, label, EXTRAS_ROW_LETTERS,
                 EXTRAS_MINT);
}

/* The list or detail page in menu_cache: where it was, and its footer's action. */
static struct {
    uint32_t revision;
    uint16_t cursor, scroll, line, playing;
    uint8_t page, root, tab, unfinished;
    const char *action;
} extras_shown;

static unsigned extras_key(uint32_t revision)
{
    return ART_EXTRAS | (revision << 12);
}

static void extras_note(const CtExtrasState *m)
{
    extras_shown.revision = m->revision;
    extras_shown.cursor = m->cursor;
    extras_shown.scroll = m->scroll;
    extras_shown.line = m->detail_line;
    extras_shown.playing = m->playing_slot;
    extras_shown.page = m->page;
    extras_shown.root = m->root;
    extras_shown.tab = (uint8_t)extras_open_tab(m);
}

/* Whether the page shown only moved: a list's marker, or a long page's lines.
   Marks the rows that this changes. */
static int extras_moved(const CtExtrasState *m)
{
    int listing = m->page == CT_EXTRAS_PAGE_LIST || m->page == CT_EXTRAS_PAGE_ATLAS_LIST ||
                  m->page == CT_EXTRAS_PAGE_MUSIC;

    if (m->revision == extras_shown.revision || !art_cached(extras_key(extras_shown.revision)) ||
        m->page != extras_shown.page || m->root != extras_shown.root ||
        m->playing_slot != extras_shown.playing || extras_open_tab(m) != extras_shown.tab) {
        return 0;
    }
    if (m->page == CT_EXTRAS_PAGE_DETAIL && m->cursor == extras_shown.cursor &&
        m->detail_line != extras_shown.line) {
        list_rows_all_stale(extras_page_rows(m));
        return 1;
    }
    if (!listing || m->cursor == extras_shown.cursor) {
        return 0;
    }
    if (m->scroll != extras_shown.scroll) {
        list_rows_all_stale(CT_EXTRAS_VISIBLE_ROWS);
    } else {
        list_stale |=
            (uint16_t)(1u << (m->cursor - m->scroll) | 1u << (extras_shown.cursor - m->scroll));
    }
    return 1;
}

static void extras_moved_row(const WorldState *w, unsigned row, int y)
{
    const CtExtrasState *m = &g_extras;
    char line[CT_EXTRAS_LINE_BYTES];

    (void)w;
    if (m->page != CT_EXTRAS_PAGE_DETAIL) {
        extras_list_row(m, row, y);
    } else if (extras_page_line(m, extras_entry(m, m->cursor), m->detail_line + row, line)) {
        extras_page_line_draw(extras_page_pictured(m) ? EXTRAS_COLUMN_X : EXTRAS_LEFT,
                              EXTRAS_COLUMN_RIGHT, y, line);
    }
}

static ListRows extras_moved_rows(const CtExtrasState *m)
{
    enum { LEFT = 16, COLUMN_LEFT = 124, RIGHT = 228 };

    int pictured = extras_page_pictured(m), headed = extras_tab_count(m) > 1;

    if (m->page == CT_EXTRAS_PAGE_DETAIL) {
        return (ListRows){&ct_page_windows[1],
                          pictured ? COLUMN_LEFT : LEFT,
                          RIGHT,
                          pictured ? EXTRAS_BODY_Y : EXTRAS_PAGE_Y,
                          pictured ? EXTRAS_COLUMN_PITCH : EXTRAS_PAGE_PITCH,
                          extras_moved_row};
    }
    return (ListRows){&ct_page_windows[1],
                      LEFT,
                      RIGHT,
                      headed ? EXTRAS_HEADED_ROW_Y : EXTRAS_ROW_Y,
                      headed ? EXTRAS_HEADED_ROW_PITCH : EXTRAS_ROW_PITCH,
                      extras_moved_row};
}

/* What follows a list's marker outside its rows: the position or the marked
   tech's users, and the footer where its action changes. */
static void extras_moved_frame(const CtExtrasState *m)
{
    enum { COUNTER_LEFT = 176 };

    unsigned count =
        m->page == CT_EXTRAS_PAGE_MUSIC ? ct_music_box_track_count : extras_entry_count(m);
    unsigned tabs = extras_tab_count(m);
    const char *action = extras_list_action(m);

    if (tabs > 1) {
        ArtWindowBounds heading = {EXTRAS_LEFT, EXTRAS_NAME_Y, EXTRAS_RIGHT, EXTRAS_RULE_Y};
        port_window_region(&ct_page_windows[1], heading, 0);
        extras_tech_heading(m);
    } else {
        ArtWindowBounds counter = {COUNTER_LEFT, EXTRAS_HEADER_Y, EXTRAS_RIGHT + 4,
                                   EXTRAS_HEADER_Y + EXTRAS_COLUMN_PITCH};
        port_window_region(&ct_page_windows[0], counter, 0);
        extras_counter(m->cursor + 1u, count);
    }
    if (action != extras_shown.action) {
        port_window(&ct_page_windows[2], 0);
        buttons_begin(BUTTON_PAGE_PALETTE);
        extras_list_footer(action, count, tabs);
        extras_shown.action = action;
    }
}

/* Draw on with a page that moved. */
static void extras_moved_step(const CtExtrasState *m)
{
    ListRows rows = extras_moved_rows(m);

    if (!extras_shown.unfinished || !list_rows_step(&rows, 0)) {
        return;
    }
    extras_shown.unfinished = 0;
    if (m->page == CT_EXTRAS_PAGE_DETAIL) {
        extras_page_bar(m, extras_entry(m, m->cursor));
    } else {
        extras_list_bar(m, rows.y, rows.pitch);
        extras_moved_frame(m);
    }
}

void render_extras(const CtExtrasState *m)
{
    unsigned key = extras_key(m->revision);
    int detail = m->page == CT_EXTRAS_PAGE_DETAIL;

    if (extras_moved(m)) {
        art_continue(key);
        extras_note(m);
        extras_shown.unfinished = 1;
    }

    if (!art_begin(key, buttons_overlay)) {
        /* The enemy's next pose has a frame to itself; moving rows go on in the next. */
        if (detail && m->root == CT_EXTRA_BESTIARY && extras_enemy.sprite != EXTRAS_NO_ENEMY &&
            extras_enemy_step()) {
            extras_enemy_draw();
            bitmap_unfinished = extras_shown.unfinished;
        } else {
            extras_moved_step(m);
        }
        return;
    }
    extras_note(m);
    extras_shown.unfinished = 0;
    extras_shown.action = detail || m->page == CT_EXTRAS_PAGE_HOME ? 0 : extras_list_action(m);
    extras_colours();
    if (extras_tab_count(m) > 1) {
        port_windows(ct_page_windows + 1, PORT_WINDOW_COUNT(ct_page_windows) - 1, 0);
    } else {
        port_windows(ct_page_windows, PORT_WINDOW_COUNT(ct_page_windows), 0);
    }
    switch (m->page) {
    case CT_EXTRAS_PAGE_HOME:
        extras_home(m);
        break;
    case CT_EXTRAS_PAGE_MUSIC:
        extras_music(m);
        break;
    case CT_EXTRAS_PAGE_LIST:
    case CT_EXTRAS_PAGE_ATLAS_LIST:
        extras_list(m);
        break;
    case CT_EXTRAS_PAGE_DETAIL:
        extras_detail(m, extras_entry(m, m->cursor));
        break;
    default:
        extras_atlas(m);
        break;
    }
}
