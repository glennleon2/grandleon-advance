#include "settings.h"
#include "game.h"
#include "menu_sound.h"
#include "story_state.h"

/* Each option: byte ($2990 + offset), first bit, bit count. Two options are
   stored inverted from the order the menu lists them: Battle Mode (Active
   is bit 6 set, listed first) and text speed (code 0 is Normal, so saves
   from before the option, and New Game, type at the original rate). */
static const uint8_t layout[CT_SETTING_COUNT][3] = {
    {0, 6, 1}, {0, 0, 3}, {1, 3, 3}, {2, 0, 1}, {2, 4, 2}, {2, 6, 1}, {2, CT_SCRIPT_BIT, 1},
    {0, 3, 1}, {1, 0, 3}, {1, 6, 1}, {1, 7, 1}, {0, 5, 1}, {0, 7, 1}, {2, 2, 1}, {0, 4, 1}};

enum { DEFAULT_SCREEN_OPTIONS = 0xA0, DEFAULT_GAUGE_OPTIONS = 0x01, MENU_HAS_WRITTEN = 0x80 };

static const uint8_t text_codes[4] = {3, 0, 1, 2}; /* Slow, Normal, Fast, Instant */

unsigned settings_choices(unsigned id)
{
    return id < CT_SETTING_COUNT ? 1u << layout[id][2] : 0;
}

unsigned settings_get(const uint8_t *system, unsigned id)
{
    unsigned raw, i;
    if (id >= CT_SETTING_COUNT) {
        return 0;
    }
    raw = (unsigned)(system[SAVED_BATTLE_OPTIONS + layout[id][0]] >> layout[id][1]) &
          (settings_choices(id) - 1);
    if (id == CT_SETTING_BATTLE_MODE) {
        return raw ^ 1;
    }
    if (id == CT_SETTING_BATTLE_GAUGE) {
        return !(system[SAVED_GAUGE_OPTIONS] & 3); /* 0 On, 1 Off */
    }
    if (id == CT_SETTING_TEXT_SPEED) {
        for (i = 0; i < 4; i++) {
            if (text_codes[i] == raw) {
                return i;
            }
        }
    }
    return raw;
}

void settings_set(uint8_t *system, unsigned id, unsigned value)
{
    unsigned mask;
    uint8_t *byte;
    if (id >= CT_SETTING_COUNT) {
        return;
    }
    value %= settings_choices(id);
    system[SAVED_GAUGE_OPTIONS] |= MENU_HAS_WRITTEN;
    if (id == CT_SETTING_BATTLE_GAUGE) {
        /* Off clears both layout bits; On keeps a stored layout 2. */
        if (value) {
            system[SAVED_GAUGE_OPTIONS] &= (uint8_t)~3u;
        } else if (!(system[SAVED_GAUGE_OPTIONS] & 3)) {
            system[SAVED_GAUGE_OPTIONS] |= 1;
        }
        return;
    }
    if (id == CT_SETTING_BATTLE_MODE) {
        value ^= 1;
    }
    if (id == CT_SETTING_TEXT_SPEED) {
        value = text_codes[value];
    }
    mask = (settings_choices(id) - 1u) << layout[id][1];
    byte = system + SAVED_BATTLE_OPTIONS + layout[id][0];
    *byte = (uint8_t)((*byte & ~mask) | (value << layout[id][1]));
}

int settings_input(CtSettingsMenu *menu, uint8_t *system, uint16_t pressed)
{
    unsigned id = menu->cursor, n = settings_choices(id);
    int toggle = id == CT_SETTING_BOSSES_3D || id == CT_SETTING_SCRIPT ||
                 id == CT_SETTING_AUTO_RUN;
    if (pressed & GAME_KEY_B) {
        menu_sound_select();
        return 1;
    }
    if ((pressed & GAME_KEY_DIRECTIONS) || (toggle && (pressed & GAME_KEY_A))) {
        menu_sound_select();
    }
    if (pressed & GAME_KEY_UP) {
        menu->cursor = (uint8_t)(id ? id - 1 : CT_SETTING_COUNT - 1);
    } else if (pressed & GAME_KEY_DOWN) {
        menu->cursor = (uint8_t)((id + 1) % CT_SETTING_COUNT);
    } else if ((pressed & (GAME_KEY_LEFT | GAME_KEY_RIGHT)) ||
               (toggle && (pressed & GAME_KEY_A))) {
        settings_set(system, id,
                     (settings_get(system, id) + ((pressed & GAME_KEY_LEFT) ? n - 1 : 1)) % n);
    }
    return 0;
}

void settings_new_game(uint8_t *system, int active)
{
    system[SAVED_BATTLE_OPTIONS] = (uint8_t)(active ? 0xC4 : 0x84);
    system[SAVED_SCREEN_OPTIONS] = DEFAULT_SCREEN_OPTIONS;
    system[SAVED_GAUGE_OPTIONS] = DEFAULT_GAUGE_OPTIONS;
}

void settings_loaded(uint8_t *system)
{
    /* Battle Gauge Off beside Text Speed Normal is also a zero $2992, so only
       two empty bytes tell such a file. */
    if (!system[SAVED_SCREEN_OPTIONS] && !system[SAVED_GAUGE_OPTIONS]) {
        system[SAVED_SCREEN_OPTIONS] = DEFAULT_SCREEN_OPTIONS;
        system[SAVED_GAUGE_OPTIONS] = DEFAULT_GAUGE_OPTIONS;
    }
}
