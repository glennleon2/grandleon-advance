/* C3 entry 3's picture. The SNES draws it in Mode 2:
 *   BG1  a copy of layer 0 below its top ten rows, each 8-pixel column
 *        shifted by BG3's offset table ($7E:0043, uploaded by 66DD), and
 *        alternate lines shifted by HDMA channel 1 (the shimmer)
 *   BG2  layer 0 above line 70 and layer 1 (Lavos) below it, its lower
 *        scroll from $3F (HDMA channels 2 and 3)
 *   BG2 is added onto BG1 (CGADSUB $01, TS $12) until 6A97 empties the sub
 *   screen. In the attract demo window 2 hides x < its per-line left edge,
 *   C3/01E4's curtain (HDMA channel 0, table by $0351's parity).
 * The GBA shows original lines 0-68 and then 73-163 in the attract demo
 * (FF63), as its recording did, or 94-184 in the story (FF23), where Lavos
 * climbs into the lower lines, as the story's capture of the original did.
 */
#include "lavos_rise_display.h"
#include "byte_access.h"
#include "lavos_rise.h"
#include "render.h"
#include "platform.h"
#include "storage_packet.h"
#include <string.h>

extern const uint8_t ct_lavos_rise_tiles[];
extern const uint16_t ct_lavos_rise_maps[3 * 1024];

enum {
    TILE_BYTES = 640 * 32,
    MAP_ENTRIES = 32 * 32,
    LAYER0_MAP = 0,
    LAYER1_MAP = 1,
    BG1_MAP = 2,
    /* GBA screen blocks: BG1's two shimmer variants, then layers 0 and 1. */
    SCREEN_BG1_EVEN = 12,
    SCREEN_BG1_ODD = 13,
    SCREEN_LAYER0 = 14,
    SCREEN_LAYER1 = 15,
    BG_COLOURS = 128,
    CROP_X = 8,
    GBA_WIDTH = 240,
    GBA_LINES = 160,
    /* Original lines shown: 0-68, then the lower window. Line 69 is where
       HDMA channels 2 and 3 switch BG2 to layer 1. */
    TOP_LINES = 69,
    ATTRACT_LOWER_SKIP = 4, /* 73-163 */
    STORY_LOWER_SKIP = 25,  /* 94-184 */
    ATTRACT_OPERAND_BIT = 0x40,
    RASTER_FIRST = 2, /* BG0CNT/BG1CNT through WIN0H */
    RASTER_WIDTH = 15,
    OFFSET_TABLE = 0x0043,
    OFFSET_APPLY_BG1 = 0x2000,
    OFFSET_COARSE = 0x03F8,
    SCROLL_LINES = 0xF000,
    LOWER_SCROLL = 0x003F, /* HDMA channel 2's second entry: [$003F] */
    UPPER_SCROLL = 0x350B, /* its first: [$350B] */
    CURTAIN_ODD = 0xF1C4,  /* table $688A */
    CURTAIN_EVEN = 0xF2A4, /* table $6891 */
    DISPCNT_BG0_BG1 = 0x0300,
    DISPCNT_WIN0 = 0x2000,
    BLEND_BG0_ADD_BG1 = 0x0241, /* BG0 first target, BG1 second, alpha */
    BLEND_FULL = 0x1010,
    SUB_SCREEN_BG2 = 0x02
};

typedef struct RiseCanvas {
    uint32_t rows[2][VIDEO_RASTER_WORDS + GBA_LINES * RASTER_WIDTH];
    uint16_t bg1_source[MAP_ENTRIES];
    uint16_t bg1_even[MAP_ENTRIES], bg1_odd[MAP_ENTRIES];
    uint16_t palette[BG_COLOURS], cgram[BG_COLOURS];
    uint16_t offsets[32];
    uint16_t bg3_hofs, bg1_vofs;
    uint16_t built_key[4];
    uint8_t page, palette_dirty, old_brightness, mosaic, sub_screen, built;
} RiseCanvas;

typedef char RiseCanvasFits[(sizeof(RiseCanvas) <= 240 * 160 + 256 && TILE_BYTES <= 240 * 160 + 256)
                                ? 1
                                : -1];

static RiseCanvas *canvas(void)
{
    return render_storage_scratch();
}

void lavos_rise_ppu(void *ctx, uint8_t reg, uint8_t value)
{
    RiseCanvas *c = canvas();
    (void)ctx;
    if (reg == 0x06) {
        c->mosaic = value;
    } else if (reg == 0x2D) {
        c->sub_screen = value;
    }
}

/* $7E:671F-6795 and $783C: the location's tiles and layer maps. Entry 3
   loads no colours: it shows location 107's palette as the field left it
   in $7E:2200, colour ramp included, which the field turns every two frames
   until the sequence starts. */
static int setup(CtSequenceDisplay *d, uint8_t *w)
{
    RiseCanvas *c = canvas();
    /* The tiles expand into the whole scratch area before the canvas uses it. */
    if (!ct_storage_unpack(c, TILE_BYTES, ct_lavos_rise_tiles)) {
        return -1;
    }
    platform_copy32(c, (volatile void *)0x06000000, TILE_BYTES / 4);
    memset(c, 0, sizeof(*c));
    platform_copy32(ct_lavos_rise_maps + LAYER0_MAP * MAP_ENTRIES,
                    (volatile void *)(0x06000000 + SCREEN_LAYER0 * 0x800), MAP_ENTRIES / 2);
    platform_copy32(ct_lavos_rise_maps + LAYER1_MAP * MAP_ENTRIES,
                    (volatile void *)(0x06000000 + SCREEN_LAYER1 * 0x800), MAP_ENTRIES / 2);
    memcpy(c->bg1_source, ct_lavos_rise_maps + BG1_MAP * MAP_ENTRIES, sizeof(c->bg1_source));
    memcpy(c->cgram, w + 0x2200, sizeof(c->cgram));
    c->sub_screen = 0x12;
    c->old_brightness = 0xFF;
    c->palette_dirty = 1;
    d->ready = 1;
    return 1;
}

int lavos_rise_visual(CtSequenceDisplay *d, uint8_t *w, unsigned kind, unsigned address)
{
    RiseCanvas *c = canvas();
    unsigned i;
    if (kind == CT_SEQ_VISUAL_SETUP && address == 0x671F) {
        return setup(d, w);
    }
    if (kind == LAVOS_RISE_VISUAL_HDMA && address == 0x685E) {
        return 1; /* the channels are fixed: see the header */
    }
    if (kind == CT_SEQ_VISUAL_CGRAM && address == 0x388B) {
        memcpy(c->cgram, w + 0x2200, sizeof(c->cgram));
        c->palette_dirty = 1;
        return 1;
    }
    if (kind == CT_SEQ_VISUAL_HOOK && address == 0x380B) {
        return 1; /* entry 3 draws no sprites */
    }
    if (kind == CT_SEQ_VISUAL_HOOK && address == 0x66DD) {
        for (i = 0; i < 32; i++) {
            c->offsets[i] = (uint16_t)load16(w + OFFSET_TABLE + i * 2);
        }
        c->bg3_hofs = (uint16_t)load16(w + 0x003D);
        c->bg1_vofs = (uint16_t)load16(w + 0x0B02);
        return 1;
    }
    return -1;
}

/* SNES brightness 0-15 applied to an RGB555 colour, as INIDISP scales it. */
static uint16_t dim(uint16_t colour, unsigned brightness)
{
    unsigned out = 0;
    unsigned shift;
    for (shift = 0; shift < 15; shift += 5) {
        out |= ((((colour >> shift & 31) * brightness + 7) * 34953u) >> 19) << shift;
    }
    return (uint16_t)out;
}

static void upload_palette(RiseCanvas *c, unsigned brightness)
{
    unsigned i;
    if (!c->palette_dirty && c->old_brightness == brightness) {
        return;
    }
    for (i = 0; i < BG_COLOURS; i++) {
        c->palette[i] = dim(c->cgram[i], brightness);
    }
    c->palette[0] = 0;
    platform_queue_copy(c->palette, (volatile void *)0x05000000, BG_COLOURS / 2);
    c->palette_dirty = 0;
    c->old_brightness = (uint8_t)brightness;
}

/* Mode 2: past the first, each 8-pixel column of BG1 takes the coarse part
   of its BG3 table entry instead of BG1's, the fine part staying BG1's.
   The column is looked up from the line's screen x and BG3's scroll. */
static LAVOS_HOT void shimmer_map(const RiseCanvas *c, uint16_t *out, unsigned fine)
{
    unsigned first = (CROP_X + fine) & ~7u;
    unsigned row;
    unsigned column;
    for (column = 0; column < 31; column++) {
        unsigned map_x = first + column * 8;
        int screen_x = (int)map_x - (int)fine;
        unsigned source_x = map_x;
        if (screen_x > 0) {
            unsigned entry = c->offsets[((c->bg3_hofs + (unsigned)screen_x - 1) >> 3) & 31];
            if (entry & OFFSET_APPLY_BG1) {
                source_x += entry & OFFSET_COARSE;
            }
        }
        for (row = 0; row < 32; row++) {
            out[row * 32 + ((map_x >> 3) & 31)] = c->bg1_source[row * 32 + ((source_x >> 3) & 31)];
        }
    }
}

static LAVOS_HOT void build_bg1(RiseCanvas *c, unsigned even_fine, unsigned odd_fine)
{
    uint16_t key[4] = {(uint16_t)even_fine, (uint16_t)odd_fine, c->bg3_hofs, 0};
    unsigned i;
    for (i = 0; i < 32; i++) {
        key[3] = (uint16_t)(key[3] * 31 + c->offsets[i]);
    }
    if (c->built && key[0] == c->built_key[0] && key[1] == c->built_key[1] &&
        key[2] == c->built_key[2] && key[3] == c->built_key[3]) {
        return;
    }
    memcpy(c->built_key, key, sizeof(key));
    c->built = 1;
    shimmer_map(c, c->bg1_even, even_fine);
    shimmer_map(c, c->bg1_odd, odd_fine);
    platform_queue_copy(c->bg1_even, (volatile void *)(0x06000000 + SCREEN_BG1_EVEN * 0x800),
                        MAP_ENTRIES / 2);
    platform_queue_copy(c->bg1_odd, (volatile void *)(0x06000000 + SCREEN_BG1_ODD * 0x800),
                        MAP_ENTRIES / 2);
}

static unsigned lower_skip(const CtSequenceDisplay *d)
{
    return (d->operand & ATTRACT_OPERAND_BIT) ? ATTRACT_LOWER_SKIP : STORY_LOWER_SKIP;
}

static unsigned source_line(unsigned gba_line, unsigned skip)
{
    return gba_line < TOP_LINES ? gba_line : gba_line + skip;
}

/* BG1's per-line scroll: HDMA channel 1's word for the original line. */
static unsigned line_fine(const uint8_t *w, unsigned line)
{
    return load16(w + SCROLL_LINES + line * 2) & 7;
}

static unsigned curtain_left(const uint8_t *w, unsigned line)
{
    unsigned base = (w[0x0351] & 1) ? CURTAIN_ODD : CURTAIN_EVEN;
    int left = (int)w[base + line] - CROP_X;
    if (left >= GBA_WIDTH) {
        return 0; /* the whole line hidden: an empty WIN0 */
    }
    return (unsigned)(left < 0 ? 0 : left) << 8 | GBA_WIDTH;
}

static LAVOS_HOT void line_words(const RiseCanvas *c, const uint8_t *w, uint32_t *words,
                                 unsigned gba_line, unsigned skip, unsigned even_fine, int curtain)
{
    unsigned line = source_line(gba_line, skip);
    unsigned fine = line_fine(w, line);
    unsigned upper = line < TOP_LINES;
    unsigned bg1_screen = fine == even_fine ? SCREEN_BG1_EVEN : SCREEN_BG1_ODD;
    unsigned bg2_vofs = upper ? load16(w + UPPER_SCROLL) : load16(w + LOWER_SCROLL);
    unsigned bg0cnt = bg1_screen << 8 | (c->mosaic & 0xF0 ? 0x40 : 0);
    unsigned bg1cnt = 1 | (upper ? SCREEN_LAYER0 : SCREEN_LAYER1) << 8;
    memset(words, 0, RASTER_WIDTH * 4);
    words[0] = bg0cnt | bg1cnt << 16;
    words[2] = (CROP_X + fine) | ((line + 1 + c->bg1_vofs - gba_line) & 0x1FF) << 16;
    words[3] = CROP_X | ((line + 1 + bg2_vofs - gba_line) & 0x1FF) << 16;
    words[14] = curtain ? curtain_left(w, line) : 0;
}

LAVOS_HOT void lavos_rise_render(CtSequenceDisplay *d, const uint8_t *w)
{
    RiseCanvas *c = canvas();
    int curtain = (w[0x0384] & 0x40) != 0;
    unsigned skip = lower_skip(d);
    unsigned even_fine;
    unsigned odd_fine;
    uint32_t *row0;
    uint32_t *lines;
    unsigned y;
    unsigned size;
    if (!d->ready) {
        return;
    }
    upload_palette(c, d->brightness);
    even_fine = line_fine(w, source_line(0, skip));
    odd_fine = line_fine(w, source_line(1, skip));
    build_bg1(c, even_fine, odd_fine);
    c->page ^= 1;
    row0 = c->rows[c->page];
    lines = row0 + VIDEO_RASTER_WORDS;
    memset(row0, 0, VIDEO_RASTER_WORDS * 4);
    row0[0] = DISPCNT_BG0_BG1 | (curtain ? DISPCNT_WIN0 : 0);
    row0[1] = 8;
    line_words(c, w, row0 + RASTER_FIRST, 0, skip, even_fine, curtain);
    row0[12] = 0x100;
    row0[13] = 0x01000000;
    row0[17] = 0x00A000A0;
    row0[18] = 0x3F;
    size = c->mosaic >> 4;
    row0[19] = size | size << 4;
    row0[20] =
        (c->sub_screen & SUB_SCREEN_BG2) ? (BLEND_BG0_ADD_BG1 | (uint32_t)BLEND_FULL << 16) : 0;
    for (y = 1; y < GBA_LINES; y++) {
        line_words(c, w, lines + (y - 1) * RASTER_WIDTH, y, skip, even_fine, curtain);
    }
    g_video.raster = row0;
    g_video.raster_lines = lines;
    g_video.raster_first = RASTER_FIRST;
    g_video.raster_width = RASTER_WIDTH;
}
