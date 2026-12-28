/* C0:0BF2 clears the push/return flags; C0:0C46 clears the contact object. */
static int test_field_control_load(void)
{
    enum { SCENE = 120, RETURN_PC = 6, RETURN_TIMEOUT = 512, BUSY_FLAGS = 3 };

    static const uint16_t functions[48] = {[16] = 2, [32] = 4};
    static const uint8_t body[] = {0, 0xB2, 0x57, 0xB0, 0x5C, 0xB0, 0xDA, 0xB2};
    const EventProgram program = {SCENE, 0, sizeof body, 3, functions, body};
    unsigned failed = 0;

    event_init(&fixture);
    fixture.system[SAVED_PARTY + 1] = 1;
    fixture.system[0x154] = BUSY_FLAGS;
    fixture.system[0x138] = 1;
    fixture.system[0x162] = 1;
    fixture.system[0x1EB] = 4;
    CHECK(event_enter_program(&fixture, &program, SCENE, 128, 128, 1));
    CHECK(!(fixture.system[0x154] & BUSY_FLAGS));
    CHECK(!fixture.system[0x138] && !fixture.system[0x162]);
    CHECK(fixture.system[0x1EB] == 0x80);
    fixture.threads[0].pc = RETURN_PC;
    fixture.system[0x11F] = 0;
    for (unsigned frame = 0; frame < RETURN_TIMEOUT && fixture.threads[0].pc == RETURN_PC;
         frame++) {
        event_tick(&fixture, 0);
    }
    CHECK(!fixture.fault && fixture.system[0x11F] && !fixture.player_locked);
    CHECK(fixture.local[0x1FE] == 3 && !(fixture.system[0x154] & BUSY_FLAGS));
    return (int)failed;
}

/* Literal writes from scenes 226, 273, 275, 280 and 289 target live actors. */
static int test_literal_actor_state_writes(void)
{
    static const struct {
        uint16_t scene, pc;
        uint8_t object, facing;
    } facings[] = {
        {226, 0x092D, 3, 2}, {226, 0x0B53, 2, 0}, {273, 0x034C, 12, 3}, {273, 0x0356, 15, 1},
        {275, 0x05DE, 1, 1}, {280, 0x013E, 6, 2}, {289, 0x0076, 1, 1},
    };

    static const uint16_t functions[16] = {0};
    unsigned failed = 0;

    for (unsigned index = 0; index < sizeof facings / sizeof facings[0]; index++) {
        const EventProgram *source = event_find_program(facings[index].scene);
        uint8_t body[6];
        EventProgram program = {0, 0, sizeof body, 20, functions, body};
        unsigned object = facings[index].object;

        memcpy(body, source->body + facings[index].pc, sizeof body - 1);
        body[sizeof body - 1] = 0xB2;
        instruction_fixture(&program);
        fixture.actors[object].facing = (uint8_t)(facings[index].facing ^ 1);
        fixture.actors[object].animation_tick = 7;
        fixture.system[0x1601 + object * 2] = 7;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.actors[object].facing == facings[index].facing);
        CHECK(fixture.actors[object].animation_tick == 8);
        CHECK(fixture.system[0x1601 + object * 2] == 7);
    }
    for (unsigned mode = 0; mode < 4; mode++) {
        enum { SCENE = 280, POSE_PC = 0x0154, OBJECT = 6, POSE = 0x19 };

        const EventProgram *source = event_find_program(SCENE);
        uint8_t body[6];
        EventProgram program = {0, 0, sizeof body, OBJECT + 1, functions, body};
        EventActor *actor = fixture.actors + OBJECT;
        EventThread *thread = fixture.threads + OBJECT;

        memcpy(body, source->body + POSE_PC, sizeof body - 1);
        body[sizeof body - 1] = 0xB2;
        instruction_fixture(&program);
        actor->animation_mode = (uint8_t)mode;
        actor->animation = 1;
        actor->animation_saved = 1;
        actor->animation_tick = 7;
        event_tick(&fixture, 0);
        CHECK(!fixture.fault && fixture.system[0x1680 + OBJECT * 2] == POSE);
        CHECK(actor->animation_mode == mode && actor->animation_tick == 8);
        if (mode == 3) {
            CHECK(actor->animation == 1 && actor->animation_saved == POSE);
        } else if (mode == 2) {
            CHECK(actor->animation == 1 && thread->animation_base == POSE);
            CHECK(thread->animation_base_mode == 1);
        } else {
            CHECK(actor->animation == POSE);
        }
    }
    return (int)failed;
}
