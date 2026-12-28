#include "ending_sequence.h"
#include "ending_text.h"
#include "platform.h"
#include "sequence_assets.h"
#include "world.h"
#include <string.h>

extern EventVm *world_test_events(void);
uint32_t ending_sequence_test_count, ending_sequence_test_fail_line;
#define CHECK(c)                                       \
    do {                                               \
        ++ending_sequence_test_count;                  \
        if (!(c)) {                                    \
            ending_sequence_test_fail_line = __LINE__; \
            return 1;                                  \
        }                                              \
    } while (0)

static int tiles_differ(const uint32_t *a, const uint32_t *b, unsigned words)
{
    while (words && *a == *b) {
        a++;
        b++;
        words--;
    }
    return words != 0;
}

static void roll_line(uint32_t *tiles, const char *text)
{
    uint8_t cells[32] = {0};

    for (unsigned i = 0; text[i]; i++) {
        cells[ENDING_ROLL_FIRST_COLUMN + i] = (uint8_t)(text[i] == ' ' ? 0 : text[i] - '@');
    }
    ending_text_roll_line(tiles, cells);
}

/* The endings' headings in GRAPHIC gain an S; the word before another one does not. */
static int ending_headings(uint32_t *room)
{
    enum { LINE_WORDS = ENDING_ROLL_COLUMNS * ENDING_TEXT_TILE_WORDS, SPRITES = 20 };

    static const EndingPageStyle style = {.height = 160};
    static const uint8_t heading[] = "FIELD GRAP`C/KEN@";
    static const uint8_t director[] = "GRAP`C DIRECTOR@";
    uint16_t(*sprites)[4] = (uint16_t(*)[4])(void *)room;

    roll_line(room, "FIELD GRAPHIC");
    roll_line(room + LINE_WORDS, "FIELD GRAPHICS");
    if (tiles_differ(room, room + LINE_WORDS, LINE_WORDS)) {
        return 1;
    }
    roll_line(room, "GRAPHIC DIRECTOR");
    roll_line(room + LINE_WORDS, "GRAPHICS DIRECTOR");
    if (!tiles_differ(room, room + LINE_WORDS, LINE_WORDS)) {
        return 1;
    }
    return ending_text_page(sprites, SPRITES, heading, &style) != sizeof("FIELDGRAPHICSKEN") - 1 ||
           ending_text_page(sprites, SPRITES, director, &style) != sizeof("GRAPHICDIRECTOR") - 1;
}

static unsigned word(const uint8_t *w, unsigned a)
{
    return w[a] | (unsigned)w[a + 1] << 8;
}

static void put(uint8_t *w, unsigned a, unsigned v)
{
    w[a] = (uint8_t)v;
    w[a + 1] = (uint8_t)(v >> 8);
}

typedef struct EndingProbe {
    unsigned frame, posts, high_writes;
    uint8_t *low;
} EndingProbe;

static uint8_t marker(void *context, int port)
{
    EndingProbe *p = context;
    return port == 2 ? (uint8_t)((p->frame / 32) & 15) : 0;
}

static void post(void *context)
{
    EndingProbe *p = context;
    ++p->posts;
}

static void high_write(void *context, unsigned address, uint8_t value)
{
    EndingProbe *p = context;
    (void)address;
    (void)value;
    ++p->high_writes;
}

static int has_task(const uint8_t *w, unsigned address)
{
    unsigned slot;
    for (slot = 0; slot < 32; slot += 2) {
        if (word(w, 0x920 + slot) == address) {
            return 1;
        }
    }
    return 0;
}

uint32_t ending_sequence_run_tests(void)
{
    uint8_t *w = (uint8_t *)(void *)world_test_events();
    CtEndingSequence stage;
    CtSeqFaultState fault;
    CtRaceIo io;
    EndingProbe probe;
    unsigned i, j, frame, result;
    static const uint16_t values[] = {0, 1, 0x7FFF, 0x8000, 0xFFFF};
    memset(w, 0, 65536);
    CHECK(ending_sequence_has(7) && ending_sequence_has(0x2A) && ending_sequence_has(0x2B));
    CHECK(ending_sequence_has(0x2E) && ending_sequence_has(0x2F));
    CHECK(!ending_sequence_has(3) && !ending_sequence_has(4) && !ending_sequence_has(6));
    CHECK(!ending_sequence_has(8) && !ending_sequence_has(0x2C) && ending_sequence_has(0x2D));
    CHECK(!ending_sequence_has(0x47) && !ending_sequence_has(0x6B));
    /* Exact source palette step, including its per-frame mask and scratch. */
    put(w, 0x360, 0xB574);
    put(w, 0x362, 0x2200);
    put(w, 0x364, 2);
    w[0x366] = 2;
    put(w, 0xB574, 0x7FFF);
    put(w, 0xB576, 0);
    put(w, 0x2200, 0);
    put(w, 0x2202, 0x7FFF);
    w[0x643E] = 15;
    w[8] = 16;
    CtSeqPalFade6439(w);
    CHECK(word(w, 0x2200) == 0x421 && word(w, 0x2202) == 0x7BDE && w[0x366] == 1);
    w[8] = 17;
    CtSeqPalFade6439(w);
    CHECK(w[0x366] == 1 && word(w, 0x2200) == 0x421);
    w[8] = 32;
    CtSeqPalFade6439(w);
    CHECK(!w[0x366] && word(w, 0x2200) == 0x842);
    for (i = 0; i < 5; i++) {
        for (j = 0; j < 5; j++) {
            uint32_t expected =
                (uint32_t)((int32_t)(int16_t)values[i] * (int32_t)(int16_t)values[j]);
            memset(w + 0xAF0, 0, 10);
            put(w, 0xAF0, values[i]);
            put(w, 0xAF2, values[j]);
            CtSeqMul33D6(w, 0xA00);
            CHECK((word(w, 0xAF4) | (uint32_t)word(w, 0xAF6) << 16) == expected);
        }
    }
    /* Text renderer uses the overlay's own widths, tilecodes and cursor.
       Malformed unterminated text is an explicit bounded failure. */
    memset(w, 0, 65536);
    w[0x64D6] = 20;
    w[0x64DA] = 30;
    w[0x6525] = 0x3E;
    w[0x662F + 0x41] = 9;
    w[0x664F + 0x41] = 7;
    w[0x6000] = 0x41;
    w[0x6001] = 0x40;
    put(w, 0x13, 0x900);
    CHECK(CtSeqText64CA(w, 0x6000) == 0 && word(w, 0x11) == 4);
    CHECK(w[0x700] == 20 && w[0x701] == 30 && w[0x702] == 7 && w[0x703] == 0x3E);
    CHECK(w[0x900] & 0x80);
    memset(w + 0x6000, 0x20, 0x400);
    CHECK(CtSeqText64CA(w, 0x6000) == -1);
    CHECK(!ending_headings((uint32_t *)(void *)w));

    memset(&io, 0, sizeof(io));
    memset(&fault, 0, sizeof(fault));
    memset(&probe, 0, sizeof(probe));
    io.ctx = &probe;
    io.rom = ct_sequence_rom;
    io.romLen = CT_SEQUENCE_ROM_BYTES;
    io.overlay = ct_sequence_overlay;
    io.overlay_size = CT_SEQUENCE_OVERLAY_BYTES;
    io.port = marker;
    io.post = post;
    io.global_write = high_write;
    io.fault = &fault;
    io.logic_only = 1;
    probe.low = w;
    memset(w, 0, 65536);
    CHECK(ending_sequence_open(&stage, w, 7, &io) == 0 && !CtSeqFailed(&io));
    CHECK(word(w, 0x399) == 128 && !stage.reset && stage.active);
    for (frame = 0; frame < 4000 && !has_task(w, 0x63D5); frame++) {
        probe.frame = frame;
        CHECK(ending_sequence_frame(&stage, w, 0, &io) == 0);
    }
    CHECK(frame < 4000 && !stage.reset && word(w, 0) == 0);
    CHECK(has_task(w, 0x64BF) && !has_task(w, 0x65DD)); /* Original final text owns the sprites. */
    CHECK(ending_sequence_frame(&stage, w, 0x80, &io) == 0 && has_task(w, 0x63F5));
    CHECK(w[0x1E00] == 0x81 && w[0x1E01] == 0x40 && word(w, 0x399) == 128);
    for (i = 0; i < 127; i++) {
        CHECK(ending_sequence_frame(&stage, w, 0, &io) == 0);
    }
    CHECK(ending_sequence_frame(&stage, w, 0, &io) == 2 && stage.reset && word(w, 0x399) == 0);
    CHECK(probe.high_writes == 0); /* This loss/reset is not completion. */
    ending_sequence_close(&stage, w, &io);
    CHECK(!stage.active);
    /* Missing runtime visual consumers must fail, unlike explicit logic tests. */
    io.logic_only = 0;
    memset(&fault, 0, sizeof(fault));
    CHECK(ending_sequence_open(&stage, w, 7, &io) == -1 && CtSeqFailed(&io));
    CHECK(!stage.active);
    io.logic_only = 1;
    /* 2E and 2F also read the staff pages, which the cartridge does not store
       because it plays recordings of them. */
    memset(w, 0, 65536);
    memset(&fault, 0, sizeof(fault));
    probe.frame = 0;
    CHECK(ending_sequence_open(&stage, w, 0x2B, &io) == 0);
    result = 0;
    for (frame = 0; frame < 12000 && result != 1; frame++) {
        probe.frame = frame;
        result = (unsigned)ending_sequence_frame(&stage, w, 0, &io);
        CHECK(result != 0xFFFFFFFFu);
    }
    CHECK(result == 1 && word(w, 0));
    ending_sequence_close(&stage, w, &io);
    /* 2D: the rolling list ends with "The End", then the stars draw their own speeds. */
    enum { CARD_FRAME = 302, DRIFT_FRAME = 558, LAST_FRAME = 3000 };
    memset(w, 0, 65536);
    memset(&fault, 0, sizeof(fault));
    platform_frame_bank(PLATFORM_BANK_ENDING);
    CHECK(ending_sequence_open(&stage, w, 0x2D, &io) == 0 && w[0x1E01] == 0x1B);
    for (frame = 1; frame <= LAST_FRAME; frame++) {
        CHECK(ending_sequence_frame(&stage, w, 0, &io) == 0);
        CHECK(frame != CARD_FRAME || (w[0x1E00] == 0x81 && w[0x1E01] == 0x80));
        CHECK(frame != DRIFT_FRAME || (w[0x1E00] == 0x10 && w[0x1E01] == 0x03));
        CHECK(has_task(w, 0x98AC) == (frame >= DRIFT_FRAME));
        CHECK(word(w, 0xB02) + 4 < 8 || word(w, 0xB02) >= 0xFFFC);
    }
    CHECK(!CtSeqFailed(&io) && (word(w, 0xB00) || word(w, 0xB02) || word(w, 0xB04)));
    platform_frame_bank(PLATFORM_BANK_FIELD);
    ending_sequence_close(&stage, w, &io);
    return 0;
}
