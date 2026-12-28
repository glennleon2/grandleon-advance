/* DS overlay 4:02126FE0 reloads the centered view, not E7's corner seek. */
static int test_ds_centered_view(void)
{
    enum {
        SCENE = 583,
        TILE_X = 26,
        TILE_Y = 24,
        RELOAD_VISITS = 10,
        SOURCE_X = (TILE_X - 8) * 16,
        SOURCE_Y = (TILE_Y - 7) * 16,
        CROP_X = 8,
        CROP_Y = 20
    };

    static const uint16_t instructions[] = {0x0D94, 0x0E81};

    for (unsigned index = 0; index < sizeof instructions / sizeof instructions[0]; index++) {
        EventVm *vm = &fixture.events;

        world_init(&fixture);
        CHECK(world_resume(&fixture, SCENE, 424, 400, 1));
        CHECK(vm->program->body[instructions[index]] == 0x85);
        memset(vm->threads, 0, sizeof(vm->threads));
        vm->threads[0].active = 1;
        vm->threads[0].priority = 7;
        vm->threads[0].wait_object = 0xFF;
        vm->threads[0].pc = instructions[index];
        vm->actors[0].cadence = 1;
        vm->system[0x1000] = 0;
        vm->system[0x119] = index ? 15 : 0;
        vm->system[0x11F] = 1;
        vm->player_locked = 1;
        vm->dialogue_active = vm->special_active = vm->pending_transition = 0;
        for (unsigned visit = 0; visit < RELOAD_VISITS; visit++) {
            world_tick(&fixture, 0);
            CHECK(!vm->fault && !vm->system[0x1D00] && vm->system[0x11F]);
            CHECK(event_source_camera(vm, 0) == SOURCE_X);
            CHECK(event_source_camera(vm, 1) == SOURCE_Y);
            CHECK(fixture.camera_x == SOURCE_X + CROP_X);
            CHECK(fixture.camera_y == SOURCE_Y + CROP_Y);
            CHECK(!fixture.camera_seeking && !fixture.camera_returning);
            if (visit + 1 < RELOAD_VISITS) {
                CHECK(vm->threads[0].pc == instructions[index]);
            }
        }
        CHECK(vm->threads[0].pc != instructions[index]);
    }
    return 0;
}
