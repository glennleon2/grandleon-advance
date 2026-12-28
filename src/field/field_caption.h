#ifndef CTA_FIELD_CAPTION_H
#define CTA_FIELD_CAPTION_H
#include <stdint.h>
#include "event_vm.h"

enum {
    FIELD_CAPTION_COLUMNS = 32,
    FIELD_CAPTION_ROWS = 64,
    FIELD_CAPTION_TILES = 2048,
    FIELD_CAPTION_RECORDS = 47
};

/* The source plane's cells have one fixed attribute. Storing only its tile
   index keeps the two32-row pages in2048 bytes instead of4096. */
typedef struct FieldCaption {
    uint8_t tiles[FIELD_CAPTION_TILES], line[FIELD_CAPTION_COLUMNS];
    uint16_t revision;
    uint8_t enabled;
} FieldCaption;

extern const uint8_t field_caption_text[];
extern const unsigned field_caption_text_size;
extern const uint16_t field_caption_offsets[FIELD_CAPTION_RECORDS];
/* C0/3E84..3F25:0 unhandled,1 continue,2 yield. Always retains the
   original source-addressed state; the host owns the compact plane. */
int field_caption_command(EventVm *vm, unsigned opcode, const uint8_t *operands);
void field_caption_reset(FieldCaption *caption);
void field_caption_effect(FieldCaption *caption, const EventEffect *effect);
/* C0/274D followed by one C0/EB46..77 NMI arm, in original order. */
void field_caption_tick(FieldCaption *caption, EventVm *vm);

enum {
    FIELD_CAPTION_TILE_WORDS = 8,
    FIELD_CAPTION_VIDEO_TILES = 128, /* tile 0 is blank */
    FIELD_CAPTION_VIEW_ROWS = 21,    /* map rows a 160-line view can touch */
    FIELD_CAPTION_TILE_CHAINS = 32,
    FIELD_CAPTION_LETTER_ROWS = 7,
    FIELD_CAPTION_LETTERS = 27,
};

/* A caption letter's ink as 4bpp pixels, leftmost first, and the columns to
   the next letter. A to Z, then the period. */
typedef struct FieldCaptionLetter {
    uint32_t rows[FIELD_CAPTION_LETTER_ROWS];
    uint32_t advance;
} FieldCaptionLetter;

extern const FieldCaptionLetter field_caption_letters[FIELD_CAPTION_LETTERS];

/* The distinct tiles of a view, chained by a hash of their pixels. */
typedef struct FieldCaptionTiles {
    uint32_t *tiles;
    unsigned count;
    uint8_t first[FIELD_CAPTION_TILE_CHAINS], next[FIELD_CAPTION_VIDEO_TILES];
} FieldCaptionTiles;

/* Start a set in `tiles`, whose blank tile 0 the caller has cleared. */
void field_caption_tiles_begin(FieldCaptionTiles *set, uint32_t *tiles);
/* Set the line on plane row `row` in the caption letters with even gaps (DIV-009):
   adds its tiles to the set and writes its map entries. Text past the last
   tile is left out. */
void field_caption_compose(const FieldCaption *caption, unsigned row, uint16_t *map,
                           FieldCaptionTiles *set);
/* Whether the letter at `column` of a 32-cell row ends a heading in GRAPHIC, which the port
   spells GRAPHICS (DIV-009). GRAPHIC before another word stays. */
int field_caption_heading_plural(const uint8_t *cells, unsigned column);

#endif
