#include "sequence_core.h"
#include "sequence_assets.h"
#include "race.h"
#include "world.h"
#include <string.h>
extern EventVm *world_test_events(void);
uint32_t sequence_test_count, sequence_test_fail_line, sequence_test_fail_case;
uint32_t sequence_test_actual, sequence_test_expected;
#define CHECK(c)                                    \
    do {                                            \
        ++sequence_test_count;                      \
        if (!(c)) {                                 \
            if (!sequence_test_fail_line) {         \
                sequence_test_fail_line = __LINE__; \
                sequence_test_fail_case = which;    \
            }                                       \
            ++failed;                               \
        }                                           \
    } while (0)

static unsigned get(const uint8_t *w, unsigned at)
{
    return w[at] | (unsigned)w[at + 1] << 8;
}

static void put(uint8_t *w, unsigned at, unsigned n)
{
    w[at] = (uint8_t)n;
    w[at + 1] = (uint8_t)(n >> 8);
}

static void seed(uint8_t *w)
{
    memset(w, 0, 65536);
    memcpy(w + 0x3000, ct_sequence_overlay, CT_SEQUENCE_OVERLAY_BYTES);
}

/* Original65816 fixtures: regenerated/checked by test_race_sequence_rom.py. */
typedef struct {
    uint16_t result;
    uint32_t hash;
} RaceFixture;

static const RaceFixture race_fixtures[] = {
    {0x485d, 0xfbc4db88u}, {0x485d, 0x5b68dd59u}, {0x485d, 0x1dec00e3u}, {0x485d, 0x58e29f5bu},
    {0x485d, 0x10078124u}, {0x485d, 0x3aa8524bu}, {0x485d, 0xb10d0ccdu}, {0x485d, 0x5b3be076u},
    {0x485d, 0xb4a38d3bu}, {0x485d, 0xb8a1a942u}, {0x485d, 0x2d05d9a4u}, {0x485d, 0x3bec55a9u},
    {0x485d, 0xc8841450u}, {0x4677, 0x98b863f7u}, {0x4677, 0x6655308du}, {0x4677, 0x2d2414bfu},
    {0x4677, 0xc5e26c45u}, {0x4677, 0xc46e7825u}, {0x4677, 0x7ab21605u}, {0x4677, 0x0a1ace18u},
    {0x4677, 0x91a17223u}, {0x4677, 0x8f1e2f19u}, {0x4677, 0xc0a30f7du}, {0x0000, 0xa8dc32d9u},
    {0x485d, 0xf18a6ca9u}, {0x485d, 0x13c6b99du}, {0x485d, 0x7c6128a9u}, {0x485d, 0xdd25362du},
    {0x485d, 0xb51981cbu}, {0x485d, 0xd63b3b98u}, {0x485d, 0xec89c63cu}, {0x485d, 0xfaf36792u},
    {0x485d, 0x89eafa4fu}, {0x485d, 0x8b5a99b4u}, {0x485d, 0xea64e356u}, {0x485d, 0x0febbad5u},
    {0x485d, 0x47920855u}, {0x485d, 0x289f7e76u}, {0x485d, 0x04c7a0ceu}, {0x485d, 0xf7556a8bu},
    {0x485d, 0x8bcafcc4u}, {0x485d, 0x078aa455u}, {0x485d, 0x8150b371u}, {0x485d, 0xb7c371b5u},
    {0x485d, 0xf8f6753bu}, {0x485d, 0xee67f1dfu}, {0x485d, 0x2aa47735u}, {0x485d, 0xbf03b902u},
    {0x485d, 0x4201004du}, {0x485d, 0x0f9ee5b6u}, {0x485d, 0x7e0af919u}, {0x485d, 0x5c7c1089u},
    {0x485d, 0x866413e9u}, {0x485d, 0xa9501bfeu}, {0x485d, 0x99abf331u}, {0x485d, 0x047a5fb8u},
    {0x485d, 0xc6f0c728u}, {0x485d, 0x94b575d1u}, {0x485d, 0xd305f2fdu}, {0x485d, 0x0f376b41u},
    {0x485d, 0xb8baa29eu}, {0x485d, 0xa02cfe1bu}, {0x485d, 0xb6161d71u}, {0x485d, 0x0d58d95cu}};
/* The two tasks of a won race over win_seed(): $7E:4677, then $7E:416D. */
static const uint32_t win_fixtures[][2] = {
    {0x7216d1b7u, 0xb40cddf7u}, {0xbebfc1f0u, 0x3db95b4cu}, {0xe05dee33u, 0xc2f72953u},
    {0x2d125f1fu, 0xc4fd5574u}, {0xdb901b01u, 0x3a0e4b28u}, {0xa75f636bu, 0xa8aea69eu},
    {0xe29d7b61u, 0xc634a054u}, {0x643d25d4u, 0xc32a527cu}, {0x34756e3fu, 0x0f2b1586u},
    {0x8d27e792u, 0x677dffdcu}, {0x92bb45ecu, 0x033e9d68u}, {0x26ef31dcu, 0x8e1beb21u},
    {0x323abdceu, 0x7ee2b897u}, {0xbe61af95u, 0xbb923f34u}, {0x3d785cf2u, 0xbfc5bb27u},
    {0x3e70d185u, 0x924550c0u}, {0x7fa84788u, 0x86c2efcdu}, {0xf84af130u, 0xb2115394u},
    {0x77133bd6u, 0x8370f226u}, {0x356b258bu, 0x822c3e02u}, {0x91ddafd1u, 0x3fb298a1u},
    {0x55228049u, 0x465c3d1du}, {0xc39a27edu, 0x6fd7e824u}, {0x740c62fcu, 0x5ff93c18u},
    {0x479cb6ccu, 0xf5b37f5du}, {0xfa909681u, 0x4b11eb01u}, {0x78bea638u, 0x1eacfe04u},
    {0xc734a261u, 0xbadaae7fu}, {0x818f5d28u, 0xb501c8cau}, {0x23736fcbu, 0xb9bc0193u},
    {0x6445d67du, 0x0133c417u}, {0x771b9af3u, 0xf6e40c54u}};
static const uint32_t script_fixtures[] = {
    0xc0069d8eu, 0xa2ab1fa4u, 0x9a6b1a58u, 0xe2e15a95u, 0xf3717855u, 0x447865c6u, 0xa8d5a293u,
    0xad13021bu, 0x03d37188u, 0x8867e325u, 0x29018316u, 0xb8e20822u, 0xdc2c8483u, 0x00c042c8u,
    0xf87f5f2cu, 0x74287ab9u, 0x89853088u, 0x82a3176cu, 0xe04a08e0u, 0xfef73a48u, 0xce3b29d0u,
    0x931cab48u, 0x7e279598u, 0x625370fcu, 0x2612f9d4u, 0xa486d1e8u, 0x1e087a2cu, 0x87dd46f4u,
    0x5313fa64u, 0xd060e6d8u, 0xebdf797cu, 0xad25692cu, 0x14019927u, 0xad19e1c9u, 0xe3f828dau,
    0x8670eeeeu, 0xb267d4ddu, 0xe3ffcb1bu, 0x14aedbdeu, 0x23aa4b05u, 0x74fdcca7u, 0xde91bc7eu,
    0xb62bb991u, 0x0a9a090bu, 0x44ac0559u, 0xaab7e2b2u, 0xb0ab0cbbu, 0xf9f5e855u, 0x03f4032fu,
    0x55ceff6au, 0x7ec0dec5u, 0x0c7e9a29u, 0xb12652f0u, 0xf728f44bu, 0xaa73272au, 0x631c5a0au,
    0x16421295u, 0xfbb1f3f4u, 0x3b1ca750u, 0x9d759e93u, 0x8830bf8eu, 0xd6fea469u, 0x7820b119u,
    0x9ec287ecu, 0xebbafb5au, 0xe2a89474u, 0xd0664d84u, 0x7a4935dau, 0x448dff78u, 0x9fbb6522u,
    0x04c5f1bau, 0x3f0523abu, 0x8f1a163au, 0x1bf09d6au, 0xf3a048e1u, 0x111239b0u, 0x935b8435u,
    0x2aa5d77au, 0x11b2d183u, 0xcfed2809u, 0xb0b75ce9u};

typedef struct {
    uint8_t length, bytes[16];
} ScriptFixture;

static const ScriptFixture script_bodies[] = {
    {6, {242, 35, 1, 239, 190, 252}},
    {5, {241, 33, 3, 90, 252}},
    {7, {250, 52, 18, 248, 120, 86, 252}},
    {13, {250, 52, 18, 249, 52, 18, 248, 120, 86, 247, 120, 86, 252}},
    {7, {254, 6, 46, 255, 255, 255, 252}},
    {7, {253, 6, 46, 255, 255, 255, 252}},
    {1, {252}},
    {1, {255}},
    {12, {243, 8, 46, 252, 0, 0, 0, 0, 7, 1, 128, 244}},
    {3, {245, 4, 252}},
    {3, {245, 0, 252}},
    {6, {246, 25, 152, 128, 0, 252}},
    {4, {240, 89, 63, 252}},
    {6, {144, 0, 0, 0, 46, 252}},
    {6, {144, 3, 0, 0, 46, 252}},
    {6, {128, 2, 0, 0, 46, 252}},
    {6, {144, 1, 0, 0, 46, 252}}};

static uint32_t hash_part(uint32_t h, const uint8_t *w, unsigned at, unsigned n)
{
    while (n--) {
        h = (h ^ w[at++]) * 16777619u;
    }
    return h;
}

static uint32_t logic_hash(const uint8_t *w)
{
    static const uint16_t spans[][2] = {{0x44, 0x7a}, {0x380, 0x1c}, {0x920, 0x30}, {0xa00, 0x140},
                                        {0x46ce, 2},  {0x46e4, 2},   {0x510d, 1},   {0xe111, 1},
                                        {0xe113, 1},  {0xe131, 1},   {0xe133, 1}};
    uint32_t h = 2166136261u;
    unsigned i;
    for (i = 0; i < sizeof(spans) / sizeof(spans[0]); i++) {
        h = hash_part(h, w, spans[i][0], spans[i][1]);
    }
    return h;
}

static uint32_t script_hash(const uint8_t *w)
{
    uint32_t h = 2166136261u;
    h = hash_part(h, w, 0, 2);
    h = hash_part(h, w, 0x123, 2);
    h = hash_part(h, w, 0x321, 1);
    h = hash_part(h, w, 0x920, 0x30);
    h = hash_part(h, w, 0xa00, 256);
    return hash_part(h, w, 0x1e00, 4);
}

static void race_seed(uint8_t *w, unsigned n)
{
    static const uint16_t base[][2] = {{0x55, 0x4000}, {0x59, 0x4000}, {0x7a, 0x3000},
                                       {0x7e, 0x5000}, {0x4e, 0x6000}, {0x73, 0x2000},
                                       {0xa8, 0x20},   {0xa2, 1},      {0xb6, 0x200},
                                       {0xb8, 0x100},  {0x98, 0x8000}};
    unsigned i;
    seed(w);
    for (i = 0; i < sizeof(base) / sizeof(base[0]); i++) {
        put(w, base[i][0], base[i][1]);
    }
    if (n == 1) {
        put(w, 6, 0x8000);
        put(w, 0x9a, 3);
    } else if (n == 2) {
        put(w, 6, 0x200);
    } else if (n == 3) {
        put(w, 6, 0x100);
    } else if (n == 4) {
        put(w, 0x4a, 0x7f80);
        put(w, 0x6f, 0x7000);
        put(w, 0xba, 8);
        put(w, 0x9a, 2);
    } else if (n >= 5 && n <= 12) {
        static const uint8_t sides[] = {1, 2, 0x10, 0x11, 0x12, 0x20, 0x21, 0x22};
        put(w, 0xa8, sides[n - 5]);
        put(w, 0x4e, 0x3000);
        put(w, 0x73, 0x3000);
        put(w, 0x51, 0x2000);
        put(w, 0x76, 0x2000);
        put(w, 0x4a, 0x2000);
        put(w, 0x6f, 0x4000);
    } else if (n >= 13 && n <= 22) {
        static const uint16_t scores[] = {0, 122, 123, 777, 1000, 1234, 1300, 1500, 2000, 3000};
        put(w, 0x53, 8);
        put(w, 0x69, scores[n - 13] * 2);
        put(w, 0x8e, 9);
    } else if (n == 23) {
        put(w, 0x78, 8);
        put(w, 0x4a, 0x2000);
        put(w, 0x6f, 0x4000);
    } else if (n >= 24) {
        static const uint16_t random[][2] = {{0x4a, 0x8000}, {0x6f, 0x8000}, {0x4e, 0x7001},
                                             {0x73, 0x7001}, {0x51, 0},      {0x76, 0},
                                             {0x65, 0x300},  {0x67, 0x300},  {0x8a, 0x300},
                                             {0x8c, 0x300},  {0x69, 0x2000}};
        static const uint16_t buttons[] = {0, 0x100, 0x200, 0x8000};
        uint32_t rng = n * 0x9e3779b1u;
        for (i = 0; i < sizeof(random) / sizeof(random[0]); i++) {
            rng = rng * 1664525u + 1013904223u;
            put(w, random[i][0], rng % (random[i][1] ? random[i][1] : 65536));
        }
        put(w, 0x53, n % 8);
        put(w, 0x78, (n + 1) % 8);
        put(w, 6, buttons[n & 3]);
        put(w, 0x9a, n % 4);
    }
}

static void win_seed(uint8_t *w, unsigned n)
{
    static const uint16_t turns[] = {0, 1, 0x80, 0xff};
    unsigned story = n & 1;
    race_seed(w, 24 + n);
    put(w, 0x44, story);
    put(w, 0x384, 9 * story);
    put(w, 0x388, n % 5 == 4);
    put(w, 0x88, n >> 1 & 1);
    put(w, 0xb0, 1 + (n % 7 == 6));
    put(w, 0xb2, turns[n >> 2 & 3]);
    put(w, 6, n % 3 == 2 ? 0x80 : 0);
    put(w, 0x9c, 0x3ff + (n >> 3 & 1));
    put(w, 0x9e, 8);
    put(w, 0xa2, n >> 1 & 1);
    put(w, 8, n);
    put(w, 0xa00, 0x9f + n % 3);
    put(w, 0xa0c, 0x37 + n % 3);
    put(w, 0xa04, 0x8f + n % 3);
    if (n % 3 == 0) {
        put(w, 0x4e, 0x4000);
    }
    if (story && (n & 2)) {
        put(w, 0x46ce, 0x6000);
        put(w, 0x46e4, 0x2000);
    }
}

static void script_seed(uint8_t *w, unsigned n)
{
    unsigned i;
    uint8_t *p;
    seed(w);
    for (i = 0; i < 16; i++) {
        put(w, 0xa00 + i * 2, n * 257 + i * 73);
    }
    p = w + 0x2e00;
    if (n < 16) {
        p[0] = (uint8_t)n;
        p[1] = 1;
        p[2] = 0x80;
        p[3] = 0xfc;
    } else if (n < 32) {
        p[0] = (uint8_t)(0x10 | (n & 15));
        p[1] = p[2] = 255;
        p[3] = 0xfc;
    } else if (n < 64) {
        p[0] = (uint8_t)((n < 48 ? 0x20 : 0x30) | (n & 15));
        p[1] = (uint8_t)((15 - (n & 15)) * 2);
        p[2] = 0xfc;
    } else {
        const ScriptFixture *f = script_bodies + n - 64;
        memcpy(p, f->bytes, f->length);
        if (n == 80) {
            put(w, 0xa22, 1);
        }
    }
    put(w, 0xa20, 0x2e00);
}

static uint8_t port_zero(void *context, int port)
{
    (void)context;
    (void)port;
    return 0;
}

static uint8_t global_read(void *context, unsigned at)
{
    return ((uint8_t *)context)[at];
}

static void global_write(void *context, unsigned at, uint8_t value)
{
    ((uint8_t *)context)[at] = value;
}

static unsigned scheduler(uint8_t *w, unsigned slot, unsigned task, const CtRaceIo *io)
{
    (void)slot;
    (void)io;
    ++w[0x2800];
    if (task == 0x1111) {
        put(w, 0x922, 0x2222);
    }
    return task;
}

uint32_t sequence_run_tests(void)
{
    /* This suite runs LAST: its64KiB borrowed arena may overwrite the
       completed world fixture, never active cartridge state or saves. */
    uint8_t *w = (uint8_t *)(void *)world_test_events();
    CtSeqFaultState fault = {0, 0};
    CtRaceIo io = {0};
    uint32_t failed = 0, actual;
    unsigned which, n, result;
    sequence_test_count = sequence_test_fail_line = sequence_test_fail_case = 0;
    io.rom = ct_sequence_rom;
    io.romLen = CT_SEQUENCE_ROM_BYTES;
    io.overlay = ct_sequence_overlay;
    io.overlay_size = CT_SEQUENCE_OVERLAY_BYTES;
    io.logic_only = 1;
    io.fault = &fault;
    io.port = port_zero;
    for (which = 0; which < 64; which++) {
        race_seed(w, which);
        fault.kind = 0;
        result = CtRaceStep485D(w, &io);
        CHECK(!fault.kind && result == race_fixtures[which].result);
        actual = logic_hash(w);
        if (actual != race_fixtures[which].hash) {
            sequence_test_actual = actual;
            sequence_test_expected = race_fixtures[which].hash;
        }
        CHECK(actual == race_fixtures[which].hash);
    }
    for (n = 0; n < sizeof(win_fixtures) / sizeof(win_fixtures[0]); n++) {
        which = 64 + n;
        win_seed(w, n);
        fault.kind = 0;
        CHECK(CtRaceTask4677(w, &io) == 0x4677 && !fault.kind);
        CHECK(logic_hash(w) == win_fixtures[n][0]);
        win_seed(w, n);
        CtRaceTask416D(w);
        CHECK(logic_hash(w) == win_fixtures[n][1]);
    }
    seed(w);
    CHECK(CtRaceTask4755(w, &io) == 0x4755); /* No voice of the victory song yet. */
    for (n = 0; n < 81; n++) {
        which = 100 + n;
        script_seed(w, n);
        fault.kind = 0;
        CHECK(CtRaceScript(w, 0xa00, &io) == 0 && !fault.kind);
        actual = script_hash(w);
        if (actual != script_fixtures[n]) {
            sequence_test_actual = actual;
            sequence_test_expected = script_fixtures[n];
        }
        CHECK(actual == script_fixtures[n]);
    }
    which = 200;
    seed(w);
    io.ctx = w + 0x2800;
    io.global_read = global_read;
    io.global_write = global_write;
    w[0x2862] = 0xa7;
    put(w, 2, 1);
    w[0x4259] = 2;
    CHECK(CtSeqTaskAbort(w, 0x424d, &io) == 0x4283);
    CHECK(!w[0x2862] && w[0x399] == 32);
    fault.kind = 0;
    CtSeqWrite8(w, 0x10200, 1, &io);
    CHECK(fault.kind == CT_SEQ_FAULT_MEMORY);
    fault.kind = 0;
    which = 201;
    seed(w);
    put(w, 0x920, 0x1111);
    CHECK(!CtSeqStageNmi(w, 0, &io, scheduler));
    CHECK(w[0x2800] == 1);
    CHECK(!CtSeqStageNmi(w, 0, &io, scheduler));
    CHECK(w[0x2800] == 3);
    put(w, 0x390, 1);
    CHECK(!CtSeqStageNmi(w, 0x1000, &io, scheduler));
    CHECK(get(w, 0x392) == 1 && w[0x2800] == 3);
    CHECK(!CtSeqStageNmi(w, 0x1000, &io, scheduler));
    CHECK(get(w, 0x392) == 1);
    CHECK(!CtSeqStageNmi(w, 0, &io, scheduler));
    CHECK(!CtSeqStageNmi(w, 0x1000, &io, scheduler));
    CHECK(!get(w, 0x392) && w[0x2800] == 5);
    CHECK(CtSeqStageNmi(w, 0x3030, &io, scheduler) == 2);
    w[0x396] = 1;
    CHECK(!CtSeqStageNmi(w, 0x3030, &io, scheduler));
    which = 202;
    io.logic_only = 0;
    fault.kind = 0;
    CHECK(CtSeqStageBegin(w, 0, &io) < 0 && fault.kind == CT_SEQ_FAULT_VISUAL);
    io.logic_only = 1;
    fault.kind = 0;
    CHECK(!CtSeqStageBegin(w, 0, &io) && !fault.kind);
    put(w, 0xa20, 0x2e00);
    w[0x2e00] = 0xfe;
    put(w, 0x2e01, 0x2e00);
    CHECK(CtSeqScript(w, 0xa00, &io, 0) < 0 && fault.kind == CT_SEQ_FAULT_BUDGET);
    return failed;
}
