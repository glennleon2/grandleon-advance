/* Native Thumb adaptation of MIT BelthasarProject seq_race.c, pinned at
   9dcdf6261fa1b85ad282bfa82222350008633032. Arithmetic and script order
   retain the original carries; source table bytes remain cartridge data.
   Low64KiB scratch is borrowed from the frozen field host. Source high-bank
   state and all presentation work cross explicit bounded host interfaces. */
#include "sequence_core.h"
#include "sequence_cpu.h"
#include <string.h>

void CtSeqFault(const CtRaceIo *io, unsigned address, unsigned kind)
{
    if (io && io->fault && !io->fault->kind) {
        io->fault->address = (uint16_t)address;
        io->fault->kind = (uint8_t)kind;
    }
}

int CtSeqFailed(const CtRaceIo *io)
{
    return io && io->fault && io->fault->kind;
}

int CtSeqVisual(const CtRaceIo *io, uint8_t *w, unsigned kind, unsigned address, unsigned slot)
{
    if (io && io->logic_only) {
        return 0;
    }
    if (io && io->visual && io->visual(io->ctx, w, kind, address, slot) >= 0) {
        return 0;
    }
    CtSeqFault(io, address, CT_SEQ_FAULT_VISUAL);
    return -1;
}

uint8_t CtSeqRomByte(const CtRaceIo *io, unsigned offset)
{
    if (io && io->rom_read) {
        return io->rom_read(io->ctx, offset);
    }
    if (io && io->rom && io->romLen >= 0 && offset < (unsigned)io->romLen) {
        return io->rom[offset];
    }
    CtSeqFault(io, offset, CT_SEQ_FAULT_RESOURCE);
    return 0;
}

const uint8_t *CtSeqRomPtr(const CtRaceIo *io, unsigned offset, unsigned size)
{
    if (io && io->rom_ptr) {
        return io->rom_ptr(io->ctx, offset, size);
    }
    if (io && io->rom && io->romLen >= 0 && offset <= (unsigned)io->romLen &&
        size <= (unsigned)io->romLen - offset) {
        return io->rom + offset;
    }
    CtSeqFault(io, offset, CT_SEQ_FAULT_RESOURCE);
    return 0;
}

uint8_t CtSeqRead8(const uint8_t *w, unsigned address, const CtRaceIo *io)
{
    if (address < 0x10000) {
        return w[address];
    }
    if (address < 0x10200 && io && io->global_read) {
        return io->global_read(io->ctx, address - 0x10000);
    }
    CtSeqFault(io, address, CT_SEQ_FAULT_MEMORY);
    return 0;
}

void CtSeqWrite8(uint8_t *w, unsigned address, unsigned value, const CtRaceIo *io)
{
    if (address < 0x10000) {
        w[address] = (uint8_t)value;
        return;
    }
    if (address < 0x10200 && io && io->global_write) {
        io->global_write(io->ctx, address - 0x10000, (uint8_t)value);
        return;
    }
    CtSeqFault(io, address, CT_SEQ_FAULT_MEMORY);
}

static int seqOverlay(uint8_t *w, const CtRaceIo *io)
{
    if (!io || !io->overlay || io->overlay_size != CT_SEQ_OVERLAY_SIZE) {
        CtSeqFault(io, 0x3000, CT_SEQ_FAULT_RESOURCE);
        return -1;
    }
    memcpy(w + 0x3000, io->overlay, CT_SEQ_OVERLAY_SIZE);
    w[0x300] = CtSeqRomByte(io, 0x3e0003);
    w[0x301] = CtSeqRomByte(io, 0x3e0004);
    w[0x302] = CtSeqRomByte(io, 0x3e0005);
    w[0x303] = 0;
    w[0x304] = 0x30;
    w[0x305] = 0x7e;
    return CtSeqFailed(io) ? -1 : 0;
}

uint8_t CtSeqRng02DD8(uint8_t *w, uint8_t a, int *c, unsigned x)
{
    unsigned t;
    int nc = a >> 7;
    a = (uint8_t)((a << 1) | *c);
    *c = nc; // 02DD ROL A
    t = a + w[0x0386] + *c;
    a = (uint8_t)t;
    *c = t > 0xFF;  // 02DE ADC $0386
    w[0x0386] = a;  // 02E1 STA $0386
    a = (uint8_t)x; // 02E4 TXA
    t = a + w[0x0386] + *c;
    a = (uint8_t)t;
    *c = t > 0xFF; // 02E5 ADC $0386
    t = a + w[0x0008] + *c;
    a = (uint8_t)t;
    *c = t > 0xFF;  // 02E8 ADC $0008
    *c = a >= 0x21; // 02EB CMP $2137
    t = a + w[0x0351] + *c;
    a = (uint8_t)t;
    *c = t > 0xFF; // 02EE ADC $213C
    if (!*c) {
        *c = a != 0;
        a--;
    } // 02F1 SBC $213D (00)
    t = a + w[0x0386] + *c;
    a = (uint8_t)t;
    *c = t > 0xFF; // 02F4 ADC $0386
    t = a + w[0x00F0] + *c;
    a = (uint8_t)t;
    *c = t > 0xFF;  // 02F7 ADC $00F0
    a ^= w[0x00F2]; // 02FA EOR $00F2
    t = a + w[0x00F4] + *c;
    a = (uint8_t)t;
    *c = t > 0xFF; // 02FD ADC $00F4
    if (!*c) {
        *c = a != 0;
        a--;
    } // 0300 SBC $213D (00)
    w[0x0386] = a; // 0303 STA $0386
    return a;
}

static unsigned pg16(const R *r, unsigned page, unsigned off)
{
    return rd(r, page + off);
}

static void pgw16(R *r, unsigned page, unsigned off, unsigned v)
{
    wr(r, page + off, v);
}

int CtSeqScript(uint8_t *w, unsigned page, const CtRaceIo *io, CtSeqCall call)
{
    if (page > 0xFF00) {
        CtSeqFault(io, page, CT_SEQ_FAULT_MEMORY);
        return -1;
    }
    R rr = {w, 0, io}, *r = &rr;
    for (int guard = 0; guard < 4096; guard++) {
        if (CtSeqFailed(io)) {
            return -1;
        }
        unsigned ip = pg16(r, page, 0x20);
        unsigned a = rd(r, ip);                     // 0B03 LDA ($20) -- sixteen bits
        pgw16(r, page, 0x20, ip + 1);               // 0B05 INC $20
        if (!(a & 0x0080)) {                        // an assignment
            unsigned reg = page + (a & 0x000F) * 2; // 0B0C .. 0B16 $F0 = D + n * 2
            pgw16(r, page, 0xF0, reg);
            unsigned hi = a & 0x00F0, v;
            ip = pg16(r, page, 0x20);
            if (!(hi & 0x0020)) {
                v = (hi == 0) ? rd(r, ip) : (rd(r, reg) + rd(r, ip)) & 0xFFFF; // 0B26 / 0B2A
                pgw16(r, page, 0x20, ip + 2); // 0B4D INC $20 / 0B4F INC $20
            } else {
                unsigned x = rd(r, ip) & 0x001E; // 0B36 / 0B40 `LDA ($20) / AND #001E / TAX`
                v = (hi == 0x20) ? rd(r, page + x) : (rd(r, reg) + rd(r, page + x)) & 0xFFFF;
                pgw16(r, page, 0x20, ip + 1); // 0B4F
            }
            wr(r, reg, v); // 0B51 STA ($F0)
            continue;
        }
        pgw16(r, page, 0xF0, a); // 0B55 STA $F0
        unsigned hi = a & 0x00F0;
        if (hi == 0x0080 || hi == 0x0090) { // C3/0C92, the loop counters
            unsigned n = (a & 0x000F) * 2, ctr = pg16(r, page, 0x22 + n);
            ip = pg16(r, page, 0x20);
            if (ctr && !neg(ctr - rd(r, ip))) { // 0C9B BEQ / CMP ($20) / BMI
                pgw16(r, page, 0x22 + n, 0);
                pgw16(r, page, 0x20, ip + 4); // 0CA3 past the limit and the target
            } else {
                pgw16(r, page, 0x22 + n, ctr + 1);   // 0CAC INC A / STA $22,X
                pgw16(r, page, 0x20, rd(r, ip + 2)); // 0CAF the target
            }
            if (hi == 0x0090) {
                return 0; // $9n: C3/0B67 JMP $0C92 -- a yield
            }
            continue; // $8n: C3/0C8C, on to the next op
        }
        ip = pg16(r, page, 0x20);
        switch (a & 0x000F) {
        case 0xF: // 0B95 END: DEC $20 / $7E:0000 = 0001
            pgw16(r, page, 0x20, ip - 1);
            wr(r, 0x0000, 0x0001);
            return 0;
        case 0xE:
            pgw16(r, page, 0x20, rd(r, ip));
            continue; // 0B9F JUMP
        case 0xD:
            pgw16(r, page, 0x20, rd(r, ip));
            return 0; // 0BA6 JUMP and yield
        case 0xC:
            return 0; // 0BAA yield
        case 0xA:
            taskAdd(r, rd(r, ip));
            pgw16(r, page, 0x20, ip + 2);
            continue; // 0BAB -> C3/0CE2
        case 0x9:
            taskDel(r, rd(r, ip));
            pgw16(r, page, 0x20, ip + 2);
            continue; // 0BBC -> C3/0CB8
        case 0x8:
            vblAdd(r, rd(r, ip));
            pgw16(r, page, 0x20, ip + 2);
            continue; // 0BC4 -> C3/0CF8
        case 0x7: {   // 0BCC -> C3/0CCD: the hook out of $0940
            unsigned x = rd(r, ip);
            for (unsigned i = 0; i < 0x1000; i += 2) {
                if (rd(r, 0x0940 + i) == x) {
                    wr(r, 0x0940 + i, 0);
                    break;
                }
            }
            pgw16(r, page, 0x20, ip + 2);
            continue;
        }
        case 0x6: // 0BD4 the sound command
            wr(r, 0x1E00, rd(r, ip));
            wr(r, 0x1E02, rd(r, ip + 2));
            pgw16(r, page, 0x20, ip + 4);
            if (!w[0x0388] && io && io->post) {
                io->post(io->ctx); // 0BE4 LDA $0388 / BNE / JSL C7/0004
            }
            continue;
        case 0x1: // 0C19 a byte into bank 0 (the low-RAM mirror)
            w[rd(r, ip) & 0x1FFF] = w[(ip + 2) & 0xFFFF];
            pgw16(r, page, 0x20, ip + 3);
            continue;
        case 0x2: // 0C41 a word into bank 0
            wr(r, rd(r, ip) & 0x1FFF, rd(r, ip + 2));
            pgw16(r, page, 0x20, ip + 4);
            continue;
        case 0x3: // 0C7C GOSUB: $30 = IP + 2, then JUMP
            pgw16(r, page, 0x30, ip + 2);
            pgw16(r, page, 0x20, rd(r, ip));
            continue;
        case 0x4:
            pgw16(r, page, 0x20, pg16(r, page, 0x30));
            continue; // 0C85 RETURN
        case 0x5: {   // 0C2A WAIT FOR THE SONG: port 2's low nibble
            if (!io || !io->port) {
                pgw16(r, page, 0x20, ip - 1);
                return 0;
            } //   (no sound processor: the marker never comes)
            uint8_t v = (uint8_t)(io->port(io->ctx, 2) &
                                  0x0F); // 0C2C LDA $2142 (read until stable) / AND #0F
            if ((int8_t)(uint8_t)(v - w[ip & 0xFFFF]) >=
                0) { // 0C38 CMP ($20) / BPL -> 0C28 -> 0BB5
                pgw16(r, page, 0x20, ip + 1);
                continue;
            }
            pgw16(r, page, 0x20, ip - 1);
            return 0; // 0C3E DEC $20 / RTS: again next frame
        }
        case 0xB: // 0C5F a byte into the PPU: $21[ip+1] = [ip]
            if (io && io->ppu) {
                io->ppu(io->ctx, w[(ip + 1) & 0xFFFF], w[ip & 0xFFFF]);
            }
            pgw16(r, page, 0x20, ip + 2);
            continue;
        case 0x0: { // 0C51 CALL: $7E:00F0 = the target, JSL $7E:37F3
            unsigned tgt = rd(r, ip);
            wr(r, 0x00F0, tgt);
            if (!call || call(w, page, tgt, io) < 0) {
                CtSeqFault(io, tgt, CT_SEQ_FAULT_CALL);
                return -1;
            }
            pgw16(r, page, 0x20, pg16(r, page, 0x20) + 2); // 0BB1 INC $20 / 0BB5 INC $20
            continue;
        }
        default:
            CtSeqFault(io, ip - 1, CT_SEQ_FAULT_SCRIPT);
            pgw16(r, page, 0x20, ip - 1);
            return -1;
        }
    }
    CtSeqFault(io, pg16(r, page, 0x20), CT_SEQ_FAULT_BUDGET);
    return -1;
}

static void seqDriverReset(R *r, const CtRaceIo *io)
{
    static const uint8_t cmd[5][3] = {{0x85, 0x00, 0x00},
                                      {0x89, 0x00, 0x00},
                                      {0xF2, 0x00, 0x00},
                                      {0xF2, 0x01, 0x00},
                                      {0x81, 0x00, 0xFF}};
    if (r->w[0x0384] & 0x20) {
        return; // 3177 LDA $0384 / BIT #20 / BNE -> RTS
    }
    for (int k = 0; k < 5; k++) {
        if (k == 0) {
            r->w[0x1E02] = 0;
            r->w[0x1E03] = 0;
        } // STZ $1E02 (16-bit)
        r->w[0x1E00] = cmd[k][0];
        if (k == 0 || k == 3 || k == 4) {
            r->w[0x1E01] = cmd[k][1];
        }
        if (k == 4) {
            r->w[0x1E02] = cmd[k][2];
        }
        if (io && io->post) {
            io->post(io->ctx);
        }
        r->w[0x1E00] = cmd[k][0]; // $377E never clears the mailbox (title_intro.c)
    }
}

int CtSeqStageBegin(uint8_t *w, uint8_t operand, const CtRaceIo *io)
{
    R rr = {w, 0, io}, *r = &rr;
    // C3:0014 -- the vectors ($0500-$0507: JML $C3:0548 / $C3:0529), the operand into $0384, the
    // overlay
    w[0x0500] = 0x5C;
    w[0x0501] = 0x48;
    w[0x0502] = 0x05;
    w[0x0503] = 0xC3;
    w[0x0504] = 0x5C;
    w[0x0505] = 0x29;
    w[0x0506] = 0x05;
    w[0x0507] = 0xC3;
    w[0x0384] = operand;
    if (seqOverlay(w, io) < 0) {
        return -1;
    }
    // $7E:3063 -- the common init's WRAM: the shadows, then $0000-$00FF and $0900-$1DFF cleared (a
    // DMA out of MPYL = 0)
    w[0x038E] = 4;
    w[0x038F] = 4;
    static const uint16_t z[] = {0x0380, 0x0381, 0x0390, 0x0392, 0x0394, 0x0391, 0x0393,
                                 0x0395, 0x0396, 0x0388, 0x038D, 0x038C, 0x0366};
    for (unsigned k = 0; k < sizeof z / sizeof z[0]; k++) {
        w[z[k]] = 0;
    }
    memset(w + 0x0000, 0, 0x100);
    if (!(operand & 0x80)) {
        memset(w + 0x0900, 0, 0x1500);
    } else {
        memset(w + 0x0920, 0, 0x14E0);
    }
    if (!(operand & 0x20)) {
        w[0x038A] = 0;
        seqDriverReset(r, io);
    } // 30E9 BIT #20 / BNE / STZ $038A / JSR $3177
    memset(w + 0x0700, 0xE0, 0x200); // JSR $3843: the OAM shadow, every sprite off screen
    wr(r, 0x13, 0x0900);             // 30F9 LDX #0900 / STX $13
    if (CtSeqVisual(io, w, CT_SEQ_VISUAL_SETUP, 0x3102, 0) < 0) {
        return -1;
    }
    return 0;
}

int CtSeqStageNmi(uint8_t *w, uint16_t joy, const CtRaceIo *io, CtSeqTaskFn run)
{
    return CtSeqStageNmiHooks(w, joy, io, NULL, run);
}

int CtSeqStageNmiHooks(uint8_t *w, uint16_t joy, const CtRaceIo *io, CtSeqTaskFn hook,
                       CtSeqTaskFn run)
{
    R rr = {w, 0, io}, *r = &rr;
    if (hook && !rd(r, 0x0392)) {                // 08F2 LDA $0392 / BNE / JSL $7E:39BE
        for (unsigned x = 0; x < 0x10; x += 2) { // 39C0 .. 39D8 CPX #0010
            unsigned h = rd(r, 0x0940 + x);
            if (!h) {
                continue;
            }
            unsigned k = hook(w, x, h, io);
            if (CtSeqFailed(io)) {
                return -1;
            }
            if (k != h) {
                wr(r, 0x0940 + x, k); // 39E3 STZ / 39F0 STA $0940,X
            }
        }
    }

    /* C3:08FD writes the display shadows after the live hook list, before
       tasks can change brightness/palettes for the following source frame. */
    if (CtSeqVisual(io, w, CT_SEQ_VISUAL_COMMIT, 0x08FD, 0) < 0) {
        return -1;
    }
    wr(r, 0x08, rd(r, 0x08) + 1);          // 090F INC $08
    memmove(w + 0x0950, w + 0x0920, 0x20); // 0911 MVN $0920 -> $0950, 32 bytes
    wr(r, 0x02, joy);                      // 0A99 LDA $4218 / STA $02
    if (joy == 0x3030 && !w[0x0396]) {
        return 2; // 0A9E the soft reset (JML $00FF00)
    }
    if (rd(r, 0x0390)) { // 0ABB the pause
        if (w[0x03] & 0x10) {
            if (!rd(r, 0x0394)) {
                wr(r, 0x0394, rd(r, 0x0394) + 1);
                unsigned p = (rd(r, 0x0392) + 1) & 1;
                wr(r, 0x0392, p);
                if (p) {
                    wr(r, 0x1E00, 0x00F2);
                } // 0ADB `F2` -- JSL $377A
                else {
                    wr(r, 0x1E00, 0x4418);
                    wr(r, 0x1E02, 0x0080);
                } // 0AE7 `18 44 80 00`
                if (io && io->post) {
                    io->post(io->ctx);
                }
            }
        } else {
            wr(r, 0x0394, 0);
        }
    }

    /* C3:0927 applies the paused half-brightness after this frame's pad edge;
       a Start press can enter or leave pause during the same source NMI. */
    if (rd(r, 0x0392) && CtSeqVisual(io, w, CT_SEQ_VISUAL_COMMIT, 0x0927, 0) < 0) {
        return -1;
    }
    if (!rd(r, 0x0392)) { // 0922 LDA $0392 / BEQ -> JSL $7E:398A
        for (unsigned x = 0; x < 0x20; x += 2) {
            unsigned t = rd(r, 0x0950 + x);
            if (!t || !run) {
                continue;
            }
            unsigned k = run(w, x, t, io);
            if (CtSeqFailed(io)) {
                return -1;
            }
            if (k != t) {
                wr(r, 0x0920 + x, k);
            }
        }
    }
    return rd(r, 0x0000) ? 1 : 0;
}

int CtSeqStageSong(uint8_t *w, const CtRaceIo *io)
{
    if (w[0x0388]) {
        return 0; // 09A6 LDA $0388 / BNE
    }
    if (w[0x0384] & 0x20) {
        return 0; // 09AB LDA $0384 / BIT #20 / BNE
    }
    if (w[0x038A] == w[0x0389]) {
        return 0; // 09B2 LDA $038A / CMP $0389 / BEQ
    }
    w[0x0389] = w[0x038A]; // 09BA STA $0389
    w[0x0388]++;           // 09BD INC $0388
    w[0x1E00] = 0x10;
    w[0x1E01] = w[0x038A];
    w[0x1E02] = 0xFF;
    w[0x1E03] = 0xFF; // 09C0 .. 09CE
    int n = 0;
    if (io && io->post) {
        io->post(io->ctx);
        if (io->postFrames) {
            n = io->postFrames(io->ctx);
        }
    } // 09D1 JSL C7/0004
    if (n <= 0) {
        w[0x0388] = 0;
        return 0;
    } // 09D5 STZ $0388
    return n; //   (after the frames the upload holds)
}

int CtSeqStageSongTick(uint8_t *w, const CtRaceIo *io, int hold)
{
    if (hold > 0) { // the post's JSL still in the driver's handshake
        if (--hold == 0) {
            w[0x0388] = 0; // 09D5 STZ $0388, once it returns
        }
        return hold;
    }
    return CtSeqStageSong(w, io);
}

void CtSeqStageEnd(uint8_t *w, const CtRaceIo *io)
{
    R rr = {w, 0, io};
    seqDriverReset(&rr, io);
}

unsigned CtSeqTaskFade(uint8_t *w, unsigned slot, unsigned task, const CtRaceIo *io)
{
    (void)slot;
    (void)io;
    if (--w[0x038F]) {
        return task; // DEC $038F / BNE -> RTS
    }
    w[0x038F] = w[0x038E]; // LDA $038E / STA $038F
    switch (task) {
    case 0x347A:
        return ++w[0x038D] == 0x0F ? 0 : task; // 3487 INC $038D / CMP #0F / BEQ -> JMP $39A7
    case 0x3495:
        return --w[0x038D] == 0 ? 0 : task; // 34A2 DEC $038D / BEQ -> JMP $39A7
    case 0x34E3:
        if (--w[0x038D]) {
            return task; // 34F0 DEC $038D / BEQ
        }
        w[0x0000]++;
        return 0; // 34F6 INC $00 / JMP $39A7: the END
    default:
        return task;
    }
}

unsigned CtSeqSine(const CtRaceIo *io, unsigned a)
{
    unsigned x = a & 0x03FF;
    unsigned v = io ? CtSeqRomByte(io, 0xF900 + x) : 0;
    return x >= 0x0200 ? v : ((v ^ 0xFFFF) + 1) & 0xFFFF;
}

void CtSeqMul31BF(uint8_t *w, unsigned d)
{
    R rr = {w, 0, NULL}, *r = &rr;
    unsigned f0 = rd(r, d + 0xF0), f2 = rd(r, d + 0xF2);
    unsigned a0 = f0 & 0xFF, a1 = f0 >> 8, b0 = f2 & 0xFF, b1 = f2 >> 8;
    unsigned p1 = b0 * a0, p2 = b0 * a1, p3 = b1 * a0, p4 = b1 * a1;
    wr(r, d + 0xF6, 0);   // 31D5 STZ $F6 (16-bit: $F6, $F7)
    wr(r, d + 0xF4, p1);  // 31DD STA $F4
    unsigned s = p2 + p3; // 31EE CLC / ADC $4216
    unsigned c = s > 0xFFFF;
    s &= 0xFFFF;
    {
        unsigned wd = rd(r, d + 0xF7);
        unsigned nc = (wd >> 15) & 1; // 31F2 ROL $F7 (16-bit: $F7, $F8)
        wr(r, d + 0xF7, ((wd << 1) | c) & 0xFFFF);
        c = nc;
    }
    s = s + rd(r, d + 0xF5) + c;
    c = s > 0xFFFF;
    s &= 0xFFFF;        // 31F7 ADC $F5
    wr(r, d + 0xF5, s); // 31F9 STA $F5
    s = p4 + rd(r, d + 0xF6) + c;
    s &= 0xFFFF;        // 31FB LDA $4216 / ADC $F6
    wr(r, d + 0xF6, s); // 3200 STA $F6
}

void CtSeqCurtain01E4(uint8_t *w, unsigned x, const CtRaceIo *io)
{
    uint8_t *d = w + 0x0300;
    if (!d[0x50]) {
        d[0x51] = 0;
        d[0x50] = 0;
        return;
    } // 01F2 LDA $50 / BEQ -> 023B
    uint8_t a, b = 0;
    if (d[0x51]) {
        a = d[0x51]; // 01F6 LDA $51 / BNE -> 0234
    } else {
        d[0xF0] = (d[0x50] == 1) ? 0x00 : 0xFF;      // 01FA STZ $F0 / CMP #01 / LDA #FF / STA $F0
        unsigned bank = (d[0x54] & 1) ? 0x10000 : 0; // 0211 LDA $54 / LSR A / BCC: $7F or $7E
        unsigned s = (unsigned)(d[0x52] | (d[0x53] << 8)) +
                     0x01C0; // 0206 REP #21 / LDA $52 / ADC #01C0 / TAX
        for (unsigned i = 0; i <= 0xDF; i++) {
            CtSeqWrite8(w, bank | ((s + i) & 0xFFFF), d[0xF0],
                        io); // STA long (16-bit) / MVN, A = DE
        }
        x = (s + 0xDF) & 0xFFFF; //   X past the MVN's last source byte
        a = 0x00;
        b = 0x03; // 0233 TDC (D = $0300)
    }
    a++;
    d[0x51] = a;       // 0234 INC A / STA $51
    int c = a >= 0x20; // 0237 CMP #20 / BMI
    if (!((uint8_t)(a - 0x20) & 0x80)) {
        d[0x51] = 0;
        d[0x50] = 0;
        return;
    } // 023B STZ $51 / STZ $50
    d[0x57] = 0xC0;
    d[0x56] = 0xFE; // 0242-0248

    d[0x55] = io && io->seed ? io->seed(io->ctx, w, 0xFE, &c, x)
                             : CtSeqRng02DD8(w, 0xFE, &c, x); // 024A JSL C3/02DD / STA $55
    unsigned base = (unsigned)(d[0x52] | (d[0x53] << 8));
    x = (base + 0x01C0) & 0xFFFF;        // 0252 LDA $52 / CLC / ADC #01C0 / TAX
    unsigned f4 = (x + 0x00E0) & 0xFFFF; // 0259 CLC / ADC #00E0 / STA $F4
    d[0xF4] = (uint8_t)f4;
    d[0xF5] = (uint8_t)(f4 >> 8);
    unsigned wm = (d[0x51] & 1) ? base
                                : (base + 0x00E0) &
                                      0xFFFF;    // 025F LDA $51 / LSR A / LDA $52 / BCS / ADC #00E0
    unsigned wb = (unsigned)(d[0x54] & 1) << 16; // 026E STA $2183 (bank $7E / $7F)
    wm |= wb;
    if ((d[0x54] & 0xFE) != 0x7E) {
        CtSeqFault(io, 0x354, CT_SEQ_FAULT_MEMORY);
        return;
    }
    unsigned db = wb;         // 0273 PHA / PLB: the walk's data bank is $54
    b = 0x00;                 // 0275 TDC / XBA: A = 03, B = 00
    unsigned y = 1;           // 0277 LDY #0001
    int close = d[0x50] == 2; // 027A LDA $50 / CMP #02 / BEQ
    c = d[0x50] >= 2;
#define FE(i) CtSeqRomByte(io, 0xFE00 + (unsigned)(i))
    for (;;) {
        y = (y - 1) & 0xFFFF; // 0280 / 02AE DEY / BNE
        if (!y) {
            uint8_t v = FE(d[0x55]);
            d[0x55] = v; // LDA [$55] / STA $55
            unsigned t = (unsigned)(v & 0x1F) + 3 + (unsigned)c;
            c = t > 0xFF;
            y = ((unsigned)b << 8) | (t & 0xFF); // AND #1F / ADC #03 / TAY
            v = FE(d[0x55]);
            d[0x55] = v;
            t = (unsigned)(v & 0x03) + 8 + (unsigned)c;
            c = t > 0xFF;
            d[0xF2] = (uint8_t)t; // AND #03 / ADC #08 / STA $F2
        }
        uint8_t m = CtSeqRead8(w, db | x, io), r;
        if (!close) {
            unsigned t = (unsigned)m + d[0xF2] + (unsigned)c;
            c = t > 0xFF;
            r = (uint8_t)t; // 0296 LDA $0000,X / ADC $F2
            if (c) {
                r = 0xFF; //   BCC / LDA #FF
            }
        } else {
            int t = (int)m - (int)d[0xF2] - (1 - c);
            c = t >= 0;
            r = (uint8_t)t; // 02C4 LDA $0000,X / SBC $F2
            if ((r & 0x80) && !c) {
                r = 0x00;
                b = 0x03;
            } //   BPL / BCS / TDC
        }
        CtSeqWrite8(w, wm, r, io);
        wm = (wm + 1) & 0x1FFFF;       // STA $002180
        CtSeqWrite8(w, db | x, r, io); // STA $0000,X
        x = (x + 1) & 0xFFFF;          // INX / CPX $F4 / BNE
        c = x >= f4;
        if (x == f4) {
            break;
        }
    }
#undef FE
}

unsigned CtSeqTaskAbort(uint8_t *w, unsigned task, const CtRaceIo *io)
{
    if (task == 0x4283) {
        if (--w[0x0399]) {
            return task; // 4283 DEC $0399 / BNE -- 8-bit
        }
        w[0x0000]++;
        return task; // 4288 INC $00 (the task stays: the END tears down)
    }
    if (!(w[0x02] | w[0x03])) {
        return task; // 424F LDX $02 / BEQ (X 16-bit)
    }
    if (w[0x0350]) {
        return task; // 4253 LDA $0350 / BNE
    }
    w[0x0350] = w[0x4259]; // 4258 LDA #imm / STA $0350
    if (!w[0x0388]) {      // 425D LDA $0388 / BNE
        w[0x1E01] = 0xBA;
        w[0x1E02] = 0x80;
        w[0x1E00] = 0x18; // 4262 LDX #80BA / STX $1E01 / LDA #18 / STA $1E00
        if (io && io->sfx) {
            io->sfx(io->ctx, 0x18, 0xBA, 0x80); // 426D JSR $377E (the ports, as the bump's)
        }
    }
    w[0x0399] = 0x20;
    w[0x039A] = 0x00;               // 4270 LDX #0020 / STX $0399
    CtSeqWrite8(w, 0x10062, 0, io); // 4276 LDA #00 / STA $7F0062
    return 0x4283;                  // 427C LDX #4283 / JMP $39B1
}
