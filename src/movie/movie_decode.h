#ifndef CTA_MOVIE_DECODE_H
#define CTA_MOVIE_DECODE_H
#include <stdint.h>

/* The native movie format, written by tools/MovieEncode.cs and described in
   docs/movie-playback.md. A picture is 240x144 luma bytes followed by 72 rows
   holding 120 Co bytes beside 120 Cg bytes; the player shows 134 luma rows. */
enum {
    MOVIE_MAGIC = 0x324D5443,
    MOVIE_STRIDE = 240,
    MOVIE_CODED_ROWS = 144,
    MOVIE_SHOWN_ROWS = 134,
    MOVIE_PICTURE_BYTES = MOVIE_STRIDE * (MOVIE_CODED_ROWS + MOVIE_CODED_ROWS / 2),
    MOVIE_COLUMNS = MOVIE_STRIDE / 16,
    MOVIE_ROWS = MOVIE_CODED_ROWS / 16,
    MOVIE_PICTURES = 4, /* a new picture replaces the oldest of these */
    MOVIE_SLICE_SAMPLES = 20,
    MOVIE_SLICE_WORDS = 2,
    MOVIE_SOUND_SCALES = 16,
    MOVIE_SOUND_LEVELS = 8
};

typedef struct MoviePicture {
    uint8_t pixels[MOVIE_PICTURE_BYTES];
    /* For how many pictures, up to 255, each 16x16 block has not changed. */
    uint8_t still[MOVIE_ROWS][MOVIE_COLUMNS];
    uint8_t padding;
    /* Blocks with colours to clamp: the lowest bit is a row's last column. */
    uint16_t clamped[MOVIE_ROWS];
    uint16_t more_padding;
} MoviePicture;

typedef struct MovieHeader {
    uint32_t magic;
    uint16_t pictures;
    uint8_t steps[2]; /* quantiser steps of fine and coarse pictures */
    uint32_t sound_offset;
    uint32_t sound_samples;
} MovieHeader;

/* Build the movie's tables; returns 0 when the header is not a movie.
   `patterns` is the word-aligned dictionary of tools/movie_patterns.py. */
int movie_decode_begin(const MovieHeader *movie, const uint8_t *patterns);
/* Decode picture `number`, the next one, into its place in the ring of
   MOVIE_PICTURES at `ring`, predicting from the others there. */
void movie_decode_picture(MoviePicture *ring, unsigned number);
/* Decode the next `slices` slices of sound, one or more, to signed bytes. */
void movie_sound_decode(int8_t *out, unsigned slices);
/* Restart the sound decoder at the stream's first sample. */
void movie_sound_begin(const MovieHeader *movie);

#endif
