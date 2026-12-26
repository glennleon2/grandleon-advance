/* Static original tiles plus native affine hardware and source OAM.
   All temporary storage borrows the existing sequence/menu arena. */
#include "lavos_fall_display.h"
#include "byte_access.h"
#include "render.h"
#include "platform.h"
#include <string.h>
#include <stddef.h>
#pragma GCC optimize("O2")
extern const uint8_t ct_lavos_tiles[2496], ct_lavos_map[16384], ct_lavos_obj[3584],
    ct_lavos_entropy[];
extern const uint16_t ct_lavos_palette[512];
extern const unsigned ct_lavos_entropy_bytes;
extern const uint32_t ct_lavos_gpu[];
extern const unsigned ct_lavos_gpu_words;
extern const CtLavosObj ct_lavos_objects[224];
extern const uint32_t ct_lavos_planet_owner[1200];
extern const uint8_t ct_lavos_blank[1765 * 20];

typedef struct LavosCanvas {
    uint32_t row[VIDEO_RASTER_WORDS];
    uint16_t oam[512], palette[512];
    int16_t transform[8];
    uint16_t entropy_at, old_brightness;
    uint8_t owner[240 * 160 / 8];
    uint32_t patches[2][2048];
    uint32_t references[2][161][9];
    uint16_t patch_words;
    uint8_t patch_page, warm, raster_page;
    uint16_t sorted_oam[512] __attribute__((aligned(4)));
} LavosCanvas;

typedef char Fits[(sizeof(LavosCanvas) <= 240 * 160 + 256) ? 1 : -1];
typedef char DmaAligned[((offsetof(LavosCanvas, sorted_oam) | offsetof(LavosCanvas, owner) |
                          offsetof(LavosCanvas, patches) | offsetof(LavosCanvas, references)) %
                             4 ==
                         0)
                            ? 1
                            : -1];

static LavosCanvas *canvas(void)
{
    return render_storage_scratch();
}

uint8_t lavos_fall_seed(void *ctx, uint8_t *w, unsigned input, int *carry, unsigned x)
{
    /* C3/02DD reads the SNES beam counters. Retain those external inputs;
       native tasks still calculate every star's motion and projection. */
    (void)ctx;
    (void)input;
    (void)x;
    LavosCanvas *c = canvas();
    if ((unsigned)c->entropy_at + 2 > ct_lavos_entropy_bytes) {
        *carry = 0;
        return 0;
    }
    uint8_t value = ct_lavos_entropy[c->entropy_at++];
    *carry = ct_lavos_entropy[c->entropy_at++];
    w[0x386] = value;
    return value;
}

void lavos_fall_ppu(void *ctx, uint8_t reg, uint8_t value)
{
    if (reg == 0x2C) {
        ((uint8_t *)ctx)[0x2F02] = value;
    }
}

static void upload(void)
{
    platform_queue_copy(ct_lavos_tiles, (volatile void *)0x06008000, 2496 / 4);
    platform_queue_copy(ct_lavos_map, (volatile void *)0x0600C000, 16384 / 4);
    platform_queue_copy(ct_lavos_gpu, (volatile void *)0x06010000, ct_lavos_gpu_words);
}

static __attribute__((section(".fast_lavos"), target("arm"), noinline)) void
oam_capture(const uint8_t *w)
{
    LavosCanvas *c = canvas();
    unsigned planet = (w[0x900] & 2) != 0;
    if (planet) {
        platform_copy32(ct_lavos_planet_owner, c->owner, 1200);
    } else {
        platform_fill32(0, c->owner, 1200);
    }
    c->patch_words = 0;
    c->patch_page ^= 1;
    for (unsigned n = 0; n < 128; n++) {
        unsigned a = 0x700 + n * 4, attr = w[a + 3], hi = w[0x900 + (n >> 2)] >> ((n & 3) * 2) & 3;
        int x = w[a] | (hi & 1) << 8;
        if (x >= 256) {
            x -= 512;
        }
        x -= 8;
        int y = w[a + 1];
        if (y >= 224) {
            y -= 256;
        }
        y -= 46;
        unsigned size = hi & 2 ? 16 : 8;
        if (x >= 240 || x + (int)size <= 0 || y >= 160 || y + (int)size <= 0) {
            c->oam[n * 4] = 0x200;
            continue;
        }
        unsigned source = w[a + 2] | (attr & 1) << 8;
        if (source >= 112) {
            c->oam[n * 4] = 0x200;
            continue;
        }
        const CtLavosObj *def = ct_lavos_objects + source + (hi & 2 ? 112 : 0);
        if (!def->tiles) {
            c->oam[n * 4] = 0x200;
            continue;
        }
        uint16_t masks[16] = {0};
        unsigned hidden = 0;
        for (unsigned i = 0; i < (planet && n < 27 ? 0 : def->count); i++) {
            unsigned p = def->opaque[i], xx = p & 15, yy = p >> 4;
            int sx = x + (int)(attr & 0x40 ? size - 1 - xx : xx),
                sy = y + (int)(attr & 0x80 ? size - 1 - yy : yy);
            if ((unsigned)sx >= 240 || (unsigned)sy >= 160) {
                continue;
            }
            unsigned pixel = (unsigned)sy * 240 + (unsigned)sx, bit = 1u << (pixel & 7);
            if ((attr >> 4 & 3) == 3) {
                if (c->owner[pixel >> 3] & bit) {
                    masks[yy] |= (uint16_t)(1u << xx);
                    hidden = 1;
                }
            } else {
                c->owner[pixel >> 3] |= (uint8_t)bit;
            }
        }
        unsigned gpu_tile = def->tile;
        if (hidden) {
            unsigned words = size == 16 ? 32 : 8;
            if (c->patch_words + words > 2048) {
                c->oam[n * 4] = 0x200;
                continue;
            }
            uint32_t *out = c->patches[c->patch_page] + c->patch_words;
            for (unsigned i = 0; i < words; i++) {
                out[i] = def->tiles[i];
            }
            for (unsigned yy = 0; yy < size; yy++) {
                if (masks[yy]) {
                    for (unsigned xx = 0; xx < size; xx++) {
                        if (masks[yy] >> xx & 1) {
                            unsigned word = ((yy >> 3) * (size >> 3) + (xx >> 3)) * 8 + (yy & 7);
                            out[word] &= ~(15u << ((xx & 7) * 4));
                        }
                    }
                }
            }
            unsigned nonzero = 0;
            for (unsigned i = 0; i < words; i++) {
                nonzero |= out[i];
            }
            if (!nonzero) {
                c->oam[n * 4] = 0x200;
                continue;
            }
            gpu_tile = 256 + c->patch_words / 8;
            c->patch_words = (uint16_t)(c->patch_words + words);
        }
        c->oam[n * 4] = (uint16_t)(y & 255);
        c->oam[n * 4 + 1] = (uint16_t)((x & 511) | (hi & 2 ? 0x4000 : 0) |
                                       (attr & 0x40 ? 0x1000 : 0) | (attr & 0x80 ? 0x2000 : 0));
        unsigned priority = (attr >> 4 & 3) == 3 ? 0 : 1;
        c->oam[n * 4 + 2] = (uint16_t)(gpu_tile | priority << 10 | (attr >> 1 & 7) << 12);
    }
}

int lavos_fall_visual(CtSequenceDisplay *d, uint8_t *w, unsigned kind, unsigned address)
{
    LavosCanvas *c = canvas();
    if (kind == CT_SEQ_VISUAL_SETUP && address == 0x53BB) {
        memset(c, 0, offsetof(LavosCanvas, owner));
        c->old_brightness = 65535;
        c->patch_page = 0;
        c->patch_words = 0;
        c->raster_page = 0;
        memcpy(w + 0x2200, ct_lavos_palette, 32);
        memcpy(w + 0x2300, ct_lavos_palette + 256, 64);
        w[0x2F02] = 16;
        c->warm = 2;
        d->ready = 1;
        return 1;
    }
    if (kind == CT_SEQ_VISUAL_CGRAM && address == 0x388B) {
        return 1;
    }
    if (kind == CT_SEQ_VISUAL_HOOK && address == 0x380B) {
        oam_capture(w);
        return 1;
    }
    if (kind == CT_SEQ_VISUAL_HOOK && address == 0x5654) {
        for (unsigned i = 0; i < 4; i++) {
            c->transform[i] = (int16_t)load16(w + 0xA14 + i * 2);
        }
        for (unsigned i = 0; i < 4; i++) {
            c->transform[4 + i] = (int16_t)load16(w + 0xA02 + i * 2);
        }
        return 1;
    }
    return -1;
}

__attribute__((section(".fast_lavos"), target("arm"), noinline)) void
lavos_fall_render(CtSequenceDisplay *d, const uint8_t *w)
{
    if (!d->ready) {
        return;
    }
    LavosCanvas *c = canvas();
    unsigned brightness = d->brightness;
    if (c->warm && !--c->warm) {
        upload();
    }
    if (c->old_brightness != brightness) {
        for (unsigned n = 0; n < 48; n++) {
            unsigned i = n < 16 ? n : 256 + n - 16;
            unsigned v = ct_lavos_palette[i], color = 0;
            for (unsigned k = 0; k < 15; k += 5) {
                color |= ((((v >> k & 31) * brightness + 7) * 34953u) >> 19) << k;
            }
            c->palette[i] = (uint16_t)color;
        }
        platform_queue_copy(c->palette, (volatile void *)0x05000000, 256);
        c->old_brightness = (uint16_t)brightness;
    }
    uint32_t *r = c->row;
    memset(r, 0, VIDEO_RASTER_WORDS * 4);
    r[0] = 0x1041 | (w[0x2F02] & 1 ? 0x400 : 0);
    r[1] = 8;
    r[3] = (2 << 2) | (24 << 8) | (3 << 14);
    int a = c->transform[0], b = c->transform[1], cc = c->transform[2], dd = c->transform[3];
    int h = c->transform[4], v = c->transform[5], cx = c->transform[6], cy = c->transform[7];
    r[8] = (uint16_t)a | (uint32_t)(uint16_t)b << 16;
    r[9] = (uint16_t)cc | (uint32_t)(uint16_t)dd << 16;
    r[10] = (uint32_t)(a * (8 + h - cx) + b * (47 + v - cy) + cx * 256) & 0xFFFFFFF;
    r[11] = (uint32_t)(cc * (8 + h - cx) + dd * (47 + v - cy) + cy * 256) & 0xFFFFFFF;
    r[12] = 256;
    r[13] = 0x01000000;
    r[17] = 0x00A000A0;
    if (!brightness) {
        r[20] = 255;
        r[21] = 16;
    }
    c->raster_page ^= 1;
    /* Match the existing crop's source-empty lines. GBA affine rounding can
       otherwise expose a pixel on a line the SNES presentation leaves black. */
    unsigned source_frame = load16(w + 8) + 22;
    if (source_frame >= 1765) {
        source_frame = 1764;
    }
    const uint8_t *blank = ct_lavos_blank + source_frame * 20;
    for (unsigned y = 0; y <= 160; y++) {
        uint32_t *line = c->references[c->raster_page][y];
        line[0] = r[8];
        line[1] = r[9];
        line[2] = (r[10] + b * y) & 0xFFFFFFF;
        line[3] = (r[11] + dd * y) & 0xFFFFFFF;
        line[4] = 256;
        line[5] = 0x01000000;
        line[6] = line[7] = 0;
        line[8] = y < 160 && (blank[y >> 3] >> (y & 7) & 1) ? 240 : 0;
    }
    g_video.raster = 0;
    g_video.affine_window = &c->references[c->raster_page][0][0];
    g_video.dispcnt = (uint16_t)(r[0] | 0x2000);
    g_video.bgcnt[2] = (uint16_t)r[3];
    g_video.winin = 0;
    g_video.winout = 31;
    g_video.win0v = 160;
    g_video.bldcnt = (uint16_t)r[20];
    g_video.bldy = (uint16_t)r[21];
    /* GBA transparent OBJ pixels can promote an earlier OBJ's BG priority.
       Stable priority order avoids that hardware effect; the source-order
       opacity masks above retain the SNES's winning opaque pixel. */
    unsigned count = 0;
    unsigned groups = w[0x2F02] & 1 ? 2 : 1;
    for (unsigned priority = 0; priority < groups; priority++) {
        for (unsigned n = 0; n < 128; n++) {
            const uint16_t *in = c->oam + n * 4;
            unsigned level = groups == 1 ? 0 : (in[2] >> 10) & 3;
            if ((in[0] & 0x300) == 0x200 || level != priority) {
                continue;
            }
            for (unsigned k = 0; k < 4; k++) {
                c->sorted_oam[count * 4 + k] = in[k];
            }
            if (groups == 1) {
                c->sorted_oam[count * 4 + 2] &= (uint16_t)~0xC00;
            }
            ++count;
        }
    }
    for (; count < 128; count++) {
        c->sorted_oam[count * 4] = 0x200;
    }
    platform_queue_copy(c->sorted_oam, (volatile void *)0x07000000, 256);
    if (c->patch_words) {
        platform_queue_copy(c->patches[c->patch_page], (volatile void *)0x06012000, c->patch_words);
    }
}
