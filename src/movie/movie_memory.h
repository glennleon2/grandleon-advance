#ifndef CTA_MOVIE_MEMORY_H
#define CTA_MOVIE_MEMORY_H
/* A playing movie owns all working RAM except the stack. gba.ld lays these
   sections over the game's own IWRAM and EWRAM, so nothing of the game
   survives a movie (src/movie/theater.c restarts it). MOVIE_FAST_DATA is loaded
   from the cartridge when a movie starts; MOVIE_RAM starts undefined. */
#define MOVIE_FAST_DATA __attribute__((section(".movie_fast.data")))
#define MOVIE_RAM       __attribute__((section(".movie_ram")))
#endif
