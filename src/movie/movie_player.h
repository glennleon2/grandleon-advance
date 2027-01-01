#ifndef CTA_MOVIE_PLAYER_H
#define CTA_MOVIE_PLAYER_H
#include <stdint.h>

/* Play a movie of docs/movie-playback.md's format until it ends or one of
   `stop_keys` (GBA key bits) is pressed; 1 when it ended. The movie overwrites
   the game's IWRAM and EWRAM, so a caller may only touch the stack and
   .restart_record afterwards. Interrupts, DMA and sound are left off and the
   screen black. */
int movie_play(const void *file, uint16_t stop_keys, const uint8_t *caption);

#endif
