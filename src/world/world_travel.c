#include "world_travel.h"
#include "byte_access.h"
#include <string.h>

static const uint16_t bases[3] = {0x7E00, 0x8300, 0x8180};
static const uint8_t strides[3] = {7, 3, 3};

void world_travel_begin(CtWorldTravel *t, unsigned era)
{
    unsigned table, i;
    memset(t, 0, sizeof(*t));
    if (era >= 8) {
        return;
    }
    t->assets = ct_world_travel_eras + era;
    for (table = 0; table < 3; table++) {
        for (i = 0; i < t->assets->count[table]; i++) {
            if (t->assets->records[table][i * strides[table]] & 0x80) {
                t->armed[table][i >> 3] |= (uint8_t)(1u << (i & 7));
            }
        }
    }
}

int world_travel_read(const CtWorldTravel *t, unsigned address, uint8_t *value)
{
    unsigned table;
    if (!t || !t->assets) {
        return 0;
    }
    for (table = 0; table < 3; table++) {
        unsigned at = address - bases[table],
                 size = (unsigned)t->assets->count[table] * strides[table];
        if (at < size) {
            unsigned index = at / strides[table];
            *value = t->assets->records[table][at];
            if (at % strides[table] == 0) {
                *value = (uint8_t)((*value & 0x7F) |
                                   ((t->armed[table][index >> 3] >> (index & 7) & 1) << 7));
            }
            return 1;
        }
    }
    if (address >= 0x8480 && address - 0x8480 < (unsigned)t->assets->script_count * 2) {
        unsigned at = address - 0x8480;
        *value = (uint8_t)(t->assets->scripts[at >> 1] >> ((at & 1) * 8));
        return 1;
    }
    return 0;
}

int world_travel_write(CtWorldTravel *t, unsigned address, uint8_t value)
{
    unsigned table;
    if (!t || !t->assets) {
        return 0;
    }
    for (table = 0; table < 3; table++) {
        unsigned at = address - bases[table],
                 size = (unsigned)t->assets->count[table] * strides[table];
        if (at < size && at % strides[table] == 0) {
            unsigned index = at / strides[table], mask = 1u << (index & 7);
            /* Only bit7 is mutable in the source record flag commands.
               Reject a coordinate mutation instead of accepting a lost write. */
            if ((value & 0x7F) != (t->assets->records[table][at] & 0x7F)) {
                return 0;
            }
            if (value & 0x80) {
                t->armed[table][index >> 3] |= (uint8_t)mask;
            } else {
                t->armed[table][index >> 3] &= (uint8_t)~mask;
            }
            return 1;
        }
    }
    return 0;
}

void world_travel_scan(CtWorldTravel *t, unsigned px, unsigned py, CtWorldTravelHit *hit)
{
    unsigned table, index, cell = ((py >> 4) & 0xFF) << 8 | ((px >> 4) & 0xFF);
    memset(hit, 0, sizeof(*hit));
    hit->offset[0] = hit->offset[1] = hit->offset[2] = 0xFFFF;
    if (!t || !t->assets) {
        return;
    }
    /* C2:32CD: first armed match, original table order and mask. */
    for (table = 0; table < 3; table++) {
        for (index = 0; index < t->assets->count[table]; index++) {
            const uint8_t *r = t->assets->records[table] + index * strides[table];
            if (!(t->armed[table][index >> 3] & (1u << (index & 7))) ||
                (load16(r) & 0x3F7F) != cell) {
                continue;
            }
            hit->offset[table] = (uint16_t)(index * strides[table]);
            hit->found |= (uint8_t)(table == 0 ? 1 : table == 1 ? 4 : 2);
            if (table == 0) {
                hit->name = r[2];
            } else if (table == 1) {
                unsigned script = (r[2] << 1) & 0xFF; /* C2:626E ASL with 8-bit A. */
                if (script / 2 < t->assets->script_count) {
                    hit->script = t->assets->scripts[script / 2];
                }
            } else {
                hit->transition = r[2];
            }
            break;
        }
    }
}

int world_travel_event(CtWorldTravel *t, unsigned px, unsigned py, CtWorldTravelHit *hit)
{
    /* C2:3564 sets $0282 bit0 on every visit the lead stands tile-aligned
       (C2:39AE) and C2:3264 scans in event mode 0, so an event armed under
       a standing party fires at once. A triggered event disarms itself. */
    if (t->busy) {
        return 0;
    }
    world_travel_scan(t, px, py, hit);
    /* C2:3349: an event takes precedence over an entrance/transition. */
    if ((hit->found & 4) && hit->script) {
        unsigned index = hit->offset[1] / 3;
        t->armed[1][index >> 3] &= (uint8_t)~(1u << (index & 7));
        t->busy = 1;
        return 1;
    }
    return 0;
}
