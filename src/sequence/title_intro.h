#ifndef CT_TITLE_INTRO_H
#define CT_TITLE_INTRO_H

#include <stdint.h>

enum {
    CT_TI_C08,
    CT_TI_C11,
    CT_TI_C13,
    CT_TI_C15,
    CT_TI_C17,
    CT_TI_C44,
    CT_TI_C5A,
    CT_TI_C5C,
    CT_TI_C5E,
    CT_TI_C60,
    CT_TI_C62,
    CT_TI_C64,
    CT_TI_C66,
    CT_TI_C68,
    CT_TI_C6C,
    CT_TI_C6E,
    CT_TI_C70,
    CT_TI_C72,
    CT_TI_CFE,
    CT_TI_CELLS
};

typedef struct CtTitleSoundSink {
    void *ctx;
    void (*mail)(void *ctx, int off, uint8_t v);
    void (*post)(void *ctx);
    void (*wait)(void *ctx);
} CtTitleSoundSink;

typedef struct CtSeqWin {
    uint8_t w1en, w1inv, w2en, w2inv, logic;
} CtSeqWin;

typedef struct CtSeqHdmaCh {
    uint8_t dmap, bAdr, aBank, indBank;
    uint16_t aAdr;
} CtSeqHdmaCh;

typedef struct CtTitleIntro {
    int frame;

    struct CtSeqPage {
        uint16_t reg[16], ctr[16];
        uint16_t ip, ret;
    } scr[2];

    uint16_t task[16], vbl[8];
    uint16_t cell[CT_TI_CELLS];
    uint16_t slide[5], tgt[5];
    uint16_t wave[64];
    uint16_t waveTail[64];

    int16_t slideFrom, slideEnd;
    uint8_t slideOn;
    uint8_t anchorLo, anchorHi;
    uint8_t squareLo, squareHi; /* OAM entries of the (c) 1995 SQUARE logo */

    uint8_t oam[0x220];
    uint8_t f[10];
    uint16_t palShadow[256];
    uint8_t job[12][12];
    uint8_t mode, tm, ts;

    uint8_t bg1sc, bg2sc, bg12nba, obsel, cgadsub;

    uint8_t win1l, win1r, win2l, win2r;
    uint8_t tmw, tsw;
    uint8_t clipMode, preventMath;
    uint8_t addSub, subtract, halfColor;
    CtSeqWin win[6];

    CtSeqHdmaCh hdma[8];
    uint8_t hdmaEnable;
    uint8_t hram[0x400];
    uint8_t stage;
    uint8_t page;

    uint8_t bri, briPeriod, briCnt;
    uint8_t sndBusy, sndCur, sndReq;
    uint16_t joy;
    uint8_t exitFlag;
    uint8_t done;
    CtTitleSoundSink snd;

    struct CtTiLatch {
        int16_t m7[4];
        uint16_t bg1h, bg1v, bg3h;
        uint8_t bri;
        uint8_t oam[0x220];
        uint16_t cgram[256];
        uint16_t offs[64];
        uint16_t offsTail[64];
        uint8_t anchorLo, anchorHi;
        uint8_t squareLo, squareHi;
    } l;
} CtTitleIntro;

void CtTitleIntroReset(CtTitleIntro *title);
void CtTitleIntroInput(CtTitleIntro *title, uint16_t joy);
void CtTitleIntroSetSoundSink(CtTitleIntro *title, const CtTitleSoundSink *sink);
void CtTitleIntroSetupSound(CtTitleIntro *title);
int CtTitleIntroTick(CtTitleIntro *title);
/* GBA hardware presentation (title_render.c): loads VRAM, then one call per
   displayed frame. exitFlag clear after Tick returns 0 means the idle fade
   ended and the attract demo follows; set means a button chose New Game. */
void CtTitleRenderBegin(void);
void CtTitleRender(const CtTitleIntro *title);
#endif
