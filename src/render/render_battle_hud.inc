/* Part of render.c (the battle HUD): included there, never compiled alone. */
/* ------------------------------------------------------- battle HUD -- */
/* DS-style layout. A status panel per party member along the bottom (the
   original save-screen face, HP, MP and the ATB gauge). A ready member's
   panel gets a gold rim; A turns that panel into its action menu (Attack
   and Tech on top, Item and Combo below them, no gauge). Tech, Item and
   Combo lists take over the panels' whole 240x26 block, two entries per
   line, and a window at the top shows target names, messages, a combo's
   members or, with Tech/Item Info on, the highlighted entry's original
   description. The field keeps the rest of the screen. It is one 256x64
   canvas: rows 0..25 hold the panels or the list (x 0..239) and the
   target and partner bracket tiles (x 240..255, rows 0..31); rows 32..63
   hold the description (x 0..239) or a message (x 64..255, or x 0..239 for
   a line wider than that). Results use
   the whole canvas. Everything static (frames, stone, labels) is drawn
   once per battle into hud_background, and the menu form of a panel into
   hud_menu_panel. A redraw copies the visible background rows and any
   reusable panels, then draws changed panels and popups. Faces and the
   gauge fill are separate OBJs, so a charging gauge never redraws. */
enum {
    PANEL_W = 72,
    PANEL_H = 160 - BATTLE_FIELD_H,
    PANEL_Y = BATTLE_FIELD_H,
    HUD_POPUP_Y = 32,
    HUD_CORNER_X = 240,
    BAR_W = 64,
    BAR_Y = 20,
    PANEL_TILES = PANEL_W / 8 * 4,
    INFO_X = 0,
    INFO_TEXT_W = 240 - 13,
    HUD_TEXT_W = 179
};

enum {
    HUD_TEXTURE_ROWS = 4,
    HUD_BACKDROP_WORDS = HUD_POPUP_Y * WINDOW_OBJ_TILES,
    HUD_CANVAS_COLUMNS = CT_BATTLE_HUD_BACKGROUND_WORDS / WINDOW_OBJ_WORDS,
};

/* The Tech, Item and Combo lists share one 216-pixel window, centred: the
   narrowest that holds two columns of the widest DS name, Antipode Bomb III
   (74 pixels): a column is the cursor and 2-pixel gap (6), the name, a
   5-pixel gap and two digits (9), 94 in all, 8 between columns, 5 before
   the first and 12 after the second for the scroll marks and the bevel --
   213, rounded to whole tiles. Combo fits the same window with its tabs
   inside, 2x over 3x (9 pixels) left of a 2-pixel divider (cursor at 18),
   3 pixels before the cost and 4 between columns. */
enum {
    LIST_W = 216,
    LIST_SCREEN_X = (240 - LIST_W) / 2,
    LIST_X = 5,
    LIST_PITCH = 102,
    LIST_RIGHT = 94,
    LIST_ARROW_X = 205,
    COMBO_X = 18,
    COMBO_PITCH = 96,
    COMBO_RIGHT = 92,
    COMBO_DIVIDER = 15,
    COMBO_ARROW_X = 208
};

static const char *const hud_commands[] = {"Attack", "Tech", "Item", "Combo"};
/* Menu panel cursor positions (text follows 5 pixels on). The menu has no
   gauge: its two lines are centred in the panel's 22 inner rows and
   left-aligned, Attack over Item on the left, Tech over Combo on the right.
   In the 72-pixel panel Combo's ink ends one pixel inside the rim and Tech's
   cursor sits three pixels after Attack. */
static const uint8_t hud_command_x[4] = {4, 38, 4, 38}, hud_command_y[4] = {6, 6, 14, 14};
/* Both are rebuilt each battle (battle_hud_load clears hud_background_ready),
   so they take the battle side of g_mode_workspace. */
static uint32_t *const hud_background = g_mode_workspace.battle.hud_background;
static uint32_t *const hud_menu_panel = g_mode_workspace.battle.hud_menu_panel;
typedef char HudWorkspaceSizes[(CT_BATTLE_HUD_BACKGROUND_WORDS == 2048 &&
                                (int)CT_BATTLE_MENU_PANEL_TILES == (int)PANEL_TILES)
                                   ? 1
                                   : -1];
static uint8_t hud_background_ready, hud_panels, hud_result, hud_menu, hud_list_shown;
/* Settings' Battle Gauge: Off leaves the panels without ATB gauges; the
   ready member's flashing rim still shows whose turn it is. */
static uint8_t hud_gauge = 1, hud_loaded;
static int16_t hud_second_x, hud_second_y, hud_info_x;
static uint8_t hud_second_w, hud_second_cx, hud_info_w, hud_result_w, hud_info_h, hud_result_h;

/* A 16-bit value in decimal. The product with 2^19/10 rounded up gives every such value's
   exact tenth, without the division routine's 600 cycles a digit. */
static void hud_number(char *out, unsigned value)
{
    enum { TENTH = 52429, TENTH_SHIFT = 19, MOST_DIGITS = 5 };

    char digits[MOST_DIGITS];
    unsigned n = 0;

    value = (uint16_t)value;
    do {
        unsigned tenth = value * TENTH >> TENTH_SHIFT;
        digits[n++] = (char)('0' + value - tenth * 10);
        value = tenth;
    } while (value);
    while (n) {
        *out++ = digits[--n];
    }
    *out = 0;
}

/* Bevel: a dark outer line with open corners, a light inner line on the
   top and left and the shaded colour on the bottom and right, so each box
   casts a slight drop shadow. The ready member's panel (HUD_ACTIVE) draws
   the top and left in the pulsing gold of hud_pulse and the bottom and
   right in its darker gold, the same bevel in the rim's own colour. */
static __attribute__((section(".work_window"), noinline, optimize("O2"))) void
work_hud_rim(int x, int y, int width, int height, unsigned rim)
{
    unsigned shade = rim == HUD_ACTIVE ? HUD_ACTIVE_SHADE : HUD_SHADE;
    work_window_rect(x + 1, y + 1, x + width - 1, y + 2, rim);
    work_window_rect(x + 1, y + 2, x + 2, y + height - 1, rim);
    work_window_rect(x + 2, y + height - 2, x + width - 1, y + height - 1, shade);
    work_window_rect(x + width - 2, y + 2, x + width - 1, y + height - 2, shade);
}

static void hud_rim(int x, int y, int width, int height, unsigned rim)
{
    platform_work_bank(PLATFORM_WORK_WINDOW);
    work_hud_rim(x, y, width, height, rim);
}

/* Box at a tile-aligned x/y with a multiple-of-8 width: whole fill-texture
   tiles (rows past the height cleared), then the bevel. */
static __attribute__((optimize("O2"))) void hud_box(int x, int y, int width, int height,
                                                    unsigned rim)
{
    unsigned last_column = (unsigned)(x + width) / WINDOW_TILE_EDGE;
    unsigned last_row = (unsigned)(y + height - 1) / WINDOW_TILE_EDGE;
    for (unsigned row = (unsigned)y / WINDOW_TILE_EDGE; row <= last_row; ++row) {
        for (unsigned column = (unsigned)x / WINDOW_TILE_EDGE; column < last_column;) {
            unsigned in_block = column % WINDOW_OBJ_TILES;
            unsigned run = WINDOW_OBJ_TILES - in_block;
            unsigned remaining = last_column - column;
            if (run > remaining) {
                run = remaining;
            }
            unsigned column_base = (column / WINDOW_OBJ_TILES) * WINDOW_OBJ_WORDS;
            volatile uint32_t *dest =
                canvas + column_base + (row * WINDOW_OBJ_TILES + in_block) * WINDOW_TILE_EDGE;
            unsigned texture_at = (row % HUD_TEXTURE_ROWS) * WINDOW_OBJ_TILES + in_block;
            const uint32_t *source = ct_hud_texture[window_colour] + texture_at * WINDOW_TILE_EDGE;
            platform_copy32(source, dest, run * WINDOW_TILE_EDGE);
            column += run;
        }
    }
    if (height & 7) {
        window_rect(x, y + height, x + width, ((y + height) | 7) + 1, 0);
    }
    window_rect(x + 1, y, x + width - 1, y + 1, HUD_OUTLINE);
    window_rect(x + 1, y + height - 1, x + width - 1, y + height, HUD_OUTLINE);
    window_rect(x, y + 1, x + 1, y + height - 1, HUD_OUTLINE);
    window_rect(x + width - 1, y + 1, x + width, y + height - 1, HUD_OUTLINE);
    hud_rim(x, y, width, height, rim);
    window_rect(x, y, x + 1, y + 1, 0);
    window_rect(x + width - 1, y, x + width, y + 1, 0);
    window_rect(x, y + height - 1, x + 1, y + height, 0);
    window_rect(x + width - 1, y + height - 1, x + width, y + height, 0);
}

static int hud_round8(unsigned width)
{
    return (int)((width + 7) & ~7u);
}

/* The x that centres a line in a box of `width` at `left`: a line's width
   counts a spacing column after its last glyph, which is not ink, so the
   ink is centred rather than the advance. Every popup line uses it. */
static int hud_centre_x(int left, int width, unsigned text_width)
{
    return left + (width - (int)text_width + 1) / 2;
}

static unsigned hud_message_width(const char *s)
{
    unsigned width = 0;
    while (*s) {
        width += notice_width((unsigned char)*s++);
    }
    return width;
}

enum {
    HUD_MESSAGE_X = 64,
    HUD_MESSAGE_HEIGHT = 16,
    HUD_MESSAGE_PADDING = 13,
    HUD_MESSAGE_SCREEN_Y = 4
};

/* The canvas x of a message window: one too wide for the space right of
   HUD_MESSAGE_X starts at the left edge, which holds the screen's width. So does one
   with a face, whose tiles are kept in the canvas columns past that width. */
static unsigned hud_message_left(int width)
{
    return hud_face || width > 256 - HUD_MESSAGE_X ? 0 : HUD_MESSAGE_X;
}

/* The canvas has no room for the face in one piece: past the window's 240 pixels are
   two tiles in each of the four rows below the panels, one piece of 16x8 each. */
enum {
    FACE_PIECES = 4,
    FACE_PIECE_WORDS = 2 * WINDOW_TILE_EDGE,
    FACE_PIECE_TILE = (HUD_CORNER_X / 64) * 64 + HUD_POPUP_Y + (HUD_CORNER_X % 64) / 8,
    FACE_INSET = 2 /* the box's outline and rim */
};

static void hud_face_tiles(void)
{
    for (unsigned i = 0; i < FACE_PIECES; ++i) {
        platform_copy32(hud_face->tiles + i * FACE_PIECE_WORDS,
                        canvas + (FACE_PIECE_TILE + i * WINDOW_OBJ_TILES) * WINDOW_TILE_EDGE,
                        FACE_PIECE_WORDS);
    }
}

static void hud_face_oam(int x, int y)
{
    enum { OBJ_16X8 = 1 << 2 };

    for (unsigned i = 0; i < FACE_PIECES; ++i) {
        oam_add(x + FACE_INSET + (int)(i & 1) * 16, y + FACE_INSET + (int)(i >> 1) * 8, OBJ_16X8,
                window_base + FACE_PIECE_TILE + i * WINDOW_OBJ_TILES, 0, HUD_FACE_PALETTE, 0xff, 0,
                0);
    }
}

/* The width of a message window for a line of `text_width`. */
static int hud_message_box_width(unsigned text_width)
{
    return hud_round8(text_width + HUD_MESSAGE_PADDING + (hud_face ? hud_face->width : 0));
}

static void hud_message_box(const char *s, int left, int width, int text_width)
{
    hud_box(left, HUD_POPUP_Y, width, HUD_MESSAGE_HEIGHT, HUD_RIM);
    if (hud_face) {
        hud_face_tiles();
        left += hud_face->width;
        width -= hud_face->width;
    }
    int x = hud_centre_x(left, width, (unsigned)text_width);
    while (*s) {
        unsigned ch = (unsigned char)*s++;
        if (ch > ' ') {
            notice_glyph(x, HUD_POPUP_Y + 5, ch);
        }
        x += (int)notice_width(ch);
    }
}

/* A one-line window at canvas (hud_message_left,32), shown centred at the
   top. The list box under it in the background is cleared first (three DMA
   fills, four for a wide line). */
static void hud_message(const char *s)
{
    int text_width = (int)hud_message_width(s);
    int width = hud_message_box_width((unsigned)text_width);
    unsigned left = hud_message_left(width);

    for (unsigned c = left / 64; c < 4; c++) {
        platform_fill32(0, canvas + (c * 64 + 32) * 8, 256);
    }
    hud_message_box(s, (int)left, width, text_width);
    hud_second_w = (uint8_t)width;
    hud_second_cx = (uint8_t)left;
    hud_second_x = (int16_t)((240 - width) / 2);
    hud_second_y = HUD_MESSAGE_SCREEN_Y;
}

/* hud_message for prepare_battle's own message lines. A redraw while the same
   line stays up (an enemy tech's name, refreshed with every gauge or HP change)
   copies it from the page on screen, the cleared 64x32 columns, instead
   of the box and every glyph again: 66,000 cycles became one copy. The page
   holds the line only if nothing has drawn on it since (canvas_flip). The check
   and the record are leaf calls, so a drawn line keeps hud_message's own depth. */
enum { HUD_MESSAGE_KEPT = 48 };

static char hud_message_text[2][HUD_MESSAGE_KEPT];
static uint8_t hud_message_style[2][2];
static const CtBattleFace *hud_message_face[2];

/* 1 when s was copied from the page on screen. */
static __attribute__((noinline)) int hud_message_copy(const char *s)
{
    unsigned other = window_page ^ 1, left;
    int width;
    const volatile uint32_t *from = (const volatile uint32_t *)(OBJ_TILES + other * 256 * 32);
    if (!(hud_message_pages >> other & 1) || hud_message_style[other][0] != window_colour ||
        hud_message_style[other][1] != window_ink || hud_message_face[other] != hud_face ||
        strcmp(hud_message_text[other], s)) {
        return 0;
    }
    width = hud_message_box_width(hud_message_width(s));
    left = hud_message_left(width);
    for (unsigned c = left / 64; c < 4; c++) {
        platform_copy32((const void *)(from + (c * 64 + 32) * 8), canvas + (c * 64 + 32) * 8, 256);
    }
    hud_second_w = (uint8_t)width;
    hud_second_cx = (uint8_t)left;
    hud_second_x = (int16_t)((240 - width) / 2);
    hud_second_y = HUD_MESSAGE_SCREEN_Y;
    return 1;
}

/* The page being drawn now holds s (a line too long to keep is not recorded). */
static __attribute__((noinline)) void hud_message_keep(const char *s)
{
    unsigned page = window_page, n;
    for (n = 0; n < HUD_MESSAGE_KEPT && s[n]; n++) {}
    if (n == HUD_MESSAGE_KEPT) {
        return;
    }
    memcpy(hud_message_text[page], s, n + 1);
    hud_message_style[page][0] = window_colour;
    hud_message_style[page][1] = (uint8_t)window_ink;
    hud_message_face[page] = hud_face;
    hud_message_pages |= (uint8_t)(1u << page);
}

static inline __attribute__((always_inline)) void hud_message_reuse(const char *s)
{
    if (!hud_message_copy(s)) {
        hud_message(s);
    }
    hud_message_keep(s);
}

/* Set while a line keeps the speaker's name because the fight needs every palette. */
static uint8_t hud_face_refused;

/* The words an enemy speaks, behind its eyes when Portraits is on and it has a face,
   or else behind its name. The Magus fight has no palette to lend. `before` is the
   face the window showed last. */
static __attribute__((noinline)) void hud_spoken_line(const WorldState *w,
                                                      const CtBattleFace *before)
{
    unsigned sprite;
    const char *words = battle_spoken_words(&w->battle, &sprite);

    if (words && !(stage_on && stage_camera.room == CT_STAGE_MAGUS) && !hud_face_refused &&
        !settings_get(w->events.system, CT_SETTING_PORTRAITS)) {
        hud_face = battle_face(sprite);
    }
    if (hud_face && !before && actors_need_palettes(HUD_FACE_PALETTE, FACE_PALETTE)) {
        hud_face = 0;
    }
    if (hud_face && hud_face != before) {
        actor_palettes_lend(HUD_FACE_PALETTE, FACE_PALETTE);
        memcpy(palette + 256 + HUD_FACE_PALETTE * 16, hud_face->colours, sizeof hud_face->colours);
        palette_dirty = 1;
    }
    hud_message_reuse(hud_face ? words : battle_message_text(&w->battle, &w->events));
}

/* An enemy that joins during the line and finds no palette takes the face's: the line
   is drawn again with the name. */
static void hud_face_yield(void)
{
    if (hud_face && actor_without_palette) {
        hud_face_refused = 1;
        window_kind = WINDOW_NONE;
    }
}

/* A notice's words without the source's centring. */
static const char *notice_text(const char *s)
{
    while (*s == '\n' || *s == '\r' || *s == ' ' || *s == INDENT_MARK) {
        ++s;
    }
    return s;
}

/* The popup is built at canvas x 64, so it holds up to 192 pixels. */
static int hud_notice_fits(const char *s)
{
    return hud_round8(hud_message_width(notice_text(s)) + HUD_MESSAGE_PADDING) <=
           256 - HUD_MESSAGE_X;
}

/* Frames the popup stays up before its page counts as shown. The popup
   appears whole, but the SNES box it replaces takes this long: it opens
   (DIALOGUE_HALF/DIALOGUE_STEP frames), types one character or line break
   a frame (leading blanks cost nothing), then holds each 03 pause for
   count*15 frames (C0/21A8), or DS marker 05 for count*32 frames. An 04 page ("Stole 500G!") closes
   itself only after that, so the theft message stays readable. */
static uint16_t notice_hold;

/* The SNES types a notice in the emptied box, NOTICE_GAP frames after A turns the page.
   Here a popup waits that long once a box or another popup is gone. */
enum { NOTICE_GAP = 15 };
static uint8_t notice_gap;

/* Count the frames since the last box or popup; call once a frame. */
static void notice_gap_step(void)
{
    if (window_kind == WINDOW_DIALOGUE || window_kind == WINDOW_TREASURE) {
        notice_gap = NOTICE_GAP;
    } else if (notice_gap) {
        --notice_gap;
    }
}

/* Copy the popup's words without pause codes; return the source page time. */
static unsigned notice_words(const char *s, char *out, unsigned capacity)
{
    unsigned frames = DIALOGUE_HALF / DIALOGUE_STEP, n = 0, leading = 1;
    while (*s) {
        unsigned c = (unsigned char)*s;
        if (dialogue_is_pause(c) && s[1] && s[2]) {
            frames += dialogue_pause_frames(c, (unsigned)(((s[1] - 'A') << 4) | (s[2] - 'A')));
            s += 3;
            continue;
        }
        if (c == '\n' || (c > ' ' && c != INDENT_MARK)) {
            leading = 0;
        }
        if (!leading && c != INDENT_MARK && c != '\r') {
            ++frames;
        }
        if (c != '\n' && c != '\r' && n + 1 < capacity) {
            out[n++] = (char)c;
        }
        ++s;
    }
    out[n] = 0;
    return frames;
}

static void prepare_treasure(WorldState *w)
{
    char words[64];
    unsigned frames = notice_words(notice_text(w->events.dialogue_text), words, sizeof words);
    memcpy(palette + 256 + WINDOW_PALETTE * 16, ct_hud_palette[window_colour], 32);
    palette_dirty = 1;
    /* The next dialogue box must load its own colours again. */
    palette_colour = PALETTE_COLOUR_NONE;
    canvas_flip(0, 0);
    platform_fill32(0, canvas, 2048);
    hud_message(words);
    window_end(WINDOW_TREASURE);
    memcpy(last_dialogue, w->events.dialogue_text, strlen(w->events.dialogue_text) + 1);
    w->dialogue_next_offset = 0;
    notice_hold = (uint16_t)frames;
    w->notice_frames = 0;
    w->dialogue_typing = 1;
}

/* One frame of an open popup: A is ignored, as on the SNES, until the page
   would have finished typing and holding. */
static void treasure_step(WorldState *w)
{
    if (notice_hold && --notice_hold) {
        return;
    }
    w->dialogue_typing = 0;
    w->dialogue_shown = w->events.dialogue_offset + 1u;
}

/* Tech/Item Info: the original description in a top window at canvas
   (0,32), as wide as the screen allows; wrapped at a space onto a second
   line only when it is wider than 240 pixels. */
static void hud_info(const EventVm *v, const char *s)
{
    char first[64];
    unsigned i, width = 0, cut = 0, len, w1, w2;
    int box;
    char named[NAME_LETTER_LINE_BYTES];
    s = name_letters_text(v->names, s, named);
    len = (unsigned)strlen(s);
    if (!len) {
        return;
    }
    for (i = 0; i < len && i < sizeof first - 1; i++) {
        width += small_width((unsigned char)s[i]);
        if (width > INFO_TEXT_W) {
            break;
        }
        if (s[i] == ' ') {
            cut = i;
        }
    }
    if (i == len) {
        cut = len;
    }
    memcpy(first, s, cut);
    first[cut] = 0;
    w1 = small_text_width(first);
    w2 = cut < len ? small_text_width(s + cut + 1) : 0;
    box = hud_round8((w1 > w2 ? w1 : w2) + 13);
    for (i = 0; i < 4; i++) {
        platform_fill32(0, canvas + (i * 64 + 32) * 8, 256);
    }
    hud_box(INFO_X, HUD_POPUP_Y, box, cut < len ? 24 : 16, HUD_RIM);
    text(hud_centre_x(INFO_X, box, w1), HUD_POPUP_Y + 5, first, INK);
    if (cut < len) {
        text(hud_centre_x(INFO_X, box, w2), HUD_POPUP_Y + 5 + LINE_PITCH, s + cut + 1, INK);
    }
    hud_info_w = (uint8_t)box;
    hud_info_x = (int16_t)((240 - box) / 2);
    hud_info_h = (uint8_t)(cut < len ? 24 : 16);
}

static __attribute__((optimize("O2"))) void hud_right(int right, int y, const char *s, unsigned ink)
{
    window_ink = ink;
    text(right - (int)small_text_width(s), y, s, INK);
    window_ink = TEXT_BODY;
}

/* Brackets: four corner tiles at canvas (240..255, y..y+15), each a
   five-pixel L with the text shadow inside it; white ones (rows 0..15)
   mark targets, gold ones (rows 16..31) a combo's partners. */
static void hud_corners(int y, unsigned ink)
{
    static const int8_t corners[4][4] = {
        {0, 0, 1, 1}, {15, 0, -1, 1}, {0, 15, 1, -1}, {15, 15, -1, -1}};
    unsigned k;
    for (k = 0; k < 4; k++) {
        int cx = HUD_CORNER_X + corners[k][0], cy = y + corners[k][1], dx = corners[k][2],
            dy = corners[k][3];
        int x0 = dx > 0 ? cx : cx - 4, y0 = dy > 0 ? cy : cy - 4;
        window_rect(x0 + dx, cy + dy, x0 + dx + 5, cy + dy + 1, TEXT_SHADOW);
        window_rect(cx + dx, y0 + dy, cx + dx + 1, y0 + dy + 5, TEXT_SHADOW);
        window_rect(x0, cy, x0 + 5, cy + 1, ink);
        window_rect(cx, y0, cx + 1, y0 + 5, ink);
    }
}

/* Draw the battle gauge's outline and empty trough around its fill. */
static void hud_gauge_frame(int x, int y, int width)
{
    window_rect(x, y, x + width, y + 1, HUD_OUTLINE);
    window_rect(x, y + 3, x + width, y + 4, HUD_OUTLINE);
    window_rect(x - 1, y + 1, x, y + 3, HUD_OUTLINE);
    window_rect(x + width, y + 1, x + width + 1, y + 3, HUD_OUTLINE);
    window_rect(x, y + 1, x + width, y + 3, HUD_TROUGH);
}

static void hud_panel_frame(int x)
{
    hud_box(x, 0, PANEL_W, PANEL_H, HUD_RIM);
    if (hud_gauge) {
        hud_gauge_frame(x + 4, BAR_Y, BAR_W);
    }
}

/* Copy a panel slot's 40 tiles into hud_menu_panel (load=0) or back. */
static void hud_panel_tiles(int x, int load)
{
    unsigned first = (unsigned)x / WINDOW_TILE_EDGE;
    unsigned columns = PANEL_W / WINDOW_TILE_EDGE;
    for (unsigned row = 0; row < HUD_TEXTURE_ROWS; ++row) {
        for (unsigned column = 0; column < columns;) {
            unsigned tile = first + column;
            unsigned run = WINDOW_OBJ_TILES - tile % WINDOW_OBJ_TILES;
            if (run > columns - column) {
                run = columns - column;
            }
            volatile uint32_t *dest = canvas + (tile / WINDOW_OBJ_TILES) * WINDOW_OBJ_WORDS +
                                      row * WINDOW_OBJ_TILES * WINDOW_TILE_EDGE +
                                      (tile % WINDOW_OBJ_TILES) * WINDOW_TILE_EDGE;
            uint32_t *saved = hud_menu_panel + (row * columns + column) * WINDOW_TILE_EDGE;
            if (load) {
                platform_copy32(saved, dest, run * WINDOW_TILE_EDGE);
            } else {
                platform_copy32((const void *)dest, saved, run * WINDOW_TILE_EDGE);
            }
            column += run;
        }
    }
}

/* Once per battle, one stage per frame of the battle's intro so no frame
   pays for more than one box. The first frame is left alone (the battle's
   setup and song start share it); then the menu form of a panel (saved as
   whole tiles), each present member's panel frame, labels and empty gauge,
   then the bracket tiles. */
enum { HUD_BUILD_STAGES = 6 };

static __attribute__((noinline)) void hud_background_build(const CtBattle *b)
{
    unsigned i, stage = hud_background_ready;
    if (!stage) {
        hud_background_ready = 1;
        return;
    }
    --stage;
    canvas = hud_background;
    surface_window = 1;
    window_x = window_y = 0;
    if (!stage) {
        platform_fill32(0, hud_background, 2048);
        hud_box(0, 0, PANEL_W, PANEL_H, HUD_RIM);
        for (i = 0; i < 3; i++) {
            text(hud_command_x[i] + 5, hud_command_y[i], hud_commands[i], INK);
        }
        hud_panel_tiles(0, 0);
    } else if (stage < 4) {
        int x = (int)(stage - 1) * PANEL_W;
        if (b->units[stage - 1].present) {
            hud_panel_frame(x);
            window_ink = HUD_LABEL;
            text(x + 22, 3, "HP", INK);
            text(x + 22, 11, "MP", INK);
            window_ink = TEXT_BODY;
        } else if (stage == 1) {
            window_rect(0, 0, PANEL_W, 32, 0); /* the menu form's slot */
        }
    } else {
        hud_corners(0, TEXT_BODY);
        hud_corners(16, HUD_ACTIVE);
    }
    surface_window = 0;
    hud_background_ready = (uint8_t)(stage + 2);
}

enum { HUD_REUSE_HP = 1, HUD_REUSE_MP = 2, HUD_HP_Y = 3, HUD_MP_Y = 11 };

/* Runs of a tile's rows, copied as blocks: read and written a row at a time from the
   cartridge, the three panels' numbers took 30,000 cycles of the frame a tech starts on. */
enum { METRIC_FIRST_ROW = 3, METRIC_UPPER_ROWS = WINDOW_TILE_EDGE - METRIC_FIRST_ROW };

typedef struct {
    uint32_t rows[METRIC_UPPER_ROWS];
} __attribute__((may_alias)) MetricUpperRows;

typedef struct {
    uint32_t rows[WINDOW_GLYPH_ROWS - METRIC_UPPER_ROWS];
} __attribute__((may_alias)) MetricLowerRows;

/* Both metrics start on the same row of a tile. */
typedef char HudMetricRowsMatch[(HUD_HP_Y % WINDOW_TILE_EDGE == METRIC_FIRST_ROW &&
                                 HUD_MP_Y % WINDOW_TILE_EDGE == METRIC_FIRST_ROW)
                                    ? 1
                                    : -1];

/* A status glyph and its shadow can cross a tile row. Copy the scanlines
   they occupy while leaving the other metric and gauge available to redraw. */
static __attribute__((noinline, target("arm"), optimize("O2"))) void
hud_copy_metric(const uint32_t *from, unsigned panel, unsigned y)
{
    enum { TILE_ROW_WORDS = WINDOW_OBJ_TILES * WINDOW_TILE_EDGE };

    unsigned start = panel * (PANEL_W / 8);
    unsigned end = start + PANEL_W / 8;
    unsigned top = y / WINDOW_TILE_EDGE * TILE_ROW_WORDS;
    for (unsigned tile = start; tile < end; ++tile) {
        unsigned upper = ((tile >> 3) << 9) + (tile & 7) * 8 + top + METRIC_FIRST_ROW;
        unsigned lower = upper - METRIC_FIRST_ROW + TILE_ROW_WORDS;
        if (tile != start && tile + 1 != end) {
            *(MetricUpperRows *)(uintptr_t)(canvas + upper) =
                *(const MetricUpperRows *)(from + upper);
            *(MetricLowerRows *)(uintptr_t)(canvas + lower) =
                *(const MetricLowerRows *)(from + lower);
            continue;
        }
        /* Both rims occupy the outer two pixels. The text and shadow
           fit between them even when the selected member changes. */
        uint32_t preserve = tile == start ? 0x000000ffu : 0xff000000u;
        for (unsigned row = 0; row < WINDOW_GLYPH_ROWS; ++row) {
            unsigned word =
                row < METRIC_UPPER_ROWS ? upper + row : lower + row - METRIC_UPPER_ROWS;
            canvas[word] = (canvas[word] & preserve) | (from[word] & ~preserve);
        }
    }
}

/* The canvas page that is not being drawn, which is on screen. */
static const uint32_t *hud_shown_page(void)
{
    return (const uint32_t *)(OBJ_TILES + (window_page ^ 1) * 256 * 32);
}

static void hud_metric_draw(int x, unsigned y, unsigned value, unsigned maximum, unsigned ink)
{
    char line[16];
    hud_number(line, value);
    unsigned n = (unsigned)strlen(line);
    line[n++] = '/';
    hud_number(line + n, maximum);
    hud_right(x + PANEL_W - 3, (int)y, line, ink);
}

static unsigned hud_hp_ink(const CtBattleUnit *u)
{
    return !u->stats.hp                            ? HUD_DIM
           : u->stats.hp * 4u <= u->stats.max_hp ? HUD_WARN
                                                 : TEXT_BODY;
}

/* Ready gauges are filled on the panel; charging ones by OBJs (battle_hud_oam). */
static int hud_gauge_ready(const CtBattle *b, const CtBattleUnit *u)
{
    return hud_gauge && u->stats.hp && u->atb.phase != CT_ATB_CHARGING &&
           b->phase != BATTLE_INTRO;
}

static void hud_gauge_fill(int x)
{
    window_rect(x + 4, BAR_Y + 1, x + 4 + BAR_W, BAR_Y + 3, HUD_READY);
}

static __attribute__((section(".work_window"), noinline)) void
work_hud_panel(const CtBattle *b, const EventVm *v, unsigned i, unsigned reuse)
{
    const CtBattleUnit *u = b->units + i;
    int x = (int)i * PANEL_W;
    unsigned n;
    int active = i == b->selected && !b->paused && b->phase == BATTLE_RUNNING;
    if (active && b->menu_open) {
        /* The action menu replaces this panel; in a submenu the other
           commands dim (same glyphs, new ink), and Combo stays dim while
           the member has no dual or triple. A solo party has no Combo. */
        unsigned known = battle_combo_shown(b, v);
        hud_panel_tiles(x, 1);
        hud_menu = (uint8_t)(1u << i);
        for (n = 0; n < 4; n++) {
            /* An absent Combo has no rendered row. Avoid scanning all
               source combination records just to discard that row. */
            if (n == BATTLE_COMBO && !known) {
                break;
            }
            /* Tech and Combo also dim while nothing in them can be chosen
               (no MP, partners not ready), lighting again once it can. */
            /* b->usable bits 0 and 1 are battle_command_usable for Tech and Combo, taken
               this frame (battle.c usable_mask): the scan is not run again here. */
            int usable = n == BATTLE_TECH    ? (b->usable & 1)
                         : n == BATTLE_COMBO ? (b->usable >> 1) & 1
                         : n == BATTLE_ITEM  ? (b->usable >> 15) & 1
                                             : 1;
            int dim = (b->menu != BATTLE_COMMAND && n != b->cursor) || !usable;
            /* Combo is not in the saved menu form: it appears once the
               party has learned a dual or triple tech. */
            if (n == BATTLE_COMBO && !dim) {
                text(x + hud_command_x[n] + 5, hud_command_y[n], hud_commands[n], INK);
            }
            if (dim) {
                window_ink = HUD_DIM;
                text(x + hud_command_x[n] + 5, hud_command_y[n], hud_commands[n], INK);
                window_ink = TEXT_BODY;
            }
            if (n == b->cursor) {
                choice_cursor(x + hud_command_x[n], hud_command_y[n]);
            }
        }
    }
    if (active) {
        hud_rim(x, 0, PANEL_W, PANEL_H, HUD_ACTIVE);
    }
    if (hud_menu & (1u << i)) {
        return;
    }
    if (reuse & HUD_REUSE_HP) {
        hud_copy_metric(hud_shown_page(), i, HUD_HP_Y);
    } else {
        hud_metric_draw(x, HUD_HP_Y, u->stats.hp, u->stats.max_hp, hud_hp_ink(u));
    }
    if (reuse & HUD_REUSE_MP) {
        hud_copy_metric(hud_shown_page(), i, HUD_MP_Y);
    } else {
        hud_metric_draw(x, HUD_MP_Y, u->stats.mp, u->stats.max_mp, TEXT_BODY);
    }
    if (hud_gauge_ready(b, u)) {
        hud_gauge_fill(x);
    }
}

static void hud_panel(const CtBattle *b, const EventVm *v, unsigned i, unsigned reuse)
{
    platform_work_bank(PLATFORM_WORK_WINDOW);
    work_hud_panel(b, v, i, reuse);
}

/* A three-line scroll mark, pointing up or down. */
static void hud_arrow(int x, int y, int up)
{
    int r;
    for (r = 0; r < 3; r++) {
        int half = up ? r : 2 - r;
        window_rect(x + 2 - half, y + r, x + 3 + half, y + r + 1, TEXT_BODY);
    }
}

/* The original's star in front of a magic tech; returns the column of the name.
   `cap_bottom` is the capitals' last row in the list's font (icon_centre_dy). */
static int magic_star(int x, int y, unsigned tech, int cap_bottom)
{
    if (ct_battle_tech_sources[tech][0] != CT_BATTLE_MAGIC_ICON) {
        return x;
    }
    /* The star is gold in the window's ink and the menus' alike, and dims with its tech. */
    unsigned name_ink = window_ink;
    if (name_ink == TEXT_BODY) {
        window_ink = HUD_ACTIVE;
    }
    shop_icon(CT_BATTLE_MAGIC_ICON, x, y + icon_centre_dy(CT_BATTLE_MAGIC_ICON, cap_bottom), GOLD);
    window_ink = name_ink;
    return x + (int)icon_advance(CT_BATTLE_MAGIC_ICON - SHOP_ICON_FIRST + DIALOGUE_ICON_FIRST);
}

/* The Tech, Item or Combo list in place of the panels: one window with the
   normal border, two lines of BATTLE_LIST_COLUMNS entries (name, then
   the member's own MP cost or the count), dim when the tech cannot be
   chosen, and scroll marks at the right edge. Combo shows its Double and
   Triple tabs (L/R) in a column of their own, inside the same window. */
static __attribute__((optimize("O2"))) void hud_list(const CtBattle *b, const EventVm *v)
{
    unsigned lo = 0, hi = b->choice_count, i, rows;
    int combo = b->menu == BATTLE_COMBOS, x0 = combo ? COMBO_X : LIST_X,
        pitch = combo ? COMBO_PITCH : LIST_PITCH;
    int right = combo ? COMBO_RIGHT : LIST_RIGHT, arrow = combo ? COMBO_ARROW_X : LIST_ARROW_X;
    window_rect(LIST_W, 0, 240, 32, 0);
    hud_box(0, 0, LIST_W, PANEL_H, HUD_RIM);
    if (combo) {
        if (b->combo_tab) {
            lo = b->combo_split;
        } else {
            hi = b->combo_split;
        }
        /* The open tab is gold; the other is white while L/R can turn to
           it and dim while nothing in it can be chosen (redrawn the frame
           a partner readies, falls or regains MP). */
        window_ink = !b->combo_tab                      ? HUD_ACTIVE
                     : battle_combo_tab_usable(b, v, 0) ? TEXT_BODY
                                                        : HUD_DIM;
        text(4, 6, "2x", INK);
        /* Triple techs need a third member: no tab without one. */
        if (battle_party_size(b) >= 3) {
            window_ink = b->combo_tab                       ? HUD_ACTIVE
                         : battle_combo_tab_usable(b, v, 1) ? TEXT_BODY
                                                            : HUD_DIM;
            text(4, 14, "3x", INK);
        }
        window_ink = TEXT_BODY;
        window_rect(COMBO_DIVIDER, 4, COMBO_DIVIDER + 1, 22, HUD_OUTLINE);
        window_rect(COMBO_DIVIDER + 1, 4, COMBO_DIVIDER + 2, 22, HUD_RIM);
    }
    if (hi <= lo) {
        text(x0 + 6, 6,
             b->menu == BATTLE_ITEMS   ? "No items"
             : b->menu == BATTLE_TECHS ? "No techs"
             : b->combo_tab            ? "No triple techs"
                                       : "No double techs",
             INK);
    }
    for (i = 0; i < BATTLE_LIST_ROWS * BATTLE_LIST_COLUMNS; i++) {
        unsigned at = lo + b->choice_top * BATTLE_LIST_COLUMNS + i, id, amount = 0, k;
        char count[8];
        int x = x0 + (int)(i % BATTLE_LIST_COLUMNS) * pitch,
            y = 6 + (int)(i / BATTLE_LIST_COLUMNS) * LINE_PITCH;
        if (at >= hi) {
            break;
        }
        id = b->choice_items[at];
        if (b->menu == BATTLE_ITEMS) {
            amount = event_item_count(v, id);
        } else {
            CtBattleTechMembers m;
            battle_tech_members(b, v, id, &m);
            for (k = 0; k < m.count; k++) {
                if (m.seat[k] == b->selected) {
                    amount = m.cost[k];
                }
            }
            if (!battle_tech_usable(b, v, id)) {
                window_ink = HUD_DIM;
            }
        }
        if (b->menu == BATTLE_ITEMS) {
            text(x + 6, y, shop_item_name(v->system, id), INK);
        } else {
            text(magic_star(x + 6, y, id, WINDOW_CAP_BOTTOM), y, ct_battle_tech_names[id], INK);
        }
        hud_number(count, amount);
        hud_right(x + right, y, count, window_ink);
        if (at == b->choice_cursor) {
            choice_cursor(x, y);
        }
    }
    rows = (hi - lo + BATTLE_LIST_COLUMNS - 1) / BATTLE_LIST_COLUMNS;
    if (b->choice_top) {
        hud_arrow(arrow, 4, 1);
    }
    if (b->choice_top + (unsigned)BATTLE_LIST_ROWS < rows) {
        hud_arrow(arrow, 19, 0);
    }
}

/* A combo's members and the MP each pays, in the top window: a member who
   is short of MP in the warning gold, a partner who is not ready dim. */
static void hud_members(const CtBattle *b, const EventVm *v, unsigned id)
{
    CtBattleTechMembers m;
    unsigned k, n;
    char part[3][24];
    int width = 0, x;
    battle_tech_members(b, v, id, &m);
    for (k = 0; k < m.count; k++) {
        const char *name = m.seat[k] < 3 ? battle_unit_name(b, v, m.seat[k]) : "";
        n = (unsigned)strlen(name);
        if (n > 12) {
            n = 12;
        }
        memcpy(part[k], name, n);
        part[k][n++] = ' ';
        hud_number(part[k] + n, m.cost[k]);
        n = (unsigned)strlen(part[k]);
        memcpy(part[k] + n, k + 1 < m.count ? " MP," : " MP", k + 1 < m.count ? 5 : 4);
        width += (int)small_text_width(part[k]) + (k ? 4 : 0);
    }
    hud_message("");
    x = hud_centre_x(64, hud_round8((unsigned)width + 13), (unsigned)width);
    width = hud_round8((unsigned)width + 13);
    hud_box(64, HUD_POPUP_Y, width, 16, HUD_RIM);
    hud_second_w = (uint8_t)width;
    hud_second_x = (int16_t)((240 - width) / 2);
    for (k = 0; k < m.count; k++) {
        unsigned s = m.seat[k];
        window_ink = s >= 3 || b->units[s].stats.mp < m.cost[k] ? HUD_WARN
                     : s != b->selected && !(b->units[s].atb.phase == CT_ATB_READY &&
                                             !b->units[s].queued && b->units[s].stats.hp)
                         ? HUD_DIM
                         : TEXT_BODY;
        text(x, HUD_POPUP_Y + 5, part[k], INK);
        x += (int)small_text_width(part[k]) + 4;
    }
    window_ink = TEXT_BODY;
}

/* "  13/13" after the name of an enemy that the Sight Scope reads. */
static void hud_target_hp(const CtBattle *b, unsigned unit, char *out)
{
    const CtBattleStats *stats = &b->units[unit].stats;

    *out++ = ' ';
    *out++ = ' ';
    hud_number(out, stats->hp);
    out += strlen(out);
    *out++ = '/';
    hud_number(out, stats->max_hp);
}

/* Whom the action reaches: the cursor's unit first, then each other
   creature once in slot order, equal names counted ("Gato, Blue Imp x2"). */
static void hud_targets(const CtBattle *b, const EventVm *v)
{
    char line[64];
    unsigned order[11], n = 0, i, j, len = 0, done = 0;
    uint16_t set = b->target_set ? b->target_set : (uint16_t)(1u << b->target);
    if (b->target < BATTLE_UNITS && (set & (1u << b->target))) {
        order[n++] = b->target;
    }
    for (i = 0; i < BATTLE_UNITS; i++) {
        if ((set & (1u << i)) && i != b->target) {
            order[n++] = i;
        }
    }
    for (i = 0; i < n; i++) {
        if (!(done & (1u << order[i]))) {
            const char *name = battle_unit_name(b, v, order[i]);
            unsigned same = 0, l = (unsigned)strlen(name);
            for (j = i; j < n; j++) {
                if (!strcmp(battle_unit_name(b, v, order[j]), name)) {
                    /* A body part and its anchor are one creature, counted once. */
                    done |= 1u << order[j];
                    if (!battle_unit_is_body_part(b, order[j])) {
                        ++same;
                    }
                }
            }
            if (!same) {
                same = 1;
            }
            if (len + l + 8 >= sizeof line) {
                len = sizeof line;
                break;
            }
            if (len) {
                line[len++] = ',';
                line[len++] = ' ';
            }
            memcpy(line + len, name, l);
            len += l;
            if (same > 1) {
                line[len++] = ' ';
                line[len++] = 'x';
                hud_number(line + len, same);
                len += (unsigned)strlen(line + len);
            }
        }
    }
    if (len < sizeof line) {
        line[len] = 0;
    }
    if (len >= sizeof line || small_text_width(line) > HUD_TEXT_W) {
        /* Too many different names: the side, or the cursor's unit and a
           count ("Blue Imp and 3 more"). */
        if (b->target_all) {
            memcpy(line, set & 7 ? "All allies" : "All enemies", 12);
        } else {
            const char *name = battle_unit_name(b, v, order[0]);
            len = (unsigned)strlen(name);
            memcpy(line, name, len);
            memcpy(line + len, " and ", 5);
            len += 5;
            hud_number(line + len, n - 1);
            len += (unsigned)strlen(line + len);
            memcpy(line + len, " more", 6);
        }
    } else if (n == 1 && battle_unit_shows_hp(b, order[0])) {
        hud_target_hp(b, order[0], line + len);
    }
    hud_message(line);
}

static const char *hud_battle_message(const CtBattle *b)
{
    switch (b->message) {
    case 1:
        return "Not enough MP";
    case 2:
        return "Can't run away!";
    case 4:
        return b->menu == BATTLE_COMBOS && b->combo_tab ? "Partners aren't ready"
                                                        : "Partner isn't ready";
    case 5:
        return "Requires the Grandleon";
    default:
        return "Effect not implemented yet";
    }
}

/* A status panel is redrawn only when something it shows changed. The HUD is double
   buffered, and the page on screen holds each panel as last drawn: an unchanged panel
   is copied from there, its 36 tiles, instead of drawn glyph by glyph again. The
   signature is every input hud_panel reads. */
enum {
    PANEL_SIGNATURE = 20,
    PANEL_SIGN_ACTIVE = 0,
    PANEL_SIGN_MENU = 1,
    PANEL_SIGN_HP = 6,
    PANEL_SIGN_MP = 10,
    PANEL_SIGN_METRIC_BYTES = 4,
    PANEL_SIGN_GAUGE = 14,
    PANEL_SIGN_INTRO = 16,
    PANEL_SIGN_COLOUR = 17
};

static uint8_t panel_signature[2][3][PANEL_SIGNATURE], panel_valid[2];

static int panel_bytes_same(const uint8_t *a, const uint8_t *b, unsigned first, unsigned count)
{
    for (unsigned k = first; k < first + count; ++k) {
        if (a[k] != b[k]) {
            return 0;
        }
    }
    return 1;
}

static int panel_same(const uint8_t *a, const uint8_t *b)
{
    return panel_bytes_same(a, b, 0, PANEL_SIGNATURE);
}

/* The numbers of one panel that `to` shares with `from`, as HUD_REUSE bits. */
static unsigned panel_reuse(const uint8_t *from, const uint8_t *to)
{
    unsigned reuse = 0;
    if (from[PANEL_SIGN_MENU] || to[PANEL_SIGN_MENU] ||
        from[PANEL_SIGN_COLOUR] != to[PANEL_SIGN_COLOUR]) {
        return 0;
    }
    if (panel_bytes_same(from, to, PANEL_SIGN_HP, PANEL_SIGN_METRIC_BYTES)) {
        reuse |= HUD_REUSE_HP;
    }
    if (panel_bytes_same(from, to, PANEL_SIGN_MP, PANEL_SIGN_METRIC_BYTES)) {
        reuse |= HUD_REUSE_MP;
    }
    return reuse;
}

/* 1 when two panels differ in nothing but their numbers and how full the gauge is. */
static int panel_frame_same(const uint8_t *a, const uint8_t *b)
{
    return !a[PANEL_SIGN_ACTIVE] && !a[PANEL_SIGN_MENU] &&
           panel_bytes_same(a, b, 0, PANEL_SIGN_HP) &&
           a[PANEL_SIGN_GAUGE] == b[PANEL_SIGN_GAUGE] &&
           panel_bytes_same(a, b, PANEL_SIGN_INTRO, PANEL_SIGNATURE - PANEL_SIGN_INTRO);
}

/* The gauge's two rows as the backdrop has them, empty. */
static void hud_gauge_clear(unsigned panel)
{
    enum {
        GAUGE_ROW = BAR_Y + 1,
        GAUGE_AT = GAUGE_ROW / WINDOW_TILE_EDGE * WINDOW_OBJ_TILES * WINDOW_TILE_EDGE +
                   GAUGE_ROW % WINDOW_TILE_EDGE
    };

    unsigned first = panel * (PANEL_W / WINDOW_TILE_EDGE);
    for (unsigned tile = first; tile < first + PANEL_W / WINDOW_TILE_EDGE; ++tile) {
        unsigned at = tile / WINDOW_OBJ_TILES * WINDOW_OBJ_WORDS +
                      tile % WINDOW_OBJ_TILES * WINDOW_TILE_EDGE + GAUGE_AT;
        canvas[at] = hud_background[at];
        canvas[at + 1] = hud_background[at + 1];
    }
}

/* Bring the panel this page still holds up to date. `held` numbers are right already,
   `shown` ones are copied from the page on screen and the rest are drawn. */
static void panel_update(const CtBattle *b, unsigned i, unsigned held, unsigned shown)
{
    const CtBattleUnit *u = b->units + i;
    int x = (int)i * PANEL_W;

    if (!(held & HUD_REUSE_HP)) {
        int copy = (shown & HUD_REUSE_HP) != 0;
        hud_copy_metric(copy ? hud_shown_page() : hud_background, i, HUD_HP_Y);
        if (!copy) {
            hud_metric_draw(x, HUD_HP_Y, u->stats.hp, u->stats.max_hp, hud_hp_ink(u));
        }
    }
    if (!(held & HUD_REUSE_MP)) {
        int copy = (shown & HUD_REUSE_MP) != 0;
        hud_copy_metric(copy ? hud_shown_page() : hud_background, i, HUD_MP_Y);
        if (!copy) {
            hud_metric_draw(x, HUD_MP_Y, u->stats.mp, u->stats.max_mp, TEXT_BODY);
        }
    }
    if (hud_gauge_ready(b, u)) {
        hud_gauge_fill(x);
    } else {
        hud_gauge_clear(i);
    }
}

static void panel_sign(const CtBattle *b, const EventVm *v, unsigned i, uint8_t *sig)
{
    const CtBattleUnit *u = b->units + i;
    int active = i == b->selected && !b->paused && b->phase == BATTLE_RUNNING;
    unsigned menu = active && b->menu_open;

    /* Menu inputs belong only to the member displaying the menu. The
       other panels depend on their own numbers, rim and ready gauge. */
    sig[0] = (uint8_t)active;
    sig[1] = (uint8_t)menu;
    sig[2] = menu ? b->menu : 0;
    sig[3] = menu ? b->cursor : 0;
    sig[4] = menu ? (uint8_t)((b->usable & 3) | (b->usable >> 13 & 4)) : 0;
    sig[5] = menu ? (uint8_t)battle_combo_shown(b, v) : 0;
    sig[6] = (uint8_t)u->stats.hp;
    sig[7] = (uint8_t)(u->stats.hp >> 8);
    sig[8] = (uint8_t)u->stats.max_hp;
    sig[9] = (uint8_t)(u->stats.max_hp >> 8);
    sig[10] = (uint8_t)u->stats.mp;
    sig[11] = (uint8_t)(u->stats.mp >> 8);
    sig[12] = (uint8_t)u->stats.max_mp;
    sig[13] = (uint8_t)(u->stats.max_mp >> 8);
    sig[14] = hud_gauge;
    sig[15] = (uint8_t)(u->atb.phase == CT_ATB_CHARGING);
    sig[16] = (uint8_t)(b->phase == BATTLE_INTRO);
    sig[17] = window_colour;
    sig[18] = u->present;
    sig[19] = (uint8_t)i;
}

/* A panel's 9 x 4 tiles. Neighbouring tiles of a row are 8 words apart inside a
   64-pixel column, so each row is one copy per column it touches (8 copies for
   the panel, not 36: the per-call cost dominated). */
static void panel_copy(unsigned i, const volatile uint32_t *from)
{
    unsigned ty, column = i * (PANEL_W / 8), last = column + PANEL_W / 8;
    for (ty = 0; ty < 4; ty++) {
        unsigned tx = column;
        while (tx < last) {
            unsigned run = 8 - (tx & 7), at = ((tx >> 3) << 9) + (ty << 6) + ((tx & 7) << 3);
            if (tx + run > last) {
                run = last - tx;
            }
            platform_copy32((const void *)(from + at), canvas + at, run * 8);
            tx += run;
        }
    }
}

/* In the Magus fight (its stage) and the Ocean Palace Lavos fight, an action in progress
   does not redraw the HUD for what only changes its numbers and gauges (MP paid, HP
   taken, a gauge filling): one redraw, 30,000-55,000 cycles, landed on frames already
   carrying the action's effects. It redraws once the action ends. What the player acts
   on or reads still redraws at once: the menus and their cursors, the selected member,
   the tech name box and messages, pause and the results. */
enum { HUD_FREEZE_LAVOS_SCENE = 467 };

static uint32_t hud_drawn_key;

static uint32_t hud_essential_key(const CtBattle *b)
{
    uint32_t key = b->phase | (uint32_t)b->paused << 4 | (uint32_t)b->selected << 5 |
                   (uint32_t)b->menu << 9 | (uint32_t)b->menu_open << 13 |
                   (uint32_t)b->cursor << 14 | (uint32_t)b->target << 17;
    key = key * 131u +
          ((uint32_t)b->box | (uint32_t)b->message << 8 | (uint32_t)b->system_message << 16);
    key = key * 131u + ((uint32_t)b->choice_cursor | (uint32_t)b->choice_top << 8 |
                        (uint32_t)b->choice_count << 16 | (uint32_t)b->combo_tab << 24);
    return key * 131u + ((uint32_t)b->result_visible | (uint32_t)b->result_index << 8 |
                         (uint32_t)b->learned << 16);
}

static int hud_frozen(const WorldState *w)
{
    unsigned scene = w->scene->id;
    if (window_kind != WINDOW_BATTLE || !w->battle.action) {
        return 0;
    }
    if (scene != BATTLE_STAGE_SCENE && scene != HUD_FREEZE_LAVOS_SCENE) {
        return 0;
    }
    return hud_essential_key(&w->battle) == hud_drawn_key;
}

static __attribute__((noinline, optimize("O2"))) void prepare_battle(const WorldState *w)
{
    const CtBattle *b = &w->battle;
    const CtBattleFace *face_before = window_kind == WINDOW_BATTLE ? hud_face : 0;
    unsigned i;
    hud_face = 0;
    int list = b->phase == BATTLE_RUNNING && b->selected < 3 &&
               (b->menu == BATTLE_ITEMS || b->menu == BATTLE_TECHS || b->menu == BATTLE_COMBOS);
    if (window_kind != WINDOW_BATTLE) {
        memcpy(palette + 256 + WINDOW_PALETTE * 16, ct_hud_palette[window_colour], 32);
        palette_dirty = 1;
        panel_valid[0] = panel_valid[1] = 0;
        hud_message_pages = 0;
    }
    canvas_flip(0, 0);
    /* The panels this page still holds from the redraw before last. */
    unsigned held = panel_valid[window_page];
    panel_valid[window_page] = 0;
    hud_panels = hud_result = hud_menu = hud_list_shown = 0;
    hud_second_w = hud_info_w = 0;
    if (b->phase == BATTLE_DEFEAT || b->phase == BATTLE_UNSUPPORTED) {
        int width;
        platform_fill32(0, canvas, 2048);
        if (b->phase == BATTLE_DEFEAT) {
            if (w->events.system[SAVED_BATTLE_ROOM_FLAGS] & 0x20) {
                window_end(WINDOW_BATTLE);
                window_key = b->revision;
                return;
            }
            static const char fallen[] = "The party has fallen...";
            width = hud_round8(small_text_width(fallen) + 14);
            hud_box(0, 0, width, 16, HUD_RIM);
            text(hud_centre_x(0, width, small_text_width(fallen)), 5, fallen, INK);
            hud_result_h = 16;
        } else {
            static const char unported[] = "Unported battle instruction";
            width = hud_round8(small_text_width(unported) + 14);
            hud_box(0, 0, width, 32, HUD_RIM);
            text(hud_centre_x(0, width, small_text_width(unported)), 5, unported, INK);
            hud_result_h = 32;
            hex_text(hud_centre_x(0, width, small_text_width("00")), 5 + LINE_PITCH,
                     b->unsupported_op, 2);
        }
        hud_result_w = (uint8_t)width;
        hud_result = 1;
        window_end(WINDOW_BATTLE);
        window_key = b->revision;
        return;
    }
    /* Every path that shows a lower-half popup builds or copies it below.
       Only the panel rows and corner tiles need the backdrop here. */
    if (list) {
        for (i = 0; i < HUD_CANVAS_COLUMNS; ++i) {
            unsigned column = i * WINDOW_OBJ_WORDS;
            platform_copy32(hud_background + column, canvas + column, HUD_BACKDROP_WORDS);
        }
        hud_list(b, &w->events);
        hud_list_shown = 1;
    } else {
        enum {
            PANEL_END_TILE = 3 * PANEL_W / WINDOW_TILE_EDGE,
            CANVAS_TILE_COLUMNS = 256 / WINDOW_TILE_EDGE
        };

        for (unsigned row = 0; row < HUD_TEXTURE_ROWS; ++row) {
            unsigned at = (PANEL_END_TILE / WINDOW_OBJ_TILES) * WINDOW_OBJ_WORDS +
                          row * WINDOW_OBJ_TILES * WINDOW_TILE_EDGE +
                          (PANEL_END_TILE % WINDOW_OBJ_TILES) * WINDOW_TILE_EDGE;
            platform_copy32(hud_background + at, canvas + at,
                            (CANVAS_TILE_COLUMNS - PANEL_END_TILE) * WINDOW_TILE_EDGE);
        }
        for (i = 0; i < 3; ++i) {
            if (!b->units[i].present) {
                panel_copy(i, hud_background);
            }
        }
    }
    if (!list) {
        for (i = 0; i < 3; i++) {
            if (b->units[i].present) {
                static uint8_t wanted[PANEL_SIGNATURE];
                unsigned page = window_page, other = page ^ 1;
                uint8_t *sig = panel_signature[page][i];
                const uint8_t *prior = panel_signature[other][i];
                int holds = held >> i & 1, shown = panel_valid[other] >> i & 1;
                panel_sign(b, &w->events, i, wanted);
                int kept = holds && panel_same(sig, wanted);
                int copied = !kept && shown && panel_same(prior, wanted);
                int near = !stage_on && holds && panel_frame_same(sig, wanted);
                unsigned held_numbers = near ? panel_reuse(sig, wanted) : 0;
                unsigned shown_numbers = !stage_on && shown ? panel_reuse(prior, wanted) : 0;
                memcpy(sig, wanted, PANEL_SIGNATURE);
                if (kept || copied) {
                    if (copied) {
                        panel_copy(i, hud_shown_page());
                    }
                    if (sig[PANEL_SIGN_ACTIVE] && sig[PANEL_SIGN_MENU]) {
                        hud_menu = (uint8_t)(1u << i);
                    }
                } else if (near) {
                    panel_update(b, i, held_numbers, shown_numbers);
                } else {
                    panel_copy(i, hud_background);
                    hud_panel(b, &w->events, i, shown_numbers);
                }
                panel_valid[page] |= (uint8_t)(1u << i);
                hud_panels |= (uint8_t)(1u << i);
            }
        }
    }
    if (b->paused) {
        hud_message_reuse("Paused");
    } else if (b->phase == BATTLE_VICTORY && b->result_visible) {
        /* The SNES victory messages, one at a time in the top window;
           zero rewards were left out of the plan. */
        unsigned kind = b->result_kinds[b->result_index];
        uint32_t values[3];
        char line[48];
        values[0] = b->reward_xp;
        values[1] = b->reward_tp;
        values[2] = b->reward_gold;
        if (kind == BATTLE_RESULT_ESCAPED) {
            hud_message_reuse("Ran away!");
        } else if (kind == BATTLE_RESULT_LEARNED) {
            battle_result_learned(line, &w->events, battle_result_tech(b));
            hud_message_reuse(line);
        } else if (kind == BATTLE_RESULT_LEVEL) {
            hud_message_reuse("Level up!");
        } else {
            battle_result_format(line, (enum CtBattleResultKind)kind, values[kind]);
            hud_message_reuse(line);
        }
    }
    /* An enemy tech's name box (CD/0295) has the window to itself, over
       the chooser's target names and Tech/Item Info. */
    else if (b->phase == BATTLE_RUNNING && (b->box || battle_system_message_shown(b)) &&
             !b->message) {
        hud_spoken_line(w, face_before);
    } else if (b->phase == BATTLE_RUNNING && b->selected != BATTLE_NONE) {
        if (b->message) {
            hud_message_reuse(hud_battle_message(b));
        } else if (list && b->choice_count) {
            unsigned id = b->choice_items[b->choice_cursor];
            if (settings_get(w->events.system, CT_SETTING_SKILL_INFO)) {
                hud_info(&w->events, b->menu == BATTLE_ITEMS ? ct_battle_item_descs[id]
                                     : id < 118              ? ct_battle_tech_descs[id]
                                                             : "");
            } else if (b->menu == BATTLE_COMBOS) {
                hud_members(b, &w->events, id);
            }
        } else if (b->menu == BATTLE_TARGET && b->target != BATTLE_NONE) {
            hud_targets(b, &w->events);
        }
    } else if (b->message == 2) {
        hud_message_reuse("Can't run away!");
    }
    if (!b->box) {
        hud_face_refused = 0;
    }
    hud_drawn_key = hud_essential_key(b);
    window_end(WINDOW_BATTLE);
    window_key = b->revision;
}

/* One 64x32 OBJ showing the canvas from (cx,cy); cy is a multiple of 8. */
static void hud_obj(int x, int y, unsigned cx, unsigned cy)
{
    oam_add(x, y, 3 | (1 << 2), window_base + (cx >> 6) * 64 + (cy >> 3) * 8, 0, WINDOW_PALETTE,
            0xff, 0, 0);
}

/* The ready highlight (gold rim, ready gauge) pulses gold to pale yellow
   over 32 frames while a member is selected: it stays warmer than any grey
   rim and brighter than the gold-edged window colours. One palette word is
   uploaded per frame; a full palette flush picks it up from palette[]. */
static void hud_pulse(const CtBattle *b)
{
    enum { NO_STEP = 0xFF };

    static uint32_t word;
    static uint16_t colour, shade;
    static uint8_t mixed = NO_STEP; /* the step these two colours are for */
    unsigned at = 256 + WINDOW_PALETTE * 16 + HUD_ACTIVE, t = b->frames & 31, k;
    static const uint8_t gold[3] = {31, 27, 8}, pale[3] = {31, 31, 22};
    /* An open list covers the rim; its stars and tabs share the entry and hold still. */
    int listing = b->menu == BATTLE_ITEMS || b->menu == BATTLE_TECHS || b->menu == BATTLE_COMBOS;
    if (b->selected == BATTLE_NONE || b->paused || b->phase != BATTLE_RUNNING || listing) {
        t = 0;
    } else {
        t = t < 16 ? t : 31 - t;
    }
    /* The shade is five eighths of the gold, in the next palette word. */
    if (mixed != t) {
        mixed = (uint8_t)t;
        colour = shade = 0;
        for (k = 0; k < 3; k++) {
            unsigned c = gold[k] + (pale[k] - gold[k]) * t / 15u;
            colour |= (uint16_t)(c << (k * 5));
            shade |= (uint16_t)((c * 5 / 8) << (k * 5));
        }
    }
    if (palette[at] == colour && palette[at + 1] == shade) {
        return;
    }
    palette[at] = colour;
    palette[at + 1] = shade;
    if (faded_level != 15) {
        return;
    }
    faded[at] = colour;
    faded[at + 1] = shade;
    word = colour | (uint32_t)shade << 16;
    platform_queue_copy(&word, (volatile void *)(0x05000000u + at * 2u), 1);
}

static __attribute__((noinline)) void battle_hud_oam(const WorldState *w)
{
    const CtBattle *b = &w->battle;
    unsigned i, columns = 0;
    int centre;
    /* The strip on the battle's side ($2989 bit 1), windows on the other. */
    int top = battle_hud_top(&w->events), panel_y = top ? 0 : PANEL_Y;
    hud_pulse(b);
    if (hud_result) {
        int x = (240 - hud_result_w) / 2;
        for (i = 0; i * 64 < hud_result_w; i++) {
            hud_obj(x + (int)i * 64, top ? 156 - hud_result_h : 4, i * 64, 0);
        }
        return;
    }
    if (hud_face) {
        hud_face_oam(hud_second_x, top ? 140 : hud_second_y);
    }
    for (i = 0; i * 64 < hud_second_w; i++) {
        hud_obj(hud_second_x + (int)i * 64, top ? 140 : hud_second_y, hud_second_cx + i * 64,
                HUD_POPUP_Y);
    }
    for (i = 0; i * 64 < hud_info_w; i++) {
        hud_obj(hud_info_x + (int)i * 64, top ? 156 - hud_info_h : 4, INFO_X + i * 64, HUD_POPUP_Y);
    }
    /* An open list covers every panel, face and gauge. */
    if (hud_list_shown) {
        for (i = 0; i < 4; i++) {
            hud_obj(LIST_SCREEN_X + (int)i * 64, panel_y, i * 64, 0);
        }
        return;
    }
    /* A party of one or two keeps its panels centred: the canvas holds
       them from x 0, and every OBJ that shows them moves by `centre`. */
    centre = hud_panels ? (240 - PANEL_W * (32 - __builtin_clz(hud_panels))) / 2 : 0;
    /* Faces and charging gauges sit in front of their panels (earlier OAM). */
    for (i = 0; i < 3; i++) {
        if (hud_panels & (1u << i)) {
            const CtBattleUnit *u = b->units + i;
            int x = (int)i * PANEL_W;
            if (!(hud_menu & (1u << i))) {
                oam_add(centre + x + 3, panel_y + 3, 1, FACE_TILES + i * 4, 0, FACE_PALETTE + i,
                        0xff, 0, 0);
            }
            columns |= (1u << (x >> 6)) | (1u << ((x + PANEL_W - 1) >> 6));
            if (hud_gauge && u->stats.hp && u->atb.phase == CT_ATB_CHARGING &&
                b->phase == BATTLE_RUNNING) {
                unsigned fill = battle_math_atb_fill(&u->atb, BAR_W);
                int gx = centre + x + 4;
                for (; fill >= 32; fill -= 32, gx += 32) {
                    oam_add(gx, panel_y + BAR_Y + 1, 1 | (1 << 2), ATB_TILES + 7, 0, WINDOW_PALETTE,
                            0xff, 0, 0);
                }
                for (; fill >= 8; fill -= 8, gx += 8) {
                    oam_add(gx, panel_y + BAR_Y + 1, 0, ATB_TILES + 7, 0, WINDOW_PALETTE, 0xff, 0,
                            0);
                }
                if (fill) {
                    oam_add(gx, panel_y + BAR_Y + 1, 0, ATB_TILES + fill - 1, 0, WINDOW_PALETTE,
                            0xff, 0, 0);
                }
            }
        }
    }
    for (i = 0; i < 4; i++) {
        if (columns & (1u << i)) {
            hud_obj(centre + (int)i * 64, panel_y, i * 64, 0);
        }
    }
}

typedef struct HudBox {
    int left, right, top, bottom;
} HudBox;

/* What to frame for a target without a picture, on the LCD. Scene 174's switches are the
   levers at the right of its chandeliers, so the chandelier is framed; the fourth stands a
   tile left of its lever. Anything else gets a figure's size above its foot. */
static HudBox pictureless_box(const WorldState *w, const EventActor *a)
{
    enum {
        CHANDELIER_SCENE = 174,
        FOURTH_SWITCH_X = 952,
        TILE = 16,
        CHANDELIER_W = 32,
        CHANDELIER_TOP = 1,
        CHANDELIER_BOTTOM = 27,
        FIGURE_W = 16,
        FIGURE_H = 24
    };

    int fx = a->x, fy = a->y;
    HudBox box;

    field_to_screen(w, &fx, &fy);
    if (a->sprite == CT_BATTLE_SWITCH_SPRITE && w->scene->id == CHANDELIER_SCENE) {
        box.right = fx + (a->x == FOURTH_SWITCH_X ? TILE : 0);
        box.left = box.right - CHANDELIER_W;
        box.top = fy + CHANDELIER_TOP;
        box.bottom = fy + CHANDELIER_BOTTOM;
    } else {
        box.left = fx - FIGURE_W / 2;
        box.right = box.left + FIGURE_W - 1;
        box.bottom = fy;
        box.top = fy - FIGURE_H;
    }
    return box;
}

/* Corner brackets around a unit's opaque pixels, `d` pixels out; `tiles`
   is the first corner tile (white targets, gold partners). */
static void hud_bracket(const WorldState *w, unsigned unit, int d, unsigned tiles)
{
    unsigned i, actor = w->battle.units[unit].actor;
    int left = 240, top = 160, right = -1, bottom = -1;
    if (w->battle.units[unit].hidden) {
        return;
    }
    for (i = 0; i < oam_count; i++) {
        const OamInfo *a = oam_info + i;
        if (a->actor != actor) {
            continue;
        }
        if (!a->mask) {
            if (a->x0 < left) {
                left = a->x0;
            }
            if (a->x1 - 1 > right) {
                right = a->x1 - 1;
            }
            if (a->y0 < top) {
                top = a->y0;
            }
            if (a->y1 - 1 > bottom) {
                bottom = a->y1 - 1;
            }
            continue;
        }
        int x0, x1, y0, y1;
        if (a->extent && a->y0 >= 0) {
            const uint8_t *bounds = ct_obj_piece_extents[a->extent];
            if (bounds[0] > bounds[1]) {
                continue;
            }
            x0 = a->mx + bounds[0];
            x1 = a->mx + bounds[1];
            y0 = a->my + bounds[2];
            y1 = a->my + bounds[3];
        } else {
            uint64_t columns;
            /* Dissolving pieces and edges above the screen use live rows. */
            measure_obj_opaque_extent(a, &columns, &y0, &y1);
            if (!columns) {
                continue;
            }
            x0 = a->mx + __builtin_ctzll(columns);
            x1 = a->mx + 63 - __builtin_clzll(columns);
        }
        if (x0 < left) {
            left = x0;
        }
        if (x1 > right) {
            right = x1;
        }
        if (y0 < top) {
            top = y0;
        }
        if (y1 > bottom) {
            bottom = y1;
        }
    }
    if (right < 0) {
        HudBox box = pictureless_box(w, w->events.actors + actor);

        left = box.left;
        right = box.right;
        top = box.top;
        bottom = box.bottom;
    }
    oam_add(left - d, top - d, 0, tiles, 0, WINDOW_PALETTE, 0xff, 0, 0);
    oam_add(right + d - 7, top - d, 0, tiles + 1, 0, WINDOW_PALETTE, 0xff, 0, 0);
    oam_add(left - d, bottom + d - 7, 0, tiles + 8, 0, WINDOW_PALETTE, 0xff, 0, 0);
    oam_add(right + d - 7, bottom + d - 7, 0, tiles + 9, 0, WINDOW_PALETTE, 0xff, 0, 0);
}

/* After the actors. While aiming, white brackets mark every unit the
   action reaches, as the SNES lights each one with a hand: the cursor's
   unit pulses outwards one pixel every eight frames and the rest of a
   radius or row hold still; a group with no cursor (all enemies, all
   allies) pulses together. While a combo is under the list cursor or being
   aimed, its partners get gold brackets (C1/180F's hands). */
static __attribute__((noinline)) void battle_target_brackets(const WorldState *w)
{
    const CtBattle *b = &w->battle;
    unsigned i, base = window_base + 192;
    int pulse = 2 + (int)((b->frames >> 3) & 1);
    if (window_kind != WINDOW_BATTLE || hud_result || b->paused || b->phase != BATTLE_RUNNING ||
        b->selected == BATTLE_NONE) {
        return;
    }
    int aiming = b->menu == BATTLE_TARGET && b->target < BATTLE_UNITS;
    /* A partner who is also a target keeps the white brackets only. */
    for (i = 0; i < 3; i++) {
        if ((b->combo_partners & (1u << i)) &&
            !(aiming && (i == b->target || (b->target_set & (1u << i))))) {
            hud_bracket(w, i, pulse, base + 22);
        }
    }
    if (!aiming) {
        return;
    }
    for (i = 0; i < BATTLE_UNITS; i++) {
        if (i == b->target || (b->target_set & (1u << i))) {
            hud_bracket(w, i, b->target_all || i == b->target ? pulse : 2, base + 6);
        }
    }
}

static unsigned world_name_width, world_date_width;

/* The date's beveled frame at canvas rows 32-47, eight pixels per word into
   the cleared canvas: the original six-pixel endcaps around its repeating
   eight-pixel middle, reflowed to `width`. Drawing it with pixel() took
   ~170k cycles and dropped a frame whenever the placard appeared. */
static __attribute__((noinline, optimize("O2"))) void world_date_frame(unsigned width)
{
    volatile uint32_t *dst = canvas;
    unsigned x, y, k;
    for (y = 0; y < 16; y++) {
        const uint8_t *src = ct_world_year_frame + y * 20;
        unsigned cy = 32 + y;
        uint32_t middle = 0;
        /* A word at x = 8n starts two pixels into the middle's period. */
        for (k = 0; k < 8; k++) {
            middle |= (uint32_t)(src[6 + (k + 2) % 8] & 15) << (k * 4);
        }
        for (x = 0; x < width; x += 8) {
            uint32_t word = middle;
            if (x < 6 || x + 8 > width - 6) {
                for (word = 0, k = 0; k < 8 && x + k < width; k++) {
                    unsigned px = x + k, sx = px < 6            ? px
                                              : px >= width - 6 ? 20 - width + px
                                                                : 6 + (px - 6) % 8;
                    word |= (uint32_t)(src[sx] & 15) << (k * 4);
                }
            }
            dst[(((x >> 6) << 6) + ((cy >> 3) << 3) + ((x >> 3) & 7)) * 8 + (cy & 7)] = word;
        }
    }
}

/* C2:5DC4 draws the location name in its own 8x12 font, colours 1 shadow,
   2 antialias and 3 body, and C2:5E28 advances by the character's width.
   Glyphs overlap their neighbours' blank columns, so only ink is written.
   Returns the name's width, which C2:5628 centres on the player. */
static __attribute__((noinline, optimize("O2"))) unsigned world_label_text(const char *s)
{
    unsigned x = 0;
    while (*s) {
        unsigned c = (unsigned char)*s++, row, col;
        if (c < 32 || c > 127) {
            c = '?';
        }
        for (row = 0; row < CT_WORLD_LABEL_ROWS; row++) {
            uint32_t pixels = ct_world_label_font[c - 32][row];
            for (col = 0; pixels; col++, pixels >>= 2) {
                unsigned px = x + col, value = pixels & 3;
                volatile uint32_t *word;
                if (!value || px >= 256) {
                    continue;
                }
                word = canvas + (((px >> 6) << 6) + ((row >> 3) << 3) + ((px >> 3) & 7)) * 8 +
                       (row & 7);
                *word = (*word & ~(15u << ((px & 7) * 4))) | ((uint32_t)value << ((px & 7) * 4));
            }
        }
        x += ct_world_label_advance[c - 32];
    }
    return x;
}

static __attribute__((noinline)) void prepare_world_labels(const char *name, const char *date)
{
    unsigned date_text_width = small_text_width(date);
    /* Small-font ink starts at a glyph's first column and the advance adds
       one blank column, so the ink is the advance less one. Seven pixels each
       side clear the six-pixel endcaps by one and centre the text exactly. */
    world_date_width = *date ? date_text_width - 1u + 14u : 0;
    canvas_flip(0, 0);
    platform_fill32(0, canvas, 2048);
    world_name_width = world_label_text(name);
    /* The date is a separate idle placard around the normal font, its ink
       centred between equal margins ("?" and the years alike). */
    world_date_frame(world_date_width);
    if (date_text_width) {
        text(7, 37, date, INK);
    }
    memcpy(palette + 256 + WINDOW_PALETTE * 16, ct_world_text_palette, 32);
    memcpy(palette + 256 + (WINDOW_PALETTE + 1) * 16, ct_world_year_palette, 32);
    palette_dirty = 1;
    window_end(WINDOW_WORLD);
}

/* The box's OBJs, the speaker's face in front. */
static void dialogue_objects(const WorldState *w)
{
    enum {
        WIDE = 1 << 2,
        OBJ_64X32 = 3 | WIDE,
        OBJ_32X16 = 2 | WIDE,
        OBJ_32X8 = 1 | WIDE,
        OBJ_16X8 = WIDE,
        COLUMN_TILES = 64,
        LOWER_TILES = 32,
        LOWER_PALETTE = WINDOW_PALETTE + 1
    };

    int top = window_y + (window_kind == WINDOW_DIALOGUE ? dialogue_window_dy(w) : 0);

    if (window_kind == WINDOW_DIALOGUE && choice_window_alone) {
        choice_window_objects(top);
        return;
    }
    unsigned tall = dialogue_wide ? PORTRAIT_LOWER_COLUMN : DIALOGUE_COLUMNS;

    window_shades_show(CT_WINDOW_H / WINDOW_TILE_EDGE, top);

    if (dialogue_borrows_palette()) {
        unsigned first = oam_count;
        oam_add(window_x + PORTRAIT_LEFT, top + PORTRAIT_TOP, OBJ_32X16,
                window_base + PORTRAIT_UPPER_COLUMN * COLUMN_TILES + PORTRAIT_TILE, 0, 0, 0xff, 0,
                0);
        oam_add(window_x + PORTRAIT_LEFT, top + PORTRAIT_TOP + PORTRAIT_HALF, OBJ_32X16,
                window_base + PORTRAIT_LOWER_COLUMN * COLUMN_TILES + PORTRAIT_TILE, 0, 0, 0xff, 0,
                0);
        for (; first < oam_count; ++first) {
            oam[first * 4] |= OBJ_256_COLOURS;
        }
    }
    for (unsigned column = 0; column < dialogue_columns(); ++column) {
        oam_add(window_x + (int)column * 64, top, OBJ_64X32, window_base + column * COLUMN_TILES,
                0, WINDOW_PALETTE, 0xff, 0, 0);
    }
    for (unsigned column = 0; column < tall; ++column) {
        oam_add(window_x + (int)column * 64, top + 32, OBJ_64X32,
                window_base + column * COLUMN_TILES + LOWER_TILES, 0, LOWER_PALETTE, 0xff, 0, 0);
    }
    if (dialogue_wide) {
        /* Only the box's last eight rows: the face's tiles follow them. */
        for (int x = (int)tall * 64; x < WIDE_WINDOW_W; x += 32) {
            unsigned tile = (unsigned)x / 64 * COLUMN_TILES + LOWER_TILES + (unsigned)x % 64 / 8;
            oam_add(window_x + x, top + 32, x + 32 > WIDE_WINDOW_W ? OBJ_16X8 : OBJ_32X8,
                    window_base + tile, 0, LOWER_PALETTE, 0xff, 0, 0);
        }
    }
    if (window_kind == WINDOW_DIALOGUE && choice_window_lines) {
        choice_window_objects(top);
    }
}

static __attribute__((noinline, optimize("O2"))) void window(WorldState *w)
{
    unsigned i;
    notice_gap_step();
    if (w->events.fault) {
        unsigned key = w->scene->id | ((unsigned)w->events.fault_opcode << 16);
        if (window_kind != WINDOW_FAULT || window_key != key) {
            window_begin();
            text(TEXT_LEFT, TEXT_TOP, "Event halted", INK);
            text(TEXT_LEFT, TEXT_TOP + LINE_PITCH, "Scene / opcode / script PC", INK);
            hex_text(TEXT_LEFT, TEXT_TOP + LINE_PITCH * 2, w->scene->id, 3);
            hex_text(TEXT_LEFT + 44, TEXT_TOP + LINE_PITCH * 2, w->events.fault_opcode, 2);
            hex_text(TEXT_LEFT + 77, TEXT_TOP + LINE_PITCH * 2, w->events.fault_pc, 4);
            window_end(WINDOW_FAULT);
            window_key = key;
        }
    } else if (w->frontier_scene) {
        if (window_kind != WINDOW_FRONTIER || window_key != w->frontier_scene) {
            window_begin();
            text(TEXT_LEFT, TEXT_TOP, "The next area is not implemented yet.", INK);
            text(TEXT_LEFT, TEXT_TOP + LINE_PITCH, "Original destination:", INK);
            hex_text(TEXT_LEFT + 140, TEXT_TOP + LINE_PITCH, w->frontier_scene, 3);
            window_end(WINDOW_FRONTIER);
            window_key = w->frontier_scene;
        }
    } else if ((w->events.system[0x117] & 1) && hud_loaded) {
        /* The background is built over the intro's first frames; the HUD
           shows once it is complete. Op D8 raises $117 in the event pass,
           after the field tick has looked for a battle, so for a frame or
           more the request stands before the battle begins. The previous
           fight's finished build and panels must not show then, only to
           vanish while battle_hud_load rebuilds them: wait for this
           battle's load. */
        if (hud_background_ready < HUD_BUILD_STAGES) {
            hud_gauge = (uint8_t)!settings_get(w->events.system, CT_SETTING_BATTLE_GAUGE);
            hud_background_build(&w->battle);
            window_kind = WINDOW_NONE;
            return;
        }
        hud_face_yield();
        if ((window_kind != WINDOW_BATTLE || window_key != w->battle.revision) && !hud_frozen(w)) {
            prepare_battle(w);
        }
    } else if (event_dialogue_boxed(&w->events)) {
        /* One-line notices (items, gold, recovery, theft) use the item popup. */
        if (event_dialogue_is_notice(&w->events) && hud_notice_fits(w->events.dialogue_text)) {
            /* A notice page after spoken pages (Mom's allowance) closes the
               dialogue box first, then shows the popup. */
            if (window_kind == WINDOW_DIALOGUE) {
                dialogue_closing = 1;
                w->dialogue_typing = 1;
                dialogue_close_step();
            }
            if (window_kind == WINDOW_TREASURE &&
                !strcmp(last_dialogue, w->events.dialogue_text)) {
                treasure_step(w);
            } else if (window_kind != WINDOW_DIALOGUE) {
                window_kind = WINDOW_NONE;
                w->dialogue_typing = 1;
                if (notice_gap) {
                    return;
                }
                prepare_treasure(w);
            }
        } else {
            int open = window_kind == WINDOW_DIALOGUE;
            /* A different message closes the window and opens a new one, as on
               the SNES (A waits for it too); a new page of the same message is
               typed in place, and a moved choice on a finished page redraws. */
            int changed = !open || strcmp(last_dialogue, w->events.dialogue_text);
            if (changed && !(open && dialogue_closing) && dialogue_joins_answers(w, open)) {
                prepare_answers(w);
            } else if (!open && dialogue_answers_alone(w)) {
                prepare_lone_answers(w);
            } else if (open && (dialogue_closing || changed)) {
                dialogue_closing = 1;
                w->dialogue_typing = 1;
                dialogue_close_step();
            } else if (!open || last_view != w->dialogue_view_offset) {
                prepare_dialogue(w, 0);
            } else if (last_choice != w->events.choice_line) {
                dialogue_move_choice(w);
            } else if (last_special != w->events.special_active ||
                       last_choice_page != (unsigned)event_dialogue_choice_page(&w->events)) {
                prepare_dialogue(w, !w->dialogue_typing);
            }
            if (window_kind != WINDOW_DIALOGUE) {
                return;
            }
            dialogue_face_yield();
            if (!dialogue_closing) {
                dialogue_step(w);
            }
        }
    } else if (window_kind == WINDOW_DIALOGUE && dialogue_waits_answers(w)) {
        dialogue_face_yield();
    } else if (window_kind == WINDOW_DIALOGUE) {
        dialogue_closing = 1;
        dialogue_close_step();
        if (window_kind != WINDOW_DIALOGUE) {
            return;
        }
    } else if (window_kind == WINDOW_TREASURE) {
        window_kind = WINDOW_NONE;
        return;
    } else if (w->scene->world_map && !w->world_intro) {
        /* The opening branch spawns neither the banner nor the placard. */
        CtWorldTravelHit hit;
        world_travel_scan(&w->travel, (unsigned)w->player.x, (unsigned)w->player.y, &hit);
        const char *name = w->world_entrance_gate && (hit.found & 1) && hit.name < CT_LOCATION_NAMES
                               ? ct_location_names[hit.name]
                               : "";
        unsigned place_sign = world_ambient_place_sign(&w->ambient);
        if (!*name && place_sign && place_sign < 112) {
            name = ct_location_names[place_sign];
        }
        unsigned portals = dream_portal_flags(w->events.global);
        if (portals && !w->world_stepping && !w->travel.busy && !(hit.found & 4) &&
            !world_ambient_vehicle_mode(&w->ambient)) {
            const CtDreamPortal *portal =
                dream_world_portal(w->era, portals, (unsigned)w->player.x, (unsigned)w->player.y);
            if (portal) {
                name =
                    portal->mask & CT_DREAM_PORTAL_SANCTUM ? "Lost Sanctum" : "Dimensional Vortex";
            }
        }
        const char *date = w->world_date_shown
                               ? world_date_text(w->era, w->events.global[STORY_CHAPTER],
                                                 w->events.global[STORY_WORLD_YEAR_KNOWN])
                               : "";
        if (!*name && !*date) {
            return;
        }
        /* Compare pointers, not only text: duplicate names may refer to
           different entrances, and these immutable ROM strings need no copy. */
        static const char *last_world_name;
        static const char *last_world_date;
        if (window_kind != WINDOW_WORLD || last_world_name != name || last_world_date != date) {
            char line[NAME_LETTER_LINE_BYTES];
            prepare_world_labels(name_letters_text(w->events.names, name, line), date);
            last_world_name = name;
            last_world_date = date;
        }
    } else {
        return;
    }
    if (window_kind == WINDOW_WORLD) {
        int x = world_label_x(w->player.x, w->camera_x, world_name_width);
        int y = world_label_y(w->player.y, w->camera_y);
        for (i = 0; i * 64 < world_name_width; i++) {
            oam_add(x + (int)i * 64, y, 3 | (1 << 2), window_base + i * 64, 0, WINDOW_PALETTE, 0xff,
                    0, 0);
        }
        for (i = 0; i * 64 < world_date_width; i++) {
            oam_add(CT_WORLD_DATE_X + (int)i * 64, 160 - CT_WORLD_DATE_BOTTOM, 3 | (1 << 2),
                    window_base + i * 64 + 32, 0, WINDOW_PALETTE + 1, 0xff, 0, 0);
        }
        return;
    }
    if (window_kind == WINDOW_BATTLE) {
        if (!w->battle_hud_hidden && !battle_core_falls(&w->battle)) {
            battle_hud_oam(w);
        }
        return;
    }
    if (window_kind == WINDOW_TREASURE) {
        for (i = 0; i * 64 < hud_second_w; i++) {
            hud_obj(hud_second_x + (int)i * 64, hud_second_y, 64 + i * 64, HUD_POPUP_Y);
        }
        return;
    }
    dialogue_objects(w);
}
