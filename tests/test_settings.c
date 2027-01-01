#include "settings.h"
#include "game.h"
uint32_t settings_test_count, settings_test_fail_line;
#define CHECK(c)                                \
    do {                                        \
        ++settings_test_count;                  \
        if (!(c)) {                             \
            settings_test_fail_line = __LINE__; \
            return 1;                           \
        }                                       \
    } while (0)
static uint8_t system[0x3000];

uint32_t settings_run_tests(void)
{
    CtSettingsMenu menu = {0};
    unsigned i;
    settings_test_count = settings_test_fail_line = 0;
    for (i = 0; i < sizeof system; i++) {
        system[i] = 0;
    }
    /* New Game matches the original configuration bytes. */
    settings_new_game(system, 1);
    CHECK(system[0x2990] == 0xC4 && system[0x2991] == 0xA0 && system[0x2992] == 0x01);
    CHECK(settings_get(system, CT_SETTING_BATTLE_MODE) == 0 &&
          settings_get(system, CT_SETTING_BATTLE_SPEED) == 4);
    CHECK(settings_get(system, CT_SETTING_MESSAGE_SPEED) == 4 &&
          settings_get(system, CT_SETTING_TEXT_SPEED) == CT_TEXT_NORMAL);
    CHECK(settings_get(system, CT_SETTING_SOUND) == 0 &&
          settings_get(system, CT_SETTING_WINDOW_COLOR) == 0);
    CHECK(!settings_get(system, CT_SETTING_BATTLE_CURSOR) &&
          settings_get(system, CT_SETTING_SKILL_CURSOR));
    CHECK(!settings_get(system, CT_SETTING_MENU_CURSOR) &&
          settings_get(system, CT_SETTING_SKILL_INFO));
    CHECK(settings_bosses_3d(system) && !settings_get(system, CT_SETTING_BOSSES_3D));
    settings_set(system, CT_SETTING_BOSSES_3D, 1);
    CHECK(!settings_bosses_3d(system) && settings_get(system, CT_SETTING_BOSSES_3D) == 1);
    settings_loaded(system);
    CHECK(!settings_bosses_3d(system));
    CHECK(!settings_get(system, CT_SETTING_AUTO_RUN));
    menu.cursor = CT_SETTING_AUTO_RUN;
    CHECK(!settings_input(&menu, system, GAME_KEY_A));
    CHECK(settings_get(system, CT_SETTING_AUTO_RUN));
    settings_loaded(system);
    CHECK(settings_get(system, CT_SETTING_AUTO_RUN));
    settings_set(system, CT_SETTING_AUTO_RUN, 0);
    menu.cursor = CT_SETTING_BOSSES_3D;
    CHECK(!settings_input(&menu, system, GAME_KEY_A) && settings_bosses_3d(system));
    CHECK(!settings_input(&menu, system, GAME_KEY_RIGHT) && !settings_bosses_3d(system));
    menu.cursor = 0;
    settings_new_game(system, 0);
    CHECK(system[0x2990] == 0x84 && settings_get(system, CT_SETTING_BATTLE_MODE) == 1);
    /* Each option writes only its own original bits. */
    settings_new_game(system, 1);
    settings_set(system, CT_SETTING_BATTLE_SPEED, 7);
    CHECK(system[0x2990] == 0xC7);
    settings_set(system, CT_SETTING_SOUND, 1);
    CHECK(system[0x2990] == 0xCF);
    settings_set(system, CT_SETTING_MENU_CURSOR, 1);
    CHECK(system[0x2990] == 0xEF);
    settings_set(system, CT_SETTING_BATTLE_MODE, 1);
    CHECK(system[0x2990] == 0xAF);
    settings_set(system, CT_SETTING_SKILL_INFO, 0);
    CHECK(system[0x2990] == 0x2F);
    settings_set(system, CT_SETTING_WINDOW_COLOR, 5);
    CHECK(system[0x2991] == 0xA5);
    settings_set(system, CT_SETTING_MESSAGE_SPEED, 0);
    CHECK(system[0x2991] == 0x85);
    settings_set(system, CT_SETTING_BATTLE_CURSOR, 1);
    CHECK(system[0x2991] == 0xC5);
    settings_set(system, CT_SETTING_SKILL_CURSOR, 0);
    CHECK(system[0x2991] == 0x45);
    /* Battle Gauge: $2992 bits 0-1, On listed first; layout 2 reads On. */
    CHECK(settings_get(system, CT_SETTING_BATTLE_GAUGE) == 0);
    settings_set(system, CT_SETTING_BATTLE_GAUGE, 1);
    CHECK(system[0x2992] == 0x80);
    settings_set(system, CT_SETTING_BATTLE_GAUGE, 0);
    CHECK(system[0x2992] == 0x81);
    system[0x2992] = 0x02;
    CHECK(settings_get(system, CT_SETTING_BATTLE_GAUGE) == 0);
    settings_set(system, CT_SETTING_BATTLE_GAUGE, 0);
    CHECK(system[0x2992] == 0x82);
    system[0x2992] = 0x01;
    /* Text speed lives in $2992 bits 4-5 beside the gauge bits. */
    settings_set(system, CT_SETTING_TEXT_SPEED, CT_TEXT_SLOW);
    CHECK(system[0x2992] == 0xB1);
    settings_set(system, CT_SETTING_TEXT_SPEED, CT_TEXT_INSTANT);
    CHECK(system[0x2992] == 0xA1);
    CHECK(settings_get(system, CT_SETTING_TEXT_SPEED) == CT_TEXT_INSTANT);
    /* Portraits: on unless $2992 bit 6 is set, so older saves show them. */
    CHECK(settings_get(system, CT_SETTING_PORTRAITS) == 0);
    settings_set(system, CT_SETTING_PORTRAITS, 1);
    CHECK(system[0x2992] == 0xE1 && settings_get(system, CT_SETTING_PORTRAITS) == 1);
    settings_set(system, CT_SETTING_PORTRAITS, 0);
    CHECK(system[0x2992] == 0xA1);
    CHECK(!settings_get(system, CT_SETTING_SCRIPT));
    menu.cursor = CT_SETTING_SCRIPT;
    CHECK(!settings_input(&menu, system, GAME_KEY_A));
    settings_loaded(system);
    CHECK(system[0x2992] == 0xA9 && settings_get(system, CT_SETTING_SCRIPT));
    CHECK(!settings_input(&menu, system, GAME_KEY_LEFT));
    CHECK(system[0x2992] == 0xA1);
    menu.cursor = 0;
    /* A loaded file keeps its choices; one without the two bytes gets the defaults. */
    settings_new_game(system, 1);
    settings_set(system, CT_SETTING_WINDOW_COLOR, 3);
    settings_set(system, CT_SETTING_MESSAGE_SPEED, 1);
    system[0x2992] = 0x00;
    settings_loaded(system);
    CHECK(system[0x2991] == 0x8B && system[0x2992] == 0x00);
    settings_set(system, CT_SETTING_WINDOW_COLOR, 0);
    settings_set(system, CT_SETTING_MESSAGE_SPEED, 0);
    settings_set(system, CT_SETTING_SKILL_CURSOR, 0);
    settings_set(system, CT_SETTING_BATTLE_GAUGE, 1);
    settings_loaded(system);
    CHECK(system[0x2991] == 0x00 && system[0x2992] == 0x80);
    system[0x2992] = 0x00;
    settings_loaded(system);
    CHECK(system[0x2991] == 0xA0 && system[0x2992] == 0x01);
    /* Menu: Up/Down wrap over the options, Left/Right wrap the value. */
    settings_new_game(system, 1);
    CHECK(!settings_input(&menu, system, GAME_KEY_UP) && menu.cursor == CT_SETTING_COUNT - 1);
    CHECK(!settings_input(&menu, system, GAME_KEY_DOWN) && menu.cursor == 0);
    CHECK(!settings_input(&menu, system, GAME_KEY_RIGHT) &&
          settings_get(system, CT_SETTING_BATTLE_MODE) == 1);
    CHECK(!settings_input(&menu, system, GAME_KEY_RIGHT) &&
          settings_get(system, CT_SETTING_BATTLE_MODE) == 0);
    menu.cursor = CT_SETTING_BATTLE_SPEED;
    CHECK(!settings_input(&menu, system, GAME_KEY_LEFT) &&
          settings_get(system, CT_SETTING_BATTLE_SPEED) == 3);
    menu.cursor = CT_SETTING_WINDOW_COLOR;
    CHECK(!settings_input(&menu, system, GAME_KEY_LEFT) &&
          settings_get(system, CT_SETTING_WINDOW_COLOR) == 7);
    CHECK(settings_input(&menu, system, GAME_KEY_B));
    return 0;
}
