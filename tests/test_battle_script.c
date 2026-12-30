#include "battle_script.h"
#include "battle_layer_motion.h"
#include "battle_data.h"
#include "platform.h"
#include "palette_effect.h"
#include "storage_packet.h"
#include <string.h>

uint32_t battle_script_test_count, battle_script_test_fail_line;

/* Every dispatchable script, run to its end in a fixed arena: frames taken,
   0xFFFF for no end within the bound, 0x8000|op for an op that faulted.
   Order: PC techs 1-74, items BC-F1, 7x3 physicals, enemy techs 0-FF,
   enemy attacks 0-FF (table A then B). Read by tools/checks/battle_script_report.py. */
enum {
    CENSUS_TECHS = 0x74,
    CENSUS_ITEMS = 0xF2 - 0xBC,
    CENSUS_PHYS = 21,
    CENSUS_ENEMY_TECHS = 256,
    CENSUS_ENEMY_ATTACKS = 512,
    CENSUS_COUNT = CENSUS_TECHS + CENSUS_ITEMS + CENSUS_PHYS + CENSUS_ENEMY_TECHS +
        CENSUS_ENEMY_ATTACKS,
    CENSUS_LIMIT = 1800
};

enum { BG3_BLOCK_ENTRIES = 256 };

volatile uint16_t g_script_census[CENSUS_COUNT];
volatile uint32_t g_script_census_summary[4];
/* For a timeout: the first live track's index and op, and its cursor. */
volatile uint32_t g_script_stuck[CENSUS_COUNT];
static unsigned census_at;
/* The last timeout's tracks: live<<31 | park/move flags | ip. */
volatile uint32_t g_script_debug[CT_SCRIPT_TRACKS * 2];
static CtBattleScript script;
/* Each program test sets these before use; EWRAM has no room for one apiece. */
static CtBattleProgram scratch_program;
static uint16_t expected_block[BG3_BLOCK_ENTRIES], actual_block[BG3_BLOCK_ENTRIES];
#define CHECK(c)                                     \
    do {                                             \
        ++battle_script_test_count;                  \
        if (!(c)) {                                  \
            battle_script_test_fail_line = __LINE__; \
            return 1;                                \
        }                                            \
    } while (0)

static void arena(CtScriptCombatant *u, unsigned enemy)
{
    static const uint8_t xy[CT_SCRIPT_UNITS][2] = {
        {0x80, 0xB0}, {0x50, 0x98}, {0xB0, 0x98}, {0x80, 0x60}, {0x50, 0x50}, {0xB0, 0x50},
        {0x60, 0x78}, {0xA0, 0x78}, {0, 0},       {0, 0},       {0, 0}};
    unsigned i;
    memset(u, 0, sizeof(CtScriptCombatant) * CT_SCRIPT_UNITS);
    for (i = 0; i < 8; i++) {
        u[i].present = 1;
        u[i].x = xy[i][0];
        u[i].y = xy[i][1];
        u[i].sprite = (uint16_t)(i < 3 ? i : 256 + enemy);
        u[i].facing = i < 3 ? 0 : 1;
        u[i].cursor_x = 0;
        u[i].cursor_y = i < 3 ? -16 : (int8_t)ct_battle_e4_record(enemy)[6];
    }
}

static uint16_t run(const CtScriptAction *a, unsigned enemy)
{
    CtScriptCombatant u[CT_SCRIPT_UNITS];
    unsigned f;
    arena(u, enemy);
    if (!battle_script_begin(&script, a, u)) {
        return 0xFFFE;
    }
    for (f = 1; f <= CENSUS_LIMIT; f++) {
        unsigned e = battle_script_tick(&script);
        script.sound_count = 0;
        if (e & CT_SCRIPT_FAULT) {
            return (uint16_t)(0x8000 | script.fault_op);
        }
        if (e & CT_SCRIPT_END) {
            return (uint16_t)f;
        }
    }
    for (f = 0; f < CT_SCRIPT_TRACKS; f++) {
        const CtScriptTrack *k = script.track + f;
        g_script_debug[f * 2] = (uint32_t)k->live << 31 | (uint32_t)k->mv_on << 30 |
                                (uint32_t)k->fwd_on << 29 | (uint32_t)k->walk_on << 28 |
                                (k->ip & 0xFFFFF);
        g_script_debug[f * 2 + 1] = (uint32_t)(uint16_t)k->mv_n << 16 | (uint16_t)k->fwd_n;
    }
    for (f = 0; f < CT_SCRIPT_TRACKS; f++) {
        if (script.track[f].live && !(f >= 5 && f <= 7) && !(f == 4 && script.list[0] == 0xFF)) {
            uint32_t ip = script.track[f].ip;
            unsigned bank = ip >> 16;
            const uint8_t *b = bank == 0x0D ? ct_battle_bank_cd : ct_battle_bank_ce;
            g_script_stuck[census_at] = f << 28 | (uint32_t)b[ip & 0xFFFF] << 20 | (ip & 0xFFFFF);
            break;
        }
    }
    return 0xFFFF;
}

static void action(CtScriptAction *a, unsigned kind, unsigned id, unsigned actor)
{
    memset(a, 0, sizeof(*a));
    memset(a->targets, 0xFF, sizeof(a->targets));
    a->kind = (uint8_t)kind;
    a->id = (uint8_t)id;
    a->actor = (uint8_t)actor;
    a->melee = 1;
    a->co_actor[0] = a->co_actor[1] = 0xFF;
}

/* Op 8B shape 2 (CD/347D + CD/34F1): the centre row's span on every line above the centre,
   the flattened lower half below it. A column standing on a half-ellipse foot, with no
   narrowing upper half-circle between them (Haste, Geyser). */
static uint32_t shape2_column(void)
{
    static CtBattleProgram p;
    uint8_t pts[12] = {0};
    static const uint8_t st[64];
    unsigned at, l, cx = 0x80, cy = 0x70, r = 0x20, centre;
    for (at = 0; at < 0xFFFF && ct_battle_bank_d1[at + 1]; at++) {}
    CHECK(at < 0xFFFF);
    memset(&p, 0, sizeof(p));
    p.regs[0] = (uint8_t)r;
    p.regs[2] = (uint8_t)cx;
    p.regs[4] = (uint8_t)cy;
    p.shape_kind[0] = 2;
    CHECK(battle_window_op(&p, 0x8B, at, pts, st));
    centre = (unsigned)(p.win[0][cy][0] | p.win[0][cy][1] << 8);
    CHECK(p.win[0][cy][0] + r == cx && p.win[0][cy][1] == cx + r);
    for (l = 0; l < cy; l++) {
        CHECK((unsigned)(p.win[0][l][0] | p.win[0][l][1] << 8) == centre);
    }
    CHECK(p.win[0][cy + r / 2 - 1][0] > cx - r &&
          p.win[0][cy + r / 2 - 1][1] < cx + r); /* the foot narrows */
    return 0;
}

/* Delta Storm's D1/8088 fade over the dark arena and the D1/8097 reload. */
static int magus_delta_palette(void)
{
    CtBattleProgram *program = &script.program;
    static const uint8_t triangle_records[4][12] = {{0, 16, 56, 8, 0, 4, 0, 255, 255, 1, 1, 255},
                                                    {0, 32, 96, 8, 0, 1, 0, 128, 128, 1, 0, 128},
                                                    {0, 16, 9, 8, 0, 1, 0, 128, 128, 1, 0, 128},
                                                    {0x40, 25, 3, 8, 1, 2, 0, 95, 0, 1, 1, 95}};
    CtProgramFade fades[4];
    memset(program, 0, sizeof(*program));
    battle_program_load(program, CT_PROGRAM_DELTA_STORM);
    memcpy(program->record + 8, triangle_records, sizeof(triangle_records));
    CHECK(battle_program_magus_delta_fades(program, fades) == 4);
    CHECK(fades[0].dst == 16 && fades[0].count == 9);
    CHECK(palette_effect_color(0x0842, 0, fades[0].k, fades[0].kind) == 0x0421);
    CHECK(fades[1].dst == 25 && fades[1].count == 3);
    CHECK(palette_effect_color(0x6D25, 0, fades[1].k, fades[1].kind) == 0x722E);
    CHECK(palette_effect_color(0x4064, 0, fades[1].k, fades[1].kind) == 0x55AE);
    CHECK(fades[2].dst == 28 && fades[2].count == 4);
    CHECK(fades[3].dst == 32 && fades[3].count == 96);
    program->pal_id[1] = 0x0F;
    CHECK(battle_program_magus_delta_fades(program, fades) == 3);
    CHECK(fades[2].dst == 32);
    return 0;
}

static int block_entries_match(const uint16_t *expected, const uint16_t *actual)
{
    for (unsigned i = 0; i < BG3_BLOCK_ENTRIES; ++i) {
        if (expected[i] != actual[i]) {
            return 0;
        }
    }
    return 1;
}

/* Every effect's BG3 blocks decode to the same entries whole and resumed a
   few rows at a time (the renderer decodes the next block across frames). */
static uint32_t block_rows_match_whole(void)
{
    static CtBattleProgram p;
    uint16_t *const whole = expected_block, *const parts = actual_block;
    CtBlockCursor cursor;
    unsigned fx, n, step, blocks = 0;
    for (fx = 0; fx < 0xFF; fx++) {
        battle_program_load(&p, fx);
        if (!p.bg3) {
            continue;
        }
        for (n = 0; n < 64; n++) {
            int present = battle_program_block(&p, n, whole);
            for (step = 1; step <= 3; step++) {
                CHECK(battle_program_block_begin(&p, n, &cursor, parts) == present);
                while (!battle_program_block_rows(&cursor, parts, step)) {}
                CHECK(block_entries_match(whole, parts));
            }
            if (!present) {
                break;
            }
            ++blocks;
        }
    }
    CHECK(blocks > 13);
    return 0;
}

/* Renderer-bank changes must leave battle kernels intact. A scene packet
   may evict them; the next effect must restore them before executing. */
static uint32_t work_bank_transitions(void)
{
    static const uint8_t packet[] = {
        12, 0, 0, 0, CT_PACKET_LZ4_WORDS, 16, 0, 0, 0x48, 0x78, 0x56, 0x34, 0x12, 4, 0, 0};
    static uint32_t expanded[4];
    CtBattleProgram *const program = &scratch_program;
    uint16_t *const expected = expected_block, *const actual = actual_block;

    memset(program, 0, sizeof(*program));

    battle_program_load(program, 1);
    CHECK(battle_program_block(program, 0, expected));
    platform_frame_bank(PLATFORM_BANK_STAGE);
    CHECK(battle_program_block(program, 0, actual));
    CHECK(block_entries_match(expected, actual));
    platform_frame_bank(PLATFORM_BANK_FIELD);
    CHECK(ct_storage_unpack(expanded, sizeof(expanded), packet));
    for (unsigned i = 0; i < 4; i++) {
        CHECK(expanded[i] == 0x12345678u);
    }
    CHECK(battle_program_block(program, 0, actual));
    CHECK(block_entries_match(expected, actual));
    CHECK(shape2_column() == 0);
    return 0;
}

static uint32_t window_math_tables(void)
{
    enum { WINDOW_LINES = 224, WINDOW_ANGLES = 256, WINDOW_CENTER_X = 128, WINDOW_CENTER_Y = 112 };

    CtBattleProgram *program = &script.program;
    uint8_t points[12] = {0}, store[64] = {0};
    unsigned addresses[2] = {0, 0};

    for (unsigned pair = 0; pair < 2; pair++) {
        unsigned address;
        for (address = 0; address < 0xfffc; address++) {
            if (!ct_battle_bank_d1[address + 2] &&
                (ct_battle_bank_d1[address + 3] & 0x82) == pair * 2) {
                break;
            }
        }
        CHECK(address < 0xfffc);
        addresses[pair] = address;
    }
    for (unsigned divisor = 1; divisor < 256; divisor++) {
        for (unsigned distance = 0; distance < 256; distance++) {
            unsigned numerator = distance << 8;
            unsigned quotient = numerator * ct_battle_window_reciprocal[divisor] >> 16;
            quotient += numerator - quotient * divisor >= divisor;
            CHECK(quotient == numerator / divisor);
        }
    }
    for (unsigned angle = 0; angle < WINDOW_ANGLES; angle++) {
        int across = ct_battle_bank_ce[0xF28E + angle * 2] - WINDOW_CENTER_X;
        int down = ct_battle_bank_ce[0xF28F + angle * 2] - WINDOW_CENTER_Y;
        for (unsigned pair = 0; pair < 2; pair++) {
            memset(program, 0, sizeof(*program));
            memset(program->win[0], 0xaa, sizeof(program->win[0]));
            program->hp_angle[pair] = (uint8_t)angle;
            CHECK(battle_window_op(program, 0x97, addresses[pair], points, store));
            for (int line = 0; line < WINDOW_LINES; line++) {
                int intercept;
                if (down) {
                    intercept = WINDOW_CENTER_X + across * (line - WINDOW_CENTER_Y) / down;
                } else {
                    int direction = across > 0 ? 1 : -1;
                    intercept =
                        WINDOW_CENTER_X + direction * (line < WINDOW_CENTER_Y ? -65535 : 65535);
                }
                if (intercept < 0) {
                    intercept = 0;
                }
                if (intercept > 255) {
                    intercept = 255;
                }
                unsigned expected =
                    angle < 128 ? (unsigned)intercept << 8 : 0xff00u | (unsigned)intercept;
                const uint16_t *actual = (const uint16_t *)(const void *)program->win[0][line];
                CHECK(actual[pair] == expected);
                CHECK(actual[pair ^ 1] == 0xaaaa);
            }
        }
    }
    return 0;
}

static unsigned mapped_point_calls;

static void map_test_points(uint8_t *points, unsigned count)
{
    mapped_point_calls += count;
    for (unsigned pair = 0; pair < count; pair++) {
        points[pair * 2] = (uint8_t)(points[pair * 2] + 27);
        points[pair * 2 + 1] = (uint8_t)(points[pair * 2 + 1] + 17);
    }
}

static int script_bytes_equal(const void *first, const void *second, unsigned size)
{
    const uint8_t *left = (const uint8_t *)first;
    const uint8_t *right = (const uint8_t *)second;
    for (unsigned byte = 0; byte < size; byte++) {
        if (left[byte] != right[byte]) {
            return 0;
        }
    }
    return 1;
}

static uint32_t lazy_program_points(void)
{
    static CtBattleProgram eager;
    CtBattleProgram *lazy = &script.program;
    uint8_t first_store[64], second_store[64], mapped[12];

    for (unsigned effect = 0; effect < 255; effect++) {
        battle_program_load(&eager, effect);
        battle_program_load(lazy, effect);
        memset(first_store, 0, sizeof(first_store));
        first_store[0x1b] = 1;
        memcpy(second_store, first_store, sizeof(first_store));
        for (unsigned frame = 0; frame < 128; frame++) {
            for (unsigned point = 0; point < sizeof(mapped); point++) {
                first_store[0x20 + point] = (uint8_t)(frame * 7 + point * 13);
                second_store[0x20 + point] = first_store[0x20 + point];
            }
            memcpy(mapped, first_store + 0x20, sizeof(mapped));
            map_test_points(mapped, sizeof(mapped) / 2);
            battle_program_frame(&eager, first_store, mapped);
            mapped_point_calls = 0;
            battle_program_frame_mapped(lazy, second_store, second_store + 0x20, map_test_points);
            CHECK(mapped_point_calls <= sizeof(mapped) / 2);
            CHECK(script_bytes_equal(&eager, lazy, sizeof(eager)));
            CHECK(script_bytes_equal(first_store, second_store, sizeof(first_store)));
        }
    }
    memset(lazy, 0, sizeof(*lazy));
    lazy->done = 1;
    mapped_point_calls = 0;
    battle_program_frame_mapped(lazy, second_store, second_store + 0x20, map_test_points);
    CHECK(!mapped_point_calls);
    return 0;
}

static uint32_t cached_script_ownership(void)
{
    CtScriptCombatant units[CT_SCRIPT_UNITS];
    CtScriptAction request;
    arena(units, 0x0c);
    for (unsigned target_count = 1; target_count <= CT_SCRIPT_UNITS - 3; target_count++) {
        action(&request, CT_SCRIPT_PC_TECH, 3, 0);
        for (unsigned target = 0; target < target_count; target++) {
            request.targets[target] = (uint8_t)(target + 3);
        }
        CHECK(battle_script_begin(&script, &request, units));
        for (unsigned unit = 0; unit < CT_SCRIPT_UNITS; unit++) {
            unsigned expected = 0;
            for (unsigned role = 0; role < 8; role++) {
                expected |= script.role[role] == (int8_t)unit;
            }
            for (unsigned target = 0; target < CT_SCRIPT_UNITS && script.list[target] != 0xff;
                 target++) {
                expected |= script.list[target] == unit;
            }
            CHECK(battle_script_owns(&script, unit) == (int)expected);
        }
    }
    memset(&script, 0, sizeof(script));
    memset(script.role, 0xff, sizeof(script.role));
    memset(script.list, 0xff, sizeof(script.list));
    script.on = 1;
    script.role[7] = 5;
    script.list[0] = 9;
    CHECK(battle_script_owns(&script, 5));
    CHECK(battle_script_owns(&script, 9));
    CHECK(!battle_script_owns(&script, 0));
    CHECK(battle_script_owns(&script, 255));
    return 0;
}

/* CF/FBAE + CC/E3FC: every effect object starts at $A5E3 = 0x20 | ($2989 & 0x10), and
   op DA (C1/75AD) restores that value, not a fixed 0x20. The Ocean Palace Lavos fight
   ($2989 0x91) draws its objects at OBJ priority 3. */
static int object_attribute_from_battle_flags(void)
{
    CtScriptCombatant units[CT_SCRIPT_UNITS];
    CtScriptAction request;
    unsigned flags, object;
    arena(units, 0x0c);
    for (flags = 0; flags < 2; flags++) {
        unsigned expected = flags ? 0x30 : 0x20;
        action(&request, CT_SCRIPT_PC_TECH, 3, 0);
        request.targets[0] = 3;
        request.battle_flags = (uint8_t)(flags ? 0x91 : 0x81);
        CHECK(battle_script_begin(&script, &request, units));
        CHECK(script.object_attr == expected);
        for (unsigned unit = 0; unit < CT_SCRIPT_UNITS; unit++) {
            CHECK((script.unit[unit].priority & 0x30) == expected);
        }
        for (object = 0; object < CT_SCRIPT_OBJECTS; object++) {
            CHECK(script.object[object].attr == expected);
        }
    }
    return 0;
}

/* The line-scroll ops (battle_layer_motion.h) on the page the frame shows. */
static int layer_motion_programs(void)
{
    enum {
        EDGE = 0xC0,
        STILL_REACH = 0x60,
        FLATTEN = 0x04,
        MEND = 0x15,
        BREAK = 0x16,
        NOT_ONE = 0xFF
    };

    CtBattleProgram *const program = &scratch_program;
    const uint8_t point[2] = {0x40, 0x50};
    memset(program, 0, sizeof(*program));
    program->raster_mode = CT_PROGRAM_LINE_SCROLL;
    CtProgramSlot *const slot = program->slot;

    /* D1/EEA5: every row above the edge shows the picture's row at it; the edge climbs. */
    CHECK(battle_layer_op(program, slot, CT_PROGRAM_OP_STRETCH, 0, point));
    const int16_t (*lines)[2] = battle_layer_lines(program);
    CHECK(lines[0][1] == EDGE - 1 && lines[EDGE - 1][1] == 0 && lines[EDGE][1] == 0);
    CHECK(program->sweep[0] == 1);

    /* The next frame's page starts as the one shown, and 80 04 flattens it. */
    ++program->clock;
    battle_layer_carry_lines(program);
    CHECK(battle_layer_lines(program)[0][1] == EDGE - 1);
    CHECK(battle_layer_table_command(program, FLATTEN) && battle_layer_lines(program)[0][1] == 0);

    /* D1/EFD0 with no reach left leaves the picture at the slot's place. */
    program->sweep[0] = STILL_REACH;
    slot->anchor_x = -12;
    slot->ofs_y = 7;
    unsigned no_change = 0;
    while (ct_battle_bank_d1[no_change + 1]) {
        ++no_change;
    }
    CHECK(battle_layer_op(program, slot, CT_PROGRAM_OP_RIPPLE_SETTLE, no_change, point));
    lines = battle_layer_lines(program);
    CHECK(lines[0][0] == -12 && lines[0][1] == 7 && lines[CT_PROGRAM_SCROLL_LINES - 2][0] == -12);

    /* CD/2AC6 breaks at most three rows a frame; CD/2AEF mends them all. */
    unsigned broken = 0;
    CHECK(battle_layer_table_command(program, BREAK));
    for (unsigned line = 0; line < CT_PROGRAM_SCROLL_LINES; line++) {
        broken += program->line_break[line] != 0;
    }
    CHECK(broken && broken <= 3);
    CHECK(battle_layer_table_command(program, MEND));
    for (unsigned line = 0; line < CT_PROGRAM_SCROLL_LINES; line++) {
        CHECK(!program->line_break[line]);
    }

    /* CD/1C63 stays within its radii of the point. */
    CHECK(battle_layer_op(program, slot, CT_PROGRAM_OP_ORBIT_POINT, no_change, point));
    CHECK(slot->anchor_x <= 0 && slot->anchor_x > -256 && slot->anchor_y <= 0 &&
          slot->anchor_y > -256);
    CHECK(!battle_layer_op(program, slot, NOT_ONE, 0, point) &&
          !battle_layer_table_command(program, NOT_ONE));
    return 0;
}

/* The party starts in the palettes that take colour math and enemies outside them
   (`$993C`); op C9 flips both. A fade of the flash row shows its base ramp. */
static int palettes_under_math(void)
{
    enum { FLASH_ROW = 0xC0, BASE = 0xFF, HALF = 0x80 };

    CtScriptCombatant units[CT_SCRIPT_UNITS];
    CtScriptAction request;
    uint8_t before[CT_SCRIPT_UNITS];
    arena(units, 0x0c);
    action(&request, CT_SCRIPT_PC_TECH, 3, 0);
    request.targets[0] = 3;
    CHECK(battle_script_begin(&script, &request, units));
    CHECK(script.unit[0].lit && script.unit[2].lit && !script.unit[3].lit);
    for (unsigned unit = 0; unit < CT_SCRIPT_UNITS; unit++) {
        before[unit] = script.unit[unit].lit;
    }
    script.lead = 0;
    script.program.staged_mode |= CT_PROGRAM_MATH_SWAP;
    battle_script_tick(&script);
    CHECK(!(script.program.staged_mode & CT_PROGRAM_MATH_SWAP));
    for (unsigned unit = 0; unit < CT_SCRIPT_UNITS; unit++) {
        CHECK(script.unit[unit].lit == (before[unit] ^ 1));
    }

    CtBattleProgram *const program = &scratch_program;
    memset(program, 0, sizeof(*program));
    CHECK(battle_program_flash_level(program) == -1);
    program->page[program->page_writes++] = (CtProgramFade){FLASH_ROW, 16, HALF, 0};
    CHECK(battle_program_flash_level(program) == HALF);
    program->page[program->page_writes++] = (CtProgramFade){FLASH_ROW, 16, 0, BASE};
    CHECK(battle_program_flash_level(program) == 256);
    return 0;
}

/* CD/2D4A's COLDATA bands: Aura Whirl (effect 3) and Frog Squash (41) draw them on a
   fixed-colour BG3; effect 4 draws them too, with BG3 on its sub screen as well.
   A band is one channel rising and falling in steps of 2 over 32 bands, blue first,
   a line each. */
static int color_band_programs(void)
{
    CtBattleProgram *const program = &scratch_program;
    memset(program, 0, sizeof(*program));
    battle_program_load(program, 3);
    CHECK(program->band_table);
    battle_program_load(program, CT_PROGRAM_FROG_SQUASH);
    CHECK(program->band_table);
    battle_program_load(program, 4);
    CHECK(program->band_table);
    CHECK(battle_program_band_tint(0) == 0);
    CHECK(battle_program_band_tint(15) == 30u << 10);
    CHECK(battle_program_band_tint(16) == 30u << 10);
    CHECK(battle_program_band_tint(47) == 30u << 5);
    CHECK(battle_program_band_tint(95) == 0);
    program->ramp_phase = 2;
    CHECK(battle_program_band(program, 0) == 2 && battle_program_band(program, 95) == 1);
    CHECK(battle_program_band(program, 4) == 6 && battle_program_band(program, 5) == 7);
    return 0;
}

/* Op 8F's scroll wave (CD/253B). The table matches the SNES's $0A00 at phase 135 in
   Rainbow Storm (effect 3A, read from the oracle). Effect 3A's program arms a 32-entry
   BG3 wave whose phase steps 4 a frame; Aura Whirl and Prism Beam (effect 3) run no 8F. */
static int wave_programs(void)
{
    static const int8_t snes_table[CT_PROGRAM_WAVE_SHORT] = {
        -1, -2, -4, -5, -6, -7, -7, -7, -7, -7, -6, -5, -4, -3, -1, 0,
        1,  2,  4,  5,  6,  7,  7,  7,  7,  7,  6,  5,  4,  3,  1,  0};

    enum { RAINBOW_STORM = 0x3A, PRISM_BEAM = 3, FRAMES = 300 };

    CtBattleProgram *program = &script.program;
    uint8_t store[64], points[12] = {0};
    unsigned frame, waved = 0, previous_phase = 0, previous_waved = 0;
    program->wave_entries = CT_PROGRAM_WAVE_SHORT;
    program->wave_amplitude = 8;
    program->wave_phase = 135;
    int8_t wave[CT_PROGRAM_WAVE_SHORT];
    battle_program_fill_wave(program, wave);
    for (unsigned entry = 0; entry < CT_PROGRAM_WAVE_SHORT; entry++) {
        CHECK(battle_program_wave(program, entry) == snes_table[entry]);
        CHECK(wave[entry] == snes_table[entry]);
    }
    battle_program_load(program, RAINBOW_STORM);
    memset(store, 0, sizeof(store));
    store[0x1b] = 1;
    for (frame = 0; frame < FRAMES; frame++) {
        battle_program_frame(program, store, points);
        if (program->wave_entries) {
            CHECK(program->wave_entries == CT_PROGRAM_WAVE_SHORT);
            CHECK(program->wave_amplitude == 8 && program->wave_layers == CT_PROGRAM_WAVE_BG3);
            if (previous_waved) {
                CHECK((uint8_t)(program->wave_phase - previous_phase) == 4);
            }
            ++waved;
        }
        previous_waved = program->wave_entries != 0;
        previous_phase = program->wave_phase;
    }
    CHECK(waved > 100);
    battle_program_load(program, PRISM_BEAM);
    memset(store, 0, sizeof(store));
    store[0x1b] = 1;
    for (frame = 0; frame < FRAMES; frame++) {
        battle_program_frame(program, store, points);
        CHECK(!program->wave_entries);
    }
    return 0;
}

/* Ice Sword II's program (effect 69) cuts the ice with op E7: the split widens to 26 pixels and
   holds between the steps (CD/187E adds nothing for FF), so the slices never close again. */
static int split_program(void)
{
    enum { ICE_SWORD_II = 0x69, FRAMES = 600, WIDEST = 26 };

    CtBattleProgram *program = &script.program;
    uint8_t store[64], points[12] = {0};
    int split = 0, held = 0;
    battle_program_load(program, ICE_SWORD_II);
    memset(store, 0, sizeof(store));
    store[0x1b] = 1;
    for (unsigned frame = 0; frame < FRAMES && split < WIDEST; ++frame) {
        store[0x1a] = frame >= FRAMES / 2;
        battle_program_frame(program, store, points);
        if (!program->wave_is_split) {
            continue;
        }
        CHECK(program->wave_split == split || program->wave_split == split + 1);
        held += split && program->wave_split == split;
        split = program->wave_split;
        CHECK(battle_program_wave(program, 0) == split);
        CHECK(battle_program_wave(program, CT_PROGRAM_WAVE_LONG / 2) == -split);
    }
    CHECK(split == WIDEST && held > WIDEST);
    return 0;
}

/* palette_map_span through palette_effect_curves gives palette_effect_color for every
   kind the curves are exact for, every 17th k, and colours that walk each channel. */
static uint32_t palette_curves_match_color(void)
{
    uint16_t source[64], mapped[64];
    uint8_t curve[3][32];
    unsigned kind, k, i;
    for (i = 0; i < 64; i++) {
        source[i] = (uint16_t)((i & 31) | ((31 - (i & 31)) << 5) | (((i * 7) & 31) << 10));
    }
    for (kind = 0; kind < 256; kind++) {
        if (!palette_effect_curves_exact(kind)) {
            continue;
        }
        for (k = 0; k < 256; k += 17) {
            palette_effect_curves(k, kind, curve);
            palette_map_span(mapped, source, 64, (const uint8_t (*)[32])curve);
            for (i = 0; i < 64; i++) {
                CHECK(mapped[i] == palette_effect_color(source[i], 0xFFFF, k, kind));
            }
        }
    }
    CHECK(!palette_effect_curves_exact(0x21));
    CHECK(!palette_effect_curves_exact(0x24));
    return 0;
}

static int pose_publication_gate(void)
{
    enum { PAUSE = 10, FIRST_CURSOR = 0xFF, DWELL = 2 };

    memset(&script, 0, sizeof(script));
    memset(script.role, 0xFF, sizeof(script.role));
    memset(script.list, 0xFF, sizeof(script.list));
    script.on = 1;
    script.track[0].live = 1;
    script.track[0].pause = PAUSE;
    script.unit[0].present = 1;
    script.unit[0].pm_mode = 1;
    script.unit[0].pm_cur = FIRST_CURSOR;
    script.unit[0].pm_dwell = DWELL;
    script.program.pose_gate = 1;
    battle_script_tick(&script);
    CHECK(script.unit[0].pm_dwell == 1);
    CHECK(script.unit[0].pm_cur == FIRST_CURSOR);
    battle_script_tick(&script);
    CHECK(script.unit[0].pm_dwell == 0);
    CHECK(script.unit[0].pm_cur == FIRST_CURSOR);
    script.program.pose_gate = 0;
    battle_script_tick(&script);
    CHECK(script.unit[0].pm_cur == 0);
    CHECK(script.unit[0].pm_dwell != 0);
    return 0;
}

static int restore_own_motion(void)
{
    enum { RETURN_SPEED_IP = 0x0E1F14, FROG = 4, FAST_SPEED = 4, OWN_SPEED = 2 };

    memset(&script, 0, sizeof(script));
    memset(script.role, 0xFF, sizeof(script.role));
    memset(script.list, 0xFF, sizeof(script.list));
    script.on = 1;
    script.role[0] = 0;
    script.track[0].live = 1;
    script.track[0].ip = RETURN_SPEED_IP;
    script.track[0].speed = FAST_SPEED;
    script.track[0].rate = 1;
    script.unit[0].present = 1;
    script.unit[0].sprite = FROG;
    script.unit[0].speed = FAST_SPEED;
    script.unit[0].rate = 1;
    battle_script_tick(&script);
    CHECK(script.track[0].speed == OWN_SPEED);
    CHECK(script.unit[0].speed == OWN_SPEED);
    CHECK(script.track[0].rate == 1);
    return 0;
}

static int homing_quadrant_turn(void)
{
    enum { HOMING_IP = 0x0DCF95, EFFECT_TRACK = 9, EFFECT = 1 };

    static const uint8_t headings[] = {0, 63, 64, 127, 128, 191, 192, 255};
    /* C1:53B0 with the target due east, including its half-turn tie. */
    static const uint8_t directions[] = {1, 1, 1, 1, 0, 0, 0, 0};
    for (unsigned index = 0; index < sizeof(headings); ++index) {
        memset(&script, 0, sizeof(script));
        memset(script.role, 0xFF, sizeof(script.role));
        memset(script.list, 0xFF, sizeof(script.list));
        script.on = 1;
        script.role[3] = 0;
        script.unit[0].present = 1;
        script.unit[0].x = 176;
        script.unit[0].y = 93;
        script.track[EFFECT_TRACK].live = 1;
        script.track[EFFECT_TRACK].ip = HOMING_IP;
        script.object[EFFECT].x = 64;
        script.object[EFFECT].y = 93;
        script.object[EFFECT].head = headings[index];
        script.object[EFFECT].speed = 4;
        script.object[EFFECT].rate = 1;
        script.object[EFFECT].link = 0xFF;
        script.object[EFFECT].attach = 0xFF;
        battle_script_tick(&script);
        CHECK(script.object[EFFECT].moving);
        CHECK(script.object[EFFECT].m7_dir == directions[index]);
    }
    return 0;
}

static int target_effect_program(void)
{
    enum { TARGET_PROGRAM_TECH = 122, CASTER = 3, BLUE_IMP = 12 };

    static const uint8_t cases[][3] = {
        {0, 0xFF, 0x8A},
        {7, 0xFF, 0x89},
        {0, 7, 0x88},
        {7, 7, 0x88},
    };
    CtScriptCombatant units[CT_SCRIPT_UNITS];
    CtScriptAction action = {0};
    arena(units, BLUE_IMP);
    action.kind = CT_SCRIPT_ENEMY_TECH;
    action.id = TARGET_PROGRAM_TECH;
    action.actor = CASTER;
    memset(action.co_actor, 0xFF, sizeof(action.co_actor));
    for (unsigned index = 0; index < sizeof(cases) / sizeof(cases[0]); ++index) {
        memset(action.targets, 0xFF, sizeof(action.targets));
        action.targets[0] = cases[index][0];
        action.targets[1] = cases[index][1];
        CHECK(battle_script_begin(&script, &action, units));
        CHECK(script.program_fx == cases[index][2]);
        CHECK(script.program.fx == cases[index][2]);
    }
    return 0;
}

static int object_slide_heading(void)
{
    enum { SLIDE_IP = 0x0DE196, EFFECT_TRACK = 8, WEST = 128 };

    memset(&script, 0, sizeof(script));
    memset(script.role, 0xFF, sizeof(script.role));
    memset(script.list, 0xFF, sizeof(script.list));
    script.on = 1;
    script.track[EFFECT_TRACK].live = 1;
    script.track[EFFECT_TRACK].ip = SLIDE_IP;
    script.track[EFFECT_TRACK].speed = 4;
    script.track[EFFECT_TRACK].rate = 1;
    script.object[0].x = 207;
    script.object[0].y = 128;
    script.object[0].link = 0xFF;
    script.object[0].attach = 0xFF;
    battle_script_tick(&script);
    CHECK(script.track[EFFECT_TRACK].mv_on);
    CHECK(script.track[EFFECT_TRACK].head == WEST);
    CHECK(script.object[0].head == WEST && script.object[0].bearing == WEST);
    return 0;
}

static int absent_co_actor_track(void)
{
    enum { WAITING_POSE_IP = 0x0DC05F };

    memset(&script, 0, sizeof(script));
    memset(script.role, 0xFF, sizeof(script.role));
    memset(script.list, 0xFF, sizeof(script.list));
    script.on = 1;
    script.role[0] = 0;
    script.track[0].live = 1;
    script.track[0].pause = 3;
    script.track[1].live = 1;
    script.track[1].ip = WAITING_POSE_IP;
    battle_script_tick(&script);
    CHECK(script.track[1].ip == WAITING_POSE_IP);
    battle_script_tick(&script);
    CHECK(script.track[1].ip == WAITING_POSE_IP);
    CHECK(!script.tail);
    return 0;
}

static int pc0_alias_hop(void)
{
    enum { HOP_IP = 0x0E30A3, PC_X = 120, PC_Y = 207, EFFECT_TRACK = 11, EFFECT = 3 };

    memset(&script, 0, sizeof(script));
    memset(script.role, 0xFF, sizeof(script.role));
    memset(script.list, 0xFF, sizeof(script.list));
    script.on = 1;
    script.unit[0].present = 1;
    script.unit[0].x = PC_X;
    script.unit[0].y = PC_Y;
    script.track[EFFECT_TRACK].live = 1;
    script.track[EFFECT_TRACK].ip = HOP_IP;
    script.track[EFFECT_TRACK].speed = 1;
    script.track[EFFECT_TRACK].rate = 1;
    script.object[EFFECT].x = 100;
    script.object[EFFECT].y = 140;
    script.object[EFFECT].link = 0xFF;
    script.object[EFFECT].attach = 0xFF;
    battle_script_tick(&script);
    CHECK(script.track[EFFECT_TRACK].ip == HOP_IP);
    CHECK(script.track[EFFECT_TRACK].mv_on);
    CHECK(script.point_x == PC_X && script.point_y == PC_Y);
    return 0;
}

static int forward_wall(void)
{
    enum { CELL_AHEAD = 0x13, FORWARD_IP = 0x0D9D3D, NEXT_IP = 0x0D9D3E };

    static const uint8_t flags[] = {0, 0x40, 0x80};
    uint8_t saved = g_battle_grid[CELL_AHEAD];
    for (unsigned index = 0; index < sizeof(flags); ++index) {
        memset(&script, 0, sizeof(script));
        memset(script.role, 0xFF, sizeof(script.role));
        memset(script.list, 0xFF, sizeof(script.list));
        script.on = 1;
        script.track[8].live = 1;
        script.track[8].ip = FORWARD_IP;
        script.track[8].head = 0xC0;
        script.track[8].speed = 2;
        script.track[8].rate = 1;
        script.object[0].x = 54;
        script.object[0].y = 40;
        script.object[0].link = 0xFF;
        script.object[0].attach = 0xFF;
        g_battle_grid[CELL_AHEAD] = flags[index];
        battle_script_tick(&script);
        CHECK(script.track[8].ip == (flags[index] ? NEXT_IP : FORWARD_IP));
        CHECK(script.track[8].fwd_on == !flags[index]);
    }
    g_battle_grid[CELL_AHEAD] = saved;
    return 0;
}

static int missed_effect_setup(void)
{
    enum { NO_EFFECT = 0xFF, ALWAYS_LOAD_TECH = 0x37 };

    static const uint8_t techs[] = {3, 0x0D, ALWAYS_LOAD_TECH};
    CtScriptCombatant units[CT_SCRIPT_UNITS];
    CtScriptAction a;

    arena(units, 0x0C);
    for (unsigned i = 0; i < sizeof(techs); ++i) {
        unsigned loaded_effect;
        unsigned loaded_lead;

        action(&a, CT_SCRIPT_PC_TECH, techs[i], 0);
        a.targets[0] = 3;
        a.arena_effect_flags = 4;
        CHECK(battle_script_begin(&script, &a, units));
        loaded_effect = script.program.fx;
        loaded_lead = script.lead;
        CHECK(loaded_effect != NO_EFFECT);
        a.alternate = 1;
        CHECK(battle_script_begin(&script, &a, units));
        CHECK(script.program_fx == loaded_effect);
        if (techs[i] == ALWAYS_LOAD_TECH) {
            CHECK(script.program.fx == loaded_effect);
            CHECK(script.lead == loaded_lead);
        } else {
            CHECK(script.program.fx == NO_EFFECT);
            CHECK(!script.program.bg3);
            CHECK(!script.program.slot[0].on && !script.program.slot[1].on);
            CHECK(script.lead < loaded_lead);
        }
        a.retain_miss_effect = 1;
        CHECK(battle_script_begin(&script, &a, units));
        CHECK(script.program.fx == loaded_effect);
        CHECK(script.lead == loaded_lead);
    }
    return 0;
}

uint32_t battle_script_run_tests(void)
{
    CtScriptAction a;
    unsigned i, n = 0, ended = 0, timeouts = 0, faults = 0;
    battle_script_test_count = battle_script_test_fail_line = 0;
    if (window_math_tables()) {
        return 1;
    }
    if (lazy_program_points()) {
        return 1;
    }
    if (cached_script_ownership()) {
        return 1;
    }
    if (object_attribute_from_battle_flags()) {
        return 1;
    }
    if (layer_motion_programs() || palettes_under_math()) {
        return 1;
    }
    if (color_band_programs()) {
        return 1;
    }
    if (wave_programs()) {
        return 1;
    }
    if (split_program()) {
        return 1;
    }
    CHECK(missed_effect_setup() == 0);
    CHECK(forward_wall() == 0);
    CHECK(pose_publication_gate() == 0);
    CHECK(restore_own_motion() == 0);
    CHECK(pc0_alias_hop() == 0);
    CHECK(homing_quadrant_turn() == 0);
    CHECK(absent_co_actor_track() == 0);
    CHECK(object_slide_heading() == 0);
    CHECK(target_effect_program() == 0);
    memset(&script, 0, sizeof(script));
    script.on = 1;
    script.store[0x1b] = 1;
    if (shape2_column()) {
        return 1;
    }
    if (block_rows_match_whole()) {
        return 1;
    }
    CHECK(magus_delta_palette() == 0);
    if (palette_curves_match_color()) {
        return 1;
    }
    if (work_bank_transitions()) {
        return 1;
    }
    script.program.slot[0] = (CtProgramSlot){.p = 0xa1cd, .on = 1, .divider = 1, .left = 1};
    CHECK(battle_script_tick(&script) & CT_SCRIPT_PALETTE_SWAP);
    CHECK(!(script.program.staged_mode & CT_PROGRAM_PALETTE_SWAP));
    {
        /* A white fade of red alone (FD:E64F) writes one byte of each colour, so green
           and blue stay as the older fade left them; a later whole fade replaces both. */
        CtBattleProgram *const program = &scratch_program;
        uint8_t store[64] = {0}, points[12] = {0};
        CtProgramFade shown[4];

        enum { DARK = 0, RED_WHITE = 0x21, DARK_GREEN_BLUE = 0x16 };

        memset(program, 0, sizeof(*program));
        program->page[0] = (CtProgramFade){0x10, 0x38, 0x80, DARK};
        program->page[1] = (CtProgramFade){0x10, 0x38, 0xC0, RED_WHITE};
        program->page_writes = 2;
        CHECK(battle_program_fades(program, shown, 4) == 2);
        CHECK(shown[0].k == 0xC0 && shown[0].kind == RED_WHITE && shown[0].count == 0x38);
        CHECK(shown[1].k == 0x80 && shown[1].kind == DARK_GREEN_BLUE && shown[1].count == 0x38);
        /* Record 8 darkens the same page: one write is left. */
        const uint8_t darken[12] = {0x50, 0x10, 0x38, 8, 0, 1, 0, 0x80, 0xFF, 0, 0, 0};
        memcpy(program->record[8], darken, sizeof(darken));
        battle_program_frame(program, store, points);
        CHECK(program->page_writes == 1);
        CHECK(battle_program_fades(program, shown, 4) == 1 && shown[0].k == 0x88 &&
              shown[0].kind == DARK);
    }
    {
        /* Record modes 20 and 30 turn BG3's three colours (FD/E532, FD/E4E8), and leave
           the page's fades alone. */
        CtBattleProgram *const program = &scratch_program;
        uint8_t store[64] = {0}, points[12] = {0};
        CtProgramFade shown[4];
        for (unsigned up = 0; up < 2; up++) {
            memset(program, 0, sizeof(*program));
            for (unsigned i = 0; i < 6; i++) {
                program->bg3_colours[i] = (uint16_t)(i + 1);
            }
            program->page[0] = (CtProgramFade){0x10, 0x38, 0x80, 0};
            program->page_writes = 1;
            const uint8_t rotate[12] = {
                (uint8_t)(up ? 0x30 : 0x20), 0x19, 2, 8, 0, 1, 0, 0, 0, 0, 0, 0};
            memcpy(program->record[11], rotate, sizeof(rotate));
            battle_program_frame(program, store, points);
            CHECK(program->bg3_colours[0] == (up ? 3 : 2) &&
                  program->bg3_colours[2] == (up ? 2 : 1));
            CHECK(program->bg3_colours[3] == 4 && program->bg3_serial == 1);
            CHECK(battle_program_fades(program, shown, 4) == 1 && shown[0].count == 0x38);
        }
    }
    {
        /* CD/0C69 arms new records without writing colour: a page the old
           record darkened stays dark until the new one's first step, and what
           that step does not cover stays dark after it. */
        CtBattleProgram *const program = &scratch_program;
        memset(program, 0, sizeof(*program));
        uint8_t store[64] = {0}, points[12] = {0};
        CtProgramFade shown[4];
        unsigned page;
        for (page = 0; page < 2; page++) {
            memset(program, 0, sizeof(*program));
            program->page[0] = (CtProgramFade){0x10, 0x38, 0x80, 0};
            program->page_writes = 1;
            program->staged[0] = 0x50;
            program->staged[1] = (uint8_t)(page ? 0x20 : 0x10);
            program->staged[2] = 0x38;
            program->staged[3] = 8;
            program->staged[5] = 3;
            program->staged[7] = 0x80;
            program->staged[8] = 0xFF;
            program->staged_mode = CT_PROGRAM_PALETTE_STAGE;
            battle_program_frame(program, store, points);
            CHECK(battle_program_fades(program, shown, 4) == 1 && shown[0].k == 0x80 &&
                  shown[0].dst == 0x10);
            battle_program_frame(program, store, points);
            battle_program_frame(program, store, points);
            CHECK(battle_program_fades(program, shown, 4) == 1 + page && shown[0].k == 0x88);
            if (page) {
                CHECK(shown[1].k == 0x80 && shown[1].dst == 0x10 && shown[1].count == 0x10);
            }
        }
    }
    {
        CtScriptCombatant units[CT_SCRIPT_UNITS];
        unsigned lead;
        arena(units, 0x0c);
        action(&a, CT_SCRIPT_PC_TECH, 3, 0);
        a.targets[0] = 3;
        CHECK(battle_script_begin(&script, &a, units) && script.program.bg3);
        lead = script.lead;
        a.arena_effect_flags = 4;
        CHECK(battle_script_begin(&script, &a, units) && script.lead == lead + 15 &&
              script.program.display_mask == 0xff);
        a.arena_effect_flags = 5;
        CHECK(battle_script_begin(&script, &a, units) && script.lead == lead + 31 &&
              script.program.display_mask == 0xfd);
    }
    {
        CtScriptCombatant units[CT_SCRIPT_UNITS];
        unsigned frame, heard = 0, ended_cyclone = 0;
        arena(units, 0x0c);
        action(&a, CT_SCRIPT_PC_TECH, 1, 0);
        a.targets[0] = 3;
        CHECK(battle_script_begin(&script, &a, units));
        for (frame = 0; frame < CENSUS_LIMIT; frame++) {
            unsigned event = battle_script_tick(&script), k;
            for (k = 0; k < script.sound_count; k++) {
                if (script.sound[k].command == 0x18) {
                    if (script.sound[k].id == 0x91) {
                        heard |= 1;
                    }
                    if (script.sound[k].id == 0xff) {
                        heard |= 2;
                    }
                }
            }
            script.sound_count = 0;
            CHECK(!(event & CT_SCRIPT_FAULT));
            if (event & CT_SCRIPT_END) {
                ended_cyclone = 1;
                break;
            }
        }
        CHECK(ended_cyclone && heard == 3);
    }
    {
        CtScriptCombatant units[CT_SCRIPT_UNITS];
        /* The BG3 slot's height on each frame of the first leap, from the untouched
           SNES program ($CA60). The OBJ slot mirrors it: the two always add to -1. */
        static const int8_t leap[] = {-53, -45, -38, -31, -24, -17, -11, -5, 1,  7,  12,
                                      17,  22,  27,  31,  35,  39,  43,  46, 49, 52, 54,
                                      57,  59,  61,  62,  64,  65,  66,  66, 66, 66};

        enum { FROG_SQUASH_TECH = 0x28, LEAP_START = -61, LEAP_FRAMES = sizeof(leap) };

        unsigned frame, eye_frames = 0, ramp_frames = 0, leap_frame = 0, shake_frames = 0;
        arena(units, 0x0c);
        action(&a, CT_SCRIPT_PC_TECH, FROG_SQUASH_TECH, 0);
        a.char_id = 4;
        a.targets[0] = 3;
        CHECK(battle_script_begin(&script, &a, units));
        for (frame = 0; frame < CENSUS_LIMIT && script.on; ++frame) {
            CHECK(!(battle_script_tick(&script) & CT_SCRIPT_FAULT));
            eye_frames += script.program.frog_objects;
            ramp_frames += script.program.ramp_phase < CT_PROGRAM_RAMP_BANDS;
            const CtProgramSlot *slots = script.program.slot;
            if (leap_frame < LEAP_FRAMES && slots[0].leap_step && slots[0].ofs_y != LEAP_START) {
                CHECK(slots[0].ofs_y == leap[leap_frame]);
                CHECK(slots[1].ofs_y == -1 - leap[leap_frame]);
                ++leap_frame;
            }
            shake_frames += script.program.shake[0][0] != 0 && script.program.shake[1][0] != 0;
            script.sound_count = 0;
        }
        CHECK(!script.on);
        CHECK(leap_frame == LEAP_FRAMES);
        CHECK(shake_frames > 0 && !script.program.shake[0][0] && !script.program.shake[1][0]);
        CHECK(eye_frames > 200);
        CHECK(ramp_frames > 200);
    }
    for (i = 1; i <= CENSUS_TECHS; i++) {
        action(&a, CT_SCRIPT_PC_TECH, i, 0);
        if (i >= 0x39) {
            a.co_actor[0] = 1;
            a.co_actor[1] = i >= 0x6B ? 2 : 0xFF;
        }
        if (ct_battle_bank_cc[0x1ACB + i * 2] == 1 || ct_battle_bank_cc[0x1ACB + i * 2] == 0) {
            a.targets[0] = 1;
            a.targets[1] = 2;
        } else {
            a.targets[0] = 3;
            a.targets[1] = 4;
            a.targets[2] = 5;
        }
        census_at = n;
        g_script_census[n++] = run(&a, 0x0C);
    }
    for (i = 0xBC; i < 0xF2; i++) {
        action(&a, CT_SCRIPT_PC_ITEM, i, 0);
        a.targets[0] = 1;
        census_at = n;
        g_script_census[n++] = run(&a, 0x0C);
    }
    for (i = 0; i < CENSUS_PHYS; i++) {
        action(&a, CT_SCRIPT_PC_ATTACK, 0, 0);
        a.char_id = (uint8_t)(i / 3);
        a.melee = (uint8_t)(i % 3 == 1);
        a.critical = (uint8_t)(i % 3 == 2);
        a.weapon = 1;
        a.targets[0] = 3;
        census_at = n;
        g_script_census[n++] = run(&a, 0x0C);
    }
    for (i = 0; i < CENSUS_ENEMY_TECHS; i++) {
        /* Tech 1D is used by Slash and Lavos, not the Blue Imp. Its
           rendezvous depends on the actor's original pose timings. */
        unsigned enemy = i == 0x1D ? 0x9D : 0x0C;
        action(&a, CT_SCRIPT_ENEMY_TECH, i, 3);
        a.char_id = (uint8_t)enemy;
        a.targets[0] = 0;
        a.targets[1] = 1;
        a.targets[2] = 2;
        census_at = n;
        g_script_census[n++] = run(&a, enemy);
    }
    {
        /* CC enemy AI records use tech 1D with these two other actor IDs. */
        static const uint8_t users[] = {0xB4, 0xC4};
        unsigned j;
        for (j = 0; j < sizeof users; j++) {
            action(&a, CT_SCRIPT_ENEMY_TECH, 0x1D, 3);
            a.char_id = users[j];
            a.targets[0] = 0;
            a.targets[1] = 1;
            a.targets[2] = 2;
            census_at = n;
            CHECK(run(&a, users[j]) < 0x8000);
        }
    }
    for (i = 0; i < CENSUS_ENEMY_ATTACKS; i++) {
        action(&a, CT_SCRIPT_ENEMY_ATTACK, i >> 8, 3);
        a.char_id = (uint8_t)i;
        a.targets[0] = 0;
        census_at = n;
        g_script_census[n++] = run(&a, i & 255);
    }
    for (i = 0; i < n; i++) {
        uint16_t v = g_script_census[i];
        if (v == 0xFFFF) {
            ++timeouts;
        } else if (v & 0x8000) {
            ++faults;
        } else if (v < 0xFFFE) {
            ++ended;
        }
    }
    g_script_census_summary[0] = n;
    g_script_census_summary[1] = ended;
    g_script_census_summary[2] = timeouts;
    g_script_census_summary[3] = faults;
    CHECK(n == CENSUS_COUNT);
    CHECK(!faults);
    return 0;
}
