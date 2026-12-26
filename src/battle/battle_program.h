#ifndef CTA_BATTLE_PROGRAM_H
#define CTA_BATTLE_PROGRAM_H
#include <stdint.h>

/* The effect side of an action: the bank-D1 effect programs (the runner
   CD/1654 that CD/1609 calls every frame), the colour records FD/E39C ticks
   ($0520..$05AF) and the screen shake CD/0B51. A script starts its programs
   with `34 1B` ($5D9B) and waits for them with `22 1B 00`; the runner clears
   $5D9B when both slots end. Flow, timing, the shared $5D80 file, sounds,
   colour fades, the shake and op 8F's scroll wave are ported; the window and
   3-D object ops are in battle_window.c, with the operand lengths of
   tools/battle_program_census.py. */
enum { CT_PROGRAM_SLOTS = 2, CT_PROGRAM_RECORDS = 12 };

enum {
    CT_PROGRAM_OP_FIRST = 0x80,
    CT_PROGRAM_OP_COUNT = 128,
    CT_PROGRAM_OP_LENGTH = 0x0f,
    CT_PROGRAM_OP_WINDOW = 0x40,
    CT_PROGRAM_OP_POINTS = 0x80,
    CT_PROGRAM_MAX_OPERANDS = 9
};

/* Opcode bytes and dispatch flags for the immutable bank-D1 handlers, 80-FF. */
extern const uint8_t ct_battle_program_ops[CT_PROGRAM_OP_COUNT];

/* staged_mode: op 80 has records to stage; E1 swapped the palettes and C9 the units'
   halves of the OBJ palettes this frame. */
enum { CT_PROGRAM_PALETTE_STAGE = 1, CT_PROGRAM_PALETTE_SWAP = 2, CT_PROGRAM_MATH_SWAP = 4 };

/* room_commands: what ops F2 and 80 ask of the last fight's room (src/lavos_core.h). */
enum {
    CT_PROGRAM_LOAD_ERA = 1,      /* F2 (D1/ECF3): the picture cd45 */
    CT_PROGRAM_SECOND_VORTEX = 2, /* 80 17 (D1/E984) */
    CT_PROGRAM_VORTEX_JOINS = 4,  /* 80 18 (D1/E91A) */
    CT_PROGRAM_WHITEN_ROOM = 8    /* 80 1A (D1/E899) */
};

enum {
    CT_PROGRAM_ROTATE_VERTICES = 0x05,
    CT_PROGRAM_BEAM_START = 0x06,
    CT_PROGRAM_BEAM_NARROW = 0x07,
    CT_PROGRAM_WAVE_EDGES = 0x0D,
    CT_PROGRAM_FADE_ARENA_BODY = 0x11,
    CT_PROGRAM_ARENA_BODY = 1,
    CT_PROGRAM_ARENA_KIND_MASK = 0x7f,
    CT_PROGRAM_ARENA_BODY_FADE = 0x80,
    CT_PROGRAM_OBJ_COLORS = 128,
};

enum {
    CT_PROGRAM_FROG_SQUASH = 0x41,
    CT_PROGRAM_DELTA_STORM = 0x47,
    CT_PROGRAM_FROG_OBJ_SLOT = 1,
    CT_PROGRAM_RAMP_BANDS_PER_CHANNEL = 32,
    CT_PROGRAM_RAMP_BANDS = 3 * CT_PROGRAM_RAMP_BANDS_PER_CHANNEL
};

/* Op 8F's scroll wave: its table lengths ($CA92 2 and 3) and the layer bits of
   wave_layers ($CC91, $CC93, $CC95). */
enum {
    CT_PROGRAM_WAVE_SHORT = 32,
    CT_PROGRAM_WAVE_LONG = 64,
    CT_PROGRAM_WAVE_BG1 = 1,
    CT_PROGRAM_WAVE_BG2 = 2,
    CT_PROGRAM_WAVE_BG3 = 4
};

/* Op 87 picks what HDMA writes on each line ($CA25): 04 the bands' CGADSUB and COLDATA,
   0A BG3's scroll, from the memory the windows use otherwise. */
enum { CT_PROGRAM_RASTER_BANDS = 0x04, CT_PROGRAM_LINE_SCROLL = 0x0A };

enum { CT_PROGRAM_WORK_ORBIT = 5, CT_PROGRAM_WORK_BYTES = 8, CT_PROGRAM_SCROLL_LINES = 212 };

typedef struct CtProgramSlot {
    uint16_t p, ret, loop_at;                           /* $CA35, $CA75, $CA72 */
    int16_t anchor_x, anchor_y, ofs_x, ofs_y;           /* $CA5A $CA5C $CA5E $CA60 */
    uint8_t on, divider, left, loop, block_ofs, wobble; /* $CA32 $CA38 $CA39 $CA74 $CA3A $CA79 */
    /* The leap ops CD/CE run: $CA7E/$CA80 (16.16 pixels), $CA7A, $CA7C, $CA54, $CA52. */
    uint32_t leap_height;
    uint16_t leap_speed, leap_step;
    int16_t leap_base;
    uint8_t leap_falling;
    uint8_t work[CT_PROGRAM_WORK_BYTES]; /* $CA7A-$CA81: op D7's steps, the orbits' three angles */
} CtProgramSlot;

/* A colour range of CGRAM and the fade it shows: factor k, palette_effect_color's kind. */
typedef struct CtProgramFade {
    uint8_t dst, count, k, kind;
} CtProgramFade;

enum { CT_PROGRAM_PAGE_WRITES = 12 };

typedef struct CtBattleProgram {
    CtProgramSlot slot[CT_PROGRAM_SLOTS];
    uint8_t record[CT_PROGRAM_RECORDS][12]; /* FD/E39C's records */
    uint8_t staged[24],
        staged_mode; /* $CCC1.. / $CCE5: op 80's next records 8/9 and E1 swap parity */
    /* The live CGRAM page's writes, oldest first: a colour shows what wrote it last.
       Each keeps its own range, so arming its record for another page changes nothing. */
    CtProgramFade page[CT_PROGRAM_PAGE_WRITES];
    uint8_t page_serial; /* moves on with every write */
    uint8_t page_writes;
    uint8_t regs[8];                              /* $CAA4.. (ops D3-D6, F0) */
    uint8_t fx, done, block, block_new, quadrant; /* $CCA2 $CCEA, the last block request, $CA16 */
    uint8_t cd44, cd45, timeout, mosaic, coldata, backdrop_on, layers, display_mask;
    uint16_t backdrop;
    uint8_t sound_id, sound_pan, sound; /* $CD24/$CD25, $CD23 */
    /* CD/0B51: two axes of [on, value, tick, period, step tick, step period, amplitude, target]. */
    uint8_t shake[2][8], shake_layers, clock; /* $CCB0 / $CCB8, $CCC0, $7C */
    int8_t shake_x, shake_y;
    /* The BG3 effect layer (CD/0F42-1051): D1:A233[fx*6]'s layout, the
       palettes D1:6002 put at CGRAM 25-27 / 29-31, the registers the
       program's 93/9A/9B/9D/A0 stage, and the block uploads (CD/0607) as a
       queue the renderer drains: block n into quadrant q (0-3). */
    uint8_t bg3, layout[6], pal_id[2], ts, cgwsel, cgadsub;
    uint16_t bg3_colours[6];
    uint8_t upload_count, upload_block[2], upload_quadrant[2], bg3_serial;
    /* The two PPU windows the programs rasterize (D1/F9AF, CD/367C, CD/3189,
       CE/EA7E): two buffers of 224 lines [W1L W1R W2L W2R], drawn into
       win[clock & 1] while the other shows ($C161 / $C4E1, CD/0AEE); the
       objects' triangles ($CAEA..), the shapes' kinds ($CAD1; their radius,
       x and y are regs[0..5]), the half-plane angles ($CA77..), the window
       and colour registers 94-99 / A0 / 9C stage, and the PCs' feet (op AF). */
    uint8_t win[2][224][4] __attribute__((aligned(4))); /* word access per line */
    /* The 3-D object block $CAD4..$CB0B (two objects interleaved: origin
       x/y/z $CAD4/6/8, radii $CADA.., projection angles $CAE0/2, vertex
       angles $CAE4.., the triangle $CAEA.., rotation $CAF6/8/A, scale
       $CAFC, the rotated point $CAFE/$CB00/$CB02, its input $CB06..) and
       A5/A6's eight saved copies ($CB0E + CD:26B0[k]). */
    uint8_t obj3d[0x38];

    /* $E500/$E850: 1 + the frames since each line broke off (op 80 16). No program that
       breaks lines saves 3-D objects. */
    union {
        uint8_t obj3d_saved[8][0x2A];
        uint8_t line_break[CT_PROGRAM_SCROLL_LINES];
    };

    uint8_t shape_kind[2], hp_angle[4], angle;
    uint8_t w12sel, w34sel, wobjsel, wbglog, wobjlog, tmw, tsw, fix[3], windows;
    uint8_t pc_feet[6];
    uint8_t radial;        /* a half-plane (op 97) drawn: its fan turns about (80,70) */
    uint8_t model;         /* 1 + the 3-D object whose triangle was drawn, 0 none */
    uint8_t ramp_phase;    /* CD/2D1F's rotation through the RGB bands */
    uint8_t band_table;    /* the program builds CD/2D4A's bands for a fixed-colour BG3 */
    uint8_t bg3_low;       /* op B0 cleared BGMODE bit 3: BG3 lies behind the sprites */
    uint8_t band_math;     /* the bands' CGADSUB: 04 BG3, or 14 with the sprites (op 80 13) */
    uint8_t raster_mode;   /* $CA25 */
    uint8_t sweep[2];      /* $CD3A, $CD3B: the line ops' and beams' progress */
    uint8_t orbit_radius;  /* $CD28 */
    uint8_t first_enemy_y; /* $1D26 */
    uint8_t frog_objects;  /* CD/2BFC emitted the frog's OBJ cells this frame */
    /* Op 8F (CD/253B): the per-line horizontal scroll wave CD/0800 adds to the layers
       in wave_layers (b0 bits 5-7: BG1, BG2, BG3). Entry n of the table is CE:F48E's
       sine at wave_phase ($CC90) + n steps, times wave_amplitude. The runner (CD/1609)
       sets wave_entries to 0 on every frame it runs and each 8F sets it to 32 or 64
       ($CA92 2 or 3), so the wave shows only on frames an 8F ran. */
    uint8_t wave_layers, wave_amplitude, wave_phase, wave_entries;
    /* Op E7 (CD/187E): 32 lines moved by wave_split ($CD37), then 32 by its negative. */
    int8_t wave_split;
    uint8_t wave_is_split;
    /* The Magus fight's redesign (docs/battle-stage.md): each window record step (op 89)
       is taken twice and each op 83 loop runs half its passes, so the shapes reach
       the same sizes in half the frames. Set by battle.c; 0 for every other effect. */
    uint8_t fast_steps;
    uint8_t pose_gate; /* DE: $CD29, latched to $A028 after the program frame. */
    uint8_t room_commands;
    /* Op F8 (CD/17BE): a room colour to copy over another in both palette pages; 0 to none. */
    uint8_t copied_from, copied_to;
    uint8_t slot_signal; /* $CE10: op 80 19 raises it for the other slot's F6 */
    uint8_t object_add;  /* E6 (CD/18C2): the boss's body is added onto the arena. */
    uint8_t object_turn; /* Steps the body's colours 1-12 have turned (record type 3). */
    uint16_t arena_kind; /* $99D2 and palette limit $99D3 */
} CtBattleProgram;

/* battle_window.c: the window ops, dispatched by the runner. Returns 1 if op
   is one of them. pts = the bound points $5DA0.. (x,y pairs, clamped in place). */
int battle_window_op(CtBattleProgram *p, unsigned op, unsigned at, uint8_t pts[12],
                     const uint8_t st[64]);
/* CE/EA7E spans for every ray angle, two consecutive scanlines per word. */
extern const uint32_t ct_battle_half_planes[256][112];
/* Floor(65536 / d), for exact corrected division of a 16-bit edge numerator. */
extern const uint32_t ct_battle_window_reciprocal[256];
/* The host's extra pull of the 3-D objects' triangles toward their origins, /256 (0 = none). */
void battle_window_model_shrink(unsigned scale);
/* Windows (bit k: window k) whose shape records the host draws itself, so op 8B skips them. */
void battle_window_host_shapes(unsigned mask);

/* The true (unclamped) edges of op 8B's shape rows on SNES lines [first, last), for a host
   whose 240-pixel view starts outside the SNES edges. BATTLE_EDGE_NONE keeps the stored span. */
enum { BATTLE_EDGE_NONE = -32768 };

int battle_window_true_edges(const CtBattleProgram *p, int16_t (*out)[4], int first, int last,
                             int viewport_left);

/* CD/0D28 + CD/0D33: an effect's programs armed (fx = the config's $987C). */
void battle_program_load(CtBattleProgram *p, unsigned fx);
/* One frame: the runner while store[0x1B] ($5D9B) is set and the effect
   has not finished, the colour records, the shake. bound = $5DA0.. (x,y). */
void battle_program_frame(CtBattleProgram *p, uint8_t store[64], uint8_t points[12]);

/* The two window ops that use only the first bound point (D1/EDCD, D1/EBFF). */
enum { CT_PROGRAM_OP_CROSS_BEAM = 0xEE, CT_PROGRAM_OP_SKY_BEAM = 0xF4 };

/* Moves bound points, x and y bytes, from the arena to where a stage draws them. */
typedef void CtProgramPointMap(uint8_t *points, unsigned count);
/* Map a frame's bound points only if one of its executed operations consumes them. */
void battle_program_frame_mapped(CtBattleProgram *program, uint8_t store[64], uint8_t points[12],
                                 CtProgramPointMap *map);
/* Anim op 80 (C1/621B -> CD/001B -> D1/F67A): n request bytes. */
void battle_program_request(CtBattleProgram *p, const uint8_t *bytes, unsigned n);
/* Write Frog Squash's rotating RGB555 fixed colours from the first source scanline. */
/* The band (0-95) CD/2D4A's table shows on SNES line `line`. */
unsigned battle_program_band(const CtBattleProgram *p, unsigned line);
/* A band's COLDATA addition as RGB555: one channel, rising and falling in steps of 2. */
uint32_t battle_program_band_tint(unsigned band);
/* Entry `entry` (below wave_entries) of op 8F's wave table: the signed pixels CD/0800
   adds to a waved layer's horizontal scroll on the lines that read it. */
int battle_program_wave(const CtBattleProgram *p, unsigned entry);
/* Expand all entries of the active wave into signed scroll offsets. */
void battle_program_fill_wave(const CtBattleProgram *program, int8_t *wave);
/* A fade shown over CGRAM [dst, dst+count): factor k (0..255) and kind:
   0 scale toward black, 1 toward white, 0x10|mask scale only the channels in
   mask (bit0 R, bit1 G, bit2 B), 0x20|sub toward white by FD/E82C sub-mode.
   The ranges never overlap: each colour is in the fade that wrote it last.
   Returns the number written (at most max, the newest kept). */
unsigned battle_program_fades(const CtBattleProgram *p, CtProgramFade *out, unsigned max);
/* How much of the flash row's (OBJ palette 4) base colours a program shows, 0-256, or
   -1 while no program has written that row. */
int battle_program_flash_level(const CtBattleProgram *program);

/* The body's colours during the boss death: CGRAM C1-CF's fade factor, its turn in bits
   8-11 and whether it fades to white or black. battle_program_body_colours maps a
   palette with it. */
enum { CT_BODY_TURN_SHIFT = 8, CT_BODY_WHITE = 0x1000, CT_BODY_BLACK = 0x2000 };

unsigned battle_program_body_fade(const CtBattleProgram *program);
void battle_program_body_colours(uint16_t out[16], const uint16_t in[16], unsigned fade);
/* Resolve Delta Storm's overlapping CGRAM writes for the Magus stage. */
unsigned battle_program_magus_delta_fades(const CtBattleProgram *program, CtProgramFade out[4]);
/* CD/107D: block n's 16 x 16 BG3 map entries (SNES words, 16x16 tiles),
   0x00EE where the layout leaves none. Returns 0 past the effect's blocks. */
int battle_program_block(const CtBattleProgram *p, unsigned n, uint16_t out[256]);

/* The same decode a few rows at a time. A cursor holds a block's place in
   its layout's tile stream; it reads only the cartridge and the program's
   layout, so it may run across frames while the effect is unchanged. */
typedef struct CtBlockCursor {
    uint8_t masks[32];
    uint16_t lp;
    uint8_t rows, stride, x73, col, row, mi, left, mask, cycle;
} CtBlockCursor;

/* Clears out and starts block n; returns 0 past the effect's blocks. */
int battle_program_block_begin(const CtBattleProgram *p, unsigned n, CtBlockCursor *c,
                               uint16_t out[256]);
/* Decodes up to `rows` more rows into out; returns 1 once the block is done. */
int battle_program_block_rows(CtBlockCursor *c, uint16_t out[256], unsigned rows);

/* BG3's scroll in the battle viewport (CD/06B4 variant 1): slot 0's anchor
   plus its offset plus the shake. */
static inline int battle_program_bg3_x(const CtBattleProgram *p)
{
    return p->slot[0].anchor_x + p->slot[0].ofs_x + p->shake_x;
}

static inline int battle_program_bg3_y(const CtBattleProgram *p)
{
    return p->slot[0].anchor_y + p->slot[0].ofs_y + p->shake_y;
}
#endif
