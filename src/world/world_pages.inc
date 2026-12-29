/* Pages over the field: shops, the map and naming. Part of world.c. */

int world_shop_in_arena(const WorldState *w)
{
    return w->events.special_arg == CT_ARENA_SHOP_CATALOG;
}

unsigned world_shop_items(const WorldState *w, uint16_t items[256])
{
    const EventVm *vm = &w->events;
    unsigned count = 0;
    int arena = world_shop_in_arena(w);
    if (arena) {
        for (unsigned supply = 0; supply < CT_ARENA_SUPPLY_COUNT; ++supply) {
            if (!w->shop_mode || vm->system[CT_ARENA_SUPPLIES + supply]) {
                items[count++] = (uint16_t)(CT_ARENA_FIRST_SUPPLY + supply);
            }
        }
        if (!w->shop_mode) {
            return count;
        }
    } else if (!w->shop_mode) {
        const EventShopCatalog *catalog = event_shop_catalog(vm->special_arg);
        for (unsigned index = 0; catalog && index < catalog->count; ++index) {
            items[count++] = catalog->items[index];
        }
        return count;
    }
    for (unsigned slot = 0; slot < 256 && count < 256; ++slot) {
        unsigned item = vm->system[SAVED_ITEM_IDS + slot];
        if (!item || !vm->system[SAVED_ITEM_COUNTS + slot]) {
            continue;
        }
        if (arena ? ct_arena_shop_sell_prices[item] != UINT16_MAX : event_item_sellable(item)) {
            items[count++] = (uint16_t)item;
        }
    }
    return count;
}

unsigned world_shop_shelf(const WorldState *w, uint16_t items[256])
{
    unsigned count = world_shop_items(w, items);
    unsigned shown = 0;

    for (unsigned index = 0; index < count; ++index) {
        if (w->shop_type == SHOP_TYPE_ALL || shop_item_type(items[index]) == w->shop_type) {
            items[shown++] = items[index];
        }
    }
    return shown;
}

/* Turn to the next (step 1) or previous (step -1) stocked type, with the shelf
   of every type between the last and the first. Goods of a single type leave
   nothing to turn to. */
static __attribute__((noinline)) void world_shop_turn_type(WorldState *w, int step)
{
    enum { SHELVES = SHOP_TYPE_COUNT + 1 };

    uint16_t items[256];
    unsigned count = world_shop_items(w, items);
    unsigned stocked = 0;
    int type = w->shop_type;

    for (unsigned index = 0; index < count; ++index) {
        stocked |= 1u << shop_item_type(items[index]);
    }
    if (!(stocked & (stocked - 1))) {
        return;
    }
    stocked |= 1u << SHOP_TYPE_ALL;
    do {
        type = (type + step + SHELVES) % SHELVES;
    } while (!(stocked & (1u << type)));
    w->shop_type = (uint8_t)type;
    w->shop_cursor = 0;
    w->shop_bar = SHOP_BAR_FRAMES;
}

/* Keep the marker on the shelf after a sale. Selling the last item of a type
   brings back the shelf of every type. */
static __attribute__((noinline)) void world_shop_settle(WorldState *w)
{
    uint16_t items[256];
    unsigned count = world_shop_shelf(w, items);

    if (!count) {
        w->shop_type = SHOP_TYPE_ALL;
    }
    if (w->shop_cursor >= count) {
        w->shop_cursor = 0;
    }
}

/* The original name-entry screen: "Enter a name..." until any button
   (C2/E209), then the 8 x 10 keyboard FF:C9AC, wrapping on both axes.
   A types the key, B erases, Start accepts a non-empty name. */
enum { PAGE_FADE_FULL = 15 };

enum { PAGE_FADE_MAP, PAGE_FADE_SHOP, PAGE_FADE_NAME };

/* Brightness steps a frame for the field and for the page. The shop is a
   C2 menu-engine page: on the SNES oracle (Melchior's shop, and the X menu)
   the field fades over 15 frames and the page over 7. A naming page is
   one too: the first one brightens over 8 frames there. */
static const struct {
    uint8_t field_step, page_step;
} page_fade_steps[] = {
    [PAGE_FADE_MAP] = {2, 2},
    [PAGE_FADE_SHOP] = {1, 2},
    [PAGE_FADE_NAME] = {1, 2},
};

static void page_fade_shown(WorldState *w)
{
    w->map_opening = 0;
    if (w->map_page == PAGE_FADE_MAP) {
        w->menu = 2;
        w->player.mode = GAME_MODE_WORLD_MAP;
    }
}

static void page_fade_begin(WorldState *w, unsigned page, int fade_field)
{
    w->map_page = (uint8_t)page;
    w->map_return_brightness = w->events.system[0x119];
    w->map_closing = w->map_restoring = 0;
    w->map_light = 0;
    if (fade_field && w->events.system[0x119]) {
        w->map_opening = 1;
        return;
    }
    page_fade_shown(w);
}

void world_map_open(WorldState *w, int fade_field)
{
    page_fade_begin(w, PAGE_FADE_MAP, fade_field);
}

/* The field dims a step a frame. The page opens on the tick after the
   field is black, so a black frame stays up while the page is built. */
static void world_map_dim_field(WorldState *w)
{
    unsigned brightness = w->events.system[0x119], step = page_fade_steps[w->map_page].field_step;
    if (!brightness) {
        page_fade_shown(w);
        return;
    }
    brightness = brightness > step ? brightness - step : 0;
    w->events.system[0x119] = (uint8_t)brightness;
}

/* After the page closes the field brightens back to where it was. */
static void world_map_restore_field(WorldState *w)
{
    unsigned brightness = w->events.system[0x119] + page_fade_steps[w->map_page].field_step;
    if (brightness >= w->map_return_brightness) {
        brightness = w->map_return_brightness;
        w->map_restoring = 0;
    }
    w->events.system[0x119] = (uint8_t)brightness;
}

/* True while the open page is still brightening; input waits. */
static int page_fade_light(WorldState *w)
{
    unsigned light = w->map_light + page_fade_steps[w->map_page].page_step;
    if (w->map_light >= PAGE_FADE_FULL) {
        return 0;
    }
    w->map_light = (uint8_t)(light < PAGE_FADE_FULL ? light : PAGE_FADE_FULL);
    return 1;
}

/* True while the closing page is still dimming. Once it is dark the field
   is left black and starts brightening back. */
static int page_fade_dim(WorldState *w)
{
    unsigned step = page_fade_steps[w->map_page].page_step;
    if (w->map_light > step) {
        w->map_light = (uint8_t)(w->map_light - step);
        return 1;
    }
    w->map_light = 0;
    w->map_closing = 0;
    w->events.system[0x119] = 0;
    w->map_restoring = w->map_return_brightness != 0;
    return 0;
}

/* The open page brightens, waits for a close key, then dims and returns to
   the field dark. */
static void world_map_page_tick(WorldState *w, uint16_t pressed)
{
    enum { CLOSE_KEYS = GAME_KEY_B | GAME_KEY_START | GAME_KEY_SELECT };

    w->player.mode = GAME_MODE_MENU;
    if (w->map_closing) {
        if (page_fade_dim(w)) {
            return;
        }
        w->menu = 0;
        w->player.mode = GAME_MODE_FIELD;
        return;
    }
    if (page_fade_light(w)) {
        return;
    }
    if (pressed & CLOSE_KEYS) {
        menu_sound_select();
        w->map_closing = 1;
    }
}

/* A field notice page (an item, gold, recovery or theft popup) closes on its
   own once it has been on screen for NOTICE_FRAMES frames (two seconds), as
   if A had been pressed, even when its page's pauses would hold it longer; A
   still closes it sooner once the page has finished showing. The SNES waits
   for A (docs/source-divergences.md, interface additions). A notice whose
   script waits for a sound next closes when that sound ends instead, and A
   does nothing until then. */
enum { NOTICE_FRAMES = 120, PLAY_SOUND = 0xE8 };

/* Select toggles the battle HUD, except in the developer battle lab, whose
   own Select repeats the chosen action. */
static int battle_select_toggles_hud(void)
{
#ifdef CTA_DEVELOPER_MENU
    return !g_battle_lab.active;
#else
    return 1;
#endif
}

/* A saved-song fanfare can cover several rewards and the dialogue between them.
   Sound-polled notices keep their original wait: restarting music would keep EE busy. */
static void world_reward_music(WorldState *w)
{
    enum { NO_SONG = 0xFF, MUSIC_VOICES = 15, PLAY_SONG = 0xEA };

    if (w->reward_music_state == WORLD_REWARD_MUSIC_OFF) {
        return;
    }
    if (event_dialogue_waits_sound(&w->events)) {
        w->reward_music_state = WORLD_REWARD_MUSIC_OFF;
        return;
    }
    if (audio_song() != w->reward_fanfare) {
        return;
    }
    if (w->reward_music_state == WORLD_REWARD_MUSIC_CANDIDATE) {
        uint8_t saved = audio_saved_song();
        if (!event_dialogue_is_notice(&w->events) || saved == NO_SONG) {
            return;
        }
        w->reward_song = saved;
        w->reward_music_state = WORLD_REWARD_MUSIC_ARMED;
    }
    if (!(w->events.audio_ports[1] & MUSIC_VOICES)) {
        audio_request(w, PLAY_SONG, w->reward_song, 0, 0);
    }
}

static void world_notice_timeout(WorldState *w)
{
    EventVm *vm = &w->events;

    world_reward_music(w);
    if (!vm->dialogue_active || w->dialogue_next_offset || vm->dialogue_choice ||
        !event_dialogue_is_notice(vm)) {
        w->notice_frames = 0;
        return;
    }
    /* The renderer types a notice from the frame its popup is on screen. */
    if (w->dialogue_typing) {
        const uint8_t *jingle = event_notice_sound(vm);
        if (jingle) {
            audio_request(w, PLAY_SOUND, *jingle, 0, 0);
        }
    }
    if (w->notice_frames < NOTICE_FRAMES) {
        ++w->notice_frames;
    }
    if (event_dialogue_waits_sound(vm)) {
        /* The same poll as EE (C0/3CE0): the popup lasts as long as the sound. */
        if (w->dialogue_shown != vm->dialogue_offset + 1u) {
            return;
        }
        if (vm->audio_ports[1] & 15) {
            return;
        }
    } else if (w->notice_frames < NOTICE_FRAMES) {
        return;
    }
    w->notice_frames = 0;
    w->dialogue_shown = 0;
    w->dialogue_typing = 0;
    event_dialogue_advance(vm);
}

void world_name_begin(WorldState *w)
{
    /* The instruction only precedes the first naming (Crono's). The page
       starts fully lit; a field naming then runs the page fade instead. */
    unsigned crono = (w->events.special_arg & 7) == 0;
    char *name = w->events.names[w->events.special_arg & 7];
    /* Saves from before the eighth name was kept start the time machine's
       naming blank; the original offers its new-game name. */
    if ((w->events.special_arg & 7) == EVENT_EPOCH_NAME_SLOT && !name[0]) {
        memcpy(name, EVENT_EPOCH_NAME, sizeof(EVENT_EPOCH_NAME));
    }
    w->name_cursor = 0;
    w->name_editing = 0;
    w->name_prompt = (uint8_t)crono;
    w->map_light = PAGE_FADE_FULL;
    w->map_closing = 0;
}

/* The dark frames between Battle Mode and the first naming page on the SNES. */
enum { FIRST_NAME_DARK_FRAMES = 10 };

void world_first_name_open(WorldState *w)
{
    w->map_page = PAGE_FADE_NAME;
    w->map_light = PAGE_FADE_FULL;
    w->map_opening = FIRST_NAME_DARK_FRAMES;
}

int world_first_name_opened(WorldState *w)
{
    unsigned step = page_fade_steps[PAGE_FADE_NAME].page_step;

    if (w->map_light) {
        w->map_light = (uint8_t)(w->map_light > step ? w->map_light - step : 0);
        return 0;
    }
    if (--w->map_opening) {
        return 0;
    }
    w->menu = 0;
    w->events.special_active = w->special_seen = EVENT_SPECIAL_NAMING;
    w->events.special_arg = 0xC0;
    world_name_begin(w);
    w->map_light = 0;
    return 1;
}

int world_first_name_tick(WorldState *w, uint16_t pressed)
{
    return !page_fade_light(w) && world_name_input(w, pressed);
}

/* A field naming: the field has dimmed to black (map_opening); the page
   brightens with input held, takes the name, then dims before the script
   resumes and the field brightens back. */
static void world_name_tick(WorldState *w, uint16_t pressed)
{
    if (w->map_closing) {
        if (!page_fade_dim(w)) {
            event_dialogue_advance(&w->events);
        }
        return;
    }
    if (page_fade_light(w)) {
        return;
    }
    if (world_name_input(w, pressed)) {
        w->map_closing = 1;
    }
}

/* One press of the naming page. Returns 1 when the name is taken. */
static int world_name_press(WorldState *w, uint16_t pressed)
{
    char *name = w->events.names[w->events.special_arg & 7];
    unsigned length = (unsigned)strlen(name), row = w->name_cursor / 10, col = w->name_cursor % 10;
    if (w->name_prompt) {
        if (pressed & GAME_KEY_MASK) {
            w->name_prompt = 0;
        }
        return 0;
    }
    if (pressed & GAME_KEY_UP) {
        row = (row + 7) & 7;
    }
    if (pressed & GAME_KEY_DOWN) {
        row = (row + 1) & 7;
    }
    if (pressed & GAME_KEY_LEFT) {
        col = col ? col - 1 : 9;
    }
    if (pressed & GAME_KEY_RIGHT) {
        col = col == 9 ? 0 : col + 1;
    }
    w->name_cursor = (uint8_t)(row * 10 + col);
    if ((pressed & GAME_KEY_B) && length) {
        name[--length] = 0;
        w->name_editing = 1;
    }
    if (pressed & GAME_KEY_START) {
        return length != 0;
    }
    if (pressed & GAME_KEY_A) {
        if (!w->name_editing) {
            length = 0;
            w->name_editing = 1;
        }
        if (length < EVENT_NAME_MAX) {
            name[length++] = ct_menu_art.grid[w->name_cursor];
            name[length] = 0;
        } else {
            menu_sound_refused();
        }
    }
    return 0;
}

int world_name_input(WorldState *w, uint16_t pressed)
{
    const char *name = w->events.names[w->events.special_arg & 7];
    size_t length = strlen(name);
    uint8_t cursor = w->name_cursor, prompt = w->name_prompt, editing = w->name_editing;
    int taken;

    menu_sound_begin();
    taken = world_name_press(w, pressed);
    menu_sound_end(taken || cursor != w->name_cursor || prompt != w->name_prompt ||
                   editing != w->name_editing || length != strlen(name));
    return taken;
}

/* Battle music as the original sends it. Start, C0:1BAB: the battle song
   ($01FA, $45 from C0:0C58 unless a script replaces it) with $14, saving the field song, its
   load switching to the battle effect set; with $2A1F bit 6 the field song
   continues and only the set changes. */
static uint8_t battle_music_phase, battle_music_paused, battle_fanfare_wait;
