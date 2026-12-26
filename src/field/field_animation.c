#include "field_animation.h"
#include "event_vm.h"
#include <string.h>

void field_tile_dma_load(uint8_t *system, const CtTileDmaProgram *program)
{
    system[0x51D] = 0;
    for (unsigned i = 0; i < EVENT_TILE_TRACKS; i++) {
        system[0x5B3 + i * 5] = 0x80;
        system[CT_FIELD_TILE_PHASES + i] = 0;
    }
    for (unsigned i = 0; i < program->count; i++) {
        const CtTileDmaSeed *seed = program->seeds + i;
        uint8_t *record = system + 0x5B0 + seed->slot * 5;
        record[0] = record[1] = 0;
        record[2] = (uint8_t)seed->destination;
        record[3] = (uint8_t)(seed->destination >> 8);
        record[4] = 0x7F;
        /* Inactive hardware records do not advance the 7F:0400 write port. */
        memcpy(system + EVENT_RECORDS_SCRATCH + i * 32, seed->words, sizeof(seed->words));
    }
}

void field_tile_dma_tick(uint8_t *system, uint32_t frame)
{
    if (frame & 1) {
        return;
    }
    unsigned first = (++system[0x51D] & 1) ? 6 : 0;
    for (unsigned i = first; i < first + 6; i++) {
        uint8_t *record = system + 0x5B0 + i * 5;
        if (record[3] & 0x80) {
            continue;
        }
        unsigned accumulator = record[0] | (unsigned)record[1] << 8;
        unsigned phase = (accumulator >> 9) & 7;
        const uint8_t *rate = system + EVENT_RECORDS_SCRATCH + i * 32 + phase * 2;
        accumulator += rate[0] | (unsigned)rate[1] << 8;
        record[0] = (uint8_t)accumulator;
        record[1] = (uint8_t)(accumulator >> 8);
        /* FD:E022 transfers the source selected by the old accumulator. */
        system[CT_FIELD_TILE_PHASES + i] = (uint8_t)phase;
    }
}

unsigned field_animation_phase(const uint16_t *durations, unsigned count, uint32_t tick,
                               unsigned intro, unsigned period)
{
    if (!count || !period) {
        return 0;
    }
    if (tick >= intro) {
        tick = intro + (tick - intro) % period;
    }
    unsigned phase;
    for (phase = 0; phase + 1 < count && tick >= durations[phase]; phase++) {
        tick -= durations[phase];
    }
    return phase;
}

unsigned field_animation_hold(const uint16_t *durations, unsigned count, uint32_t tick,
                              unsigned *left)
{
    unsigned period = 0, phase;

    for (phase = 0; phase < count; phase++) {
        period += durations[phase];
    }
    *left = UINT32_MAX;
    if (!period) {
        return 0;
    }
    tick %= period;
    for (phase = 0; tick >= durations[phase]; phase++) {
        tick -= durations[phase];
    }
    if (count > 1) {
        *left = durations[phase] - tick;
    }
    return phase;
}

int field_palette_apply(const CtMapPalette *map, uint16_t *palette,
                        uint16_t phases[CT_MAP_PALETTE_TRACKS], uint32_t tick)
{
    if (!map || !map->program) {
        return 0;
    }
    const CtFieldPalette *program = map->program;
    unsigned changed = 0;
    for (unsigned i = 0; i < program->count && i < CT_MAP_PALETTE_TRACKS; i++) {
        const CtPaletteTrack *t = program->tracks + i;
        unsigned phase =
            field_animation_phase(t->durations, t->frame_count, tick, t->intro, t->period);
        if (phases[i] == phase) {
            continue;
        }
        phases[i] = (uint16_t)phase;
        changed = 1;
        const uint16_t *colors = t->colors + phase * t->count;
        for (unsigned c = 0; c < t->count; c++) {
            palette[t->first + c] = colors[c];
        }
    }
    if (changed) {
        for (unsigned i = 0; i < map->binding_count; i++) {
            const CtPaletteBinding *b = map->bindings + i;
            palette[b->destination] = palette[b->source];
        }
    }
    return (int)changed;
}
