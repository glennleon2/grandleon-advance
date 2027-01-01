/* Part of render.c (the bitmap menu pages): included there, never compiled alone. */
/* ------------------------------------------------- original menu art -- */
/* Menu pages are built from the original menu art (ct_menu_art: the
   portraits, logo, hand and name triangles) and the extracted dialogue-style
   windows of render_port_window.inc. Mode4 palette: */
enum { ART_RAMP = 1, ART_PORTRAIT = 129, ART_LOGO = 145, ART_OBJ = 161 };

/* The battle HUD's neutral grey (gba_video.HUD_FIXED entry 14). */
enum { MENU_MUTED_COLOUR = 0x56B5 };

enum {
    ART_NONE = 0xffff,
    ART_BATTLE = 0x200,
    ART_START = 0x400,
    ART_FIELD = 0x500,
    ART_SETTINGS = 0x800,
    ART_EXTRAS = 0xB00
};

static unsigned art_built = ART_NONE, art_rebuilds;
static uint8_t art_colour;
static void (*art_overlay)(const WorldState *w);
/* Set by a page that put hardware sprites over its picture this frame. */
static uint8_t bitmap_objects;
/* Rows of a bitmap page from this one down repeat the page on show while the
   next picture of them is drawn; 0 shows all of it. */
static uint8_t bitmap_held_row;
/* Set while menu_cache holds an unfinished picture: the screen keeps its own. */
static uint8_t bitmap_unfinished;
static uint8_t art_palette, art_ramp_colour = 0xff;

static void art_palette_load(void)
{
    unsigned i;
    /* The ramp depends only on the selected theme. */
    if (art_palette && art_ramp_colour == window_colour) {
        memset(palette + ART_PORTRAIT, 0, 512 - ART_PORTRAIT * 2);
    } else {
        memset(palette, 0, 512);
        art_ramp_colour = 0xff;
    }
    /* Naming stores the same complete menu ramp in its BG palette. */
    if (art_ramp_colour != window_colour) {
        platform_copy16(ct_naming_bg_palettes[window_colour] + ART_RAMP, palette + ART_RAMP,
                        ART_PORTRAIT - ART_RAMP);
    }
    for (i = 1; i < 16; i++) {
        palette[ART_LOGO + i] = ct_menu_art.logo_palette[i];
        palette[ART_OBJ + i] = ct_menu_art.obj_palette[i];
    }
    palette[NAVY] = 0x2061;
    palette[INK] = 0x7fff;
    palette[GOLD] = 0x1f9f;
    palette[MUTED] = MENU_MUTED_COLOUR;
    palette[SHADOW] = 0x0c63;
    art_ramp_colour = window_colour;
    palette_dirty = 1;
    art_palette = 1;
}

#include "render_port_window.inc"
#include "render_list_rows.inc"

/* An image wholly on a page in VRAM, a halfword at a time. */
static __attribute__((noinline, optimize("O2"))) void
art_blit_vram(const uint8_t *image, int w, int h, int x, int y, unsigned base, int vflip)
{
    int first = -(x & 1);
    for (int r = 0; r < h; ++r) {
        const uint8_t *src = image + (vflip ? h - 1 - r : r) * w;
        volatile uint16_t *pair = (volatile uint16_t *)(framebuffer + (y + r) * 240 + x + first);
        for (int c = first; c < w; c += 2, ++pair) {
            unsigned left = c >= 0 ? src[c] : 0;
            unsigned right = c + 1 < w ? src[c + 1] : 0;
            if (left && right) {
                *pair = (uint16_t)((left + base) | (right + base) << 8);
            } else if (left) {
                *pair = (uint16_t)((*pair & 0xFF00) | (left + base));
            } else if (right) {
                *pair = (uint16_t)((*pair & 0x00FF) | (right + base) << 8);
            }
        }
    }
}

/* An index image onto the current surface; colour 0 is transparent. */
static __attribute__((optimize("O2"))) void
art_blit(const uint8_t *image, int w, int h, int x, int y, unsigned base, int vflip)
{
    int r, c;
    if (!vflip && !((uintptr_t)image & 3) && !(x & 3) && !(w & 3) && x >= 0 && x + w <= 240 &&
        y >= 0 && y + h <= 160) {
        /* Portraits are an aligned4bpp index image in8bpp storage. Blend
           four transparent/nontransparent pixels per word; opening Marle's
           name screen must not spend frames in thousands of pixel calls. */
        for (r = 0; r < h; r++) {
            const uint32_t *src = (const uint32_t *)(image + r * w);
            uint32_t *dst = (uint32_t *)(framebuffer + (y + r) * 240 + x);
            for (c = 0; c < w / 4; c++) {
                uint32_t pixels = src[c], high = (pixels + 0x7f7f7f7fu) & 0x80808080u;
                uint32_t mask = high | (high - (high >> 7));
                if (pixels) {
                    dst[c] = (dst[c] & ~mask) | ((pixels + base * 0x01010101u) & mask);
                }
            }
        }
        return;
    }
    if (draw_vram && x >= 0 && x + w <= 240 && y >= 0 && y + h <= 160) {
        art_blit_vram(image, w, h, x, y, base, vflip);
        return;
    }
    for (r = 0; r < h; r++) {
        const uint8_t *src = image + (vflip ? h - 1 - r : r) * w;
        int sy = y + r;
        if (sy < 0 || sy >= 160) {
            continue;
        }
        for (c = 0; c < w; c++) {
            if (src[c] && x + c >= 0 && x + c < 240) {
                pixel(x + c, sy, (uint8_t)(base + src[c]));
            }
        }
    }
}

/* The pointing hand beside a line of text at y: the fingertip, rows 3-4 of the
   16x16 art, meets the middle of the line. */
static void art_hand(int x, int text_y)
{
    art_blit(ct_menu_art.hand, 16, 16, x, text_y - 1, ART_OBJ, 0);
}

/* The menus' marker, before the text or picture at x of a line at text_y. */
enum { MARKER_GAP = 7, MARKER_WIDTH = 4, MARKER_HEIGHT = 5, MARKER_INSET = 1 };

static void art_marker(int x, int text_y)
{
    choice_cursor(x - MARKER_GAP, text_y + MARKER_INSET);
}

static inline void art_text_colours(int x, int y, const char *s, uint8_t ink, uint8_t shadow)
{
    text(x + 1, y + 1, s, shadow);
    text(x, y, s, ink);
}

static void art_text(int x, int y, const char *s)
{
    art_text_colours(x, y, s, INK, SHADOW);
}

/* A name that should end left of `right`. The Chrono Trigger DS names run up to
   seventeen letters, past the columns the SNES's ten-letter names were laid out
   for. The letters never change: a name that is too long closes the gap between
   its words and the blank columns beside an apostrophe, by as much as it needs and
   `most` columns each. */
static void art_text_close(int x, int y, const char *s, int right, int most, uint8_t ink)
{
    int excess = x + (int)strlen(s) * CT_UI_FONT_ADVANCE - 1 - right;

    if (excess <= 0) {
        art_text_colours(x, y, s, ink, SHADOW);
        return;
    }
    for (; *s; s++) {
        const char letter[2] = {*s, 0};
        int closed = 0;
        if (excess > 0 && (*s == ' ' || *s == '\'')) {
            closed = excess < most ? excess : most;
            excess -= closed;
        }
        art_text_colours(x - closed / 2, y, letter, ink, SHADOW);
        x += CT_UI_FONT_ADVANCE - closed;
    }
}

static void art_text_fit(int x, int y, const char *s, int right)
{
    enum { CLOSE = 3 };

    art_text_close(x, y, s, right, CLOSE, INK);
}

/* Monospaced text and numbers ending at `right` (the advance past the last
   glyph), so a column of values lines up on its last digit. */
static void art_text_right(int right, int y, const char *s)
{
    art_text(right - (int)(strlen(s) * CT_UI_FONT_ADVANCE), y, s);
}

static unsigned decimal_digits(unsigned value)
{
    unsigned digits = 1;
    while (value >= 10) {
        value /= 10;
        ++digits;
    }
    return digits;
}

static void number_right(int right, int y, unsigned value, uint8_t ink)
{
    number(right - (int)(decimal_digits(value) * CT_UI_FONT_ADVANCE), y, value, ink);
}

/* The pixels of one glyph row in the menu cache. The column loop is unrolled:
   a shop selection draws two lines of small text within one frame. */
static inline __attribute__((always_inline)) void small_row_cached(uint8_t *line, unsigned bits,
                                                                   uint8_t colour)
{
    enum { COLUMNS = 7 };

    if (!bits) {
        return;
    }
#pragma GCC unroll 7
    for (int col = 0; col < COLUMNS; ++col) {
        if (bits & (1u << col)) {
            line[col] = colour;
        }
    }
}

/* One small letter and its drop shadow in the menu cache. */
static inline __attribute__((always_inline)) void
small_glyph_cached(uint8_t *line, const CtSmallGlyph *glyph, uint8_t ink)
{
    for (int row = 0; row < CT_SMALL_FONT_HEIGHT; ++row, line += 240) {
        small_row_cached(line, glyph->shadow[row], SHADOW);
        small_row_cached(line, glyph->rows[row], ink);
    }
    small_row_cached(line, glyph->shadow[CT_SMALL_FONT_HEIGHT], SHADOW);
}

/* The same letter on a page in VRAM. */
static inline __attribute__((always_inline)) void
small_glyph_vram(uint8_t *line, const CtSmallGlyph *glyph, uint8_t ink)
{
    for (int row = 0; row < CT_SMALL_SHADOW_HEIGHT; ++row, line += 240) {
        unsigned body = row < CT_SMALL_FONT_HEIGHT ? glyph->rows[row] : 0;
        unsigned shadow = glyph->shadow[row];
        for (uint8_t *at = line; body | shadow; body >>= 1, shadow >>= 1, ++at) {
            if (body & 1) {
                vram_pixel(at, ink);
            } else if (shadow & 1) {
                vram_pixel(at, SHADOW);
            }
        }
    }
}

/* A line of the small font with its drop shadow. */
static __attribute__((optimize("O2"))) void art_small_text(int x, int y, const char *s, uint8_t ink)
{
    while (*s) {
        const CtSmallGlyph *g = &ct_ui_font_small[ui_font_index((unsigned char)*s++)];
        if (draw_vram) {
            small_glyph_vram(framebuffer + y * 240 + x, g, ink);
        } else {
            small_glyph_cached(framebuffer + y * 240 + x, g, ink);
        }
        x += g->width + 1;
    }
}

/* A line of the small font centred on the screen. */
static void page_line(int y, const char *line)
{
    enum { CENTER = 120 };

    art_small_text(CENTER - (int)small_text_width(line) / 2, y, line, INK);
}

static int art_center(const char *s, int center)
{
    return center - (int)(strlen(s) * CT_UI_FONT_ADVANCE) / 2;
}

#include "render_buttons.inc"

/* Keep the cached picture under a new key while its list moves. */
static void art_continue(unsigned key)
{
    art_built = key;
    ++art_rebuilds;
}

/* Whether menu_cache still holds the picture drawn for `key`. */
static int art_cached(unsigned key)
{
    return art_palette && art_built == key && art_colour == window_colour;
}

/* An art screen keeps its static picture in menu_cache, rebuilt only when
   `key` changes; `overlay` draws the moving parts on each page. */
static int art_begin(unsigned key, void (*overlay)(const WorldState *))
{
    art_overlay = overlay;
    framebuffer = (uint8_t *)menu_cache;
    if (art_cached(key)) {
        return 0;
    }
    art_palette_load();
    buttons_begin(BUTTON_PAGE_PALETTE);
    platform_fill32(0, menu_cache, sizeof menu_cache / sizeof(uint32_t));
    art_built = key;
    art_colour = window_colour;
    ++art_rebuilds;
    list_stale = 0;
    return 1;
}

/* Name-entry layout: the portrait window over the 8 x 10 keyboard. */
/* NAME_PANEL_X is the portrait window's left edge, centred on the screen
   (tools/extract_shop_assets.py NAMING_NAME_WINDOW). */
enum {
    NAME_PANEL_X = 28,
    NAME_PORTRAIT_X = NAME_PANEL_X + 8,
    NAME_GRID_X = 32,
    NAME_GRID_Y = 62,
    NAME_PITCH_X = 20,
    NAME_PITCH_Y = 12,
    NAME_X = NAME_PANEL_X + 80,
    NAME_Y = 26,
    NAME_UNDERLINE_Y = 36,
    NAME_ARROW_ABOVE = 18,
    NAME_ARROW_BELOW = 11,
    NAME_HAND_LEFT = 14,
    NAME_HAND_ABOVE = 1,
    NAME_UNDERLINE_TILE = CT_NAMING_GLYPH_TILE + EVENT_NAME_MAX * 2
};

static void battle_overlay(const WorldState *w)
{
    art_hand(84, w->name_cursor ? 76 : 62);
}

/* The original Battle Mode prompt: logo, subtitle, the two modes with the
   hand, and the description window. The words take a frame of their own. */
static void battle_screen(WorldState *w)
{
    static uint8_t words_due;

    if (art_begin(ART_BATTLE | (w->name_cursor & 1), battle_overlay)) {
        art_blit(ct_menu_art.logo, 96, 24, 72, 8, ART_LOGO, 0);
        port_window(&ct_battle_mode_windows[0], 0);
        words_due = 1;
        bitmap_unfinished = 1;
    } else if (words_due) {
        words_due = 0;
        art_text(art_center("Active Time", 120), 36, "Active Time");
        art_text(art_center("Battle ver. 2", 120), 45, "Battle ver. 2");
        art_text(104, 62, "ACTIVE");
        art_text(104, 76, "WAIT");
        if (w->name_cursor) {
            art_text(16, 108, "Time stops while you choose");
            art_text(16, 120, "an item or technique.");
        } else {
            art_text(16, 108, "Enemies will attack even");
            art_text(16, 120, "if you're not ready!");
        }
    }
}

typedef struct StartTab {
    const char *label;
    uint8_t cursor, tile, span;
} StartTab;

static unsigned menu_plus_mask(void);

static const StartTab *start_tabs(unsigned *count)
{
    static const StartTab new_only[] = {{"New Game", CT_START_CURSOR_NEW, 1, 28}};
    static const StartTab ordinary[] = {
        {"New Game", CT_START_CURSOR_NEW, 1, 10},
        {"Arena", CT_START_CURSOR_ARENA, 11, 8},
        {"Extras", CT_START_CURSOR_EXTRAS, 19, 10},
    };
    static const StartTab completed[] = {
        {"New Game", CT_START_CURSOR_NEW, 1, 7},
        {"New Game+", CT_START_CURSOR_PLUS, 8, 8},
        {"Arena", CT_START_CURSOR_ARENA, 16, 6},
        {"Extras", CT_START_CURSOR_EXTRAS, 22, 7},
    };
    if (menu_plus_mask()) {
        *count = sizeof(completed) / sizeof(completed[0]);
        return completed;
    }
    if (save_valid_mask()) {
        *count = sizeof(ordinary) / sizeof(ordinary[0]);
        return ordinary;
    }
    *count = sizeof(new_only) / sizeof(new_only[0]);
    return new_only;
}

/* File and save screens. A line of the 5x7 font is eight rows with its
   shadow; each window's text sits centred in the rows inside its frame
   (24-pixel windows: rows 4-19; 16-pixel rows: 4-11; the summaries: 4-83). */
/* FILE_SLOT_NUMBER_X centres a digit and its shadow (six columns) in the
   32-pixel number box at x 8-39. */
enum {
    FILE_TITLE_Y = 8,
    FILE_SLOT_NUMBER_X = 21,
    FILE_ROW_Y = 24,
    FILE_ROW_HEIGHT = 16,
    FILE_ROW_TEXT_Y = 4,
    FILE_LINE_HEIGHT = 8,
    FILE_SUMMARY_TOP = 76,
    FILE_SUMMARY_INSIDE = 80,
    FILE_INFO_LEFT = 16,
    FILE_INFO_RIGHT = 80,
    FILE_INFO_PITCH = 19,
    FILE_PARTY_FACE_X = 96,
    FILE_PARTY_TEXT_X = 116,
    FILE_PARTY_HP_RIGHT = 152,
    FILE_PARTY_LABEL_X = 190,
    FILE_PARTY_RIGHT = 224,
    FILE_PARTY_PITCH = 24,
    FILE_PARTY_SECOND_LINE = 11
};

static void start_overlay(const WorldState *w)
{
    unsigned cursor = w->name_cursor;
    /* A chosen tab is the lit one; its label leaves no room for the marker. */
    if (cursor == CT_START_CURSOR_NEW || cursor >= CT_START_CURSOR_PLUS) {
        return;
    }
    art_marker(FILE_SLOT_NUMBER_X,
               FILE_ROW_Y + FILE_ROW_TEXT_Y + ((int)cursor - 1) * FILE_ROW_HEIGHT);
}

static unsigned menu_plus_mask(void)
{
    unsigned i, mask = 0;
    for (i = 0; i < CT_SAVE_SLOTS; i++) {
        if (save_new_game_plus_available(i)) {
            mask |= 1u << i;
        }
    }
    return mask;
}

/* Three saved themes plus the current theme can occupy at most five
   distinct bright or dim palettes. File portraits start at 177 and the
   buttons use 161..175, leaving 160 colours for the panels. */
enum {
    FILE_WINDOW_DIM = 8,
    FILE_WINDOW_PALETTES = 5,
    FILE_DIM_SHADOW = 239,
    FILE_DIM_COLOUR = 0x0421
};

static uint8_t file_palette_key[FILE_WINDOW_PALETTES], file_palette_count;

static void file_palette_begin(void)
{
    file_palette_count = 0;
    art_ramp_colour = 0xff;
    palette[FILE_DIM_SHADOW] = FILE_DIM_COLOUR;
    palette_dirty = 1;
}

static unsigned file_window_palette(unsigned key)
{
    unsigned index;

    for (index = 0; index < file_palette_count; index++) {
        if (file_palette_key[index] == key) {
            return ART_RAMP + index * CT_FILE_WINDOW_COLOURS;
        }
    }
    file_palette_key[file_palette_count++] = key;
    unsigned base = ART_RAMP + index * CT_FILE_WINDOW_COLOURS;
    platform_copy16(ct_file_window_themes[key].colours, palette + base, CT_FILE_WINDOW_COLOURS);
    return base;
}

static void file_window(int x, int y, int width, int height, unsigned theme, int dim)
{
    unsigned key = theme | (dim ? FILE_WINDOW_DIM : 0);
    unsigned base = file_window_palette(key);
    unsigned shape, index;
    uint8_t inks[ART_RAMP + CT_PORT_WINDOW_INKS] = {0};

    for (index = 0; index < CT_PORT_WINDOW_INKS; index++) {
        inks[ART_RAMP + index] = base + ct_file_window_themes[key].inks[index];
    }
    for (shape = 0; shape < sizeof ct_file_windows / sizeof *ct_file_windows; shape++) {
        const CtPortWindow *window = &ct_file_windows[shape];
        if (window->width == width * 8 && window->height == height * 8) {
            port_window_remap(window, x * 8, y * 8, theme, inks);
            return;
        }
    }
}

static void file_dim(int x, int y, int width, int height)
{
    int py, px;
    for (py = y; py < y + height; py++) {
        for (px = x; px < x + width; px++) {
            unsigned v = framebuffer[py * 240 + px];
            if (v == INK || v == GOLD) {
                framebuffer[py * 240 + px] = MUTED;
            } else if (v == SHADOW) {
                framebuffer[py * 240 + px] = FILE_DIM_SHADOW;
            }
        }
    }
}

static void file_rows(unsigned cursor)
{
    unsigned i;
    for (i = 0; i < CT_SAVE_SLOTS; i++) {
        const char *chapter =
            save_available(i) ? world_chapter_name(save_summary(i)->chapter) : ct_chapter_names[26];
        enum { SWORD_CHAPTER = 13 };
        if (chapter == ct_chapter_names[SWORD_CHAPTER]) {
            uint8_t options = 0;
            if (save_read_system(i, SAVED_GAUGE_OPTIONS, &options, 1) &&
                (options & (1u << CT_SCRIPT_BIT))) {
                chapter = "The Masamune!";
            }
        }
        unsigned theme = save_available(i) ? save_summary(i)->window_colour : window_colour;
        int y = FILE_ROW_Y + (int)i * FILE_ROW_HEIGHT;
        int dim = cursor != i + 1;
        uint8_t ink = dim ? MUTED : INK;
        uint8_t shadow = dim ? FILE_DIM_SHADOW : SHADOW;
        file_window(1, 3 + (int)i * 2, 4, 2, theme, dim);
        file_window(5, 3 + (int)i * 2, 24, 2, theme, dim);
        number(FILE_SLOT_NUMBER_X, y + FILE_ROW_TEXT_Y, i + 1, ink);
        art_text_colours(art_center(chapter, 136), y + FILE_ROW_TEXT_Y, chapter, ink, shadow);
    }
}

/* File rows show the original save screen's 16x16 faces, each with its
   own original 16-colour palette in spare BG rows. */
static void file_summary(unsigned slot)
{
    const CtSaveSummary *s = save_summary(slot);
    unsigned i, c, row = 0;
    file_window(1, 9, 10, 11, window_colour, 0);
    file_window(11, 9, 18, 11, window_colour, 0);
    if (!save_available(slot)) {
        return;
    }
    {
        /* Four lines evenly spaced and centred in the left panel: labels on
           the left margin, values ending on the right one. */
        int top =
            FILE_SUMMARY_TOP + (FILE_SUMMARY_INSIDE - (3 * FILE_INFO_PITCH + FILE_LINE_HEIGHT)) / 2;
        unsigned hours = s->frames / 216000, minutes = s->frames / 3600 % 60;
        char clock[6];
        if (hours > 99) {
            hours = 99;
        }
        clock[0] = (char)('0' + hours / 10);
        clock[1] = (char)('0' + hours % 10);
        clock[2] = ':';
        clock[3] = (char)('0' + minutes / 10);
        clock[4] = (char)('0' + minutes % 10);
        clock[5] = 0;
        art_text(art_center(world_scene_era_name(s->scene), (FILE_INFO_LEFT + FILE_INFO_RIGHT) / 2),
                 top, world_scene_era_name(s->scene));
        art_text(FILE_INFO_LEFT, top + FILE_INFO_PITCH, "TIME");
        art_text_right(FILE_INFO_RIGHT, top + FILE_INFO_PITCH, clock);
        art_text_right(FILE_INFO_RIGHT, top + 2 * FILE_INFO_PITCH, "G");
        number_right(FILE_INFO_RIGHT - 2 * CT_UI_FONT_ADVANCE, top + 2 * FILE_INFO_PITCH, s->gold,
                     INK);
        art_text(FILE_INFO_LEFT, top + 3 * FILE_INFO_PITCH, "FILE");
        number_right(FILE_INFO_RIGHT, top + 3 * FILE_INFO_PITCH, slot + 1, INK);
    }
    for (i = 0; i < 3; i++) {
        /* Members fill the right panel's rows from the top; a full party of
           three is centred in it. Names and HP on the left, Lv and MP in a
           second column, each number ending on its column. */
        const CtSaveCharacter *pc = s->party + i;
        unsigned base = 177 + i * 16;
        int top, y, px;
        if (pc->id > 6) {
            continue;
        }
        top = FILE_SUMMARY_TOP +
              (FILE_SUMMARY_INSIDE -
               (2 * FILE_PARTY_PITCH + FILE_PARTY_SECOND_LINE + FILE_LINE_HEIGHT)) /
                  2 +
              (int)row++ * FILE_PARTY_PITCH;
        for (c = 0; c < 16; c++) {
            palette[base + c] = ct_menu_art.face_palettes[pc->id][c];
        }
        for (y = 0; y < 16; y++) {
            for (px = 0; px < 16; px++) {
                unsigned ink = ct_menu_art.faces[pc->id][y * 16 + px];
                if (ink) {
                    pixel(FILE_PARTY_FACE_X + px, top + y, (uint8_t)(base + ink));
                }
            }
        }
        art_text(FILE_PARTY_TEXT_X, top, pc->name);
        art_text(FILE_PARTY_LABEL_X, top, "Lv");
        number_right(FILE_PARTY_RIGHT, top, pc->level, INK);
        art_text(FILE_PARTY_TEXT_X, top + FILE_PARTY_SECOND_LINE, "HP");
        number_right(FILE_PARTY_HP_RIGHT, top + FILE_PARTY_SECOND_LINE, pc->hp, INK);
        art_text(FILE_PARTY_LABEL_X, top + FILE_PARTY_SECOND_LINE, "MP");
        number_right(FILE_PARTY_RIGHT, top + FILE_PARTY_SECOND_LINE, pc->mp, INK);
    }
    palette_dirty = 1;
}

/* The dialogue-style file panels retain the original pointing hand and saved themes. */
static void start_screen(WorldState *w)
{
    unsigned key = ART_START | w->name_cursor | ((unsigned)w->name_prompt << 3) |
                   (save_revision() << 12),
             slot;
    if (art_begin(key, start_overlay)) {
        unsigned plus = menu_plus_mask();
        file_palette_begin();
        if (w->name_prompt == 4) {
            file_window(1, 0, 28, 3, window_colour, 0);
            art_text(art_center("Choose a file for Arena.", 120), FILE_TITLE_Y,
                     "Choose a file for Arena.");
        } else if (w->name_prompt == 3) {
            file_window(1, 0, 28, 3, window_colour, 0);
            art_text(art_center("Choose a file for Extras.", 120), FILE_TITLE_Y,
                     "Choose a file for Extras.");
        } else if (w->name_prompt == 2 || (w->name_cursor == 4 && w->name_prompt)) {
            const char *prompt =
                w->name_prompt == 2 ? "Choose a file for New Game+." : "Could not load that file.";
            file_window(1, 0, 28, 3, window_colour, 0);
            art_text(art_center(prompt, 120), FILE_TITLE_Y, prompt);
        } else {
            unsigned count;
            const StartTab *tabs = start_tabs(&count);
            for (unsigned i = 0; i < count; ++i) {
                const StartTab *tab = tabs + i;
                int dim = w->name_cursor != tab->cursor;
                file_window(tab->tile, 0, tab->span, 3, window_colour, dim);
                art_text_colours(art_center(tab->label, tab->tile * 8 + tab->span * 4),
                                 FILE_TITLE_Y, tab->label, dim ? MUTED : INK,
                                 dim ? FILE_DIM_SHADOW : SHADOW);
            }
        }
        file_rows(w->name_cursor);
        if (w->name_cursor) {
            slot = w->name_cursor - 1;
            if (w->name_cursor == 4) {
                for (slot = 0; slot < CT_SAVE_SLOTS; slot++) {
                    if (plus & (1u << slot)) {
                        break;
                    }
                }
            } else if (w->name_cursor == CT_START_CURSOR_EXTRAS ||
                       w->name_cursor == CT_START_CURSOR_ARENA) {
                for (slot = 0; slot < CT_SAVE_SLOTS; slot++) {
                    if (save_available(slot)) {
                        break;
                    }
                }
            }
            file_summary(slot);
        } else {
            file_summary(CT_SAVE_SLOTS);
        }
    }
}

static void save_overlay(const WorldState *w)
{
    art_marker(FILE_SLOT_NUMBER_X,
               FILE_ROW_Y + FILE_ROW_TEXT_Y + (int)w->name_cursor * FILE_ROW_HEIGHT);
    buttons_overlay(w);
}

static void save_screen(WorldState *w)
{
    unsigned key = 0x600u | w->name_cursor | (unsigned)w->name_prompt << 3 | save_revision() << 12;
    if (art_begin(key, save_overlay)) {
        static const char *const prompts[] = {
            [CT_SAVE_PROMPT_OVERWRITE] = "Overwrite this file?",
            [CT_COMPLETION_LIST] = "Save completion data?",
            [CT_COMPLETION_CONFIRM] = "Add to this file?",
            [CT_COMPLETION_SAVED] = "Completion data saved.",
            [CT_COMPLETION_FAILED] = "Save failed.",
        };
        const char *message = w->name_prompt                         ? prompts[w->name_prompt]
                              : save_status() == CT_SAVE_OK          ? "Progress saved."
                              : save_status() == CT_SAVE_UNAVAILABLE ? "Cannot save here yet."
                              : save_status() == CT_SAVE_FAILED ? "Save failed. Please try again."
                                                                : 0;
        static const ButtonLabel overwrite[] = {{CT_BUTTON_A, "Yes"}, {CT_BUTTON_B, "No"}};
        static const ButtonLabel leave = {CT_BUTTON_B, "Back"};
        file_palette_begin();
        file_window(1, 0, 28, 3, window_colour, 0);
        buttons_begin(BUTTON_FILE_PALETTE);
        if (w->name_prompt == CT_SAVE_PROMPT_OVERWRITE ||
            w->name_prompt == CT_COMPLETION_CONFIRM) {
            art_text(FILE_INFO_LEFT, FILE_TITLE_Y, message);
            buttons_row(148, FIELD_TITLE_BUTTON_Y, overwrite, BUTTON_COUNT_OF(overwrite));
        } else {
            art_text(FILE_INFO_LEFT, FILE_TITLE_Y, message ? message : "Save");
            button_place(184, FIELD_TITLE_BUTTON_Y, &leave, INK);
        }
        file_rows(w->name_cursor + 1);
        file_summary(w->name_cursor);
    }
}

/* A stat an item would raise or lower: mint and rose. */
enum { SHOP_DOWN_COLOUR = 0x66DF, SHOP_UP_COLOUR = 0x4BD1 };

/* The MP a tech costs: a sky blue apart from all eight window designs. */
enum { MP_COST_COLOUR = 0x7F46 };

#include "render_field_menu.inc"
/* Settings: the original Config options that apply to this port, plus text
   speed. Left/Right change the highlighted option at once; the screen
   itself is drawn in the chosen window colour. */
static const char *const setting_names[CT_SETTING_COUNT] = {
    "Battle Mode",  "Battle Speed",  "Battle Messages", "Battle Gauge",  "Text Speed",
    "Portraits",    "Translation",   "Sound",           "Window Color",  "Battle Cursor",
    "Tech/Item Cursor", "Menu Cursor", "Tech/Item Info", "Enable 3D Bosses", "Auto-run"};
static const char *const setting_help[CT_SETTING_COUNT] = {"Wait pauses ATB in Tech/Item.",
                                                           "ATB fill speed. 1 is fastest.",
                                                           "How long battle messages stay.",
                                                           "Show ATB gauges in battle.",
                                                           "How fast dialogue text appears.",
                                                           "Show who speaks in dialogue.",
                                                           "Select which game script to use.",
                                                           "Stereo or mono sound.",
                                                           "Style of every window.",
                                                           "Remember each member's command.",
                                                           "Remember each Tech/Item choice.",
                                                           "Remember the menu cursor.",
                                                           "Describe Techs and Items in battle.",
                                                           "Key boss fights are in pseudo-3D.",
                                                           "Run by default. Hold B to walk."};

/* Twelve visible options retain a nine-pixel line pitch; later rows scroll in. */
enum { SETTINGS_ROWS = 12, SETTINGS_PITCH = 9, SETTINGS_TOP = 26, SETTINGS_NAME_X = 23 };

static unsigned settings_first(const WorldState *w)
{
    return w->name_cursor < SETTINGS_ROWS ? 0 : w->name_cursor + 1 - SETTINGS_ROWS;
}

static void settings_overlay(const WorldState *w)
{
    unsigned i = w->name_cursor < CT_SETTING_COUNT ? w->name_cursor : 0;
    art_marker(SETTINGS_NAME_X, SETTINGS_TOP + (int)(i - settings_first(w)) * SETTINGS_PITCH);
    list_scroll_bar(SETTINGS_TOP - 1, SETTINGS_ROWS * SETTINGS_PITCH - 2, settings_first(w),
                    SETTINGS_ROWS, CT_SETTING_COUNT);
    field_footer_line(setting_help[i]);
}

static void settings_screen(WorldState *w)
{
    static uint32_t shown = 0xffffffffu;
    const uint8_t *system = w->events.system;
    uint32_t now = system[SAVED_BATTLE_OPTIONS] | (uint32_t)system[SAVED_SCREEN_OPTIONS] << 8 |
                   (uint32_t)system[SAVED_GAUGE_OPTIONS] << 16 | settings_first(w) << 24;
    if (now != shown) {
        art_built = ART_NONE;
        shown = now;
    }
    if (art_begin(ART_SETTINGS, settings_overlay)) {
        static const char *const words[CT_SETTING_COUNT][4] = {
            {"Active", "Wait"},
            {0},
            {0},
            {"On", "Off"},
            {"Slow", "Normal", "Fast", "Instant"},
            {"On", "Off"},
            {"DS", "SNES"},
            {"Stereo", "Mono"},
            {0},
            {"Off", "On"},
            {"Off", "On"},
            {"Off", "On"},
            {"Off", "On"},
            {"On", "Off"},
            {"Off", "On"}};
        unsigned i, k;
        port_windows(ct_settings_windows, PORT_WINDOW_COUNT(ct_settings_windows), 0);
        art_text(16, 6, "Settings");
        for (i = settings_first(w); i < CT_SETTING_COUNT && i < settings_first(w) + SETTINGS_ROWS;
             i++) {
            int y = SETTINGS_TOP + (int)(i - settings_first(w)) * SETTINGS_PITCH;
            unsigned value = settings_get(system, i);
            art_text(SETTINGS_NAME_X, y, setting_names[i]);
            if (words[i][0]) {
                art_text(136, y, words[i][value]);
            } else {
                for (k = 0; k < 8; k++) {
                    char digit[2] = {(char)('1' + k), 0};
                    if (k == value) {
                        art_text(136 + (int)k * 11, y, digit);
                    } else {
                        art_text_colours(136 + (int)k * 11, y, digit, MUTED, SHADOW);
                    }
                }
            }
        }
    }
}

#include "render_extras.inc"

/* Map pages keep the scene's palette below 240: the world pictures use
   indices up to 82 and the area map 1..22. Their windows take the Load/Save
   windows' fitted 32-colour theme in MAP_WINDOW_PALETTE..+31, and the era
   map's dot its three greys just above. */
enum {
    MAP_WINDOW_PALETTE = 200,
    MAP_WINDOW_PALETTE_END = MAP_WINDOW_PALETTE + CT_FILE_WINDOW_COLOURS
};

typedef char MapWindowPaletteFits[MAP_WINDOW_PALETTE_END + 3 <= NAVY ? 1 : -1];

/* The era map's position dot, as the SNES draws it: six pixels square, a
   white centre in light and mid grey rings with dark corners. It blinks,
   16 frames shown and 16 hidden (SNES oracle, 600 A.D. era map). The page
   overlay draws it on the shown VRAM page after each copy, so the cached
   picture never holds it. */
enum {
    MAP_DOT_SIZE = 6,
    MAP_DOT_BLINK_FRAMES = 16,
    MAP_DOT_DARK = MAP_WINDOW_PALETTE_END,
    MAP_DOT_GREY,
    MAP_DOT_LIGHT
};

static const char map_dot_rows[MAP_DOT_SIZE][MAP_DOT_SIZE + 1] = {"#----#", "--++--", "-+oo+-",
                                                                  "-+oo+-", "--++--", "#----#"};
static int map_dot_x, map_dot_y;
static unsigned map_dot_frames;

static void map_dot_palette(void)
{
    palette[MAP_DOT_DARK] = 0x1084;
    palette[MAP_DOT_GREY] = 0x318c;
    palette[MAP_DOT_LIGHT] = 0x5ad6;
    palette_dirty = 1;
}

static void map_dot_overlay(const WorldState *w)
{
    int r, c;
    buttons_overlay(w);
    if ((map_dot_frames++ / MAP_DOT_BLINK_FRAMES) & 1) {
        return;
    }
    for (r = 0; r < MAP_DOT_SIZE; r++) {
        for (c = 0; c < MAP_DOT_SIZE; c++) {
            char shade = map_dot_rows[r][c];
            int x = map_dot_x - MAP_DOT_SIZE / 2 + c, y = map_dot_y - MAP_DOT_SIZE / 2 + r;
            if (x < 0 || x >= 240 || y < MAP_TOP || y >= 160) {
                continue;
            }
            pixel(x, y,
                  (uint8_t)(shade == '#'   ? MAP_DOT_DARK
                            : shade == '-' ? MAP_DOT_GREY
                            : shade == '+' ? MAP_DOT_LIGHT
                                           : INK));
        }
    }
}

static void scene_palette_load(const WorldState *w);

/* The window's transparent corners show SHADOW, the page's backing colour. */
static void map_window(unsigned index)
{
    const CtFileWindowTheme *theme = &ct_file_window_themes[window_colour];
    const CtPortWindow *window = &ct_map_windows[index];
    uint8_t inks[ART_RAMP + CT_PORT_WINDOW_INKS];
    unsigned ink;
    platform_copy16(theme->colours, palette + MAP_WINDOW_PALETTE, CT_FILE_WINDOW_COLOURS);
    palette_dirty = 1;
    inks[0] = SHADOW;
    for (ink = 0; ink < CT_PORT_WINDOW_INKS; ink++) {
        inks[ART_RAMP + ink] = (uint8_t)(MAP_WINDOW_PALETTE + theme->inks[ink]);
    }
    port_window_remap(window, window->x, window->y, window_colour, inks);
}

/* The title band of both Select maps: the place, centred. */
static void map_label(const char *s)
{
    enum { TEXT_Y = 4, CENTER = 120 };

    map_window(0);
    art_text(art_center(s, CENTER), TEXT_Y, s);
}

/* A place with no map shows the field's controls. */
static void map_controls(const char *place)
{
    enum { LEFT_X = 44, RIGHT_X = 132, PLACE_Y = 46, FIRST_Y = 64, PITCH = 20 };

    static const ButtonLabel field[] = {
        {CT_BUTTON_A, "Talk"},
        {CT_BUTTON_B, "Run"},
        {CT_BUTTON_START, "Menu"},
        {CT_BUTTON_SELECT, "Map"},
    };
    art_text(art_center(place, 120), PLACE_Y, place);
    buttons_begin(BUTTON_MAP_PALETTE);
    for (unsigned i = 0; i < BUTTON_COUNT_OF(field); i++) {
        button_place(i & 1 ? RIGHT_X : LEFT_X, FIRST_Y + (int)(i / 2) * PITCH, field + i, INK);
    }
}

/* A solid arrow, centred on x with its top at y: there is more that way. */
static void more_arrow(int x, int y, int up)
{
    enum { HEIGHT = 4 };

    for (int row = 0; row < HEIGHT; ++row) {
        int half = up ? row : HEIGHT - 1 - row;
        rect(x - half - 1, y + row, 2 * half + 3, 1, SHADOW);
        rect(x - half, y + row, 2 * half + 1, 1, INK);
    }
}

#include "render_arena.inc"

/* One row of a cell's pixels: BG1's over BG2's unless BG2's alone are in front. */
static inline __attribute__((always_inline)) uint8_t *
world_map_cell(uint8_t *out, const uint8_t *front, const uint8_t *back, unsigned count)
{
    while (count--) {
        unsigned near = *front++;
        unsigned far = *back++;
        if (!near || (far >= CT_WORLD_MAP_FRONT && near < CT_WORLD_MAP_FRONT)) {
            near = far;
        }
        *out++ = (uint8_t)(near & (CT_WORLD_MAP_FRONT - 1));
    }
    return out;
}

/* The overworld's Select picture below the title, from its row top_row down.
   C2:63DF-653C draws it from the live maps, so the bridges, castles and ruins
   an era's script has placed or taken away show as they stand. The whole map
   is 240x160: five pixels span two cells, the last two of them in the second. */
static __attribute__((noinline, optimize("O2"))) void world_map_picture(const WorldState *w,
                                                                        unsigned top_row)
{
    enum { MAP_WIDTH = 96, PLACES = CT_WORLD_MAP_PLACES, SECOND_CELL = 3 };

    const uint8_t (*front)[CT_WORLD_MAP_PIXELS] = ct_world_map_pixels[w->era][0];
    const uint8_t (*back)[CT_WORLD_MAP_PIXELS] = ct_world_map_pixels[w->era][1];
    uint8_t *out = framebuffer + MAP_TOP * 240;

    for (unsigned y = top_row; y < top_row + 160 - MAP_TOP; ++y) {
        unsigned place = y % PLACES;
        unsigned row = y / PLACES * 2 + (place >= SECOND_CELL);
        const uint16_t *near = w->tile_map[0] + row * MAP_WIDTH;
        const uint16_t *far = w->tile_map[1] + row * MAP_WIDTH;
        const uint16_t *end = near + MAP_WIDTH;
        unsigned at = place * PLACES;

        for (; near < end; near += 2, far += 2) {
            out = world_map_cell(out, front[near[0]] + at, back[far[0]] + at, SECOND_CELL);
            out = world_map_cell(out, front[near[1]] + at + SECOND_CELL,
                                 back[far[1]] + at + SECOND_CELL, PLACES - SECOND_CELL);
        }
    }
}

/* Buildings such as the Keep and its ruined counterpart are world OBJs rather
   than map cells. Their scenery palettes are rows 0-3; party miniatures use 4-6.
   Sample those pieces at the same 5/32 scale as the live background maps. */
static void world_map_scenery_piece(const WorldState *w, int x, int y, unsigned word, unsigned row,
                                    unsigned span, unsigned lift)
{
    enum { SCALE_NUMERATOR = 5, SCALE_DENOMINATOR = 32, FIRST_COLOUR = 128 };

    int left = (x * SCALE_NUMERATOR + SCALE_DENOMINATOR - 1) / SCALE_DENOMINATOR;
    int top = (y * SCALE_NUMERATOR + SCALE_DENOMINATOR - 1) / SCALE_DENOMINATOR;
    int right = ((x + (int)span) * SCALE_NUMERATOR + SCALE_DENOMINATOR - 1) / SCALE_DENOMINATOR;
    int bottom = ((y + (int)span) * SCALE_NUMERATOR + SCALE_DENOMINATOR - 1) / SCALE_DENOMINATOR;

    for (int map_y = top; map_y < bottom; ++map_y) {
        int screen_y = map_y + MAP_TOP - (int)lift;
        if (screen_y < MAP_TOP || screen_y >= CTA_SCREEN_H) {
            continue;
        }
        unsigned source_y = (unsigned)(map_y * SCALE_DENOMINATOR / SCALE_NUMERATOR - y);
        source_y = word & 0x8000 ? span - 1 - source_y : source_y;
        for (int map_x = left; map_x < right; ++map_x) {
            if (map_x < 0 || map_x >= CTA_SCREEN_W) {
                continue;
            }
            unsigned source_x = (unsigned)(map_x * SCALE_DENOMINATOR / SCALE_NUMERATOR - x);
            source_x = word & 0x4000 ? span - 1 - source_x : source_x;
            unsigned base = word & 511u;
            unsigned tile =
                ((base & ~15u) + (source_y / 8) * 16 + ((base + source_x / 8) & 15u)) & 511u;
            const uint32_t *pixels = world_ambient_object_word(&w->ambient, tile * 8);
            unsigned colour = pixels[source_y & 7] >> ((source_x & 7) * 4) & 15;
            if (colour) {
                framebuffer[screen_y * CTA_SCREEN_W + map_x] =
                    (uint8_t)(FIRST_COLOUR + row * 16 + colour);
            }
        }
    }
}

static void world_map_scenery(const WorldState *w, unsigned lift)
{
    enum { FIRST_COLOUR = 128, SCENERY_ROWS = 4, SOURCE_OBJ_ROW = 8, PIECE_BYTES = 4 };

    memcpy(palette + FIRST_COLOUR, w->ambient.block.palette_staging[SOURCE_OBJ_ROW],
           SCENERY_ROWS * 32);
    for (unsigned i = w->ambient.sprite_count; i; --i) {
        const WorldAmbientSprite *sprite = w->ambient.sprites + i - 1;
        unsigned offset = (unsigned)sprite->descriptor - 0xE000u;
        if ((sprite->attr & 0xF0) != 0xA0 || offset >= sizeof(ct_world_anim_bank)) {
            continue;
        }
        const uint8_t *pieces = ct_world_anim_bank + offset;
        unsigned count = *pieces++;
        if (offset + 1 + count * PIECE_BYTES > sizeof(ct_world_anim_bank)) {
            continue;
        }
        for (unsigned piece = 0; piece < count; ++piece) {
            const uint8_t *record = pieces + piece * PIECE_BYTES;
            unsigned word =
                (record[2] | (unsigned)record[3] << 8) + (sprite->tile_offset & 0x3FFFu);
            unsigned row = ((sprite->attr >> 1) & 7) | ((word >> 9) & 7);
            if (row < SCENERY_ROWS) {
                world_map_scenery_piece(w, sprite->x + (int8_t)record[0],
                                        sprite->y + (int8_t)record[1], word, row,
                                        sprite->tile_offset & 0x4000 ? 32 : 16, lift);
            }
        }
    }
}

static void menu(WorldState *w)
{
    if (w->menu == CT_ARENA_SCREEN) {
        if (w->events.special_arg == CT_ARENA_MATCH_MENU) {
            arena_match_screen(w);
        } else if (w->events.special_arg == CT_ARENA_WIRELESS_MENU) {
            arena_wireless_screen(w);
        } else {
            arena_screen(w);
        }
        last_menu = CT_ARENA_SCREEN;
        return;
    }
    if (w->menu == 11) {
        render_extras(&g_extras);
        last_menu = 11;
        return;
    }
    if (w->menu == 7) {
        save_screen(w);
        last_menu = 7;
        return;
    }
    if (w->menu == 6) {
        start_screen(w);
        last_menu = 6;
        return;
    }
    if (w->menu == 5) {
        battle_screen(w);
        last_menu = 5;
        return;
    }
    if (w->menu == 1) {
        field_menu(w);
        last_menu = 1;
        return;
    }
    if (w->menu == 8) {
        settings_screen(w);
        last_menu = 8;
        return;
    }
    if (w->menu == 2 && w->scene->world_map && w->ambient.active) {
        art_overlay = map_dot_overlay;
    }
    if (w->menu == 2 && !w->scene->world_map && w->collision_tiles) {
        art_overlay = area_map_overlay;
    }
    if (w->menu == 2 && !art_overlay) {
        art_overlay = buttons_overlay;
    }
    char line[NAME_LETTER_LINE_BYTES];
    const char *place = name_letters_text(w->events.names, world_place_name(w), line);
    if (last_menu != w->menu || last_scene != w->scene->id) {
        framebuffer = (uint8_t *)menu_cache;
        if (w->menu == 2 && w->scene->world_map && w->ambient.active) {
            int x, y;
            unsigned lift = w->era < 8 ? ct_world_map_lift[w->era] : MAP_LIFT;
            scene_palette_load(w);
            /* The world's picture is as tall as the screen, so rows of open
               water stay behind the title (ct_world_map_lift), leaving its
               lowest land on screen. */
            world_map_picture(w, lift);
            world_map_scenery(w, lift);
            y = (w->player.y - w->scene->y) * 160 / w->scene->height + MAP_TOP - (int)lift;
            rect(0, 0, 240, MAP_TOP, SHADOW);
            x = (w->player.x - w->scene->x) * 240 / w->scene->width;
            map_dot_x = x;
            map_dot_y = y;
            map_dot_frames = 0;
            map_dot_palette();
            map_label(place);
        } else if (w->menu == 2 && !w->scene->world_map && w->collision_tiles) {
            scene_palette_load(w);
            area_map_draw(w);
            rect(0, 0, 240, MAP_TOP, SHADOW);
            map_label(place);
        } else {
            rect(0, 0, 240, 160, SHADOW);
            map_window(1);
            map_controls(place);
        }
        last_menu = w->menu;
        last_scene = w->scene->id;
    }
}

/* Native name entry temporarily borrows a BG tile span and the old window's
   low OBJ tiles. Actor tiles, compositing caches and source maps stay live.
   The existing bitmap cache is the complete field backup while this modal
   screen owns the display. Its map portion can also receive resume patches
   before the queued VBlank restore consumes it. */
enum {
    NAMING_OBJ_BACKUP = CT_NAMING_BG_BYTES / 4,
    NAMING_MAP_BACKUP = (CT_NAMING_BG_BYTES + CT_NAMING_OBJ_BYTES) / 4,
    /* The portrait has the 32 colours from entry 1 to the first of row 2. */
    NAMING_HAND_PALETTE = 3,
    NAMING_TEXT_PALETTE = 4
};

typedef char NamingBackupFits[(CT_NAMING_BG_BYTES + CT_NAMING_OBJ_BYTES + CT_NAMING_MAP_BYTES <=
                               sizeof(menu_cache))
                                  ? 1
                                  : -1];
static const CtOpeningScene *naming_saved_scene;
static unsigned naming_saved_words, naming_shown = UINT32_MAX;

static void naming_discard(void)
{
    naming_saved_scene = 0;
    naming_saved_words = 0;
    naming_shown = UINT32_MAX;
    resume_screens = 0;
}

static void naming_obj(unsigned *count, int x, int y, unsigned shape, unsigned size, unsigned tile,
                       unsigned pal, unsigned vflip)
{
    uint16_t *entry = oam_sorted + (*count)++ * 4;
    entry[0] = (uint16_t)((y & 255) | (shape << 14));
    entry[1] = (uint16_t)((x & 511) | (size << 14) | (vflip ? 0x2000u : 0));
    entry[2] = (uint16_t)(tile | (pal << 12));
    entry[3] = 0;
}

static __attribute__((noinline)) void naming_native(WorldState *w)
{
    field_rgb_loaded = 0;
    const CtNamingBackground *background = ct_naming_backgrounds + window_colour;
    const char *name = w->events.names[w->events.special_arg & 7];
    unsigned cid = w->events.special_arg & 7, length = (unsigned)strlen(name), count = 0, i;
    unsigned slot = !w->name_editing ? 0 : length < EVENT_NAME_MAX ? length : EVENT_NAME_MAX - 1;
    unsigned key = window_colour | ((unsigned)!!w->name_prompt << 3) | (cid << 4);
    unsigned words = (unsigned)background->tile_count * 16;
    int x = NAME_X + (int)slot * CT_UI_FONT_ADVANCE - 5;
    if (vram_mode != VRAM_NAMING) {
        naming_discard();
        if (vram_mode == VRAM_TILES && loaded == w->scene) {
            naming_saved_scene = loaded;
            naming_saved_words = words;
            platform_copy32((const void *)0x06000000u, menu_cache, words);
            platform_copy32((const void *)OBJ_TILES, menu_cache + NAMING_OBJ_BACKUP,
                            CT_NAMING_OBJ_BYTES / 4);
            platform_copy32((const void *)BG_SCREEN(0), menu_cache + NAMING_MAP_BACKUP,
                            CT_NAMING_MAP_BYTES / 4);
        }
        vram_mode = VRAM_NAMING;
    }
    if (naming_saved_scene && words > naming_saved_words) {
        /* A debug/config-driven design change may grow the borrowed span.
           The tail has not been touched yet and still holds the field. */
        platform_copy32((const void *)(0x06000000u + naming_saved_words * 4),
                        menu_cache + naming_saved_words, words - naming_saved_words);
        naming_saved_words = words;
    }
    if (naming_shown != key) {
        platform_queue_copy(background->tiles, (volatile void *)0x06000000u, words);
        platform_queue_copy(background->maps[!!w->name_prompt], BG_SCREEN(0), 512);
        platform_queue_copy(ct_naming_bg_palettes[window_colour], (volatile void *)0x05000000u,
                            128);
        platform_queue_copy(ct_menu_art.portraits[cid], OBJ_TILES,
                            CT_MENU_PORTRAIT_TILES * 16);
        platform_queue_copy(ct_naming_icons[0], OBJ_TILES + CT_NAMING_HAND_TILE * 32, 32);
        platform_queue_copy(ct_naming_icons[1], OBJ_TILES + CT_NAMING_ARROW_TILE * 32, 32);
        platform_queue_copy(ct_naming_underline, OBJ_TILES + NAME_UNDERLINE_TILE * 32, 8);
        platform_queue_copy(ct_menu_art.portrait_palettes[cid], OBJ_PALETTE,
                            CT_MENU_PORTRAIT_PALETTE / 2);
        platform_queue_copy(ct_naming_obj_palettes[0], OBJ_PALETTE + NAMING_HAND_PALETTE * 16, 8);
        platform_queue_copy(ct_naming_obj_palettes[1], OBJ_PALETTE + NAMING_TEXT_PALETTE * 16, 8);
        naming_shown = key;
    }
    if (!w->name_prompt) {
        int key_x = NAME_GRID_X + (int)(w->name_cursor % 10) * NAME_PITCH_X;
        int key_y = NAME_GRID_Y + (int)(w->name_cursor / 10) * NAME_PITCH_Y;
        naming_obj(&count, key_x - NAME_HAND_LEFT, key_y - NAME_HAND_ABOVE, 0, 1,
                   CT_NAMING_HAND_TILE, NAMING_HAND_PALETTE, 0);
    }
    naming_obj(&count, x, NAME_Y - NAME_ARROW_ABOVE, 0, 1, CT_NAMING_ARROW_TILE,
               NAMING_HAND_PALETTE, 1);
    naming_obj(&count, x, NAME_Y + NAME_ARROW_BELOW, 0, 1, CT_NAMING_ARROW_TILE,
               NAMING_HAND_PALETTE, 0);
    for (i = 0; i < length && i < EVENT_NAME_MAX; i++) {
        unsigned c = (unsigned char)name[i], tile = CT_NAMING_GLYPH_TILE + i * 2;
        if (c < 32 || c > 127) {
            c = '?';
        }
        platform_queue_copy(ct_naming_glyphs[c - 32], OBJ_TILES + tile * 32, 16);
        naming_obj(&count, NAME_X + (int)i * CT_UI_FONT_ADVANCE, NAME_Y, 2, 0, tile,
                   NAMING_TEXT_PALETTE, 0);
    }
    for (; i < EVENT_NAME_MAX; i++) {
        naming_obj(&count, NAME_X + (int)i * CT_UI_FONT_ADVANCE, NAME_UNDERLINE_Y, 0, 0,
                   NAME_UNDERLINE_TILE, NAMING_TEXT_PALETTE, 0);
    }
    unsigned portrait = count;
    naming_obj(&count, NAME_PORTRAIT_X, 4, 0, 2, 0, 0, 0);
    naming_obj(&count, NAME_PORTRAIT_X + 32, 4, 2, 2, 32, 0, 0);
    naming_obj(&count, NAME_PORTRAIT_X, 36, 1, 2, 48, 0, 0);
    naming_obj(&count, NAME_PORTRAIT_X + 32, 36, 0, 1, 64, 0, 0);
    for (; portrait < count; portrait++) {
        oam_sorted[portrait * 4] |= OBJ_256_COLOURS;
    }
    for (i = count; i < OAM_LIMIT; i++) {
        oam_sorted[i * 4] = 0x0200;
    }
    platform_queue_copy(oam_sorted, (volatile void *)0x07000000u, sizeof(oam_sorted) / 4);
    g_video.dispcnt = 0x1140;  /* Mode0, BG0, 1D OBJs */
    g_video.bgcnt[0] = 0x1c81; /*8bpp char0, screen28, below the UI OBJs */
    for (i = 0; i < 4; i++) {
        if (i) {
            g_video.bgcnt[i] = 0;
        }
        g_video.scroll[i][0] = g_video.scroll[i][1] = 0;
    }
    g_video.bldcnt = g_video.bldalpha = g_video.bldy = 0;
    g_video.win0h = 0;
    g_video.affine_window = 0;
    g_video.raster = g_video.raster_lines = 0;
    g_video.raster_width = 0;
    g_render_profile[4] = count;
    g_debug[16] = 0;
    last_menu = 3;
}

static __attribute__((noinline)) void naming_leave(const WorldState *w)
{
    if (naming_saved_scene == w->scene && !w->events.special_active && !w->menu &&
        !w->warp_active && !w->frontier_scene) {
        platform_queue_copy(menu_cache, (volatile void *)0x06000000u, naming_saved_words);
        platform_queue_copy(menu_cache + NAMING_OBJ_BACKUP, OBJ_TILES, CT_NAMING_OBJ_BYTES / 4);
        resume_screens = (volatile uint16_t *)(menu_cache + NAMING_MAP_BACKUP);
        platform_queue_copy((const void *)resume_screens, BG_SCREEN(0), CT_NAMING_MAP_BYTES / 4);
        /* The new dialogue window is drawn into the other OBJ half, so the
           low-span VBlank restore cannot erase its just-prepared pixels. */
        window_kind = WINDOW_NONE;
        window_page = 0;
        palette_dirty = 1;
        vram_mode = VRAM_TILES;
    } else {
        loaded = 0;
        vram_mode = VRAM_NONE;
        resume_screens = 0;
    }
    naming_saved_scene = 0;
    naming_saved_words = 0;
    naming_shown = UINT32_MAX;
}

/* The shop keeps the SNES panel arrangement on the smaller LCD. The same
   cartridge tiles and dialogue gradient use the player's selected design. Native OBJ rasters are
   blitted only into this full-screen menu, never copied into scarce field work RAM. */
enum {
    SHOP_PARTY_PALETTE = 177,
    SHOP_PANEL_Y = 104,
    SHOP_PARTY_FEET = 151,
    SHOP_ROW_Y = 29,
    SHOP_ROW_PITCH = 9,
    SHOP_TAB_PALETTE = BUTTON_PAGE_PALETTE,
    /* The bar of item types fades in its own colours, a portrait's on other pages. */
    SHOP_BAR_PALETTE = ART_PORTRAIT - 1,
    SHOP_DOWN = 246,
    SHOP_UP = 247,
    /* The rows the overlay draws on: the banner, and the party panel's inside. */
    SHOP_BANNER_ROWS = 24,
    SHOP_PARTY_TOP = SHOP_PANEL_Y + 3,
    SHOP_PARTY_BOTTOM = 158
};

static unsigned shop_clock, shop_item;
/* The cached picture's revision, and the one each VRAM page holds; 0 is none. */
static unsigned shop_revision, shop_page_revision[2];
static uint8_t shop_equippable[3];
static uint32_t shop_anim_started[3];

static void shop_icon(unsigned code, int x, int y, uint8_t ink)
{
    unsigned row, col;
    if (code < 0x20 || code > 0x2F) {
        return;
    }
    for (row = 0; row < 8; row++) {
        for (col = 0; col < 8; col++) {
            unsigned p = ct_shop_icons[code - 0x20][row * 8 + col];
            if (!p) {
                continue;
            }
            /* A window canvas holds palette slots, not menu inks (pixel writes
               colour-239): draw the icon in the text's own body and shadow so it
               is white like the name beside it. Colour 1 is the outline. */
            if (surface_window) {
                pixel(x + (int)col, y + (int)row,
                      (uint8_t)(239 + (p == 1 ? TEXT_SHADOW : window_ink)));
            } else {
                pixel(x + (int)col, y + (int)row, p == 1 ? SHADOW : p == 2 ? MUTED : ink);
            }
        }
    }
}

static const CtShopSpriteFrame *shop_party_frame(unsigned character, int animate, unsigned elapsed)
{
    const CtShopSpriteAnim *a = &ct_shop_party_anims[character][animate != 0];
    unsigned i, total = 0, tick;
    for (i = 0; i < a->count; i++) {
        total += a->durations[i];
    }
    tick = total ? elapsed % total : 0;
    for (i = 0; i < a->count; i++) {
        if (tick < a->durations[i]) {
            return a->frames[i];
        }
        tick -= a->durations[i];
    }
    return 0;
}

/* Rows from `top` to before `bottom` are drawn. With a `drop`, a leaping figure,
   the rows above its frame's empty ones, is drawn that much lower and without
   the shadow below it. */
static __attribute__((noinline)) void shop_party_sprite(const CtShopSpriteFrame *frame, int x,
                                                        int feet, unsigned base, int top,
                                                        int bottom, int drop)
{
    const uint32_t *source;
    unsigned row, width;
    uint32_t colour = (uint32_t)base * 0x01010101u;
    int leaps;
    if (!frame) {
        return;
    }
    leaps = drop && frame->air;
    x += frame->x;
    feet += frame->y;
    width = frame->width / 4;
    source = frame->pixels;
    /* Mode4 already uses8bpp. Crops are four-pixel-aligned in ROM, so four
       pixels need one masked32bit write, with no per-pixel generic surface
       test, nibble decode, interworking call or VRAM halfword read. The
       high-bit trick expands each nonzero local colour's mask to one byte. */
    for (row = 0; row < frame->height; row++, feet++, source += width) {
        unsigned col;
        int at = leaps ? feet + drop : feet;
        volatile uint32_t *dest = (volatile uint32_t *)(framebuffer + at * 240 + x);
        if (leaps && row >= frame->air) {
            break;
        }
        if (at < top || at >= bottom) {
            continue;
        }
        for (col = 0; col < width; col++) {
            uint32_t pixels = source[col];
            if (pixels) {
                uint32_t high = (pixels + 0x7F7F7F7Fu) & 0x80808080u;
                uint32_t mask = high | (high - (high >> 7));
                dest[col] = (dest[col] & ~mask) | ((pixels + colour) & mask);
            }
        }
    }
}

/* Whether the top panel shows the marked item in place of the types. */
static int shop_describes(const WorldState *w)
{
    return shop_item && !w->shop_bar;
}

/* L or R beside the item types. A fading button leaves its shadow behind. */
static void shop_bar_button(const WorldState *w, unsigned button, int x)
{
    enum { Y = FIELD_TITLE_BUTTON_Y };

    if (w->shop_bar < SHOP_BAR_FADE_FRAMES) {
        button_picture(button, x, Y - button_lift(button), SHOP_BAR_PALETTE);
    } else {
        button_draw(button, x, Y, SHOP_BAR_PALETTE);
    }
}

/* Whether the Arena's shop shows the stable's monster in place of its stock. */
static int shop_shows_monster(const WorldState *w)
{
    return world_shop_in_arena(w) && w->shop_page == SHOP_PAGE_MONSTER;
}

/* The names of the Arena shop's pages between L and R, the open one white. */
static void shop_page_names(const WorldState *w)
{
    enum { STOCK_CENTER = 76, MONSTER_CENTER = 164, NAME_Y = 8 };

    static const char stock[] = "Shop", monster[] = "Monster";
    int shows_monster = shop_shows_monster(w);

    text(art_center(stock, STOCK_CENTER), NAME_Y, stock, shows_monster ? MUTED : INK);
    text(art_center(monster, MONSTER_CENTER), NAME_Y, monster, shows_monster ? INK : MUTED);
}

/* The monster's class and its element's picture, centred together under it by
   their visible pixels: the pictures leave different margins in their squares. */
static void shop_monster_class(const CtArenaSpecies *monster, const char *class)
{
    enum { CENTER = 44, CLASS_Y = 138, ICON_Y = 133, GAP = 5, SIZE = CT_MENU_ICON_SIZE };

    int left = SIZE, right = 0;
    int class_width = (int)strlen(class) * CT_UI_FONT_ADVANCE - 1;

    if (monster->affinity < CT_ARENA_ELEMENTS) {
        const uint8_t *picture = ct_element_icons[arena_element_picture(monster)];
        for (int i = 0; i < SIZE * SIZE; ++i) {
            if (picture[i]) {
                left = i % SIZE < left ? i % SIZE : left;
                right = i % SIZE >= right ? i % SIZE + 1 : right;
            }
        }
    }
    int width = right ? class_width + GAP + right - left : class_width;
    int x = CENTER - width / 2;

    art_text(x, CLASS_Y, class);
    arena_element_icon(monster, x + class_width + GAP - left, ICON_Y);
}

/* The monster page: the class and element under the monster, its name over its stats. */
static void shop_monster_page(const uint8_t *system)
{
    enum {
        LEFT = 98,
        RIGHT = 228,
        NAME_Y = 34,
        STAT_Y = 50,
        PITCH = 11,
        MESSAGE_CENTER = (LEFT + RIGHT) / 2,
        MESSAGE_Y = 88
    };

    const CtArenaSpecies *monster = arena_species(system);

    for (unsigned i = 0; i < PORT_WINDOW_COUNT(ct_arena_shop_windows); ++i) {
        port_window(&ct_arena_shop_windows[i], 0);
    }
    if (!monster->name) {
        art_text(art_center("You have", MESSAGE_CENTER), MESSAGE_Y, "You have");
        art_text(art_center("no monster.", MESSAGE_CENTER), MESSAGE_Y + PITCH, "no monster.");
        return;
    }
    shop_monster_class(monster, arena_classes[arena_class(system)]);
    art_text_colours(LEFT, NAME_Y, monster->name, FIELD_HEADING, SHADOW);
    if (arena_away(system)) {
        art_text(art_center("It is away", MESSAGE_CENTER), MESSAGE_Y, "It is away");
        art_text(art_center("in training.", MESSAGE_CENTER), MESSAGE_Y + PITCH, "in training.");
        return;
    }
    for (unsigned stat = 0; stat < CT_ARENA_STATS; ++stat) {
        int y = STAT_Y + (int)stat * PITCH;

        art_text(LEFT, y, arena_stat_names[stat]);
        number_right(RIGHT, y, arena_stat(system, stat), INK);
    }
}

/* L and R beside the Arena shop's pages, and the resting monster on its own. */
static void shop_arena_overlay(const WorldState *w)
{
    enum { L_X = 8, R_X = 216, MONSTER_X = 44, MONSTER_Y = 80 };

    button_draw(CT_BUTTON_L, L_X, FIELD_TITLE_BUTTON_Y, SHOP_TAB_PALETTE);
    button_draw(CT_BUTTON_R, R_X, FIELD_TITLE_BUTTON_Y, SHOP_TAB_PALETTE);
    if (shop_shows_monster(w)) {
        arena_resting_monster(w->events.system, MONSTER_X, MONSTER_Y, shop_clock);
    } else {
        arena_objects_begin();
        arena_objects_end();
    }
    ++shop_clock;
}

static void shop_overlay(const WorldState *w)
{
    enum {
        SHOP_L_X = 8,
        SHOP_R_X = 216
    };

    unsigned i;

    if (world_shop_in_arena(w)) {
        shop_arena_overlay(w);
        return;
    }
    if (w->shop_bar) {
        shop_bar_button(w, CT_BUTTON_L, SHOP_L_X);
        shop_bar_button(w, CT_BUTTON_R, SHOP_R_X);
    }
    /* C2:DD7C: equippable members play ordinary animation0B facing down;
       the other members stand still. Copying sheets for previews keeps
       purchases from silently equipping an item. */
    for (i = 0; i < 3; i++) {
        unsigned cid = w->events.system[SAVED_PARTY + i];
        if (cid > 6) {
            continue;
        }
        shop_party_sprite(
            shop_party_frame(cid, shop_equippable[i], shop_clock - shop_anim_started[i]),
            17 + (int)i * 80, SHOP_PARTY_FEET, SHOP_PARTY_PALETTE + i * 16, SHOP_PARTY_TOP,
            SHOP_PARTY_BOTTOM, 0);
    }
    ++shop_clock;
}

/* Bring a page in VRAM up to date with the cached picture. A page that already
   holds this revision only needs the rows the overlay draws on. */
static void shop_copy_page(uint8_t *page)
{
    enum { WIDTH = 240, HEIGHT = 160 };

    unsigned *held = &shop_page_revision[page != (uint8_t *)0x06000000u];
    const uint8_t *cache = (const uint8_t *)menu_cache;

    if (*held != shop_revision) {
        *held = shop_revision;
        platform_copy32(cache, page, WIDTH * HEIGHT / 4);
        return;
    }
    platform_copy32(cache, page, WIDTH * SHOP_BANNER_ROWS / 4);
    platform_copy32(cache + WIDTH * SHOP_PARTY_TOP, page + WIDTH * SHOP_PARTY_TOP,
                    WIDTH * (SHOP_PARTY_BOTTOM - SHOP_PARTY_TOP) / 4);
}

enum {
    SHOP_TOP_PANEL = 0,
    SHOP_MODE_PANEL = 1,
    SHOP_GOLD_PANEL = 2,
    SHOP_COUNTS_PANEL = 3,
    SHOP_LIST_PANEL = 4,
    SHOP_PARTY_PANEL = 5
};

/* Restore the previous text footprint, rounded out to aligned words. */
static void shop_restore(unsigned panel, unsigned x, unsigned y, unsigned width, unsigned height)
{
    ArtWindowBounds clip = {x, y, x + width, y + height};
    port_window_region(&ct_shop_windows[panel], clip, 0);
}

static unsigned shop_displayed_count[2];
static CtShopPreview shop_displayed_preview[3];

enum { SHOP_MESSAGE_X = 8, SHOP_MESSAGE_Y = 8 };

enum { SHOP_TAB_Y = 4, SHOP_TAB_FIRST_X = 32, SHOP_TAB_PITCH = 32 };

/* One item type's picture, lit or dimmed. */
static void shop_type_icon(unsigned type, int lit)
{
    art_blit(ct_item_tab_icons[type * 2 + !lit], CT_MENU_ICON_SIZE, CT_MENU_ICON_SIZE,
             SHOP_TAB_FIRST_X + (int)type * SHOP_TAB_PITCH, SHOP_TAB_Y, SHOP_BAR_PALETTE, 0);
}

/* The bar of item types: the listed one lit, or every stocked one while the
   shelf holds them all. */
static void shop_type_bar(unsigned type, const uint16_t *items, unsigned count)
{
    unsigned lit = 0;

    if (type == SHOP_TYPE_ALL) {
        for (unsigned index = 0; index < count; ++index) {
            lit |= 1u << shop_item_type(items[index]);
        }
    } else {
        lit = 1u << type;
    }
    for (unsigned tab = 0; tab < SHOP_TYPE_COUNT; ++tab) {
        shop_type_icon(tab, (lit >> tab) & 1);
    }
}

/* `level` of SHOP_BAR_FADE_FRAMES parts of a colour, the rest of another. */
static uint16_t shop_bar_colour(uint16_t colour, uint16_t behind, unsigned level)
{
    enum { CHANNEL = 31, CHANNEL_BITS = 5, CHANNELS = 3 };

    unsigned mixed = 0;

    for (unsigned shift = 0; shift < CHANNELS * CHANNEL_BITS; shift += CHANNEL_BITS) {
        unsigned front = (colour >> shift) & CHANNEL;
        unsigned back = (behind >> shift) & CHANNEL;
        mixed |= (front * level + back * (SHOP_BAR_FADE_FRAMES - level)) / SHOP_BAR_FADE_FRAMES
                 << shift;
    }
    return (uint16_t)mixed;
}

/* Fade the bar into the panel with its colours alone. */
static void shop_fade_bar(unsigned frames_left)
{
    /* A pixel of the panel between L and the first type, in its middle row. */
    enum { PANEL_PIXEL = 12 * 240 + 28 };

    static uint8_t shown_level;
    unsigned level = frames_left < SHOP_BAR_FADE_FRAMES ? frames_left : SHOP_BAR_FADE_FRAMES;

    if (level && level != shown_level) {
        uint16_t behind = palette[((const uint8_t *)menu_cache)[PANEL_PIXEL]];
        for (unsigned ink = 1; ink < CT_MENU_ICON_COLOURS; ++ink) {
            palette[SHOP_BAR_PALETTE + ink] =
                shop_bar_colour(ct_menu_icon_palette[ink], behind, level);
        }
        palette_dirty = 1;
    }
    shown_level = (uint8_t)level;
}

/* The quantity being traded, its limit and the total. */
static void shop_quantity_text(const WorldState *w, unsigned item, int y)
{
    enum { TEXT_X = 8, QUANTITY_RIGHT = 84, LIMIT_X = 88, TOTAL_RIGHT = 226 };

    unsigned total = event_shop_price(&w->events, item, w->shop_mode) * w->shop_quantity;

    art_text(TEXT_X, y, "How many?");
    number_right(QUANTITY_RIGHT, y, w->shop_quantity, GOLD);
    art_text(LIMIT_X, y, "/");
    number(LIMIT_X + CT_UI_FONT_ADVANCE, y, event_shop_limit(&w->events, item, w->shop_mode),
           INK);
    number_right(TOTAL_RIGHT, y, total, INK);
    art_text(TOTAL_RIGHT, y, "G");
}

/* The top panel: a transaction's message, the quantity being chosen, the bar of
   item types after a turn, or the marked item. The overlay adds L and R to the
   types. The Arena's shop names its pages there and says all this in the lower
   panel, in the large font. */
static void shop_update_top(const WorldState *w, const uint16_t *items, unsigned count, int full)
{
    static const char *const messages[] = {
        "",
        "Thank you!",
        "Not enough gold.",
        "Cannot carry any more.",
        "You do not have that.",
        "This cannot be sold.",
        "Unavailable.",
    };

    enum { MESSAGE_COUNT = sizeof messages / sizeof *messages };
    enum { ARENA_LINE_Y = 128, ARENA_TOP = 120, ARENA_HEIGHT = 28 };

    static uint8_t shown_result, shown_quantity, shown_type, shown_bar;
    static unsigned shown_item;
    unsigned item = shop_item;
    uint8_t bar = w->shop_bar != 0;
    unsigned result = w->events.special_result;
    unsigned described = shop_describes(w) ? item : 0;
    int arena = world_shop_in_arena(w);

    if (!full && result == shown_result && w->shop_quantity == shown_quantity &&
        w->shop_type == shown_type && bar == shown_bar && described == shown_item) {
        return;
    }
    if (!full && arena) {
        shop_restore(SHOP_PARTY_PANEL, 0, ARENA_TOP, 240, ARENA_HEIGHT);
    } else if (!full) {
        /* Whole panel rows restore with block stores, faster than a part. */
        shop_restore(SHOP_TOP_PANEL, 0, SHOP_TAB_Y, 240, CT_MENU_ICON_SIZE);
    }
    if (result) {
        const char *message = messages[result < MESSAGE_COUNT ? result : MESSAGE_COUNT - 1];
        if (arena) {
            item_line_centred(ARENA_LINE_Y, message);
        } else {
            art_text(SHOP_MESSAGE_X, SHOP_MESSAGE_Y, message);
        }
    } else if (w->shop_quantity) {
        shop_quantity_text(w, item, arena ? ARENA_LINE_Y : SHOP_MESSAGE_Y);
    } else if (bar) {
        shop_type_bar(w->shop_type, items, count);
    } else if (described && arena) {
        item_line_centred(ARENA_LINE_Y, shop_display_line(w->events.system, described));
    } else if (described) {
        art_small_text(SHOP_MESSAGE_X, SHOP_MESSAGE_Y, shop_display_line(w->events.system, described), INK);
    }
    shown_result = (uint8_t)result;
    shown_quantity = w->shop_quantity;
    shown_type = w->shop_type;
    shown_bar = bar;
    shown_item = described;
}

/* Stable supplies are never worn, so their shop only counts what is owned. */
static unsigned shop_count_lines(const WorldState *w)
{
    return world_shop_in_arena(w) && !w->shop_mode ? 1 : 2;
}

static unsigned shop_count_y(unsigned lines, unsigned line)
{
    enum { ONLY_Y = 84, FIRST_Y = 78, PITCH = 12 };

    return lines == 1 ? ONLY_Y : FIRST_Y + line * PITCH;
}

static void shop_update_counts(const EventVm *vm, unsigned item, unsigned lines, int full)
{
    static const unsigned left[] = {64, 68};
    unsigned counts[] = {event_item_count(vm, item), shop_equipped_count(vm, item)};
    unsigned index;

    for (index = 0; index < lines; index++) {
        unsigned y = shop_count_y(lines, index);
        if (!full && counts[index] == shop_displayed_count[index]) {
            continue;
        }
        if (!full) {
            shop_restore(SHOP_COUNTS_PANEL, left[index], y, 80 - left[index], CT_UI_FONT_BELOW);
        }
        number_right(78, (int)y, counts[index], INK);
        shop_displayed_count[index] = counts[index];
    }
}

static uint8_t shop_stat_ink(unsigned preview, unsigned current)
{
    return preview > current ? SHOP_UP : preview < current ? SHOP_DOWN : INK;
}

static void shop_update_stat(int x, int y, unsigned previous, unsigned current, uint8_t old_ink,
                             uint8_t ink, int full)
{
    enum { STAT_WIDTH = 4 * CT_UI_FONT_ADVANCE };

    if (!full && previous == current && old_ink == ink) {
        return;
    }
    if (!full) {
        shop_restore(SHOP_PARTY_PANEL, x, y, STAT_WIDTH, CT_UI_FONT_BELOW + 1);
    }
    if (ink != INK) {
        number(x + 1, y + 1, current, SHADOW);
    }
    number(x, y, current, ink);
}

static void shop_update_preview(unsigned slot, int x, CtShopPreview preview, int full)
{
    CtShopPreview previous = shop_displayed_preview[slot];

    shop_update_stat(x + 10, 134, previous.preview.attack, preview.preview.attack,
                     shop_stat_ink(previous.preview.attack, previous.current.attack),
                     shop_stat_ink(preview.preview.attack, preview.current.attack), full);
    shop_update_stat(x + 10, 145, previous.preview.defence, preview.preview.defence,
                     shop_stat_ink(previous.preview.defence, previous.current.defence),
                     shop_stat_ink(preview.preview.defence, preview.current.defence), full);
    if (!full && previous.equipped && !preview.equipped) {
        shop_restore(SHOP_PARTY_PANEL, x - 2, 120, 16, 10);
    }
    if (preview.equipped && (full || !previous.equipped)) {
        art_text(x + 1, 120, "E");
    }
    shop_displayed_preview[slot] = preview;
}

/* Both modes around the Select button that switches them, the active one white.
   The overlay draws the button. */
static void shop_mode_words(unsigned selling)
{
    enum { BUY_X = 9, SELL_X = 59, MODE_Y = 32, SELECT_X = 31 };

    text(BUY_X, MODE_Y, "Buy", selling ? MUTED : INK);
    text(SELL_X, MODE_Y, "Sell", selling ? INK : MUTED);
    /* Select lies flat between the names, whose panel has no room to hover. */
    button_picture(CT_BUTTON_SELECT, SELECT_X, MODE_Y, SHOP_TAB_PALETTE);
}

/* Redraw the mode names when Select goes down or up. */
static void shop_update_select(unsigned selling, int full)
{
    static uint8_t shown_pressed;
    uint8_t pressed = button_pressed[CT_BUTTON_SELECT] != 0;

    if (!full && pressed == shown_pressed) {
        return;
    }
    if (!full) {
        shop_restore(SHOP_MODE_PANEL, 8, 32, 76, CT_WIDE_BUTTON_H);
    }
    shop_mode_words(selling);
    shown_pressed = pressed;
    ++shop_revision;
}

/* The menus' item pictures are codes 0x20-0x2F; other codes are blank. */
enum { SHOP_ICON_X = 99 };

/* The marker beside the chosen row, in the space left of the item pictures. */
static void shop_update_marker(unsigned row, int list_changed)
{
    enum { NO_ROW = SHOP_ROWS };

    static uint8_t shown_row;
    unsigned wanted = shop_item ? row : NO_ROW;

    if (!list_changed && wanted == shown_row) {
        return;
    }
    if (!list_changed && shown_row != NO_ROW) {
        shop_restore(SHOP_LIST_PANEL, SHOP_ICON_X - MARKER_GAP,
                     SHOP_ROW_Y + shown_row * SHOP_ROW_PITCH + MARKER_INSET, MARKER_WIDTH,
                     MARKER_HEIGHT);
    }
    if (wanted != NO_ROW) {
        art_marker(SHOP_ICON_X, SHOP_ROW_Y + (int)wanted * SHOP_ROW_PITCH);
    }
    shown_row = (uint8_t)wanted;
}

/* One line of the shelf: its picture, name and price. */
static void shop_shelf_row(const WorldState *w, unsigned item, int y)
{
    enum { PRICE_RIGHT = 231, PRICE_GAP = 4 };

    unsigned price = event_shop_price(&w->events, item, w->shop_mode);
    unsigned icon = shop_item_icon(item);

    shop_icon(icon, SHOP_ICON_X, y + icon_centre_dy(icon, MENU_CAP_BOTTOM), INK);
    art_text_fit(item_name_x(icon, SHOP_ICON_X), y, shop_item_name(w->events.system, item),
                 PRICE_RIGHT - (int)decimal_digits(price) * CT_UI_FONT_ADVANCE - PRICE_GAP);
    number_right(PRICE_RIGHT, y, price, INK);
}

/* The shelf while shop_shelf_step draws from it: building it is slow. */
static struct {
    const uint16_t *items;
    unsigned count;
} shop_stepped;

static void shop_shelf_moved_row(const WorldState *w, unsigned row, int y)
{
    unsigned index = w->shop_cursor / SHOP_ROWS * SHOP_ROWS + row;

    if (index < shop_stepped.count) {
        shop_shelf_row(w, shop_stepped.items[index], y);
    }
}

/* Right of the prices. */
static void shop_shelf_bar(unsigned first, unsigned count)
{
    enum { SHELF_BAR_X = 232 };

    scroll_bar(SHELF_BAR_X, SHOP_ROW_Y - 1, SHOP_ROWS * SHOP_ROW_PITCH - 2, first, SHOP_ROWS,
               count);
}

/* Draw on with a shelf that turned to its next eight rows. */
static uint8_t shop_shelf_unfinished;

static void shop_shelf_step(const WorldState *w)
{
    enum { LEFT = 92, RIGHT = 236 };

    static const ListRows rows = {&ct_shop_windows[SHOP_LIST_PANEL],
                                  LEFT,
                                  RIGHT,
                                  SHOP_ROW_Y,
                                  SHOP_ROW_PITCH,
                                  shop_shelf_moved_row};
    uint16_t items[256];
    unsigned first = w->shop_cursor / SHOP_ROWS * SHOP_ROWS;

    if (!shop_shelf_unfinished) {
        return;
    }
    if (list_stale) {
        shop_stepped.items = items;
        shop_stepped.count = world_shop_shelf(w, items);
    }
    if (!list_rows_step(&rows, w)) {
        return;
    }
    shop_shelf_bar(first, shop_stepped.count);
    shop_update_marker(w->shop_cursor % SHOP_ROWS, 1);
    shop_shelf_unfinished = 0;
    ++shop_revision;
}

/* What shop() last drew, packed: the marker, the mode, the audio serial, the
   result, the item type, the Arena's page and the catalog. */
enum {
    SHOP_SERIAL_MASK = 127,
    SHOP_SERIAL_SHIFT = 9,
    SHOP_SERIAL_KEY = 0xFE00,
    SHOP_RESULT_SHIFT = 16,
    SHOP_RESULT_KEY_MASK = 7 << SHOP_RESULT_SHIFT,
    SHOP_TYPE_SHIFT = 20,
    SHOP_TYPE_KEY_MASK = 7 << SHOP_TYPE_SHIFT,
    SHOP_PAGE_SHIFT = 23
};
/* A change of mode, page or catalog draws the whole page again. */
#define SHOP_WHOLE_KEY_MASK 0xFF800100u

/* Bring the stock page up to date: the text panel, the gold, the counts, the
   list and the party's preview. */
static void shop_stock_page(const WorldState *w, unsigned key, unsigned gold, int full)
{
    const EventVm *vm = &w->events;
    uint16_t items[256];
    unsigned first = w->shop_cursor / SHOP_ROWS * SHOP_ROWS;
    unsigned count = world_shop_shelf(w, items), i;
    /* A sale for nothing leaves the gold as it was. */
    unsigned sold = w->shop_mode &&
                    (last_shop_gold != gold || ((last_shop_key ^ key) & SHOP_RESULT_KEY_MASK));
    unsigned list_changed = full || ((last_shop_key ^ key) & SHOP_TYPE_KEY_MASK) ||
                            (last_shop_key & 255) / SHOP_ROWS != first / SHOP_ROWS || sold;

    if (full) {
        for (i = 0; i < sizeof ct_shop_windows / sizeof *ct_shop_windows; i++) {
            port_window(&ct_shop_windows[i], 0);
        }
        unsigned lines = shop_count_lines(w);
        art_text(8, (int)shop_count_y(lines, 0), "# Owned");
        if (lines > 1) {
            art_text(8, (int)shop_count_y(lines, 1), "# Equipped");
        }
        if (world_shop_in_arena(w)) {
            shop_page_names(w);
        }
    }
    shop_item = w->shop_cursor < count ? items[w->shop_cursor] : 0;
    shop_update_top(w, items, count, full);
    if (full || last_shop_gold != gold) {
        if (!full) {
            shop_restore(SHOP_GOLD_PANEL, 8, 55, 72, 10);
        }
        number_right(70, 56, gold, INK);
        art_text(70, 56, "G");
    }
    shop_update_counts(vm, shop_item, shop_count_lines(w), full);
    /* The same shelf's next rows are drawn over the coming frames. */
    int turned = list_changed && !full && !((last_shop_key ^ key) & SHOP_TYPE_KEY_MASK) &&
                 !sold && last_shop_gold == gold;
    if (turned) {
        list_rows_all_stale(SHOP_ROWS);
        shop_shelf_unfinished = 1;
        bitmap_unfinished = 1;
    } else if (list_changed) {
        list_stale = 0;
        shop_shelf_unfinished = 0;
        if (!full) {
            shop_restore(SHOP_LIST_PANEL, 88, 24, 152, 80);
        }
        for (i = first; i < count && i < first + SHOP_ROWS; i++) {
            shop_shelf_row(w, items[i], SHOP_ROW_Y + (int)(i - first) * SHOP_ROW_PITCH);
        }
        if (!count) {
            art_text(SHOP_ICON_X, SHOP_ROW_Y, "No items.");
        }
        shop_shelf_bar(first, count);
    }
    if (!shop_shelf_unfinished) {
        shop_update_marker(w->shop_cursor % SHOP_ROWS, (int)list_changed);
    }
    for (i = 0; i < 3 && !world_shop_in_arena(w); i++) {
        unsigned cid = vm->system[SAVED_PARTY + i], si, c, weapon,
                 base = SHOP_PARTY_PALETTE + i * 16;
        CtShopPreview p;
        int x = 34 + (int)i * 80;
        unsigned previous = shop_equippable[i];
        shop_equippable[i] = 0;
        if (cid > 6) {
            continue;
        }
        si = sprite_lookup[cid];
        if (si >= ct_opening_sprite_count) {
            continue;
        }
        if (full) {
            for (c = 0; c < 16; c++) {
                palette[base + c] = ct_gba_sprites[si].palette[c];
            }
            weapon = sanctum_weapon_look(vm->system[SAVED_SHEETS + cid * 80 + 0x29]);
            if (weapon < 90) {
                for (c = 0; c < 3; c++) {
                    palette[base + 13 + c] = ct_battle_weapon_palettes[weapon][c];
                }
            }
            shop_icon(cid < 7 ? 0x20 + cid : 0x20, x, 134, INK);
            shop_icon(0x2E, x, 145, INK);
        }
        p = shop_preview(vm, cid, shop_item);
        /* C2:F66A restarts only when the requested animation changes.
           Two equippable item rows keep the same0B pose countdown. */
        if (previous != p.equippable) {
            shop_anim_started[i] = shop_clock;
        }
        shop_equippable[i] = p.equippable;
        shop_update_preview(i, x, p, full);
    }
}

static void shop(WorldState *w)
{
    EventVm *vm = &w->events;
    unsigned gold = event_gold(vm);
    unsigned key = w->shop_cursor | (w->shop_mode << 8) |
                   ((vm->audio_serial & SHOP_SERIAL_MASK) << SHOP_SERIAL_SHIFT) |
                   (vm->special_result << SHOP_RESULT_SHIFT) |
                   ((unsigned)w->shop_type << SHOP_TYPE_SHIFT) |
                   ((unsigned)w->shop_page << SHOP_PAGE_SHIFT) | ((unsigned)vm->special_arg << 24);
    unsigned palette_changed = !art_palette || art_built != 0x900u || art_colour != window_colour;
    unsigned full =
        palette_changed || last_menu != 4 || ((last_shop_key ^ key) & SHOP_WHOLE_KEY_MASK);
    art_overlay = shop_overlay;
    framebuffer = (uint8_t *)menu_cache;
    /* Not in the frame that turns the shelf, which has the members' stats to draw. */
    if (last_shop_key == key) {
        shop_shelf_step(w);
    } else if (shop_shelf_unfinished) {
        bitmap_unfinished = 1;
    }
    if (full || last_shop_key != key || last_shop_gold != gold ||
        last_shop_quantity != w->shop_quantity || last_shop_described != shop_describes(w)) {
        unsigned i;
        if (last_menu != 4) {
            shop_clock = 0;
            for (i = 0; i < 3; i++) {
                shop_equippable[i] = 0;
                shop_anim_started[i] = 0;
            }
        }
        if (palette_changed) {
            art_palette_load();
            art_colour = window_colour;
        }
        art_built = 0x900u;
        if (full && world_shop_in_arena(w)) {
            arena_objects_reset();
        }
        if (shop_shows_monster(w)) {
            if (full) {
                port_window(&ct_shop_windows[SHOP_TOP_PANEL], 0);
                shop_page_names(w);
                shop_monster_page(vm->system);
                shop_shelf_unfinished = 0;
            }
        } else {
            shop_stock_page(w, key, gold, (int)full);
        }
        if (palette_changed) {
            buttons_begin(SHOP_TAB_PALETTE);
            palette[SHOP_DOWN] = SHOP_DOWN_COLOUR;
            palette[SHOP_UP] = SHOP_UP_COLOUR;
            palette_dirty = 1;
        }
        last_menu = 4;
        last_shop_gold = gold;
        last_shop_key = key;
        last_shop_quantity = w->shop_quantity;
        last_shop_described = (uint8_t)shop_describes(w);
        ++shop_revision;
    }
    if (!shop_shows_monster(w)) {
        shop_update_select(w->shop_mode, (int)full);
    }
    shop_fade_bar(w->shop_bar);
}

/* The other Mode4 pages (area map) use the scene's
   Mode4 palette and the UI colours 240+. */
static void scene_palette_load(const WorldState *w)
{
    unsigned i;
    for (i = 0; i < 240; i++) {
        palette[i] = w->scene->palette_rows ? palette_row_colour(w->scene->palette_rows, i) : 0;
    }
    for (; i < 256; i++) {
        palette[i] = 0;
    }
    palette[NAVY] = 0x2061;
    palette[INK] = 0x7fff;
    palette[GOLD] = 0x1f9f;
    palette[MUTED] = MENU_MUTED_COLOUR;
    palette[SHADOW] = 0x0c63;
    palette_dirty = 1;
    art_palette = 0;
    art_built = ART_NONE;
}

/* Full-screen interface pages use Mode4, double-buffered. Its pages cover
   the field VRAM, so returning to the field reloads it. */
static uint8_t vram_settled;
static const uint32_t black_word = 0;

static void bitmap_blank_begin(void)
{
    g_video.dispcnt = 0;
    g_video.raster = 0;
    g_video.bldcnt = 0;
    g_video.bldy = 0;
    platform_queue_copy(&black_word, (volatile void *)0x05000000, 1);
    platform_present_begin();
}

/* Kept out of render_frame, whose code runs from IWRAM. */
/* Fill a page from the picture in menu_cache, and its held rows from the other page. */
static void bitmap_copy_page(uint8_t *page)
{
    enum { WIDTH = 240, HEIGHT = 160 };

    const uint8_t *shown =
        (const uint8_t *)(page == (uint8_t *)0x06000000u ? 0x0600A000u : 0x06000000u);
    unsigned rows = bitmap_held_row ? bitmap_held_row : HEIGHT;
    platform_copy32(menu_cache, page, rows * WIDTH / 4);
    if (rows < HEIGHT) {
        platform_copy32(shown + rows * WIDTH, page + rows * WIDTH, (HEIGHT - rows) * WIDTH / 4);
    }
}

static __attribute__((noinline)) void bitmap_frame(WorldState *w, unsigned brightness)
{
    field_rgb_loaded = 0;
    int art = w->events.special_active == 2 || w->menu == 1 || w->menu == 5 || w->menu == 6 ||
              w->menu == 7 || w->menu == 8 || w->menu == 11 || w->menu == CT_ARENA_SCREEN;
    if (field_wave_scratch_active()) {
        platform_video_blank();
    }
    /* A boss stage's lines stream from menu_cache, where the page is about to be composed:
       the screen goes dark at a VBlank first, and the stage is raised again on return. */
    if (stage_on && vram_mode != VRAM_BITMAP) {
        bitmap_blank_begin();
        platform_present_end();
        platform_video_blank();
    }
    /* The start menu's own pages have no field behind them to dim with. Battle Mode dims by
       itself before the first naming page. */
    if (w->menu == 5 || w->menu == 6 || w->menu == 7 || w->menu == 11) {
        brightness = w->map_opening ? w->map_light : 15;
    }
    g_video.win0h = 0;
    g_video.affine_window = 0;
    if (vram_mode != VRAM_BITMAP) {
        art_palette = 0;
        art_built = ART_NONE;
        if (!art) {
            scene_palette_load(w);
        }
        vram_mode = VRAM_BITMAP;
        loaded = 0;
        last_menu = 0xff;
        vram_settled = 0;
    }
    if (!art && art_palette) {
        scene_palette_load(w);
        last_menu = 0xff;
    }
    /* The blank frame can start while the shop or the file menu composes its page in RAM. */
    int blank_first = !vram_settled && (w->events.special_active == 2 || w->menu == 6);
    if (blank_first) {
        bitmap_blank_begin();
    }
    art_overlay = 0;
    bitmap_objects = 0;
    bitmap_held_row = 0;
    bitmap_unfinished = 0;
    buttons_tick(w->previous_keys);
    if (w->events.special_active == 2) {
        shop(w);
    } else {
        menu(w);
    }
    /* Wait for the VBlank that blanks the field before modifying its VRAM.
       The stopped raster cannot restore layers over the bitmap upload. */
    if (!vram_settled) {
        if (!blank_first) {
            bitmap_blank_begin();
        }
        platform_present_end();
        platform_video_blank();
    }
    /* The page before Battle Mode keeps its colours while it is still on show. */
    if (palette_dirty && !(bitmap_unfinished && w->menu == 5)) {
        platform_copy32(palette, faded, 128);
        platform_queue_copy(faded, (volatile void *)0x05000000, 128);
        palette_dirty = 0;
        faded_level = 0xff;
    }
    /* A menu whose hand has not moved is finished once both pages show it:
       redrawing an overlay in VRAM can cost more than a frame. While only its
       buttons move, only they are drawn; the hidden page's catch up when it
       is next shown. */
    {
        static uint32_t shown_key;
        static uint8_t shown_pages;
        static unsigned shown_buttons;
        const CtFieldMenu *fm = &g_field_menu;
        uint32_t key = art_rebuilds * 31u + w->name_cursor + (uint32_t)w->name_prompt * 7u +
                       ((uint32_t)fm->root | (uint32_t)fm->cursor << 8 | (uint32_t)fm->gear << 16 |
                        (uint32_t)fm->target << 24) *
                           131u +
                       field_phase(w) * 131071u;
        unsigned button_state = buttons_phase();
        int settled = (art_overlay == field_overlay || art_overlay == settings_overlay ||
                       art_overlay == save_overlay || art_overlay == start_overlay) &&
                      !w->events.special_active && vram_settled && key == shown_key &&
                      shown_pages >= 2;
        if (key != shown_key || !vram_settled) {
            shown_pages = 0;
        }
        if (art_overlay != shop_overlay || !vram_settled) {
            shop_page_revision[0] = shop_page_revision[1] = 0;
        }
        shown_key = key;
        vram_settled = 1;
        if (settled && button_state != shown_buttons) {
            page_base =
                (uint8_t *)(page_base == (uint8_t *)0x06000000u ? 0x0600A000u : 0x06000000u);
            buttons_lift_off(page_base);
            framebuffer = page_base;
            draw_vram = 1;
            buttons_overlay(w);
            draw_vram = 0;
            framebuffer = (uint8_t *)menu_cache;
        }
        shown_buttons = button_state;
        if (!settled && !bitmap_unfinished) {
            ++shown_pages;
            page_base =
                (uint8_t *)(page_base == (uint8_t *)0x06000000u ? 0x0600A000u : 0x06000000u);
            if (art_overlay == shop_overlay) {
                shop_copy_page(page_base);
            } else {
                bitmap_copy_page(page_base);
            }
            if (art_overlay) {
                framebuffer = page_base;
                draw_vram = 1;
                art_overlay(w);
                draw_vram = 0;
                framebuffer = (uint8_t *)menu_cache;
            }
        }
    }
    g_video.dispcnt = (uint16_t)(0x0404 | (page_base == (uint8_t *)0x0600A000u ? 0x10 : 0) |
                                 (bitmap_objects ? 0x1040 : 0));
    g_video.bgcnt[2] = 0;
    g_video.scroll[2][0] = g_video.scroll[2][1] = 0;
    g_video.bldcnt = (uint16_t)(0x00c4 | (bitmap_objects ? 0x10 : 0));
    g_video.bldalpha = 0;
    /* The shop page fades with the page brightness; other specials are lit. */
    g_video.bldy = (uint16_t)(((w->events.special_active && w->events.special_active != 2) ||
                               w->frontier_scene)
                                  ? 0
                                  : 16 - brightness * 16 / 15);
    g_debug[16] = g_video.dispcnt & 0x10;
}

void render_invalidate(void)
{
    /* Title/demo renderers have independent caches. Explicitly invalidate
       this renderer even when returning to a phase that never calls it. */
    naming_discard();
    last_menu = 0xff;
    vram_mode = VRAM_NONE;
    loaded = 0;
    art_palette = 0;
    art_built = ART_NONE;
}
#ifdef CTA_DEVELOPER_MENU
void render_developer_leave(void)
{
    render_invalidate();
}

/* The menu shares the settings screen's title bar (y 0-23) and footer
   (y 136-159) and splits its middle panel into the checkpoint list
   (y 24-93) and the description (y 94-135). Text stays between the
   panels' borders, x 16-223. */
enum {
    DEVELOPER_LEFT = 16,
    DEVELOPER_RIGHT = 224,
    DEVELOPER_ROWS = 6,
    DEVELOPER_TOP = 30,
    DEVELOPER_PITCH = 10,
    DEVELOPER_NOTE_Y = 99,
    DEVELOPER_LINE = 11,
    DEVELOPER_COUNTER_INSET = 4
};

static void developer_description(const char *s, int y, unsigned lines)
{
    while (*s && lines--) {
        char row[72];
        unsigned n = 0, width = 0, space = 0;
        while (s[n] && n < sizeof(row) - 1 &&
               width + glyph_width((unsigned char)s[n]) <= DEVELOPER_RIGHT - DEVELOPER_LEFT) {
            width += glyph_width((unsigned char)s[n]);
            if (s[n] == ' ') {
                space = n;
            }
            ++n;
        }
        if (s[n] && space) {
            n = space;
        }
        if (!n) {
            break;
        }
        memcpy(row, s, n);
        row[n] = 0;
        art_text(DEVELOPER_LEFT, y, row);
        s += n;
        while (*s == ' ') {
            ++s;
        }
        y += DEVELOPER_LINE;
    }
}

/* "cursor/count", right-aligned in the title bar and inset from its border
   so three-digit counts keep clear of it. */
static void developer_counter(unsigned cursor, unsigned count)
{
    unsigned digits = 1, value;
    int x;
    for (value = cursor; value >= 10; value /= 10) {
        ++digits;
    }
    for (value = count; value >= 10; value /= 10) {
        ++digits;
    }
    x = DEVELOPER_RIGHT - DEVELOPER_COUNTER_INSET - (int)(digits + 1) * CT_UI_FONT_ADVANCE;
    number(x, 8, cursor, INK);
    x += CT_UI_FONT_ADVANCE;
    for (value = cursor; value >= 10; value /= 10) {
        x += CT_UI_FONT_ADVANCE;
    }
    art_text_colours(x, 8, "/", MUTED, SHADOW);
    number(x + CT_UI_FONT_ADVANCE, 8, count, INK);
}

/* The checkpoint list in menu_cache, and what is left to draw after its rows,
   a frame each: the counter, the description, and the picture's copy. */
enum { DEVELOPER_SHOWS = 1, DEVELOPER_DESCRIBES, DEVELOPER_COUNTS };

static struct {
    unsigned cursor, error;
    uint8_t unfinished;
} developer_shown;

static void developer_lab_panel(void)
{
    char line[NAME_LETTER_LINE_BYTES];
    unsigned row;

    port_window(&ct_page_windows[0], 0);
    for (unsigned i = 0; i < PORT_WINDOW_COUNT(ct_developer_windows); ++i) {
        port_window(&ct_developer_windows[i], 0);
    }
    port_window(&ct_page_windows[2], 0);
    art_text(DEVELOPER_LEFT, 8, "Battle Effect Lab");
    for (row = 0; row < BATTLE_LAB_ROWS; ++row) {
        int y = DEVELOPER_TOP + (int)row * DEVELOPER_PITCH;
        if (row == g_battle_lab.cursor) {
            art_marker(28, y);
        }
        art_text(28, y, battle_lab_label(row));
        art_text(102, y, name_letters_text(g_world.events.names, battle_lab_value(row), line));
        if (row >= 1 && row <= 4) {
            number(212, y, battle_lab_number(row), GOLD);
        }
    }
    art_text_colours(DEVELOPER_LEFT, DEVELOPER_NOTE_Y, "UP/DOWN Field  LEFT/RIGHT Edit", MUTED,
                     SHADOW);
    art_text_colours(DEVELOPER_LEFT, DEVELOPER_NOTE_Y + DEVELOPER_LINE,
                     "L/R +/-16  SELECT Repeats in Fight", MUTED, SHADOW);
    art_text_colours(DEVELOPER_LEFT, DEVELOPER_NOTE_Y + 2 * DEVELOPER_LINE,
                     "Seats: Party 0-2, Enemies 3-5", MUTED, SHADOW);
    art_text(DEVELOPER_LEFT, 144, "A Run   B Checkpoints");
}

static void developer_row(const WorldState *w, unsigned row, int y)
{
    enum { LABEL_X = 28 };

    unsigned index = developer_shown.cursor / DEVELOPER_ROWS * DEVELOPER_ROWS + row;

    (void)w;
    if (index >= checkpoint_count()) {
        return;
    }
    const char *label = checkpoint_get(index)->label;
    if (index == developer_shown.cursor) {
        art_marker(LABEL_X, y);
        art_text_colours(LABEL_X, y, label, GOLD, SHADOW);
    } else {
        art_text(LABEL_X, y, label);
    }
}

static void developer_about(void)
{
    const CtCheckpoint *selected = checkpoint_get(developer_shown.cursor);
    unsigned error = developer_shown.error;

    if (error) {
        text(DEVELOPER_LEFT, DEVELOPER_NOTE_Y,
             error == 1 ? "Load Failed. Choose Another." : "Encounter Setup Stopped.", GOLD);
    }
    if (selected) {
        developer_description(selected->description,
                              DEVELOPER_NOTE_Y + (error ? DEVELOPER_LINE : 0), error ? 1 : 2);
    }
}

static void developer_list(void)
{
    port_window(&ct_page_windows[0], 0);
    for (unsigned i = 0; i < PORT_WINDOW_COUNT(ct_developer_windows); ++i) {
        port_window(&ct_developer_windows[i], 0);
    }
    port_window(&ct_page_windows[2], 0);
    art_text(DEVELOPER_LEFT, 8, "Developer Checkpoints");
    developer_counter(developer_shown.cursor + 1, checkpoint_count());
    for (unsigned row = 0; row < DEVELOPER_ROWS; ++row) {
        developer_row(0, row, DEVELOPER_TOP + (int)row * DEVELOPER_PITCH);
    }
    developer_about();
    art_text_colours(DEVELOPER_LEFT, DEVELOPER_NOTE_Y + 2 * DEVELOPER_LINE,
                     "L/R Page   SELECT Tech Lab", MUTED, SHADOW);
    art_text(DEVELOPER_LEFT, 144, "A Load   B Resume   START Last");
}

/* The marker went from `before` to the cursor: its rows, then what is written
   about the checkpoint, over the next frames. */
static void developer_moved(unsigned before)
{
    unsigned cursor = developer_shown.cursor;

    if (before / DEVELOPER_ROWS == cursor / DEVELOPER_ROWS) {
        list_stale |= (uint16_t)(1u << before % DEVELOPER_ROWS | 1u << cursor % DEVELOPER_ROWS);
    } else {
        list_rows_all_stale(DEVELOPER_ROWS);
    }
    developer_shown.unfinished = DEVELOPER_COUNTS;
}

static void developer_step(void)
{
    enum { COUNTER_LEFT = 160, TITLE_Y = 8, LINE = 9 };

    static const ListRows rows = {&ct_developer_windows[0], DEVELOPER_LEFT,
                                  DEVELOPER_RIGHT,          DEVELOPER_TOP,
                                  DEVELOPER_PITCH,          developer_row};
    static const ArtWindowBounds counter = {COUNTER_LEFT, TITLE_Y, DEVELOPER_RIGHT, TITLE_Y + LINE};
    /* Menu accents occupy the row above the description's text origin. */
    static const ArtWindowBounds about = {
        DEVELOPER_LEFT, DEVELOPER_NOTE_Y - CT_UI_FONT_ABOVE, DEVELOPER_RIGHT + 4,
        DEVELOPER_NOTE_Y + 2 * DEVELOPER_LINE};

    if (!list_rows_step(&rows, 0)) {
        return;
    }
    if (developer_shown.unfinished == DEVELOPER_COUNTS) {
        port_window_region(&ct_page_windows[0], counter, 0);
        developer_counter(developer_shown.cursor + 1, checkpoint_count());
    } else if (developer_shown.unfinished == DEVELOPER_DESCRIBES) {
        port_window_region(&ct_developer_windows[1], about, 0);
        developer_about();
    }
    bitmap_unfinished = --developer_shown.unfinished != 0;
}

/* Reuse the existing menu cache/pages. No second WorldState, framebuffer or
   save image is needed to pause at an arbitrary field/battle instruction. */
void render_developer_menu(unsigned cursor, unsigned last, unsigned error)
{
    static unsigned previous_last;
    static unsigned previous_lab_revision, previous_lab_menu;
    unsigned before = developer_shown.cursor;
    int rebuild = last_menu != 9 || last != previous_last || error != developer_shown.error;
    rebuild |= previous_lab_menu != g_battle_lab.menu ||
               (g_battle_lab.menu && previous_lab_revision != g_battle_lab.revision);
    if (last_menu != 9) {
        naming_discard();
        /* The previous raster can read menu_cache again at every VBlank. */
        platform_video_blank();
        vram_mode = VRAM_BITMAP;
        loaded = 0;
        art_palette = 0;
        art_built = ART_NONE;
    }
    g_video.raster = g_video.raster_lines = 0;
    g_video.raster_width = 0;
    g_video.affine_window = 0;
    g_video.win0h = 0;
    surface_window = draw_vram = 0;
    framebuffer = (uint8_t *)menu_cache;
    bitmap_unfinished = 0;
    developer_shown.cursor = cursor;
    developer_shown.error = error;
    if (rebuild) {
        list_stale = 0;
        developer_shown.unfinished = 0;
        memset(menu_cache, 0, sizeof(menu_cache));
        art_palette_load();
        if (g_battle_lab.menu) {
            developer_lab_panel();
        } else {
            developer_list();
        }
        palette_dirty = 1;
        faded_level = 0xff;
        previous_last = last;
        previous_lab_revision = g_battle_lab.revision;
        previous_lab_menu = g_battle_lab.menu;
    } else if (!g_battle_lab.menu) {
        if (cursor != before) {
            developer_moved(before);
        }
        if (developer_shown.unfinished) {
            developer_step();
        }
    }
    last_menu = 9;
    if (palette_dirty) {
        platform_copy32(palette, faded, 128);
        platform_queue_copy(faded, (volatile void *)0x05000000, 128);
        palette_dirty = 0;
    }
    if (!bitmap_unfinished) {
        page_base = (uint8_t *)(page_base == (uint8_t *)0x06000000u ? 0x0600A000u : 0x06000000u);
        platform_copy32(menu_cache, page_base, 240 * 160 / 4);
    }
    g_video.dispcnt = (uint16_t)(0x0404 | (page_base == (uint8_t *)0x0600A000u ? 0x10 : 0));
    g_video.bgcnt[2] = 0;
    g_video.scroll[2][0] = g_video.scroll[2][1] = 0;
    g_video.bldcnt = g_video.bldalpha = g_video.bldy = 0;
    g_debug[16] = g_video.dispcnt & 0x10;
}
#endif

/* Standalone original time tunnel. Flat-color affine tiles reproduce Mode7;
   a second affine layer masks OBJ rays only where the source BG is transparent.
   DMA0 updates both matrices, reference points and window on every scanline. */
/* Cold: not inlined into render_frame, which lives in IWRAM. */
static __attribute__((noinline)) void gate_frame(WorldState *w)
{
    field_rgb_loaded = 0;
    const CtGateWarp *g = &w->gate;
    unsigned i;
    if (vram_mode != VRAM_GATE) {
        platform_video_blank();
        for (i = 0; i < 128; i++) {
            platform_fill32(i * 0x01010101u, (volatile void *)(0x06000000u + i * 64u), 16);
        }
        platform_fill32(0, (volatile void *)0x06004000, 0x2000 / 4);
        platform_fill32(0x81818181u, (volatile void *)0x06004000, 16);
        platform_copy32(ctGateMap, (volatile void *)0x06008000, 0x4000 / 4);
        platform_copy32(ctGateObjTiles, OBJ_TILES, sizeof ctGateObjTiles / 4);
        for (i = 0; i < 128; i++) {
            oam_sorted[i * 4] = 0x0200;
            oam_sorted[i * 4 + 1] = oam_sorted[i * 4 + 2] = oam_sorted[i * 4 + 3] = 0;
        }
        memcpy(oam_sorted, ctGateObjects, sizeof ctGateObjects);
        platform_queue_copy(oam_sorted, (volatile void *)0x07000000, sizeof oam_sorted / 4);
        vram_mode = VRAM_GATE;
        loaded = 0;
        last_menu = 0xff;
    }
    memset(faded, 0, sizeof faded);
    for (i = 0; i < 128; i++) {
        faded[i] = g->shown_palette[i];
        faded[256 + i] = g->shown_palette[128 + i];
    }
    if (g->brightness < 15) {
        unsigned evy = 16 - g->brightness * 16 / 15, k;
        /* FF83 pulses INIDISP while the tunnel still uses alpha blending.
           GBA has one colour-effect unit, so apply the existing field fade
           curve to the palettes before its alpha stage. Rounding may differ
           from the SNES's post-composite brightness operation. */
        for (i = 0; i < 128; i++) {
            for (k = 0; k < 2; k++) {
                unsigned at = i + k * 256, c = faded[at], r = c & 31, green = (c >> 5) & 31,
                         b = (c >> 10) & 31;
                faded[at] =
                    (uint16_t)((r - ((r * evy) >> 4)) | ((green - ((green * evy) >> 4)) << 5) |
                               ((b - ((b * evy) >> 4)) << 10));
            }
        }
    }
    faded[0] = faded[129] = 0;
    platform_queue_copy(faded, (volatile void *)0x05000000, sizeof faded / 4);
    gate_page ^= 1;
    gate_warp_raster(g, gate_lines[gate_page]);
    g_video.win0h = 0;
    g_video.affine_window = gate_lines[gate_page][0];
    g_video.bgcnt[0] = g_video.bgcnt[1] = 0;
    g_video.bgcnt[2] = 0xf080;
    g_video.bgcnt[3] = 0xf085;
    g_video.dispcnt = 0x1c42;
    g_video.winin = 0x3c;
    g_video.winout = 0;
    g_video.win0v = 160;
    if (g->window == 3) {
        g_video.dispcnt |= 0x2000;
    } else if (g->window == 2) {
        g_video.dispcnt |= 0x2000;
        g_video.winin = 0;
        g_video.winout = 0x3c;
    }
    if (g->blank || g->window == 8) {
        g_video.dispcnt = 0;
        g_video.affine_window = 0;
    }
    g_video.bldcnt = 0x1044;
    g_video.bldalpha = 0x0808;
    g_video.bldy = 0;
    g_render_profile[7] = g->brightness;
    /* Brightness0 is also the initial poll frame. */
    if (!g->brightness) {
        g_video.dispcnt = 0;
    }
    g_debug[16] = 0;
}
