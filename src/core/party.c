#include "party.h"

static void word(EventVm *vm, unsigned address, int32_t value)
{
    vm->system[address] = (uint8_t)value;
    vm->system[address + 1] = (uint8_t)((uint32_t)value >> 8);
}

void party_reset(PartyTrail *trail, EventVm *vm)
{
    unsigned i;
    for (i = 0; i < 128; i++) {
        trail->entries[i].dx = trail->entries[i].dy = 0;
        trail->entries[i].facing = trail->entries[i].animation = 0;
        trail->entries[i].priority_pair = 0x22;
        trail->entries[i].climb = 0;
    }
    trail->scene = vm->scene;
    trail->clear_serial = vm->party_clear_serial;
    for (i = 0; i < 3; i++) {
        trail->actors[i] = vm->party_actors[i];
        trail->roster[i] = vm->system[SAVED_PARTY + i];
        vm->system[0x1AB + i] = 0;
    }
    trail->initialized = 1;
}

int party_roaming(const EventVm *vm, unsigned object)
{
    const EventThread *thread = vm->threads + object;
    const EventActor *actor = vm->actors + object;
    if (!actor->defined || !actor->visible || actor->dead || !actor->positioned || actor->moving ||
        !thread->active || (vm->system[0x1000 + object * 2] & 0x80)) {
        return 0;
    }
    /* Only C0:3002 (B0/AF) dispatches the field controller. B2 is a bare
       yield, not permission to take an actor away from its script. Marle's
       ordinary join continuation can remain at priority 1 on B0, so script
       priority alone is not a valid ownership test. */
    return (vm->field_dispatch_mask[object >> 5] & (1u << (object & 31))) != 0;
}

/* C0:A171/A18C/A1E9 select the follower's action without writing $1780.
   Treating this as an explicit AA loop leaves idle locked when a later
   cutscene takes the member away from B0 and starts a normal target move.
   AC's assembly lives separately in $1301; the controller changes only
   its retained $1680 action, just as it does for any other mode. */
static void animation(EventVm *vm, unsigned object, unsigned action)
{
    EventActor *actor = vm->actors + object;
    unsigned prior = actor->animation_mode == 3 ? actor->animation_saved : actor->animation;
    if (prior != action) {
        actor->animation_tick = 0;
        vm->system[0x1681 + object * 2] = vm->system[0x1601 + object * 2] = 0;
    }
    if (actor->animation_mode == 3) {
        actor->animation_saved = (uint8_t)action;
    } else {
        actor->animation = (uint8_t)action;
    }
    vm->system[0x1680 + object * 2] = (uint8_t)action;
}

/* C0:9EF1/9F40: a member on a climbing face with no vertical step keeps
   its pose on the first frame and its facing. */
static void hold(EventVm *vm, unsigned object)
{
    vm->actors[object].animation_tick = 0;
    vm->system[0x1681 + object * 2] = vm->system[0x1601 + object * 2] = 0;
}

void party_tick(PartyTrail *trail, EventVm *vm, int16_t dx, int16_t dy, uint16_t keys)
{
    unsigned i, lead = vm->player_actor;
    int moved = dx || dy;
    if (!trail->initialized || trail->scene != vm->scene) {
        party_reset(trail, vm);
    }
    if (trail->clear_serial != vm->party_clear_serial) {
        unsigned head = vm->system[0x1ab];
        party_reset(trail, vm);
        vm->system[0x1ab] = vm->system[0x1ac] = vm->system[0x1ad] = (uint8_t)head;
    }
    for (i = 0; i < 3; i++) {
        if (trail->actors[i] != vm->party_actors[i] ||
            trail->roster[i] != vm->system[SAVED_PARTY + i]) {
            party_reset(trail, vm);
            break;
        }
    }
    if (!vm->program || vm->fault || vm->pending_transition || lead >= vm->actor_count) {
        return;
    }
    /* A cutscene's player lock does not stop the followers: a member back on
       its C0 controller (0x580 in the candy trip) spends its pending trail
       while the script still walks the leader, as on the SNES. Left for
       later, those steps fire after her next scripted walk instead and
       carry her into the candy counter. */
    /* Text alone does not stop a leader who has control (world.c text_walk);
       the trail then keeps recording so the members follow, as on the SNES. */
    if ((vm->dialogue_active && !moved) || vm->special_active || vm->system[0x138]) {
        /* The trail waits, so the members on it stand instead of walking on
           the spot. */
        for (i = 1; i < 3; i++) {
            unsigned object = vm->party_actors[i];
            if ((vm->system[SAVED_PARTY + i] & 0x80) || object >= vm->actor_count ||
                object == lead || !party_roaming(vm, object)) {
                continue;
            }
            animation(vm, object, 0);
        }
        return;
    }
    /* A placement/warp is not a step and must not be truncated into a signed
       velocity byte. Ordinary GBA walk/run steps fit comfortably in this range. */
    if (dx < -127 || dx > 127 || dy < -127 || dy > 127) {
        party_reset(trail, vm);
        return;
    }
    if (moved) {
        unsigned head = (vm->system[0x1AB] + 1u) & 127u;
        PartyEntry *entry = trail->entries + head;
        vm->system[0x1AB] = (uint8_t)head;
        entry->dx = (int8_t)dx;
        entry->dy = (int8_t)dy;
        entry->facing = vm->actors[lead].facing;
        entry->animation = (keys & 2) ? 6 : 1;
        entry->climb = vm->system[0x1d34];
        entry->priority_pair = (uint8_t)(((vm->system[0x0C00 + lead * 2] >> 4) & 3) |
                                         (vm->system[0x0C01 + lead * 2] & 0x30));
    }
    for (i = 1; i < 3; i++) {
        unsigned object = vm->party_actors[i], cursor = vm->system[0x1AB + i];
        unsigned gap = (vm->system[0x1AA + i] - cursor) & 127u;
        EventActor *actor;
        const PartyEntry *entry;
        if ((vm->system[SAVED_PARTY + i] & 0x80) || object >= vm->actor_count || object == lead ||
            !party_roaming(vm, object)) {
            continue;
        }
        actor = vm->actors + object;
        /* Source CMP #$18 while moving; CMP #$10 when stopped. The third
           member measures its gap from member two, not directly from the head. */
        if (gap >= (moved ? 24u : 16u)) {
            cursor = (cursor + 1u) & 127u;
            vm->system[0x1AB + i] = (uint8_t)cursor;
            entry = trail->entries + cursor;
            actor->fixed_x += entry->dx;
            actor->fixed_y += entry->dy;
            actor->x = (int16_t)(actor->fixed_x >> 4);
            actor->y = (int16_t)((actor->fixed_y + 1) >> 4);
            /* C0:9ED5/9F24 read the trail's $1D34: on a climbing face the
               member climbs (1B) for a vertical step and never turns. */
            if (!(entry->climb & 4)) {
                actor->facing = entry->facing;
            }
            /* $0F80, the member's own priority mode, is not part of the trail: a fight's
               script sets it (8E) while the members still walk up to their leader. */
            vm->system[0x0C00 + object * 2] = (uint8_t)((entry->priority_pair & 3) << 4);
            vm->system[0x0C01 + object * 2] = (uint8_t)(entry->priority_pair & 0x30);
            if (vm->priority_commit) {
                vm->priority_commit(vm->priority_context, object, EVENT_PRIORITY_RESTORE);
            }
            if (!(entry->climb & 4)) {
                animation(vm, object, entry->animation);
            } else if (entry->dy) {
                animation(vm, object, 0x1B);
            } else {
                hold(vm, object);
            }
            word(vm, 0x1800 + object * 2, actor->fixed_x);
            word(vm, 0x1880 + object * 2, actor->fixed_y);
            vm->system[0x1600 + object * 2] = actor->facing;
            vm->system[0x1900 + object * 2] = (uint8_t)entry->dx;
            vm->system[0x1980 + object * 2] = (uint8_t)entry->dy;
        } else {
            if (trail->entries[cursor].climb & 4) {
                hold(vm, object);
            } else {
                animation(vm, object, 0);
            }
            vm->system[0x1900 + object * 2] = vm->system[0x1980 + object * 2] = 0;
        }
    }
}
