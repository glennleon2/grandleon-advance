#include "actor_collision.h"

unsigned event_actor_contact(EventVm *v, int32_t px, int32_t py)
{
    unsigned i = v->actor_count;
    v->system[0x1eb] = 0x80;
    v->system[0x1ec] = 0;
    /* C0/9933..99DD scans down to object1, excluding the controller at0.
       $0F00 is the active visible sprite, $1100's sign bit hides an object,
       and all three party object slots are excluded. This source routine
       does not compare map planes or sprite priority; terrain handles those.
       NPC vector/jump movers at C0/AA07 and AAFD do not call this routine:
       applying it to scripted motion would deadlock intentional crossings. */
    while (i > 1) {
        EventActor *a = v->actors + --i;
        int dx, dy;
        if (i == v->player_actor || i == v->party_actors[0] || i == v->party_actors[1] ||
            i == v->party_actors[2] || !v->system[0x0f00 + i * 2] || !a->positioned ||
            (a->defined && !a->visible) || a->dead || (v->system[0x1100 + i * 2] & 0x80)) {
            continue;
        }
        /* 9923 does not require a loaded sprite. Mode7 coordinate triggers
           share the activation latch and directional feeler with people.
           9954's CPX $019B supplies C to the Y SBC; BIT does not change
           it. Once Y passes CMP #E0, C is clear for the X SBC. Keeping
           that borrowed subpixel matters at exact whole-pixel boundaries:
           an ordinary one-member party stops 15px above an NPC on Down,
           whereas Up/Left stop21px away and Right stops22px away. */
        dy = (int16_t)(a->fixed_y - py -
                       (i < (v->party_actors[2] < 0x80 ? v->party_actors[2] : 64)));
        dx = (int16_t)(a->fixed_x - px - 1);
        if (dx < 0) {
            dx = -dx;
        }
        if (dy < 0) {
            dy = -dy;
        }
        /* Both branches compare against exactly $E0 = 14 pixels. */
        if (dx >= 0xe0 || dy >= 0xe0) {
            continue;
        }
        v->system[0x1eb] = (uint8_t)(i * 2);
        return i;
    }
    return 0xff;
}

int event_actor_mover_contact(const EventVm *v, unsigned mover, unsigned facing)
{
    const EventActor *a;
    unsigned i;
    if (mover >= v->actor_count || !v->system[0x0f00 + mover * 2] ||
        !(v->system[0x1c80 + mover * 2] & 2)) {
        return 0;
    }
    a = v->actors + mover;
    i = v->actor_count;
    while (i > 1) {
        const EventActor *b = v->actors + --i;
        uint16_t primary, cross;
        int32_t dp, dq;
        if (i == mover || !v->system[0x0f00 + i * 2] || (v->system[0x1100 + i * 2] & 0x80) ||
            !b->solid) {
            continue;
        }
        dp = facing < 2 ? b->fixed_y - a->fixed_y : b->fixed_x - a->fixed_x;
        dq = facing < 2 ? b->fixed_x - a->fixed_x : b->fixed_y - a->fixed_y;
        /* 5BD7 leaves C=(candidate>mover); the second SBC follows an
           accepted CMP #0100, hence C=0. Negative arms use EOR, no INC. */
        primary = (uint16_t)(dp - (i < mover));
        if (facing == 1 || facing == 3) {
            if (primary & 0x8000) {
                continue;
            }
        } else {
            if (!(primary & 0x8000)) {
                continue;
            }
            primary = (uint16_t)~primary;
        }
        if (primary >= 0x100) {
            continue;
        }
        cross = (uint16_t)(dq - 1);
        if (cross & 0x8000) {
            cross = (uint16_t)~cross;
        }
        if (cross < 0x100) {
            return 1;
        }
    }
    return 0;
}
