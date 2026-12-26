#include "game.h"

static int16_t clamp_position(int16_t value, int16_t minimum, int16_t maximum)
{
    if (value < minimum) {
        return minimum;
    }
    if (value > maximum) {
        return maximum;
    }
    return value;
}

void game_init(GameState *game)
{
    game->frame = 0;
    game->movement_steps = 0;
    game->prev_keys = 0;
    game->x = 120;
    game->y = 104;
    game->facing = GAME_FACE_DOWN;
    game->mode = GAME_MODE_FIELD;
    game->selected_party = 0;
    game->last_action = GAME_ACTION_NONE;
}

void game_move_in_bounds(GameState *game, uint16_t keys, int16_t min_x, int16_t max_x,
                         int16_t min_y, int16_t max_y)
{
    int16_t dx, dy, speed, old_x, old_y;

    /* C0/8902's sixteen-way input table rejects every nibble containing
       either opposite pair. Valid diagonals use the same axis increment as
       cardinal motion: $10 walk or $20 run, in original 12.4 coordinates. */
    if ((keys & (GAME_KEY_RIGHT | GAME_KEY_LEFT)) == (GAME_KEY_RIGHT | GAME_KEY_LEFT) ||
        (keys & (GAME_KEY_UP | GAME_KEY_DOWN)) == (GAME_KEY_UP | GAME_KEY_DOWN)) {
        return;
    }
    dx = (int16_t)(((keys & GAME_KEY_RIGHT) != 0) - ((keys & GAME_KEY_LEFT) != 0));
    dy = (int16_t)(((keys & GAME_KEY_DOWN) != 0) - ((keys & GAME_KEY_UP) != 0));
    if (dx == 0 && dy == 0) {
        return;
    }
    {
        unsigned horizontal = dx < 0 ? GAME_FACE_LEFT : GAME_FACE_RIGHT;
        unsigned vertical = dy < 0 ? GAME_FACE_UP : GAME_FACE_DOWN;
        /* A0C9..A170 retain a facing along either diagonal axis. A turn
           from the other two facings selects the horizontal axis. */
        if (dx && dy) {
            if (game->facing != horizontal && game->facing != vertical) {
                game->facing = (uint8_t)horizontal;
            }
        } else {
            game->facing = (uint8_t)(dx ? horizontal : vertical);
        }
    }

    speed = (keys & GAME_KEY_B) ? 2 : 1;
    old_x = game->x;
    old_y = game->y;
    /* The caller resolves the proposed step against source map geometry. */
    game->x = clamp_position((int16_t)(game->x + dx * speed), min_x, max_x);
    game->y = clamp_position((int16_t)(game->y + dy * speed), min_y, max_y);
    if (old_x != game->x || old_y != game->y) {
        ++game->movement_steps;
        game->last_action = GAME_ACTION_MOVE;
    }
}

unsigned game_field_motion_mask(const uint8_t box[4], uint8_t tile_x, uint8_t tile_y,
                                unsigned top_margin)
{
    /* C0/5B63..5B8C compares current 12.4 coordinate high bytes.
       INC on the two Y bounds wraps in the source's 8-bit accumulator. */
    unsigned allowed = 0;
    if (tile_x > box[0]) {
        allowed |= GAME_KEY_LEFT;
    }
    if (tile_x < box[1]) {
        allowed |= GAME_KEY_RIGHT;
    }
    if (tile_y > (uint8_t)(box[2] + top_margin)) {
        allowed |= GAME_KEY_UP;
    }
    if (tile_y < (uint8_t)(box[3] + 1)) {
        allowed |= GAME_KEY_DOWN;
    }
    return allowed;
}
