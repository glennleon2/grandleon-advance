#include "dream_progress.h"
#include "dream_battle.h"
#include "dream_routes.h"
#include "dream_vm.h"
#include "dream_text.h"
#include "battle_anim.h"
#include <string.h>

uint32_t dream_test_count, dream_test_fail_line;
#define CHECK(c)                             \
    do {                                     \
        ++dream_test_count;                  \
        if (!(c)) {                          \
            dream_test_fail_line = __LINE__; \
            return 1;                        \
        }                                    \
    } while (0)

/* Goldhammer lists two stat changes against element 02. The DS plays the first at every
   blow and never the second: overlay 3 02135394 has the one-action rule of C1:8E4D. */
static int test_goldhammer_repeats_first_change(void)
{
    enum {
        GOLDHAMMER = 287,
        ELEMENT = 2,
        STAT_ADD = 0x14,
        PAIRS = 4,
        MAGIC = 0x36,
        MAGIC_DEFENCE = 0x3C,
        DEFENCE = 0x3E,
        STEP = 13,
        STAT_MAX = 255,
        BLOWS = 24,
    };

    const CtDreamEnemy *goldhammer = dream_enemy(256 + GOLDHAMMER);
    CtBattleAi ai;
    CtBattleStats stats;

    CHECK(goldhammer && !strcmp(goldhammer->name, "Goldhammer"));
    dream_battle_stats(goldhammer, &stats);
    dream_battle_ai_init(goldhammer, &ai);
    ai.self_stats = &stats;
    ai.pc_count = 3;
    ai.reaction_element = ELEMENT;
    int magic = ct_battle_ai_stat_read(&stats, MAGIC);
    int magic_defence = ct_battle_ai_stat_read(&stats, MAGIC_DEFENCE);
    int defence = ct_battle_ai_stat_read(&stats, DEFENCE);

    for (unsigned blow = 0; blow < BLOWS; ++blow) {
        CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == STAT_ADD);
        CHECK(ct_battle_ai_stat_pairs(&stats, ai.op, ai.args, PAIRS));
        magic = magic + STEP > STAT_MAX ? STAT_MAX : magic + STEP;
        CHECK(ct_battle_ai_stat_read(&stats, MAGIC) == magic);
    }
    CHECK(magic == STAT_MAX);
    CHECK(ct_battle_ai_stat_read(&stats, MAGIC_DEFENCE) == magic_defence);
    CHECK(ct_battle_ai_stat_read(&stats, DEFENCE) == defence);
    return 0;
}

uint32_t dream_run_tests(void)
{
    static uint8_t system[0x3000], story[0x200];
    CtBattleAi ai;
    CtBattleStats boss;
    CtBattleEffect effect;
    unsigned i, j;
    memset(system, 0, sizeof(system));
    dream_test_count = dream_test_fail_line = 0;
    if (test_goldhammer_repeats_first_change()) {
        return 1;
    }
    dream_progress_restore_portals(story, system);
    CHECK(!story[CT_DREAM_PORTAL_OFFSET]);
    dream_progress_story_reset(system);
    CHECK(dream_service_read(system, 0) == 1);
    CHECK(!dream_progress_source_write(system, 645, 0x35B, 1, 0));
    system[0x2F5D] = 0x10;
    dream_progress_restore_portals(story, system);
    CHECK(!story[CT_DREAM_PORTAL_OFFSET]);
    system[0x2F5D] = 0;
    system[0x2F5C] = 1;
    dream_progress_restore_portals(story, system);
    unsigned portals = story[CT_DREAM_PORTAL_OFFSET];
    CHECK(portals == CT_DREAM_PORTAL_ALL);
    CHECK(!dream_gaspar_warning_ready(system, 1) && !dream_bucket_available(system, 1));
    {
        uint8_t reached[1] = {0xD4};
        uint8_t closed = system[CT_DREAM_PROGRESS_OFFSET + CT_DREAM_VORTEX_MASK];

        for (unsigned rifts = 0; rifts < 8; ++rifts) {
            unsigned due = 1 + (rifts & 1) + (rifts >> 1 & 1) + (rifts >> 2 & 1);

            system[CT_DREAM_PROGRESS_OFFSET + CT_DREAM_VORTEX_MASK] = (uint8_t)rifts;
            system[CT_DREAM_RUMOUR_OFFSET] = 0;
            CHECK(dream_gaspar_rumour(system, reached, 1) == (due > 3 ? 0 : due));
            CHECK(!dream_gaspar_rumour(system, reached, 0));
            system[CT_DREAM_RUMOUR_OFFSET] = (uint8_t)due;
            CHECK(!dream_gaspar_rumour(system, reached, 1));
        }
        reached[0] = 0xD3;
        system[CT_DREAM_PROGRESS_OFFSET + CT_DREAM_VORTEX_MASK] = 0;
        system[CT_DREAM_RUMOUR_OFFSET] = 0;
        CHECK(!dream_gaspar_rumour(system, reached, 1));
        system[CT_DREAM_PROGRESS_OFFSET + CT_DREAM_VORTEX_MASK] = closed;
    }
    CHECK(!dream_progress_source_write(system, 645, 0x35B, 0, portals));
    CHECK(!dream_progress_source_write(system, 645, 0x35A, 1, portals));
    CHECK(dream_progress_source_write(system, 645, 0x35B, 1, portals));
    CHECK(dream_progress_source_write(system, 646, 0x333, 1, portals));
    CHECK(!dream_progress_source_write(system, 646, 0x33B, 1, portals));
    CHECK(dream_progress_source_write(system, 647, 0x328, 1, portals));
    CHECK(dream_progress_source_write(system, 647, 0x330, 1, portals));
    CHECK(dream_gate_stage(system) == 1 && dream_gaspar_warning_ready(system, 1));
    CHECK(!dream_bucket_available(system, 1));
    CHECK(dream_progress_source_write(system, 283, 0x1429, 0, portals));
    CHECK(dream_gate_stage(system) == 2 && dream_bucket_available(system, 1) &&
          !dream_bucket_available(system, 0));
    CHECK(dream_progress_source_write(system, 591, 0x27F, 0, portals) &&
          dream_gate_stage(system) == 3);
    CHECK(dream_progress_source_write(system, 591, 0x2DE, 0, portals) &&
          dream_gate_stage(system) == 4);
    CHECK(dream_progress_source_write(system, 647, 0x330, 1, portals) &&
          dream_gate_stage(system) == 4);
    CHECK(dream_progress_source_write(system, 591, 0x27F, 0, portals) &&
          dream_gate_stage(system) == 4);
    const CtDreamEnemy *devourer = dream_enemy(256 + CT_DREAM_DEVOURER);
    CHECK(devourer && !strcmp(devourer->name, "Dream Devourer"));
    dream_battle_stats(devourer, &boss);
    CHECK(boss.hp == 32000 && boss.speed == 16 && boss.attack == 230 && boss.defence == 220 &&
          boss.magic == 220);
    CHECK(boss.immunity[1] == 255 && boss.resistance[0] == 4);
    CHECK(!dream_enemy(256 + 251) && !dream_enemy(256 + CT_DREAM_SCHALA) &&
          !dream_enemy(256 + 297));
    for (i = 256; i < 256 + 297; i++) {
        const CtDreamEnemy *enemy = dream_enemy(i);
        uint8_t dwell;

        if (!enemy) {
            continue;
        }
        CHECK(enemy->name[0] && battle_enemy_record(i) == enemy->record);
        /* The battle idle window of every facing starts on a real pose. */
        for (j = 0; j < 4; j++) {
            CHECK(battle_anim_entry((uint16_t)i, 12, 0, (uint8_t)j, &dwell, 0) >= 0 && dwell);
        }
        dream_battle_stats(enemy, &boss);
        CHECK(boss.hp && boss.hp == boss.max_hp);
    }
    dream_battle_stats(devourer, &boss);
    /* Every action of every script draws a tech the generated table holds. */
    CHECK(ct_dream_attack_count == 79);
    for (i = 0; i < CT_DREAM_ADDED_TECH_COUNT; i++) {
        unsigned index;
        const CtDreamAnimation *animation =
            dream_battle_animation(devourer, 2, CT_DREAM_ADDED_TECH + i, &index);

        CHECK(animation && animation->header && animation->selector >= 0xBB);
    }
    CHECK(dream_battle_effect(54, &effect, 0) && effect.header[0] == 5 &&
          effect.header[1] == 0x80 && effect.header[2] == 10);
    CHECK(dream_battle_effect(87, &effect, 0) && effect.header[0] == 5 &&
          effect.header[1] == 0x40 && effect.header[2] == 20);
    CHECK(dream_battle_effect(98, &effect, 0) && effect.extra_effect == 53 &&
          effect.extra_routine == 15 && effect.extra_a == 0x23 && effect.extra_b == 255);
    CHECK(dream_battle_effect(252, &effect, 0) && effect.header[9] == 100);
    CHECK(!dream_battle_effect(296, &effect, 0));
    CHECK(ct_dream_route_program_count == 126);
    CHECK(dream_field_item_id(0x4001) == 0xBD && dream_field_item_id(0x4002) == 0xBE);
    CHECK(dream_field_item_id(0x4011) == 0xCD && dream_field_item_id(0x4012) == 0xCE);
    CHECK(dream_field_item_id(0x4013) == 0xCF && dream_field_item_id(0x0013) == 0x13);
    CHECK(!dream_route_program(496) && !dream_route_program(0) && !dream_route_program(669));
    for (i = 0; i < ct_dream_route_program_count; i++) {
        const CtDreamRouteProgram *r = ct_dream_route_programs + i;
        CHECK(dream_route_program(r->scene) == r);
        CHECK(r->program[0] == r->actor_count && r->program_size > 1 + r->actor_count * 32);
        for (j = 0; j < r->actor_count * 16u; j++) {
            CHECK(r->functions[j] >= 1 + r->actor_count * 32 && r->functions[j] <= r->program_size);
        }
        CHECK(dream_event_program(r->scene)->body == r->program);
        j = 1 + r->actor_count * 32;
        while (j < r->program_size) {
            unsigned n = dream_vm_length(r->program, j, r->program_size);
            CHECK(n > 0);
            if (!n) {
                return 1;
            }
            if (n > 1) {
                CHECK(!dream_vm_length(r->program, j, j + n - 1));
            }
            j += n;
        }
        CHECK(j == r->program_size);
        CHECK(!r->palette[0]); /* ARM9 02035BBC: the field backdrop is black. */
    }
    CHECK(dream_service_write(system, 594, 0x79, 0x3A, 0xCD, 0x42, 1, portals) < 0);
    CHECK(dream_service_write(system, 594, 0x7A, 0x3A, 0xCD, 0x42, 1, portals) == 13);
    CHECK(dream_service_read(system, 0x42) == 0xCD);
    CHECK(dream_text(26, 39) && !strcmp(dream_text(26, 39), "What is this place?"));
    CHECK(dream_text(26, 37) && (unsigned char)dream_text(26, 37)[0] == 1 &&
          dream_text(26, 37)[1] == 0x19);
    /* The item token stays in the message: the event VM supplies the name. */
    CHECK(dream_text(26, 0) && !strcmp(dream_text(26, 0), "    Obtained \001!!"));
    CHECK(!dream_text(26, 256)); /* A wide missing ID must not alias message0. */
    {
        uint32_t address;
        CHECK(dream_vm_address(0x2A, 0x5C, &address) && address == 0x7E265C);
        CHECK(dream_vm_address(0x20, 0, &address) && address == 0x7E02A1);
        CHECK(dream_vm_address(0x47, 0, &address) && address == 0x7E1D2A);
        CHECK(!dream_vm_address(0xFF, 0, &address) && !dream_vm_address(0x2A, 256, &address));
    }
    dream_battle_ai_init(devourer, &ai);
    ai.self_stats = &boss;
    ai.pc_count = 3;
    CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 2 && ai.args[0] == 143);
    CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 0);
    CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 2 && ai.args[0] == 91);
    dream_battle_ai_init(devourer, &ai);
    ai.self_stats = &boss;
    ai.pc_count = 2;
    CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 2 && ai.args[0] == 252);
    ai.pc_count = 3;
    boss.hp = 24001;
    ai.reaction_element = 0;
    CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 0);
    ai.reaction_element = 4;
    CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 2 && ai.args[0] == 87);
    boss.hp = 24000;
    CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 0x0D && ai.args[0] == 4);
    ai.turn_count = 1;
    CHECK(ct_battle_ai_next(&ai, 0) == 1 && ai.op == 0x12 && ai.args[0] == 105);
    for (i = 0; i < 4; i++) {
        CHECK(ai.args[4 + i * 2] == 0x3F + i && ai.args[5 + i * 2] == 0x84);
    }
    CHECK(ct_battle_ai_next(&ai, 1) == 1 && ai.op == 2 && ai.args[0] == 88);
    for (j = 0; j < 2; j++) {
        dream_battle_ai_init(devourer, &ai);
        ai.self_stats = &boss;
        ai.pc_count = 3;
        ai.turn_count = (uint8_t)j;
        for (i = 0; i < 1000; i++) {
            CHECK(ct_battle_ai_next(&ai, 0) == 1 && !ai.unsupported);
            unsigned ordinal = ai.args[ai.op == 2 ? 4 : ai.op == 0x0D ? 1 : ai.op == 0x14 ? 8 : 14];
            CHECK(ordinal < ct_dream_message_count);
            CHECK(!ordinal || dream_battle_message(ordinal)[0]);
        }
    }
    return 0;
}
