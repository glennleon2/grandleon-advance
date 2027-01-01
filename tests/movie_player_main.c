/* A cartridge that plays one native movie with the game's player, and again on START. */
#include "movie_player.h"
#include "platform.h"

extern const uint8_t ct_movie_file[];
int main(void);

enum { KEY_START = 8 };

int main(void)
{
    for (;;) {
        (void)movie_play(ct_movie_file, 0, 0);
        while (REG_KEYINPUT & KEY_START) {}
        while (!(REG_KEYINPUT & KEY_START)) {}
    }
}
