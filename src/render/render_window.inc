/* Part of render.c (the dialogue window): included there, never compiled alone. */
#include "dialogue_control.h"
/* ----------------------------------------------------------- window -- */
static char last_dialogue[EVENT_TEXT_CAPACITY];
static uint16_t last_view = 0xffff, last_scene = 0xffff;
static uint8_t last_choice = 0xff, last_special = 0xff, last_menu = 0xff, window_kind;

static unsigned last_shop_gold = 0xffffffffu, last_shop_key = 0xffffffffu, window_key;
static uint8_t last_shop_quantity, last_shop_described;

enum {
    WINDOW_NONE,
    WINDOW_DIALOGUE,
    WINDOW_FAULT,
    WINDOW_FRONTIER,
    WINDOW_BATTLE,
    WINDOW_WORLD,
    WINDOW_TREASURE
};

/* Dialogue layout always follows canvas_flip, so it always uses the small
   font. Keep these lookups inline in ROM rather than crossing the ARM/IWRAM
   glyph_width veneer several times per character on a newly opened page. */
/* An item-type icon (codes DIALOGUE_ICON_FIRST..+15) advances by its drawn
   columns and ICON_NAME_GAP blank columns, so the name follows close by. */
enum { ICON_NAME_GAP = 2, WINDOW_CAP_BOTTOM = 5, MENU_CAP_BOTTOM = 6 };

static int is_dialogue_icon(unsigned c)
{
    return c - DIALOGUE_ICON_FIRST < SHOP_ICON_COUNT;
}

static unsigned icon_advance(unsigned c)
{
    const uint8_t *icon = ct_shop_icons[c - DIALOGUE_ICON_FIRST];
    unsigned row, col, right = 0;
    for (row = 0; row < 8; row++) {
        for (col = right; col < 8; col++) {
            if (icon[row * 8 + col]) {
                right = col + 1;
            }
        }
    }
    return right + ICON_NAME_GAP;
}

/* The y offset that centres an icon's drawn rows (shop code) on the
   capitals beside it, which fill rows 0..cap_bottom: WINDOW_CAP_BOTTOM in
   the window font, MENU_CAP_BOTTOM in the menu font. Codes outside the
   icon range draw nothing and need none. */
static int icon_centre_dy(unsigned code, int cap_bottom)
{
    const uint8_t *icon;
    int row, col, top = -1, bottom = -1;
    if (code - SHOP_ICON_FIRST >= SHOP_ICON_COUNT) {
        return 0;
    }
    icon = ct_shop_icons[code - SHOP_ICON_FIRST];
    for (row = 0; row < 8; row++) {
        for (col = 0; col < 8; col++) {
            if (icon[row * 8 + col]) {
                if (top < 0) {
                    top = row;
                }
                bottom = row;
            }
        }
    }
    return top < 0 ? 0 : (cap_bottom - top - bottom) / 2;
}

static inline __attribute__((always_inline)) unsigned dialogue_width(unsigned c)
{
    if (is_dialogue_icon(c)) {
        return icon_advance(c);
    }
    return ct_ui_font_small[ui_font_index(c)].width + 1u;
}

static void shop_icon(unsigned code, int x, int y, uint8_t ink);

static void dialogue_glyph(int x, int y, unsigned c)
{
    if (is_dialogue_icon(c)) {
        unsigned code = SHOP_ICON_FIRST + c - DIALOGUE_ICON_FIRST;
        shop_icon(code, x, y + icon_centre_dy(code, WINDOW_CAP_BOTTOM), INK);
    } else {
        glyph(x, y, c, INK);
    }
}

static inline __attribute__((always_inline)) unsigned word_width(const char *p)
{
    unsigned width = 0;
    while (*p && *p != ' ' && *p != '\n' && *p != '\r' && *p != INDENT_MARK &&
           !dialogue_is_pause((unsigned char)*p)) {
        width += dialogue_width((unsigned char)*p++);
    }
    return width;
}

/* The eyes of the enemy whose words the battle's message window shows, or 0. They
   borrow the last palette the actors have in a battle. */
enum { HUD_FACE_PALETTE = FACE_PALETTE - 1 };

static const CtBattleFace *hud_face;

/* Pages holding a battle message exactly as hud_message drew it (bit = page);
   a page loses it as soon as it is drawn on again. */
static uint8_t hud_message_pages;

static void canvas_flip(int x, int y)
{
    window_page ^= 1;
    surface_window = 1;
    window_x = x;
    window_y = y;
    hud_message_pages &= (uint8_t)~(1u << window_page);
    canvas = (volatile uint32_t *)(OBJ_TILES + window_page * 256 * 32);
}

/* Config "Window Color" ($2991 bits 0-2), read each frame; the window
   palettes 14/15 hold palette_colour's dialogue colours unless a battle or
   world label replaced them. A notice leaves PALETTE_COLOUR_NONE. */
enum { PALETTE_COLOUR_NONE = 0xff };

static uint8_t window_colour, palette_colour = PALETTE_COLOUR_NONE;

static void window_palette(void)
{
    if (window_kind == WINDOW_WORLD || window_kind == WINDOW_BATTLE ||
        palette_colour != window_colour) {
        memcpy(palette + 256 + WINDOW_PALETTE * 16, ct_window_palette[window_colour], 64);
        palette_colour = window_colour;
        palette_dirty = 1;
    }
}

enum {
    WINDOW_OBJ_EDGE = 64,
    WINDOW_TILE_EDGE = 8,
    WINDOW_OBJ_TILES = WINDOW_OBJ_EDGE / WINDOW_TILE_EDGE,
    WINDOW_OBJ_WORDS = WINDOW_OBJ_EDGE * WINDOW_OBJ_TILES,
    DIALOGUE_THEMES = 8,
    DIALOGUE_COLUMNS = CT_WINDOW_W / WINDOW_OBJ_EDGE,
    DIALOGUE_VISIBLE_WORDS = CT_WINDOW_H * WINDOW_OBJ_TILES,
};

extern const uint32_t ct_dialogue_window_words[DIALOGUE_THEMES][DIALOGUE_COLUMNS]
                                              [DIALOGUE_VISIBLE_WORDS];

/* The dialogue box as it opened: 192 pixels wide and centred, or with portraits
   on the whole width of the screen, its text beside the speaker's face. The width
   stays while the box is open. */
enum {
    WIDE_WINDOW_W = 240,
    WIDE_COLUMNS = 4,
    WIDE_EDGE_COLUMN = 3,
    TEXT_MARGIN = 7,
    PORTRAIT_LEFT = 6,
    PORTRAIT_TOP = (CT_WINDOW_H - CT_PORTRAIT_SIZE) / 2,
    PORTRAIT_TEXT_LEFT = PORTRAIT_LEFT + CT_PORTRAIT_SIZE + 5,
    PORTRAIT_TILE_COLUMNS = CT_PORTRAIT_SIZE / WINDOW_TILE_EDGE,
    PORTRAIT_TILE_WORDS = CT_PORTRAIT_WORDS * WINDOW_TILE_EDGE * WINDOW_TILE_EDGE /
                          (CT_PORTRAIT_SIZE * CT_PORTRAIT_SIZE),
    PORTRAIT_HALF = CT_PORTRAIT_SIZE / 2,
    /* The wide window's last two columns have no OBJ below the box, so the
       face's halves sit there, one in each, and turn over with the page. */
    PORTRAIT_TILE = DIALOGUE_VISIBLE_WORDS / 8,
    PORTRAIT_UPPER_COLUMN = WIDE_EDGE_COLUMN,
    PORTRAIT_LOWER_COLUMN = WIDE_EDGE_COLUMN - 1
};

static uint8_t dialogue_wide;
static int16_t dialogue_face = DIALOGUE_NO_PORTRAIT;

static unsigned dialogue_columns(void)
{
    return dialogue_wide ? WIDE_COLUMNS : DIALOGUE_COLUMNS;
}

static int dialogue_left(void)
{
    return dialogue_wide ? 0 : WINDOW_X;
}

static int dialogue_width_pixels(void)
{
    return dialogue_wide ? WIDE_WINDOW_W : CT_WINDOW_W;
}

static int dialogue_text_left(void)
{
    return dialogue_left() + (dialogue_face >= 0 ? PORTRAIT_TEXT_LEFT : TEXT_MARGIN);
}

static const uint32_t *dialogue_template(unsigned column)
{
    if (!dialogue_wide) {
        return ct_dialogue_window_words[window_colour][column];
    }
    return column == WIDE_EDGE_COLUMN ? ct_wide_window_edge[window_colour]
                                      : ct_dialogue_window_words[window_colour][column != 0];
}

/* Window rows [r0,r1) of the speaker's face: drawn, or cleared. */
static void dialogue_face_rows(int r0, int r1, int show)
{
    if (dialogue_face < 0) {
        return;
    }
    const uint32_t *source = ct_dialogue_portraits[dialogue_face].tiles;
    int first = r0 > PORTRAIT_TOP ? r0 - PORTRAIT_TOP : 0;
    int last = r1 - PORTRAIT_TOP < CT_PORTRAIT_SIZE ? r1 - PORTRAIT_TOP : CT_PORTRAIT_SIZE;

    for (int row = first; row < last; ++row) {
        enum { ROW_WORDS = PORTRAIT_TILE_WORDS / WINDOW_TILE_EDGE };
        const uint32_t *pixels = source + (row / WINDOW_TILE_EDGE * PORTRAIT_TILE_COLUMNS) *
                                              PORTRAIT_TILE_WORDS +
                                 row % WINDOW_TILE_EDGE * ROW_WORDS;
        int lower = row >= PORTRAIT_HALF;
        int half_row = lower ? row - PORTRAIT_HALF : row;
        volatile uint32_t *dest =
            canvas + (lower ? PORTRAIT_LOWER_COLUMN : PORTRAIT_UPPER_COLUMN) * WINDOW_OBJ_WORDS +
            DIALOGUE_VISIBLE_WORDS +
            half_row / WINDOW_TILE_EDGE * PORTRAIT_TILE_COLUMNS * PORTRAIT_TILE_WORDS +
            half_row % WINDOW_TILE_EDGE * ROW_WORDS;
        for (unsigned column = 0; column < PORTRAIT_TILE_COLUMNS; ++column) {
            dest[0] = show ? pixels[0] : 0;
            dest[1] = show ? pixels[1] : 0;
            pixels += PORTRAIT_TILE_WORDS;
            dest += PORTRAIT_TILE_WORDS;
        }
    }
}

/* The template holds the 40 drawn rows from each 64-pixel OBJ column. */
static void window_visible_canvas(int clear)
{
    for (unsigned column = 0; column < dialogue_columns(); ++column) {
        volatile uint32_t *dest = canvas + column * WINDOW_OBJ_WORDS;
        if (clear) {
            platform_fill32(0, dest, DIALOGUE_VISIBLE_WORDS);
        } else {
            platform_copy32(dialogue_template(column), dest, DIALOGUE_VISIBLE_WORDS);
        }
        /* The OBJs show all 64 rows; below the box they fall off the
           screen only while it sits at the bottom. At the top the rows
           under it must be transparent. */
        platform_fill32(0, dest + DIALOGUE_VISIBLE_WORDS,
                        WINDOW_OBJ_WORDS - DIALOGUE_VISIBLE_WORDS);
    }
}

/* Every window starts as the empty SNES-style box, copied from ROM. */
static void window_begin(void)
{
    window_palette();
    dialogue_wide = 0;
    canvas_flip(WINDOW_X, WINDOW_Y);
    window_visible_canvas(0);
}

static void window_end(uint8_t kind)
{
    surface_window = 0;
    window_kind = kind;
    window_base = window_page * 256;
}

/* Choice pointer: a small white arrowhead with the font's shadow. The text
   window's layout runs once per page, so it stays Thumb in ROM; the glyph
   and fill writes it calls are the IWRAM part. */
static void choice_cursor(int x, int y)
{
    int row;
    for (row = 0; row < 5; row++) {
        int width = 3 - (row < 2 ? 2 - row : row - 2);
        if (surface_window) {
            window_rect(x, y + row, x + width, y + row + 1, TEXT_BODY);
            window_rect(x + width, y + row, x + width + 1, y + row + 1, TEXT_SHADOW);
        } else {
            for (int column = 0; column < width; ++column) {
                pixel(x + column, y + row, INK);
            }
            pixel(x + width, y + row, SHADOW);
        }
    }
}

/* Dialogue window, timed against the SNES (mom-after-name oracle replay):
   a new window opens empty, growing DIALOGUE_STEP lines above and below its
   centre line each frame, then types one character a frame (a line break
   takes a frame too); A is ignored until the page is complete. Closing
   crops the same way. Each step only touches the visible page: the rows
   it uncovers are copied back from the ROM template or cleared, and a typed
   character is one glyph, so no frame redraws the window. */
enum {
    DIALOGUE_STEP = 4,
    DIALOGUE_HALF = CT_WINDOW_H / 2,
    DIALOGUE_GLYPHS = 240, /* A full page of the wide window reaches 209. */
    DIALOGUE_LINES = 4
};

static uint16_t dialogue_pause;
/* Frames and characters typed since the page opened or last paused. */
static uint16_t dialogue_typing_frames;
static uint8_t dialogue_typing_chars;
static uint8_t dialogue_band, dialogue_closing;
/* The open box's offset from its bottom place: 0, or up to the top. */
static int16_t dialogue_dy;
static uint8_t typed_x[DIALOGUE_GLYPHS], typed_line[DIALOGUE_GLYPHS], typed_char[DIALOGUE_GLYPHS];
static unsigned typed_count, typed_done;
static int dialogue_choice_y;
/* Where the page's text starts, from the window's left edge. */
static uint8_t dialogue_text_x;
static uint8_t last_choice_page;
/* Read-only native page/cursor evidence for actual-video regressions:
   magic, source end, cursor Y, shown, view/next offsets, typed total/done,
   and whether this original page owns the choice operands. */
volatile uint32_t g_dialogue_debug[9];

/* The side C0:1FCD picks as a box opens ($26: 1 top, 2 bottom). C1/C3 ask
   for the top and C2/C4 the bottom; BB/C0 leave it to the speaker:
   C0:1FDD reads the speaker's screen Y ($0A80,x, the feet less the view
   top, which C0:AB9C keeps) and puts the box at the top when its low byte
   is 128 or more. The overworld has no source view; there the speaker's
   row in the GBA view is scaled from 160 to 224 lines. */
static int dialogue_source_top(const WorldState *w)
{
    const EventVm *v = &w->events;
    unsigned op = v->dialogue_op;
    const EventActor *speaker;
    int screen_y;

    if (op == 0xC1 || op == 0xC3) {
        return 1;
    }
    if (op == 0xC2 || op == 0xC4) {
        return 0;
    }
    if (v->dialogue_actor >= v->actor_count) {
        return 0;
    }
    speaker = v->actors + v->dialogue_actor;
    if (w->scene->world_map) {
        return (speaker->y - w->camera_y) * 224 >= 128 * 160;
    }
    screen_y = (int)(speaker->fixed_y >> 4) - event_source_camera(v, 1);
    return (screen_y & 0x80) != 0;
}

/* An actor's opaque rows relative to its feet, from its standing frame
   (assembly 0); the ordinary 40-pixel actor allowance when that frame is
   empty. Sprite boxes are padded well past the drawn pixels. */
enum { ACTOR_ALLOWANCE_TOP = -40, ACTOR_ALLOWANCE_BOTTOM = 4 };

static void dialogue_actor_rows(const CtOpeningSprite *s, int *top, int *bottom)
{
    unsigned frame = s->assembly_frames[0];

    *top = ACTOR_ALLOWANCE_TOP;
    *bottom = ACTOR_ALLOWANCE_BOTTOM;
    if (frame < s->frame_count) {
        const uint8_t *b = s->frame_bounds + frame * 4;
        if (b[3] > b[1] && b[2] > b[0]) {
            *top = (int)b[1] - s->anchor_y;
            *bottom = (int)b[3] - s->anchor_y;
        }
    }
}

/* Drawn actors that rows [top,bottom) of the GBA view would hide at least
   half of. A box clipping only the feet, often behind a floor ledge
   already, leaves the actor in view. */
static unsigned dialogue_covered_actors(const WorldState *w, int top, int bottom)
{
    unsigned covered = 0;

    for (unsigned i = 0; i < w->events.actor_count; ++i) {
        const EventActor *a = w->events.actors + i;
        const CtOpeningSprite *s;
        unsigned si;
        int screen_x, screen_y, rows_top, rows_bottom, hidden;

        if (!a->defined || !a->visible || a->dead || !a->positioned) {
            continue;
        }
        si = w->scene->world_map            ? mini_sprite_index
             : a->sprite < FIELD_SPRITE_IDS ? sprite_lookup[a->sprite]
                                            : 0xffff;
        if (si >= ct_opening_sprite_count) {
            continue;
        }
        s = ct_opening_sprites + si;
        actor_to_screen(w, a, &screen_x, &screen_y);
        screen_x -= s->anchor_x;
        if (screen_x + s->width <= 0 || screen_x >= 240) {
            continue;
        }
        dialogue_actor_rows(s, &rows_top, &rows_bottom);
        rows_top += screen_y;
        rows_bottom += screen_y;
        hidden = (rows_bottom < bottom ? rows_bottom : bottom) - (rows_top > top ? rows_top : top);
        if (hidden > 0 && hidden * 2 >= rows_bottom - rows_top) {
            ++covered;
        }
    }
    return covered;
}

/* The GBA view crops the SNES view, so the side the SNES chose can cover
   an actor its own box left in view (the 600 A.D. castle hall's Queen on
   the stairs). The box keeps the source side unless the other edge hides
   fewer drawn actors. The Archaeofangs speak through an object without a
   picture and the party outnumbers them, so their room keeps the source
   side, which leaves the pair in view. */
static int dialogue_opens_at_top(const WorldState *w)
{
    enum { ARCHAEOFANG_SCENE = 555 };

    int top = dialogue_source_top(w);

    if (w->events.scene == ARCHAEOFANG_SCENE) {
        return top;
    }
    unsigned at_top = dialogue_covered_actors(w, 0, CT_WINDOW_H);
    unsigned at_bottom = dialogue_covered_actors(w, WINDOW_Y, 160);

    if (top && at_top > at_bottom) {
        return 0;
    }
    if (!top && at_bottom > at_top) {
        return 1;
    }
    return top;
}

/* The open box's vertical offset on screen, after any L/R swap. */
static int dialogue_window_dy(const WorldState *w)
{
    if (!w->dialogue_side_swap) {
        return dialogue_dy;
    }
    return dialogue_dy ? 0 : -WINDOW_Y;
}

/* Rows [r0,r1) of the window: back from the template, or cleared. */
static void dialogue_rows(int r0, int r1, int restore)
{
    if (r0 < 0) {
        r0 = 0;
    }
    if (r1 > CT_WINDOW_H) {
        r1 = CT_WINDOW_H;
    }
    dialogue_face_rows(r0, r1, restore);
    if (!restore) {
        window_rect(dialogue_left(), WINDOW_Y + r0, dialogue_left() + dialogue_width_pixels(),
                    WINDOW_Y + r1, 0);
        return;
    }
    for (unsigned column = 0; column < dialogue_columns(); ++column) {
        const uint32_t *template = dialogue_template(column);
        volatile uint32_t *dest = canvas + column * WINDOW_OBJ_WORDS;
        for (int row = r0; row < r1; ++row) {
            unsigned row_base = (row & ~(WINDOW_TILE_EDGE - 1u)) * WINDOW_OBJ_TILES +
                                (row & (WINDOW_TILE_EDGE - 1u));
            for (unsigned x = 0; x < WINDOW_OBJ_EDGE; x += WINDOW_TILE_EDGE) {
                dest[row_base + x] = template[row_base + x];
            }
        }
    }
}

/* The face borrows the palettes from PORTRAIT_PALETTE on from the actors while the
   box shows it. */
static int dialogue_borrows_palette(void)
{
    return window_kind == WINDOW_DIALOGUE && dialogue_face >= 0;
}

static unsigned field_actor_palettes(const WorldState *w)
{
    if (w->battle.phase) {
        return hud_face ? HUD_FACE_PALETTE : FACE_PALETTE;
    }
    return dialogue_borrows_palette() ? PORTRAIT_PALETTE : ACTOR_PALETTES;
}

/* Whether the last frame's actors leave too few palettes to lend. An actor without one
   is not drawn, so a crowded room keeps its people and the box goes without a face. */
static int actors_need_palettes(unsigned lent_from, unsigned end)
{
    unsigned used = 0;

    if (actor_palettes < lent_from) {
        return 0;
    }
    for (unsigned i = 0; i < end; ++i) {
        used += palette_stamp[i] == obj_stamp - 1;
    }
    return used > lent_from;
}

/* Take the palettes from `lent_from` up to `end` from the actors. */
static void actor_palettes_lend(unsigned lent_from, unsigned end)
{
    actor_without_palette = 0;
    if (actor_palettes > lent_from) {
        actor_palettes = lent_from;
    }
    for (unsigned i = lent_from; i < end; ++i) {
        palette_sprite[i] = 0xffffffffu;
        palette_stamp[i] = 0;
    }
}

/* Choose the face of the page being laid out. Its palettes are written only when
   another face, or none, was there before. */
static void dialogue_face_choose(const WorldState *w)
{
    int borrowed = dialogue_borrows_palette();
    int face = dialogue_wide && !w->battle.phase ? dialogue_portrait(&w->events)
                                                 : DIALOGUE_NO_PORTRAIT;

    if (face >= 0 && !borrowed && actors_need_palettes(PORTRAIT_PALETTE, ACTOR_PALETTES)) {
        face = DIALOGUE_NO_PORTRAIT;
    }
    if (face >= 0 && borrowed && face == dialogue_face) {
        return;
    }
    dialogue_face = (int16_t)face;
    if (face < 0) {
        return;
    }
    actor_palettes_lend(PORTRAIT_PALETTE, ACTOR_PALETTES);
    memcpy(palette + 256 + CT_PORTRAIT_FIRST_COLOUR, ct_dialogue_portraits[face].colours,
           sizeof(ct_dialogue_portraits[face].colours));
    palette_dirty = 1;
}

/* Someone who walks in while the box is open and finds no palette takes them back. */
static void dialogue_face_yield(void)
{
    if (dialogue_face >= 0 && actor_without_palette) {
        dialogue_face_rows(0, CT_WINDOW_H, 0);
        dialogue_face = DIALOGUE_NO_PORTRAIT;
    }
}

/* Whether the last of `count` typed characters closes a sentence. */
static int dialogue_sentence_ends(unsigned count)
{
    if (count > 1 && (typed_char[count - 1] == '"' || typed_char[count - 1] == '\'')) {
        --count;
    }
    if (!count) {
        return 0;
    }
    unsigned c = typed_char[count - 1];
    return c == '.' || c == '!' || c == '?';
}

/* Lay out the page. A page that needs another window leaves it whole
   sentences where it can (tools/dialogue_layout.py, windows). Typed pages
   record their characters for dialogue_step; an instant page (a choice moved
   on a finished page) draws them now. */
static __attribute__((optimize("O2"))) void prepare_dialogue(WorldState *w, int instant)
{
    const EventVm *v = &w->events;
    const char *s = v->dialogue_text;
    unsigned p = w->dialogue_view_offset, line = 0, original_line = 0, q, n = 0;
    int choice_y = -1, line_start = 1, wrapped = 0;
    int choices = event_dialogue_choice_page(v);
    unsigned sentence_offset = 0, sentence_count = 0;
    int fresh = window_kind != WINDOW_DIALOGUE || !dialogue_band;
    if (fresh) {
        dialogue_wide = !settings_get(v->system, CT_SETTING_PORTRAITS);
    }
    if (!instant) {
        dialogue_face_choose(w);
    }
    int box_left = dialogue_left(), text_left = dialogue_text_left();
    int text_right = box_left + dialogue_width_pixels() - TEXT_MARGIN;
    int x = text_left, left = text_left, wrap = text_left;
    window_palette();
    canvas_flip(box_left, WINDOW_Y);
    if (fresh) {
        /* The side is chosen once, as the box opens, and an L/R swap
           belongs to the window it was pressed on. */
        dialogue_dy = (int16_t)(dialogue_opens_at_top(w) ? -WINDOW_Y : 0);
        w->dialogue_side_swap = 0;
        dialogue_band = 0;
        window_visible_canvas(1);
    } else {
        window_visible_canvas(0);
        dialogue_face_rows(0, CT_WINDOW_H, 1);
        dialogue_rows(0, DIALOGUE_HALF - dialogue_band, 0);
        dialogue_rows(DIALOGUE_HALF + dialogue_band, CT_WINDOW_H, 0);
    }
    dialogue_closing = 0;
    {
        unsigned i;
        for (i = 0; i < p; i++) {
            if (s[i] == '\n' || s[i] == '\r') {
                original_line++;
            }
        }
    }
    /* A page opening with a speaker ("MOM: ...") wraps its first line under
       the indent, like the original's indented continuation lines. */
    for (q = p; s[q] && s[q] != ' ' && s[q] != '\n'; q++) {}
    if (q > p && s[q - 1] == ':') {
        wrap = text_left + INDENT;
    }
    while (s[p] && line < DIALOGUE_LINES && n < DIALOGUE_GLYPHS) {
        unsigned c = (unsigned char)s[p], advance;
        int choice = choices && original_line >= v->choice_first && original_line <= v->choice_last;
        /* Choice lines leave room for the pointer, as their indent does on the SNES. */
        if (line_start && choice && x < text_left + INDENT) {
            x = left = text_left + INDENT;
        }
        line_start = 0;
        if (c == '\r') {
            /* A logical choice row need not reserve an empty display row. */
            ++p;
            ++original_line;
            line_start = 1;
            continue;
        }
        if (dialogue_is_pause(c)) {
            typed_x[n] = (uint8_t)(((s[p + 1] - 'A') << 4) | (s[p + 2] - 'A'));
            typed_line[n] = (uint8_t)line;
            typed_char[n++] = (uint8_t)c;
            p += 3;
            continue;
        }
        /* After a wrap, an indented continuation line flows on from the
           wrapped words instead of leaving them alone on a line. */
        if (c == '\n' && wrapped && !choices && s[p + 1] == INDENT_MARK) {
            p += 2;
            original_line++;
            x += (int)dialogue_width(' ');
            continue;
        }
        if (c == '\n') {
            p++;
            line++;
            x = left = wrap = text_left;
            original_line++;
            line_start = 1;
            wrapped = 0;
            typed_char[n++] = 0;
            continue;
        }
        if (c == INDENT_MARK) {
            p++;
            if (x < text_left + INDENT) {
                x = left = wrap = text_left + INDENT;
            }
            continue;
        }
        if (c == ' ' && line && dialogue_sentence_ends(n)) {
            sentence_offset = p + 1;
            sentence_count = n;
        }
        if (x == left && c == ' ') {
            p++;
            continue;
        }
        advance = dialogue_width(c);
        /* A space past the right edge ends the row undrawn; the next word wraps. */
        if (c == ' ' && x + (int)advance > text_right) {
            x += (int)advance;
            ++p;
            continue;
        }
        /* A line too long for the window continues at that line's indent. */
        if (c != ' ' &&
            (p == w->dialogue_view_offset || s[p - 1] == ' ' || s[p - 1] == '\n' ||
             s[p - 1] == INDENT_MARK) &&
            x > left && x + (int)word_width(s + p) > text_right) {
            line++;
            x = left = wrap;
            wrapped = 1;
            if (line >= DIALOGUE_LINES) {
                break;
            }
        }
        if (x + (int)advance > text_right) {
            line++;
            x = left = wrap;
            wrapped = 1;
            if (line >= DIALOGUE_LINES) {
                break;
            }
        }
        if (choices && original_line == v->choice_line && choice_y < 0) {
            choice_y = TEXT_TOP + (int)line * LINE_PITCH;
        }
        typed_x[n] = (uint8_t)(x - box_left);
        typed_line[n] = (uint8_t)line;
        typed_char[n++] = (uint8_t)c;
        x += (int)advance;
        p++;
    }
    while (s[p] == '\n' || s[p] == '\r' || s[p] == ' ' || s[p] == INDENT_MARK) {
        p++;
    }
    if (s[p] && sentence_offset && !choices) {
        p = sentence_offset;
        n = sentence_count;
        while (s[p] == ' ') {
            ++p;
        }
    }
    w->dialogue_next_offset = s[p] ? (uint16_t)p : 0;
    typed_count = n;
    typed_done = 0;
    dialogue_choice_y = choice_y;
    dialogue_text_x = (uint8_t)(text_left - box_left);
    dialogue_pause = 0;
    dialogue_typing_frames = 0;
    dialogue_typing_chars = 0;
    w->notice_frames = 0;
    g_dialogue_debug[0] = 0x474c4443;
    g_dialogue_debug[1] = v->dialogue_offset;
    g_dialogue_debug[2] = (uint32_t)choice_y;
    g_dialogue_debug[3] = 0;
    g_dialogue_debug[4] = w->dialogue_view_offset;
    g_dialogue_debug[5] = w->dialogue_next_offset;
    g_dialogue_debug[6] = typed_count;
    g_dialogue_debug[7] = 0;
    g_dialogue_debug[8] = (uint32_t)choices;
    w->dialogue_typing = 1;
    if (instant) {
        for (; typed_done < typed_count; typed_done++) {
            if (typed_char[typed_done] > ' ') {
                dialogue_glyph(window_x + typed_x[typed_done],
                               TEXT_TOP + typed_line[typed_done] * LINE_PITCH,
                               typed_char[typed_done]);
            }
        }
        if (dialogue_choice_y >= 0) {
            choice_cursor(window_x + dialogue_text_x + 2, dialogue_choice_y + 1);
            g_dialogue_debug[3] = 1;
        }
        g_dialogue_debug[7] = typed_done;
        w->dialogue_typing = 0;
        w->dialogue_shown = v->dialogue_offset + 1u;
    }
    window_end(WINDOW_DIALOGUE);
    memcpy(last_dialogue, s, strlen(s) + 1);
    last_view = w->dialogue_view_offset;
    last_choice = v->choice_line;
    last_special = v->special_active;
    last_choice_page = (uint8_t)choices;
}

/* Magus's speeches before his fight are timed to the entrance of his theme
   (docs/battle-stage.md, "The music before the fight"), so in his scene a
   pause gives back or takes up what the text speed changed: every timed page
   lasts as long as at Normal, one character a frame. */
static unsigned dialogue_hold_frames(const WorldState *w, unsigned control, unsigned count)
{
    unsigned hold = dialogue_pause_frames(control, count);
    unsigned typed = dialogue_typing_frames;
    unsigned normal = dialogue_typing_chars + 1u; /* The pause itself takes a frame. */

    dialogue_typing_frames = 0;
    dialogue_typing_chars = 0;
    if (w->scene->id != BATTLE_STAGE_SCENE) {
        return hold;
    }
    return hold + normal > typed ? hold + normal - typed : 0;
}

/* One frame of an open dialogue window: grow until fully open, then type
   the next characters at the Config text speed; the choice pointer follows
   the last one. */
static void dialogue_step(WorldState *w)
{
    static uint8_t dialogue_slow;
    unsigned speed, n;
    if (dialogue_band < DIALOGUE_HALF) {
        dialogue_rows(DIALOGUE_HALF - dialogue_band - DIALOGUE_STEP, DIALOGUE_HALF - dialogue_band,
                      1);
        dialogue_rows(DIALOGUE_HALF + dialogue_band, DIALOGUE_HALF + dialogue_band + DIALOGUE_STEP,
                      1);
        dialogue_band += DIALOGUE_STEP;
        return;
    }
    if (!w->dialogue_typing) {
        return;
    }
    /* C0/21A8 holds count*15 frames; DS ARM9:02038588 uses count*32.
       Both hold at every text speed, and A does not cut them short. */
    if (dialogue_pause) {
        --dialogue_pause;
        return;
    }
    /* Config text speed (a GBA addition): Normal is the SNES rate. */
    speed = settings_get(w->events.system, CT_SETTING_TEXT_SPEED);
    ++dialogue_typing_frames;
    if (speed == CT_TEXT_SLOW && (++dialogue_slow & 1)) {
        return;
    }
    n = speed == CT_TEXT_INSTANT ? typed_count : speed == CT_TEXT_FAST ? 2u : 1u;
    surface_window = 1;
    for (; n && typed_done < typed_count; n--) {
        unsigned c = typed_char[typed_done];
        if (dialogue_is_pause(c)) {
            dialogue_pause = (uint16_t)dialogue_hold_frames(w, c, typed_x[typed_done++]);
            break;
        }
        if (c > ' ') {
            dialogue_glyph(window_x + typed_x[typed_done],
                           TEXT_TOP + typed_line[typed_done] * LINE_PITCH, c);
        }
        ++typed_done;
        ++dialogue_typing_chars;
    }
    if (typed_done >= typed_count && !dialogue_pause) {
        if (dialogue_choice_y >= 0) {
            choice_cursor(window_x + dialogue_text_x + 2, dialogue_choice_y + 1);
            g_dialogue_debug[3] = 1;
        }
        w->dialogue_typing = 0;
        w->dialogue_shown = w->events.dialogue_offset + 1u;
    }
    g_dialogue_debug[7] = typed_done;
    surface_window = 0;
}

/* One closing frame: crop DIALOGUE_STEP lines from each side. */
static void dialogue_close_step(void)
{
    g_dialogue_debug[3] = 0;
    if (dialogue_band > DIALOGUE_STEP) {
        dialogue_band -= DIALOGUE_STEP;
        dialogue_rows(DIALOGUE_HALF - dialogue_band - DIALOGUE_STEP, DIALOGUE_HALF - dialogue_band,
                      0);
        dialogue_rows(DIALOGUE_HALF + dialogue_band, DIALOGUE_HALF + dialogue_band + DIALOGUE_STEP,
                      0);
    } else {
        dialogue_band = 0;
        dialogue_closing = 0;
        window_kind = WINDOW_NONE;
    }
}
