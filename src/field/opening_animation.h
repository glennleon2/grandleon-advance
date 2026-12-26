#ifndef CTA_OPENING_ANIMATION_H
#define CTA_OPENING_ANIMATION_H

#include "opening_assets.h"

enum { CT_OPENING_ACTIONS = 128, CT_OPENING_ANIMATION_RECORD_BYTES = 12 };

typedef char CtOpeningAnimationRecordSize[sizeof(CtOpeningAnim) == CT_OPENING_ANIMATION_RECORD_BYTES
                                              ? 1
                                              : -1];

extern const CtOpeningAnim ct_opening_animation_records[];

/* Packed action offsets for an entry in ct_opening_sprites. */
static inline const CtOpeningAnim *ct_opening_animation(const CtOpeningSprite *sprite,
                                                        unsigned action)
{
    const uint16_t *offsets = sprite->animations;
    const uint8_t *records = (const uint8_t *)ct_opening_animation_records;
    return (const CtOpeningAnim *)(records + offsets[action]);
}

#endif
