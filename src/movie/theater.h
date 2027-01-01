#ifndef CTA_THEATER_H
#define CTA_THEATER_H
#include <stdint.h>
#include "extras.h"

/* What Extras needs back after a movie has overwritten the game's memory. */
typedef struct TheaterReturn {
    uint8_t slot;
    uint8_t cursor;
    uint8_t scroll;
    uint8_t title_music_flags[CT_EXTRAS_MUSIC_FLAGS_BYTES];
} TheaterReturn;

/* Play a Theater movie by its DS movie number, then restart the cartridge.
   Only for title Extras, where no game is in progress to be lost. */
void theater_play(unsigned number, const TheaterReturn *back, int snes) __attribute__((noreturn));
/* After startup: 1, once, when a movie has just ended, with its return record. */
int theater_returned(TheaterReturn *back);

#endif
