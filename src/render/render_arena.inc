/* Part of render.c (the Arena of the Ages: the stable, matches and link pages): included there,
 * never compiled alone. */
static const char *const arena_classes[] = {"Smidge", "Initiate", "Veteran", "Master"};
static const char *const arena_elements[] = {"Fire", "Water", "Shadow", "Light"};
/* In the order of CtArenaStat, whose names tell what each does in a match. */
static const char *const arena_stat_names[] = {
    "HP", "Strength", "Speed", "Evasion", "M.Defense", "Accuracy", "Magic", "Stamina", "Trust"};

/* The nine stat rows stand centred in the page's body. */
enum {
    ARENA_ROW_Y = 32,
    ARENA_ROW_HEIGHT = 11,
    ARENA_STAT_X = 136,
    ARENA_LEFT = 18,
    ARENA_RIGHT = 222,
    ARENA_CENTER = 120,
    ARENA_CHOICE_X = 25
};

/* ------------------------------------------------ hardware sprites -- */

/* Monsters over a bitmap page are hardware sprites, so a pose change uploads
   its own pixels and leaves the page alone. Each monster owns two 64x64 tile
   blocks above the second page: one is shown while the other is filled. */
enum {
    ARENA_OBJ_TILES = 0x06010000,
    ARENA_OBJ_FIRST_TILE = 512,
    ARENA_OBJ_TILE_BYTES = 32,
    ARENA_MONSTER_EDGE = 8,
    ARENA_MONSTER_TILES = ARENA_MONSTER_EDGE * ARENA_MONSTER_EDGE,
    ARENA_MARK_EDGE = 2,
    ARENA_MARK_TILES = ARENA_MARK_EDGE * ARENA_MARK_EDGE,
    ARENA_MARK_FRAMES = 2,
    ARENA_MARK_FIRST_TILE = ARENA_OBJ_FIRST_TILE + 4 * ARENA_MONSTER_TILES,
    ARENA_MARK_PALETTE = 2,
    ARENA_HEART_FIRST_TILE = ARENA_MARK_FIRST_TILE +
        CT_ARENA_AILMENTS * ARENA_MARK_FRAMES * ARENA_MARK_TILES,
    ARENA_HEART_SIZES = 2,
    ARENA_HEART_PALETTE = 3,
    ARENA_OBJ_PALETTES = 4,
    ARENA_OBJ_LIMIT = 6,
};

static struct {
    const CtArenaArtFrame *frames[2];
    uint8_t buffer[2];
    uint8_t count, marks_loaded;
} arena_objects;

/* Copy a trimmed picture to the top left of a square of `edge` tiles. */
static __attribute__((optimize("O2"))) void arena_object_upload(const CtArenaArtFrame *frame,
                                                                unsigned tile, unsigned edge)
{
    enum { TILE_WORDS = 8, WORD_BYTES = 4 };

    volatile uint32_t *tiles = (volatile uint32_t *)(ARENA_OBJ_TILES + tile * ARENA_OBJ_TILE_BYTES);
    unsigned stride = frame->width / 2u;
    const uint8_t *row = frame->pixels;
    platform_fill32(0, tiles, edge * edge * TILE_WORDS);
    for (unsigned y = 0; y < frame->height; ++y, row += stride) {
        volatile uint32_t *out = tiles + (y / TILE_WORDS) * edge * TILE_WORDS + y % TILE_WORDS;
        for (unsigned at = 0; at < stride; at += WORD_BYTES, out += TILE_WORDS) {
            uint32_t word = 0;
            unsigned bytes = stride - at < WORD_BYTES ? stride - at : WORD_BYTES;
            for (unsigned byte = 0; byte < bytes; ++byte) {
                word |= (uint32_t)row[at + byte] << (byte * 8);
            }
            *out = word;
        }
    }
}

/* Add a square sprite whose picture's own origin stands at (center, feet). */
static void arena_object_place(const CtArenaArtFrame *frame, int center, int feet, unsigned tile,
                               unsigned edge, unsigned bank, int flip)
{
    enum { FLIP = 0x1000, SIZE_SHIFT = 14, BANK_SHIFT = 12 };

    int last = (int)edge * 8 - 1;
    int x = flip ? center - frame->x - last : center + frame->x;
    unsigned size = edge == ARENA_MONSTER_EDGE ? 3 : 1;
    if (arena_objects.count == ARENA_OBJ_LIMIT) {
        return;
    }
    uint16_t *entry = oam_sorted + 4 * arena_objects.count++;
    entry[0] = (uint16_t)((feet + frame->y) & 255);
    entry[1] = (uint16_t)((x & 511) | (flip ? FLIP : 0) | size << SIZE_SHIFT);
    entry[2] = (uint16_t)(tile | bank << BANK_SHIFT);
}

/* Show a monster's pose in one of the two places, uploading it when it changed. */
static void arena_object_monster(const CtArenaArtFrame *frame, unsigned place, int center, int feet,
                                 int flip)
{
    if (!frame) {
        return;
    }
    if (arena_objects.frames[place] != frame) {
        arena_objects.frames[place] = frame;
        arena_objects.buffer[place] ^= 1;
        arena_object_upload(frame,
                            ARENA_OBJ_FIRST_TILE +
                                (place * 2 + arena_objects.buffer[place]) * ARENA_MONSTER_TILES,
                            ARENA_MONSTER_EDGE);
    }
    arena_object_place(frame, center, feet,
                       ARENA_OBJ_FIRST_TILE +
                           (place * 2 + arena_objects.buffer[place]) * ARENA_MONSTER_TILES,
                       ARENA_MONSTER_EDGE, place, flip);
}

/* Forget the uploaded pictures: another page has used the memory. */
static void arena_objects_reset(void)
{
    arena_objects.frames[0] = arena_objects.frames[1] = 0;
    arena_objects.marks_loaded = 0;
}

static void arena_objects_begin(void)
{
    arena_objects.count = 0;
}

/* Send this frame's sprites and their colours at the coming VBlank. */
static void arena_objects_end(void)
{
    enum { HIDDEN = 0x0200, OAM_WORDS = OAM_LIMIT * 2, PALETTE_WORDS = 8 };

    for (unsigned i = arena_objects.count; i < OAM_LIMIT; ++i) {
        oam_sorted[i * 4] = HIDDEN;
    }
    platform_queue_copy(oam_sorted, (volatile void *)0x07000000u, OAM_WORDS);
    platform_queue_copy(palette + 256, (volatile void *)0x05000200u,
                        ARENA_OBJ_PALETTES * PALETTE_WORDS);
    bitmap_objects = 1;
}

/* A sequence's picture at a time counted from its start; it repeats. */
static const CtArenaArtFrame *arena_art_at(const CtArenaArtSequence *sequence, unsigned tick)
{
    unsigned frame = 0;
    if (!sequence->duration) {
        return 0;
    }
    while (frame + 1 < sequence->count && tick >= sequence->frames[frame].duration) {
        tick -= sequence->frames[frame++].duration;
    }
    return &sequence->frames[frame];
}

/* The stable's monster at rest, or 0 without one. */
static const CtArenaArtFrame *arena_idle_pose(unsigned species, unsigned clock)
{
    const CtArenaArtSequence *sequence = ct_arena_art_monsters[species].sequences;
    if (!sequence) {
        return 0;
    }
    sequence += CT_ARENA_ART_IDLE;
    return sequence->duration ? arena_art_at(sequence, clock % sequence->duration) : 0;
}

/* Where the still origin of a resting monster goes for the box around all its
   poses to be centred on a point. */
static void arena_resting_place(const CtArenaArtSequence *idle, int *x, int *y)
{
    int left = 127, top = 127, right = -128, bottom = -128;
    for (unsigned i = 0; i < idle->count; ++i) {
        const CtArenaArtFrame *pose = &idle->frames[i];
        left = pose->x < left ? pose->x : left;
        top = pose->y < top ? pose->y : top;
        right = pose->x + pose->width > right ? pose->x + pose->width : right;
        bottom = pose->y + pose->height > bottom ? pose->y + pose->height : bottom;
    }
    *x -= (left + right) / 2;
    *y -= (top + bottom) / 2;
}

/* The stable's monster at rest, centred on a point whatever its size. */
static void arena_resting_monster(const uint8_t *system, int center_x, int center_y, unsigned clock)
{
    unsigned species = system[CT_ARENA_SPECIES] % 64;
    const CtArenaArtFrame *pose = arena_idle_pose(species, clock);
    if (!pose || arena_away(system)) {
        return;
    }
    const CtArenaArtMonster *monster = &ct_arena_art_monsters[species];
    arena_resting_place(&monster->sequences[CT_ARENA_ART_IDLE], &center_x, &center_y);
    arena_objects_begin();
    memcpy(palette + 256, monster->palette, 32);
    arena_object_monster(pose, 0, center_x, center_y, 0);
    arena_objects_end();
}

enum { CT_ARENA_ELEMENTS = 4 };

/* The picture of a monster's element. The pictures run the other way from the affinities. */
static unsigned arena_element_picture(const CtArenaSpecies *monster)
{
    return CT_ARENA_ELEMENTS - 1u - monster->affinity;
}

static void arena_element_icon(const CtArenaSpecies *monster, int x, int y)
{
    if (monster->affinity < CT_ARENA_ELEMENTS) {
        field_element_icon(arena_element_picture(monster), x, y);
    }
}

/* ------------------------------------------------------- the stable -- */

/* A signed change, such as +3. No change is a plain 0. */
static char *arena_signed(char *out, int value)
{
    if (value) {
        *out++ = value < 0 ? '-' : '+';
    }
    hud_number(out, (unsigned)(value < 0 ? -value : value));
    return out + strlen(out);
}

/* "Back in 1:23". */
enum {
    ARENA_AWAY_Y = 78,
    ARENA_AWAY_HEIGHT = 11
};

static uint8_t arena_shown_seconds;

static void arena_away_line(unsigned seconds)
{
    char away[16] = "Back in ";
    char *end = away + strlen(away);
    *end++ = (char)('0' + seconds / 60);
    *end++ = ':';
    *end++ = (char)('0' + seconds % 60 / 10);
    *end++ = (char)('0' + seconds % 10);
    *end = 0;
    art_text(ARENA_LEFT, ARENA_AWAY_Y, away);
    arena_shown_seconds = (uint8_t)seconds;
}

/* Count down on the kept page. */
static void arena_away_tick(const uint8_t *system)
{
    enum { LINE_LEFT = 16, LINE_RIGHT = 116 };

    unsigned seconds = arena_training_seconds(system);
    if (g_arena_menu.page != CT_ARENA_OVERVIEW || !arena_away(system) ||
        seconds == arena_shown_seconds) {
        return;
    }
    ArtWindowBounds line = {LINE_LEFT, ARENA_AWAY_Y, LINE_RIGHT, ARENA_AWAY_Y + ARENA_AWAY_HEIGHT};
    port_window_region(&ct_stable_windows[STABLE_MONSTER_WINDOW], line, 0);
    arena_away_line(seconds);
}

static unsigned arena_tier_count(const uint8_t *system)
{
    unsigned tiers = arena_tiers_won(system), won = 0;
    for (unsigned tier = 0; tier < CT_ARENA_TIERS; ++tier) {
        won += (tiers >> tier) & 1;
    }
    return won;
}

/* The countdown of a trip and what shortens it. */
static void arena_trip(const uint8_t *system)
{
    enum { TIP_Y = ARENA_AWAY_Y + 16, LINES = 3 };

    static const char *const tip[LINES] = {"Battles you win", "bring it back", "sooner."};
    arena_away_line(arena_training_seconds(system));
    for (unsigned line = 0; line < LINES; ++line) {
        art_text(ARENA_LEFT, TIP_Y + (int)line * ARENA_ROW_HEIGHT, tip[line]);
    }
}

/* A number followed by a word or two. */
static const char *arena_counted(char *out, unsigned value, const char *after)
{
    hud_number(out, value);
    memcpy(out + strlen(out), after, strlen(after) + 1);
    return out;
}

static void arena_heading(int y, const char *heading)
{
    art_text_colours(ARENA_LEFT, y, heading, FIELD_HEADING, SHADOW);
}

/* A line of text that ends at `right`. */
static void arena_text_right(int right, int y, const char *line, uint8_t ink)
{
    art_text_colours(right - (int)strlen(line) * CT_UI_FONT_ADVANCE, y, line, ink, SHADOW);
}

/* The choice for a trip and its return stand in two windows at the left, eleven or
   twelve letters wide, beside the stats. */
enum { ARENA_TRAINING_STAT_X = 104 };

/* Two lines centred in a left column's upper window. */
enum { ARENA_UPPER_Y = 35 };

/* The first of some lines centred in a left column's lower window. */
static int arena_lower_top(unsigned lines)
{
    enum { MIDDLE = 100, LETTER_HEIGHT = 7 };

    return MIDDLE - ((int)(lines - 1) * ARENA_ROW_HEIGHT + LETTER_HEIGHT) / 2;
}

/* The chance of a larger change, grey when there is none. */
static void arena_chance_line(int y, const char *name, unsigned chance)
{
    enum { CHANCE_RIGHT = 90 };

    char value[8];
    uint8_t ink = chance ? INK : MUTED;
    art_text_colours(ARENA_LEFT, y, name, ink, SHADOW);
    arena_text_right(CHANCE_RIGHT, y, arena_counted(value, chance, "%"), ink);
}

/* The least and the most a stat can change by, or the one value it will. */
static void arena_range(int y, int low, int high)
{
    static const char between[] = " to ";
    char least[8], most[8];
    arena_signed(least, low);
    if (high == low) {
        uint8_t ink = low < 0 ? EXTRAS_ROSE : low > 0 ? EXTRAS_MINT : INK;
        arena_text_right(ARENA_RIGHT, y, least, ink);
        return;
    }
    arena_signed(most, high);
    int between_right = ARENA_RIGHT - (int)strlen(most) * CT_UI_FONT_ADVANCE;
    int least_right = between_right - (int)(sizeof(between) - 1) * CT_UI_FONT_ADVANCE;
    arena_text_right(ARENA_RIGHT, y, most, EXTRAS_MINT);
    arena_text_right(between_right, y, between, INK);
    arena_text_right(least_right, y, least, EXTRAS_ROSE);
}

/* A dash shorter than the font's, so that a space and Middle Ages fit after it. */
static void arena_dash(int x, int y, uint8_t ink)
{
    enum { WIDTH = 3 };

    for (int column = 0; column < WIDTH; ++column) {
        pixel(x + column + 1, y + 1, SHADOW);
    }
    for (int column = 0; column < WIDTH; ++column) {
        pixel(x + column, y, ink);
    }
}

/* The chosen supply and era over the chances they give, beside the changes they make. */
static void arena_forecast_page(const CtArenaMenu *arena, const uint8_t *system)
{
    enum { PITCH = ARENA_ROW_HEIGHT, GAP = 4, DASH_ROW = 3, ERA_X = ARENA_LEFT + 7 };
    enum { SUPPLY_Y = ARENA_UPPER_Y - GAP / 2, ERA_Y = SUPPLY_Y + PITCH + GAP, CHANCE_LINES = 3 };

    CtArenaForecast forecast;
    int y = arena_lower_top(CHANCE_LINES);
    arena_forecast(system, arena->item, arena->era, &forecast);
    extras_colours();
    for (unsigned stat = 0; stat < CT_ARENA_STATS; ++stat) {
        int row_y = ARENA_ROW_Y + (int)stat * ARENA_ROW_HEIGHT;
        art_text(ARENA_TRAINING_STAT_X, row_y, arena_stat_names[stat]);
        arena_range(row_y, forecast.low[stat], forecast.high[stat]);
    }
    art_text(ARENA_LEFT, SUPPLY_Y, ct_arena_supply_names[arena->item]);
    arena_dash(ARENA_LEFT, ERA_Y + DASH_ROW, GOLD);
    art_text_colours(ERA_X, ERA_Y, ct_arena_era_names[arena->era], GOLD, SHADOW);
    arena_heading(y, "Chance of:");
    arena_chance_line(y + PITCH, "Class", forecast.class_chance);
    arena_chance_line(y + 2 * PITCH, "Tech", forecast.tech_chance);
}

/* A prize's name; one the DS alone has keeps its own. */
static const char *arena_reward_name(const uint8_t *system, const CtArenaReward *reward)
{
    if (reward->native_item && settings_get(system, CT_SETTING_SCRIPT)) {
        return shop_item_name(system, reward->native_item);
    }
    return reward->name;
}

/* The item a trip brought back, its two words on two lines. */
static void arena_found_item(const char *name)
{
    enum { PITCH = ARENA_ROW_HEIGHT, LETTERS = 12 };

    char first[LETTERS + 1];
    unsigned length = 0;
    int whole = strlen(name) <= LETTERS;
    int y = arena_lower_top(whole ? 2 : 3);
    arena_heading(y, "It found:");
    if (whole) {
        art_text(ARENA_LEFT, y + PITCH, name);
        return;
    }
    while (length < LETTERS && name[length] != ' ') {
        first[length] = name[length];
        ++length;
    }
    first[length] = 0;
    art_text(ARENA_LEFT, y + PITCH, first);
    art_text(ARENA_LEFT, y + 2 * PITCH, name + length + 1);
}

/* What the last trip changed. */
static void arena_returned_page(const uint8_t *system)
{
    enum { STAT_RIGHT = 192 };

    static const char *const headlines[][2] = {
        [CT_ARENA_OUTCOME_NONE] = {"Training", "went well."},
        [CT_ARENA_OUTCOME_STATS] = {"Training", "went well."},
        [CT_ARENA_OUTCOME_CLASS] = {"It reached", "a new class!"},
        [CT_ARENA_OUTCOME_SPECIES] = {"It changed", "its form!"},
        [CT_ARENA_OUTCOME_TECH] = {"It learned", "a new tech!"},
    };
    static const char *const badly[] = {"Training", "went badly."};
    enum CtArenaOutcome outcome = arena_outcome(system);
    const char *const *headline = headlines[outcome];
    uint8_t ink = EXTRAS_MINT;
    if (outcome <= CT_ARENA_OUTCOME_STATS && arena_trained_badly(system)) {
        headline = badly;
        ink = EXTRAS_ROSE;
    }
    extras_colours();
    art_text_colours(ARENA_LEFT, ARENA_UPPER_Y, headline[0], ink, SHADOW);
    art_text_colours(ARENA_LEFT, ARENA_UPPER_Y + ARENA_ROW_HEIGHT, headline[1], ink, SHADOW);
    if (arena_found(system)) {
        arena_found_item(arena_reward_name(system, arena_found(system)));
    }
    for (unsigned stat = 0; stat < CT_ARENA_STATS; ++stat) {
        int y = ARENA_ROW_Y + (int)stat * ARENA_ROW_HEIGHT;
        int change = arena_trained(system, stat);
        art_text(ARENA_TRAINING_STAT_X, y, arena_stat_names[stat]);
        number_right(STAT_RIGHT, y, arena_stat(system, stat), INK);
        if (change) {
            char text_change[8];
            arena_signed(text_change, change);
            arena_text_right(ARENA_RIGHT, y, text_change, change > 0 ? GOLD : EXTRAS_ROSE);
        }
    }
}

/* The title bar: the monster, its class and its element. */
static void arena_header(const uint8_t *system)
{
    const CtArenaSpecies *monster = arena_species(system);
    art_text_colours(ARENA_LEFT, FIELD_TITLE_Y, monster->name ? monster->name : "Stable",
                     monster->name ? GOLD : INK, SHADOW);
    if (monster->name) {
        enum {
            ICON_X = ARENA_RIGHT - CT_MENU_ICON_SIZE,
            ICON_Y = FIELD_TITLE_BUTTON_Y - 1,
            CLASS_RIGHT = ICON_X - 4
        };

        art_text_right(CLASS_RIGHT, FIELD_TITLE_Y, arena_classes[arena_class(system)]);
        arena_element_icon(monster, ICON_X, ICON_Y);
    }
}

static unsigned arena_rest_clock;

/* The row of a page's first choice. Releasing asks its question above them. */
static int arena_first_choice(unsigned page)
{
    if (page == CT_ARENA_OVERVIEW) {
        return ARENA_UPPER_Y;
    }
    return page == CT_ARENA_RELEASE ? ARENA_ROW_Y + 2 * ARENA_ROW_HEIGHT : ARENA_ROW_Y;
}

/* The parts of a page that move: its marker, its monster and its buttons. */
static void arena_overlay(const WorldState *w)
{
    enum { STABLE_X = 68, RETURNED_X = 52, MONSTER_Y = 100 };

    if (g_arena_menu.page == CT_ARENA_OVERVIEW) {
        arena_resting_monster(w->events.system, STABLE_X, MONSTER_Y, arena_rest_clock++);
    } else if (g_arena_menu.page == CT_ARENA_RETURNED && !arena_found(w->events.system)) {
        arena_resting_monster(w->events.system, RETURNED_X, MONSTER_Y, arena_rest_clock++);
    }
    if (g_arena_menu.page != CT_ARENA_RETURNED && g_arena_menu.page != CT_ARENA_RECORD &&
        g_arena_menu.page != CT_ARENA_CONFIRM &&
        arena_menu_has_choice(w->events.system, w->events.global[STORY_CHAPTER])) {
        int y = arena_first_choice(g_arena_menu.page);
        art_marker(ARENA_CHOICE_X,
                   y + (g_arena_menu.cursor - g_arena_menu.scroll) * ARENA_ROW_HEIGHT);
    }
    buttons_overlay(w);
}

/* A choice's name, grey when it cannot be made now. */
static void arena_choice(int y, const char *name, int available)
{
    art_text_colours(ARENA_CHOICE_X, y, name, available ? INK : MUTED, SHADOW);
}

/* The actions over the monster at the left, each in a window, and the stats at the right. */
static void arena_overview_page(const uint8_t *system)
{
    static const char *const actions[] = {"Train Monster", "Release Monster"};
    static const uint8_t inks[] = {EXTRAS_MINT, EXTRAS_ROSE};
    int absent = !arena_menu_has_choice(system, 0);
    extras_colours();
    for (unsigned row = 0; row < sizeof(actions) / sizeof(actions[0]); ++row) {
        /* An absent monster can neither train nor leave. */
        art_text_colours(ARENA_CHOICE_X, ARENA_UPPER_Y + (int)row * ARENA_ROW_HEIGHT, actions[row],
                         absent ? MUTED : inks[row], SHADOW);
    }
    for (unsigned stat = 0; stat < CT_ARENA_STATS; ++stat) {
        art_text(ARENA_STAT_X, ARENA_ROW_Y + (int)stat * ARENA_ROW_HEIGHT, arena_stat_names[stat]);
        number_right(ARENA_RIGHT, ARENA_ROW_Y + (int)stat * ARENA_ROW_HEIGHT,
                     arena_stat(system, stat), INK);
    }
    if (arena_away(system)) {
        arena_trip(system);
    }
}

/* One line of the record: its name at the left, its value at the right, in one colour. */
static void arena_record_line(unsigned row, const char *name, uint8_t ink, const char *value)
{
    int y = ARENA_ROW_Y + (int)row * ARENA_ROW_HEIGHT;
    art_text_colours(ARENA_LEFT, y, name, ink, SHADOW);
    arena_text_right(ARENA_RIGHT, y, value, ink);
}

/* The stable's matches, what the next class needs, and the monster's techs. */
static void arena_record_page(const uint8_t *system)
{
    enum { WINS, LOSSES, TIERS, NEXT_CLASS, TECH_HEADING = 5, FIRST_TECH, TECHS = 3 };
    /* An empty slot is darker than a choice that cannot be made now. */
    enum { EMPTY_SLOT = EXTRAS_WATER + 1, EMPTY_SLOT_COLOUR = 0x39CE };

    char value[20];
    unsigned won = arena_tier_count(system), bouts = arena_bouts_to_class(system);
    extras_colours();
    palette[EMPTY_SLOT] = EMPTY_SLOT_COLOUR;
    arena_record_line(WINS, "Wins", EXTRAS_MINT, arena_counted(value, arena_wins(system), ""));
    arena_record_line(LOSSES, "Losses", EXTRAS_ROSE,
                      arena_counted(value, arena_losses(system), ""));
    arena_record_line(TIERS, "Tiers won", INK,
                      won == CT_ARENA_TIERS ? "Arena Champion"
                                            : arena_counted(value, won, " of 6"));
    arena_record_line(NEXT_CLASS, "Next class", INK,
                      bouts ? arena_counted(value, bouts, bouts == 1 ? " match" : " matches")
                      : arena_class(system) < CT_ARENA_CLASSES - 1 ? "Through training"
                                                                   : "None");
    art_text_colours(ARENA_LEFT, ARENA_ROW_Y + TECH_HEADING * ARENA_ROW_HEIGHT, "Techs",
                     EXTRAS_LAVENDER, SHADOW);
    for (unsigned slot = 0; slot < TECHS; ++slot) {
        unsigned tech = arena_tech(system, slot);
        art_text_colours(ARENA_CHOICE_X, ARENA_ROW_Y + (int)(FIRST_TECH + slot) * ARENA_ROW_HEIGHT,
                         tech ? arena_elements[ct_arena_tech_elements[tech] & 3] : "--",
                         tech ? INK : EMPTY_SLOT, SHADOW);
    }
}

/* What the marked supply or era does, below the page's list. */
enum {
    ARENA_GUIDANCE_LINES = 2,
    ARENA_GUIDANCE_Y = ARENA_ROW_Y + 7 * ARENA_ROW_HEIGHT,
    ARENA_NO_GUIDANCE = 0xFF
};

static uint8_t arena_shown_guidance;

static void arena_guidance(const uint8_t *system, unsigned chapter)
{
    enum {
        LETTERS = (ARENA_RIGHT - ARENA_LEFT) / CT_UI_FONT_ADVANCE,
        TOP = ARENA_GUIDANCE_Y - CT_UI_FONT_ABOVE,
        BOTTOM = ARENA_GUIDANCE_Y + (ARENA_GUIDANCE_LINES - 1) * ARENA_ROW_HEIGHT +
                 CT_UI_FONT_BELOW + 1
    };

    unsigned cursor = g_arena_menu.cursor;
    const char *words = 0;
    int y = ARENA_GUIDANCE_Y;
    if (cursor == arena_shown_guidance) {
        return;
    }
    if (g_arena_menu.page == CT_ARENA_ITEM && cursor < CT_ARENA_SUPPLY_COUNT &&
        arena_menu_has_choice(system, chapter)) {
        words = ct_arena_training_item_lines[cursor];
    } else if (g_arena_menu.page == CT_ARENA_ERA && cursor < CT_ARENA_ERAS &&
               (arena_eras(system, chapter) & (1u << cursor))) {
        /* One line, at the foot of the window. */
        words = ct_arena_training_era_lines[cursor];
        y += (ARENA_GUIDANCE_LINES - 1) * ARENA_ROW_HEIGHT;
    }
    ArtWindowBounds shown = {ARENA_LEFT, TOP, ARENA_RIGHT + 1, BOTTOM};
    port_window_region(&ct_page_windows[1], shown, 0);
    while (words && *words) {
        char line[LETTERS + 1];
        unsigned length = 0;
        while (*words && *words != '\n' && length < LETTERS) {
            line[length++] = *words++;
        }
        line[length] = 0;
        words += *words == '\n';
        art_text(ARENA_LEFT, y, line);
        y += ARENA_ROW_HEIGHT;
    }
    arena_shown_guidance = (uint8_t)cursor;
}

/* The supply list as it stands in menu_cache. */
static struct {
    uint8_t scroll, unfinished;
} arena_supplies;

static void arena_supply_row(const WorldState *world, unsigned row, int y)
{
    enum { COUNT_X = 165 };

    unsigned item = arena_supplies.scroll + row;
    unsigned held = world->events.system[CT_ARENA_SUPPLIES + item];
    arena_choice(y, ct_arena_supply_names[item], held != 0);
    number(COUNT_X, y, held, held ? INK : MUTED);
}

static void arena_supply_bar(void)
{
    list_scroll_bar(ARENA_ROW_Y - 1, CT_ARENA_SUPPLY_ROWS * ARENA_ROW_HEIGHT - 2,
                    arena_supplies.scroll, CT_ARENA_SUPPLY_ROWS, CT_ARENA_SUPPLY_COUNT);
}

static void arena_supply_page(const WorldState *world)
{
    arena_supplies.scroll = g_arena_menu.scroll;
    arena_supplies.unfinished = 0;
    for (unsigned row = 0; row < CT_ARENA_SUPPLY_ROWS; ++row) {
        arena_supply_row(world, row, ARENA_ROW_Y + (int)row * ARENA_ROW_HEIGHT);
    }
    arena_supply_bar();
}

/* Follow the marker with the list and its description, a few rows a frame. */
static void arena_supply_step(const WorldState *world)
{
    enum { LEFT = 16, RIGHT = 216 };

    static const ListRows rows = {
        &ct_page_windows[1], LEFT, RIGHT, ARENA_ROW_Y, ARENA_ROW_HEIGHT, arena_supply_row,
    };
    if (arena_supplies.scroll != g_arena_menu.scroll) {
        arena_supplies.scroll = g_arena_menu.scroll;
        arena_supplies.unfinished = 1;
        list_rows_all_stale(CT_ARENA_SUPPLY_ROWS);
    }
    if (arena_supplies.unfinished) {
        if (!list_rows_step(&rows, world)) {
            return;
        }
        arena_supplies.unfinished = 0;
        arena_supply_bar();
    }
    arena_guidance(world->events.system, 0);
}

static void arena_era_page(const uint8_t *system, unsigned chapter)
{
    enum { NOTE_X = 123 };

    unsigned mask = arena_eras(system, chapter);
    for (unsigned era = 0; era < CT_ARENA_ERAS; ++era) {
        int y = ARENA_ROW_Y + (int)era * ARENA_ROW_HEIGHT;
        int open = (mask & (1u << era)) != 0;
        arena_choice(y, ct_arena_era_names[era], open);
        if (!open) {
            art_text_colours(NOTE_X, y, "Unavailable", MUTED, SHADOW);
        }
    }
}

static void arena_release_page(void)
{
    int y = arena_first_choice(CT_ARENA_RELEASE);
    art_text_colours(ARENA_LEFT, ARENA_ROW_Y, "Release this monster?", GOLD, SHADOW);
    art_text(ARENA_CHOICE_X, y, "Yes");
    art_text(ARENA_CHOICE_X, y + ARENA_ROW_HEIGHT, "No");
}

/* The windows of a page: the title and the buttons, and what the page needs between them. */
static void arena_page_windows(unsigned page)
{
    if (page != CT_ARENA_OVERVIEW && page != CT_ARENA_CONFIRM && page != CT_ARENA_RETURNED) {
        port_windows(ct_page_windows, PORT_WINDOW_COUNT(ct_page_windows), 0);
        return;
    }
    port_window(&ct_page_windows[PAGE_TITLE_WINDOW], 0);
    if (page == CT_ARENA_OVERVIEW) {
        port_windows(ct_stable_windows, PORT_WINDOW_COUNT(ct_stable_windows), 0);
        port_window(&ct_party_reserve_windows[0], 0);
    } else {
        port_windows(ct_training_windows, PORT_WINDOW_COUNT(ct_training_windows), 0);
        port_window(&ct_tech_windows[TECH_LIST_WINDOW], 0);
    }
    port_window(&ct_page_windows[PAGE_FOOTER_WINDOW], 0);
}

static __attribute__((noinline)) void arena_screen(WorldState *world)
{
    static const ButtonLabel choose[] = {{CT_BUTTON_A, "Choose"}, {CT_BUTTON_B, "Back"}};
    static const ButtonLabel stable[] = {
        {CT_BUTTON_A, "Choose"}, {CT_BUTTON_SELECT, "Record"}, {CT_BUTTON_B, "Back"}};
    static const ButtonLabel back = {CT_BUTTON_B, "Back"};
    static const ButtonLabel train[] = {{CT_BUTTON_A, "Train"}, {CT_BUTTON_B, "Back"}};
    static const ButtonLabel next = {CT_BUTTON_A, "Continue"};

    enum { ARENA_ART_KEY = 0xC00, PAGE_SHIFT = 12 };

    const CtArenaMenu *arena = &g_arena_menu;
    const uint8_t *system = world->events.system;
    /* The marker is not in the kept picture, so moving it draws nothing else. */
    if (!art_begin(ARENA_ART_KEY | (unsigned)arena->page << PAGE_SHIFT, arena_overlay)) {
        arena_away_tick(system);
        if (arena->page == CT_ARENA_ITEM) {
            arena_supply_step(world);
        } else if (arena->page == CT_ARENA_ERA) {
            arena_guidance(system, world->events.global[STORY_CHAPTER]);
        }
        return;
    }
    palette[FIELD_HEADING] = SHOP_UP_COLOUR;
    arena_page_windows(arena->page);
    arena_objects_reset();
    arena_shown_guidance = ARENA_NO_GUIDANCE;
    arena_header(system);
    switch (arena->page) {
    case CT_ARENA_OVERVIEW:
        arena_overview_page(system);
        if (arena_away(system)) {
            buttons_centred(FIELD_FOOTER_BUTTON_Y, &back, 1);
        } else {
            buttons_centred(FIELD_FOOTER_BUTTON_Y, stable, BUTTON_COUNT_OF(stable));
        }
        return;
    case CT_ARENA_RECORD:
        arena_record_page(system);
        buttons_centred(FIELD_FOOTER_BUTTON_Y, &back, 1);
        return;
    case CT_ARENA_ITEM:
        arena_supply_page(world);
        arena_guidance(system, 0);
        break;
    case CT_ARENA_ERA:
        arena_era_page(system, world->events.global[STORY_CHAPTER]);
        arena_guidance(system, world->events.global[STORY_CHAPTER]);
        break;
    case CT_ARENA_RETURNED:
        arena_returned_page(system);
        buttons_centred(FIELD_FOOTER_BUTTON_Y, &next, 1);
        return;
    case CT_ARENA_CONFIRM:
        arena_forecast_page(arena, system);
        buttons_centred(FIELD_FOOTER_BUTTON_Y, train, BUTTON_COUNT_OF(train));
        return;
    default:
        arena_release_page();
        break;
    }
    buttons_centred(FIELD_FOOTER_BUTTON_Y, choose, BUTTON_COUNT_OF(choose));
}

/* ----------------------------------------------------- the matches -- */

enum {
    ARENA_BRIDGE_INK = ART_OBJ + 16,
    ARENA_LEFT_CENTER = 55,
    ARENA_RIGHT_CENTER = 185,
    ARENA_FEET = 93,
    ARENA_PANEL_X = 0,
    ARENA_PANEL_PITCH = 120,
    ARENA_PANEL_Y = 128,
    ARENA_PANEL_WIDTH = 120,
    ARENA_PANEL_HEIGHT = 32,
    ARENA_GAUGE_WIDTH = CT_ARENA_GAUGE_WIDTH,
    ARENA_GAUGE_INSET = (ARENA_PANEL_WIDTH - ARENA_GAUGE_WIDTH) / 2,
    ARENA_GAUGE_Y = 25,
    /* The rows a gauge and its mark take in a panel. */
    ARENA_GAUGE_TOP = ARENA_GAUGE_Y - 1,
    ARENA_GAUGE_ROWS = 6,
    ARENA_GAUGE_READY = ARENA_GAUGE_WIDTH + 1,
    ARENA_TAG_Y = ARENA_PANEL_Y - HUD_MESSAGE_HEIGHT,
    ARENA_HUD_INK = ARENA_BRIDGE_INK + CT_ARENA_BRIDGE_COLORS,
    /* The mark's colour follows the timing of the press. A match has no ready
       rim, so that rim's shade is free for it. */
    ARENA_MARK_INK = ARENA_HUD_INK + HUD_ACTIVE_SHADE,
};

/* What the page shows now. Only one changed part is drawn in a frame, so no
   frame outlasts a refresh; the gauges and the monsters move in every one. */
static struct {
    uint32_t message, tags, panels[2], items;
    uint8_t gauges[2], marks[2];
    uint8_t cursor, items_open, ready;
    uint8_t floor_shown; /* the bridge is back as the item window closes */
} arena_shown;

/* A value standing for a line of text; no line gives 0. */
static uint32_t arena_text_key(const char *line)
{
    uint32_t key = 0;
    while (line && *line) {
        key = key * 31u + (unsigned char)*line++;
    }
    return key;
}

static unsigned arena_gauge_display(const CtArenaMatch *match, unsigned side)
{
    enum { READY_DISPLAY_FRAMES = 8 };

    const CtArenaFighter *fighter = &match->fighters[side];
    if (!fighter->hp || !fighter->charge_limit) {
        return 0;
    }
    /* Charge resets as the action starts. Keep the ready signal visible
       during the opening frames of the action animation. */
    if (fighter->charge > fighter->charge_limit ||
        (match->phase == CT_ARENA_MATCH_ACTION && match->actor == side &&
         match->pause > CT_ARENA_ACTION_FRAMES - READY_DISPLAY_FRAMES)) {
        return ARENA_GAUGE_READY;
    }
    return arena_match_gauge_fill(fighter);
}

/* The home side's cheer in its current turn, counting one still on its way. */
static unsigned arena_shown_cheer(const CtArenaMatch *match, unsigned side)
{
    unsigned cheer = match->fighters[side].cheer;
    if (match->phase != CT_ARENA_MATCH_CHARGING && match->phase != CT_ARENA_MATCH_ACTION) {
        return CT_ARENA_CHEER_NONE;
    }
    return match->wireless && !cheer ? arena_wireless_pending_cheer() : cheer;
}

/* Where the home gauge's mark starts, or 0 without one. After a press it stays,
   lit, until that turn is over. */
static unsigned arena_mark_place(const CtArenaMatch *match, unsigned side)
{
    int marked = match->phase == CT_ARENA_MATCH_READY || arena_match_can_cheer(side) ||
                 arena_shown_cheer(match, side) != CT_ARENA_CHEER_NONE;
    return marked ? arena_match_mark_start(&match->fighters[side]) : 0;
}

/* White until a press, then green in the mark, yellow close to it, red elsewhere. */
static void arena_mark_colour(const CtArenaMatch *match, unsigned side)
{
    enum { WHITE = 0x7FFF, GREEN = 0x1FE4, YELLOW = 0x0FFF, RED = 0x14DF };

    unsigned cheer = arena_shown_cheer(match, side);
    uint16_t colour = cheer == CT_ARENA_CHEER_NONE   ? WHITE
                      : cheer == CT_ARENA_CHEER_GOOD ? GREEN
                      : match->close_cheer           ? YELLOW
                                                     : RED;
    if (palette[ARENA_MARK_INK] != colour) {
        palette[ARENA_MARK_INK] = colour;
        palette_dirty = 1;
    }
}

static void arena_message_join(char *out, const char *first, const char *second, const char *third)
{
    unsigned first_length = (unsigned)strlen(first);
    memcpy(out, first, first_length);
    out += first_length;
    *out++ = ' ';
    unsigned second_length = (unsigned)strlen(second);
    memcpy(out, second, second_length);
    out += second_length;
    if (third) {
        *out++ = ' ';
        unsigned third_length = (unsigned)strlen(third);
        memcpy(out, third, third_length);
        out += third_length;
    }
    *out = 0;
}

/* Whether a side's good cheer shows. The rival's does as it takes effect, not before. */
static int arena_good_cheer_shown(const CtArenaMatch *match, unsigned side, unsigned home)
{
    if (side != home) {
        return match->fighters[side].cheer == CT_ARENA_CHEER_GOOD &&
               match->phase == CT_ARENA_MATCH_ACTION && match->actor == side;
    }
    return arena_shown_cheer(match, side) == CT_ARENA_CHEER_GOOD;
}

/* What the tag above a panel says, or 0 while there is nothing to say. */
static const char *arena_cheer_tag(const CtArenaMatch *match, unsigned side, unsigned home,
                                   char out[32])
{
    const CtArenaFighter *fighter = &match->fighters[side];
    if (side != home) {
        return arena_good_cheer_shown(match, side, home) ? "Good cheer!" : 0;
    }
    if (match->phase == CT_ARENA_MATCH_READY || match->phase == CT_ARENA_MATCH_RESULT) {
        return 0;
    }
    unsigned cheer = arena_shown_cheer(match, side);
    if (cheer != CT_ARENA_CHEER_NONE) {
        return cheer == CT_ARENA_CHEER_GOOD ? "Good cheer!"
               : match->close_cheer         ? "Close!"
                                            : "Miss!";
    }
    /* The readied item belongs beside the choice of the turn to cheer. */
    unsigned item = match->wireless ? arena_wireless_queued_item() : fighter->command;
    const char *name = item < CT_ARENA_SUPPLY_COUNT ? ct_arena_supply_names[item] : 0;
    if (arena_match_can_cheer(side)) {
        memcpy(out, "A: Cheer (3)", 13);
        out[10] = (char)('0' + fighter->cheers);
        if (name) {
            memcpy(out + 12, " - ", 3);
            memcpy(out + 15, name, strlen(name) + 1);
        }
        return out;
    }
    if (name) {
        arena_message_join(out, "Ready:", name, 0);
        return out;
    }
    return 0;
}

/* Boxes are drawn on the battle HUD's canvas, which battle entry rebuilds,
   then copied to the page. The two panels keep the canvas's first rows. */
typedef struct ArenaCanvas {
    volatile uint32_t *canvas;
    int x, y;
    unsigned ink;
    uint8_t surface;
} ArenaCanvas;

static ArenaCanvas arena_canvas_begin(void)
{
    ArenaCanvas previous = {canvas, window_x, window_y, window_ink, surface_window};
    canvas = hud_background;
    window_x = window_y = 0;
    window_ink = TEXT_BODY;
    surface_window = 1;
    return previous;
}

static void arena_canvas_end(ArenaCanvas previous)
{
    canvas = previous.canvas;
    window_x = previous.x;
    window_y = previous.y;
    window_ink = previous.ink;
    surface_window = previous.surface;
}

static inline __attribute__((always_inline)) uint32_t arena_hud_pixels(uint32_t nibbles,
                                                                       uint32_t underneath)
{
    uint32_t spaced = (nibbles | nibbles << 8) & 0x00ff00ffu;
    spaced = (spaced | spaced << 4) & 0x0f0f0f0fu;
    uint32_t high = (spaced + 0x7f7f7f7fu) & 0x80808080u;
    uint32_t mask = high | (high - (high >> 7));
    return (underneath & ~mask) | ((spaced + ARENA_HUD_INK * 0x01010101u) & mask);
}

/* Copy whole tile columns of the canvas; its empty pixels show the page. */
static __attribute__((optimize("O2"))) void arena_hud_blit(unsigned source_x, unsigned source_y,
                                                           unsigned x, unsigned y, unsigned width,
                                                           unsigned height)
{
    for (unsigned column = 0; column < width / 8; ++column) {
        unsigned tile = source_x / 8 + column;
        const volatile uint32_t *source = hud_background + (tile / 8) * 512 + (tile % 8) * 8;
        uint32_t *out = (uint32_t *)(framebuffer + y * WINDOW_BITMAP_WIDTH + x) + column * 2;
        for (unsigned line = source_y; line < source_y + height;
             ++line, out += WINDOW_BITMAP_WORDS) {
            uint32_t pixels = source[(line / 8) * 64 + line % 8];
            out[0] = arena_hud_pixels(pixels & 0xffffu, out[0]);
            out[1] = arena_hud_pixels(pixels >> 16, out[1]);
        }
    }
}

/* Show the bridge again where a box was. */
static void arena_backdrop(unsigned top, unsigned bottom)
{
    platform_copy32(ct_arena_bridge + top * WINDOW_BITMAP_WIDTH,
                    framebuffer + top * WINDOW_BITMAP_WIDTH, (bottom - top) * WINDOW_BITMAP_WORDS);
}

/* Copy a panel's box from the canvas and write its name. */
static void arena_panel_show(unsigned species, unsigned position)
{
    enum { PANEL_NAME_Y = ARENA_PANEL_Y + 4 };

    int x = ARENA_PANEL_X + (int)position * ARENA_PANEL_PITCH;
    const char *name = ct_arena_species[species].name;
    arena_hud_blit((unsigned)x, 0, (unsigned)x, ARENA_PANEL_Y, ARENA_PANEL_WIDTH,
                   ARENA_PANEL_HEIGHT);
    name = name ? name : "Opponent";
    art_text(art_center(name, x + ARENA_PANEL_WIDTH / 2), PANEL_NAME_Y, name);
}

/* A panel's box, name and empty gauge. */
static void arena_panel(unsigned species, unsigned position)
{
    int x = ARENA_PANEL_X + (int)position * ARENA_PANEL_PITCH;
    ArenaCanvas previous = arena_canvas_begin();
    hud_box(x, 0, ARENA_PANEL_WIDTH, ARENA_PANEL_HEIGHT, HUD_RIM);
    hud_gauge_frame(x + ARENA_GAUGE_INSET, ARENA_GAUGE_Y, ARENA_GAUGE_WIDTH);
    arena_canvas_end(previous);
    arena_panel_show(species, position);
}

static void arena_panel_health(const CtArenaFighter *fighter, unsigned position)
{
    enum {
        HP_ROW = 14,
        HP_Y = ARENA_PANEL_Y + HP_ROW,
        HP_ROWS = CT_UI_FONT_BELOW,
        LEAST_X = 16,
        WIDTH = 88
    };

    int x = ARENA_PANEL_X + (int)position * ARENA_PANEL_PITCH;
    if (!fighter->species) {
        return;
    }
    arena_hud_blit((unsigned)x + LEAST_X, HP_ROW, (unsigned)x + LEAST_X, HP_Y, WIDTH, HP_ROWS);
    char hp_line[24] = "HP ";
    hud_number(hp_line + 3, fighter->hp);
    char *next = hp_line + strlen(hp_line);
    *next++ = ' ';
    *next++ = '/';
    *next++ = ' ';
    hud_number(next, fighter->stats[CT_ARENA_HP]);
    x = art_center(hp_line, x + ARENA_PANEL_WIDTH / 2);
    unsigned ink = !fighter->hp                                      ? MUTED
                   : fighter->hp * 4u <= fighter->stats[CT_ARENA_HP] ? GOLD
                                                                     : INK;
    art_text_colours(x, HP_Y, hp_line, (uint8_t)ink, SHADOW);
}

/* The posts and rails around the part of the gauge where a cheer works. */
static void arena_cheer_mark(int gauge_x, unsigned start)
{
    enum {
        TOP = ARENA_PANEL_Y + ARENA_GAUGE_TOP,
        INNER_ROWS = ARENA_GAUGE_ROWS - 2,
        WIDTH = CT_ARENA_CHEER_WIDTH + 2
    };

    int left = gauge_x + (int)start - 1;
    rect(left, TOP, WIDTH, 1, ARENA_MARK_INK);
    rect(left, TOP + 1, 1, INNER_ROWS, ARENA_MARK_INK);
    rect(left + WIDTH - 1, TOP + 1, 1, INNER_ROWS, ARENA_MARK_INK);
    rect(left, TOP + 1 + INNER_ROWS, WIDTH, 1, ARENA_MARK_INK);
}

/* A gauge's fill, and the mark when mark_start is not 0. */
static void arena_gauge(unsigned position, unsigned fill, unsigned mark_start)
{
    int x = ARENA_PANEL_X + (int)position * ARENA_PANEL_PITCH;
    int gauge_x = x + ARENA_GAUGE_INSET;
    arena_hud_blit((unsigned)x, ARENA_GAUGE_TOP, (unsigned)x, ARENA_PANEL_Y + ARENA_GAUGE_TOP,
                   ARENA_PANEL_WIDTH, ARENA_GAUGE_ROWS);
    if (fill == ARENA_GAUGE_READY) {
        rect(gauge_x, ARENA_PANEL_Y + ARENA_GAUGE_Y + 1, ARENA_GAUGE_WIDTH, 2,
             ARENA_HUD_INK + HUD_READY);
    } else if (fill) {
        rect(gauge_x, ARENA_PANEL_Y + ARENA_GAUGE_Y + 1, (int)fill, 1,
             ARENA_HUD_INK + HUD_GAUGE_LIGHT);
        rect(gauge_x, ARENA_PANEL_Y + ARENA_GAUGE_Y + 2, (int)fill, 1, ARENA_HUD_INK + HUD_GAUGE);
    }
    if (mark_start) {
        arena_cheer_mark(gauge_x, mark_start);
    }
}

/* The small boxes just above the panels, clear of the monsters' feet. */
static void arena_tags(const char *const tags[2])
{
    enum { CANVAS_Y = HUD_POPUP_Y, PADDING = 12, LETTER_TOP = 5 };

    arena_backdrop(ARENA_TAG_Y, ARENA_PANEL_Y);
    for (unsigned position = 0; position < 2; ++position) {
        if (!tags[position]) {
            continue;
        }
        unsigned text_width = small_text_width(tags[position]);
        int width = hud_round8(text_width + PADDING);
        int left = (int)position * ARENA_PANEL_PITCH;
        int room = position || width <= ARENA_PANEL_WIDTH ? ARENA_PANEL_WIDTH : WINDOW_BITMAP_WIDTH;
        int x = left + ((room - width) / 2 & ~3);
        ArenaCanvas previous = arena_canvas_begin();
        hud_box(0, CANVAS_Y, width, HUD_MESSAGE_HEIGHT, HUD_RIM);
        arena_canvas_end(previous);
        arena_hud_blit(0, CANVAS_Y, (unsigned)x, ARENA_TAG_Y, (unsigned)width, HUD_MESSAGE_HEIGHT);
        /* Equal space above the capitals and below their shadow. */
        art_small_text(hud_centre_x(x, width, text_width), ARENA_TAG_Y + LETTER_TOP, tags[position],
                       INK);
    }
}

/* The floating box at the top, or the bare bridge without a message. */
static void arena_message_box(const char *message)
{
    arena_backdrop(HUD_MESSAGE_SCREEN_Y, HUD_MESSAGE_SCREEN_Y + HUD_MESSAGE_HEIGHT);
    if (!message) {
        return;
    }
    unsigned text_width = hud_message_width(message);
    int width = hud_round8(text_width + HUD_MESSAGE_PADDING);
    ArenaCanvas previous = arena_canvas_begin();
    hud_message_box(message, 0, width, (int)text_width);
    arena_canvas_end(previous);
    arena_hud_blit(0, HUD_POPUP_Y, (unsigned)((WINDOW_BITMAP_WIDTH - width) / 2) & ~3u,
                   HUD_MESSAGE_SCREEN_Y, (unsigned)width, HUD_MESSAGE_HEIGHT);
}

static unsigned arena_art_sequence(const CtArenaMatch *match, unsigned side)
{
    if (!match->fighters[side].hp) {
        return CT_ARENA_ART_DEFEAT;
    }
    if (match->phase == CT_ARENA_MATCH_READY) {
        return CT_ARENA_ART_READY;
    }
    if (match->phase == CT_ARENA_MATCH_ACTION && side == match->actor) {
        if (match->action == CT_ARENA_NORMAL_HIT) {
            return CT_ARENA_ART_ATTACK;
        }
        if (match->action == CT_ARENA_CRITICAL_HIT) {
            return CT_ARENA_ART_CRITICAL;
        }
        return CT_ARENA_ART_TECH;
    }
    return CT_ARENA_ART_IDLE;
}

static const CtArenaArtFrame *arena_art_pose(const CtArenaMatch *match, unsigned side,
                                             unsigned clock)
{
    const CtArenaArtMonster *monster = &ct_arena_art_monsters[match->fighters[side].species];
    if (!monster->sequences) {
        return 0;
    }
    unsigned pose = arena_art_sequence(match, side);
    const CtArenaArtSequence *sequence = monster->sequences + pose;
    if (!sequence->duration) {
        return 0;
    }
    return arena_art_at(sequence, pose >= CT_ARENA_ART_ATTACK && pose <= CT_ARENA_ART_TECH
                                      ? (unsigned)CT_ARENA_ACTION_FRAMES - match->pause
                                      : clock % sequence->duration);
}

/* A battle item's pulse: overlay 13:02133DC0 raises red for a Hawk Talon,
   green for a Shield Cloak and blue for a Feral Wrath in the monster's colours
   1 and 12, by 16 * (1 - sin) over 120 frames. This parabola keeps within one
   level of that sine. */
static void arena_boost_tint(uint16_t *colours, unsigned boost, unsigned clock)
{
    enum {
        FIRST_BOOST = 5,
        PERIOD = 120,
        STEEPNESS = 225,
        RAISED = 16,
        CHANNEL_BITS = 5,
        CHANNEL_MAX = 31
    };

    static const uint8_t tinted[] = {1, 12};
    unsigned time = clock % PERIOD;
    unsigned raise = RAISED - time * (PERIOD - time) / STEEPNESS;
    unsigned shift = (boost - FIRST_BOOST) * CHANNEL_BITS;
    for (unsigned i = 0; i < sizeof(tinted); ++i) {
        unsigned colour = colours[tinted[i]];
        unsigned level = ((colour >> shift) & CHANNEL_MAX) + raise;
        level = level > CHANNEL_MAX ? CHANNEL_MAX : level;
        colours[tinted[i]] =
            (uint16_t)((colour & ~((unsigned)CHANNEL_MAX << shift)) | level << shift);
    }
}

/* The ailment a monster shows: overlay 13:02133CAC takes the last active one. */
static int arena_shown_ailment(const CtArenaFighter *fighter)
{
    int shown = -1;
    for (int ailment = 0; ailment < CT_ARENA_AILMENTS; ++ailment) {
        if (fighter->ailment[ailment]) {
            shown = ailment;
        }
    }
    return fighter->hp ? shown : -1;
}

/* An ailment's animated picture stands at its bearer's own position. */
static void arena_ailment_mark(const CtArenaFighter *fighter, int center, unsigned clock)
{
    int ailment = arena_shown_ailment(fighter);
    if (ailment < 0) {
        return;
    }
    const CtArenaArtSequence *sequence = &ct_arena_ailment_art[ailment];
    const CtArenaArtFrame *frame = arena_art_at(sequence, clock % sequence->duration);
    unsigned cell = (unsigned)ailment * ARENA_MARK_FRAMES + (unsigned)(frame - sequence->frames);
    arena_object_place(frame, center, ARENA_FEET, ARENA_MARK_FIRST_TILE + cell * ARENA_MARK_TILES,
                       ARENA_MARK_EDGE, ARENA_MARK_PALETTE, 0);
}

static void arena_load_marks(void)
{
    for (unsigned cell = 0; cell < CT_ARENA_AILMENTS * ARENA_MARK_FRAMES; ++cell) {
        arena_object_upload(
            &ct_arena_ailment_art[cell / ARENA_MARK_FRAMES].frames[cell % ARENA_MARK_FRAMES],
            ARENA_MARK_FIRST_TILE + cell * ARENA_MARK_TILES, ARENA_MARK_EDGE);
    }
    for (unsigned size = 0; size < ARENA_HEART_SIZES; ++size) {
        arena_object_upload(&ct_arena_heart_art[size],
                            ARENA_HEART_FIRST_TILE + size * ARENA_MARK_TILES, ARENA_MARK_EDGE);
    }
    memcpy(palette + 256 + ARENA_MARK_PALETTE * 16, ct_arena_ailment_palette, 32);
    memcpy(palette + 256 + ARENA_HEART_PALETTE * 16, ct_arena_heart_palette, 32);
    arena_objects.marks_loaded = 1;
}

/* The frames since each position's heart rose, from 1; 0 without one. */
static struct {
    uint8_t age[2], cheered[2];
} arena_hearts;

/* The top of a monster at rest. */
static int arena_head_y(unsigned species)
{
    const CtArenaArtSequence *idle = ct_arena_art_monsters[species].sequences;
    int top = 0;
    if (!idle) {
        return ARENA_FEET;
    }
    idle += CT_ARENA_ART_IDLE;
    for (unsigned i = 0; i < idle->count; ++i) {
        top = idle->frames[i].y < top ? idle->frames[i].y : top;
    }
    return ARENA_FEET + top;
}

/* A good cheer sends one heart up from the monster's head. It grows as it
   leaves, slows down, stands a moment and shrinks away. */
static void arena_heart(const CtArenaMatch *match, unsigned side, unsigned home, unsigned position,
                        int center)
{
    enum {
        FRAMES = 48,
        SMALL_FRAMES = 5,
        RISE_FRAMES = 16,
        RISE = 10,
        HIGHEST = HUD_MESSAGE_SCREEN_Y + HUD_MESSAGE_HEIGHT + 1
    };

    int cheered = arena_good_cheer_shown(match, side, home);
    if (cheered && !arena_hearts.cheered[position]) {
        arena_hearts.age[position] = 1;
    }
    arena_hearts.cheered[position] = (uint8_t)cheered;
    unsigned age = arena_hearts.age[position];
    if (!age) {
        return;
    }
    arena_hearts.age[position] = (uint8_t)(age < FRAMES ? age + 1 : 0);
    int left = age < RISE_FRAMES ? RISE_FRAMES - (int)age : 0;
    unsigned large = age > SMALL_FRAMES && age <= FRAMES - SMALL_FRAMES;
    const CtArenaArtFrame *frame = &ct_arena_heart_art[large];
    int bottom = arena_head_y(match->fighters[side].species) - RISE +
                 RISE * left * left / (RISE_FRAMES * RISE_FRAMES);
    /* A tall monster's heart stays below the message box. */
    bottom = bottom < HIGHEST + frame->height ? HIGHEST + frame->height : bottom;
    arena_object_place(frame, center, bottom, ARENA_HEART_FIRST_TILE + large * ARENA_MARK_TILES,
                       ARENA_MARK_EDGE, ARENA_HEART_PALETTE, 0);
}

/* Both monsters, what ails them and their hearts. */
static void arena_match_monsters(const CtArenaMatch *match, unsigned side, unsigned clock)
{
    static const uint8_t centers[2] = {ARENA_LEFT_CENTER, ARENA_RIGHT_CENTER};
    arena_objects_begin();
    if (!arena_objects.marks_loaded) {
        arena_load_marks();
    }
    for (unsigned position = 0; position < 2; ++position) {
        arena_heart(match, side ^ position, side, position, centers[position]);
    }
    for (unsigned position = 0; position < 2; ++position) {
        arena_ailment_mark(&match->fighters[side ^ position], centers[position], clock);
    }
    for (unsigned position = 0; position < 2; ++position) {
        const CtArenaFighter *fighter = &match->fighters[side ^ position];
        const uint16_t *source = ct_arena_art_monsters[fighter->species].palette;
        uint16_t *colours = palette + 256 + position * 16;
        if (source) {
            memcpy(colours, source, 32);
        }
        if (fighter->boost && fighter->hp) {
            arena_boost_tint(colours, fighter->boost, clock);
        }
        arena_object_monster(arena_art_pose(match, side ^ position, clock), position,
                             centers[position], ARENA_FEET, position != 0);
    }
    arena_objects_end();
}

static void arena_caption(int y, const char *first, const char *second, const char *third)
{
    enum { GAP = 4 };

    const char *const pieces[] = {first, second, third};
    int width = 0;
    unsigned count = 0;
    while (count < sizeof(pieces) / sizeof(pieces[0]) && pieces[count]) {
        width += (int)small_text_width(pieces[count]) + (count ? GAP : 0);
        ++count;
    }
    int x = (WINDOW_BITMAP_WIDTH - width) / 2;
    for (unsigned part = 0; part < count; ++part) {
        art_small_text(x, y, pieces[part], INK);
        x += (int)small_text_width(pieces[part]) + GAP;
    }
}

enum ArenaMessage {
    ARENA_MESSAGE_NONE,
    ARENA_MESSAGE_ACTION,
    ARENA_MESSAGE_CRITICAL,
    ARENA_MESSAGE_OUTCOME,
    ARENA_MESSAGE_AILMENT,
};

static enum ArenaMessage arena_action_message(const CtArenaMatch *match)
{
    enum { CRITICAL_START = 20, CRITICAL_END = 36, AILMENT_CHARGE = 120 };

    if (match->phase == CT_ARENA_MATCH_CHARGING && match->inflicted &&
        match->fighters[match->actor].charge < AILMENT_CHARGE) {
        /* The action leaves no time to read it, so it stands as the actor
           starts to charge again. */
        return ARENA_MESSAGE_AILMENT;
    }
    if (match->phase != CT_ARENA_MATCH_ACTION) {
        return ARENA_MESSAGE_NONE;
    }
    unsigned elapsed = (unsigned)CT_ARENA_ACTION_FRAMES - match->pause;
    if (match->critical) {
        if (elapsed < CRITICAL_START) {
            return ARENA_MESSAGE_ACTION;
        }
        return elapsed < CRITICAL_END ? ARENA_MESSAGE_CRITICAL : ARENA_MESSAGE_OUTCOME;
    }
    if (elapsed < CT_ARENA_ACTION_FRAMES / 2 ||
        (match->action == CT_ARENA_ITEM_ACTION && !match->amount)) {
        return ARENA_MESSAGE_ACTION;
    }
    return ARENA_MESSAGE_OUTCOME;
}

static const char *arena_action_caption(const CtArenaMatch *match, char out[48])
{
    static const char *const elements[] = {"Fire", "Water", "Shadow", "Light"};
    static const char *const ailments[] = {0, "is blinded!", "is confused!", "is slowed!"};
    enum ArenaMessage message = arena_action_message(match);
    const char *name = ct_arena_species[match->fighters[match->actor].species].name;
    if (message == ARENA_MESSAGE_NONE) {
        return 0;
    }
    if (message == ARENA_MESSAGE_CRITICAL) {
        return "Critical hit!";
    }
    if (message == ARENA_MESSAGE_AILMENT) {
        arena_message_join(out, ct_arena_species[match->fighters[match->actor ^ 1].species].name,
                           ailments[match->inflicted], 0);
        return out;
    }
    if (message == ARENA_MESSAGE_ACTION) {
        if (match->action == CT_ARENA_ITEM_ACTION) {
            arena_message_join(out, name, "used", ct_arena_supply_names[match->action_item]);
        } else if (match->action >= CT_ARENA_ELEMENT_ACTION) {
            arena_message_join(out, name, "used",
                               elements[match->action - CT_ARENA_ELEMENT_ACTION]);
        } else {
            arena_message_join(out, name, "attacked", 0);
        }
        return out;
    }
    if (!match->amount) {
        return "Miss!";
    }
    char amount[7];
    hud_number(amount, match->amount);
    arena_message_join(out, amount,
                       match->action == CT_ARENA_ITEM_ACTION ? "HP recovered" : "damage", 0);
    return out;
}

/* The outcome, what it won or lost, then the way out, each in the fight's own message box. */
static const char *arena_result_caption(const CtArenaMatch *match, const uint8_t *system,
                                        unsigned side, char out[48])
{
    if (match->wireless && g_arena_wireless.page != CT_WIRELESS_RESULT) {
        return "Waiting for the result...";
    }
    enum CtArenaResultMessage message = arena_match_result_message();
    if (message == CT_ARENA_SHOW_LEAVE && (!match->wireless || g_arena_wireless.can_leave)) {
        return "A: Return to the stables";
    }
    if (message == CT_ARENA_SHOW_OUTCOME) {
        return match->fighters[side].hp ? "Congratulations!" : "Better luck next time!";
    }
    if (match->wireless) {
        unsigned won = g_arena_wireless.won;
        unsigned wager = won ? g_arena_wireless.rival_wager : g_arena_wireless.wager;
        arena_message_join(out, won ? "Prize obtained" : "Lost",
                           shop_item_name(system, wager), 0);
    } else {
        arena_message_join(out, "Prize obtained", arena_reward_name(system, match->reward), 0);
    }
    return out;
}

/* ------------------------------------------- the match's item window -- */

enum {
    ARENA_ITEM_TOP = 109,
    ARENA_ITEM_PITCH = 8,
    ARENA_ITEM_ROWS = 4,
    ARENA_ITEM_X = 32,
    ARENA_ITEM_COLUMN = 112,
    ARENA_ITEM_COUNT_X = 100,
    ARENA_ITEM_NOTE_Y = 149
};

static int arena_item_x(unsigned item)
{
    return (int)(item / ARENA_ITEM_ROWS) * ARENA_ITEM_COLUMN;
}

static int arena_item_y(unsigned item)
{
    return ARENA_ITEM_TOP + (int)(item % ARENA_ITEM_ROWS) * ARENA_ITEM_PITCH;
}

static unsigned arena_item_supply(const CtArenaMatch *match, const EventVm *vm, unsigned item)
{
    return match->wireless ? arena_wireless_supply(vm, item) : vm->system[CT_ARENA_SUPPLIES + item];
}

static unsigned arena_item_queued(const CtArenaMatch *match, unsigned side)
{
    return match->wireless ? arena_wireless_queued_item() : match->fighters[side].command;
}

/* A value that changes with any amount or the readied item. */
static uint32_t arena_items_key(const CtArenaMatch *match, const EventVm *vm, unsigned side)
{
    uint32_t key = 1 + arena_item_queued(match, side);
    for (unsigned item = 0; item < CT_ARENA_SUPPLY_COUNT; ++item) {
        key = key * 257u + arena_item_supply(match, vm, item);
    }
    return key;
}

static void arena_item_list(const CtArenaMatch *match, const EventVm *vm, unsigned side)
{
    unsigned queued = arena_item_queued(match, side);
    port_window(&ct_arena_items_windows[0], 0);
    for (unsigned item = 0; item < CT_ARENA_SUPPLY_COUNT; ++item) {
        int x = arena_item_x(item), y = arena_item_y(item);
        unsigned supply = arena_item_supply(match, vm, item);
        uint8_t ink = item == queued ? GOLD : supply ? INK : MUTED;
        char digits[7];
        art_small_text(x + ARENA_ITEM_X, y, ct_arena_supply_names[item], ink);
        hud_number(digits, supply);
        art_small_text(x + ARENA_ITEM_COUNT_X, y, digits, ink);
    }
}

/* The marker moves from `previous`, and its item is described. */
static void arena_item_choice(unsigned previous, unsigned cursor)
{
    enum { CLEARED_WIDTH = 7, CLEARED_ROWS = 7 };

    unsigned x = (unsigned)(arena_item_x(previous) + ARENA_ITEM_X - MARKER_GAP);
    unsigned y = (unsigned)arena_item_y(previous);
    ArtWindowBounds shown = {x, y, x + CLEARED_WIDTH - 1, y + CLEARED_ROWS};
    port_window_region(&ct_arena_items_windows[0], shown, 0);
    port_window(&ct_arena_items_windows[1], 0);
    art_marker(arena_item_x(cursor) + ARENA_ITEM_X, arena_item_y(cursor));
    arena_caption(ARENA_ITEM_NOTE_Y, ct_arena_supply_descriptions[cursor], 0, 0);
}

/* ------------------------------------------------------- the match page -- */

/* The window of the page's buttons, just above the panels. */
enum { ARENA_READY_CONTROLS_Y = 104 };

/* The rival, where it comes from, what winning pays and how to cheer. */
static void arena_match_ready(const CtArenaMatch *match, const EventVm *vm)
{
    enum {
        TOP = 5,
        PITCH = 8,
        PLACE_BYTES = 32,
        CONTROLS_X = 8,
        CONTROLS_WIDTH = 224,
        CONTROLS_HEIGHT = ARENA_PANEL_Y - ARENA_READY_CONTROLS_Y,
        BUTTONS_Y = ARENA_READY_CONTROLS_Y + FIELD_TITLE_BUTTON_Y
    };

    static const ButtonLabel controls[] = {{CT_BUTTON_A, "Begin"}, {CT_BUTTON_B, "Cancel"}};
    const CtArenaFighter *rival = &match->fighters[1];
    const CtArenaSpecies *species = &ct_arena_species[rival->species];
    const CtPortWindow footer = {ct_page_windows[2].rows, CONTROLS_X, ARENA_READY_CONTROLS_Y,
                                 CONTROLS_WIDTH, CONTROLS_HEIGHT};
    char place[PLACE_BYTES] = "";
    if (species->affinity < 4) {
        arena_message_join(place, arena_elements[species->affinity], "element", 0);
    }
    port_window(&ct_arena_windows[ARENA_MATCH_BANNER], 1);
    arena_caption(TOP, species->name, place[0] ? "-" : 0, place);
    arena_caption(TOP + PITCH, arena_rival_story(rival->species, vm->global[STORY_CHAPTER]), 0, 0);
    if (rival->species < CT_ARENA_FIRST_CHALLENGER) {
        if (arena_tiers_won(vm->system) & (1u << match->tier)) {
            arena_caption(TOP + 2 * PITCH, "You have won this tier.", 0, 0);
        } else {
            const CtArenaReward *reward = arena_tier_prize(match->tier);
            arena_caption(TOP + 2 * PITCH, "First win:", arena_reward_name(vm->system, reward), 0);
        }
    }
    arena_caption(TOP + 3 * PITCH, "A at gauge mark: Cheer   L / R: Items", 0, 0);
    port_window(&footer, 1);
    buttons_centred(BUTTONS_Y, controls, BUTTON_COUNT_OF(controls));
}

/* The panels' gauges, wherever one moved. */
static void arena_update_gauges(const CtArenaMatch *match, unsigned side)
{
    for (unsigned position = 0; position < 2; ++position) {
        unsigned gauge = arena_gauge_display(match, side ^ position);
        unsigned mark = position ? 0 : arena_mark_place(match, side);
        if (gauge != arena_shown.gauges[position] || mark != arena_shown.marks[position]) {
            arena_shown.gauges[position] = (uint8_t)gauge;
            arena_shown.marks[position] = (uint8_t)mark;
            arena_gauge(position, gauge, mark);
        }
    }
    arena_mark_colour(match, side);
}

static uint32_t arena_panel_key(const CtArenaFighter *fighter)
{
    return 1u + fighter->hp + ((uint32_t)fighter->species << 16);
}

/* Bring a panel up to date in two steps: its box and name, then its health. */
static void arena_update_panel(const CtArenaFighter *fighter, unsigned position)
{
    enum { BOX_ONLY = 1, UNKNOWN_GAUGE = 0xFF };

    if (!arena_shown.panels[position]) {
        arena_panel(fighter->species, position);
        arena_shown.panels[position] = BOX_ONLY;
        arena_shown.gauges[position] = UNKNOWN_GAUGE;
        return;
    }
    arena_panel_health(fighter, position);
    arena_shown.panels[position] = arena_panel_key(fighter);
}

/* Whether the rows of the item window are only partly drawn. */
static int arena_items_unfinished(const CtArenaMatch *match)
{
    return arena_shown.items_open &&
           (!match->items_open || arena_shown.cursor == CT_ARENA_SUPPLY_COUNT);
}

/* One step of putting back what the item window covered: each panel, whose box
   the canvas still holds, the bridge with the tags, then the gauges. */
static void arena_items_close(const CtArenaMatch *match, unsigned side, const char *const tags[2],
                              uint32_t tags_key)
{
    enum { UNKNOWN_GAUGE = 0xFF };

    /* Opening again before the end draws the window anew. */
    arena_shown.items = 0;
    for (unsigned position = 0; position < 2; ++position) {
        const CtArenaFighter *fighter = &match->fighters[side ^ position];
        if (arena_shown.panels[position] != arena_panel_key(fighter)) {
            arena_panel_show(fighter->species, position);
            arena_panel_health(fighter, position);
            arena_shown.panels[position] = arena_panel_key(fighter);
            arena_shown.gauges[position] = UNKNOWN_GAUGE;
            return;
        }
    }
    if (!arena_shown.floor_shown) {
        arena_backdrop(ct_arena_items_windows[0].y, ARENA_TAG_Y);
        arena_tags(tags);
        arena_shown.tags = tags_key;
        arena_shown.floor_shown = 1;
        return;
    }
    /* The gauges follow in this frame, and the whole is shown. */
    arena_shown.items_open = 0;
}

/* Draw the first part that changed. */
static void arena_update_part(const CtArenaMatch *match, const EventVm *vm, unsigned side)
{
    char line[48], cheers[32];
    if (match->items_open) {
        uint32_t items = arena_items_key(match, vm, side);
        if (!arena_shown.items_open || items != arena_shown.items) {
            arena_item_list(match, vm, side);
            arena_shown.items_open = 1;
            arena_shown.items = items;
            arena_shown.cursor = CT_ARENA_SUPPLY_COUNT;
            arena_shown.panels[0] = arena_shown.panels[1] = 0;
            arena_shown.floor_shown = 0;
            return;
        }
        if (match->cursor != arena_shown.cursor) {
            arena_item_choice(arena_shown.cursor % CT_ARENA_SUPPLY_COUNT, match->cursor);
            arena_shown.cursor = match->cursor;
            return;
        }
    } else {
        const char *const tags[2] = {arena_cheer_tag(match, side, side, cheers),
                                     arena_cheer_tag(match, side ^ 1, side, cheers)};
        uint32_t key = arena_text_key(tags[0]) * 31u + arena_text_key(tags[1]);
        if (arena_shown.items_open) {
            arena_items_close(match, side, tags, key);
            return;
        }
        for (unsigned position = 0; position < 2; ++position) {
            const CtArenaFighter *fighter = &match->fighters[side ^ position];
            if (arena_panel_key(fighter) != arena_shown.panels[position]) {
                arena_update_panel(fighter, position);
                return;
            }
        }
        if (key != arena_shown.tags) {
            arena_shown.tags = key;
            arena_tags(tags);
            return;
        }
    }
    const char *message = match->phase == CT_ARENA_MATCH_RESULT
                              ? arena_result_caption(match, vm->system, side, line)
                              : arena_action_caption(match, line);
    uint32_t key = arena_text_key(message);
    if (key != arena_shown.message) {
        arena_shown.message = key;
        arena_message_box(message);
    }
}

/* The page before a match, or the bare bridge once it begins. */
static void arena_match_page(const CtArenaMatch *match, const EventVm *vm, unsigned side)
{
    const uint16_t gold = ct_hud_palette[window_colour][HUD_ACTIVE];
    memset(&arena_shown, 0, sizeof(arena_shown));
    memset(&arena_hearts, 0, sizeof(arena_hearts));
    arena_objects_reset();
    platform_copy32(ct_arena_bridge, framebuffer, WINDOW_BITMAP_WORDS * CT_ARENA_BRIDGE_HEIGHT);
    platform_copy16(ct_arena_bridge_palette, palette + ARENA_BRIDGE_INK, CT_ARENA_BRIDGE_COLORS);
    platform_copy16(ct_hud_palette[window_colour], palette + ARENA_HUD_INK, 16);
    palette[GOLD] = gold;
    for (unsigned position = 0; position < 2; ++position) {
        arena_update_panel(&match->fighters[side ^ position], position);
        arena_update_panel(&match->fighters[side ^ position], position);
    }
    if (match->phase == CT_ARENA_MATCH_READY) {
        arena_match_ready(match, vm);
        arena_shown.ready = 1;
    }
}

/* Take the page before a match off the bridge. */
static void arena_match_ready_clear(void)
{
    arena_backdrop(0, ct_arena_windows[ARENA_MATCH_BANNER].height);
    arena_backdrop(ARENA_READY_CONTROLS_Y, ARENA_PANEL_Y);
    buttons.count = 0;
    arena_shown.ready = 0;
}

static __attribute__((noinline)) void arena_match_screen(const WorldState *world)
{
    enum { SOLO_KEY = 0xD00, LINK_KEY = 0xF00 };

    const EventVm *vm = &world->events;
    const CtArenaMatch *match = &g_arena_match;
    unsigned side = match->wireless ? g_arena_wireless.side : 0;
    if (art_begin(match->wireless ? LINK_KEY : SOLO_KEY, buttons_overlay)) {
        arena_match_page(match, vm, side);
    } else if (arena_shown.ready && match->phase != CT_ARENA_MATCH_READY) {
        arena_match_ready_clear();
    } else if (!arena_shown.ready) {
        arena_update_part(match, vm, side);
    }
    if (!arena_shown.items_open && !match->items_open) {
        arena_update_gauges(match, side);
    }
    /* The window and the panels take several frames to draw and change places
       in one. */
    if (arena_items_unfinished(match)) {
        bitmap_held_row = ct_arena_items_windows[0].y;
    }
    arena_match_monsters(match, side, world->player.frame);
}

/* -------------------------------------------------- the link pages -- */

static void arena_centred(int y, const char *line)
{
    art_text(art_center(line, ARENA_CENTER), y, line);
}

/* One player's half of the offer: the wager over the monster that fights. */
static void arena_offer_side(int center, const char *heading, const char *wager,
                             const char *monster, const uint16_t stats[3])
{
    enum {
        HEADING_Y = 32,
        WAGER_Y = 44,
        MONSTER_Y = 66,
        VALUES_Y = 82,
        PITCH = 12,
        HALF_WIDTH = 42,
        STATS = 3
    };

    static const char *const names[STATS] = {"HP", "Strength", "Magic"};
    art_text_colours(art_center(heading, center), HEADING_Y, heading, FIELD_HEADING, SHADOW);
    if (*wager) {
        art_text(art_center(wager, center), WAGER_Y, wager);
    }
    if (!monster) {
        return;
    }
    art_text_colours(art_center(monster, center), MONSTER_Y, monster, FIELD_HEADING, SHADOW);
    for (unsigned stat = 0; stat < STATS; ++stat) {
        int y = VALUES_Y + (int)stat * PITCH;
        art_text(center - HALF_WIDTH, y, names[stat]);
        number_right(center + HALF_WIDTH, y, stats[stat], INK);
    }
}

/* Both sides of an offer in equal halves of the page. */
static void arena_offer_page(const CtArenaWirelessView *view, const uint8_t *system)
{
    enum { OWN_CENTER = 65, RIVAL_CENTER = 175 };

    const CtArenaFighter *rival = arena_wireless_rival();
    uint16_t stats[3] = {(uint16_t)arena_stat(system, CT_ARENA_HP),
                         (uint16_t)arena_stat(system, CT_ARENA_STRENGTH),
                         (uint16_t)arena_stat(system, CT_ARENA_MAGIC)};
    arena_offer_side(OWN_CENTER, "Your wager", shop_item_name(system, view->wager),
                     arena_species(system)->name, stats);
    if (rival) {
        stats[0] = rival->stats[CT_ARENA_HP];
        stats[1] = rival->stats[CT_ARENA_STRENGTH];
        stats[2] = rival->stats[CT_ARENA_MAGIC];
    }
    arena_offer_side(RIVAL_CENTER, "Their wager", shop_item_name(system, view->rival_wager),
                     rival ? ct_arena_species[rival->species].name : 0, stats);
}

static void arena_link_role_page(const CtArenaWirelessView *view)
{
    enum { FIRST_Y = 44, PITCH = 14, CHOICE_X = 72, LINK_Y = 88, NOTE_Y = 106 };

    art_text(CHOICE_X, FIRST_Y, "Issue challenge");
    art_text(CHOICE_X, FIRST_Y + PITCH, "Accept challenge");
    art_marker(CHOICE_X, FIRST_Y + view->side * PITCH);
    arena_centred(LINK_Y, view->cable ? "< Link Cable >" : "< Wireless Adapter >");
    if (view->cable) {
        page_line(NOTE_Y, "Issue: cable port 1. Accept: port 2.");
    }
}

static void arena_link_wager_page(const char *item)
{
    enum { QUESTION_Y = 48, ITEM_Y = 80, UP_Y = 70, DOWN_Y = 95 };

    arena_centred(QUESTION_Y, "Choose an item to wager.");
    more_arrow(ARENA_CENTER, UP_Y, 1);
    arena_centred(ITEM_Y, item);
    more_arrow(ARENA_CENTER, DOWN_Y, 0);
}

static __attribute__((noinline)) void arena_wireless_screen(const WorldState *w)
{
    enum { ARENA_LINK_KEY = 0xE00, REVISION_SHIFT = 12, MIDDLE_Y = 60, PITCH = 12, TIP_Y = 88 };

    static const ButtonLabel role[] = {{CT_BUTTON_A, "Choose"}, {CT_BUTTON_B, "Back"}};
    static const ButtonLabel wager[] = {{CT_BUTTON_A, "Wager"}, {CT_BUTTON_B, "Back"}};
    static const ButtonLabel offer[] = {{CT_BUTTON_A, "Accept"}, {CT_BUTTON_B, "Cancel"}};
    static const ButtonLabel leave = {CT_BUTTON_A, "Return"};
    const CtArenaWirelessView *view = &g_arena_wireless;
    if (view->page == CT_WIRELESS_BATTLE || view->page == CT_WIRELESS_RESULT) {
        arena_match_screen(w);
        return;
    }
    if (!art_begin(ARENA_LINK_KEY | (view->revision << REVISION_SHIFT), buttons_overlay)) {
        return;
    }
    palette[FIELD_HEADING] = SHOP_UP_COLOUR;
    port_windows(ct_page_windows, PORT_WINDOW_COUNT(ct_page_windows), 0);
    art_text(ARENA_LEFT, FIELD_TITLE_Y, "Interdimensional battle");
    switch (view->page) {
    case CT_WIRELESS_ROLE:
        arena_link_role_page(view);
        buttons_centred(FIELD_FOOTER_BUTTON_Y, role, BUTTON_COUNT_OF(role));
        break;
    case CT_WIRELESS_WAGER:
        arena_link_wager_page(shop_item_name(w->events.system, view->wager));
        buttons_centred(FIELD_FOOTER_BUTTON_Y, wager, BUTTON_COUNT_OF(wager));
        break;
    case CT_WIRELESS_WAITING:
        arena_centred(MIDDLE_Y, "Waiting for an opponent...");
        page_line(TIP_Y, "In a fight, press A at the gauge mark to cheer.");
        buttons_centred(FIELD_FOOTER_BUTTON_Y, offer + 1, 1);
        break;
    case CT_WIRELESS_OFFER:
        arena_offer_page(view, w->events.system);
        if (view->ready) {
            arena_centred(FIELD_FOOTER_BUTTON_Y + BUTTON_LABEL_Y, "Please wait...");
        } else {
            buttons_centred(FIELD_FOOTER_BUTTON_Y, offer, BUTTON_COUNT_OF(offer));
        }
        break;
    default:
        if (view->other_version) {
            arena_centred(MIDDLE_Y, "The other game has a different");
            arena_centred(MIDDLE_Y + PITCH, "version of the Arena.");
        } else {
            arena_centred(MIDDLE_Y, view->wager ? "A communication error occurred."
                                                : "You need an item to wager.");
        }
        buttons_centred(FIELD_FOOTER_BUTTON_Y, &leave, 1);
        break;
    }
}
