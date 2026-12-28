/* Source-executed clocks: C0:3CD0/1F24 and C0:3D07/1F5A. */
enum { FADE_HASH_MULTIPLIER = 16777619, FADE_HASH_SEED = 2166136261u };

static uint32_t fade_signature(uint32_t hash, const uint16_t *fields, unsigned count)
{
    for (unsigned index = 0; index < count; index++) {
        hash = (hash ^ fixture.system[fields[index]]) * FADE_HASH_MULTIPLIER;
    }
    return hash;
}

static int test_brightness_clock(void)
{
    enum { LEVELS = 16, COMMANDS = 256, FRAME_LIMIT = 256, ACTIVE = 2 };

    const uint32_t BRIGHTNESS_SIGNATURE = 0x1BD0117Du;
    static const uint16_t fields[] = {0x118, 0x119, 0x11B, 0x11C, 0x11D};
    static const uint16_t functions[16] = {0};
    uint8_t body[] = {0xF0, 0, 0xB2};
    const EventProgram program = {0, 0, sizeof body, 1, functions, body};
    uint32_t hash = FADE_HASH_SEED;
    unsigned failed = 0;

    instruction_fixture(&program);
    for (unsigned start = 0; start < LEVELS; start++) {
        for (unsigned command = 0; command < COMMANDS; command++) {
            unsigned frame;

            fixture.system[0x118] = 0;
            fixture.system[0x119] = (uint8_t)start;
            fixture.system[0x11B] = fixture.system[0x11C] = fixture.system[0x11D] = 0;
            fixture.threads[0].pc = 0;
            body[1] = (uint8_t)command;
            event_tick(&fixture, 0);
            hash = fade_signature(hash, fields, sizeof fields / sizeof fields[0]);
            for (frame = 0; frame < FRAME_LIMIT && (fixture.system[0x118] & ACTIVE); frame++) {
                event_tick(&fixture, 0);
                hash = fade_signature(hash, fields, sizeof fields / sizeof fields[0]);
            }
            CHECK(!fixture.fault && frame < FRAME_LIMIT);
        }
    }
    CHECK(hash == BRIGHTNESS_SIGNATURE);
    return (int)failed;
}

static int test_flash_clock(void)
{
    enum { COMMANDS = 256, FRAME_LIMIT = 4096, ACTIVE = 8, BASE_MATH = 0x42 };

    const uint32_t FLASH_SIGNATURE = 0xBCEE0801u;
    static const uint16_t fields[] = {0x118, 0x121, 0x122, 0x123, 0x124, 0xBE0};
    static const uint16_t functions[16] = {0};
    static const uint8_t starts[] = {0xE0, 0xFF};
    static const uint8_t rates[] = {0, 1, 2, 0x80, 0x81, 0x7F, 0xFF};
    uint8_t body[] = {0xF1, 0, 0, 0xB2};
    const EventProgram program = {0, 0, sizeof body, 1, functions, body};
    uint32_t hash = FADE_HASH_SEED;
    unsigned failed = 0;

    instruction_fixture(&program);
    for (unsigned start = 0; start < sizeof starts; start++) {
        for (unsigned rate = 0; rate < sizeof rates; rate++) {
            for (unsigned command = 0; command < COMMANDS; command++) {
                unsigned frame;

                if ((rates[rate] == 0x7F || rates[rate] == 0xFF) && command != 0xE0 &&
                    command != 0xE1 && command != 0xFF) {
                    continue;
                }
                fixture.system[0x118] = 0;
                fixture.system[0x121] = starts[start];
                fixture.system[0x122] = 0xE0;
                fixture.system[0x123] = fixture.system[0x124] = 0;
                fixture.system[0xBDF] = fixture.system[0xBE0] = BASE_MATH;
                fixture.threads[0].pc = 0;
                body[1] = (uint8_t)command;
                body[2] = command ? rates[rate] : 0xB2;
                event_tick(&fixture, 0);
                hash = fade_signature(hash, fields, sizeof fields / sizeof fields[0]);
                for (frame = 0; frame < FRAME_LIMIT && (fixture.system[0x118] & ACTIVE); frame++) {
                    event_tick(&fixture, 0);
                    hash = fade_signature(hash, fields, sizeof fields / sizeof fields[0]);
                }
                CHECK(!fixture.fault && frame < FRAME_LIMIT);
            }
        }
    }
    CHECK(hash == FLASH_SIGNATURE);
    return (int)failed;
}
