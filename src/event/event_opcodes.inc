/* The opcode dispatcher (table C0:5D6E). Part of event_vm.c. */

/* One bounded visit. Return 1 means the original handler yielded. */
static __attribute__((optimize("O2"))) int step(EventVm *v, unsigned o, int init,
                                                unsigned *visit_budget)
{
    EventThread *s = v->threads + o;
    EventActor *a = v->actors + o;
    const uint8_t *b = s->builtin ? v->party_code : v->program->body;
    unsigned bias = s->builtin ? 0x16ff : 0,
             limit = s->builtin ? sizeof(v->party_code) : v->program->size;
    unsigned p = s->pc, op, n, q, x, y, z, t, i;
    uint32_t arg;
    int value, tx, ty, animating, legged;

    enum { FIRST_DS_BONUS_SCENE = 532 };

    unsigned ds = !s->builtin && v->program->scene >= FIRST_DS_BONUS_SCENE &&
                  v->program->scene <= CT_ARENA_SCENE &&
                  dream_event_program(v->program->scene) == v->program;
    unsigned arena = ds && v->scene == CT_ARENA_SCENE;
    unsigned eclipse_access =
        !s->builtin && p >= CT_DREAM_END_OF_TIME_PC && v->scene == CT_END_OF_TIME_SCENE;
    if (eclipse_access) {
        enum { BUCKET_LAVOS = 1, BUCKET_ECLIPSE = 2 };

        ds = 1;
        if (o == CT_DREAM_GASPAR_OBJECT) {
            b = ct_dream_gaspar_script;
            limit = ct_dream_gaspar_script_size;
            bias = CT_DREAM_END_OF_TIME_PC + CT_DREAM_WARNING_PC;
        } else {
            b = ct_dream_bucket_script;
            limit = ct_dream_bucket_script_size;
            bias = CT_DREAM_END_OF_TIME_PC + CT_DREAM_BUCKET_CHOICE_PC;
        }
        if (p == CT_DREAM_END_OF_TIME_PC + CT_DREAM_BUCKET_BRANCH_PC) {
            if (a->result == BUCKET_LAVOS) {
                /* Resume the original bucket trip after its confirmation. */
                s->pc = CT_END_OF_TIME_LAVOS_BRANCH_PC;
                return 0;
            }
            p = CT_DREAM_END_OF_TIME_PC + (a->result == BUCKET_ECLIPSE
                                               ? CT_DREAM_BUCKET_TUNNEL_ENTRY_PC
                                               : CT_DREAM_BUCKET_RETURN_PC);
        } else if (p == CT_DREAM_END_OF_TIME_PC + CT_DREAM_BUCKET_TUNNEL_BRANCH_PC) {
            /* The destination is the same on both source branches. The
               imported tunnel starts at the existing SNES bucket scene. */
            p = CT_DREAM_END_OF_TIME_PC + CT_DREAM_BUCKET_TUNNEL_DEST_PC;
        }
    }
    p -= bias;
    if (p >= limit) {
        s->active = 0;
        return 1;
    }
    op = b[p];
    n = ds ? dream_vm_length(b, p, limit) : lengths[op];
    if (!n) {
        fail(v, o, p + bias, op);
        return 1;
    }
    if (n > 1 && p + 1 >= limit) {
        fail(v, o, p + bias, op);
        return 1;
    }
    if (!ds && op == 0x88) {
        if (p + 2 > limit || ((b[p + 1] & 0xF0) == 0x80 && p + 4 > limit)) {
            fail(v, o, p + bias, op);
            return 1;
        }
        n = oplen(b, p);
    } else if (!ds && (op == 0x2E || op == 0x4E || op == 0xF1 || op == 0xFF)) {
        unsigned need = op == 0x4E ? 6 : 2;
        if (p + need > limit) {
            fail(v, o, p + bias, op);
            return 1;
        }
        if (op == 0x2E && (b[p + 1] & 0x80) && p + 5 > limit) {
            fail(v, o, p + bias, op);
            return 1;
        }
        n = oplen(b, p);
    }
    if ((op == 0x4E && n < (ds ? 5u : 6u)) || p + n > limit) {
        fail(v, o, p + bias, op);
        return 1;
    }
    q = p + n;
    x = n > 1 ? b[p + 1] : 0;
    y = n > 2 ? b[p + 2] : 0;
    z = n > 3 ? b[p + 3] : 0;
    v->instructions++;
    if (init && (op == 0 || op == 0xAF || op == 0xB0 || op == 0xB1 || op == 0xB2)) {
        s->pc = (uint16_t)((op == 0 ? q : p) + bias);
        return 1;
    }
    if (arena && op == 0xFD) {
        if (x == 0) {
            /* Atel667:0361, ARM9:0204CB1C publishes the home monster. */
            uint8_t *service = v->system + CT_ARENA_SERVICE_OFFSET;
            unsigned origin = service[CT_ARENA_SERVICE_ENTRY] & CT_ARENA_ORIGIN_MASK;
            zero(service, CT_ARENA_SERVICE_BYTES);
            service[CT_ARENA_SERVICE_ENTRY] = (uint8_t)(origin ? origin : CT_ARENA_FIELD_ORIGIN);
            arena_refresh(v->system);
            s->pc = (uint16_t)q;
            return 0;
        }
        if (x == 1) {
            /* Atel667:0A79 and 0B6E return from the title's Arena session. */
            v->special_active = 6;
            v->special_arg = 2;
            return 1;
        }
    }
    if (ds && op == 0xFC) {
        /* Overlay04:021275E4 adds x+1 to the remaining dispatch count.
           The scheduler at 02122254 consumes one count for this opcode. */
        if (visit_budget) {
            *visit_budget = (uint8_t)(*visit_budget + x + 1);
        }
        s->pc = (uint16_t)q;
        return 0;
    }
    if (ds && (op == 0x3D || op == 0x3E)) {
        /* Overlay04:02127714/021277C4 copy a byte between a local word
           and the field service page at 0207458B. */
        unsigned service_index = op == 0x3D ? y : x;
        unsigned local_slot = op == 0x3D ? x : y;
        if (service_index >= (arena ? CT_ARENA_SERVICE_BYTES : CT_DREAM_SERVICE_BYTES)) {
            fail(v, o, p, op);
            return 1;
        }
        unsigned page_offset = arena ? CT_ARENA_SERVICE_OFFSET : CT_DREAM_SERVICE_OFFSET;
        if (op == 0x3D) {
            v->system[page_offset + service_index] = v->local[local_slot * 2];
        } else {
            v->local[local_slot * 2] = v->system[page_offset + service_index];
        }
        s->pc = (uint16_t)q;
        return 0;
    }
    if (ds && op == 0x70) {
        /* Overlay04:02126F00 reads the roster through ARM9:0202A834. */
        enum { ACTIVE_PARTY_OFFSET = 0x2980, ROSTER_CAPACITY = 9 };

        if (x >= ROSTER_CAPACITY) {
            fail(v, o, p, op);
            return 1;
        }
        v->local[y * 2] = v->system[ACTIVE_PARTY_OFFSET + x];
        s->pc = (uint16_t)q;
        return 0;
    }
    if (ds && op == 0x79) {
        /* Overlay04:02126F58 checks an inclusive rectangle in field tiles. */
        unsigned object = x / 2;
        if (object >= v->actor_count) {
            fail(v, o, p, op);
            return 1;
        }
        unsigned tile_x = (uint16_t)v->actors[object].fixed_x >> 8;
        unsigned tile_y = (uint16_t)v->actors[object].fixed_y >> 8;
        if (tile_x < y || tile_x > y + b[p + 4] || tile_y < z || tile_y > z + b[p + 5]) {
            q = p + 6 + b[p + 6];
        }
        s->pc = (uint16_t)q;
        return 0;
    }
    if (ds && (op == 0x3A || op == 0x45 || op == 0x46)) {
        if (arena) {
            if (y >= CT_ARENA_SERVICE_BYTES) {
                fail(v, o, p, op);
                return 1;
            }
            uint8_t *service = v->system + CT_ARENA_SERVICE_OFFSET + y;
            if (op == 0x3A) {
                *service = (uint8_t)x;
                if (y == CT_ARENA_SERVICE_SPECIES && x <= CT_ARENA_STARTER_COUNT) {
                    arena_adopt(v->system, x);
                }
            } else {
                unsigned bit = 1u << (x & 7);
                *service = (uint8_t)(op == 0x45 ? *service | bit : *service & ~bit);
                if (y == CT_ARENA_SERVICE_STABLE && (bit & CT_ARENA_TUTORIAL_FLAGS)) {
                    v->system[CT_ARENA_STABLE_FLAGS] = *service & CT_ARENA_TUTORIAL_FLAGS;
                }
            }
            s->pc = (uint16_t)q;
            return 0;
        }
        unsigned source_pc = eclipse_access ? p + bias - CT_DREAM_END_OF_TIME_PC : p;
        value =
            dream_service_write(v->system, v->program->script, source_pc, op, x, y,
                                !v->global[STORY_BATTLE_LOST], v->global[CT_DREAM_PORTAL_OFFSET]);
        if (value < 0) {
            fail(v, o, p, op);
            return 1;
        }
        if (value == 13) {
            event_register_ending(v, 13);
            (void)save_record_collection(save_active_slot(), v->system + 0x2F00);
            save_completion_offer(1);
            v->special_active = 6;
            v->special_arg = 2;
        }
        s->pc = (uint16_t)(q + bias);
        return value == 13;
    }
    if (ds && op == 0x6E) {
        t = arena ? (x < CT_ARENA_SERVICE_BYTES ? v->system[CT_ARENA_SERVICE_OFFSET + x] : 0)
                  : dream_service_read(v->system, x);
        value = z == 0   ? t == y
                : z == 1 ? t != y
                : z == 2 ? t > y
                : z == 3 ? t < y
                : z == 4 ? t >= y
                : z == 5 ? t <= y
                : z == 6 ? (t & y) != 0
                : z == 7 ? (t || y)
                         : 0;
        if (z > 7) {
            fail(v, o, p, op);
            return 1;
        }
        s->pc = (uint16_t)(value ? q : p + 4 + b[p + 4]);
        return 0;
    }
    /* These DS services have different address/item/text ABIs. Reject until
       their adapters are admitted; never dispatch short operands through an
       original handler that reads or writes beyond the source instruction. */
    if (ds && op == 0x88 && (x >> 4) == 8) {
        unsigned colors, first = x & 15, row = a->palette;
        const uint16_t *source = dream_actor_palette(y, &colors);
        if (!source || row >= v->palette_count || first + colors > 16) {
            fail(v, o, p, op);
            return 1;
        }
        memcpy(v->palettes[row].colors + first, source, colors * 2);
        memcpy(palette_base(v, row) + first, source, colors * 2);
        ++v->palettes[row].revision;
        s->pc = (uint16_t)q;
        return 0;
    }
    if (ds && op == 0x93) {
        /* DS overlay 4 021271DC: 94 with the object read from a local. */
        op = 0x94;
        x = v->local[x * 2];
    }
    if (ds && op == 0x9B) {
        /* DS overlay 4 02127240: E7 with the tile read from two locals, one
           row lower. */
        op = 0xE7;
        x = v->local[x * 2];
        y = (uint8_t)(v->local[y * 2] + 1);
    }
    if (ds && op == 0xA2) {
        /* DS overlay 16 0219BE70 copies a rectangle of the lower screen's
           map. The area map here is drawn from the room's collision. */
        s->pc = (uint16_t)(q + bias);
        return 0;
    }
    if (ds && op == 0xA3) {
        s->pc = (uint16_t)(q + bias);
        return 0;
    }
    if (ds && op == 0xBF) {
        s->pc = (uint16_t)(q + bias);
        if (x / 2 < v->actor_count) {
            abandon_function(v, x / 2);
        }
        return 0;
    }
    if (ds && op == 0x2E && (x >> 4) == 8) {
        fail(v, o, p, op);
        return 1;
    }
    switch (op) {
    case 0x00:
        return !resume_interrupted(s);
    case 0xAF:
        v->field_dispatch_mask[o >> 5] |= 1u << (o & 31);
        s->pc = (uint16_t)(q + bias);
        return 1;
    case 0xB0:
        v->field_dispatch_mask[o >> 5] |= 1u << (o & 31);
        return 1;
    case 0xB2:
        return 1;
    case 0xB1:
        s->pc = (uint16_t)(q + bias);
        return 1;
    case 0x02:
    case 0x03:
    case 0x04:
    case 0x05:
    case 0x06:
    case 0x07:
        t = op >= 5 ? slot(v, x) : x / 2;
        if ((op == 4 || op == 7) && s->wait_object != 0xFF) {
            /* C0:61A7: a set latch re-reads this instruction's own target and
               priority. Removed/paused targets, or one now below the requested
               priority, end the wait (C0:61D8 clears the latch). */
            if (t < v->actor_count && !(v->system[0x1100 + t * 2] & 0x80) &&
                !(v->system[0x1000 + t * 2] & 0x80) && v->threads[t].active &&
                v->threads[t].priority <= (y >> 4)) {
                return 1;
            }
            s->wait_object = 0xFF;
            break;
        }
        if (t >= v->actor_count) {
            break;
        }
        if (v->threads[t].invoke_disabled || v->system[0x1c01 + t * 2]) {
            if (op == 2 || op == 5) {
                break;
            }
            return 1;
        }
        /* C0:5FC3/6086/6122 skip removed or cadence-paused objects. An
           04/07 must advance without latching a wait on one of them. */
        if (v->actors[t].dead || (v->system[0x1100 + t * 2] & 0x80) ||
            (v->system[0x1000 + t * 2] & 0x80)) {
            break;
        }
        if (op != 2 && op != 5 && v->threads[t].active && v->threads[t].priority <= (y >> 4)) {
            return 1;
        }
        if (!request(v, t, y & 15, y >> 4)) {
            if (op == 2 || op == 5) {
                break;
            }
            return 1;
        }
        if ((op == 4 || op == 7) && t < v->actor_count) {
            s->wait_object = (uint8_t)t;
            s->wait_priority = (uint8_t)(y >> 4);
            return 1;
        }
        break;
    case 0x08:
    case 0x09:
        s->invoke_disabled = v->system[0x1c01 + o * 2] = (uint8_t)(op == 0x08);
        break;
    case 0x0A:
        source_divergence_startled(v, p);
        t = x / 2;
        if (t < v->actor_count) {
            retire_object(v, t);
        }
        break;
    case 0x0B:
    case 0x0C:
        t = x / 2;
        if (t < v->actor_count) {
            v->system[0x1000 + t * 2] =
                (uint8_t)((v->system[0x1000 + t * 2] & 0x7F) | (op == 0x0B ? 0x80 : 0));
        }
        if (op == 0x0B && t == o && !init) {
            s->pc = (uint16_t)(q + bias);
            return 1;
        }
        break;
    case 0x0D:
        v->system[0x1C80 + o * 2] = (uint8_t)x;
        break;
    case 0x0E:
        v->system[0x1C81 + o * 2] = (uint8_t)x;
        break;
    case 0x0F:
    case 0x17:
    case 0x1B:
    case 0x1D:
        script_face(v, o, op == 0x0F ? 0 : op == 0x17 ? 1 : op == 0x1B ? 2 : 3);
        s->pc = (uint16_t)(q + bias);
        return init ? 0 : 1;
    case 0x10:
        q = p + x + 1;
        break;
    case 0x11:
        q = p - x + 1;
        break;
    case 0x12:
        if (!compare(v->local[x * 2], y, z)) {
            q = p + b[p + 4] + 4;
        }
        break;
    case 0x13:
        if (!compare(load16(v->local + x * 2), load16(b + p + 2), b[p + 4])) {
            q = p + b[p + 5] + 5;
        }
        break;
    case 0x14:
    case 0x15:
        if (!compare(op == 0x14 ? v->local[x * 2] : load16(v->local + x * 2),
                     op == 0x14 ? v->local[y * 2] : load16(v->local + y * 2), z)) {
            q = p + b[p + 4] + 4;
        }
        break;
    case 0x16:
        if (!compare(v->global[x + ((z & 0x80) ? 256 : 0)], y, z)) {
            q = p + b[p + 4] + 4;
        }
        break;
    case 0x18:
        if (!(v->global[STORY_CHAPTER] < x)) {
            q = p + y + 2;
        }
        break;
    case 0x19:
        write16(v, 0x7F0A80u + o * 2, load16(v->local + x * 2));
        break;
    case 0x1A:
        if (a->result != x) {
            q = p + y + 2;
        }
        break;
    case 0x1C:
        write16(v, 0x7F0A80u + o * 2, read16(v, GLB + load16(b + p + 1)));
        break;
    case 0x20:
        v->local[x * 2] = v->system[SAVED_PARTY];
        break;
    case 0x23:
    case 0x24:
        t = op == 0x23 ? x / 2 : slot(v, x);
        if (t < v->actor_count) {
            v->local[y * 2] = v->actors[t].facing;
        }
        break;
    case 0x1E:
    case 0x1F:
    case 0x25:
    case 0x26:
        script_face(v, x / 2, op == 0x1E ? 0 : op == 0x1F ? 1 : op == 0x25 ? 2 : 3);
        s->pc = (uint16_t)(q + bias);
        return init ? 0 : 1;
    case 0x21:
    case 0x22:
        t = op == 0x21 ? x / 2 : slot(v, x);
        if (t < v->actor_count) {
            v->local[y * 2] = (uint8_t)(v->actors[t].fixed_x >> 8);
            v->local[z * 2] = (uint8_t)(v->actors[t].fixed_y >> 8);
            if (op == 0x22 && x == 0) {
                lead_tile_published(v, y, z);
            }
        }
        break;
    /* C0/662C tests the original display allocator's object byte. The
       operand is an already doubled object index, not a local variable. */
    case 0x27:
        if (!v->system[0x0F00 + x]) {
            q = p + 2 + y;
        }
        break;
    case 0x28:
        if (!inside_camera(v, x / 2)) {
            q = p + 2 + y;
        }
        break;
    /* C0/66A5 uses either filtered face buttons or the direction byte.
       Unlike27/28 the displacement is based at the first operand. */
    case 0x2D:
        if (!v->system[0xF8] && !v->system[0xF9]) {
            q = p + 1 + x;
        }
        break;
    case 0x33:
        explicit_palette(v, o, x);
        break;
    /* C0/66C6..6784: held reads $00F2; edge reads $0151 and consumes
       only the tested bit. An edge survives waits and object cadences. */
    /* C0/66B2 and66BC use the field's filtered input byte ($00F8),
       including A at save points. These do not consume the edge latch. */
    case 0x30:
    case 0x31:
    case 0x3B:
    case 0x3C:
        arg = (op == 0x30 || op == 0x3B) ? 2 : 0x80;
        t = op >= 0x3B ? 0x150 : 0xF8;
        if (!(v->system[t] & arg)) {
            q = p + 1 + x;
        } else if (op >= 0x3B) {
            v->system[t] &= (uint8_t)~arg;
        }
        break;
    case 0x34:
    case 0x35:
    case 0x36:
    case 0x37:
    case 0x38:
    case 0x39:
    case 0x3F:
    case 0x40:
    case 0x41:
    case 0x42:
    case 0x43:
    case 0x44:
        t = op >= 0x3F ? op - 0x3F : op - 0x34;
        arg = t == 0 ? 0x80 : t == 1 ? 8 : t == 2 ? 0x40 : t == 3 ? 4 : t == 4 ? 0x20 : 0x10;
        if (!((op >= 0x3F ? v->system[0x151] : v->system[0xF2]) & arg)) {
            q = p + 1 + x;
        } else if (op >= 0x3F) {
            v->system[0x151] &= (uint8_t)~arg;
        }
        break;
    case 0x47:
        v->system[0x16b] = (uint8_t)x;
        break; /* C0/6788 raster drain deadline. */
    case 0x48:
    case 0x49:
        if (ds) {
            if (!dream_vm_address(x, y, &arg)) {
                fail(v, o, p, op);
                return 1;
            }
            t = z;
        } else {
            arg = x | (y << 8) | (z << 16);
            t = b[p + 4];
        }
        if (op == 0x48) {
            v->local[t * 2] = (uint8_t)read8(v, arg);
        } else {
            write16(v, LOC + t * 2, read16(v, arg));
        }
        break;
    case 0x4A:
    case 0x4B:
    case 0x4C:
    case 0x4D:
        if (ds) {
            if (!dream_vm_address(x, y, &arg)) {
                fail(v, o, p, op);
                return 1;
            }
            t = z;
        } else {
            arg = x | (y << 8) | (z << 16);
            t = b[p + 4];
        }
        value = (op == 0x4C || op == 0x4D)
                    ? (int)read16(v, LOC + t * 2)
                    : (op == 0x4B ? (int)load16(b + p + (ds ? 3 : 4)) : (int)t);
        if (op == 0x4B || op == 0x4D) {
            write16(v, arg, (unsigned)value);
        } else {
            write8(v, arg, (unsigned)value);
        }
        actor_write_mark(v, arg, (op == 0x4B || op == 0x4D) ? 2 : 1);
        palette_write_mark(v, arg, (op == 0x4B || op == 0x4D) ? 2 : 1);
        break;
    case 0x4E:
        if (ds) {
            if (!dream_vm_address(x, y, &arg)) {
                fail(v, o, p, op);
                return 1;
            }
            t = 5;
        } else {
            arg = x | (y << 8) | (z << 16);
            t = 6;
        }
        for (i = 0; i < n - t; i++) {
            write8(v, arg + i, b[p + t + i]);
        }
        actor_write_mark(v, arg, n - t);
        palette_write_mark(v, arg, n - t);
        break;
    case 0x4F:
        v->local[y * 2] = (uint8_t)x;
        break;
    case 0x50:
        write16(v, LOC + z * 2, x | (y << 8));
        break;
    case 0x51:
        v->local[y * 2] = v->local[x * 2];
        break;
    case 0x52:
        write16(v, LOC + y * 2, load16(v->local + x * 2));
        break;
    case 0x53:
    case 0x54:
        arg = GLB + (x | (y << 8));
        if (op == 0x53) {
            v->local[z * 2] = (uint8_t)read8(v, arg);
        } else {
            write16(v, LOC + z * 2, read16(v, arg));
        }
        break;
    case 0x55:
        v->local[x * 2] = v->global[STORY_CHAPTER];
        break;
    case 0x56:
        write8(v, GLB + (y | (z << 8)), x);
        break;
    case 0x58:
    case 0x59:
        arg = GLB + (y | (z << 8));
        if (op == 0x58) {
            write8(v, arg, v->local[x * 2]);
        } else {
            write16(v, arg, load16(v->local + x * 2));
        }
        break;
    case 0x5A:
        v->global[STORY_CHAPTER] = (uint8_t)x;
        break;
    /* C0/6A45: byte local += byte local. The original reads a word for
       the source scratch, but its ADC/store are eight-bit. */
    case 0x5D:
        v->local[y * 2] = (uint8_t)(v->local[y * 2] + v->local[x * 2]);
        break;
    case 0x5B:
    case 0x5E:
    case 0x5F:
    case 0x60:
    case 0x61:
    case 0x63:
    case 0x64:
    case 0x67:
    case 0x69:
    case 0x6B:
    case 0x6F:
        t = (op == 0x60) ? z : y;
        arg = (op == 0x60)                 ? x | (y << 8)
              : (op == 0x5E || op == 0x61) ? load16(v->local + x * 2)
                                           : x;
        value = (int)((op == 0x5E || op == 0x60) ? load16(v->local + t * 2) : v->local[t * 2]);
        if (op == 0x5B || op == 0x5E) {
            value += (int)arg;
        } else if (op == 0x5F || op == 0x60 || op == 0x61) {
            value -= (int)arg;
        } else if (op == 0x63) {
            value |= bit_mask(v, x);
        } else if (op == 0x64) {
            value &= bit_mask(v, EVENT_BIT_CLEAR_OFFSET + x);
        } else if (op == 0x67) {
            value &= (int)arg;
        } else if (op == 0x69) {
            value |= (int)arg;
        } else if (op == 0x6B) {
            value ^= (int)arg;
        } else {
            value >>= arg > 0 && arg < 8 ? arg : 8;
        }
        if (op == 0x5E || op == 0x60) {
            write16(v, LOC + t * 2, (unsigned)value);
        } else {
            v->local[t * 2] = (uint8_t)value;
        }
        break;
    case 0x65:
    case 0x66:
        t = y + ((x & 0x80) ? 256 : 0);
        arg = bit_mask(v, (op == 0x66 ? EVENT_BIT_CLEAR_OFFSET : 0) + (x & 15));
        source_divergence_startled(v, p);
        if (op == 0x65) {
            v->global[t] |= (uint8_t)arg;
        } else {
            v->global[t] &= (uint8_t)arg;
        }
        break;
    case 0x71:
    case 0x72:
    case 0x73:
    case 0x75:
    case 0x76:
    case 0x77:
        value = (op == 0x72 || op == 0x76) ? (int)load16(v->local + x * 2) : v->local[x * 2];
        if (op == 0x71 || op == 0x72) {
            value++;
        } else if (op == 0x73) {
            value--;
        } else if (op == 0x75 || op == 0x76) {
            value = 1;
        } else {
            value = 0;
        }
        if (op == 0x72 || op == 0x76) {
            write16(v, LOC + x * 2, (unsigned)value);
        } else {
            v->local[x * 2] = (uint8_t)value;
        }
        break;
    /* C0/4D06..4E24: a ballistic vector. Duration is the low byte of
       tile-distance*256 / planar velocity; gravity changes the full 16-bit
       Y velocity each frame. It must never become a linear target move. */
    case 0x7A:
    case 0x7B:
        if (v->system[0x1A80 + o * 2]) {
            if (a->moving) {
                return 1;
            }
            v->system[0x1A80 + o * 2] = v->system[0x1B80 + o * 2] = 0;
            break;
        }
        /* C0/4E25's vector jump writes only the LOW velocity bytes;
           retain the high bytes from the previous velocity, as shipped. */
        if (op == 0x7B) {
            a->velocity_x = (int16_t)((load16(v->system + 0x1900 + o * 2) & 0xFF00) | x);
            a->velocity_y = (int16_t)((load16(v->system + 0x1980 + o * 2) & 0xFF00) | y);
            arg = b[p + 4];
            a->vector_frames = (uint16_t)arg;
            a->moving = (uint8_t)(arg ? 3 : 0);
            v->system[0x1900 + o * 2] = (uint8_t)x;
            v->system[0x1980 + o * 2] = (uint8_t)y;
            v->system[0x1A01 + o * 2] = (uint8_t)arg;
            v->system[0x1B81 + o * 2] = (uint8_t)z;
            v->system[0x1A80 + o * 2] = v->system[0x1B80 + o * 2] = 1;
            return 1;
        }
        tx = (int)x - (int)(a->fixed_x >> 8);
        ty = (int)y - (int)(a->fixed_y >> 8);
        /* 4D4B calls AC69, whose arithmetic has no map/object collision
           or priority tail. A jump is allowed to clear an obstacle. */
        arg = angle(tx, ty);
        a->velocity_x = (int16_t)component(a->move_speed, arg + 0x40);
        a->velocity_y = (int16_t)component(a->move_speed, arg);
        if (tx && a->velocity_x) {
            arg = (abs_i(tx) << 8) / abs_i(a->velocity_x);
        } else if (ty && a->velocity_y) {
            arg = (abs_i(ty) << 8) / abs_i(a->velocity_y);
        } else {
            arg = z;
        }
        arg &= 255;
        a->vector_frames = (uint16_t)arg;
        a->velocity_y = (int16_t)(a->velocity_y - (int)((arg * z) >> 1));
        a->moving = (uint8_t)(arg ? 3 : 0);
        v->system[0x1A01 + o * 2] = (uint8_t)arg;
        v->system[0x1B81 + o * 2] = (uint8_t)z;
        v->system[0x1A80 + o * 2] = v->system[0x1B80 + o * 2] = 1;
        write16(v, SYS + 0x1900 + o * 2, (unsigned)a->velocity_x);
        write16(v, SYS + 0x1980 + o * 2, (unsigned)a->velocity_y);
        return 1;
    case 0x57:
    case 0x5C:
    case 0x62:
    case 0x68:
    case 0x6A:
    case 0x6C:
    case 0x6D:
    case 0x80:
        load_sprite(v, o,
                    op == 0x80   ? x
                    : op == 0x57 ? 0
                    : op == 0x5C ? 1
                    : op == 0x62 ? 2
                    : op == 0x6A ? 3
                    : op == 0x68 ? 4
                    : op == 0x6C ? 5
                                 : 6,
                    1);
        break;
    case 0x7C:
    case 0x7D:
        t = x / 2;
        if (t < v->actor_count) {
            v->actors[t].visible = op == 0x7C;
            v->system[0x1a81 + t * 2] = (uint8_t)(op == 0x7C);
        }
        s->pc = (uint16_t)(q + bias);
        return init ? 0 : 1;
    case 0x7E:
        a->visible = 0;
        v->system[0x1a81 + o * 2] = 0x80;
        s->pc = (uint16_t)(q + bias);
        return init ? 0 : 1;
    case 0x7F:
        v->system[0x1F8]++;
        v->local[x * 2] = event_random_table[v->system[0x1F8]];
        break;
    /* C0/4591 loads an 82 NPC through C0/4557 with kind 4, which C0/5614
       never promotes to the run action; 81 keeps the PC-sprite kind 3. */
    case 0x81:
    case 0x82:
        load_sprite(v, o, x + (op == 0x82 ? 7 : 0), 0);
        if (op == 0x82) {
            v->system[0x1100 + o * 2] = 4;
        }
        break;
    case 0x83:
        if (ds) {
            x = load16(b + p + 1);
            y = b[p + 3];
        }
        if (ds && sanctum_enemy_cleared(v, o)) {
            retire_object(v, o);
            return 1;
        }
        load_sprite(v, o, x + 256, 0);
        /* C0/4557 and46DF..47FD: operand2 selects a fixed formation slot,
           including its original writes beyond the usual encounter slots.
           (y&7F)+1 ranges1..128; it is not a free-slot allocation. */
        v->system[0x1100 + o * 2] = (uint8_t)((y & 0x80) ? 6 : 5);
        v->system[0x1101 + o * 2] = (uint8_t)x;
        v->system[0x1B01 + o * 2] = 1;
        t = (y & 0x7F) + 1;
        v->system[0x0B88 + t] = (uint8_t)(o * 2);
        write16(v, SYS + 0x0D00 + o * 2, ((t & 0xFE) << 4) + ((t & 1) << 3));
        write16(v, SYS + 0x1700 + o * 2, t << 5);
        break;
    case 0x84:
        a->solid = (uint8_t)(x & 1);
        v->system[0x1b01 + o * 2] = (uint8_t)x;
        break;
    /* C0/4876 loads both $1000 and the $1001 countdown: the next visit is
       a full cadence away, as after any other visit. */
    case 0x87:
        a->cadence = (uint8_t)(x + 1);
        s->cadence_left = (uint8_t)(a->cadence - 1);
        break;
    case 0x88:
        t = (unsigned)color_effect(v, o, b + p + 1, n - 1);
        if (!t) {
            fail(v, o, p, op);
            return 1;
        }
        effect(v, o, op, b + p + 1, n - 1);
        if (t == 2) {
            s->pc = (uint16_t)(q + bias);
            return 1;
        }
        break;
    case 0x89:
        a->move_speed = (uint8_t)x;
        break;
    case 0x8A:
        a->move_speed = v->local[x * 2];
        break;
    case 0x8B:
        position(v, o, (int)x * 16 + 8, (int)y * 16 + 16);
        if (v->priority_commit) {
            v->priority_commit(v->priority_context, o, EVENT_PRIORITY_PLACE);
        }
        break;
    case 0x8C:
        position_fixed(v, o, ((int32_t)v->local[x * 2] << 8) | (a->fixed_x & 255),
                       ((int32_t)v->local[y * 2] << 8) | 255);
        if (v->priority_commit) {
            v->priority_commit(v->priority_context, o, EVENT_PRIORITY_PLACE);
        }
        break;
    case 0x8D:
        position_fixed(v, o, (int32_t)load16(b + p + 1), (int32_t)load16(b + p + 3));
        if (v->priority_commit) {
            v->priority_commit(v->priority_context, o, EVENT_PRIORITY_PLACE);
        }
        break;
    case 0x8E:
        a->priority = (uint8_t)x;
        if (!(x & 0x80)) {
            v->system[0x0C00 + o * 2] = (uint8_t)((x & 3) << 4);
            v->system[0x0C01 + o * 2] = (uint8_t)(x & 0x30);
        }
        if (v->priority_commit) {
            v->priority_commit(v->priority_context, o, EVENT_PRIORITY_SET);
        }
        /* C0:4CAB/4CC9 invalidates the frame and its timer. The priority is
           committed here, so no world effect is queued for it. */
        a->animation_tick = 0;
        break;
    /* The shared C0:4CD9 tail advances then yields (CLC), including
       visibility commands targeting another object. Keep that frame. */
    case 0x90:
    case 0x91:
        a->visible = op == 0x90;
        v->system[0x1a81 + o * 2] = (uint8_t)(op == 0x90);
        s->pc = (uint16_t)(q + bias);
        return init ? 0 : 1;
    case 0x92:
    case 0x9C:
    case 0x9D:
        if (!s->move_latch) {
            unsigned dir = op == 0x9D ? v->local[x * 2] : x,
                     frames = op == 0x9D ? v->local[y * 2] : y;
            velocity(v, o, dir, op == 0x92);
            if (op == 0x92) {
                motion_animation(v, o, 0);
            }
            /* AA11/AAFD refuse a zero ticket before integration. The
               issuing opcode still yields once, even with no displacement. */
            a->vector_frames = (uint16_t)frames;
            a->moving = (uint8_t)(frames ? 2 : 0);
            a->cross = 0x80;
            s->move_latch = 1;
            return 1;
        }
        if (a->moving) {
            return 1;
        }
        /* Only92 calls C0/568B on completion (C0/4E85). 9C/9D are
           non-animating vectors and retain a held object assembly. */
        if (op == 0x92) {
            motion_animation(v, o, 1);
        }
        s->move_latch = 0;
        break;
    /* C0/4F61, 5129, 5215, 534A: while a burst runs ($1A01) the op waits.
       Between bursts it tests arrival on tiles (exactly, or within one tile
       of an object), else heads from its tile to the target tile for one
       cadence of frames ($1000). Moves therefore end where the last burst
       stops. With $1C81 bit0 (coordinates) or bit1 (objects) set, an arrived
       mover then steps 1px a frame onto the tile's foot centre (C0/305D) or
       the target's pixel (C0/30B3) before finishing. 0xA0/0xA1 keep facing. */
    case 0x8F:
    case 0x94:
    case 0x95:
    case 0x96:
    case 0x97:
    case 0x98:
    case 0x99:
    case 0x9A:
    case 0x9E:
    case 0x9F:
    case 0xA0:
    case 0xA1:
    case 0xB5:
    case 0xB6:
        animating = op != 0xA0 && op != 0xA1 && op != 0x9E && op != 0x9F;
        legged = op == 0x98 || op == 0x99;
        if (a->moving) {
            return 1;
        }
        /* C0/4FEA: coordinates are literal tiles and operand3 is ONE
           burst's duration. A resumed visit finishes, even off-target. */
        if (op == 0x9A && s->move_latch) {
            s->move_latch = 0;
            motion_animation(v, o, 1);
            break;
        }
        /* C0/534C:98/99 issue exactly one script-sized burst, then
           advance without selecting the idle pose on the ticket end. */
        if (legged && s->move_latch) {
            s->move_latch = 0;
            break;
        }
        t = 0xFF;
        if (op == 0x8F || op == 0x94 || op == 0x95 || op == 0x98 || op == 0x99 || op == 0x9E ||
            op == 0x9F || op == 0xB5 || op == 0xB6) {
            t = (op == 0x8F || op == 0x95 || op == 0x99 || op == 0x9F || op == 0xB6) ? slot(v, x)
                                                                                     : x / 2;
            if (t >= v->actor_count || (v->system[0x1100 + t * 2] & 0x80)) {
                if (animating) {
                    motion_animation(v, o, 1);
                }
                if (op == 0xB5 || op == 0xB6) {
                    return 1;
                }
                break;
            }
            arg = (unsigned)((uint16_t)v->actors[t].fixed_x >> 8);
            value = (int)((uint16_t)v->actors[t].fixed_y >> 8);
        } else {
            arg = (op == 0x97 || op == 0xA1) ? v->local[x * 2] : x;
            value = (op == 0x97 || op == 0xA1) ? v->local[y * 2] : (int)y;
        }
        tx = (int)((uint16_t)a->fixed_x >> 8);
        ty = (int)((uint16_t)a->fixed_y >> 8);
        if ((t != 0xFF
                 ? adjacent_tile((unsigned)tx, arg) && adjacent_tile((unsigned)ty, (unsigned)value)
                 : tx == (int)arg && ty == value) ||
            (op == 0x8F && inside_camera(v, o))) {
            if (op != 0x8F && (v->system[0x1C81 + o * 2] & (t != 0xFF ? 2 : 1))) {
                int sx, sy;
                if (t == 0xFF) {
                    sx = (a->fixed_x & 0xF0) == 0x80 ? 0 : (a->fixed_x & 0xF0) > 0x80 ? -16 : 16;
                    sy = (a->fixed_y & 0xF0) == 0xF0 ? 0 : 16;
                } else {
                    int px = (int)(a->fixed_x >> 4), py = (int)(a->fixed_y >> 4),
                        qx = (int)(v->actors[t].fixed_x >> 4),
                        qy = (int)(v->actors[t].fixed_y >> 4);
                    sx = qx == px ? 0 : qx < px ? -16 : 16;
                    sy = qy == py ? 0 : qy < py ? -16 : 16;
                }
                if (sx || sy) {
                    a->velocity_x = (int16_t)sx;
                    a->velocity_y = (int16_t)sy;
                    if (animating) {
                        motion_animation(v, o, 0);
                    }
                    a->vector_frames = 1;
                    a->moving = 2;
                    a->cross = 1;
                    return 1;
                }
            }
            if (animating) {
                motion_animation(v, o, 1);
            }
            if (op == 0xB5 || op == 0xB6) {
                return 1;
            }
            break;
        }
        {
            unsigned heading = angle((int)arg - tx, value - ty);
            int set_facing = animating;
            if (set_facing) {
                face(v, o, event_mover_table[0x400 + heading]);
            }
            /* C0/4FBD,504F,51F4,5281: collision nudges a target move by
               30 hex once, rather than stopping choreography outright. */
            if (event_actor_mover_contact(v, o, a->facing)) {
                heading = (heading + 0x30) & 255;
            }
            velocity(v, o, heading, set_facing);
        }
        if (animating) {
            motion_animation(v, o, 0);
        }
        a->vector_frames = (uint16_t)(op == 0x9A ? z : legged ? y : (a->cadence ? a->cadence : 1));
        a->moving = (uint8_t)(a->vector_frames ? 2 : 0);
        a->cross = (uint8_t)(op == 0x9A ? z : legged ? y : 1);
        if (legged || op == 0x9A) {
            s->move_latch = 1;
        }
        return 1;
    case 0xA6:
    case 0xA7:
        /* C0:5545/5557 store the facing, clear the animation timer $1601
           and return CLC, so a facing ends the object's visit. */
        script_face(v, o, op == 0xA6 ? x : v->local[x * 2]);
        s->pc = (uint16_t)(q + bias);
        return init ? 0 : 1;
    case 0xA8:
    case 0xA9:
        if (face_target(v, o, op == 0xA8 ? x / 2 : slot(v, x))) {
            s->pc = (uint16_t)(q + bias);
            return init ? 0 : 1;
        }
        break;
    case 0xAA:
    case 0xAB:
    case 0xAC:
    case 0xAE:
    case 0xB3:
    case 0xB4:
    case 0xB7:
        if ((op == 0xAB || op == 0xB7) && !init) {
            unsigned animation_ticks;
            if (s->animation_latch) {
                if (s->animation_wait) {
                    return 1;
                }
                s->animation_latch = 0;
                a->animation = s->animation_base;
                a->animation_mode = s->animation_base_mode;
                a->animation_tick = 0;
                a->animation_repeats = 0;
                v->system[0x1680 + o * 2] = a->animation;
                v->system[0x1780 + o * 2] = a->animation_mode;
                v->system[0x1681 + o * 2] = v->system[0x1601 + o * 2] = 0;
                break;
            }
            s->animation_latch = 1;
            if (ds && a->sprite >= CT_DREAM_FIRST_SPRITE) {
                const CtOpeningSprite *sprite = ct_opening_sprites;
                const CtOpeningSprite *end = sprite + ct_opening_sprite_count;
                while (sprite != end && sprite->id != a->sprite) {
                    ++sprite;
                }
                /* A quest flag can keep an object's sprite from loading while
                   its script still runs: it then has no pose to wait for. */
                int unloaded = sprite == end;
                const CtOpeningAnim *pose =
                    !unloaded && x < CT_DREAM_FIELD_ACTIONS ? ct_opening_animation(sprite, x) : 0;
                if (!unloaded && (!pose || !pose->count)) {
                    fail(v, o, p, op);
                    return 1;
                }
                animation_ticks = 0;
                for (unsigned step_index = 0; !unloaded && step_index < pose->count; ++step_index) {
                    animation_ticks += pose->durations[step_index];
                }
            } else {
                if (a->sprite >= 512 || x >= 128) {
                    fail(v, o, p, op);
                    return 1;
                }
                animation_ticks = event_animation_ticks[a->sprite][x];
            }
            /* C0:2ED7/2F45 store the temporary action in $1781, keeping
               $1680 as the return action. AC's visible assembly is $1301,
               so a finite action following AC must retain animation_saved
               (FF means automatic), never the held assembly number. */
            if (a->animation_mode == 3) {
                s->animation_base_mode = (uint8_t)(a->animation_saved != 0xff);
                s->animation_base = s->animation_base_mode ? a->animation_saved : 0;
            } else if (a->animation_mode == 2) {
                /* A finite action interrupting another returns to that one's
                   base, $1680 (FF: automatic), not to the temporary action. */
                unsigned base = v->system[0x1680 + o * 2];
                s->animation_base_mode = (uint8_t)(base != 0xff);
                s->animation_base = s->animation_base_mode ? (uint8_t)base : 0;
            } else {
                s->animation_base_mode = (uint8_t)(a->animation_mode != 0);
                s->animation_base = s->animation_base_mode ? a->animation : 0;
            }
            a->animation_repeats = (uint8_t)(op == 0xAB ? 1 : (y + 1) / 2);
            /* C0:C98D starts a new action with its timer already expired:
               the first frame moves to step 1, and step 0 shows only once
               the cycle wraps (render.c animation_phase). The play ends one
               step-0 duration before a whole cycle. Marle's joining jump
               (sprite 1, action 0B: crouch 15, up 5, up 10) stays in the
               air for 15 frames and does not crouch again. */
            animation_ticks *= a->animation_repeats;
            {
                unsigned skipped = animation_first_step(a->sprite, x);
                s->animation_wait = (uint16_t)(animation_ticks > skipped ? animation_ticks - skipped
                                                                         : animation_ticks);
            }
        }
        if (op == 0xAC && a->animation_mode != 3) {
            /* A finite action lives in $1781 while $1680 still holds its
               previous base. AC must retain that base, not the temporary
               action, when it interrupts a finite animation. */
            a->animation_saved = (uint8_t)(a->animation_mode == 2 ? v->system[0x1680 + o * 2]
                                           : a->animation_mode    ? a->animation
                                                                  : 0xff);
        }
        a->animation = (uint8_t)(op == 0xAE || op == 0xB3 ? 0 : op == 0xB4 ? 1 : x);
        a->animation_mode = (uint8_t)(op == 0xAC                 ? 3
                                      : op == 0xAE               ? 0
                                      : op == 0xAB || op == 0xB7 ? 2
                                                                 : 1);
        a->frame = 0;
        if ((op == 0xAB || op == 0xB7) && !init) {
            v->system[0x1680 + o * 2] =
                (uint8_t)(s->animation_base_mode ? s->animation_base : 0xff);
            v->system[0x1781 + o * 2] = (uint8_t)x;
        } else {
            v->system[0x1680 + o * 2] = (uint8_t)(op == 0xAC   ? a->animation_saved
                                                  : op == 0xAE ? 0xff
                                                               : a->animation);
        }
        v->system[0x1780 + o * 2] = a->animation_mode;
        a->animation_tick = 0;
        if ((op == 0xAB || op == 0xB7) && !init) {
            return 1;
        }
        /* C0:2F91..2F95 advances AC by two bytes and returns CLC.
           A following pose/vector must not erase the held shape this visit. */
        if (op == 0xAC) {
            s->pc = (uint16_t)(q + bias);
            return init ? 0 : 1;
        }
        break;
    case 0xAD:
    case 0xB9:
    case 0xBA:
    case 0xBC:
    case 0xBD:
        if (!init) {
            arg = op == 0xAD ? x : op == 0xB9 ? 4 : op == 0xBA ? 8 : op == 0xBC ? 16 : 32;
            /* C0:2FA2: a count left by an interrupted, longer wait starts over. */
            if (s->wait > arg) {
                s->wait = 0;
            }
            if (s->wait < arg) {
                s->wait++;
                return 1;
            }
            s->wait = 0;
        }
        break;
    case 0xB8:
        if (ds) {
            v->text_table = 0x80000000u | x;
        } else {
            v->text_table = x | (y << 8) | (z << 16);
            v->text_table -= 0xC00000;
        }
        break;
    case 0xBB:
    case 0xC0:
    case 0xC1:
    case 0xC2:
    case 0xC3:
    case 0xC4:
        if (v->dialogue_active) {
            return 1;
        }
        if (s->text_latch) {
            s->text_latch = 0;
            break;
        }
        if (ds) {
            x = load16(b + p + 1);
            y = n > 3 ? z : 0;
        }
        {
            const char *source = eclipse_access ? dream_text(CT_END_OF_TIME_MESSAGE_BANK, x)
                                                : lookup_text(v->text_table, x);
            if (!source) {
                fail(v, o, p, op);
                return 1;
            }
            open_dialogue(v, o, op, x, y, source);
            s->text_latch = 1;
            return 1;
        }
    case 0xC8:
        if (s->text_latch == 2) {
            s->text_latch = 0;
            break;
        }
        if (arena && x == CT_ARENA_STABLE_MENU) {
            if (v->dialogue_active) {
                return 1;
            }
            unsigned species = v->system[CT_ARENA_SPECIES];
            if (s->text_latch || species == 0) {
                s->text_latch = 0;
                break;
            }
            if (arena_away(v->system) && !arena_training_seconds(v->system)) {
                /* The trip ended during this visit. Arriving again plays the
                   return, which Atel667 tests on entry (0385). */
                destination(v, CT_ARENA_SCENE, CT_ARENA_ARRIVAL_X, CT_ARENA_ARRIVAL_Y,
                            CT_ARENA_ARRIVAL_FACING);
                v->pending_transition = 1;
                return 1;
            }
            if (!arena_outcome(v->system) && event_arena_award(v)) {
                s->text_latch = 1;
                return 1;
            }
            /* Atel667:095F opens the stable's monster information. */
            uint8_t *entry = v->system + CT_ARENA_SERVICE_OFFSET + CT_ARENA_SERVICE_ENTRY;
            if ((*entry & 4) && species <= CT_ARENA_STARTER_COUNT) {
                *entry &= (uint8_t)~4;
                open_dialogue(v, o, 0xC2, 0, 0, ct_arena_starter_status[species - 1]);
            } else {
                arena_menu_begin(v->system);
                v->special_active = CT_ARENA_SPECIAL;
                v->special_arg = CT_ARENA_STABLE_MENU;
                v->dialogue_actor = (uint8_t)o;
            }
            s->text_latch = 1;
            return 1;
        }
        if (arena && (x == CT_ARENA_MATCH_MENU || x == CT_ARENA_WIRELESS_MENU)) {
            v->special_active = CT_ARENA_SPECIAL;
            v->special_arg = (uint8_t)x;
            v->dialogue_actor = (uint8_t)o;
            s->text_latch = 1;
            return 1;
        }
        if (arena && x == CT_ARENA_SHOP_MENU) {
            /* Atel667:0956 opens overlay13's eight-supply shop. */
            v->special_active = 2;
            v->special_arg = CT_ARENA_SHOP_CATALOG;
            v->special_result = EVENT_SHOP_NONE;
            v->dialogue_actor = (uint8_t)o;
            s->text_latch = 1;
            return 1;
        }
        if (x >= 0xC0 && x <= 0xC7) {
            v->special_active = EVENT_SPECIAL_NAMING;
            v->special_arg = (uint8_t)x;
            v->dialogue_source = v->names[x & 7];
            v->dialogue_active = 1;
            v->dialogue_choice = 0;
            v->dialogue_actor = (uint8_t)o;
            v->dialogue_offset = 0;
            page(v);
            return 1;
        }
        if ((x >= 0x80 && x < 0x98) || (ds && sanctum_shop(x))) {
            v->special_active = 2;
            v->special_arg = (uint8_t)x;
            v->special_result = EVENT_SHOP_NONE;
            v->dialogue_actor = (uint8_t)o;
            s->text_latch = 1;
            return 1;
        }
        /* C0/0CF4: zero opens Party exchange, odd operands the load/new
           game shell, and other even operands the save-point picker. */
        if (x < 0x80) {
            v->special_active = (uint8_t)(!x ? 4 : (x & 1) ? 5 : 3);
            v->special_arg = (uint8_t)x;
            v->dialogue_actor = (uint8_t)o;
            s->text_latch = 1;
            return 1;
        }
        fail(v, o, p, op);
        return 1;
    case 0xC7:
    case 0xC9:
    case 0xCA:
    case 0xCB:
        if (ds) {
            /* Overlay04:0212D918 reads a packed local word. C9's skip
               displacement follows both bytes of the packed item. */
            unsigned packed_id = op == 0xC7 ? load16(v->local + x * 2) : load16(b + p + 1);
            /* Overlay00:021073B0 selects the name even for a full stack. */
            if ((op == 0xC7 || op == 0xCA) && packed_id) {
                v->dream_text_item = (uint16_t)packed_id;
            }
            if (arena && op == 0xCA && packed_id >= CT_ARENA_FIRST_SUPPLY &&
                packed_id < CT_ARENA_FIRST_SUPPLY + CT_ARENA_SUPPLY_COUNT) {
                uint8_t *count = v->system + CT_ARENA_SUPPLIES + packed_id - CT_ARENA_FIRST_SUPPLY;
                if (*count < CT_ARENA_SUPPLY_LIMIT) {
                    ++*count;
                }
                break;
            }
            x = dream_field_item_id(packed_id);
            if (x == 0) {
                fail(v, o, p, op);
                return 1;
            }
        } else if (op == 0xC7) {
            x = v->local[x * 2]; /* C0:37C7 */
        }
        t = 256;
        for (i = 0; i < 256; i++) {
            if (v->system[SAVED_ITEM_IDS + i] == x && x) {
                t = i;
                break;
            }
        }
        if (op == 0xC9) {
            if (t == 256) {
                q = ds ? p + 3 + z : p + 2 + y;
            }
        } else if (op == 0xCA || op == 0xC7) {
            if (t == 256) {
                for (t = 0; t < 256 && v->system[SAVED_ITEM_IDS + t]; t++)
                    ;
                if (t < 256) {
                    v->system[SAVED_ITEM_IDS + t] = (uint8_t)x;
                }
            }
            if (t < 256) {
                if (v->system[SAVED_ITEM_COUNTS + t] < 99) {
                    v->system[SAVED_ITEM_COUNTS + t]++;
                }
                extras_register_item(v->system + 0x2F00, x);
            }
        } else if (t < 256 && v->system[SAVED_ITEM_COUNTS + t]) {
            if (!--v->system[SAVED_ITEM_COUNTS + t]) {
                v->system[SAVED_ITEM_IDS + t] = 0;
            }
        }
        if (!ds && op == 0xCA) {
            source_divergence_item_given(v, o, x);
        }
        break;
    case 0xCC:
    case 0xCD:
    case 0xCE:
        arg = load16(b + p + 1);
        t = load16(v->system + SAVED_GOLD) | ((unsigned)v->system[SAVED_GOLD + 2] << 16);
        if (op == 0xCC) {
            if (t < arg) {
                q = p + 3 + z;
            }
        } else {
            if (op == 0xCD) {
                t += arg;
            } else {
                t = t >= arg ? t - arg : 0;
            }
            if (t > 9999999) {
                t = 9999999;
            }
            write16(v, SYS + SAVED_GOLD, t);
            v->system[SAVED_GOLD + 2] = (uint8_t)(t >> 16);
        }
        break;
    case 0xA4:
        /* DS only (overlay 4 02127468): skip unless a wireless guest is present. */
        if (!ds) {
            fail(v, o, p, op);
            return 1;
        }
        q = p + 1 + x;
        break;
    case 0xCF:
    case 0xD2:
        if (!party_has(v, x, op == 0xD2 ? 3 : 9)) {
            q = p + 2 + y;
        }
        break;
    case 0xD7:
        v->local[y * 2] = (uint8_t)event_item_count(v, x);
        break; /* C0/37F9. */
    case 0xD0:
        roster_add_reserve(v, x);
        break;
    case 0xD1:
        for (t = 0; t < 9; t++) {
            if (v->system[SAVED_PARTY + t] == x) {
                v->system[SAVED_PARTY + t] |= 0x80;
            }
        }
        break;
    case 0xD3:
        roster_add_active(v, x);
        party_bind_joined(v, x);
        break;
    case 0xD4:
        /* Original C2/8CA2 removes the active member and inserts that member
           at the FRONT of reserve. Marle leaves to watch Crono's Telepod run. */
        for (t = 0; t < 3; t++) {
            if (v->system[SAVED_PARTY + t] == x) {
                break;
            }
        }
        if (t < 3) {
            unsigned removed = v->party_actors[t], carry = x;
            if (removed < v->actor_count) {
                v->system[0x1100 + removed * 2] = 3;
            }
            for (i = t; i < 2; i++) {
                v->system[SAVED_PARTY + i] = v->system[SAVED_PARTY + 1 + i];
                v->party_actors[i] = v->party_actors[i + 1];
            }
            v->system[SAVED_PARTY + 2] |= 0x80;
            v->party_actors[2] = 0x80;
            for (i = 0; i < 3; i++) {
                unsigned po = v->party_actors[i];
                v->system[0x197 + i * 2] = (uint8_t)(po < 0x80 ? po * 2 : 0x80);
                if (po < v->actor_count) {
                    v->system[0x1100 + po * 2] = (uint8_t)i;
                }
            }
            v->player_actor = v->party_actors[0];
            for (i = 3; i < 9; i++) {
                unsigned old = v->system[SAVED_PARTY + i];
                v->system[SAVED_PARTY + i] = (uint8_t)carry;
                carry = old;
                if (carry & 0x80) {
                    break;
                }
            }
        }
        break;
    case 0xD5:
        /* C0/3A68 -> C2/8D8F: scripted equipment ignores ordinary menu
           eligibility/ownership. Item0 strips to source sentinels (Ayla
           keeps her weapon); it does not return confiscated gear. */
        if (x >= 7) {
            fail(v, o, p + bias, op);
            return 1;
        }
        {
            static const uint8_t offsets[4] = {0x29, 0x28, 0x27, 0x2a},
                                 empty[4] = {0, 0x5a, 0x7b, 0x94};
            uint8_t *sheet = v->system + SAVED_SHEETS + x * 80;
            if (!y) {
                for (i = x == 5 ? 1 : 0; i < 4; i++) {
                    sheet[offsets[i]] = empty[i];
                }
            } else {
                unsigned cls = y < 0x5a ? 0 : y < 0x7b ? 1 : y < 0x94 ? 2 : y < 0xbc ? 3 : 4;
                unsigned old, inventory_index;
                if (cls == 4) {
                    break;
                }
                old = sheet[offsets[cls]];
                if (old && old != 0x5a && old != 0x7b && old != 0x94) {
                    inventory_index = event_inventory_slot(v, old);
                    if (inventory_index == 256) {
                        for (inventory_index = 0;
                             inventory_index < 256 && v->system[SAVED_ITEM_IDS + inventory_index];
                             inventory_index++)
                            ;
                        if (inventory_index < 256) {
                            v->system[SAVED_ITEM_IDS + inventory_index] = (uint8_t)old;
                            v->system[SAVED_ITEM_COUNTS + inventory_index] = 0;
                        }
                    }
                    if (inventory_index < 256 &&
                        v->system[SAVED_ITEM_COUNTS + inventory_index] < 99) {
                        ++v->system[SAVED_ITEM_COUNTS + inventory_index];
                    }
                }
                sheet[offsets[cls]] = (uint8_t)y;
                inventory_index = event_inventory_slot(v, y);
                if (inventory_index < 256 && !--v->system[SAVED_ITEM_COUNTS + inventory_index]) {
                    v->system[SAVED_ITEM_IDS + inventory_index] = 0;
                }
            }
            field_menu_recalculate(v, x);
            write16(v, SYS + 0x2603 + x * 80, field_menu_max_hp(sheet));
        }
        /* The C2 gate restores the caller's carry-clear dispatch: advance
           the bytecode but end this object's visit. */
        s->pc = (uint16_t)(q + bias);
        return init ? 0 : 1;
    case 0xD6:
        /* C0/3A07 detaches one field object in place. It deliberately
           leaves the active-slot hole and the reserve roster untouched;
           Robo's repair scene uses this while he remains an NPC. */
        arg = 0;
        for (i = 0; i < 3; i++) {
            t = v->party_actors[i];
            if (t >= v->actor_count) {
                continue;
            }
            arg = v->actors[t].sprite >= x; /* last source CMP supplies carry. */
            if (v->actors[t].sprite == x) {
                v->system[0x1100 + t * 2] = 3;
                v->party_actors[i] = 0x80;
                v->system[0x197 + i * 2] = v->system[SAVED_PARTY + i] = 0x80;
                if (!i) {
                    v->player_actor = 0x80;
                }
                break;
            }
        }
        if (arg) {
            break;
        }
        s->pc = (uint16_t)(q + bias);
        return init ? 0 : 1;
    case 0xD8:
        /* C0/3A83: the field battle service owns this request/acknowledgment.
           Outstanding wins over ack; every arm ends the current visit. */
        if (v->system[0x117] & 1) {
            return 1;
        }
        if (v->system[0x118] & 1) {
            v->system[0x118] &= (uint8_t)~1;
            sanctum_battle_finished(v, o, p);
            s->pc = (uint16_t)q;
            return 1;
        }
        if (!battle_line_read(v, o)) {
            return 1;
        }
        v->system[SAVED_BATTLE_FLAGS] = (uint8_t)x;
        v->system[SAVED_BATTLE_ROOM_FLAGS] = (uint8_t)y;
        v->system[0x117] |= 0x21;
        v->system[0x11F] = 0;
        return 1;
    case 0xD9:
        if (!s->move_latch) {
            unsigned members = 0;
            v->system[0x11f] = 0;
            for (i = 0; i < 3; i++) {
                t = slot(v, i * 2);
                if (t < v->actor_count) {
                    unsigned at = 32 + i * 32;
                    v->party_code[at + 8] = b[p + 1 + i * 2] & 0x7f;
                    v->party_code[at + 9] = b[p + 2 + i * 2] & 0x7f;
                    v->party_code[at + 11] = (uint8_t)(((b[p + 1 + i * 2] & 0x80) ? 2 : 0) |
                                                       ((b[p + 2 + i * 2] & 0x80) ? 1 : 0));
                    party_release(v, t, 0x171f + i * 32);
                    ++members;
                }
            }
            v->local[0x1fc] = (uint8_t)(4 - members);
            s->move_latch = 1;
            return 1;
        }
        if (v->local[0x1fc] < 4) {
            return 1;
        }
        for (i = 0; i < 3; i++) {
            t = slot(v, i * 2);
            if (t < v->actor_count && v->threads[t].builtin) {
                return 1;
            }
        }
        party_clear(v);
        s->move_latch = 0;
        break;
    case 0xDA:
        if (slot(v, 2) >= v->actor_count) {
            v->system[0x11f] = 1;
            break;
        }
        if (!(v->system[0x154] & 1)) {
            unsigned members = 0;
            for (i = 1; i < 3; i++) {
                t = slot(v, i * 2);
                if (t < v->actor_count) {
                    party_release(v, t, 0x16ff);
                    ++members;
                }
            }
            v->local[0x1fe] = (uint8_t)(3 - members);
            v->system[0x154] |= 1;
            return 1;
        }
        if (v->local[0x1fe] < 3) {
            return 1;
        }
        v->system[0x154] &= (uint8_t)~1;
        party_clear(v);
        break;
    case 0xDB:
        break; /* C0/3AEE: original field no-op. */
    case 0xDC:
        if (ds) {
            write16(v, SYS + 0x10a, load16(b + p + 1) & 0x3ff);
            write16(v, SYS + 0x10c, load16(b + p + 4));
            v->system[0x10e] = (uint8_t)z;
            break;
        }
        /* C0/3AF1 stages the safe-return location, distinct from DD's
           pending destination. Source scripts can read these words. */
        write16(v, SYS + 0x10a, load16(b + p + 1) & 0x1ff);
        write16(v, SYS + 0x10c, load16(b + p + 3));
        v->system[0x10e] = (uint8_t)arrival_flags(y);
        break;
    case 0xDD:
    case 0xDE:
    case 0xDF:
    case 0xE0:
    case 0xE1:
        if (!ds && op == 0xE0 && (v->system[0x117] & 0x80)) {
            return 1;
        }
        destination(v, load16(b + p + 1) & (ds ? 0x3ff : 0x1ff), ds ? b[p + 4] : z,
                    ds ? b[p + 5] : b[p + 4], ds ? z : arrival_flags(y));
        if (!ds && op == 0xE0) {
            faded_destination(v, z, b[p + 4]);
            return 1;
        }
        if (op == 0xDD || op == 0xDE) {
            /* C0/3B1B/3B45 return after changing the loader's LIVE slots.
               A following overlay reboots through these bytes. */
            write16(v, SYS + 0x1d9, load16(b + p + 1));
            write16(v, SYS + 0x100, load16(b + p + 1) & (ds ? 0x3ff : 0x1ff));
            write16(v, SYS + 0x102, load16(b + p + (ds ? 4 : 3)));
            v->system[0x104] = (uint8_t)(ds ? z : arrival_flags(y));
            if (op == 0xDE) {
                v->system[0x11e] = 1;
            }
        }
        /* C0/3B98 (DF) is E1 that keeps the new location dark: like DE (C0/3B45) it
           sets $011E, so C0:2826 does not brighten it; the location's script does. */
        if (op == 0xDF) {
            v->system[0x11e] = 1;
        }
        if (op == 0xDF || op == 0xE0 || op == 0xE1) {
            v->pending_transition = 1;
            return 1;
        }
        break;
    /* C0/3B9E: the shared black-screen rest event returns through local
       scene WORD, X/Y bytes and a separate arrival-flags byte. */
    case 0xE2:
        if (!ds && (v->system[0x117] & 0x80)) {
            return 1;
        }
        destination(v, load16(v->local + x * 2) & (ds ? 0x3ff : 0x1ff), v->local[y * 2],
                    v->local[z * 2], v->local[b[p + 4] * 2]);
        if (!ds) {
            faded_destination(v, v->local[y * 2], v->local[z * 2]);
        } else {
            v->system[0x119] = 15;
            v->pending_transition = EVENT_TRANSITION_IMMEDIATE;
        }
        return 1;
    case 0xE3:
        v->system[0x11F] = (uint8_t)x;
        break;
    case 0x85:
        /* Overlay 4:02126FE0 centers the view; its flags select BG reloads,
           not a seek speed. Bit 7 reads tile coordinates from locals. The
           source visits three upload states per selected layer, then drains
           states 8..13. Keep that barrier while the shared renderer streams. */
        if (!ds) {
            fail(v, o, p, op);
            return 1;
        }
        if (!s->wait) {
            if (z & 0x80) {
                x = v->local[x * 2];
                y = v->local[y * 2];
            }
            effect(v, o, op, b + p + 1, n - 1);
            if (v->fault) {
                return 1;
            }
            v->effects[v->effect_count - 1].args[0] = v->effect_args[0] = (uint8_t)x;
            v->effects[v->effect_count - 1].args[1] = v->effect_args[1] = (uint8_t)y;
            s->wait = (uint8_t)((z & 1) ? 1 : (z & 2) ? 4 : (z & 4) ? 7 : 13);
        }
        if (s->wait == 13) {
            s->wait = 0;
            break;
        }
        if (s->wait == 1) {
            s->wait = (uint8_t)((z & 2) ? 1 : (z & 4) ? 4 : 7);
        } else if (s->wait == 4) {
            s->wait = (uint8_t)((z & 4) ? 4 : 7);
        }
        s->wait++;
        return 1;
    /* C0/3E30: the camera owns completion; state 2 consumes E7. */
    case 0xE7:
        if (!v->system[0x1D00]) {
            v->system[0x1D02] = (uint8_t)(x * 2);
            v->system[0x1D03] = (uint8_t)(y * 2);
            v->system[0x1D00] = 1;
            v->system[0x11F] = 0;
            /* The world reads the instruction after this one through the
               effect's source, so that stays in the script. The tile replaces
               the operands, which DS 9B gives as local addresses. */
            effect(v, o, op, b + p + 1, n - 1);
            if (v->effect_count) {
                EventEffect *seek = v->effects + v->effect_count - 1;
                seek->args[0] = v->effect_args[0] = (uint8_t)x;
                seek->args[1] = v->effect_args[1] = (uint8_t)y;
            }
            return 1;
        }
        if (v->system[0x1D00] == 1) {
            return 1;
        }
        v->system[0x1D00] = 0;
        break;
    case 0xF0:
        if (!(x & 15)) {
            v->system[0x119] = (uint8_t)(x >> 4);
        } else {
            v->system[0x11B] = (uint8_t)(x >> 4);
            v->system[0x11C] = v->system[0x11D] = (uint8_t)(x & 15);
            v->system[0x118] |= 2;
        }
        effect(v, o, op, b + p + 1, n - 1);
        /* C0:3CF0 and C0:3CFC clear carry: a brightness command ends the visit. */
        s->pc = (uint16_t)(q + bias);
        return init ? 0 : 1;
    case 0xF2:
        /* C0:3CFD clears carry whether or not the brightness has settled, so
           the next instruction always waits for the object's next visit. */
        if (v->system[0x118] & 2) {
            return 1;
        }
        s->pc = (uint16_t)(q + bias);
        return init ? 0 : 1;
    /* C0/3D07: packed RGB selection/intensity, optional rate. Nonzero
       rates arm the frame service; F3 observes its bit08 completion latch. */
    case 0xF1:
        v->system[0x122] = (uint8_t)(x ? x : 0xE0);
        v->system[0x121] = (uint8_t)((v->system[0x121] & 31) | (v->system[0x122] & 0xE0));
        if (!x) {
            v->system[0x121] = 0xE0;
            v->system[0x0BE0] = v->system[0x0BDF];
        } else if (!(y & 0x7F)) {
            v->system[0x121] = (uint8_t)x;
            v->system[0x0BE0] = (uint8_t)(0x17 | (y & 0x80));
        } else {
            v->system[0x123] = v->system[0x124] = (uint8_t)(y & 0x7F);
            v->system[0x0BE0] = (uint8_t)(0x17 | (y & 0x80));
            v->system[0x118] |= 0x18;
            effect(v, o, op, b + p + 1, n - 1);
            s->pc = (uint16_t)q;
            return init ? 0 : 1;
        }
        effect(v, o, op, b + p + 1, n - 1);
        break;
    case 0xF3:
        if (!(v->system[0x118] & 8)) {
            s->pc = (uint16_t)q;
        }
        return 1;
    case 0xF4:
        v->system[0x1bc] = (uint8_t)x;
        if (!x) {
            v->system[0x1d4e] = v->system[0x1d4f] = 0;
        }
        effect(v, o, op, b + p + 1, n - 1);
        break;
    /* C0/3F26: eight8.8 channels, signed magnitude division through the
       SNES divider. Divide by zero returns FFFF before sign conversion. */
    case 0xFE:
        v->screen_channels[0] = (uint8_t)x;
        v->system[0x1f4] = (uint8_t)x;
        for (i = 0; i < 8; i++) {
            unsigned start = b[p + 2 + i * 2], target = b[p + 3 + i * 2];
            unsigned magnitude = (start > target ? start - target : target - start) << 8;
            unsigned delta = magnitude ? (x ? magnitude / x : 65535) : 0;
            if (target < start) {
                delta = (0u - delta) & 65535;
            }
            write16(v, 0x7F1CE9u + i * 2, start << 8);
            write16(v, 0x7F1CF9u + i * 2, delta);
        }
        v->system[0x139] = 6;
        s->pc = (uint16_t)(q + bias);
        return init ? 0 : 1;
    case 0xED:
    case 0xEE:
        /* C0/3CD2,3CE0: output-port polls always close this object's
           visit. They neither issue a driver command nor consume RNG. */
        if (op == 0xED ? !v->audio_ports[0] : !(v->audio_ports[1] & 15)) {
            s->pc = (uint16_t)(q + bias);
        }
        return 1;
    case 0xE8:
    case 0xEA:
    case 0xEB:
    case 0xEC:
        if (op == 0xE8 && !ds && v->notice_sound_pc && v->notice_sound_pc == p + bias) {
            /* It played when the notice appeared (event_notice_sound). */
            v->notice_sound_pc = 0;
            s->pc = (uint16_t)(q + bias);
            return init ? 0 : 1;
        }
        if (op == 0xE8 && save_point_cue(b + p)) {
            v->save_flash = SAVE_FLASH_PEAK;
        }
        /* Queued as effects too: an init pass may issue several before yielding. */
        effect(v, o, op, b + p + 1, n - 1);
        if (op == 0xEA) {
            v->system[SAVED_WORLD_SONG] = (uint8_t)x; /* C0/3C36 */
        }
        v->audio_command = (uint8_t)op;
        for (i = 0; i < 3; i++) {
            v->audio_args[i] = (uint8_t)(i < n - 1 ? b[p + 1 + i] : 0);
        }
        v->audio_serial++;
        s->pc = (uint16_t)(q + bias);
        return init ? 0 : 1;
    case 0xFF:
        if (arena) {
            if (x == CT_ARENA_EXIT_SERVICE && v->transition_scene == CT_END_OF_TIME_SCENE) {
                v->pending_transition = 1;
                return 1;
            }
            if (x != 0x90 && x != 0x91) {
                fail(v, o, p, op);
                return 1;
            }
        }
        v->system[0x1df] = (uint8_t)x; /* C0/3FB5 writes the subcommand first. */
        switch (event_ff_actions[x]) {
        /* C0/3FE0 leaves the field for the C3 overlay and resets its stack. */
        case EVENT_FF_CREDITS:
            v->special_active = 8;
            v->special_arg = (uint8_t)x;
            return 1;
        case EVENT_FF_TITLE:
            v->special_active = 6;
            v->special_arg = 2;
            return 1;
        case EVENT_FF_SEQUENCE:
            v->special_active = 9;
            v->special_arg = (uint8_t)x;
            return 1;
        case EVENT_FF_RESET:
            v->special_active = 7;
            v->special_arg = (uint8_t)x;
            return 1;
        /* C0/3E7C -> C2/8D63 writes SRAM completion flag for New Game+. */
        case EVENT_FF_COMPLETE:
            if (save_mark_complete()) {
                /* The original FF9F occurs only in scene479, script298@43.
                   Scene82 routes the earned ending using the current story,
                   Ocean Palace bit and Crono's roster identity. */
                if (v->scene == 479 && v->program->script == 298 && !s->builtin && p == 0x43) {
                    event_register_ending(v, event_lavos_ending_number(v));
                    /* Overlay06:021234EC sets the three world portal bits
                       when the completed file is accepted. */
                    v->global[CT_DREAM_PORTAL_OFFSET] |= CT_DREAM_PORTAL_ALL;
                }
                for (unsigned music = 0; music < 9; music++) {
                    v->system[0x2FF0 + music] = 0xFF;
                }
                (void)save_record_collection(save_active_slot(), v->system + 0x2F00);
                save_completion_offer(1);
            }
            s->pc = (uint16_t)(q + bias);
            return init ? 0 : 1;
        case EVENT_FF_CLEAR_FLAG:
            v->system[0x154] &= (uint8_t)~2;
            s->pc = (uint16_t)(q + bias);
            return init ? 0 : 1;
        /* C0/41C4: stage teardown for the next main-loop frame. */
        case EVENT_FF_TEARDOWN:
            v->system[0x139] = 0x0e;
            s->pc = (uint16_t)(q + bias);
            return init ? 0 : 1;
        /* C0/41C8: one blocking field-main-loop transfer. Completion is
           state0D, deliberately retained after this visit consumes FF9E. */
        case EVENT_FF_PULSE:
            if (!v->system[0x139]) {
                v->system[0x139] = 0x0c;
                effect(v, o, op, b + p + 1, n - 1);
                return 1;
            }
            if (v->system[0x139] == 0x0d) {
                s->pc = (uint16_t)(q + bias);
            }
            return 1;
        case EVENT_FF_WIPE:
            /* C0/405D,40EF,40B3,4145: arm once, park until the window
               service has completed its32 calls, then advance and yield. */
            if (!v->system[0x139]) {
                if (v->system[0x350]) {
                    return 1;
                }
                v->system[0x350] = (uint8_t)((x == 0x92 || x == 0x94) ? 1 : 2);
                v->system[0x351] = 0;
                v->system[0x352] = 0xc8;
                v->system[0x353] = 0x17;
                v->system[0x354] = 0x7f;
                v->system[0x139] = 3;
                v->system[0x13c] = (uint8_t)(x == 0x92 ? 0 : x == 0x93 ? 1 : x == 0x94 ? 3 : 2);
                effect(v, o, op, b + p + 1, n - 1);
                return 1;
            }
            if (v->system[0x139] != 3 || v->system[0x350]) {
                return 1;
            }
            v->system[0x139] = 0;
            if (x == 0x94 || x == 0x95) {
                v->system[0x119] = 0;
            } else {
                v->system[EVENT_FIELD_TMW] = v->system[EVENT_FIELD_TSW] = 0;
                v->system[0xbd9] = v->system[0xbda] = v->system[0xbdb] = v->system[0xbdd] = 0;
                v->system[0x128] &= (uint8_t)~0x80;
            }
            s->pc = (uint16_t)(q + bias);
            return init ? 0 : 1;
        case EVENT_FF_TUNNEL:
            effect(v, o, op, b + p + 1, n - 1);
            v->pending_transition = 1;
            return 1;
        /* C0/400C closes every screen subcommand's visit. */
        case EVENT_FF_SCREEN:
            effect(v, o, op, b + p + 1, n - 1);
            s->pc = (uint16_t)(q + bias);
            return init ? 0 : 1;
        default:
            fail(v, o, p + bias, op);
            return 1;
        }
    /* These original opcodes mutate rendering/camera/window state. The host
       receives every operation, including multiple tile copies per visit. */
    case 0x29:
    case 0x2A:
    case 0x2B:
    case 0x2C:
    case 0x2F:
    case 0x32:
        t = (unsigned)field_caption_command(v, op, b + p + 1);
        if (!t) {
            fail(v, o, p + bias, op);
            return 1;
        }
        effect(v, o, op, b + p + 1, n - 1);
        if (t == 2) {
            s->pc = (uint16_t)(q + bias);
            return init ? 0 : 1;
        }
        break;
    case 0x2E:
        t = (unsigned)screen_color(v, b + p + 1, n - 1);
        if (!t) {
            fail(v, o, p + bias, op);
            return 1;
        }
        effect(v, o, op, b + p + 1, n - 1);
        if (t == 2) {
            s->pc = (uint16_t)(q + bias);
            return 1;
        }
        break;
    case 0xE4:
    case 0xE5:
        /* C0:3DC4 and C0:3DF3 clear carry; only E6 (C0:3E2F) runs on. */
        effect(v, o, op, b + p + 1, n - 1);
        s->pc = (uint16_t)(q + bias);
        return init ? 0 : 1;
    case 0xE6:
        effect(v, o, op, b + p + 1, n - 1);
        break;
    /* C2/8D05..8D52: the full-party recovery service visits all seven
       original 80-byte sheets. HP accessories alter the cap; MP's source
       operation deliberately copies only its low byte. */
    case 0xF8:
    case 0xF9:
    case 0xFA:
        for (i = 0; i < 7; i++) {
            uint8_t *sheet = v->system + SAVED_SHEETS + i * 80;
            if (op != 0xFA) {
                unsigned hp = load16(sheet + 5);
                if (sheet[0x2A] == 0xA1) {
                    hp += hp / 2;
                } else if (sheet[0x2A] == 0xA0) {
                    hp += hp / 4;
                }
                if (hp > 999) {
                    hp = 999;
                }
                sheet[3] = (uint8_t)hp;
                sheet[4] = (uint8_t)(hp >> 8);
            }
            if (op != 0xF9) {
                sheet[7] = sheet[9];
            }
        }
        effect(v, o, op, b + p + 1, n - 1);
        break;
    default:
        fail(v, o, p, op);
        return 1;
    }
    if (v->fault || q >= limit) {
        fail(v, o, p + bias, op);
        return 1;
    }
    s->pc = (uint16_t)(q + bias);
    return 0;
}
