/* The overworld program's opcodes and native routines. Part of world_ambient.c. */

/* Op 4E's bank C6 routines that only move bytes between the world and the
   field's persistent state; their results steer later script branches.
   $7F:01F0-01FF are published from their $1BA7 mirror, so the clear is
   made there. Returns 0 for any other routine. */
static int story_native(unsigned address)
{
    uint8_t *global = A->vehicle_global;
    switch (address) {
    case 0xE237: /* LDA $1BA9 / AND #$3C / LSR / LSR / STA $00 */
        wr(0x0000, (rd(OW_STORY_FLAGS + 2) & 0x3C) >> 2);
        return 1;
    case 0xEE38: /* $7F:01F5 bit 0 cleared */
        wr(OW_STORY_FLAGS + 5, rd(OW_STORY_FLAGS + 5) & 0xFE);
        return 1;
    }
    if (!global) {
        return 0;
    }
    switch (address) {
    case 0xE2AF: /* STZ $7F:0062, the attract demo's step */
        global[STORY_ATTRACT_STEP] = 0;
        return 1;
    case 0xE63D: /* $7F:01ED = 1: the era's song stays */
    case 0xE644: /* $7F:01ED = 0 */
        global[STORY_SONG_HELD] = address == 0xE63D;
        A->song_lock = global[STORY_SONG_HELD];
        return 1;
    case 0xEE31: /* LDA $00 / STA $7F:00CD: the first time gauge's answer
                    (1 travel, 2 cancel) for the hangar's program */
        global[STORY_HANGAR_ANSWER] = (uint8_t)rd(0x0000);
        return 1;
    }
    return 0;
}

/* Which packet $7F:8C00 holds for palette_word. */
enum { PALETTE_BUFFER_ERA, PALETTE_BUFFER_RECORDING, PALETTE_BUFFER_WRECK };

#include "world_effects.inc"
/* Op 34 targets, entered with an 8-bit accumulator. */
static int vehicle_native(unsigned address);

static void native(unsigned address)
{
    unsigned v;
    if (vehicle_native(address)) {
        return;
    }
    switch (address) {
    case 0x754D: /* an ambient bird below the view, C2:754D */
        v = random_byte() & 0x7F;
        obw16(0x14, ((rd16(OW_BG2_COLUMN) << 3) + v + 0x40) & 0xFFFF);
        obw16(0x18, ((rd16(OW_BG2_ROW) + 0x20) << 3) & 0xFFFF);
        break;
    case 0x7575: /* the opening's flock, from column $2F */
        v = random_byte();
        obw16(0x14, 0x2F * 8 + v);
        obw16(0x18, ((rd16(OW_BG2_ROW) + 0x20) << 3) & 0xFFFF);
        break;
    case 0x7598: { /* C6:F640: one of sixteen bird velocities */
        const uint8_t *t = ct_world_bird_velocity + (random_byte() & 15) * 8;
        obw16(0x1A, t[0] | t[1] << 8);
        obw16(0x1C, t[2] | t[3] << 8);
        obw16(0x1E, t[4] | t[5] << 8);
        obw16(0x20, t[6] | t[7] << 8);
        break;
    }
    case 0x78A1: { /* $00 = 1 while within the view's margin */
        int dx = (int)(int16_t)(ob16(0x14) - rd16(OW_BG2_SCROLL_X) + 16),
            dy = (int)(int16_t)(ob16(0x18) - rd16(OW_BG2_SCROLL_Y) + 16);
        if (dx < 0) {
            dx += 0x600;
        }
        if (dy < 0) {
            dy += 0x400;
        }
        wr(OW_SCRATCH, dx < 0x120 && dy < 0x110);
        break;
    }
    case 0x79E0: /* C2:79E0: x += a random byte times $30, rounded (1999's falling fire) */
        v = random_byte() * 0x30u;
        obw16(0x14, (ob16(0x14) + (v >> 8) + ((v >> 7) & 1)) & 0xFFFF);
        break;
    case 0x786F: /* party backup */
        wr(OW_PARTY_BACKUP, A->party[0]);
        wr(OW_PARTY_BACKUP + 1, A->party[1]);
        wr(OW_PARTY_BACKUP + 2, A->party[2]);
        break;
    case 0x7A56: /* C2:7A56: install the original two BG horizontal HDMA lists. */
        A->shake_mode = 1;
        A->shake_phase = 0;
        A->shake_phase2 = 224;
        wr(OW_HDMA_ENABLE, rd(OW_HDMA_ENABLE) | 6);
        break;
    case 0x7ADA: /* C2:7ADA: begin the ROM-byte distortion table. */
        A->shake_mode = 2;
        A->shake_phase = 0;
        A->shake_phase2 = 224;
        break;
    case 0x7AEB:
        A->shake_mode = 1;
        break;   /* C2:7AEB: the all-zero table. */
    case 0x7AAF: /* C2:7AAF:64-byte phase advance, wrapping at448 bytes. */
        A->shake_phase = (uint16_t)(A->shake_phase + 64 < 448 ? A->shake_phase + 64 : 0);
        A->shake_phase2 = (uint16_t)(A->shake_phase2 + 64 < 448 ? A->shake_phase2 + 64 : 0);
        break;
    case 0x7AFC:
        if (rd16(OW_SCRATCH + 0x08) == 0x66) {
            A->data_buffer = BUFFER_RECORDING_TILES;
        } else if (!effect_native(0xC20000 | address)) {
            ++A->skipped;
        }
        break;
    case 0x7B20:
        if (rd16(OW_SCRATCH + 0x08) == 6) {
            A->data_buffer = BUFFER_RECORDING_MAP;
        } else if (!effect_native(0xC20000 | address)) {
            ++A->skipped;
        }
        break;
    default: /* music, map and story routines are left out */
        if (!effect_native(0xC20000 | address)) {
            ++A->skipped;
        }
        break;
    }
}

/* One script opcode; the C2:0F91 handler's return value (0 yields). */
static int op(void)
{
    unsigned o = sb(0), v, i;
    int t;
    switch (o) {
    case 0x00: /* C2:1037 */
        obw16(0x05, 0);
        obw16(0x0B, 0);
        obw16(0x0D, 0);
        obw16(0x0E, 0);
        for (i = 0x10; i < 0x40; i++) {
            obw(i, 0);
        }
        return 1;
    case 0x01:
        obw(0x0F, (ob(0x0F) & 0xF1) | sb(1));
        return 2;
    case 0x02:
        obw(0x0F, (ob(0x0F) & 0x4F) | sb(1));
        return 2;
    case 0x03: /* C2:1CF5: the recording's fixed resource DMA requests. */
        if (sw(1) == 0x9000 && sb(3) == 0x7F && A->data_buffer == BUFFER_RECORDING_TILES &&
            sw(4) == 0x7000) {
            /* Characters are invisible until the later BG3-map handoff. */
        } else if (sw(1) == 0x9000 && sb(3) == 0x7F && A->data_buffer == BUFFER_RECORDING_MAP &&
                   sw(4) == 0x7800) {
            A->cloud_mode = WORLD_CLOUDS_RECORDING;
            ++A->cloud_serial;
        } else if (sw(1) == 0x9000 && sb(3) == 0x7F && A->data_buffer == BUFFER_RECORDING_OBJECTS &&
                   sw(4) == 0) {
            A->obj_mode = WORLD_OBJ_RECORDING;
            ++A->obj_serial;
        } else if (!(sw(1) == 0x9000 && sb(3) == 0x7F && effect_upload(sw(4)))) {
            ++A->skipped;
        }
        return 10;
    case 0x04: /* palette loader C2:1DD4 with its source and row */
        obw16(0x35, sw(1));
        obw(0x37, sb(3));
        obw(0x32, sb(4));
        obw(0x33, 0);
        obw(0x34, sb(5));
        (void)spawn(CLASS_PALETTE, 0);
        return 6;
    case 0x05: /* C2:1100: leave for a location */
        A->exit_scene = (uint16_t)(sw(1) & 0x1FF);
        A->exit_flags = (uint8_t)(sb(2) >> 1);
        A->exit_x = (uint8_t)sb(3);
        A->exit_y = (uint8_t)sb(4);
        A->exit_pending = 1;
        wr(OW_SCREEN_MODE, 2);
        return 5;
    case 0x06:
    case 0x41:
        return 0;
    case 0x07: { /* C2:116B: source byte address, including its aliased bases. */
        static const uint16_t bases[6] = {0x4000, 0x5800, 0x7000, 0x6000, 0x6800, 0x7000};
        unsigned layer = sb(1);
        if (layer >= 1 && layer <= 6) {
            wr((bases[layer - 1] + sb(2) + sb(3) * 96) & 0xFFFF, sb(4));
        } else {
            ++A->skipped;
        }
        return 5;
    }
    case 0x08:
        v = sw(1);
        i = sb(3);
        if (i == 7) {
            wr16(OW_GUEST_SCRIPT, v);
        } else if (i == A->party[0]) {
            wr16(OW_MEMBER_SCRIPT, v);
        } else if (i == A->party[1]) {
            wr16(OW_MEMBER_SCRIPT + 2, v);
        } else if (i == A->party[2]) {
            wr16(OW_MEMBER_SCRIPT + 4, v);
        }
        return 4;
    case 0x09:
        spawn_script(sw(1), sb(3), 0);
        return 4;
    case 0x0A:
        obw(sb(1), 0);
        return 2;
    case 0x0B:
        obw(sb(1), ob(sb(1)) + 1);
        return 2;
    case 0x0C:
        obw(sb(1), ob(sb(1)) - 1);
        return 2;
    case 0x0D:
        obw(sb(1), sb(2));
        return 3;
    case 0x0E:
        obw(sb(1), ob(sb(1)) | sb(2));
        return 3;
    case 0x0F:
        obw(sb(1), ob(sb(1)) & ~sb(2));
        return 3;
    case 0x10:
        wr(sw(1), 0);
        return 3;
    case 0x11:
        wr(sw(1), rd(sw(1)) + 1);
        return 3;
    case 0x12:
        wr(sw(1), rd(sw(1)) - 1);
        return 3;
    case 0x13:
        wr(sw(1), sb(3));
        return 4;
    case 0x14:
        wr(sw(1), rd(sw(1)) | sb(3));
        /* $4C bit 1 sends the CGRAM staging; scripts write only colours 0-3. */
        if (sw(1) == OW_VRAM_REQUESTS && (sb(3) & 2)) {
            ++A->effects.sky_serial;
        }
        return 4;
    case 0x15:
        wr(sw(1), rd(sw(1)) & ~sb(3));
        return 4;
    case 0x16:
        wr(sw(2), ob(sb(1)));
        return 4;
    case 0x17:
        obw(sb(1), rd(sw(2)));
        return 4;
    case 0x18:
        obw(sb(1), ob(sb(2)));
        return 3;
    case 0x19:
        wr(sw(1), rd(sw(3)));
        return 5;
    case 0x1A:
        pc = sw(1);
        return 1;
    case 0x1B:
        obw(sb(1), ob(sb(1)) - 1);
        return ob(sb(1)) ? branch(2) : 3;
    case 0x1C:
        return ob(sb(1)) ? 3 : branch(2);
    case 0x1D:
        return ob(sb(1)) ? branch(2) : 3;
    case 0x1E:
        return ob(sb(1)) != sb(2) ? branch(3) : 4;
    case 0x1F:
        return ob(sb(1)) == sb(2) ? branch(3) : 4;
    case 0x20:
        return (ob(sb(1)) & sb(2)) ? branch(3) : 4;
    case 0x21:
        return (ob(sb(1)) & sb(2)) ? 4 : branch(3);
    case 0x22:
        return rd(sw(1)) ? 4 : branch(3);
    case 0x23:
        return rd(sw(1)) ? branch(3) : 4;
    case 0x24:
        return rd(sw(1)) != sb(3) ? branch(4) : 5;
    case 0x25:
        return rd(sw(1)) == sb(3) ? branch(4) : 5;
    case 0x26:
        return (rd(sw(1)) & sb(3)) ? branch(4) : 5;
    case 0x27:
        return (rd(sw(1)) & sb(3)) ? 5 : branch(4);
    case 0x4C:
        return rd(sw(1)) < sb(3) ? branch(4) : 5;
    case 0x4D:
        return rd(sw(1)) >= sb(3) ? branch(4) : 5;
    case 0x28:
        (void)spawn(CLASS_FADE_OUT, 0);
        return 2;
    case 0x29:
        (void)spawn(CLASS_FADE_IN, 0);
        return 2;
    case 0x2A:
    case 0x2B:
        (void)spawn(o == 0x2A ? CLASS_MOSAIC_UP : CLASS_MOSAIC_DOWN, 0);
        return 3;
    case 0x2C:
        obw16(0x14, sw(1));
        obw16(0x12, 0);
        obw16(0x18, sw(3));
        obw16(0x16, 0);
        return 5;
    case 0x2D:
        return 2;
    case 0x2E:
        obw16(0x1A, sw(1));
        obw16(0x1C, sw(3));
        return 5;
    case 0x2F:
        obw16(0x1E, sw(1));
        obw16(0x20, sw(3));
        return 5;
    case 0x30: /* C2:1CDA */
        anim_install(sb(1));
        return 2;
    case 0x31:
        if (!counter(sb(1), 0)) {
            return 2;
        }
        move();
        animate();
        return 0;
    case 0x32:
    case 0x51: { /* C2:164B: pan the camera */
        int pan = o == 0x32, d;
        if (!counter(sb(pan ? 1 : 2), 1)) {
            return pan ? 2 : 3;
        }
        pan_reset(0x12);
        pan_reset(0x16);
        obw32(0x12, ob32(0x12) + ob32(0x1A));
        obw32(0x16, ob32(0x16) + ob32(0x1E));
        if ((d = pan_step(0x12)) != 0) {
            if (pan) {
                scroll_layer(1, 0, d);
                scroll_layer(2, 0, d);
                if (!bg3_locked()) {
                    wr16(OW_BG3_SCROLL_X, rd16(OW_BG3_SCROLL_X) + (unsigned)d);
                }
            } else if ((sb(1) & 3) >= 1 && (sb(1) & 3) <= 2) {
                scroll_layer(sb(1) & 3, 0, d);
            } else {
                ++A->skipped;
            }
        }
        if ((d = pan_step(0x16)) != 0) {
            if (pan) {
                scroll_layer(1, 1, d);
                scroll_layer(2, 1, d);
                if (!bg3_locked()) {
                    wr16(OW_BG3_SCROLL_Y, rd16(OW_BG3_SCROLL_Y) + (unsigned)d);
                }
            } else if ((sb(1) & 3) >= 1 && (sb(1) & 3) <= 2) {
                scroll_layer(sb(1) & 3, 1, d);
            } else {
                ++A->skipped;
            }
        }
        return 0;
    }
    case 0x33: /* VRAM DMA queue */
        if (A->effects.dither) {
            ++A->obj_serial;
        } else {
            ++A->skipped;
        }
        return 8;
    case 0x34:
        native(sw(1));
        return 3;
    case 0x35:
        if (known_class(sw(1))) {
            (void)spawn(sw(1), 0);
        } else {
            ++A->skipped;
        }
        return 3;
    case 0x42:
        if (known_class(sw(1))) {
            (void)spawn(sw(1), 1);
        } else {
            ++A->skipped;
        }
        return 3;
    case 0x36:
        obw16(0x05, pc + 3);
        pc = sw(1) - 1;
        return 1;
    case 0x37:
        pc = ob16(0x05) - 1;
        return 1;
    case 0x38:
        return counter(sb(1), 0) ? 0 : 2;
    case 0x39:
        if (!counter(sb(1), 0)) {
            return 2;
        }
        animate();
        return 0;
    case 0x3A:
        return sw(1) < ob16(0x03) ? 0 : 3;
    case 0x3B:
    case 0x3C: /* C2:18C7: sound effect */
        audio(o == 0x3B ? 0x18 : 0x19, sb(1), sb(2), 0);
        return 3;
    case 0x3D:
    case 0x4A: /* C2:18F1: 3D only while $7F:01ED is clear */
        if (o == 0x3D && A->song_lock) {
            return 2;
        }
        audio(0x10, sb(1), 0xFF, 0xFF);
        wr(OW_SONG, sb(1));
        return 2;
    case 0x4B:
        audio(sb(1), sb(2), sb(3), sb(4));
        return 5;
    case 0x3E: /* C2:1947 ->09C5: rebuild from the original tile origins. */
        v = sb(1) & 3;
        if (v) {
            i = (v - 1) * 2;
            wr16(OW_BG1_SCROLL_X + i, rd16(OW_BG1_COLUMN + i) * 8);
            wr16(OW_BG1_SCROLL_Y + i, rd16(OW_BG1_ROW + i) * 8);
        }
        return 2; /* Native streaming supplies the corresponding map cells. */
    case 0x3F:
    case 0x40: { /* C2:1959: walk to an X (or Y) target */
        unsigned p = o == 0x3F ? 0x14 : 0x18, vel = o == 0x3F ? 0x1A : 0x1E;
        if (!ob(0x32)) {
            obw(0x32, 1);
            obw16(0x34, sw(1));
            t = sw(1) < ob16(p);
            if (t != !!(ob16(vel + 2) & 0x8000)) {
                obw32(vel, (uint32_t)-(int32_t)ob32(vel));
            }
            anim_install(sb(t ? 3 : 4));
        }
        if (ob16(p) == ob16(0x34)) {
            return 5;
        }
        obw32(p - 2, ob32(p - 2) + ob32(vel));
        wrap();
        animate();
        return 0;
    }
    case 0x43:
        spawn_script(sw(1), sb(3), 1);
        return 4;
    case 0x44:
    case 0x45: { /* C2:1A52/1AAC: mutate the first record byte. */
        static const uint16_t base[3] = {0x7E00, 0x8300, 0x8180};
        static const uint8_t stride[3] = {7, 3, 3};
        unsigned kind = sb(1), address;
        if (kind >= 3) {
            ++A->skipped;
            return 3;
        }
        address = base[kind] + sb(2) * stride[kind];
        wr16(OW_SCRATCH, sb(2));
        wr16(OW_SCRATCH + 0x10, address);
        wr(OW_SCRATCH + 0x12, 0x7E);
        wr(address, o == 0x44 ? rd(address) | 0x80 : rd(address) & 0x7F);
        return 3;
    }
    case 0x46:
        obw(sb(1), ob(sb(1)) + sb(2));
        return 3;
    case 0x47:
        obw(sb(1), ob(sb(1)) - sb(2));
        return 3;
    case 0x48:
        wr(sw(1), rd(sw(1)) + sb(3));
        return 4;
    case 0x49:
        wr(sw(1), rd(sw(1)) - sb(3));
        return 4;
    case 0x4E: /* Original C6 recording resource loaders. */
        if (sb(3) == 0xC6 && sw(1) == 0xE028) {
            A->data_buffer = BUFFER_RECORDING_OBJECTS;
        } else if (sb(3) == 0xC6 && sw(1) == 0xE04D) {
            A->palette_buffer = PALETTE_BUFFER_RECORDING;
        }
        /* C6:E241 starts the demo's curtain from the object's +$22; the
           host runs it with the field's ($0350, C3/01E4). C6:E27E, one
           step of it, is the host's per-frame wipe tick. */
        else if (sb(3) == 0xC6 && sw(1) == 0xE241) {
            A->curtain_start = ob(0x22);
        } else if (sb(3) == 0xC6 && sw(1) == 0xE27E) {
        } else if (!(sb(3) == 0xC6 && story_native(sw(1))) && !effect_native(sb(3) << 16 | sw(1))) {
            ++A->skipped;
        }
        return 4;
    case 0x4F: { /* C2:1B2F: forward byte copies, including overlap. */
        unsigned source = (sb(1) == 1 ? 0x4000 : 0x5800) + sb(3) * 96 + sb(2);
        unsigned destination = (sb(4) == 1 ? 0x4000 : 0x5800) + sb(6) * 96 + sb(5);
        unsigned width = sb(7) ? sb(7) : 256, height = sb(8) ? sb(8) : 256, row, col;
        for (row = 0; row < height; row++) {
            for (col = 0; col < width; col++) {
                wr((destination + col) & 0xFFFF, rd((source + col) & 0xFFFF));
            }
            source = (source + 96) & 0xFFFF;
            destination = (destination + 96) & 0xFFFF;
        }
        wr(OW_SCRATCH, sb(7));
        wr(OW_SCRATCH + 0x01, 0);
        wr(OW_SCRATCH + 0x02, 0);
        wr16(OW_SCRATCH + 0x10, source);
        wr(OW_SCRATCH + 0x12, 0x7E);
        wr16(OW_SCRATCH + 0x13, destination);
        wr(OW_SCRATCH + 0x15, 0x7E);
        return 9;
    }
    case 0x50:
        ++A->skipped;
        return 5; /* map block DMA */
    case 0x52:
        carry = 1;
        return 0;
    default:
        ++A->skipped;
        return 0;
    }
}

/* C2:0F63 */
static void run_script(void)
{
    unsigned budget = OP_BUDGET;
    int step;
    if (ob(0x09) != 0x7F && ob(0x09) != 0xC2) {
        ++A->skipped;
        return;
    }
    pc = ob16(0x07);
    while (budget--) {
        step = op();
        if (!step) {
            break;
        }
        pc = (unsigned)((int)pc + step) & 0xFFFF;
        obw16(0x07, pc);
        obw(0x32, 0);
    }
}
