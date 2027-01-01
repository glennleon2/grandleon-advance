/* Part of render.c: the field menu's pages. They share the cached bitmap and
   the window art; only navigation rebuilds a page. Equipment, Techs and Party
   follow the SNES pages (C2:88A4): the member stays beside the list, equipment
   previews every stat, techs have single, double and triple tabs, and the
   party stands on its cards. */
static void shop_icon(unsigned code, int x, int y, uint8_t ink);
static const CtShopSpriteFrame *shop_party_frame(unsigned character, int animate, unsigned elapsed);
static void shop_party_sprite(const CtShopSpriteFrame *frame, int x, int feet, unsigned base,
                              int top, int bottom, int drop);

/* FIELD_GOLD_G_X: the gold's "G" on the info window's last line, the amount
   ending against it. */
enum { FIELD_ROOT_X = 24, FIELD_ROOT_Y = 10, FIELD_ROOT_PITCH = 11, FIELD_GOLD_G_X = 80 };

enum { FIELD_TITLE_X = 16, FIELD_TITLE_Y = 8 };

/* Rows of the bag and of a slot's candidates. */
enum {
    FIELD_LIST_Y = 33,
    FIELD_LIST_PITCH = 10,
    FIELD_LIST_X = 109,
    FIELD_LIST_RIGHT = 221,
    FIELD_BAG_X = 23
};

/* The member card of Equipment and Techs: portrait, element badge and two
   lines. */
enum {
    CARD_X = 16,
    CARD_RIGHT = 88,
    CARD_PORTRAIT_X = 28,
    CARD_PORTRAIT_Y = 32,
    CARD_BADGE_Y = 86,
    CARD_LINE_Y = 109,
    CARD_LINE_PITCH = 10
};

/* Equipment's card is shorter than the one of Techs, over a footer of two lines. */
enum { GEAR_PORTRAIT_Y = 31, GEAR_BADGE_Y = 83, GEAR_CARD_LINE_Y = 104 };

/* The four gear slots, 18 rows each with six between them and equal space at
   the window's ends, and the stats a candidate would change, level with the list's
   rows. The widest row, "M.Defense 99", keeps a letter's space between its name
   and value. */
enum {
    GEAR_SLOTS = 4,
    GEAR_Y = 30,
    GEAR_PITCH = 24,
    GEAR_ICON_X = 109,
    GEAR_TEXT_X = 128,
    GEAR_RIGHT = 226,
    STATS_Y = FIELD_LIST_Y,
    STATS_PITCH = FIELD_LIST_PITCH,
    STATS_X = 16,
    STATS_RIGHT = 88
};

/* The tech page: its list has room for the three tabs' names, and the footer
   for one line in the menu font. */
enum {
    TECH_TAB_X = 104,
    TECH_TAB_Y = 30,
    TECH_TAB_GAP = 8,
    TECH_Y = 43,
    TECH_PITCH = 11,
    TECH_LINE_Y = 144,
    TECH_LINE_WIDTH = 214,
    TECH_SPACE = 4
};

/* The party's cards: three rows on the left, the reserves' four on the right.
   The rows' text is spread evenly over the window. The figures' heights differ
   by eleven pixels: field_party_feet places them.
   A row is shorter than Marle's leap, so PARTY_LEAP_DROP lowers it: she stays
   inside the window and her own row, and leaps without her shadow. */
enum {
    PARTY_SEATS = 3,
    PARTY_ROSTER = 9,
    PARTY_RESERVE_ROWS = 4,
    PARTY_Y = 31,
    PARTY_PITCH = 35,
    PARTY_SPRITE_X = 25,
    PARTY_TEXT_X = 54,
    PARTY_RIGHT = 120,
    PARTY_TEXT_HEIGHT = 27,
    PARTY_LINE = 10,
    PARTY_LEAP_DROP = 9,
    PARTY_TOP = 27,
    PARTY_BOTTOM = 133,
    PARTY_SPRITE_PALETTE = 176,
    RESERVE_Y = 28,
    RESERVE_PITCH = 26,
    RESERVE_FACE_X = 142,
    RESERVE_TEXT_X = 162,
    RESERVE_RIGHT = 226
};

/* The candidate stats' colours, as the shops show them. The rise's mint also
   heads the gear slots. TECH_COST is the MP of the tech list. */
enum { STAT_DOWN = 246, STAT_UP = 247, FIELD_HEADING = STAT_UP, TECH_COST = 248 };

static const uint8_t field_gear_offsets[GEAR_SLOTS] = {0x29, 0x28, 0x27, 0x2A};
static const char *const field_gear_names[GEAR_SLOTS] = {"Weapon", "Armor", "Helmet", "Accessory"};
static const char *const field_stat_names[7] = {"Strength", "Vigor", "Speed",    "Magic",
                                                "Accuracy", "Evade", "M.Defense"};

/* FF:CF33, the values the menus show as mastered: the level, then the stats
   from sheet byte 0x36 on. */
enum { LEVEL_CAP = 99 };

static const uint8_t field_stat_caps[7] = {99, 99, 16, 99, 99, 99, 99};

/* The two stars C2:F0D1 shows for a mastered value, at the tile size and
   spacing of the original, in gold unless their value has a colour of its own. The
   second ends where the last digit's ink does. */
enum {
    MASTERY_STAR = 0x2F,
    MASTERY_STAR_PITCH = 8,
    MASTERY_STARS_WIDTH = 2 * MASTERY_STAR_PITCH
};

static void field_mastery_stars(int right, int y, uint8_t ink)
{
    uint8_t star_ink = ink == INK ? GOLD : ink;
    int top = y + icon_centre_dy(MASTERY_STAR, MENU_CAP_BOTTOM);
    int left = right - MASTERY_STARS_WIDTH;
    shop_icon(MASTERY_STAR, left, top, star_ink);
    shop_icon(MASTERY_STAR, left + MASTERY_STAR_PITCH, top, star_ink);
}

/* A value ending at `right`. `number` gives only INK its shadow. */
static void field_number(int right, int y, unsigned value, uint8_t ink)
{
    if (ink != INK) {
        number_right(right + 1, y + 1, value, SHADOW);
    }
    number_right(right, y, value, ink);
}

/* A value ending at `right`, or its stars once it is mastered. */
static void field_capped_number(int right, int y, unsigned value, unsigned cap, uint8_t ink)
{
    if (value >= cap) {
        field_mastery_stars(right, y, ink);
        return;
    }
    field_number(right, y, value, ink);
}

/* A level ending at `right`, after "Lv" at `label`. A mastered one is its stars alone. */
static void field_level(int label, int right, int y, unsigned level)
{
    if (level < LEVEL_CAP) {
        art_text(label, y, "Lv");
    }
    field_capped_number(right, y, level, LEVEL_CAP, INK);
}

static const uint8_t *field_sheet(const EventVm *vm, unsigned pc)
{
    return vm->system + SAVED_SHEETS + pc * 80;
}

/* The character in a roster seat, or 7 or more for an empty one. */
static unsigned field_seat(const EventVm *vm, unsigned seat)
{
    return vm->system[SAVED_PARTY + seat];
}

/* The row a reserve seat is shown on: empty seats take none. */
static unsigned field_reserve_row(const EventVm *vm, unsigned seat)
{
    unsigned row = 0;
    for (unsigned i = PARTY_SEATS; i < seat; ++i) {
        row += field_seat(vm, i) < 7;
    }
    return row;
}

static int field_party_page(const CtFieldMenu *m)
{
    return m->page == CT_FIELD_PARTY || m->page == CT_FIELD_ITEM_TARGET ||
           m->page == CT_FIELD_TECH_TARGET;
}

/* Whether what is being used goes to the member in an active seat. */
static int field_seat_aimed(const EventVm *vm, unsigned seat)
{
    return field_menu_whole_party(&g_field_menu) ? field_seat(vm, seat) < 7
                                                 : seat == g_field_menu.target;
}

/* The entries of the open list, filled by field_list(). They are too many for the stack, which
   a sound interrupt shares with the page. */
static uint8_t field_entries[256];

static unsigned field_list(const WorldState *w)
{
    uint8_t *list = field_entries;
    const CtFieldMenu *m = &g_field_menu;
    const EventVm *vm = &w->events;
    unsigned pc = field_menu_character(m, vm);
    if (m->page == CT_FIELD_ITEMS) {
        return field_menu_items(vm, list);
    }
    if (m->page == CT_FIELD_EQUIP_LIST) {
        return field_menu_equipment(vm, pc, m->gear, list);
    }
    return field_menu_tech_list(vm, pc, m->tech_tab, list);
}

/* ------------------------------------------------------ moving parts -- */

/* Nothing is worn in a slot whose item has no name. */
static int field_gear_empty(const EventVm *vm, unsigned pc, unsigned gear)
{
    return !*shop_item_name(vm->system, field_sheet(vm, pc)[field_gear_offsets[gear]]);
}

/* The marker beside a gear slot, a member's name or a list row. */
static void field_marker(const EventVm *vm)
{
    const CtFieldMenu *m = &g_field_menu;
    int row = m->cursor % (int)field_menu_rows(m);

    switch (m->page) {
    case CT_FIELD_ROOT:
        art_marker(FIELD_ROOT_X, FIELD_ROOT_Y + m->root * FIELD_ROOT_PITCH);
        break;
    case CT_FIELD_ITEMS:
        row = m->cursor - m->item_first;
        art_marker(FIELD_BAG_X, FIELD_LIST_Y + row * FIELD_LIST_PITCH);
        break;
    case CT_FIELD_EQUIP:
        art_marker(GEAR_ICON_X, GEAR_Y + 8 + m->gear * GEAR_PITCH);
        break;
    case CT_FIELD_EQUIP_LIST:
        art_marker(FIELD_LIST_X, FIELD_LIST_Y + row * FIELD_LIST_PITCH);
        break;
    case CT_FIELD_TECH:
        art_marker(FIELD_LIST_X, TECH_Y + row * TECH_PITCH);
        break;
    case CT_FIELD_PARTY:
        if (m->cursor >= PARTY_SEATS) {
            art_marker(RESERVE_FACE_X,
                       RESERVE_Y + 10 + (int)field_reserve_row(vm, m->cursor) * RESERVE_PITCH);
        } else {
            art_marker(PARTY_TEXT_X, PARTY_Y + m->cursor * PARTY_PITCH);
        }
        break;
    case CT_FIELD_ITEM_TARGET:
    case CT_FIELD_TECH_TARGET:
        for (unsigned seat = 0; seat < PARTY_SEATS; ++seat) {
            if (field_seat_aimed(vm, seat)) {
                art_marker(PARTY_TEXT_X, PARTY_Y + (int)seat * PARTY_PITCH);
            }
        }
        break;
    default:
        break;
    }
}

/* The marked entry of a list page and, for a candidate, the stats without and
   with it. Both shown pages draw them, so they are worked out once. */
static struct {
    uint32_t revision;
    uint8_t page, cursor, entry, empty;
    uint8_t line_stale; /* menu_cache holds another candidate's description. */
    uint8_t now[CT_FIELD_STATS], next[CT_FIELD_STATS];
} field_marked;

/* Bring the marked entry up to date. Returns 1 when it was another one. */
static int field_mark(const WorldState *w)
{
    const CtFieldMenu *m = &g_field_menu;
    const EventVm *vm = &w->events;

    if (field_marked.revision == m->revision && field_marked.page == m->page &&
        field_marked.cursor == m->cursor) {
        return 0;
    }
    field_marked.revision = m->revision;
    field_marked.page = m->page;
    field_marked.cursor = m->cursor;
    field_marked.empty = m->cursor >= field_list(w);
    field_marked.entry = field_marked.empty ? 0 : field_entries[m->cursor];
    if (m->page == CT_FIELD_EQUIP_LIST && !field_marked.empty) {
        unsigned pc = field_menu_character(m, vm);
        /* The current sheet owns the comparison even when a cached list survives a
           character or equipment change. */
        field_menu_preview(vm, pc, 0, field_marked.now);
        field_menu_preview(vm, pc, field_marked.entry, field_marked.next);
    }
    return 1;
}

static const char *field_stat_label(unsigned stat)
{
    return stat == 0 ? "Attack" : stat == 1 ? "Defense" : field_stat_names[stat - 2];
}

/* One of the nine stats: mint where it is above `before`, rose where it is below. */
static void field_stat_change(int right, int y, unsigned stat, unsigned value, unsigned before)
{
    uint8_t ink = value > before ? STAT_UP : value < before ? STAT_DOWN : INK;

    /* Attack and Defense come first and have no stars. */
    field_capped_number(right, y, value, stat < 2 ? UINT32_MAX : field_stat_caps[stat - 2], ink);
}

/* What the stats become with the marked candidate. */
static void field_preview_stats(void)
{
    const uint8_t *now = field_marked.now, *next = field_marked.next;

    for (unsigned i = 0; i < CT_FIELD_STATS; ++i) {
        field_stat_change(STATS_RIGHT, STATS_Y + (int)i * STATS_PITCH, i, next[i], now[i]);
    }
}

/* A double or triple tech's partners, in the place of the card's HP and MP. */
static void field_tech_partners(const EventVm *vm, unsigned pc, unsigned tech)
{
    int y = CARD_LINE_Y;
    for (unsigned k = 0; k < 3; ++k) {
        unsigned cost, member = field_menu_combo_member(vm, tech, k, &cost);
        if (member < 7 && member != pc) {
            art_text_fit(CARD_X, y, vm->names[member], CARD_RIGHT - 3 * CT_UI_FONT_ADVANCE);
            number_right(CARD_RIGHT, y, cost, INK);
            y += CARD_LINE_PITCH;
        }
    }
}

/* A line of the footer in the menu font, centred. The longest keep inside the window
   with narrower spaces. */
static void field_footer_line(const char *line)
{
    int width = (int)strlen(line) * CT_UI_FONT_ADVANCE, space = CT_UI_FONT_ADVANCE;
    if (width > TECH_LINE_WIDTH) {
        space = TECH_SPACE;
        for (const char *c = line; *c; c++) {
            width -= *c == ' ' ? CT_UI_FONT_ADVANCE - space : 0;
        }
    }
    for (int x = (WINDOW_BITMAP_WIDTH - width) / 2; *line; line++) {
        glyph(x + 1, TECH_LINE_Y + 1, (unsigned char)*line, SHADOW);
        glyph(x, TECH_LINE_Y, (unsigned char)*line, INK);
        x += *line == ' ' ? space : CT_UI_FONT_ADVANCE;
    }
}

/* An item's description, or a message in its place: the menu font, on one
   line at `middle_y` or two of about the same length around it, centred. */
static void item_line_centred(int middle_y, const char *line)
{
    enum { CENTER = 120, ROW_PITCH = 10, LINE_LETTERS = 35 };

    char first[LINE_LETTERS + 1];
    unsigned length = (unsigned)strlen(line), cut = 0;

    if (length <= LINE_LETTERS) {
        art_text(art_center(line, CENTER), middle_y, line);
        return;
    }
    /* The space nearest the middle: the last before it, or the next if closer. */
    for (unsigned i = 1; i <= LINE_LETTERS; i++) {
        if (line[i] == ' ' && (!cut || i + cut <= length)) {
            cut = i;
        }
    }
    memcpy(first, line, cut);
    first[cut] = 0;
    line += cut + 1;
    art_text(art_center(first, CENTER), middle_y - ROW_PITCH / 2, first);
    art_text(art_center(line, CENTER), middle_y - ROW_PITCH / 2 + ROW_PITCH, line);
}

/* The same in the footer of Items and Equipment. */
static void field_item_line(const char *line)
{
    enum { MIDDLE_Y = 141 };

    item_line_centred(MIDDLE_Y, line);
}

/* The marker, with what depends on the entry beside it. An empty list has none. */
static void field_overlay_entry(const WorldState *w)
{
    const CtFieldMenu *m = &g_field_menu;
    const EventVm *vm = &w->events;
    unsigned pc = field_menu_character(m, vm);

    if (m->page == CT_FIELD_EQUIP) {
        field_marker(vm);
        if (!m->message) {
            field_item_line(shop_display_line(vm->system, field_sheet(vm, pc)[field_gear_offsets[m->gear]]));
        }
        return;
    }
    if (m->page != CT_FIELD_ITEMS && m->page != CT_FIELD_EQUIP_LIST && m->page != CT_FIELD_TECH) {
        field_marker(vm);
        return;
    }
    field_mark(w);
    if (field_marked.empty) {
        return;
    }
    field_marker(vm);
    unsigned entry = field_marked.entry;
    if (m->page == CT_FIELD_EQUIP_LIST) {
        field_preview_stats();
    }
    if (m->page == CT_FIELD_TECH && m->tech_tab) {
        field_tech_partners(vm, pc, entry);
    }
    if (!m->message && m->page == CT_FIELD_TECH) {
        char line[NAME_LETTER_LINE_BYTES];
        field_footer_line(name_letters_text(vm->names, battle_description(vm->system, 0, entry), line));
    }
}

/* The marked members, and one picked for an exchange, move. */
static const CtShopSpriteFrame *field_party_frame(const EventVm *vm, unsigned seat)
{
    const CtFieldMenu *m = &g_field_menu;
    unsigned pc = field_seat(vm, seat);
    int moves = m->page == CT_FIELD_PARTY ? seat == m->cursor || seat == m->picked
                                          : field_seat_aimed(vm, seat);
    int locked = m->page == CT_FIELD_PARTY && field_menu_seat_locked(vm, seat);
    return pc < 7 ? shop_party_frame(pc, moves && !locked, button_clock) : 0;
}

/* The first row of a figure of this height, centred beside its seat's text. */
static int field_party_top(unsigned seat, int height)
{
    return PARTY_Y + (int)seat * PARTY_PITCH + (PARTY_TEXT_HEIGHT - height) / 2;
}

/* The ground a member stands on, from the standing figure. The first and last
   are centred beside their text and the middle one stands halfway between
   them, so that a short figure leaves the same space on both sides. */
static int field_party_feet(const EventVm *vm, unsigned seat)
{
    const CtShopSpriteFrame *standing[PARTY_SEATS];
    int top;

    for (unsigned i = 0; i < PARTY_SEATS; ++i) {
        unsigned pc = field_seat(vm, i);
        standing[i] = pc < 7 ? ct_shop_party_anims[pc][0].frames[0] : 0;
    }
    if (!standing[seat]) {
        return 0;
    }
    top = field_party_top(seat, standing[seat]->height);
    if (seat == 1 && standing[0] && standing[2]) {
        int above = field_party_top(0, standing[0]->height) + standing[0]->height;
        int below = field_party_top(2, standing[2]->height);
        top = (above + below - standing[1]->height) / 2;
    }
    return top - standing[seat]->y;
}

static void field_overlay(const WorldState *w)
{
    const EventVm *vm = &w->events;
    if (field_party_page(&g_field_menu)) {
        for (unsigned seat = 0; seat < PARTY_SEATS; ++seat) {
            shop_party_sprite(field_party_frame(vm, seat), PARTY_SPRITE_X,
                              field_party_feet(vm, seat),
                              PARTY_SPRITE_PALETTE + seat * 16, PARTY_TOP, PARTY_BOTTOM,
                              PARTY_LEAP_DROP);
        }
    }
    field_overlay_entry(w);
    buttons_overlay(w);
}

/* A value that changes whenever the page's moving parts do. */
static uint32_t field_phase(const WorldState *w)
{
    uint32_t phase = 0;
    if (w->menu != 1 || !field_party_page(&g_field_menu)) {
        return 0;
    }
    for (unsigned seat = 0; seat < PARTY_SEATS; ++seat) {
        phase = phase * 31u + (uint32_t)(uintptr_t)field_party_frame(&w->events, seat);
    }
    return phase;
}

/* ---------------------------------------------------- shared drawing -- */

/* A member's name, HP and MP lines, then the element badge, each separated by
   the same three-pixel gap: 7-pixel text on a 10-pixel pitch, the badge one
   pitch below MP. The block is 46 pixels, one row inside a 48-pixel portrait
   on either side.
   Columns are sized for the largest values: a six-letter name, level 99, HP
   999 and MP 99. "Lv" and the "/" of HP and MP share one column; the level and
   the maximums end at the block's right edge and the current values just left
   of the "/", so every number lines up on its last digit. */
enum {
    FIELD_MEMBER_LINE = 10,
    FIELD_MEMBER_BADGE = 3 * FIELD_MEMBER_LINE,
    FIELD_MEMBER_SLASH = 40,
    FIELD_MEMBER_RIGHT = 64
};

static void field_member_line(int x, int y, const char *label, unsigned value, unsigned maximum)
{
    art_text(x, y, label);
    number_right(x + FIELD_MEMBER_SLASH - 2, y, value, INK);
    art_text(x + FIELD_MEMBER_SLASH, y, "/");
    number_right(x + FIELD_MEMBER_RIGHT, y, maximum, INK);
}

static void field_member(const EventVm *vm, unsigned pc, int x, int y, int pitch)
{
    const uint8_t *sheet = field_sheet(vm, pc);
    art_text_fit(x, y, vm->names[pc], x + FIELD_MEMBER_SLASH - 2);
    field_level(x + FIELD_MEMBER_SLASH, x + FIELD_MEMBER_RIGHT, y, sheet[18]);
    field_member_line(x, y + pitch, "HP", ct_battle_u16(sheet + 3),
                      field_menu_max_hp(sheet));
    field_member_line(x, y + 2 * pitch, "MP", ct_battle_u16(sheet + 7),
                      ct_battle_u16(sheet + 9));
}

/* A 48x48 portrait at its size on the SNES menu, without its backdrop. Three show at
   once on the first page, which has neither a logo, a hand nor buttons: their colours
   are free, and so are the window ramp's last, which no window's shading reaches. A
   page with one portrait keeps its buttons and hand. */
static void field_portrait(unsigned pc, unsigned slot, int x, int y)
{
    enum { TILE = 8, HALF = 32, HALF_TILES = 16, SIDE_TILES = 8, TILE_WORDS = 16 };
    static const uint8_t bases[PARTY_SEATS] = {128, 160, 96};
    unsigned base = bases[slot];
    memcpy(palette + base + 1, ct_menu_art.portrait_palettes[pc] + 1,
           CT_MENU_PORTRAIT_COLOURS * sizeof(uint16_t));
    palette_dirty = 1;
    for (unsigned i = 0; i < CT_MENU_PORTRAIT_TILES; i++) {
        /* Four OBJs: 32 and 16 pixels wide, first 32 and then 16 high. */
        unsigned lower = i >= HALF_TILES + SIDE_TILES;
        unsigned at = lower ? i - HALF_TILES - SIDE_TILES : i;
        unsigned right = at >= (unsigned)(lower ? SIDE_TILES : HALF_TILES);
        unsigned columns = right ? 2 : 4;
        at -= right ? (lower ? SIDE_TILES : HALF_TILES) : 0;
        art_blit((const uint8_t *)(ct_menu_art.portraits[pc] + i * TILE_WORDS), TILE, TILE,
                 x + (int)(right * HALF + at % columns * TILE),
                 y + (int)(lower * HALF + at / columns * TILE), base, 0);
    }
}

/* A character's element badge (C2:A273 on the SNES status screen), once Spekkio's first
   lesson has told the party of elements (DIV-047). Up to three show at once, each with its own fifteen colours in entries 193-237,
   which the field menu leaves free. */
enum { FIELD_BADGE_PALETTE = 192, FIELD_BADGE_PALETTE_STEP = 15 };

static void field_badge(const EventVm *vm, unsigned pc, unsigned slot, int x, int y)
{
    unsigned badge = pc < 7 ? ct_character_badges[pc] : CT_ELEMENT_BADGE_NONE;
    unsigned base = FIELD_BADGE_PALETTE + slot * FIELD_BADGE_PALETTE_STEP;
    if (badge == CT_ELEMENT_BADGE_NONE || !vm->global[STORY_MAGIC_TAUGHT]) {
        return;
    }
    for (unsigned i = 1; i < 16; i++) {
        palette[base + i] = ct_element_badge_palettes[badge][i];
    }
    palette_dirty = 1;
    art_blit(ct_element_badges[badge], CT_ELEMENT_BADGE_W, CT_ELEMENT_BADGE_H, x, y, base, 0);
}

/* The member's name in gold between the L and R that change the member. */
static void field_member_title(const char *name)
{
    enum { L_X = 144, R_X = 212, CENTER = 187 };

    static const ButtonLabel left = {CT_BUTTON_L, 0}, right = {CT_BUTTON_R, 0};
    int x = art_center(name, CENTER);
    button_place(L_X, FIELD_TITLE_BUTTON_Y, &left, INK);
    button_place(R_X, FIELD_TITLE_BUTTON_Y, &right, INK);
    art_text_colours(x, FIELD_TITLE_Y, name, GOLD, SHADOW);
}

/* An element's picture; a page has the colours for one. */
static void field_element_icon(unsigned element, int x, int y)
{
    platform_copy16(ct_element_icon_palettes[element] + 1, palette + FIELD_BADGE_PALETTE + 1,
                    CT_MENU_ICON_COLOURS - 1);
    palette_dirty = 1;
    art_blit(ct_element_icons[element], CT_MENU_ICON_SIZE, CT_MENU_ICON_SIZE, x, y,
             FIELD_BADGE_PALETTE, 0);
}

static void field_card_value(unsigned line, const char *label, unsigned value)
{
    int y = GEAR_CARD_LINE_Y + (int)line * CARD_LINE_PITCH;
    art_text(CARD_X, y, label);
    number_right(CARD_RIGHT, y, value, INK);
}

static void field_card_pool(int y, const char *label, unsigned value, unsigned maximum)
{
    int slash = CARD_RIGHT - 4 * CT_UI_FONT_ADVANCE;
    art_text(CARD_X, y, label);
    number_right(slash, y, value, INK);
    art_text(slash, y, "/");
    number_right(CARD_RIGHT, y, maximum, INK);
}

/* The DS menus' scroll bar, a dark channel with a light grip, at the right of
   a list with more than `shown` rows. The last page of a paged list may be
   short; its grip rests at the bottom. */
static void scroll_bar(int x, int y, int height, unsigned first, unsigned shown, unsigned count)
{
    enum { BAR_WIDTH = 4, GRIP_LEAST = 8, GRIP_INSET = 1 };

    if (count <= shown) {
        return;
    }
    unsigned last = count - shown;
    int room = height - 2 * GRIP_INSET;
    int grip = room * (int)shown / (int)count;
    grip = grip < GRIP_LEAST ? GRIP_LEAST : grip;
    int top = y + GRIP_INSET + (room - grip) * (int)(first < last ? first : last) / (int)last;
    rect(x, y, BAR_WIDTH, height, SHADOW);
    rect(x + GRIP_INSET, top, BAR_WIDTH - 2 * GRIP_INSET, grip, MUTED);
}

/* The scroll bar of a full-width page. */
static void list_scroll_bar(int y, int height, unsigned first, unsigned shown, unsigned count)
{
    enum { PAGE_BAR_X = 221 };

    scroll_bar(PAGE_BAR_X, y, height, first, shown, count);
}

/* The bar beside a page's rows, the first of them at `y`. */
static void field_list_bar(int y, int pitch, unsigned first, unsigned count)
{
    enum { FIELD_BAR_X = 223 };

    unsigned rows = field_menu_rows(&g_field_menu);
    scroll_bar(FIELD_BAR_X, y - 1, (int)rows * pitch - 2, first, rows, count);
}

/* What the page has to say in place of a description, or null. */
static const char *field_message(void)
{
    static const char *const messages[] = {0,
                                           "No effect. Nothing was spent.",
                                           "Unavailable here.",
                                           "Equipment changed.",
                                           "Party changed.",
                                           "Already selected.",
                                           "Member is locked.",
                                           "Nothing else to equip.",
                                           "Not in the active party.",
                                           "Can't swap out now."};
    return g_field_menu.message < sizeof messages / sizeof *messages
               ? messages[g_field_menu.message]
               : 0;
}

/* The footer of a page with buttons: a message takes their place. */
static void field_footer(const ButtonLabel *items, unsigned count)
{
    const char *message = field_message();
    if (message) {
        field_footer_line(message);
        return;
    }
    buttons_centred(FIELD_FOOTER_BUTTON_Y, items, count);
}

/* The marked entry's description. It is part of the page in menu_cache: letters
   of this size take most of a frame. */
static void field_marked_line(const WorldState *w)
{
    static const ArtWindowBounds lines = {12, 134, 228, 156};

    field_marked.line_stale = 0;
    port_window_region(&ct_equipment_windows[EQUIPMENT_FOOTER_WINDOW], lines, 0);
    if (!field_marked.empty) {
        field_item_line(shop_display_line(w->events.system, field_marked.entry));
    }
}

/* The footer of Items and of a slot's candidates as their page is drawn. */
static void field_list_footer(const WorldState *w)
{
    const char *message = field_message();

    if (message) {
        field_item_line(message);
        return;
    }
    field_marked.page = CT_FIELD_ROOT;
    field_mark(w);
    field_marked_line(w);
}

/* ------------------------------------------------------------- pages -- */

enum { PLACE_LETTERS = 13, PLACE_PITCH = 9 };

/* Copies one line of a place name, broken at a space, and returns what is left of it
   without a dash at the start. */
static const char *field_place_line(const char *name, char line[PLACE_LETTERS + 1])
{
    unsigned length = 0, cut = 0;

    while (name[length] && length < PLACE_LETTERS) {
        if (name[length] == ' ') {
            cut = length;
        }
        ++length;
    }
    if (!name[length] || !cut) {
        cut = length;
    }
    memcpy(line, name, cut);
    line[cut] = 0;
    name += cut;
    while (*name == ' ' || *name == '-') {
        ++name;
    }
    return name;
}

/* Where a location's name has its room, " - " and on, or 0. */
static char *field_place_room(char *name)
{
    for (; *name; ++name) {
        if (name[0] == ' ' && name[1] == '-' && name[2] == ' ') {
            return name;
        }
    }
    return 0;
}

/* The location, on up to two lines of the narrow info window: a room's name ("Site 32 -
   West") gives way to its place's when both do not fit. */
static void field_place(char *name, int x, int y)
{
    char first[PLACE_LETTERS + 1], second[PLACE_LETTERS + 1];
    char *room = field_place_room(name);

    if (room && *field_place_line(field_place_line(name, first), second)) {
        *room = 0;
    }
    (void)field_place_line(field_place_line(name, first), second);
    art_text(x, y, first);
    art_text(x, y + PLACE_PITCH, second);
}

/* Each member gets a full 48-row portrait, as tall as the screen allows:
   commands and the location share the left column. */
static void field_root_page(const WorldState *w)
{
    enum { CHOICES = 8, PORTRAIT_X = 104, MEMBER_X = 156, MEMBER_PITCH = 50 };

    static const char *const choices[CHOICES] = {"Save",   "Settings", "Items", "Equipment",
                                                 "Status", "Techs",    "Party", "Bestiary"};
    const EventVm *vm = &w->events;
    port_windows(ct_field_root_windows, PORT_WINDOW_COUNT(ct_field_root_windows), 0);
    for (int i = 0; i < CHOICES; i++) {
        art_text(FIELD_ROOT_X, FIELD_ROOT_Y + i * FIELD_ROOT_PITCH, choices[i]);
    }
    /* The cursor passes over Save where field_menu_can_save forbids it. */
    if (!field_menu_can_save(w)) {
        file_dim(FIELD_ROOT_X, FIELD_ROOT_Y, 6 * CT_UI_FONT_ADVANCE + 2, 11);
    }
    char line[NAME_LETTER_LINE_BYTES];
    (void)name_letters_expand(vm->names, world_place_name(w), line, NAME_LETTER_LINE_BYTES);
    field_place(line, 10, 111);
    number_right(FIELD_GOLD_G_X, 143, event_gold(vm), INK);
    art_text(FIELD_GOLD_G_X, 143, "G");
    for (unsigned seat = 0; seat < PARTY_SEATS; seat++) {
        unsigned pc = field_seat(vm, seat);
        int y = (int)seat * MEMBER_PITCH;
        if (pc < 7) {
            field_portrait(pc, seat, PORTRAIT_X, 5 + y);
            field_member(vm, pc, MEMBER_X, 6 + y, FIELD_MEMBER_LINE);
            field_badge(vm, pc, seat, MEMBER_X, 6 + FIELD_MEMBER_BADGE + y);
        }
    }
}

/* The column of a name behind its item's picture at `x`. An item without a
   picture starts where the pictures do. */
static int item_name_x(unsigned icon, int x)
{
    enum { FIRST_PICTURE = 0x20, PICTURES = 16, PICTURE_ADVANCE = 9 };

    return icon - FIRST_PICTURE < PICTURES ? x + PICTURE_ADVANCE : x;
}

/* Where a name of the narrow list ends: two pixels before the number beside it. */
static int field_list_name_right(unsigned number)
{
    enum { NUMBER_GAP = 2 };

    return FIELD_LIST_RIGHT - (int)decimal_digits(number) * CT_UI_FONT_ADVANCE - NUMBER_GAP;
}

/* One line of a list page. */
static void field_list_entry(const WorldState *w, unsigned entry, int y)
{
    enum { COUNT_RIGHT = 160, USE_X = 183 };

    const EventVm *vm = &w->events;
    unsigned page = g_field_menu.page;

    if (page == CT_FIELD_ITEMS) {
        unsigned icon = shop_item_icon(entry);
        shop_icon(icon, FIELD_BAG_X, y + icon_centre_dy(icon, MENU_CAP_BOTTOM), INK);
        art_text(item_name_x(icon, FIELD_BAG_X), y, shop_item_name(vm->system, entry));
        number_right(COUNT_RIGHT, y, event_item_count(vm, entry), INK);
        if (field_menu_item_usable(vm, w->scene->id, entry)) {
            art_text(USE_X, y, "Use");
        }
    } else if (page == CT_FIELD_EQUIP_LIST) {
        unsigned owned = event_item_count(vm, entry);
        art_text_fit(FIELD_LIST_X, y, shop_item_name(vm->system, entry),
                     field_list_name_right(owned));
        number_right(FIELD_LIST_RIGHT, y, owned, INK);
    } else {
        unsigned pc = field_menu_character(&g_field_menu, vm);
        unsigned cost = field_menu_list_cost(vm, pc, entry);
        art_text_fit(magic_star(FIELD_LIST_X, y, entry, MENU_CAP_BOTTOM), y,
                     battle_tech_name(vm->system, entry), field_list_name_right(cost));
        field_number(FIELD_LIST_RIGHT, y, cost, TECH_COST);
    }
}

static unsigned field_list_first(void)
{
    unsigned rows = field_menu_rows(&g_field_menu);
    if (g_field_menu.page == CT_FIELD_ITEMS) {
        return g_field_menu.item_first;
    }
    return g_field_menu.cursor / rows * rows;
}

/* The length of field_entries while field_list_step draws from it: building it is slow. */
static unsigned field_entry_count;

static void field_list_row(const WorldState *w, unsigned row, int y)
{
    unsigned entry = field_list_first() + row;

    if (entry < field_entry_count) {
        field_list_entry(w, field_entries[entry], y);
    }
}

/* The rows of the list page in menu_cache, and the state it was drawn for. */
static struct {
    uint32_t revision, key;
    uint8_t page, character, tech_tab, first, unfinished;
} field_shown;

static ListRows field_list_rows(void)
{
    enum { BAG_LEFT = 12, LIST_LEFT = 100, RIGHT = 228 };

    ListRows rows = {&ct_bag_windows[0],
                     BAG_LEFT,
                     RIGHT,
                     FIELD_LIST_Y,
                     FIELD_LIST_PITCH,
                     field_list_row};

    if (g_field_menu.page != CT_FIELD_ITEMS) {
        rows.left = LIST_LEFT;
        rows.window = &ct_equipment_windows[TECH_LIST_WINDOW];
    }
    if (g_field_menu.page == CT_FIELD_TECH) {
        rows.window = &ct_tech_windows[TECH_LIST_WINDOW];
        rows.y = TECH_Y;
        rows.pitch = TECH_PITCH;
    }
    return rows;
}

/* Another page of the list already shown, and nothing else. */
static int field_list_turned(unsigned key)
{
    const CtFieldMenu *m = &g_field_menu;

    return art_cached(field_shown.key) && key != field_shown.key && !m->message &&
           (m->page == CT_FIELD_ITEMS || m->page == CT_FIELD_EQUIP_LIST ||
            m->page == CT_FIELD_TECH) &&
           m->page == field_shown.page && m->character == field_shown.character &&
           m->tech_tab == field_shown.tech_tab && m->revision == field_shown.revision + 1 &&
           field_list_first() != field_shown.first;
}

static void field_list_note(unsigned key)
{
    const CtFieldMenu *m = &g_field_menu;

    field_shown.key = key;
    field_shown.revision = m->revision;
    field_shown.page = m->message ? CT_FIELD_ROOT : m->page;
    field_shown.character = m->character;
    field_shown.tech_tab = m->tech_tab;
    field_shown.first = (uint8_t)field_list_first();
}

static void field_list_step(const WorldState *w)
{
    ListRows rows = field_list_rows();

    if (!field_shown.unfinished) {
        return;
    }
    if (list_stale) {
        field_entry_count = field_list(w);
    }
    if (list_rows_step(&rows, w)) {
        field_shown.unfinished = 0;
        field_list_bar(rows.y, rows.pitch, field_list_first(), field_entry_count);
    }
}

static void field_items_page(const WorldState *w)
{
    unsigned count = field_list(w), first = field_list_first();

    enum { SORT_X = 168 };
    art_blit(ct_wide_buttons[(CT_BUTTON_SELECT - CT_BUTTON_ICONS) * 2], CT_WIDE_BUTTON_W,
             CT_WIDE_BUTTON_H, SORT_X, FIELD_TITLE_BUTTON_Y + BUTTON_WIDE_Y, BUTTON_PAGE_PALETTE, 0);
    art_text(SORT_X + BUTTON_WIDE_ADVANCE, FIELD_TITLE_Y, "Sort");
    port_window(&ct_bag_windows[0], 0);
    port_window(&ct_equipment_windows[EQUIPMENT_FOOTER_WINDOW], 0);
    if (!count) {
        art_text(FIELD_BAG_X, FIELD_LIST_Y, "No items.");
    }
    for (unsigned i = first; i < count && i < first + CT_FIELD_LIST_ROWS; i++) {
        field_list_entry(w, field_entries[i], FIELD_LIST_Y + (int)(i - first) * FIELD_LIST_PITCH);
    }
    field_list_bar(FIELD_LIST_Y, FIELD_LIST_PITCH, first, count);
    field_list_footer(w);
}

/* A gear slot's DS picture: the weapon is the member's own type. */
static const uint8_t *field_gear_icon(unsigned pc, unsigned gear)
{
    static const uint8_t types[GEAR_SLOTS] = {SHOP_TYPE_WEAPON, SHOP_TYPE_ARMOR, SHOP_TYPE_HELM,
                                              SHOP_TYPE_ACCESSORY};
    return gear ? ct_item_tab_icons[types[gear] * 2] : ct_weapon_icons[pc];
}

static void field_gear_picture(unsigned pc, unsigned gear, int x, int y)
{
    art_blit(field_gear_icon(pc, gear), CT_MENU_ICON_SIZE, CT_MENU_ICON_SIZE, x, y,
             BUTTON_PAGE_PALETTE, 0);
}

/* What is worn. The overlay writes the marked piece's description in the
   footer, which stays empty for an empty slot. */
static void field_equip_page(const EventVm *vm, unsigned pc)
{
    const uint8_t *sheet = field_sheet(vm, pc);
    const char *message = field_message();
    CtShopStats stats = shop_stats(sheet);

    port_windows(ct_equipment_windows, PORT_WINDOW_COUNT(ct_equipment_windows), 0);
    field_member_title(vm->names[pc]);
    palette[FIELD_HEADING] = SHOP_UP_COLOUR;
    field_portrait(pc, 0, CARD_PORTRAIT_X, GEAR_PORTRAIT_Y);
    field_badge(vm, pc, 0, CARD_PORTRAIT_X, GEAR_BADGE_Y);
    field_card_value(0, "Attack", stats.attack);
    field_card_value(1, "Defense", stats.defence);
    for (unsigned gear = 0; gear < GEAR_SLOTS; gear++) {
        int y = GEAR_Y + (int)gear * GEAR_PITCH;
        field_gear_picture(pc, gear, GEAR_ICON_X, y + 3);
        art_small_text(GEAR_TEXT_X, y + 2, field_gear_names[gear], FIELD_HEADING);
        if (field_gear_empty(vm, pc, gear)) {
            art_text_colours(GEAR_TEXT_X, y + 12, "--", MUTED, SHADOW);
        } else {
            art_text_fit(GEAR_TEXT_X, y + 12,
                         shop_item_name(vm->system, sheet[field_gear_offsets[gear]]),
                         GEAR_RIGHT);
        }
    }
    if (message) {
        field_item_line(message);
    }
}

/* The candidates for a slot. The card gives way to the stats, whose values
   follow the marker. */
static void field_equip_list_page(const WorldState *w, unsigned pc)
{
    const EventVm *vm = &w->events;
    unsigned count = field_list(w), first = field_list_first();

    port_windows(ct_equipment_windows, PORT_WINDOW_COUNT(ct_equipment_windows), 0);
    field_member_title(vm->names[pc]);
    palette[STAT_DOWN] = SHOP_DOWN_COLOUR;
    palette[STAT_UP] = SHOP_UP_COLOUR;
    for (unsigned i = 0; i < CT_FIELD_STATS; i++) {
        art_text(STATS_X, STATS_Y + (int)i * STATS_PITCH, field_stat_label(i));
    }
    for (unsigned i = first; i < count && i < first + CT_FIELD_LIST_ROWS; i++) {
        field_list_entry(w, field_entries[i], FIELD_LIST_Y + (int)(i - first) * FIELD_LIST_PITCH);
    }
    field_list_bar(FIELD_LIST_Y, FIELD_LIST_PITCH, first, count);
    field_list_footer(w);
}

/* The tabs' names over the list, and its cost column's, dim over an empty list. */
static void field_tech_tabs(int empty)
{
    static const char *const tabs[CT_FIELD_TECH_TABS] = {"Single", "Double", "Triple"};
    int x = TECH_TAB_X;
    for (unsigned tab = 0; tab < CT_FIELD_TECH_TABS; tab++) {
        art_small_text(x, TECH_TAB_Y, tabs[tab], tab == g_field_menu.tech_tab ? GOLD : MUTED);
        x += (int)small_text_width(tabs[tab]) + TECH_TAB_GAP;
    }
    art_small_text(FIELD_LIST_RIGHT - (int)small_text_width("MP"), TECH_TAB_Y, "MP",
                   empty ? MUTED : TECH_COST);
}

static void field_tech_page(const WorldState *w, unsigned pc)
{
    static const ButtonLabel back = {CT_BUTTON_B, "Back"};
    static const char *const none[CT_FIELD_TECH_TABS] = {"No techs yet.", "No double techs.",
                                                         "No triple techs."};
    const CtFieldMenu *m = &g_field_menu;
    const EventVm *vm = &w->events;
    const uint8_t *sheet = field_sheet(vm, pc);
    const char *message = field_message();
    unsigned count = field_list(w), first = field_list_first();

    port_windows(ct_tech_windows, PORT_WINDOW_COUNT(ct_tech_windows), 0);
    field_member_title(vm->names[pc]);
    field_portrait(pc, 0, CARD_PORTRAIT_X, CARD_PORTRAIT_Y);
    field_badge(vm, pc, 0, CARD_PORTRAIT_X, CARD_BADGE_Y);
    if (!m->tech_tab || !count) {
        field_card_pool(CARD_LINE_Y, "HP", ct_battle_u16(sheet + 3), field_menu_max_hp(sheet));
        field_card_pool(CARD_LINE_Y + CARD_LINE_PITCH, "MP", ct_battle_u16(sheet + 7),
                        ct_battle_u16(sheet + 9));
    }
    palette[TECH_COST] = MP_COST_COLOUR;
    field_tech_tabs(!count);
    if (!count) {
        art_text(FIELD_LIST_X, TECH_Y, none[m->tech_tab]);
    }
    for (unsigned i = first; i < count && i < first + CT_FIELD_TECH_ROWS; i++) {
        field_list_entry(w, field_entries[i], TECH_Y + (int)(i - first) * TECH_PITCH);
    }
    field_list_bar(TECH_Y, TECH_PITCH, first, count);
    if (message) {
        field_footer_line(message);
    } else if (!count) {
        buttons_centred(FIELD_FOOTER_BUTTON_Y, &back, 1);
    }
}

/* One active member's card, its colours after the unused first entry: the figure is drawn by the
 * overlay. */
static void field_party_card(const EventVm *vm, unsigned seat)
{
    const CtFieldMenu *m = &g_field_menu;
    unsigned pc = field_seat(vm, seat), base = PARTY_SPRITE_PALETTE + seat * 16;
    unsigned look = pc < 7 ? sprite_lookup[pc] : ct_opening_sprite_count;
    int y = PARTY_Y + (int)seat * PARTY_PITCH;
    int locked = m->page == CT_FIELD_PARTY && field_menu_seat_locked(vm, seat);

    if (look >= ct_opening_sprite_count) {
        return;
    }
    const uint8_t *sheet = field_sheet(vm, pc);
    for (unsigned c = 1; c < 16; c++) {
        unsigned colour = ct_gba_sprites[look].palette[c];
        palette[base + c] = (uint16_t)(locked ? (colour & 0x7BDE) >> 1 : colour);
    }
    palette_dirty = 1;
    art_text(PARTY_TEXT_X, y, vm->names[pc]);
    if (m->page == CT_FIELD_PARTY && m->picked == seat) {
        text(PARTY_TEXT_X, y, vm->names[pc], GOLD);
    }
    field_level(PARTY_RIGHT - 4 * CT_UI_FONT_ADVANCE, PARTY_RIGHT, y, sheet[18]);
    for (unsigned pool = 0; pool < 2; pool++) {
        int row = y + PARTY_LINE * (int)(pool + 1), slash = PARTY_RIGHT - 4 * CT_UI_FONT_ADVANCE;
        art_text(PARTY_TEXT_X, row, pool ? "MP" : "HP");
        number_right(slash, row, ct_battle_u16(sheet + (pool ? 7 : 3)), INK);
        art_text(slash, row, "/");
        number_right(PARTY_RIGHT, row, pool ? ct_battle_u16(sheet + 9) : field_menu_max_hp(sheet),
                     INK);
    }
    if (locked) {
        file_dim(PARTY_TEXT_X, y, PARTY_RIGHT + 2 - PARTY_TEXT_X, 3 * PARTY_LINE);
    }
}

static void field_reserves(const EventVm *vm)
{
    static const uint8_t bases[PARTY_RESERVE_ROWS] = {96, 128, 144, 223};
    unsigned row = 0;
    for (unsigned seat = PARTY_SEATS; seat < PARTY_ROSTER && row < PARTY_RESERVE_ROWS; seat++) {
        unsigned pc = field_seat(vm, seat);
        int y = RESERVE_Y + (int)row * RESERVE_PITCH;
        if (pc >= 7) {
            continue;
        }
        for (unsigned c = 1; c < 16; c++) {
            palette[bases[row] + c] = ct_menu_art.face_palettes[pc][c];
        }
        art_blit(ct_menu_art.faces[pc], 16, 16, RESERVE_FACE_X, y + 5, bases[row], 0);
        art_text(RESERVE_TEXT_X, y + 5, vm->names[pc]);
        if (g_field_menu.picked == seat) {
            text(RESERVE_TEXT_X, y + 5, vm->names[pc], GOLD);
        }
        unsigned level = field_sheet(vm, pc)[18];
        /* Stars alone on the line stand under the name's first letter. */
        int level_width = level >= LEVEL_CAP ? MASTERY_STARS_WIDTH : 5 * CT_UI_FONT_ADVANCE;
        field_level(RESERVE_TEXT_X, RESERVE_TEXT_X + level_width, y + 15, level);
        ++row;
    }
    palette_dirty = 1;
    if (!row) {
        art_text_colours(art_center("No reserves", 180), 77, "No reserves", MUTED, SHADOW);
    }
}

static void field_party_windows(const EventVm *vm)
{
    port_window(&ct_party_active_windows[0], 0);
    port_window(&ct_party_reserve_windows[0], 0);
    for (unsigned seat = 0; seat < PARTY_SEATS; seat++) {
        field_party_card(vm, seat);
    }
}

/* The footer says what to do next, or how the last press ended. */
static void field_formation_page(const EventVm *vm)
{
    enum { NOBODY_PICKED = 255 };
    const char *message = field_message();

    field_party_windows(vm);
    field_reserves(vm);
    if (!message) {
        message = g_field_menu.picked == NOBODY_PICKED ? "Select party member..." : "Replace with?";
    }
    field_footer_line(message);
}

/* Whom an item or a healing tech is for, and what it costs. */
static void field_target_page(const EventVm *vm, unsigned pc)
{
    enum { TEXT_X = 138, NAME_Y = 36, LINE = 14 };

    static const ButtonLabel footer[] = {{CT_BUTTON_A, "Use"}, {CT_BUTTON_B, "Back"}};
    const CtFieldMenu *m = &g_field_menu;
    int item = m->page == CT_FIELD_ITEM_TARGET;
    const char *name = item ? shop_item_name(vm->system, m->selected_item)
                            : battle_tech_name(vm->system, m->selected_tech);

    field_party_windows(vm);
    art_text_fit(TEXT_X, NAME_Y, name, RESERVE_RIGHT);
    if (item) {
        art_text(TEXT_X, NAME_Y + LINE, "Owned");
        number_right(RESERVE_RIGHT, NAME_Y + LINE, event_item_count(vm, m->selected_item), INK);
    } else {
        art_text(TEXT_X, NAME_Y + LINE, "Cost");
        number_right(RESERVE_RIGHT, NAME_Y + LINE, field_menu_tech_cost(vm, pc, m->selected_tech),
                     INK);
        art_text(TEXT_X, NAME_Y + 2 * LINE, "MP");
        number_right(RESERVE_RIGHT, NAME_Y + 2 * LINE, ct_battle_u16(field_sheet(vm, pc) + 7), INK);
    }
    field_footer(footer, BUTTON_COUNT_OF(footer));
}

/* Status: the member over the progress, and the stats beside both. The nine
   rows of the stats set the lines of the page: the name, HP, MP, the count
   of single techs and the critical rate stand on the first five, and the
   progress on the last three. The badge is under the portrait, at its width.
   The windows reach the bottom of the page, which has no footer.
   The largest values are 9,999,999 experience (add24's cap), 51,250 XP to the
   next level (CC:2632) and 1,000 TP to the next tech (CC:26FA), so the widest
   line keeps its label and value apart. */
enum {
    STATUS_ROW_Y = 32,
    STATUS_ROW_PITCH = 14,
    STATUS_LEFT = 16,
    STATUS_MEMBER_X = 72,
    STATUS_MEMBER_RIGHT = STATUS_MEMBER_X + FIELD_MEMBER_RIGHT,
    STATUS_BADGE_Y = STATUS_ROW_Y + 52,
    STATUS_TECHS_ROW = 3,
    STATUS_CRITICAL_ROW = 4,
    STATUS_PROGRESS_ROW = 6,
    STATUS_UNIT_GAP = 3,
    STATUS_STATS_X = 152,
    STATUS_STATS_RIGHT = 224
};

static int status_row(int row)
{
    return STATUS_ROW_Y + row * STATUS_ROW_PITCH;
}

static void status_progress(const uint8_t *sheet)
{
    static const char *const labels[3] = {"Experience", "Next Level", "Next Tech"};
    static const char *const units[3] = {"XP", "XP", "TP"};
    const uint32_t values[3] = {sheet[19] | (uint32_t)sheet[20] << 8 | (uint32_t)sheet[21] << 16,
                                ct_battle_u16(sheet + 43), ct_battle_u16(sheet + 45)};
    for (int i = 0; i < 3; i++) {
        int y = status_row(STATUS_PROGRESS_ROW + i);
        art_text(STATUS_LEFT, y, labels[i]);
        art_text_right(STATUS_MEMBER_RIGHT, y, units[i]);
        number_right(STATUS_MEMBER_RIGHT - 2 * CT_UI_FONT_ADVANCE - STATUS_UNIT_GAP, y, values[i],
                     INK);
    }
}

/* The stats as they are with the gear worn: mint where it raises one, rose
   where it lowers one. */
static void status_stats(const EventVm *vm, unsigned pc)
{
    uint8_t worn[CT_FIELD_STATS], bare[CT_FIELD_STATS];

    palette[STAT_DOWN] = SHOP_DOWN_COLOUR;
    palette[STAT_UP] = SHOP_UP_COLOUR;
    field_menu_preview(vm, pc, 0, worn);
    field_menu_bare_stats(vm, pc, bare);
    for (unsigned i = 0; i < CT_FIELD_STATS; i++) {
        art_text(STATUS_STATS_X, status_row((int)i), field_stat_label(i));
        field_stat_change(STATUS_STATS_RIGHT, status_row((int)i), i, worn[i], bare[i]);
    }
}

static void status_techs(const EventVm *vm, unsigned pc)
{
    uint8_t techs[8];
    int y = status_row(STATUS_TECHS_ROW);

    art_text(STATUS_MEMBER_X, y, "Techs");
    number_right(STATUS_MEMBER_RIGHT, y, field_menu_techs(vm, pc, techs), INK);
}

/* The chance of a critical hit in battle with the gear worn. An accessory can
   double a rate past the whole. */
static void status_critical(const EventVm *vm, unsigned pc)
{
    enum { WHOLE = 100 };
    CtBattleStats stats;
    int y = status_row(STATUS_CRITICAL_ROW);

    battle_stats_pc(field_sheet(vm, pc), &stats);
    art_text(STATUS_MEMBER_X, y, "Crit");
    art_text_right(STATUS_MEMBER_RIGHT, y, "%");
    number_right(STATUS_MEMBER_RIGHT - CT_UI_FONT_ADVANCE, y,
                 stats.critical_rate > WHOLE ? WHOLE : stats.critical_rate, INK);
}

static void field_status_page(const EventVm *vm, unsigned pc)
{
    port_windows(ct_status_windows, PORT_WINDOW_COUNT(ct_status_windows), 0);
    field_member_title(vm->names[pc]);
    field_portrait(pc, 0, STATUS_LEFT, STATUS_ROW_Y);
    field_member(vm, pc, STATUS_MEMBER_X, STATUS_ROW_Y, STATUS_ROW_PITCH);
    status_techs(vm, pc);
    status_critical(vm, pc);
    field_badge(vm, pc, 0, STATUS_LEFT, STATUS_BADGE_Y);
    status_progress(field_sheet(vm, pc));
    status_stats(vm, pc);
}

/* The title, and the windows a page does not draw itself. */
static void field_page_frame(unsigned pc)
{
    static const char *const titles[9] = {"",       "Items", "Use Item", "Equipment", 0,
                                          "Status", "Techs", "Use Tech", "Party"};
    const CtFieldMenu *m = &g_field_menu;

    port_window(&ct_page_windows[0], 0);
    if (m->page != CT_FIELD_ITEMS && m->page != CT_FIELD_EQUIP && m->page != CT_FIELD_EQUIP_LIST &&
        m->page != CT_FIELD_STATUS) {
        port_window(&ct_page_windows[PAGE_FOOTER_WINDOW], 0);
    }
    if (m->page == CT_FIELD_EQUIP_LIST) {
        field_gear_picture(pc, m->gear, FIELD_TITLE_X, 4);
        art_text(FIELD_TITLE_X + 20, FIELD_TITLE_Y, field_gear_names[m->gear]);
    } else {
        art_text(FIELD_TITLE_X, FIELD_TITLE_Y, titles[m->page]);
    }
}

static void field_menu(WorldState *w)
{
    const CtFieldMenu *m = &g_field_menu;
    const EventVm *vm = &w->events;
    unsigned pc = field_menu_character(m, vm);

    unsigned key = ART_FIELD | (m->revision << 12) | (save_revision() << 24);
    int described = m->page == CT_FIELD_ITEMS || m->page == CT_FIELD_EQUIP_LIST;

    if (field_list_turned(key)) {
        art_continue(key);
        list_rows_all_stale(field_menu_rows(m));
        field_list_note(key);
        field_shown.unfinished = 1;
    }
    if (!art_begin(key, field_overlay)) {
        /* A candidate's stats take most of a frame, and so does an item's
           description; the picture follows. */
        if (described && field_mark(w)) {
            field_marked.line_stale = 1;
            bitmap_unfinished = 1;
            return;
        }
        if (described && field_marked.line_stale) {
            field_marked_line(w);
            bitmap_unfinished = 1;
            return;
        }
        field_list_step(w);
        return;
    }
    field_list_note(key);
    field_shown.unfinished = 0;
    palette[FILE_DIM_SHADOW] = FILE_DIM_COLOUR;
    if (m->page == CT_FIELD_ROOT) {
        field_root_page(w);
        return;
    }
    field_page_frame(pc);
    switch (m->page) {
    case CT_FIELD_ITEMS:
        field_items_page(w);
        break;
    case CT_FIELD_EQUIP:
        field_equip_page(vm, pc);
        break;
    case CT_FIELD_EQUIP_LIST:
        field_equip_list_page(w, pc);
        break;
    case CT_FIELD_STATUS:
        field_status_page(vm, pc);
        break;
    case CT_FIELD_TECH:
        field_tech_page(w, pc);
        break;
    case CT_FIELD_PARTY:
        field_formation_page(vm);
        break;
    default:
        field_target_page(vm, pc);
        break;
    }
}
