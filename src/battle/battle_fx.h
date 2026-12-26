#ifndef CTA_BATTLE_FX_H
#define CTA_BATTLE_FX_H
#include <stdint.h>

/* Effect-object graphics, extracted from the ROM at build time: every OBJ
   effect sheet (CD/1368, CF:A000 words over the D0 pool) as 32 GBA 4bpp
   tiles, and every frame table an effect names (C1/486A's LZ packet from
   D1:0000 / D1:0060, laid out by C1/4943 on CC:F820's grid). */
typedef struct CtBattleFxPacket {
    uint16_t table, index, first; /* D1 pointer table, entry, first cell */
    uint8_t frames, pad;
    uint8_t count[32], start[32]; /* per frame: cells, offset from first */
} CtBattleFxPacket;

extern const uint16_t ct_battle_fx_sheet_tiles[256][32];
extern const uint32_t ct_battle_fx_tile_pool[][8];
extern const uint8_t ct_battle_fx_cells[][4]; /* x, y, tile, attribute */
extern const CtBattleFxPacket ct_battle_fx_packets[];
extern const unsigned ct_battle_fx_packet_count;
#endif
