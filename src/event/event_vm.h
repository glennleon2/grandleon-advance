#ifndef CHRONO_ADVANCE_EVENT_VM_H
#define CHRONO_ADVANCE_EVENT_VM_H
#include <stdint.h>
#include "story_state.h"

/* Character names take six letters, the Chrono Trigger DS limit (the SNES
   allows five); the 8-byte name records already hold six and a terminator. */
enum { EVENT_NAME_MAX = 6 };

/* The eighth name at $7E:2C23 + 6 * 7: the time machine's, set at new game. */
#define EVENT_EPOCH_NAME "Epoch"

enum { EVENT_EPOCH_NAME_SLOT = 7 };

/* Guardia Forest's original program uses all 64 object slots. Keep the
   controller bits in ARM-sized words so the hot scheduler needs no 64-bit
   helpers on ARM7TDMI. */
enum {
    EVENT_MAX_ACTORS = 64,
    EVENT_ACTOR_WORDS = 2,
    EVENT_MAX_CHOICES = 4,
    EVENT_TEXT_CAPACITY = 2048
};

/* The handheld host supplies these two missing SNES face buttons when a
   field activity needs them. Physical GBA L/R keep their own meanings. */
enum { EVENT_KEY_X = 0x0400, EVENT_KEY_Y = 0x0800 };

/* Optional field-host hook: commit priorities at their source writer, never
   by sampling the actor's tile again while drawing it. */
enum {
    EVENT_PRIORITY_MOVE,
    EVENT_PRIORITY_PLACE,
    EVENT_PRIORITY_SET,
    EVENT_PRIORITY_RESTORE,
    EVENT_PRIORITY_VELOCITY
};

typedef struct EventActor {
    int16_t x, y; /* Full original map pixels; sprite anchor is the feet. */
    int16_t target_x, target_y;
    int32_t fixed_x, fixed_y; /* Original 12.4 coordinate words; Y is one subpixel above feet. */
    int16_t velocity_x, velocity_y;
    uint16_t vector_frames;
    uint16_t sprite;
    uint8_t facing, visible, defined, dead, positioned; /* Original raw: U,D,L,R = 0,1,2,3. */
    uint8_t animation, animation_mode, frame, move_speed, moving;
    uint8_t animation_saved;   /* AC holds an assembly without discarding $1680. */
    uint8_t animation_repeats; /* mode2 plays a finite count, then restores the prior animation. */
    uint16_t animation_tick;
    uint8_t priority;
    uint8_t solid, talkable, result, cadence;
    uint8_t palette; /* Source palette row, independent of the host OBJ cache. */
    /* $7F0B00: 0x80 lets a burst cross tiles freely (vector moves); any other
       nonzero value only for its first frame (moves toward a target). */
    uint8_t cross;
    uint8_t result_high; /* High byte of the source result word at $7F0A81. */
} EventActor;

typedef struct EventThread {
    uint16_t pc, returns[8];
    uint8_t priority, wait, active, wait_object, wait_priority, text_latch;
    uint8_t move_latch, invoke_disabled, cadence_left;
    uint8_t caller; /* the object whose call started this function, plus 1; 0 for none */
    uint16_t animation_wait;
    uint8_t animation_latch;
    uint8_t animation_base, animation_base_mode;
    uint8_t builtin;
} EventThread;

typedef struct EventProgram {
    uint16_t scene, script, size;
    uint8_t actor_count;
    const uint16_t *functions; /* actor_count * 16 original slot addresses. */
    const uint8_t *body;
} EventProgram;

typedef struct EventTextRecord {
    uint32_t key;
    uint32_t offsets[2];
} EventTextRecord;

typedef struct EventEffect {
    uint8_t opcode, args[8], actor;
    /* Full original operands, including inline blobs larger than args[]. */
    const uint8_t *source;
    uint16_t length, source_pc;
} EventEffect;

typedef struct EventPalette {
    const uint16_t *source;
    uint16_t colors[16];
    uint32_t revision;
    uint16_t source_key;
    uint8_t group;  /* NPC source0, PC1..4, explicit source slots10..17 hex. */
    uint8_t weapon; /* the item whose colours 13-15 hold, 0 before the first load */
} EventPalette;

typedef struct EventPaletteRotation {
    uint8_t kind, row, start, span, rate, counter;
} EventPaletteRotation;

typedef struct EventShopCatalog {
    uint8_t count, items[32];
} EventShopCatalog;

typedef struct EventItemInfo {
    uint16_t price;
    uint8_t flags, equip_mask, item_class;
} EventItemInfo;

/* data/restored-items.json: items the original holds but never gives out.
   Relic's own CC:052C record is empty; each drop row is {enemy, item}. */
enum { RESTORED_RELIC = 0xB8 };

extern const uint8_t event_relic_record[4];
extern const uint8_t event_restored_drops[][2];
extern const unsigned event_restored_drop_count;

/* Generated from data/event-memory.json; shared with the static flag audit. */
enum {
    EVENT_MEMORY_SYSTEM,
    EVENT_MEMORY_GLOBAL,
    EVENT_MEMORY_LOCAL,
    EVENT_MEMORY_SCREEN_CHANNELS,
    EVENT_MEMORY_ACTOR_RESULT
};

typedef struct EventMemoryRegion {
    uint32_t address;
    uint16_t size, offset;
    uint8_t storage;
} EventMemoryRegion;

extern const EventMemoryRegion event_memory_regions[];
extern const unsigned event_memory_region_count;

/* Order matches tools/event_services.py FF_ACTIONS; data/event-services.json
   assigns each selector and generates the table. */
enum {
    EVENT_FF_FAULT,
    EVENT_FF_CREDITS,
    EVENT_FF_TITLE,
    EVENT_FF_SEQUENCE,
    EVENT_FF_TUNNEL,
    EVENT_FF_SCREEN,
    EVENT_FF_WIPE,
    EVENT_FF_RESET,
    EVENT_FF_TEARDOWN,
    EVENT_FF_CLEAR_FLAG,
    EVENT_FF_PULSE,
    EVENT_FF_COMPLETE
};

extern const uint8_t event_ff_actions[256];

enum { EVENT_TILE_TRACKS = 12 };

enum { EVENT_TRANSITION_IMMEDIATE = 1, EVENT_TRANSITION_FADE = 2 };

enum {
    EVENT_RECORDS_SCRATCH = 0x3000,
    EVENT_FIELD_TM = 0x3180,
    EVENT_FIELD_TS,
    EVENT_FIELD_TMW,
    EVENT_FIELD_TSW,
    EVENT_PALETTE_BASE = 0x3200
};

extern const uint8_t event_map_palette_seeds[91][72], event_scene_palette_ids[512];

typedef struct EventMapPaletteSequence {
    const uint16_t *colors;
    const uint8_t *order;
    uint8_t count, phases;
} EventMapPaletteSequence;

extern const EventMapPaletteSequence event_map_palette_sequences[91][6];
extern const uint16_t event_map_palette_initial[91][128];
extern const uint8_t event_scene_movement_boxes[512][4];
extern const uint8_t event_scene_display_seeds[512][3];

enum EventShopResult {
    EVENT_SHOP_NONE,
    EVENT_SHOP_OK,
    EVENT_SHOP_NO_GOLD,
    EVENT_SHOP_FULL,
    EVENT_SHOP_NOT_HELD,
    EVENT_SHOP_PROTECTED,
    EVENT_SHOP_INVALID
};

typedef struct EventVm {
    uint8_t system[0x4000], global[0x200], local[0x200];
    EventActor actors[EVENT_MAX_ACTORS];
    EventThread threads[EVENT_MAX_ACTORS];
    const EventProgram *program;
    uint32_t frame, instructions, text_table;
    uint32_t field_dispatch_mask[EVENT_ACTOR_WORDS];
    uint16_t scene, keys, previous_keys;
    uint8_t actor_count, player_actor, party_actors[3], player_locked;
    uint8_t dialogue_active, dialogue_actor, dialogue_choice, choice_first, choice_last,
        choice_line;
    uint8_t dialogue_index, dialogue_op;
    const char *dialogue_source;
    char dialogue_text[EVENT_TEXT_CAPACITY]; /* Current original page, substitutions resolved. */
    uint16_t dialogue_offset;
    uint8_t pending_transition,
        transition_facing; /* complete source arrival byte, including movie bit7 */
    uint16_t transition_scene;
    int16_t transition_x, transition_y;
    uint8_t fault, fault_opcode, fault_actor;
    uint8_t choice_columns; /* How the window arranges the answers: 1, or 2 to a row. */
    uint16_t fault_pc;
    uint8_t effect_kind, effect_args[8], audio_command, audio_args[3];
    /* Native sound driver's output ports1/3, published before each field tick. */
    uint8_t audio_ports[2];
    uint32_t effect_serial, audio_serial;
    EventEffect effects[32];
    EventPalette palettes[EVENT_MAX_ACTORS];
    EventPaletteRotation palette_rotations[8];
    uint8_t palette_count, palette_refs[EVENT_MAX_ACTORS];
    /* special_active:1 name,2 shop,3 save,4 party,5 load,6 title sequence,
       7 cold reset,8 staff credits.
       A sequence host resets field ownership instead of closing/resuming. */
    uint8_t effect_count, special_active, special_arg;
    uint8_t special_result;
    /* Up to EVENT_NAME_MAX letters and a terminator. */
    char names[8][8];
    uint16_t dialogue_number; /* Byte offset into the numeric substitutions at $0200. */
    /* Keep host-only hooks after the source-addressed data/debugger pages. */
    void (*priority_commit)(void *context, unsigned actor, unsigned operation);
    void *priority_context;
    /* C0/ACFD consults the separate mover-solid property, not the player's
       slope/plane probe. Called only while issuing a velocity burst. */
    int (*mover_blocked)(void *context, int32_t fixed_x, int32_t fixed_y);
    void *mover_context;
    int16_t arrival_x, arrival_y;
    uint8_t party_code[136];
    uint16_t party_clear_serial;
    /* Original FE's countdown, eight8.8 values and eight8.8 deltas at
       7F:1CE8..1D08. This sparse service needs33 bytes, no WRAM image. */
    uint8_t screen_channels[33];
    /* Last nonzero DS item selected for the field message name stream. */
    uint16_t dream_text_item;
    /* The locals that hold the lead's published tile (LEAD_TILE_SCENES in
       event_vm.c), and the visits left before that copy goes stale. */
    uint8_t lead_tile_x, lead_tile_y, lead_tile_visits;
    /* White added to the screen by a save point's flash, 0..31 (DIV-014). */
    uint8_t save_flash;
    /* The body offset of a jingle its notice has already played, or 0. */
    uint16_t notice_sound_pc;
} EventVm;

extern const EventProgram event_programs[];
extern const unsigned event_program_count;
extern const uint8_t event_text_data[];
extern const uint16_t event_text_roots[];
extern const uint16_t event_text_lookup[];
extern const EventTextRecord event_texts[];
extern const unsigned event_text_count;
extern const char *const event_treasure_messages[3];
extern const uint8_t event_random_table[256];
extern const uint8_t event_party_code[136];
extern const uint16_t *const event_animation_ticks[512];
extern const uint16_t event_sprite_palette_keys[512]; /* Original sprite header palette IDs. */

enum { EVENT_BIT_CLEAR_OFFSET = 8, EVENT_BIT_MASK_ROM_BYTES = 224 };

extern const uint8_t event_bit_masks[EVENT_BIT_MASK_ROM_BYTES]; /* C0:FF20..FFFF. */
extern const uint8_t event_mover_table[0x600]; /* Original F300 atan, F700 facing, F800 sine. */
extern const EventShopCatalog event_shops[24];
/* The stock of a shop opcode's operand, or 0. */
const EventShopCatalog *event_shop_catalog(unsigned shop);
/* Whether an ordinary shop buys the item. */
int event_item_sellable(unsigned item);
extern const EventItemInfo event_items[256];

/* Source view origin in map pixels on one axis (0 = x, 1 = y): the
   coarse tile in $1D0A/$1D0E and the fine scroll beside it. */
static inline int event_source_camera(const EventVm *v, unsigned axis)
{
    return v->system[0x1d0a + axis * 4] * 8 + (v->system[0x1d93 + axis * 3] & 7);
}

void event_init(EventVm *vm);
int event_enter(EventVm *vm, uint16_t scene, int16_t x, int16_t y, uint8_t facing);
void event_tick(EventVm *vm, uint16_t keys);
void event_palette_tick(EventVm *vm);
void event_battle_palette_begin(EventVm *vm);

/* Load a weapon's colours into an OBJ row's base and live words. */
enum { EVENT_WEAPON_COLOUR_FIRST = 13, EVENT_WEAPON_COLOURS = 3 };

void event_palette_weapon(EventVm *vm, unsigned row, unsigned weapon,
                          const uint16_t colours[EVENT_WEAPON_COLOURS]);
void event_battle_palette_swap(EventVm *vm);
int event_activate(EventVm *vm, uint8_t object);
int event_invoke(EventVm *vm, uint8_t object, uint8_t fn);
int event_touch(EventVm *vm, uint8_t object);
void event_set_player(EventVm *vm, int16_t x, int16_t y, uint8_t facing);
#ifdef CTA_DEVELOPER_MENU
/* Prepare a synthetic lab actor with the ordinary sprite and palette loader. */
void event_battle_lab_actor(EventVm *vm, unsigned object, unsigned sprite, int pc, int x, int y);
#endif
void event_move_player(EventVm *vm, int16_t dx, int16_t dy, uint8_t facing);
void event_move_player_fixed(EventVm *vm, int32_t dx, int32_t dy, uint8_t facing);
void event_dialogue_advance(EventVm *vm);
/* Open the source Arena choice at the End of Time gate. */
int event_arena_gate(EventVm *vm);
int event_dialogue_auto(const EventVm *vm);
/* Move the choice up (-1) or down (1) a row of answers. */
void event_dialogue_choose(EventVm *vm, int delta);
/* Move the choice to the answer beside it, where two stand in a row. */
void event_dialogue_choose_beside(EventVm *vm);
/* Choice operands belong to the final original text page, even when the
   opcode opens earlier descriptive pages of the same message. */
int event_dialogue_choice_page(const EventVm *vm);
void event_special_close(EventVm *vm);
/* Transfer an Arena prize when the destination inventory has space. */
int event_arena_award(EventVm *vm);
/* The same behind an Arena page that has named the prize: without a notice, and the page
   still belongs to the object that opened it. */
void event_arena_collect(EventVm *vm);
/* Put the Arena's monster in its pen when its trip ends during a visit. The party stays
   where it is. Returns 1 when the monster has come back. */
int event_arena_monster_home(EventVm *vm);
/* Return the solo entry fee when the preparation screen is canceled. */
void event_arena_refund(EventVm *vm);
/* Test whether an item can be accepted as an Arena wager. */
int event_arena_can_receive(const EventVm *vm, unsigned item);
/* Settle one agreed wager through the ordinary inventory. */
void event_arena_exchange(EventVm *vm, unsigned item, int won);
/* Transfer legacy Arena prize counts into the normal bag. */
void event_arena_migrate_equipment(EventVm *vm);
/* Rebind a stable field formation after an ordinary roster reorder. Returns
   zero when this location has no initialized actor for an active member. The
   overworld's ambient objects read the roster directly and need no binding. */
int event_party_rebind(EventVm *vm);
/* Sets the recruited bit ($29AF) of every member in the roster. */
void event_roster_mark_recruited(EventVm *vm);
/* C0:7170: an object the allocator activates uploads its palette again,
   unless an active object already holds the same one. */
void event_object_activated(EventVm *vm, unsigned object);
/* Object 0's function 1, which restores what a room shows and plays. */
void event_run_room_function(EventVm *vm);
/* The party menu or the member exchange closed: the room shows what fits the new party. */
void event_menu_return(EventVm *vm);
void event_battle_return(EventVm *vm);
/* Put an object's feet on a map pixel, as opcode 8B does for a tile. */
void event_place_object(EventVm *vm, unsigned object, int x, int y);
/* Original F5:F000 treasure payload and DE:FF00 award window. */
void event_treasure_award(EventVm *vm, unsigned payload, int empty);
/* Nonzero when the page on screen is one line centred with leading spaces,
   as the SNES writes treasure, gold, recovery and theft notices, including
   a notice page that follows spoken pages in the same message. */
int event_dialogue_is_notice(const EventVm *vm);

/* A naming request (C8 C0-C7) holds the message state, with the character's name
   as its text, until the name page closes. No dialogue box belongs to it. */
enum { EVENT_SPECIAL_NAMING = 1 };

static inline int event_dialogue_boxed(const EventVm *vm)
{
    return vm->dialogue_active && vm->special_active != EVENT_SPECIAL_NAMING;
}

/* Nonzero when the script goes on from its message's last page, or from the message just
   closed, with a choice that has answers only: they belong to the question just read. */
int event_dialogue_answers_follow(const EventVm *vm);
/* Nonzero when the script that opened the message polls the sound driver
   (ED/EE) as its next instruction: the message lasts as long as the sound. */
int event_dialogue_waits_sound(const EventVm *vm);
/* For the notice on screen whose script plays the item jingle right after it
   and its gift: the jingle's sound number, once. The script then passes over
   it. 0 for any other page. */
const uint8_t *event_notice_sound(EventVm *vm);
uint32_t event_gold(const EventVm *vm);
/* The first slot holding the item, or 256. */
unsigned event_inventory_slot(const EventVm *vm, unsigned item);
unsigned event_item_count(const EventVm *vm, unsigned item);
unsigned event_buy_price(const EventVm *vm, unsigned item);
unsigned event_sell_price(unsigned item);
/* Return the current shop's buy or sell unit price. */
unsigned event_shop_price(const EventVm *vm, unsigned item, int selling);
/* Return the largest quantity of an item the current shop would trade now:
   DS overlay 13:02144A10, where copies being worn count towards the 99. */
unsigned event_shop_limit(const EventVm *vm, unsigned item, int selling);
/* Buy a stack from the active shop, charging gold only on success. */
int event_shop_buy(EventVm *vm, unsigned item, unsigned quantity);
/* Sell held items from the active shop without exceeding the gold cap. */
int event_shop_sell(EventVm *vm, unsigned item, unsigned quantity);
const EventProgram *event_find_program(uint16_t scene);
/* event_enter with the scene's own script replaced by `program`. */
int event_enter_program(EventVm *vm, const EventProgram *program, uint16_t scene, int16_t x,
                        int16_t y, uint8_t facing);
/* Presentation identities derived from the original scene82 ending router.
   Call registration only at a verified ending handoff, never from a preview. */
unsigned event_lavos_ending_number(const EventVm *vm);
int event_register_ending(EventVm *vm, unsigned one_based_number);
#endif
