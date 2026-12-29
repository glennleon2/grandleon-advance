/* Ailments: their colours, icons and running time. Part of battle.c. */

/* C1:2F97 scans CC:F77F in order; the first record whose status bit is set
   gives the status effect (+2) and the standby window class (+3). Offsets
   name its compact battle block's status bytes, not the character sheet.
   Returns the record's CC address, or 0 when none applies. Every fighter asks
   each frame and most have no status at all, so that is tested first. */
static __attribute__((optimize("O2"))) unsigned status_record(const CtBattleStats *s)
{
    enum {
        STATUS_RECORDS = 0xF77F,
        STATUS_RECORDS_END = 0xF7BF,
        STATUS_RECORD_BYTES = 4,
        STATUS_OFFSETS = 10
    };

    if (!(s->status | s->ailments | s->buff20 | s->buff21 | s->buff25 | s->buff26)) {
        return 0;
    }

    const uint8_t bytes[STATUS_OFFSETS] = {
        [0] = s->status, [1] = s->ailments, [3] = s->buff20,
        [4] = s->buff21, [8] = s->buff25,   [9] = s->buff26,
    };
    for (unsigned at = STATUS_RECORDS; at < STATUS_RECORDS_END; at += STATUS_RECORD_BYTES) {
        const uint8_t *record = ct_battle_bank_cc + at;
        unsigned offset = record[0];
        if (offset & 128) {
            break;
        }
        if (offset < STATUS_OFFSETS && (bytes[offset] & record[1])) {
            return at;
        }
    }
    return 0;
}

static unsigned pc_idle_window(const CtBattleUnit *u)
{
    const CtBattleStats *s = &u->stats;
    unsigned at = status_record(s);
    if (u->disarmed) {
        return CT_BATTLE_STAND;
    }
    if (at) {
        unsigned cls = ct_battle_bank_cc[at + 3];
        return (cls == 255 ? 3 : cls) * 4;
    }
    /* C1:B093 and C1:302C: equality is also low HP. */
    return s->hp <= (s->max_hp >> 3) ? CT_BATTLE_LOW_HP : CT_BATTLE_IDLE;
}

enum {
    STATUS_EFFECT_NONE = 0xFF,
    STATUS_COLOUR_OUTLINE = 1, /* CF/E7D7 writes $2302 and $2318: colours 1 and 12 */
    STATUS_COLOUR_SHADE = 12,
    STATUS_COLOUR_TABLE = 0x0100, /* CE:0100, one BGR555 word a frame */
    STATUS_COLOUR_BASES = 0xF754, /* CC:F754 + 2 * effect: the effect's first colour */
    STATUS_COLOUR_WRAP = 0x7C,    /* 62 colours, then the cycle restarts */
    STATUS_TINT_EFFECT = 3,       /* C1/30E1 also writes colours 3 and 4 (C1/3102) */
    STATUS_TINT_COLOURS = 0xF77B, /* CC:F77B: the two replacement colours */
    STATUS_TINT_FIRST = 3,
    STATUS_ICON_RATES = 0xF5FC, /* CC:F5FC + code / 16: frames per icon frame ($A4C5) */
    STATUS_ICON_FRAMES = 4,     /* CF/EE2C wraps $A4DB at 4 */
    STATUS_EFFECTS = 15,
};

/* The colours a status effect replaces in a PC's sprite palette, in
   b->status_colours order. */
static const uint8_t status_saved_colours[4] = {STATUS_COLOUR_OUTLINE, STATUS_COLOUR_SHADE,
                                                STATUS_TINT_FIRST, STATUS_TINT_FIRST + 1};
/* C1/3216's setups: the CC:F6D4 frame code each effect's icon starts
   ($A4D0); 0 where the effect draws no icon. */
static const uint8_t status_icon_codes[STATUS_EFFECTS] = {
    [1] = 0x10, [2] = 0x10, [3] = 0x20,    [4] = 0x30,    [5] = 0x40,
    [8] = 0x50, [9] = 0x60, [0x0A] = 0x10, [0x0E] = 0x70,
};

/* C1/3216 sends effects 6, 7, B, C and D to C1/3185, which starts the colour
   cycle (Magic Wall, Protect, Haste and Slow); the others draw icons. */
static int status_effect_cycles(unsigned effect)
{
    return effect == 6 || effect == 7 || effect == 0x0B || effect == 0x0C || effect == 0x0D;
}

static unsigned status_effect(const CtBattleUnit *u)
{
    unsigned at = live(u) ? status_record(&u->stats) : 0;
    unsigned effect = at ? ct_battle_bank_cc[at + 2] : STATUS_EFFECT_NONE;
    return effect & 128 ? STATUS_EFFECT_NONE
                        : effect; /* C1/3011: negative effects leave $A441 at FF */
}

static EventPalette *status_palette(const CtBattle *b, EventVm *v, unsigned seat)
{
    unsigned row = v->actors[b->units[seat].actor].palette;
    return seat < 3 && b->units[seat].present && row < v->palette_count ? v->palettes + row : 0;
}

/* C1/30B6 copies the sprite palette back over whatever the effect changed. */
static void status_colours_restore(CtBattle *b, EventVm *v, unsigned seat)
{
    EventPalette *palette = status_palette(b, v, seat);
    unsigned k;
    if (!palette) {
        return;
    }
    for (k = 0; k < 4; k++) {
        palette->colors[status_saved_colours[k]] = b->status_colours[seat][k];
    }
    ++palette->revision;
}

static void status_colours_save(CtBattle *b, const EventPalette *palette, unsigned seat)
{
    unsigned k;
    for (k = 0; k < 4; k++) {
        b->status_colours[seat][k] = palette->colors[status_saved_colours[k]];
    }
}

/* C1/308C restarts a unit's effect when it changes: C1/30B6 restores the
   palette, then the effect's setup starts its icon (frame FF, one frame to
   wait) or, for effect 3, also writes colours 3 and 4. */
static void status_effect_start(CtBattle *b, EventVm *v, unsigned seat, unsigned effect)
{
    EventPalette *palette = status_palette(b, v, seat);
    status_colours_restore(b, v, seat);
    b->status_effect[seat] = (uint8_t)effect;
    if (seat < 3) {
        b->status_phase[seat] = 0;
    }
    b->icon_code[seat] = effect < STATUS_EFFECTS ? status_icon_codes[effect] : 0;
    b->icon_frame[seat] = 0xFF;
    b->icon_wait[seat] = 1;
    if (effect == STATUS_TINT_EFFECT && palette) {
        palette->colors[STATUS_TINT_FIRST] = ct_battle_u16(ct_battle_bank_cc + STATUS_TINT_COLOURS);
        palette->colors[STATUS_TINT_FIRST + 1] =
            ct_battle_u16(ct_battle_bank_cc + STATUS_TINT_COLOURS + 2);
        ++palette->revision;
    }
}

/* CF/E7D7 writes one colour a frame into a PC's colours 1 and 12. */
static void status_colour_cycle(CtBattle *b, EventVm *v, unsigned seat)
{
    EventPalette *palette;
    unsigned at;
    if (!status_effect_cycles(b->status_effect[seat])) {
        return;
    }
    palette = status_palette(b, v, seat);
    if (!palette) {
        return;
    }
    at = STATUS_COLOUR_TABLE +
         ct_battle_u16(ct_battle_bank_cc + STATUS_COLOUR_BASES + b->status_effect[seat] * 2) +
         b->status_phase[seat];
    palette->colors[STATUS_COLOUR_OUTLINE] = palette->colors[STATUS_COLOUR_SHADE] =
        (uint16_t)(ct_battle_bank_ce[at] | ct_battle_bank_ce[at + 1] << 8);
    ++palette->revision;
    b->status_phase[seat] = (uint8_t)(b->status_phase[seat] + 2);
    if (b->status_phase[seat] == STATUS_COLOUR_WRAP) {
        b->status_phase[seat] = 0;
    }
}

/* CF/EE2C counts an icon's frames only on the frames it draws it. */
static void status_icon_step(CtBattle *b, unsigned seat)
{
    if (!b->icon_code[seat] || --b->icon_wait[seat]) {
        return;
    }
    b->icon_wait[seat] = ct_battle_bank_cc[STATUS_ICON_RATES + (b->icon_code[seat] >> 4)];
    b->icon_frame[seat] = (uint8_t)(b->icon_frame[seat] + 1);
    if (b->icon_frame[seat] == STATUS_ICON_FRAMES) {
        b->icon_frame[seat] = 0;
    }
}

/* C1/2F97 then C1/308C: rescan a unit's status and restart its display
   when the effect changed. */
static void status_scan(CtBattle *b, EventVm *v, unsigned seat)
{
    const CtBattleUnit *u = b->units + seat;
    unsigned effect = u->present && !u->hidden ? status_effect(u) : STATUS_EFFECT_NONE;
    if (effect != b->status_effect[seat]) {
        status_effect_start(b, v, seat, effect);
    }
}

/* One frame of every unit's status display. A live PC is rescanned only
   when its idle pose comes due (C1/2E28, pc_idle_tick); enemies and fallen
   units every frame. */
static __attribute__((optimize("O2"))) void status_tick(CtBattle *b, EventVm *v)
{
    unsigned seat;
    b->icons_shown = (uint8_t)((b->phase == BATTLE_RUNNING || b->phase == BATTLE_INTRO) &&
                               !b->action && !b->script.on);
    for (seat = 0; seat < BATTLE_UNITS; seat++) {
        if (!b->units[seat].present && b->status_effect[seat] == STATUS_EFFECT_NONE &&
            !b->icon_code[seat]) {
            continue; /* an empty seat has nothing to end */
        }
        if (seat >= 3 || !live(b->units + seat)) {
            status_scan(b, v, seat);
        }
        if (seat < 3) {
            status_colour_cycle(b, v, seat);
        }
        if (b->icons_shown) {
            status_icon_step(b, seat);
        }
    }
}

static void pc_idle_begin(CtBattleUnit *u, EventActor *a)
{
    uint8_t dwell;
    int frame;
    battle_anim_pose_begin(&u->pose, a, (uint16_t)pc_idle_window(u), CT_POSE_LOOP);
    frame = battle_anim_entry(a->sprite, u->pose.window, 0, a->facing & 3, &dwell, 0);
    if (frame < 0 || !dwell) {
        u->pose.mode = CT_POSE_OFF;
        return;
    }
    a->animation = (uint8_t)frame;
    a->animation_mode = 3;
    a->animation_tick = 0;
    u->pose.cursor = 0;
    u->pose.dwell = (uint8_t)(dwell / 5 ? dwell / 5 : 1);
}
