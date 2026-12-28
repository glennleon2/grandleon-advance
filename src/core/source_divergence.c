#include "source_divergence.h"

/* 600 A.D. Guardia Forest (location 119, script 116). Object 47's activate
   function tests local $0F (7F021E), makes object 48's critter jump out of
   the bush, sets $0F and gives a Shelter (CA C8). Objects 45 and 46, the
   neighbouring bushes, test the same latch. Locals clear on every entry,
   so on the SNES leaving and re-entering yields another Shelter each time.
   Here the save keeps the pickup and the latch is set again on entry, which
   leaves the forest exactly as the original leaves it after the first find
   within one visit. */
enum {
    GUARDIA_FOREST_600AD_SCENE = 119,
    GUARDIA_FOREST_SHELTER_OBJECT = 47,
    GUARDIA_FOREST_SHELTER_LATCH = 0x0F,
    ITEM_SHELTER = 0xC8,
};

/* Keeper's Dome hangar (location 243). Story bit 7F00EC.2 parks the first
   Epoch on the hangar pad: object 15 sets it when the Epoch is claimed
   (04AA) and object 16 clears it only on the prompt's 04D3 answer; the
   other answer (04C1-04C9) changes location to the 2300 A.D. map and
   leaves it set. Location 377 grants the wings (7F00BA.7) without clearing
   it, and a winged trip never lands in the hangar (C2:47xx), so the old
   Epoch stays parked beside the winged one. Boarding it writes $0294 = 80,
   stripping the wings, and starts a no-wings launch: the original's "two
   Epochs" softlock. Once the Epoch has wings, the hangar reads the bit
   clear. Every other location reads it set: location 242's initializer
   (0018) draws objects 16 and 17 only while it is set, and object 16's
   activate function (016D) sets 7F007C.1, which Death Peak (location 244)
   requires before its guides appear. */
enum {
    KEEPERS_DOME_HANGAR_SCENE = 243,
};

/* The Black Omen's Tubsters (enemy 200, a Power Tab for Charm): object 8 of location 316,
   11 of 319, and 17 and 18 of 324. The first two fights leave no record, so they return on
   every visit; the pair's bit 7F0161.7 is set only by a victory, so running away brings it
   back. On the SNES each return gives another Power Tab. */
static const struct {
    uint16_t scene;
    uint8_t object;
} tubsters[] = {{316, 8}, {319, 11}, {324, 17}, {324, 18}};

enum { TUBSTERS = sizeof(tubsters) / sizeof(tubsters[0]) };

/* The record of the Tubster an object stands for, or 0 for anything else. */
static unsigned tubster_flag(const EventVm *v, unsigned object)
{
    unsigned i;

    for (i = 0; i < TUBSTERS; i++) {
        if (tubsters[i].scene == v->scene && tubsters[i].object == object) {
            return (unsigned)CT_SOURCE_DIVERGENCE_FIRST_TUBSTER << i;
        }
    }
    return 0;
}

static int taken(const EventVm *v, unsigned flag)
{
    return (v->system[CT_SOURCE_DIVERGENCE_OFFSET] & flag) != 0;
}

static void hangar_epoch_after_wings(EventVm *v)
{
    if (!(v->global[STORY_BLACKBIRD] & STORY_BLACKBIRD_WINGS)) {
        return;
    }
    if (v->scene == KEEPERS_DOME_HANGAR_SCENE) {
        v->global[STORY_HANGAR] &= (uint8_t)~STORY_HANGAR_EPOCH_PARKED;
    } else {
        v->global[STORY_HANGAR] |= STORY_HANGAR_EPOCH_PARKED;
    }
}

void source_divergence_scene_entered(EventVm *v)
{
    if (v->scene == GUARDIA_FOREST_600AD_SCENE &&
        taken(v, CT_SOURCE_DIVERGENCE_GUARDIA_FOREST_SHELTER)) {
        v->local[GUARDIA_FOREST_SHELTER_LATCH * 2] = 1;
    }
    hangar_epoch_after_wings(v);
}

void source_divergence_item_given(EventVm *v, unsigned actor, unsigned item)
{
    if (v->scene == GUARDIA_FOREST_600AD_SCENE && actor == GUARDIA_FOREST_SHELTER_OBJECT &&
        item == ITEM_SHELTER) {
        v->system[CT_SOURCE_DIVERGENCE_OFFSET] |= CT_SOURCE_DIVERGENCE_GUARDIA_FOREST_SHELTER;
    }
}

int source_divergence_line_kept(unsigned scene, unsigned object)
{
    enum { TELEPOD_SCENE = 8, TELEPOD_WOMAN = 22 };

    return scene == TELEPOD_SCENE && object == TELEPOD_WOMAN;
}

int source_divergence_battle_speaker(unsigned scene, unsigned position)
{
    /* The fight with the true Mayone is at 0352. */
    enum { MAYONE_SCENE = 173, FALSE_MAYONE_FIGHT = 0x0279, JUGGLER = 11 };

    return scene == MAYONE_SCENE && position == FALSE_MAYONE_FIGHT ? JUGGLER : -1;
}

void source_divergence_startled(EventVm *v, unsigned position)
{
    /* Object 7's function 5: 0297 records that Crono has seen the guard, and 02B7, after
       the jump back and the pause that follows it, removes the object that watches for him. */
    enum { TOWER_SCENE = 72, STARTLED = 0x0297, RECOVERED = 0x02B7, PLAYER_CONTROL = 0x11F };

    if (v->scene != TOWER_SCENE) {
        return;
    }
    if (position == STARTLED) {
        v->system[PLAYER_CONTROL] = 0;
    } else if (position == RECOVERED) {
        v->system[PLAYER_CONTROL] = 1;
    }
}

void source_divergence_exit_tile(unsigned scene, int *tile_x, int *tile_y)
{
    enum { TOWER_SCENE = 72 };

    /* The tile a lead who hugs the lower edge of the doorway comes to rest on, and the
       exit tile beside it. */
    static const struct {
        uint8_t x, y, exit_x, exit_y;
    } ledges[] = {{0x0C, 0x09, 0x0B, 0x08}, {0x19, 0x2C, 0x19, 0x2B}};

    if (scene != TOWER_SCENE) {
        return;
    }
    for (unsigned i = 0; i < sizeof(ledges) / sizeof(ledges[0]); i++) {
        if (ledges[i].x == *tile_x && ledges[i].y == *tile_y) {
            *tile_x = ledges[i].exit_x;
            *tile_y = ledges[i].exit_y;
            return;
        }
    }
}

int source_divergence_charm_spent(const EventVm *v, unsigned object)
{
    return taken(v, tubster_flag(v, object));
}

void source_divergence_charm_taken(EventVm *v, unsigned object)
{
    v->system[CT_SOURCE_DIVERGENCE_OFFSET] |= (uint8_t)tubster_flag(v, object);
}
