/* Field palettes: assignment, ramps, colour effects and animation. Part of event_vm.c. */

/* Virtual actor base pages occupy unused space in the existing native
   system arena. Source address translation excludes this private region. */
static uint16_t *palette_base(EventVm *v, unsigned row)
{
    return (uint16_t *)(void *)(v->system + EVENT_PALETTE_BASE + row * 32);
}

/* C0/7170 shares NPC palettes by their source record; active PCs occupy
   separate rows. Host rows are virtual so offscreen initialized NPCs cannot
   exhaust the five SNES slots before its camera allocation pass would run.
   The renderer allocates only the rows actually visible in the GBA viewport. */
static void assign_palette(EventVm *v, unsigned o, unsigned group)
{
    unsigned i;
    const uint16_t *source = 0;
    EventActor *a = v->actors + o;
    unsigned key = a->sprite < 512 ? event_sprite_palette_keys[a->sprite] : 0xFFFF;
    if (a->sprite < 512) {
        i = ct_opening_sprite_indices[a->sprite];
        if (i < ct_opening_sprite_count) {
            source = ct_gba_sprites[i].palette;
        }
    }
    if (v->scene >= 512 && dream_event_program(v->scene) == v->program) {
        const uint16_t *ds_source = dream_sprite_palette(a->sprite);
        if (ds_source) {
            source = ds_source;
            key = 0x8000u | a->sprite;
        }
    }
    a->palette = 0xFF;
    if (!source) {
        return;
    }
    for (i = 0; i < v->palette_count; i++) {
        if (v->palettes[i].source_key == key && v->palettes[i].group == group) {
            break;
        }
    }
    if (i == v->palette_count) {
        EventPalette *p;
        if (i == EVENT_MAX_ACTORS) {
            return;
        }
        p = v->palettes + i;
        p->source = source;
        p->source_key = (uint16_t)key;
        p->group = (uint8_t)group;
        p->revision = 1;
        p->weapon = 0;
        memcpy(p->colors, source, sizeof(p->colors));
        memcpy(palette_base(v, i), source, sizeof(p->colors));
        v->palette_count++;
    }
    a->palette = (uint8_t)i;
}

enum {
    ALLOCATOR_FLAGS = 0x154,
    ALLOCATOR_OFF = 0x80,
    OBJECT_ACTIVE = 0x0F00,
    SPRITE_UPLOAD_COLORS = 12
};

/* C0/3711:33 bypasses the allocator and claims a script-selected palette
   slot. Virtual rows retain that sharing: a later upload to the same slot
   recolors every actor using it, even when their sprite sources differ. */
static void explicit_palette(EventVm *v, unsigned o, unsigned operand)
{
    EventActor *a = v->actors + o;
    unsigned i, slot = operand & 7, si;
    const CtGbaSprite *sprite;
    v->system[0x154] |= 0x80;
    v->system[0x0f81 + o * 2] = (uint8_t)(slot * 2);
    if (a->sprite >= 512) {
        return;
    }
    si = ct_opening_sprite_indices[a->sprite];
    if (si >= ct_opening_sprite_count) {
        return;
    }
    sprite = ct_gba_sprites + si;
    for (i = 0; i < v->palette_count; i++) {
        if (v->palettes[i].group == 0x10 + slot) {
            break;
        }
    }
    if (i == v->palette_count) {
        if (i == EVENT_MAX_ACTORS) {
            return;
        }
        ++v->palette_count;
        memcpy(v->palettes[i].colors, sprite->palette, sizeof(v->palettes[i].colors));
        v->palettes[i].weapon = 0;
        memcpy(palette_base(v, i), sprite->palette, 32);
    }
    v->palettes[i].group = (uint8_t)(0x10 + slot);
    v->palettes[i].source = sprite->palette;
    v->palettes[i].source_key = event_sprite_palette_keys[a->sprite];
    /* Original upload is24 bytes, colors1..12; preserve the remaining
       words of a slot already claimed by another sprite. */
    memcpy(v->palettes[i].colors + 1, sprite->palette + 1, 24);
    memcpy(palette_base(v, i) + 1, sprite->palette + 1, 24);
    ++v->palettes[i].revision;
    a->palette = (uint8_t)i;
}

static unsigned palette_slot(EventVm *v)
{
    unsigned slot;
    for (slot = 0; slot < 8 && v->system[0x520 + slot * 12]; slot++)
        ;
    return slot;
}

static void palette_ramp_seed(uint8_t *r, unsigned select, unsigned first, unsigned count,
                              unsigned levels, unsigned rate)
{
    r[0] = (uint8_t)(select & 0xf0);
    r[1] = (uint8_t)first;
    r[2] = (uint8_t)count;
    r[3] = 8;
    r[4] = 0;
    r[5] = (uint8_t)rate;
    r[6] = (uint8_t)(select & 15);
    r[7] = (uint8_t)((levels >> 4) * 17);
    r[8] = (uint8_t)((levels & 15) * 17);
    r[9] = r[10] = 0;
}

/* Step 0's duration of a field action with several steps, the part a new
   action skips (C0:C98D); 0 for a single-step action or an unknown sprite. */
static unsigned animation_first_step(unsigned sprite_id, unsigned action)
{
    const CtOpeningSprite *sprite = ct_opening_sprites, *end = sprite + ct_opening_sprite_count;
    while (sprite != end && sprite->id != sprite_id) {
        ++sprite;
    }
    if (sprite == end || action >= CT_OPENING_ACTIONS) {
        return 0;
    }
    const CtOpeningAnim *animation = ct_opening_animation(sprite, action);
    return animation->count < 2 ? 0 : animation->durations[0];
}

/* The original's 24-byte upload to both palette shadows: colours 1 to 12. */
static void palette_reload(EventVm *v, unsigned row)
{
    EventPalette *palette = v->palettes + row;
    uint16_t *base = palette_base(v, row);

    for (unsigned i = 1; i <= SPRITE_UPLOAD_COLORS; ++i) {
        base[i] = palette->colors[i] = palette->source[i];
    }
    ++palette->revision;
}

void event_object_activated(EventVm *v, unsigned object)
{
    unsigned row = v->actors[object].palette;

    if (row >= v->palette_count || (v->system[ALLOCATOR_FLAGS] & ALLOCATOR_OFF)) {
        return;
    }
    for (unsigned i = 0; i < v->actor_count; ++i) {
        if (i != object && v->system[OBJECT_ACTIVE + i * 2] && v->actors[i].palette == row) {
            return;
        }
    }
    palette_reload(v, row);
}

/* Gate room objects seed physical OBJ slot 0's last three colours before the
   Gate occupies it (C0:49F8). Virtual rows retain the Gate's shared source record. */
static unsigned room_palette_owner(const EventVm *v, unsigned object, unsigned select)
{
    enum { GATE_PALETTE = 180, TAIL_UPLOAD = 0x8D };

    if (object == 0 && select == TAIL_UPLOAD && !v->system[0x0F81]) {
        for (unsigned row = 0; row < v->palette_count; ++row) {
            if (!v->palettes[row].group && v->palettes[row].source_key == GATE_PALETTE) {
                return row;
            }
        }
    }
    return v->palette_count;
}

static int color_effect(EventVm *v, unsigned o, const uint8_t *b, unsigned n)
{
    unsigned select = b[0], row = v->actors[o].palette, i, slot;
    if (row >= v->palette_count) {
        row = room_palette_owner(v, o, select);
        if (row >= v->palette_count) {
            return 1;
        }
    }
    if (!select) {
        slot = v->palette_refs[o];
        if (slot >= 8) {
            return 1; /* C0/48C8: no active reference means no upload. */
        }
        v->palette_refs[o] = 0xFF;
        v->palette_rotations[slot].kind = 0;
        v->system[0x520 + slot * 12] = 0;
        palette_reload(v, row);
    } else if ((select & 0xF0) == 0x80) {
        /* C0/49F8 copies countword-2 bytes from PC+4 to both palette
           shadows. Preserve odd byte counts and writes crossing row ends. */
        unsigned offset = (select & 15) * 2;
        if (n < 3 || load16(b + 1) < 2) {
            return 0;
        }
        for (i = 0; i < n - 3; i++) {
            unsigned at = offset + i, dest = row + at / 32, color = (at & 31) / 2;
            EventPalette *p;
            if (dest >= v->palette_count) {
                break;
            }
            p = v->palettes + dest;
            if (at & 1) {
                p->colors[color] = (uint16_t)((p->colors[color] & 255) | ((unsigned)b[3 + i] << 8));
            } else {
                p->colors[color] = (uint16_t)((p->colors[color] & 0xFF00) | b[3 + i]);
            }
            palette_base(v, dest)[color] = p->colors[color];
            p->revision++;
        }
    } else if (select == 0x20 || select == 0x30) {
        slot = palette_slot(v);
        if (slot == 8) {
            return 2; /* Consume and yield, C0/491E. */
        }
        v->palette_refs[o] = (uint8_t)slot;
        v->palette_rotations[slot].kind = (uint8_t)select;
        v->palette_rotations[slot].row = (uint8_t)row;
        v->palette_rotations[slot].start = (uint8_t)(b[1] >> 4);
        v->palette_rotations[slot].span = (uint8_t)(b[1] & 15);
        v->palette_rotations[slot].rate = b[2];
        v->palette_rotations[slot].counter = 0;
        uint8_t *r = v->system + 0x520 + slot * 12;
        r[0] = (uint8_t)select;
        r[1] = (uint8_t)(0x80 + v->system[0xf81 + o * 2] * 8 + (b[1] >> 4));
        r[2] = (uint8_t)(b[1] & 15);
        r[4] = 0;
        r[5] = b[2];
        r[9] = r[10] = 0;
    } else if ((select & 0xf0) == 0x40 || (select & 0xf0) == 0x50) {
        slot = palette_slot(v);
        if (slot == 8) {
            return 2;
        }
        EventPaletteRotation *owner = v->palette_rotations + slot;
        owner->kind = (uint8_t)(select & 0xf0);
        owner->row = (uint8_t)row;
        owner->start = (uint8_t)(b[1] >> 4);
        owner->span = (uint8_t)(b[1] & 15);
        palette_ramp_seed(v->system + 0x520 + slot * 12, select,
                          0x80 + v->system[0xf81 + o * 2] * 8 + (b[1] >> 4), b[1] & 15, b[2], b[3]);
    }
    return 1;
}

static int screen_color(EventVm *v, const uint8_t *b, unsigned n)
{
    unsigned select = b[0] & 0xf0;
    if (select == 0x40 || select == 0x50) {
        unsigned slot = palette_slot(v);
        if (slot == 8) {
            return 2;
        }
        v->palette_rotations[slot].kind = 1;
        palette_ramp_seed(v->system + 0x520 + slot * 12, b[0], b[1], b[2], b[3], b[4]);
    } else if (select == 0x80) {
        if (n < 4 || load16(b + 2) < 2) {
            return 0;
        }
        unsigned dest = b[1] * 2;
        if (dest + n - 4 > 512) {
            return 0;
        }
        memcpy(v->system + 0x2000 + dest, b + 4, n - 4);
        memcpy(v->system + 0x2200 + dest, b + 4, n - 4);
        /* Source palette writes stay addressable; renderer consumes their
           live page and marks the affected words without another buffer. */
        for (unsigned i = dest / 2; i < (dest + n - 3) / 2; i++) {
            v->system[0x3a00 + i / 8] |= (uint8_t)(1u << (i & 7));
        }
    }
    return 1;
}

/* Literal 4A..4E writes reach the live CGRAM page directly; the renderer only
   uploads words marked here. */
static void palette_write_mark(EventVm *v, uint32_t address, unsigned size)
{
    if (address < SYS + 0x2200 || address >= SYS + SAVED_ITEM_IDS) {
        return;
    }
    for (unsigned i = (address - SYS - 0x2200) / 2;
         i <= (address + size - 1 - SYS - 0x2200) / 2 && i < 256; i++) {
        v->system[0x3a00 + i / 8] |= (uint8_t)(1u << (i & 7));
    }
}

/* A save point plays sound $0B and at once marks the party as standing on it
   (E8 0B, 65 87 CF). All 40 save points do so and nothing else does. */
enum { SAVE_FLASH_PEAK = 12 };

static int save_point_cue(const uint8_t *code)
{
    static const uint8_t cue[] = {0xE8, 0x0B, 0x65, 0x87, 0xCF};

    unsigned i;

    for (i = 0; i < sizeof cue; i++) {
        if (code[i] != cue[i]) {
            return 0;
        }
    }
    return 1;
}

/* FD/E39C shares these six loaded records with the event palette writers.
   Keep their live/base edits in slot order, even when a 2E ramp overlaps. */
static void map_palette_tick(EventVm *v, uint8_t *r, unsigned slot, unsigned mode)
{
    unsigned first = r[1], count = r[2];
    uint16_t *base = (uint16_t *)(void *)(v->system + 0x2000) + first, *live = base + 256;
    if (mode == 0x20 || mode == 0x30) {
        ++count;
        if (first + count > 256) {
            return;
        }
        for (unsigned pass = 0; pass < 2; pass++) {
            uint16_t *page = pass ? live : base;
            if (mode == 0x20) {
                uint16_t c = *page;
                memmove(page, page + 1, (count - 1) * 2);
                page[count - 1] = c;
            } else {
                uint16_t c = page[count - 1];
                memmove(page + 1, page, (count - 1) * 2);
                *page = c;
            }
        }
    } else if ((mode == 0x10 || mode == 0x80) && slot < 6) {
        const CtDreamRouteProgram *ds = dream_route_program(v->scene);
        if (!ds && v->scene >= 512) {
            return;
        }
        const EventMapPaletteSequence *seq =
            (ds ? ds->palette_sequences
                : event_map_palette_sequences[event_scene_palette_ids[v->scene]]) +
            slot;
        if (!seq->colors || count != seq->count || (r[0] & 15) + 1u != seq->phases ||
            first + count > 256) {
            return;
        }
        unsigned phase = r[3] + 1;
        if (phase > (r[0] & 15)) {
            phase = 0;
        }
        r[3] = (uint8_t)phase;
        unsigned frame = seq->order ? seq->order[phase] : phase;
        memcpy(live, seq->colors + frame * count, count * 2);
    } else {
        return;
    }
    palette_write_mark(v, SYS + 0x2200 + first * 2, count * 2);
}

/* CGRAM words in EventVm.system (little-endian, word aligned: system leads the struct). */
typedef uint16_t EventColour __attribute__((may_alias));

void event_palette_tick(EventVm *v)
{
    unsigned slot, i;
    for (slot = 0; slot < 8; slot++) {
        EventPaletteRotation *owner = v->palette_rotations + slot;
        uint8_t *r = v->system + 0x520 + slot * 12;
        unsigned mode = r[0];
        if (++r[4] != r[5]) {
            continue;
        }
        r[4] = 0;
        owner->counter = 0;
        if (!mode) {
            continue;
        }
        if (!owner->kind) {
            map_palette_tick(v, r, slot, mode & 0xf0);
            continue;
        }
        if ((mode & 0xf0) == 0x40 || (mode & 0xf0) == 0x50) {
            /* Skyway 88 whitens individual virtual OBJ rows. A subsequent
               2E fade over the entire OBJ bank reads their base colours,
               so the renderer must not apply it to the held white rows. */
            enum { SCREEN_RAMP = 1, OBJ_FIRST = 0x80, OBJ_COUNT = 0x80 };
            if (owner->kind == SCREEN_RAMP && !r[9] && r[1] == OBJ_FIRST && r[2] == OBJ_COUNT &&
                mode == 0x40 && r[7] == 255 && !r[8]) {
                for (unsigned row = 0; row < v->palette_count; ++row) {
                    EventPalette *p = v->palettes + row;
                    memcpy(p->colors, palette_base(v, row), sizeof(p->colors));
                    ++p->revision;
                }
            }
            int shown = palette_effect_step(r, (mode & 0xf0) == 0x40);
            if (owner->kind == 1) {
                unsigned end = (unsigned)r[1] + r[2];
                if (end > 256) {
                    end = 256;
                }
                if (r[1] < end && (!shown || palette_effect_curves_exact(r[10]))) {
                    /* The kinds that are a curve per channel map the whole range at once. */
                    EventColour *base = (EventColour *)(void *)(v->system + 0x2000),
                                *live = base + 0x100;
                    if (shown) {
                        uint8_t curve[3][32];
                        palette_effect_curves(r[7], r[10], curve);
                        palette_map_span(live + r[1], base + r[1], end - r[1],
                                         (const uint8_t (*)[32])curve);
                    } else {
                        memcpy(live + r[1], base + r[1], (end - r[1]) * 2);
                    }
                } else {
                    for (i = r[1]; i < end; i++) {
                        uint8_t *base = v->system + 0x2000 + i * 2, *live = base + 0x200;
                        unsigned color = load16(base);
                        if (shown) {
                            color = palette_effect_color((uint16_t)color, (uint16_t)load16(live),
                                                         r[7], r[10]);
                        }
                        live[0] = (uint8_t)color;
                        live[1] = (uint8_t)(color >> 8);
                    }
                }
                for (i = r[1]; i < end; i++) {
                    v->system[0x3a00 + i / 8] |= (uint8_t)(1u << (i & 7));
                }
                continue;
            }
            for (i = 0; i < owner->span; i++) {
                unsigned at = owner->start + i, row = owner->row + at / 16, color = at & 15;
                if (row >= v->palette_count) {
                    break;
                }
                EventPalette *p = v->palettes + row;
                unsigned base = palette_base(v, row)[color];
                p->colors[color] =
                    shown ? palette_effect_color((uint16_t)base, p->colors[color], r[7], r[10])
                          : (uint16_t)base;
                ++p->revision;
            }
        } else if (owner->row < v->palette_count && (mode == 0x20 || mode == 0x30)) {
            unsigned count = owner->span + 1, start = owner->start, row = owner->row;
            if (start + count > 16) {
                count = 16 - start;
            }
            for (unsigned pass = 0; pass < 2; pass++) {
                uint16_t *colors = pass ? v->palettes[row].colors : palette_base(v, row), first;
                if (mode == 0x30) {
                    first = colors[start + count - 1];
                    for (i = count - 1; i; i--) {
                        colors[start + i] = colors[start + i - 1];
                    }
                    colors[start] = first;
                } else {
                    first = colors[start];
                    for (i = 0; i + 1 < count; i++) {
                        colors[start + i] = colors[start + i + 1];
                    }
                    colors[start + count - 1] = first;
                }
            }
            ++v->palettes[row].revision;
        }
    }
}

void event_battle_palette_begin(EventVm *v)
{
    /* D1:F2DD preserves the field's OBJ palette services only when the
       battle requests them. BG records are unaffected. */
    if (v->system[SAVED_BATTLE_RESULT_FLAGS] & 2) {
        return;
    }
    for (unsigned at = 0x520; at < 0x580; at += 12) {
        if (v->system[at + 1] & 0x80) {
            v->system[at] = 0;
        }
    }
}

void event_palette_weapon(EventVm *v, unsigned row, unsigned weapon,
                          const uint16_t colours[EVENT_WEAPON_COLOURS])
{
    EventPalette *palette = v->palettes + row;
    uint16_t *base = palette_base(v, row);
    for (unsigned i = 0; i < EVENT_WEAPON_COLOURS; i++) {
        base[EVENT_WEAPON_COLOUR_FIRST + i] = colours[i];
        palette->colors[EVENT_WEAPON_COLOUR_FIRST + i] = colours[i];
    }
    palette->weapon = (uint8_t)weapon;
    ++palette->revision;
}

void event_battle_palette_swap(EventVm *v)
{
    /* E1 (D1:E70A) swaps OBJ CGRAM 1â€“3 and 5â€“7. C9 changes OBJ
       attributes to match. Native virtual actor palettes keep their
       owners, while the original shared CGRAM addresses still swap. */
    if (v->system[SAVED_BATTLE_RESULT_FLAGS] & 2) {
        v->system[0x575] ^= 0x40;
    }
    for (unsigned page = 0x2120; page <= 0x2320; page += 0x200) {
        uint16_t *colors = (uint16_t *)(void *)(v->system + page);
        for (unsigned i = 0; i < 48; i++) {
            uint16_t color = colors[i];
            colors[i] = colors[i + 64];
            colors[i + 64] = color;
        }
    }
}
