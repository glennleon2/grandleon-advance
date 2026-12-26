/* Tinted copies of field colours, and wave offsets. Part of render.c. */

/* Read only cells of the current ring. Offscreen entries can still belong
   to the last camera position and must not reserve palette rows. */
static unsigned __attribute__((optimize("O2"))) field_ring_palettes(unsigned layer)
{
    const volatile uint16_t *map = BG_SCREEN(layer);
    unsigned palettes = 0;
    for (int y = drawn_y0[layer]; y < drawn_y1[layer]; y++) {
        const volatile uint16_t *row = map + 32 * (y & 31);
        for (int x = drawn_x0[layer]; x < drawn_x1[layer]; x++) {
            unsigned entry = row[x & 31];
            if (entry & 0x3ff) {
                palettes |= 1u << (entry >> 12);
            }
        }
    }
    return palettes;
}

static void field_tint_palette(unsigned source, unsigned dest, const CtTint *tint)
{
    uint16_t *row = faded + dest * 16;
    if (dest != source) {
        memcpy(row, faded + source * 16, 32);
    }
    color_tint_apply(row, 1, 16, tint);
    platform_queue_copy(row, (volatile void *)(0x05000000u + dest * 32), 8);
    palette_dirty = 1; /* Restore the untinted palette on the next frame. */
}

/* The palette row is virtual, but C0:7170 binds party kinds 0Ã¢â‚¬â€œ2 to source
   slots 5Ã¢â‚¬â€œ7, and op 33 retains its explicit slot in the palette group. */
static int field_obj_tint_eligible(const EventVm *v, unsigned actor)
{
    unsigned row, group;
    if (actor >= v->actor_count) {
        return 0;
    }
    row = v->actors[actor].palette;
    if (row >= v->palette_count) {
        return 0;
    }
    group = v->palettes[row].group;
    return (group >= 1 && group <= 3) || (group >= 0x14 && group <= 0x17);
}

static const uint16_t *field_obj_tile_ids(unsigned tile, unsigned count)
{
    unsigned i;
    for (i = 0; i < obj_cache_count; i++) {
        const ObjFrame *f = obj_cache + i;
        if (tile >= f->base && tile + count <= (unsigned)f->base + f->count) {
            if (f->key & 0x80000000u) {
                return 0; /* Writable dissolve tiles are not ROM tile IDs. */
            }
            unsigned sprite = f->key >> 16, frame = f->key & 0xffff;
            return ct_obj_tile_indices[sprite] + ct_gba_sprites[sprite].tile_start[frame] +
                   (tile - f->base);
        }
    }
    return 0;
}

static inline uint32_t field_rgb_expand(unsigned pixels, unsigned palette);

static unsigned field_obj_span(uint16_t span, int x)
{
    int left = (span >> 8) - x, right = (span & 255) - x;
    if (left < 0) {
        left = 0;
    }
    if (right > 8) {
        right = 8;
    }
    return left < right ? (1u << right) - (1u << left) : 0;
}

/* A crossing OBJ switches to 8bpp so its pixels can address two rows of
   the same palette RAM. Keep its one original OAM slot and priority, and
   preserve any opacity cuts made by oam_add before the tint pass. */
/* Where an OBJ piece's 4bpp rows are: tiles staged in the mask area (cut or tinted
   earlier this frame), a dissolving piece's own rows (masked), or the ROM tile IDs of
   its cached frame (ids). Returns 0 when none is known. */
static int field_obj_piece_rows(const uint16_t *obj, const OamInfo *part, unsigned tiles,
                                const uint16_t **ids, const uint32_t **masked)
{
    unsigned tile = obj[2] & 1023, mask_base = obj_tile_end - MASK_TILES;
    *ids = 0;
    *masked = 0;
    if (tile >= mask_base && tile + tiles <= mask_base + mask_used) {
        *masked = mask_staging + (tile - mask_base) * 8;
    } else if ((uintptr_t)part->mask & 1u) {
        *masked = (const uint32_t *)((uintptr_t)part->mask & ~(uintptr_t)1);
    } else if (!(*ids = field_obj_tile_ids(tile, tiles))) {
        return 0;
    }
    return 1;
}

static int field_obj_tint_part(uint16_t *obj, const OamInfo *part, const uint16_t *lines,
                               unsigned source, unsigned dest)
{
    int left = part->x0 < 0 ? 0 : part->x0, right = part->x1 > 240 ? 240 : part->x1;
    int top = part->y0 < 0 ? 0 : part->y0, bottom = part->y1 > 160 ? 160 : part->y1;
    int y, whole = 1, overlap = 0;
    for (y = top; y < bottom; y++) {
        int first = lines[y] >> 8, last = lines[y] & 255;
        overlap |= first < right && last > left;
        whole &= first <= left && last >= right;
    }
    if (!overlap) {
        return 0;
    }
    if (!whole) {
        const uint16_t *ids = 0;
        const uint32_t *masked = 0;
        unsigned across = (unsigned)(part->x1 - part->x0) / 8,
                 down = (unsigned)(part->y1 - part->y0) / 8;
        unsigned tiles = across * down, tile = obj[2] & 1023, mask_base = obj_tile_end - MASK_TILES;
        unsigned first = (mask_base + mask_used + 1) & ~1u, used = first - mask_base;
        uint32_t *staged = used + tiles * 2 <= MASK_TILES ? mask_staging + used * 8 : 0;
        uint32_t inside = 0, outside = 0;
        (void)tile;
        if (!field_obj_piece_rows(obj, part, tiles, &ids, &masked)) {
            return 0;
        }
        /* Whether the piece's opaque pixels lie inside, outside or across the
           window comes first; only a piece across it needs its 8bpp copy. */
        for (unsigned ty = 0; ty < down; ty++) {
            for (unsigned tx = 0; tx < across; tx++) {
                unsigned cell = ty * across + tx;
                int x = part->x0 + (int)(tx * 8);
                unsigned visible = field_obj_span(240, x);
                const uint32_t *pixels =
                    masked ? masked + cell * 8 : ct_obj_tile_pool + ids[cell] * 8;
                for (unsigned r = 0; r < 8; r++) {
                    y = part->y0 + (int)(ty * 8 + r);
                    if ((unsigned)y >= 160) {
                        continue;
                    }
                    unsigned lit = field_obj_span(lines[y], x);
                    inside |= pixels[r] & nibble8[lit];
                    outside |= pixels[r] & nibble8[visible & ~lit];
                }
            }
        }
        if (!inside) {
            return 0;
        }
        if (outside) {
            if (!staged) {
                return 0; /* Keep original art if tile scratch is full. */
            }
            for (unsigned cell = 0; cell < tiles; cell++) {
                int x = part->x0 + (int)(cell % across) * 8;
                const uint32_t *pixels =
                    masked ? masked + cell * 8 : ct_obj_tile_pool + ids[cell] * 8;
                uint32_t *row = staged + cell * 16;
                for (unsigned r = 0; r < 8; r++, row += 2) {
                    y = part->y0 + (int)((cell / across) * 8 + r);
                    unsigned lit = (unsigned)y < 160 ? field_obj_span(lines[y], x) : 0;
                    if (lit == 0 || lit == 255) {
                        /* A row wholly on one side takes one palette row. */
                        unsigned bank = (lit ? dest : source) << 4;
                        row[0] = field_rgb_expand(pixels[r] & 65535, bank);
                        row[1] = field_rgb_expand(pixels[r] >> 16, bank);
                    } else {
                        color_tint_obj_indices(row, pixels[r], lit, source, dest);
                    }
                }
            }
            platform_queue_copy(staged, OBJ_TILES + first * 32, tiles * 16);
            mask_used = used + tiles * 2;
            obj[0] |= 0x2000;
            obj[2] = (uint16_t)((obj[2] & 0x0c00) | first);
            return 1;
        }
    }
    obj[2] = (uint16_t)((obj[2] & 0x0fff) | (dest << 12));
    return 1;
}

/* `front_only`: only OBJs at priority 0, in front of a tint layer that colours
   the others. */
static void field_tint_objects(const WorldState *w, const CtTint *tint, const uint16_t *lines,
                               int front_only)
{
    uint8_t remap[ACTOR_PALETTES];
    unsigned used = 0;
    memset(remap, 0xff, sizeof remap);
    for (unsigned i = 0; i < oam_count; i++) {
        used |= 1u << (oam[i * 4 + 2] >> 12);
    }
    for (unsigned i = 0; i < oam_count; i++) {
        const OamInfo *part = oam_info + i;
        uint16_t *obj = oam + i * 4;
        unsigned source = obj[2] >> 12, dest;
        if ((obj[0] & 0x2700) || (front_only && (obj[2] & 0x0C00)) || source >= actor_palettes ||
            !field_obj_tint_eligible(&w->events, part->actor)) {
            continue;
        }
        dest = remap[source];
        if (dest == 0xff) {
            dest = 0;
            while (dest < actor_palettes && (used & (1u << dest))) {
                ++dest;
            }
            if (dest == actor_palettes) {
                continue; /* No spare palette for this source. */
            }
        }
        if (field_obj_tint_part(obj, part, lines, source, dest) && remap[source] == 0xff) {
            field_tint_palette(16 + source, 16 + dest, tint);
            used |= 1u << dest;
            remap[source] = (uint8_t)dest;
        }
    }
}

/* Mode 0 cannot subtract a constant or add arbitrary RGB with BLDY. Give
   the tinted window copies of its BG maps using transformed palette rows.
   Only the ring entries change, so the copies share all original tile art,
   tile animations, transparency and camera scroll. Screen blocks 16Ã¢â‚¬â€œ21
   are clear of field art and captions. Alternate pages to keep live VRAM
   coherent until the next VBlank commits the new window and palette. */
static unsigned __attribute__((noinline, optimize("O2")))
field_tint_backgrounds(const WorldState *w, const CtTint *tint, unsigned targets, int whole,
                       unsigned *inside, unsigned *outside)
{
    static uint8_t page;
    const uint8_t *s = w->events.system;
    unsigned active = (g_video.dispcnt >> 8) & 15, affected = active & targets;
    unsigned wanted = 0, untinted = 0, copies = 0;
    uint16_t remap[16];
    if (!video || w->scene->world_map || s[0x119] != 15 || w->caption.enabled || g_video.raster ||
        s[0xbd8] || (!whole && s[0x1df9]) || (g_video.bldcnt & 0xc0)) {
        return 0;
    }
    for (unsigned i = 0; i < layer_count; i++) {
        if (active & (1u << i)) {
            unsigned palettes = field_ring_palettes(i);
            if (!(affected & (1u << i))) {
                untinted |= palettes;
                continue;
            }
            /* A baked pair can be recolored only when both constituents use
               the same original CGADSUB selection. */
            if (layer_merged[i] && !(s[0xbe0] & (1u << (video->bg[i].source[1] >> 1)))) {
                return 0;
            }
            if (!(s[0xbe0] & (1u << (video->bg[i].source[0] >> 1)))) {
                return 0;
            }
            if (!whole) {
                for (unsigned j = 0; j < layer_count; j++) {
                    if ((active & ~affected & (1u << j)) &&
                        ((g_video.bgcnt[i] ^ g_video.bgcnt[j]) & 3) == 0) {
                        return 0;
                    }
                }
            }
            wanted |= palettes;
            ++copies;
        }
    }
    if (whole) {
        if (wanted & untinted) {
            return 0;
        }
        for (unsigned p = 0; p < 16; p++) {
            if (wanted & (1u << p)) {
                field_tint_palette(p, p, tint);
            }
        }
        if (targets & 0x20) {
            faded[0] = color_tint_one(faded[0], tint);
            platform_queue_copy(faded, (volatile void *)0x05000000u, 1);
            palette_dirty = 1;
        }
        return affected | (targets & 0x20);
    }
    if (!copies || copies + layer_count > 4) {
        return 0;
    }
    unsigned occupied = wanted | untinted | 1u;
    for (unsigned p = 0; p < 16; p++) {
        if (wanted & (1u << p)) {
            unsigned free = 0;
            while (free < 16 && (occupied & (1u << free))) {
                ++free;
            }
            if (free == 16) {
                return 0;
            }
            remap[p] = (uint16_t)(free << 12);
            occupied |= 1u << free;
        }
    }
    for (unsigned p = 0; p < 16; p++) {
        if (wanted & (1u << p)) {
            field_tint_palette(p, remap[p] >> 12, tint);
        }
    }
    page ^= 1;
    unsigned dst = layer_count;
    for (unsigned i = 0; i < layer_count; i++) {
        if (affected & (1u << i)) {
            unsigned screen = 16 + page * 3 + dst - layer_count;
            const volatile uint16_t *src = BG_SCREEN(i);
            volatile uint16_t *map = (volatile uint16_t *)(0x06000000u + screen * 0x800u);
            for (int y = drawn_y0[i]; y < drawn_y1[i]; y++) {
                for (int x = drawn_x0[i]; x < drawn_x1[i]; x++) {
                    unsigned at = 32 * (y & 31) + (x & 31), entry = src[at];
                    map[at] = (uint16_t)(entry & 0x3ff ? (entry & 0xfff) | remap[entry >> 12] : 0);
                }
            }
            g_video.bgcnt[dst] = (uint16_t)((g_video.bgcnt[i] & ~0x1f00u) | (screen << 8));
            g_video.scroll[dst][0] = g_video.scroll[i][0];
            g_video.scroll[dst][1] = g_video.scroll[i][1];
            g_video.dispcnt |= (uint16_t)(0x100u << dst);
            *inside &= ~(1u << i);
            *outside &= ~(1u << dst);
            ++dst;
        }
    }
    return affected;
}

static int field_wave_offsets(const WorldState *w, unsigned layer, int8_t offsets[16])
{
    const uint8_t *s = w->events.system;
    int crop_x = w->camera_x - (s[0x1d0a] * 8 + (s[0x1d93] & 7));
    int crop_y = w->camera_y - (s[0x1d0e] * 8 + (s[0x1d96] & 7));
    if (field_layers[layer].pad == FIELD_SEQUENCE_BG1_COPY) {
        /* FF9E's BG2 wave uses the previous phase and zero base scroll. */
        field_bg3_wave((uint8_t)(s[0x1dfb] - (w->sequence.stage != FIELD_SEQUENCE_PULSE_RESTORE)),
                       0, offsets);
    } else {
        int source_x = background_position(w, layer, 0);
        if (field_sequence_scroll(&w->sequence, &w->events, 2, 0, &source_x)) {
            source_x -= 8;
        } else if (!(s[0x1d35] & s[0x1d36] & 4)) {
            source_x -= crop_x;
        }
        field_bg3_wave(s[0x1dfb], (uint16_t)source_x, offsets);
    }
    return crop_y;
}

enum { FIELD_WAVE_PERIOD = 16, FIELD_WAVE_LAST_LINE = 207 };

static inline unsigned field_wave_line(int line)
{
    if (line < 0) {
        line = 0;
    } else if (line > FIELD_WAVE_LAST_LINE) {
        line = FIELD_WAVE_LAST_LINE;
    }
    return (unsigned)line & (FIELD_WAVE_PERIOD - 1);
}
