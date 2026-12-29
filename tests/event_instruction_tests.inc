/* Source fixtures execute C0:653B/654E, 5535..559E, 6B20..6C68 and 3AB7. */
static void instruction_fixture(const EventProgram *program)
{
    event_init(&fixture);
    fixture.program = program;
    fixture.actor_count = program->actor_count;
    fixture.threads[0].active = 1;
    fixture.threads[0].priority = 7;
    fixture.threads[0].wait_object = 0xFF;
    fixture.actors[0].cadence = 1;
}

static int test_result_instructions(void)
{
    unsigned failed = 0;
    static const uint16_t functions[16] = {0};
    static const uint8_t body[] = {0x19, 4, 0xB2};
    static const uint8_t global_body[] = {0x1C, 0x6E, 0, 0x1A, 1, 6, 0x4F, 1, 5, 0xB2};
    static const uint8_t memory_body[] = {0x4B, 0x80, 0x0A, 0x7F, 0xEF, 0xBE, 0xB2};
    const EventProgram program = {0, 0, sizeof body, 1, functions, body};
    const EventProgram global_program = {0, 0, sizeof global_body, 1, functions, global_body};
    const EventProgram memory_program = {0, 0, sizeof memory_body, 1, functions, memory_body};

    instruction_fixture(&program);
    fixture.local[8] = 1;
    fixture.local[9] = 0xA5;
    event_tick(&fixture, 0);
    CHECK(!fixture.fault && fixture.actors[0].result == 1 && fixture.actors[0].result_high == 0xA5);
    instruction_fixture(&global_program);
    fixture.global[0x6E] = 1;
    fixture.global[0x6F] = 0xA5;
    fixture.local[0xDC] = 0x77;
    event_tick(&fixture, 0);
    CHECK(!fixture.fault && fixture.actors[0].result == 1 && fixture.actors[0].result_high == 0xA5);
    CHECK(fixture.local[0xDC] == 0x77 && fixture.local[10] == 1);
    instruction_fixture(&memory_program);
    event_tick(&fixture, 0);
    CHECK(!fixture.fault && fixture.actors[0].result == 0xEF &&
          fixture.actors[0].result_high == 0xBE);
    return (int)failed;
}

static int test_facing_instruction_visits(void)
{
    unsigned failed = 0;
    static const uint16_t functions[32] = {0};
    static const uint8_t opcodes[] = {0x0F, 0x17, 0x1B, 0x1D, 0x1E, 0x1F,
                                      0x25, 0x26, 0xA6, 0xA7, 0xA8, 0xA9};

    for (unsigned index = 0; index < sizeof opcodes; ++index) {
        unsigned opcode = opcodes[index];
        unsigned targeted = opcode == 0x1E || opcode == 0x1F || opcode == 0x25 || opcode == 0x26;
        unsigned bytes = index < 4 ? 1 : 2;
        uint8_t body[] = {(uint8_t)opcode, 2, 0x4F, 1, 5, 0xB2};
        if (bytes == 1) {
            memmove(body + 1, body + 2, sizeof body - 2);
        }
        const EventProgram program = {0, 0, (uint16_t)(bytes + 4), 2, functions, body};
        instruction_fixture(&program);
        fixture.party_actors[1] = 1;
        fixture.local[4] = 3;
        fixture.actors[targeted].animation_tick = 7;
        fixture.system[0x1601 + targeted * 2] = 7;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.threads[0].pc == bytes && !fixture.local[10]);
        CHECK(!fixture.system[0x1601 + targeted * 2] && !fixture.actors[targeted].animation_tick);
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.local[10] == 1);
    }
    return (int)failed;
}

/* C0:3CD0 (F0), 3CFD (F2), 3D97 (E4) and 3DC5 (E5) return with carry clear,
   which ends the object's visit; 3DF4 (E6) returns with it set. */
static int test_display_instruction_visits(void)
{
    enum { DARKENED = 0x40, MARKED_LOCAL = 5, MAX_OPERANDS = 8, MARK_BYTES = 4 };

    static const uint16_t functions[16] = {0};

    static const struct {
        uint8_t opcode, bytes, ends_visit;
    } cases[] = {{0xF0, 2, 1}, {0xF2, 1, 1}, {0xE4, 8, 1}, {0xE5, 8, 1}, {0xE6, 5, 0}};

    unsigned failed = 0;

    for (unsigned index = 0; index < sizeof cases / sizeof cases[0]; ++index) {
        unsigned bytes = cases[index].bytes;
        uint8_t body[MAX_OPERANDS + MARK_BYTES] = {cases[index].opcode};
        static const uint8_t mark[MARK_BYTES] = {0x4F, 1, MARKED_LOCAL, 0xB2};

        if (cases[index].opcode == 0xF0) {
            body[1] = DARKENED;
        }
        memcpy(body + bytes, mark, sizeof mark);
        const EventProgram program = {0, 0, (uint16_t)(bytes + MARK_BYTES), 1, functions, body};
        instruction_fixture(&program);
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.local[MARKED_LOCAL * 2] == !cases[index].ends_visit);
        CHECK(!cases[index].ends_visit || fixture.threads[0].pc == bytes);
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.local[MARKED_LOCAL * 2] == 1);
    }
    return (int)failed;
}

/* C0:3E30: a seek's effect points at its operands in the script. The world
   reads the instruction after them to frame a battle that starts there. */
static int test_seek_effect_source(void)
{
    enum { TILE_X = 7, TILE_Y = 12, BATTLE = 0xD8 };

    static const uint16_t functions[16] = {0};
    static const uint8_t body[] = {0xE7, TILE_X, TILE_Y, BATTLE, 0, 0, 0xB2};
    const EventProgram program = {0, 0, sizeof body, 1, functions, body};
    unsigned failed = 0;

    instruction_fixture(&program);
    event_tick(&fixture, 0);
    CHECK(!fixture.fault && fixture.effect_count == 1);
    const EventEffect *seek = fixture.effects;
    CHECK(seek->opcode == 0xE7 && seek->args[0] == TILE_X && seek->args[1] == TILE_Y);
    CHECK(seek->source == body + 1 && seek->source[seek->length] == BATTLE);
    return (int)failed;
}

static int test_bit_instruction_edges(void)
{
    unsigned failed = 0;
    static const uint16_t functions[16] = {0};
    static const uint8_t cases[][4] = {
        {0x63, 8, 0, 0xFE}, {0x63, 16, 0, 0},      {0x64, 8, 0xFF, 0},   {0x64, 10, 0xFF, 1},
        {0x6F, 0, 0xFF, 0}, {0x6F, 1, 0xFF, 0x7F}, {0x6F, 255, 0xFF, 0},
    };
    for (unsigned index = 0; index < sizeof cases / sizeof *cases; ++index) {
        uint8_t body[] = {cases[index][0], cases[index][1], 4, 0xB2};
        const EventProgram program = {0, 0, sizeof body, 1, functions, body};
        instruction_fixture(&program);
        fixture.local[8] = cases[index][2];
        fixture.local[9] = 0x5A;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.local[8] == cases[index][3] && fixture.local[9] == 0x5A);
    }
    return (int)failed;
}

static int test_faded_transition_instruction(void)
{
    unsigned failed = 0;
    static const uint16_t functions[16] = {0};
    static const uint8_t body[] = {0xE0, 0x71, 0, 7, 9, 0xB2};
    const EventProgram program = {0, 0, sizeof body, 1, functions, body};
    instruction_fixture(&program);
    event_tick(&fixture, 0);
    CHECK(!fixture.fault && fixture.pending_transition == EVENT_TRANSITION_FADE);
    CHECK(fixture.threads[0].pc == 0 && fixture.system[0x117] == 0x80);
    CHECK(fixture.system[0x112] == 113 && fixture.system[0x114] == 7 && fixture.system[0x115] == 9);
    return (int)failed;
}

/* C0:2F96: a call into a waiting object leaves its count ($7F0A01) running, and a count
   past the end of a shorter wait starts over. */
static int test_call_keeps_counted_wait(void)
{
    enum { WAIT = 10, SHORT_WAIT = 3, HALF = 5, BASE = 1, OTHER_FUNCTION = 1 };

    static const uint8_t body[] = {0x00, 0xAD, WAIT, 0xB2, 0x00, 0xAD, SHORT_WAIT, 0x00};
    static const uint16_t functions[16] = {BASE, 4, 5};
    static const EventProgram program = {0, 0, sizeof body, 1, functions, body};
    unsigned failed = 0;
    EventThread *thread = fixture.threads;

    instruction_fixture(&program);
    thread->pc = BASE;
    for (unsigned visit = 0; visit < HALF; ++visit) {
        event_tick(&fixture, 0);
    }
    CHECK(thread->pc == BASE && thread->wait == HALF);
    CHECK(event_invoke(&fixture, 0, OTHER_FUNCTION));
    CHECK(thread->pc == functions[OTHER_FUNCTION] && thread->wait == HALF);
    for (unsigned visit = 0; visit < HALF - 1 && thread->pc != BASE; ++visit) {
        event_tick(&fixture, 0);
    }
    CHECK(thread->pc == BASE && thread->wait >= HALF);
    thread->pc = functions[2];
    event_tick(&fixture, 0);
    CHECK(thread->pc == functions[2] && thread->wait == 1);
    return (int)failed;
}
