/* Original65816 FD/E292+FD/E39C fixtures; independently checked by
   tools/checks/test_field_palette_rom.py. No source CPU enters the cartridge. */
#include "field_animation.h"
#include "event_vm.h"
#include <stdint.h>
#include <string.h>
uint32_t field_animation_test_count, field_animation_test_fail_line;
extern EventVm *world_test_events(void);
#define CHECK(c)                                       \
    do {                                               \
        ++field_animation_test_count;                  \
        if (!(c)) {                                    \
            field_animation_test_fail_line = __LINE__; \
            return 1;                                  \
        }                                              \
    } while (0)

typedef struct {
    uint16_t program, tick;
    uint32_t hash;
} PaletteFixture;

static const PaletteFixture fixtures[] = {
    {3, 0, 0x94D284ADu},    {3, 1, 0x94D284ADu},    {3, 4, 0x94D284ADu},    {3, 8, 0x94D284ADu},
    {3, 16, 0xF79A9EE9u},   {3, 31, 0xF79A9EE9u},   {3, 64, 0xF79A9EE9u},   {9, 0, 0x2FBAC9EFu},
    {9, 1, 0x2FBAC9EFu},    {9, 4, 0x2FBAC9EFu},    {9, 8, 0x9B132737u},    {9, 16, 0x5177E2BFu},
    {9, 31, 0x9B132737u},   {9, 64, 0x753AE87Eu},   {10, 0, 0x31E569C5u},   {10, 1, 0x31E569C5u},
    {10, 4, 0x31E569C5u},   {10, 8, 0x0EE532ACu},   {10, 16, 0x14226D78u},  {10, 31, 0x0EE532ACu},
    {10, 64, 0x31E569C5u},  {12, 0, 0x3AE1F7B6u},   {12, 1, 0x3AE1F7B6u},   {12, 4, 0xD50D5C80u},
    {12, 8, 0x4E178FDCu},   {12, 16, 0x2BE56B9Du},  {12, 31, 0xCE5FEF98u},  {13, 0, 0x700A6747u},
    {13, 1, 0x700A6747u},   {13, 4, 0x8735D53Au},   {13, 8, 0xAE1042A6u},   {13, 16, 0x0909627Eu},
    {13, 31, 0x460C2691u},  {13, 64, 0x04AF5ECEu},  {13, 127, 0x57C706FBu}, {14, 0, 0xFA41DBA0u},
    {14, 1, 0xFA41DBA0u},   {14, 4, 0xFA41DBA0u},   {14, 8, 0x25FA0A57u},   {14, 16, 0x8AE97F98u},
    {14, 31, 0xFA41DBA0u},  {14, 64, 0xAE2FED40u},  {15, 0, 0x630ADE67u},   {15, 1, 0x630ADE67u},
    {15, 4, 0x630ADE67u},   {15, 8, 0x630ADE67u},   {15, 16, 0xAE381510u},  {15, 31, 0x630ADE67u},
    {16, 0, 0xF4633A36u},   {16, 1, 0xF4633A36u},   {16, 4, 0xF4633A36u},   {16, 8, 0xF4633A36u},
    {16, 16, 0x9F13A142u},  {16, 31, 0x4DCAC27Eu},  {16, 64, 0x4DCAC27Eu},  {17, 0, 0x4F5B767Eu},
    {17, 1, 0x4F5B767Eu},   {17, 4, 0x4F5B767Eu},   {17, 8, 0x0B5E566Eu},   {17, 16, 0x830F298Au},
    {17, 31, 0x4F5B767Eu},  {18, 0, 0x5D0B5977u},   {18, 1, 0x5D0B5977u},   {18, 4, 0x5D0B5977u},
    {18, 8, 0xC172C943u},   {18, 16, 0xC7F11427u},  {18, 31, 0x5D0B5977u},  {20, 0, 0xC5856C46u},
    {20, 1, 0xC5856C46u},   {20, 4, 0xC5856C46u},   {20, 8, 0xD3A12EE6u},   {20, 16, 0x007CE91Eu},
    {20, 31, 0x3F9BBE12u},  {20, 64, 0x3F9BBE12u},  {21, 0, 0x422D4821u},   {21, 1, 0x422D4821u},
    {21, 4, 0x422D4821u},   {21, 8, 0x422D4821u},   {21, 16, 0xECC6B015u},  {21, 31, 0x422D4821u},
    {22, 0, 0x08F72AF1u},   {22, 1, 0x08F72AF1u},   {22, 4, 0x08F72AF1u},   {22, 8, 0x6F8EFFF1u},
    {22, 16, 0x652FC7D9u},  {22, 31, 0xFD9EB683u},  {22, 64, 0x06C87C20u},  {22, 127, 0x436438F4u},
    {22, 255, 0x25ED1723u}, {24, 0, 0xE957A1BEu},   {24, 1, 0xE957A1BEu},   {24, 4, 0xE957A1BEu},
    {24, 8, 0xE957A1BEu},   {24, 16, 0x9181253Du},  {24, 31, 0x9181253Du},  {24, 64, 0xBD73B48Fu},
    {24, 127, 0x35E2EA4Cu}, {24, 255, 0xA9A6C528u}, {24, 511, 0xA9A6C528u}, {25, 0, 0x33C2100Fu},
    {25, 1, 0x33C2100Fu},   {25, 4, 0x33C2100Fu},   {25, 8, 0x33C2100Fu},   {25, 16, 0x1557E803u},
    {25, 31, 0x1557E803u},  {25, 64, 0xDA695C89u},  {25, 127, 0x1762402Fu}, {25, 255, 0xCF3579C5u},
    {25, 511, 0xCF3579C5u}, {26, 0, 0x68479732u},   {26, 1, 0x68479732u},   {26, 4, 0x68479732u},
    {26, 8, 0xB370FB14u},   {26, 16, 0x677598CEu},  {26, 31, 0xA5E074F4u},  {26, 64, 0xDDAFEB37u},
    {26, 127, 0x1223904Cu}, {26, 255, 0x9741916Eu}, {27, 0, 0x282DB283u},   {27, 1, 0x282DB283u},
    {27, 4, 0x282DB283u},   {27, 8, 0x6BD70A48u},   {27, 16, 0x1B9CDF0Eu},  {27, 31, 0xF225CB5Cu},
    {27, 64, 0x11EBC6BEu},  {27, 127, 0xE5ECCE2Cu}, {28, 0, 0x4D700C73u},   {28, 1, 0x4D700C73u},
    {28, 4, 0x4D700C73u},   {28, 8, 0xD6026B44u},   {28, 16, 0x35631942u},  {28, 31, 0x5F035678u},
    {28, 64, 0xA418BAFEu},  {28, 127, 0x410D66D8u}, {29, 0, 0xB6D2FB7Bu},   {29, 1, 0xB6D2FB7Bu},
    {29, 4, 0xB6D2FB7Bu},   {29, 8, 0xAD201D1Fu},   {29, 16, 0x50186783u},  {29, 31, 0xBFCA63EBu},
    {29, 64, 0xB6D2FB7Bu},  {29, 127, 0xE77D17DFu}, {31, 0, 0x799A9E20u},   {31, 1, 0x799A9E20u},
    {31, 4, 0x799A9E20u},   {31, 8, 0x96F6DD60u},   {31, 16, 0xB6782673u},  {31, 31, 0x07132C5Au},
    {31, 64, 0x8CF63344u},  {31, 127, 0x8E75AA85u}, {31, 255, 0xB01A2C5Eu}, {32, 0, 0xC1B98C28u},
    {32, 1, 0xC1B98C28u},   {32, 4, 0xC1B98C28u},   {32, 8, 0x1B8EF38Cu},   {32, 16, 0x89560758u},
    {32, 31, 0x587676F4u},  {32, 64, 0xC1B98C28u},  {32, 127, 0xF568BA80u}, {33, 0, 0xBF7D2DE3u},
    {33, 1, 0xBF7D2DE3u},   {33, 4, 0x5FC795B7u},   {33, 8, 0x41F1BBEBu},   {33, 16, 0xC1ACDDEBu},
    {33, 31, 0x99A1710Fu},  {33, 64, 0x24293570u},  {33, 127, 0x02CAA49Fu}, {34, 0, 0xD8978791u},
    {34, 1, 0xD8978791u},   {34, 4, 0xD8978791u},   {34, 8, 0x20A175CEu},   {34, 16, 0xE3EAB38Eu},
    {34, 31, 0xEDC35B30u},  {34, 64, 0xAD42F1BEu},  {34, 127, 0x3F81599Au}, {34, 255, 0x4FEC5139u},
    {34, 511, 0x1E9456F4u}, {39, 0, 0xC43AC201u},   {39, 1, 0xC43AC201u},   {39, 4, 0x20BEB8AAu},
    {39, 8, 0xB1CEBAC1u},   {39, 16, 0x8F924713u},  {39, 31, 0x505EA109u},  {41, 0, 0x0832DA97u},
    {41, 1, 0x0832DA97u},   {41, 4, 0x0832DA97u},   {41, 8, 0x27727CE8u},   {41, 16, 0x15F79C41u},
    {41, 31, 0x600DD70Eu},  {41, 64, 0x1DF6F421u},  {41, 127, 0x27727CE8u}, {43, 0, 0x630ADE67u},
    {43, 1, 0x630ADE67u},   {43, 4, 0x630ADE67u},   {43, 8, 0x630ADE67u},   {43, 16, 0xAE381510u},
    {43, 31, 0x630ADE67u},  {47, 0, 0x3B64B655u},   {47, 1, 0x3B64B655u},   {47, 4, 0x5C0BFF5Cu},
    {47, 8, 0x69394FADu},   {47, 16, 0x6539B147u},  {47, 31, 0x5C0BFF5Cu},  {48, 0, 0xF9C28E5Eu},
    {48, 1, 0xCD224BC6u},   {48, 4, 0xF9C28E5Eu},   {56, 0, 0xB3DA29A4u},   {56, 1, 0xB3DA29A4u},
    {56, 4, 0xB3DA29A4u},   {56, 8, 0xB3DA29A4u},   {56, 16, 0x0A15A9A4u},  {56, 31, 0xB3DA29A4u},
    {58, 0, 0x8D598C5Bu},   {58, 1, 0x8D598C5Bu},   {58, 4, 0x8D598C5Bu},   {58, 8, 0x8D598C5Bu},
    {59, 0, 0xCB5C01DCu},   {59, 1, 0xCB5C01DCu},   {59, 4, 0x2167EFE5u},   {59, 8, 0x0C0368C9u},
    {59, 16, 0x3A8D8375u},  {59, 31, 0xCB5C01DCu},  {60, 0, 0x1B19CCC2u},   {60, 1, 0x1B19CCC2u},
    {60, 4, 0x1B19CCC2u},   {60, 8, 0xFC68F3EAu},   {60, 16, 0x099A16AEu},  {60, 31, 0x79B42DB6u},
    {60, 64, 0x93DB521Au},  {61, 0, 0x0D0F076Du},   {61, 1, 0x0D0F076Du},   {61, 4, 0x0D0F076Du},
    {61, 8, 0x46E06B41u},   {61, 16, 0xC4B5CE31u},  {61, 31, 0xE299CB25u},  {61, 64, 0xBC563369u},
    {61, 127, 0x6FF007E1u}, {62, 0, 0xC5856C46u},   {62, 1, 0xC5856C46u},   {62, 4, 0xC5856C46u},
    {62, 8, 0xD3A12EE6u},   {62, 16, 0x007CE91Eu},  {62, 31, 0x3F9BBE12u},  {62, 64, 0x3F9BBE12u},
    {63, 0, 0x8C85391Cu},   {63, 1, 0x8C85391Cu},   {63, 4, 0x0F9285FFu},   {63, 8, 0xFFDF28A6u},
    {63, 16, 0x5F43E6C7u},  {63, 31, 0xB8BC74E7u},  {63, 64, 0xC71D1713u},  {67, 0, 0x4803AC1Fu},
    {67, 1, 0x4803AC1Fu},   {67, 4, 0x4803AC1Fu},   {67, 8, 0x4803AC1Fu},   {67, 16, 0x2C04A117u},
    {67, 31, 0x343514C7u},  {67, 64, 0x343514C7u},  {69, 0, 0x188597E2u},   {69, 1, 0x188597E2u},
    {69, 4, 0x188597E2u},   {69, 8, 0xF78563EFu},   {69, 16, 0x357BFA50u},  {69, 31, 0x42B941B4u},
    {69, 64, 0xA140B40Fu},  {69, 127, 0x543B4B99u}, {69, 255, 0x5C479455u}, {69, 511, 0x5C479455u},
    {70, 0, 0xE957A1BEu},   {70, 1, 0xE957A1BEu},   {70, 4, 0xE957A1BEu},   {70, 8, 0xE957A1BEu},
    {70, 16, 0x9181253Du},  {70, 31, 0x9181253Du},  {70, 64, 0xBD73B48Fu},  {70, 127, 0x35E2EA4Cu},
    {70, 255, 0xA9A6C528u}, {70, 511, 0xA9A6C528u}, {71, 0, 0x33C2100Fu},   {71, 1, 0x33C2100Fu},
    {71, 4, 0x33C2100Fu},   {71, 8, 0x33C2100Fu},   {71, 16, 0x1557E803u},  {71, 31, 0x1557E803u},
    {71, 64, 0xDA695C89u},  {71, 127, 0x1762402Fu}, {71, 255, 0xCF3579C5u}, {71, 511, 0xCF3579C5u},
    {72, 0, 0x55C7937Eu},   {72, 1, 0x55C7937Eu},   {72, 4, 0xE8287DBCu},   {72, 8, 0x4E178FDCu},
    {72, 16, 0x2BE56B9Du},  {72, 31, 0xCE5FEF98u},  {72, 64, 0x2BE56B9Du},  {73, 0, 0x3D205053u},
    {73, 1, 0x3D205053u},   {73, 4, 0x3D205053u},   {73, 8, 0x17B1B36Eu},   {73, 16, 0x68DA3365u},
    {73, 31, 0x3D205053u},  {73, 64, 0x3D205053u},  {73, 127, 0x17B1B36Eu}, {74, 0, 0xC5856C46u},
    {74, 1, 0xC5856C46u},   {74, 4, 0xC5856C46u},   {74, 8, 0xD3A12EE6u},   {74, 16, 0x007CE91Eu},
    {74, 31, 0x3F9BBE12u},  {74, 64, 0x3F9BBE12u},  {75, 0, 0xE3400F46u},   {75, 1, 0xE3400F46u},
    {75, 4, 0xE3400F46u},   {75, 8, 0x422ABCD4u},   {75, 16, 0x7FE77322u},  {75, 31, 0x45D9DD70u},
    {75, 64, 0x5CCD4853u},  {75, 127, 0xC471C033u}, {75, 255, 0x7A92263Du}, {77, 0, 0xF0F99A98u},
    {77, 1, 0xF0F99A98u},   {77, 4, 0xF0F99A98u},   {77, 8, 0x86D8A170u},   {77, 16, 0x52307A98u},
    {77, 31, 0x8A34A76Cu},  {77, 64, 0x93E9A9DCu},  {80, 0, 0x20E42079u},   {80, 1, 0x20E42079u},
    {80, 4, 0x20E42079u},   {80, 8, 0x20E42079u},   {80, 16, 0x8A018671u},  {80, 31, 0xF5EA08D1u},
    {80, 64, 0xF5EA08D1u},  {82, 0, 0x9A36DE32u},   {82, 1, 0x9A36DE32u},   {82, 4, 0x9A36DE32u},
    {82, 8, 0x9B220D8Du},   {82, 16, 0xC3150CA1u},  {82, 31, 0x55E8A4BFu},  {82, 64, 0xABA50F94u},
    {82, 127, 0x55E8A4BFu}, {85, 0, 0xCEE93CDCu},   {85, 1, 0xCEE93CDCu},   {85, 4, 0xB4542464u},
    {85, 8, 0xB8333BBCu},   {85, 16, 0xE1497B68u},  {85, 31, 0x92C15EA0u},  {87, 0, 0xBC3F618Fu},
    {87, 1, 0xBC3F618Fu},   {87, 4, 0xBC3F618Fu},   {87, 8, 0x150ECBFFu},   {87, 16, 0xB06493C0u},
    {87, 31, 0x4E8E2A32u},  {87, 64, 0x642D9011u},  {87, 127, 0x09E5610Au}, {87, 255, 0xAFA391A0u}};

uint32_t field_animation_run_tests(void)
{
    uint16_t colors[256], phases[CT_MAP_PALETTE_TRACKS];
    EventVm *vm = world_test_events();
    unsigned program = 0xffff, visit = 0, scene = CT_OPENING_SCENE_COUNT;
    field_animation_test_count = field_animation_test_fail_line = 0;
    for (unsigned n = 0; n < sizeof(fixtures) / sizeof(fixtures[0]); n++) {
        const PaletteFixture *f = fixtures + n;
        const CtFieldPalette *p = ct_field_palettes + f->program;
        CtMapPalette map = {p, 0, 0};
        uint32_t hash = 2166136261u;
        memset(colors, 0, sizeof(colors));
        memset(phases, 0xFF, sizeof(phases));
        (void)field_palette_apply(&map, colors, phases, f->tick);
        for (unsigned i = 0; i < p->count; i++) {
            const CtPaletteTrack *t = p->tracks + i;
            for (unsigned c = 0; c < t->count; c++) {
                unsigned color = colors[t->first + c];
                hash = (hash ^ (color & 255)) * 16777619u;
                hash = (hash ^ (color >> 8)) * 16777619u;
            }
        }
        CHECK(hash == f->hash);
        CHECK(!field_palette_apply(&map, colors, phases, f->tick));
        if (program != f->program) {
            program = f->program;
            visit = 0;
            for (scene = 0; scene < CT_OPENING_SCENE_COUNT; scene++) {
                if (ct_opening_scenes[scene].id < 496 &&
                    event_scene_palette_ids[ct_opening_scenes[scene].id] == program) {
                    break;
                }
            }
            if (scene < CT_OPENING_SCENE_COUNT) {
                event_init(vm);
                vm->scene = ct_opening_scenes[scene].id;
                memcpy(vm->system + 0x520, event_map_palette_seeds[program], 72);
                memcpy(vm->system + 0x2000, event_map_palette_initial[program], 256);
                memcpy(vm->system + 0x2200, event_map_palette_initial[program], 256);
            }
        }
        if (scene < CT_OPENING_SCENE_COUNT) {
            while (visit < f->tick) {
                event_palette_tick(vm);
                ++visit;
            }
            for (unsigned i = 0; i < p->count; i++) {
                const CtPaletteTrack *t = p->tracks + i;
                for (unsigned c = t->first; c < t->first + t->count; c++) {
                    const uint8_t *live = vm->system + 0x2200 + c * 2;
                    CHECK((unsigned)(live[0] | live[1] << 8) == colors[c]);
                }
            }
        }
    }
    {
        static const uint16_t durations[] = {4, 4, 8}, values[] = {11, 22, 33};
        static const CtPaletteTrack track = {values, durations, 3, 0, 16, 1, 1};
        static const CtFieldPalette program = {&track, 1};
        static const CtPaletteBinding binding = {129, 1};
        CtMapPalette map = {&program, &binding, 1};
        memset(colors, 0, sizeof(colors));
        memset(phases, 0xFF, sizeof(phases));
        CHECK(field_palette_apply(&map, colors, phases, 4));
        CHECK(colors[1] == 22 && colors[129] == 22);
        CHECK(field_palette_apply(&map, colors, phases, 0xFFFFFFFFu));
        CHECK(colors[1] == 33 && colors[129] == 33);
        CHECK(!colors[0] && !colors[128] && !colors[130]);
        CHECK(field_animation_phase(durations, 3, 0, 0, 16) == 0);
        CHECK(field_animation_phase(durations, 3, 4, 0, 16) == 1);
        CHECK(field_animation_phase(durations, 3, 16, 0, 16) == 0);
        CHECK(field_animation_phase(durations, 3, 5, 4, 12) == 1);
        /* The hold names the phase and the ticks left in it, over several periods. */
        for (uint32_t tick = 0; tick < 48; tick++) {
            unsigned left, phase = field_animation_hold(durations, 3, tick, &left);
            CHECK(phase == field_animation_phase(durations, 3, tick, 0, 16));
            CHECK(left > 0);
            CHECK(field_animation_phase(durations, 3, tick + left - 1, 0, 16) == phase);
            CHECK(field_animation_phase(durations, 3, tick + left, 0, 16) != phase);
        }
        {
            unsigned left;
            CHECK(field_animation_hold(durations, 1, 100, &left) == 0 && left == UINT32_MAX);
        }
    }
    for (unsigned i = 0; i < CT_OPENING_SCENE_COUNT; i++) {
        const CtMapPalette *m = ct_map_palettes + i;
        CHECK(m->binding_count <= 128);
        for (unsigned j = 0; j < m->binding_count; j++) {
            CHECK(m->bindings[j].destination >= 128);
            CHECK(m->bindings[j].source < 128);
        }
    }
    return 0;
}
