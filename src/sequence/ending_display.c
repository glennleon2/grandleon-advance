/* The endings' pictures on the GBA's own layers. The original logic runs in the borrowed 64 KiB
   arena; the scenes' files load the art its setups name and turn its registers, OAM and colours
   into GBA ones. This file chooses the scene and sends the colours. Working memory is the render
   scratch. */
#pragma GCC optimize("O2")
#include "byte_access.h"
#include "ending_display.h"
#include "ending_canvas.h"
#include "ending_sequence.h"
#include "ending_text.h"
#include "epoch_crash.h"
#include "render.h"
#include "snes_sprite.h"
#include <string.h>

enum { FIRST_LOAD = 40 /* refreshes before the setup */ };

EndingCanvas *ending_canvas(void)
{
    return render_storage_scratch();
}

void *ending_scene_memory(void)
{
    return ending_canvas() + 1;
}

const uint8_t *ending_load_part(const uint8_t *part, uint32_t address, unsigned bytes)
{
    platform_copy32(part, (volatile void *)(uintptr_t)address, bytes / 4);
    return part + bytes;
}

/* ------------------------------------------------------ the staff pages -- */
enum {
    OBJ_TILES = 0x06010000,
    LETTER_TILE = 16, /* right of the first SNES tile table */
    LETTER_PALETTE = 7,
    LETTER_ATTRIBUTE = 0x3F
};

void ending_load_letters(uint32_t *room)
{
    enum { LETTER_ROW = 16 * 32, OBJ_ROW = 32 * 32 };

    const uint8_t *letters = (const uint8_t *)room;
    ending_text_page_tiles(room);
    letters = ending_load_part(letters, OBJ_TILES + LETTER_TILE * 32, LETTER_ROW);
    ending_load_part(letters, OBJ_TILES + LETTER_TILE * 32 + OBJ_ROW, LETTER_ROW);
}

/* A staff page whose letters the logic is about to place. */
static void keep_page(EndingCanvas *c, const uint8_t *w, unsigned text)
{
    c->page_text = (uint16_t)text;
    c->page_x = w[0x64D6]; /* the pen, in $64CA's own operands */
    c->page_y = w[0x64DA];
}

/* The sprites of $0700, the source's own letters left out, after `used` others. */
ENDING_FAST static void
picture_oam(uint16_t (*out)[4], unsigned used, const uint8_t *w, int top, unsigned shape)
{
    enum { HIGH_TABLE = 0x0900 };

    SnesView view = {ENDING_CROP_X, top, CTA_SCREEN_W, ENDING_SHOWN_LINES};
    const uint8_t *sprite = w + 0x0700;
    for (unsigned n = 0; n < ENDING_SPRITES && used < ENDING_SPRITES; n++, sprite += 4) {
        unsigned high = w[HIGH_TABLE + (n >> 2)] >> (n & 3) * 2 & 3;
        if (sprite[3] != LETTER_ATTRIBUTE &&
            snes_sprite_convert(out[used], sprite, high, &view)) {
            out[used++][0] |= (uint16_t)shape;
        }
    }
    while (used < ENDING_SPRITES) {
        out[used++][0] = ENDING_HIDDEN_SPRITE;
    }
}

void ending_place_sprites(EndingCanvas *c, const uint8_t *w, const EndingView *view, unsigned shape)
{
    uint16_t(*sprites)[4] = (uint16_t(*)[4])c->oam;
    unsigned letters = 0;
    if (c->page_text) {
        EndingPageStyle style = {c->page_x,
                                 c->page_y,
                                 view->page_left,
                                 view->page_top,
                                 ENDING_SHOWN_LINES,
                                 (uint16_t)shape,
                                 LETTER_TILE | LETTER_PALETTE << 12};
        letters = ending_text_page(sprites, ENDING_SPRITES, w + c->page_text, &style);
        c->page_text = 0;
    }
    picture_oam(sprites, letters, w, view->top, shape);
    c->oam_dirty = 1;
}

void ending_sprite_list(uint8_t *w, unsigned list, int skip_below)
{
    enum { LINES = 224 };

    unsigned oam = load16(w + 0x11), high = load16(w + 0x13);
    for (unsigned left = w[list++]; --left; list += 4) {
        uint8_t *sprite = w + 0x0700 + oam;
        unsigned line = w[list + 3] + load16(w + 0x17);
        sprite[2] = w[list];
        sprite[3] = w[list + 1];
        sprite[0] = (uint8_t)(w[list + 2] + w[0x15]);
        if (skip_below && line >= LINES) {
            continue; /* A071: the next sprite takes its place */
        }
        sprite[1] = (uint8_t)line;
        w[high] = (uint8_t)(w[high] >> 2 | 0x80);
        oam += 4;
        high += !(oam & 15);
    }
    store16(w + 0x13, high);
    store16(w + 0x11, oam);
}

int ending_opaque_window(uint32_t *r, const uint8_t *w, int top)
{
    int y = w[0x9070] + w[0x9073] - top, bottom = y + w[0x9076] + w[0x9079];
    int left = w[0x9077] - ENDING_CROP_X, right = w[0x9078] + 1 - ENDING_CROP_X;
    y = y < 0 ? 0 : y;
    left = left < 0 ? 0 : left;
    right = right > CTA_SCREEN_W ? CTA_SCREEN_W : right;
    bottom = bottom > ENDING_SHOWN_LINES ? ENDING_SHOWN_LINES : bottom;
    int empty = y >= bottom || left >= right;
    r[16] = empty ? 0 : (uint32_t)(left << 8 | right);
    r[17] = empty ? 0 : (uint32_t)(y << 8 | bottom);
    return bottom;
}

int ending_ground_task(unsigned address)
{
    return address == 0x9ABD || address == 0x8850 || address == 0x9BF9;
}

void ending_show_plane(EndingCanvas *c, const EndingPlane *p, int top)
{
    int centre_x = ending_signed13(p->centre_x), centre_y = ending_signed13(p->centre_y);
    int dx = ENDING_CROP_X + ending_signed13(p->scroll_x) - centre_x;
    int dy = top + 1 + ending_signed13(p->scroll_y) - centre_y;
    c->registers[8] = (uint16_t)p->a | (uint32_t)p->b << 16;
    c->registers[9] = (uint16_t)p->c | (uint32_t)p->d << 16;
    c->registers[10] = (uint32_t)(p->a * dx + p->b * dy + centre_x * 256);
    c->registers[11] = (uint32_t)(p->c * dx + p->d * dy + centre_y * 256);
}

/* ---------------------------------------------------------- the colours -- */
/* CGRAM under INIDISP's brightness. */
ENDING_FAST static void
dim_colours(uint16_t *out, const uint16_t *in, unsigned count, unsigned brightness)
{
    uint32_t level[32];
    for (unsigned i = 0; i < 32; i++) {
        level[i] = (i * brightness * 0x1112 + 0x7FFF) >> 16; /* (i * brightness + 7) / 15 */
    }
    for (unsigned i = 0; i < count; i++) {
        unsigned colour = in[i];
        out[i] = (uint16_t)(level[colour & 31] | level[colour >> 5 & 31] << 5 |
                            level[colour >> 10 & 31] << 10);
    }
}

/* GBA sprite banks 0-7 are SNES colours 128-255, which 8bpp backgrounds use as well. Returns
   whether new colours were made. */
static int send_palette(EndingCanvas *c, unsigned brightness)
{
    if (!c->palette_dirty && c->shown_brightness == brightness) {
        return 0;
    }
    c->palette_dirty = 0;
    c->shown_brightness = (uint8_t)brightness;
    dim_colours(c->palette, c->cgram, ENDING_CGRAM_COLOURS, brightness);
    platform_queue_copy(c->palette, (volatile void *)0x05000000, ENDING_CGRAM_COLOURS / 2);
    platform_queue_copy(c->palette + ENDING_OBJ_COLOURS, (volatile void *)0x05000200,
                        ENDING_OBJ_COLOURS / 2);
    return 1;
}

/* Keep $7E:2200's colours; returns whether any changed. */
ENDING_FAST static unsigned update_colours(PlatformWord *kept, const PlatformWord *shadow)
{
    unsigned changed = 0;
    for (unsigned i = 0; i < ENDING_CGRAM_COLOURS / 2; i++) {
        uint32_t pair = shadow[i];
        changed |= kept[i] ^ pair;
        kept[i] = pair;
    }
    return changed != 0;
}

static void capture_cgram(EndingCanvas *c, const uint8_t *w)
{
    c->palette_dirty |=
        (uint8_t)update_colours((PlatformWord *)c->cgram, (const PlatformWord *)(w + 0x2200));
}

int ending_display_has(uint8_t operand)
{
    return operand == 0x2A || operand == 0x2B || operand == 0x2D || operand == 0x2E ||
           operand == 0x2F;
}

unsigned ending_display_setup_frame(uint8_t operand)
{
    enum { CREDITS_SETUP_FRAME = 43, FAIR_SETUP_FRAME = 47, PLAIN_SETUP_FRAME = 51 };

    return operand == 0x2B                      ? FAIR_SETUP_FRAME
           : operand == 0x2A || operand == 0x2D ? CREDITS_SETUP_FRAME
                                                : PLAIN_SETUP_FRAME;
}

void ending_display_begin(uint8_t operand)
{
    EndingCanvas *c = ending_canvas();
    memset(c, 0, sizeof *c);
    c->palette_dirty = 1;
    c->opening = 1;
    c->operand = operand;
    c->clock = (uint16_t)ending_display_setup_frame(operand);
}

void ending_display_load(uint8_t operand, unsigned left)
{
    EndingCanvas *c = ending_canvas();
    unsigned step = FIRST_LOAD - left;
    if (left > FIRST_LOAD) {
        return;
    }
    if (!step) {
        /* After the last owner's final queued copies, right before the first tiles. */
        platform_video_clear();
        c->loaded = 1;
    }
    if (operand == 0x2D) {
        c->loaded &= (uint8_t)(step ? 1 : ending_stars_load());
    } else if (step < ENDING_WORLD_LOAD_STEPS) {
        c->loaded &= (uint8_t)ending_world_load(step);
    }
}

static int load_scene_art(unsigned scene)
{
    return scene == ENDING_WORLD ? ending_world_reload()
           : scene == ENDING_SKY ? ending_sky_reload()
                                 : ending_space_reload();
}

int ending_display_reload(void)
{
    EndingCanvas *c = ending_canvas();
    if (!c->reload) {
        return 0;
    }
    if (c->load_due) {
        c->load_due = 0;
        if (!load_scene_art(c->scene)) {
            return -1;
        }
    }
    c->reload--;
    c->clock++;
    return 1;
}

static int run_call(EndingCanvas *c, uint8_t *w, unsigned address, unsigned page)
{
    return ending_space_has_call(address) ? ending_space_call(c, w, address)
           : ending_sky_has_call(address) ? ending_sky_call(c, w, address)
                                          : ending_world_call(c, w, address, page);
}

static int run_task(EndingCanvas *c, uint8_t *w, unsigned address, const CtRaceIo *io)
{
    if (c->scene == ENDING_WORLD) {
        return ending_world_task(w, address, io);
    }
    if (ending_ground_task(address)) {
        return 1;
    }
    return c->scene == ENDING_SPACE ? ending_space_task(w, address) : -1;
}

static int run_hook(EndingCanvas *c, uint8_t *w, unsigned address, const CtRaceIo *io)
{
    switch (c->scene) {
    case ENDING_WORLD:
        return ending_world_hook(c, w, address, io);
    case ENDING_SKY:
        return ending_sky_hook(c, w, address);
    case ENDING_SPACE:
        return ending_space_hook(c, w, address);
    default:
        return ending_stars_hook(c, w, address);
    }
}

int ending_display_visual(CtSequenceDisplay *d, uint8_t *w, const CtRaceIo *io, unsigned kind,
                          unsigned address, unsigned slot)
{
    EndingCanvas *c = ending_canvas();
    (void)d;
    if (!c->loaded) {
        return -1;
    }
    switch (kind) {
    case CT_END_VISUAL_STARS_SETUP:
        return ending_stars_setup(c, w);
    case CT_END_VISUAL_ENDING_SETUP_A:
        c->scene = ENDING_WORLD;
        return ending_world_setup(w, io);
    case CT_END_VISUAL_ENDING_SETUP_B:
        c->opening = 0;
        return ending_world_arrive(w, io);
    case CT_END_VISUAL_CALL:
        return run_call(c, w, address, slot);
    case CT_END_VISUAL_TASK:
        return run_task(c, w, address, io);
    case CT_END_VISUAL_PAGE:
        keep_page(c, w, address);
        return 1;
    case CT_END_VISUAL_QUAD:
        ending_space_window(w);
        return 1;
    case CT_END_VISUAL_SPRITE_LIST:
        if (slot == CT_END_LIST_WITHIN_PICTURE) {
            ending_sprite_list(w, address, 1);
        } else {
            epoch_crash_oam_list(w, address);
        }
        return 1;
    case CT_SEQ_VISUAL_CGRAM:
        capture_cgram(c, w);
        return 1;
    case CT_END_VISUAL_THREAD:
        if (c->scene == ENDING_WORLD) {
            ending_world_thread(w);
        }
        return 1;
    case CT_SEQ_VISUAL_HOOK:
    case CT_END_VISUAL_HOOK:
        return run_hook(c, w, address, io);
    default:
        return -1;
    }
}

void ending_display_render(CtSequenceDisplay *d, const uint8_t *w)
{
    EndingCanvas *c = ending_canvas();
    if (c->scene == ENDING_NO_SCENE) {
        return;
    }
    if (c->oam_dirty) {
        platform_queue_copy(c->oam, (volatile void *)0x07000000, sizeof c->oam / 4);
        c->oam_dirty = 0;
    }
    int new_colours = send_palette(c, d->brightness);
    if (c->scene == ENDING_WORLD) {
        ending_world_render(c, w, new_colours);
    } else if (c->scene == ENDING_SKY) {
        ending_sky_render(c, w);
    } else if (c->scene == ENDING_SPACE) {
        ending_space_render(c, w);
    } else {
        ending_stars_render(c, w);
    }
}

void ending_display_ppu(void *ctx, uint8_t reg, uint8_t value)
{
    enum { MAIN_LAYERS = 0x2C };

    (void)ctx;
    if (reg == MAIN_LAYERS) {
        ending_canvas()->layers = value;
    }
}
