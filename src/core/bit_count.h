#ifndef CTA_BIT_COUNT_H
#define CTA_BIT_COUNT_H
#include <stdint.h>

/* Number of set bits in one unsigned word. Always inline: attract playback
   skips raster segments from IWRAM and cannot afford a cartridge call per segment. */
static inline __attribute__((always_inline)) unsigned popcount32(uint32_t v)
{
    v = v - ((v >> 1) & 0x55555555u);
    v = (v & 0x33333333u) + ((v >> 2) & 0x33333333u);
    return (((v + (v >> 4)) & 0x0f0f0f0fu) * 0x01010101u) >> 24;
}

#endif
