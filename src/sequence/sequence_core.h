#ifndef CTA_SEQUENCE_CORE_H
#define CTA_SEQUENCE_CORE_H
#include <stdint.h>

enum { CT_SEQ_LOW_SIZE = 65536, CT_SEQ_OVERLAY_SIZE = 34175 };

enum {
    CT_SEQ_FAULT_NONE,
    CT_SEQ_FAULT_RESOURCE,
    CT_SEQ_FAULT_SCRIPT,
    CT_SEQ_FAULT_CALL,
    CT_SEQ_FAULT_TASK,
    CT_SEQ_FAULT_VISUAL,
    CT_SEQ_FAULT_MEMORY,
    CT_SEQ_FAULT_BUDGET
};

enum {
    CT_SEQ_VISUAL_SETUP = 1,
    CT_SEQ_VISUAL_TASK,
    CT_SEQ_VISUAL_HOOK,
    CT_SEQ_VISUAL_THREAD,
    CT_SEQ_VISUAL_CGRAM,
    CT_SEQ_VISUAL_END,
    CT_SEQ_VISUAL_COMMIT
};

typedef struct CtSeqFaultState {
    uint16_t address;
    uint8_t kind;
} CtSeqFaultState;

/* Native sequence hosts borrow64KiB of frozen field scratch. There is no
   high-bank allocation, CPU emulator, PPU emulator or permanent work buffer.
   Addressed source bytes aboveFFFF go through explicit persistent callbacks. */
typedef struct CtRaceIo {
    void *ctx;
    void (*sfx)(void *ctx, uint8_t cmd, uint8_t p1, uint8_t p2);
    void (*apu)(void *ctx, uint8_t pitch);
    void (*post)(void *ctx);
    const uint8_t *rom;
    long romLen;
    uint8_t (*port)(void *ctx, int n);
    void (*ppu)(void *ctx, uint8_t reg, uint8_t value);
    int (*field)(void *ctx);
    int (*postFrames)(void *ctx);
    void *pic;         /* Optional opaque GBA presentation context; no SNES PPU. */
    void *stage_state; /* Caller-owned per-entry state, never static RAM. */
    const uint8_t *overlay;
    unsigned overlay_size;
    uint8_t (*rom_read)(void *ctx, unsigned file_offset);
    const uint8_t *(*rom_ptr)(void *ctx, unsigned file_offset, unsigned size);
    uint8_t (*global_read)(void *ctx, unsigned high_offset);
    void (*global_write)(void *ctx, unsigned high_offset, uint8_t value);
    int (*visual)(void *ctx, uint8_t *low, unsigned kind, unsigned address, unsigned page_or_slot);
    uint8_t (*seed)(void *ctx, uint8_t *low, unsigned input, int *carry, unsigned x);
    uint16_t (*seed16)(void *ctx, uint8_t *low, unsigned input, int *carry, unsigned x);
    CtSeqFaultState *fault;
    uint8_t logic_only; /* Explicit bounded tests; presentation calls omitted. */
} CtRaceIo;

void CtSeqFault(const CtRaceIo *io, unsigned address, unsigned kind);
int CtSeqFailed(const CtRaceIo *io);
int CtSeqVisual(const CtRaceIo *io, uint8_t *low, unsigned kind, unsigned address,
                unsigned page_or_slot);
uint8_t CtSeqRomByte(const CtRaceIo *io, unsigned offset);
const uint8_t *CtSeqRomPtr(const CtRaceIo *io, unsigned offset, unsigned size);
uint8_t CtSeqRead8(const uint8_t *low, unsigned address, const CtRaceIo *io);
void CtSeqWrite8(uint8_t *low, unsigned address, unsigned value, const CtRaceIo *io);
typedef int (*CtSeqCall)(uint8_t *low, unsigned page, unsigned target, const CtRaceIo *io);
typedef unsigned (*CtSeqTaskFn)(uint8_t *low, unsigned slot, unsigned task, const CtRaceIo *io);
int CtSeqScript(uint8_t *low, unsigned page, const CtRaceIo *io, CtSeqCall call);
int CtSeqStageBegin(uint8_t *low, uint8_t operand, const CtRaceIo *io);
int CtSeqStageNmi(uint8_t *low, uint16_t joy, const CtRaceIo *io, CtSeqTaskFn run);
int CtSeqStageNmiHooks(uint8_t *low, uint16_t joy, const CtRaceIo *io, CtSeqTaskFn hook,
                       CtSeqTaskFn run);
int CtSeqStageSong(uint8_t *low, const CtRaceIo *io);
int CtSeqStageSongTick(uint8_t *low, const CtRaceIo *io, int hold);
void CtSeqStageEnd(uint8_t *low, const CtRaceIo *io);
unsigned CtSeqTaskFade(uint8_t *low, unsigned slot, unsigned task, const CtRaceIo *io);
unsigned CtSeqSine(const CtRaceIo *io, unsigned angle);
void CtSeqMul31BF(uint8_t *low, unsigned direct_page);
void CtSeqCurtain01E4(uint8_t *low, unsigned x, const CtRaceIo *io);
unsigned CtSeqTaskAbort(uint8_t *low, unsigned task, const CtRaceIo *io);
uint8_t CtSeqRng02DD8(uint8_t *low, uint8_t value, int *carry, unsigned x);
#endif
