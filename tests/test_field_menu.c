#include "field_menu.h"
#include "held_scroll.h"
#include "battle_stats.h"
#include "battle_data.h"
#include "shop.h"
#include "confiscation.h"
#include <string.h>
extern EventVm *world_test_events(void);
extern unsigned menu_test_sounds(void);
uint32_t field_menu_test_count, field_menu_test_fail_line;
#define CHECK(c)                                  \
    do {                                          \
        ++field_menu_test_count;                  \
        if (!(c)) {                               \
            field_menu_test_fail_line = __LINE__; \
            return 1;                             \
        }                                         \
    } while (0)

static void put16(uint8_t *p, unsigned n)
{
    p[0] = (uint8_t)n;
    p[1] = (uint8_t)(n >> 8);
}

static void bag(EventVm *v, unsigned slot, unsigned item, unsigned count)
{
    v->system[0x2400 + slot] = (uint8_t)item;
    v->system[0x2500 + slot] = (uint8_t)count;
}

static uint32_t inventory_hash(const EventVm *v)
{
    unsigned i;
    uint32_t h = 2166136261u;
    for (i = 0; i < 512; i++) {
        h = (h ^ v->system[0x2400 + i]) * 16777619u;
    }
    return h;
}

static int same(const uint8_t *a, const uint8_t *b, unsigned count)
{
    while (count--) {
        if (a[count] != b[count]) {
            return 0;
        }
    }
    return 1;
}

/* C2:9875: the bag is out of reach while the Blackbird holds it. */
static uint32_t confiscation_tests(EventVm *v)
{
    uint8_t out[256];
    unsigned flags = v->global[CONFISCATION_FLAGS];

    bag(v, 1, 3, 1);
    CHECK(field_menu_items(v, out) && field_menu_equipment(v, 0, 0, out));
    v->global[CONFISCATION_FLAGS] = CONFISCATION_ACTIVE;
    CHECK(!field_menu_items(v, out) && !field_menu_equipment(v, 0, 0, out));
    CHECK(v->system[0x2401] == 3 && v->system[0x2501] == 1);
    v->global[CONFISCATION_FLAGS] = CONFISCATION_ACTIVE | CONFISCATION_ITEMS_BACK;
    CHECK(field_menu_items(v, out) && field_menu_equipment(v, 0, 0, out));
    v->global[CONFISCATION_FLAGS] = (uint8_t)flags;
    bag(v, 1, 0, 0);
    return 0;
}

/* The preview equals the sheet after equipping, without touching it. */
static uint32_t preview_tests(EventVm *v)
{
    const uint8_t *cr = v->system + 0x2600;
    uint8_t now[CT_FIELD_STATS], next[CT_FIELD_STATS];
    unsigned weapon = cr[41], attack = cr[0x3D];
    bag(v, 1, 3, 1);
    field_menu_preview(v, 0, 0, now);
    field_menu_preview(v, 0, 3, next);
    CHECK(now[0] == attack && now[1] == cr[0x3E] && same(now + 2, cr + 0x36, 7));
    CHECK(cr[41] == weapon && cr[0x3D] == attack);
    CHECK(field_menu_equip(v, 0, 0, 3));
    CHECK(next[0] == cr[0x3D] && next[1] == cr[0x3E] && same(next + 2, cr + 0x36, 7));
    CHECK(field_menu_equip(v, 0, 0, weapon));
    bag(v, 0, 0, 0);
    bag(v, 1, 0, 0);
    return 0;
}

/* Sight Scope removes Magic Scarf's magic bonus and leaves the other eight stats. */
static uint32_t accessory_preview_tests(EventVm *v)
{
    enum { MARLE = 1, MAGIC_SCARF = 153, SIGHT_SCOPE = 164, MAGIC_STAT = 5 };

    uint8_t *sheet = v->system + SAVED_SHEETS + MARLE * 80;
    uint8_t saved[80], worn[CT_FIELD_STATS], next[CT_FIELD_STATS];
    memcpy(saved, sheet, sizeof saved);
    sheet[14] = 20;
    sheet[0x27] = sheet[0x28] = sheet[0x29] = 0;
    sheet[0x2A] = MAGIC_SCARF;
    field_menu_recalculate(v, MARLE);
    field_menu_preview(v, MARLE, 0, worn);
    field_menu_preview(v, MARLE, SIGHT_SCOPE, next);
    for (unsigned stat = 0; stat < CT_FIELD_STATS; ++stat) {
        CHECK(next[stat] + (stat == MAGIC_STAT ? 2 : 0) == worn[stat]);
    }
    CHECK(worn[MAGIC_STAT] == 22 && next[MAGIC_STAT] == 20);
    CHECK(sheet[0x2A] == MAGIC_SCARF);
    memcpy(sheet, saved, sizeof saved);
    return 0;
}

/* The bare stats are the sheet's own, whatever is worn, and leave it as it is. */
static uint32_t bare_stat_tests(EventVm *v)
{
    static const uint8_t gear[4] = {0x27, 0x28, 0x29, 0x2A};
    static const uint8_t base[7] = {11, 12, 13, 14, 15, 16, 17};
    uint8_t *cr = v->system + 0x2600;
    uint8_t before[80], bare[CT_FIELD_STATS], worn[CT_FIELD_STATS];
    unsigned i;
    memcpy(before, cr, sizeof before);
    field_menu_bare_stats(v, 0, bare);
    field_menu_preview(v, 0, 0, worn);
    CHECK(same(before, cr, sizeof before));
    for (i = 0; i < 7; i++) {
        CHECK(bare[2 + i] == cr[base[i]] && worn[2 + i] >= bare[2 + i]);
    }
    CHECK(bare[1] == cr[12] && worn[0] > bare[0] && worn[1] > bare[1]);
    for (i = 0; i < 4; i++) {
        cr[gear[i]] = 0;
    }
    field_menu_preview(v, 0, 0, worn);
    CHECK(same(worn, bare, CT_FIELD_STATS));
    memcpy(cr, before, sizeof before);
    return 0;
}

/* Every learned double and triple shows for exactly its members, at the MP
   battle takes from them. */
static uint32_t combo_tests(EventVm *v)
{
    uint8_t list[256];
    unsigned listed = 0, members = 0, cost;
    CHECK(!field_menu_tech_list(v, 0, 1, list) && !field_menu_tech_list(v, 0, 2, list));
    memset(v->system + 0x283E, 0xE0, 15);
    memset(v->system + 0x284D, 0x80, CT_TECH_END - CT_TECH_FIRST_TRIPLE);
    for (unsigned pc = 0; pc < 7; pc++) {
        listed += field_menu_tech_list(v, pc, 1, list);
        listed += field_menu_tech_list(v, pc, 2, list);
    }
    for (unsigned id = CT_TECH_FIRST_DUAL; id < CT_TECH_END; id++) {
        for (unsigned k = 0; k < 3; k++) {
            unsigned pc = field_menu_combo_member(v, id, k, &cost);
            if (pc < 7) {
                ++members;
                CHECK(cost && cost == field_menu_list_cost(v, pc, id));
            }
        }
    }
    CHECK(listed == members);
    memset(v->system + 0x283E, 0, 15 + CT_TECH_END - CT_TECH_FIRST_TRIPLE);
    return 0;
}

/* Left and Right change the tech tab, and cross between the party's columns. */
static uint32_t page_tests(WorldState *w, EventVm *v)
{
    CtFieldMenu m = {0};
    m.page = CT_FIELD_TECH;
    m.cursor = 1;
    field_menu_input(&m, w, GAME_KEY_LEFT);
    CHECK(m.tech_tab == 2 && !m.cursor);
    field_menu_input(&m, w, GAME_KEY_RIGHT);
    CHECK(!m.tech_tab);
    v->system[0x2980] = 0;
    v->system[0x2981] = 2;
    v->system[0x2982] = 4;
    for (unsigned i = 3; i < 9; i++) {
        v->system[0x2980 + i] = 0x80;
    }
    v->system[0x2984] = 1;
    v->system[0x2986] = 3;
    m.page = CT_FIELD_PARTY;
    m.picked = 255;
    m.cursor = 1;
    field_menu_input(&m, w, GAME_KEY_RIGHT);
    CHECK(m.cursor == 6);
    field_menu_input(&m, w, GAME_KEY_LEFT);
    CHECK(m.cursor == 1);
    m.cursor = 2;
    field_menu_input(&m, w, GAME_KEY_RIGHT);
    CHECK(m.cursor == 6);
    v->system[0x2984] = v->system[0x2986] = 0x80;
    field_menu_input(&m, w, GAME_KEY_LEFT);
    m.cursor = 0;
    field_menu_input(&m, w, GAME_KEY_RIGHT);
    CHECK(!m.cursor);
    return 0;
}

/* A Shelter and a tech for everyone are aimed at the whole party, whose choice Up and Down
   do not move; a Tonic is aimed at one member. */
static int whole_party_tests(WorldState *w)
{
    enum { TONIC = 0xBD, SHELTER = 0xC8 };

    CtFieldMenu m = {0};

    m.page = CT_FIELD_ITEM_TARGET;
    m.selected_item = SHELTER;
    CHECK(field_menu_whole_party(&m));
    field_menu_input(&m, w, GAME_KEY_DOWN);
    CHECK(!m.target);
    m.selected_item = TONIC;
    CHECK(!field_menu_whole_party(&m));
    field_menu_input(&m, w, GAME_KEY_DOWN);
    CHECK(m.target == 1);
    m.page = CT_FIELD_ITEMS;
    m.selected_item = SHELTER;
    CHECK(!field_menu_whole_party(&m));
    return 0;
}

/* C2:98A1: Save opens on a world map and on a save point; elsewhere the
   cursor passes over it both ways. */
/* The menu leaves every object's battle seat ($0D02-$0D7F) as the field set it. The bat and
   the henchman of the cathedral's inner hall are objects $20 and $21. */
static int seats_kept_tests(WorldState *w)
{
    enum { SEATS = 0x0D02, SEATS_END = 0x0D80 };

    CtFieldMenu m = {0};
    unsigned i;

    for (i = SEATS; i < SEATS_END; i++) {
        w->events.system[i] = (uint8_t)i;
    }
    field_menu_begin(&m, w, 0);
    field_menu_input(&m, w, GAME_KEY_DOWN);
    for (i = 0; i < 7; i++) {
        field_menu_recalculate(&w->events, i);
    }
    for (i = SEATS; i < SEATS_END; i++) {
        CHECK(w->events.system[i] == (uint8_t)i);
        w->events.system[i] = 0;
    }
    return 0;
}

static int save_choice_tests(WorldState *w)
{
    enum { CASTLE_HALL = 21, SAVE = 0, SETTINGS = 1, BESTIARY = 7 };

    CtFieldMenu m = {0};
    w->visit_room = 0;
    w->scene = world_find_scene(CASTLE_HALL);
    w->events.global[STORY_SAVE_POINT] = 0;
    CHECK(!field_menu_can_save(w));
    field_menu_begin(&m, w, 0);
    CHECK(m.root == SETTINGS);
    field_menu_input(&m, w, GAME_KEY_UP);
    CHECK(m.root == BESTIARY);
    field_menu_input(&m, w, GAME_KEY_DOWN);
    CHECK(m.root == SETTINGS);
    m.root = SAVE;
    field_menu_begin(&m, w, 1);
    CHECK(m.root == SETTINGS);
    w->events.global[STORY_SAVE_POINT] = STORY_SAVE_POINT_SHELTER;
    CHECK(field_menu_can_save(w));
    field_menu_begin(&m, w, 0);
    CHECK(m.root == SAVE && field_menu_input(&m, w, GAME_KEY_A) == CT_FIELD_SAVE);
    w->visit_room = 1;
    CHECK(!field_menu_can_save(w));
    w->visit_room = 0;
    w->events.global[STORY_SAVE_POINT] = 0;
    return 0;
}

/* Frames until a held direction presses again, or `limit`. */
static unsigned next_repeat(uint16_t keys, uint16_t repeating, unsigned limit)
{
    unsigned frames = 1;
    while (frames < limit && !held_scroll(keys, 0, repeating)) {
        ++frames;
    }
    return frames;
}

/* A held direction repeats steadily, and only where the page lets it. */
static int held_scroll_tests(void)
{
    enum { LIMIT = 60, ROWS = GAME_KEY_UP | GAME_KEY_DOWN };

    CtFieldMenu m = {0};
    unsigned pause;

    CHECK(held_scroll(GAME_KEY_DOWN, GAME_KEY_DOWN, ROWS) == GAME_KEY_DOWN);
    CHECK(next_repeat(GAME_KEY_DOWN, ROWS, LIMIT) == 20);
    pause = next_repeat(GAME_KEY_DOWN, ROWS, LIMIT);
    CHECK(pause == 6 && next_repeat(GAME_KEY_DOWN, ROWS, LIMIT) == pause);
    /* Letting go, another direction, or a second one starts the hold again. */
    CHECK(!held_scroll(0, 0, ROWS) && next_repeat(GAME_KEY_DOWN, ROWS, LIMIT) > pause);
    CHECK(next_repeat(GAME_KEY_UP, ROWS, LIMIT) > pause);
    CHECK(next_repeat(GAME_KEY_UP | GAME_KEY_DOWN, ROWS, LIMIT) == LIMIT);
    CHECK(next_repeat(GAME_KEY_RIGHT, ROWS, LIMIT) == LIMIT &&
          next_repeat(GAME_KEY_A, ROWS, LIMIT) == LIMIT);
    m.page = CT_FIELD_ROOT;
    CHECK(!field_menu_repeating_keys(&m));
    m.page = CT_FIELD_ITEMS;
    CHECK(field_menu_repeating_keys(&m) == ROWS);
    m.page = CT_FIELD_EQUIP;
    CHECK(!field_menu_repeating_keys(&m));
    return 0;
}

uint32_t field_menu_run_tests(void)
{
    EventVm *v = world_test_events();
    WorldState *w = (WorldState *)v;
    CtFieldMenu m = {0};
    uint8_t list[256], *cr, *frog;
    unsigned n, i, hp, mp;
    uint32_t before;
    field_menu_test_count = field_menu_test_fail_line = 0;
    event_init(v);
    battle_stats_new_game(v);
    cr = v->system + 0x2600;
    frog = v->system + 0x2740;
    v->system[0x2980] = 0;
    v->system[0x2981] = 2;
    v->system[0x2982] = 4;
    for (i = 3; i < 9; i++) {
        v->system[0x2980 + i] = 0x80;
    }
    w->scene = world_find_scene(0x1F0);
    field_menu_begin(&m, w, 0);
    CHECK(m.root == 0 && m.page == CT_FIELD_ROOT);
    CHECK(cr[0x3D] == 8 && cr[0x3E] == 16 && ct_battle_u16(cr + 0x3F) == 70);
    if (held_scroll_tests() || preview_tests(v) || accessory_preview_tests(v) ||
        bare_stat_tests(v) || confiscation_tests(v) || combo_tests(v) || page_tests(w, v) ||
        whole_party_tests(w)) {
        return 1;
    }
    v->system[0x2980] = 0;
    /* Full targets refuse without consuming; the field's Tonic is a fixed50,
       unlike battle restoratives' variance. Real source slots keep their hole. */
    bag(v, 7, 0xBD, 2);
    CHECK(!field_menu_use_item(v, 0x1F0, 0xBD, 0));
    CHECK(event_item_count(v, 0xBD) == 2);
    put16(cr + 3, 5);
    CHECK(field_menu_use_item(v, 0x1F0, 0xBD, 0));
    CHECK(ct_battle_u16(cr + 3) == 55 && event_item_count(v, 0xBD) == 1);
    CHECK(field_menu_use_item(v, 0x1F0, 0xBD, 0));
    CHECK(ct_battle_u16(cr + 3) == 70 && !v->system[0x2407] && !v->system[0x2507]);
    bag(v, 2, 0xC0, 1);
    put16(cr + 7, 1);
    CHECK(field_menu_use_item(v, 0x1F0, 0xC0, 0) == CT_FIELD_RESTORED_MP);
    CHECK(ct_battle_u16(cr + 7) == 8);
    bag(v, 3, 0xC8, 1);
    put16(cr + 3, 1);
    put16(frog + 3, 1);
    put16(frog + 7, 0);
    CHECK(!field_menu_item_usable(v, 0xC8, 0xC8));
    CHECK(!field_menu_use_item(v, 0xC8, 0xC8, 0));
    CHECK(event_item_count(v, 0xC8) == 1);
    v->global[0x1CF] |= 0x80;
    CHECK(field_menu_item_usable(v, 0xC8, 0xC8));
    CHECK(field_menu_use_item(v, 0xC8, 0xC8, 0) == (CT_FIELD_RESTORED_HP | CT_FIELD_RESTORED_MP));
    CHECK(ct_battle_u16(cr + 3) == 70 && ct_battle_u16(frog + 3) == ct_battle_u16(frog + 5));
    CHECK(ct_battle_u16(frog + 7) == ct_battle_u16(frog + 9) && !event_item_count(v, 0xC8));
    /* Shelter on an already-full party refuses (C2:B1B5) and does not spend */
    bag(v, 3, 0xC8, 1);
    CHECK(!field_menu_use_item(v, 0xC8, 0xC8, 0));
    CHECK(event_item_count(v, 0xC8) == 1);
    /* Shelter is usable on the overworld (scene >= 0x1F0) without a save point */
    v->global[0x1CF] &= (uint8_t)~0x80;
    CHECK(field_menu_item_usable(v, 0x1F0, 0xC8));
    put16(cr + 3, 1);
    CHECK(field_menu_use_item(v, 0x1F0, 0xC8, 0));
    CHECK(ct_battle_u16(cr + 3) == 70 && !event_item_count(v, 0xC8));
    CHECK(!field_menu_item_usable(v, 0x1F0, 0xC6) && !field_menu_item_usable(v, 0x1F0, 0xC7));
    CHECK(!field_menu_item_usable(v, 0x1F0, 1));
    /* Equipment is an atomic bag transaction. Ineligible pieces cannot move
       inventory; returning the old piece works even when the bag is full. */
    bag(v, 1, 2, 1);
    bag(v, 2, 3, 1);
    n = field_menu_equipment(v, 0, 0, list);
    CHECK(n == 2 && list[0] == 3 && list[1] == 2);
    before = inventory_hash(v);
    CHECK(!field_menu_equip(v, 2, 0, 2) && inventory_hash(v) == before);
    CHECK(field_menu_equip(v, 0, 0, 2));
    CHECK(cr[41] == 2 && event_item_count(v, 1) == 1 && !event_item_count(v, 2));
    CHECK(cr[0x3D] == 10);
    CHECK(field_menu_equip(v, 0, 0, 3));
    CHECK(cr[0x3D] == 15 && event_item_count(v, 2) == 1);
    CHECK(!field_menu_equip(v, 0, 0, 3));
    /* Source max-HP accessory modifiers and clamps on removal. */
    bag(v, 4, 0xA1, 1);
    CHECK(field_menu_equip(v, 0, 3, 0xA1));
    CHECK(field_menu_max_hp(cr) == 105);
    put16(cr + 3, 105);
    bag(v, 5, 0x95, 1);
    CHECK(field_menu_equip(v, 0, 3, 0x95));
    CHECK(ct_battle_u16(cr + 3) == 70);
    /* Field Tabs obey permanent growth caps and are not spent at the cap. */
    bag(v, 6, 0xCD, 2);
    hp = cr[11];
    n = cr[0x2F];
    CHECK(field_menu_use_item(v, 0x1F0, 0xCD, 0));
    CHECK(cr[11] == hp + 1 && cr[0x2F] == n + 1 && event_item_count(v, 0xCD) == 1);
    cr[11] = 99;
    CHECK(!field_menu_use_item(v, 0x1F0, 0xCD, 0) && event_item_count(v, 0xCD) == 1);
    bag(v, 9, 0xCF, 1);
    cr[13] = 16;
    CHECK(!field_menu_use_item(v, 0x1F0, 0xCF, 0) && event_item_count(v, 0xCF) == 1);
    /* Frog's actual learned Slurp is field-castable: source coefficient5,
       magic-scaled restore and one MP payment. Full targets spend nothing. */
    n = field_menu_techs(v, 4, list);
    CHECK(n == 1 && list[0] == 33);
    CHECK(field_menu_tech_usable(v, 4, 33) && !field_menu_tech_usable(v, 4, 36));
    CHECK(!field_menu_tech_usable(v, 0, 1));
    put16(cr + 3, 1);
    mp = ct_battle_u16(frog + 7);
    CHECK(field_menu_use_tech(v, 4, 33, 0));
    CHECK(ct_battle_u16(cr + 3) > 1);
    CHECK(ct_battle_u16(frog + 7) == mp - field_menu_tech_cost(v, 4, 33));
    put16(cr + 3, 70);
    mp = ct_battle_u16(frog + 7);
    CHECK(!field_menu_use_tech(v, 4, 33, 0));
    CHECK(ct_battle_u16(frog + 7) == mp);
    put16(cr + 3, 1);
    put16(frog + 7, 0);
    CHECK(!field_menu_use_tech(v, 4, 33, 0) && ct_battle_u16(cr + 3) == 1);
    /* The field RNG intentionally keeps the source's five-byte reset-vector
       tail when its unmasked six-roll lookup crosses index255. */
    put16(frog + 7, 10);
    /* DIV-044: from the reserve Slurp is listed, but heals nobody and costs nothing. */
    v->system[0x2982] = 1;
    v->system[0x2984] = 4;
    CHECK(field_menu_techs(v, 4, list) == 1 && field_menu_tech_usable(v, 4, 33));
    CHECK(!field_menu_active(v, 4) && !field_menu_use_tech(v, 4, 33, 0));
    CHECK(ct_battle_u16(cr + 3) == 1 && ct_battle_u16(frog + 7) == 10);
    v->system[0x2982] = 4;
    v->system[0x2984] = 1;
    v->system[0xD00] = 255;
    CHECK(field_menu_use_tech(v, 4, 33, 0));
    CHECK(ct_battle_u16(cr + 3) <= 70);
    /* Reordering a three-member party respects story locks, preserves event
       threads and rebinds the leader/followers without rerunning scene entry. */
    v->actor_count = 3;
    v->player_actor = 0;
    v->arrival_x = 100;
    v->arrival_y = 80;
    for (i = 0; i < 3; i++) {
        v->party_actors[i] = (uint8_t)i;
        v->system[0x1100 + i * 2] = (uint8_t)i;
        v->actors[i].defined = v->actors[i].visible = v->actors[i].positioned = 1;
        v->actors[i].sprite = v->system[0x2980 + i];
        v->actors[i].x = 100;
        v->actors[i].y = 80;
        v->threads[i].pc = (uint16_t)(100 + i);
    }
    v->global[0x1DF] = 0x80;
    CHECK(!field_menu_swap(v, 0, 1));
    CHECK(field_menu_swap(v, 1, 2));
    CHECK(v->system[0x2981] == 4 && v->system[0x2982] == 2 && v->party_actors[1] == 2 &&
          v->party_actors[2] == 1);
    CHECK(v->threads[1].pc == 101 && v->threads[2].pc == 102 && v->player_actor == 0);
    CHECK(v->system[0x199] == 4 && v->system[0x19B] == 2);
    v->global[0x1DF] = 0;
    v->actors[1].x = 76;
    v->actors[1].y = 104;
    CHECK(field_menu_swap(v, 0, 1));
    CHECK(v->actors[1].x == 100 && v->actors[1].y == 80);
    CHECK(v->player_actor == 2 && v->system[0x2980] == 4);
    CHECK(v->actors[2].x == 100 && v->actors[2].y == 80);
    v->system[0x2983] = 1;
    v->global[0] = 0x10;
    CHECK(!field_menu_swap(v, 1, 3));
    v->global[0] = 0x49;
    before = v->system[0x2981];
    CHECK(!field_menu_swap(v, 1, 3));
    CHECK(v->system[0x2981] == before && v->system[0x2983] == 1);
    /* Script-requested formation (C8/00) may open before the manual Y
       shortcut's story gate, as in the original End of Time arrival. */
    v->actor_count = 4;
    v->actors[3].defined = v->actors[3].positioned = 1;
    v->actors[3].sprite = 1;
    v->system[0x1106] = 0x80;
    v->global[0] = 0x42;
    CHECK(!field_menu_swap(v, 1, 3));
    /* C2:2605: the overworld opens the exchange from the same story step, with
       one actor for the whole party. */
    v->scene = 0x1F5;
    v->actor_count = 1;
    CHECK(!field_menu_swap(v, 1, 3));
    v->global[0] = 0x49;
    CHECK(field_menu_swap(v, 1, 3) && v->system[0x2981] == 1 && v->system[0x2983] == before);
    CHECK(field_menu_swap(v, 1, 3) && v->actor_count == 1 && v->player_actor == 2);
    v->scene = 0;
    v->actor_count = 4;
    v->global[0] = 0x42;
    v->special_active = 4;
    CHECK(field_menu_swap(v, 1, 3));
    CHECK(v->system[0x2981] == 1 && v->system[0x2983] == before && v->party_actors[1] == 3);
    /* C2:CD55: a lock holds an active member, and lets a reserve join. */
    v->global[0x1DF] = (uint8_t)(0x80u >> before);
    CHECK(field_menu_swap(v, 1, 3));
    CHECK(v->system[0x2981] == before && !field_menu_swap(v, 1, 3));
    v->global[0x1DF] = 0;
    CHECK(field_menu_swap(v, 1, 3));
    v->special_active = 0;
    /* Ioka (scene 275): D4/D3 leave Marle (object 2) and Ayla (object 6)
       as NPC objects and Lucca (object 3) as an NPC at the PC cadence.
       Closing the exchange binds the first object showing each member,
       retires Lucca's and leaves Ayla's later copy (object 7) alone. */
    v->actor_count = 8;
    for (i = 0; i < 8; i++) {
        v->actors[i].defined = 1;
        v->actors[i].dead = 0;
        v->actors[i].visible = 1;
        v->actors[i].cadence = 4;
        v->actors[i].sprite = 0xFFFF;
        v->system[0x1100 + i * 2] = 0x80;
    }
    v->actors[1].sprite = 0;
    v->actors[1].cadence = 1;
    v->system[0x1102] = 0;
    v->actors[2].sprite = 1;
    v->actors[2].cadence = 1;
    v->system[0x1104] = 3;
    v->actors[3].sprite = 2;
    v->actors[3].cadence = 1;
    v->system[0x1106] = 3;
    v->actors[6].sprite = 5;
    v->system[0x110C] = 3;
    v->actors[7].sprite = 5;
    v->system[0x110E] = 3;
    v->system[0x2980] = 0;
    v->system[0x2981] = 5;
    v->system[0x2982] = 1;
    v->party_actors[0] = 1;
    v->party_actors[1] = v->party_actors[2] = 0x80;
    v->player_actor = 1;
    CHECK(event_party_rebind(v));
    CHECK(v->party_actors[0] == 1 && v->party_actors[1] == 6 && v->party_actors[2] == 2);
    CHECK(v->system[0x199] == 12 && v->system[0x19B] == 4 && v->system[0x110C] == 1 &&
          v->system[0x1104] == 2);
    CHECK(v->system[0x1106] == 0x80 && v->actors[3].dead && !v->actors[3].visible);
    CHECK(v->system[0x110E] == 3 && !v->actors[7].dead && v->actors[6].cadence == 1);
    /* Ordinary controls expose and execute each page through the same host
       API used by main, including cursor memory and B's nested return. */
    w->scene = world_find_scene(0x1F0);
    field_menu_begin(&m, w, 0);
    CHECK(field_menu_input(&m, w, GAME_KEY_A) == CT_FIELD_SAVE);
    field_menu_input(&m, w, GAME_KEY_DOWN);
    CHECK(field_menu_input(&m, w, GAME_KEY_A) == CT_FIELD_SETTINGS);
    field_menu_input(&m, w, GAME_KEY_DOWN);
    field_menu_input(&m, w, GAME_KEY_A);
    CHECK(m.page == CT_FIELD_ITEMS);
    {
        /* A press that changes nothing leaves the drawn page alone. */
        uint32_t drawn = m.revision;
        field_menu_input(&m, w, GAME_KEY_RIGHT);
        field_menu_input(&m, w, GAME_KEY_LEFT);
        CHECK(m.page == CT_FIELD_ITEMS && m.revision == drawn);
        enum { STACKS = CT_FIELD_LIST_ROWS + 3 };
        memset(v->system + SAVED_ITEM_IDS, 0, 256);
        memset(v->system + SAVED_ITEM_COUNTS, 0, 256);
        for (unsigned i = 0; i < STACKS; ++i) {
            v->system[SAVED_ITEM_IDS + i * 2] = (uint8_t)(STACKS - i);
            v->system[SAVED_ITEM_COUNTS + i * 2] = (uint8_t)(i + 1);
        }
        field_menu_input(&m, w, GAME_KEY_SELECT);
        CHECK(m.page == CT_FIELD_ITEMS && m.revision != drawn);
        CHECK(m.cursor == STACKS - 1 && m.item_first == 3);
        for (unsigned i = 0; i < STACKS; ++i) {
            CHECK(v->system[SAVED_ITEM_IDS + i] == i + 1);
            CHECK(v->system[SAVED_ITEM_COUNTS + i] == STACKS - i);
        }
        field_menu_input(&m, w, GAME_KEY_DOWN);
        CHECK(!m.cursor && !m.item_first);
        for (unsigned i = 0; i < CT_FIELD_LIST_ROWS; ++i) {
            field_menu_input(&m, w, GAME_KEY_DOWN);
        }
        CHECK(m.cursor == CT_FIELD_LIST_ROWS && m.item_first == 1);
        field_menu_input(&m, w, GAME_KEY_UP);
        CHECK(m.item_first == 1);
        field_menu_input(&m, w, GAME_KEY_UP);
        CHECK(m.item_first == 1);
    }
    field_menu_input(&m, w, GAME_KEY_B);
    CHECK(m.page == CT_FIELD_ROOT && m.root == 2);
    field_menu_begin(&m, w, 1);
    CHECK(m.root == 2);
    field_menu_begin(&m, w, 0);
    CHECK(m.root == 0);
    {
        /* Leaving for the area map and closing the menu are heard (DIV-040). */
        unsigned sounds = menu_test_sounds();

        CHECK(field_menu_input(&m, w, GAME_KEY_SELECT) == CT_FIELD_MAP);
        CHECK(menu_test_sounds() == sounds + 1);
        CHECK(field_menu_input(&m, w, GAME_KEY_START) == CT_FIELD_CLOSE);
        CHECK(menu_test_sounds() == sounds + 2);
    }
    if (seats_kept_tests(w)) {
        return 1;
    }
    if (save_choice_tests(w)) {
        return 1;
    }
    return 0;
}
