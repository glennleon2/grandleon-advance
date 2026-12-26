#ifndef CTA_EPOCH_CRASH_ASSETS_H
#define CTA_EPOCH_CRASH_ASSETS_H
#include <stdint.h>
/* Static graphics are shared by the backdrop and sprite renderer. */
extern const uint8_t ct_epoch_mode7_tiles[8192];
extern const uint8_t ct_epoch_mode7_map[4096];    /* 64x64 quadrant, repeated 2x2 */
extern const uint8_t ct_epoch_static_tiles[9216]; /* SNES tiles 64..351 */
extern const uint16_t ct_epoch_backdrop_map[224];
extern const uint8_t ct_epoch_palette_packet[288], ct_epoch_palette_tail[32];
extern const uint8_t ct_epoch_ship_pixels[4096];
#endif
