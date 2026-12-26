/* Overworld palettes: rows, fades and sprite colours. Part of world_ambient.c. */

/* C2:1DD4: copy one palette row from $7E:C000+ into the CGRAM staging. */
static int palette_word(unsigned bank, unsigned source, unsigned *value)
{
    const CtWorldAmbientEra *e = ct_world_ambient + A->era;
    /* C6:F5E0/F600 white and F620 black rows, used by the original Epoch
       departure/arrival programs. F5E0's first entry stays transparent. */
    if (bank == 0xC6 && source >= 0xF5E0 && source < 0xF640) {
        *value = source == 0xF5E0 || source >= 0xF620 ? 0 : 0x7FFF;
        return 1;
    }
    if (bank == 0x7F && source >= 0x8D00 && source < 0x8E00) {
        unsigned row = (source - 0x8D00) / 32, col = (source & 31) / 2;
        if (row >= 4 && row < 7 && col < 8 && A->party[row - 4] < 7) {
            *value = ct_world_party_palette[A->party[row - 4] * 8 + col];
        } else {
            *value = e->obj_palette[(source - 0x8D00) / 2];
        }
        return 1;
    }
    /* C2:73DF copies the time gauge's CGRAM to $7E:C000 over the world's
       cycle rows; C2:2930 reloads those when the world returns. */
    if (bank == 0x7E && world_ambient_gauge_shown(A) && source >= CYCLE_BASE &&
        source - CYCLE_BASE < sizeof(ct_world_gauge_palette)) {
        *value = ct_world_gauge_palette[(source - CYCLE_BASE) / 2];
        return 1;
    }
    if (bank == 0x7E && A->omen_tile && source >= OMEN_CYCLE_BASE &&
        source - OMEN_CYCLE_BASE + 2 <= CT_WORLD_OMEN_CYCLE_BYTES) {
        const uint8_t *p = ct_world_omen_cycle + source - OMEN_CYCLE_BASE;
        *value = p[0] | p[1] << 8;
        return 1;
    }
    if (bank == 0x7E && source >= CYCLE_BASE && source - CYCLE_BASE + 2 <= e->cycle_size) {
        const uint8_t *p = e->cycle + source - CYCLE_BASE;
        *value = p[0] | p[1] << 8;
        return 1;
    }
    if (bank == 0x7F && A->palette_buffer == PALETTE_BUFFER_WRECK && source >= 0x8C00 &&
        source < 0x8C00 + CT_WORLD_WRECK_COLOURS * 2) {
        *value = ct_world_wreck_palette[(source - 0x8C00) / 2];
        return 1;
    }
    if (bank == 0x7F && A->palette_buffer == PALETTE_BUFFER_RECORDING && source >= 0x8C00 &&
        source < 0x8CA0) {
        *value = ct_world_recording.obj_palette[(source - 0x8C00) / 2];
        return 1;
    }
    return 0;
}

static void palette_row(void)
{
    unsigned row = ob(0x32) & 15, src = ob16(0x35), i;
    if (ob(0x02)) {
        wr(OW_PALETTE_USERS + row, rd(OW_PALETTE_USERS + row) - 1);
        carry = 1;
        return;
    }
    if (ob(0x34)) {
        (void)spawn(CLASS_PALETTE_FADE, 0);
        carry = 1;
        return;
    }
    obw(0x02, 1);
    wr(OW_PALETTE_USERS + row, rd(OW_PALETTE_USERS + row) + 1);
    for (i = 0; i < 16; i++) {
        unsigned value;
        if (!palette_word(ob(0x37), src + i * 2, &value)) {
            ++A->skipped;
            return;
        }
        wr16(STAGING + row * 32 + i * 2, value);
    }
    ++A->palette_serial[row];
}

/* C2:1E38..2061:32 source interpolation steps using the original signed
   component counters. The object's+10..3F hold the48 counters, as on SNES. */
static void palette_fade(void)
{
    unsigned row = (ob(0x02) ? ob(0x07) : ob(0x32)) & 15, i, channel;
    if (ob(0x02) == 2) {
        wr(OW_PALETTE_USERS + row, rd(OW_PALETTE_USERS + row) - 1);
        carry = 1;
        return;
    }
    if (!ob(0x02)) {
        unsigned source = ob16(0x35), bank = ob(0x37), delay = ob(0x34);
        obw(0x02, 1);
        obw16(0x03, 0);
        obw(0x05, 0);
        obw(0x07, row);
        obw(0x09, delay);
        wr(OW_PALETTE_USERS + row, rd(OW_PALETTE_USERS + row) + 1);
        for (i = 0; i < 16; i++) {
            unsigned target, current = rd16(STAGING + row * 32 + i * 2);
            if (!palette_word(bank, source + i * 2, &target)) {
                ++A->skipped;
                wr(OW_PALETTE_USERS + row, rd(OW_PALETTE_USERS + row) - 1);
                carry = 1;
                return;
            }
            for (channel = 0; channel < 3; channel++) {
                int delta =
                    (int)((target >> (channel * 5)) & 31) - (int)((current >> (channel * 5)) & 31);
                obw(0x10 + channel * 16 + i,
                    delta < 0 ? 0x80 | ((unsigned)-delta + 31) : (unsigned)delta);
            }
        }
        return;
    }
    /* C2:1E8B: a fade that finds another user on its row ends itself. */
    if (rd(OW_PALETTE_USERS + row) != 1) {
        wr(OW_PALETTE_USERS + row, rd(OW_PALETTE_USERS + row) - 1);
        carry = 1;
        return;
    }
    if (ob16(0x03) < ob(0x09)) {
        return;
    }
    obw16(0x03, 0);
    for (i = 0; i < 16; i++) {
        unsigned value = rd16(STAGING + row * 32 + i * 2);
        for (channel = 0; channel < 3; channel++) {
            unsigned off = 0x10 + channel * 16 + i, state = ob(off),
                     step = ct_world_color_steps[state & 63];
            if (!state) {
                continue;
            }
            if (step) {
                value =
                    (state & 0x80) ? value - (1u << (channel * 5)) : value + (1u << (channel * 5));
            }
            obw(off, (state & 0x80) ? state - 1 : state + 1);
        }
        wr16(STAGING + row * 32 + i * 2, value);
    }
    ++A->palette_serial[row];
    obw(0x05, ob(0x05) + 1);
    if (ob(0x05) == 32) {
        obw(0x02, 2);
    }
}

/* The operand of the opcode that spawned a fade (its inherited +7). */
static unsigned fade_operand(void)
{
    unsigned saved = pc, v;
    pc = ob16(0x07);
    v = sb(1);
    pc = saved;
    return v;
}

/* C2:20A2: one brightness step down every N frames, then forced blank. */
static void fade_out(void)
{
    if (!ob(0x02)) {
        unsigned n;
        if (rd(OW_FADE_BUSY) & 2) {
            carry = 1;
            return;
        }
        wr(OW_FADE_BUSY, rd(OW_FADE_BUSY) | 2);
        obw(0x02, 1);
        n = fade_operand();
        if (!n) {
            wr(OW_FORCED_BLANK, 0x80);
            wr(OW_BRIGHTNESS, 0);
            carry = 1;
            return;
        }
        obw(0x0A, n);
        obw16(0x03, 0);
    }
    if (ob(0x03) < ob(0x0A)) {
        return;
    }
    obw16(0x03, 0);
    if (rd(OW_BRIGHTNESS)) {
        wr(OW_BRIGHTNESS, rd(OW_BRIGHTNESS) - 1);
        if (rd(OW_BRIGHTNESS)) {
            return;
        }
    }
    wr(OW_FORCED_BLANK, 0x80);
    wr(OW_FADE_BUSY, rd(OW_FADE_BUSY) & ~2);
    carry = 1;
}

/* C2:2105: one step up every N frames to full brightness. */
static void fade_in(void)
{
    switch (ob(0x02)) {
    case 0: {
        unsigned n;
        if (rd(OW_FADE_BUSY)) {
            wr(OW_FADE_BUSY, rd(OW_FADE_BUSY) & ~1);
            carry = 1;
            return;
        }
        /* C2 loads a world black and its arrival script brightens it here;
           world_ambient_begin starts the port's loads lit. From full the
           steps below would run past 15 and wrap, so it is done already. */
        if (rd(OW_BRIGHTNESS) >= 15 && !(rd(OW_FORCED_BLANK) & 0x80)) {
            carry = 1;
            return;
        }
        wr(OW_FADE_BUSY, rd(OW_FADE_BUSY) | 1);
        n = fade_operand();
        if (!n) {
            wr(OW_FORCED_BLANK, 0);
            wr(OW_BRIGHTNESS, 15);
            obw(0x02, 3);
            return;
        }
        obw(0x0A, n);
        obw(0x02, rd(OW_BRIGHTNESS) ? 2 : 1);
        obw16(0x03, 0);
        return;
    }
    case 1:
        if (rd(OW_FADE_BUSY) & 2) {
            break;
        }
        if (ob(0x03) >= ob(0x0A)) {
            obw(0x02, 2);
            obw16(0x03, 0);
            wr(OW_FORCED_BLANK, 0);
            wr(OW_BRIGHTNESS, rd(OW_BRIGHTNESS) + 1);
        }
        return;
    case 2:
        if (rd(OW_FADE_BUSY) & 2) {
            break;
        }
        if (ob(0x03) < ob(0x0A)) {
            return;
        }
        obw16(0x03, 0);
        wr(OW_BRIGHTNESS, rd(OW_BRIGHTNESS) + 1);
        if (rd(OW_BRIGHTNESS) != 15) {
            return;
        }
        break;
    default:
        break;
    }
    wr(OW_FADE_BUSY, rd(OW_FADE_BUSY) & ~1);
    carry = 1;
}

/* C2:2D13's party rows: each member's eight colours at the start of OBJ
   rows 12-14. */
static void load_party_palettes(void)
{
    unsigned i;
    for (i = 0; i < 3; i++) {
        if (A->party[i] < 7) {
            memcpy(A->block.palette_staging[PARTY_PALETTE_ROW + i],
                   ct_world_party_palette + A->party[i] * 8, 16);
            ++A->palette_serial[12 + i];
        }
    }
}

#include "world_vehicle.inc"

/* C2:2D91: from story $D4 the worlds that show the Black Omen load its
   graphics (OBJ VRAM word $0C00, or $0000 on $1F6), its palette row
   ($0A40, or $0A60/$0A80 on $1F1 by $7F:01F1 bit 7; none on $1F6) and its
   glow rows at $7E:C600 (C2:7B9F). */
static void black_omen_resources(WorldAmbient *a, const uint8_t *global)
{
    unsigned location = 0x1F0u + a->era, row;
    if (global[STORY_CHAPTER] < STORY_CHAPTER_BLACK_OMEN) {
        return;
    }
    switch (location) {
    case 0x1F0:
    case 0x1F2:
        row = 1;
        break;
    case 0x1F1:
        row = (global[STORY_WORLD_600AD] & STORY_WORLD_600AD_OMEN) ? 2 : 3;
        break;
    case 0x1F6:
        a->omen_tile = 1;
        return;
    default:
        return;
    }
    a->omen_tile = OMEN_TILE + 1;
    memcpy(a->block.palette_staging[OBJ_PALETTE_ROW + row], ct_world_omen_palette,
           sizeof(ct_world_omen_palette));
}

/* C2:2CC1's OBJ palette: the era's rows 8-15, then the Black Omen's. */
static void load_obj_palettes(WorldAmbient *a, const uint8_t *global)
{
    const CtWorldAmbientEra *e = ct_world_ambient + a->era;
    memcpy(a->block.palette_staging[OBJ_PALETTE_ROW], e->obj_palette,
           sizeof(e->obj_palette[0]) * 128);
    if (!a->intro && global) {
        black_omen_resources(a, global);
    }
}

#include "world_gauge.inc"
