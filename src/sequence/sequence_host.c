/* C3 owns the field's existing arena while an original sequence plays.
   The source resets field ownership on return, so no suspended VM stack is
   kept. Persistent records live above the borrowed64KiB, then survive the
   fresh field initializer via the existing menu canvas. */
#include "sequence_host.h"
#include "byte_access.h"
#include "sequence_assets.h"
#include "race.h"
#include "audio.h"
#include "lavos_fall.h"
#include "lavos_fall_display.h"
#include "lavos_rise.h"
#include "lavos_rise_display.h"
#include "epoch_crash.h"
#include "epoch_crash_display.h"
#include "ending_display.h"
#include "portal.h"
#include "render.h"
#include "platform.h"
#include <string.h>

typedef struct SequenceSaved {
    uint8_t global[512], system[4096];
    char names[8][8];
    uint32_t transitions, visited, player_frame, movement_steps, event_frame;
    uint16_t scene;
    uint16_t return_scene;
    int16_t return_x, return_y;
    uint8_t return_facing;
    uint8_t era, selected_party;
} SequenceSaved;

typedef struct SequenceRecovery {
    SequenceSaved saved;
    uint8_t low[8192];
} SequenceRecovery;

typedef char SavedFits[(65536 + sizeof(SequenceSaved) <= sizeof(WorldState)) ? 1 : -1];
typedef char RecoveryFits[(sizeof(SequenceRecovery) <= 240 * 160 + 256) ? 1 : -1];
volatile uint32_t g_sequence_debug[16];

enum { SEQUENCE_RUNNING, RACE_LOAD, RACE_WAIT_NMI, RACE_RETURN, LAVOS_RELOAD, SETUP_LOAD };

/* From the USA ROM's FF00/FF09 handoff. The song is posted on video
   frame 16, the first live NMI is on 77, and C0 reloads 31 frames
   after the last C3 update. */
enum { RACE_LOAD_FRAME = 16, RACE_FIRST_NMI = 77, RACE_RETURN_FRAMES = 31 };
/* C7:0004 copies the victory song into the sound processor for 39 frames after FF00's race and
   37 after FF09's, in silence. The song's first note sounds seven frames later. */
enum { RACE_SONG_FRAMES = 38, RACE_SONG_LEAD = 7 };

/* FF26: C3 entry 6 finishes its setup (and posts its 18 DB 80 command)
   on video frame 31 after the request; its first NMI update follows. */
enum { EPOCH_SETUP_FRAME = 31 };

/* Entries 3, 4, 6, 11 and 15 keep the caller's DD/DE destination for the return. */
static int staged_return(uint8_t operand)
{
    return operand == 0x24 || operand == 0x26 || operand == 0x2B || operand == 0x2F ||
           lavos_rise_has(operand);
}

/* Entry 7 and the endings run on ending_sequence.c. */
static int ending_logic(uint8_t operand)
{
    return operand == 7 || ending_display_has(operand);
}

static SequenceSaved *saved(WorldState *w)
{
    return (SequenceSaved *)((uint8_t *)w + 65536);
}

static uint16_t sequence_joy(uint16_t keys)
{
    static const uint16_t bits[10] = {0x0080, 0x8000, 0x2000, 0x1000, 0x0100,
                                      0x0200, 0x0800, 0x0400, 0x0010, 0x0020};
    uint16_t result = 0;
    for (unsigned i = 0; i < 10; i++) {
        if (keys & (1u << i)) {
            result |= bits[i];
        }
    }
    return result;
}

static uint8_t global_read(void *ctx, unsigned at)
{
    return at < 512 ? saved(ctx)->global[at] : 0;
}

static void global_write(void *ctx, unsigned at, uint8_t value)
{
    if (at < 512) {
        saved(ctx)->global[at] = value;
    }
}

static void post(void *ctx)
{
    const uint8_t *w = ctx;
    audio_command(w[0x1E00], w[0x1E01], w[0x1E02], w[0x1E03]);
}

/* $0388 is set only while $09D1 uploads a song: the sound stops now and the song waits. */
static void race_post(void *ctx)
{
    const uint8_t *w = ctx;
    if (w[0x0388]) {
        audio_command(0xF0, 0, 0, 0);
    } else {
        post(ctx);
    }
}

static int race_post_frames(void *ctx)
{
    (void)ctx;
    ((CtSequenceHost *)(uintptr_t)g_sequence_debug[15])->song_load =
        RACE_SONG_FRAMES + RACE_SONG_LEAD;
    return RACE_SONG_FRAMES;
}

/* $09D5: $0388 frees the race's main loop once the upload is over; then the song is heard. */
static void race_song_loading(CtSequenceHost *h, uint8_t *w)
{
    if (!h->song_load) {
        return;
    }
    if (--h->song_load == RACE_SONG_LEAD) {
        w[0x0388] = 0;
    } else if (!h->song_load) {
        audio_command(0x10, w[0x0389], 0xFF, 0xFF);
    }
}

static void sfx(void *ctx, uint8_t command, uint8_t a, uint8_t b)
{
    (void)ctx;
    audio_command(command, a, b, 0);
}

static void engine(void *ctx, uint8_t pitch)
{
    (void)ctx;
    audio_command(0x89, pitch, 0, 0);
}

static uint8_t port(void *ctx, int n)
{
    (void)ctx;
    switch (n) {
    case 0:
        return (uint8_t)audio_status();
    case 2:
        return audio_port2();
    case 3: /* A song that is loaded holds its voices before its first note. */
        return ((CtSequenceHost *)(uintptr_t)g_sequence_debug[15])->song_load
                   ? 1
                   : (uint8_t)(audio_status() >> 8);
    default:
        return 0;
    }
}

/* $213F bit 7: the PPU's field changes every refresh. */
static int field(void *ctx)
{
    (void)ctx;
    return (int)(((const CtSequenceHost *)(uintptr_t)g_sequence_debug[15])->frames & 1);
}

static const uint8_t *rom_page(unsigned offset, unsigned size)
{
    for (unsigned i = 0; i < CT_SEQUENCE_ROM_PAGES; i++) {
        if (ct_sequence_rom_page_ids[i] == offset >> 12 && (offset & 4095) + size <= 4096) {
            return ct_sequence_rom_pages + i * 4096 + (offset & 4095);
        }
    }
    CtSequenceHost *h = (CtSequenceHost *)(uintptr_t)g_sequence_debug[15];
    h->fault.kind = CT_SEQ_FAULT_RESOURCE;
    h->fault.address = (uint16_t)offset;
    return 0;
}

static uint8_t rom_read(void *ctx, unsigned offset)
{
    (void)ctx;
    const uint8_t *p = rom_page(offset, 1);
    return p ? *p : 0;
}

static const uint8_t *rom_ptr(void *ctx, unsigned offset, unsigned size)
{
    (void)ctx;
    return rom_page(offset, size);
}

static int visual(void *ctx, uint8_t *low, unsigned kind, unsigned address, unsigned slot)
{
    CtSequenceHost *h = (CtSequenceHost *)(uintptr_t)g_sequence_debug[15];
    CtRaceIo io = {0};
    io.ctx = ctx;
    io.rom_read = rom_read;
    io.fault = &h->fault;
    return sequence_display_visual(&h->display, low, &io, kind, address, slot);
}

static CtRaceIo make_io(CtSequenceHost *h, WorldState *w)
{
    CtRaceIo io = {0};
    io.ctx = w;
    io.post = post;
    io.sfx = sfx;
    io.apu = engine;
    io.port = port;
    io.rom_read = rom_read;
    io.rom_ptr = rom_ptr;
    io.overlay = ct_sequence_overlay;
    io.overlay_size = CT_SEQUENCE_OVERLAY_BYTES;
    if (h->operand == 0 || h->operand == 9) {
        io.post = race_post;
        io.postFrames = race_post_frames;
    }
    if (h->operand == 0x24) {
        io.seed = lavos_fall_seed;
        io.ppu = lavos_fall_ppu;
    }
    if (h->operand == 0x26) {
        io.seed16 = epoch_crash_seed16;
        io.ppu = epoch_crash_ppu;
    }
    if (lavos_rise_has(h->operand)) {
        io.ppu = lavos_rise_ppu;
    }
    if (ending_display_has(h->operand)) {
        io.ppu = ending_display_ppu;
        io.field = field;
    }
    io.global_read = global_read;
    io.global_write = global_write;
    io.visual = visual;
    io.fault = &h->fault;
    return io;
}

int sequence_host_has(uint8_t operand)
{
    return operand == 0 || operand == 9 || operand == 0x60 || operand == 0x23 || operand == 0x63 ||
           operand == 7 || operand == 0x24 || operand == 0x26 || operand == PORTAL_OPERAND ||
           ending_display_has(operand);
}

static void debug_state(CtSequenceHost *h, const uint8_t *w)
{
    g_sequence_debug[0] = 0x53455143;
    g_sequence_debug[1] = h->operand;
    g_sequence_debug[2] = h->active;
    g_sequence_debug[4] = h->fault.kind | ((uint32_t)h->fault.address << 8);
    g_sequence_debug[5] = load16(w + 0xA20);
    g_sequence_debug[6] = load16(w + 0xB20);
    g_sequence_debug[7] = load16(w + 0x380);
    g_sequence_debug[8] = load16(w + 0x382);
    g_sequence_debug[9] = load16(w + 0x53);
    g_sequence_debug[10] = load16(w + 0x78);
    g_sequence_debug[11] = load16(w + 0x39);
    g_sequence_debug[12] = h->display.thread;
    g_sequence_debug[13] = (uintptr_t)w;
    g_sequence_debug[14] = load16(w + 0x100);
    g_sequence_debug[3] = h->frames;
}

/* FF9B keeps the world and its room; only the picture is the sequence's. */
static int begin_portal(CtSequenceHost *h, WorldState *w)
{
    enum { PORTAL_FIRST_NMI = 20 };

    memset(h, 0, sizeof(*h));
    h->operand = PORTAL_OPERAND;
    h->active = 1;
    h->phase = SEQUENCE_RUNNING;
    h->wait = PORTAL_FIRST_NMI;
    g_sequence_debug[15] = (uintptr_t)h;
    CtRaceIo io = make_io(h, w);
    int started = portal_begin(w, &io) && !CtSeqFailed(&io);
    debug_state(h, portal_low());
    return started ? 0 : -1;
}

/* Back to the room: C0 loads it again where DD staged the party. */
static int end_portal(CtSequenceHost *h, WorldState *w)
{
    audio_command(0x81, 0, 255, 255); /* $7E:3177 */
    g_video.raster = g_video.raster_lines = 0;
    g_video.raster_width = 0;
    platform_frame_bank(PLATFORM_BANK_FIELD);
    render_invalidate();
    h->active = 0;
    return world_sequence_resume(w) ? 1 : -1;
}

static int tick_portal(CtSequenceHost *h, WorldState *w, uint16_t keys)
{
    CtRaceIo io = make_io(h, w);
    ++h->frames;
    int result = portal_frame(sequence_joy(keys), &io);
    debug_state(h, portal_low());
    if (result == 1) {
        return end_portal(h, w);
    }
    if (result) {
        h->active = 0;
    }
    return result;
}

int sequence_host_begin(CtSequenceHost *h, WorldState *w, uint8_t operand)
{
    if (!sequence_host_has(operand)) {
        return -1;
    }
    if (operand == PORTAL_OPERAND) {
        return begin_portal(h, w);
    }
    SequenceSaved *s = saved(w);
    EventVm *v = &w->events;
    memcpy(s->global, v->global, 512);
    memcpy(s->system, v->system + 0x2000, 4096);
    memcpy(s->names, v->names, 64);
    s->transitions = w->transitions;
    s->visited = w->visited;
    s->era = w->era;
    s->scene = v->scene;
    if (staged_return(operand)) {
        s->return_scene = v->transition_scene;
        s->return_x = v->transition_x;
        s->return_y = v->transition_y;
        s->return_facing = v->transition_facing;
    }
    s->player_frame = w->player.frame;
    s->movement_steps = w->player.movement_steps;
    s->selected_party = w->player.selected_party;
    s->event_frame = v->frame;
    memset(h, 0, sizeof(*h));
    h->operand = operand;
    h->active = 1;
    g_sequence_debug[15] = (uintptr_t)h;
    /* system[] is already the first16KiB of the arena. Discard native-only
       VM pointers/data before the source overlay acquires the rest. */
    if (operand != 0x24) {
        memset((uint8_t *)w + 0x4000, 0, 0xC000);
    }
    sequence_display_begin(&h->display, operand);
    h->display.defer_thread = operand != 7;
    if (operand == 0x24) {
        CtRaceIo io = make_io(h, w);
        if (lavos_fall_open((uint8_t *)w, &io) < 0) {
            return -1;
        }
        h->phase = SEQUENCE_RUNNING;
        h->wait = 24;
    } else if (operand == 0x26 || ending_display_has(operand)) {
        h->phase = SETUP_LOAD;
        h->wait = operand == 0x26 ? EPOCH_SETUP_FRAME : ending_display_setup_frame(operand);
    } else if (operand == 7) {
        CtRaceIo io = make_io(h, w);
        if (ending_sequence_open(&h->ending, (uint8_t *)w, operand, &io) < 0 || CtSeqFailed(&io)) {
            h->active = 0;
            debug_state(h, (uint8_t *)w);
            return -1;
        }
    } else {
        h->phase = RACE_LOAD;
        h->wait = RACE_LOAD_FRAME;
    }
    debug_state(h, (uint8_t *)w);
    return 0;
}

void sequence_host_race_cuts(CtSequenceHost *h, uint8_t opening, uint8_t closing)
{
    h->opening_cut = opening;
    h->closing_cut = closing;
}

static int restore_field(WorldState *w, int staged)
{
    const uint8_t *low = (const uint8_t *)w;
    SequenceRecovery *r = render_storage_scratch();
    /* A field reload reuses both arenas. Stop the old HBlank source before
       replacing the canvas that supplied it. The following frame is black. */
    REG32(0x040000B8) = 0;
    REG_DISPCNT = 0;
    REG16(0x04000050) = 0xFF;
    REG16(0x04000054) = 16;
    g_video.raster = g_video.raster_lines = 0;
    g_video.affine_window = 0;
    platform_frame_bank(PLATFORM_BANK_FIELD);
    memcpy(&r->saved, saved(w), sizeof(r->saved));
    memcpy(r->low, low, 8192);
    unsigned scene = load16(r->low + 0x100), flags = r->low[0x104], scale = scene >= 0x1F0 ? 8 : 16;
    int x = r->low[0x102] * scale + (scene >= 0x1F0 ? 0 : 8) - ((flags & 4) ? 8 : 0);
    int y = r->low[0x103] * scale + (scene >= 0x1F0 ? 0 : 16) - ((flags & 8) ? 8 : 0);
    /* Entry4 keeps the caller's DD/DE destination. Its script does not stage
       a new location in the low-RAM return mirror as the race does. */
    if (staged) {
        scene = r->saved.return_scene;
        x = r->saved.return_x;
        y = r->saved.return_y;
        flags = r->saved.return_facing;
    }
    world_init(w);
    /* It enters the New Game bedroom, whose song and sounds are not this room's. */
    w->audio_count = 0;
    memcpy(w->events.global, r->saved.global, 512);
    memcpy(w->events.system, r->low, 8192);
    memcpy(w->events.system + 0x2000, r->saved.system, 4096);
    memcpy(w->events.names, r->saved.names, 64);
    w->events.scene = r->saved.scene;
    w->events.frame = r->saved.event_frame;
    w->transitions = r->saved.transitions;
    w->visited = r->saved.visited;
    w->era = r->saved.era;
    w->player.frame = r->saved.player_frame;
    w->player.movement_steps = r->saved.movement_steps;
    w->player.selected_party = r->saved.selected_party;
    render_invalidate();
    return world_resume(w, (uint16_t)scene, (int16_t)x, (int16_t)y, (uint8_t)flags) ? 1 : -1;
}

int sequence_host_tick(CtSequenceHost *h, WorldState *w, uint16_t keys)
{
    if (!h->active) {
        return -1;
    }
    CtRaceIo io = make_io(h, w);
    uint8_t *low = (uint8_t *)w;
    if (h->wait && --h->wait) {
        if (h->phase == SETUP_LOAD && ending_display_has(h->operand)) {
            ending_display_load(h->operand, h->wait);
        }
        return 0;
    }
    if (h->operand == PORTAL_OPERAND) {
        return tick_portal(h, w, keys);
    }
    if (h->phase == LAVOS_RELOAD) {
        platform_video_clear();
        if (restore_field(w, 1) < 0) {
            return -1;
        }
        render_frame(w);
        g_video.raster = g_video.raster_lines = 0;
        g_video.affine_window = 0;
        g_video.dispcnt = 0;
        g_video.bldcnt = 0xE0;
        g_video.bldy = 16;
        h->phase = RACE_RETURN;
        h->wait = 29;
        return 0;
    }
    if (h->phase == RACE_RETURN) {
        h->active = 0;
        return 1;
    }
    if (h->phase == SETUP_LOAD) {
        int result = h->operand == 0x26
                         ? epoch_crash_open(low, &io)
                         : ending_sequence_open(&h->ending, low, h->operand, &io);
        debug_state(h, low);
        if (result < 0 || CtSeqFailed(&io)) {
            return -1;
        }
        h->phase = SEQUENCE_RUNNING;
        return 0;
    }
    if (h->phase == RACE_LOAD && lavos_rise_has(h->operand)) {
        if (lavos_rise_open(low, h->operand, &io) < 0) {
            debug_state(h, low);
            return -1;
        }
        h->phase = RACE_WAIT_NMI;
        h->wait = LAVOS_RISE_FIRST_NMI - LAVOS_RISE_SETUP_FRAME;
        return 0;
    }
    if (h->phase == RACE_LOAD) {
        if (CtRaceStagePrepare(low, h->operand, &io) < 0) {
            debug_state(h, low);
            return -1;
        }
        h->phase = RACE_WAIT_NMI;
        h->wait = (uint8_t)(RACE_FIRST_NMI - RACE_LOAD_FRAME - h->opening_cut);
        return 0;
    }
    if (h->phase == RACE_WAIT_NMI) {
        h->phase = SEQUENCE_RUNNING;
        h->display.joy = sequence_joy(keys);
        int result = lavos_rise_has(h->operand) ? lavos_rise_prime(low, h->display.joy, &io)
                                                : CtRaceStagePrime(low, h->display.joy, &io);
        debug_state(h, low);
        return result;
    }
    h->phase = SEQUENCE_RUNNING;
    if (ending_display_has(h->operand)) {
        int loading = ending_display_reload();
        if (loading) {
            return loading < 0 ? -1 : 0;
        }
    }
    if (h->display.thread_pending && sequence_display_finish_thread(&h->display, low, &io) < 0) {
        debug_state(h, low);
        return -1;
    }
    h->display.joy = sequence_joy(keys);
    ++h->frames;
    race_song_loading(h, low);
    int result = h->operand == 0x24           ? lavos_fall_frame(low, h->display.joy, &io)
                 : lavos_rise_has(h->operand) ? lavos_rise_frame(low, h->display.joy, &io)
                 : h->operand == 0x26         ? epoch_crash_frame(low, h->display.joy, &io)
                 : ending_logic(h->operand) ? ending_sequence_frame(&h->ending, low, h->display.joy, &io)
                                   : CtRaceStageFrame(low, h->display.joy, &io);
    debug_state(h, low);
    if (result < 0 || CtSeqFailed(&io)) {
        return -1;
    }
    if (!result) {
        return 0;
    }
    if (staged_return(h->operand)) {
        if (result == 2) {
            h->active = 0;
            return 2;
        }
        /* $7E:3038 JSR $3177 resets the sound driver unless $0384 has bit $20. */
        if (!(h->operand & 0x20)) {
            audio_command(0x81, 0, 255, 255);
        }
        h->phase = LAVOS_RELOAD;
        return 0;
    }
    if (ending_logic(h->operand)) {
        ending_sequence_close(&h->ending, low, &io);
    } else {
        CtRaceStageClose(low, &io);
    }
    if (result == 2) {
        h->active = 0;
        return 2;
    }
    if (h->operand != 7) {
        h->display.thread_pending = 0;
        platform_video_clear();
        if (restore_field(w, 0) < 0) {
            return -1;
        }
        /* The source reload is part of its black interval. Warm the field
           here so the VRAM upload also fits before the handoff deadline. */
        render_frame(w);
        g_video.raster = 0;
        g_video.affine_window = 0;
        g_video.dispcnt = 0;
        g_video.bldcnt = 0xE0;
        g_video.bldy = 16;
        h->phase = RACE_RETURN;
        h->wait = (uint8_t)(RACE_RETURN_FRAMES - h->closing_cut);
        return 0;
    }
    h->active = 0;
    return restore_field(w, 0);
}

void sequence_host_render(CtSequenceHost *h, WorldState *w)
{
    if (h->operand == PORTAL_OPERAND) {
        portal_render();
        return;
    }
    if (h->phase == SEQUENCE_RUNNING || h->phase == LAVOS_RELOAD) {
        sequence_display_frame(&h->display, (uint8_t *)w);
    }
}

/* FF26: two updates and a picture do not fit one refresh, so a pass that
   caught up would end late and leave two updates for the next pass again.
   Showing the last picture for one more refresh lets the next pass run one
   update and draw in time. The other hosts fit and draw every pass. */
int sequence_host_skip_render(const CtSequenceHost *h, unsigned ticks)
{
    return h->operand == 0x26 && ticks > 1;
}

int sequence_host_finish_thread(CtSequenceHost *h, WorldState *w)
{
    if (!h->display.thread_pending) {
        return 0;
    }
    CtRaceIo io = make_io(h, w);
    int result = sequence_display_finish_thread(&h->display, (uint8_t *)w, &io);
    debug_state(h, (uint8_t *)w);
    return result;
}

int sequence_host_ended(const CtSequenceHost *h, const WorldState *w)
{
    enum { SCRIPT_AT = 0xA20, CARD_HELD = 0x9314, STARS_HELD = 0x944D };

    unsigned at = load16((const uint8_t *)w + SCRIPT_AT);

    if (!h->active || h->phase != SEQUENCE_RUNNING) {
        return 0;
    }
    return ((h->operand == 0x2A || h->operand == 0x2E) && at == CARD_HELD) ||
           (h->operand == 0x2D && at == STARS_HELD);
}

int sequence_host_leave(CtSequenceHost *h, WorldState *w)
{
    CtRaceIo io = make_io(h, w);

    ending_sequence_close(&h->ending, (uint8_t *)w, &io);
    h->display.thread_pending = 0;
    h->active = 0;
    platform_video_clear();
    return restore_field(w, 0);
}
