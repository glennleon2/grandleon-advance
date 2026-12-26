#include "platform.h"
extern unsigned sanctum_tests(void);
extern uint32_t dream_run_tests(void), dream_test_count, dream_test_fail_line;

int main(void)
{
    platform_init();
    g_debug[14] = dream_run_tests() || sanctum_tests();
    g_debug[20] = dream_test_count;
    g_debug[21] = dream_test_fail_line;
    g_debug[22] = 0x54455354;
    for (;;) {
        debug_frame();
    }
}
