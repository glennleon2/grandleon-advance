/* GBA FRAM journal. Inspired by the redundant generation/checksum design in
   pret/pokeemerald, implemented independently for this port's own state. */
#include "save.h"
#include "extras_discovery.h"
#include "world.h"
#include "world_refuge.h"
#include "platform.h"
#include "battle_data.h"
#include "field_menu.h"
#include "dream_progress.h"
#include "sanctum.h"
#include "arena.h"
#include <string.h>

/* GBA emulators and flash cartridges detect this standard save-device tag.
   KEEP(.save_type) in gba.ld retains it even in the core test cartridge. */
const char ct_save_device[] __attribute__((section(".save_type"), aligned(4))) = "SRAM_V113";

enum { VERSION = 4, LEGACY_BANK_BYTES = 16384, COMMIT = 0xa5, COMMIT_OFFSET = 20 };

static CtSaveSummary current[CT_SAVE_SLOTS];
static unsigned available, status, revision, active_slot, completion;
static uint8_t completion_due;
#define FRAM ((volatile uint8_t *)0x0e000000u)

static uint32_t get(const volatile uint8_t *p, unsigned bytes)
{
    uint32_t value = 0;
    unsigned i;
    for (i = 0; i < bytes; i++) {
        value |= (uint32_t)p[i] << (i * 8);
    }
    return value;
}

static uint32_t checksum(uint32_t hash, uint8_t byte)
{
    return (hash ^ byte) * 16777619u;
}

static uint8_t meta_byte(const CtSaveSummary *s, unsigned at)
{
    uint32_t value;
    unsigned start;
    if (at < 2) {
        value = s->scene;
        start = 0;
    } else if (at < 4) {
        value = (uint16_t)s->x;
        start = 2;
    } else if (at < 6) {
        value = (uint16_t)s->y;
        start = 4;
    } else if (at == 6) {
        return s->facing;
    } else if (at == 7) {
        return s->selected_party;
    } else if (at < 12) {
        value = s->frames;
        start = 8;
    } else if (at < 16) {
        value = s->movement_steps;
        start = 12;
    } else if (at < 20) {
        value = s->transitions;
        start = 16;
    } else if (at < 24) {
        value = s->visited;
        start = 20;
    } else if (at < 26) {
        value = s->previous_scene;
        start = 24;
    } else if (at == 26) {
        return s->previous_x;
    } else if (at == 27) {
        return s->previous_y;
    } else if (at == 28) {
        return s->previous_facing;
    } else if (at == 29) {
        return s->plane;
    } else if (at == 30) {
        return s->rng;
    } else if (at == 31) {
        return s->era;
    } else {
        return 0;
    }
    return (uint8_t)(value >> ((at - start) * 8));
}

static uint8_t payload_byte(const CtSaveData *d, unsigned at)
{
    if (at < CT_SAVE_META_BYTES) {
        return meta_byte(&d->summary, at);
    }
    at -= CT_SAVE_META_BYTES;
    if (at < CT_SAVE_GLOBAL_BYTES) {
        return d->global[at];
    }
    at -= CT_SAVE_GLOBAL_BYTES;
    if (at < CT_SAVE_NAME_BYTES) {
        return ((const uint8_t *)d->names)[at];
    }
    at -= CT_SAVE_NAME_BYTES;
    if (at < CT_SAVE_SYSTEM_BYTES) {
        return d->system[at];
    }
    at -= CT_SAVE_SYSTEM_BYTES;
    if (at < CT_SAVE_VEHICLE_BYTES) {
        return d->world_system ? d->world_system[at < 2 ? 0x27e + at : 0x290 + at - 2] : 0;
    }
    at -= CT_SAVE_VEHICLE_BYTES;
    return d->explored ? d->explored[at] : 0;
}

static uint8_t header_byte(unsigned at, unsigned slot, uint32_t generation, uint32_t digest)
{
    static const uint8_t magic[4] = {'C', 'T', 'A', 'S'};
    if (at < 4) {
        return magic[at];
    }
    if (at < 6) {
        return (uint8_t)(VERSION >> ((at - 4) * 8));
    }
    if (at < 8) {
        return (uint8_t)(CT_SAVE_PAYLOAD_BYTES >> ((at - 6) * 8));
    }
    if (at < 12) {
        return (uint8_t)(generation >> ((at - 8) * 8));
    }
    if (at < 16) {
        return (uint8_t)(digest >> ((at - 12) * 8));
    }
    if (at < 20) {
        return (uint8_t)((~generation) >> ((at - 16) * 8));
    }
    if (at == 21) {
        return (uint8_t)slot;
    }
    return at == COMMIT_OFFSET ? COMMIT : 0;
}

static unsigned version_payload_bytes(unsigned version)
{
    return version >= 4   ? CT_SAVE_PAYLOAD_BYTES
           : version == 3 ? CT_SAVE_V3_PAYLOAD_BYTES
                          : CT_SAVE_LEGACY_PAYLOAD_BYTES;
}

static int valid(const volatile uint8_t *p, unsigned slot, int legacy)
{
    uint32_t hash = 2166136261u;
    unsigned i, version = (unsigned)get(p + 4, 2), length = (unsigned)get(p + 6, 2);
    if (p[COMMIT_OFFSET] != COMMIT || get(p, 4) != 0x53415443u ||
        (version != VERSION && version != 3 && version != 2 &&
         !(legacy && slot == 0 && version == 1)) ||
        (version >= 2 && p[21] != slot) || length != version_payload_bytes(version) ||
        get(p + 16, 4) != ~get(p + 8, 4)) {
        return 0;
    }
    /* Include schema, size and generation in the checksum. A damaged
       generation must never make an old record supersede a good one. */
    for (i = 0; i < 12; i++) {
        hash = checksum(hash, p[i]);
    }
    for (i = 0; i < length; i++) {
        hash = checksum(hash, p[CT_SAVE_HEADER_BYTES + i]);
    }
    if (hash != get(p + 12, 4)) {
        return 0;
    }
    p += CT_SAVE_HEADER_BYTES;
    if (p[6] > 3 || p[7] >= GAME_PARTY_COUNT || p[29] > 2 || get(p + 2, 2) > 4095 ||
        get(p + 4, 2) > 4095) {
        return 0;
    }
    for (i = 0; i < 8; i++) {
        unsigned j;
        const volatile uint8_t *name = p + CT_SAVE_META_BYTES + CT_SAVE_GLOBAL_BYTES + i * 8;
        for (j = 0; j < 8 && name[j]; j++) {
            if (name[j] < 32 || name[j] > 126) {
                return 0;
            }
        }
        if (j == 8) {
            return 0;
        }
    }
    return 1;
}

static int newer(const volatile uint8_t *fram, int a, int b)
{
    if (a < 0) {
        return b;
    }
    if (b < 0) {
        return a;
    }
    return (int32_t)(get(fram + b + 8, 4) - get(fram + a + 8, 4)) > 0 ? b : a;
}

static int latest(const volatile uint8_t *fram, unsigned slot)
{
    int base = (int)(slot * CT_SAVE_SLOT_BYTES), a, b;
    if (slot >= CT_SAVE_SLOTS) {
        return -1;
    }
    a = valid(fram + base, slot, slot == 0) ? base : -1;
    b = valid(fram + base + CT_SAVE_BANK_BYTES, slot, slot == 0) ? base + CT_SAVE_BANK_BYTES : -1;
    a = newer(fram, a, b);
    /* A version1 bank at16 KiB is only a file1 candidate. The version2
       header and slot byte prevent interpreting file2's payload as file1. */
    if (slot == 0 && get(fram + LEGACY_BANK_BYTES + 4, 2) == 1 &&
        valid(fram + LEGACY_BANK_BYTES, 0, 1)) {
        a = newer(fram, a, LEGACY_BANK_BYTES);
    }
    return a;
}

static void summary_read(const volatile uint8_t *p, CtSaveSummary *s)
{
    unsigned i, leader;
    s->generation = get(p + 8, 4);
    p += CT_SAVE_HEADER_BYTES;
    s->scene = (uint16_t)get(p, 2);
    s->x = (int16_t)get(p + 2, 2);
    s->y = (int16_t)get(p + 4, 2);
    s->facing = p[6];
    s->selected_party = p[7];
    s->frames = get(p + 8, 4);
    s->movement_steps = get(p + 12, 4);
    s->transitions = get(p + 16, 4);
    s->visited = get(p + 20, 4);
    s->previous_scene = (uint16_t)get(p + 24, 2);
    s->previous_x = p[26];
    s->previous_y = p[27];
    s->previous_facing = p[28];
    s->plane = p[29];
    s->rng = p[30];
    s->era = p[31];
    s->chapter = p[CT_SAVE_META_BYTES];
    leader = p[CT_SAVE_META_BYTES + CT_SAVE_GLOBAL_BYTES + CT_SAVE_NAME_BYTES + 0x980];
    if (leader > 6) {
        leader = 0;
    }
    for (i = 0; i < 8; i++) {
        s->name[i] = (char)p[CT_SAVE_META_BYTES + CT_SAVE_GLOBAL_BYTES + leader * 8 + i];
    }
    {
        const volatile uint8_t *sys =
            p + CT_SAVE_META_BYTES + CT_SAVE_GLOBAL_BYTES + CT_SAVE_NAME_BYTES;
        s->gold = get(sys + 0xc53, 3);
        s->window_colour = sys[0x991] & 7;
        for (i = 0; i < 3; i++) {
            unsigned id = sys[0x980 + i], j;
            CtSaveCharacter *c = s->party + i;
            memset(c, 0, sizeof(*c));
            c->id = (uint8_t)id;
            if (id > 6) {
                continue;
            }
            c->hp = (uint16_t)get(sys + 0x600 + id * 80 + 3, 2);
            c->max_hp = (uint16_t)get(sys + 0x600 + id * 80 + 5, 2);
            c->mp = (uint16_t)get(sys + 0x600 + id * 80 + 7, 2);
            c->max_mp = (uint16_t)get(sys + 0x600 + id * 80 + 9, 2);
            c->level = sys[0x600 + id * 80 + 18];
            for (j = 0; j < 8; j++) {
                c->name[j] = (char)p[CT_SAVE_META_BYTES + CT_SAVE_GLOBAL_BYTES + id * 8 + j];
            }
        }
    }
}

int ct_save_probe(const volatile uint8_t *fram, unsigned slot, CtSaveSummary *summary)
{
    int bank = latest(fram, slot);
    if (bank < 0) {
        return 0;
    }
    if (summary) {
        summary_read(fram + bank, summary);
    }
    return 1;
}

int ct_save_read(const volatile uint8_t *fram, unsigned slot, CtSaveData *data)
{
    int bank = latest(fram, slot);
    unsigned i, version;
    const volatile uint8_t *p;
    if (bank < 0) {
        return 0;
    }
    version = (unsigned)get(fram + bank + 4, 2);
    p = fram + bank;
    summary_read(p, &data->summary);
    p += CT_SAVE_HEADER_BYTES + CT_SAVE_META_BYTES;
    for (i = 0; i < CT_SAVE_GLOBAL_BYTES; i++) {
        data->global[i] = *p++;
    }
    for (i = 0; i < CT_SAVE_NAME_BYTES; i++) {
        ((uint8_t *)data->names)[i] = *p++;
    }
    for (i = 0; i < CT_SAVE_SYSTEM_BYTES; i++) {
        data->system[i] = *p++;
    }
    for (i = 0; i < CT_SAVE_VEHICLE_BYTES; i++) {
        uint8_t value = version >= 3 ? *p++ : 0;
        if (data->world_system) {
            data->world_system[i < 2 ? 0x27e + i : 0x290 + i - 2] = value;
        }
    }
    if (data->explored) {
        for (i = 0; i < CT_SAVE_EXPLORED_BYTES; i++) {
            data->explored[i] = version >= 4 ? p[i] : 0;
        }
    }
    return 1;
}

/* Bytes of a file's newest record, counted from the start of its payload. */
static int read_payload(unsigned slot, unsigned at, uint8_t *out, unsigned count)
{
    int bank = latest(FRAM, slot);
    if (bank < 0) {
        return 0;
    }
    const volatile uint8_t *p = FRAM + bank + CT_SAVE_HEADER_BYTES + at;
    for (unsigned i = 0; i < count; ++i) {
        out[i] = p[i];
    }
    return 1;
}

int save_read_names(unsigned slot, char names[8][8])
{
    return read_payload(slot, CT_SAVE_META_BYTES + CT_SAVE_GLOBAL_BYTES, (uint8_t *)names,
                        CT_SAVE_NAME_BYTES);
}

int save_read_system(unsigned slot, unsigned offset, uint8_t *out, unsigned count)
{
    enum { SYSTEM_AT = CT_SAVE_META_BYTES + CT_SAVE_GLOBAL_BYTES + CT_SAVE_NAME_BYTES };

    if (offset < CT_SAVE_SYSTEM_OFFSET || offset > CT_SAVE_SYSTEM_OFFSET + CT_SAVE_SYSTEM_BYTES ||
        count > CT_SAVE_SYSTEM_OFFSET + CT_SAVE_SYSTEM_BYTES - offset) {
        return 0;
    }
    return read_payload(slot, SYSTEM_AT + offset - CT_SAVE_SYSTEM_OFFSET, out, count);
}

static int put(volatile uint8_t *where, uint8_t value, uint32_t *budget)
{
    if (!*budget) {
        return 0;
    }
    --*budget;
    *where = value;
    return *where == value;
}

static uint8_t write_payload_byte(const CtSaveData *data, const volatile uint8_t *source,
                                  unsigned length, unsigned index)
{
    enum {
        SYSTEM_AT = CT_SAVE_META_BYTES + CT_SAVE_GLOBAL_BYTES + CT_SAVE_NAME_BYTES,
        ARENA_AT = SYSTEM_AT + CT_ARENA_STATE_OFFSET - CT_SAVE_SYSTEM_OFFSET,
        BAG_AT = SYSTEM_AT + 0x400,
        BAG_END = BAG_AT + 0x200,
        GUIDE_AT = SYSTEM_AT + 0xF00,
        GUIDE_END = GUIDE_AT + 0x100,
        GEAR_AT = SYSTEM_AT + CT_ARENA_GEAR_OFFSET - CT_SAVE_SYSTEM_OFFSET,
        SHEETS_AT = SYSTEM_AT + 0x600,
        SHEET_BYTES = 80,
        SHEET_COUNT = 7,
        EQUIPMENT_AT = 0x27,
        EQUIPMENT_BYTES = 4,
        GOLD_AT = SYSTEM_AT + 0xC53,
        GOLD_BYTES = 3,
    };

    if (!source || (index >= ARENA_AT && index < ARENA_AT + CT_ARENA_STATE_BYTES)) {
        return payload_byte(data, index);
    }
    unsigned arena_changes =
        data->system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_REWARDS - CT_SAVE_SYSTEM_OFFSET];
    unsigned sheet_offset = index - SHEETS_AT;
    if (((arena_changes & CT_ARENA_SAVE_PRIZE) &&
         ((index >= BAG_AT && index < BAG_END) || (index >= GUIDE_AT && index < GUIDE_END) ||
          (index >= GEAR_AT && index < GEAR_AT + CT_ARENA_GEAR_COUNT))) ||
        ((arena_changes & CT_ARENA_SAVE_FEE) && index >= GOLD_AT && index < GOLD_AT + GOLD_BYTES) ||
        ((arena_changes & CT_ARENA_SAVE_EQUIPMENT) && sheet_offset < SHEET_COUNT * SHEET_BYTES &&
         (sheet_offset % SHEET_BYTES) - EQUIPMENT_AT < EQUIPMENT_BYTES)) {
        return payload_byte(data, index);
    }
    return index < length ? source[CT_SAVE_HEADER_BYTES + index] : 0;
}

static int write_record(volatile uint8_t *fram, unsigned slot, const CtSaveData *data,
                        uint32_t budget, unsigned arena_source_slot)
{
    int old, bank;
    unsigned i;
    uint32_t generation, hash = 2166136261u;
    volatile uint8_t *p;
    const volatile uint8_t *source = 0;
    unsigned source_length = 0;
    if (slot >= CT_SAVE_SLOTS) {
        return 0;
    }
    /* File2 overlaps the prototype's old second bank. Migrate that file
       first, keeping the original committed record until migration ends. */
    if (slot) {
        int legacy = latest(fram, 0);
        if (legacy >= 0 && get(fram + legacy + 4, 2) == 1) {
            if (!ct_save_migrate_legacy(fram, budget)) {
                return 0;
            }
            if (budget < CT_SAVE_WRITE_BYTES) {
                return 0;
            }
            budget -= CT_SAVE_WRITE_BYTES;
        }
    }
    old = latest(fram, slot);
    bank = (int)(slot * CT_SAVE_SLOT_BYTES) +
           (old == (int)(slot * CT_SAVE_SLOT_BYTES) ? CT_SAVE_BANK_BYTES : 0);
    generation = old < 0 ? 1 : get(fram + old + 8, 4) + 1;
    p = fram + bank;
    if (!data->global || !data->system || !data->names || data->summary.facing > 3 ||
        data->summary.selected_party >= GAME_PARTY_COUNT || data->summary.x < 0 ||
        data->summary.y < 0 || data->summary.x > 4095 || data->summary.y > 4095) {
        return 0;
    }
    if (arena_source_slot < CT_SAVE_SLOTS) {
        int source_bank = latest(fram, arena_source_slot);
        if (source_bank < 0) {
            return 0;
        }
        source = fram + source_bank;
        source_length = get(source + 6, 2);
    }
    for (i = 0; i < 12; i++) {
        hash = checksum(hash, header_byte(i, slot, generation, 0));
    }
    for (i = 0; i < CT_SAVE_PAYLOAD_BYTES; i++) {
        hash = checksum(hash, write_payload_byte(data, source, source_length, i));
    }
    /* Invalidate only the older bank. The last committed bank stays valid
       across every interrupted write, including final readback failure. */
    if (!put(p + COMMIT_OFFSET, 0, &budget)) {
        return 0;
    }
    for (i = 0; i < CT_SAVE_HEADER_BYTES; i++) {
        if (i != COMMIT_OFFSET) {
            if (!put(p + i, header_byte(i, slot, generation, hash), &budget)) {
                return 0;
            }
        }
    }
    for (i = 0; i < CT_SAVE_PAYLOAD_BYTES; i++) {
        if (!put(p + CT_SAVE_HEADER_BYTES + i, write_payload_byte(data, source, source_length, i),
                 &budget)) {
            return 0;
        }
    }
    if (!put(p + COMMIT_OFFSET, COMMIT, &budget)) {
        return 0;
    }
    return valid(p, slot, 0);
}

int ct_save_write(volatile uint8_t *fram, unsigned slot, const CtSaveData *data, uint32_t budget)
{
    return write_record(fram, slot, data, budget, CT_SAVE_SLOTS);
}

int ct_save_migrate_legacy(volatile uint8_t *fram, uint32_t budget)
{
    CtSaveData d;
    int source = latest(fram, 0);
    volatile uint8_t *p;
    if (source < 0 || get(fram + source + 4, 2) != 1) {
        return 1;
    }
    p = fram + source;
    summary_read(p, &d.summary);
    p += CT_SAVE_HEADER_BYTES + CT_SAVE_META_BYTES;
    d.global = (uint8_t *)p;
    p += CT_SAVE_GLOBAL_BYTES;
    d.names = (char (*)[8])p;
    p += CT_SAVE_NAME_BYTES;
    d.system = (uint8_t *)p;
    d.world_system = 0;
    d.explored = 0;
    return ct_save_write(fram, 0, &d, budget);
}

static uint8_t collection_payload_byte(const volatile uint8_t *source, unsigned length,
                                       const uint8_t *collection, unsigned at)
{
    enum { FIRST = CT_SAVE_META_BYTES + CT_SAVE_GLOBAL_BYTES + CT_SAVE_NAME_BYTES + 0xF00 };

    uint8_t value = at < length ? source[CT_SAVE_HEADER_BYTES + at] : 0;
    if (at >= FIRST && at < FIRST + 256) {
        value |= collection[at - FIRST];
    }
    return value;
}

int ct_save_collection_mark(volatile uint8_t *fram, unsigned slot, const uint8_t collection[256],
                            uint32_t budget)
{
    int old, bank;
    unsigned i, length;
    uint32_t generation, hash = 2166136261u;
    const volatile uint8_t *source;
    volatile uint8_t *target;
    if (!collection || slot >= CT_SAVE_SLOTS) {
        return 0;
    }
    if (slot) {
        int legacy = latest(fram, 0);
        if (legacy >= 0 && get(fram + legacy + 4, 2) == 1) {
            if (!ct_save_migrate_legacy(fram, budget) || budget < CT_SAVE_WRITE_BYTES) {
                return 0;
            }
            budget -= CT_SAVE_WRITE_BYTES;
        }
    }
    old = latest(fram, slot);
    if (old < 0) {
        return 0;
    }
    bank = (int)(slot * CT_SAVE_SLOT_BYTES) +
           (old == (int)(slot * CT_SAVE_SLOT_BYTES) ? CT_SAVE_BANK_BYTES : 0);
    source = fram + old;
    target = fram + bank;
    generation = get(source + 8, 4) + 1;
    length = get(source + 6, 2);
    for (i = 0; i < 12; i++) {
        hash = checksum(hash, header_byte(i, slot, generation, 0));
    }
    for (i = 0; i < CT_SAVE_PAYLOAD_BYTES; i++) {
        hash = checksum(hash, collection_payload_byte(source, length, collection, i));
    }
    if (!put(target + COMMIT_OFFSET, 0, &budget)) {
        return 0;
    }
    for (i = 0; i < CT_SAVE_HEADER_BYTES; i++) {
        if (i != COMMIT_OFFSET) {
            if (!put(target + i, header_byte(i, slot, generation, hash), &budget)) {
                return 0;
            }
        }
    }
    for (i = 0; i < CT_SAVE_PAYLOAD_BYTES; i++) {
        if (!put(target + CT_SAVE_HEADER_BYTES + i,
                 collection_payload_byte(source, length, collection, i), &budget)) {
            return 0;
        }
    }
    if (!put(target + COMMIT_OFFSET, COMMIT, &budget)) {
        return 0;
    }
    return valid(target, slot, 0);
}

static uint8_t completion_byte(unsigned at, uint32_t generation, uint32_t digest)
{
    static const uint8_t magic[4] = {'C', 'T', 'C', 'P'};
    if (at < 4) {
        return magic[at];
    }
    if (at == 4 || at == 5) {
        return 1;
    }
    if (at < 8) {
        return 0;
    }
    if (at < 12) {
        return (uint8_t)(generation >> ((at - 8) * 8));
    }
    if (at < 16) {
        return (uint8_t)(digest >> ((at - 12) * 8));
    }
    if (at < 20) {
        return (uint8_t)((~generation) >> ((at - 16) * 8));
    }
    return at == 20 ? COMMIT : 0;
}

static int completion_valid(const volatile uint8_t *p)
{
    unsigned i;
    uint32_t hash = 2166136261u;
    if (get(p, 4) != 0x50435443u || p[4] != 1 || p[5] != 1 || p[20] != COMMIT ||
        get(p + 16, 4) != ~get(p + 8, 4)) {
        return 0;
    }
    for (i = 0; i < 12; i++) {
        hash = checksum(hash, p[i]);
    }
    return hash == get(p + 12, 4);
}

static int completion_latest(const volatile uint8_t *fram)
{
    int a = CT_SAVE_COMPLETION_OFFSET, b = a + CT_SAVE_COMPLETION_BANK_BYTES;
    return newer(fram, completion_valid(fram + a) ? a : -1, completion_valid(fram + b) ? b : -1);
}

int ct_save_completion_probe(const volatile uint8_t *fram)
{
    return completion_latest(fram) >= 0;
}

int ct_save_completion_mark(volatile uint8_t *fram, uint32_t budget)
{
    int old = completion_latest(fram), at = CT_SAVE_COMPLETION_OFFSET;
    unsigned i;
    uint32_t generation = old < 0 ? 1 : get(fram + old + 8, 4) + 1, hash = 2166136261u;
    volatile uint8_t *p;
    if (old == at) {
        at += CT_SAVE_COMPLETION_BANK_BYTES;
    }
    p = fram + at;
    for (i = 0; i < 12; i++) {
        hash = checksum(hash, completion_byte(i, generation, 0));
    }
    if (!put(p + 20, 0, &budget)) {
        return 0;
    }
    for (i = 0; i < 24; i++) {
        if (i != 20) {
            if (!put(p + i, completion_byte(i, generation, hash), &budget)) {
                return 0;
            }
        }
    }
    if (!put(p + 20, COMMIT, &budget)) {
        return 0;
    }
    return completion_valid(p);
}

static int supported(const CtSaveSummary *s)
{
    const CtOpeningScene *scene = world_find_scene(s->scene);
    return scene && s->scene != 271 && s->x >= scene->x && s->y >= scene->y &&
           s->x < scene->x + scene->width && s->y < scene->y + scene->height;
}

void save_init(void)
{
    unsigned slot;
    /* A 32 KiB FRAM uses the GBA's SRAM-compatible 8-bit save bus: volatile
       byte loads/stores only, no DMA or flash commands. Use conservative
       eight-cycle external-save timing without changing ROM waits. */
    REG16(0x04000204) = (uint16_t)((REG16(0x04000204) & ~3u) | 3u);
    (void)ct_save_migrate_legacy(FRAM, UINT32_MAX);
    available = 0;
    for (slot = 0; slot < CT_SAVE_SLOTS; slot++) {
        if (ct_save_probe(FRAM, slot, current + slot) && supported(current + slot)) {
            available |= 1u << slot;
        }
    }
    completion = (unsigned)ct_save_completion_probe(FRAM);
    status = CT_SAVE_NONE;
    revision++;
}

int save_available(unsigned slot)
{
    return slot < CT_SAVE_SLOTS && (available & (1u << slot));
}

unsigned save_valid_mask(void)
{
    return available;
}

unsigned save_active_slot(void)
{
    return active_slot;
}

/* C2/E75D gates New Game+ on cart-global $30:7FE2. C2/8D63 selector8
   commits that completion flag. No scene/chapter or ordinary file can set it. */
int save_new_game_plus_available(unsigned slot)
{
    return completion && save_available(slot);
}

int save_new_game_plus_unlocked(void)
{
    return (int)completion;
}

int save_mark_complete(void)
{
    if (!ct_save_completion_mark(FRAM, UINT32_MAX)) {
        return 0;
    }
    completion = 1;
    revision++;
    return 1;
}

void save_completion_offer(int due)
{
    completion_due = (uint8_t)due;
}
int save_completion_due(void)
{
    return completion_due;
}
int save_record_collection(unsigned slot, const uint8_t collection[256])
{
    if (!ct_save_collection_mark(FRAM, slot, collection, UINT32_MAX)) {
        return 0;
    }
    (void)ct_save_probe(FRAM, slot, current + slot);
    available |= 1u << slot;
    revision++;
    return 1;
}

const CtSaveSummary *save_summary(unsigned slot)
{
    return slot < CT_SAVE_SLOTS ? current + slot : 0;
}

unsigned save_status(void)
{
    return status;
}

unsigned save_revision(void)
{
    return revision;
}

void save_clear_status(void)
{
    status = CT_SAVE_NONE;
    revision++;
}

static CtSaveData world_data(WorldState *w)
{
    extras_collect_views(w->events.system, w->events.global[STORY_CHAPTER]);
    CtSaveData d;
    memset(&d, 0, sizeof(d));
    d.global = w->events.global;
    d.system = w->events.system + CT_SAVE_SYSTEM_OFFSET;
    d.names = w->events.names;
    d.world_system = w->events.system;
    d.explored = w->area_explored;
    d.summary.scene = w->scene ? w->scene->id : 0xffff;
    d.summary.x = w->player.x;
    d.summary.y = w->player.y;
    d.summary.facing = world_original_facing(w->player.facing);
    d.summary.selected_party = w->player.selected_party;
    d.summary.frames = w->player.frame;
    d.summary.movement_steps = w->player.movement_steps;
    d.summary.transitions = w->transitions;
    d.summary.visited = w->visited;
    d.summary.previous_scene = (uint16_t)(w->events.system[0x105] | w->events.system[0x106] << 8);
    d.summary.previous_x = w->events.system[0x107];
    d.summary.previous_y = w->events.system[0x108];
    d.summary.previous_facing = w->events.system[0x109];
    d.summary.plane = w->plane;
    d.summary.rng = w->events.system[0x1f8];
    d.summary.era = w->era;
    return d;
}

int save_world(WorldState *w, unsigned slot)
{
    CtSaveData data = world_data(w);
    EventVm *v = &w->events;
    unsigned save_point = v->special_active == 3 && v->special_arg == 0x40;
    unsigned arena_source_slot = CT_SAVE_SLOTS;
    if (slot >= CT_SAVE_SLOTS || !w->scene || w->scene->id == 271 || w->visit_room ||
        w->warp_active || w->frontier_scene || w->battle.phase ||
        (!save_point && v->player_locked) || v->dialogue_active ||
        (!save_point && v->special_active) || v->pending_transition || v->fault ||
        (v->system[0x117] & 1) || !v->system[0x11f] || w->world_stepping) {
        status = CT_SAVE_UNAVAILABLE;
        revision++;
        return 0;
    }
    if (w->scene->id == CT_ARENA_SCENE &&
        (v->system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_ENTRY] & CT_ARENA_TITLE_ORIGIN) &&
        save_available(active_slot)) {
        /* The title session's field scratch belongs to the Arena. Merge the
           stable state onto the committed story record. */
        arena_source_slot = active_slot;
    }
    if (!write_record(FRAM, slot, &data, UINT32_MAX, arena_source_slot)) {
        status = CT_SAVE_FAILED;
        revision++;
        return 0;
    }
    if (ct_save_probe(FRAM, slot, current + slot)) {
        available |= 1u << slot;
    }
    active_slot = slot;
    status = CT_SAVE_OK;
    revision++;
    return save_available(slot);
}

int save_enter_arena(WorldState *w, unsigned slot)
{
    enum { FIELD_TILE = 16, FOOT_CENTER = 8, FOOT_BOTTOM = 16 };

    CtSaveSummary summary;
    if (!ct_save_probe(FRAM, slot, &summary) || !supported(&summary)) {
        return 0;
    }
    world_init(w);
    CtSaveData data = world_data(w);
    if (!ct_save_read(FRAM, slot, &data)) {
        return 0;
    }
    EventVm *vm = &w->events;
    arena_visit_era(vm->system, summary.era);
    vm->system[CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_ENTRY] = CT_ARENA_TITLE_ORIGIN;
    vm->system[0x1F8] = summary.rng;
    w->audio_count = 0;
    if (!world_resume(w, CT_ARENA_SCENE, CT_ARENA_ARRIVAL_X * FIELD_TILE + FOOT_CENTER,
                      CT_ARENA_ARRIVAL_Y * FIELD_TILE + FOOT_BOTTOM, CT_ARENA_ARRIVAL_FACING)) {
        return 0;
    }
    w->player.frame = vm->frame = summary.frames;
    event_arena_migrate_equipment(vm);
    current[slot] = summary;
    available |= 1u << slot;
    active_slot = slot;
    save_clear_status();
    return 1;
}

int save_continue(WorldState *w, unsigned slot)
{
    CtSaveData data;
    CtSaveSummary summary;
    /* Validate the exact current record before touching live game state. */
    if (!ct_save_probe(FRAM, slot, &summary)) {
        return 0;
    }
    if (!supported(&summary)) {
        return 0;
    }
    world_init(w);
    data = world_data(w);
    if (!ct_save_read(FRAM, slot, &data)) {
        return 0;
    }
    dream_progress_restore_portals(w->events.global, w->events.system);
    summary = data.summary;
    w->audio_count = 0;
    arena_visit_era(w->events.system, summary.era);
    /* event_enter derives its previous-location page from these values.
       Preserve that entry context for original-script arrival branches. */
    w->events.scene = summary.previous_scene;
    w->events.system[0x102] = summary.previous_x;
    w->events.system[0x103] = summary.previous_y;
    w->events.system[0x104] = summary.previous_facing;
    w->events.system[0x1f8] = summary.rng;
    w->era = summary.era;
    if (!world_resume(w, summary.scene, summary.x, summary.y, summary.facing) ||
        !world_refuge_loaded(w)) {
        return 0;
    }
    event_arena_migrate_equipment(&w->events);
    /* Records written before op D0 set the bit lack it for reserve members. */
    event_roster_mark_recruited(&w->events);
    if (summary.plane) {
        w->plane = summary.plane;
    }
    w->player.frame = summary.frames;
    w->events.frame = summary.frames;
    w->player.movement_steps = summary.movement_steps;
    w->player.selected_party = summary.selected_party;
    w->transitions = summary.transitions;
    w->visited = summary.visited;
    w->menu = 0;
    w->player.mode = GAME_MODE_FIELD;
    current[slot] = summary;
    available |= 1u << slot;
    active_slot = slot;
    save_clear_status();
    return 1;
}

static void plus_equipment(EventVm *v, unsigned pc, unsigned offset)
{
    uint8_t *sheet = v->system + SAVED_SHEETS + pc * 80;
    unsigned old = sheet[offset], item = ct_battle_pc_sheets[pc][offset], slot;
    /* FF:FB47 calls C2/8D8F with the original template's equipment, in
       weapon/accessory/armor/helmet order. The old piece goes into the bag
       before the template piece is taken, even when both IDs are equal. */
    if (old && old != 0x5a && old != 0x7b && old != 0x94) {
        slot = event_inventory_slot(v, old);
        if (slot == 256) {
            for (slot = 0; slot < 256 && v->system[SAVED_ITEM_IDS + slot]; slot++)
                ;
            if (slot < 256) {
                v->system[SAVED_ITEM_IDS + slot] = (uint8_t)old;
                v->system[SAVED_ITEM_COUNTS + slot] = 0;
            }
        }
        if (slot < 256 && v->system[SAVED_ITEM_COUNTS + slot] < 99) {
            ++v->system[SAVED_ITEM_COUNTS + slot];
        }
    }
    sheet[offset] = (uint8_t)item;
    slot = event_inventory_slot(v, item);
    if (slot < 256 && !--v->system[SAVED_ITEM_COUNTS + slot]) {
        v->system[SAVED_ITEM_IDS + slot] = 0;
    }
}

int save_new_game_plus(WorldState *w, unsigned slot)
{
    int bank;
    const volatile uint8_t *p;
    unsigned i, pc;
    CtSaveSummary summary;
    EventVm *v = &w->events;
    /* Validate before clearing the live world. This uses the committed
       marker and file, rather than a cached menu bit or the story chapter. */
    if (!ct_save_completion_probe(FRAM) || (bank = latest(FRAM, slot)) < 0) {
        return 0;
    }
    summary_read(FRAM + bank, &summary);
    if (!supported(&summary)) {
        return 0;
    }
    world_init(w);
    p = FRAM + bank + CT_SAVE_HEADER_BYTES + CT_SAVE_META_BYTES;
    v->global[STORY_MAGIC_TAUGHT] = p[0x1e0];
    p += CT_SAVE_GLOBAL_BYTES;
    for (i = 0; i < CT_SAVE_NAME_BYTES; i++) {
        ((uint8_t *)v->names)[i] = p[i];
    }
    p += CT_SAVE_NAME_BYTES;
    /* FF:FBC1's first record selects only $2400..297F: inventory, all
       character sheets and tech progress. Roster, story, config, location,
       elapsed time and other playthrough state retain New Game defaults. */
    for (i = 0; i < 0x580; i++) {
        v->system[SAVED_ITEM_IDS + i] = p[0x400 + i];
    }
    /* Port-owned discovery, movie/gallery/atlas and Music Box carryover. */
    for (i = 0; i < 256; i++) {
        v->system[0x2F00 + i] = p[0xF00 + i];
    }
    dream_progress_story_reset(v->system);
    /* ARM9:02029D68 opens all three portals for the new story file. */
    v->global[CT_DREAM_PORTAL_OFFSET] = CT_DREAM_PORTAL_ALL;
    for (i = 0; i < 3; i++) {
        v->system[SAVED_GOLD + i] = p[0xc53 + i];
    }
    for (pc = 7; pc--;) {
        uint8_t *sheet = v->system + SAVED_SHEETS + pc * 80;
        unsigned hp;
        if (pc != 5) {
            plus_equipment(v, pc, 0x29); /* Ayla retains her evolved fist. */
        }
        plus_equipment(v, pc, 0x2a);
        plus_equipment(v, pc, 0x28);
        plus_equipment(v, pc, 0x27);
        field_menu_recalculate(v, pc);
        hp = field_menu_max_hp(sheet);
        sheet[3] = (uint8_t)hp;
        sheet[4] = (uint8_t)(hp >> 8);
        sheet[7] = sheet[9]; /* C2/8D45 writes the low MP byte only. */
    }
    /* FF:FBA0 removes the original key-item flag, not an approximate ID
       range. The original scan visits only the first $F2 bag slots. */
    for (i = 0; i < 0xf2; i++) {
        if (event_items[v->system[SAVED_ITEM_IDS + i]].flags & 0x10) {
            v->system[SAVED_ITEM_IDS + i] = v->system[SAVED_ITEM_COUNTS + i] = 0;
        }
    }
    for (i = 0; i < 256; ++i) {
        enum { EQUIPMENT_CLASSES = 4 };

        const CtSanctumItem *added = sanctum_item(v->system[SAVED_ITEM_IDS + i]);
        if (added && added->common.item_class >= EQUIPMENT_CLASSES) {
            v->system[SAVED_ITEM_IDS + i] = v->system[SAVED_ITEM_COUNTS + i] = 0;
        }
    }
    v->global[STORY_SAVE_POINT] = STORY_SAVE_POINT_NEW_GAME_PLUS;
    w->audio_count = 0;
    current[slot] = summary;
    available |= 1u << slot;
    active_slot = slot;
    status = CT_SAVE_NONE;
    revision++;
    return 1;
}
