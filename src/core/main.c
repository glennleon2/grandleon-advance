#ifdef CTA_BOSS_PROBE
#include <stdint.h>
volatile uint32_t g_boss_probe[3];
#endif
#include "attract_cues.h"
#include "raster_scratch.h"
#include "audio.h"
#include "platform.h"
#include "render.h"
#include "world.h"
#include "title_intro.h"
#include "mode_workspace.h"
#include "save.h"
#include "start_menu.h"
#include "settings.h"
#include "field_menu.h"
#include "extras.h"
#include "held_scroll.h"
#include "menu_sound.h"
#include "theater.h"
#include "credits.h"
#include "ending_stop.h"
#include "health_warning.h"
#include "sequence_host.h"
#include "portal.h"
#include "arena.h"
#include "arena_match.h"
#include "arena_wireless.h"
#ifdef CTA_DEVELOPER_MENU
#include "checkpoint.h"
#include "battle_lab.h"
#endif
#include <string.h>
#ifdef CTA_DEVELOPER_MENU
volatile uint32_t g_audio_trace[17];
#endif

WorldState g_world;
static CtSequenceHost sequence_host;
static uint32_t sequence_vblank;
static unsigned sequence_ticks; /* updates the last pass ran */
volatile uint32_t g_opening_debug[64];

/* Separate startup state: field events remain frozen until name confirmation. */
/* The harness reads these numbers from g_boot_debug[1], so they stay fixed;
   6 is unused. */
enum {
    BOOT_LOAD,
    BOOT_SETUP,
    BOOT_TITLE,
    BOOT_BATTLE_MODE,
    BOOT_NAME,
    BOOT_PLAY,
    BOOT_START_MENU = 7,
    BOOT_DEVELOPER,
    BOOT_EXTRAS,
    BOOT_CREDITS,
    BOOT_SEQUENCE
};

/* The title screen and battles take turns in this block; see mode_workspace.h. */
CtModeWorkspace g_mode_workspace;
static CtTitleIntro *const title = &g_mode_workspace.title.intro;
static CtStartMenu start_menu;
static CtSaveMenu save_menu;
/* Menu1 owns the ordinary field pages; menu7/8 host Save and Settings. */
static CtSettingsMenu settings_menu;
static CtCredits credits;
/* Shown once at power on, ahead of the original black lead-in. */
static CtHealthWarning health_warning;
/* Black screen before the title: no layers, backdrop darkened. */
static uint32_t black_row[VIDEO_RASTER_WORDS] = {0x0001, 0x0008,     0, 0, 0,      0,          0, 0,
                                                 0x0100, 0x01000000, 0, 0, 0x0100, 0x01000000, 0, 0,
                                                 0,      0x00a000a0, 0, 0, 0x00e0, 16};
static unsigned boot_phase, boot_frames, wait_mode;
static uint32_t total_frames;
static uint16_t boot_previous_keys;
static uint8_t sound_mailbox[4];
static uint8_t title_music_flags[9];
volatile uint32_t g_boot_debug[16];
#ifdef CTA_DEVELOPER_MENU
/* Separate from WorldState: opening this overlay never advances or changes
   a field event, battle, menu cursor or persistent save. */
volatile uint32_t g_developer_debug[8];
static unsigned developer_active, developer_resume, developer_cursor, developer_error;
static unsigned developer_last = UINT32_MAX;
static uint16_t developer_previous_keys;
#endif
extern volatile uint32_t g_render_profile[8];
extern char _ewram_used, _iwram_used, _rom_end;

/* Discovery uses presentation idle time, after the picture and audio page
   are ready. Four scanlines cover the bounded 69-title lookup on a new song. */
enum { MUSIC_DISCOVERY_SCANLINES = 4 };

static void remember_music(void)
{
    uint8_t *flags;

    if (boot_phase == BOOT_EXTRAS) {
        return;
    }
    flags = boot_phase <= BOOT_TITLE || boot_phase == BOOT_START_MENU
                ? title_music_flags
                : g_world.events.system + CT_EXTRAS_MUSIC_FLAGS_OFFSET;
    extras_register_song(flags, audio_song());
}

static void present_with_music_discovery(void)
{
    if (platform_lines_left() >= MUSIC_DISCOVERY_SCANLINES) {
        remember_music();
        platform_present_end();
    } else {
        platform_present_end();
        remember_music();
    }
}

static void sequence_reboot(void)
{
    platform_video_clear();
    platform_frame_bank(PLATFORM_BANK_FIELD);
    audio_command(0xF0, 0, 0, 0);
    audio_command(0x70, 0, 0, 0);
    world_init(&g_world);
    g_world.audio_count = 0;
    g_video.raster = black_row;
    g_video.raster_width = 0;
    g_video.mosaic = 0;
    boot_frames = 0;
    boot_phase = BOOT_LOAD;
}

/* Completion data: once an ending is over, its place in the Ending Log can be added to any
   file, as on the DS, and the title follows. */
enum { COMPLETION_KEYS = GAME_KEY_A | GAME_KEY_B | GAME_KEY_START };
/* A press counts once the last picture has been up this long, so that buttons meant for the
   dialogue do not cut it off. */
enum { LAST_PICTURE_FRAMES = 300 };
static uint8_t completion_leaves; /* closing the page goes to the title */
static uint16_t last_picture_frames;

static void sequence_host_fault(void)
{
    g_sequence_debug[0] = 0x46415554;
    sequence_host.active = 0;
    sequence_reboot();
}

/* The original's demo is location 433's program. Its actor 0 skips the
   title while 7F:0062 is 1 and calls actor 1's function 3 (`04 02 33`),
   which sets 7F:0057 bit 2 and enters location 501; each room's own program
   then plays its part and 433 steps the demo on 7F:0062. When the original's
   title idles out, every 7F byte is zero except 7F:0062 = 1. */
enum { ATTRACT_CONTROLLER_SCENE = 433 };

/* The title song's lead over the title's picture, in refreshes. */
enum { TITLE_SETUP_FRAMES = 43 };

/* g_world holds a new game that nothing has touched: New Game starts at once. */
static uint8_t world_is_new;

/* The title has ended and shows black ($2100 bit 7) for a picture. */
enum { TITLE_BLANKED = 0x80 };
static uint8_t title_closed;

static void title_start(void);
static void completion_page_open(void);
static uint8_t attract_native_running;
static uint16_t attract_native_keys;

static int attract_native_begin(void)
{
    world_init(&g_world);
    g_world.audio_count = 0;
    g_world.menu = 0;
    g_video.raster = 0;
    g_world.events.global[STORY_ATTRACT_STEP] = 1;
    g_world.attract_demo = 1;
    /* The original's demo runs with $2990-$2992 at New Game's $84 $A0 $01, in Wait. */
    settings_new_game(g_world.events.system, 0);
    if (!world_resume(&g_world, ATTRACT_CONTROLLER_SCENE, 0, 0, 0)) {
        world_init(&g_world);
        return 0;
    }
    attract_native_running = 1;
    attract_native_keys = 0xFFFF;
    attract_cues_begin(platform_vblanks());
    return 1;
}

/* Whether the running demo waits for its song before the next part. Never outside the demo. */
static int attract_native_waits(AttractCueKind kind)
{
    return attract_native_running &&
           attract_cue_waits(kind, g_world.events.scene, platform_vblanks());
}

/* Whether the demo's room, or the fight in it, waits before its next step. */
static int attract_native_room_waits(void)
{
    if (!attract_native_running) {
        return 0;
    }
    return attract_native_waits(ATTRACT_CUE_ROOM) ||
           (g_world.battle.phase == BATTLE_INTRO && attract_native_waits(ATTRACT_CUE_FIGHT)) ||
           (g_world.battle.phase == BATTLE_VICTORY && attract_native_waits(ATTRACT_CUE_FIGHT_CLOSE));
}

static void attract_native_end(void)
{
    platform_video_blank();
    platform_frame_bank(PLATFORM_BANK_FIELD);
    audio_command(0xF0, 0, 0, 0);
    audio_command(0x70, 0, 0, 0);
    sequence_host.active = 0;
    world_init(&g_world);
    g_world.audio_count = 0;
    g_video.mosaic = 0;
    attract_native_running = 0;
    title_start();
}

/* The demo plays with the pad at rest. A newly pressed button returns to the
   title, as holding one does on the original. */
static uint16_t attract_native_input(uint16_t keys)
{
    uint16_t pressed = (uint16_t)(keys & ~attract_native_keys);
    attract_native_keys = keys;
    if (pressed) {
        attract_native_end();
        boot_previous_keys = keys;
        return 0;
    }
    /* Sequences and fights reinitialise the world on return; the flag
       stays with the demo. */
    g_world.attract_demo = 1;
    return 0;
}

static void title_mail(void *ctx, int off, uint8_t value)
{
    (void)ctx;
    sound_mailbox[off & 3] = value;
}

static void title_post(void *ctx)
{
    (void)ctx;
    audio_command(sound_mailbox[0], sound_mailbox[1], sound_mailbox[2], sound_mailbox[3]);
}

static uint16_t title_joy(uint16_t keys)
{
    uint16_t joy = 0;
    static const uint16_t bits[10] = {0x0080, 0x8000, 0x2000, 0x1000, 0x0100,
                                      0x0200, 0x0800, 0x0400, 0x0010, 0x0020};
    for (unsigned i = 0; i < 10; i++) {
        if (keys & (1u << i)) {
            joy |= bits[i];
        }
    }
    return joy;
}

/* The title's exit leaves the music fading to silence, and a room entered under a held song
   ($7F01ED) plays it at the volume it finds. */
static void music_full_volume(void)
{
    audio_command(0x81, 0, 0xFF, 0xFF);
}

/* The song starts here, and the picture TITLE_SETUP_FRAMES later on every way
   into the title, so the two end together. */
static void title_start(void)
{
    CtTitleSoundSink sink = {0, title_mail, title_post, 0};
    save_completion_offer(0);
    title_closed = 0;
    boot_frames = 0;
    boot_phase = BOOT_SETUP;
    g_video.raster = black_row;
    g_video.raster_width = 0;
    g_video.mosaic = 0;
    /* The SNES reaches its title from a reset that reloads the sound driver
       at full volume. The title's own exit fades music to silence ($81 to
       0) and $10 does not undo that, so restore it before the title song. */
    music_full_volume();
    CtTitleIntroSetSoundSink(title, &sink);
    CtTitleIntroReset(title);
    CtTitleIntroSetupSound(title);
    CtTitleRenderBegin();
}

static void completion_page_close(void)
{
    completion_leaves = 0;
    audio_command(0xF0, 0, 0, 0);
    audio_command(0x70, 0, 0, 0);
    attract_native_running = 0;
    g_world.menu = 0;
    title_start();
}

static void completion_page_open(void)
{
    completion_leaves = 1;
    g_world.events.special_active = 0;
    g_video.raster = 0;
    if (!save_valid_mask()) {
        completion_page_close();
        return;
    }
    completion_menu_begin(&save_menu, save_valid_mask(), save_active_slot());
    g_world.menu = 7;
    g_world.name_cursor = save_menu.cursor;
    g_world.name_prompt = (uint8_t)save_menu_prompt(&save_menu);
}

/* Count the frames of an ending's last picture; whether it has been up long enough. */
static int last_picture_seen(int shown)
{
    if (!shown) {
        last_picture_frames = 0;
    } else if (last_picture_frames < LAST_PICTURE_FRAMES) {
        last_picture_frames++;
    }
    return last_picture_frames >= LAST_PICTURE_FRAMES;
}

/* Whether a press at an ending's last picture, or its return to the title, opens the page. */
static int completion_due_now(uint16_t keys)
{
    const EventVm *v = &g_world.events;

    if (!save_completion_due() || completion_leaves) {
        return 0;
    }
    if (v->special_active == 6 || v->special_active == 7) {
        return 1;
    }
    return last_picture_seen(!g_world.menu && ending_stopped(v)) &&
           (keys & ~g_world.previous_keys & COMPLETION_KEYS);
}

/* Add everything collected so far to the chosen file. */
static void completion_record(void)
{
    int saved = save_record_collection(save_menu.cursor, g_world.events.system + 0x2F00);

    if (saved) {
        menu_sound_saved();
    } else {
        menu_sound_refused();
    }
    save_menu.result = saved ? CT_COMPLETION_SAVED : CT_COMPLETION_FAILED;
}

/* An ordinary defeat ends the game: "The party has fallen..." holds while
   the game-over song plays, then the picture and the music fade out
   together and the title begins. A or START cuts the hold short. Scripted
   losses ($2A1F bit 5: Gato, the Magus fight) keep their field
   continuation and never come here. */
enum {
    DEFEAT_HOLD_FRAMES = 150,
    DEFEAT_FADE_STEP_FRAMES = 4,
    DEFEAT_FADE_FRAMES = 15 * DEFEAT_FADE_STEP_FRAMES,
    DEFEAT_MUSIC_FADE = 0x1C
};

static unsigned defeat_frames;

static int ordinary_defeat_shown(void)
{
    return g_world.battle.phase == BATTLE_DEFEAT && !g_world.battle.timer &&
           !(g_world.events.system[SAVED_BATTLE_ROOM_FLAGS] & 0x20);
}

/* One frame of the defeat ending; 1 once the screen is black. */
static int defeat_ending_tick(uint16_t keys)
{
    uint8_t *brightness = &g_world.events.system[0x119];
    unsigned fade;

    if (!ordinary_defeat_shown()) {
        defeat_frames = 0;
        return 0;
    }
    if (defeat_frames < DEFEAT_HOLD_FRAMES &&
        ((keys & ~g_world.previous_keys) & (GAME_KEY_A | GAME_KEY_START))) {
        defeat_frames = DEFEAT_HOLD_FRAMES;
    }
    if (defeat_frames == DEFEAT_HOLD_FRAMES) {
        audio_command(0x81, DEFEAT_MUSIC_FADE, 0, 0);
    }
    ++defeat_frames;
    if (defeat_frames <= DEFEAT_HOLD_FRAMES) {
        return 0;
    }
    fade = (defeat_frames - DEFEAT_HOLD_FRAMES) / DEFEAT_FADE_STEP_FRAMES;
    *brightness = (uint8_t)((*brightness & 0xF0) | (fade < 15 ? 15 - fade : 0));
    return defeat_frames >= DEFEAT_HOLD_FRAMES + DEFEAT_FADE_FRAMES + DEFEAT_FADE_STEP_FRAMES;
}

static unsigned plus_mask(void)
{
    unsigned mask = 0, i;
    for (i = 0; i < CT_SAVE_SLOTS; i++) {
        if (save_new_game_plus_available(i)) {
            mask |= 1u << i;
        }
    }
    return mask;
}

/* Open title Extras on a file, reading only what it has collected. */
static void extras_open_file(unsigned slot)
{
    uint8_t music[CT_EXTRAS_MUSIC_FLAGS_BYTES] = {0};
    uint8_t collection[CT_EXTRAS_COLLECTION_BYTES] = {0};
    uint8_t views[CT_EXTRAS_VIEW_FLAGS_BYTES] = {0};
    uint8_t learned[71] = {0};
    uint8_t roster[9];
    char names[8][8] = {{0}};

    uint8_t options = 0;
    extras_begin(&g_extras, CT_EXTRAS_HOME, slot);
    (void)save_read_system(slot, SAVED_GAUGE_OPTIONS, &options, sizeof(options));
    extras_set_translation(&g_extras, options);
    (void)save_read_names(slot, names);
    extras_set_names(&g_extras, (const char (*)[8])names);
    (void)save_read_system(slot, CT_EXTRAS_MUSIC_FLAGS_OFFSET, music, sizeof(music));
    extras_set_music_flags(&g_extras, music);
    (void)save_read_system(slot, CT_EXTRAS_COLLECTION_OFFSET, collection, sizeof(collection));
    extras_set_collection_flags(&g_extras, collection);
    memset(roster, 0x80, sizeof(roster));
    (void)save_read_system(slot, CT_EXTRAS_VIEW_FLAGS_OFFSET, views, sizeof(views));
    if (save_read_system(slot, 0x2837, learned, sizeof(learned)) &&
        save_read_system(slot, 0x2980, roster, sizeof(roster))) {
        extras_collect_snapshot(views, learned, roster, g_extras.collection_flags,
                                g_extras.music_flags, save_summary(slot)->chapter);
    }
    extras_set_view_flags(&g_extras, views);
}

/* Keep music first heard in title Extras in the file being viewed. */
static __attribute__((noinline)) void extras_save_music(void)
{
    uint8_t collection[256] = {0};

    memcpy(collection + CT_EXTRAS_MUSIC_FLAGS_OFFSET - CT_EXTRAS_COLLECTION_OFFSET,
           g_extras.music_flags, sizeof(g_extras.music_flags));
    (void)save_record_collection(g_extras.selected_slot, collection);
}

/* One update of the title's Extras. Returns 1 when leaving it. */
static unsigned extras_title_input(uint16_t pressed)
{
    uint8_t heard[CT_EXTRAS_MUSIC_FLAGS_BYTES];
    unsigned leaving;
    unsigned added = 0;

    memcpy(heard, g_extras.music_flags, sizeof(heard));
    leaving = extras_input(&g_extras, pressed);
    for (unsigned i = 0; i < sizeof(heard); i++) {
        added |= heard[i] ^ g_extras.music_flags[i];
    }
    if (added) {
        extras_save_music();
    }
    return leaving;
}

enum {
    FADE_ALL_COMMAND = 0x80, /* the original fade of music and effects */
    MOVIE_FADE_STEPS = 4,    /* of seven sequencer ticks each, 147 ms */
    MOVIE_FADE_VBLANKS = 14  /* the fade, and the pages already mixed before it */
};

/* A movie stops the sound hardware, which holds the last sample it played. Cut inside the
   menu's chime that level would drop out later with a pop, so the sound fades first. */
static void fade_before_movie(void)
{
    uint32_t start = platform_vblanks();

    audio_command(FADE_ALL_COMMAND, MOVIE_FADE_STEPS, 0, 0);
    while (platform_vblanks() - start < MOVIE_FADE_VBLANKS) {
    }
}

/* Leave for the Theater movie the page chose; the cartridge restarts after it. */
static void extras_play_movie(void)
{
    TheaterReturn back;

    back.slot = (uint8_t)g_extras.selected_slot;
    back.cursor = (uint8_t)g_extras.cursor;
    back.scroll = (uint8_t)g_extras.scroll;
    memcpy(back.title_music_flags, title_music_flags, sizeof(back.title_music_flags));
    fade_before_movie();
    theater_play(g_extras.movie, &back, g_extras.snes_items);
}

/* Startup after a movie: the Theater page as it was left. Extras is silent,
   since the title's music ends at the file menu. */
static void extras_after_movie(const TheaterReturn *back)
{
    health_warning.phase = CT_HEALTH_WARNING_DONE;
    memcpy(title_music_flags, back->title_music_flags, sizeof(title_music_flags));
    start_menu_begin(&start_menu, save_valid_mask(), plus_mask());
    extras_open_file(back->slot);
    extras_open_theater(&g_extras, back->cursor, back->scroll);
    /* The key that stopped the movie may still be down. */
    boot_previous_keys = GAME_KEY_MASK;
    g_world.menu = 11;
    boot_phase = BOOT_EXTRAS;
}

/* The title has faded out: a new game is made ready while nothing is on show. */
static void title_open_files(void)
{
    title_closed = 0;
    g_video.raster = 0;
    world_init(&g_world);
    world_is_new = 1;
    save_init();
    start_menu_begin(&start_menu, save_valid_mask(), plus_mask());
    g_world.menu = 6;
    g_world.name_cursor = start_menu.cursor;
    /* A press made before the menu shows chooses nothing on it. */
    boot_previous_keys = GAME_KEY_MASK;
    boot_phase = BOOT_START_MENU;
}

static void boot_tick(uint16_t keys, unsigned elapsed)
{
    uint16_t pressed = (uint16_t)(keys & ~boot_previous_keys);
    boot_previous_keys = keys;
    if (boot_phase <= BOOT_TITLE) {
        for (unsigned tick = 0; tick < elapsed; tick++) {
            if (boot_phase == BOOT_LOAD) {
                if (health_warning.phase != CT_HEALTH_WARNING_DONE) {
                    if (ct_health_warning_tick(&health_warning, tick ? 0 : pressed)) {
                        g_video.raster = black_row;
                        g_video.raster_width = 0;
                    }
                } else if (++boot_frames == 112) {
                    title_start();
                }
            } else if (boot_phase == BOOT_SETUP) {
                if (++boot_frames == TITLE_SETUP_FRAMES) {
                    boot_phase = BOOT_TITLE;
                    boot_frames = 0;
                }
            } else if (title_closed) {
                title_open_files();
                break;
            } else {
                CtTitleIntroInput(title, title_joy(keys));
                if (!CtTitleIntroTick(title)) {
                    if (title->exitFlag) {
                        /* One black picture, and the file menu loads behind it. */
                        title->l.bri = TITLE_BLANKED;
                        title_closed = 1;
                    } else {
                        /* Idle: the original fades into its attract demo. */
                        if (attract_native_begin()) {
                            boot_phase = BOOT_PLAY;
                        } else {
                            title_start();
                        }
                    }
                    break;
                }
            }
        }
    } else if (boot_phase == BOOT_START_MENU) {
        unsigned old_cursor = start_menu.cursor;
        unsigned action = start_menu_input(&start_menu, pressed);
        g_world.name_cursor = start_menu.cursor;
        if (old_cursor != start_menu.cursor) {
            g_world.name_prompt = 0;
        }
        g_world.name_prompt = start_menu.plus_select == CT_START_PICK_ARENA    ? 4
                              : start_menu.plus_select == CT_START_PICK_EXTRAS ? 3
                              : start_menu.plus_select == CT_START_PICK_PLUS   ? 2
                                                                               : 0;
        int untouched = world_is_new;

        if (action != CT_START_NONE) {
            world_is_new = 0;
        }
        if (action == CT_START_NEW_GAME) {
            if (!untouched) {
                world_init(&g_world);
            }
            g_world.name_prompt = 0;
            g_world.menu = 5;
            g_world.name_cursor = 0;
            wait_mode = 0;
            memcpy(g_world.events.system + CT_EXTRAS_MUSIC_FLAGS_OFFSET, title_music_flags, 9);
            boot_phase = BOOT_BATTLE_MODE;
        } else if (action == CT_START_CONTINUE || action == CT_START_ARENA) {
            unsigned slot = start_menu_slot(&start_menu);
            int loaded = action == CT_START_ARENA ? save_enter_arena(&g_world, slot)
                                                  : save_continue(&g_world, slot);
            if (loaded) {
                music_full_volume();
                g_world.previous_keys = g_world.player.prev_keys = g_world.events.previous_keys =
                    keys;
                wait_mode = (g_world.events.system[SAVED_BATTLE_OPTIONS] & 0x40) ? 0 : 1;
                settings_loaded(g_world.events.system);
                boot_phase = BOOT_PLAY;
            } else {
                /* A source-script load can fail after creating transient
                   field state. Rebuild the neutral menu world before retry. */
                world_init(&g_world);
                g_world.audio_count = 0;
                save_init();
                start_menu_begin(&start_menu, save_valid_mask(), plus_mask());
                start_menu.cursor = 0;
                g_world.menu = 6;
                g_world.name_cursor = 0;
            }
        } else if (action == CT_START_NEW_GAME_PLUS) {
            if (save_new_game_plus(&g_world, start_menu_slot(&start_menu))) {
                g_world.menu = 5;
                g_world.name_cursor = 0;
                wait_mode = 0;
                boot_phase = BOOT_BATTLE_MODE;
            } else {
                g_world.name_prompt = 1;
            }
        } else if (action == CT_START_EXTRAS) {
            extras_open_file(start_menu_slot(&start_menu));
            g_world.menu = 11;
            boot_phase = BOOT_EXTRAS;
        } else if (action == CT_START_TITLE) {
            g_world.menu = 0;
            title_start();
        }
    } else if (boot_phase == BOOT_CREDITS) {
        if (!ct_credits_tick(&credits)) {
            render_invalidate();
            (void)world_sequence_resume(&g_world);
            g_world.previous_keys = g_world.player.prev_keys = g_world.events.previous_keys = keys;
            boot_phase = BOOT_PLAY;
        }
    } else if (boot_phase == BOOT_SEQUENCE) {
        int result = 0;
        if (sequence_host.operand == 7) {
            result = sequence_host_tick(&sequence_host, &g_world, keys);
        } else {
            uint32_t through = platform_vblanks();
            /* The race samples every hardware refresh. If a presentation
               runs late, consume those inputs in order before drawing. */
            sequence_ticks = 0;
            while (sequence_vblank != through && !result) {
                ++sequence_vblank;
                ++sequence_ticks;
                uint32_t oldest = through - (PLATFORM_KEY_HISTORY - 1);
                uint32_t sample =
                    through - sequence_vblank >= PLATFORM_KEY_HISTORY ? oldest : sequence_vblank;
                uint16_t pad = g_debug[3] ? keys : platform_vblank_keys(sample);
                sequence_host.display.catching_up = sequence_vblank != through;
                result = sequence_host_tick(&sequence_host, &g_world, pad);
            }
        }
        if (!result && save_completion_due() &&
            last_picture_seen(sequence_host_ended(&sequence_host, &g_world)) &&
            (pressed & COMPLETION_KEYS)) {
            (void)sequence_host_leave(&sequence_host, &g_world);
            g_world.audio_count = 0;
            g_world.previous_keys = keys;
            boot_phase = BOOT_PLAY;
            completion_page_open();
            return;
        }
        if (result == 1) {
            g_world.previous_keys = g_world.player.prev_keys = g_world.events.previous_keys = keys;
            boot_phase = BOOT_PLAY;
        } else if (result == 2) {
            sequence_reboot();
        } else if (result < 0) {
            sequence_host_fault();
        }
    } else if (boot_phase == BOOT_EXTRAS) {
        g_world.previous_keys = keys;
        if (extras_title_input(held_scroll(keys, pressed, extras_repeating_keys(&g_extras)))) {
            start_menu.plus_select = CT_START_PICK_NONE;
            start_menu.cursor = CT_START_CURSOR_EXTRAS;
            g_world.menu = 6;
            g_world.name_cursor = 5;
            g_world.name_prompt = 0;
            boot_phase = BOOT_START_MENU;
        } else if (g_extras.movie != CT_EXTRAS_NO_MOVIE) {
            extras_play_movie();
        }
    } else if (boot_phase == BOOT_BATTLE_MODE && g_world.map_opening) {
        if (world_first_name_opened(&g_world)) {
            settings_new_game(g_world.events.system, !wait_mode);
            boot_phase = BOOT_NAME;
        }
    } else if (boot_phase == BOOT_BATTLE_MODE) {
        uint8_t shown_mode = g_world.name_cursor;

        if (pressed & (GAME_KEY_LEFT | GAME_KEY_UP)) {
            wait_mode = 0;
        }
        if (pressed & (GAME_KEY_RIGHT | GAME_KEY_DOWN)) {
            wait_mode = 1;
        }
        g_world.name_cursor = (uint8_t)wait_mode;
        if (shown_mode != g_world.name_cursor || (pressed & (GAME_KEY_A | GAME_KEY_START))) {
            menu_sound_select();
        }
        if (pressed & (GAME_KEY_A | GAME_KEY_START)) {
            world_first_name_open(&g_world);
        }
    } else if (boot_phase == BOOT_NAME && world_first_name_tick(&g_world, pressed)) {
        g_world.events.special_active = 0;
        g_world.special_seen = 0;
        g_world.previous_keys = g_world.player.prev_keys = g_world.events.previous_keys = keys;
        world_intro_begin(&g_world);
        boot_phase = BOOT_PLAY;
    }
}
#ifdef CTA_DEVELOPER_MENU
static void developer_sync_keys(uint16_t keys)
{
    boot_previous_keys = keys;
    g_world.previous_keys = g_world.player.prev_keys = g_world.events.previous_keys = keys;
}

static void developer_open(unsigned error)
{
    /* The overlay replaces VRAM; leaving it resumes after the page. */
    health_warning.phase = CT_HEALTH_WARNING_DONE;
    developer_resume = boot_phase;
    developer_active = 1;
    world_is_new = 0;
    developer_error = error;
    boot_phase = BOOT_DEVELOPER;
}

/* True consumes the entire update, including the open/close edges. */
static int developer_tick(uint16_t keys)
{
    unsigned count = checkpoint_count();
    uint16_t previous = developer_previous_keys, pressed = (uint16_t)(keys & ~previous);
    const unsigned chord = GAME_KEY_START | GAME_KEY_SELECT;
    developer_previous_keys = keys;
    if (boot_phase == BOOT_SEQUENCE) {
        return 0;
    }
    if (!developer_active) {
        if ((keys & chord) == chord && (previous & chord) != chord) {
            developer_open(0);
            return 1;
        }
        return 0;
    }
    if (pressed & GAME_KEY_SELECT) {
        g_battle_lab.menu ^= 1;
        ++g_battle_lab.revision;
        return 1;
    }
    if (g_battle_lab.menu && (pressed & GAME_KEY_B)) {
        g_battle_lab.menu = 0;
        return 1;
    }
    if (g_battle_lab.menu) {
        battle_lab_input(pressed);
    }
    if (pressed & GAME_KEY_B) {
        if (developer_error) {
            checkpoint_cancel();
        }
        developer_active = 0;
        boot_phase = developer_resume;
        developer_sync_keys(keys);
        render_developer_leave();
        if (boot_phase == BOOT_SETUP || boot_phase == BOOT_TITLE) {
            CtTitleRenderBegin();
        } else if (boot_phase == BOOT_LOAD) {
            g_video.raster = black_row;
            g_video.raster_width = 0;
        }
        return 1;
    }
    if (pressed & (GAME_KEY_A | GAME_KEY_START)) {
        unsigned index = (pressed & GAME_KEY_START) && developer_last < count ? developer_last
                                                                              : developer_cursor;
        if (g_battle_lab.menu ? battle_lab_load(&g_world) : checkpoint_load(&g_world, index)) {
            /* Discard old song/effect ownership before the new map's queued
               scene request and original event audio are processed. */
            audio_command(0xF0, 0, 0, 0);
            audio_command(0x70, 0, 0, 0);
            music_full_volume();
            developer_last = developer_cursor = index;
            developer_active = developer_error = 0;
            g_field_menu.root = settings_menu.cursor = 0;
            render_developer_leave();
            wait_mode = (g_world.events.system[SAVED_BATTLE_OPTIONS] & 0x40) ? 0 : 1;
            boot_phase = BOOT_PLAY;
            developer_sync_keys(keys);
        } else {
            /* A rejected event initializer may have touched transient state.
               Cancel goes to a safe file menu rather than that partial map. */
            developer_error = 1;
            world_init(&g_world);
            g_world.audio_count = 0;
            start_menu_begin(&start_menu, save_valid_mask(), plus_mask());
            g_world.menu = 6;
            g_world.name_cursor = start_menu.cursor;
            developer_resume = BOOT_START_MENU;
        }
        return 1;
    }
    if (count && !g_battle_lab.menu) {
        unsigned shown = developer_cursor;

        pressed = held_scroll(keys, pressed, GAME_KEY_DIRECTIONS);
        if (pressed & GAME_KEY_UP) {
            developer_cursor = developer_cursor ? developer_cursor - 1 : count - 1;
        } else if (pressed & GAME_KEY_DOWN) {
            developer_cursor = (developer_cursor + 1) % count;
        } else if (pressed & (GAME_KEY_L | GAME_KEY_LEFT)) {
            developer_cursor = developer_cursor >= 6 ? developer_cursor - 6 : 0;
        } else if (pressed & (GAME_KEY_R | GAME_KEY_RIGHT)) {
            developer_cursor = developer_cursor + 6 < count ? developer_cursor + 6 : count - 1;
        }
        if (shown != developer_cursor) {
            menu_sound_select();
        }
    }
    return 1;
}

/* Show the tools this frame's game state. */
static __attribute__((optimize("O2"))) void snapshot(void)
{
    WorldState *w = &g_world;
    EventVm *v = &w->events;
    unsigned i;
    g_debug[2] = total_frames;
    g_boot_debug[0] = 0x544f4f42;
    g_boot_debug[1] = boot_phase;
    g_boot_debug[2] = total_frames;
    g_boot_debug[3] = (uint32_t)title->frame;
    g_boot_debug[4] = title->mode;
    g_boot_debug[5] = boot_phase == BOOT_TITLE ? (title->l.bri & 15) : 15;
    g_boot_debug[6] = title->scr[0].ip;
    g_boot_debug[7] = wait_mode;
    g_boot_debug[8] = (uint32_t)title;
    g_boot_debug[9] = boot_phase >= BOOT_BATTLE_MODE && boot_phase <= BOOT_PLAY
                          ? w->events.system[SAVED_BATTLE_OPTIONS]
                          : 0;
    g_boot_debug[14] = save_valid_mask();
    g_boot_debug[15] = start_menu.cursor;
    g_developer_debug[0] = 0x4445564D;
    g_developer_debug[1] = developer_active;
    g_developer_debug[2] = developer_cursor;
    g_developer_debug[3] = developer_last;
    g_developer_debug[4] = checkpoint_status();
    g_developer_debug[5] = checkpoint_count();
    g_developer_debug[6] = developer_error;
    g_developer_debug[7] = developer_resume;
    if (developer_active) {
        g_debug[5] = 10;
        g_debug[25] = w->scene ? w->scene->id : 0xffff;
        g_debug[26] = g_debug[28] = g_debug[29] = g_debug[30] = g_debug[31] = 0;
        g_debug[27] = (uint32_t)g_opening_debug;
        g_opening_debug[31] = (uint32_t)v;
        ++g_debug[11];
        return;
    }
    if (boot_phase < BOOT_BATTLE_MODE || boot_phase == BOOT_SEQUENCE ||
        boot_phase == BOOT_START_MENU || boot_phase == BOOT_EXTRAS) {
        g_debug[5] = boot_phase == BOOT_START_MENU ? 9 : 6;
        g_debug[25] = 0xffff;
        g_debug[26] = g_debug[28] = g_debug[29] = g_debug[30] = g_debug[31] = 0;
        g_debug[27] = (uint32_t)g_opening_debug;
        g_opening_debug[31] = (uint32_t)v;
        ++g_debug[11];
        return;
    }
    unsigned mode = boot_phase == BOOT_PLAY ? w->player.mode : boot_phase == BOOT_NAME ? 8 : 7;
    /* A new mode is shown at once: the values beside it belong to it. */
    if (!platform_exports_due() && g_debug[5] == mode) {
        ++g_debug[11];
        return;
    }
    g_debug[5] = mode;
    g_debug[6] = (uint32_t)w->player.x;
    g_debug[7] = (uint32_t)w->player.y;
    g_debug[8] = w->player.selected_party;
    g_debug[9] = w->player.last_action;
    g_debug[10] = w->player.movement_steps;
    ++g_debug[11];
    g_debug[25] = w->scene->id;
    g_debug[26] = v->fault | ((uint32_t)v->fault_opcode << 8) | ((uint32_t)v->fault_actor << 16);
    g_debug[27] = (uint32_t)g_opening_debug;
    /* Byte 1 bit 1: the dialogue window is still opening or typing. */
    g_debug[28] = v->player_locked |
                  ((uint32_t)(v->dialogue_active | (w->dialogue_typing ? 2u : 0u)) << 8) |
                  ((uint32_t)v->dialogue_choice << 16) | ((uint32_t)v->special_active << 24);
    g_debug[29] = v->fault_pc;
    g_debug[30] = w->transitioned;
    g_debug[31] = v->instructions;
    g_opening_debug[0] = 1;
    g_opening_debug[1] = w->scene->id;
    g_opening_debug[2] = v->global[STORY_CHAPTER];
    g_opening_debug[3] = v->global[STORY_CRONOS_HOUSE];
    g_opening_debug[4] = v->global[STORY_FAIR_DEEDS];
    g_opening_debug[5] = v->global[STORY_FAIR_MARLE];
    g_opening_debug[6] = v->global[STORY_TELEPOD_EXHIBIT];
    g_opening_debug[7] = v->system[SAVED_GOLD] | ((uint32_t)v->system[SAVED_GOLD + 1] << 8) |
                         ((uint32_t)v->system[SAVED_GOLD + 2] << 16);
    g_opening_debug[8] = v->system[SAVED_PARTY] | ((uint32_t)v->system[SAVED_PARTY + 1] << 8) |
                         ((uint32_t)v->system[SAVED_PARTY + 2] << 16);
    g_opening_debug[9] = w->plane;
    g_opening_debug[10] = (uint32_t)w->camera_x;
    g_opening_debug[11] = (uint32_t)w->camera_y;
    g_opening_debug[12] = v->player_actor;
    g_opening_debug[13] = v->dialogue_index;
    g_opening_debug[14] = v->dialogue_actor;
    g_opening_debug[15] = v->choice_line;
    g_opening_debug[16] =
        v->fault_pc | ((uint32_t)v->fault_opcode << 16) | ((uint32_t)v->fault_actor << 24);
    g_opening_debug[17] = v->actor_count;
    g_opening_debug[18] = w->dialogue_view_offset;
    g_opening_debug[19] = w->dialogue_next_offset;
    g_opening_debug[20] = w->name_cursor;
    g_opening_debug[21] = w->transitions;
    g_opening_debug[22] = w->visited;
    g_opening_debug[23] =
        v->player_actor < v->actor_count ? v->actors[v->player_actor].priority : 0;
    g_opening_debug[24] = v->player_actor < v->actor_count ? v->threads[v->player_actor].pc : 0;
    g_opening_debug[25] = v->instructions;
    g_opening_debug[26] = (uint32_t)v->dialogue_text;
    g_opening_debug[27] = (uint32_t)strlen(v->dialogue_text);
    g_opening_debug[28] = v->system[0x11f];
    g_opening_debug[29] = v->dialogue_offset;
    g_opening_debug[30] = w->frontier_scene;
    g_opening_debug[31] = (uint32_t)v;
    _Static_assert(
        !((offsetof(WorldState, events) + offsetof(EventVm, actors) + offsetof(EventActor, x)) &
          3) &&
            !(sizeof(EventActor) & 3) && offsetof(EventActor, y) == offsetof(EventActor, x) + 2,
        "An actor's x and y are read as one word");
    for (i = 0; i < 32; i++) {
        g_opening_debug[32 + i] = *(const PlatformWord *)(const void *)&v->actors[i].x;
    }
}
#endif

/* C0:3FBB fades the field one step a frame before transferring C3
   ownership. The field loop keeps running meanwhile ($0158 counts on), so
   the map's palette animation keeps turning until the screen is dark.
   Returns 1 while a step remains. */
static int c3_handoff_fading(int fade)
{
    uint8_t *brightness = &g_world.events.system[0x119];

    if (!fade || !(*brightness & 15) || (*brightness & 0x80)) {
        return 0;
    }
    --*brightness;
    event_palette_tick(&g_world.events);
    return 1;
}

/* The Stable Master's page. A trip that ends while it is open turns it to the result, and
   leaving the result hands over what the monster found. */
static int stable_menu_tick(EventVm *vm, uint16_t pressed)
{
    if (event_arena_monster_home(vm)) {
        arena_menu_begin(vm->system);
        return 0;
    }
    unsigned page = g_arena_menu.page;
    int close = arena_menu_input(vm->system, vm->global[STORY_CHAPTER], pressed, platform_cycles());
    if (page == CT_ARENA_RETURNED && g_arena_menu.page != page) {
        event_arena_collect(vm);
    }
    return close;
}

int main(void)
{
    uint32_t last_vblank = 0;
    TheaterReturn back;
    int after_movie = theater_returned(&back);

    if (after_movie) {
        /* Between frames, so the startup's forced blank never flashes white. */
        while (REG_VCOUNT != CTA_SCREEN_H) {}
    }
    platform_init();
    if (after_movie) {
        platform_video_blank();
    }
    save_init();
    audio_init();
    render_init();
    if (after_movie) {
        extras_after_movie(&back);
    } else {
        ct_health_warning_begin(&health_warning);
    }
    g_debug[12] = (uint32_t)&_ewram_used;
    g_debug[13] = (uint32_t)&_rom_end - 0x08000000u;
    g_debug[15] = 1;
    g_debug[23] = (uint32_t)&_iwram_used;
    for (;;) {
        uint16_t keys;
        uint32_t irq_start = g_vblank_cycles;
        unsigned elapsed = 1;
        g_debug[18] = platform_cycles();
        keys = g_debug[3] ? (uint16_t)g_debug[4] : ((uint16_t)~REG_KEYINPUT & GAME_KEY_MASK);
        if (boot_phase != BOOT_SEQUENCE) {
            uint16_t status = audio_status();
            g_world.events.audio_ports[0] = (uint8_t)status;
            g_world.events.audio_ports[1] = (uint8_t)(status >> 8);
        }
        if (g_debug[3] == 2 && (total_frames & 7)) {
            keys = 0;
        }
        if (attract_native_running) {
            keys = attract_native_input(keys);
        }
        {
            uint32_t now = platform_vblanks();
            if (boot_phase == BOOT_PLAY && now != last_vblank) {
                arena_clock(g_world.events.system, now - last_vblank);
            }
            if (boot_phase <= BOOT_TITLE && now != last_vblank) {
                elapsed = now - last_vblank;
            }
            last_vblank = now;
        }
        total_frames += elapsed;
        uint32_t tick_start = platform_cycles();
#ifdef CTA_DEVELOPER_MENU
        if (developer_tick(keys)) { /* Overlay owns this update. */
        } else
#endif
            if (boot_phase != BOOT_PLAY) {
            boot_tick(keys, elapsed);
        } else if (defeat_ending_tick(keys)) {
            /* The faded defeat leaves the game for the title. */
            audio_command(0xF0, 0, 0, 0);
            audio_command(0x70, 0, 0, 0);
            world_init(&g_world);
            g_world.audio_count = 0;
            g_video.raster = 0;
            g_world.menu = 0;
            defeat_frames = 0;
            title_start();
            boot_previous_keys = keys;
        } else if (attract_native_room_waits()) {
            /* A room was loaded dark, and a fight keeps its last picture. */
        } else if (g_world.events.special_active == 8) {
            if (c3_handoff_fading(1) || attract_native_waits(ATTRACT_CUE_CAPTION)) {
                /* The field fades before the credits take over. */
            } else {
                ct_credits_begin(&credits);
                ct_credits_render_begin(&credits);
                boot_phase = BOOT_CREDITS;
                boot_previous_keys = keys;
            }
        } else if (g_world.events.special_active == 9) {
            if (c3_handoff_fading(g_world.events.special_arg != PORTAL_OPERAND) ||
                attract_native_waits(ATTRACT_CUE_SEQUENCE)) {
                /* The field fades before the sequence takes over. */
            } else if (sequence_host_begin(&sequence_host, &g_world, g_world.events.special_arg) <
                       0) {
                sequence_host_fault();
            } else {
                if (attract_native_running) {
                    sequence_host_race_cuts(&sequence_host, ATTRACT_RACE_OPENING_CUT,
                                            ATTRACT_RACE_CLOSING_CUT);
                }
                sequence_vblank = platform_vblanks();
                boot_phase = BOOT_SEQUENCE;
                boot_previous_keys = keys;
            }
        } else if (completion_due_now(keys)) {
            completion_page_open();
            g_world.previous_keys = g_world.events.previous_keys = keys;
        } else if (g_world.events.special_active == 6 || g_world.events.special_active == 7) {
            /* FF02 leaves the field machine for the source title sequence. */
            audio_command(0xF0, 0, 0, 0);
            audio_command(0x70, 0, 0, 0);
            attract_native_running = 0;
            unsigned reset = g_world.events.special_active == 7;
            g_world.menu = 0;
            g_video.raster = 0;
            if (reset) {
                world_init(&g_world);
                g_world.audio_count = 0;
                boot_frames = 0;
                g_video.raster = black_row;
                g_video.raster_width = 0;
                g_video.mosaic = 0;
                boot_phase = BOOT_LOAD;
            } else {
                title_start();
            }
            boot_previous_keys = keys;
        } else if (g_world.events.special_active == CT_ARENA_SPECIAL) {
            uint16_t pressed = (uint16_t)(keys & ~g_world.previous_keys);
            int close = 0;
            unsigned selector = g_world.events.special_arg;
            if (g_world.menu != CT_ARENA_SCREEN) {
                g_world.menu = CT_ARENA_SCREEN;
                if (selector == CT_ARENA_MATCH_MENU) {
                    close = !arena_match_begin(g_world.events.system, platform_cycles());
                    if (close) {
                        event_arena_refund(&g_world.events);
                    }
                } else if (selector == CT_ARENA_WIRELESS_MENU) {
                    arena_wireless_begin(&g_world.events, platform_cycles());
                }
            } else if (selector == CT_ARENA_MATCH_MENU) {
                close = arena_match_tick(g_world.events.system, pressed);
                if (close) {
                    if (g_arena_match.phase == CT_ARENA_MATCH_RESULT) {
                        event_arena_collect(&g_world.events);
                    } else {
                        event_arena_refund(&g_world.events);
                    }
                }
            } else if (selector == CT_ARENA_WIRELESS_MENU) {
                close = arena_wireless_tick(&g_world.events, pressed);
            } else {
                close = stable_menu_tick(&g_world.events, pressed);
            }
            if (close) {
                event_special_close(&g_world.events);
                g_world.menu = 0;
                g_world.player.mode = GAME_MODE_FIELD;
            }
            g_world.previous_keys = g_world.player.prev_keys = g_world.events.previous_keys = keys;
        } else if (g_world.events.special_active == 5) {
            /* C8 odd operands request the original load/new-game screen.
               Its eventual choice owns the world reset, just like Continue
               after a defeat; a suspended field script cannot keep running. */
            audio_command(0xF0, 0, 0, 0);
            audio_command(0x70, 0, 0, 0);
            save_init();
            start_menu_begin(&start_menu, save_valid_mask(), plus_mask());
            g_world.menu = 6;
            g_world.name_cursor = start_menu.cursor;
            g_world.name_prompt = 0;
            boot_previous_keys = keys;
            world_is_new = 0;
            boot_phase = BOOT_START_MENU;
        } else {
            if (g_world.events.special_active == 3 && g_world.menu != 7) {
                save_menu_begin(&save_menu, save_valid_mask(), save_active_slot());
                g_world.menu = 7;
                g_world.name_cursor = save_menu.cursor;
                g_world.name_prompt = 0;
                save_clear_status();
            }
            if (g_world.events.special_active == 4 && g_world.menu != 1) {
                field_menu_begin(&g_field_menu, &g_world, 0);
                g_field_menu.root = 6;
                g_field_menu.page = CT_FIELD_PARTY;
                g_world.menu = 1;
                g_world.name_cursor = 6;
            }
            unsigned old_menu = g_world.menu;
            uint16_t pressed = (uint16_t)(keys & ~g_world.previous_keys);
            if (old_menu == 1) {
                unsigned action;
                pressed = held_scroll(keys, pressed, field_menu_repeating_keys(&g_field_menu));
                if (g_world.events.special_active == 4 &&
                    ((pressed & GAME_KEY_START) ||
                     ((pressed & GAME_KEY_B) && g_field_menu.picked == 255))) {
                    menu_sound_select();
                    action = CT_FIELD_CLOSE;
                } else {
                    action = field_menu_input(&g_field_menu, &g_world, pressed);
                }
                if (action == CT_FIELD_SAVE) {
                    /* The Dream Project never ends, so its menu offers what other endings
                       offer once they stop. */
                    if (save_completion_due()) {
                        completion_menu_begin(&save_menu, save_valid_mask(), save_active_slot());
                    } else {
                        save_menu_begin(&save_menu, save_valid_mask(), save_active_slot());
                    }
                    g_world.menu = 7;
                    g_world.name_cursor = save_menu.cursor;
                    g_world.name_prompt = (uint8_t)save_menu_prompt(&save_menu);
                    save_clear_status();
                } else if (action == CT_FIELD_SETTINGS) {
                    g_world.menu = 8;
                    g_world.name_cursor = settings_menu.cursor;
                } else if (action == CT_FIELD_BESTIARY) {
                    extras_begin(&g_extras, CT_EXTRA_BESTIARY, save_active_slot());
                    extras_set_translation(&g_extras, g_world.events.system[SAVED_GAUGE_OPTIONS]);
                    g_world.menu = 11;
                    extras_set_collection_flags(&g_extras, g_world.events.system + 0x2F00);
                    extras_set_names(&g_extras, (const char (*)[8])g_world.events.names);
                } else if (action == CT_FIELD_CLOSE) {
                    /* Closing the C8 00 exchange rebinds the party's field
                       objects even when nothing was swapped (SNES oracle,
                       Ioka scene 275 after Ayla joins). */
                    if (g_world.events.special_active == 4) {
                        (void)event_party_rebind(&g_world.events);
                        event_special_close(&g_world.events);
                    }
                    event_menu_return(&g_world.events);
                    g_world.menu = 0;
                    g_world.player.mode = GAME_MODE_FIELD;
                } else if (action == CT_FIELD_MAP) {
                    /* The map closes to the field, not to this menu. */
                    event_menu_return(&g_world.events);
                    world_map_open(&g_world, 0);
                } else {
                    g_world.name_cursor = g_field_menu.root;
                }
                g_world.previous_keys = g_world.player.prev_keys = g_world.events.previous_keys =
                    keys;
            } else if (old_menu == 11) {
                if (extras_input(&g_extras,
                                 held_scroll(keys, pressed, extras_repeating_keys(&g_extras)))) {
                    g_world.menu = 1;
                    g_world.name_cursor = g_field_menu.root;
                }
                g_world.previous_keys = g_world.player.prev_keys = g_world.events.previous_keys =
                    keys;
            } else if (old_menu == 8) {
                pressed = held_scroll(keys, pressed, GAME_KEY_UP | GAME_KEY_DOWN);
                if (settings_input(&settings_menu, g_world.events.system, pressed)) {
                    g_world.menu = 1;
                    g_world.name_cursor = g_field_menu.root;
                } else {
                    g_world.name_cursor = settings_menu.cursor;
                }
                g_world.previous_keys = g_world.player.prev_keys = g_world.events.previous_keys =
                    keys;
            } else if (old_menu == 7) {
                unsigned action = save_menu_input(&save_menu, pressed);
                if (action == CT_SAVE_MENU_WRITE && save_menu.completion) {
                    completion_record();
                } else if (action == CT_SAVE_MENU_WRITE) {
                    if (save_world(&g_world, save_menu.cursor)) {
                        menu_sound_saved();
                    } else {
                        menu_sound_refused();
                    }
                    save_menu.valid_mask = (uint8_t)save_valid_mask();
                } else if (action == CT_SAVE_MENU_EXIT && completion_leaves) {
                    completion_page_close();
                    boot_previous_keys = keys;
                } else if (action == CT_SAVE_MENU_EXIT) {
                    if (g_world.events.special_active == 3) {
                        event_special_close(&g_world.events);
                        g_world.menu = 0;
                        g_world.player.mode = GAME_MODE_FIELD;
                    } else {
                        g_world.menu = 1;
                    }
                }
                g_world.name_cursor = g_world.menu == 1 ? g_field_menu.root : save_menu.cursor;
                g_world.name_prompt = (uint8_t)save_menu_prompt(&save_menu);
                g_world.previous_keys = g_world.player.prev_keys = g_world.events.previous_keys =
                    keys;
            } else {
#ifdef CTA_DEVELOPER_MENU
#ifdef CTA_BOSS_PROBE
                { /* tools/checks/boss_solver.py: enter a scene; its scripts run as usual */
                    extern volatile uint32_t g_boss_probe[3];
                    if (g_boss_probe[0]) {
                        world_resume(&g_world, (uint16_t)(g_boss_probe[0] - 1),
                                     (int16_t)(g_boss_probe[1] & 0xFFFF),
                                     (int16_t)(g_boss_probe[1] >> 16), 0);
                        g_boss_probe[0] = 0;
                    }
                    if (g_boss_probe[2]) {
                        (void)event_invoke(&g_world.events, (uint8_t)((g_boss_probe[2] - 1) & 63),
                                           (uint8_t)((g_boss_probe[2] - 1) >> 6));
                        g_boss_probe[2] = 0;
                    }
                }
#endif
                world_tick(&g_world, checkpoint_input(&g_world, keys));
#else
                world_tick(&g_world, keys);
#endif
                if (!old_menu && g_world.menu == 1) {
                    save_clear_status();
                    if (!(g_world.events.system[SAVED_BATTLE_OPTIONS] & 0x20)) {
                        settings_menu.cursor = 0;
                    }
                    field_menu_begin(&g_field_menu, &g_world,
                                     g_world.events.system[SAVED_BATTLE_OPTIONS] & 0x20);
                    g_world.name_cursor = g_field_menu.root;
                }
            }
            audio_set_mono(g_world.events.system[SAVED_BATTLE_OPTIONS] & 8);
        }
#ifdef CTA_DEVELOPER_MENU
        if (!developer_active && boot_phase == BOOT_PLAY &&
            checkpoint_status() == CT_CHECKPOINT_FAILED) {
            developer_open(2);
        }
#endif
        g_boot_debug[10] = platform_cycles() - tick_start;
        g_boot_debug[12] = elapsed;
        if (boot_phase == BOOT_PLAY) {
            for (unsigned i = 0; i < g_world.audio_count; i++) {
                const uint8_t *q = g_world.audio_queue[i];
#ifdef CTA_DEVELOPER_MENU
                g_audio_trace[1 + (g_audio_trace[0]++ & 15)] =
                    q[0] | (uint32_t)q[1] << 8 | (uint32_t)q[2] << 16 | (uint32_t)q[3] << 24;
#endif
                if (q[0] == WORLD_AUDIO_SCENE) {
                    audio_scene((uint16_t)(q[1] | q[2] << 8));
                } else {
                    audio_event(q[0], q[1], q[2], q[3]);
                }
            }
            g_world.audio_count = 0;
        }
        /* If race logic crossed another VBlank, consume its sample now.
           Waiting to present the older state would carry the same backlog
           into the next iteration even when one tick and draw fit. */
        if (boot_phase == BOOT_SEQUENCE && sequence_host.operand != 7 &&
            sequence_vblank != platform_vblanks()) {
            continue;
        }
#ifdef CTA_DEVELOPER_MENU
        if (developer_active) {
            render_developer_menu(developer_cursor, developer_last, developer_error);
        } else
#endif
            if (boot_phase <= BOOT_TITLE) {
            unsigned brightness = 0;
            if (boot_phase == BOOT_TITLE) {
                uint32_t render_start = platform_cycles();
                CtTitleRender(title);
                g_boot_debug[11] = platform_cycles() - render_start;
                brightness = (title->l.bri & 128) ? 0 : title->l.bri & 15;
            } else if (boot_phase == BOOT_LOAD && health_warning.phase != CT_HEALTH_WARNING_DONE) {
                ct_health_warning_render(&health_warning);
                brightness = 15;
            } else if (boot_phase == BOOT_LOAD) {
                g_video.raster = black_row;
                g_video.raster_width = 0;
            }
            g_render_profile[7] = brightness;
        } else if (boot_phase == BOOT_SEQUENCE) {
            uint32_t render_start = platform_cycles();
            if (sequence_host.active &&
                !sequence_host_skip_render(&sequence_host, sequence_ticks)) {
                sequence_host_render(&sequence_host, &g_world);
            }
            g_render_profile[1] = platform_cycles() - render_start;
        } else if (boot_phase == BOOT_CREDITS) {
            ct_credits_render_frame(&credits);
            g_render_profile[7] = credits.display_brightness;
        } else {
            /* Decide whose frame it is before loading a bank: each frame
               then copies at most one bank, and none while the owner stays. */
            if (render_stage_frame_ready(&g_world)) {
                platform_frame_bank(PLATFORM_BANK_STAGE);
                stage_render_frame(&g_world);
            } else {
                platform_frame_bank(PLATFORM_BANK_FIELD);
                render_frame(&g_world);
            }
        }
        platform_frame_cost(irq_start, g_boot_debug[10], g_render_profile[1],
                            boot_phase != BOOT_SEQUENCE && g_world.scene
                                ? g_world.scene->id |
                                      ((uint32_t)g_world.events.special_active << 16)
                                : 0xffff);
        if (boot_phase == BOOT_SEQUENCE && sequence_host.operand != 7) {
            /* C3's main thread builds the next bike frame. The current
               picture can go to VBlank while those pixels are computed;
               then the next audio page is mixed in what is left of the
               refresh, as in play. */
            uint32_t cutoff = platform_vblanks();
            platform_present_begin();
            int result = sequence_host_finish_thread(&sequence_host, &g_world);
            audio_prepare_present(cutoff, NULL);
            present_with_music_discovery();
            sequence_display_presented(&sequence_host.display);
            if (result < 0) {
                sequence_host_fault();
            }
        } else if (boot_phase == BOOT_PLAY) {
            uint32_t cutoff = platform_vblanks();
            platform_present_begin();
            audio_prepare_present(cutoff,
                                  g_world.battle.script.on ? render_battle_audio_pages() : NULL);
            present_with_music_discovery();
        } else {
            platform_present_begin();
            present_with_music_discovery();
        }
#ifdef CTA_DEVELOPER_MENU
        snapshot();
        if (g_debug[26] || g_debug[24] <= 1) {
            g_debug[24] = 0;
            debug_frame();
        } else {
            --g_debug[24];
        }
#endif
    }
}
