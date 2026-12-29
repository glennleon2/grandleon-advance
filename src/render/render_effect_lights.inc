/* The room's lights and fogs while an effect shows. They stand on the SNES's BG3, which
   the effect's picture wants too. The picture takes a GBA layer of its own where the
   room can spare one: two field layers of one depth merge (render_effect_loans.inc), and
   the light stays where it is. Both then add to what is under them. The hardware blends
   two layers and no more, so where a picture lies over a light it adds to the light. */

static int fx_bg_added(const CtBattleProgram *p);

/* The GBA layers that hold only the room's SNES BG3, for a fight to lend. The SNES
   gives BG3 to the battle windows' text and the effect programs' BG3 (CD/0F8F) from the
   fight's start to its end, so the lights and fogs of 200 rooms go out for all of it. The
   GBA draws its windows elsewhere and shows the room's BG3 until an effect takes the
   layer (room_bg3_shown). A GBA layer that merges BG3 with BG1 or BG2 cannot be split and
   stays. The Magus stage keeps its own layers. */
static unsigned room_bg3_layers(const WorldState *w)
{
    enum { SNES_BG3 = 2, NO_SOURCE = 0xFF };

    unsigned layers = 0, i;

    if (!w->battle.phase || stage_on || !video) {
        return 0;
    }
    for (i = 0; i < layer_count; i++) {
        unsigned back = field_layers[i].source[1];
        if ((field_layers[i].source[0] >> 1) == SNES_BG3 &&
            (back == NO_SOURCE || (back >> 1) == SNES_BG3)) {
            layers |= 1u << i;
        }
    }
    return layers;
}

/* Whether no effect's picture or tint is on the room's BG3 layer or in its colours. */
static int room_bg3_shown(const WorldState *w)
{
    if (!(w->battle.action && w->battle.choreographed == 2 && w->battle.script.on)) {
        return 1;
    }
    return !fx_bg_visible(w) && !fx_tint_layer;
}

/* Whether nearly all of an effect's picture is blended at half strength or inverted, so
   that BLDALPHA fits no light: merging layers for it would show nothing more. */
static int fx_picture_blends_apart(const CtBattleProgram *program)
{
    switch (program->fx) {
    case 0x21: /* Dark Bomb */
    case 0x28: /* Double Cure */
    case 0x2B:
    case 0x2E:
    case 0x2F: /* Dark Mist */
    case 0x39: /* Lifeline */
    case 0x58: /* Heal */
    case 0x70:
    case 0x82: /* Eternal Darkness */
    case 0x83: /* Spin Strike */
        return 1;
    default:
        return 0;
    }
}

/* Whether an effect that begins now can show its picture beside the room's lights. The
   two share BLDALPHA: a fog at half strength fits no picture that adds at full, as nearly
   all do, and a tint covers the whole view. */
static int fx_lights_keep(const CtBattleProgram *program)
{
    enum { ADD = 0x1010 };

    return !stage_on && video && fx_room_lights && fx_effect_layers(program) == FX_USES_BG3 &&
           !fx_picture_blends_apart(program) &&
           (!(video->bldcnt & fx_room_lights) || video->bldalpha == ADD);
}

/* The field layer that adds itself to the room's BG3 below it (the water of Heckran's
   cave) and has nothing else below, as a BLDCNT target. It can go on blending while an
   effect's picture blends with every layer: no other pixel is ever next below its own. */
static unsigned fx_layer_over_light(void)
{
    enum { BACKDROP = 0 };

    unsigned lowest = FX_NO_LAYER;

    for (unsigned layer = 0; layer < layer_count; ++layer) {
        if (layer == fx_bg_host || (fx_room_lights >> layer & 1u)) {
            continue;
        }
        if (lowest == FX_NO_LAYER || fx_layer_priority(layer) >= fx_layer_priority(lowest)) {
            lowest = layer;
        }
    }
    if (lowest == FX_NO_LAYER || faded[BACKDROP] || !(video->bldcnt >> 8 & fx_room_lights)) {
        return 0;
    }
    return video->bldcnt & 1u << lowest;
}

/* Put the lights back beside the effect's picture, on the layers it did not borrow. */
static __attribute__((noinline)) void fx_light_registers(const WorldState *w)
{
    enum { ALPHA = 0x40, FIELD_PLANES = 3 };

    const CtBattleProgram *program = &w->battle.script.program;
    unsigned lights = fx_room_lights;

    if (!fx_lights_kept || fx_bg_host == FX_NO_LAYER || fx_tint_layer || fx_sprite_glow(w) ||
        (program->layers & FIELD_PLANES) != FIELD_PLANES) {
        return;
    }
    lights &= ~(1u << fx_bg_host);
    unsigned adding = (video->bldcnt & lights) | fx_layer_over_light();
    if (!fx_bg_added(program)) {
        /* The picture covers what it is drawn over: only the lights blend. */
        unsigned under = video->bldcnt >> 8 & ~(1u << fx_bg_host);
        g_video.bldcnt = (uint16_t)(adding ? adding | ALPHA | under << 8 : 0);
        g_video.bldalpha = video->bldalpha;
    } else if (adding) {
        if (g_video.bldalpha != video->bldalpha) {
            return;
        }
        g_video.bldcnt |= (uint16_t)adding;
    }
    g_video.dispcnt |= (uint16_t)(lights << 8);
}

/* The lights where an effect's windows allow no colour math: with no math but the room's
   own they blend everywhere, else they go out there. */
static __attribute__((noinline)) void fx_light_windows(const CtBattleProgram *program,
                                                       unsigned flags[4])
{
    enum { TARGETS = 0x3F, MODE = 0xC0, ALPHA = 0x40, BLEND = 0x20, MATH_OBJ = 0x10 };

    unsigned lights = g_video.dispcnt >> 8 & fx_room_lights & video->bldcnt;

    if (!lights) {
        return;
    }
    if ((g_video.bldcnt & MODE) != ALPHA) {
        g_video.dispcnt &= (uint16_t)~(lights << 8);
        return;
    }
    int alone = !(g_video.bldcnt & TARGETS & ~lights) && !(program->cgadsub & MATH_OBJ);
    for (unsigned region = 0; region < 4; ++region) {
        if (!(flags[region] & BLEND)) {
            flags[region] = alone ? flags[region] | BLEND : flags[region] & ~lights;
        }
    }
}
