/* Copyright(c)2026 The BelthasarProject contributors. MIT.
   Native adaptation of FD/DA00..EF22 and F123; source references and MIT
   attribution: docs/gate-warp-design.md and third_party/belthasar/LICENSE. */
#include "gate_warp.h"
#include "warp_assets.h"
#include <string.h>

int gate_warp_open(CtGateWarp *g, uint8_t opcode)
{
    if (opcode < 0x80 || opcode > 0x83) {
        return 0;
    }
    memset(g, 0, sizeof *g);
    g->entry = (uint8_t)(opcode - 0x80);
    g->blank = 1;
    g->window = 3;
    memcpy(g->working_palette, ctGateBgPalette, sizeof g->working_palette);
    memcpy(g->shown_palette, ctGateBgPalette, sizeof g->shown_palette);
    return 1;
}

int gate_warp_tick(CtGateWarp *g)
{
    static const uint16_t bands[4][3] = {
        {0x2a0, 0x2c0, 0x2ff}, {0xa0, 0xc0, 0xff}, {0x40, 0x60, 0x9f}, {0x2a0, 0x2c0, 0x2ff}};
    unsigned i, t;
    uint16_t first, second;
    if (g->done) {
        return 1;
    }
    ++g->frames;
    if (g->frames <= 112) {
        return 0; /* FD/DB97, NMI off, original fixed work. */
    }
    g->blank = 0;
    if (g->frames == 113) {
        g->brightness = 0;
        return 0;
    }
    ++g->counter;
    t = g->counter;
    /* FD/DE15 uploads these before FD/DCBD/F123 change the next frame. */
    memcpy(g->shown_palette, g->working_palette, sizeof g->shown_palette);
    g->shown_radius = g->next_radius;
    g->brightness = 15;
    /* FD/DB27..DB3B: entry83 adds0098 to its5.8 pulse phase before
       looking up INIDISP. On the first pass setup leaves B=3F, so TAX
       selects FE/1CF5 instead of FD/DDF5. F123 clears B thereafter. */
    if (g->entry == 3) {
        g->brightness = (uint8_t)(ctGatePulse[t == 1 ? 32 : ((t * 0x98u) >> 8) & 31] & 15);
    }
    if (t < 0x20 || (t >= bands[g->entry][0] && t < bands[g->entry][1])) {
        g->next_radius = ctGateRadius[t & 31];
        g->window = (uint8_t)(t < 0x20 ? 3 : 2);
    } else {
        g->next_radius = 0;
        g->window = (uint8_t)(t < bands[g->entry][0] ? 0 : 8);
    }
    first = g->working_palette[129];
    second = g->working_palette[130];
    for (i = 0; i < 13; i++) {
        g->working_palette[129 + i] = g->working_palette[131 + i];
    }
    g->working_palette[142] = first;
    g->working_palette[143] = second;
    /* Byte additions wrap before multiplying. F800 is sign-magnitude ROM
       data, deliberately not a host sine or signed mathematical function. */
    for (i = 0; i < 32; i++) {
        unsigned r = (uint8_t)(ctGateSine[t & 255] + 0x80) * ctGateAmplitude[i] >> 8;
        unsigned v = (uint8_t)(ctGateSine[(t & 255) ^ 255] + 0x80) * ctGateAmplitude[i] >> 8;
        g->working_palette[16 + i] =
            (uint16_t)((g->working_palette[16 + i] & 0x7c00) | r | (v << 5));
    }
    if (t == bands[g->entry][2]) {
        g->done = 1;
        g->blank = 1;
        g->brightness = 0;
        return 1;
    }
    return 0;
}

/* FD/EB8B's hardware-divider disc. Only the 32 original radius-table inputs
   are accepted; all nonzero entries are2..127, so the divider cannot stall
   as its low-byte quotient would for an invented radius1. */
static void half_widths(uint8_t radius, uint8_t half[256])
{
    unsigned quotient = 256u / radius, x = (unsigned)radius * 256u + 128u, y = 0;
    unsigned iterations = 0;
    memset(half, 0, 256);
    for (;;) {
        unsigned index = y >> 8;
        x = (x - quotient * index) & 65535u;
        if (x & 32768u) {
            break;
        }
        half[index] = (uint8_t)(x >> 8);
        if (index < 255) {
            half[index + 1] = (uint8_t)x; /* original overlapping word store */
        }
        y = (y + quotient * (x >> 8)) & 65535u;
        if (++iterations == 4096) {
            break; /* corrupt data cannot overrun the stack */
        }
    }
}

void gate_warp_raster(const CtGateWarp *g, uint32_t rows[CT_GATE_LINES][CT_GATE_WORDS])
{
    unsigned y, r = g->shown_radius;
    uint8_t half[256];
    if (r) {
        half_widths((uint8_t)r, half);
    }
    for (y = 0; y < CT_GATE_LINES; y++) {
        unsigned visible = y < 160 ? y : 159;
        unsigned line = CT_GATE_CROP_Y + visible + 1; /* SNES drawLine starts at1. */
        int scale = ctGateScale[line + 15];
        unsigned scroll = line <= 112 ? ((g->counter << 2) & 511u)
                                      : ((((g->counter ^ 255u) & 255u) * 4u - 112u) & 511u);
        int refx = ((scale * -128) & ~63) + (128 << 8) + scale * CT_GATE_CROP_X;
        int refy =
            ((scale * (int)line) & ~63) + ((scale * -112) & ~63) + (int)((scroll + 112) << 8);
        uint16_t window = 0;
        unsigned index = CT_GATE_CROP_Y + visible + 16;
        if (r && index >= 128 - r && index < 127 + r) {
            unsigned d = index < 127 ? 127 - index : index - 127;
            unsigned h = half[d], left = 128 - h, right = 128 + h + 1;
            left = left > CT_GATE_CROP_X ? left - CT_GATE_CROP_X : 0;
            right = right > CT_GATE_CROP_X ? right - CT_GATE_CROP_X : 0;
            if (left > 240) {
                left = 240;
            }
            if (right > 240) {
                right = 240;
            }
            if (left < right) {
                window = (uint16_t)((left << 8) | right);
            }
        }
        rows[y][0] = rows[y][4] = (uint32_t)scale;
        rows[y][1] = rows[y][5] = (uint32_t)scale << 16;
        rows[y][2] = rows[y][6] = (uint32_t)refx & 0x0fffffffu;
        rows[y][3] = rows[y][7] = (uint32_t)refy & 0x0fffffffu;
        rows[y][8] = window;
    }
}
