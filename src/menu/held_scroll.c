#include "held_scroll.h"
#include "game.h"

/* In menu updates, 60 to a second: the hold before the first repeat, then the
   pause between repeats, 10 rows a second. */
enum { REPEAT_DELAY = 20, REPEAT_PAUSE = 6 };

enum { DIRECTIONS = GAME_KEY_UP | GAME_KEY_DOWN | GAME_KEY_LEFT | GAME_KEY_RIGHT };

/* Only one menu takes input at a time, so they share the hold. */
static struct {
    uint16_t direction;
    uint8_t wait;
} hold;

uint16_t held_scroll(uint16_t keys, uint16_t pressed, uint16_t repeating)
{
    uint16_t direction = (uint16_t)(keys & repeating & DIRECTIONS);

    /* Any press, a second direction or a direction that may not repeat here
       starts the hold again. */
    if (pressed || direction != hold.direction || !direction || (direction & (direction - 1u))) {
        hold.direction = direction;
        hold.wait = REPEAT_DELAY;
        return pressed;
    }
    if (--hold.wait) {
        return pressed;
    }
    hold.wait = REPEAT_PAUSE;
    return direction;
}
