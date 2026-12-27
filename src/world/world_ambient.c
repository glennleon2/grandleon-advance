/* Original overworld object engine, ported from bank C2 of the USA ROM.
   Addresses in comments are the original handlers; docs/world-ambient.md
   records the evidence. */
#include "world_ambient.h"
#include "byte_access.h"
#include "world_ambient_assets.h"
#include "story_state.h"
#include "world_travel.h"
#include <stddef.h>
#include <string.h>

/* Up to 64 objects run every frame, so the engine is built at -O2 with its
   byte accessors inlined; at -Os each access was a ROM call and an opcode
   averaged ~2,000 cycles (32 seagulls overran the frame). */
#pragma GCC optimize("O2")
#define INLINE static inline __attribute__((always_inline))

enum {
    OBJ_PALETTE_ROW = 8,
    PARTY_PALETTE_ROW = 12
}; /* CGRAM rows: OBJ palettes, the three members */

/* C2:2D91: the story from which the Black Omen shows, its OBJ tile, and
   where C2:7B9F puts its glow rows. */
enum { OMEN_TILE = 0xC0, OMEN_CYCLE_BASE = 0xC600 };

enum {
    OBJ_LOW = 0x0B30,
    OBJ_HIGH = 0x0C30,
    OBJ_END = 0x1B30,
    OBJ_SIZE = 0x40,
    SCRIPT_BASE = 0x0400,
    STAGING = 0x0920,
    CYCLE_BASE = 0xC000,
    ANIM_BASE = 0xE000,
    OP_BUDGET = 256
};

enum {
    CLASS_VM = 0x0F63,
    CLASS_DRIFT0 = 0x75C3,
    CLASS_DRIFT1 = 0x75FD,
    CLASS_WAVE = 0x7652,
    CLASS_RIPPLE = 0x7759,
    CLASS_DRIFT2 = 0x7702,
    CLASS_DRIFT4 = 0x77F2,
    CLASS_PALETTE = 0x1DD4,
    CLASS_PALETTE_FADE = 0x1E38,
    CLASS_FADE_OUT = 0x20A2,
    CLASS_FADE_IN = 0x2105,
    CLASS_MOSAIC_UP = 0x21F8,
    CLASS_MOSAIC_DOWN = 0x2194
};

static WorldAmbient *A;
static uint8_t *obj;  /* $4E: the running object's record in A->block.objects */
static unsigned pc;   /* $58: script pointer, bank $7F */
static uint8_t carry; /* a handler's SEC: delete the object */

/* The register a script operand names. The direct page and the engine block
   hold nearly every operand, so those two tests are inline, as the address
   test always was; the two small blocks are looked up out of line. A literal
   address folds to its field. */
static __attribute__((noinline)) uint8_t *reg_small_block(unsigned a)
{
    return (uint8_t *)world_ambient_register(A, a);
}

INLINE uint8_t *reg(unsigned a)
{
    if (__builtin_constant_p(a)) {
        return (uint8_t *)world_ambient_register(A, a);
    }
    if (a < OW_DIRECT_BYTES) {
        return A->direct_page + a;
    }
    if (a - OW_PALETTE_STAGING < sizeof(A->block)) {
        return (uint8_t *)(void *)&A->block + (a - OW_PALETTE_STAGING);
    }
    return reg_small_block(a);
}

INLINE uint8_t *object_at(unsigned index)
{
    return A->block.objects + index * OBJ_SIZE;
}

static void map_damage(unsigned address)
{
    unsigned layer = (address - 0x4000) / 6144, cell = (address - 0x4000) % 6144;
    unsigned x = cell % 96, y = cell / 96;
    uint16_t *bounds = A->map_damage[layer];
    if (!(A->map_dirty & (1u << layer))) {
        bounds[0] = (uint16_t)x;
        bounds[1] = (uint16_t)y;
        bounds[2] = (uint16_t)(x + 1);
        bounds[3] = (uint16_t)(y + 1);
    } else {
        if (x < bounds[0]) {
            bounds[0] = (uint16_t)x;
        }
        if (y < bounds[1]) {
            bounds[1] = (uint16_t)y;
        }
        if (x >= bounds[2]) {
            bounds[2] = (uint16_t)(x + 1);
        }
        if (y >= bounds[3]) {
            bounds[3] = (uint16_t)(y + 1);
        }
    }
    A->map_dirty |= (uint8_t)(1u << layer);
    ++A->map_revision;
}

static unsigned extended_read(unsigned address)
{
    uint8_t value;
    if (address >= 0x4000 && address < 0x7000 && A->maps) {
        return A->maps[address - 0x4000] & 255;
    }
    if (address >= 0x7000 && address < 0x7200) {
        return ct_world_ambient[A->era].property_blocks[address - 0x7000];
    }
    if (address >= 0x7200 && address < 0x7E00) {
        return ct_world_ambient[A->era].regions[address - 0x7200];
    }
    if (A->travel && world_travel_read(A->travel, address, &value)) {
        return value;
    }
    return 0;
}

INLINE unsigned rd(unsigned a)
{
    const uint8_t *p = reg(a);
    return p ? *p : extended_read(a);
}

INLINE unsigned rd16(unsigned a)
{
    return rd(a) | rd(a + 1) << 8;
}

INLINE void wr(unsigned a, unsigned v)
{
    uint8_t *p = reg(a);
    if (p) {
        *p = (uint8_t)v;
    } else if (a >= 0x4000 && a < 0x7000 && A->maps) {
        unsigned at = a - 0x4000;
        if (A->maps[at] != (v & 255)) {
            A->maps[at] = (uint16_t)(v & 255);
            map_damage(a);
        }
    }
    /* The property blocks at $7000 stay in the cartridge: no script writes them. */
    else if (!A->travel || !world_travel_write(A->travel, a, (uint8_t)v)) {
        ++A->skipped;
    }
}

INLINE void wr16(unsigned a, unsigned v)
{
    wr(a, v);
    wr(a + 1, v >> 8);
}

/* Byte fields wrap inside the object; the word fields are fixed offsets.
   Records are 0x40 bytes from a halfword-aligned start, so even fields
   (positions, velocities) take one halfword access. */
typedef uint16_t __attribute__((may_alias)) ObjHalf;
_Static_assert(sizeof(WorldEngineBlock) == OW_GLOBALS + OW_GLOBAL_BYTES - OW_PALETTE_STAGING &&
                   offsetof(WorldEngineBlock, objects) == OW_OBJECTS - OW_PALETTE_STAGING &&
                   offsetof(WorldEngineBlock, globals) == OW_GLOBALS - OW_PALETTE_STAGING,
               "the engine block keeps the original spacing");
_Static_assert(__alignof__(WorldAmbient) >= 2 && offsetof(WorldAmbient, block.objects) % 2 == 0 &&
                   OBJ_SIZE % 2 == 0,
               "object fields must stay halfword-aligned");
_Static_assert((int)OBJ_LOW == (int)OW_OBJECTS && (int)OBJ_SIZE == (int)OW_OBJECT_BYTES &&
                   (OBJ_END - OBJ_LOW) / OBJ_SIZE == (int)OW_OBJECT_COUNT &&
                   (int)STAGING == (int)OW_PALETTE_STAGING,
               "the object and palette blocks follow world_registers.h");

INLINE unsigned ob(unsigned off)
{
    return obj[off & 0x3F];
}

INLINE unsigned ob16(unsigned off)
{
    return (__builtin_constant_p(off) && !(off & 1)) ? *(const ObjHalf *)(const void *)(obj + off)
                                                     : load16(obj + off);
}

INLINE void obw(unsigned off, unsigned v)
{
    obj[off & 0x3F] = (uint8_t)v;
}

INLINE void obw16(unsigned off, unsigned v)
{
    if (__builtin_constant_p(off) && !(off & 1)) {
        *(ObjHalf *)(void *)(obj + off) = (uint16_t)v;
    } else {
        store16(obj + off, v);
    }
}

/* A word of a bank C2 table; 0, counted as skipped, outside the part the
   cartridge keeps. */
static unsigned native_word(unsigned address)
{
    unsigned at = (address & 0xFFFF) - CT_WORLD_NATIVE_FIRST;
    if (at + 1 < CT_WORLD_NATIVE_BYTES) {
        return load16(ct_world_native_bank + at);
    }
    ++A->skipped;
    return 0;
}

/* Script bytes relative to the current opcode. */
INLINE unsigned sb(unsigned off)
{
    unsigned bank = obj[9], address = (pc + off) & 0xFFFF;
    const CtWorldAmbientEra *era = ct_world_ambient + A->era;
    if (bank == 0xC2) {
        return address - CT_WORLD_NATIVE_FIRST < CT_WORLD_NATIVE_BYTES
                   ? ct_world_native_bank[address - CT_WORLD_NATIVE_FIRST]
                   : 0;
    }
    if (bank == 0x7F && address >= SCRIPT_BASE && address - SCRIPT_BASE < era->script_size) {
        return era->script[address - SCRIPT_BASE];
    }
    return 0;
}

INLINE unsigned sw(unsigned off)
{
    return sb(off) | sb(off + 1) << 8;
}

INLINE int branch(unsigned off)
{
    return (int)(int8_t)sb(off);
}

INLINE uint32_t ob32(unsigned off)
{
    return ob16(off) | (uint32_t)ob16(off + 2) << 16;
}

INLINE void obw32(unsigned off, uint32_t v)
{
    obw16(off, v);
    obw16(off + 2, v >> 16);
}

int world_ambient_sine(unsigned angle)
{
    unsigned i = angle & 0x3FF;
    int s = ct_world_sine[i];
    return i >= 0x200 ? -s : s;
}

/* C2:1CDA: start C3 animation `id` from its first step. */
static void anim_install(unsigned id)
{
    obw16(0x0B, ct_world_anim_bank[id * 2] | ct_world_anim_bank[id * 2 + 1] << 8);
    obw(0x0D, 0xC3);
    obw(0x0E, 0);
}

/* C2:2336: C0:FE00[$1B30], index advancing. */
static unsigned random_byte(void)
{
    unsigned i = rd(OW_RANDOM_INDEX);
    wr(OW_RANDOM_INDEX, i + 1);
    return ct_world_random[i];
}

/* C2:048A (slots 4-63) / C2:04CD (slots 0-3): a new object of class `cls`
   inheriting the running object's bytes +5..+3F. Returns its record, or 0
   when every slot is taken. */
enum { LOW_SLOTS = (OBJ_HIGH - OBJ_LOW) / OBJ_SIZE };

static uint8_t *spawn(unsigned cls, int low)
{
    unsigned index = low ? 0 : LOW_SLOTS, end = low ? LOW_SLOTS : OW_OBJECT_COUNT;
    for (; index < end; index++) {
        uint8_t *o = object_at(index);
        if (load16(o)) {
            continue;
        }
        store16(o, cls);
        store16(o + 3, 0);
        o[2] = 0;
        memmove(o + 5, obj + 5, OBJ_SIZE - 5);
        /* While the time gauge shows, only its objects run, so they start
           every new one. */
        if (world_ambient_gauge_shown(A)) {
            A->gauge_slots[index >> 5] |= 1u << (index & 31);
        }
        return o;
    }
    return 0;
}

/* The script pointer of a new script object: +7 address, +9 bank, +0A wait. */
static void script_set(uint8_t *o, unsigned address, unsigned bank)
{
    store16(o + 7, address);
    o[9] = (uint8_t)bank;
    o[10] = 0;
}

/* C2:04D9 / C2:04FB: a script object at bank:address. */
static void spawn_script(unsigned address, unsigned bank, int low)
{
    uint8_t *o = spawn(CLASS_VM, low);
    if (o) {
        script_set(o, address, bank);
    }
}

/* Classes the port owns natively still occupy their original slots. */
static int known_class(unsigned cls)
{
    switch (cls) {
    case CLASS_DRIFT0:
    case CLASS_DRIFT1:
    case CLASS_DRIFT2:
    case CLASS_DRIFT4:
    case 0x7849:
    case CLASS_WAVE:
    case CLASS_RIPPLE:
    case CLASS_PALETTE:
    case CLASS_PALETTE_FADE:
    case CLASS_FADE_OUT:
    case CLASS_FADE_IN:
    case CLASS_MOSAIC_UP:
    case CLASS_MOSAIC_DOWN:
    case 0x3404:
    case 0x3AE2:
    case 0x42DD:
    case 0x495E:
    case 0x309E:
    case 0x3264:
    case 0x2F94:
    case 0x5628:
    case 0x49CF:
    case 0x4CC5:
    case 0x504B:
    case 0x5097:
    case 0x5494:
        return 1;
    default:
        return 0;
    }
}

/* C2:0B53: queue a sprite record, ordered as the original linked list:
   bit 0 of +0F first, then descending Y, +11 bit 7 last. */
static void draw(unsigned descriptor)
{
    WorldAmbientSprite s, *list = A->sprites;
    unsigned n = A->sprite_count, i;
    if (n >= WORLD_AMBIENT_SPRITES) {
        return;
    }
    s.x = (int16_t)ob16(0x14);
    s.y = (int16_t)ob16(0x18);
    s.attr = (uint8_t)ob(0x0F);
    s.tile_offset = (uint16_t)ob16(0x10);
    s.descriptor = (uint16_t)descriptor;
    if (s.attr & 1) {
        for (i = 0; i < n && (list[i].attr & 1); i++) {}
    } else if (s.tile_offset & 0x8000) {
        i = n;
    } else {
        for (i = 0; i < n; i++) {
            if (list[i].attr & 1) {
                continue;
            }
            if (list[i].tile_offset & 0x8000) {
                break;
            }
            if (s.y > list[i].y) {
                break;
            }
        }
    }
    for (; n > i; n--) {
        list[n] = list[n - 1];
    }
    list[i] = s;
    ++A->sprite_count;
}

enum {
    OBJ_ANIM_SOURCE_BANK = 0x7E,
    OBJ_ANIM_SOURCE_BASE = 0xC800,
    OBJ_ANIM_DEST_FIRST_WORD = 0x1800 / 2,
    OBJ_ANIM_WORDS_PER_ROW = 16 * 8,
    OBJ_ANIM_PAIR_BYTES = 64,
    OBJ_ANIM_PAIR_WORDS = OBJ_ANIM_PAIR_BYTES / 4,
    OBJ_ANIM_PAIR_COUNT = WORLD_OBJ_ANIM_ROWS * WORLD_OBJ_ANIM_PAIRS_PER_ROW
};

static unsigned obj_animation_pair(unsigned word)
{
    unsigned offset = word - OBJ_ANIM_DEST_FIRST_WORD;
    unsigned row = offset / OBJ_ANIM_WORDS_PER_ROW;
    unsigned column = offset % OBJ_ANIM_WORDS_PER_ROW / OBJ_ANIM_PAIR_WORDS;
    if (row >= WORLD_OBJ_ANIM_ROWS || column >= WORLD_OBJ_ANIM_PAIRS_PER_ROW) {
        return OBJ_ANIM_PAIR_COUNT;
    }
    return row * WORLD_OBJ_ANIM_PAIRS_PER_ROW + column;
}

/* C2:0F00 queues an OBJ DMA. Each destination keeps a ROM pair selector. */
static void animate_obj_upload(const uint8_t *command)
{
    unsigned source = load16(command + 2) - (unsigned)OBJ_ANIM_SOURCE_BASE;
    unsigned word = load16(command + 4) / 2;
    unsigned pair = obj_animation_pair(word);
    unsigned selector = 1 + source / OBJ_ANIM_PAIR_BYTES;
    if (command[1] != OBJ_ANIM_SOURCE_BANK || source >= CT_WORLD_OBJ_ANIM_BYTES ||
        source % OBJ_ANIM_PAIR_BYTES || load16(command + 4) % (OBJ_ANIM_PAIR_BYTES / 2) ||
        load16(command + 6) != OBJ_ANIM_PAIR_BYTES || pair >= OBJ_ANIM_PAIR_COUNT) {
        ++A->skipped;
        return;
    }
    if (A->obj_anim_source[pair] != selector) {
        A->obj_anim_source[pair] = (uint8_t)selector;
        ++A->obj_serial;
    }
}

/* C2:0E1D: the animation program at +0B (bank C3), +0E its timer. */
static void animate(void)
{
    unsigned p = ob16(0x0B);
    for (;;) {
        unsigned at = p - ANIM_BASE, op;
        const uint8_t *q;
        if (p < ANIM_BASE || at + 8 > 0x2000 || ob(0x0D) != 0xC3) {
            break;
        }
        q = ct_world_anim_bank + at;
        op = q[0];
        if (op <= 2) {
            unsigned v = ob(q[1]);
            obw(q[1], op == 0 ? 0 : op == 1 ? v + 1 : v - 1);
            p += 2;
            continue;
        }
        if (op == 3) {
            int off = (int8_t)q[1];
            if (!off) {
                break;
            }
            p = (unsigned)((int)p + off) & 0xFFFF;
            continue;
        }
        if (op == 4) {
            if (!(ob(0x0F) & 0x40)) {
                if (!ob(0x0E)) {
                    obw(0x0E, q[3]);
                } else {
                    obw(0x0E, ob(0x0E) - 1);
                    if (!ob(0x0E)) {
                        p += 4;
                        continue;
                    }
                }
            }
            draw(q[1] | q[2] << 8);
            break;
        }
        if (op == 5) {
            if (!ob(0x0E)) {
                obw(0x0E, q[1]);
                break;
            }
            obw(0x0E, ob(0x0E) - 1);
            if (ob(0x0E)) {
                break;
            }
            p += 2;
            continue;
        }
        if (op == 6) {
            animate_obj_upload(q);
            p += 8;
            continue;
        }
        break;
    }
    obw16(0x0B, p);
}

/* C2:1CB8: the 1536x1024 world wrap. */
static void wrap(void)
{
    int x = (int16_t)ob16(0x14);
    if (x < 0) {
        x += 0x600;
    } else if (x >= 0x600) {
        x -= 0x600;
    }
    obw16(0x14, (unsigned)x);
    obw16(0x18, ob16(0x18) & 0x3FF);
}

/* C2:0F38: 16.16 motion, with wrapping left to the caller. */
INLINE void advance_position(void)
{
    obw32(0x12, ob32(0x12) + ob32(0x1A));
    obw32(0x16, ob32(0x16) + ob32(0x1E));
}

static void move(void)
{
    advance_position();
    wrap();
}

/* C2:1759 then C2:1784: the integer step a pan accumulator yields. */
static void pan_reset(unsigned off)
{
    obw16(off + 2, ((ob16(off + 2) & 0x8000) && ob16(off)) ? 0xFFFF : 0);
}

static int pan_step(unsigned off)
{
    uint32_t v = ob32(off);
    unsigned high =
        (ob16(off + 2) & 0x8000) ? (unsigned)((-(int32_t)v) >> 16) & 0xFFFF : ob16(off + 2);
    return high ? (int)(int8_t)ob(off + 2) : 0;
}

/* C2:0568 / C2:066C: scroll BG1/BG2 (layer 1/2) and their tile columns. */
static void scroll_layer(unsigned layer, int axis, int d)
{
    unsigned reg = (axis ? 0x26 : 0x20) + (layer - 1) * 2, size = axis ? 0x400 : 0x600;
    int v = (int)rd16(reg) + d;
    v %= (int)size;
    if (v < 0) {
        v += (int)size;
    }
    wr16(reg, (unsigned)v);
    wr16((axis ? 0xE7 : 0xE3) + (layer - 1) * 2, (unsigned)v >> 3);
}

static int bg3_locked(void)
{
    return (rd(OW_STORY_FLAGS) & 0x10) || (rd(OW_STORY_FLAGS + 3) & 0x20) ||
           (rd(OW_STORY_FLAGS + 8) & 0x02);
}

/* Shared frame counter of ops 31/32/38/39/51: +0A loads, then counts down. */
static int counter(unsigned frames, int clear)
{
    if (!ob(0x0A)) {
        obw(0x0A, frames);
        if (clear) {
            obw32(0x12, 0);
            obw32(0x16, 0);
        }
        return 1;
    }
    obw(0x0A, ob(0x0A) - 1);
    return ob(0x0A) != 0;
}

static void audio(unsigned cmd, unsigned a, unsigned b, unsigned c)
{
    uint8_t *q;
    if (A->audio_count >= WORLD_AMBIENT_AUDIO) {
        return;
    }
    q = A->audio[A->audio_count++];
    q[0] = (uint8_t)cmd;
    q[1] = (uint8_t)a;
    q[2] = (uint8_t)b;
    q[3] = (uint8_t)c;
}

#include "world_ambient_ops.inc"

/* C2:3772/37A1 and3D9C/3DC1: in event mode the original party objects
   run the scripts named by08. A52 ends only that inline script. */
static void event_member(unsigned slot)
{
    if (slot >= 3) {
        return;
    }
    if (rd(OW_EVENT_MODE) != rd(OW_EVENT_MODE_SEEN)) {
        obw(2, 0);
    }
    if (!ob(2)) {
        unsigned address = rd16(OW_MEMBER_SCRIPT + slot * 2);
        if (!address) {
            return;
        }
        obw16(7, address);
        obw(9, 0x7F);
        obw(10, 0);
        obw(2, 1);
        run_script();
        carry = 0;
        return;
    }
    if (ob(2) == 1) {
        run_script();
        if (carry) {
            obw(2, 2);
        }
        carry = 0;
        wr16(OW_MEMBER_X + slot * 4, ob16(0x14));
        wr16(OW_MEMBER_Y + slot * 4, ob16(0x18));
    }
}

/* C2:2194/21F8: the rate is a byte timer; down frees one visit after
   reaching zero. Layer bits remain set when the size reaches zero. */
static void mosaic(unsigned cls)
{
    unsigned up = cls == CLASS_MOSAIC_UP;
    if (!ob(2)) {
        pc = ob16(7);
        obw(2, 1);
        wr(OW_MOSAIC, rd(OW_MOSAIC) | sb(1));
        if (!sb(2)) {
            wr(OW_MOSAIC, up ? rd(OW_MOSAIC) | 0xF0 : rd(OW_MOSAIC) & 15);
            carry = 1;
            return;
        }
        obw(10, sb(2));
        obw(3, 0);
    }
    if (ob(3) < ob(10)) {
        return;
    }
    obw(3, 0);
    if (up) {
        wr(OW_MOSAIC, rd(OW_MOSAIC) + 0x10);
        if ((rd(OW_MOSAIC) & 0xF0) == 0xF0) {
            carry = 1;
        }
    } else if (!(rd(OW_MOSAIC) & 0xF0)) {
        carry = 1;
    } else {
        wr(OW_MOSAIC, rd(OW_MOSAIC) - 0x10);
    }
}

/* C2:7702 and C2:77F2 keep the subpixels in their original object fields. */
static void fractional_drift(unsigned cls)
{
    if (!ob(2)) {
        obw(2, 1);
        obw32(0x1A, cls == CLASS_DRIFT2 ? 0xFFFC8931u : 0xFFEEADF4u);
        obw32(0x1E, cls == CLASS_DRIFT2 ? 0x00020000u : 0xFFF60000u);
    }
    obw16(0x14, rd16(OW_BG3_SCROLL_X));
    obw16(0x18, rd16(OW_BG3_SCROLL_Y));
    advance_position();
    wr16(OW_BG3_SCROLL_X, ob16(0x14));
    wr16(OW_BG3_SCROLL_Y, ob16(0x18));
}

/* Each BG3 drift class consumes the same pending camera step. */
static void drift(unsigned cls)
{
    if (rd(OW_EPOCH_FLAGS) & 0x10) {
        return;
    }
    if (cls == CLASS_DRIFT2 || cls == CLASS_DRIFT4) {
        fractional_drift(cls);
    } else {
        obw16(0x22, ob16(0x22) + 1);
        if (!(ob16(0x22) & 3)) {
            wr16(OW_BG3_SCROLL_X, rd16(OW_BG3_SCROLL_X) - 1);
        }
        if (!(ob16(0x22) & (cls == CLASS_DRIFT0 ? 7 : 3))) {
            wr16(OW_BG3_SCROLL_Y, rd16(OW_BG3_SCROLL_Y) + 1);
        }
    }
    wr16(OW_BG3_SCROLL_X, rd16(OW_BG3_SCROLL_X) + rd16(OW_CAMERA_STEP_X));
    wr16(OW_BG3_SCROLL_Y, rd16(OW_BG3_SCROLL_Y) + rd16(OW_CAMERA_STEP_Y));
    /* C2:7627: the wave window moves two bytes per pixel, wrapped to 64 words. */
    if (cls == CLASS_DRIFT1) {
        A->wave_top = (uint8_t)((A->wave_top + rd16(OW_CAMERA_STEP_Y)) & 63);
    }
    wr16(OW_CAMERA_STEP_X, 0);
    wr16(OW_CAMERA_STEP_Y, 0);
}

/* C2:7652 (600 A.D.): word k = $24 + S(p+16k)/4, S = C2:225E. */
static void wave(void)
{
    unsigned k, p;
    if (rd(OW_FORCED_BLANK) & 0x80) {
        A->wave_active = WORLD_WAVE_NONE;
        return;
    }
    if (rd(OW_EPOCH_FLAGS) & 0x10) {
        return;
    }
    if (!ob(0x02)) {
        obw(0x02, 1);
        obw16(0x22, 0);
        A->wave_top = 0;
    }
    p = ob16(0x22);
    obw16(0x22, p + 1);
    for (k = 0; k < 64; k++) {
        A->wave[k] =
            (int16_t)(rd16(OW_BG3_SCROLL_X) + (unsigned)(world_ambient_sine(p + k * 16) >> 2));
    }
    A->wave_active = WORLD_WAVE_MIST;
}

/* C2:7759 (2300 A.D.): the haze's even lines keep $24, and each odd line adds
   the sine of the next angle. The angle of the first moves four units a frame. */
static void ripple(void)
{
    enum { ANGLE_STEP = 4 };

    if (rd(OW_FORCED_BLANK) & 0x80) {
        A->wave_active = WORLD_WAVE_NONE;
        return;
    }
    if (rd(OW_EPOCH_FLAGS) & 0x10) {
        return;
    }
    if (!ob(0x02)) {
        obw(0x02, 1);
        obw16(0x22, 0);
    }
    A->ripple_angle = (uint16_t)ob16(0x22);
    obw16(0x22, A->ripple_angle + ANGLE_STEP);
    A->wave_active = WORLD_WAVE_RIPPLE;
}

int world_ambient_ripple(const WorldAmbient *a, unsigned line)
{
    return line & 1 ? world_ambient_sine(a->ripple_angle + line / 2) : 0;
}

#include "world_ambient_palette.inc"

void world_ambient_begin(WorldAmbient *a, unsigned era, uint8_t flags, int camera_x, int camera_y,
                         const uint8_t *global, const uint8_t party[3])
{
    uint8_t rng = a->block.globals[OW_RANDOM_INDEX - OW_GLOBALS];
    unsigned i;
    memset(a, 0, sizeof(*a));
    if (era >= CT_WORLD_AMBIENT_ERAS || !ct_world_ambient[era].script) {
        return;
    }
    A = a;
    a->era = (uint8_t)era;
    a->active = 1;
    a->intro = (uint8_t)((flags & 0x80) != 0);
    a->block.globals[OW_RANDOM_INDEX - OW_GLOBALS] = rng;
    memcpy(a->party, party, 3);
    a->song_lock = global[STORY_SONG_HELD];
    load_obj_palettes(a, global);
    wr16(OW_LOCATION, 0x1F0 + era);
    wr(OW_ARRIVAL, flags);
    wr(OW_EPOCH_FLAGS, a->intro ? 0x80 : 0);
    wr(OW_STORY, global[STORY_CHAPTER]);
    for (i = 0; i < 16; i++) {
        wr(OW_STORY_FLAGS + i, global[STORY_WORLD_FLAGS + i]);
    }
    for (i = 0; i < 2; i++) {
        wr16(OW_BG1_SCROLL_X + i * 2, (unsigned)camera_x);
        wr16(OW_BG1_SCROLL_Y + i * 2, (unsigned)camera_y);
        wr16(OW_BG1_COLUMN + i * 2, (unsigned)camera_x >> 3);
        wr16(OW_BG1_ROW + i * 2, (unsigned)camera_y >> 3);
    }
    wr(OW_FORCED_BLANK, a->intro ? 0x80 : 0);
    wr(OW_BRIGHTNESS, a->intro ? 0 : 15);
    wr(OW_MAIN_LAYERS, 0x17);
    wr(OW_SUB_LAYERS, 0x13);
    /* The world loader starts $7F:0400 in the first general slot. */
    store16(object_at(LOW_SLOTS), CLASS_VM);
    script_set(object_at(LOW_SLOTS), SCRIPT_BASE, 0x7F);
}

void world_ambient_end(WorldAmbient *a)
{
    a->active = 0;
    a->sprite_count = 0;
}

int world_ambient_has_party(const WorldAmbient *a)
{
    unsigned index;
    for (index = 0; index < OW_OBJECT_COUNT; index++) {
        if (load16(a->block.objects + index * OBJ_SIZE) == 0x3404) {
            return 1;
        }
    }
    return 0;
}

void world_ambient_party_update(WorldAmbient *a, const uint8_t party[3])
{
    unsigned i;
    if (!a->active) {
        return;
    }
    for (i = 0; i < 3; i++) {
        if (a->party[i] != party[i]) {
            a->party[i] = party[i];
            if (party[i] < 7) {
                memcpy(a->block.palette_staging[PARTY_PALETTE_ROW + i],
                       ct_world_party_palette + party[i] * 8, 16);
            }
            ++a->palette_serial[12 + i];
        }
    }
}

void world_ambient_bind_maps(WorldAmbient *a, const uint16_t *first, const uint16_t *second,
                             uint16_t *storage)
{
    if (!a->active || !first || !second || !storage) {
        return;
    }
    memcpy(storage, first, 6144 * sizeof(*storage));
    memcpy(storage + 6144, second, 6144 * sizeof(*storage));
    a->maps = storage;
}

unsigned world_ambient_property(const WorldAmbient *a, int col, int row)
{
    unsigned block, value;
    if (!a->maps) {
        return 0;
    }
    col %= 192;
    if (col < 0) {
        col += 192;
    }
    row &= 127;
    block = a->maps[6144 + (unsigned)(row >> 1) * 96 + (unsigned)(col >> 1)] & 255;
    value = ct_world_ambient[a->era].property_blocks[block * 2 + (row & 1)];
    return col & 1 ? value & 15 : value >> 4;
}

uint8_t world_ambient_read(WorldAmbient *a, unsigned address)
{
    A = a;
    return (uint8_t)rd(address & 0xFFFF);
}

void world_ambient_write(WorldAmbient *a, unsigned address, uint8_t value)
{
    A = a;
    wr(address & 0xFFFF, value);
}

int world_ambient_start_script(WorldAmbient *a, unsigned address, unsigned bank)
{
    unsigned index;
    uint8_t *previous = obj, *result;
    if (!a->active || (bank != 0x7F && bank != 0xC2)) {
        return 0;
    }
    if (bank == 0x7F &&
        (address < SCRIPT_BASE || address - SCRIPT_BASE >= ct_world_ambient[a->era].script_size)) {
        return 0;
    }
    /* The new object inherits the lead's record, or the era script's. */
    A = a;
    obj = object_at(LOW_SLOTS);
    for (index = 0; index < OW_OBJECT_COUNT; index++) {
        if (load16(object_at(index)) == 0x3404) {
            obj = object_at(index);
            break;
        }
    }
    result = spawn(CLASS_VM, 0);
    if (result) {
        script_set(result, address, bank);
    }
    obj = previous;
    return result != 0;
}

void world_ambient_tick(WorldAmbient *a, int camera_x, int camera_y)
{
    unsigned index;
    if (!a->active) {
        return;
    }
    A = a;
    if (!a->intro && !world_ambient_vehicle_mode(a) && world_ambient_has_party(a)) {
        /* The party's camera is BG2, the land. 12000 B.C.'s clouds are BG1
           and keep the lead class 7849 gives them. */
        int dx = camera_x - (int)rd16(OW_BG2_SCROLL_X), dy = camera_y - (int)rd16(OW_BG2_SCROLL_Y);
        unsigned i;
        wr16(OW_CAMERA_STEP_X, rd16(OW_CAMERA_STEP_X) + (unsigned)dx);
        wr16(OW_CAMERA_STEP_Y, rd16(OW_CAMERA_STEP_Y) + (unsigned)dy);
        for (i = 0; i < 2; i++) {
            int x = i ? camera_x : (int)rd16(OW_BG1_SCROLL_X) + dx,
                y = i ? camera_y : (int)rd16(OW_BG1_SCROLL_Y) + dy;
            x %= 0x600;
            if (x < 0) {
                x += 0x600;
            }
            y %= 0x400;
            if (y < 0) {
                y += 0x400;
            }
            wr16(OW_BG1_SCROLL_X + i * 2, (unsigned)x);
            wr16(OW_BG1_SCROLL_Y + i * 2, (unsigned)y);
            wr16(OW_BG1_COLUMN + i * 2, (unsigned)x >> 3);
            wr16(OW_BG1_ROW + i * 2, (unsigned)y >> 3);
        }
    }
    a->sprite_count = 0;
    a->audio_count = 0;
    /* C2:051D: every slot in order; a new object in a later slot runs too. */
    for (index = 0; index < OW_OBJECT_COUNT; index++) {
        uint8_t *o = a->block.objects + index * OBJ_SIZE;
        unsigned cls = load16(o);
        if (!cls) {
            continue;
        }
        if (gauge_running() && !gauge_owned(index)) {
            continue;
        }
        obj = o;
        carry = 0;
        if (gauge_class(cls)) {
            store16(o + 3, load16(o + 3) + 1);
            continue;
        }
        switch (cls) {
        case CLASS_VM:
            run_script();
            break;
        case CLASS_DRIFT0:
        case CLASS_DRIFT1:
        case CLASS_DRIFT2:
        case CLASS_DRIFT4:
            drift(cls);
            break;
        case 0x7849: /* The world-5 flyover nudges BG1 every fourth visit. */
            obw(0x22, ob(0x22) + 1);
            if (!(ob(0x22) & 3)) {
                wr(OW_SCRATCH, 1);
                wr(OW_SCRATCH + 0x01, 1);
                scroll_layer(1, 0, 1);
            }
            break;
        case CLASS_WAVE:
            wave();
            break;
        case CLASS_RIPPLE:
            ripple();
            break;
        case CLASS_PALETTE:
            palette_row();
            break;
        case CLASS_PALETTE_FADE:
            palette_fade();
            break;
        case CLASS_FADE_OUT:
            fade_out();
            break;
        case CLASS_FADE_IN:
            fade_in();
            break;
        case CLASS_MOSAIC_UP:
        case CLASS_MOSAIC_DOWN:
            mosaic(cls);
            break;
        case 0x3404:
            if (rd(OW_EVENT_MODE) == 1) {
                event_member(0);
            } else {
                vehicle_member(0);
            }
            break;
        case 0x3AE2:
            if (rd(OW_EVENT_MODE) == 1) {
                event_member(ob(0x24));
            } else {
                vehicle_member(ob(0x24));
            }
            break;
        case 0x309E:
            (void)board_manager(a);
            break;
        case 0x42DD:
            carry = (uint8_t)epoch_tick(a, obj);
            break;
        case 0x495E:
            carry = (uint8_t)epoch_shadow_tick(a, obj);
            break;
        case 0x49CF:
            carry = (uint8_t)black_omen_tick(a);
            break;
        case 0x4CC5:
            carry = (uint8_t)dactyl_tick(a, obj);
            break;
        case 0x504B:
            carry = (uint8_t)dactyl_shadow_tick(a, obj);
            break;
        case 0x5097:
            carry = (uint8_t)dactyl_mate_tick(a, obj);
            break;
        case 0x5494:
            carry = (uint8_t)dactyl_mate_shadow_tick(a, obj);
            break;
        default:
            break; /* native-owned or the 600 A.D. wave */
        }
        /* A finished ambient child does not finish the active event cell.
           C2:32B7 observes1B43; unrelated birds/fades share this VM class. */
        if (carry) {
            store16(o, 0);
        } else {
            store16(o + 3, load16(o + 3) + 1);
        }
    }
    gauge_screen_tick();
    vehicle_gauge_tick();
}

int world_ambient_camera_x(const WorldAmbient *a)
{
    return (int)world_ambient_word(a, OW_BG2_SCROLL_X);
}

int world_ambient_camera_y(const WorldAmbient *a)
{
    return (int)world_ambient_word(a, OW_BG2_SCROLL_Y);
}

int world_ambient_bg3_x(const WorldAmbient *a)
{
    return (int16_t)world_ambient_word(a, OW_BG3_SCROLL_X);
}

int world_ambient_bg3_y(const WorldAmbient *a)
{
    return (int16_t)world_ambient_word(a, OW_BG3_SCROLL_Y);
}

void world_ambient_load_black(WorldAmbient *a)
{
    a->direct_page[OW_FORCED_BLANK] = 0x80;
    a->direct_page[OW_BRIGHTNESS] = 0;
}

unsigned world_ambient_brightness(const WorldAmbient *a)
{
    return (a->direct_page[OW_FORCED_BLANK] & 0x80) ? 0 : a->direct_page[OW_BRIGHTNESS] & 15;
}

uint8_t world_ambient_color_math(const WorldAmbient *a)
{
    return a->direct_page[OW_COLOR_MATH];
}

uint8_t world_ambient_main_layers(const WorldAmbient *a)
{
    return a->direct_page[OW_MAIN_LAYERS];
}

uint8_t world_ambient_sub_layers(const WorldAmbient *a)
{
    return a->direct_page[OW_SUB_LAYERS];
}

uint8_t world_ambient_color_control(const WorldAmbient *a)
{
    return a->direct_page[OW_COLOR_CONTROL];
}

/* C2:029B writes47|80,49|40,48|20 to COLDATA: blue,green,red. */
uint16_t world_ambient_fixed_color(const WorldAmbient *a)
{
    const uint8_t *d = a->direct_page;
    return (uint16_t)((d[OW_FIXED_RED] & 31) | ((d[OW_FIXED_GREEN] & 31) << 5) |
                      ((d[OW_FIXED_BLUE] & 31) << 10));
}

int world_ambient_math_windowed(const WorldAmbient *a)
{
    enum { MATH_REGION = 0x30, MATH_INSIDE = 0x10 };

    return (a->direct_page[OW_COLOR_CONTROL] & MATH_REGION) == MATH_INSIDE &&
           !world_ambient_map_masked(a);
}

int world_ambient_map_masked(const WorldAmbient *a)
{
    enum { MASK_BG1_BG2 = 0x88 };

    return (a->direct_page[OW_BG12_WINDOW] & MASK_BG1_BG2) == MASK_BG1_BG2;
}

const WorldLight *world_ambient_light(const WorldAmbient *a, unsigned index)
{
    static const uint8_t window[WORLD_LIGHTS] = {0x20, 0x80};
    static const uint8_t channel[WORLD_LIGHTS] = {HDMA_CHANNEL_1, HDMA_CHANNEL_2};

    if (!(world_ambient_math_windowed(a) || world_ambient_map_masked(a)) ||
        a->effects.light[index].shape == WORLD_LIGHT_NONE ||
        !(a->direct_page[OW_HDMA_ENABLE] & channel[index]) ||
        !((a->direct_page[OW_COLOR_WINDOW] | a->direct_page[OW_BG12_WINDOW]) & window[index])) {
        return 0;
    }
    return a->effects.light + index;
}

int world_ambient_sway(const WorldAmbient *a, unsigned line)
{
    enum { STRENGTH = 4 };

    if (!(a->direct_page[OW_HDMA_ENABLE] & HDMA_CHANNEL_3)) {
        return 0;
    }
    return (world_ambient_sine(a->effects.sway_angle + line * SWAY_ANGLE_STEP) * STRENGTH) >> 8;
}

int world_ambient_swell(const WorldAmbient *a, unsigned line)
{
    enum { LAST_LINE = 222 };

    const WorldEffects *e = &a->effects;
    unsigned delay = line < LAST_LINE ? LAST_LINE - line : 0;
    unsigned strength = 0;

    while (strength < e->swell_strength && e->swell_age[strength] >= delay) {
        strength++;
    }
    return (world_ambient_sine(e->swell_angle - delay * SWELL_ANGLE_STEP) * (int)strength) >> 8;
}

const uint16_t *world_ambient_palette_row(const WorldAmbient *a, unsigned row)
{
    return a->block.palette_staging[row & 15];
}
