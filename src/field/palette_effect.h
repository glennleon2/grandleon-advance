#ifndef CTA_PALETTE_EFFECT_H
#define CTA_PALETTE_EFFECT_H
#include <stdint.h>
/* FD/E5A4 and FD/E82C. Returns 0 on copy-back, 1 on a published factor.
   Call only when the source record's period expires. r[9..10] retain the
   native presentation result after its mode byte becomes zero. */
int palette_effect_step(uint8_t r[12], int white);
/* FD/E64F..EA9A: base and live are distinct. Single-byte white submodes
   preserve the OTHER byte of live, even after overlapping effects. */
uint16_t palette_effect_color(uint16_t base, uint16_t live, unsigned k, unsigned kind);
/* What palette_effect_color does to each channel of base, as three 32-entry curves
   (red, green, blue). Exact for every colour when palette_effect_curves_exact(kind);
   the other kinds also take bits of live. */
void palette_effect_curves(unsigned k, unsigned kind, uint8_t out[3][32]);
int palette_effect_curves_exact(unsigned kind);
/* dst[i] = src[i] through curve (red, green, blue), for count colours. In IWRAM. */
void palette_map_span(uint16_t *dst, const uint16_t *src, unsigned count,
                      const uint8_t curve[3][32]);
#endif
