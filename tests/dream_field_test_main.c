/* Static graphics admission for all DS route scenes. No game progression. */
#include "platform.h"
#include "dream_field_assets.h"
#include "palette_rows.h"

static unsigned entry(const CtOpeningScene *scene, const CtGbaScene *video, unsigned source,
                      unsigned x, unsigned y)
{
    const CtOpeningLayer *layer = scene->layers + (source >> 1);
    unsigned tile =
        layer->tiles[((y >> 1) % layer->height) * layer->width + (x >> 1) % layer->width];
    return video->entries[source][tile * 4 + (y & 1) * 2 + (x & 1)];
}

static unsigned merged(const CtGbaScene *video, unsigned a, unsigned b)
{
    unsigned lo = 0, hi = video->pair_count;
    uint32_t key;
    if (!a) {
        return b;
    }
    if (!b) {
        return a;
    }
    key = (uint32_t)a << 16 | b;
    while (lo < hi) {
        unsigned m = lo + (hi - lo) / 2;
        if (video->pair_keys[m] < key) {
            lo = m + 1;
        } else {
            hi = m;
        }
    }
    return lo < video->pair_count && video->pair_keys[lo] == key ? video->pair_entries[lo] : a;
}

static void show(unsigned index, unsigned far)
{
    const CtOpeningScene *s = ct_dream_field_scenes + index;
    const CtGbaScene *v = ct_dream_field_graphics + index;
    unsigned x = s->x, y = s->y;
    if (far) {
        if (s->width > 240) {
            x += s->width - 240;
        }
        if (s->height > 160) {
            y += s->height - 160;
        }
    }
    REG_DISPCNT = 0x80;
    platform_copy32(v->tiles, (void *)0x06000000, v->tile_count * 8);
    for (unsigned i = 0; i < 256; i++) {
        ((volatile uint16_t *)0x05000000)[i] = palette_row_colour(v->palette_rows, i);
    }
    for (unsigned bg = 0; bg < v->bg_count; bg++) {
        volatile uint16_t *map = (volatile uint16_t *)(0x0600E000u + bg * 0x800);
        for (unsigned cy = 0; cy < 32; cy++) {
            for (unsigned cx = 0; cx < 32; cx++) {
                unsigned a = entry(s, v, v->bg[bg].source[0], (x >> 3) + cx, (y >> 3) + cy);
                if (v->bg[bg].source[1] != 255) {
                    a = merged(v, a,
                               entry(s, v, v->bg[bg].source[1], (x >> 3) + cx, (y >> 3) + cy));
                }
                map[cy * 32 + cx] = (uint16_t)a;
            }
        }
        REG16(0x04000008 + bg * 2) = (uint16_t)((28 + bg) << 8 | v->bg[bg].priority);
        REG16(0x04000010 + bg * 4) = (uint16_t)(x & 7);
        REG16(0x04000012 + bg * 4) = (uint16_t)(y & 7);
    }
    REG16(0x04000050) = v->bldcnt;
    REG16(0x04000052) = v->bldalpha;
    REG16(0x04000054) = 0;
    REG_DISPCNT = (uint16_t)(((1u << v->bg_count) - 1) << 8);
    g_debug[20] = s->id;
    g_debug[21] = far;
    g_debug[22] = 0x4649454C;
}

int main(void)
{
    unsigned index = 0, far = 0, previous = 0;
    platform_init();
    show(index, far);
    for (;;) {
        unsigned keys, pressed;
        while (REG_VCOUNT >= 160) {}
        while (REG_VCOUNT < 160) {}
        keys = (unsigned)~REG_KEYINPUT & 1023;
        pressed = keys & ~previous;
        previous = keys;
        if (pressed & 0x100) {
            index = (index + 1) % CT_DREAM_FIELD_SCENE_COUNT;
            far = 0;
            show(index, far);
        }
        if (pressed & 0x200) {
            index = (index + CT_DREAM_FIELD_SCENE_COUNT - 1) % CT_DREAM_FIELD_SCENE_COUNT;
            far = 0;
            show(index, far);
        }
        if (pressed & 0x80) {
            far = 1;
            show(index, far);
        }
        if (pressed & 0x40) {
            far = 0;
            show(index, far);
        }
        debug_frame();
    }
}
