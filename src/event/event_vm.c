/* Original field-bytecode interpreter for the GBA host.
 * Semantics checked against the supplied SNES ROM and retained REA evidence;
 * pinned Belthasar codecs and C sources serve as readable references.
 * Original bytes, function tables, dialogue and RNG are extracted at build time.
 * Unknown instructions fault with object and original PC; there is no skip arm.
 * Rendering/audio effects are emitted explicitly to the host's effect queue.
 */
/* Per-frame game logic: -O2 here, as GBA engines build theirs; the rest of
   the cartridge stays -Os to keep IWRAM within budget. */
/* ARM7 Thumb interworking returns use a caller-saved low register. GCC14's
   interprocedural register allocation can keep4E's destination in r1 across
   memory(), although its pop/bx return overwrites r1. Preserve ABI clobbers. */
#pragma GCC optimize("O2", "no-ipa-ra")
#include "event_vm.h"
#include "byte_access.h"
#include "extras_viewer_assets.h"
#include "field_caption.h"
#include "field_animation.h"
#include "game.h"
#include "name_letters.h"
#include "opening_animation.h"
#include "opening_scene_index.h"
#include "palette_rows.h"
#include "actor_collision.h"
#include "field_menu.h"
#include "save.h"
#include "platform.h"
#include "palette_effect.h"
#include "shop_assets.h"
#include "shop.h"
#include "settings.h"
#include "dream_routes.h"
#include "dream_vm.h"
#include "dream_battle.h"
#include "dream_text.h"
#include "dialogue_control.h"
#include "dream_sprite_assets.h"
#include "dream_progress.h"
#include "sanctum.h"
#include "arena.h"
#include "source_divergence.h"
#include <string.h>

#define GLB     0x7F0000u
#define LOC     0x7F0200u
#define SYS     0x7E0000u
#define INVALID 0xFFFFu

static const uint8_t lengths[256] = {
    1, 1, 3, 3, 3, 3, 3, 3, 1, 1, 2, 2, 2, 2, 2, 1, 2, 2, 5, 6, 5, 5, 5,  1, 3, 2, 3, 1, 3,
    1, 2, 2, 2, 4, 4, 3, 3, 2, 2, 3, 3, 2, 1, 1, 3, 2, 1, 3, 2, 2, 1, 2,  2, 2, 2, 2, 2, 2,
    3, 2, 2, 3, 3, 2, 2, 2, 2, 2, 2, 3, 3, 2, 5, 5, 5, 6, 5, 5, 1, 3, 4,  3, 3, 4, 4, 2, 4,
    1, 4, 4, 2, 3, 1, 3, 3, 3, 4, 3, 1, 3, 3, 3, 3, 3, 1, 3, 1, 3, 1, 1,  5, 3, 3, 2, 2, 2,
    3, 2, 2, 2, 3, 1, 4, 5, 2, 2, 1, 2, 2, 2, 2, 3, 2, 1, 1, 2, 1, 2, 2,  3, 3, 5, 2, 2, 1,
    1, 3, 1, 2, 2, 3, 3, 3, 3, 4, 1, 3, 3, 2, 2, 3, 3, 1, 1, 1, 1, 2, 2,  2, 2, 2, 2, 2, 2,
    1, 1, 1, 1, 1, 1, 1, 2, 2, 3, 4, 1, 1, 2, 1, 1, 1, 1, 3, 2, 2, 3, 3,  2, 1, 2, 2, 3, 2,
    2, 4, 3, 3, 3, 2, 2, 3, 2, 2, 3, 2, 3, 3, 7, 1, 1, 5, 5, 5, 5, 5, 5,  5, 2, 8, 8, 5, 3,
    2, 1, 2, 3, 4, 1, 1, 1, 2, 1, 1, 1, 2, 1, 1, 1, 1, 1, 1, 1, 1, 2, 18, 1};

static void zero(void *p, unsigned n)
{
    if (n >= 128 && !(((uintptr_t)p | n) & 3)) {
        platform_fill32(0, p, n / 4);
    } else {
        memset(p, 0, n);
    }
}

/* C0/3AB7,3AF1,3B1B: preserve the complete arrival byte. Bit7 hands
   control to an original world cutscene; bits2/3 are half-tile offsets. */
static unsigned arrival_flags(unsigned high)
{
    return ((high >> 1) & 15) | (high & 0x80);
}

static void destination(EventVm *v, unsigned scene, unsigned x, unsigned y, unsigned flags)
{
    unsigned world = scene >= 0x1f0 && scene < 0x200, scale = world ? 8 : 16;
    v->transition_scene = (uint16_t)scene;
    v->transition_facing = (uint8_t)flags;
    v->transition_x = (int16_t)(x * scale + (world ? 0 : 8) - ((flags & 4) ? 8 : 0));
    v->transition_y = (int16_t)(y * scale + (world ? 0 : 16) - ((flags & 8) ? 8 : 0));
}

/* C0:6B29/6B54 index the full operand. Crossing $00FFFF reads the
   next bank's low WRAM mirror rather than the next ROM bank. */
static unsigned bit_mask(const EventVm *v, unsigned index)
{
    return index < EVENT_BIT_MASK_ROM_BYTES ? event_bit_masks[index]
                                            : v->system[index - EVENT_BIT_MASK_ROM_BYTES];
}

static unsigned abs_i(int x)
{
    return x < 0 ? (unsigned)-x : (unsigned)x;
}

/* Face and shoulder bits of the source pad bytes $00F0/$00F2. */
enum {
    FIELD_PAD_A = 0x80,
    FIELD_PAD_X = 0x40,
    FIELD_PAD_L = 0x20,
    FIELD_PAD_R = 0x10,
    FIELD_PAD_B = 0x08,
    FIELD_PAD_Y = 0x04
};

static unsigned pad_buttons(unsigned keys)
{
    return ((keys & 1) ? FIELD_PAD_A : 0) | ((keys & 2) ? FIELD_PAD_B : 0) |
           ((keys & EVENT_KEY_X) ? FIELD_PAD_X : 0) | ((keys & EVENT_KEY_Y) ? FIELD_PAD_Y : 0) |
           ((keys & 0x200) ? FIELD_PAD_L : 0) | ((keys & 0x100) ? FIELD_PAD_R : 0);
}

/* The first faulting instruction is the cause; later instructions only
   notice it. A memory fault (2) is attributed to the instruction that made
   the access when that instruction ends. */
static void fail(EventVm *v, unsigned actor, unsigned pc, unsigned op)
{
    if (v->fault == 1) {
        return;
    }
    v->fault = 1;
    v->fault_actor = (uint8_t)actor;
    v->fault_pc = (uint16_t)pc;
    v->fault_opcode = (uint8_t)op;
    v->player_locked = 1;
}

/* An access outside every mapped original region. */
static void memory_fault(EventVm *v)
{
    if (!v->fault) {
        v->fault = 2;
    }
}

static uint32_t canonical_address(uint32_t address)
{
    unsigned bank = address >> 16;

    if ((bank < 0x40 || (bank >= 0x80 && bank < 0xC0)) && (address & 65535) < 0x2000) {
        return SYS + (address & 65535);
    }
    return address;
}

static __attribute__((optimize("O2"))) uint8_t *memory(EventVm *v, uint32_t p)
{
    p = canonical_address(p);
    const EventMemoryRegion *end = event_memory_regions + event_memory_region_count;
    for (const EventMemoryRegion *r = event_memory_regions; r < end; r++) {
        if (p - r->address >= r->size) {
            continue;
        }
        if (r->storage == EVENT_MEMORY_ACTOR_RESULT) {
            unsigned offset = p - r->address;
            EventActor *actor = v->actors + offset / 2;
            return offset & 1 ? &actor->result_high : &actor->result;
        }
        uint8_t *base = r->storage == EVENT_MEMORY_SYSTEM   ? v->system
                        : r->storage == EVENT_MEMORY_GLOBAL ? v->global
                        : r->storage == EVENT_MEMORY_LOCAL  ? v->local
                                                            : v->screen_channels;
        return base + r->offset + p - r->address;
    }
    return 0;
}

static unsigned read8(EventVm *v, uint32_t p)
{
    uint8_t *b = memory(v, p);
    if (b) {
        return *b;
    }
    unsigned bank = p >> 16, low = p & 65535;
    if ((bank < 0x40 || (bank >= 0x80 && bank < 0xc0)) && (low == 0x2140 || low == 0x2142)) {
        return v->audio_ports[(low - 0x2140) / 2];
    }
    memory_fault(v);
    return 0;
}

static unsigned read16(EventVm *v, uint32_t p)
{
    if (p >= SYS && p < SYS + 0x2fff) {
        const uint8_t *b = v->system + p - SYS;
        return load16(b);
    }
    return read8(v, p) | (read8(v, p + 1) << 8);
}

static void write8(EventVm *v, uint32_t p, unsigned n)
{
    uint8_t *b = memory(v, p);
    if (b) {
        *b = (uint8_t)n;
    } else {
        memory_fault(v);
    }
}

static void write16(EventVm *v, uint32_t p, unsigned n)
{
    if (p >= SYS && p < SYS + 0x2fff) {
        uint8_t *b = v->system + p - SYS;
        b[0] = (uint8_t)n;
        b[1] = (uint8_t)(n >> 8);
        return;
    }
    write8(v, p, n);
    write8(v, p + 1, n >> 8);
}

static int compare(unsigned a, unsigned b, unsigned c)
{
    switch (c & 7) {
    case 0:
        return a == b;
    case 1:
        return a != b;
    case 2:
        return a > b;
    case 3:
        return a < b;
    case 4:
        return a >= b;
    case 5:
        return a <= b;
    case 6:
        return (a & b) != 0;
    default:
        return (a | b) != 0;
    }
}

static unsigned oplen(const uint8_t *b, unsigned p)
{
    unsigned op = b[p], a = b[p + 1];
    if (op == 0x4E) {
        return 4 + load16(b + p + 4);
    }
    if (op == 0x2E) {
        return ((a & 0xf0) == 0x40 || (a & 0xf0) == 0x50) ? 6
               : (a & 0xf0) == 0x80                       ? 3 + load16(b + p + 3)
                                                          : 2;
    }
    if (op == 0x88) {
        return a == 0                     ? 2
               : (a == 0x20 || a == 0x30) ? 4
               : (a >= 0x40 && a < 0x60)  ? 5
               : (a >= 0x80 && a < 0x90)  ? 2 + load16(b + p + 2)
                                          : 2;
    }
    if (op == 0xF1) {
        return a ? 3 : 2;
    }
    if (op == 0xFF) {
        return (a == 0x90 || a == 0x97) ? 5 : 2;
    }
    return lengths[op];
}

static void effect(EventVm *v, unsigned actor, unsigned op, const uint8_t *b, unsigned n)
{
    unsigned i;
    if (v->effect_count == 32) {
        fail(v, 0, 0, op);
        return;
    }
    v->effect_kind = (uint8_t)op;
    v->effect_serial++;
    v->effects[v->effect_count].opcode = (uint8_t)op;
    v->effects[v->effect_count].actor = (uint8_t)actor;
    v->effects[v->effect_count].source = b;
    v->effects[v->effect_count].length = (uint16_t)n;
    v->effects[v->effect_count].source_pc = (uint16_t)(b - v->program->body - 1);
    for (i = 0; i < 8; i++) {
        v->effects[v->effect_count].args[i] = v->effect_args[i] = i < n ? b[i] : 0;
    }
    v->effect_count++;
}

static void position_fixed(EventVm *v, unsigned o, int32_t x, int32_t y)
{
    EventActor *a = v->actors + o;
    a->fixed_x = x;
    a->fixed_y = y;
    a->x = (int16_t)(x >> 4);
    a->y = (int16_t)((y + 1) >> 4);
    a->positioned = 1;
    write16(v, SYS + 0x1800 + o * 2, (unsigned)x);
    write16(v, SYS + 0x1880 + o * 2, (unsigned)y);
}

static void position(EventVm *v, unsigned o, int x, int y)
{
    position_fixed(v, o, (int32_t)x * 16, (int32_t)y * 16 - 1);
}

void event_place_object(EventVm *v, unsigned object, int x, int y)
{
    if (object < v->actor_count) {
        position(v, object, x, y);
    }
}

static void face(EventVm *v, unsigned o, unsigned f)
{
    if (o >= v->actor_count) {
        return;
    }
    v->actors[o].facing = (uint8_t)(f & 3);
    v->system[0x1600 + o * 2] = (uint8_t)f;
}

/* C0:554D..5556 restarts the facing timer before ending the script visit. */
static void script_face(EventVm *v, unsigned object, unsigned facing)
{
    if (object >= v->actor_count) {
        return;
    }
    face(v, object, facing);
    v->actors[object].animation_tick = 0;
    v->system[0x1601 + object * 2] = 0;
}

/* C0:3AB7 and 3B9E arm the same field-main-loop fade and retain the opcode. */
static void faded_destination(EventVm *v, unsigned x, unsigned y)
{
    write16(v, SYS + 0x112, v->transition_scene);
    v->system[0x114] = (uint8_t)x;
    v->system[0x115] = (uint8_t)y;
    v->system[0x116] = v->transition_facing;
    v->system[0x117] |= 0x80;
    v->system[0x119] = 15;
    v->pending_transition = EVENT_TRANSITION_FADE;
}

static unsigned angle(int dx, int dy)
{
    unsigned base, x, y, shift, index;
    if (dy >= 0) {
        if (dx >= 0) {
            base = 0;
            x = (unsigned)dx;
            y = (unsigned)dy;
        } else {
            base = 0x40;
            x = (unsigned)dy;
            y = (unsigned)-dx;
        }
    } else if (dx < 0) {
        base = 0x80;
        x = (unsigned)-dx;
        y = (unsigned)-dy;
    } else {
        base = 0xC0;
        x = (unsigned)-dy;
        y = (unsigned)dx;
    }
    while ((x | y) > 127) {
        x >>= 1;
        y >>= 1;
    }
    shift = ((x | y) & 0x40) ? 2 : ((x | y) & 0x20) ? 1 : 0;
    index = (((y >> shift) & 31) << 5) | ((x >> shift) & 31);
    return (base + event_mover_table[index]) & 255;
}

static int component(unsigned speed, unsigned heading)
{
    unsigned i = heading & 255, t = event_mover_table[0x500 + i],
             magnitude = i >= 128 ? (-t) & 255 : t;
    int value = (int)((speed * magnitude) >> 8);
    return i >= 128 ? -value : value;
}

static void velocity(EventVm *v, unsigned o, unsigned heading, int set_facing)
{
    EventActor *a = v->actors + o;
    unsigned facing_heading = heading;
    a->velocity_x = (int16_t)component(a->move_speed, heading + 0x40);
    a->velocity_y = (int16_t)component(a->move_speed, heading);
    /* C0/ADA1..AF2D: 0D's bit0 arms the mover property check. The first
       blocked foot chooses ONE heading from the original FE00 table; a
       blocked retry publishes zero velocity. Jump 7A uses AC69 instead. */
    if ((a->velocity_x || a->velocity_y) && (v->system[0x1c80 + o * 2] & 1) && v->mover_blocked &&
        v->mover_blocked(v->mover_context, a->fixed_x + a->velocity_x,
                         a->fixed_y + a->velocity_y)) {
        heading = event_random_table[++v->system[0x1f8]];
        a->velocity_x = (int16_t)component(a->move_speed, heading + 0x40);
        a->velocity_y = (int16_t)component(a->move_speed, heading);
        if ((a->velocity_x || a->velocity_y) &&
            v->mover_blocked(v->mover_context, a->fixed_x + a->velocity_x,
                             a->fixed_y + a->velocity_y)) {
            a->velocity_x = a->velocity_y = 0;
        }
    }
    /* C0:AD61/AD73 skip the priority writer only when both components are
       zero. AD85..ADD2 samples the tentative foot before storing velocity;
       the later burst integrator does not resample on tile crossings. */
    if ((a->velocity_x || a->velocity_y) && v->priority_commit) {
        v->priority_commit(v->priority_context, o, EVENT_PRIORITY_VELOCITY);
    }
    if (set_facing) {
        face(v, o, event_mover_table[0x400 + (facing_heading & 255)]);
    }
}

static int face_target(EventVm *v, unsigned object, unsigned target)
{
    if (target >= v->actor_count || (v->system[0x1100 + target * 2] & 0x80)) {
        return 0;
    }
    int dx = v->actors[target].x - v->actors[object].x;
    int dy = v->actors[target].y - v->actors[object].y;
    script_face(v, object, event_mover_table[0x400 + angle(dx, dy)]);
    return 1;
}

static unsigned slot(EventVm *v, unsigned s)
{
    return s < 6 ? v->party_actors[s / 2] : 0x80;
}

/* C0/6655 and5429 share this asymmetric, byte-wrapping camera box. */
static int inside_camera(const EventVm *v, unsigned o)
{
    unsigned dx = (v->system[0x1801 + o * 2] - (v->system[0x1d0a] >> 1)) & 255;
    unsigned dy = (v->system[0x1881 + o * 2] - (v->system[0x1d0e] >> 1)) & 255;
    return dx >= 2 && dx <= 13 && dy >= 2 && dy <= 12;
}

static int adjacent_tile(unsigned a, unsigned b)
{
    return a == b || ((a + 1) & 255) == b || ((a - 1) & 255) == b;
}

static int party_has(EventVm *v, unsigned id, unsigned count)
{
    unsigned i;
    for (i = 0; i < count; i++) {
        if (v->system[SAVED_PARTY + i] == id) {
            return 1;
        }
    }
    return 0;
}

enum { ROSTER_ACTIVE = 3, ROSTER_SLOTS = 9, ROSTER_EMPTY = 0x80, ROSTER_RECRUITED = 0x29AF };

/* $018D: the object that last loaded each character (C0:41E4..4268), and
   $0197: the objects bound to the three party seats. Both hold object * 2. */
enum { CHARACTER_OBJECTS = 0x18D, SEAT_OBJECTS = 0x197, CHARACTER_COUNT = 7, OBJECT_NONE = 0x80 };

/* C2:8CBA: insert a member at the front of the reserve ($2983), shifting
   the reserve right until an empty entry absorbs the shift. */
static void roster_insert_reserve(EventVm *v, unsigned member)
{
    unsigned i, carry = member;
    for (i = ROSTER_ACTIVE; i < ROSTER_SLOTS; i++) {
        unsigned old = v->system[SAVED_PARTY + i];
        v->system[SAVED_PARTY + i] = (uint8_t)carry;
        if (old & ROSTER_EMPTY) {
            return;
        }
        carry = old;
    }
}

/* C2:8C93 stores a member in an empty entry and sets the recruited bit
   (mask FF:F9BB). The bit outlives a removal; C1:F9EB reads it for the
   experience of members outside the battle. */
static void roster_recruit(EventVm *v, unsigned slot, unsigned member)
{
    enum { CHARACTERS = 7, FIRST_CHARACTER = 0x80 };

    v->system[SAVED_PARTY + slot] = (uint8_t)member;
    if (member < CHARACTERS) {
        v->system[ROSTER_RECRUITED] |= (uint8_t)(FIRST_CHARACTER >> member);
    }
}

void event_roster_mark_recruited(EventVm *v)
{
    for (unsigned slot = 0; slot < ROSTER_SLOTS; ++slot) {
        roster_recruit(v, slot, v->system[SAVED_PARTY + slot]);
    }
}

/* D0 -> C2:8CE5 (C2:8C36 mode 4): a member who is nowhere in the roster takes
   the first empty reserve entry. Magus joins only this way (scene 428). */
static void roster_add_reserve(EventVm *v, unsigned member)
{
    if (party_has(v, member, ROSTER_SLOTS)) {
        return;
    }
    for (unsigned slot = ROSTER_ACTIVE; slot < ROSTER_SLOTS; ++slot) {
        if (v->system[SAVED_PARTY + slot] & ROSTER_EMPTY) {
            roster_recruit(v, slot, member);
            return;
        }
    }
}

/* D3 -> C2:8C79 (C2:8C36 mode 1): any roster entry for the member is
   cleared (C2:8CF7), then the member takes the first empty active slot and
   is marked recruited ($29AF, mask FF:F9BB). With a full party the member
   replaces the third slot and the displaced member heads the reserve: the
   Grandleon forge (scene 41) adds Robo to Crono, Lucca and Marle this way. */
static void roster_add_active(EventVm *v, unsigned member)
{
    unsigned i;
    for (i = 0; i < ROSTER_SLOTS; i++) {
        if (v->system[SAVED_PARTY + i] == member) {
            v->system[SAVED_PARTY + i] |= ROSTER_EMPTY;
            break;
        }
    }
    for (i = 0; i < ROSTER_ACTIVE; i++) {
        if (v->system[SAVED_PARTY + i] & ROSTER_EMPTY) {
            roster_recruit(v, i, member);
            return;
        }
    }
    {
        unsigned displaced = v->system[SAVED_PARTY + ROSTER_ACTIVE - 1];
        v->system[SAVED_PARTY + ROSTER_ACTIVE - 1] = (uint8_t)member;
        roster_insert_reserve(v, displaced);
    }
}

/* C0:392F-394B: the object that already loaded the joining character takes
   the second seat, or the third when the second is held. Nothing else about
   the object changes until a script loads it again. */
static void party_bind_joined(EventVm *v, unsigned member)
{
    unsigned object;
    unsigned seat;

    if (member >= CHARACTER_COUNT) {
        return;
    }
    object = v->system[CHARACTER_OBJECTS + member];
    if (object & OBJECT_NONE) {
        return;
    }
    seat = v->system[SEAT_OBJECTS + 2] & OBJECT_NONE ? 1 : 2;
    v->system[SEAT_OBJECTS + seat * 2] = (uint8_t)object;
    v->party_actors[seat] = (uint8_t)(object / 2);
}

/* C0:67D7's literal writes can address another actor's facing or retained
   action without calling the facing/animation opcodes or resetting a timer. */
static void actor_write_mark(EventVm *v, uint32_t address, unsigned bytes)
{
    enum {
        FACING_PAGE = 0x1600,
        ACTION_PAGE = 0x1680,
        ACTION_END = 0x1700,
        ACTOR_PAGE_MASK = 0x7F,
        FINITE_ACTION = 2,
        HELD_ASSEMBLY = 3,
        AUTOMATIC_ACTION = 0xFF
    };

    uint32_t first = canonical_address(address);
    uint32_t end = first + bytes;

    if (first >= SYS + ACTION_END || end <= SYS + FACING_PAGE) {
        return;
    }
    if (first < SYS + FACING_PAGE) {
        first = SYS + FACING_PAGE;
    }
    if (end > SYS + ACTION_END) {
        end = SYS + ACTION_END;
    }
    for (first = (first + 1) & ~1u; first < end; first += 2) {
        unsigned offset = first - SYS;
        unsigned object = (offset & ACTOR_PAGE_MASK) / 2;
        unsigned value = v->system[offset];
        EventActor *actor = v->actors + object;

        if (object >= v->actor_count) {
            continue;
        }
        if (offset < ACTION_PAGE) {
            actor->facing = (uint8_t)(value & 3);
        } else if (actor->animation_mode == HELD_ASSEMBLY) {
            actor->animation_saved = (uint8_t)value;
        } else if (actor->animation_mode == FINITE_ACTION) {
            EventThread *thread = v->threads + object;

            thread->animation_base_mode = (uint8_t)(value != AUTOMATIC_ACTION);
            thread->animation_base = (uint8_t)(value == AUTOMATIC_ACTION ? 0 : value);
        } else {
            actor->animation = (uint8_t)(value == AUTOMATIC_ACTION ? 0 : value);
        }
    }
}

#include "event_palette.inc"

static void load_sprite(EventVm *v, unsigned o, unsigned sprite, int pc)
{
    EventActor *a = v->actors + o;
    unsigned i;
    a->sprite = (uint16_t)sprite;
    a->defined = 1;
    a->solid = 1;
    a->dead = 0;
    v->system[0x1b01 + o * 2] = 1;
    if (pc) {
        a->cadence = 1;
        v->system[0x1100 + o * 2] = 0x80;
        v->system[CHARACTER_OBJECTS + sprite] = (uint8_t)(o * 2);
        for (i = 0; i < 3; i++) {
            if (v->system[SAVED_PARTY + i] == sprite) {
                v->party_actors[i] = (uint8_t)o;
                v->system[0x0197 + i * 2] = (uint8_t)(o * 2);
                v->system[0x1100 + o * 2] = (uint8_t)i;
                v->system[0x1c80 + o * 2] =
                    0; /* C0/42A1,4315,43C8: scripted party motion is free. */
                a->visible = 1;
                if (!i) {
                    v->player_actor = (uint8_t)o;
                    position(v, o, v->arrival_x, v->arrival_y);
                    face(v, o, v->system[0x104] & 3);
                } else if (!a->positioned) {
                    position(v, o,
                             v->player_actor < v->actor_count ? v->actors[v->player_actor].x
                                                              : v->arrival_x,
                             v->player_actor < v->actor_count ? v->actors[v->player_actor].y
                                                              : v->arrival_y);
                }
                break;
            }
        }
        if (i == 3) {
            a->dead = 1;
        }
        assign_palette(v, o, i < 3 ? i + 1 : 4);
    } else {
        v->system[0x1100 + o * 2] = 3;
        face(v, o, 1);
        assign_palette(v, o, 0);
    }
}

enum { PARTY_STATE_NPC = 3, PARTY_STATE_REMOVED = 0x80, PARTY_PC_CADENCE = 1, PARTY_NONE = 0x80 };
#ifdef CTA_DEVELOPER_MENU
void event_battle_lab_actor(EventVm *vm, unsigned object, unsigned sprite, int pc, int x, int y)
{
    load_sprite(vm, object, sprite, pc);
    position(vm, object, x, y);
    vm->actors[object].visible = 1;
    if (!pc) {
        vm->system[0x1100 + object * 2] = 5;
    }
}
#endif

/* The object that becomes a party member after an exchange: a PC-loaded
   object (slot state 0-2 or $80) first, else the first object that shows
   the character as an NPC (state 3). Ayla joins this way in Ioka (scene
   275): D4/D3 leave Marle and Ayla as NPC objects, and on the SNES the
   C8 00 exchange binds Ayla's object 6 and Marle's object 2 (oracle,
   $197 = 02 0C 04), leaving her later copy, object 15, unchanged. */
static unsigned party_member_object(const EventVm *v, unsigned member)
{
    unsigned o, fallback = PARTY_NONE;
    for (o = 0; o < v->actor_count; o++) {
        unsigned state = v->system[0x1100 + o * 2];
        if (!v->actors[o].defined || v->actors[o].sprite != member) {
            continue;
        }
        if (state < PARTY_STATE_NPC || state == PARTY_STATE_REMOVED) {
            return o;
        }
        if (state == PARTY_STATE_NPC && fallback == PARTY_NONE) {
            fallback = o;
        }
    }
    return fallback;
}

/* A PC object outside the new party leaves the field ($1100 = $80): a former
   member, or a member D4 turned into an NPC that still moves at the PC
   cadence (Lucca's object 3 in Ioka). NPC copies at their own cadence stay. */
static int party_object_retires(const EventVm *v, unsigned o, const unsigned members[3])
{
    unsigned state = v->system[0x1100 + o * 2];
    if (!v->actors[o].defined || v->actors[o].sprite >= 7) {
        return 0;
    }
    if (o == members[0] || o == members[1] || o == members[2]) {
        return 0;
    }
    return state < PARTY_STATE_NPC ||
           (state == PARTY_STATE_NPC && v->actors[o].cadence == PARTY_PC_CADENCE);
}

static int overworld_scene(unsigned scene)
{
    enum { OVERWORLD_FIRST = 0x1F0, OVERWORLD_END = 0x200 };

    return scene >= OVERWORLD_FIRST && scene < OVERWORLD_END;
}

int event_party_rebind(EventVm *v)
{
    unsigned i, o, actors[3] = {PARTY_NONE, PARTY_NONE, PARTY_NONE};
    int x = v->arrival_x, y = v->arrival_y;
    unsigned facing = v->system[0x104] & 3;
    if (v->player_actor < v->actor_count) {
        const EventActor *a = v->actors + v->player_actor;
        x = a->x;
        y = a->y;
        facing = a->facing;
    }
    /* C2:2605 opens the exchange on the overworld too, whose engine reads the
       leader from the roster (world_ambient_party_update). */
    if (overworld_scene(v->scene)) {
        return 1;
    }
    /* Resolve every member before modifying bindings. Event threads belong
       to their source objects and survive an exchange unchanged. */
    for (i = 0; i < 3; i++) {
        if (v->system[SAVED_PARTY + i] < 7) {
            actors[i] = party_member_object(v, v->system[SAVED_PARTY + i]);
            if (actors[i] == PARTY_NONE) {
                return 0;
            }
        }
    }
    if (actors[0] == PARTY_NONE) {
        return 0;
    }
    for (o = 0; o < v->actor_count; o++) {
        if (party_object_retires(v, o, actors)) {
            v->system[0x1100 + o * 2] = PARTY_STATE_REMOVED;
            v->actors[o].dead = 1;
            v->actors[o].visible = 0;
        }
    }
    for (i = 0; i < 3; i++) {
        o = actors[i];
        v->party_actors[i] = (uint8_t)o;
        v->system[0x197 + i * 2] = (uint8_t)(o < PARTY_NONE ? o * 2 : PARTY_NONE);
        if (o >= v->actor_count) {
            continue;
        }
        /* The menu clears the velocity trail for every seat. A follower
           left at its old position would retain that offset on every step. */
        position(v, o, x, y);
        face(v, o, facing);
        v->system[0x1100 + o * 2] = (uint8_t)i;
        v->system[0x1c80 + o * 2] = 0;
        v->actors[o].dead = 0;
        v->actors[o].visible = 1;
        v->actors[o].cadence = PARTY_PC_CADENCE;
        assign_palette(v, o, i + 1);
    }
    v->player_actor = (uint8_t)actors[0];
    ++v->party_clear_serial;
    return 1;
}

const EventProgram *event_find_program(uint16_t scene)
{
    unsigned i;
    for (i = 0; i < event_program_count; i++) {
        if (event_programs[i].scene == scene) {
            return event_programs + i;
        }
    }
    return dream_event_program(scene);
}

#include "event_text.inc"
#include "event_items.inc"

/* C0/5FA2: a removed object runs no more code and refuses calls. */
static void retire_object(EventVm *v, unsigned object)
{
    v->actors[object].dead = 1;
    v->actors[object].visible = 0;
    v->system[0x1100 + object * 2] = 0x80;
    v->system[0x1a81 + object * 2] = 0;
}

static int request(EventVm *v, unsigned target, unsigned fn, unsigned priority)
{
    EventThread *s;
    if (target >= v->actor_count || v->actors[target].dead ||
        sanctum_fight_cleared(v, target, fn)) {
        return 1;
    }
    s = v->threads + target;
    if (s->invoke_disabled || v->system[0x1c01 + target * 2]) {
        return 0;
    }
    if (s->active && priority >= s->priority) {
        if (priority > s->priority && !s->returns[priority]) {
            s->returns[priority] = v->program->functions[target * 16 + fn];
        }
        return priority != s->priority;
    }
    if (s->active) {
        s->returns[s->priority] = s->pc;
    }
    /* wait_object mirrors the per-object 04/07 latch at $7F0980, which only
       those opcodes touch (C0:6109/61A7/61D8). An interrupting call leaves
       it set, so the resumed wait keeps waiting instead of re-calling. The
       count of a counted wait ($7F0A01) likewise survives the call. */
    s->pc = v->program->functions[target * 16 + fn];
    s->priority = (uint8_t)priority;
    s->active = 1;
    s->move_latch = 0;
    s->animation_latch = 0;
    s->cadence_left = 0;
    s->caller = 0;
    /* C0:6031/6034 (and60FA/60FD,6196/6199): accepting a new
       function clears both movement latches. An interrupted vector/jump
       must not keep integrating, or block the new function's first mover. */
    v->actors[target].moving = 0;
    v->actors[target].vector_frames = 0;
    v->system[0x1a80 + target * 2] = v->system[0x1a01 + target * 2] = 0;
    return 1;
}

/* Drop a thread's function and take up the one it interrupted. Returns 0 when
   nothing was interrupted, which leaves the thread idle. */
static int resume_interrupted(EventThread *s)
{
    enum { IDLE_PRIORITY = 7 };

    s->builtin = 0;
    s->returns[s->priority] = 0;
    s->caller = 0;
    for (unsigned i = s->priority + 1u; i <= IDLE_PRIORITY; i++) {
        if (s->returns[i]) {
            s->pc = s->returns[i];
            s->returns[i] = 0;
            s->priority = (uint8_t)i;
            return 1;
        }
    }
    s->active = 0;
    s->priority = IDLE_PRIORITY;
    return 0;
}

/* DS opcode BF (overlay 4 02127514): make an object leave its function as if
   it had returned. Its movement stops, and an object walking on the automatic
   animation stands. An object in its base function keeps running it. */
static void abandon_function(EventVm *v, unsigned object)
{
    enum { IDLE_PRIORITY = 7, STANDING = 0 };

    EventThread *s = v->threads + object;
    EventActor *a = v->actors + object;

    a->moving = 0;
    a->vector_frames = 0;
    v->system[0x1a80 + object * 2] = 0;
    v->system[0x1a01 + object * 2] = 0;
    if (!a->animation_mode && a->animation != STANDING) {
        a->animation = STANDING;
        a->animation_tick = 0;
        a->frame = 0;
        v->system[0x1680 + object * 2] = STANDING;
    }
    if (!s->active || s->priority == IDLE_PRIORITY) {
        return;
    }
    s->wait = 0;
    s->move_latch = 0;
    s->animation_latch = 0;
    s->cadence_left = 0;
    s->text_latch = 0;
    s->wait_object = 0xFF;
    resume_interrupted(s);
}

static int invoke(EventVm *v, unsigned target, unsigned fn)
{
    EventThread *s;
    if (v->fault || v->pending_transition || v->dialogue_active || v->player_locked ||
        !v->program || target >= v->actor_count) {
        return 0;
    }
    s = v->threads + target;
    /* C0/5AC5 and3154 share the same refusal prologue. Activation runs
       fn1 at priority1 (current>=2); touch runs fn2 at priority2 (>=3).
       A refused player probe never enters CALL's deferred-request arm. */
    if (v->actors[target].dead || s->invoke_disabled || v->system[0x1c01 + target * 2] ||
        (v->system[0x1100 + target * 2] & 0x80) || (v->system[0x1000 + target * 2] & 0x80) ||
        s->priority <= fn) {
        return 0;
    }
    return request(v, target, fn, fn);
}

/* Developer checkpoints: call any of an object's functions, as another object's
   CALL does, for a fight the script reaches through a long route. */
int event_invoke(EventVm *v, uint8_t object, uint8_t fn)
{
    if (v->fault || !v->program || object >= v->actor_count || fn > 15) {
        return 0;
    }
    v->dialogue_active = 0;
    v->player_locked = 0;
    return request(v, object, fn, 1);
}

int event_activate(EventVm *v, uint8_t object)
{
    if (!invoke(v, object, 1)) {
        return 0;
    }
    if (v->scene == CT_END_OF_TIME_SCENE) {
        int completed =
            (v->global[CT_DREAM_PORTAL_OFFSET] & CT_DREAM_PORTAL_ALL) == CT_DREAM_PORTAL_ALL;
        unsigned rumour = dream_gaspar_rumour(v->system, v->global, completed);
        if (object == CT_DREAM_GASPAR_OBJECT && dream_gaspar_warning_ready(v->system, completed)) {
            v->threads[object].pc = CT_DREAM_END_OF_TIME_PC + CT_DREAM_WARNING_PC;
        } else if (object == CT_DREAM_GASPAR_OBJECT && rumour) {
            v->threads[object].pc = (uint16_t)(CT_DREAM_END_OF_TIME_PC + CT_DREAM_RUMOUR_PC +
                                               (rumour - 1) * CT_DREAM_RUMOUR_BYTES);
        } else if (object == CT_DREAM_BUCKET_OBJECT &&
                   dream_bucket_available(v->system, completed)) {
            v->threads[object].pc = CT_DREAM_END_OF_TIME_PC + CT_DREAM_BUCKET_CHOICE_PC;
            v->system[0x11f] = 0;
        }
    }
    return 1;
}

void event_set_player(EventVm *v, int16_t x, int16_t y, uint8_t facing)
{
    if (v->player_actor >= v->actor_count) {
        return;
    }
    position(v, v->player_actor, x, y);
    face(v, v->player_actor, facing);
}

void event_move_player_fixed(EventVm *v, int32_t dx, int32_t dy, uint8_t facing)
{
    EventActor *a;
    if (v->player_actor >= v->actor_count) {
        return;
    }
    a = v->actors + v->player_actor;
    position_fixed(v, v->player_actor, a->fixed_x + dx, a->fixed_y + dy);
    face(v, v->player_actor, facing);
}

void event_move_player(EventVm *v, int16_t dx, int16_t dy, uint8_t facing)
{
    event_move_player_fixed(v, (int32_t)dx * 16, (int32_t)dy * 16, facing);
}

/* C0:5614/568B own normal scripted movement animation. An AC assembly
   retains the prior $1680 action; normal movement releases that held shape.
   Explicit loop/once actions and non-animating vector/jump movers keep theirs. */
static void motion_animation(EventVm *v, unsigned o, int arrived)
{
    EventActor *a = v->actors + o;
    unsigned action, speed;
    if (!arrived && a->animation_mode == 3) {
        a->animation_mode = (uint8_t)(a->animation_saved == 0xff ? 0 : 1);
        a->animation = a->animation_saved == 0xff ? 0 : a->animation_saved;
        a->animation_tick = 0;
    }
    v->system[0x1780 + o * 2] = a->animation_mode;
    if (a->animation_mode) {
        return;
    }
    speed = (unsigned)(abs_i((int8_t)a->velocity_x) + abs_i((int8_t)a->velocity_y)) & 255;
    action = arrived || !speed ? 0 : speed < 0x20 || v->system[0x1100 + o * 2] >= 4 ? 1 : 6;
    if (a->animation != action) {
        a->animation = (uint8_t)action;
        a->animation_tick = 0;
        a->frame = 0;
    }
    v->system[0x1680 + o * 2] = (uint8_t)action;
}

static void party_release(EventVm *v, unsigned actor, unsigned pc)
{
    EventThread *t = v->threads + actor;
    t->returns[t->priority] = t->pc;
    t->pc = (uint16_t)pc;
    t->priority = 0;
    t->active = t->builtin = 1;
    t->move_latch = t->cadence_left = t->animation_latch = 0;
    v->actors[actor].moving = 0; /* $7F0980 and $7F0A01 survive the release; see request(). */
}

/* C0:31B1: the player walking into a pushable object ($1B01 bit 1) moves it
   one tile in the player's facing, unless that tile's mover-solid bit is set
   ($7E:7040 bit 7) or the object stands on the map's top or left edge. The
   object's current function is saved at its priority and it runs the
   engine's push script at priority 0: 96 (walk to the tile), FF 9D (clear
   $0154 bit 1, set here while the push lasts) and 00 (resume). */
enum {
    PUSH_ACTIVE_FLAG = 0x02,
    PUSHABLE_FLAG = 0x02,
    PUSH_SCRIPT_PC = 0x177F,
    PUSH_SCRIPT_OFFSET = PUSH_SCRIPT_PC - 0x16FF,
    FACING_UP = 0,
    FACING_DOWN = 1,
    FACING_LEFT = 2,
};

static void push_object(EventVm *v, unsigned object)
{
    const EventActor *player;
    EventThread *s = v->threads + object;
    int tile_x, tile_y;
    if ((v->system[0x154] & PUSH_ACTIVE_FLAG) || !s->priority ||
        v->player_actor >= v->actor_count) {
        return;
    }
    if (!(v->system[0x1b01 + object * 2] & PUSHABLE_FLAG)) {
        return;
    }
    player = v->actors + v->player_actor;
    tile_x = (int)((uint16_t)v->actors[object].fixed_x >> 8);
    tile_y = (int)((uint16_t)v->actors[object].fixed_y >> 8);
    if (player->facing == FACING_UP) {
        --tile_y;
    } else if (player->facing == FACING_DOWN) {
        ++tile_y;
    } else if (player->facing == FACING_LEFT) {
        --tile_x;
    } else {
        ++tile_x;
    }
    if (tile_x < 0 || tile_y < 0) {
        return;
    }
    if (v->mover_blocked &&
        v->mover_blocked(v->mover_context, (int32_t)(tile_x << 8), (int32_t)(tile_y << 8))) {
        return;
    }
    v->party_code[PUSH_SCRIPT_OFFSET + 1] = (uint8_t)tile_x;
    v->party_code[PUSH_SCRIPT_OFFSET + 2] = (uint8_t)tile_y;
    party_release(v, object, PUSH_SCRIPT_PC);
    v->system[0x1a80 + object * 2] = v->system[0x1a01 + object * 2] =
        v->system[0x1001 + object * 2] = 0;
    v->system[0x154] |= PUSH_ACTIVE_FLAG;
}

/* C0:3154: a touch runs function 2 at priority 2 when the object's priority
   allows it; the push check (C0:31B1) follows either way. */
int event_touch(EventVm *v, uint8_t object)
{
    EventThread *s;
    int touched;
    if (v->fault || v->pending_transition || v->dialogue_active || v->player_locked ||
        !v->program || object >= v->actor_count) {
        return 0;
    }
    s = v->threads + object;
    if (v->actors[object].dead || s->invoke_disabled || v->system[0x1c01 + object * 2] ||
        (v->system[0x1100 + object * 2] & 0x80) || (v->system[0x1000 + object * 2] & 0x80)) {
        return 0;
    }
    touched = s->priority > 2 && request(v, object, 2, 2);
    push_object(v, object);
    return touched;
}

static void party_clear(EventVm *v)
{
    v->system[0x1ac] = v->system[0x1ad] = v->system[0x1ab];
    ++v->party_clear_serial;
}

void event_battle_return(EventVm *v)
{
    unsigned i, count = 0;
    if (v->system[SAVED_BATTLE_ROOM_FLAGS] & 0x80) {
        v->local[0x1fe] = 3;
        return;
    }
    /* C0:0353..038C calls the original C0:5B1F return block on each
       follower. Its final E3/01 restores control after the arrival barrier.
       A solo leader takes C0:0359's direct control-restoration arm. */
    for (i = 1; i < 3; i++) {
        if (v->party_actors[i] < v->actor_count) {
            ++count;
        }
    }
    v->local[0x1fe] = (uint8_t)(3 - count);
    if (!count) {
        v->system[0x11f] = 1;
        return;
    }
    for (i = 1; i < 3; i++) {
        unsigned o = v->party_actors[i];
        if (o < v->actor_count && v->threads[o].priority) {
            party_release(v, o, 0x16ff);
        }
    }
}

/* DIV-011. In these fight rooms one object publishes the lead's tile with
   opcode 22 and another compares it with a single row or column. The two loops
   drift, so a running lead, eight frames on a tile, could pass the comparison
   unseen and skip the ambush. tools/checks/lead_tile_triggers.py derives the list:
   scripts in these rooms only compare the published locals. */
static const uint16_t lead_tile_scenes[] = {
    109, 110, 131, 132, 140, 142, 151, 161, 170, 175, 212, 213, 224, 268, 299,
    302, 312, 317, 318, 319, 324, 325, 363, 392, 393, 394, 405, 446, 447, 470,
};

/* Longer than any publishing loop, so a paused publisher still freezes them. */
enum { LEAD_TILE_VISITS = 16 };

static void lead_tile_published(EventVm *v, unsigned local_x, unsigned local_y)
{
    for (unsigned i = 0; i < sizeof(lead_tile_scenes) / sizeof(lead_tile_scenes[0]); i++) {
        if (lead_tile_scenes[i] == v->scene) {
            v->lead_tile_x = (uint8_t)local_x;
            v->lead_tile_y = (uint8_t)local_y;
            v->lead_tile_visits = LEAD_TILE_VISITS;
            return;
        }
    }
}

/* Keep the published tile current between two visits of its publisher. */
static void lead_tile_refresh(EventVm *v)
{
    const EventActor *lead;

    if (!v->lead_tile_visits || v->player_actor >= v->actor_count) {
        return;
    }
    v->lead_tile_visits--;
    lead = v->actors + v->player_actor;
    v->local[v->lead_tile_x * 2] = (uint8_t)(lead->fixed_x >> 8);
    v->local[v->lead_tile_y * 2] = (uint8_t)(lead->fixed_y >> 8);
}

#include "event_opcodes.inc"

unsigned event_lavos_ending_number(const EventVm *v)
{
    unsigned story = v->global[STORY_CHAPTER], i;
    /* Original scene82/script9@08..179, before it changes the roster.
       The Ocean Palace early victory takes precedence over story progress. */
    if (v->global[STORY_OCEAN_PALACE] & STORY_OCEAN_PALACE_WON) {
        return 3;
    }
    if (story >= 0xD4) {
        for (i = 0; i < 9; i++) {
            if (v->system[SAVED_PARTY + i] == 0) {
                return 1;
            }
        }
        return 2;
    }
    if (story < 0x27) {
        return 3;
    }
    if (story < 0x2D) {
        return 4;
    }
    if (story < 0x54) {
        return 5;
    }
    if (story < 0x66) {
        return 6;
    }
    if (story < 0x75) {
        return 7;
    }
    if (story < 0x84) {
        return 8;
    }
    if (story < 0x8A) {
        return 9;
    }
    if (story < 0x99) {
        return 10;
    }
    if (story >= 0xA2 && story < 0xAB) {
        return 12;
    }
    return 11;
}

int event_register_ending(EventVm *v, unsigned number)
{
    unsigned index, i, prior;
    if (!v || number < 1 || number > 13) {
        return 0;
    }
    index = number - 1;
    v->system[0x2F5C + (index >> 3)] |= (uint8_t)(1u << (index & 7));
    /* DS ending method02122AC4 grants16..22, then23..30 only
       when bit15 was present on entry; bit15 is committed last. */
    prior = v->system[0x2F62 + (15 >> 3)] & (1u << (15 & 7));
    for (i = 16; i <= 22; i++) {
        v->system[0x2F62 + (i >> 3)] |= (uint8_t)(1u << (i & 7));
    }
    if (prior) {
        for (i = 23; i <= 30; i++) {
            v->system[0x2F62 + (i >> 3)] |= (uint8_t)(1u << (i & 7));
        }
    }
    v->system[0x2F62 + (15 >> 3)] |= (uint8_t)(1u << (15 & 7));
    if (number == 1) {
        v->system[0x2F60] |= 2;
    }
    if (number == 13) {
        v->system[0x2F60] |= 4;
    }
    for (i = 0; i < 9; i++) {
        v->system[0x2FF0 + i] = 0xFF;
    }
    return 1;
}

void event_init(EventVm *v)
{
    static const char *const names[] = {"Crono", "Marle", "Lucca", "Robo",
                                        "Frog",  "Ayla",  "Magus", EVENT_EPOCH_NAME};
    unsigned i, k;
    zero(v, sizeof(*v));
    dream_progress_story_reset(v->system);
    for (i = 0; i < sizeof(v->party_code); i++) {
        v->party_code[i] = event_party_code[i];
    }
    for (i = 0; i < EVENT_MAX_ACTORS; i++) {
        v->palette_refs[i] = v->actors[i].palette = 0xFF;
    }
    for (i = 0; i < 8; i++) {
        for (k = 0; k < 8; k++) {
            v->names[i][k] = names[i][k];
            if (!names[i][k]) {
                break;
            }
        }
    }
    for (i = 1; i < 9; i++) {
        v->system[SAVED_PARTY + i] = 0x80;
    }
    event_roster_mark_recruited(v); /* C2:959C: Crono alone. */
    /* Original new-game flags, verified against unmodified SNES WRAM at the
       first opening textbox (build/oracle/wake-firstline.wram). */
    v->global[STORY_FAIR_DEEDS] = 0x80;
    v->global[STORY_OPENING_STATE] = 1;
    v->global[STORY_PRICE_SCALE + 1] = 1;
    v->system[0x104] = 0xC0;
    v->system[0x11F] = 1;
    v->system[0x119] = 15;
    write16(v, SYS + SAVED_GOLD, 400);
    v->player_actor = 0xFF;
}

volatile uint32_t g_event_load_profile[4];

int event_enter(EventVm *v, uint16_t scene, int16_t x, int16_t y, uint8_t facing)
{
    return event_enter_program(v, event_find_program(scene), scene, x, y, facing);
}

/* C0/56C8 -> C0/595C runs object 0's function 1 synchronously, after the initializers and
   again as a battle returns to the field (C0:0330). Handler yields do not end it; its 00
   does. Object 0's own thread is restored so the function cannot steal its script. */
void event_run_room_function(EventVm *v)
{
    enum { STEP_LIMIT = 600, STALL_LIMIT = 256 };

    const EventProgram *program = v->program;
    EventThread saved, function = {0};
    unsigned steps, repeats = 0;

    if (!program || !program->actor_count || v->fault) {
        return;
    }
    saved = v->threads[0];
    function.pc = program->functions[1];
    function.active = 1;
    function.wait_object = 0xff;
    v->threads[0] = function;
    for (steps = 0; steps < STEP_LIMIT && !v->fault; steps++) {
        unsigned at = v->threads[0].pc;

        if (at >= program->size) {
            fail(v, 0, at, 0);
            break;
        }
        if (!program->body[at]) {
            break;
        }
        (void)step(v, 0, 0, 0);
        /* A counted wait (AD n, scene 414) yields n times at one pc and
           then advances; only a pc that never moves is a stall. */
        repeats = v->threads[0].pc == at ? repeats + 1 : 0;
        if (repeats > STALL_LIMIT) {
            fail(v, 0, at, program->body[at]);
            break;
        }
    }
    if (steps == STEP_LIMIT) {
        fail(v, 0, v->threads[0].pc, program->body[v->threads[0].pc]);
    }
    v->threads[0] = saved;
}

/* C0:01A5 brings the field back after every menu and ends by running the room's function
   (C0:0206). At the End of Time (scene 464) it hides the waiting figure of each member in
   the party and shows the others. */
void event_menu_return(EventVm *v)
{
    if (!overworld_scene(v->scene)) {
        event_run_room_function(v);
    }
}

/* C0/5700..5895 fills every object's defaults before C0/58B4 runs the first
   initializer. An initializer may retire or hide a later object (scene 5's
   object 27 removes 28), and that object's own initializer must not undo it. */
static void seed_objects(EventVm *v, const EventProgram *program)
{
    enum { WALK_CADENCE = 4, WALK_SPEED = 16, NO_SPRITE = 0xFFFF };

    enum { PRIORITY_AUTO = 0x80, IDLE_PRIORITY = 7, PARTY_GATE = 3 };

    for (unsigned i = 0; i < program->actor_count; i++) {
        EventActor *a = v->actors + i;
        EventThread *s = v->threads + i;
        a->visible = 1;
        a->talkable = 1;
        a->facing = FACING_DOWN;
        a->cadence = WALK_CADENCE;
        a->move_speed = WALK_SPEED;
        a->sprite = NO_SPRITE;
        a->priority = PRIORITY_AUTO; /* $0F80 */
        s->pc = program->functions[i * 16];
        s->priority = IDLE_PRIORITY;
        s->active = 1;
        s->wait_object = 0xFF;
        v->system[0x1c80 + i * 2] = PARTY_GATE;
    }
}

int event_enter_program(EventVm *v, const EventProgram *pr, uint16_t scene, int16_t x, int16_t y,
                        uint8_t facing)
{
    unsigned i, j, k;
    uint32_t stamp = platform_work_cycles();
    const CtDreamRouteProgram *ds = dream_route_program(scene);
    if (!pr || pr->actor_count > EVENT_MAX_ACTORS) {
        return 0;
    }
    write16(v, SYS + 0x105, v->scene);
    v->system[0x107] = v->system[0x102];
    v->system[0x108] = v->system[0x103];
    v->system[0x109] = v->system[0x104];
    v->scene = scene;
    v->arrival_x = x;
    v->arrival_y = y;
    v->program = pr;
    v->actor_count = pr->actor_count;
    v->dialogue_active = 0;
    v->special_active = 0;
    v->pending_transition = 0;
    v->fault = 0;
    v->effect_count = 0;
    v->notice_sound_pc = 0;
    v->text_table = 0;
    v->lead_tile_visits = 0;
    /* C0:0B96,0B9A,0BD2,0BEA,0BF2,0BEC,0C46: these belong to the old
       room. In particular, DA cannot inherit a return whose local counter
       and actor functions are about to be discarded. */
    v->system[0x117] = 0;
    v->system[0x138] = 0;
    v->system[0x153] = 0;
    v->system[0x154] = 0;
    v->system[0x162] = 0;
    v->system[0x163] = 0x80;
    v->system[0x1EB] = 0x80;
    v->system[0x1EC] = 0;
    zero(v->local, sizeof(v->local));
    zero(v->actors, sizeof(v->actors));
    zero(v->threads, sizeof(v->threads));
    if (!ds) {
        source_divergence_scene_entered(v);
    }
    show_arena_gate(v);
    arrive_from_arena(v);
    zero(v->system + EVENT_FIELD_TM, 4);
    /* assign_palette writes every live row in full; stale rows are outside
       palette_count and have no owner after a location change. */
    zero(v->palette_rotations, sizeof(v->palette_rotations));
    v->palette_count = 0;
    zero(v->system + 0x520, 0x90);
    zero(v->system + 0x3a00, 32);
    v->save_flash = 0;
    unsigned palette_index = ds ? 0 : event_scene_palette_ids[scene & 511];
    memcpy(v->system + 0x520, ds ? ds->palette_seed : event_map_palette_seeds[palette_index], 72);
    k = ct_opening_scene_index(scene);
    /* Even a stage with no BG artwork has source palette pages. */
    const uint16_t *initial = ds ? ds->palette : event_map_palette_initial[palette_index];
    memcpy(v->system + 0x2000, initial, 256);
    memcpy(v->system + 0x2200, initial, 256);
    if (k < CT_OPENING_SCENE_COUNT) {
        /* One row of the scene's stored palette at a time (src/storage/palette_rows.h). */
        for (unsigned row = 0; row < 128 / PALETTE_ROW_COLOURS; row++) {
            const uint16_t *colours = ct_palette_rows[ct_gba_scenes[k].palette_rows[row]];
            for (unsigned c = 0; c < PALETTE_ROW_COLOURS; c++) {
                if (initial[row * PALETTE_ROW_COLOURS + c] != colours[c]) {
                    v->system[0x3a00 + row * 2 + c / 8] |= (uint8_t)(1u << (c & 7));
                }
            }
        }
    } else {
        memset(v->system + 0x3a00, 0xff, 16);
    }
    for (i = 0; i < EVENT_MAX_ACTORS; i++) {
        v->palette_refs[i] = v->actors[i].palette = 0xFF;
    }
    zero(v->system + 0x0F00, 0x80);
    zero(v->system + 0x1000, 0x900);
    zero(v->system + 0x1C00, 0x200);
    field_tile_dma_load(v->system, ds ? ds->tile_program
                                      : ct_tile_dma_programs + ct_tile_dma_selectors[scene & 511]);
    v->system[0x1fa] = 0x45; /* C0:0C58: default battle song. */
    /* C0/7477 loads the source scroll mask before scripts can rewrite it. */
    if (ds) {
        const uint8_t *h = ds->scene_header;
        v->system[0x1D1A] = (uint8_t)(h[16] & 0x80 ? 0 : h[16]);
        v->system[0x1D1B] = (uint8_t)(h[16] & 0x80 ? ((ds->map_data[0] & 3) + 1) * 16 - 1 : h[18]);
        v->system[0x1D1C] = (uint8_t)(h[16] & 0x80 ? 0 : h[17]);
        v->system[0x1D1D] =
            (uint8_t)(h[16] & 0x80 ? ((ds->map_data[0] >> 2 & 3) + 1) * 16 - 1 : h[19]);
    } else {
        memcpy(v->system + 0x1d1a, event_scene_movement_boxes[scene & 511], 4);
    }
    /* C0/A40B..A449 loads the original map's display flags. F1/00 later
       restores CGADSUB from its independent map default. */
    if (ds) {
        unsigned screens = ds->map_data[4];
        v->system[0xBD7] = (uint8_t)((screens & 7) | ((screens & 8) << 1));
        v->system[0xBD8] = (uint8_t)(((screens & 0x70) >> 4) | ((screens & 0x80) >> 3));
        v->system[0xBDF] = v->system[0xBE0] = ds->map_data[5];
    } else {
        const uint8_t *display = event_scene_display_seeds[scene & 511];
        v->system[0xbd7] = display[0];
        v->system[0xbd8] = display[1];
        v->system[0xbdf] = v->system[0xbe0] = display[2];
    }
    /* The source location-load initializer C0/0B92/0B94 clears the menu
       gate set by dancing and the tent. It also leaves the screen dark (C0/0BA2
       STZ $19) for C0:2826 to brighten a step a frame (world.c enter).
       C0/0C10 clears both edge latches; input accumulated in the previous
       location must not start a game. */
    v->system[0x110] = v->system[0x111] = 0;
    v->system[0x150] = v->system[0x151] = 0;
    for (i = 0; i < EVENT_MAX_ACTORS * 2; i++) {
        v->system[0x0C00 + i] = 0x20;
    }
    v->system[0x118] = 0;
    v->system[0x119] = 15;
    v->system[0x11B] = v->system[0x11C] = v->system[0x11D] = 0;
    v->system[0x121] = v->system[0x122] = 0xE0;
    v->system[0x123] = v->system[0x124] = 0;
    zero(v->screen_channels, sizeof(v->screen_channels));
    v->system[0x139] = 0;
    v->system[0xbdb] &= (uint8_t)~0x20;
    v->system[0xbde] = 2;
    v->system[0x11F] = 1;
    v->player_actor = 0xFF;
    write16(v, SYS + 0x100, scene);
    v->system[0x102] = (uint8_t)(x >> 4);
    v->system[0x103] = (uint8_t)((y - 1) >> 4);
    v->system[0x104] = facing;
    for (i = 0; i < 3; i++) {
        v->party_actors[i] = 0x80;
        v->system[0x197 + i * 2] = 0x80;
    }
    for (i = 0; i < CHARACTER_COUNT; ++i) {
        v->system[CHARACTER_OBJECTS + i] = OBJECT_NONE;
    }
    seed_objects(v, pr);
    g_event_load_profile[0] = platform_work_cycles() - stamp;
    stamp = platform_work_cycles();
    for (i = 0; i < pr->actor_count; i++) {
        EventThread *s = v->threads + i;
        for (j = 0; j < 4000 && !v->fault; j++) {
            if (step(v, i, 1, 0)) {
                break;
            }
        }
        if (j == 4000) {
            fail(v, i, s->pc, pr->body[s->pc]);
            break;
        }
    }
    g_event_load_profile[1] = platform_work_cycles() - stamp;
    stamp = platform_work_cycles();
    event_run_room_function(v);
    /* The load ends by copying the base BG palette page into the live one,
       so startup writes to $7E:2000 (scene 8's 4E to CGRAM 29..31, the
       portal rim's white and blues) reach the screen. SNES oracle: the
       script writes the base page and the live page follows six frames
       later, before the scene fades in. */
    for (i = 0; i < 128; i++) {
        uint8_t *base = v->system + 0x2000 + i * 2, *live = v->system + 0x2200 + i * 2;
        if (base[0] == live[0] && base[1] == live[1]) {
            continue;
        }
        live[0] = base[0];
        live[1] = base[1];
        v->system[0x3a00 + i / 8] |= (uint8_t)(1u << (i & 7));
    }
    if (v->player_actor < v->actor_count) {
        EventActor *a = v->actors + v->player_actor;
        if (!a->positioned) {
            position(v, v->player_actor, x, y);
            face(v, v->player_actor, facing);
        }
    }
    g_event_load_profile[2] = platform_work_cycles() - stamp;
    g_event_load_profile[3] = v->instructions;
    v->player_locked = (uint8_t)(!v->system[0x11F] || v->special_active || v->fault);
    return !v->fault;
}

int event_arena_monster_home(EventVm *v)
{
    enum { MONSTER_OBJECT = 20, SCRIPT_SLOTS = 16, STEP_LIMIT = 4000, OBJECT_SHOWN = 0x1A81 };

    if (v->scene != CT_ARENA_SCENE || !arena_trip_over(v->system)) {
        return 0;
    }
    arena_settle_trip(v->system);
    /* Atel667:0DF5 loads the monster's picture, which can have changed, and puts it in
       its pen when it is neither away nor about to walk in. */
    EventActor *monster = v->actors + MONSTER_OBJECT;
    v->threads[MONSTER_OBJECT].pc = v->program->functions[MONSTER_OBJECT * SCRIPT_SLOTS];
    monster->visible = 1;
    v->system[OBJECT_SHOWN + MONSTER_OBJECT * 2] = 1;
    for (unsigned steps = 0; steps < STEP_LIMIT && !v->fault; steps++) {
        if (step(v, MONSTER_OBJECT, 1, 0)) {
            break;
        }
    }
    return 1;
}

__attribute__((optimize("O2"))) void event_tick(EventVm *v, uint16_t keys)
{
    unsigned o, k;
    uint16_t edge = (uint16_t)(keys & ~v->previous_keys);
    v->keys = keys;
    v->frame++;
    v->effect_count = 0;
    /* C0/0097..009C ORs the current face-button edges into the source
       latch. Scene7's dance checks can visit several frames after a tap. */
    v->system[0xF2] = (uint8_t)pad_buttons(keys);
    v->system[0xF0] = (uint8_t)pad_buttons(edge);
    v->system[0x151] |= v->system[0xF0];
    /* $00F8 also carries X, L, R and B in the $00F2 bit positions (0x40,
       0x20, 0x10, 0x08). Op 2D waits on any of them: the password at
       Lara's machine (scene 4) is entered with L, A, R, A. */
    v->system[0xF8] =
        (uint8_t)((keys & GAME_KEY_A ? 0x80 : 0) | (keys & GAME_KEY_SELECT ? 2 : 0) |
                  (v->system[0xF2] & (FIELD_PAD_X | FIELD_PAD_L | FIELD_PAD_R | FIELD_PAD_B)));
    v->system[0xF9] = (uint8_t)((keys & GAME_KEY_UP ? 8 : 0) | (keys & GAME_KEY_DOWN ? 4 : 0) |
                                (keys & GAME_KEY_LEFT ? 2 : 0) | (keys & GAME_KEY_RIGHT ? 1 : 0));
    v->system[0x150] |=
        (uint8_t)((edge & GAME_KEY_A ? 0x80 : 0) | (edge & GAME_KEY_SELECT ? 2 : 0));
    v->field_dispatch_mask[0] = v->field_dispatch_mask[1] = 0;
    if (!v->program || v->fault || v->pending_transition) {
        v->previous_keys = keys;
        return;
    }
    (void)event_arena_monster_home(v);
    /* C0/2409 runs before the event pass: publish this frame's vertices,
       then step all channels. After countdown0 only X deltas are cleared;
       the final polygon remains until FF9C's separate teardown. */
    if (v->system[0x139] == 6) {
        if (v->screen_channels[0]) {
            --v->screen_channels[0];
        } else {
            v->system[0x139] = 0;
            for (o = 0; o < 8; o += 2) {
                write16(v, 0x7F1CF9u + o * 2, 0);
            }
        }
        v->system[EVENT_FIELD_TMW] = v->system[EVENT_FIELD_TSW] = 0x17;
        v->system[0xbd9] = v->system[0xbda] = 0;
        v->system[0xbdb] = 0x20;
        v->system[0xbde] = 0x12;
        v->system[0x128] |= 0x20;
        for (o = 0; o < 8; o++) {
            v->system[0x360 + o] = v->screen_channels[2 + o * 2];
            write16(v, 0x7F1CE9u + o * 2,
                    read16(v, 0x7F1CE9u + o * 2) + read16(v, 0x7F1CF9u + o * 2));
        }
    } else if (v->system[0x139] == 0x0e) {
        v->system[EVENT_FIELD_TMW] = v->system[EVENT_FIELD_TSW] = 0;
        v->system[0x139] = 0;
        v->system[0xbd9] = v->system[0xbda] = v->system[0xbdb] = 0;
        v->system[0xbde] = 2;
        v->system[0x121] = v->system[0x122] = 0xe0;
        v->system[0x128] &= (uint8_t)~0x20;
    }
    event_palette_tick(v);
    /* Original C0/1F24: rate r steps once every r+1 frames. A brighten
       clears its latch on the following visit; darkening to zero clears now. */
    if (v->system[0x118] & 2) {
        unsigned current = v->system[0x119] & 15, target = v->system[0x11B];
        if (current == target) {
            v->system[0x118] &= (uint8_t)~2;
        } else if (v->system[0x11D]) {
            v->system[0x11D]--;
        } else {
            v->system[0x11D] = v->system[0x11C];
            if (current < target) {
                current++;
            } else if (!--current) {
                v->system[0x118] &= (uint8_t)~2;
            }
            v->system[0x119] = (uint8_t)current;
        }
    }
    if (v->save_flash) {
        v->save_flash--;
    }
    /* C0/1F5A..1F94: the completion bit clears one visit after reaching
       the target, and each step is separated by rate+1 real frames. */
    if (v->system[0x118] & 8) {
        if (v->system[0x121] == v->system[0x122]) {
            v->system[0x118] &= (uint8_t)~8;
        } else if (v->system[0x124]) {
            --v->system[0x124];
        } else {
            v->system[0x124] = v->system[0x123];
            if (v->system[0x121] < v->system[0x122]) {
                ++v->system[0x121];
            } else {
                --v->system[0x121];
            }
        }
    }
    if (v->special_active >= 2) {
        v->player_locked = 1;
        v->previous_keys = keys;
        return;
    }
    if (v->dialogue_active) {
        if (edge & (1u << 6)) {
            event_dialogue_choose(v, -1);
        }
        if (edge & (1u << 7)) {
            event_dialogue_choose(v, 1);
        }
        if (edge & (1u << 4 | 1u << 5)) {
            event_dialogue_choose_beside(v);
        }
        if (edge & 1) {
            event_dialogue_advance(v);
        }
    }
    for (o = 0; o < v->actor_count; o++) {
        EventActor *a = v->actors + o;
        a->animation_tick++;
        if (v->threads[o].animation_wait) {
            v->threads[o].animation_wait--;
        }
    }
    lead_tile_refresh(v);
    for (o = 0; o < v->actor_count && !v->fault && !v->pending_transition && v->special_active < 6;
         o++) {
        EventThread *s = v->threads + o;
        EventActor *a = v->actors + o;
        if (!s->active || a->dead || (v->system[0x1000 + o * 2] & 0x80)) {
            continue;
        }
        if (s->cadence_left) {
            s->cadence_left--;
            continue;
        }
        s->cadence_left = (uint8_t)(a->cadence ? a->cadence - 1 : 0);

        /* C0/0BCA sets $0168 to5; C0/5A93..5ABA allows at most five
           carry-set handlers per visit. A larger cap races shared-local
           polling loops, including Truce Canyon's ambush timer. */
        enum { FIELD_VISIT_BUDGET = 5, FIELD_MAX_DISPATCH = 4000 };

        unsigned visit_budget = FIELD_VISIT_BUDGET;
        for (k = 0; visit_budget && k < FIELD_MAX_DISPATCH && !v->fault && !v->pending_transition;
             k++) {
            if (step(v, o, 0, &visit_budget)) {
                break;
            }
            visit_budget = (uint8_t)(visit_budget - 1);
        }
        if (k == FIELD_MAX_DISPATCH) {
            fail(v, o, s->pc, 0xFC);
        }
    }
    /* C0:00C4 executes event handlers before C0:00D3 integrates movers.
       Newly issued velocity and its committed priority belong to the same
       visible frame; accepted script calls can cancel the previous ticket. */
    for (o = 0; o < v->actor_count; o++) {
        EventActor *a = v->actors + o;
        if (a->moving && !a->dead) {
            if (a->moving == 3) {
                /* C0/AAC7 adds gravity BEFORE applying the Y velocity. */
                a->velocity_y = (int16_t)(a->velocity_y + v->system[0x1B81 + o * 2]);
                write16(v, SYS + 0x1980 + o * 2, (unsigned)a->velocity_y);
                position_fixed(v, o, (uint16_t)(a->fixed_x + a->velocity_x),
                               (uint16_t)(a->fixed_y + a->velocity_y));
                if (a->vector_frames) {
                    --a->vector_frames;
                }
                v->system[0x1A01 + o * 2] = (uint8_t)a->vector_frames;
                if (!a->vector_frames) {
                    a->moving = 0;
                }
            } else if (a->moving == 2) {
                /* C0/A810: party members (state 0..2) move freely (C0/AAFD);
                   other objects use C0/AA07, which refuses a step into a new
                   tile after a burst's first frame and ends the burst there. */
                int32_t nx = a->fixed_x + a->velocity_x, ny = a->fixed_y + a->velocity_y;
                unsigned kind = v->system[0x1100 + o * 2], end = 0;
                if (kind >= 3 && kind < 7 && !a->cross) {
                    if ((nx ^ a->fixed_x) & ~255) {
                        nx = a->fixed_x;
                        end = 1;
                    }
                    if ((ny ^ a->fixed_y) & ~255) {
                        ny = a->fixed_y;
                        end = 1;
                    }
                }
                if (a->cross != 0x80) {
                    a->cross = 0;
                }
                position_fixed(v, o, nx, ny);
                if (end || (a->vector_frames && !--a->vector_frames)) {
                    a->moving = 0;
                }
            } else {
                int32_t tx = (int32_t)a->target_x * 16, ty = (int32_t)a->target_y * 16 - 1;
                int dx = (int)(tx - a->fixed_x), dy = (int)(ty - a->fixed_y);
                int32_t nx, ny;
                if (!dx && !dy) {
                    a->moving = 0;
                    continue;
                }
                velocity(v, o, angle(dx, dy), 1);
                nx = a->fixed_x + a->velocity_x;
                ny = a->fixed_y + a->velocity_y;
                if (abs_i(dx) <= abs_i(a->velocity_x)) {
                    nx = tx;
                }
                if (abs_i(dy) <= abs_i(a->velocity_y)) {
                    ny = ty;
                }
                position_fixed(v, o, nx, ny);
                if (nx == tx && ny == ty) {
                    a->moving = 0;
                }
            }
        }
    }
    close_removed_speaker(v);
    v->player_locked =
        (uint8_t)(v->fault || !v->system[0x11F] || v->dialogue_active || v->special_active);
    v->previous_keys = keys;
}
