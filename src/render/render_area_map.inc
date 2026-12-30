/* Area map pages: the title band above the map, and the field area map: the
   DS map paper with the outline of the floor in the quarters of the room the
   party has seen, and the room's chests in those quarters. The room is drawn
   from its collision words when the page opens; the paper is a stored packet.
   The party's pin and the unopened chests, which blink, are drawn by the
   page overlay on each shown page. */
enum { MAP_TOP = 16, MAP_LIFT = 6 };

enum { MAP_ROWS = 160 - MAP_TOP, MAP_CELL_MAX = 8, MAP_MAX_TILES = 64 };

/* Map colours, borrowed from the scene's palette while the page is shown:
   the DS paper's own colours (ct_area_map_paper_palette), then the floor,
   ink, the pin's blue, outline and highlight, the chest marks' red and
   opened black, and the exits' green. */
enum {
    PAPER_0 = CT_AREA_MAP_PAPER_FIRST,
    FLOOR = PAPER_0 + CT_AREA_MAP_PAPER_COLOURS,
    MAP_INK,
    MARKER_BLUE,
    MARKER_DARK,
    MARKER_LIGHT,
    CHEST_RED,
    CHEST_OPENED,
    EXIT_GREEN,
    MAP_COLOURS
};

static const uint16_t map_mark_palette[MAP_COLOURS - FLOOR] = {
    0x577d,                 /* floor */
    0x0cc9,                 /* ink */
    0x7d84, 0x2884, 0x7f54, /* pin blue, outline, highlight */
    0x0c9b, 0x0000,         /* chest red, opened black */
    0x1ac4                  /* exit green */
};

/* Rooms are fitted inside the DS paper, MAP_FIT_INSET pixels in from its
   edge, in page coordinates. */
enum {
    MAP_FIT_INSET = 6,
    MAP_FIT_LEFT = CT_AREA_MAP_PAPER_LEFT + MAP_FIT_INSET,
    MAP_FIT_TOP = MAP_TOP + CT_AREA_MAP_PAPER_TOP + MAP_FIT_INSET,
    MAP_FIT_W = CT_AREA_MAP_PAPER_RIGHT - CT_AREA_MAP_PAPER_LEFT - 2 * MAP_FIT_INSET,
    MAP_FIT_H = CT_AREA_MAP_PAPER_BOTTOM - CT_AREA_MAP_PAPER_TOP - 2 * MAP_FIT_INSET
};

volatile uint32_t g_area_map_cycles;

/* Where the room's tiles land on the page: the first tile, the room's size
   in tiles, the cell size in pixels and the top-left corner of the room. */
typedef struct {
    int tx0, ty0, tiles_w, tiles_h, cell, left, top;
    const CtAreaMapMarks *marks; /* set by area_map_draw, 0 for the overlay */
} AreaMapLayout;

/* The part of a shared map that is the 1999 A.D. room the party is in, or 0. */
static const CtVisitRoomArea *area_map_own_part(const WorldState *w)
{
    const CtVisitRoomArea *area;

    if (!w->visit_room) {
        return 0;
    }
    area = &ct_visit_rooms[w->visit_room - 1].area;
    return area->width ? area : 0;
}

/* A room taller than the page is a shorter map repeated (the Ocean Palace stairs, 409), so
   the page shows the repeat the party is in. */
static void area_map_layout(const WorldState *w, AreaMapLayout *m)
{
    const CtVisitRoomArea *own = area_map_own_part(w);
    const CtOpeningScene *scene = w->scene;
    int rows_above;

    m->marks = 0;
    m->tx0 = scene->x >> 4;
    m->ty0 = scene->y >> 4;
    m->tiles_w = (scene->x + scene->width + 15) / 16 - m->tx0;
    m->tiles_h = (scene->y + scene->height + 15) / 16 - m->ty0;
    if (own) {
        m->tx0 = own->x;
        m->ty0 = own->y;
        m->tiles_w = own->width;
        m->tiles_h = own->height;
    }
    if (m->tiles_w > MAP_MAX_TILES) {
        m->tiles_w = MAP_MAX_TILES;
    }
    if (m->tiles_h > MAP_MAX_TILES) {
        rows_above = ((w->player.y - 1) >> 4) - m->ty0;
        if (rows_above >= MAP_MAX_TILES) {
            m->ty0 += MAP_MAX_TILES;
        }
        m->tiles_h = MAP_MAX_TILES;
    }
    if (m->tiles_w < 1) {
        m->tiles_w = 1;
    }
    if (m->tiles_h < 1) {
        m->tiles_h = 1;
    }
    m->cell = MAP_FIT_W / m->tiles_w < MAP_FIT_H / m->tiles_h ? MAP_FIT_W / m->tiles_w
                                                              : MAP_FIT_H / m->tiles_h;
    if (m->cell > MAP_CELL_MAX) {
        m->cell = MAP_CELL_MAX;
    }
    if (m->cell < 1) {
        m->cell = 1;
    }
    m->left = MAP_FIT_LEFT + (MAP_FIT_W - m->tiles_w * m->cell) / 2;
    m->top = MAP_FIT_TOP + (MAP_FIT_H - m->tiles_h * m->cell) / 2;
}

/* The quarters shown: those saved as seen, and those the party is near. A room on a
   shared map shows whole. */
static unsigned area_map_seen_now(const WorldState *w)
{
    enum { ALL_QUARTERS = 15 };

    if (w->visit_room) {
        return ALL_QUARTERS;
    }
    return area_map_seen(w->area_explored, w->scene) |
           area_map_nearby(w->scene, w->player.x, w->player.y);
}

typedef char AreaMapPaperFits
    [(CT_AREA_MAP_PAPER_W == 240 && (int)CT_AREA_MAP_PAPER_H == (int)MAP_ROWS) ? 1 : -1];

/* The paper does not depend on the room: tools/area_map_paper.py takes it
   from the DS map screen and the page expands the stored packet into its
   own rows. */
static void area_map_paper(void)
{
    uint8_t *rows = framebuffer + MAP_TOP * 240;
    if (!ct_storage_unpack(rows, CT_AREA_MAP_PAPER_W * CT_AREA_MAP_PAPER_H, ct_area_map_paper)) {
        memset(rows, CT_AREA_MAP_PAPER_MIDDLE, CT_AREA_MAP_PAPER_W * CT_AREA_MAP_PAPER_H);
    }
}

/* Which of the room's columns lie in the right half of its camera box:
   bit n for tile tx0+n, judged at the tile's centre like area_map_quarter. */
static uint64_t area_map_right_columns(const CtOpeningScene *scene, int tx0, int tiles_w)
{
    uint64_t right = 0;
    int i;
    for (i = 0; i < tiles_w; i++) {
        if (area_map_quarter(scene, (tx0 + i) * 16 + 8, scene->y) & 1) {
            right |= (uint64_t)1 << i;
        }
    }
    return right;
}

/* Bit n set when tile tx0+n of row ty holds a chest. */
static uint64_t area_map_chest_row(const WorldState *w, int tx0, int tiles_w, int ty)
{
    unsigned i, count;
    const CtOpeningTreasure *chests = world_treasures(w, &count);
    uint64_t row = 0;
    for (i = 0; i < count; i++) {
        int column = (int)chests[i].x - tx0;
        if ((int)chests[i].y == ty && column >= 0 && column < tiles_w) {
            row |= (uint64_t)1 << column;
        }
    }
    return row;
}

/* The scene's marks: its stairs and ladders and its hidden floor, or 0. */
static const CtAreaMapMarks *area_map_marks(const CtOpeningScene *scene)
{
    unsigned i;
    for (i = 0; i < CT_AREA_MAP_MARKED_SCENES; i++) {
        if (ct_area_map_scenes[i].scene == scene->id) {
            return ct_area_map_scenes + i;
        }
    }
    return 0;
}

static int area_map_mark_is_side(const CtAreaMapMark *mark)
{
    return mark->kind == CT_AREA_MAP_DOWN_RIGHT || mark->kind == CT_AREA_MAP_DOWN_LEFT;
}

/* The row whose diagonal a side flight follows in one of its columns. */
static int area_map_side_row(const CtAreaMapMark *mark, int column)
{
    return mark->kind == CT_AREA_MAP_DOWN_RIGHT ? mark->y + column : mark->y - column;
}

static int area_map_mark_covers(const CtAreaMapMark *mark, int tx, int ty)
{
    if (tx < mark->x || tx >= mark->x + mark->width) {
        return 0;
    }
    if (area_map_mark_is_side(mark)) {
        int below = area_map_side_row(mark, tx - mark->x) + 1;
        return ty <= below && ty > below - mark->height;
    }
    return ty >= mark->y && ty < mark->y + mark->height;
}

/* Bits first..first+count-1 of a tile row, clipped to its tiles_w bits. */
static uint64_t area_map_run(int first, int count, int tiles_w)
{
    int last = first + count;
    uint64_t run = 0;
    if (first < 0) {
        first = 0;
    }
    if (last > tiles_w) {
        last = tiles_w;
    }
    for (; first < last; first++) {
        run |= (uint64_t)1 << first;
    }
    return run;
}

/* Bit n set when a mark of one kind, hidden floor or a passage, covers tile tx0+n of row ty. */
static uint64_t area_map_marked_row(const CtAreaMapMarks *marks, unsigned kind, int tx0,
                                    int tiles_w, int ty)
{
    uint64_t row = 0;
    unsigned i;
    for (i = 0; marks && i < marks->count; i++) {
        const CtAreaMapMark *mark = ct_area_map_marks + marks->first + i;
        if (mark->kind == kind && ty >= mark->y && ty < mark->y + mark->height) {
            row |= area_map_run(mark->x - tx0, mark->width, tiles_w);
        }
    }
    return row;
}

/* Bit n set when tile tx0+n of row ty is part of a side flight. */
static uint64_t area_map_side_flight_row(const CtAreaMapMarks *marks, int tx0, int tiles_w, int ty)
{
    uint64_t row = 0;
    unsigned i;
    int column;
    for (i = 0; marks && i < marks->count; i++) {
        const CtAreaMapMark *mark = ct_area_map_marks + marks->first + i;
        for (column = 0; area_map_mark_is_side(mark) && column < mark->width; column++) {
            if (area_map_mark_covers(mark, mark->x + column, ty)) {
                row |= area_map_run(mark->x + column - tx0, 1, tiles_w);
            }
        }
    }
    return row;
}

enum { FACE_UP, FACE_DOWN, FACE_LEFT, FACE_RIGHT };

/* How many rows a doorway's own way up can climb behind the wall. */
enum { TALLEST_STUB = 4 };

/* A doorway in the wall above whose collision leaves only some of its tiles walkable:
   the way up behind it is a stub narrower than the door that soon ends, and the map draws
   it as an arch as wide as the door. The landing in front leads on into the room. */
static int area_map_door_is_ragged(const WorldState *w, const CtOpeningExit *e)
{
    int x = e->x >> 4, y = (e->y + e->height - 1) >> 4;
    int wide = ((e->x + e->width + 15) >> 4) - x;
    int top = y;
    uint64_t all = ((uint64_t)1 << wide) - 1;
    uint64_t door;

    if (wide < 2 || wide > MAP_MAX_TILES / 2 || e->height > 16) {
        return 0;
    }
    door = world_floor_row(w, x, wide, y);
    if (!door || door == all || world_floor_row(w, x, wide, y + 1) != all ||
        !((world_floor_row(w, x - 1, wide + 2, y + 1) & ~(all << 1)) |
          world_floor_row(w, x, wide, y + 2) | world_floor_row(w, x, wide, y + 3))) {
        return 0;
    }
    while (top >= 0 && world_floor_row(w, x, wide, top)) {
        top--;
    }
    return y - top <= TALLEST_STUB;
}

/* Row ty of such doorways: `*opened` has their arches, as wide as the door and ARCH_ROWS
   tall, and `*shut` the rest of the stub above. */
static void area_map_arch_row(const WorldState *w, int tx0, int tiles_w, int ty, uint64_t *opened,
                              uint64_t *shut)
{
    enum { ARCH_ROWS = 2 };

    const CtOpeningScene *scene = w->scene;
    unsigned i;

    *opened = *shut = 0;
    for (i = 0; i < scene->exit_count; i++) {
        const CtOpeningExit *e = scene->exits + i;
        int above = ((e->y + e->height - 1) >> 4) - ty;

        if (above >= 0 && above < TALLEST_STUB && area_map_door_is_ragged(w, e)) {
            *(above < ARCH_ROWS ? opened : shut) |=
                area_map_run((e->x >> 4) - tx0, (e->width + 15) >> 4, tiles_w);
        }
    }
}

/* One row of the room's tiles: bit n is set when tile tx0+n is floor in a
   seen quarter and holds no chest. Rows outside the room are empty. */
static uint64_t area_map_floor_row(const WorldState *w, const AreaMapLayout *m, int tx0,
                                   int tiles_w, int ty, unsigned seen, uint64_t right)
{
    uint64_t columns = 0;
    uint64_t arches, shut;
    unsigned lower;
    if (ty < m->ty0 || ty >= m->ty0 + m->tiles_h) {
        return 0;
    }
    lower = area_map_quarter(w->scene, w->scene->x, ty * 16 + 8) >> 1;
    if (seen >> (lower * 2) & 1) {
        columns |= ~right;
    }
    if (seen >> (lower * 2 + 1) & 1) {
        columns |= right;
    }
    columns &= ~area_map_chest_row(w, tx0, tiles_w, ty);
    columns &= ~area_map_marked_row(m->marks, CT_AREA_MAP_HIDDEN, tx0, tiles_w, ty);
    area_map_arch_row(w, tx0, tiles_w, ty, &arches, &shut);
    columns &= ~shut;
    if (!columns) {
        return 0;
    }
    return (world_floor_row(w, tx0, tiles_w, ty) | arches |
            area_map_marked_row(m->marks, CT_AREA_MAP_PASSAGE, tx0, tiles_w, ty) |
            area_map_marked_row(m->marks, CT_AREA_MAP_EXIT_UP, tx0, tiles_w, ty)) &
           columns;
}

/* Collision data leaves specks a room plan does not have: walkable pockets
   of one or two tiles the party never reaches (rock tops, ledges) and one or
   two odd tiles inside open floor (a ladder foot). area_map_tidy drops floor
   pieces of at most two tiles and fills non-floor pieces of at most two tiles
   enclosed by floor, judging row 2 of a five-row window (bit n = column n).
   Beyond the room's edges counts as wall. */
static uint64_t map_one_neighbour(uint64_t up, uint64_t here, uint64_t down, uint64_t edge_left,
                                  uint64_t edge_right)
{
    uint64_t left = here << 1 | edge_left, right = here >> 1 | edge_right;
    uint64_t any = left | right | up | down;
    uint64_t two =
        (left & right) | (left & up) | (left & down) | (right & up) | (right & down) | (up & down);
    return here & any & ~two;
}

static uint64_t map_small_pieces(const uint64_t r[5], uint64_t edge_left, uint64_t edge_right)
{
    uint64_t left = r[2] << 1 | edge_left, right = r[2] >> 1 | edge_right;
    uint64_t alone = r[2] & ~(left | right | r[1] | r[3]);
    uint64_t one_above = map_one_neighbour(r[0], r[1], r[2], edge_left, edge_right);
    uint64_t one_here = map_one_neighbour(r[1], r[2], r[3], edge_left, edge_right);
    uint64_t one_below = map_one_neighbour(r[2], r[3], r[4], edge_left, edge_right);
    uint64_t pair = one_here & (one_here << 1 | one_here >> 1 | one_above | one_below);
    return alone | pair;
}

static uint64_t area_map_tidy(const uint64_t floor[5], int tiles_w)
{
    uint64_t columns = tiles_w >= 64 ? ~(uint64_t)0 : ((uint64_t)1 << tiles_w) - 1;
    uint64_t wall[5];
    int k;
    for (k = 0; k < 5; k++) {
        wall[k] = ~floor[k] & columns;
    }
    /* Outside the room is wall: beyond either edge for the wall pieces,
       nothing for the floor pieces. */
    return (floor[2] & ~map_small_pieces(floor, 0, 0)) |
           (map_small_pieces(wall, 1, (uint64_t)1 << (tiles_w - 1)) & columns);
}

/* A floor cell: pale paper inside, ink where it meets a wall. */
static void area_map_cell(int left, int top, int cell, uint64_t above, uint64_t here,
                          uint64_t below, int i)
{
    int px, py;
    int wall_left = !(i > 0 && (here >> (i - 1) & 1)),
        wall_right = !(i + 1 < MAP_MAX_TILES && (here >> (i + 1) & 1));
    int wall_up = !(above >> i & 1), wall_down = !(below >> i & 1);
    for (py = 0; py < cell; py++) {
        uint8_t *row = framebuffer + (top + py) * 240 + left;
        for (px = 0; px < cell; px++) {
            int ink = (px == 0 && wall_left) || (px == cell - 1 && wall_right) ||
                      (py == 0 && wall_up) || (py == cell - 1 && wall_down);
            row[px] = (uint8_t)(ink ? MAP_INK : FLOOR);
        }
    }
}

/* The party's position: a narrow blue pin, point down, with a dark blue
   outline and a pale highlight; its point is at (x, y). Rows are drawn from
   the top: '#' outline, 'r' body, 'o' highlight. */
enum { MARKER_W = 7, MARKER_H = 9 };

static const char area_map_marker_rows[MARKER_H][MARKER_W + 1] = {" ##### ", "#roorr#", "#rorrr#",
                                                                  "#rrrrr#", " #rrr# ", " #rrr# ",
                                                                  "  #r#  ", "  #r#  ", "   #   "};

static void area_map_marker(int x, int y)
{
    int r, c;
    for (r = 0; r < MARKER_H; r++) {
        for (c = 0; c < MARKER_W; c++) {
            char shade = area_map_marker_rows[r][c];
            int px = x - MARKER_W / 2 + c, py = y - (MARKER_H - 1) + r;
            if (shade == ' ' || px < 0 || px >= 240 || py < MAP_TOP || py >= 160) {
                continue;
            }
            pixel(px, py,
                  (uint8_t)(shade == '#'   ? MARKER_DARK
                            : shade == 'o' ? MARKER_LIGHT
                                           : MARKER_BLUE));
        }
    }
}

/* A chest: its tile stays hollow on the plan, a square of ink one pixel
   outside its cell, the same line the floor cells around it draw, and the
   square's inside is filled red while unopened and black once opened. Only
   chests in seen quarters are shown, like the floor around them.
   Unopened chests blink, CHEST_BLINK_FRAMES shown and as many hidden, at
   the era map dot's rate; opened ones and the squares stay. */
enum { CHEST_BLINK_FRAMES = 16 };

static unsigned area_map_frames;

static void area_map_mark(int x, int y, uint8_t colour)
{
    if (x >= 0 && x < 240 && y >= MAP_TOP && y < 160) {
        pixel(x, y, colour);
    }
}

/* The hollow square round the cell whose top-left corner is (left, top). */
static void area_map_chest_square(int left, int top, int cell)
{
    int k;
    for (k = -1; k <= cell; k++) {
        area_map_mark(left + k, top - 1, MAP_INK);
        area_map_mark(left + k, top + cell, MAP_INK);
        area_map_mark(left - 1, top + k, MAP_INK);
        area_map_mark(left + cell, top + k, MAP_INK);
    }
}

/* The inside of that square, filled: red while unopened, black once opened. */
static void area_map_chest_fill(int left, int top, int cell, int opened)
{
    uint8_t colour = (uint8_t)(opened ? CHEST_OPENED : CHEST_RED);
    int x, y;
    for (y = 0; y < cell; y++) {
        for (x = 0; x < cell; x++) {
            area_map_mark(left + x, top + y, colour);
        }
    }
}

/* The room's chests that are opened, or that are not; `squares` also draws
   every chest's hollow square. */
static void area_map_chests(const WorldState *w, const AreaMapLayout *m, int opened, int squares)
{
    const CtOpeningScene *scene = w->scene;
    unsigned seen = area_map_seen_now(w), i, count;
    const CtOpeningTreasure *chests = world_treasures(w, &count);
    for (i = 0; i < count; i++) {
        const CtOpeningTreasure *chest = chests + i;
        int column = (int)chest->x - m->tx0, row = (int)chest->y - m->ty0;
        if (!(seen >> area_map_quarter(scene, chest->x * 16 + 8, chest->y * 16 + 8) & 1)) {
            continue;
        }
        int left = m->left + column * m->cell, top = m->top + row * m->cell;
        if (column < 0 || column >= m->tiles_w || row < 0 || row >= m->tiles_h) {
            continue;
        }
        if (squares) {
            area_map_chest_square(left, top, m->cell);
        }
        if (world_treasure_opened(w, chest) == opened) {
            area_map_chest_fill(left, top, m->cell, opened);
        }
    }
}

/* Exits: the line the party crosses to leave the room is drawn green. A
   path runs off the room's edge in its facing direction (the destination
   facing, 0 up 1 down 2 left 3 right), so its line is the exit's far edge.
   A door sits inside the room, so only the bottom edge of its hole is
   green, or the far end of the stairs that lead to it; the rest of the door's outline stays ink.
   Exits in unseen quarters stay hidden. */

static const int8_t face_dx[4] = {0, 0, -1, 1}, face_dy[4] = {-1, 1, 0, 0};

static int area_map_floor_at(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                             uint64_t right, int tx, int ty)
{
    if (tx < m->tx0 || tx >= m->tx0 + m->tiles_w) {
        return 0;
    }
    return area_map_floor_row(w, m, tx, 1, ty, seen, right >> (tx - m->tx0) & 1) & 1;
}

/* Stairs and ladders are ruled with ink steps across the way they are
   walked, as the DS maps draw them. An up-and-down flight keeps the outline
   of its floor. A side flight climbs in a zigzag of tiles while the party
   walks its diagonal, so it is drawn as a slanted band along that line. */
enum { STEP_CLOSE = 2, STEP_WIDE = 3, STEP_WIDE_CELL = 6, STEP_SIDE = 4 };

static int area_map_step_gap(const AreaMapLayout *m)
{
    return m->cell < STEP_WIDE_CELL ? STEP_CLOSE : STEP_WIDE;
}

/* One tile of an up-and-down flight. Its steps are counted from the flight's
   top, so they run on evenly from tile to tile and leave both ends clear. */
static void area_map_step_rows(const AreaMapLayout *m, const CtAreaMapMark *flight, int left,
                               int top, int row)
{
    int length = flight->height * m->cell;
    int x, y;
    for (y = 0; y < m->cell; y++) {
        int from_top = row * m->cell + y;
        if (from_top % area_map_step_gap(m) || from_top == 0 || from_top >= length - 1) {
            continue;
        }
        for (x = 0; x < m->cell; x++) {
            area_map_mark(left + x, top + y, MAP_INK);
        }
    }
}

static void area_map_straight_flight(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                                     uint64_t right, const CtAreaMapMark *flight)
{
    int column, row;
    for (row = 0; row < flight->height; row++) {
        for (column = 0; column < flight->width; column++) {
            int tx = flight->x + column, ty = flight->y + row;
            if (area_map_floor_at(w, m, seen, right, tx, ty)) {
                area_map_step_rows(m, flight, m->left + (tx - m->tx0) * m->cell,
                                   m->top + (ty - m->ty0) * m->cell, row);
            }
        }
    }
}

/* Pixel column x of a side flight, counted from its left end: the page row
   its band starts at. The band is one and a half tiles deep, centred on the
   diagonal the party walks. */
static int area_map_band_top(const AreaMapLayout *m, const CtAreaMapMark *flight, int x)
{
    int walk = (flight->y - m->ty0) * m->cell;
    walk += flight->kind == CT_AREA_MAP_DOWN_RIGHT ? x : m->cell - 1 - x;
    return m->top + walk - 3 * m->cell / 4;
}

static int area_map_band_depth(const AreaMapLayout *m)
{
    return 3 * m->cell / 2;
}

static int area_map_page_pixel(int x, int y)
{
    return x >= 0 && x < 240 && y >= MAP_TOP && y < 160 ? framebuffer[y * 240 + x] : MAP_INK;
}

static int area_map_page_is_paper(int x, int y)
{
    return area_map_page_pixel(x, y) < FLOOR;
}

/* Whether a side flight's column has floor in a seen quarter. */
static int area_map_column_seen(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                                uint64_t right, const CtAreaMapMark *flight, int column)
{
    int ty = area_map_side_row(flight, column);
    return area_map_floor_at(w, m, seen, right, flight->x + column, ty) ||
           area_map_floor_at(w, m, seen, right, flight->x + column, ty + 1);
}

/* Fill the band over the paper only, so it never cuts another floor's line. */
static void area_map_band_fill(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                               uint64_t right, const CtAreaMapMark *flight)
{
    int left = m->left + (flight->x - m->tx0) * m->cell;
    int column, x, y;
    for (column = 0; column < flight->width; column++) {
        if (!area_map_column_seen(w, m, seen, right, flight, column)) {
            continue;
        }
        for (x = column * m->cell; x < (column + 1) * m->cell; x++) {
            int top = area_map_band_top(m, flight, x);
            for (y = top; y < top + area_map_band_depth(m); y++) {
                if (area_map_page_is_paper(left + x, y)) {
                    area_map_mark(left + x, y, FLOOR);
                }
            }
        }
    }
}

/* Ink every floor pixel round the flight that touches the paper, from the
   floor above its tiles to the floor below them. */
static void area_map_band_outline(const AreaMapLayout *m, const CtAreaMapMark *flight)
{
    int left = m->left + (flight->x - m->tx0) * m->cell;
    int first = area_map_side_row(flight, 0), last = area_map_side_row(flight, flight->width - 1);
    int upper = first < last ? first : last, lower = first < last ? last : first;
    int bottom = m->top + (lower + 3 - m->ty0) * m->cell;
    int x, y;
    for (y = m->top + (upper + 1 - flight->height - m->ty0) * m->cell; y < bottom; y++) {
        for (x = left - 1; x <= left + flight->width * m->cell; x++) {
            if (area_map_page_pixel(x, y) == FLOOR &&
                (area_map_page_is_paper(x - 1, y) || area_map_page_is_paper(x + 1, y) ||
                 area_map_page_is_paper(x, y - 1) || area_map_page_is_paper(x, y + 1))) {
                area_map_mark(x, y, MAP_INK);
            }
        }
    }
}

/* Column x of the band in one colour, over floor and ink but not the paper. */
static void area_map_band_column(const AreaMapLayout *m, const CtAreaMapMark *flight, int x,
                                 uint8_t colour)
{
    int left = m->left + (flight->x - m->tx0) * m->cell;
    int top = area_map_band_top(m, flight, x), y;
    for (y = top; y < top + area_map_band_depth(m); y++) {
        if (!area_map_page_is_paper(left + x, y)) {
            area_map_mark(left + x, y, colour);
        }
    }
}

static void area_map_side_flight(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                                 uint64_t right, const CtAreaMapMark *flight)
{
    int gap = m->cell == MAP_CELL_MAX ? STEP_SIDE : area_map_step_gap(m);
    int x;
    area_map_band_fill(w, m, seen, right, flight);
    area_map_band_outline(m, flight);
    for (x = gap; x < flight->width * m->cell - 1; x += gap) {
        area_map_band_column(m, flight, x, MAP_INK);
    }
}

/* Rooms that share a tile map share its marks: whether this one is here. */
static int area_map_flight_in_room(const AreaMapLayout *m, const CtAreaMapMark *flight)
{
    int first = flight->y, last = flight->y + flight->height - 1;
    if (area_map_mark_is_side(flight)) {
        first = area_map_side_row(flight, 0);
        last = area_map_side_row(flight, flight->width - 1);
    }
    return flight->x < m->tx0 + m->tiles_w && flight->x + flight->width > m->tx0 &&
           (first >= m->ty0 || last >= m->ty0) &&
           (first < m->ty0 + m->tiles_h || last < m->ty0 + m->tiles_h);
}

static void area_map_steps(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                           uint64_t right)
{
    unsigned i;
    for (i = 0; m->marks && i < m->marks->count; i++) {
        const CtAreaMapMark *mark = ct_area_map_marks + m->marks->first + i;
        if (!area_map_flight_in_room(m, mark)) {
            continue;
        }
        if (area_map_mark_is_side(mark)) {
            area_map_side_flight(w, m, seen, right, mark);
        } else if (mark->kind == CT_AREA_MAP_ACROSS) {
            area_map_straight_flight(w, m, seen, right, mark);
        }
    }
}

/* The flight of stairs holding tile (tx, ty), or 0. */
static const CtAreaMapMark *area_map_flight_at(const AreaMapLayout *m, int tx, int ty)
{
    unsigned i;
    for (i = 0; m->marks && i < m->marks->count; i++) {
        const CtAreaMapMark *mark = ct_area_map_marks + m->marks->first + i;
        if (mark->kind != CT_AREA_MAP_HIDDEN && area_map_mark_covers(mark, tx, ty)) {
            return mark;
        }
    }
    return 0;
}

/* The green line along the `side` edge of tile (tx, ty)'s cell. A run of
   lines along one exit is drawn continuous, one pixel short at each end
   (trim_start, trim_end), so it stops inside the ink outline it meets. */
static void area_map_exit_edge(const AreaMapLayout *m, int tx, int ty, unsigned side,
                               int trim_start, int trim_end)
{
    int left = m->left + (tx - m->tx0) * m->cell, top = m->top + (ty - m->ty0) * m->cell, k;
    for (k = trim_start; k < m->cell - trim_end; k++) {
        int x = side == FACE_LEFT ? left : side == FACE_RIGHT ? left + m->cell - 1 : left + k;
        int y = side == FACE_UP ? top : side == FACE_DOWN ? top + m->cell - 1 : top + k;
        area_map_mark(x, y, EXIT_GREEN);
    }
}

static int area_map_exit_is_path(const AreaMapLayout *m, const CtOpeningExit *e)
{
    int x0 = e->x >> 4, y0 = e->y >> 4, x1 = (e->x + e->width + 15) >> 4,
        y1 = (e->y + e->height + 15) >> 4;
    for (unsigned i = 0; m->marks && i < m->marks->count; ++i) {
        const CtAreaMapMark *mark = ct_area_map_marks + m->marks->first + i;
        if (mark->kind == CT_AREA_MAP_EXIT_UP && area_map_mark_covers(mark, x0, y0)) {
            return 1;
        }
    }
    return x0 <= m->tx0 || y0 <= m->ty0 || x1 >= m->tx0 + m->tiles_w || y1 >= m->ty0 + m->tiles_h;
}

/* One exit line position: the tile whose edge is green and which edge,
   or 0 when that position draws nothing. A path's line is its outermost
   row or column in its facing direction; a door's is its bottom row: the
   bottom edge of a floor tile, or for a wall tile the top edge of the
   floor tile under it. A door in a wall that the party walks up to over
   open ground is the wall's line, the top edge. A door walked through
   sideways is the outer edge of its column, or of the floor beside it where
   the column is wall. A hatch is the edge of the only floor beside it. A
   door reached by a flight of stairs is at the flight's far end, past the
   last step. */
typedef struct {
    int tx, ty;
    unsigned side;
} AreaMapExitEdge;

/* Whether a door's floor tiles have wall or the door's own arch above and open floor on
   both sides, rather than being a niche in the wall. */
static int area_map_door_faces_open_ground(const WorldState *w, const AreaMapLayout *m,
                                           unsigned seen, uint64_t right, const CtOpeningExit *e)
{
    int x0 = e->x >> 4, x1 = ((e->x + e->width + 15) >> 4) - 1;
    int ty = ((e->y + e->height + 15) >> 4) - 1;
    int tx;

    if (!area_map_door_is_ragged(w, e)) {
        for (tx = x0; tx <= x1; tx++) {
            if (area_map_floor_at(w, m, seen, right, tx, ty - 1)) {
                return 0;
            }
        }
    }
    return area_map_floor_at(w, m, seen, right, x0 - 1, ty) &&
           area_map_floor_at(w, m, seen, right, x1 + 1, ty);
}

/* The exit at the end of a side flight: the band's outer end is green. */
static void area_map_side_exit(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                               uint64_t right, const CtAreaMapMark *flight)
{
    int row = area_map_side_row(flight, 0);
    int joined = area_map_floor_at(w, m, seen, right, flight->x - 1, row) ||
                 area_map_floor_at(w, m, seen, right, flight->x - 1, row + 1);
    area_map_band_column(m, flight, joined ? flight->width * m->cell - 1 : 0, EXIT_GREEN);
}

/* An exit on a flight of stairs is as wide as the flight. */
static void area_map_stairs_exit(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                                 uint64_t right, const CtAreaMapMark *flight,
                                 const AreaMapExitEdge *edge)
{
    int tx;
    for (tx = flight->x; tx < flight->x + flight->width; tx++) {
        if (area_map_floor_at(w, m, seen, right, tx, edge->ty)) {
            area_map_exit_edge(m, tx, edge->ty, edge->side, 0, 0);
        }
    }
}

/* Draw an exit that lies on a side flight; 0 when it does not. `edge` is the exit's line,
   or 0 when it has none: then it must share a floor tile with the flight. */
static int area_map_side_flight_exit(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                                     uint64_t right, const CtOpeningExit *e,
                                     const AreaMapExitEdge *edge)
{
    int tx, ty;

    for (ty = e->y >> 4; ty < (e->y + e->height + 15) >> 4; ty++) {
        for (tx = e->x >> 4; tx < (e->x + e->width + 15) >> 4; tx++) {
            const CtAreaMapMark *flight = area_map_flight_at(m, tx, ty);

            if (flight && area_map_mark_is_side(flight) &&
                (edge || area_map_floor_at(w, m, seen, right, tx, ty))) {
                area_map_side_exit(w, m, seen, right, flight);
                return 1;
            }
        }
    }
    return 0;
}

/* Draw an exit that lies on stairs; 0 when it does not. */
static int area_map_flight_exit(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                                uint64_t right, const CtOpeningExit *e, const AreaMapExitEdge *edge)
{
    const CtAreaMapMark *flight;

    /* A landing at the room's edge, past the flight's last step, is the way out itself. */
    if (edge && area_map_exit_is_path(m, e) && !area_map_flight_at(m, edge->tx, edge->ty)) {
        return 0;
    }
    if (area_map_side_flight_exit(w, m, seen, right, e, edge)) {
        return 1;
    }
    if (!edge) {
        return 0;
    }
    flight = area_map_flight_at(m, edge->tx, edge->ty);
    if (flight && !area_map_mark_is_side(flight) &&
        (edge->side == FACE_UP || edge->side == FACE_DOWN)) {
        area_map_stairs_exit(w, m, seen, right, flight, edge);
        return 1;
    }
    return 0;
}

/* Move a door's line to the end of its flight that leads nowhere else. */
static void area_map_exit_flight_end(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                                     uint64_t right, AreaMapExitEdge *edge)
{
    const CtAreaMapMark *flight = area_map_flight_at(m, edge->tx, edge->ty);
    int last;
    if (!flight) {
        return;
    }
    last = flight->y + flight->height - 1;
    if (!area_map_floor_at(w, m, seen, right, edge->tx, flight->y - 1) &&
        area_map_floor_at(w, m, seen, right, edge->tx, flight->y)) {
        edge->ty = flight->y;
        edge->side = FACE_UP;
    } else if (!area_map_floor_at(w, m, seen, right, edge->tx, last + 1) &&
               area_map_floor_at(w, m, seen, right, edge->tx, last)) {
        edge->ty = last;
        edge->side = FACE_DOWN;
    }
}

/* The passage an exit lies in, or 0. */
static const CtAreaMapMark *area_map_exit_passage(const AreaMapLayout *m, const CtOpeningExit *e)
{
    unsigned i;

    for (i = 0; m->marks && i < m->marks->count; i++) {
        const CtAreaMapMark *mark = ct_area_map_marks + m->marks->first + i;

        if (mark->kind == CT_AREA_MAP_PASSAGE && area_map_mark_covers(mark, e->x >> 4, e->y >> 4)) {
            return mark;
        }
    }
    return 0;
}

/* The way the party leaves by an exit: out of the far end of a passage, or as it faces. */
static unsigned area_map_exit_facing(const AreaMapLayout *m, const CtOpeningExit *e)
{
    const CtAreaMapMark *passage = area_map_exit_passage(m, e);

    if (passage) {
        return e->x >> 4 == passage->x ? FACE_LEFT : FACE_RIGHT;
    }
    return e->facing & 3;
}

/* The edge of the room a path runs off: the one ahead of the party, or the one the exit
   lies along where the party arrives in the next room facing another way. */
static unsigned area_map_path_side(const AreaMapLayout *m, const CtOpeningExit *e)
{
    unsigned facing = area_map_exit_facing(m, e);
    int sideways = facing == FACE_LEFT || facing == FACE_RIGHT;

    if (sideways ? e->width > e->height : e->height > e->width) {
        sideways = !sideways;
    } else if (sideways) {
        return facing;
    }
    if (sideways) {
        return (e->x >> 4) <= m->tx0 ? FACE_LEFT : FACE_RIGHT;
    }
    if (((e->y + e->height + 15) >> 4) >= m->ty0 + m->tiles_h) {
        return FACE_DOWN;
    }
    return (e->y >> 4) <= m->ty0 ? FACE_UP : facing;
}

/* Whether any tile of a path's line, in column or row `line`, is floor. */
static int area_map_path_has_floor(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                                   uint64_t right, const CtOpeningExit *e, int vertical, int line)
{
    int k = (vertical ? e->y : e->x) >> 4;
    int end = ((vertical ? e->y + e->height : e->x + e->width) + 15) >> 4;

    for (; k < end; k++) {
        if (area_map_floor_at(w, m, seen, right, vertical ? line : k, vertical ? k : line)) {
            return 1;
        }
    }
    return 0;
}

/* Whether an exit is a door in a side wall: floor all the way down a tall exit's or a
   passage's column, or on part of it where the column has none above or below the exit,
   and none beyond it in the exit's facing direction. */
static int area_map_exit_is_side_door(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                                      uint64_t right, const CtOpeningExit *e)
{
    unsigned facing = area_map_exit_facing(m, e);
    int tx = e->x >> 4, outside = facing == FACE_LEFT ? tx - 1 : tx + 1;
    int first = e->y >> 4, end = (e->y + e->height + 15) >> 4;
    int ty, floor = 0;

    if (e->width > 16 || e->height < e->width || (facing != FACE_LEFT && facing != FACE_RIGHT)) {
        return 0;
    }
    for (ty = first; ty < end; ty++) {
        if (area_map_floor_at(w, m, seen, right, outside, ty)) {
            return 0;
        }
        floor += area_map_floor_at(w, m, seen, right, tx, ty);
    }
    return ((e->height > e->width || area_map_exit_passage(m, e)) && floor == end - first) ||
           (floor && !area_map_floor_at(w, m, seen, right, tx, first - 1) &&
            !area_map_floor_at(w, m, seen, right, tx, end));
}

/* Whether row ty of a tall exit is wall that the party walks into sideways from floor, as
   from an archway whose side is the way out. The line is that floor's outer edge. */
static int area_map_exit_side_wall(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                                   uint64_t right, const CtOpeningExit *e, int ty,
                                   AreaMapExitEdge *edge)
{
    unsigned facing = area_map_exit_facing(m, e);

    if (e->width > 16 || e->height <= e->width || (facing != FACE_LEFT && facing != FACE_RIGHT)) {
        return 0;
    }
    edge->tx = (e->x >> 4) - face_dx[facing];
    edge->ty = ty;
    edge->side = facing;
    return !area_map_floor_at(w, m, seen, right, e->x >> 4, ty) &&
           area_map_floor_at(w, m, seen, right, edge->tx, ty);
}

/* Whether an exit is a hatch: one wall tile with no floor above or below it, which the party
   steps into from the floor on one side only. The line is that floor's edge. */
static int area_map_exit_is_hatch(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                                  uint64_t right, const CtOpeningExit *e, AreaMapExitEdge *edge)
{
    int tx = e->x >> 4, ty = e->y >> 4;
    int from_left = area_map_floor_at(w, m, seen, right, tx - 1, ty);
    int from_right = area_map_floor_at(w, m, seen, right, tx + 1, ty);

    if (((e->x + e->width + 15) >> 4) != tx + 1 || ((e->y + e->height + 15) >> 4) != ty + 1 ||
        from_left == from_right || area_map_floor_at(w, m, seen, right, tx, ty - 1) ||
        area_map_floor_at(w, m, seen, right, tx, ty) ||
        area_map_floor_at(w, m, seen, right, tx, ty + 1)) {
        return 0;
    }
    edge->tx = from_left ? tx - 1 : tx + 1;
    edge->ty = ty;
    edge->side = from_left ? FACE_RIGHT : FACE_LEFT;
    return 1;
}

static int area_map_exit_at(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                            uint64_t right, const CtOpeningExit *e, int along,
                            AreaMapExitEdge *edge)
{
    int x0 = e->x >> 4, y0 = e->y >> 4, x1 = ((e->x + e->width + 15) >> 4) - 1,
        y1 = ((e->y + e->height + 15) >> 4) - 1;
    unsigned facing = area_map_exit_facing(m, e);
    int vertical;
    if (!area_map_exit_is_path(m, e) && !area_map_exit_is_side_door(w, m, seen, right, e)) {
        for (int ty = y0; ty <= y1; ty++) {
            if (area_map_exit_side_wall(w, m, seen, right, e, ty, edge)) {
                return area_map_exit_side_wall(w, m, seen, right, e, y0 + along, edge);
            }
        }
        if (area_map_exit_is_hatch(w, m, seen, right, e, edge)) {
            return along == 0;
        }
        edge->tx = x0 + along;
        edge->ty = y1;
        edge->side = FACE_DOWN;
        if (edge->tx > x1) {
            return 0;
        }
        if (area_map_floor_at(w, m, seen, right, edge->tx, edge->ty)) {
            if (area_map_door_faces_open_ground(w, m, seen, right, e)) {
                edge->side = FACE_UP;
            }
            area_map_exit_flight_end(w, m, seen, right, edge);
            return 1;
        }
        edge->ty = y1 + 1;
        edge->side = FACE_UP;
        return area_map_floor_at(w, m, seen, right, edge->tx, edge->ty);
    }
    if (area_map_exit_is_path(m, e)) {
        facing = area_map_path_side(m, e);
    }
    vertical = facing == FACE_LEFT || facing == FACE_RIGHT;
    edge->side = facing;
    edge->tx = vertical ? (facing == FACE_LEFT ? x0 : x1) : x0 + along;
    edge->ty = vertical ? y0 + along : (facing == FACE_UP ? y0 : y1);
    if (vertical ? edge->ty > y1 : edge->tx > x1) {
        return 0;
    }
    /* Where the exit's own tiles are all wall, the line is the last floor's outer edge. */
    if (area_map_exit_is_path(m, e) &&
        !area_map_path_has_floor(w, m, seen, right, e, vertical, vertical ? edge->tx : edge->ty)) {
        edge->tx -= face_dx[facing];
        edge->ty -= face_dy[facing];
    }
    return area_map_floor_at(w, m, seen, right, edge->tx, edge->ty);
}

/* A door one tile wide at the head of a corridor no wider: its line goes to the corridor's
   tip, where at most TIP_TILES of floor lie past the door. */
static void area_map_exit_corridor_tip(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                                       uint64_t right, AreaMapExitEdge *edge)
{
    enum { TIP_TILES = 2 };

    int tip = edge->ty;

    if (edge->side != FACE_DOWN || !area_map_floor_at(w, m, seen, right, edge->tx, edge->ty + 1)) {
        return;
    }
    while (area_map_floor_at(w, m, seen, right, edge->tx, tip - 1)) {
        if (--tip < edge->ty - TIP_TILES) {
            return;
        }
    }
    edge->ty = tip;
    edge->side = FACE_UP;
}

/* Draw an exit by the shape of its doorway; 0 when it fits none. */
static int area_map_exit_line(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                              uint64_t right, const CtOpeningExit *e)
{
    int wide = ((e->x + e->width + 15) >> 4) - (e->x >> 4);
    int tall = ((e->y + e->height + 15) >> 4) - (e->y >> 4);
    int count = wide > tall ? wide : tall, along, before = 0, drawn = 0;
    AreaMapExitEdge here = {0, 0, 0}, next = {0, 0, 0};
    int shown = area_map_exit_at(w, m, seen, right, e, 0, &here);

    for (along = 1; along < count && !shown; along++) {
        shown = area_map_exit_at(w, m, seen, right, e, along, &here);
    }
    if (area_map_flight_exit(w, m, seen, right, e, shown ? &here : 0)) {
        return 1;
    }
    shown = area_map_exit_at(w, m, seen, right, e, 0, &here);
    /* A run ends at a gap (an unseen or wall tile) or the exit's end;
       each run is trimmed at both ends, unless that would leave nothing of it. */
    for (along = 0; along < count; along++) {
        int after = along + 1 < count && area_map_exit_at(w, m, seen, right, e, along + 1, &next);

        if (shown && here.ty >= m->ty0 && here.ty < m->ty0 + m->tiles_h) {
            int alone = !before && !after && m->cell <= 2;
            int trim = !alone;

            if (alone) {
                area_map_exit_corridor_tip(w, m, seen, right, &here);
            }
            area_map_exit_edge(m, here.tx, here.ty, here.side, trim && !before, trim && !after);
            drawn = 1;
        }
        before = shown;
        shown = after;
        here = next;
    }
    return drawn;
}

/* An exit whose doorway has no usual shape: the outer edge of its own floor, or else the
   edge of the floor the party steps into it from, looked for ahead of the party first. */
static void area_map_exit_any_floor(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                                    uint64_t right, const CtOpeningExit *e)
{
    enum { SIDES = 4 };

    int x0 = e->x >> 4, x1 = (e->x + e->width + 15) >> 4;
    int y0 = e->y >> 4, y1 = (e->y + e->height + 15) >> 4;
    unsigned facing = area_map_exit_facing(m, e);

    for (int own = 1; own >= 0; own--) {
        for (unsigned turn = 0; turn < SIDES; turn++) {
            unsigned side = (facing + turn) % SIDES;
            int step = own ? 0 : 1, found = 0;

            for (int ty = y0; ty < y1; ty++) {
                for (int tx = x0; tx < x1; tx++) {
                    int from_x = tx - face_dx[side] * step, from_y = ty - face_dy[side] * step;

                    if (area_map_floor_at(w, m, seen, right, from_x, from_y) &&
                        !area_map_floor_at(w, m, seen, right, from_x + face_dx[side],
                                           from_y + face_dy[side])) {
                        area_map_exit_edge(m, from_x, from_y, side, 0, 0);
                        found = 1;
                    }
                }
            }
            if (found) {
                return;
            }
        }
    }
}

/* Whether the party leaves by record `e` in the repeat of the map that puts it at (tx, ty):
   the same column within 63 rows, or the same row (exit_record_matches). */
static int area_map_exit_works_at(const CtOpeningExit *e, int tx, int ty)
{
    enum { COLUMN_ROWS = 63 };

    int own_x = e->x >> 4, own_y = e->y >> 4;
    int rows = own_y > ty ? own_y - ty : ty - own_y;

    if (ty == own_y) {
        return 1;
    }
    return own_x >= tx && own_x < tx + (e->width >> 4) && rows < COLUMN_ROWS;
}

/* Whether an exit placed at (tx, ty) belongs to the shown room: its own record inside the box
   or just outside, where the doors at the room's edges lie, and a repeat only inside it. */
static int area_map_exit_in_room(const AreaMapLayout *m, const CtOpeningExit *e, int tx, int ty)
{
    int margin = tx == e->x >> 4 && ty == e->y >> 4;

    return tx < m->tx0 + m->tiles_w + margin && tx + (e->width >> 4) > m->tx0 - margin &&
           ty < m->ty0 + m->tiles_h + margin && ty + (e->height >> 4) > m->ty0 - margin &&
           area_map_exit_works_at(e, tx, ty);
}

/* A lift is a green tile in the floor; a doorway is the edge of the wall it is in. */
static void area_map_visit_way(const AreaMapLayout *m, const CtVisitExit *way)
{
    for (int tx = way->x; tx < way->x + way->width; tx++) {
        area_map_exit_edge(m, tx, way->y, FACE_UP, 0, 0);
        if (way->way == CT_VISIT_LIFT) {
            for (unsigned side = 0; side < 4; side++) {
                area_map_exit_edge(m, tx, way->y, side, 0, 0);
            }
        }
    }
}

/* A visit room's own connections replace every exit of the borrowed source scene. */
static void area_map_visit_exits(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                                 uint64_t right)
{
    enum { TILE_PIXELS = 16, FACING_DOWN = 1 };

    const CtVisitRoom *room = ct_visit_rooms + w->visit_room - 1;
    unsigned index;

    for (index = 0; index < room->exit_count; index++) {
        const CtVisitExit *way = room->exits + index;
        const CtOpeningExit exit = {way->x * TILE_PIXELS,
                                    way->y * TILE_PIXELS,
                                    way->width * TILE_PIXELS,
                                    way->height * TILE_PIXELS,
                                    0,
                                    0,
                                    0,
                                    way->facing,
                                    0};
        if (way->way != CT_VISIT_WALK_OUT) {
            area_map_visit_way(m, way);
            continue;
        }
        if (!area_map_exit_line(w, m, seen, right, &exit)) {
            area_map_exit_any_floor(w, m, seen, right, &exit);
        }
    }
    if (!room->exit_count) {
        const CtOpeningExit exit = {room->exit_x * TILE_PIXELS,
                                    room->exit_y * TILE_PIXELS,
                                    room->exit_width * TILE_PIXELS,
                                    TILE_PIXELS,
                                    0,
                                    0,
                                    0,
                                    FACING_DOWN,
                                    0};
        if (!area_map_exit_line(w, m, seen, right, &exit)) {
            area_map_exit_any_floor(w, m, seen, right, &exit);
        }
    }
}

/* The map repeats past its edges, and an exit works in its repeats as well. */
static void area_map_exits(const WorldState *w, const AreaMapLayout *m, unsigned seen,
                           uint64_t right)
{
    const CtOpeningScene *scene = w->scene;
    int columns = field_grid_mask(scene->map_w) + 1, rows = field_grid_mask(scene->map_h) + 1;

    if (w->visit_room) {
        area_map_visit_exits(w, m, seen, right);
        return;
    }
    for (unsigned i = 0; i < scene->exit_count; i++) {
        CtOpeningExit e = scene->exits[i];
        int first_x = (e.x >> 4) & (columns - 1), first_y = (e.y >> 4) & (rows - 1);

        for (int ty = first_y; ty <= m->ty0 + m->tiles_h; ty += rows) {
            for (int tx = first_x; tx <= m->tx0 + m->tiles_w; tx += columns) {
                if (!area_map_exit_in_room(m, scene->exits + i, tx, ty)) {
                    continue;
                }
                e.x = (uint16_t)(tx * 16);
                e.y = (uint16_t)(ty * 16);
                if (!area_map_exit_line(w, m, seen, right, &e)) {
                    area_map_exit_any_floor(w, m, seen, right, &e);
                }
            }
        }
    }
}

static void buttons_overlay(const WorldState *w);

/* Page overlay, drawn on the shown page after each copy of the cached
   picture. While the blink is on it draws the unopened chests, then the
   pin, whose tip is the party's feet scaled onto the map (the foot word
   one pixel above y, as the field probes it); both are hidden while it is
   off. */
static void area_map_overlay(const WorldState *w)
{
    AreaMapLayout m;
    buttons_overlay(w);
    if ((area_map_frames++ / CHEST_BLINK_FRAMES) & 1) {
        return;
    }
    area_map_layout(w, &m);
    area_map_chests(w, &m, 0, 0);
    area_map_marker(m.left + (w->player.x - m.tx0 * 16) * m.cell / 16,
                    m.top + (w->player.y - 1 - m.ty0 * 16) * m.cell / 16);
}

/* Cold: drawn once as the page opens, so it stays out of render_frame's IWRAM bank. */
static __attribute__((noinline)) void area_map_draw(const WorldState *w)
{
    const CtOpeningScene *scene = w->scene;
    AreaMapLayout m;
    int ty, k;
    unsigned seen, start = platform_cycles(), i;
    uint64_t above, here, below, right, cells, window[5];
    area_map_layout(w, &m);
    m.marks = area_map_marks(scene);
    for (i = PAPER_0; i < FLOOR; i++) {
        palette[i] = ct_area_map_paper_palette[i - PAPER_0];
    }
    for (i = FLOOR; i < MAP_COLOURS; i++) {
        palette[i] = map_mark_palette[i - FLOOR];
    }
    palette_dirty = 1;
    area_map_paper();
    seen = area_map_seen_now(w);
    right = area_map_right_columns(scene, m.tx0, m.tiles_w);
    /* window holds the seen floor rows ty-1..ty+3, so each pass can tidy
       row ty+1; rows above the room tidy to nothing. */
    for (k = 0; k < 5; k++) {
        window[k] = area_map_floor_row(w, &m, m.tx0, m.tiles_w, m.ty0 - 2 + k, seen, right);
    }
    above = 0;
    here = area_map_tidy(window, m.tiles_w) & ~area_map_chest_row(w, m.tx0, m.tiles_w, m.ty0);
    for (ty = m.ty0; ty < m.ty0 + m.tiles_h; ty++) {
        int column;
        for (k = 0; k < 4; k++) {
            window[k] = window[k + 1];
        }
        window[4] = area_map_floor_row(w, &m, m.tx0, m.tiles_w, ty + 3, seen, right);
        below = area_map_tidy(window, m.tiles_w) & ~area_map_chest_row(w, m.tx0, m.tiles_w, ty + 1);
        cells = here & ~area_map_side_flight_row(m.marks, m.tx0, m.tiles_w, ty);
        for (column = 0; column < m.tiles_w; column++) {
            if (cells >> column & 1) {
                area_map_cell(m.left + column * m.cell, m.top + (ty - m.ty0) * m.cell, m.cell,
                              above, here, below, column);
            }
        }
        above = here;
        here = below;
    }
    area_map_steps(w, &m, seen, right);
    area_map_exits(w, &m, seen, right);
    area_map_chests(w, &m, 1, 1);
    area_map_frames = 0;
    g_area_map_cycles = platform_cycles() - start;
}
