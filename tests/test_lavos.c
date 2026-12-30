#include <string.h>

#include "battle_stage.h"
#include "event_vm.h"
#include "lavos_core.h"
#include "lavos_stage.h"
#include "lavos_stage_assets.h"
#include "story_state.h"

EventVm *world_test_events(void);

uint32_t lavos_test_count, lavos_test_fail_line;
#define CHECK(c)                             \
    do {                                     \
        ++lavos_test_count;                  \
        if (!(c)) {                          \
            lavos_test_fail_line = __LINE__; \
            return 1;                        \
        }                                    \
    } while (0)

enum {
    BASE_PAGE = 0x2000,
    LIVE_PAGE = 0x2200,
    RECORDS = 0x0520,
    VORTEX_FIRST = 0x51,
    SECOND_FIRST = 0x21,
    CORE_HP = 8000,
    SCREEN_MIDDLE = 120,
    SCREEN_WIDTH = 240,
    HUD_ROW = 135
};

static CtBattleProgram program;
static CtLavosCore core;
static CtStageCamera camera;

static unsigned colour_at(const uint8_t *page, unsigned colour)
{
    return page[colour * 2] | (unsigned)page[colour * 2 + 1] << 8;
}

/* Scene 467 is the stage only when the story did not reach it from the Ocean Palace. */
static int test_rooms(void)
{
    uint8_t *global = world_test_events()->global;

    global[STORY_LAVOS_ARRIVAL] = STORY_LAVOS_ARRIVAL_OCEAN_PALACE;
    CHECK(lavos_stage_room(LAVOS_SHELL_SCENE, global) == -1);
    CHECK(lavos_stage_room(LAVOS_INNER_SCENE, global) == CT_STAGE_LAVOS_INNER);
    global[STORY_LAVOS_ARRIVAL] = 0;
    CHECK(lavos_stage_room(LAVOS_SHELL_SCENE, global) == CT_STAGE_LAVOS_SHELL);
    CHECK(lavos_stage_room(LAVOS_CORE_SCENE, global) == CT_STAGE_LAVOS_CORE);
    CHECK(lavos_stage_room(172, global) == -1);
    return 0;
}

/* With the camera at rest the middle member and the enemy share the screen's middle column,
   the sides stand whole on screen, and the nearest is the largest: no member is drawn smaller
   than the enemy, and the middle one larger. */
static int test_places(void)
{
    static const int16_t seats[][4][2] = {{{128, 208}, {62, 192}, {209, 192}, {127, 143}},
                                          {{120, 175}, {72, 175}, {184, 175}, {128, 95}},
                                          {{120, 176}, {40, 160}, {200, 160}, {128, 127}}};

    enum { SIDE_MARGIN = 10, ASIDE = 2, ENEMY = 3 };

    for (unsigned room = 0; room < 3; ++room) {
        int x[4], y[4];
        unsigned size[4];
        stage_camera_begin(&camera, (enum CtStageRoom)(CT_STAGE_LAVOS_SHELL + room));
        for (unsigned who = 0; who < 4; ++who) {
            size[who] = lavos_stage_project(&camera, seats[room][who][0], seats[room][who][1],
                                            x + who, y + who);
        }
        CHECK(x[0] >= SCREEN_MIDDLE - ASIDE && x[0] <= SCREEN_MIDDLE + ASIDE);
        CHECK(x[ENEMY] >= SCREEN_MIDDLE - ASIDE && x[ENEMY] <= SCREEN_MIDDLE + ASIDE);
        CHECK(x[1] >= SIDE_MARGIN && x[1] < SCREEN_MIDDLE - 60);
        CHECK(x[2] < SCREEN_WIDTH - SIDE_MARGIN && x[2] > SCREEN_MIDDLE + 60);
        for (unsigned who = 0; who < ENEMY; ++who) {
            CHECK(y[who] > y[ENEMY] && y[who] <= HUD_ROW);
            CHECK(stage_size_scale(size[who]) >= stage_size_scale(size[ENEMY]));
        }
        CHECK(stage_size_scale(size[0]) > stage_size_scale(size[ENEMY]));
    }
    /* A combatant's pieces are drawn at their exact size: sixteen pixels are an even number. */
    for (unsigned any = CT_STAGE_SIZE_FAR; any <= CT_STAGE_SIZE_FRONT; ++any) {
        CHECK(stage_size_scale(any) * 16 % (2 * STAGE_NATURAL_SCALE) == 0);
    }
    return 0;
}

/* The two enemies beside the shell stand clear of it on either side, whole on screen, behind
   the party and smaller than anyone; what strikes one above its feet goes with it. The head
   keeps the middle. */
static int test_beside_shell(void)
{
    enum { LEFT = 56, RIGHT = 200, FEET = 160, BODY = 136, CLEAR = 86, MARGIN = 18, APART = 24 };

    int left, right, left_row, right_row, x, y;

    stage_camera_begin(&camera, CT_STAGE_LAVOS_SHELL);
    CHECK(lavos_stage_project(&camera, LEFT, FEET, &left, &left_row) == CT_STAGE_SIZE_FAR);
    CHECK(lavos_stage_project(&camera, RIGHT, FEET, &right, &right_row) == CT_STAGE_SIZE_FAR);
    CHECK(left <= SCREEN_MIDDLE - CLEAR && left >= MARGIN);
    CHECK(right >= SCREEN_MIDDLE + CLEAR - 2 && right <= SCREEN_WIDTH - MARGIN);
    CHECK(left_row == right_row);
    lavos_stage_project(&camera, 62, 192, &x, &y);
    CHECK(y > left_row + APART);
    lavos_stage_project(&camera, LEFT, BODY, &x, &y);
    CHECK(y < left_row && x - left < APART / 2 && left - x < APART / 2);
    lavos_stage_project(&camera, 128, FEET, &x, &y);
    CHECK(x >= SCREEN_MIDDLE - 2 && x <= SCREEN_MIDDLE + 2 && y > left_row);
    return 0;
}

static void core_frames(uint8_t *system, unsigned frames, unsigned hp)
{
    while (frames--) {
        lavos_core_tick(&core, system, &program, 0, hp, CORE_HP);
    }
}

/* One level for each eighth of the core's HP, thirty-two steps apart, and the defeat's
   colours from any of them. */
static int test_vortex_colours(void)
{
    enum { BLEND_FRAMES = 34 * 8, DEFEAT_FRAMES = 34 * 4 };

    uint8_t *system = world_test_events()->system;

    memset(&program, 0, sizeof(program));
    memset(system + RECORDS, 0, 12);
    system[RECORDS + 4] = 1; /* the room's record waits: the rows do not turn */
    for (unsigned cell = 0; cell < CT_LAVOS_VORTEX_SHADES; ++cell) {
        system[BASE_PAGE + (VORTEX_FIRST + cell) * 2] = (uint8_t)ct_lavos_vortex_colours[8][cell];
        system[BASE_PAGE + (VORTEX_FIRST + cell) * 2 + 1] =
            (uint8_t)(ct_lavos_vortex_colours[8][cell] >> 8);
    }
    lavos_core_begin(&core, system);
    CHECK(core.on && core.level == 8 && !core.turn);
    core_frames(system, BLEND_FRAMES, CORE_HP);
    CHECK(core.level == 8 && !core.blend_left);
    core_frames(system, BLEND_FRAMES, CORE_HP - 1);
    CHECK(core.level == 8);
    core_frames(system, BLEND_FRAMES, CORE_HP * 7 / 8 - 1);
    CHECK(core.level == 7 && !core.blend_left);
    CHECK(colour_at(system + LIVE_PAGE, VORTEX_FIRST) == ct_lavos_vortex_colours[7][0]);
    CHECK(!lavos_core_settled(&core));
    core.defeated = 1;
    core_frames(system, DEFEAT_FRAMES, 0);
    CHECK(lavos_core_settled(&core));
    CHECK(colour_at(system + LIVE_PAGE, VORTEX_FIRST) == ct_lavos_vortex_colours[0][0]);
    return 0;
}

/* The second vortex takes the eras' rows and stills the wave, then hands its rows over. */
static int test_second_vortex(void)
{
    uint8_t *system = world_test_events()->system;

    program.room_commands = CT_PROGRAM_SECOND_VORTEX;
    core_frames(system, 1, 0);
    CHECK(core.second_vortex && !core.era && !program.room_commands);
    CHECK(colour_at(system + LIVE_PAGE, SECOND_FIRST) == ct_lavos_vortex_colours[1][0]);
    CHECK(!lavos_core_wave(&core, 8));
    program.room_commands = CT_PROGRAM_VORTEX_JOINS;
    core_frames(system, 1, 0);
    CHECK(!core.second_vortex && !colour_at(system + LIVE_PAGE, SECOND_FIRST));
    CHECK(colour_at(system + LIVE_PAGE, VORTEX_FIRST) == ct_lavos_vortex_colours[1][0]);
    program.room_commands = CT_PROGRAM_LOAD_ERA;
    program.cd45 = 2;
    core_frames(system, 1, 0);
    CHECK(core.era == 3 &&
          colour_at(system + BASE_PAGE, SECOND_FIRST) == ct_lavos_eras[2].colours[1]);
    return 0;
}

uint32_t lavos_run_tests(void)
{
    lavos_test_count = lavos_test_fail_line = 0;
    return (uint32_t)(test_rooms() || test_places() || test_beside_shell() ||
                      test_vortex_colours() || test_second_vortex());
}
