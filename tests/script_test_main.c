/* Focused cartridge for the animation-script census (tools/checks/battle_script_report.py). */
#include "platform.h"
extern uint32_t battle_script_run_tests(void), battle_script_test_count,
    battle_script_test_fail_line;

int main(void)
{
    platform_init();
    g_debug[14] = battle_script_run_tests();
    g_debug[20] = battle_script_test_count;
    g_debug[21] = battle_script_test_fail_line;
    g_debug[22] = 0x54455354u;
    for (;;) {
        debug_frame();
    }
}
