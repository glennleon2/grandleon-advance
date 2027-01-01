#include "extras.h"
#include "extras_content_assets.h"
#include "audio.h"
#include "game.h"
#include "music.h"
#include "settings.h"
#include "screen_map.h"
#include <string.h>

uint32_t extras_test_count, extras_test_fail_line;
static uint8_t test_song, commands[16][4];
static unsigned command_count;
static uint16_t menu_sound;
static unsigned menu_sounds;

/* How many menu sounds have been asked for. */
unsigned menu_test_sounds(void)
{
    return menu_sounds;
}

/* The core-test cartridge excludes the native audio mixer. Retain the exact
   queued requests so these tests can distinguish play/stop/restore and ensure
   an unavailable DS track never starts a substitute song. */
void audio_command(uint8_t command, uint8_t a, uint8_t b, uint8_t c)
{
    if (command == 0x18 || command == 0x19) {
        /* A menu's own sound: kept apart from the songs. */
        menu_sound = (uint16_t)(command << 8 | a);
        ++menu_sounds;
        return;
    }
    if (command_count < 16) {
        commands[command_count][0] = command;
        commands[command_count][1] = a;
        commands[command_count][2] = b;
        commands[command_count][3] = c;
    }
    ++command_count;
}

uint8_t audio_song(void)
{
    return test_song;
}

static uint8_t test_level = 0xFF, test_saved = 0xFF;

uint8_t audio_music_level(void)
{
    return test_level;
}

uint8_t audio_saved_song(void)
{
    return test_saved;
}

#define CHECK(c)                              \
    do {                                      \
        ++extras_test_count;                  \
        if (!(c)) {                           \
            extras_test_fail_line = __LINE__; \
            return 1;                         \
        }                                     \
    } while (0)

uint32_t extras_run_tests(void)
{
    CtExtrasState s = {0};
    unsigned i, mapped = CT_EXTRAS_NO_TRACK, unmapped = CT_EXTRAS_NO_TRACK;
    uint8_t flags[CT_EXTRAS_MUSIC_FLAGS_BYTES] = {0};
    extras_test_count = extras_test_fail_line = 0;
    command_count = 0;
    test_song = 7;
    {
        uint8_t first[CT_EXTRAS_MUSIC_FLAGS_BYTES] = {0};
        uint8_t second[CT_EXTRAS_MUSIC_FLAGS_BYTES] = {0};

        extras_register_song(first, 41);
        CHECK(first[2] == 2);
        extras_register_song(second, 41);
        CHECK(second[2] == 2);
        first[2] = 0;
        extras_register_song(first, 41);
        CHECK(first[2] == 2);
        extras_register_song(first, 78);
        CHECK(first[2] == 2 && first[4] == 128);
        extras_register_song(first, 255);
        extras_register_song(first, 255);
        extras_register_song(first, 0x129);
        CHECK(first[2] == 2 && first[4] == 128);
        extras_register_song(first, 41);
        CHECK(first[2] == 2 && first[4] == 128);
    }
    CHECK(ct_music_box_track_count == 69);
    for (i = 0; i < ct_music_box_track_count; i++) {
        if (extras_music_playable(i) && mapped == CT_EXTRAS_NO_TRACK) {
            mapped = i;
        }
        if (!extras_music_playable(i) && unmapped == CT_EXTRAS_NO_TRACK) {
            unmapped = i;
        }
    }
    CHECK(mapped != CT_EXTRAS_NO_TRACK && unmapped == CT_EXTRAS_NO_TRACK);
    unmapped = ct_music_box_track_count;
    for (i = 65; i < 69; i++) {
        CHECK(extras_music_playable(i) && ct_music_box_tracks[i].gba_song >= 92);
    }
    CHECK(!extras_music_playable(ct_music_box_track_count));
    extras_begin(&s, CT_EXTRAS_HOME, 2);
    CHECK(s.page == CT_EXTRAS_PAGE_HOME && s.selected_slot == 2 && !s.direct_entry);
    CHECK(s.previous_song == 7 && s.playing_slot == CT_EXTRAS_NO_TRACK && !command_count);
    CHECK(!extras_input(&s, GAME_KEY_UP) && s.cursor == CT_EXTRAS_HOME_COUNT - 1);
    CHECK(!extras_input(&s, GAME_KEY_DOWN) && s.cursor == 0);
    CHECK(extras_home_section(0) == CT_EXTRA_THEATER && extras_home_section(1) == CT_EXTRA_MUSIC &&
          extras_home_section(6) == CT_EXTRA_TREASURE && extras_home_section(7) == CT_EXTRA_COUNT);
    menu_sounds = 0;
    CHECK(!extras_input(&s, GAME_KEY_DOWN) && s.cursor == 1);
    CHECK(menu_sounds == 1 && menu_sound == 0x1800);
    CHECK(!extras_input(&s, GAME_KEY_A) && s.page == CT_EXTRAS_PAGE_HOME &&
          s.message == CT_EXTRAS_UNDISCOVERED);
    CHECK(menu_sounds == 2 && menu_sound == 0x1801);
    flags[0] = 1;
    extras_set_music_flags(&s, flags);
    CHECK(!extras_input(&s, GAME_KEY_A) && s.page == CT_EXTRAS_PAGE_MUSIC && s.audio_owned);
    CHECK(command_count == 1 && commands[0][0] == 0xF1);
    CHECK(!extras_music_discovered(&s, 46) &&
          !extras_music_discovered(&s, 47)); /* "Singing Mountain" */
    flags[0] = 0;
    extras_set_music_flags(&s, flags);
    CHECK(!extras_music_discovered(&s, mapped) &&
          !extras_music_discovered(&s, ct_music_box_track_count));
    s.cursor = (uint16_t)mapped;
    command_count = 0;
    CHECK(!extras_input(&s, GAME_KEY_A) && s.message == CT_EXTRAS_UNDISCOVERED && !command_count);
    flags[ct_music_box_tracks[mapped].source_index >> 3] =
        (uint8_t)(1u << (ct_music_box_tracks[mapped].source_index & 7));
    extras_set_music_flags(&s, flags);
    CHECK(extras_music_discovered(&s, mapped) && !extras_music_discovered(&s, unmapped));
    for (i = 0; i < CT_EXTRAS_MUSIC_FLAGS_BYTES; i++) {
        flags[i] = 0xFF;
    }
    extras_set_music_flags(&s, flags);
    s.cursor = 0;
    CHECK(!extras_input(&s, GAME_KEY_UP) && s.cursor == 68 && s.scroll == 61);
    CHECK(!extras_input(&s, GAME_KEY_DOWN) && s.cursor == 0 && s.scroll == 0);
    CHECK(!extras_input(&s, GAME_KEY_R) && s.cursor == 8 && s.scroll == 8);
    CHECK(!extras_input(&s, GAME_KEY_L) && s.cursor == 0 && s.scroll == 0);
    s.cursor = (uint16_t)mapped;
    command_count = 0;
    CHECK(!extras_input(&s, GAME_KEY_A) && s.playing_slot == mapped &&
          s.message == CT_EXTRAS_PLAYING);
    CHECK(command_count == 3 && commands[0][0] == 0xF1 && commands[1][0] == 0x81 &&
          commands[1][2] == 0xFF);
    CHECK(commands[2][0] == 0x10 && commands[2][1] == ct_music_box_tracks[mapped].gba_song);
    command_count = 0;
    s.cursor = (uint16_t)unmapped;
    CHECK(!extras_input(&s, GAME_KEY_A) && s.message == CT_EXTRAS_UNDISCOVERED &&
          s.playing_slot == mapped);
    CHECK(!command_count);
    CHECK(!extras_input(&s, GAME_KEY_SELECT) && s.playing_slot == mapped && !command_count);
    s.cursor = (uint16_t)mapped;
    CHECK(!extras_input(&s, GAME_KEY_A) && s.message == CT_EXTRAS_STOPPED &&
          s.playing_slot == CT_EXTRAS_NO_TRACK);
    CHECK(command_count == 1 && commands[0][0] == 0xF1);
    command_count = 0;
    CHECK(!extras_input(&s, GAME_KEY_B | GAME_KEY_A) && s.page == CT_EXTRAS_PAGE_HOME &&
          s.cursor == 1);
    CHECK(command_count == 3 && commands[0][0] == 0xF1 && commands[1][0] == 0x10 &&
          commands[1][1] == 7);
    CHECK(commands[2][0] == 0x81 && commands[2][2] == 0xFF);
    CHECK(!s.audio_owned && s.playing_slot == CT_EXTRAS_NO_TRACK);
    command_count = 0;
    CHECK(extras_input(&s, GAME_KEY_B) && !command_count);
    extras_begin(&s, CT_EXTRA_BESTIARY, 1);
    CHECK(s.direct_entry && s.root == CT_EXTRA_BESTIARY && s.page == CT_EXTRAS_PAGE_LIST &&
          s.selected_slot == 1);
    CHECK(extras_entry_count(&s) == 247 && !extras_entry_discovered(&s, 0));
    CHECK(!extras_tab_count(&s) && !extras_input(&s, GAME_KEY_R) && s.cursor == 8 && s.scroll == 8);
    CHECK(!extras_input(&s, GAME_KEY_L) && !s.cursor && !s.scroll);
    CHECK(!extras_input(&s, GAME_KEY_A) && s.page == CT_EXTRAS_PAGE_LIST &&
          s.message == CT_EXTRAS_UNDISCOVERED);
    {
        /* The same refusal again leaves the drawn page alone. */
        uint32_t drawn = s.revision;
        CHECK(!extras_input(&s, GAME_KEY_A) && s.revision == drawn);
    }
    {
        uint8_t collection[CT_EXTRAS_COLLECTION_BYTES] = {0};
        char line[CT_EXTRAS_LINE_BYTES];
        const CtExtrasEntry *entry = extras_entry(&s, 0);
        unsigned id = entry->discovery_index;
        extras_register_enemy(collection, id);
        extras_set_collection_flags(&s, collection);
        CHECK(extras_entry_discovered(&s, 0) &&
              !extras_entry_discovered(&s, ct_extras_enemy_count));
        CHECK(!extras_input(&s, GAME_KEY_A) && s.page == CT_EXTRAS_PAGE_DETAIL);
        CHECK(extras_tab_count(&s) == 3 && !s.tab && extras_page_pictured(&s));
        CHECK(extras_page_line_count(&s, entry) == 10 && extras_page_line(&s, entry, 0, line));
        CHECK(line[0] == 'H' && line[1] == 'P' && line[2] == '\t' &&
              !extras_page_line(&s, entry, 10, line) && !line[0]);
        CHECK(!extras_input(&s, GAME_KEY_RIGHT) && !s.tab && !extras_input(&s, GAME_KEY_LEFT) &&
              !s.tab);
        CHECK(!extras_input(&s, GAME_KEY_R) && s.tab == 1 && extras_page_line(&s, entry, 0, line));
        CHECK(line[0] == CT_EXTRAS_HEADING);
        CHECK(!extras_input(&s, GAME_KEY_R) && s.tab == 2 && !extras_input(&s, GAME_KEY_R) &&
              !s.tab);
        CHECK(!extras_input(&s, GAME_KEY_L) && s.tab == 2 && !extras_input(&s, GAME_KEY_A) &&
              s.tab == 2);
        /* A page that fits does not scroll, and an idle key draws nothing. */
        s.tab = 0;
        i = s.revision;
        CHECK(!extras_input(&s, GAME_KEY_DOWN) && !s.detail_line && s.revision == i);
        /* Held keys turn the lines of a long page, never the entry. */
        CHECK(!extras_repeating_keys(&s));
        /* Up and Down pass to the next entry known, at the same tab. */
        extras_register_enemy(collection, ct_extras_enemies[9].discovery_index);
        extras_set_collection_flags(&s, collection);
        s.tab = 1;
        CHECK(!extras_input(&s, GAME_KEY_DOWN) && s.cursor == 9 && s.tab == 1 && s.scroll == 2);
        CHECK(s.page == CT_EXTRAS_PAGE_DETAIL && !extras_input(&s, GAME_KEY_DOWN) && !s.cursor &&
              !s.scroll);
        CHECK(!extras_input(&s, GAME_KEY_UP) && s.cursor == 9 && !extras_input(&s, GAME_KEY_UP) &&
              !s.cursor);
        CHECK(!extras_input(&s, GAME_KEY_B | GAME_KEY_A) && s.page == CT_EXTRAS_PAGE_LIST);
        extras_register_enemy(collection, 216);
        CHECK((collection[215 >> 3] & (1u << (215 & 7))) &&
              (collection[216 >> 3] & (1u << (216 & 7))));
        extras_begin(&s, CT_EXTRA_ITEMS, 1);
        extras_set_collection_flags(&s, collection);
        CHECK(extras_entry_count(&s) == 264 && !extras_entry_discovered(&s, 0));
        entry = extras_entry(&s, 0);
        id = entry->discovery_index;
        collection[CT_EXTRAS_ITEM_FLAGS_OFFSET + (id >> 3)] |= (uint8_t)(1u << (id & 7));
        extras_set_collection_flags(&s, collection);
        CHECK(extras_entry_discovered(&s, 0));

        enum { DREAM_EPILOGUE_ROW = 12 };

        extras_begin(&s, CT_EXTRA_ENDINGS, 1);
        CHECK(extras_entry_count(&s) == 13);
        entry = extras_entry(&s, DREAM_EPILOGUE_ROW);
        CHECK(entry && !strcmp(entry->name, "Dream's Epilogue"));
        CHECK(!extras_entry_discovered(&s, DREAM_EPILOGUE_ROW));
        s.cursor = DREAM_EPILOGUE_ROW;
        CHECK(!extras_input(&s, GAME_KEY_A) && s.page == CT_EXTRAS_PAGE_LIST &&
              s.message == CT_EXTRAS_UNDISCOVERED);
        collection[CT_EXTRAS_ENDING_FLAGS_OFFSET + 1] = 0x10;
        extras_set_collection_flags(&s, collection);
        CHECK(extras_entry_discovered(&s, DREAM_EPILOGUE_ROW));
        CHECK(!extras_input(&s, GAME_KEY_A) && s.page == CT_EXTRAS_PAGE_DETAIL);
        CHECK(!extras_input(&s, GAME_KEY_B) && s.page == CT_EXTRAS_PAGE_LIST);
    }
    command_count = 0;
    CHECK(extras_input(&s, GAME_KEY_B | GAME_KEY_A) && !command_count);
    {
        enum { BATTLE_2 = 81, BATTLE_2_ROW = 33 };

        CHECK(ct_music_box_tracks[BATTLE_2_ROW].gba_song == BATTLE_2);
        /* The Bestiary saves the caller's song and returns it at its level. */
        test_level = 0x60;
        command_count = 0;
        extras_begin(&s, CT_EXTRA_BESTIARY, 1);
        CHECK(command_count == 2 && commands[0][0] == 0x14 && commands[0][1] == BATTLE_2);
        CHECK(commands[1][0] == 0x81 && !commands[1][1] && commands[1][2] == 0xFF);
        for (i = 0; i < ct_music_box_track_count; i++) {
            CHECK(!!extras_music_discovered(&s, i) == (i == BATTLE_2_ROW));
        }
        command_count = 0;
        CHECK(extras_input(&s, GAME_KEY_B) && command_count == 3 && !s.audio_owned);
        CHECK(commands[0][0] == 0xF1 && commands[1][0] == 0x10 && commands[1][1] == 7);
        CHECK(commands[2][0] == 0x81 && commands[2][1] == 16 && commands[2][2] == 0x60);
        /* A song a script saved keeps the driver's only saved place. */
        test_saved = 12;
        command_count = 0;
        extras_begin(&s, CT_EXTRA_BESTIARY, 1);
        CHECK(commands[0][0] == 0x10 && commands[0][1] == BATTLE_2);
        test_saved = 0xFF;
        /* Music on its way to silence does not come back. */
        test_level = 0;
        command_count = 0;
        extras_begin(&s, CT_EXTRA_BESTIARY, 1);
        CHECK(commands[0][0] == 0x10);
        command_count = 0;
        CHECK(extras_input(&s, GAME_KEY_B) && command_count == 2);
        CHECK(commands[0][0] == 0xF1 && commands[1][0] == 0x81 && !commands[1][2]);
        test_level = 0xFF;
    }
    test_song = 0xFF;
    extras_begin(&s, CT_EXTRA_MUSIC, 99);
    command_count = 0;
    CHECK(s.selected_slot == 0 && s.direct_entry && s.audio_owned);
    CHECK(extras_input(&s, GAME_KEY_B) && command_count == 2 && commands[0][0] == 0xF1 &&
          commands[1][0] == 0x81);
    {
        uint8_t view[22] = {0}, collection[94] = {0};
        extras_begin(&s, CT_EXTRAS_HOME, 0);
        CHECK(extras_section_unlocked(&s, CT_EXTRA_THEATER));
        CHECK(!extras_section_unlocked(&s, CT_EXTRA_ART) &&
              !extras_section_unlocked(&s, CT_EXTRA_DOJO));
        for (i = 0; i < 9; i++) {
            flags[i] = 0;
        }
        for (i = 0; i < 20; i++) {
            flags[i >> 3] |= (uint8_t)(1u << (i & 7));
        }
        extras_refresh_view_flags(view, collection, flags);
        CHECK(!(view[2] & (1u << 7)));
        flags[20 >> 3] |= (uint8_t)(1u << (20 & 7));
        extras_refresh_view_flags(view, collection, flags);
        CHECK(view[2] & (1u << 7));
        CHECK(!view[21]);
        collection[154 >> 3] |= (uint8_t)(1u << (154 & 7));
        extras_refresh_view_flags(view, collection, flags);
        CHECK(!view[21]);
        collection[188 >> 3] |= (uint8_t)(1u << (188 & 7));
        extras_refresh_view_flags(view, collection, flags);
        CHECK(view[21] == 1);
        CHECK(!(view[CT_EXTRAS_VISIT_ERA_BIT >> 3] >> (CT_EXTRAS_VISIT_ERA_BIT & 7) & 1));
        extras_register_enemy(collection, 380);
        extras_refresh_view_flags(view, collection, flags);
        CHECK(view[CT_EXTRAS_VISIT_ERA_BIT >> 3] >> (CT_EXTRAS_VISIT_ERA_BIT & 7) & 1);
        extras_set_view_flags(&s, view);
        s.cursor = 6;
        CHECK(!extras_input(&s, GAME_KEY_A) && s.page == CT_EXTRAS_PAGE_LIST &&
              extras_entry_count(&s) == CT_EXTRAS_ERAS);
        CHECK(!strcmp(extras_list_title(&s), "Treasure Atlas"));
        CHECK(!extras_input(&s, GAME_KEY_A) && s.page == CT_EXTRAS_PAGE_ATLAS_LIST &&
              extras_entry_count(&s) == 16);
        CHECK(!strcmp(extras_list_title(&s), "Prehistory"));
        /* Every listed room holds a treasure. */
        for (i = 0; i < extras_entry_count(&s); ++i) {
            CHECK(extras_atlas_map(&s, i)->point_count);
        }
        CHECK(!extras_input(&s, GAME_KEY_A) && s.page == CT_EXTRAS_PAGE_ATLAS_MAP);
        CHECK(!extras_input(&s, GAME_KEY_B) && s.page == CT_EXTRAS_PAGE_ATLAS_LIST);
        CHECK(!extras_input(&s, GAME_KEY_B) && s.page == CT_EXTRAS_PAGE_LIST);
        view[6] = 1;
        extras_begin(&s, CT_EXTRA_DOJO, 0);
        extras_set_view_flags(&s, view);
        CHECK(extras_entry_count(&s) == 116 && extras_entry_discovered(&s, 0) &&
              !extras_entry_discovered(&s, 1));
        {
            enum {
                USERS = 3,
                LAST_SINGLE = 55,
                FIRST_DUAL = 56,
                FIRST_TRIPLE = 101,
                MARLE = 1,
                LUCCA = 2
            };

            uint8_t users[USERS];
            CHECK(extras_tab_count(&s) == 3 && !extras_open_tab(&s));
            CHECK(!extras_input(&s, GAME_KEY_RIGHT) && s.cursor == 8 && s.scroll == 8 &&
                  !extras_open_tab(&s));
            CHECK(!extras_input(&s, GAME_KEY_R) && s.cursor == FIRST_DUAL &&
                  s.scroll == FIRST_DUAL);
            CHECK(extras_open_tab(&s) == 1);
            CHECK(!extras_input(&s, GAME_KEY_UP) && s.cursor == LAST_SINGLE &&
                  s.scroll == LAST_SINGLE - 7);
            CHECK(!extras_input(&s, GAME_KEY_L) && s.cursor == FIRST_TRIPLE &&
                  s.scroll == FIRST_TRIPLE);
            CHECK(!extras_input(&s, GAME_KEY_R) && !s.cursor && !s.scroll);
            CHECK(extras_tech_users(extras_entry(&s, 0), users, USERS) == 1 && !users[0]);
            CHECK(extras_tech_users(extras_entry(&s, FIRST_DUAL), users, USERS) == 2 && !users[0] &&
                  users[1] == MARLE);
            CHECK(extras_tech_users(extras_entry(&s, FIRST_TRIPLE), users, USERS) == 3);
            CHECK(!users[0] && users[1] == MARLE && users[2] == LUCCA);
        }
        CHECK(!extras_input(&s, GAME_KEY_A) && s.page == CT_EXTRAS_PAGE_DETAIL);
        CHECK(extras_tab_count(&s) == 0 && extras_page_pictured(&s));
        {
            enum { CRONO, MARLE };

            static const char names[CT_EXTRAS_NAMES][CT_EXTRAS_NAME_BYTES] = {"Crono", "Nadia1"};
            static const char text[] = {
                CT_EXTRAS_NAME_FIRST + MARLE, '-', CT_EXTRAS_NAME_FIRST + CRONO, '\n', 'x', 0};
            char line[CT_EXTRAS_LINE_BYTES];
            extras_set_names(&s, names);
            CHECK(extras_expand(&s, text, line) == 12 && !strcmp(line, "Nadia1-Crono"));
            CHECK(extras_page_line(&s, extras_entry(&s, 0), 1, line) && line[5] == 'o' &&
                  line[6] == '\t');
        }
        {
            enum { SNES_SCRIPT = 1u << CT_SCRIPT_BIT };

            char line[CT_EXTRAS_LINE_BYTES];
            extras_set_translation(&s, 0);
            (void)extras_expand(&s, "Mid-Potion", line);
            CHECK(!strcmp(line, "Mid-Potion"));
            extras_set_translation(&s, SNES_SCRIPT);
            CHECK(extras_expand(&s, "\020 Mid-Potion", line) == 11 &&
                  !strcmp(line, "\020 Mid Tonic"));
            (void)extras_expand(&s, "Barrier Ring + Speed Ring", line);
            CHECK(!strcmp(line, "Wall Ring + Dash Ring"));
            (void)extras_expand(&s, "Soyabane II, 2 Potions, Potionsmith", line);
            CHECK(!strcmp(line, "Slasher 2, 2 Tonics, Potionsmith"));
            (void)extras_expand(&s, "Shield Cloak", line);
            CHECK(!strcmp(line, "Shield Cloak"));
            s.root = CT_EXTRA_DOJO;
            (void)extras_expand(&s, extras_entry(&s, 115)->name, line);
            CHECK(!strcmp(line, "Mastermune"));
            (void)extras_expand(&s, "Gran and Leon", line);
            CHECK(!strcmp(line, "Masa and Mune"));
            s.root = CT_EXTRA_MUSIC;
            (void)extras_expand(&s, "Chrono Trigger", line);
            CHECK(!strcmp(line, "Chrono Trigger"));
        }
    }
    {
        uint8_t view[22] = {0}, collection[94] = {0}, learned[71] = {0}, roster[9];
        for (i = 0; i < 9; i++) {
            roster[i] = 0x80;
        }
        roster[0] = 0;
        learned[0] = 0x80;
        learned[6] = 0xFF;
        extras_collect_snapshot(view, learned, roster, collection, flags, 0);
        CHECK((view[6] & 1) && !view[12]);
        CHECK((view[2] & 1) && !(view[2] & (1u << 6)));
        roster[1] = 6;
        extras_collect_snapshot(view, learned, roster, collection, flags, 0);
        CHECK(view[12] == 0xFF && (view[2] & (1u << 6)));
    }
    {
        enum {
            OPENING_ROW = 0,
            ROBO_ROW = 1,
            AYLA_ROW = 2,
            PROPHECY_ROW = 7,
            WEDDING_ROW = 8,
            EPILOGUE_ROW = 9
        };

        uint8_t view[CT_EXTRAS_VIEW_FLAGS_BYTES] = {0},
                collection[CT_EXTRAS_COLLECTION_BYTES] = {0};
        uint8_t learned[71] = {0}, roster[9];
        memset(roster, 0x80, sizeof(roster));
        extras_begin(&s, CT_EXTRAS_HOME, 0);
        CHECK(s.movie == CT_EXTRAS_NO_MOVIE);
        CHECK(!extras_input(&s, GAME_KEY_A) && s.root == CT_EXTRA_THEATER &&
              s.page == CT_EXTRAS_PAGE_LIST);
        CHECK(extras_entry_count(&s) == 10 && extras_entry_discovered(&s, OPENING_ROW));
        for (i = 1; i < 10; i++) {
            CHECK(!extras_entry_discovered(&s, i));
        }
        s.cursor = ROBO_ROW;
        CHECK(!extras_input(&s, GAME_KEY_A) && s.movie == CT_EXTRAS_NO_MOVIE &&
              s.message == CT_EXTRAS_UNDISCOVERED);
        /* The story counter discovers a movie only once its scene has passed. */
        extras_collect_snapshot(view, learned, roster, collection, flags, 59);
        extras_set_view_flags(&s, view);
        CHECK(!extras_entry_discovered(&s, ROBO_ROW));
        extras_collect_snapshot(view, learned, roster, collection, flags, 60);
        extras_set_view_flags(&s, view);
        CHECK(extras_entry_discovered(&s, ROBO_ROW) && !extras_entry_discovered(&s, AYLA_ROW));
        CHECK(!extras_input(&s, GAME_KEY_A) && s.movie == 3 && s.page == CT_EXTRAS_PAGE_LIST);
        extras_collect_snapshot(view, learned, roster, collection, flags, 205);
        extras_set_view_flags(&s, view);
        CHECK(extras_entry_discovered(&s, PROPHECY_ROW) &&
              !extras_entry_discovered(&s, WEDDING_ROW));
        /* An ending implies the whole story; two endings have their own movie. */
        memset(view, 0, sizeof(view));
        collection[CT_EXTRAS_ENDING_FLAGS_OFFSET] = 1;
        extras_refresh_view_flags(view, collection, flags);
        extras_set_view_flags(&s, view);
        CHECK(extras_entry_discovered(&s, PROPHECY_ROW) &&
              extras_entry_discovered(&s, WEDDING_ROW));
        CHECK(!extras_entry_discovered(&s, EPILOGUE_ROW));
        collection[CT_EXTRAS_ENDING_FLAGS_OFFSET + 1] = 0x10;
        extras_refresh_view_flags(view, collection, flags);
        extras_set_view_flags(&s, view);
        CHECK(extras_entry_discovered(&s, EPILOGUE_ROW));
        extras_begin(&s, CT_EXTRAS_HOME, 0);
        extras_open_theater(&s, 9, 2);
        CHECK(s.root == CT_EXTRA_THEATER && s.cursor == 9 && s.scroll == 2);
        CHECK(!extras_input(&s, GAME_KEY_B) && s.page == CT_EXTRAS_PAGE_HOME && s.cursor == 0);
        extras_open_theater(&s, 10, 2);
        CHECK(!s.cursor && !s.scroll);
    }
    {
        static const uint16_t packet[] = {2,  11, 3,  11, 12,         13, 0x8000 | 4,
                                          99, 2,  21, 22, 0x8000 | 9, 7};
        static const uint16_t original[] = {11, 12, 13, 99, 99, 99, 99, 21, 22};
        uint16_t out[9];
        unsigned start, n, k;
        for (start = 0; start < 9; start++) {
            for (n = 1; n <= 9 - start; n++) {
                screen_map_copy(packet, 0, start, out, n);
                for (k = 0; k < n; k++) {
                    CHECK(out[k] == original[start + k]);
                }
            }
        }
        screen_map_copy(packet, 1, 0, out, 9);
        for (k = 0; k < 9; k++) {
            CHECK(out[k] == 7);
        }
    }
    return 0;
}
