/* The Dactyls: steering, landing and the followers' mounts. Part of world_vehicle.inc. */

static unsigned heading_step(WorldAmbient *world, unsigned *xOut)
{
    unsigned d0 = (load16(vehicle_byte(world, OW_SCRATCH + 0x0A)) -
                   load16(vehicle_byte(world, OW_SCRATCH + 0x0E))) &
                  0xFFFF; /* 229D: dy */
    unsigned a2 = (d0 & 0x8000) ? (0x10000 - d0) & 0xFFFF : d0;
    if (a2 >= 0x0200) {
        a2 = (0x10000 - ((a2 - 0x0400) & 0xFFFF)) & 0xFFFF;
        d0 = (0x10000 - d0) & 0xFFFF;
    }
    unsigned d4 = (load16(vehicle_byte(world, OW_SCRATCH + 0x08)) -
                   load16(vehicle_byte(world, OW_SCRATCH + 0x0C))) &
                  0xFFFF; /* 22C3: dx */
    unsigned a6 = (d4 & 0x8000) ? (0x10000 - d4) & 0xFFFF : d4;
    if (a6 >= 0x0300) {
        a6 = (0x10000 - ((a6 - 0x0600) & 0xFFFF)) & 0xFFFF;
        d4 = (0x10000 - d4) & 0xFFFF;
    }
    store16(vehicle_byte(world, OW_SCRATCH), (uint16_t)d0);
    store16(vehicle_byte(world, OW_SCRATCH + 0x02), (uint16_t)a2);
    store16(vehicle_byte(world, OW_SCRATCH + 0x04), (uint16_t)d4);
    a6 >>= 2;
    unsigned x = (((a2 & 0xFFFC) << 3) + a6) & 0xFFFF;
    unsigned t = vehicle_table_byte(0xF300 + x);
    store16(vehicle_byte(world, OW_SCRATCH + 0x06), (uint16_t)t);
    *xOut = x;
    if (!((d0 ^ d4) & 0x8000)) {
        return (d4 & 0x8000) ? t : 0x80 + t;
    }
    return (d4 & 0x8000) ? (0x100 - t) & 0xFFFF : (0x80 - t) & 0xFFFF;
}

static void dactyl_save_place(WorldAmbient *world, const uint8_t *object)
{
    (void)world; /* C2:5605: where a follower's Dactyl is */
    unsigned a = (object[0x24] & 1) ? OW_MATE1_X : OW_MATE2_X;
    store16(vehicle_byte(world, a), load16(object + OWOBJ_XPOS));
    store16(vehicle_byte(world, a + 2), load16(object + OWOBJ_YPOS));
}

static void dactyl_pose(WorldAmbient *world, uint8_t *object)
{
    (void)world; /* C2:5470: a follower's pose for its facing */
    if (object[0x28] == object[0x27]) {
        return;
    }
    lead_animation(object,
                   native_word(0x548C + (unsigned)((object[0x24] - 1) * 4 + object[0x28])) & 0xFF);
}

static void dactyl_toward(WorldAmbient *world, uint8_t *object)
{
    unsigned dx = (load16(object + 0x2A) - load16(object + OWOBJ_XPOS)) & 0xFFFF;
    store16(vehicle_byte(world, OW_SCRATCH + 0x08), (uint16_t)dx);
    unsigned ax = (dx & 0x8000) ? (0x10000 - dx) & 0xFFFF : dx;
    ax = ((ax & 0xFF) << 8) | (ax >> 8); /* C2:53E6 */
    stop_object(object);
    store16(object + 0x1B, (uint16_t)(ax / 0x30));
    unsigned dy = (load16(object + 0x2C) - load16(object + OWOBJ_YPOS)) & 0xFFFF;
    store16(vehicle_byte(world, OW_SCRATCH + 0x0A), (uint16_t)dy);
    unsigned ay = (dy & 0x8000) ? (0x10000 - dy) & 0xFFFF : dy;
    ay = ((ay & 0xFF) << 8) | (ay >> 8);
    if (dx & 0x8000) {
        negate_step(object + 0x1A, object + 0x1C); /* C2:5429 */
    }
    store16(object + 0x1F, (uint16_t)(ay / 0x30));
    if (dy & 0x8000) {
        negate_step(object + 0x1E, object + 0x20); /* C2:5436 */
    }
}

static int dactyl_steer(WorldAmbient *world, uint8_t *object)
{
    stop_object(object);
    store16(vehicle_byte(world, OW_SCRATCH + 0x08), load16(object + OWOBJ_XPOS));
    store16(vehicle_byte(world, OW_SCRATCH + 0x0A), load16(object + OWOBJ_YPOS));
    store16(vehicle_byte(world, OW_SCRATCH + 0x0C), load16(object + 0x2A));
    store16(vehicle_byte(world, OW_SCRATCH + 0x0E), load16(object + 0x2C));
    unsigned x, h = heading_step(world, &x);
    store16(vehicle_byte(world, OW_SCRATCH + 0x08), (uint16_t)h);
    if (!x) {
        return 0;
    }
    store16(object + 0x1B, (uint16_t)(heading_sine(h + 0x40) << 2));
    store16(object + 0x1F, (uint16_t)(heading_sine(h) << 2));
    if (object[0x1C] & 0x80) {
        object[0x1D] = 0xFF;
    }
    if (object[0x20] & 0x80) {
        object[0x21] = 0xFF;
    }
    return 1;
}

static void dactyl_cap_speed(WorldAmbient *world, uint8_t *object)
{
    for (int ax = 0; ax < 2; ax++) {
        uint8_t *fr = object + (ax ? 0x1E : 0x1A);
        uint8_t *in = object + (ax ? 0x20 : 0x1C);
        int neg = (load16(in) & 0x8000) != 0;
        unsigned whole = load16(in);
        if (neg) {
            unsigned f = (~load16(fr) & 0xFFFF) + 1;
            whole = ((~load16(in) & 0xFFFF) + (f >> 16)) & 0xFFFF;
        }
        store16(vehicle_byte(world, OW_SCRATCH + 0x08), (uint16_t)whole);
        store16(vehicle_byte(world, OW_SCRATCH + 0x0A), (uint16_t)neg);
        unsigned d = (load16(object + (ax ? 0x2C : 0x2A)) -
                      load16(object + (ax ? OWOBJ_YPOS : OWOBJ_XPOS))) &
                     0xFFFF;
        if (d & 0x8000) {
            d = (0x10000 - d) & 0xFFFF;
        }
        if (d >= (ax ? 0x0200u : 0x0300u)) {
            d = (0x10000 - ((d - 0x0400) & 0xFFFF)) & 0xFFFF;
        }
        if (d < whole) {
            store16(in, (uint16_t)d);
            store16(fr, 0);
            if (neg) {
                negate_step(fr, in);
            }
        }
    }
}

static void dactyl_properties(WorldAmbient *world, uint8_t *object, unsigned px, unsigned py)
{
    int x = (int)(px >> 3), y = (int)(py >> 3), xm = x - 1 < 0 ? 0xBF : x - 1;
    object[0x22] = world_ambient_property(world, xm, (y - 1) & 0x7F);
    object[0x23] = world_ambient_property(world, x, (y - 1) & 0x7F);
    object[0x24] = world_ambient_property(world, xm, y);
    object[0x25] = world_ambient_property(world, x, y);
    store16(vehicle_byte(world, OW_SCRATCH + 0x08), (uint16_t)x);
    store16(vehicle_byte(world, OW_SCRATCH + 0x0A), (uint16_t)y);
}

static int dactyl_tick(WorldAmbient *world, uint8_t *object)
{
    for (;;) {
        switch (object[2]) {
        case 0: /* C2:4CDA */
            store16(object + OWOBJ_XPOS, load16(vehicle_byte(world, OW_DACTYL_X)));
            store16(object + OWOBJ_YPOS, load16(vehicle_byte(world, OW_DACTYL_Y)));
            store16(object + OWOBJ_XFRAC, 0);
            store16(object + OWOBJ_YFRAC, 0);
            store16(object + 0x10, 0);
            /* Native cold entry rebuilds the source terrain probes before input.
               Otherwise the spawn parameter at+24 survives as a false landing
               obstruction until the first directional flight step refreshes it. */
            dactyl_properties(world, object, load16(object + OWOBJ_XPOS),
                              load16(object + OWOBJ_YPOS));
            object[0x28] = object[0x27] = 0x01;
            if (!(*vehicle_byte(world, OW_DACTYL_FLAGS) & 0x40)) {
                object[2]++;
                object[OWOBJ_ATTR] = 0xA8;
                *vehicle_byte(world, OW_DACTYL_ALOFT) = 0;
                lead_animation(object, 0x24);
            } else {
                object[2] = 3;
                object[OWOBJ_ATTR] = 0xB8;
                *vehicle_byte(world, OW_DACTYL_ALOFT) = 1;
                lead_animation(object, native_word(0x5047 + 1) & 0xFF);
            }
            animate();
            return 0;
        case 1: /* C2:4D37: parked */
            if (*vehicle_byte(world, OW_VEHICLE_MODE) != 3) {
                animate();
                return 0;
            }
            *vehicle_byte(world, OW_DACTYL_FLAGS) |= 0x40;
            object[2]++;
            dactyl_properties(world, object, load16(object + OWOBJ_XPOS),
                              load16(object + OWOBJ_YPOS)); /* C2:4D59 */
            store16(object + 0x1E, 0x8000);
            store16(object + 0x20, 0xFFFF);
            store16(object + 0x1A, 0);
            store16(object + 0x1C, 0);
            store16(object + 3, 0);
            lead_animation(object, 0x29);
            __attribute__((fallthrough)); /* FALLTHROUGH: 4D79 */
        case 2:                           /* C2:4D79: the lift-off */
            if (object[3] == 0x08) {
                object[OWOBJ_ATTR] = 0xB8;
            }
            if (object[3] < 0x30) {
                move();
                animate();
                return 0;
            }
            object[2]++;
            *vehicle_byte(world, OW_DACTYL_ALOFT) = 1;
            store16(object + OWOBJ_YPOS, (uint16_t)(load16(object + OWOBJ_YPOS) + 0x0018));
            stop_object(object);
            store16(object + 3, 0);
            lead_animation(object, 0x25);
            *vehicle_byte(world, OW_ARRIVAL) =
                (uint8_t)((*vehicle_byte(world, OW_ARRIVAL) & 0xFC) | object[0x28]);
            __attribute__((fallthrough)); /* FALLTHROUGH: 4DCF */
        case 3: {                         /* C2:4DCF: aloft, the pad */
            if (*vehicle_byte(world, OW_SCREEN_MODE) != 1) {
                animate();
                return 0;
            }
            unsigned pad = load16(vehicle_byte(world, OW_PAD_ACTIVE));
            if (!pad) {
                animate();
                return 0;
            }
            if ((pad & 0x0080) /* C2:4E20: A -- down, if it may */
                && !((load16(object + 0x22) | load16(object + 0x24) | load16(object + 0x2E)) &
                     0x0707) &&
                (load16(object + 0x22) & 0x0404) != 0x0404 /* C2:39AE: not an entrance */
                &&
                !((*vehicle_byte(world, OW_EPOCH_FLAGS) & 0x80) &&
                  load16(vehicle_byte(world, OW_LOCATION)) ==
                      load16(vehicle_byte(world, OW_EPOCH_WORLD)) /* C2:48E8: not onto the Epoch */
                  && boxes_meet(load16(vehicle_byte(world, OW_DACTYL_X)),
                                load16(vehicle_byte(world, OW_DACTYL_Y)), 0x494E,
                                load16(vehicle_byte(world, OW_EPOCH_X)),
                                load16(vehicle_byte(world, OW_EPOCH_Y)), 0x4946))) {
                unsigned x = (load16(object + OWOBJ_XPOS) >> 3) & 0xFF,
                         y = (load16(object + OWOBJ_YPOS) >> 3) &
                             0xFF; /* C6/E74E: x 00-0D, y 00-33 */
                int inside = x < 0x0E && y < 0x34;
                if (!inside) {
                    store16(object + 0x1A, 0);
                    store16(object + 0x1C, 0);
                    store16(object + 0x1E, 0x8000);
                    store16(object + 0x20, 0);
                    store16(object + 3, 0);
                    store16(object + OWOBJ_YPOS, (uint16_t)(load16(object + OWOBJ_YPOS) + 0xFFE8));
                    lead_animation(object, 0x29);
                    object[0x28] = 0x01;
                    *vehicle_byte(world, OW_ARRIVAL) =
                        (uint8_t)((*vehicle_byte(world, OW_ARRIVAL) & 0xFC) | 1);
                    *vehicle_byte(world, OW_DACTYL_ALOFT) = 0;
                    *vehicle_byte(world, OW_DACTYL_FLAGS) |= 0x20;
                    object[2] = 5;
                    animate();
                    return 0;
                }
            }
            if (pad & 0x0040) {
                *vehicle_byte(world, OW_SCREEN_MODE) = 0x05;
                animate();
                return 0;
            } /* C2:4EBE */
            if (pad & 0x0004) {
                *vehicle_byte(world, OW_SCREEN_MODE) = 0x06;
                animate();
                return 0;
            } /* C2:4EC8 */
            int dir = (pad & 0x0800)   ? 0
                      : (pad & 0x0400) ? 1
                      : (pad & 0x0200) ? 2
                      : (pad & 0x0100) ? 3
                                       : -1;
            if (dir < 0) {
                animate();
                return 0;
            }
            store16(vehicle_byte(world, OW_SCRATCH + 0x08), (uint16_t)dir); /* C2:4EE2 */
            store16(object + 0x1C, (uint16_t)native_word(0x5037 + 4 * (unsigned)dir));
            store16(object + 0x20, (uint16_t)native_word(0x5039 + 4 * (unsigned)dir));
            store16(object + 0x1A, 0);
            store16(object + 0x1E, 0);
            if (object[0x28] != dir) {
                object[0x28] = (uint8_t)dir;
                *vehicle_byte(world, OW_ARRIVAL) =
                    (uint8_t)((*vehicle_byte(world, OW_ARRIVAL) & 0xFC) | dir);
                lead_animation(object, native_word(0x5047 + (unsigned)dir) & 0xFF);
            }
            { /* C2:4F21, C2:3A56, C2:3A8F: the next cell */
                unsigned tx = load16(object + OWOBJ_XPOS), ty = load16(object + OWOBJ_YPOS);
                int16_t vx = (int16_t)load16(object + 0x1C), vy = (int16_t)load16(object + 0x20);
                if (vx) {
                    tx += vx > 0 ? 8 : 0xFFF8;
                }
                if (vy) {
                    ty += vy > 0 ? 8 : 0xFFF8;
                }
                tx &= 0xFFFF;
                if (tx & 0x8000) {
                    tx = (tx + 0x600) & 0xFFFF;
                } else if (tx >= 0x600) {
                    tx -= 0x600;
                }
                store16(object + 0x2A, (uint16_t)tx);
                store16(object + 0x2C, (uint16_t)(ty & 0x3FF));
            }
            dactyl_properties(world, object, load16(object + 0x2A),
                              load16(object + 0x2C)); /* C2:4F31 */
            if ((object[0x22] & 3) == 3 || (object[0x23] & 3) == 3 || (object[0x24] & 3) == 3 ||
                (object[0x25] & 3) == 3) { /* 4F34: a cliff */
                stop_object(object);
                dactyl_properties(world, object, load16(object + OWOBJ_XPOS),
                                  load16(object + OWOBJ_YPOS));
                animate();
                return 0;
            }
            *vehicle_byte(world, OW_FLIGHT_LATCH) = 0;
            object[2]++;
        }
            __attribute__((fallthrough)); /* FALLTHROUGH: 4F7E */
        case 4:                           /* C2:4F7E: the step */
            move();
            vehicle_scroll(0, load16(object + 0x1C));
            vehicle_scroll(1, load16(object + 0x20));
            vehicle_camera_step(object);
            animate();
            store16(vehicle_byte(world, OW_DACTYL_X), load16(object + OWOBJ_XPOS));
            store16(vehicle_byte(world, OW_DACTYL_Y), load16(object + OWOBJ_YPOS));
            if (load16(object + OWOBJ_XPOS) == load16(object + 0x2A) &&
                load16(object + OWOBJ_YPOS) == load16(object + 0x2C)) {
                store16(object + 2, 0x0003);
            }
            return 0;
        case 5: /* C2:4FEB: the landing */
            if (object[3] == 0x20) {
                object[OWOBJ_ATTR] = 0xA8;
            }
            if (object[3] < 0x31) {
                move();
                animate();
                return 0;
            }
            *vehicle_byte(world, OW_DACTYL_FLAGS) &= (uint8_t)~0x60; /* C2:500D */
            object[2] = 1;
            lead_animation(object, 0x24);
            stop_object(object);
            store16(object + 3, 0);
            animate();
            return 0;
        default:
            return 0;
        }
    }
}

static int dactyl_shadow_tick(WorldAmbient *world, uint8_t *object)
{
    if (object[2] == 0) {
        object[2]++;
        object[OWOBJ_ATTR] = 0xB0;
        object[0x10] = 0;
        object[0x11] = 0;
    } /* C2:5058 */
    unsigned k = (unsigned)*vehicle_byte(world, OW_DACTYL_ALOFT) * 4; /* C2:5068: C2:508F[$1BF0] */
    store16(object + OWOBJ_YPOS,
            (uint16_t)(native_word(0x508F + k) + load16(vehicle_byte(world, OW_DACTYL_Y))));
    store16(object + OWOBJ_XPOS, load16(vehicle_byte(world, OW_DACTYL_X)));
    lead_animation(object, native_word(0x5091 + k) & 0xFF);
    animate();
    return 0;
}

static int dactyl_mate_tick(WorldAmbient *world, uint8_t *object)
{
    int slot1 = (object[0x24] == 1);
    for (;;) {
        switch (object[2]) {
        case 0: /* C2:50AC */
            store16(object + OWOBJ_XPOS, load16(vehicle_byte(world, OW_DACTYL_X)));
            store16(object + OWOBJ_YPOS, load16(vehicle_byte(world, OW_DACTYL_Y)));
            store16(object + OWOBJ_XFRAC, 0);
            store16(object + OWOBJ_YFRAC, 0);
            store16(object + 0x10, 0);
            object[0x28] = object[0x27] = 0x01;
            object[OWOBJ_ATTR] = slot1 ? 0xAA : 0xAC;
            if (!(*vehicle_byte(world, OW_DACTYL_FLAGS) & 0x40)) {
                object[2]++;
                lead_animation(object, 0x24);
                return 0;
            } /* (no tick: under the lead's) */
            object[2] = 3;
            object[OWOBJ_ATTR] |= 0x30;
            object[0x27] = 0xFF;
            dactyl_pose(world, object);
            dactyl_save_place(world, object);
            animate();
            return 0;
        case 1: /* C2:5110 */
            if (*vehicle_byte(world, OW_VEHICLE_MODE) != 3) {
                return 0;
            }
            object[2]++;
            store16(object + 3, 0);
            store16(object + 0x1C, slot1 ? 0x0000 : 0xFFFF);
            store16(object + 0x1A, 0x8000); /* up and out, half a pixel sideways */
            store16(object + 0x20, 0xFFFF);
            store16(object + 0x1E, 0);
            lead_animation(object, slot1 ? 0x6F : 0x74);
            __attribute__((fallthrough)); /* FALLTHROUGH: 514C */
        case 2:                           /* C2:514C: the lift-off */
            if (object[3] == 0x08) {
                object[OWOBJ_ATTR] |= 0x30;
            }
            if (object[3] < 0x30) {
                move();
                dactyl_save_place(world, object);
                animate();
                return 0;
            }
            object[2]++;
            object[OWOBJ_ATTR] |= 0x30;
            store16(object + OWOBJ_YPOS, (uint16_t)(load16(object + OWOBJ_YPOS) + 0x0018));
            stop_object(object);
            store16(object + 3, 0);
            object[0x27] = 0xFF;
            dactyl_pose(world, object);
            __attribute__((fallthrough)); /* FALLTHROUGH: 51A5 */
        case 3:                           /* C2:51A5: the formation */
            if (*vehicle_byte(world, OW_DACTYL_FLAGS) &
                0x20) { /* the lead's Dactyl is landing: in under it */
                object[2] = 5;
                object[3] = 0;
                object[0x22] = 0;
                store16(object + OWOBJ_YPOS, (uint16_t)(load16(object + OWOBJ_YPOS) + 0xFFE8));
                store16(object + 0x2A, load16(vehicle_byte(world, OW_DACTYL_X)));
                store16(object + 0x2C, load16(vehicle_byte(world, OW_DACTYL_Y))); /* C2:5361 */
                dactyl_toward(world, object);                                     /* C2:53D3 */
                object[0x27] = *vehicle_byte(
                    world, OW_BG2_SCROLL_Y); /* C2:51CD: absolute: the scroll shadow */
                object[0x28] = 0x01;
                lead_animation(object, slot1 ? 0x6F : 0x74);
                animate();
                return 0;
            }
            { /* C2:531D: its place, from the lead's facing */
                unsigned i = ((((unsigned)(*vehicle_byte(world, OW_ARRIVAL) & 3) << 1) |
                               (unsigned)((object[0x24] - 1) & 1))
                              << 2);
                unsigned x =
                    (native_word(0x543C + i) + load16(vehicle_byte(world, OW_DACTYL_X))) & 0xFFF8;
                if (x & 0x8000) {
                    x = (x + 0x0600) & 0xFFFF;
                } else if (x >= 0x0600) {
                    x -= 0x0600;
                }
                store16(object + 0x2A, (uint16_t)x);
                store16(object + 0x2C, (uint16_t)((native_word(0x543E + i) +
                                                   load16(vehicle_byte(world, OW_DACTYL_Y))) &
                                                  0x03F8));
            }
            if (dactyl_steer(world,
                             object)) { /* C2:5374, then C2:545C: the facing of the heading */
                *vehicle_byte(world, OW_SCRATCH + 0x09) = 0;
                object[0x27] = object[0x28];
                object[0x28] = vehicle_table_byte(0xF700 + *vehicle_byte(world, OW_SCRATCH + 0x08));
            } else {
                stop_object(object);
                object[0x27] = object[0x28];
                object[0x28] = (uint8_t)(*vehicle_byte(world, OW_ARRIVAL) & 3);
            }
            dactyl_pose(world, object);
            object[2]++;
            object[3] = 0;
            __attribute__((fallthrough)); /* FALLTHROUGH: 5227 */
        case 4:                           /* C2:5227: four frames on that heading */
            if (object[3] >= 4) {
                object[2]--;
                continue;
            } /* C2:5243 */
            dactyl_cap_speed(world, object);
            move();
            dactyl_save_place(world, object);
            animate();
            return 0;
        case 5: /* C2:5249: the landing */
            if (object[3] < 0x31) {
                move();
                dactyl_save_place(world, object);
                animate();
                return 0;
            }
            object[2] = 1;
            object[OWOBJ_ATTR] = (uint8_t)((object[OWOBJ_ATTR] & 0xCF) | 0x20);
            store16(object + OWOBJ_XFRAC, 0);
            store16(object + OWOBJ_YFRAC, 0);
            stop_object(object);
            animate();
            return 0;
        default:
            return 0;
        }
    }
}

static int dactyl_mate_shadow_tick(WorldAmbient *world, uint8_t *object)
{
    int slot1 = (object[0x24] == 1);
    for (;;) {
        switch (object[2]) {
        case 0: /* C2:54A7 */
            object[OWOBJ_ATTR] = 0xB0;
            if (*vehicle_byte(world, OW_DACTYL_FLAGS) & 0x40) {
                object[2] = 3;
                lead_animation(object, 0x1F);
                store16(object + OWOBJ_XPOS,
                        load16(vehicle_byte(world, (slot1 ? OW_MATE1_X : OW_MATE2_X))));
                store16(object + OWOBJ_YPOS,
                        (uint16_t)(load16(vehicle_byte(world, (slot1 ? OW_MATE1_Y : OW_MATE2_Y))) +
                                   0x0030));
                store16(object + 0x10, 0);
                return 0;
            }
            object[2]++;
            store16(object + OWOBJ_XPOS, load16(vehicle_byte(world, OW_DACTYL_X)));
            store16(object + OWOBJ_YPOS,
                    (uint16_t)(load16(vehicle_byte(world, OW_DACTYL_Y)) + 0xFFE8));
            store16(object + 0x10, 0);
            lead_animation(object, 0x4E);
            __attribute__((fallthrough)); /* FALLTHROUGH: 550E */
        case 1:                           /* C2:550E */
            if (*vehicle_byte(world, OW_VEHICLE_MODE) != 3) {
                return 0;
            }
            object[2]++;
            object[3] = 0;
            store16(object + 0x1C, slot1 ? 0x0000 : 0xFFFF);
            store16(object + 0x1A, 0x8000);
            store16(object + 0x1E, 0x8000);
            store16(object + 0x20, 0xFFFF);
            __attribute__((fallthrough)); /* FALLTHROUGH: 5542 */
        case 2:                           /* C2:5542 */
            if (object[3] < 0x30) {
                move();
                animate();
                return 0;
            }
            object[2]++;
            store16(object + OWOBJ_YPOS, (uint16_t)(load16(object + OWOBJ_YPOS) + 0x0030));
            lead_animation(object, 0x1F);
            __attribute__((fallthrough)); /* FALLTHROUGH: 556D */
        case 3:                           /* C2:556D */
            if (*vehicle_byte(world, OW_DACTYL_FLAGS) & 0x20) {
                object[2] = 4;
                object[3] = 0;
                store16(object + 0x2A, load16(vehicle_byte(world, OW_DACTYL_X)));
                store16(object + 0x2C,
                        (uint16_t)(load16(vehicle_byte(world, OW_DACTYL_Y)) + 0xFFE8));
                store16(object + OWOBJ_YPOS, (uint16_t)(load16(object + OWOBJ_YPOS) + 0xFFD0));
                dactyl_toward(world, object);
                lead_animation(object, 0x4E);
                animate();
                return 0;
            }
            store16(object + OWOBJ_XPOS,
                    load16(vehicle_byte(world, (slot1 ? OW_MATE1_X : OW_MATE2_X)))); /* C2:55A7 */
            store16(object + OWOBJ_YPOS,
                    (uint16_t)(load16(vehicle_byte(world, (slot1 ? OW_MATE1_Y : OW_MATE2_Y))) +
                               0x0018));
            wrap();
            animate();
            return 0;
        case 4: /* C2:55D1 */
            if (object[3] < 0x31) {
                move();
                animate();
                return 0;
            }
            object[2] = 1;
            store16(object + OWOBJ_XFRAC, 0);
            store16(object + OWOBJ_YFRAC, 0);
            stop_object(object);
            animate();
            return 0;
        default:
            return 0;
        }
    }
}

static const uint8_t kLeadStandId[4] = {3, 0, 6, 9};
static const uint8_t kLeadWalkId[8] = {4, 5, 1, 2, 7, 8, 10, 11};
