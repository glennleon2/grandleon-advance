#ifndef CTA_EXTRAS_VIEWER_ASSETS_H
#define CTA_EXTRAS_VIEWER_ASSETS_H
#include <stdint.h>

/* The letters guide texts hold besides printable ones (tools/extras_text.py).
   A picture letter is followed by the space its picture covers. */
enum {
    CT_EXTRAS_SYMBOL_FIRST = 1,
    CT_EXTRAS_SYMBOL_MUSIC = 7,
    CT_EXTRAS_SYMBOL_COUNT = 7,
    CT_EXTRAS_SYMBOL_ROWS = 8,
    CT_EXTRAS_HEADING = 0x0E,
    CT_EXTRAS_DANGER = 0x0F,
    CT_EXTRAS_GAIN = 0x10,
    CT_EXTRAS_MUTED = 0x11,
    CT_EXTRAS_COST = 0x12,
    CT_EXTRAS_NAME_FIRST = 0x13,
    CT_EXTRAS_NAMES = 8
};

/* Two bits per pixel from the left: 1 ink, 2 edge, 3 shadow. */
extern const uint32_t ct_extras_symbols[CT_EXTRAS_SYMBOL_COUNT][CT_EXTRAS_SYMBOL_ROWS];

/* `details` holds pages separated by \f, each of lines separated by \n and
   already wrapped to the page's column. */
typedef struct CtExtrasEntry {
    const char *name, *details;
    uint16_t discovery_index;
} CtExtrasEntry;

extern const CtExtrasEntry ct_extras_enemies[], ct_extras_items[], ct_extras_endings[];
extern const unsigned ct_extras_enemy_count, ct_extras_item_count, ct_extras_ending_count;
extern const uint16_t ct_extras_enemy_alias_offsets[381], ct_extras_enemy_alias_ids[];
void extras_register_enemy(uint8_t *collection, unsigned enemy_id);
void extras_register_item(uint8_t *collection, unsigned snes_id);
/* Register the Item Guide index for a reward addressed by a DS packed ID. */
void extras_register_item_index(uint8_t *collection, unsigned id);
#endif
