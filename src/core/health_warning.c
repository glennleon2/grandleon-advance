/* The health and safety page, shown once at power on. tools/make_health_page.py
   draws it; its inked rows are kept as a 1bpp deflate packet and expanded once
   into BG0 4bpp tiles, with no RAM beyond the render scratch they are unpacked
   into.

   Timing follows later GBA cartridges (docs/health-warning.md): the page
   fades in from white over 30 frames, "Press any button to continue."
   starts pulsing 120 frames after the page appears, and only then does a
   button count. The prompt's ink runs paper to black and back every 60
   frames; a press fades everything to black over 30 frames. */
#include "health_warning.h"
#include "health_warning_assets.h"
#include "platform.h"
#include "render.h"
#include "storage_packet.h"

enum {
    FADE_FRAMES = 30,
    PROMPT_START = 120,
    PULSE_FRAMES = 60,
    PULSE_HALF = 30,
    LEVELS = 16,
    PAGE_TILES_WIDE = 30,
    PAGE_LINES = 160,
    PAGE_TILE_ROWS = PAGE_LINES / 8,
    MAP_BLOCK = 31, /* BG0 screen block: 0x0600F800 */
    OAM_ENTRIES = 128,
    PROMPT_SLOT = 3,
    DISPLAY = 0x1140, /* mode 0, BG0, OBJ, 1D OBJ tiles */
    BG0_CONTROL = MAP_BLOCK << 8,
    BLEND_LAYERS = 0x0031, /* BG0, OBJ and backdrop */
    BLEND_WHITEN = 0x0080,
    BLEND_DARKEN = 0x00c0,
    OBJ_HIDDEN = 0x0200
};

#define PAGE_ROWS_BYTES (CT_HEALTH_WARNING_ROWS * CT_HEALTH_WARNING_ROW_BYTES)
#define VRAM16(offset)  ((volatile uint16_t *)(0x06000000u + (offset)))
#define VRAM32(offset)  ((volatile uint32_t *)(0x06000000u + (offset)))

static uint32_t registers[VIDEO_RASTER_WORDS] = {
    DISPLAY, 0x0008, BG0_CONTROL, 0,          0, 0,      0,
    0,       0x0100, 0x01000000,  0,          0, 0x0100, 0x01000000,
    0,       0,      0,           0x00a000a0, 0, 0,      BLEND_LAYERS | BLEND_WHITEN,
    LEVELS};
static uint16_t prompt_colours[2] __attribute__((aligned(4)));

/* ceil(step * 16 / 30): the cartridge's 16 levels over 30 frames. */
static unsigned level(unsigned step)
{
    return (step * LEVELS + FADE_FRAMES - 1) / FADE_FRAMES;
}

/* Prompt ink over one pulse: paper to black in 30 frames, then back. */
static unsigned pulse(unsigned frame)
{
    if (frame < PULSE_HALF) {
        return level(frame);
    }
    return LEVELS - level(frame - (PULSE_HALF - 1));
}

void ct_health_warning_reset(CtHealthWarning *warning)
{
    warning->frame = 0;
    warning->fade_out = 0;
    warning->phase = CT_HEALTH_WARNING_FADE_IN;
    warning->prompt_dark = 0;
}

int ct_health_warning_tick(CtHealthWarning *warning, uint16_t pressed)
{
    switch (warning->phase) {
    case CT_HEALTH_WARNING_FADE_IN:
        if (++warning->frame >= FADE_FRAMES) {
            warning->phase = CT_HEALTH_WARNING_WAIT;
        }
        return 0;
    case CT_HEALTH_WARNING_WAIT:
        ++warning->frame;
        /* Stay inside one pulse so the counter never wraps. */
        if (warning->frame >= PROMPT_START + PULSE_FRAMES) {
            warning->frame -= PULSE_FRAMES;
        }
        if (warning->frame < PROMPT_START) {
            return 0;
        }
        warning->prompt_dark = (uint8_t)pulse(warning->frame - PROMPT_START);
        if (pressed) {
            warning->phase = CT_HEALTH_WARNING_FADE_OUT;
            warning->fade_out = 0;
        }
        return 0;
    case CT_HEALTH_WARNING_FADE_OUT:
        if (++warning->fade_out < FADE_FRAMES) {
            return 0;
        }
        warning->phase = CT_HEALTH_WARNING_DONE;
        return 1;
    default:
        return 1;
    }
}

int ct_health_warning_fade(const CtHealthWarning *warning)
{
    switch (warning->phase) {
    case CT_HEALTH_WARNING_FADE_IN:
        return LEVELS - (int)level(warning->frame);
    case CT_HEALTH_WARNING_WAIT:
        return 0;
    case CT_HEALTH_WARNING_FADE_OUT:
        return -(int)level(warning->fade_out);
    default:
        return -LEVELS;
    }
}

/* One 1bpp byte (bit 0 left) as a 4bpp tile row in `slot`. */
static uint32_t spread(unsigned bits, unsigned slot)
{
    static const uint16_t nibbles[16] = {0x0000, 0x0001, 0x0010, 0x0011, 0x0100, 0x0101,
                                         0x0110, 0x0111, 0x1000, 0x1001, 0x1010, 0x1011,
                                         0x1100, 0x1101, 0x1110, 0x1111};
    return ((uint32_t)nibbles[bits & 15] | (uint32_t)nibbles[bits >> 4] << 16) * slot;
}

/* First line after a band: its first line plus its line count. */
static unsigned band_end(unsigned band)
{
    return (unsigned)ct_health_warning_bands[band * 3] + ct_health_warning_bands[band * 3 + 1];
}

/* Tile 1 + ty * 30 + tx holds page cell (tx, ty); tile 0 stays blank. */
static void load_tiles(const uint8_t *rows)
{
    unsigned band = 0, line, x;
    for (line = 0; line < PAGE_LINES; line++) {
        const uint8_t *source = 0;
        unsigned slot = 0, offset = (1 + (line >> 3) * PAGE_TILES_WIDE) * 32 + (line & 7) * 4;
        while (band < CT_HEALTH_WARNING_BANDS && line >= band_end(band)) {
            ++band;
        }
        if (band < CT_HEALTH_WARNING_BANDS && line >= ct_health_warning_bands[band * 3]) {
            source = rows;
            slot = ct_health_warning_bands[band * 3 + 2];
            rows += CT_HEALTH_WARNING_ROW_BYTES;
        }
        for (x = 0; x < PAGE_TILES_WIDE; x++, offset += 32) {
            *VRAM32(offset) = source ? spread(source[x], slot) : 0;
        }
    }
}

static void load_map(void)
{
    unsigned x, y;
    platform_fill32(0, VRAM32(0), 8);
    platform_fill32(0, VRAM32(MAP_BLOCK * 0x800u), 0x800 / 4);
    for (y = 0; y < PAGE_TILE_ROWS; y++) {
        for (x = 0; x < PAGE_TILES_WIDE; x++) {
            *VRAM16(MAP_BLOCK * 0x800u + (y * 32 + x) * 2) =
                (uint16_t)(1 + y * PAGE_TILES_WIDE + x);
        }
    }
}

static void load_triangle(void)
{
    volatile uint16_t *oam = (volatile uint16_t *)0x07000000u;
    unsigned i;
    platform_copy32(ct_health_warning_triangle, VRAM32(0x10000u), 16);
    for (i = 0; i < OAM_ENTRIES; i++) {
        const uint16_t *entry = ct_health_warning_oam + i * 3;
        oam[i * 4] = i < CT_HEALTH_WARNING_OBJS ? entry[0] : OBJ_HIDDEN;
        oam[i * 4 + 1] = i < CT_HEALTH_WARNING_OBJS ? entry[1] : 0;
        oam[i * 4 + 2] = i < CT_HEALTH_WARNING_OBJS ? entry[2] : 0;
    }
}

static void load_palettes(void)
{
    volatile uint16_t *bg = (volatile uint16_t *)0x05000000u,
                      *obj = (volatile uint16_t *)0x05000200u;
    unsigned i;
    for (i = 0; i < 4; i++) {
        bg[i] = ct_health_warning_colours[i];
        obj[i] = ct_health_warning_triangle_colours[i];
    }
    prompt_colours[0] = ct_health_warning_colours[2];
    prompt_colours[1] = ct_health_warning_colours[PROMPT_SLOT];
}

void ct_health_warning_begin(CtHealthWarning *warning)
{
    uint8_t *rows = render_storage_scratch();
    ct_health_warning_reset(warning);
    /* All white at once: every layer whitened while VRAM is written. */
    REG32(0x040000b8) = 0;
    REG16(0x04000050) = BLEND_LAYERS | BLEND_WHITEN;
    REG16(0x04000054) = LEVELS;
    REG_DISPCNT = DISPLAY;
    if (!ct_storage_unpack(rows, PAGE_ROWS_BYTES, ct_health_warning_rows)) {
        warning->phase = CT_HEALTH_WARNING_DONE;
        return;
    }
    load_palettes();
    load_map();
    load_tiles(rows);
    load_triangle();
    g_video.raster = registers;
    g_video.raster_width = 0;
}

void ct_health_warning_render(const CtHealthWarning *warning)
{
    int fade = ct_health_warning_fade(warning);
    unsigned dark = warning->prompt_dark, paper = 31u * (LEVELS - dark) / LEVELS;
    uint16_t prompt = (uint16_t)(paper | paper << 5 | paper << 10);
    /* The blend mode flips on the fade-out's first frame, while BLDY is
       still 0, so a VBlank between these two writes shows no wrong step. */
    registers[20] =
        BLEND_LAYERS | (warning->phase >= CT_HEALTH_WARNING_FADE_OUT ? BLEND_DARKEN : BLEND_WHITEN);
    registers[21] = (uint32_t)(fade < 0 ? -fade : fade);
    g_video.raster = registers;
    g_video.raster_width = 0;
    if (prompt_colours[1] != prompt) {
        prompt_colours[1] = prompt;
        platform_queue_copy(prompt_colours, (volatile void *)0x05000004u, 1);
    }
}
