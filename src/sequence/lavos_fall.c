/* FF24, original C3/entry4. Native arithmetic and original overlay scripts.
 * Reference: MIT BelthasarProject seq_entry4.c, pinned revision
 * 9dcdf6261fa1b85ad282bfa82222350008633032 (third_party/belthasar/LICENSE).
 * Source instruction handlers: 53BB, 5640/564D, 56A9, 56EB, 579B, 5855.
 * All state belongs to the host's existing frozen field arena.
 */
#include "lavos_fall.h"
#include "byte_access.h"
#include "ending_sequence.h"
#include "sequence_math.h"
#include "star_tunnel.h"
#include <string.h>
#pragma GCC optimize("O2")

static uint8_t random_byte(uint8_t *w, uint8_t a, int *c, unsigned x, const CtRaceIo *io)
{
    if (io->seed) {
        return io->seed(io->ctx, w, a, c, x);
    }
    return CtSeqRng02DD8(w, a, c, x);
}

static __attribute__((section(".fast_lavos"), target("arm"), noinline)) void
stars(uint8_t *w, unsigned slot, int c, const CtRaceIo *io)
{
    star_tunnel_step(w, slot, c, io, random_byte);
}

static int call(uint8_t *w, unsigned page, unsigned target, const CtRaceIo *io)
{
    (void)page;
    if (target == 0x5640) {
        store16(w + 0x582E, 0x0080);
        store16(w + 0xA20, 0x5604);
        return 0;
    }
    if (target == 0x564D) {
        store16(w + 0xA20, 0x5635);
        return 0;
    }
    CtSeqFault(io, target, CT_SEQ_FAULT_CALL);
    return -1;
}

/* C3/0D5E: count includes its terminating decrement, 16x16 OBJ pieces.
   The raw original 56FD list supplies tiles, palette, positions and order. */
static void planet(uint8_t *w)
{
    unsigned y = load16(w + 0x11), p = load16(w + 0x13), at = 0x56FE;
    store16(w + 0x15, 0);
    store16(w + 0x17, 0x70);
    for (unsigned n = 1; n < w[0x56FD]; n++, at += 4) {
        if (y >= 512) {
            break;
        }
        w[0x702 + y] = w[at];
        w[0x703 + y] = w[at + 1];
        unsigned x = w[at + 2] + load16(w + 0x15);
        if ((int16_t)(x - 256) >= 0) {
            x = 0x9801;
        }
        store16(w + 0x700 + y, x);
        w[p] = (uint8_t)((w[p] >> 2) | 0x80 | ((x >> 8 & 1) << 6));
        w[0x701 + y] = (uint8_t)(w[at + 3] + w[0x17]);
        y += 4;
        if (!(y & 15)) {
            ++p;
        }
    }
    store16(w + 0x11, y);
    store16(w + 0x13, p);
    w[0x19] = 0;
}

static unsigned task(uint8_t *w, unsigned slot, unsigned address, const CtRaceIo *io)
{
    switch (address) {
    case 0x3749:
        CtSeqScript(w, 0xA00, io, call);
        break;
    case 0x3754:
        CtSeqScript(w, 0xB00, io, call);
        break;
    case 0x347A:
    case 0x3495:
    case 0x34E3:
        return CtSeqTaskFade(w, slot, address, io);
    case 0x579B:
        stars(w, slot, 0, io);
        break;
    case 0x56A9:
        store16(w + 0xA0A, load16(w + 0xA0A) + 0x16);
        CtSeqMatrix56B4(w, io);
        break;
    case 0x5855:
        store16(w + 0xB02, CtSeqSine(io, load16(w + 0xB0A)) >> 5);
        store16(w + 0xB00, CtSeqSine(io, load16(w + 0xB0A) + 0x100) >> 5);
        break;
    case 0x55F9:
        store16(w + 0xB0A, load16(w + 0xB0A) + 2);
        break;
    case 0x56EB:
        planet(w);
        break;
    default:
        CtSeqFault(io, address, CT_SEQ_FAULT_TASK);
        break;
    }
    return address;
}

static unsigned hook(uint8_t *w, unsigned slot, unsigned address, const CtRaceIo *io)
{
    (void)slot;
    if (address == 0x380B) {
        CtSeqOamHigh3870(w);
        CtSeqVisual(io, w, CT_SEQ_VISUAL_HOOK, address, 0);
        store16(w + 0x11, 0);
        store16(w + 0x13, 0x900);
    } else if (address == 0x5654) {
        CtSeqVisual(io, w, CT_SEQ_VISUAL_HOOK, address, 0);
    } else {
        CtSeqFault(io, address, CT_SEQ_FAULT_VISUAL);
    }
    return address;
}

int lavos_fall_open(uint8_t *w, const CtRaceIo *io)
{
    /* FF24 needs two original data spans, not the overlay's executable bytes.
       Native C implements the handlers; the original scripts/list remain data. */
    if (!io->overlay || io->overlay_size != CT_SEQ_OVERLAY_SIZE) {
        return -1;
    }
    memcpy(w + 0x552A, io->overlay + 0x252A, 0x13A);
    memcpy(w + 0x56FD, io->overlay + 0x26FD, 0x71);
    w[0x582E] = io->overlay[0x282E];
    w[0x384] = 0x24;
    memset(w, 0, 256);
    memset(w + 0x900, 0, 0x1500);
    memset(w + 0x700, 0xE0, 512);
    static const uint16_t zero[] = {0x380, 0x381, 0x390, 0x392, 0x394, 0x391, 0x393,
                                    0x395, 0x396, 0x388, 0x38D, 0x38C, 0x366};
    for (unsigned i = 0; i < sizeof(zero) / sizeof(zero[0]); i++) {
        w[zero[i]] = 0;
    }
    store16(w + 0x13, 0x900);
    if (CtSeqVisual(io, w, CT_SEQ_VISUAL_SETUP, 0x53BB, 0) < 0) {
        return -1;
    }
    w[0xF0] = 0x40;
    w[0xF1] = 0;
    w[0xF2] = 0x18;
    store16(w + 0xA20, 0x552A);
    store16(w + 0xB20, 0x5568);
    if (CtSeqScript(w, 0xA00, io, call) < 0) {
        return -1;
    }
    uint8_t a = w[0xA20];
    int c = 0;
    for (unsigned x = 0; x < 512; x += 4) {
        a = random_byte(w, a, &c, x, io);
        w[0xC00 + x] = a;
        a = random_byte(w, a, &c, x, io);
        w[0xC01 + x] = a;
        a = random_byte(w, a, &c, x, io);
        a &= 127;
        w[0xE00 + x] = a;
        store16(w + 0xF2, x);
        c = 0;
    }
    store16(w + 0x38E, 0x0606);
    return CtSeqVisual(io, w, CT_SEQ_VISUAL_CGRAM, 0x388B, 0);
}

int lavos_fall_frame(uint8_t *w, uint16_t joy, const CtRaceIo *io)
{
    int result = CtSeqStageNmiHooks(w, joy, io, hook, task);
    if (result != 2 && CtSeqStageSong(w, io) > 0) {
        w[0x388] = 0;
    }
    return result;
}
