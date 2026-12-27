#ifndef CHRONO_ADVANCE_GAME_H
#define CHRONO_ADVANCE_GAME_H

#include <stdint.h>

/* Active-high bits: the platform layer inverts KEYINPUT. */
enum GameKey {
    GAME_KEY_A = 1u << 0,
    GAME_KEY_B = 1u << 1,
    GAME_KEY_SELECT = 1u << 2,
    GAME_KEY_START = 1u << 3,
    GAME_KEY_RIGHT = 1u << 4,
    GAME_KEY_LEFT = 1u << 5,
    GAME_KEY_UP = 1u << 6,
    GAME_KEY_DOWN = 1u << 7,
    GAME_KEY_DIRECTIONS = GAME_KEY_RIGHT | GAME_KEY_LEFT | GAME_KEY_UP | GAME_KEY_DOWN,
    GAME_KEY_R = 1u << 8,
    GAME_KEY_L = 1u << 9,
    GAME_KEY_MASK = 0x03ff
};

enum GameMode {
    GAME_MODE_FIELD,
    GAME_MODE_DIALOGUE,
    GAME_MODE_MENU,
    GAME_MODE_WORLD_MAP,
    GAME_MODE_BATTLE = 5 /* Read by number from the debug mailbox. */
};

enum GameFacing { GAME_FACE_DOWN, GAME_FACE_UP, GAME_FACE_LEFT, GAME_FACE_RIGHT };

/* What the last movement update did. */
enum GameAction { GAME_ACTION_NONE, GAME_ACTION_MOVE };

enum { GAME_PARTY_COUNT = 3 };

typedef struct GameState {
    uint32_t frame;          /* All updates, those with a menu open included. */
    uint32_t movement_steps; /* Updates that changed the position. */
    uint16_t prev_keys;
    int16_t x;
    int16_t y;
    uint8_t facing;
    uint8_t mode;
    uint8_t selected_party;
    enum GameAction last_action;
} GameState;

void game_init(GameState *game);
/* One movement step from the held direction keys and B (run), kept inside a box. */
void game_move_in_bounds(GameState *game, uint16_t keys, int16_t min_x, int16_t max_x,
                         int16_t min_y, int16_t max_y);

/* Rows below the box's top that stop an upward step: C0/5B63 keeps the lead
   one row further down than the DS engine does (overlay 4, 021224A0). */
enum { FIELD_TOP_MARGIN_SNES = 1, FIELD_TOP_MARGIN_DS = 0 };

/* Direction bits allowed by the field's source scroll mask. */
unsigned game_field_motion_mask(const uint8_t box[4], uint8_t tile_x, uint8_t tile_y,
                                unsigned top_margin);

#endif
