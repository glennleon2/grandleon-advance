#ifndef CTA_PLATFORM_H
#define CTA_PLATFORM_H
#include <stdint.h>

#define REG16(address) (*(volatile uint16_t *)(address))
#define REG32(address) (*(volatile uint32_t *)(address))
#define REG_DISPCNT    REG16(0x04000000)
#define REG_VCOUNT     REG16(0x04000006)
#define REG_KEYINPUT   REG16(0x04000130)
#define CTA_SCREEN_W   240
#define CTA_SCREEN_H   160

/* Stop a repeating DMA. On the console a start request that arrives in the same cycle as the
   enable bit clears locks the DMA, and the CPU with it. The start timing and the repeat go
   first, so no request can come any more (AGB Programming Manual, the DMA chapter). Emulators
   do not model the lock. */
static inline __attribute__((always_inline)) void platform_dma_stop(unsigned channel)
{
    enum { CONTROL = 0x040000BA, CHANNEL_BYTES = 12 };

    enum { ENABLE = 0x8000, ON_REQUEST = 0x3A00 /* start timing, cartridge request, repeat */ };

    volatile uint16_t *control = (volatile uint16_t *)(CONTROL + channel * CHANNEL_BYTES);

    *control &= (uint16_t)~ON_REQUEST;
    *control &= (uint16_t)~ENABLE;
    (void)*control;
}

/* Versioned, fixed-address debugger mailbox. Offsets are in docs/debugging.md. */
extern volatile uint32_t g_debug[32];
/* Developer builds: [0] counts the audio requests the frame loop forwards;
   [1+n%16] holds request n as kind | a<<8 | b<<16 | c<<24, for host traces. */
extern volatile uint32_t g_audio_trace[17];
void debug_frame(void);
void platform_init(void);
/* Start the cartridge again from its startup code, keeping only the mailbox
   and .restart_record. Interrupts and DMA must be off. */
void platform_restart(void) __attribute__((noreturn));

/* Display registers for the next presented frame. The game writes this
   shadow while it builds a frame; the VBlank after platform_present applies
   it in one go, so scrolling, blending and the mode never change mid-frame.
   BG scroll and BLDY are write-only in hardware: the debugger reads them here. */
typedef struct VideoState {
    uint16_t dispcnt, bgcnt[4], scroll[4][2], bldcnt, bldalpha, bldy;
    /* Keep the sixteen-u16 debugger prefix above stable. WIN0H contains
       scanline0; HBlank DMA0 streams lines1..160 from this frame's table. */
    uint16_t winin, winout, win0v;
    const uint16_t *win0h;
    /* Optional affine/window raster:161 rows of9 words from BG2PA through
       WIN0H/WIN1H. DMA0 writes rows1..160; row0 is preloaded at VBlank. */
    const uint32_t *affine_window;
    /* Optional register rows from 0x04000000 (DISPCNT) through BLDY. Row0
       (VIDEO_RASTER_WORDS words) replaces the fields above at VBlank. If
       raster_width is set, DMA0 then writes raster_width words starting at
       word raster_first from raster_lines at each HBlank (lines1..160), so
       modes, layers, maps, scroll, affine, windows and blending can change
       down the screen while only the varying words are streamed. */
    const uint32_t *raster, *raster_lines;
    uint8_t raster_first, raster_width;
    /* WIN0H/WIN1H for lines 1..160 beside a raster that does not reach those registers.
       A frame that wants it sets it; DMA3 streams it, so copies meanwhile use the CPU. */
    const uint32_t *window_lines;
    /* The register word those lines go to instead, from 0x04000000; 0 for WIN0H/WIN1H. */
    uint8_t window_lines_word;
    uint16_t mosaic;
    const uint32_t *palette_raster;
} VideoState;

enum {
    VIDEO_RASTER_WORDS = 22,
    VIDEO_RASTER_LINES = 161,
    VIDEO_TINT_BANK = 8,
    VIDEO_TINT_FIRST = VIDEO_TINT_BANK * 16 + 8,
    VIDEO_TINT_COLOURS = 8
};

extern VideoState g_video;
/* The palette page not being shown, to fill with expanded rows. */
uint32_t *platform_palette_raster_begin(void);
/* How often a page has been handed out. Rows kept from an earlier page are whole only
   while this stands: a layer's wave is written into the same pages. */
unsigned platform_palette_raster_fills(void);
/* One expanded row: the eight base colours plus `tint`, saturating per channel. */
void platform_palette_raster_row(uint32_t row[], uint32_t tint,
                                 const uint16_t base[VIDEO_TINT_COLOURS]);
/* Show a page of already expanded rows (four words a line) from the next VBlank. */
void platform_palette_raster_publish(uint32_t *page);
/* Show `rows` expanded rows as a ring, one a scanline, while a register raster holds
   DMA0: line 0 shows row `first`. Without a register raster a page must be published
   instead. The buffer repeats the ring's first rows after its last, up to
   VIDEO_RASTER_LINES rows. */
void platform_palette_ring_publish(const uint32_t *ring, unsigned rows, unsigned first);
/* The palette raster the HBlank interrupt writes, row (line + 1) at each line's
   HBlank, while DMA0 streams a register raster; 0 when unused. Read by irq.s. */
extern const uint32_t *platform_hblank_palette;

/* The ring the HBlank interrupt walks, in its IWRAM literal pool (irq.s). */
extern struct PaletteRowWalk {
    const uint32_t *next, *start, *end;
} platform_palette_row;

/* The HBlank interrupt's work: writes platform_hblank_palette's next row. */
void platform_hblank_palette_row(void);
/* The VCount interrupt that begins those rows. */
void platform_hblank(void);
/* The VCount interrupt irq.s calls, with the interrupts that are due (IF bits): the raster's
   own line through platform_hblank_handler, and the windows' palette writes. */
void platform_vcount(uint32_t io, uint32_t due);
/* The HBlank/VCount handler irq.s calls, a word in its IWRAM literal pool:
   platform_hblank, or the scroll wave's handler. Set only at VBlank. */
extern void (*platform_hblank_handler)(void);
/* BG `layer`'s horizontal scroll per line for the next presented frame only: line n
   shows base + wave[(first + n) & mask]. DMA0 streams a standalone wave. Keep the
   mask + 1 entries unchanged through the last display for restarts and IRQ fallback. */
void platform_scroll_wave_publish(unsigned layer, unsigned base, const int8_t *wave, unsigned mask,
                                  unsigned first);
/* BIOS HBlank leaf for one period of scroll-register values. */
void platform_hblank_scroll_page(void);
/* Queue a DMA copy (32-bit words) for that same VBlank: OAM, palettes and
   tiles the current frame must not see. Copies run in order. */
void platform_queue_copy(const void *src, volatile void *dest, unsigned words);
/* Expand dictionary IDs into contiguous VRAM in the same presentation queue. */
void platform_queue_tiles(const uint16_t *indices, const uint32_t *pool, volatile void *dest,
                          unsigned count);
void platform_copy_tiles(const uint16_t *indices, const uint32_t *pool, volatile void *dest,
                         unsigned count);
void platform_present(void);
void platform_present_begin(void);
void platform_present_end(void);
/* Takes over VBlank. `early` runs first (audio DMA restart, which must not
   drift), then the presented frame's registers and copies, then `late`
   (music mixing), every VBlank regardless of the game's frame rate. */
void platform_enable_vblank_irq(void (*early)(void), void (*late)(void));
/* Set the serial interrupt callback; zero releases its owner. */
void platform_serial_handler(void (*handler)(void));
/* Dispatch the active serial callback from the IRQ entry. */
void platform_serial_irq(void);
/* A black backdrop only, now, with every HBlank raster stopped. */
void platform_video_blank(void);
/* The same, and nothing left of the last owner's picture: queued copies dropped, VRAM and the
   palettes zero, every sprite hidden. For a change of owner while the screen is black. */
void platform_video_clear(void);
/* CPU cycles from the timer 2-3 cascade; wraps every 2^32 cycles. */
uint32_t platform_cycles(void);

/* The same reading inlined, for IWRAM code that would otherwise pay a
   cartridge call per read (the audio mixer reads it about 14 times a frame). */
static inline __attribute__((always_inline)) uint32_t platform_cycles_inline(void)
{
    uint16_t high, low;
    do {
        high = REG16(0x0400010C);
        low = REG16(0x04000108);
    } while (high != REG16(0x0400010C));
    return ((uint32_t)high << 16) | low;
}

uint32_t platform_work_cycles(void);
uint32_t platform_vblanks(void);
/* Scanlines left before the VBlank that shows the frame being built, or 0 when
   that VBlank has already passed (the frame is late). For optional work. */
unsigned platform_lines_left(void);
/* Scanlines before the next VBlank, whether or not the frame is late. */
unsigned platform_lines_to_vblank(void);
/* Whether to write the state only the test tools read. Not while the main loop trails the
   display, when the frame needs the time, but at least once in EXPORT_PERIOD updates. */
int platform_exports_due(void);
/* A word over memory of any type, for aligned halfwords and bytes read four at a time. */
typedef uint32_t __attribute__((may_alias)) PlatformWord;

enum { PLATFORM_KEY_HISTORY = 8 };

uint16_t platform_vblank_keys(uint32_t vblank);

/* Select the foreground IWRAM bank before calling its code or reading its data.
   Bank data is reloaded on entry; IRQ and queued DMA must use resident data. */
typedef enum {
    PLATFORM_BANK_FIELD,
    PLATFORM_BANK_SEQUENCE,
    PLATFORM_BANK_LAVOS,
    PLATFORM_BANK_STAGE, /* the Magus fight's stage (render.c stage_render_frame) */
    PLATFORM_BANK_EPOCH, /* FF26, the Epoch crash (src/sequence/epoch_crash_display.c) */
    PLATFORM_BANK_ENDING, /* the endings (src/sequence/ending_display.c) */
    PLATFORM_BANK_PORTAL  /* FF9B (src/sequence/portal.c) */
} PlatformFrameBank;

void platform_frame_bank(PlatformFrameBank bank);
/* The bank whose code is in the window now; -1 before the first load. */
int platform_frame_bank_loaded(void);

/* Select synchronous working code independently of the frame renderer bank.
   Scene packets and field-loan setup borrow the battle kernels' window. */
typedef enum {
    PLATFORM_WORK_STORAGE,
    PLATFORM_WORK_BATTLE,
    PLATFORM_WORK_RENDER,
    PLATFORM_WORK_WAVE,   /* OBJ rows mixed with a wavy sub screen (field_rgb.inc) */
    PLATFORM_WORK_EPOCH,  /* FF26's main-thread kernels (scaler rows, sprite lists) */
    PLATFORM_WORK_WINDOW, /* Window glyph and clip kernels. */
    PLATFORM_WORK_MASK    /* Immutable actor priority masks. */
} PlatformWorkBank;

void platform_work_bank(PlatformWorkBank bank);
/* The bank last loaded, for a caller that borrows the window and puts it back. */
PlatformWorkBank platform_work_bank_loaded(void);
#define BATTLE_HOT    __attribute__((section(".work_battle.text"), target("arm"), noinline))
#define SEQUENCE_HOT  __attribute__((section(".fast_sequence"), target("arm"), noinline))
#define EPOCH_WORK    __attribute__((section(".work_epoch.text"), target("arm"), noinline))
#define EPOCH_HOT     __attribute__((section(".fast_epoch"), target("arm"), noinline))
/* C3 entries 3 and 4 (Lavos rising, Lavos falling) share the Lavos bank. */
#define LAVOS_HOT     __attribute__((section(".fast_lavos"), target("arm"), noinline))
void platform_frame_cost(uint32_t irq_start, uint32_t logic, uint32_t render, uint32_t context);
/* The foreground cycles of the frame last passed to platform_frame_cost. */
uint32_t platform_frame_work(void);
extern volatile uint32_t g_vblank_cycles;
/* Display commits: serial, VBlank of the last, its gap in VBlanks, the largest gap. */
extern volatile uint32_t g_present_debug[4];
void platform_copy32(const void *src, volatile void *dest, unsigned words);
void platform_copy16(const void *src, volatile void *dest, unsigned halfwords);
void platform_fill32(uint32_t value, volatile void *dest, unsigned words);

#endif
