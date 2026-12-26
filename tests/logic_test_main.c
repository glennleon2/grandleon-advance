/* Suites that need no field or battle state: storage codecs and cutscene logic. */
#include "platform.h"
#include "world.h"

#define ARENA_BYTES     65536
#define SUITES_FINISHED 0x54455354 /* "TEST" */

extern uint32_t sequence_run_tests(void), sequence_test_count, sequence_test_fail_line;
extern uint32_t ending_sequence_run_tests(void), ending_sequence_test_count;
extern uint32_t ending_sequence_test_fail_line;
extern void storage_boundary_tests(uint8_t *scratch);

static uint32_t arena[ARENA_BYTES / sizeof(uint32_t)];

/* The memory the sequence suites borrow as original work RAM. */
EventVm *world_test_events(void)
{
    return (EventVm *)(void *)arena;
}

static void add_result(uint32_t failed, uint32_t assertions, uint32_t line)
{
    g_debug[14] += failed;
    g_debug[20] += assertions;
    if (!g_debug[21]) {
        g_debug[21] = line;
    }
}

int main(void)
{
    uint32_t failed;

    platform_init();
    storage_boundary_tests((uint8_t *)arena);
    failed = ending_sequence_run_tests();
    add_result(failed, ending_sequence_test_count, ending_sequence_test_fail_line);
    failed = sequence_run_tests();
    add_result(failed, sequence_test_count, sequence_test_fail_line);
    g_debug[22] = SUITES_FINISHED;
    for (;;) {
        debug_frame();
    }
}
