/* Native GBA adaptation of the original C2 vehicle object machines.
 * Readable reference: BelthasarProject world.c, revision
 * 9dcdf6261fa1b85ad282bfa82222350008633032 (MIT; third_party/belthasar/LICENSE).
 * This include shares world_ambient.c's compact source-addressed arena.
 * The GBA hosts its own map preview and time selection window; the vehicle
 * state, velocity, landing restrictions and original trip programs stay here.
 */
enum {
    OWOBJ_XFRAC = 0x12,
    OWOBJ_XPOS = 0x14,
    OWOBJ_YFRAC = 0x16,
    OWOBJ_YPOS = 0x18,
    OWOBJ_VELXI = 0x1C,
    OWOBJ_VELYI = 0x20,
    OWOBJ_ATTR = 0x0F,
    OWOBJ_PC = 7,
    OWOBJ_WAIT = 10
};

static uint8_t *vehicle_byte(WorldAmbient *a, unsigned address)
{
    uint8_t *p = (uint8_t *)world_ambient_register(a, address);
    if (p) {
        return p;
    }
    if (address >= 0x2980 && address < 0x2983) {
        return a->party + address - 0x2980;
    }
    if (address == 0x29AE) {
        return &a->vehicle_song;
    }
    if (address >= 0x10000 && address < 0x10200 && a->vehicle_global) {
        return a->vehicle_global + address - 0x10000;
    }
    ++a->skipped;
    return &a->vehicle_unmapped;
}

static void lead_animation(uint8_t *b, unsigned id)
{
    store16(b + 11, load16(ct_world_anim_bank + (id & 255) * 2));
    b[13] = 0xC3;
    b[14] = 0;
}

static void negate_step(uint8_t *frac, uint8_t *integer)
{
    uint32_t n = load16(frac) | (uint32_t)load16(integer) << 16;
    n = 0u - n;
    store16(frac, n);
    store16(integer, n >> 16);
}

static unsigned vehicle_table_byte(unsigned address)
{
    if (address >= 0xF300 && address < 0xF900) {
        return ct_world_vehicle_tables[address - 0xF300];
    }
    ++A->skipped;
    return 0;
}

/* Requests the sound at $1E00, with its three operands. */
static void vehicle_sound_request(void)
{
    audio(rd(OW_SOUND_REQUEST), rd(OW_SOUND_REQUEST + 1), rd(OW_SOUND_REQUEST + 2),
          rd(OW_SOUND_REQUEST + 3));
}

/* Both map layers follow the vehicle (C2:0568, C2:066C). */
static void vehicle_scroll(int axis, uint16_t step)
{
    scroll_layer(1, axis, (int8_t)step);
    scroll_layer(2, axis, (int8_t)step);
}

static void vehicle_camera_step(const uint8_t *object)
{
    wr16(OW_CAMERA_STEP_X, load16(object + 0x1C));
    wr16(OW_CAMERA_STEP_Y, load16(object + 0x20));
}

static unsigned vehicle_region_song(unsigned col, unsigned row)
{
    unsigned value = rd(OW_REGION_MAP + row * 48 + (col >> 1));
    unsigned region = (col & 1) ? value & 15 : value >> 4;
    return rd(OW_REGION_SONGS + region);
}

static unsigned vehicle_region_hold(void)
{
    return A->vehicle_global ? A->vehicle_global[STORY_SONG_HELD] : A->song_lock;
}

static void vehicle_play_region_song(WorldAmbient *a)
{
    unsigned song = vehicle_region_hold()
                        ? a->vehicle_song
                        : vehicle_region_song((uint8_t)((rd(OW_BG1_COLUMN) >> 1) + 8),
                                              ((rd(OW_BG1_ROW) >> 1) + 7) & 63);
    audio(0x10, song, 0xFF, 0x80);
    wr(OW_SONG, song);
}

static void vehicle_run_script(WorldAmbient *a, uint8_t *b)
{
    (void)a;
    run_script();
    if (carry) {
        store16(b, 0);
        carry = 0;
    }
}

static void vehicle_aboard(WorldAmbient *world)
{
    if (*vehicle_byte(world, OW_VEHICLE) == 2) {
        (*vehicle_byte(world, OW_EPOCH_FLAGS))++;
    } else if (*vehicle_byte(world, OW_VEHICLE) == 3) {
        (*vehicle_byte(world, OW_DACTYL_FLAGS))++;
    }
}

static void vehicle_leave(WorldAmbient *world, uint8_t *object, int lead)
{
    int v = *vehicle_byte(world, OW_VEHICLE);
    if (v != 2 && v != 3) {
        return; /* C2:34AB, C2:3B8C */
    }
    object[2] = 0; /* C2:34AF */
    uint16_t x = load16(vehicle_byte(world, (v == 2 ? OW_EPOCH_X : OW_DACTYL_X))),
             y = load16(vehicle_byte(world, (v == 2 ? OW_EPOCH_Y : OW_DACTYL_Y)));
    store16(object + OWOBJ_XPOS, x);
    store16(object + OWOBJ_YPOS, y); /* 34B4-34C3 (the lead also into $0283 / $0285) */
    if (lead) {
        store16(vehicle_byte(world, OW_MEMBER_X), x);
        store16(vehicle_byte(world, OW_MEMBER_Y), y);
    }
    (*vehicle_byte(world, v == 2 ? OW_EPOCH_FLAGS : OW_DACTYL_FLAGS))--; /* C2:34C8 */
    if (lead) {
        object[0x26] = 0;                        /* C2:34EB */
        *vehicle_byte(world, OW_ARRIVAL) = 0x01; /* C2:34EE */
        *vehicle_byte(world, OW_ENTRY_X) = (uint8_t)(x >> 3);
        *vehicle_byte(world, OW_ENTRY_Y) = (uint8_t)(y >> 3); /* C2:34F3 */
    }
}

static void lead_cells(WorldAmbient *world)
{
    *vehicle_byte(world, OW_ENTRY_X) = (uint8_t)(load16(vehicle_byte(world, OW_MEMBER_X)) >> 3);
    *vehicle_byte(world, OW_ENTRY_Y) = (uint8_t)(load16(vehicle_byte(world, OW_MEMBER_Y)) >> 3);
}

static void stop_object(uint8_t *object)
{
    store16(object + 0x1A, 0);
    store16(object + 0x1C, 0);
    store16(object + 0x1E, 0);
    store16(object + 0x20, 0);
}

static int boxes_meet(unsigned ax, unsigned ay, unsigned abox, unsigned bx, unsigned by,
                      unsigned bbox)
{
    unsigned d = (bx - ax) & 0xFFFF, r;
    if (d) { /* C2:2359 */
        if (bx >= ax) {
            r = d - native_word(abox + 2) - native_word(bbox); /* C2:235F */
        } else {
            r = ((0x10000 - d) & 0xFFFF) - native_word(bbox + 2) - native_word(abox); /* C2:2369 */
        }
        if (!(r & 0x8000)) {
            return 0;
        }
    }
    d = (by - ay) & 0xFFFF;
    if (!d) {
        return 1; /* C2:237E */
    }
    if (by >= ay) {
        r = d - native_word(abox + 6) - native_word(bbox + 4);
    } else {
        r = ((0x10000 - d) & 0xFFFF) - native_word(bbox + 6) - native_word(abox + 4);
    }
    return (r & 0x8000) != 0;
}

static int board_manager(WorldAmbient *world)
{
    if (*vehicle_byte(world, OW_SCREEN_MODE) != 0 && *vehicle_byte(world, OW_SCREEN_MODE) != 1) {
        return 0; /* 309E-30A9 */
    }
    if (*vehicle_byte(world, OW_EVENT_MODE)) {
        return 0; /* 30AB-30B1 */
    }
    *vehicle_byte(world, OW_VEHICLE_MODE_SEEN) =
        *vehicle_byte(world, OW_VEHICLE_MODE); /* C2:30B2 */
    int party = 0;
    switch (*vehicle_byte(world, OW_VEHICLE_MODE)) {
    case 0: { /* C2:30CD: A, standing on a vehicle */
        if (!(load16(vehicle_byte(world, OW_PAD_ACTIVE)) & 0x0080)) {
            return 0; /* C2:30CF */
        }
        store16(vehicle_byte(world, OW_SCRATCH + 0x08), load16(vehicle_byte(world, OW_MEMBER_X)));
        store16(vehicle_byte(world, OW_SCRATCH + 0x0A), load16(vehicle_byte(world, OW_MEMBER_Y)));
        int v = 0;
        if ((*vehicle_byte(world, OW_EPOCH_FLAGS) & 0x80) &&
            (load16(vehicle_byte(world, OW_LOCATION)) & 0x01FF) ==
                load16(vehicle_byte(world, OW_EPOCH_WORLD)) /* C2:30EF */
            && boxes_meet(load16(vehicle_byte(world, OW_MEMBER_X)),
                          load16(vehicle_byte(world, OW_MEMBER_Y)), 0x324C,
                          load16(vehicle_byte(world, OW_EPOCH_X)),
                          load16(vehicle_byte(world, OW_EPOCH_Y)), 0x3254)) {
            if (*vehicle_byte(world, OW_STORY) == 0xD2) { /* C2:311F: the story's own boarding */
                *vehicle_byte(world, OW_SCREEN_MODE) = 0x07;
                spawn_script(0x31A8, 0xC2, 0); /* C2:3154 */
                return 0;
            }
            v = 2;
        } else if ((*vehicle_byte(world, OW_DACTYL_FLAGS) & 0x80) &&
                   load16(vehicle_byte(world, OW_LOCATION)) == 0x01F3 /* C2:3159 */
                   && boxes_meet(load16(vehicle_byte(world, OW_MEMBER_X)),
                                 load16(vehicle_byte(world, OW_MEMBER_Y)), 0x324C,
                                 load16(vehicle_byte(world, OW_DACTYL_X)),
                                 load16(vehicle_byte(world, OW_DACTYL_Y)), 0x325C)) {
            v = 3;
        }
        if (!v) {
            return 0;
        }
        *vehicle_byte(world, OW_BOARD_COUNTERS) = 0;
        *vehicle_byte(world, OW_BOARD_COUNTERS + 1) = 0; /* 3130 / 3184 */
        store16(vehicle_byte(world, OW_MEMBER_LATCH), 0xFFFF);
        store16(vehicle_byte(world, OW_MEMBER_LATCH + 2), 0xFFFF);
        store16(vehicle_byte(world, OW_MEMBER_LATCH + 4), 0xFFFF);
        *vehicle_byte(world, OW_BOARD_LATCH) = 0;
        *vehicle_byte(world, OW_ARRIVAL_CELL) = 0;
        *vehicle_byte(world, OW_VEHICLE) = (uint8_t)v;
        *vehicle_byte(world, OW_VEHICLE_MODE) = 0x04; /* 3126-312D / 319C-31A3 */
        return 0;
    }
    case 2:
        if (!(*vehicle_byte(world, OW_EPOCH_FLAGS) & 0x40)) {
            *vehicle_byte(world, OW_VEHICLE_MODE) = 0x05;
        }
        return 0; /* C2:31B4: the Epoch landed */
    case 3:
        if (!(*vehicle_byte(world, OW_DACTYL_FLAGS) & 0x40)) {
            *vehicle_byte(world, OW_VEHICLE_MODE) = 0x05;
        }
        return 0; /* C2:31C2 */
    case 4:       /* C2:31D0: everyone aboard */
        for (int i = 0; i < 3; i++) {
            if (!(*vehicle_byte(world, OW_PARTY + i) & 0x80)) {
                party++;
            }
        }
        if (*vehicle_byte(world, OW_VEHICLE) == 2 &&
            (*vehicle_byte(world, OW_EPOCH_FLAGS) & 3) == party) {
            *vehicle_byte(world, OW_VEHICLE_MODE) = 0x02;
        }
        if (*vehicle_byte(world, OW_VEHICLE) == 3 &&
            (*vehicle_byte(world, OW_DACTYL_FLAGS) & 3) == party) {
            *vehicle_byte(world, OW_VEHICLE_MODE) = 0x03;
        }
        return 0;
    case 5: /* C2:321C: everyone out */
        if ((*vehicle_byte(world, OW_VEHICLE) == 2 &&
             !(*vehicle_byte(world, OW_EPOCH_FLAGS) & 3)) ||
            (*vehicle_byte(world, OW_VEHICLE) == 3 &&
             !(*vehicle_byte(world, OW_DACTYL_FLAGS) & 3))) {
            *vehicle_byte(world, OW_VEHICLE_MODE) = 0;
            *vehicle_byte(world, OW_VEHICLE) = 0;
        }
        return 0;
    }
    return 0; /* 1: 31B2 CLC */
}

static void epoch_pose(WorldAmbient *world, uint8_t *object)
{
    unsigned t = (*vehicle_byte(world, OW_EPOCH_FLAGS) & 0x20) ? 0x48C9 : 0x48C5;
    lead_animation(object, native_word(t + (object[0x28] & 3)) & 0xFF);
}

static void epoch_song(WorldAmbient *world)
{
    *vehicle_byte(world, OW_SOUND_REQUEST) = 0x10;
    *vehicle_byte(world, OW_SOUND_REQUEST + 2) = 0xFF;
    *vehicle_byte(world, OW_SOUND_REQUEST + 3) = 0x80;
    *vehicle_byte(world, OW_SOUND_REQUEST + 5) = 0;
    *vehicle_byte(world, OW_SOUND_REQUEST + 1) = 0x13; /* C2:4A43, C2:4A47: both arms */
    vehicle_sound_request();
    *vehicle_byte(world, OW_SONG) = *vehicle_byte(world, OW_SOUND_REQUEST + 1); /* C2:4A4C */
}

static void epoch_properties(WorldAmbient *world, uint8_t *object, unsigned px, unsigned py)
{
    int x = (int)(px >> 3), y = (int)(py >> 3);
    int xm = x - 1 < 0 ? 0xBF : x - 1;
    object[0x22] = world_ambient_property(world, xm, (y - 1) & 0x7F);
    object[0x23] = world_ambient_property(world, x, (y - 1) & 0x7F);
    object[0x24] = world_ambient_property(world, xm, y);
    object[0x25] = world_ambient_property(world, x, y);
    int yp = (y + 1) & 0x7F; /* C2:4A78 */
    object[0x2E] = world_ambient_property(world, xm, yp);
    object[0x2F] = world_ambient_property(world, x, yp);
    store16(vehicle_byte(world, OW_SCRATCH + 0x08), (uint16_t)x);
    store16(vehicle_byte(world, OW_SCRATCH + 0x0A), (uint16_t)yp);
}

static int landing_forbidden(WorldAmbient *world, const uint8_t *object)
{
    static const uint8_t R[8][4] = {/* {y lo, y hi, x lo, x hi} (E7CA..E7E4's LDX / LDY) */
                                    {0x64, 0x7F, 0x41, 0x72},
                                    {0x76, 0x7F, 0x60, 0x6E},
                                    {0},
                                    {0x00, 0x34, 0x00, 0x0E},
                                    {0x60, 0x7F, 0x00, 0x20}};
    int w = (int)(load16(vehicle_byte(world, OW_LOCATION)) - 0x01F0);
    if (w < 0 || w > 7 || w == 2 || w > 4) {
        return 0; /* C2:E7DA */
    }
    unsigned x = (load16(object + OWOBJ_XPOS) >> 3) & 0xFF,
             y = (load16(object + OWOBJ_YPOS) >> 3) & 0xFF; /* C6/E797 LSR x3 (low bytes) */
    int out = 0;                                            /* C6/E74E: $06, 0 = inside */
    if (x < R[w][2]) {
        out |= 1;
    } else if (x >= R[w][3]) {
        out |= 2;
    }
    if (y < R[w][0]) {
        out |= 4;
    } else if (y >= R[w][1]) {
        out |= 8;
    }
    return out == 0;
}

static int epoch_tick(WorldAmbient *world, uint8_t *object)
{
    for (;;) {
        switch (object[2]) {
        case 0: /* C2:42F8: placed on its record */
            store16(object + OWOBJ_XPOS, load16(vehicle_byte(world, OW_EPOCH_X)));
            store16(object + OWOBJ_YPOS, load16(vehicle_byte(world, OW_EPOCH_Y)));
            store16(object + OWOBJ_XFRAC, 0);
            store16(object + OWOBJ_YFRAC, 0);
            store16(object + 0x10, 0);
            if (!(*vehicle_byte(world, OW_EPOCH_FLAGS) & 0x40)) { /* 4316 BIT #40: parked */
                object[2]++;
                object[OWOBJ_ATTR] = 0xA0;
                object[0x28] = object[0x27] = 0x01;
                *vehicle_byte(world, OW_EPOCH_ALOFT) = 0;
                lead_animation(object, (*vehicle_byte(world, OW_EPOCH_FLAGS) & 0x20)
                                           ? 0x18
                                           : 0x2D); /* C2:432D */
                animate();
                return 0;
            }
            if (*vehicle_byte(world, OW_EPOCH_FLAGS) &
                0x10) { /* C2:4387: arrived through time -- script C2:4B8C */
                *vehicle_byte(world, OW_SOUND_REQUEST) = 0x86;
                *vehicle_byte(world, OW_SOUND_REQUEST + 1) = 0;
                *vehicle_byte(world, OW_SOUND_REQUEST + 2) = 0;
                *vehicle_byte(world, OW_SOUND_REQUEST + 5) = 0;
                vehicle_sound_request(); /* C2:4395 */
                object[2] = 7;
                object[OWOBJ_ATTR] = 0xB0;
                object[0x28] = object[0x27] = (uint8_t)(*vehicle_byte(world, OW_ARRIVAL) & 3);
                *vehicle_byte(world, OW_EPOCH_FLAGS) &= (uint8_t)~0x0C;
                *vehicle_byte(world, OW_EPOCH_ALOFT) = 1;
                store16(object + OWOBJ_PC, 0x4B8C);
                object[0x09] = 0xC2;
                object[OWOBJ_WAIT] = 0;
                return 0;
            }
            object[2] = 3;
            object[OWOBJ_ATTR] = 0xB0; /* 434C-4353: riding */
            object[0x28] = object[0x27] = (uint8_t)(*vehicle_byte(world, OW_ARRIVAL) & 3);
            *vehicle_byte(world, OW_EPOCH_ALOFT) = 1;
            *vehicle_byte(world, OW_EPOCH_FLAGS) &= (uint8_t)~0x0C; /* C2:4366 */
            epoch_pose(world, object);
            epoch_properties(world, object, load16(object + OWOBJ_XPOS),
                             load16(object + OWOBJ_YPOS)); /* 4372-437F */
            animate();
            return 0;
        case 1: /* C2:43CB: parked, waiting for the party */
            if (*vehicle_byte(world, OW_VEHICLE_MODE) != 2) {
                animate();
                return 0;
            }
            *vehicle_byte(world, OW_EPOCH_FLAGS) |= 0x40; /* C2:43D7 */
            if (!(*vehicle_byte(world, OW_EPOCH_FLAGS) &
                  0x20)) { /* 43E3: no wings -- the time gauge at once */
                *vehicle_byte(world, OW_EPOCH_FLAGS) |= 0x10;
                *vehicle_byte(world, OW_SCREEN_MODE) = 0x08;
                object[2] = 6;
                store16(vehicle_byte(world, OW_GAUGE_WORLD), 0);
                animate();
                return 0;
            }
            object[2]++;       /* C2:4401 */
            epoch_song(world); /* C2:4404 */
            epoch_properties(world, object, load16(object + OWOBJ_XPOS),
                             load16(object + OWOBJ_YPOS)); /* 4407-4416 */
            store16(object + 0x1E, 0x8000);
            store16(object + 0x20, 0xFFFF); /* 441B-4424: up, half a pixel a frame */
            store16(object + 0x1A, 0);
            store16(object + 0x1C, 0);
            store16(object + 3, 0);
            object[0x26] = 0x30;          /* 4432 */
            lead_animation(object, 0x19); /* C2:4437 */
            __attribute__((fallthrough)); /* FALLTHROUGH: 443C */
        case 2:                           /* C2:443C: the lift-off */
            if (object[3] == 0x08) {
                object[OWOBJ_ATTR] = 0xB0;
            }
            if (object[3] < object[0x26]) {
                move();
                animate();
                return 0;
            }
            if (*vehicle_byte(world, OW_STORY) == 0xD3) { /* 4461: the story's first flight */
                if (*vehicle_byte(world, OW_SCREEN_MODE) == 1) {
                    *vehicle_byte(world, OW_SCREEN_MODE) = 0x07;
                    spawn_script(0x4A9B, 0xC2, 0); /* C2:4479 */
                    animate();
                }
                return 0;
            }
            object[2]++;               /* C2:4481 */
            epoch_pose(world, object); /* C2:4484 */
            epoch_song(world);         /* C2:4487 */
            *vehicle_byte(world, OW_EPOCH_ALOFT) = 1;
            store16(object + OWOBJ_YPOS,
                    (uint16_t)(load16(object + OWOBJ_YPOS) + 0x0018)); /* C2:4491 */
            stop_object(object);
            store16(object + 3, 0);
            *vehicle_byte(world, OW_ARRIVAL) =
                (uint8_t)((*vehicle_byte(world, OW_ARRIVAL) & 0xFC) | object[0x28]); /* 44AC-44B4 */
            __attribute__((fallthrough)); /* FALLTHROUGH: 44B7 */
        case 3: {                         /* C2:44B7: in the air, waiting for the pad */
            if (*vehicle_byte(world, OW_SCREEN_MODE) != 1) {
                animate();
                return 0;
            }
            unsigned pad = load16(vehicle_byte(world, OW_PAD_ACTIVE));
            if (!pad) {
                animate();
                return 0;
            }
            if (pad & 0x0080) { /* C2:4510: A */
                if (*vehicle_byte(world, OW_EPOCH_FLAGS) & 0x08) {
                    if (!(*vehicle_byte(world, OW_EPOCH_FLAGS) & 0x04)) {
                        *vehicle_byte(world, OW_SCREEN_MODE) = 0x07;
                        *vehicle_byte(world, OW_EPOCH_FLAGS) |= 0x04;
                        spawn_script(0x4C8F, 0xC2, 0); /* C2:452C */
                    }
                    animate();
                    return 0;
                }
                int refuse = ((object[0x22] | object[0x23] | object[0x24] | object[0x25] |
                               object[0x2E] | object[0x2F]) &
                              0x07) != 0; /* C2:4533-453C */
                if (!refuse && (*vehicle_byte(world, OW_DACTYL_FLAGS) & 0x80) &&
                    load16(vehicle_byte(world, OW_LOCATION)) ==
                        0x01F3 /* C2:4917: not onto vehicle B */
                    && boxes_meet(load16(vehicle_byte(world, OW_EPOCH_X)),
                                  load16(vehicle_byte(world, OW_EPOCH_Y)), 0x4946,
                                  load16(vehicle_byte(world, OW_DACTYL_X)),
                                  load16(vehicle_byte(world, OW_DACTYL_Y)), 0x494E)) {
                    refuse = 1;
                }
                if (!refuse && landing_forbidden(world, object)) {
                    refuse = 1; /* C2:455E */
                }
                if (!refuse) { /* C2:4569: down it goes */
                    store16(object + 0x1A, 0);
                    store16(object + 0x1C, 0);
                    store16(object + 0x1E, 0x8000);
                    store16(object + 0x20, 0);
                    store16(object + 3, 0);
                    store16(object + OWOBJ_YPOS,
                            (uint16_t)(load16(object + OWOBJ_YPOS) + 0xFFE8)); /* C2:457D */
                    object[0x28] = 0x01;
                    *vehicle_byte(world, OW_ARRIVAL) =
                        (uint8_t)((*vehicle_byte(world, OW_ARRIVAL) & 0xFC) | object[0x28]);
                    object[0x26] = 0x31;
                    lead_animation(object, 0x1A); /* C2:45A0 */
                    *vehicle_byte(world, OW_EPOCH_ALOFT) = 0;
                    vehicle_play_region_song(world); /* C2:45A6 */
                    object[2] = 5;
                    animate();
                    return 0;
                }
            }
            int dir = -1;       /* C2:44CC */
            if (pad & 0x0001) { /* 45C7: the time gauge */
                *vehicle_byte(world, OW_EPOCH_FLAGS) |= 0x10;
                *vehicle_byte(world, OW_SCREEN_MODE) = 0x08;
                object[2] = 6;
                store16(vehicle_byte(world, OW_GAUGE_WORLD), 0);
                animate();
                return 0;
            }
            if (pad & 0x0040) {
                *vehicle_byte(world, OW_SCREEN_MODE) = 0x05;
                animate();
                return 0;
            } /* 45BD */
            if (pad & 0x0004) {
                *vehicle_byte(world, OW_SCREEN_MODE) = 0x06;
                animate();
                return 0;
            } /* 45B3 */
            if (pad & 0x0800) {
                dir = 0;
            } else if (pad & 0x0400) {
                dir = 1;
            } else if (pad & 0x0200) {
                dir = 2;
            } else if (pad & 0x0100) {
                dir = 3;
            }
            if (dir < 0) {
                animate();
                return 0;
            }
            object[0x27] = object[0x28];
            object[0x28] = (uint8_t)dir;                                     /* C2:461D */
            store16(object + 0x1C, (uint16_t)native_word(0x4899 + dir * 4)); /* C2:4628 */
            store16(object + 0x20, (uint16_t)native_word(0x489B + dir * 4));
            store16(object + 0x1A, 0);
            store16(object + 0x1E, 0);
            if (object[0x28] != object[0x27]) {
                *vehicle_byte(world, OW_ARRIVAL) =
                    (uint8_t)((*vehicle_byte(world, OW_ARRIVAL) & 0xFC) | object[0x28]);
                epoch_pose(world, object); /* C2:4652 */
            }
            { /* C2:4659, C2:3A56, C2:3A8F: the next cell */
                unsigned tx = load16(object + OWOBJ_XPOS), ty = load16(object + OWOBJ_YPOS);
                int16_t vx = (int16_t)load16(object + 0x1C), vy = (int16_t)load16(object + 0x20);
                if (vx) {
                    tx += vx > 0 ? 8 : 0xFFF8;
                }
                if (vy) {
                    ty += vy > 0 ? 8 : 0xFFF8;
                }
                tx &= 0xFFFF;
                ty &= 0xFFFF;
                if (tx & 0x8000) {
                    tx = (tx + 0x600) & 0xFFFF;
                } else if (tx >= 0x600) {
                    tx -= 0x600;
                }
                store16(object + 0x2A, (uint16_t)tx);
                store16(object + 0x2C, (uint16_t)(ty & 0x3FF));
            }
            epoch_properties(world, object, load16(object + 0x2A),
                             load16(object + 0x2C));          /* 465F-466C */
            store16(vehicle_byte(world, OW_FLIGHT_LATCH), 0); /* C2:466F */
            object[2]++;                                      /* C2:4672 */
        }
            __attribute__((fallthrough)); /* FALLTHROUGH: 4675 */
        case 4:                           /* C2:4675: the step */
            move();
            vehicle_scroll(0, load16(object + 0x1C)); /* 4681-4691 C2:0568 x2 */
            vehicle_scroll(1, load16(object + 0x20)); /* 4694-46A6 C2:066C x2 */
            vehicle_camera_step(object);
            animate();
            store16(vehicle_byte(world, OW_EPOCH_X), load16(object + OWOBJ_XPOS));
            store16(vehicle_byte(world, OW_EPOCH_Y), load16(object + OWOBJ_YPOS));
            if (load16(object + OWOBJ_XPOS) == load16(object + 0x2A) &&
                load16(object + OWOBJ_YPOS) == load16(object + 0x2C)) {
                store16(object + 2, 0x0003); /* 46DA */
            }
            return 0;
        case 5: /* C2:46E2: the landing */
            if (object[3] == 0x20) {
                object[OWOBJ_ATTR] = 0xA0;
            }
            if (object[3] < object[0x26]) {
                move();
                animate();
                return 0;
            }
            *vehicle_byte(world, OW_EPOCH_FLAGS) &= (uint8_t)~0x40; /* C2:4705 */
            object[2] = 0;
            lead_animation(object, 0x18);
            stop_object(object);
            store16(object + 3, 0);
            animate();
            return 0;
        case 8: /* C2:4888 */
            if (*vehicle_byte(world, OW_VEHICLE_MODE) == 5) {
                object[2] = 0;
            }
            animate();
            return 0;
        case 6: { /* C2:4728: waiting on the time gauge's answer */
            unsigned y = load16(vehicle_byte(world, OW_GAUGE_WORLD));
            if (y & 0x8000) { /* 4734: B -- no trip */
                *vehicle_byte(world, OW_EPOCH_FLAGS) &= (uint8_t)~0x10;
                if (*vehicle_byte(world, OW_EPOCH_FLAGS) & 0x20) {
                    object[2] = 3; /* 4763: aloft again */
                } else {
                    *vehicle_byte(world, OW_EPOCH_FLAGS) &= (uint8_t)~0x40;
                    lead_animation(object, 0x2D);
                    object[2] = 8; /* 4740: down on its spot */
                    stop_object(object);
                    store16(object + 3, 0);
                }
            } else if (y) { /* 476B: the trip, script C2:4AAD */
                object[2] = 7;
                object[OWOBJ_WAIT] = 0;
                object[0x09] = 0xC2;
                store16(object + OWOBJ_PC, 0x4AAD);
                if (y == 0x01D9) {
                    store16(vehicle_byte(world, OW_ENTRY_X), 0x0807);
                    *vehicle_byte(world, OW_ARRIVAL) = 0x01;
                    *vehicle_byte(world, OW_STORY_PAGE + 0xCD) = 0;
                } else if (y == 0x01F7) { /* 1999 A.D.: the Day of Lavos, or (wings) the cockpit */
                    int w = (*vehicle_byte(world, OW_EPOCH_FLAGS) & 0x20) != 0;
                    store16(vehicle_byte(world, OW_GAUGE_WORLD), w ? 0x01B0 : 0x01D8);
                    store16(vehicle_byte(world, OW_ENTRY_X), w ? 0x1807 : 0x0807);
                    *vehicle_byte(world, OW_ARRIVAL) = 0x01;
                    *vehicle_byte(world, OW_STORY_PAGE + 0xCD) = 0;
                } else if (y == 0x01F2 && !(*vehicle_byte(world, OW_EPOCH_FLAGS) & 0x20)) {
                    store16(vehicle_byte(world, OW_GAUGE_WORLD), 0x00F3);
                    store16(vehicle_byte(world, OW_ENTRY_X), 0x0C08);
                    *vehicle_byte(world, OW_ARRIVAL) = 0x01;
                    *vehicle_byte(world, OW_STORY_PAGE + 0xCD) = 0;
                    *vehicle_byte(world, OW_STORY_PAGE + 0xCC) |= 0x01;
                } else {
                    /* A visit to 1999 A.D. arrives as a trip to any other era does. */
                    store16(vehicle_byte(world, OW_GAUGE_WORLD), (uint16_t)(y & ~OW_GAUGE_VISIT));
                    /* 47F3: from where it is (16-bit stores, overlapping) */
                    store16(vehicle_byte(world, OW_ENTRY_X),
                            (uint16_t)(load16(object + OWOBJ_XPOS) >> 3));
                    store16(vehicle_byte(world, OW_ENTRY_Y),
                            (uint16_t)(load16(object + OWOBJ_YPOS) >> 3));
                    *vehicle_byte(world, OW_ARRIVAL) = object[0x28];
                }
            }
            store16(vehicle_byte(world, OW_EPOCH_X), load16(object + OWOBJ_XPOS));
            store16(vehicle_byte(world, OW_EPOCH_Y), load16(object + OWOBJ_YPOS)); /* C2:480F */
            *vehicle_byte(world, OW_FLIGHT_LATCH) = 0;
            animate();
            return 0;
        }
        case 7: { /* C2:4823: the trip's script, run inline (C2:0F63) */
            uint16_t cls = load16(object);
            vehicle_run_script(world, object);
            if (!load16(object)) { /* the script's end (op 52: SEC) -- not this block's */
                store16(object, cls);
                *vehicle_byte(world, OW_EPOCH_FLAGS) &= (uint8_t)~0x10;
                if (!(*vehicle_byte(world, OW_EPOCH_FLAGS) & 0x20)) {
                    *vehicle_byte(world, OW_EPOCH_FLAGS) &= (uint8_t)~0x40;
                    lead_animation(object, 0x2D);
                    object[2] = 0;
                    stop_object(object);
                    store16(object + 3, 0);
                    animate();
                } else {
                    object[2] = 3;
                    epoch_properties(world, object, load16(object + OWOBJ_XPOS),
                                     load16(object + OWOBJ_YPOS));
                    animate();
                }
            }
            store16(vehicle_byte(world, OW_EPOCH_X), load16(object + OWOBJ_XPOS));
            store16(vehicle_byte(world, OW_EPOCH_Y), load16(object + OWOBJ_YPOS)); /* C2:4873 */
            *vehicle_byte(world, OW_FLIGHT_LATCH) = 0;
            return 0;
        }
        }
    }
}

static int epoch_shadow_tick(WorldAmbient *world, uint8_t *object)
{
    if (object[2] == 0) { /* C2:496B */
        if ((load16(vehicle_byte(world, OW_LOCATION)) & 0x01FF) !=
            load16(vehicle_byte(world, OW_EPOCH_WORLD))) {
            return 1; /* C2:4976 */
        }
        object[2]++;
        object[OWOBJ_ATTR] = 0xB0;
        object[0x10] = 0;
        object[0x11] = 0;
    }
    int up = !((*vehicle_byte(world, OW_EPOCH_FLAGS) & 0x20) &&
               *vehicle_byte(world, OW_EPOCH_ALOFT)); /* C2:498C */
    lead_animation(object, up ? 0x4E : 0x1F);
    store16(object + OWOBJ_XPOS, load16(vehicle_byte(world, OW_EPOCH_X)));
    store16(object + OWOBJ_YPOS,
            (uint16_t)(load16(vehicle_byte(world, OW_EPOCH_Y)) + (up ? 0xFFE8 : 0x0018)));
    animate();
    return 0;
}

/* C2:49CF: the Black Omen on the world map. While the Epoch flies over
   it, $0294 bit 3 lets A enter it (C2:4510) and the place sign names it. */
enum { OW_OMEN_ENTRY = 0x08, OW_SIGN_SHOWN = 0x02, OW_SIGN_BLACK_OMEN = 0x4C };

static int black_omen_tick(WorldAmbient *world)
{
    if (*vehicle_byte(world, OW_VEHICLE_MODE) != 2) {
        return 0; /* C2:49CF */
    }
    if (*vehicle_byte(world, OW_EPOCH_FLAGS) & 0x10) {
        return 0; /* 49D6 BIT #10: a time trip */
    }
    if (boxes_meet(load16(vehicle_byte(world, OW_EPOCH_X)), load16(vehicle_byte(world, OW_EPOCH_Y)),
                   0x4946, load16(vehicle_byte(world, OW_OMEN_X)),
                   load16(vehicle_byte(world, OW_OMEN_Y)), 0x4956)) { /* C2:4A03 */
        *vehicle_byte(world, OW_EPOCH_FLAGS) |= OW_OMEN_ENTRY;
        *vehicle_byte(world, OW_PLACE_SIGN) = OW_SIGN_BLACK_OMEN;
        *vehicle_byte(world, OW_ARRIVAL_CELL) |= OW_SIGN_SHOWN;
    } else { /* C2:4A1B */
        *vehicle_byte(world, OW_EPOCH_FLAGS) &= (uint8_t)~OW_OMEN_ENTRY;
        *vehicle_byte(world, OW_PLACE_SIGN) = 0;
        *vehicle_byte(world, OW_ARRIVAL_CELL) &= (uint8_t)~OW_SIGN_SHOWN;
    }
    return 0;
}

static unsigned heading_sine(unsigned a)
{ /* C2:2277 (sin); C2:2273 = it of a + 40 (cos) */
    a &= 0xFF;
    if (a == 0x40) {
        return 0x0080;
    }
    if (a == 0xC0) {
        return 0xFF80;
    }
    uint8_t v = vehicle_table_byte(0xF800 + a); /* C0:F800, DB = 00 */
    return (v & 0x80) ? (0xFF00u | v) : v;
}

#include "world_dactyl.inc"

static void lead_place(WorldAmbient *world, uint8_t *object)
{
    int magus = (*vehicle_byte(world, OW_PARTY) == 6) ? 0x0C : 0;
    {
        int loc = *vehicle_byte(world, OW_LOCATION) | (*vehicle_byte(world, OW_LOCATION + 1) << 8);
        object[OWOBJ_ATTR] = (loc == 0x01F5) ? 0xB8 : 0xA8; /* C2:34FD */
        object[0x10] = 0;
        object[0x11] = 0; /* C2:350B: tile base 0, 16x16 */
        object[0x26] = 0; /* C2:353A. The facing is the one the exit staged in $0116 (C0:0CBC): the
           one exit of location 038 (E5:06DA) stages 3, right. */
        object[0x28] = (uint8_t)(*vehicle_byte(world, OW_ARRIVAL) & 3);
        /* C2:353B, C2:391C: the followers' trail starts with the arrival point in
           all sixteen places. */
        *vehicle_byte(world, OW_TRAIL_CURSOR) = 0;
        for (int i = 0; i < 16; i++) {
            store16(vehicle_byte(world, OW_TRAIL_X + i * 2), load16(object + OWOBJ_XPOS));
            store16(vehicle_byte(world, OW_TRAIL_Y + i * 2), load16(object + OWOBJ_YPOS));
        }
        lead_animation(object, kLeadStandId[object[0x28] & 3] + magus); /* C2:3549 */
    }
    /* 3550-3564: the four properties about its cell (C2:39D5 into +22..+25) and C2:39AE -- both of
     * the top pair carry bit 2 (an entrance or an event's cell) -- `TSB $0282 #03`: the scanner
     * (class $3264) looks at the cell it arrived on. */
    dactyl_properties(world, object, load16(object + OWOBJ_XPOS), load16(object + OWOBJ_YPOS));
    if ((load16(object + 0x22) & 0x0404) == 0x0404) {
        *vehicle_byte(world, OW_ARRIVAL_CELL) |= 0x03;
    }
}

static int lead_tick(WorldAmbient *world, uint8_t *object)
{
    if (*vehicle_byte(world, OW_PARTY) & 0x80) {
        return 0; /* C2:3404 */
    }
    if (*vehicle_byte(world, OW_VEHICLE_MODE) != *vehicle_byte(world, OW_VEHICLE_MODE_SEEN)) {
        object[2] = 0; /* 340E-3416 */
    }
    if (*vehicle_byte(world, OW_EVENT_MODE) != *vehicle_byte(world, OW_EVENT_MODE_SEEN)) {
        object[2] = 0; /* 3419-3421 */
    }
    int magus = (*vehicle_byte(world, OW_PARTY) == 6) ? 0x0C : 0;
    switch (*vehicle_byte(world, OW_VEHICLE_MODE)) {
    case 2:
        store16(vehicle_byte(world, OW_MEMBER_X), load16(vehicle_byte(world, OW_EPOCH_X)));
        store16(vehicle_byte(world, OW_MEMBER_Y), load16(vehicle_byte(world, OW_EPOCH_Y)));
        return 0; /* C2:346D */
    case 3:
        store16(vehicle_byte(world, OW_MEMBER_X), load16(vehicle_byte(world, OW_DACTYL_X)));
        store16(vehicle_byte(world, OW_MEMBER_Y), load16(vehicle_byte(world, OW_DACTYL_Y)));
        return 0; /* C2:347B */
    case 5:
        vehicle_leave(world, object, 1);
        return 0; /* C2:349B */
    case 4:
        break;
    default:
        return 0; /* 1: C2:3479 CLC */
    }
    switch (object[2]) { /* C2:3489, the table C2:3493 */
    case 0: {            /* C2:37BD: aim at the vehicle, walk the column first */
        if (*vehicle_byte(world, OW_VEHICLE) == 2) {
            store16(object + 0x2A, load16(vehicle_byte(world, OW_EPOCH_X)));
            store16(object + 0x2C, load16(vehicle_byte(world, OW_EPOCH_Y)));
        }
        if (*vehicle_byte(world, OW_VEHICLE) == 3) {
            store16(object + 0x2A, load16(vehicle_byte(world, OW_DACTYL_X)));
            store16(object + 0x2C, load16(vehicle_byte(world, OW_DACTYL_Y)));
        }
        stop_object(object);                                                         /* 37F6-37FF */
        unsigned d = (load16(object + 0x2C) - load16(object + OWOBJ_YPOS)) & 0xFFFF; /* C2:3802 */
        if (d) {
            if (d & 0x8000) {
                store16(object + 0x20, 0xFFFF);
                object[0x28] = 0;
            } /* 380F-3819 */
            else {
                store16(object + 0x20, 0x0001);
                object[0x28] = 1;
            } /* 381E-3828 */
        }
        object[2]++; /* C2:382B */
        lead_animation(object, kLeadWalkId[(object[0x28] & 3) * 2 + (object[0x26] & 1)] +
                                   magus); /* C2:382E */
    } /* fall through: 3837 is the next instruction */
    /* FALLTHROUGH */
    case 1: {   /* C2:3837: the column */
        move(); /* C2:383B */
        store16(vehicle_byte(world, OW_MEMBER_X), load16(object + OWOBJ_XPOS));
        store16(vehicle_byte(world, OW_MEMBER_Y), load16(object + OWOBJ_YPOS));
        lead_cells(world);                                          /* C2:384F */
        vehicle_scroll(1, load16(object + 0x20));                   /* 3852-3862 C2:066C x2 */
        vehicle_camera_step(object);                                /* 3865-3872 */
        if (load16(object + OWOBJ_YPOS) == load16(object + 0x2C)) { /* C2:3877 */
            stop_object(object);
            unsigned d =
                (load16(object + 0x2A) - load16(object + OWOBJ_XPOS)) & 0xFFFF; /* C2:388B */
            if (d) {
                if (d & 0x8000) {
                    store16(object + 0x1C, 0xFFFF);
                    object[0x28] = 2;
                } /* 3898-38A2 */
                else {
                    store16(object + 0x1C, 0x0001);
                    object[0x28] = 3;
                } /* 38A7-38B1 */
            }
            object[2]++; /* C2:38B4 */
            lead_animation(object, kLeadWalkId[(object[0x28] & 3) * 2 + (object[0x26] & 1)] +
                                       magus); /* C2:38BD */
        }
        animate(); /* C2:38C0 */
        return 0;
    }
    case 2: /* C2:38C5: the row, then aboard */
        move();
        if (load16(object + OWOBJ_XPOS) == load16(object + 0x2A)) {
            object[2]++;
            vehicle_aboard(world);
        } /* C2:38D2 */
        store16(vehicle_byte(world, OW_MEMBER_X), load16(object + OWOBJ_XPOS));
        store16(vehicle_byte(world, OW_MEMBER_Y), load16(object + OWOBJ_YPOS));
        lead_cells(world);                        /* C2:38EF */
        vehicle_scroll(0, load16(object + 0x1C)); /* 38F2-3902 C2:0568 x2 */
        vehicle_camera_step(object);
        animate(); /* C2:3915 */
        return 0;
    }
    return 0; /* 3: C2:391A CLC (aboard: not drawn) */
}

static void follower_stand(WorldAmbient *world, uint8_t *object)
{
    (void)world;          /* C2:416C -> C2:3987 */
    object[0x28] &= 0x7F; /* C2:416E */
    int mg = (*vehicle_byte(world, OW_PARTY + object[0x24]) == 6) ? 0x0C : 0; /* C2:4177 */
    lead_animation(object, kLeadStandId[object[0x28] & 3] + mg);              /* C2:3992 */
}

static void follower_walk(WorldAmbient *world, uint8_t *object)
{
    (void)world;                                              /* C2:4184 */
    *vehicle_byte(world, OW_MEMBER_STILL + object[0x24]) = 0; /* C2:418B */
    if ((object[0x28] & 0x7F) == object[0x27] && (object[0x28] & 0x80)) {
        return; /* 418F-419C: same way, already walking */
    }
    object[0x28] |= 0x80; /* C2:41A1 */
    int mg = (*vehicle_byte(world, OW_PARTY + object[0x24]) == 6) ? 0x0C : 0;
    lead_animation(object, kLeadWalkId[((object[0x28] << 1) & 0xFF) + (object[0x26] & 1)] +
                               mg); /* C2:41B1 */
}

static void follower_face_step(uint8_t *object)
{                                       /* C2:40E4 */
    object[0x27] = object[0x28] & 0x7F; /* 40E6-40EB: the old facing */
    object[0x28] &= 0x80;               /* 40EE-40F3 */
    uint16_t vx = load16(object + 0x1C), vy = load16(object + 0x20);
    int d;
    if (vx) {
        d = (vx & 0x8000) ? 2 : 3; /* 40F8-4107: Left / Right */
    } else if (vy) {
        d = (vy & 0x8000) ? 0 : 1; /* 4109-4115: Up / Down */
    } else {
        return; /* 4123 `BRA ->4123`: the ROM spins forever here; every caller set one velocity
                   (4138 / 4152) first */
    }
    object[0x28] |= (uint8_t)d; /* C2:4118 */
}

static void follower_step_x(uint8_t *object)
{ /* C2:4138: X axis, sign of +2E (0 -> +1) */
    store16(object + 0x1C, (load16(object + 0x2E) & 0x8000) ? 0xFFFF : 0x0001);
    store16(object + 0x1A, 0);
    store16(object + 0x20, 0);
    store16(object + 0x1E, 0);
}

static void follower_step_y(uint8_t *object)
{ /* C2:4152: Y axis, sign of +30 (0 -> +1) */
    store16(object + 0x20, (load16(object + 0x30) & 0x8000) ? 0xFFFF : 0x0001);
    store16(object + 0x1E, 0);
    store16(object + 0x1C, 0);
    store16(object + 0x1A, 0);
}

static void follower_delta(uint8_t *object)
{ /* C2:3FA7 */
    store16(object + 0x2E, (uint16_t)(load16(object + 0x2A) - load16(object + OWOBJ_XPOS)));
    store16(object + 0x30, (uint16_t)(load16(object + 0x2C) - load16(object + OWOBJ_YPOS)));
}

static void follower_trail_target(WorldAmbient *world, uint8_t *object)
{
    (void)world; /* C2:3F6D */
    unsigned i = (unsigned)((object[0x24] & 1) ? *vehicle_byte(world, OW_TRAIL_CURSOR) - 2
                                               : *vehicle_byte(world, OW_TRAIL_CURSOR) - 4) &
                 0x1F; /* C2:3F75, C2:3F7F */
    store16(object + 0x2A, load16(vehicle_byte(world, OW_TRAIL_X + i)));
    store16(object + 0x2C, load16(vehicle_byte(world, OW_TRAIL_Y + i)));
}

static int follower_scan_row(WorldAmbient *world, uint8_t *x, uint8_t row, uint8_t to)
{
    uint8_t r = (uint8_t)(row - 1); /* C2:4217 */
    uint8_t d = (uint8_t)(to - *x); /* C2:4219 */
    if (d == 0) {
        return 0;
    }
    int step = (d & 0x80) ? -1 : 1;
    do {
        *x = (uint8_t)(*x + step); /* C2:4222 */
        if (world_ambient_property(world, *x, r) & 3) {
            return 1; /* C2:422C */
        }
    } while (*x != to);
    return 0;
}

static int follower_scan_column(WorldAmbient *world, uint8_t *object, uint8_t col, uint8_t *y,
                                uint8_t to)
{
    uint8_t r = (uint8_t)(*y - 1), end = (uint8_t)(to - 1); /* C2:426C */
    uint8_t d = (uint8_t)(end - r);
    int hit = 0;
    if (d != 0) {
        int step = (d & 0x80) ? -1 : 1;
        do {
            r = (uint8_t)(r + step);                                          /* C2:4279 */
            uint8_t p = world_ambient_property(world, (uint8_t)(col - 1), r); /* C2:427B */
            object[0x22] = p;                                                 /* C2:4289 */
            if ((p | world_ambient_property(world, col, r)) & 3) {
                hit = 1;
                break;
            } /* C2:4294 */
        } while (r != end);
    }
    *y = (uint8_t)(r + 1); /* C2:42D5, C2:42D9 */
    return hit;
}

static int follower_paths(WorldAmbient *world, uint8_t *object, uint8_t x1, uint8_t x2, uint8_t y1,
                          uint8_t y2)
{
    int r = 0;
    uint8_t x = x1, y = y1;
    if (follower_scan_row(world, &x, y, x2)) {
        r |= 1; /* C2:41C5 */
    } else if (follower_scan_column(world, object, x, &y, y2)) {
        r |= 1; /* C2:41D4, C2:425A */
    }
    x = x1;
    y = y1;
    if (follower_scan_column(world, object, x, &y, y2)) {
        r |= 2; /* C2:41E9 */
    } else if (follower_scan_row(world, &x, y, x2)) {
        r |= 2; /* C2:41F8, C2:4205 */
    }
    return r;
}

static void follower_choose_by_delta(uint8_t *object)
{ /* C2:3FF0 */
    uint16_t dx = load16(object + 0x2E), dy = load16(object + 0x30), v;
    if (dx == 0) {
        v = 0x21; /* C2:3FF7: one leg, the column */
    } else if (dy == 0) {
        v = 0x11; /* C2:4004: one leg, the row */
    } else {
        uint16_t ax = (dx & 0x8000) ? (uint16_t)(0u - dx) : dx; /* C2:3FFB */
        uint16_t ay = (dy & 0x8000) ? (uint16_t)(0u - dy) : dy;
        v = (ay >= ax) ? 0x22 : 0x12; /* C2:400C: column first */
    }
    object[0x29] = (uint8_t)v; /* C2:4046 */
}

static void follower_take_path(uint8_t *object, int r)
{ /* 3FE3 `ASL A / TAX / JMP ($3FE8,X)` */
    if (r == 0) {
        follower_choose_by_delta(object); /* 3FF0 */
    } else if (r == 1) {
        object[0x29] = 0x22; /* C2:404C: the row path is blocked */
    } else {
        object[0x29] = 0x12; /* C2:4056: the column path is blocked */
    }
}

static void follower_decide_path(WorldAmbient *world, uint8_t *object)
{
    (void)world; /* C2:3FBC */
    uint8_t x1 = (uint8_t)(load16(object + OWOBJ_XPOS) >> 3),
            x2 = (uint8_t)(load16(vehicle_byte(world, OW_MEMBER_X)) >> 3);
    uint8_t y1 = (uint8_t)(load16(object + OWOBJ_YPOS) >> 3),
            y2 = (uint8_t)(load16(vehicle_byte(world, OW_MEMBER_Y)) >> 3);
    int r = follower_paths(world, object, x1, x2, y1,
                           y2); /* to the LEAD's cell, not the trail target */
    if (r != 3) {
        follower_take_path(object, r);
        return;
    }
    /* C2:4060, both blocked: walk the ring back from the newest-but-one entry for a point either
     * path reaches. */
    unsigned i = (unsigned)(*vehicle_byte(world, OW_TRAIL_CURSOR) - 2) & 0x1F; /* C2:4064 */
    for (int k = 16; k; k--) {                                                 /* C2:4060 */
        uint16_t tx = load16(vehicle_byte(world, OW_TRAIL_X + i)),
                 ty = load16(vehicle_byte(world, OW_TRAIL_Y + i));
        r = follower_paths(world, object, (uint8_t)(load16(object + OWOBJ_XPOS) >> 3),
                           (uint8_t)(tx >> 3), (uint8_t)(load16(object + OWOBJ_YPOS) >> 3),
                           (uint8_t)(ty >> 3));
        if (r != 3) { /* C2:409C */
            store16(object + 0x2A, (uint16_t)(tx & 0xFFF8));
            store16(object + 0x2C, (uint16_t)(ty & 0xFFF8)); /* 40C7-40D6 */
            follower_delta(object);                          /* C2:40D9 */
            follower_take_path(object, r);                   /* C2:40DF */
            return;
        }
        i = (i - 2) & 0x1F; /* 40A0 DEC A x2 / AND #001F */
    }
    follower_trail_target(world, object);
    follower_delta(object);           /* C2:40B3 */
    follower_choose_by_delta(object); /* 40B9 TDC / JMP C2:3FE3 (index 0) */
}

static int follower_board(WorldAmbient *world, uint8_t *object)
{
    switch (object[2]) {
    case 0:                                                                        /* C2:3DE5 */
        store16(object + 0x2A, load16(vehicle_byte(world, OW_MEMBER_X)) & 0xFFF8); /* C2:3DE9 */
        store16(object + 0x2C, load16(vehicle_byte(world, OW_MEMBER_Y)) & 0xFFF8);
        follower_delta(object);              /* C2:3DEC */
        follower_decide_path(world, object); /* C2:3DEF */
        if (object[0x29] & 0x20) {
            follower_step_y(object);
        } else {
            follower_step_x(object); /* C2:3DF2 */
        }
        follower_face_step(object);                /* C2:3DF5 */
        follower_walk(world, object);              /* C2:3DF8 */
        store16(object + 3, 0);                    /* C2:3DFB */
        object[2] = (object[0x29] & 0x10) ? 1 : 2; /* 3E01 BIT #10: 1 -> 3E17, else 2 -> 3E7B */
        return follower_board(world, object);
    case 1:
    case 2: { /* C2:3E17 (the row: X) / C2:3E7B (the column: Y) */
        int row = (object[2] == 1);
        if (load16(object + (row ? OWOBJ_XPOS : OWOBJ_YPOS)) !=
            load16(object + (row ? 0x2A : 0x2C))) {
            move(); /* 3E1E / 3E82 */
        } else {
            uint8_t n = (uint8_t)((object[0x29] & 0x0F) - 1); /* C2:3E2C */
            if (n) {
                object[0x29] = n;        /* C2:3E37 */
                object[2] = row ? 2 : 1; /* C2:3E3A */
                if (row) {
                    follower_step_y(object);
                } else {
                    follower_step_x(object); /* C2:3E41 */
                }
                follower_face_step(object);
                follower_walk(world, object);
            } else if (load16(object + OWOBJ_XPOS) == load16(vehicle_byte(world, OW_MEMBER_X)) &&
                       load16(object + OWOBJ_YPOS) == load16(vehicle_byte(world, OW_MEMBER_Y))) {
                vehicle_aboard(world); /* C2:3E5E */
                object[2] = 3;         /* C2:3E63 */
            } else {
                object[2] = 0;
                follower_stand(world, object);
            } /* C2:3E6E */
        }
        animate(); /* C2:3E76, C2:3EDA */
        return 0;
    }
    }
    return 0; /* C2:3EDF: aboard: not drawn */
}

/* C2:391C starts the trail at arrival. Record each completed eight-pixel
   step without resetting the ring as the native host updates the lead. */
static void walking_lead(void)
{
    enum { CELL_MASK = 7, TRAIL_MASK = 31 };
    unsigned x = rd16(OW_MEMBER_X), y = rd16(OW_MEMBER_Y);
    unsigned cursor = rd(OW_TRAIL_CURSOR) & TRAIL_MASK;

    obw16(OWOBJ_XPOS, x);
    obw16(OWOBJ_YPOS, y);
    if (!ob(2)) {
        lead_place(A, obj);
        obw(2, 1);
    } else if (!((x | y) & CELL_MASK) &&
               (x != rd16(OW_TRAIL_X + cursor) || y != rd16(OW_TRAIL_Y + cursor))) {
        cursor = (cursor + 2) & TRAIL_MASK;
        wr(OW_TRAIL_CURSOR, cursor);
        wr16(OW_TRAIL_X + cursor, x);
        wr16(OW_TRAIL_Y + cursor, y);
    }
}

/* C2:3BC2/3C39: each member waits until the lead leaves its own
   16- or 32-pixel box, then walks one cell along the recorded path. */
static void walking_follower(unsigned slot)
{
    enum { CELL = 8, SPACING = 16, ZEAL = 0x1F5 };
    int dx = (int)rd16(OW_MEMBER_X) - (int)ob16(OWOBJ_XPOS);
    int dy = (int)rd16(OW_MEMBER_Y) - (int)ob16(OWOBJ_YPOS);
    int limit = SPACING * (int)slot;

    if (!ob(2)) {
        obw16(OWOBJ_XPOS, rd16(OW_MEMBER_X));
        obw16(OWOBJ_YPOS, rd16(OW_MEMBER_Y));
        obw(OWOBJ_ATTR, (rd16(OW_LOCATION) == ZEAL ? 0xB8 : 0xA8) + slot * 2);
        obw16(0x10, slot * 32);
        obw(0x26, 0);
        obw(0x28, rd(OW_ARRIVAL) & 3);
        follower_stand(A, obj);
        obw(2, 1);
        obw16(3, 0);
    } else if (ob16(3) >= CELL) {
        if (dx < -limit || dx > limit || dy < -limit || dy > limit) {
            follower_trail_target(A, obj);
            follower_delta(obj);
            follower_decide_path(A, obj);
            if (ob(0x29) & 0x20) {
                follower_step_y(obj);
            } else {
                follower_step_x(obj);
            }
            follower_face_step(obj);
            follower_walk(A, obj);
            obw16(3, 0);
        } else if (ob(0x28) & 0x80) {
            follower_stand(A, obj);
        }
    }
    if (ob(0x28) & 0x80) {
        move();
    }
    wr16(OW_MEMBER_X + slot * 4, ob16(OWOBJ_XPOS));
    wr16(OW_MEMBER_Y + slot * 4, ob16(OWOBJ_YPOS));
    animate();
}

static void vehicle_member(unsigned slot)
{
    unsigned mode = rd(OW_VEHICLE_MODE), base = OW_MEMBER_X + slot * 4;
    if (slot >= 3 || (A->party[slot] & 0x80)) {
        return;
    }
    if (mode != rd(OW_VEHICLE_MODE_SEEN) || rd(OW_EVENT_MODE) != rd(OW_EVENT_MODE_SEEN)) {
        obw(2, 0);
    }
    if (!mode) {
        if (!slot) {
            walking_lead();
        } else {
            walking_follower(slot);
        }
        return;
    }
    if (!slot) {
        (void)lead_tick(A, obj);
        return;
    }
    if (mode == 4) {
        (void)follower_board(A, obj);
    } else if (mode == 5) {
        vehicle_leave(A, obj, 0);
    } else if (mode == 3) {
        wr16(base, rd16(OW_DACTYL_X));
        wr16(base + 2, rd16(OW_DACTYL_Y));
    }
}

static int vehicle_native(unsigned address)
{
    switch (address) {
    case 0x7BD1:
        A->vehicle_song = (uint8_t)rd(OW_SCRATCH);
        return 1;
    case 0x7BC4:
        wr(OW_SCRATCH,
           A->vehicle_global && (A->vehicle_global[STORY_ZEAL] & STORY_ZEAL_WORLD) ? 1 : 0);
        return 1;
    case 0x7B44:
        if (A->vehicle_global) {
            A->vehicle_global[STORY_LAVOS_SCENES] |= STORY_LAVOS_SCENES_WORLD;
        } else {
            ++A->skipped;
        }
        return 1;
    case 0x7B4F:
        if (A->vehicle_global) {
            A->vehicle_global[STORY_BYTE_19A] |= STORY_19A_SCENE_49;
        } else {
            ++A->skipped;
        }
        return 1;
    case 0x7C48:
    case 0x7C4F: { /* Blackbird/Lavos handoff to the field script. */
        unsigned flag = address == 0x7C48 ? STORY_LAVOS_ARRIVAL : STORY_BLACK_OMEN_STEP;
        if (A->vehicle_global) {
            A->vehicle_global[flag] = (uint8_t)rd(OW_SCRATCH);
        } else {
            ++A->skipped;
        }
        return 1;
    }
    case 0x2F0F: {
        unsigned song = vehicle_region_hold()
                            ? A->vehicle_song
                            : vehicle_region_song(rd(OW_ENTRY_X) >> 1, rd(OW_ENTRY_Y) >> 1);
        audio(0x10, song, 0xFF, 0x80);
        wr(OW_SONG, song);
        return 1;
    }
    case 0x48A9:
        epoch_pose(A, obj);
        return 1;
    case 0x48CD:
        obw16(0x14, ob16(0x14) + ((ob16(0x1C) & 0x8000) ? 0xFE00 : 0x200));
        wrap();
        return 1;
    case 0x79C8: {
        uint32_t v = ob32(0x1E) + 0x2000;
        obw32(0x1E, v);
        return 1;
    }
    default:
        return 0;
    }
}

unsigned world_ambient_vehicle_gauge_world(const WorldAmbient *a, unsigned selection)
{
    if (selection >= 7) {
        return 0;
    }
    unsigned table = (a->block.globals[OW_STORY - OW_GLOBALS] >= 0xCC ? 0x6CA5 : 0x6C97) +
                     selection * 2 - CT_WORLD_NATIVE_FIRST;
    return load16(ct_world_native_bank + table);
}

/* C2's screen manager returning from a map or menu service to its world
   engine; the time gauge's own return is world_gauge.inc's. */
static void vehicle_gauge_tick(void)
{
    WorldAmbient *a = A;
    if (!a->gauge_screen && rd(OW_SCREEN_MODE) == 7 && !rd(OW_EVENT_MODE)) {
        wr(OW_SCREEN_MODE, 1);
    }
    if (rd(OW_SCREEN_MODE) == 2 && !a->exit_pending &&
        (rd16(OW_LOCATION) & 511) != 0x1F0u + a->era) {
        a->exit_scene = (uint16_t)(rd16(OW_LOCATION) & 511);
        a->exit_flags = (uint8_t)rd(OW_ARRIVAL);
        a->exit_x = (uint8_t)rd(OW_ENTRY_X);
        a->exit_y = (uint8_t)rd(OW_ENTRY_Y);
        a->exit_pending = 1;
    }
}

unsigned world_ambient_vehicle_mode(const WorldAmbient *a)
{
    return a->transit[OW_VEHICLE_MODE - OW_TRANSIT];
}

unsigned world_ambient_place_sign(const WorldAmbient *a)
{
    if (!(a->transit[OW_ARRIVAL_CELL - OW_TRANSIT] & OW_SIGN_SHOWN)) {
        return 0;
    }
    return *world_ambient_register(a, OW_PLACE_SIGN);
}

int world_ambient_vehicle_can_board(WorldAmbient *a)
{
    unsigned x, y, scene;
    A = a;
    if (!a->active || a->intro || rd(OW_VEHICLE_MODE) || rd(OW_SCREEN_MODE) > 1 ||
        rd(OW_EVENT_MODE)) {
        return 0;
    }
    x = rd16(OW_MEMBER_X);
    y = rd16(OW_MEMBER_Y);
    scene = rd16(OW_LOCATION) & 511;
    return ((rd(OW_EPOCH_FLAGS) & 0x80) && scene == rd16(OW_EPOCH_WORLD) &&
            boxes_meet(x, y, 0x324C, rd16(OW_EPOCH_X), rd16(OW_EPOCH_Y), 0x3254)) ||
           ((rd(OW_DACTYL_FLAGS) & 0x80) && scene == 0x1F3 &&
            boxes_meet(x, y, 0x324C, rd16(OW_DACTYL_X), rd16(OW_DACTYL_Y), 0x325C));
}

/* The wreckage's place in the OBJ sheet, in tile words. */
enum { WRECK_FIRST_WORD = 256 * 8 };

/* C2:7BD8's dither, sent to OBJ tiles $E0-$E5 and $F0-$F5. */
static const uint32_t *dither_word(unsigned word)
{
    enum { FIRST_TILE = 0xE0, ROW_TILES = 16 };

    unsigned tile = word / 8 - FIRST_TILE;
    unsigned column = tile % ROW_TILES;

    if (word < FIRST_TILE * 8 || tile >= 2 * ROW_TILES || column >= CT_WORLD_DITHER_COLUMNS) {
        return 0;
    }
    return ct_world_dither_tiles + (tile / ROW_TILES * CT_WORLD_DITHER_COLUMNS + column) * 8 +
           word % 8;
}

const uint32_t *world_ambient_object_word(const WorldAmbient *a, unsigned word)
{
    unsigned pair = obj_animation_pair(word);
    if (pair < OBJ_ANIM_PAIR_COUNT && a->obj_anim_source[pair]) {
        unsigned source = (a->obj_anim_source[pair] - 1u) * OBJ_ANIM_PAIR_WORDS;
        return ct_world_obj_anim_tiles + source + word % OBJ_ANIM_PAIR_WORDS;
    }
    if (a->obj_mode == WORLD_OBJ_WRECK && word - WRECK_FIRST_WORD < CT_WORLD_WRECK_TILE_WORDS) {
        return ct_world_wreck_tiles + (word - WRECK_FIRST_WORD);
    }
    if (a->effects.dither) {
        const uint32_t *dither = dither_word(word);
        if (dither) {
            return dither;
        }
    }
    if (a->omen_tile) {
        unsigned first = (a->omen_tile - 1u) * 8u;
        if (word - first < CT_WORLD_OMEN_TILE_WORDS) {
            return ct_world_omen_tiles + (word - first);
        }
    }
    unsigned slot = 3, offset = 0, id;
    /* C2:2CC1 sends B000 to VRAM word1000: main32-tile blocks followed
       by the two private2-tile strips C2:2BCF copied to BC00/BE00. */
    if (word >= 2048 && word < 2816) {
        slot = (word - 2048) / 256;
        offset = (word - 2048) % 256;
    } else if (word >= 2816 && word < 2864) {
        slot = (word - 2816) / 16;
        offset = 1792 + (word - 2816) % 16;
    } else if (word >= 2944 && word < 2992) {
        slot = (word - 2944) / 16;
        offset = 1920 + (word - 2944) % 16;
    }
    if (slot < 3 && (id = a->party[slot]) < 7) {
        offset += id * (offset >= 1792 ? 16 : 256);
        return ct_world_party_tiles + offset;
    }
    return ct_world_ambient[a->era].obj_tiles + (word & 4095);
}

void world_ambient_vehicle_load(WorldAmbient *a, const uint8_t *system, uint8_t *global)
{
    unsigned i;
    A = a;
    a->vehicle_global = global;
    if (!a->active || a->intro) {
        return;
    }
    wr(OW_SCREEN_MODE, 1);
    wr(OW_VEHICLE_MODE, system[0x27E]);
    wr(OW_VEHICLE, system[0x28F]);
    if (rd(OW_VEHICLE_MODE) == 2 || rd(OW_VEHICLE_MODE) == 3) {
        wr(OW_VEHICLE, rd(OW_VEHICLE_MODE));
    }
    for (i = OW_EPOCH_X; i < OW_SONG; i++) {
        wr(i, system[i]);
    }
    wr(OW_GAUGE_WORLD, system[OW_GAUGE_WORLD]);
    wr(OW_GAUGE_WORLD + 1, system[OW_GAUGE_WORLD + 1]);
    wr(OW_EPOCH_FLAGS, rd(OW_EPOCH_FLAGS) & ~4u);
    wr(OW_SONG, system[SAVED_WORLD_SONG]);
    a->vehicle_song = system[SAVED_WORLD_SONG];
    load_party_palettes();
    /* A vehicle can arrive ridden from a field script; source lead modules
       then use its persistent coordinates from the very first object pass. */
    if (rd(OW_VEHICLE_MODE) == 2) {
        wr16(OW_MEMBER_X, rd16(OW_EPOCH_X));
        wr16(OW_MEMBER_Y, rd16(OW_EPOCH_Y));
    }
    if (rd(OW_VEHICLE_MODE) == 3) {
        wr16(OW_MEMBER_X, rd16(OW_DACTYL_X));
        wr16(OW_MEMBER_Y, rd16(OW_DACTYL_Y));
    }
}

void world_ambient_vehicle_store(const WorldAmbient *a, uint8_t *system)
{
    unsigned i;
    if (!a->active || a->intro) {
        return;
    }
    system[0x27E] = a->transit[OW_VEHICLE_MODE - OW_TRANSIT];
    system[0x28F] = a->transit[OW_VEHICLE - OW_TRANSIT];
    for (i = OW_EPOCH_X; i < OW_SONG; i++) {
        system[i] = a->transit[i - OW_TRANSIT];
    }
    /* The time gauge's answer is shared RAM in the original: the hangar's
       launch (location 432) reads $7E:02AF to pick the era it leaves for. */
    for (i = OW_GAUGE_WORLD; i < OW_GAUGE_WORLD + 2; i++) {
        system[i] = a->transit[i - OW_TRANSIT];
    }
    system[SAVED_WORLD_SONG] = a->vehicle_song;
}

void world_ambient_vehicle_input(WorldAmbient *a, uint16_t held, uint16_t pressed)
{
    A = a;
    wr16(OW_PAD_HELD, held);
    wr16(OW_PAD_ACTIVE, held);
    wr16(OW_PAD_PRESSED, pressed);
}
