#ifndef CTA_DREAM_TEXT_H
#define CTA_DREAM_TEXT_H
#include <stdint.h>

typedef struct CtDreamText {
    uint16_t bank, index;
    const char *text;
} CtDreamText;

extern const CtDreamText ct_dream_texts[];
extern const unsigned ct_dream_text_count;
/* Null means unported/absent. Wide message identities are never truncated. */
const char *dream_text(unsigned bank, unsigned index);
/* Return a DS packed item's shared name, or null for invalid/empty slots. */
const char *dream_text_item_name(unsigned packed_id);
#endif
