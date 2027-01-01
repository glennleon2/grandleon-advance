/* Part of render.c (the dialogue window): included there, never compiled alone. */
#include "dialogue_control.h"
/* ----------------------------------------------------------- window -- */
static uint8_t page_speaker;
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

/* The battle's message line and the notices use the small window font. */
static inline __attribute__((always_inline)) unsigned notice_width(unsigned c)
{
    if (is_dialogue_icon(c)) {
        return icon_advance(c);
    }
    return ct_ui_font_small[ui_font_index(c)].width + 1u;
}

static void shop_icon(unsigned code, int x, int y, uint8_t ink);

static void notice_glyph(int x, int y, unsigned c)
{
    if (is_dialogue_icon(c)) {
        unsigned code = SHOP_ICON_FIRST + c - DIALOGUE_ICON_FIRST;
        shop_icon(code, x, y + icon_centre_dy(code, WINDOW_CAP_BOTTOM), INK);
    } else {
        glyph(x, y, c, INK);
    }
}

/* The message window has its own, taller letters. */
enum {
    MESSAGE_CAP_BOTTOM = CT_MESSAGE_CAP_ROWS - 1,
    MESSAGE_TOP = 4,
    MESSAGE_PITCH = 11,
    CHOICE_CURSOR_ROW = 2, /* The pointer's first row in a letter cell. */
};

static inline __attribute__((always_inline)) unsigned message_width(unsigned c)
{
    if (is_dialogue_icon(c)) {
        return icon_advance(c);
    }
    return ct_message_font[ui_font_index(c)].width + 1u;
}

/* One row of a letter and its shadow in a tile row's word and the next tile's. */
static inline __attribute__((always_inline)) void message_row(volatile uint32_t *word,
                                                              volatile uint32_t *next, unsigned x,
                                                              unsigned c, unsigned row)
{
    const CtMessageGlyph *letter = ct_message_font + ui_font_index(c);
    unsigned ink = row < CT_MESSAGE_FONT_HEIGHT ? letter->rows[row] : 0;
    unsigned shift = x * 4;
    unsigned shade = letter->shadow[row];
    uint32_t mask = nibble8[ink | shade];
    uint32_t bits =
        (nibble8[ink] & 0x11111111u * TEXT_BODY) | (nibble8[shade] & 0x11111111u * TEXT_SHADOW);

    if (!mask) {
        return;
    }
    *word = (*word & ~(mask << shift)) | bits << shift;
    if (shift && mask >> (32 - shift)) {
        *next = (*next & ~(mask >> (32 - shift))) | bits >> (32 - shift);
    }
}

/* A letter in the message window, or an item's icon beside the capitals. */
static __attribute__((optimize("O2"))) void message_glyph(int x, int y, unsigned c)
{
    if (is_dialogue_icon(c)) {
        unsigned code = SHOP_ICON_FIRST + c - DIALOGUE_ICON_FIRST;
        shop_icon(code, x, y + icon_centre_dy(code, MESSAGE_CAP_BOTTOM), INK);
        return;
    }
    unsigned left = (unsigned)(x - window_x), top = (unsigned)(y - window_y);
    volatile uint32_t *tile = canvas + left / 64 * 512 + left % 64 / 8 * 8;
    volatile uint32_t *next = tile + (left % 64 >= 56 ? 512 - 56 : 8);

    for (unsigned row = 0; row < CT_MESSAGE_SHADOW_HEIGHT; ++row) {
        unsigned at = (top + row) / 8 * 64 + (top + row) % 8;
        message_row(tile + at, next + at, left % 8, c, row);
    }
}

static inline __attribute__((always_inline)) unsigned word_width(const char *p)
{
    unsigned width = 0;
    while (*p && *p != ' ' && *p != '\n' && *p != '\r' && *p != INDENT_MARK &&
           !dialogue_is_pause((unsigned char)*p)) {
        width += message_width((unsigned char)*p++);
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

/* Show the colours of a window of this many tile rows whose top is at a screen line. */
static void window_shades_show(unsigned rows, int top)
{
    window_shades_publish(&ct_window_shades[window_colour][rows - CT_ANSWER_WINDOW_MIN_ROWS], top);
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

/* The pointer's ink width in each of its five rows. */
static unsigned choice_cursor_width(unsigned row)
{
    return 3 - (row < 2 ? 2 - row : row - 2);
}

/* Choice pointer: a small white arrowhead with the font's shadow. The text
   window's layout runs once per page, so it stays Thumb in ROM; the glyph
   and fill writes it calls are the IWRAM part. */
static void choice_cursor(int x, int y)
{
    int row;
    for (row = 0; row < 5; row++) {
        int width = (int)choice_cursor_width((unsigned)row);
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

#include "render_choice_window.inc"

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
    DIALOGUE_GLYPHS = 240,
    DIALOGUE_LINES = 3
};

static uint16_t dialogue_pause;
/* Frames and characters typed since the page opened or last paused. */
static uint16_t dialogue_typing_frames;
static uint8_t dialogue_typing_chars;
static uint8_t dialogue_band, dialogue_closing;
/* Frames that a question already read has stayed open for its answers. */
static uint8_t dialogue_answer_wait;
/* The open box's offset from its bottom place: 0, or up to the top. */
static int16_t dialogue_dy;
static uint8_t typed_x[DIALOGUE_GLYPHS], typed_line[DIALOGUE_GLYPHS], typed_char[DIALOGUE_GLYPHS];
static unsigned typed_count, typed_done;
static uint8_t last_choice_page;
/* The answers in the box: how many to a line (0: none, or in the small window), their
   first line, the pointer's place in each column from the window's left edge, and the
   answer it stands at. */
static uint8_t dialogue_answers_columns, dialogue_answers_line, dialogue_answers_x[2];
static uint8_t dialogue_answer_shown;
/* Read-only native page/cursor evidence for actual-video regressions:
   magic, source end, columns of answers in the box, shown, view/next offsets, typed total/done,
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
   fewer drawn actors, or is the only one that leaves the speaker in view.
   The Archaeofangs speak through an object without a picture and the party
   outnumbers them, so their room keeps the source side, which leaves the
   pair in view. */
static int dialogue_opens_at_top(const WorldState *w)
{
    enum { ARCHAEOFANG_SCENE = 555 };

    int top = dialogue_source_top(w);

    if (w->events.scene == ARCHAEOFANG_SCENE) {
        return top;
    }
    int hidden_at_top = world_box_hides_speaker(w, WORLD_BOX_TOP);
    int hidden_at_bottom = world_box_hides_speaker(w, WORLD_BOX_BOTTOM);

    if (hidden_at_top != hidden_at_bottom) {
        return hidden_at_bottom;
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
    if (count > 1 && (typed_char[count - 1] == '"' || typed_char[count - 1] == '\'' ||
                      typed_char[count - 1] == ')')) {
        --count;
    }
    if (!count) {
        return 0;
    }
    unsigned c = typed_char[count - 1];
    return c == '.' || c == '!' || c == '?';
}

static int dialogue_clause_ends(unsigned count)
{
    return count && (typed_char[count - 1] == ',' || typed_char[count - 1] == ';');
}

/* A place where a page can go on in another window: its offset in the text and the
   characters typed before it. No place while the offset is 0. */
typedef struct DialogueCut {
    uint16_t offset, count;
} DialogueCut;

/* A page being laid out. `text_x` is the left edge, `left` the row's own start and `wrap`
   the start of a row that the window's width breaks off. */
typedef struct DialogueLayout {
    const char *text;
    unsigned at, stop, line, count;
    int x, left, wrap, text_x, right;
    uint8_t wrapped;
    DialogueCut sentence, clause, last_row;
} DialogueLayout;

static void dialogue_next_row(DialogueLayout *l, int left)
{
    l->x = l->left = left;
    if (++l->line == DIALOGUE_LINES - 1) {
        l->last_row = (DialogueCut){(uint16_t)l->at, (uint16_t)l->count};
    }
}

/* A space after a sentence or a clause is where the page can break. One that closes early
   in the first row is too little for a window, and a sentence that goes on after a quoted
   one has not ended. */
static void dialogue_note_cuts(DialogueLayout *l)
{
    DialogueCut cut = {(uint16_t)(l->at + 1), (uint16_t)l->count};
    const char *next = l->text + l->at;

    if (!l->line && (l->x - l->text_x) * 2 < l->right - l->text_x) {
        return;
    }
    while (*next == ' ') {
        ++next;
    }
    if (dialogue_sentence_ends(l->count) && !(*next >= 'a' && *next <= 'z')) {
        l->sentence = cut;
    } else if (dialogue_clause_ends(l->count)) {
        l->clause = cut;
    }
}

/* Marks and line ends, which take no room in the row; 0 when the next character is a
   letter or a space. */
static int dialogue_lay_mark(DialogueLayout *l)
{
    const char *s = l->text;
    unsigned c = (unsigned char)s[l->at];

    if (c == '\r') {
        /* A logical choice row need not reserve an empty display row. */
        ++l->at;
        return 1;
    }
    if (dialogue_is_pause(c)) {
        typed_x[l->count] = (uint8_t)(((s[l->at + 1] - 'A') << 4) | (s[l->at + 2] - 'A'));
        typed_line[l->count] = (uint8_t)l->line;
        typed_char[l->count++] = (uint8_t)c;
        l->at += 3;
        return 1;
    }
    /* After a wrap, an indented continuation line flows on from the
       wrapped words instead of leaving them alone on a line. */
    if (c == '\n' && l->wrapped && l->at + 1 < l->stop && s[l->at + 1] == INDENT_MARK) {
        l->at += 2;
        l->x += (int)message_width(' ');
        return 1;
    }
    if (c == '\n') {
        ++l->at;
        typed_char[l->count++] = 0;
        l->wrap = l->text_x;
        l->wrapped = 0;
        dialogue_next_row(l, l->text_x);
        return 1;
    }
    if (c == INDENT_MARK) {
        ++l->at;
        if (l->x < l->text_x + INDENT) {
            l->x = l->left = l->wrap = l->text_x + INDENT;
        }
        return 1;
    }
    return 0;
}

/* Whether the word or letter at the row's end belongs to the next row. */
static int dialogue_wraps(const DialogueLayout *l, unsigned view, unsigned c, int advance)
{
    const char *s = l->text;
    unsigned at = l->at;
    int word_start =
        at == view || s[at - 1] == ' ' || s[at - 1] == '\n' || s[at - 1] == INDENT_MARK;

    if (c != ' ' && word_start && l->x > l->left && l->x + (int)word_width(s + at) > l->right) {
        return 1;
    }
    return l->x + advance > l->right;
}

/* Place the characters from `at` up to `stop`, or as many as the window holds. */
static __attribute__((optimize("O2"))) void dialogue_lay_out(DialogueLayout *l)
{
    const char *s = l->text;
    const unsigned view = l->at;

    while (l->at < l->stop && l->line < DIALOGUE_LINES && l->count < DIALOGUE_GLYPHS) {
        unsigned c = (unsigned char)s[l->at];
        int advance;

        if (dialogue_lay_mark(l)) {
            continue;
        }
        if (c == ' ') {
            dialogue_note_cuts(l);
            if (l->x == l->left) {
                ++l->at;
                continue;
            }
        }
        advance = (int)message_width(c);
        /* A space past the right edge ends the row undrawn; the next word wraps. */
        if (c == ' ' && l->x + advance > l->right) {
            l->x += advance;
            ++l->at;
            continue;
        }
        if (dialogue_wraps(l, view, c, advance)) {
            dialogue_next_row(l, l->wrap);
            l->wrapped = 1;
            if (l->line >= DIALOGUE_LINES) {
                break;
            }
        }
        typed_x[l->count] = (uint8_t)(l->x - dialogue_left());
        typed_line[l->count] = (uint8_t)l->line;
        typed_char[l->count++] = (uint8_t)c;
        l->x += advance;
        ++l->at;
    }
    while (l->at < l->stop && (s[l->at] == '\n' || s[l->at] == '\r' || s[l->at] == ' ' ||
                               s[l->at] == INDENT_MARK)) {
        ++l->at;
    }
}

/* A page that needs another window leaves it whole sentences where it can, else whole
   clauses, else its last row (tools/dialogue_layout.py, page_windows). */
static void dialogue_cut_page(DialogueLayout *l)
{
    const DialogueCut *cut = l->sentence.offset ? &l->sentence
                             : l->clause.offset ? &l->clause
                                                : &l->last_row;

    if (l->at >= l->stop || !cut->offset) {
        return;
    }
    l->at = cut->offset;
    l->count = cut->count;
    while (l->text[l->at] == ' ') {
        ++l->at;
    }
}

static void dialogue_layout_begin(DialogueLayout *l, const WorldState *w, unsigned stop)
{
    const char *s = w->events.dialogue_text;
    unsigned view = w->dialogue_view_offset, word = view;

    memset(l, 0, sizeof *l);
    l->text = s;
    l->at = view;
    l->stop = stop;
    l->text_x = l->x = l->left = l->wrap = dialogue_text_left();
    l->right = dialogue_left() + dialogue_width_pixels() - TEXT_MARGIN;
    /* A page opening with a speaker ("MOM: ...") wraps its first line under
       the indent, like the original's indented continuation lines. */
    while (s[word] && s[word] != ' ' && s[word] != '\n') {
        ++word;
    }
    if (word > view && s[word - 1] == ':') {
        l->wrap = l->text_x + INDENT;
    }
}

/* The widest answer of a column, and the characters of all of them. */
static unsigned dialogue_answer_width(const EventVm *v, unsigned column, unsigned columns)
{
    unsigned at = dialogue_answers_offset(v), widest = 0;

    for (unsigned i = 0; i < choice_window_count(v); ++i) {
        unsigned width = choice_window_width(choice_window_answer(v->dialogue_text, &at));
        if (i % columns == column && width > widest) {
            widest = width;
        }
    }
    return widest;
}

/* Arrange the answers on the lines from the page's current one: one to a line, or two in
   level columns, the second from the middle of the box where it fits. 0 when neither has
   the room. Arena pairs share one line; its longer lists use the small window. */
static unsigned dialogue_arrange_answers(const DialogueLayout *l, const EventVm *v)
{
    enum { COLUMN_GAP = 6 };

    unsigned count = choice_window_count(v), room = DIALOGUE_LINES - l->line;
    int second, last;

    dialogue_answers_line = (uint8_t)l->line;
    dialogue_answers_x[0] = (uint8_t)(l->text_x - dialogue_left());
    int arena_pair = v->scene == CT_ARENA_SCENE && count == 2;
    if (count <= room && !arena_pair) {
        return 1;
    }
    if ((v->scene == CT_ARENA_SCENE && !arena_pair) || (count + 1) / 2 > room) {
        return 0;
    }
    second = l->text_x + INDENT + (int)dialogue_answer_width(v, 0, 2) + COLUMN_GAP;
    last = l->right - INDENT - (int)dialogue_answer_width(v, 1, 2);
    if (second > last) {
        return 0;
    }
    if (second < (l->text_x + l->right) / 2) {
        second = (l->text_x + l->right) / 2;
    }
    dialogue_answers_x[1] = (uint8_t)((second < last ? second : last) - dialogue_left());
    return 2;
}

/* Put the answers behind the page's characters if the box has the room for them. */
static void dialogue_lay_answers(DialogueLayout *l, EventVm *v)
{
    unsigned at = dialogue_answers_offset(v), columns = dialogue_arrange_answers(l, v);

    dialogue_answers_columns = (uint8_t)columns;
    v->choice_columns = columns ? (uint8_t)columns : 1;
    for (unsigned i = 0; columns && i < choice_window_count(v); ++i) {
        const char *s = choice_window_answer(v->dialogue_text, &at);
        unsigned x = dialogue_answers_x[i % columns] + INDENT;

        for (; *s && *s != '\n' && l->count < DIALOGUE_GLYPHS; ++s) {
            unsigned c = (unsigned char)*s;
            typed_x[l->count] = (uint8_t)x;
            typed_line[l->count] = (uint8_t)(l->line + i / columns);
            typed_char[l->count++] = (uint8_t)c;
            x += message_width(c);
        }
    }
}

/* Lay out the page. Answers that do not fit under their question are left for the small
   window. */
static void dialogue_layout_page(DialogueLayout *l, WorldState *w)
{
    EventVm *v = &w->events;
    int choices = event_dialogue_choice_page(v);
    unsigned length = choices ? dialogue_answers_offset(v) : strlen(v->dialogue_text);

    dialogue_answers_columns = 0;
    dialogue_layout_begin(l, w, length);
    dialogue_lay_out(l);
    dialogue_cut_page(l);
    if (choices && l->at >= length) {
        dialogue_lay_answers(l, v);
    }
}

/* Draw the pointer beside an answer in the box, or give its place back to the box. */
static void dialogue_answer_cursor(unsigned answer, int show)
{
    unsigned columns = dialogue_answers_columns;
    unsigned left = dialogue_answers_x[answer % columns] + 2u;
    unsigned top = MESSAGE_TOP + (dialogue_answers_line + answer / columns) * MESSAGE_PITCH +
                   CHOICE_CURSOR_ROW;

    if (show) {
        surface_window = 1;
        choice_cursor(window_x + (int)left, WINDOW_Y + (int)top);
        surface_window = 0;
        return;
    }
    for (unsigned row = top; row < top + CURSOR_ROWS; ++row) {
        for (unsigned x = left; x < left + CURSOR_COLUMNS; ++x) {
            unsigned column = x / WINDOW_OBJ_EDGE, inside = x % WINDOW_OBJ_EDGE;
            unsigned at = (row & ~(WINDOW_TILE_EDGE - 1u)) * WINDOW_OBJ_TILES +
                          (row & (WINDOW_TILE_EDGE - 1u)) + (inside & ~(WINDOW_TILE_EDGE - 1u));
            uint32_t mask = 15u << (x % WINDOW_TILE_EDGE * 4);
            volatile uint32_t *word = canvas + column * WINDOW_OBJ_WORDS + at;
            *word = (*word & ~mask) | (dialogue_template(column)[at] & mask);
        }
    }
}

/* The page is typed: point at the chosen answer, or open the answers' own window. */
static void dialogue_show_choice(const WorldState *w)
{
    const EventVm *v = &w->events;

    if (!event_dialogue_choice_page(v) || w->dialogue_next_offset) {
        return;
    }
    if (dialogue_answers_columns) {
        dialogue_answer_shown = (uint8_t)(v->choice_line - v->choice_first);
        dialogue_answer_cursor(dialogue_answer_shown, 1);
    } else {
        choice_window_open(v);
    }
    g_dialogue_debug[3] = 1;
}

/* Follow the choice; answers still being typed get their pointer at the end. */
static void dialogue_move_choice(const WorldState *w)
{
    const EventVm *v = &w->events;

    last_choice = v->choice_line;
    if (choice_window_lines) {
        choice_window_move(v);
    } else if (!w->dialogue_typing && dialogue_answers_columns) {
        dialogue_answer_cursor(dialogue_answer_shown, 0);
        dialogue_answer_shown = (uint8_t)(v->choice_line - v->choice_first);
        dialogue_answer_cursor(dialogue_answer_shown, 1);
    }
}

static void dialogue_page_shown(WorldState *w)
{
    w->dialogue_typing = 0;
    w->dialogue_shown = w->events.dialogue_offset + 1u;
}

/* What is on screen, so that a change is seen. */
static void dialogue_remember(const WorldState *w)
{
    const EventVm *v = &w->events;

    memcpy(last_dialogue, v->dialogue_text, strlen(v->dialogue_text) + 1);
    page_speaker = (uint8_t)dialogue_speaker(v);
    last_view = w->dialogue_view_offset;
    last_choice = v->choice_line;
    last_special = v->special_active;
    last_choice_page = (uint8_t)event_dialogue_choice_page(v);
}

static void dialogue_debug_page(const WorldState *w, int choices)
{
    g_dialogue_debug[0] = 0x474c4443;
    g_dialogue_debug[1] = w->events.dialogue_offset;
    g_dialogue_debug[2] = dialogue_answers_columns;
    g_dialogue_debug[3] = 0;
    g_dialogue_debug[4] = w->dialogue_view_offset;
    g_dialogue_debug[5] = w->dialogue_next_offset;
    g_dialogue_debug[6] = typed_count;
    g_dialogue_debug[7] = 0;
    g_dialogue_debug[8] = (uint32_t)choices;
}

static void dialogue_type_letter(unsigned i)
{
    if (typed_char[i] > ' ') {
        message_glyph(window_x + typed_x[i],
                      WINDOW_Y + MESSAGE_TOP + typed_line[i] * MESSAGE_PITCH, typed_char[i]);
    }
}

/* Empty the box for a page, or start a new one closed. */
static void dialogue_begin_box(WorldState *w, int fresh)
{
    window_palette();
    canvas_flip(dialogue_left(), WINDOW_Y);
    if (fresh) {
        /* Choose the opening edge; dialogue_step can change it after a scroll.
           An L/R swap belongs to the window it was pressed on. */
        dialogue_dy = (int16_t)(dialogue_opens_at_top(w) ? -WINDOW_Y : 0);
        w->dialogue_box = dialogue_dy ? WORLD_BOX_TOP : WORLD_BOX_BOTTOM;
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
}

/* Lay out the page. Typed pages record their characters for dialogue_step; an instant
   page (a choice moved on a finished page) draws them now. */
static __attribute__((optimize("O2"))) void prepare_dialogue(WorldState *w, int instant)
{
    const EventVm *v = &w->events;
    DialogueLayout layout;
    int fresh = window_kind != WINDOW_DIALOGUE || !dialogue_band;

    choice_window_close();
    if (fresh) {
        dialogue_wide = !settings_get(v->system, CT_SETTING_PORTRAITS);
    }
    if (!instant) {
        dialogue_face_choose(w);
    }
    dialogue_begin_box(w, fresh);
    dialogue_layout_page(&layout, w);
    w->dialogue_next_offset = layout.at < layout.stop ? (uint16_t)layout.at : 0;
    typed_count = layout.count;
    typed_done = 0;
    dialogue_pause = 0;
    dialogue_typing_frames = 0;
    dialogue_typing_chars = 0;
    dialogue_answer_wait = 0;
    w->notice_frames = 0;
    dialogue_debug_page(w, event_dialogue_choice_page(v));
    w->dialogue_typing = 1;
    if (instant) {
        for (; typed_done < typed_count; typed_done++) {
            dialogue_type_letter(typed_done);
        }
        dialogue_show_choice(w);
        g_dialogue_debug[7] = typed_done;
        dialogue_page_shown(w);
    }
    window_end(WINDOW_DIALOGUE);
    dialogue_remember(w);
}

/* Whether a question already read stays open: its answers are the script's next message,
   which opens when the script has its turn. */
static int dialogue_waits_answers(const WorldState *w)
{
    enum { LONGEST_WAIT = 16 };

    if (dialogue_closing || choice_window_lines || dialogue_answers_columns ||
        dialogue_answer_wait >= LONGEST_WAIT ||
        !event_dialogue_answers_follow(&w->events)) {
        return 0;
    }
    ++dialogue_answer_wait;
    return 1;
}

/* Whether the page has answers only: with the box that asked their question open, they join
   it. Alone they open a window if the box has no room for them. */
static int dialogue_joins_answers(const WorldState *w, int box_open)
{
    const EventVm *v = &w->events;

    return event_dialogue_choice_page(v) && dialogue_answers_only(v) && box_open &&
           dialogue_band == DIALOGUE_HALF && !choice_window_lines && !dialogue_answers_columns;
}

/* The line under the last letter in the box. */
static unsigned dialogue_free_line(void)
{
    unsigned count = typed_count;

    while (count && typed_char[count - 1] <= ' ') {
        --count;
    }
    return count ? typed_line[count - 1] + 1u : 0;
}

/* Answers whose question is in the open box: under it, or in the small window. */
static void prepare_answers(WorldState *w)
{
    DialogueLayout layout;

    memset(&layout, 0, sizeof layout);
    layout.count = typed_count;
    layout.line = dialogue_free_line();
    layout.text_x = dialogue_text_left();
    layout.right = dialogue_left() + dialogue_width_pixels() - TEXT_MARGIN;
    dialogue_lay_answers(&layout, &w->events);
    typed_count = layout.count;
    w->dialogue_next_offset = 0;
    w->dialogue_typing = 1;
    w->notice_frames = 0;
    dialogue_debug_page(w, 1);
    dialogue_remember(w);
}

/* Whether answers without a question in view are too long for a box of their own. */
static int dialogue_answers_alone(const WorldState *w)
{
    const EventVm *v = &w->events;
    DialogueLayout layout;

    if (!event_dialogue_choice_page(v) || !dialogue_answers_only(v)) {
        return 0;
    }
    memset(&layout, 0, sizeof layout);
    layout.text_x = dialogue_left() + TEXT_MARGIN;
    layout.right = dialogue_left() + CT_WINDOW_W - TEXT_MARGIN;
    return !dialogue_arrange_answers(&layout, v);
}

/* Answers alone that the box has no room for, in the small window at the box's place. */
static void prepare_lone_answers(WorldState *w)
{
    window_palette();
    dialogue_wide = 0;
    dialogue_face = DIALOGUE_NO_PORTRAIT;
    dialogue_dy = (int16_t)(dialogue_opens_at_top(w) ? -WINDOW_Y : 0);
    w->dialogue_box = dialogue_dy ? WORLD_BOX_TOP : WORLD_BOX_BOTTOM;
    w->dialogue_side_swap = 0;
    dialogue_closing = 0;
    dialogue_band = DIALOGUE_STEP; /* It closes in one frame. */
    window_x = WINDOW_X;
    window_y = WINDOW_Y;
    choice_window_open(&w->events);
    choice_window_alone = 1;
    w->dialogue_next_offset = 0;
    w->notice_frames = 0;
    typed_count = typed_done = 0;
    dialogue_debug_page(w, 1);
    g_dialogue_debug[3] = 1;
    window_kind = WINDOW_DIALOGUE;
    dialogue_page_shown(w);
    dialogue_remember(w);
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
    if (!battle_magus_stage(&w->events)) {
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
    if (choice_window_alone) {
        return;
    }
    /* A scroll can bring a speaker behind the edge chosen when the box opened.
       Keep a manual L/R choice; otherwise use the other edge when it alone fits. */
    int box = dialogue_dy ? WORLD_BOX_TOP : WORLD_BOX_BOTTOM;
    int other = dialogue_dy ? WORLD_BOX_BOTTOM : WORLD_BOX_TOP;

    if (!w->dialogue_side_swap && world_box_hides_actor(w, box, page_speaker) &&
        !world_box_hides_actor(w, other, page_speaker)) {
        dialogue_dy = (int16_t)(dialogue_dy ? 0 : -WINDOW_Y);
    }
    w->dialogue_box = dialogue_window_dy(w) ? WORLD_BOX_TOP : WORLD_BOX_BOTTOM;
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
        dialogue_type_letter(typed_done++);
        ++dialogue_typing_chars;
    }
    if (typed_done >= typed_count && !dialogue_pause) {
        dialogue_show_choice(w);
        dialogue_page_shown(w);
    }
    g_dialogue_debug[7] = typed_done;
    surface_window = 0;
}

/* One closing frame: crop DIALOGUE_STEP lines from each side. */
static void dialogue_close_step(void)
{
    g_dialogue_debug[3] = 0;
    choice_window_close();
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
