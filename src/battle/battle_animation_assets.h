#ifndef CTA_BATTLE_ANIMATION_ASSETS_H
#define CTA_BATTLE_ANIMATION_ASSETS_H
#include <stdint.h>

/* C2/F5ED and CC/E739 map the equipped weapon through CD/6CEC to three
   D1/4B00 BGR555 colours. They replace PC palette indices 13,14,15. The
   sword pixels themselves are part of the existing PC assembly frames,
   so native GBA battle rendering needs no separate sword OBJ or tiles. */
#define CT_BATTLE_WEAPON_PALETTE_COUNT 90
extern const uint16_t ct_battle_weapon_palettes[CT_BATTLE_WEAPON_PALETTE_COUNT][3];
/* Original CD/010A clear order, derived from CE/EFEA's increment and
   CE/F1C2's bit masks. This repeats per original 8x8 source tile, with a
   pixel retained iff order[y*8+x] >= step (0 intact, 32 transparent).
   Apply it before any packing/repositioning of the original sprite tiles. */
extern const uint8_t ct_battle_dissolve_order[64];
/* FD/E962's RED-only palette fade. Row0 is the first serviced colour
   frame (accumulator16); row15 is the final accumulator255. Preserve
   word&0x7FE0 and replace red with this table's [frame][word&31]. */
extern const uint8_t ct_battle_dissolve_red[16][32];
/* Original CF/E781 per-frame digit-row motion, accumulated from D1/5E10
   (row0 damage/HP) and D1/5E49 (row1 MP/second number). Offset is relative
   to its birth Y; age0 includes the first step. Age56 retains the final Y
   at the ROM's terminator; remove the popup at age57. */
extern const int8_t ct_battle_popup_dy[2][57];

/* Semibold port digits and M/I/S, two consecutive tiles per 8x16 glyph.
   Body and edge use OBJ palette indices 13 and 15. */
enum {
    CT_BATTLE_POPUP_TILES = 26,
    CT_BATTLE_POPUP_MISS = 10,
    CT_BATTLE_POPUP_GLYPH_TILES = 2,
};

extern const uint32_t ct_battle_popup_tiles[CT_BATTLE_POPUP_TILES][8];
/* Warm white damage and green healing, with a shared dark edge. */
extern const uint16_t ct_battle_popup_colours[2][2];
/* Blue Imp assembly-local tile phases, indexed by original assembly byte.
   {255,255} means mixed cell phases or a frame absent from its animation
   set: a single repeated mask would be inaccurate. For a uniform frame,
   apply order[((footY-phaseY)&7)*8+((footX-phaseX)&7)]. Native piece
   coordinates require subtracting CtOpeningSprite.anchor_x/anchor_y first.
   Its standard hurt assembly14 is uniform {4,5}; idle12/13 are mixed. */
extern const uint8_t ct_battle_imp_dissolve_phase[256][2];

/* Per-pixel original tile ownership for mixed-offset Blue Imp poses. The
   bbox is relative to the actor foot; unknown assemblies have width0.
   Levels0..31 are last-present steps;255 denotes transparent pixels.
   Retain a nontransparent pixel iff its level>=step. Native packed piece
   coordinates first subtract CtOpeningSprite.anchor_x/anchor_y. */
typedef struct CtBattleDissolveMask {
    int16_t x, y;
    uint16_t width, height;
    const uint8_t *levels;
} CtBattleDissolveMask;

extern const CtBattleDissolveMask ct_battle_imp_dissolve_masks[256];
/* C1/01F9's unsigned trigonometric magnitude from C0/F900[angle*4]. */
extern const uint8_t ct_battle_move_sine[256];
/* Original BG3 ATB end glyphs5D/5E at FF:9230/9240. One8-pixel row per
   word,2bits per pixel,x0 in bits0..1. Zero preserves the window behind.
   The end caps always use palette0 (source attribute29); fill tiles67..6F
   use palette0 when ready and palette1 while charging (attribute2D). */
extern const uint16_t ct_battle_atb_caps[2][8];
/* Fill glyphs67..6F (zero through eight filled columns) at FF:92D0.
   Packed rows have the same2bpp,x0-LSB format as the end caps. */
extern const uint16_t ct_battle_atb_fill[9][8];
/* Original CGRAM8..11 and12..15 from FF:9C68, unmodified BGR555 words. */
extern const uint16_t ct_battle_atb_palettes[2][4];
/* Bow17: original vertical projectile12E, horizontal projectile12C,
   and expanding impact108/10C/10E cells,
   reconstructed from CF:A000 descriptors and D0 pool before GBA packing.
   Four tiles per16x16 frame; palette0=projectile,1=impact, indices1..3. */
#define CT_BATTLE_CROSSBOW_FRAMES 5
extern const uint32_t ct_battle_crossbow_tiles[CT_BATTLE_CROSSBOW_FRAMES][32];
extern const uint16_t ct_battle_crossbow_palettes[2][16];
extern const uint8_t ct_battle_crossbow_frame_palette[CT_BATTLE_CROSSBOW_FRAMES];
/* Enemy tech10: three original16x16 note cellsE6/E8/EA from D1:1ED6.
   TL/TR/BL/BR packed4bpp,128bytes per frame, source indices retained.
   CD:5596 selects sheetsC8..CB/00..01. CD:F089 record0 writes palette14
   into slots9..11; slot12 retains field OBJ row0's previous colour.
   The default is Marle's original1C67 at E4:002E, observed on the actual
   opening-route source battle. A host retaining source field-palette
   history can override12 independently; it is not written by this tech.
   Six source objects can share this ROM atlas (four OBJ tiles per cell).
   CE:C280's two4-record groups preserve [frame/end,dx,dy,dwell]; the
   stationary group0 loops0,1,2,1 with six-frame dwell and(-8,-8)offset.
   Group1 supplies the source's offset-bobbing variant. */
#define CT_BATTLE_GATO_SONG_FRAMES 3
extern const uint32_t ct_battle_gato_song_tiles[CT_BATTLE_GATO_SONG_FRAMES][32];
extern const uint16_t ct_battle_gato_song_palette[16];
extern const uint8_t ct_battle_gato_song_animations[2][4][4];
/* Crono's Cyclone whirl (tech1): CD:45A6's sheets DA..DD/EF..F0 and
   D1:0060[20]'s four 32x32 frames, each four 16x16 cells [cell, flips:
   bit0 H, bit1 V] over eight unique packed cells (TL/TR/BL/BR, 128 bytes
   each). CD:692C[1] = record 08/01 puts three colours in slots 5..7.
   CE:A994's animation 0: [frame, dx, dy, dwell] from Crono's foot to the
   frame's top-left, looped (track 8's 02 00). */
#define CT_BATTLE_CYCLONE_CELLS 8
extern const uint32_t ct_battle_cyclone_tiles[CT_BATTLE_CYCLONE_CELLS][32];
extern const uint8_t ct_battle_cyclone_frames[4][4][2];
extern const uint16_t ct_battle_cyclone_palette[16];
extern const int8_t ct_battle_cyclone_animation[4][4];
#endif
