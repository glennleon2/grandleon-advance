#include "party.h"

uint32_t party_test_count, party_test_fail_line;
extern EventVm *world_test_events(void);
#define fixture (*world_test_events())
static PartyTrail trail;
static const uint8_t body[] = {0xB0, 0xB2, 0xB7, 0x08, 0xAF, 0xAD, 0x08, 0xB0};
static const EventProgram program = {439, 0, sizeof(body), 5, 0, body};
#define CHECK(c)                             \
    do {                                     \
        ++party_test_count;                  \
        if (!(c)) {                          \
            party_test_fail_line = __LINE__; \
            return 1;                        \
        }                                    \
    } while (0)

static void setup(unsigned members)
{
    unsigned i;
    uint8_t *bytes = (uint8_t *)&fixture;
    for (i = 0; i < sizeof(fixture); i++) {
        bytes[i] = 0;
    }
    fixture.program = &program;
    fixture.scene = 439;
    fixture.actor_count = 5;
    fixture.system[0x11F] = 1;
    fixture.player_actor = 1;
    fixture.party_actors[0] = 1;
    fixture.party_actors[1] = (uint8_t)(members > 1 ? 3 : 0x80);
    fixture.party_actors[2] = (uint8_t)(members > 2 ? 4 : 0x80);
    for (i = 0; i < 3; i++) {
        fixture.system[0x2980 + i] = (uint8_t)(i < members ? i : 0x80);
    }
    for (i = 0; i < 5; i++) {
        EventActor *actor = fixture.actors + i;
        actor->fixed_x = 0x1A18;
        actor->fixed_y = 0x0EAF;
        actor->x = (int16_t)(actor->fixed_x >> 4);
        actor->y = (int16_t)((actor->fixed_y + 1) >> 4);
        actor->defined = actor->visible = actor->positioned = 1;
        actor->priority = 0x80;
        fixture.system[0x0C00 + i * 2] = fixture.system[0x0C01 + i * 2] = 0x20;
        fixture.threads[i].active = 1;
        fixture.threads[i].priority = 1;
    }
    party_reset(&trail, &fixture);
}

static void step(int dx, int dy, uint16_t keys)
{
    unsigned i;
    EventActor *lead = fixture.actors + fixture.player_actor;
    lead->fixed_x += dx;
    lead->fixed_y += dy;
    if (dx) {
        lead->facing = (uint8_t)(dx < 0 ? 2 : 3);
    } else if (dy) {
        lead->facing = (uint8_t)(dy < 0 ? 0 : 1);
    }
    fixture.field_dispatch_mask[0] = fixture.field_dispatch_mask[1] = 0;
    for (i = 0; i < fixture.actor_count; i++) {
        if (fixture.threads[i].pc < sizeof(body) && body[fixture.threads[i].pc] == 0xB0) {
            fixture.field_dispatch_mask[i >> 5] |= 1u << (i & 31);
        }
    }
    party_tick(&trail, &fixture, (int16_t)dx, (int16_t)dy, keys);
}

uint32_t party_run_tests(void)
{
    unsigned i;
    int32_t x, y;
    party_test_count = party_test_fail_line = 0;
    setup(2);
    /* Recorded from the supplied original ROM, SNES9x route-marle-joins.state,
       holding RIGHT. Initial lead/follower X=$1A18,Y=$0EAF. Original source
       C0:A284/A294 contains C9 18 / C9 10; cursors wrap with AND #$7F.
       Frame 23: head23/read0/X$1A18; frame24: head24/read1/X$1A28;
       frame40: head40/read17/X$1B28. Marle's script priority is 1. */
    for (i = 0; i < 23; i++) {
        step(16, 0, 0);
    }
    CHECK(fixture.system[0x1AB] == 23 && fixture.system[0x1AC] == 0);
    CHECK(fixture.actors[3].fixed_x == 0x1A18);
    step(16, 0, 0);
    CHECK(fixture.system[0x1AB] == 24 && fixture.system[0x1AC] == 1);
    CHECK(fixture.actors[3].fixed_x == 0x1A28);
    CHECK(fixture.actors[3].fixed_y == 0x0EAF);
    CHECK(fixture.actors[3].facing == 3 && fixture.actors[3].animation == 1);
    CHECK(!fixture.actors[3].moving);
    /* The follower consumes the lead's committed pair from its own history
       entry, rather than sampling the follower's current tile at draw time. */
    setup(2);
    fixture.system[0x0C02] = 0x30;
    fixture.system[0x0C03] = 0x20;
    step(16, 0, 0);
    fixture.system[0x0C02] = 0x20;
    fixture.system[0x0C03] = 0x30;
    for (i = 1; i < 24; i++) {
        step(16, 0, 0);
    }
    CHECK(fixture.system[0x0C06] == 0x30 && fixture.system[0x0C07] == 0x20);
    step(16, 0, 0);
    CHECK(fixture.system[0x0C06] == 0x20 && fixture.system[0x0C07] == 0x30);
    /* A script's 8E on a member who is still catching up outlasts the trail: C0:4C7C is the
       only writer of $0F80. */
    setup(2);
    for (i = 0; i < 24; i++) {
        step(16, 0, 0);
    }
    fixture.actors[3].priority = 0x33;
    step(16, 0, 0);
    step(0, 0, 0);
    CHECK(fixture.actors[3].priority == 0x33);
    setup(2);
    for (i = 0; i < 24; i++) {
        step(16, 0, 0);
    }
    for (i = 24; i < 40; i++) {
        step(16, 0, 0);
    }
    CHECK(fixture.system[0x1AC] == 17 && fixture.actors[3].fixed_x == 0x1B28);
    CHECK(fixture.system[0x1806] == 0x28 && fixture.system[0x1807] == 0x1B);
    /* On release the original catches up until exactly 15 buffered entries
       remain; stationary frames do not enqueue zero velocities. */
    for (i = 0; i < 20; i++) {
        step(0, 0, 0);
    }
    CHECK(fixture.system[0x1AB] == 40 && fixture.system[0x1AC] == 25);
    CHECK(fixture.actors[3].fixed_x == 0x1BA8 && fixture.actors[3].animation == 0);
    setup(3);
    for (i = 0; i < 46; i++) {
        step(-16, 0, 0);
    }
    CHECK(fixture.system[0x1AC] == 23 && fixture.system[0x1AD] == 0);
    CHECK(fixture.actors[4].fixed_x == 0x1A18);
    step(-16, 0, 0);
    CHECK(fixture.system[0x1AC] == 24 && fixture.system[0x1AD] == 1);
    CHECK(fixture.actors[4].fixed_x == 0x1A08 && fixture.actors[4].facing == 2);
    /* More than one complete wrap; both fractions survive signed movement. */
    for (i = 47; i < 300; i++) {
        step(-16, 0, 0);
    }
    CHECK(fixture.system[0x1AB] == 44 && fixture.system[0x1AC] == 21 &&
          fixture.system[0x1AD] == 126);
    CHECK(fixture.actors[3].fixed_x == 0x1A18 - 277 * 16);
    CHECK(fixture.actors[4].fixed_x == 0x1A18 - 254 * 16);
    CHECK((fixture.actors[4].fixed_x & 15) == 8 && (fixture.actors[4].fixed_y & 15) == 15);
    setup(2);
    for (i = 0; i < 24; i++) {
        step(32, 0, 2);
    }
    CHECK(fixture.actors[3].fixed_x == 0x1A38 && fixture.actors[3].animation == 6);
    /* The velocity ring turns after the original delay; no line-of-sight
       shortcut through scenery is introduced at a corner. */
    for (i = 0; i < 23; i++) {
        step(0, -16, 0);
    }
    CHECK(fixture.actors[3].fixed_x == 0x1A18 + 24 * 32 && fixture.actors[3].fixed_y == 0x0EAF);
    step(0, -16, 0);
    CHECK(fixture.actors[3].fixed_y == 0x0E9F && fixture.actors[3].facing == 0);
    /* B2 and a scripted mover both retain complete ownership. */
    x = fixture.actors[3].fixed_x;
    y = fixture.actors[3].fixed_y;
    fixture.threads[3].pc = 1;
    step(16, 0, 0);
    CHECK(fixture.actors[3].fixed_x == x && fixture.actors[3].fixed_y == y);
    fixture.threads[3].pc = 0;
    fixture.actors[3].moving = 1;
    step(16, 0, 0);
    CHECK(fixture.actors[3].fixed_x == x && fixture.actors[3].moving == 1);
    fixture.actors[3].moving = 0;
    fixture.player_locked = 1;
    /* C0:A26B's dispatched follower uses its pending velocity trail even
       when the leader's controller is locked. With no new leader movement
       the head stays put while this follower consumes the next UP step. */
    i = fixture.system[0x1AB];
    step(0, 0, 0);
    CHECK(fixture.system[0x1AB] == i && fixture.actors[3].fixed_y == y - 16);
    y = fixture.actors[3].fixed_y;
    fixture.player_locked = 0;
    fixture.system[0x138] = 1;
    step(0, 0, 0);
    CHECK(fixture.actors[3].fixed_y == y);
    fixture.system[0x138] = 0;
    /* AF invokes the controller once and advances its PC. A wait immediately
       after it must not be mistaken for another AF dispatch on later frames. */
    fixture.threads[3].pc = 4;
    event_tick(&fixture, 0);
    CHECK((fixture.field_dispatch_mask[0] & (1u << 3)) && fixture.threads[3].pc == 5);
    party_tick(&trail, &fixture, 0, 0, 0);
    CHECK(fixture.actors[3].fixed_y != y);
    y = fixture.actors[3].fixed_y;
    x = fixture.actors[3].fixed_x;
    event_tick(&fixture, 0);
    CHECK(!(fixture.field_dispatch_mask[0] & (1u << 3)) && fixture.threads[3].pc == 5);
    party_tick(&trail, &fixture, 0, 0, 0);
    CHECK(fixture.actors[3].fixed_x == x && fixture.actors[3].fixed_y == y);
    /* A door/member reload clears old trail, without relocating a cutscene
       actor. Removed members never continue moving from stale object IDs. */
    fixture.scene = 5;
    step(0, 0, 0);
    CHECK(!fixture.system[0x1AB] && !fixture.system[0x1AC] && !fixture.system[0x1AD]);
    CHECK(fixture.actors[3].fixed_x == x && fixture.actors[3].fixed_y == y);
    fixture.system[0x2981] = 0x80;
    fixture.party_actors[1] = 0x80;
    for (i = 0; i < 30; i++) {
        step(16, 0, 0);
    }
    CHECK(fixture.actors[3].fixed_x == x && fixture.actors[3].fixed_y == y);
    {
        /* C0:A171/A18C/A1E9 do not turn follower actions into explicit
           AA loops. Existing source modes survive field dispatch; AC
           keeps its $1301 assembly while $1680 changes underneath it. */
        unsigned mode;
        for (mode = 0; mode < 4; mode++) {
            EventActor *follower;
            setup(2);
            follower = fixture.actors + 3;
            follower->animation_mode = (uint8_t)mode;
            follower->animation = (uint8_t)(mode == 3 ? 0x53 : 8);
            follower->animation_saved = 8;
            follower->animation_tick = 9;
            fixture.system[0x1786] = (uint8_t)mode;
            step(0, 0, 0);
            CHECK(follower->animation_mode == mode && fixture.system[0x1786] == mode);
            CHECK(fixture.system[0x1686] == 0 && !follower->animation_tick);
            CHECK(mode == 3 ? follower->animation == 0x53 && !follower->animation_saved
                            : !follower->animation);
            for (i = 0; i < 24; i++) {
                step(16, 0, 0);
            }
            CHECK(follower->animation_mode == mode && fixture.system[0x1786] == mode);
            CHECK(fixture.system[0x1686] == 1);
            CHECK(mode == 3 ? follower->animation == 0x53 && follower->animation_saved == 1
                            : follower->animation == 1);
        }
    }
    {
        /* The real bell-plaza Marle function3 is89 80;96 1A0D;00.
           It intentionally relies on automatic movement animation and
           does not issue AE first. Taking it from an idle follower used
           to retain the host's invented mode1/action0 and visibly slide. */
        unsigned member;
        EventActor *follower;
        event_init(&fixture);
        fixture.global[0] = 8;
        fixture.system[0x2981] = 1;
        CHECK(event_enter(&fixture, 439, 136, 224, 0));
        for (i = 0; i < 60; i++) {
            event_tick(&fixture, 0);
        }
        member = fixture.party_actors[1];
        CHECK(member == 3 && !fixture.fault);
        party_reset(&trail, &fixture);
        party_tick(&trail, &fixture, 0, 0, 0);
        follower = fixture.actors + member;
        CHECK(!follower->animation && !follower->animation_mode);
        CHECK(!fixture.system[0x1680 + member * 2] && !fixture.system[0x1780 + member * 2]);
        for (i = 0; i < fixture.actor_count; i++) {
            fixture.threads[i].active = 0;
        }
        fixture.threads[member].active = 1;
        fixture.threads[member].priority = 3;
        fixture.threads[member].pc = fixture.program->functions[member * 16 + 3];
        fixture.threads[member].cadence_left = 0;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && follower->fixed_x > 136 * 16 && follower->animation == 6 &&
              !follower->animation_mode);
        for (i = 0; i < 12; i++) {
            event_tick(&fixture, 0);
        }
        CHECK(follower->fixed_x > 150 * 16 && follower->animation == 6 &&
              follower->animation_tick >= 12);
        for (i = 0; i < 200 && fixture.threads[member].active; i++) {
            event_tick(&fixture, 0);
        }
        CHECK(!fixture.fault && !follower->moving && !follower->animation &&
              !follower->animation_mode);
        CHECK((follower->fixed_x >> 8) == 0x1A && (follower->fixed_y >> 8) == 0x0D);
    }
    return 0;
}
