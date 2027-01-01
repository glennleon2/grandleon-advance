#ifndef CTA_WORLD_H
#define CTA_WORLD_H
#include "camera_pan.h"
#include "game.h"
#include "event_vm.h"
#include "opening_assets.h"
#include "collision.h"
#include "party.h"
#include "gate_warp.h"
#include "battle.h"
#include "world_ambient.h"
#include "world_travel.h"
#include "field_sequence.h"
#include "field_caption.h"
#include "save.h"

enum { WORLD_MAX_TILES = 4096, WORLD_AUDIO_QUEUE = 8 };

/* The edge of the screen the open message box stands at. */
enum { WORLD_BOX_NONE, WORLD_BOX_TOP, WORLD_BOX_BOTTOM };

enum { WORLD_REWARD_MUSIC_OFF, WORLD_REWARD_MUSIC_CANDIDATE, WORLD_REWARD_MUSIC_ARMED };

/* Audio requests for the host: kind 0 = field scene load (args = scene
   low/high byte), otherwise an original event opcode E8-EE and its bytes. */
enum { WORLD_AUDIO_SCENE = 0 };

enum { MAGUS_FADE_STEPS = 5 };

typedef struct WorldState {
    EventVm events;
    GameState player;
    const CtOpeningScene *scene;
    uint16_t tiles[3][WORLD_MAX_TILES];
    CollisionTile properties[WORLD_MAX_TILES];
    uint8_t actor_priority[EVENT_MAX_ACTORS];
    uint16_t previous_keys;
    int16_t camera_x, camera_y;
    /* Original E6 layer drift, pixels relative to the scene's camera. */
    int16_t background_scroll[3][2];
    int16_t background_origin[2];
    /* The part of layer 0's drift that no longer displaces the view: E7 has since placed the
       view itself, or the lead has walked back to its middle. */
    int16_t view_scroll_spent[2];
    uint16_t frontier_scene;
    int16_t world_target_x, world_target_y;
    uint16_t dialogue_view_offset, dialogue_next_offset, dialogue_original_offset;
    /* Set by the renderer while the window opens or types the page; A is
       ignored until the page is complete, as on the SNES. */
    uint8_t dialogue_typing;
    /* L/R moves the open field message window to the other edge; the next
       window opens on its usual side again. */
    uint8_t dialogue_side_swap;
    uint8_t dialogue_box;    /* WORLD_BOX_*, set by the renderer as the window opens */
    uint16_t dialogue_shown; /* VM page offset+1 once the renderer has finished typing it. */
    /* Frames a notice page (item popup) has been up; the renderer restarts
       the count as the page appears. */
    uint16_t notice_frames;
    /* Select in battle hides the battle HUD until pressed again; the fight's
       input is unchanged while it is hidden. Cleared as each fight opens. */
    uint8_t battle_hud_hidden;
    uint8_t magus_fade; /* 1..5 on the stage, 6..10 on the field */
    /* A saved-song fanfare becomes resumable once a reward popup has shown. */
    uint8_t reward_music_state, reward_fanfare, reward_song;
    const char *dialogue_original_source;
    uint8_t plane, menu, exit_cooldown, changed_tiles, transitioned, world_stepping;
    /* C0:0C8A: a field exit's destination while the screen dims ($0117
       bit 7), and C0:2829's fade-in frames once it has loaded. */
    uint16_t exit_scene;
    int16_t exit_x, exit_y;
    uint8_t exit_facing, exit_fading;
    uint8_t entry_fade, entry_waits; /* brightness steps left after a load; input waits for them */
    uint8_t era;                     /* Last loaded original overworld (scene0x1F0 + era). */
    uint8_t world_idle, world_date_shown;
    uint8_t world_still;         /* $02B1: still frames toward the long idle */
    uint8_t world_entrance_gate; /* $0282 bit 1: arrived on an entrance's flagged cells */
    uint8_t manual_walk;         /* the controller's walk or run owns the player's pose */
    uint8_t suppress_a, name_cursor, name_editing, special_seen;
    uint8_t name_prompt; /* "Enter a name..." shown until a button is pressed */
    /* Page fades for the Select map, the shop and field naming (map_page): the field dims
       before the page opens, the page brightens and dims (map_light 0..15),
       then the field brightens back to map_return_brightness. Input waits
       during every fade. */
    uint8_t map_opening, map_closing, map_restoring, map_light, map_return_brightness, map_page;
    uint8_t shop_mode, shop_cursor;
    uint8_t shop_type;     /* the ShopItemType the open shop lists, or SHOP_TYPE_ALL */
    uint8_t shop_bar;      /* frames the bar of item types stays up, or 0 while it is away */
    uint8_t shop_quantity; /* the amount being chosen, or 0 while the list has the hand */
    uint8_t shop_page;     /* the ShopPage of the Arena's shop; other shops have only the stock */
    uint8_t iris_active, iris_radius;
    FieldSequence sequence;
    uint8_t wipe_edges[FIELD_IRIS_LINES];
    /* A finished wipe's window, kept until the next load or wipe. */
    uint8_t wipe_held;
    FieldCaption caption;
    uint32_t transitions, visited, tile_revision;
    uint32_t background_frame;
    uint8_t audio_queue[WORLD_AUDIO_QUEUE][4], audio_count;
    PartyTrail party;
    CtGateWarp gate;
    uint8_t warp_active;
    CtBattle battle;
    int16_t battle_camera_x, battle_camera_y;
    /* The framing the battle camera eases towards, and the field camera's
       remaining offset while it eases back from the battle view. */
    int16_t battle_view_x, battle_view_y;
    /* Where the running action's units stand, summed up, and for how many frames they have
       stood there (battle_action_stands). */
    uint32_t battle_action_feet;
    uint8_t battle_action_still;
    /* Keep an action's framing across brief gaps before the next turn. */
    uint8_t battle_focus_hold;
    CtCameraPan camera_pan;
    /* 1: the pan is an offset that closes on the present framing.
       2: a new framing; the glide starts from what the screen shows. */
    uint8_t camera_returning;
    uint8_t camera_ease;                      /* frames that pan keeps each speed */
    int16_t camera_base_x, camera_base_y;     /* the framing without that offset */
    int16_t camera_source_x, camera_source_y; /* the source view it was made from */
    int16_t camera_seek_x, camera_seek_y;
    uint8_t camera_seeking;
    /* Bit0/1: an E6 script scroll owns layer 0's X/Y; the crop follows
       the source view until the lead's next manual step. */
    uint8_t camera_scripted;
    /* A script is walking the lead: the crop keeps this place inside the
       source view until the lead's next manual step. */
    uint8_t camera_held, camera_hold_x, camera_hold_y;
    int8_t camera_lead_way;     /* the way the script last moved the lead: -1 up, 1 down */
    /* Who speaks the page on screen and who spoke before them, objects or 0xFF, and the
       rows the crop is moved by to show them beside the box (world_speaker_view.inc). */
    uint8_t speaker, speaker_before;
    int8_t speaker_shift;
    uint8_t speaker_lead_still; /* frames the lead has stood still, up to 16 */
    uint8_t speaker_quiet;      /* frames since the last line, up to a pause */
    uint8_t camera_after_fight; /* frames left in which the view returns gently from a fight */
    uint16_t speaker_page;
    uint8_t camera_ambush;      /* frames the crop still stays on an ambush instead of the lead */
    int8_t battle_pose_hold; /* consecutive frames clipped above (-) or below (+) the field */
    uint8_t battle_covered;  /* frames in a row an enemy has stood under the panel */
    uint16_t tile_damage[3][4]; /* pending map-copy bounds, in16px cells */
    /* Original overworld objects. world_intro hands camera/input to an
       arrival80 movie: the opening or Arris Dome's world recordings. */
    WorldAmbient ambient;
    CtWorldTravel travel;
    uint8_t world_intro;
    /* The native attract demo is playing: its worlds arrive through the
       original's arrival scripts rather than the port's own. */
    uint8_t attract_demo;
    /* Area map quarters seen, saved with the file (area_map.h). */
    uint8_t area_explored[CT_SAVE_EXPLORED_BYTES];
    /* The 1999 A.D. room shown (visit_rooms.h), from 1; 0 in any other scene. */
    uint8_t visit_room;
    /* Untouched scene data stays in ROM. E4/E5 acquire the existing RAM
       buffers only for the layers/properties they actually change. */
    const uint16_t *tile_map[3];
    const CollisionTile *collision_tiles;
} WorldState;

extern WorldState g_world;
void world_init(WorldState *world);
/* Rebuild a saved stable scene from its original map/event data. Persistent
   EventVm story/inventory/party data must already be restored by the caller. */
int world_resume(WorldState *world, uint16_t scene, int16_t x, int16_t y, uint8_t facing);
/* Overlay return reloads the destination staged by the original DE opcode. */
int world_sequence_resume(WorldState *world);
void world_tick(WorldState *world, uint16_t keys);
/* After New Game naming: the original 1000 A.D. world-map opening (scene 0
   enters 0x1F0 at tile (0x3F,0x38) with $0104 bit 7); it ends in scene 271. */
void world_intro_begin(WorldState *world);
/* Shared six-character editor (the DS limit); true when a nonempty name
   is accepted. */
void world_name_begin(WorldState *world);
int world_name_input(WorldState *world, uint16_t pressed);
/* Begin the change from the Battle Mode page to Crono's naming page, which dims the first. */
void world_first_name_open(WorldState *world);
/* Run a frame of that change. True once the naming page is up, still dark. */
int world_first_name_opened(WorldState *world);
/* Brighten Crono's naming page, then take its input. True once the name is accepted. */
int world_first_name_tick(WorldState *world, uint16_t pressed);
const CtOpeningScene *world_find_scene(uint16_t id);
int world_probe(const WorldState *world, int x, int y, CollisionResult *result);
CollisionTile *world_edit_properties(WorldState *world);
/* The mask that wraps a column or row into a field map `size` tiles across. */
int field_grid_mask(unsigned size);
/* The floor tiles of one field row, for the area map outline: bit n is set
   when tile (tx0+n, ty) is not a full wall shape and not on the all-planes
   wall plane, or the party could stand at its centre on its current plane.
   At most 64 tiles; world maps return 0. */
uint64_t world_floor_row(const WorldState *world, int tx0, int count, int ty);
/* The name the menus show for where the party stands. */
const char *world_place_name(const WorldState *world);
/* The chests of the scene shown, and how many there are. A 1999 A.D. room has
   its own, never those of the scene whose map it borrows. */
const CtOpeningTreasure *world_treasures(const WorldState *world, unsigned *count);
/* True once the chest's treasure flag is set (the chest has been opened). */
int world_treasure_opened(const WorldState *world, const CtOpeningTreasure *chest);
/* Open the Select map page. fade_field dims the field first; otherwise the
   page fades in at once (from the field menu, whose page is already up). */
void world_map_open(WorldState *world, int fade_field);
uint8_t world_original_facing(uint8_t game_facing);
uint8_t world_game_facing(uint8_t original_facing);

/* The shop's top panel describes the marked item. Turning to another item type
   puts the bar of types there for SHOP_BAR_FRAMES, the last SHOP_BAR_FADE_FRAMES
   of which it fades in; the marker waits until it is gone. */
enum { SHOP_BAR_FRAMES = 42, SHOP_BAR_FADE_FRAMES = 8 };

/* The pages of the Arena's shop, between which L and R turn. */
enum ShopPage { SHOP_PAGE_STOCK, SHOP_PAGE_MONSTER };

/* True in the shop of the Arena of the Ages. */
int world_shop_in_arena(const WorldState *world);

/* True when a message box at an edge (WORLD_BOX_*) would cover the speaker, or leave them
   outside the view, wherever the view may move to. */
int world_box_hides_speaker(const WorldState *world, int box);
/* Check the current bounds of the speaker identified when the page opened. */
int world_box_hides_actor(const WorldState *world, int box, unsigned speaker);

/* List the active shop inventory, retaining packed Arena supply identities. */
unsigned world_shop_items(const WorldState *world, uint16_t items[256]);
/* List the part of that inventory that the shown item type covers. */
unsigned world_shop_shelf(const WorldState *world, uint16_t items[256]);

/* True once an open shop has dimmed the field: its page is drawn instead. */
static inline int world_shop_page_shown(const WorldState *world)
{
    return world->events.special_active == 2 && world->special_seen == 2 && !world->map_opening;
}

/* True once a naming page has dimmed the field. A script asks for the page late in a tick and
   the fade starts on the next one, so the field stays up for the frame between them. */
static inline int world_name_page_shown(const WorldState *world)
{
    return world->events.special_active == EVENT_SPECIAL_NAMING &&
           world->special_seen == EVENT_SPECIAL_NAMING && !world->map_opening;
}
#endif
