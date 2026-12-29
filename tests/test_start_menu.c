#include "start_menu.h"
#include "game.h"
uint32_t start_menu_test_count, start_menu_test_fail_line;
#define CHECK(c)                                  \
    do {                                          \
        ++start_menu_test_count;                  \
        if (!(c)) {                               \
            start_menu_test_fail_line = __LINE__; \
            return 1;                             \
        }                                         \
    } while (0)

uint32_t start_menu_run_tests(void)
{
    CtStartMenu menu;
    CtSaveMenu files;
    start_menu_test_count = start_menu_test_fail_line = 0;
    start_menu_begin(&menu, 0, 0);
    CHECK(menu.cursor == 0 && !menu.valid_mask);
    CHECK(start_menu_input(&menu, GAME_KEY_A) == CT_START_NEW_GAME);
    CHECK(start_menu_input(&menu, GAME_KEY_DOWN | GAME_KEY_A) == CT_START_NEW_GAME &&
          menu.cursor == 0);
    CHECK(start_menu_input(&menu, GAME_KEY_UP | GAME_KEY_A) == CT_START_NEW_GAME &&
          menu.cursor == 0);
    start_menu_begin(&menu, 5, 0);
    CHECK(menu.cursor == 1 && menu.valid_mask == 5 && !menu.plus_mask);
    CHECK(start_menu_input(&menu, GAME_KEY_A) == CT_START_CONTINUE && start_menu_slot(&menu) == 0);
    CHECK(start_menu_input(&menu, GAME_KEY_DOWN | GAME_KEY_A) == CT_START_CONTINUE &&
          menu.cursor == 3 && start_menu_slot(&menu) == 2);
    CHECK(start_menu_input(&menu, GAME_KEY_DOWN) == CT_START_NONE && menu.cursor == 0);
    CHECK(start_menu_input(&menu, GAME_KEY_B) == CT_START_TITLE);
    start_menu_begin(&menu, 7, 7);
    CHECK(menu.plus_mask == 7);
    menu.cursor = 3;
    CHECK(start_menu_input(&menu, GAME_KEY_DOWN) == CT_START_NONE && menu.cursor == 0);
    CHECK(start_menu_input(&menu, GAME_KEY_RIGHT | GAME_KEY_A) == CT_START_NONE &&
          menu.cursor == 1 && menu.plus_select);
    CHECK(start_menu_input(&menu, GAME_KEY_DOWN | GAME_KEY_A) == CT_START_NEW_GAME_PLUS &&
          menu.cursor == 2 && start_menu_slot(&menu) == 1);
    CHECK(start_menu_input(&menu, GAME_KEY_B) == CT_START_NONE && menu.cursor == 4 &&
          !menu.plus_select);
    CHECK(start_menu_input(&menu, GAME_KEY_LEFT | GAME_KEY_A) == CT_START_NEW_GAME &&
          menu.cursor == 0);
    CHECK(start_menu_input(&menu, GAME_KEY_LEFT) == CT_START_NONE && menu.cursor == 5);
    CHECK(start_menu_input(&menu, GAME_KEY_RIGHT | GAME_KEY_DOWN) == CT_START_NONE &&
          menu.cursor == 0);
    start_menu_begin(&menu, 0, 7);
    CHECK(!menu.plus_mask);
    CHECK(start_menu_input(&menu, GAME_KEY_RIGHT) == CT_START_NONE && !menu.cursor);
    start_menu_begin(&menu, 5, 5);
    menu.cursor = 0;
    CHECK(start_menu_input(&menu, GAME_KEY_RIGHT) == CT_START_NONE && menu.cursor == 4);
    CHECK(start_menu_input(&menu, GAME_KEY_RIGHT) == CT_START_NONE &&
          menu.cursor == CT_START_CURSOR_ARENA);
    CHECK(start_menu_input(&menu, GAME_KEY_A) == CT_START_NONE &&
          menu.plus_select == CT_START_PICK_ARENA);
    CHECK(start_menu_input(&menu, GAME_KEY_DOWN | GAME_KEY_A) == CT_START_ARENA &&
          start_menu_slot(&menu) == 2);
    CHECK(start_menu_input(&menu, GAME_KEY_B) == CT_START_NONE &&
          menu.cursor == CT_START_CURSOR_ARENA && !menu.plus_select);
    CHECK(start_menu_input(&menu, GAME_KEY_RIGHT) == CT_START_NONE &&
          menu.cursor == CT_START_CURSOR_EXTRAS);
    CHECK(start_menu_input(&menu, GAME_KEY_A) == CT_START_NONE && menu.plus_select == 2 &&
          menu.cursor == 1);
    CHECK(start_menu_input(&menu, GAME_KEY_DOWN | GAME_KEY_A) == CT_START_EXTRAS &&
          start_menu_slot(&menu) == 2);
    CHECK(start_menu_input(&menu, GAME_KEY_B | GAME_KEY_A) == CT_START_NONE && menu.cursor == 5 &&
          !menu.plus_select);
    start_menu_begin(&menu, 5, 5);
    menu.cursor = 4;
    CHECK(start_menu_input(&menu, GAME_KEY_A) == CT_START_NONE && menu.plus_select &&
          menu.cursor == 1);
    CHECK(start_menu_input(&menu, GAME_KEY_DOWN | GAME_KEY_A) == CT_START_NEW_GAME_PLUS &&
          start_menu_slot(&menu) == 2);
    CHECK(start_menu_input(&menu, GAME_KEY_DOWN) == CT_START_NONE && menu.cursor == 1);
    CHECK(start_menu_input(&menu, GAME_KEY_UP) == CT_START_NONE && menu.cursor == 3);
    CHECK(start_menu_input(&menu, GAME_KEY_B | GAME_KEY_A) == CT_START_NONE && !menu.plus_select &&
          menu.cursor == 4);
    {
        unsigned mask, row, direction;
        /* Every source occupancy mask: a directional walk settles at the
           first occupied row, wrapping through the New Game bar. */
        for (mask = 0; mask < 8; mask++) {
            for (row = 0; row < 4; row++) {
                for (direction = 0; direction < 2; direction++) {
                    unsigned next = row, step = direction ? 3 : 1;
                    start_menu_begin(&menu, mask, 0);
                    menu.cursor = (uint8_t)row;
                    do {
                        next = (next + step) & 3;
                    } while (next && !(mask & (1u << (next - 1))));
                    CHECK(start_menu_input(&menu, direction ? GAME_KEY_UP : GAME_KEY_DOWN) ==
                          CT_START_NONE);
                    CHECK(menu.cursor == next);
                }
            }
        }
        start_menu_begin(&menu, 5, 0);
        menu.cursor = 2;
        CHECK(start_menu_input(&menu, GAME_KEY_A) == CT_START_NONE);
        CHECK(start_menu_input(&menu, GAME_KEY_DOWN | GAME_KEY_UP) == CT_START_NONE &&
              menu.cursor == 3);
        for (mask = 1; mask < 8; mask++) {
            for (row = 0; row < 3; row++) {
                if (mask & (1u << row)) {
                    for (direction = 0; direction < 2; direction++) {
                        unsigned next = row, step = direction ? 2 : 1;
                        start_menu_begin(&menu, mask, mask);
                        menu.plus_select = 1;
                        menu.cursor = (uint8_t)(row + 1);
                        do {
                            next = (next + step) % 3;
                        } while (!(mask & (1u << next)));
                        CHECK(start_menu_input(&menu, direction ? GAME_KEY_UP : GAME_KEY_DOWN) ==
                              CT_START_NONE);
                        CHECK(menu.cursor == next + 1 && menu.plus_select);
                        CHECK(start_menu_input(&menu, GAME_KEY_A) == CT_START_NEW_GAME_PLUS &&
                              start_menu_slot(&menu) == next);
                    }
                }
            }
        }
    }
    save_menu_begin(&files, 5, 0);
    CHECK(files.cursor == 0 && !files.confirm);
    CHECK(save_menu_input(&files, GAME_KEY_A) == CT_SAVE_MENU_NONE && files.confirm);
    CHECK(save_menu_input(&files, GAME_KEY_B) == CT_SAVE_MENU_NONE && !files.confirm);
    CHECK(save_menu_input(&files, GAME_KEY_A) == CT_SAVE_MENU_NONE && files.confirm);
    CHECK(save_menu_input(&files, GAME_KEY_DOWN | GAME_KEY_A) == CT_SAVE_MENU_WRITE &&
          files.cursor == 1 && !files.confirm);
    CHECK(save_menu_input(&files, GAME_KEY_DOWN | GAME_KEY_A) == CT_SAVE_MENU_NONE &&
          files.cursor == 2 && files.confirm);
    CHECK(save_menu_input(&files, GAME_KEY_A) == CT_SAVE_MENU_WRITE && !files.confirm);
    CHECK(save_menu_input(&files, GAME_KEY_DOWN) == CT_SAVE_MENU_NONE && files.cursor == 0);
    CHECK(save_menu_input(&files, GAME_KEY_B) == CT_SAVE_MENU_EXIT);
    completion_menu_begin(&files, 5, 2);
    CHECK(files.cursor == 2 && save_menu_prompt(&files) == CT_COMPLETION_LIST);
    CHECK(save_menu_input(&files, GAME_KEY_A) == CT_SAVE_MENU_NONE &&
          save_menu_prompt(&files) == CT_COMPLETION_CONFIRM);
    CHECK(save_menu_input(&files, GAME_KEY_A) == CT_SAVE_MENU_WRITE && !files.confirm);
    files.result = CT_COMPLETION_SAVED;
    CHECK(save_menu_prompt(&files) == CT_COMPLETION_SAVED);
    CHECK(save_menu_input(&files, GAME_KEY_UP) == CT_SAVE_MENU_NONE && files.cursor == 1 &&
          save_menu_prompt(&files) == CT_COMPLETION_LIST);
    /* An empty file cannot take completion data. */
    CHECK(save_menu_input(&files, GAME_KEY_A) == CT_SAVE_MENU_NONE && !files.confirm);
    CHECK(save_menu_input(&files, GAME_KEY_B) == CT_SAVE_MENU_EXIT);
    save_menu_begin(&files, 7, 99);
    CHECK(files.cursor == 0);
    return 0;
}
