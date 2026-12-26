/* Isolated native display/logic admission cartridge. It does not link the
   field host or replace the playable game. No CPU/PPU emulator is included. */
#include "platform.h"
#include "audio.h"
#include "race.h"
#include "ending_sequence.h"
#include "sequence_display.h"
#include "sequence_assets.h"
#include <string.h>
#ifndef CTA_SEQUENCE_TEST_SELECTOR
#define CTA_SEQUENCE_TEST_SELECTOR 9
#endif
static uint8_t low[65536] __attribute__((aligned(4)));
static uint32_t scratch[240 * 160 / 4 + 64];
static CtSequenceDisplay display;
static CtEndingSequence ending;
static CtSeqFaultState fault;
static CtRaceIo io;
static uint8_t globals[512];
static uint32_t opening[64];
volatile uint32_t g_sequence_test[32];
extern char _ewram_used, _iwram_used, _rom_end;

void *render_storage_scratch(void)
{
    return scratch;
}

static unsigned word(unsigned a)
{
    return low[a] | (unsigned)low[a + 1] << 8;
}

static void post(void *ctx)
{
    (void)ctx;
    audio_command(low[0x1E00], low[0x1E01], low[0x1E02], low[0x1E03]);
}

static void sfx(void *ctx, uint8_t cmd, uint8_t a, uint8_t b)
{
    (void)ctx;
    audio_command(cmd, a, b, 0);
}

static void engine(void *ctx, uint8_t pitch)
{
    (void)ctx;
    audio_command(0x89, pitch, 0, 0);
}

static uint8_t port(void *ctx, int n)
{
    (void)ctx;
    return n == 2 ? audio_port2() : 0;
}

static uint8_t global_read(void *ctx, unsigned a)
{
    (void)ctx;
    return a < 512 ? globals[a] : 0;
}

static void global_write(void *ctx, unsigned a, uint8_t v)
{
    (void)ctx;
    if (a < 512) {
        globals[a] = v;
    }
}

static int visual(void *ctx, uint8_t *w, unsigned kind, unsigned address, unsigned slot)
{
    (void)ctx;
    return sequence_display_visual(&display, w, &io, kind, address, slot);
}

static void ppu(void *ctx, uint8_t reg, uint8_t value)
{
    (void)ctx;
    (void)value;
    /* A missing native script-I/O consumer must remain observable. */
    CtSeqFault(&io, 0x2100 | reg, CT_SEQ_FAULT_VISUAL);
}

static uint16_t joy(unsigned keys)
{
    static const uint16_t bits[10] = {0x80,  0x8000, 0x2000, 0x1000, 0x100,
                                      0x200, 0x800,  0x400,  0x10,   0x20};
    uint16_t v = 0;
    for (unsigned i = 0; i < 10; i++) {
        if (keys & (1u << i)) {
            v |= bits[i];
        }
    }
    return v;
}

int main(void)
{
    const unsigned operand = CTA_SEQUENCE_TEST_SELECTOR;
    unsigned frame = 0, done = 0, result;
    platform_init();
    audio_init();
    io.rom = ct_sequence_rom;
    io.romLen = CT_SEQUENCE_ROM_BYTES;
    io.overlay = ct_sequence_overlay;
    io.overlay_size = CT_SEQUENCE_OVERLAY_BYTES;
    io.post = post;
    io.sfx = sfx;
    io.apu = engine;
    io.port = port;
    io.ppu = ppu;
    io.global_read = global_read;
    io.global_write = global_write;
    io.visual = visual;
    io.fault = &fault;
    sequence_display_begin(&display, (uint8_t)operand);
    result = operand == 7 ? (unsigned)ending_sequence_open(&ending, low, (uint8_t)operand, &io)
                          : (unsigned)CtRaceStageOpen(low, (uint8_t)operand, &io);
    if ((int)result < 0) {
        done = 3;
    }
    for (;;) {
        unsigned keys = (unsigned)~REG_KEYINPUT & 0x3FF;
        uint32_t irq_start = g_vblank_cycles, start = platform_cycles();
        if (g_debug[3]) {
            keys = g_debug[4] & 0x3FF;
        }
        display.joy = joy(keys);
        if (frame && !done && !fault.kind) {
            result = operand == 7 ? (unsigned)ending_sequence_frame(&ending, low, display.joy, &io)
                                  : (unsigned)CtRaceStageFrame(low, display.joy, &io);
            if (result) {
                done = (int)result < 0 ? 3 : result;
            }
        }
        g_sequence_test[0] = 0x53455154;
        g_sequence_test[1] = operand;
        g_sequence_test[2] = frame;
        g_sequence_test[3] = fault.kind | ((uint32_t)fault.address << 8);
        g_sequence_test[4] = done;
        g_sequence_test[5] = (uintptr_t)low;
        g_sequence_test[6] = (uintptr_t)&display;
        g_sequence_test[7] = word(0xA20);
        g_sequence_test[8] = word(0xB20);
        g_sequence_test[9] = word(0x380);
        g_sequence_test[10] = word(0x382);
        g_sequence_test[11] = word(0xBC);
        g_sequence_test[12] = word(0x53);
        g_sequence_test[13] = word(0x78);
        g_sequence_test[14] = display.thread;
        g_sequence_test[15] = word(0xA0C);
        g_sequence_test[16] = platform_cycles() - start;
        g_sequence_test[17] = display.brightness;
        g_sequence_test[18] = audio_port2();
        g_sequence_test[19] = word(0x392);
        sequence_display_frame(&display, low);
        platform_frame_cost(irq_start, g_sequence_test[16],
                            platform_cycles() - start - g_sequence_test[16], 0x1000 | operand);
        platform_present();
        g_debug[2] = frame;
        g_debug[11] = ++frame;
        g_debug[12] = (uintptr_t)&_ewram_used;
        g_debug[13] = (uintptr_t)&_rom_end - 0x08000000;
        g_debug[23] = (uintptr_t)&_iwram_used;
        g_debug[25] = 0x1000 | operand;
        g_debug[26] = g_sequence_test[3];
        g_debug[27] = (uintptr_t)opening;
        debug_frame();
    }
}
