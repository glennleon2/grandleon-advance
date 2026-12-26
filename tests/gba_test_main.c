#include "platform.h"
#include <string.h>
extern uint32_t game_run_tests(void);
extern uint32_t game_test_count;
extern uint32_t game_test_fail_line;
extern int collision_run_tests(void);
extern uint32_t collision_test_count, collision_test_fail_line;
extern uint32_t event_run_tests(void);
extern uint32_t event_test_count, event_test_fail_line, event_test_trace[];
extern uint32_t world_run_tests(void), world_test_count, world_test_fail_line, world_test_trace[];
extern uint32_t party_run_tests(void), party_test_count, party_test_fail_line;
extern uint32_t camera_tint_run_tests(void), camera_tint_test_count, camera_tint_test_fail_line;
extern uint32_t lavos_run_tests(void), lavos_test_count, lavos_test_fail_line;
extern uint32_t title_run_tests(void), title_test_count, title_test_fail_line;
extern uint32_t iris_run_tests(void), iris_test_count, iris_test_fail_line;
extern uint32_t gate_warp_run_tests(void), gate_warp_test_count, gate_warp_test_fail_line;
extern uint32_t battle_math_run_tests(void), battle_math_test_count, battle_math_test_fail_line;
extern uint32_t battle_ai_run_tests(void), battle_ai_test_count, battle_ai_test_fail_line;
extern uint32_t battle_run_tests(void), battle_test_count, battle_test_fail_line;
extern uint32_t battle_items_run_tests(void), battle_items_test_count, battle_items_test_fail_line;
extern uint32_t battle_escape_run_tests(void), battle_escape_test_count,
    battle_escape_test_fail_line;
extern uint32_t battle_anim_run_tests(void), battle_anim_test_count, battle_anim_test_fail_line;
extern uint32_t battle_script_run_tests(void), battle_script_test_count,
    battle_script_test_fail_line;
extern uint32_t save_run_tests(void), save_test_count, save_test_fail_line;
extern uint32_t start_menu_run_tests(void), start_menu_test_count, start_menu_test_fail_line;
extern uint32_t settings_run_tests(void), settings_test_count, settings_test_fail_line;
extern uint32_t portrait_run_tests(void), portrait_test_count, portrait_test_fail_line;
extern uint32_t shop_run_tests(void), shop_test_count, shop_test_fail_line;
extern uint32_t field_menu_run_tests(void), field_menu_test_count, field_menu_test_fail_line;
extern uint32_t extras_run_tests(void), extras_test_count, extras_test_fail_line;
extern uint32_t nds_audio_run_tests(void), nds_audio_test_count, nds_audio_test_fail_line;
extern uint32_t checkpoint_run_tests(void), checkpoint_test_count, checkpoint_test_fail_line;
extern uint32_t field_sequence_run_tests(void), field_sequence_test_count,
    field_sequence_test_fail_line;
extern uint32_t world_travel_run_tests(void), world_travel_test_count, world_travel_test_fail_line;
extern uint32_t credits_run_tests(void), credits_test_count, credits_test_fail_line;
extern uint32_t field_animation_run_tests(void), field_animation_test_count,
    field_animation_test_fail_line;

/* Exercise the actual DMA and VBlank dictionary paths on ARM, including
   repeated, nonconsecutive, zero and consecutive tile IDs and mixed jobs. */
static uint32_t tile_transfer_tests(void)
{
    static const uint16_t ids[] = {1, 2, 2, 5, 0, 3, 4};
    uint32_t pool[48], replacement = 0x87654321u;
    volatile uint32_t *out = (volatile uint32_t *)0x06010020u;
    unsigned i, pass;
    for (i = 0; i < 48; i++) {
        pool[i] = 0x10203040u + i * 0x01010101u;
    }
    for (pass = 0; pass < 2; pass++) {
        out[-1] = 0x12345678u;
        out[56] = 0xabcdef01u;
        platform_fill32(0, out, 56);
        if (pass) {
            platform_queue_copy(&replacement, out, 1);
            platform_queue_tiles(ids, pool, out, 7);
            platform_queue_copy(&replacement, out + 55, 1);
            platform_present();
        } else {
            platform_copy_tiles(ids, pool, out, 7);
        }
        for (i = 0; i < 56; i++) {
            ++g_debug[20];
            if (out[i] != (pass && i == 55 ? replacement : pool[ids[i / 8] * 8 + i % 8])) {
                return __LINE__;
            }
        }
        g_debug[20] += 2;
        if (out[-1] != 0x12345678u || out[56] != 0xabcdef01u) {
            return __LINE__;
        }
    }
    platform_copy_tiles(ids, pool, out, 0);
    platform_queue_tiles(ids, pool, out, 0);
    return 0;
}

/* The aligned runtime path must retain byte tails and VRAM-safe word tails. */
static uint32_t runtime_copy_tests(void)
{
    enum { BUFFER_BYTES = 96, PREFIX_BYTES = 8, MAX_COPY_BYTES = 80, GUARD = 0xa5 };

    uint32_t source_words[BUFFER_BYTES / sizeof(uint32_t)];
    uint32_t dest_words[BUFFER_BYTES / sizeof(uint32_t)];
    unsigned char *source = (unsigned char *)source_words;
    unsigned char *dest = (unsigned char *)dest_words;
    for (unsigned i = 0; i < BUFFER_BYTES; ++i) {
        source[i] = (unsigned char)(i * 37 + 11);
    }
    for (unsigned source_offset = 0; source_offset < sizeof(uint32_t); ++source_offset) {
        for (unsigned dest_offset = 0; dest_offset < sizeof(uint32_t); ++dest_offset) {
            for (unsigned count = 0; count <= MAX_COPY_BYTES; ++count) {
                for (unsigned i = 0; i < BUFFER_BYTES; ++i) {
                    dest[i] = GUARD;
                }
                unsigned first = PREFIX_BYTES + dest_offset;
                void *result = memcpy(dest + first, source + source_offset, count);
                ++g_debug[20];
                if (result != dest + first) {
                    return __LINE__;
                }
                for (unsigned i = 0; i < BUFFER_BYTES; ++i) {
                    unsigned char expected =
                        i >= first && i < first + count ? source[source_offset + i - first] : GUARD;
                    ++g_debug[20];
                    if (dest[i] != expected) {
                        return __LINE__;
                    }
                }
            }
        }
    }
    volatile uint32_t *video = (volatile uint32_t *)0x06010020u;
    for (unsigned words = 0; words <= MAX_COPY_BYTES / sizeof(uint32_t); ++words) {
        for (unsigned i = 0; i < BUFFER_BYTES / sizeof(uint32_t); ++i) {
            video[i] = GUARD;
        }
        memcpy((void *)video, source_words, words * sizeof(uint32_t));
        memcpy(dest_words, (const void *)video, words * sizeof(uint32_t));
        for (unsigned i = 0; i < BUFFER_BYTES / sizeof(uint32_t); ++i) {
            ++g_debug[20];
            if (video[i] != (i < words ? source_words[i] : GUARD)) {
                return __LINE__;
            }
            if (i < words) {
                ++g_debug[20];
                if (dest_words[i] != source_words[i]) {
                    return __LINE__;
                }
            }
        }
    }
    for (unsigned i = 0; i < BUFFER_BYTES; ++i) {
        ++g_debug[20];
        if (source[i] != (unsigned char)(i * 37 + 11)) {
            return __LINE__;
        }
    }
    return 0;
}

int main(void)
{
    platform_init();
    g_debug[14] = game_run_tests();
    g_debug[20] = game_test_count;
    g_debug[21] = game_test_fail_line;
    if (collision_run_tests()) {
        ++g_debug[14];
        if (!g_debug[21]) {
            g_debug[21] = collision_test_fail_line;
        }
    }
    g_debug[20] += collision_test_count;
    g_debug[14] += event_run_tests();
    g_debug[20] += event_test_count;
    if (!g_debug[21]) {
        g_debug[21] = event_test_fail_line;
    }
    g_debug[14] += party_run_tests();
    g_debug[20] += party_test_count;
    if (!g_debug[21]) {
        g_debug[21] = party_test_fail_line;
    }
    g_debug[14] += camera_tint_run_tests();
    g_debug[20] += camera_tint_test_count;
    if (!g_debug[21]) {
        g_debug[21] = camera_tint_test_fail_line;
    }
    g_debug[14] += lavos_run_tests();
    g_debug[20] += lavos_test_count;
    if (!g_debug[21]) {
        g_debug[21] = lavos_test_fail_line;
    }
    g_debug[14] += world_run_tests();
    g_debug[20] += world_test_count;
    if (!g_debug[21]) {
        g_debug[21] = world_test_fail_line;
    }
    g_debug[14] += field_sequence_run_tests();
    g_debug[20] += field_sequence_test_count;
    if (!g_debug[21]) {
        g_debug[21] = field_sequence_test_fail_line;
    }
    g_debug[14] += world_travel_run_tests();
    g_debug[20] += world_travel_test_count;
    if (!g_debug[21]) {
        g_debug[21] = world_travel_test_fail_line;
    }
    g_debug[14] += credits_run_tests();
    g_debug[20] += credits_test_count;
    if (!g_debug[21]) {
        g_debug[21] = credits_test_fail_line;
    }
    g_debug[14] += field_animation_run_tests();
    g_debug[20] += field_animation_test_count;
    if (!g_debug[21]) {
        g_debug[21] = field_animation_test_fail_line;
    }
    g_debug[14] += title_run_tests();
    g_debug[20] += title_test_count;
    if (!g_debug[21]) {
        g_debug[21] = title_test_fail_line;
    }
    g_debug[14] += iris_run_tests();
    g_debug[20] += iris_test_count;
    if (!g_debug[21]) {
        g_debug[21] = iris_test_fail_line;
    }
    g_debug[14] += gate_warp_run_tests();
    g_debug[20] += gate_warp_test_count;
    if (!g_debug[21]) {
        g_debug[21] = gate_warp_test_fail_line;
    }
    g_debug[14] += battle_math_run_tests();
    g_debug[20] += battle_math_test_count;
    if (!g_debug[21]) {
        g_debug[21] = battle_math_test_fail_line;
    }
    g_debug[14] += battle_ai_run_tests();
    g_debug[20] += battle_ai_test_count;
    if (!g_debug[21]) {
        g_debug[21] = battle_ai_test_fail_line;
    }
    g_debug[14] += battle_run_tests();
    g_debug[20] += battle_test_count;
    if (!g_debug[21]) {
        g_debug[21] = battle_test_fail_line;
    }
    g_debug[14] += battle_items_run_tests();
    g_debug[20] += battle_items_test_count;
    if (!g_debug[21]) {
        g_debug[21] = battle_items_test_fail_line;
    }
    g_debug[14] += battle_escape_run_tests();
    g_debug[20] += battle_escape_test_count;
    if (!g_debug[21]) {
        g_debug[21] = battle_escape_test_fail_line;
    }
    g_debug[14] += battle_anim_run_tests();
    g_debug[20] += battle_anim_test_count;
    if (!g_debug[21]) {
        g_debug[21] = battle_anim_test_fail_line;
    }
    g_debug[14] += battle_script_run_tests();
    g_debug[20] += battle_script_test_count;
    if (!g_debug[21]) {
        g_debug[21] = battle_script_test_fail_line;
    }
    g_debug[14] += save_run_tests();
    g_debug[20] += save_test_count;
    if (!g_debug[21]) {
        g_debug[21] = save_test_fail_line;
    }
    g_debug[14] += start_menu_run_tests();
    g_debug[20] += start_menu_test_count;
    if (!g_debug[21]) {
        g_debug[21] = start_menu_test_fail_line;
    }
    g_debug[14] += settings_run_tests();
    g_debug[20] += settings_test_count;
    if (!g_debug[21]) {
        g_debug[21] = settings_test_fail_line;
    }
    g_debug[14] += portrait_run_tests();
    g_debug[20] += portrait_test_count;
    if (!g_debug[21]) {
        g_debug[21] = portrait_test_fail_line;
    }
    g_debug[14] += shop_run_tests();
    g_debug[20] += shop_test_count;
    if (!g_debug[21]) {
        g_debug[21] = shop_test_fail_line;
    }
    g_debug[14] += nds_audio_run_tests();
    g_debug[20] += nds_audio_test_count;
    if (!g_debug[21]) {
        g_debug[21] = nds_audio_test_fail_line;
    }
    g_debug[14] += extras_run_tests();
    g_debug[20] += extras_test_count;
    if (!g_debug[21]) {
        g_debug[21] = extras_test_fail_line;
    }
    g_debug[14] += field_menu_run_tests();
    g_debug[20] += field_menu_test_count;
    if (!g_debug[21]) {
        g_debug[21] = field_menu_test_fail_line;
    }
    g_debug[14] += checkpoint_run_tests();
    g_debug[20] += checkpoint_test_count;
    if (!g_debug[21]) {
        g_debug[21] = checkpoint_test_fail_line;
    }
    {
        uint32_t failure = runtime_copy_tests();
        if (failure) {
            ++g_debug[14];
            if (!g_debug[21]) {
                g_debug[21] = failure;
            }
        }
    }
    {
        uint32_t failure = tile_transfer_tests();
        if (failure) {
            ++g_debug[14];
            if (!g_debug[21]) {
                g_debug[21] = failure;
            }
        }
    }
    {
        unsigned i;
        for (i = 0; i < 8; ++i) {
            g_debug[24 + i] = event_test_trace[i];
        }
    }
    g_debug[22] = 0x54455354u;
    for (;;) {
        debug_frame();
    }
}
