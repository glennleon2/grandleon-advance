#ifndef CTA_LAVOS_FALL_DISPLAY_H
#define CTA_LAVOS_FALL_DISPLAY_H
#include "sequence_display.h"

typedef struct CtLavosObj {
    const uint32_t *tiles;
    const uint8_t *opaque;
    uint16_t tile, count;
} CtLavosObj;

int lavos_fall_visual(CtSequenceDisplay *d, uint8_t *w, unsigned kind, unsigned address);
void lavos_fall_render(CtSequenceDisplay *d, const uint8_t *w);
uint8_t lavos_fall_seed(void *ctx, uint8_t *w, unsigned input, int *carry, unsigned x);
void lavos_fall_ppu(void *ctx, uint8_t reg, uint8_t value);
#endif
