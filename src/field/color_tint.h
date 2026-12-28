#ifndef CTA_COLOR_TINT_H
#define CTA_COLOR_TINT_H
#include <stdint.h>

/* SNES colour math with a fixed colour, the way this port reproduces it. The
   GBA's BLDY only moves toward black or white, so a tint with a hue is baked
   into the palettes instead: CGRAM on the SNES holds the same values, and each
   channel is one 32-entry curve, so the result is exact for whatever the
   palettes colour. See docs/color-tint.md. */
typedef struct CtTint {
    uint8_t r, g, b;  /* COLDATA, 0..31 per channel */
    uint8_t subtract; /* CGADSUB bit 7 */
    uint8_t half;     /* CGADSUB bit 6, where the SNES honours it */
} CtTint;

/* What should show a program's fixed colour this frame. */
enum CtTintPath {
    CT_TINT_NONE,    /* no fixed colour reaches a pixel */
    CT_TINT_PALETTE, /* everywhere it applies: bake it, exact */
    CT_TINT_WINDOW   /* clipped to a PPU window: a solid layer blended inside it */
};
/* The registers of a battle effect program or a field event. `sub_empty` says
   the subscreen has nothing to add, which makes the SNES use COLDATA even when
   CGWSEL asks for the subscreen. Fills *tint for CT_TINT_PALETTE/WINDOW. */
enum CtTintPath color_tint_plan(CtTint *tint, const uint8_t fix[3], unsigned cgwsel,
                                unsigned cgadsub, int sub_empty, unsigned targets);
/* One channel's curve: the saturating SNES add or subtract, halved if asked. */
void color_tint_curve(uint8_t curve[32], unsigned amount, unsigned subtract, unsigned half);
/* Bake into colours [first,last). */
void color_tint_apply(uint16_t *colors, unsigned first, unsigned last, const CtTint *tint);
uint16_t color_tint_one(uint16_t color, const CtTint *tint);
/* CGADSUB bits 6/7 select half and subtract. The caller clears half when
   a transparent subscreen pixel falls back to the fixed color. */
uint16_t color_tint_mix(uint16_t primary, uint16_t operand, unsigned mode);

enum { CT_TINT_TRANSPARENT = 0x8000 };

static inline uint16_t color_tint_subscreen(uint16_t primary, uint16_t sub, uint16_t fixed,
                                            unsigned mode)
{
    if (sub == CT_TINT_TRANSPARENT) {
        return color_tint_mix(primary, fixed, mode & 0x80);
    }
    return color_tint_mix(primary, sub, mode);
}

/* Expand one row of 4bpp OBJ pixels. Bits in tinted select the second
   OBJ palette for those pixels. Palette index zero remains transparent. */
void color_tint_obj_indices(uint32_t row[2], uint32_t pixels, unsigned tinted, unsigned source,
                            unsigned destination);

/* A windowed fixed colour shown by a solid GBA layer: the layer's colour and
   the BLDALPHA that blends it, as first target, over everything beneath. The
   GBA computes min(31, (EVA*solid + EVB*x) >> 4) per channel. */
typedef struct CtTintLayer {
    uint16_t solid;    /* the layer's colour, 15-bit BGR */
    uint16_t bldalpha; /* EVA (the solid) | EVB (the pixel beneath) << 8 */
} CtTintLayer;

/* Addition is exact: EVA = EVB = 16, or 8/8 for half. Subtraction has no alpha
   form, so EVA stays 16 and EVB and the solid colour are fitted to the SNES
   result over colours 1-15 of each `palette` row set in `rows` (least squares
   per channel, one EVB for all three). The fit keeps the hue a plain BLDY
   darken loses. */
void color_tint_layer(CtTintLayer *layer, const CtTint *tint, const uint16_t palette[256],
                      unsigned rows);

/* C1/5E32: op 69's flash, id-1 being the D1:4D90 row. Colours 1-12 come from
   the row, 13-15 are white and 0 stays transparent. */
enum { CT_TINT_FLASH_COLOURS = 12 }; /* the row's colours 1-12; 13-15 are white */

/* A program fade of the flash row draws from its base page, a blue ramp every fight
   shares: turns from CT_TINT_FLASH_RAMP on are that ramp at 0-128 of 128. */
enum { CT_TINT_FLASH_RAMP = 127, CT_TINT_FLASH_RAMP_FULL = 128 };

void color_tint_flash(uint16_t out[16], unsigned id, unsigned turn);

/* C1/5E32 and CF/E602 for a body drawn on the arena: the row's twelve colours repeat over
   background colours `first` to CT_TINT_BODY_END - 1. Each step turns the colours up to the
   end of the first palette row, and colours 1-15 of each row after it, by one. The step
   count wraps at CT_TINT_BODY_TURNS, where a body that starts a row is back as it began. */
enum { CT_TINT_BODY_END = 128, CT_TINT_BODY_TURNS = 16 * 15 };

void color_tint_body_flash(uint16_t *out, unsigned first, unsigned id, unsigned turn);
#endif
