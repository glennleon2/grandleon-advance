#include "battle_results.h"
#include "battle_data.h"

/* The victory messages, one per window as on the SNES ("Got 6 experience
   point(s)!", "Got 3 tech point(s)!", "Found 36G!"), worded with a proper
   singular/plural for the GBA. */
unsigned battle_result_format(char out[48], enum CtBattleResultKind kind, uint32_t value)
{
    char digits[10];
    const char *prefix, *suffix;
    unsigned count = 0, length = 0;
    switch (kind) {
    case CT_BATTLE_RESULT_EXPERIENCE:
        prefix = "Got ";
        suffix = value == 1 ? " experience point!" : " experience points!";
        break;
    case CT_BATTLE_RESULT_TECH:
        prefix = "Got ";
        suffix = value == 1 ? " tech point!" : " tech points!";
        break;
    case CT_BATTLE_RESULT_GOLD:
        prefix = "Found ";
        suffix = " gold!";
        break;
    default:
        out[0] = 0;
        return 0;
    }
    /* Ten decimal digits cover the complete uint32_t range. The longest
       prefix and suffix total 25 bytes, so every message fits 48 bytes. */
    do {
        digits[count++] = (char)('0' + value % 10);
        value /= 10;
    } while (value);
    while (*prefix) {
        out[length++] = *prefix++;
    }
    while (count) {
        out[length++] = digits[--count];
    }
    while (*suffix) {
        out[length++] = *suffix++;
    }
    out[length] = 0;
    return length;
}

static char *append(char *out, const char *text)
{
    while (*text) {
        *out++ = *text++;
    }
    *out = 0;
    return out;
}

/* The character whose single tech this is. */
static unsigned tech_owner(unsigned tech)
{
    unsigned character = CT_BATTLE_PC_COUNT - 1;

    while (character && tech < ct_battle_tech_ranges[character][0]) {
        --character;
    }
    return character;
}

void battle_result_learned(char out[48], const EventVm *vm, unsigned tech)
{
    const char *ending = tech < CT_TECH_FIRST_DUAL     ? "!"
                         : tech < CT_TECH_FIRST_TRIPLE ? " dual tech!"
                                                       : " triple tech!";

    if (tech < CT_TECH_FIRST_DUAL) {
        out = append(append(out, vm->names[tech_owner(tech)]), " learned ");
    } else {
        out = append(out, "Learned ");
    }
    append(append(out, battle_tech_name(vm->system, tech)), ending);
}
