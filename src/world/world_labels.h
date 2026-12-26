#ifndef CTA_WORLD_LABELS_H
#define CTA_WORLD_LABELS_H
#include <stdint.h>

typedef struct CtWorldEntranceLabel {
    uint16_t scene, x, y;
    uint8_t name;
} CtWorldEntranceLabel;

extern const CtWorldEntranceLabel ct_world_entrance_labels[];
extern const unsigned ct_world_entrance_label_count;

/* The ROM's 112 names, then those of the 1999 A.D. locations. */
enum { CT_LOCATION_NAMES = 127 };

extern const char *const ct_location_names[CT_LOCATION_NAMES];
extern const char *const ct_era_names[6];
extern const char *const ct_save_era_names[8];
extern const uint8_t ct_scene_era_indices[512];
extern const uint8_t ct_chapter_thresholds[26];
extern const char *const ct_chapter_names[27];
/* C2:2D18..2D29's label colours 1..3: shadow, antialias, body. */
extern const uint16_t ct_world_text_palette[16];

/* The location name's original 8x12 font (C2:5DC4), ASCII 32..127: twelve
   rows of twelve 2bpp pixels (x0 in bits 0..1, colours as above), and each
   character's advance from C2:60E6. */
enum { CT_WORLD_LABEL_ROWS = 12, CT_WORLD_LABEL_COLUMNS = 12 };

extern const uint32_t ct_world_label_font[96][CT_WORLD_LABEL_ROWS];
extern const uint8_t ct_world_label_advance[96];
extern const uint8_t ct_world_year_frame[320];
extern const uint16_t ct_world_year_palette[16];

enum {
    CT_WORLD_NAME_DY = -48,
    CT_WORLD_DATE_IDLE = 120,
    CT_WORLD_DATE_X = 8,
    CT_WORLD_DATE_BOTTOM = 32
};

/* Normal-font label uses the source's map-relative player anchor. */
int world_label_x(int player_x, int camera_x, unsigned text_width);
int world_label_y(int player_y, int camera_y);
/* Original ambient placard: hidden while moving, shown on the first visit
   after its counter reaches 120. The 600 A.D. reveal flag is global[STORY_WORLD_YEAR_KNOWN]. */
unsigned world_date_tick(uint8_t *idle, int moved);
const char *world_date_text(unsigned era, unsigned story, unsigned reveal_flags);
const char *world_era_name(unsigned era);
const char *world_scene_era_name(unsigned scene);
const char *world_chapter_name(unsigned story);
/* Original entrance cells, including destinations not ported yet. */
const char *world_entrance_name(unsigned scene, int x, int y);
#endif
