/* Part of render.c (the floating answers of a question): included there, never compiled alone.

   A question and its answers share the message window where they fit its three lines, the
   answers one or two to a line. Longer ones, and in the Arena of the Ages those that would
   stand two to a line, slide into a small window in the screen's lower right corner, clear
   of the party, or the upper one while the message window is at the bottom. The question
   stays in view. The small window is drawn on the canvas page that the message window does
   not show. */

enum {
    CHOICE_LINES = 4,
    CHOICE_PITCH = 10,
    CHOICE_CURSOR_X = 7,
    CHOICE_TEXT_X = 16,
    CHOICE_MARGIN = 8,
    CHOICE_COLUMNS = 3,
    CHOICE_MAX_TILES = CHOICE_COLUMNS * WINDOW_OBJ_TILES,
    CHOICE_BODY_TILES = 4, /* Tile rows that one 64x32 OBJ shows. */
    CHOICE_FLOOR_TILES = 1,
    CHOICE_TILE_WORDS = CT_ANSWER_WINDOW_TILE_WORDS,
    CURSOR_ROWS = 5,
    CURSOR_COLUMNS = 4,
    CHOICE_SLIDE = 8,
};

/* Tiles across and down; no window while `lines` is 0. */
static uint8_t choice_window_lines, choice_window_across, choice_window_down;
static uint8_t choice_window_line;
/* The answers stand alone: no question's window is open under them. */
static uint8_t choice_window_alone;
/* Rows still outside the screen as the window slides in. */
static uint8_t choice_window_hidden;

/* The offset of the first answer in a page: as many line ends precede it as the source
   counts above its first choice. */
static unsigned dialogue_answers_offset(const EventVm *v)
{
    const char *s = v->dialogue_text;
    unsigned at = 0;

    for (unsigned line = 0; s[at] && line < v->choice_first; ++at) {
        line += s[at] == '\n' || s[at] == '\r';
    }
    return at;
}

/* Whether a choice page has answers only; its question came before. */
static int dialogue_answers_only(const EventVm *v)
{
    unsigned end = dialogue_answers_offset(v);

    for (unsigned at = 0; at < end; ++at) {
        if (v->dialogue_text[at] != '\r' && v->dialogue_text[at] != '\n') {
            return 0;
        }
    }
    return 1;
}

static unsigned choice_window_count(const EventVm *v)
{
    unsigned count = v->choice_last - v->choice_first + 1u;

    return count < CHOICE_LINES ? count : CHOICE_LINES;
}

/* The next answer's first letter at or after `*at`; `*at` moves to the line after it. */
static const char *choice_window_answer(const char *text, unsigned *at)
{
    const char *answer;

    while (text[*at] == ' ' || text[*at] == '\r' || text[*at] == INDENT_MARK) {
        ++*at;
    }
    answer = text + *at;
    while (text[*at] && text[*at] != '\n') {
        ++*at;
    }
    if (text[*at]) {
        ++*at;
    }
    return answer;
}

static unsigned choice_window_width(const char *answer)
{
    unsigned width = 0;

    for (; *answer && *answer != '\n'; ++answer) {
        width += message_width((unsigned char)*answer);
    }
    return width;
}

static volatile uint32_t *choice_window_canvas(void)
{
    return (volatile uint32_t *)(OBJ_TILES + (window_page ^ 1u) * 256 * 32);
}

/* The window's tile rows: the first four fill an OBJ, the last one takes the lower
   palette from an OBJ of its own, and a fifth above it is kept in the spare column. */
static volatile uint32_t *choice_window_tile(unsigned across, unsigned down)
{
    unsigned column = across / WINDOW_OBJ_TILES, tile = across % WINDOW_OBJ_TILES;

    if (down == choice_window_down - 1u) {
        down = CHOICE_BODY_TILES;
    } else if (down >= CHOICE_BODY_TILES) {
        down = column;
        column = CHOICE_COLUMNS;
    }
    return choice_window_canvas() + column * WINDOW_OBJ_WORDS +
           (down * WINDOW_OBJ_TILES + tile) * CHOICE_TILE_WORDS;
}

/* The empty window's tile at a place. */
static const uint32_t *choice_window_background(unsigned across, unsigned down)
{
    unsigned height = choice_window_down - CT_ANSWER_WINDOW_MIN_ROWS;
    unsigned column = 0;

    if (across) {
        column = 1 + (across - 1) % CT_ANSWER_WINDOW_REPEAT;
        column += across + 1u == choice_window_across ? CT_ANSWER_WINDOW_REPEAT : 0;
    }
    return ct_answer_window_tiles[ct_answer_window_map[window_colour][height][down][column]];
}

static void choice_window_box(void)
{
    platform_fill32(0, choice_window_canvas(), WINDOW_OBJ_WORDS * (CHOICE_COLUMNS + 1));
    for (unsigned down = 0; down < choice_window_down; ++down) {
        for (unsigned across = 0; across < choice_window_across; ++across) {
            platform_copy32(choice_window_background(across, down), choice_window_tile(across, down),
                            CHOICE_TILE_WORDS);
        }
    }
}

/* The top of an answer's letter cell. */
static unsigned choice_window_text_y(unsigned line)
{
    unsigned height = choice_window_down * WINDOW_TILE_EDGE;
    unsigned text = (choice_window_lines - 1u) * CHOICE_PITCH + CT_MESSAGE_CAP_ROWS;

    return (height - text) / 2 + line * CHOICE_PITCH;
}

static void choice_window_pixel(unsigned x, unsigned y, unsigned value)
{
    unsigned across = x / WINDOW_TILE_EDGE, down = y / WINDOW_TILE_EDGE;
    unsigned shift = x % WINDOW_TILE_EDGE * 4;
    volatile uint32_t *word = choice_window_tile(across, down) + y % WINDOW_TILE_EDGE;

    if (!value) {
        value = choice_window_background(across, down)[y % WINDOW_TILE_EDGE] >> shift & 15u;
    }
    *word = (*word & ~(15u << shift)) | value << shift;
}

static void choice_window_cursor(unsigned line, int show)
{
    unsigned top = choice_window_text_y(line) + CHOICE_CURSOR_ROW;

    for (unsigned row = 0; row < CURSOR_ROWS; ++row) {
        unsigned width = choice_cursor_width(row);
        for (unsigned column = 0; column < CURSOR_COLUMNS; ++column) {
            unsigned value = column < width ? TEXT_BODY : column == width ? TEXT_SHADOW : 0;
            choice_window_pixel(CHOICE_CURSOR_X + column, top + row, show ? value : 0);
        }
    }
}

static void choice_window_text(const char *answer, unsigned y)
{
    unsigned x = CHOICE_TEXT_X;

    for (; *answer && *answer != '\n'; ++answer) {
        unsigned c = (unsigned char)*answer;
        for (unsigned row = 0; row < CT_MESSAGE_SHADOW_HEIGHT; ++row) {
            unsigned down = (y + row) / WINDOW_TILE_EDGE, across = x / WINDOW_TILE_EDGE;
            unsigned line = (y + row) % WINDOW_TILE_EDGE;
            message_row(choice_window_tile(across, down) + line,
                        choice_window_tile(across + 1, down) + line, x % WINDOW_TILE_EDGE, c, row);
        }
        x += message_width(c);
    }
}

/* Draw the answers of the open choice page and point at the chosen one. */
static void choice_window_open(const EventVm *v)
{
    const char *text = v->dialogue_text;
    unsigned at = dialogue_answers_offset(v), next = at, width = 0;

    choice_window_lines = (uint8_t)choice_window_count(v);
    for (unsigned line = 0; line < choice_window_lines; ++line) {
        unsigned answer = choice_window_width(choice_window_answer(text, &next));
        width = answer > width ? answer : width;
    }
    width = (width + CHOICE_TEXT_X + CHOICE_MARGIN + WINDOW_TILE_EDGE - 1) / WINDOW_TILE_EDGE;
    choice_window_across = (uint8_t)(width < CHOICE_MAX_TILES ? width : CHOICE_MAX_TILES);
    choice_window_down = (uint8_t)(choice_window_lines + (CHOICE_LINES - 2));
    hud_message_pages &= (uint8_t)~(1u << (window_page ^ 1u));
    choice_window_box();
    for (unsigned line = 0; line < choice_window_lines; ++line) {
        choice_window_text(choice_window_answer(text, &at), choice_window_text_y(line));
    }
    choice_window_line = (uint8_t)(v->choice_line - v->choice_first);
    choice_window_cursor(choice_window_line, 1);
    choice_window_hidden = (uint8_t)((choice_window_down - 1u) * WINDOW_TILE_EDGE);
}

static void choice_window_move(const EventVm *v)
{
    unsigned line = (unsigned)(v->choice_line - v->choice_first);

    if (line == choice_window_line) {
        return;
    }
    choice_window_cursor(choice_window_line, 0);
    choice_window_cursor(line, 1);
    choice_window_line = (uint8_t)line;
}

static void choice_window_close(void)
{
    choice_window_lines = 0;
    choice_window_alone = 0;
}

/* The small window's OBJs, on the side away from the message window at `box_top`. */
static void choice_window_objects(int box_top)
{
    enum { WIDE = 1 << 2, OBJ_64X32 = 3 | WIDE, OBJ_32X8 = 1 | WIDE, OBJ_TILE_ROW = 8 };

    int height = choice_window_down * WINDOW_TILE_EDGE;
    int x = CTA_SCREEN_W - choice_window_across * WINDOW_TILE_EDGE;
    int at_top = box_top && !choice_window_alone;
    int y = at_top ? -choice_window_hidden : CTA_SCREEN_H - height + choice_window_hidden;
    unsigned base = (window_page ^ 1u) * 256;
    int floor = height - WINDOW_TILE_EDGE;

    choice_window_hidden -= choice_window_hidden ? CHOICE_SLIDE : 0;
    window_shades_show(choice_window_down, y);
    for (unsigned column = 0; column * WINDOW_OBJ_TILES < choice_window_across; ++column) {
        int left = x + (int)column * WINDOW_OBJ_EDGE;
        unsigned tiles = base + column * WINDOW_OBJ_EDGE;
        oam_add(left, y, OBJ_64X32, tiles, 0, WINDOW_PALETTE, 0xff, 0, 0);
        oam_add(left, y + floor, OBJ_64X32, tiles + CHOICE_BODY_TILES * OBJ_TILE_ROW, 0,
                WINDOW_PALETTE + 1, 0xff, 0, 0);
        if (choice_window_down <= CHOICE_BODY_TILES + CHOICE_FLOOR_TILES) {
            continue;
        }
        for (unsigned half = 0; half < 2; ++half) {
            oam_add(left + (int)half * 32, y + CHOICE_BODY_TILES * WINDOW_TILE_EDGE, OBJ_32X8,
                    base + CHOICE_COLUMNS * WINDOW_OBJ_EDGE + column * OBJ_TILE_ROW + half * 4, 0,
                    WINDOW_PALETTE, 0xff, 0, 0);
        }
    }
}
