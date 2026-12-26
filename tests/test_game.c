#include "game.h"

/* Exported for a freestanding test ROM/debugger. Count records each executed
   assertion; fail_line records the first failure, and run_tests returns the
   number of failed suites. The optional host entry point needs no libc. */
uint32_t game_test_count;
uint32_t game_test_fail_line;
#define CHECK(condition)                        \
    do {                                        \
        ++game_test_count;                      \
        if (!(condition)) {                     \
            if (game_test_fail_line == 0)       \
                game_test_fail_line = __LINE__; \
            return __LINE__;                    \
        }                                       \
    } while (0)

enum { ROOM_MIN_X = 16, ROOM_MAX_X = 223, ROOM_MIN_Y = 36, ROOM_MAX_Y = 139 };

static void walk(GameState *game, uint16_t keys)
{
    game->last_action = GAME_ACTION_NONE;
    game_move_in_bounds(game, keys, ROOM_MIN_X, ROOM_MAX_X, ROOM_MIN_Y, ROOM_MAX_Y);
}

static int test_initial_state_and_motion(void)
{
    GameState game;
    uint32_t i;
    game_init(&game);
    CHECK(game.mode == GAME_MODE_FIELD && game.x == 120 && game.y == 104);
    CHECK(game.movement_steps == 0);
    walk(&game, GAME_KEY_RIGHT);
    CHECK(game.x == 121 && game.y == 104 && game.facing == GAME_FACE_RIGHT);
    CHECK(game.movement_steps == 1 && game.last_action == GAME_ACTION_MOVE);
    walk(&game, GAME_KEY_RIGHT | GAME_KEY_B);
    CHECK(game.x == 123 && game.movement_steps == 2);
    for (i = 0; i < 300; ++i) {
        walk(&game, GAME_KEY_RIGHT | GAME_KEY_DOWN | GAME_KEY_B);
    }
    CHECK(game.x == ROOM_MAX_X && game.y == ROOM_MAX_Y);
    walk(&game, GAME_KEY_RIGHT | GAME_KEY_DOWN | GAME_KEY_B);
    CHECK(game.last_action == GAME_ACTION_NONE);
    for (i = 0; i < 300; ++i) {
        walk(&game, GAME_KEY_LEFT | GAME_KEY_UP | GAME_KEY_B);
    }
    CHECK(game.x == ROOM_MIN_X && game.y == ROOM_MIN_Y);
    /* Against a wall, a diagonal slides along it at full speed. */
    game.x = ROOM_MIN_X;
    game.y = 80;
    walk(&game, GAME_KEY_LEFT | GAME_KEY_UP | GAME_KEY_B);
    CHECK(game.x == ROOM_MIN_X && game.y == 78);
    return 0;
}

static int test_diagonal_and_opposites(void)
{
    GameState game;
    uint32_t i;
    game_init(&game);
    game.x = 30;
    game.y = 40;
    for (i = 0; i < 64; ++i) {
        walk(&game, GAME_KEY_RIGHT | GAME_KEY_DOWN);
    }
    CHECK(game.x == 94 && game.y == 104); /* $89BD: +$10 on both axes each tick. */
    CHECK(game.movement_steps == 64);
    walk(&game, GAME_KEY_RIGHT | GAME_KEY_LEFT | GAME_KEY_UP | GAME_KEY_DOWN);
    CHECK(game.x == 94 && game.y == 104);
    walk(&game, GAME_KEY_LEFT | GAME_KEY_RIGHT | GAME_KEY_UP | GAME_KEY_B);
    CHECK(game.x == 94 && game.y == 104); /* Invalid nibble11 dispatches8924 RTS. */
    game_init(&game);
    game.x = 30;
    game.y = 40;
    for (i = 0; i < 32; ++i) {
        walk(&game, GAME_KEY_RIGHT | GAME_KEY_DOWN | GAME_KEY_B);
    }
    CHECK(game.x == 94 && game.y == 104); /* $89A8: +$20 on both axes. */
    {
        static const uint16_t diagonals[4] = {
            GAME_KEY_RIGHT | GAME_KEY_DOWN, GAME_KEY_LEFT | GAME_KEY_DOWN,
            GAME_KEY_RIGHT | GAME_KEY_UP, GAME_KEY_LEFT | GAME_KEY_UP};
        static const int16_t vx[4] = {1, -1, 1, -1}, vy[4] = {1, 1, -1, -1};
        unsigned d, run, prior;
        for (d = 0; d < 4; d++) {
            for (run = 0; run < 2; run++) {
                for (prior = 0; prior < 4; prior++) {
                    unsigned horizontal = vx[d] < 0 ? GAME_FACE_LEFT : GAME_FACE_RIGHT;
                    unsigned vertical = vy[d] < 0 ? GAME_FACE_UP : GAME_FACE_DOWN;
                    unsigned face = prior == horizontal || prior == vertical ? prior : horizontal;
                    game_init(&game);
                    game.x = 120;
                    game.y = 90;
                    game.facing = (uint8_t)prior;
                    for (i = 1; i <= 16; i++) {
                        walk(&game, (uint16_t)(diagonals[d] | (run ? GAME_KEY_B : 0)));
                        CHECK(game.x == 120 + (int)i * vx[d] * ((int)run + 1) &&
                              game.y == 90 + (int)i * vy[d] * ((int)run + 1));
                        CHECK(game.last_action == GAME_ACTION_MOVE && game.movement_steps == i);
                        CHECK(game.facing == face);
                    }
                }
            }
        }
    }
    return 0;
}

/* min X, max X, min Y, max Y, foot tile X/Y, accepted directions. */
static const uint8_t field_mask_cases[][7] = {
    {4, 12, 5, 9, 3, 5, 0x90},      {4, 12, 5, 9, 4, 6, 0x90},      {4, 12, 5, 9, 5, 7, 0xF0},
    {4, 12, 5, 9, 11, 9, 0xF0},     {4, 12, 5, 9, 12, 10, 0x60},    {4, 12, 5, 9, 13, 11, 0x60},
    {0, 31, 255, 255, 16, 0, 0x30}, {0, 31, 255, 255, 16, 1, 0x70}, {9, 8, 9, 8, 9, 9, 0x00},
    {9, 8, 9, 8, 9, 10, 0x00},
};

static int test_field_movement_box(void)
{
    for (unsigned i = 0; i < sizeof(field_mask_cases) / sizeof(field_mask_cases[0]); i++) {
        const uint8_t *row = field_mask_cases[i];
        CHECK(game_field_motion_mask(row, row[4], row[5], FIELD_TOP_MARGIN_SNES) == row[6]);
    }
    /* A DS room's exit can sit in the top row of its box. */
    {
        enum { TOP = 5, COLUMN = 8 };

        static const uint8_t box[4] = {4, 12, TOP, 9};

        CHECK(!(game_field_motion_mask(box, COLUMN, TOP + 1, FIELD_TOP_MARGIN_SNES) & GAME_KEY_UP));
        CHECK(game_field_motion_mask(box, COLUMN, TOP + 1, FIELD_TOP_MARGIN_DS) & GAME_KEY_UP);
        CHECK(!(game_field_motion_mask(box, COLUMN, TOP, FIELD_TOP_MARGIN_DS) & GAME_KEY_UP));
    }
    return 0;
}

uint32_t game_run_tests(void)
{
    uint32_t failures = 0;
    game_test_count = 0;
    game_test_fail_line = 0;
    if (test_initial_state_and_motion()) {
        ++failures;
    }
    if (test_diagonal_and_opposites()) {
        ++failures;
    }
    if (test_field_movement_box()) {
        ++failures;
    }
    return failures;
}
