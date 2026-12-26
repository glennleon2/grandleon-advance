/* Native title machine adapted from BelthasarProject at
 * 9dcdf6261fa1b85ad282bfa82222350008633032.
 * Copyright (c) 2026 The BelthasarProject contributors. MIT;
 * see third_party/belthasar/LICENSE. Title bytecode/tasks follow the original
 * WRAM overlay. Credits, host PPU emulation and widescreen code are excluded.
 * After its idle wait the title fades into the attract demo (attract.c).
 */

#include <string.h>

#include "title_intro.h"
#include "boot_assets.h"

#define CT_M7_FIELD  1024
#define CT_TI_HOFS   0xFF40
#define CT_TI_SEQ_ID 2

enum {
    T_SCRIPT = 0x3749,
    T_PEND = 0x5BCF,
    T_MULSAVE = 0x37FA,
    T_WAVE = 0x5FFE,
    T_COPY = 0x5D32,
    T_START = 0x5B99,
    T_CLOCK = 0x5D01,
    T_SPIRAL = 0x5C98,
    T_LETTERS = 0x5D71,
    T_HANDS = 0x5D20,
    T_DAMP = 0x5BBF,
    T_SQUARE = 0x5E1E,
    T_EXIT = 0x34AB,
    T_FADE = 0x34C2,

    T_FADEIN = 0x347A,
    T_CREDPAGE = 0x6BE5,
    T_FADEOUT = 0x34E3,

    T_SCRIPTB = 0x3754
};

enum { V_CGRAM = 0x388B, V_OAM = 0x380B, V_OAMCLR = 0x3843, V_M7 = 0x5C57, V_OFFS = 0x6212 };

static uint8_t ovlScript(uint16_t a)
{
    a -= CT_TITLE_SCRIPT_BASE;
    return a < sizeof ctTitleScript ? ctTitleScript[a] : 0;
}

static uint8_t ovlPkg(uint16_t a)
{
    a -= CT_TITLE_PKG_BASE;
    return a < sizeof ctTitlePkg ? ctTitlePkg[a] : 0;
}

static uint16_t scr16(uint16_t a)
{
    return (uint16_t)(ovlScript(a) | (ovlScript(a + 1) << 8));
}

static uint16_t ctSin(uint16_t a, int *carry, int *neg)
{
    int idx = a & 0x3FF;
    uint16_t v = ctTitleSin[idx];
    *carry = idx >= 0x200;
    if (idx < 0x200) {
        v = (uint16_t)(-(int)v);
    }
    *neg = (v & 0x8000) != 0;
    return v;
}

static uint16_t ctCos(uint16_t a, int *carry, int *neg)
{
    return ctSin((uint16_t)(a + 0x100), carry, neg);
}

static uint16_t fw(const CtTitleIntro *t, int a)
{
    return (uint16_t)(t->f[a] | (t->f[a + 1] << 8));
}

static void fws(CtTitleIntro *t, int a, uint16_t v)
{
    t->f[a] = (uint8_t)v;
    t->f[a + 1] = (uint8_t)(v >> 8);
}

static void ctMul(CtTitleIntro *t)
{
    uint16_t f0 = fw(t, 0), f2 = fw(t, 2);
    unsigned p0 = (f2 & 0xFF) * (f0 & 0xFF);
    unsigned p1 = (f2 & 0xFF) * (f0 >> 8);
    unsigned p2 = (f2 >> 8) * (f0 & 0xFF);
    unsigned p3 = (f2 >> 8) * (f0 >> 8);
    fws(t, 4, (uint16_t)p0);
    unsigned word = (unsigned)t->f[8] << 8;
    unsigned sum = p1 + p2;
    unsigned rol = ((word << 1) | (sum > 0xFFFF)) & 0xFFFF;
    int cout = (word >> 15) & 1;
    t->f[7] = (uint8_t)rol;
    t->f[8] = (uint8_t)(rol >> 8);
    unsigned a = (sum & 0xFFFF) + fw(t, 5) + (unsigned)cout;
    fws(t, 5, (uint16_t)a);
    unsigned b = p3 + fw(t, 6) + (a > 0xFFFF);
    fws(t, 6, (uint16_t)b);
}

static void ctDiv(CtTitleIntro *t)
{
    unsigned num = (unsigned)fw(t, 0) | ((unsigned)fw(t, 2) << 16);
    unsigned den = (unsigned)fw(t, 4) | ((unsigned)fw(t, 6) << 16);
    fws(t, 8, den ? (uint16_t)(num / den) : 0);
}

static uint16_t ctMulTo(CtTitleIntro *t, uint16_t a, uint16_t b)
{
    fws(t, 0, a);
    fws(t, 2, b);
    fws(t, 6, 0);
    ctMul(t);
    return fw(t, 5);
}

static void ctDrawPkg(CtTitleIntro *t, uint16_t addr, int large)
{
    int n = ovlPkg(addr) - 1;
    uint16_t y = t->cell[CT_TI_C11], x = t->cell[CT_TI_C13];
    uint16_t p = (uint16_t)(addr + 1);
    uint16_t dx = t->cell[CT_TI_C15], dy = t->cell[CT_TI_C17];
    unsigned offset = (uint16_t)(p - CT_TITLE_PKG_BASE);
    /* Packages lie inside the overlay copy: read them directly (the bounded
       ovlPkg path remains for any that would run past it). */
    if (n > 0 && offset + (unsigned)n * 4 <= sizeof ctTitlePkg) {
        const uint8_t *q = ctTitlePkg + offset;
        uint8_t *oam = t->oam;
        for (int i = 0; i < n; i++, q += 4) {
            int hi = 0x200 + ((x - 0x900) & 0x1F);
            oam[(y + 2) & 0x1FF] = q[0];
            oam[(y + 3) & 0x1FF] = q[1];
            if (large) {
                unsigned sx = (unsigned)(q[2] + dx) & 0xFFFF;
                if (sx >= 0x100) {
                    sx = 0x9801;
                }
                oam[y & 0x1FF] = (uint8_t)sx;
                oam[hi] = (uint8_t)((((oam[hi] >> 1) | (((sx >> 15) & 1) << 7)) >> 1) | 0x80);
                oam[(y + 1) & 0x1FF] = (uint8_t)(q[3] + dy);
            } else {
                oam[y & 0x1FF] = (uint8_t)(q[2] + dx);
                oam[(y + 1) & 0x1FF] = (uint8_t)(q[3] + dy);
                if (oam[hi]) {
                    oam[hi] >>= 2;
                }
            }
            y = (uint16_t)(y + 4);
            if ((y & 0x0F) == 0) {
                x++;
            }
        }
        t->cell[CT_TI_C11] = y;
        t->cell[CT_TI_C13] = x;
        return;
    }
    for (int i = 0; i < n; i++, p += 4) {
        t->oam[(y + 2) & 0x1FF] = ovlPkg(p);
        t->oam[(y + 3) & 0x1FF] = ovlPkg(p + 1);
        int hi = 0x200 + ((x - 0x900) & 0x1F);
        if (large) {
            unsigned sx = (unsigned)(ovlPkg(p + 2) + t->cell[CT_TI_C15]) & 0xFFFF;
            if (sx >= 0x100) {
                sx = 0x9801;
            }
            t->oam[y & 0x1FF] = (uint8_t)sx;
            int cin = (sx >> 15) & 1;
            uint8_t b = t->oam[hi];
            b = (uint8_t)((b >> 1) | (cin << 7));
            b = (uint8_t)((b >> 1) | 0x80);
            t->oam[hi] = b;
            t->oam[(y + 1) & 0x1FF] = (uint8_t)(ovlPkg(p + 3) + t->cell[CT_TI_C17]);
        } else {
            t->oam[y & 0x1FF] = (uint8_t)(ovlPkg(p + 2) + t->cell[CT_TI_C15]);
            t->oam[(y + 1) & 0x1FF] = (uint8_t)(ovlPkg(p + 3) + t->cell[CT_TI_C17]);
            if (t->oam[hi]) {
                t->oam[hi] >>= 2;
            }
        }
        y = (uint16_t)(y + 4);
        if ((y & 0x0F) == 0) {
            x++;
        }
    }
    t->cell[CT_TI_C11] = y;
    t->cell[CT_TI_C13] = x;
}

static void listAdd(uint16_t *l, int n, uint16_t v)
{
    for (int i = 0; i < n; i++) {
        if (!l[i]) {
            l[i] = v;
            return;
        }
    }
}

static void listDel(uint16_t *l, int n, uint16_t v)
{
    for (int i = 0; i < n; i++) {
        if (l[i] == v) {
            l[i] = 0;
            return;
        }
    }
}

static void listSwap(uint16_t *l, int n, uint16_t from, uint16_t to)
{
    for (int i = 0; i < n; i++) {
        if (l[i] == from) {
            l[i] = to;
            return;
        }
    }
}

static void ctPalRestore(CtTitleIntro *t, const uint8_t *r)
{
    for (int i = 0; i < r[2]; i++) {
        t->palShadow[(r[1] + i) & 0xFF] = ctTitlePal0[(r[1] + i) & 0xFF];
    }
}

static void ctPalBlend(CtTitleIntro *t, const uint8_t *r, int kind)
{
    int lvl = r[7];
    for (int i = 0; i < r[2]; i++) {
        uint16_t c = ctTitlePal0[(r[1] + i) & 0xFF];
        int rd = c & 31, gn = (c >> 5) & 31, bl = (c >> 10) & 31, r2, g2, b2;
        if (kind == 5) {
            r2 = (lvl * rd) >> 8;
            g2 = (lvl * gn) >> 8;
            b2 = (lvl * bl) >> 8;
        } else {
            r2 = (rd + ((lvl * (31 - rd)) >> 8)) & 31;
            g2 = ((gn * 8 + ((lvl * (248 - gn * 8)) >> 8)) & 0xF8) >> 3;
            b2 = 0;
        }
        t->palShadow[(r[1] + i) & 0xFF] = (uint16_t)((b2 << 10) | (g2 << 5) | r2);
    }
}

static void ctJobsRun(CtTitleIntro *t)
{
    for (int j = 0; j < 12; j++) {
        uint8_t *r = t->job[j];
        if (!r[0]) {
            continue;
        }
        r[4]++;
        if (r[4] != r[5]) {
            continue;
        }
        r[4] = 0;
        int lvl = r[7], step = r[3], tgt = r[8], n;
        if (lvl < tgt) {
            n = lvl + step;
            if (n > 0xFF) {
                ctPalRestore(t, r);
                r[0] = 0;
                continue;
            }
            if (n >= tgt) {
                r[0] = 0;
                n = tgt;
            }
        } else {
            n = lvl - step;
            if (n < 0) {
                ctPalRestore(t, r);
                r[0] = 0;
                continue;
            }
            if (n < tgt) {
                r[0] = 0;
                n = tgt;
            }
        }
        r[7] = (uint8_t)n;
        ctPalBlend(t, r, r[0] >> 4);
    }
}

static void ctTaskPendulum(CtTitleIntro *t)
{
    int c, neg;
    t->cell[CT_TI_C66] = (uint16_t)(t->cell[CT_TI_C66] + 7);
    uint16_t v = ctCos(t->cell[CT_TI_C66], &c, &neg);
    uint16_t a = ctMulTo(t, neg ? (uint16_t)-(int)v : v, t->cell[CT_TI_C6C]);
    a >>= 2;
    if (neg) {
        a = (uint16_t)-(int)a;
    }
    t->cell[CT_TI_CFE] = (uint16_t)(a + 0x200);

    uint16_t v2 = ctCos(t->cell[CT_TI_CFE], &c, &neg);
    uint16_t ma = (uint16_t)(ctMulTo(t, v2, t->scr[0].reg[0]) + 1);
    t->cell[CT_TI_C5A] = t->cell[CT_TI_C60] = ma;

    uint16_t v3 = ctSin(t->cell[CT_TI_CFE], &c, &neg);
    uint16_t mb = ctMulTo(t, neg ? (uint16_t)-(int)v3 : v3, t->scr[0].reg[0]);
    if (neg) {
        mb = (uint16_t)-(int)mb;
    }
    t->cell[CT_TI_C5C] = mb;
    t->cell[CT_TI_C5E] = (uint16_t)-(int)mb;

    fws(t, 0, 0);
    fws(t, 6, 0);
    fws(t, 2, 1);
    fws(t, 4, t->scr[0].reg[0]);
    ctDiv(t);
    t->scr[0].reg[2] = (uint16_t)(fw(t, 8) - 0x100);
    t->cell[CT_TI_C6C] = t->cell[CT_TI_C6C] - 1 ? (uint16_t)(t->cell[CT_TI_C6C] - 1) : 1;
}

static void ctTaskWave(CtTitleIntro *t)
{
    t->waveTail[0] = t->wave[0x3F];
    for (int i = 0x3E; i >= 0x20; i--) {
        t->wave[i + 1] = t->wave[i];
    }
    int c, neg;
    uint16_t v = ctSin((uint16_t)(t->cell[CT_TI_C08] << 4), &c, &neg);
    uint16_t a = ctMulTo(t, neg ? (uint16_t)-(int)v : v, t->scr[0].reg[6]);
    if (neg) {
        a = (uint16_t)-(int)a;
    }
    a = (uint16_t)(a - 0x4A);
    t->wave[0x20] = (uint16_t)((a & 0x3FF) | 0x2000);
}

static void ctTaskSpiral(CtTitleIntro *t)
{
    uint16_t a = (uint16_t)(t->cell[CT_TI_C68] - 2);
    if ((int16_t)a < 0x70) {
        t->tm = 0x13;
        t->ts = 0x00;
        t->scr[0].ip = 0x5B51;
        t->cell[CT_TI_C62] = 0x38;
        t->cell[CT_TI_C64] = 0x3A;
        listDel(t->task, 16, T_SPIRAL);
        return;
    }
    t->cell[CT_TI_C68] = a;
    int c, neg;
    uint16_t v = ctCos(a, &c, &neg);
    uint16_t x = ctMulTo(t, neg ? (uint16_t)-(int)v : v, 0xD8);
    if (neg) {
        x = (uint16_t)-(int)x;
    }
    t->cell[CT_TI_C62] = (uint16_t)(x + 0xFFE0 + c);
    v = ctSin(a, &c, &neg);
    uint16_t y = ctMulTo(t, neg ? (uint16_t)-(int)v : v, 0xC3);
    t->cell[CT_TI_C64] = (uint16_t)(y + 0xFFC0 + c);
}

static void ctTaskClock(CtTitleIntro *t)
{
    t->cell[CT_TI_C15] = t->cell[CT_TI_C62];
    t->cell[CT_TI_C17] = t->cell[CT_TI_C64];
    ctDrawPkg(t, 0x603F, 0);
    t->cell[CT_TI_C17] = (uint16_t)(t->cell[CT_TI_C64] + 0x40);
    ctDrawPkg(t, 0x60BC, 0);
}

static void ctTaskHands(CtTitleIntro *t)
{
    t->cell[CT_TI_C17] = 0x64;
    t->cell[CT_TI_C15] = 0x3A;
    ctDrawPkg(t, 0x61B4, 0);
}

static void ctTaskCopyright(CtTitleIntro *t)
{
    t->cell[CT_TI_C15] = 0x90;
    t->cell[CT_TI_C17] = 0xB0;
    t->anchorLo = (uint8_t)((t->cell[CT_TI_C11] & 0x1FF) >> 2);
    ctDrawPkg(t, 0x61D9, 1);
    t->anchorHi = (uint8_t)(((t->cell[CT_TI_C11] - 1) & 0x1FF) >> 2) + 1;
    t->cell[CT_TI_C72]--;
    if (!t->cell[CT_TI_C72]) {
        listDel(t->task, 16, T_COPY);
        return;
    }
    if (t->cell[CT_TI_C72] == 0x3C) {
        listAdd(t->task, 16, T_START);
    }
}

static void ctTaskLetters(CtTitleIntro *t)
{
    t->cell[CT_TI_C17] = 0x52;
    for (int i = 0; i < 5; i++) {
        uint16_t v = (uint16_t)(t->slide[i] + ctTitleSlideSpd[i]);
        if (v >= t->tgt[i]) {
            v = t->tgt[i];
        }
        t->slide[i] = v;
        t->cell[CT_TI_C15] = (uint16_t)((v >> 4) & 0xFF);
        ctDrawPkg(t, ctTitleSlidePkg[i], 0);
    }
}

static void ctTaskSquare(CtTitleIntro *t)
{
    t->squareLo = (uint8_t)((t->cell[CT_TI_C11] & 0x1FF) >> 2);
    t->cell[CT_TI_C17] = 0xD0;
    t->cell[CT_TI_C15] = 0x78;
    ctDrawPkg(t, 0x6186, 0);
    t->cell[CT_TI_C15] = 0xB8;
    ctDrawPkg(t, 0x61A7, 0);
    t->squareHi = (uint8_t)(((t->cell[CT_TI_C11] - 1) & 0x1FF) >> 2) + 1;
}

static void ctTaskDamp(CtTitleIntro *t)
{
    if (t->cell[CT_TI_C08] & 0x1F) {
        return;
    }
    t->scr[0].reg[6]--;
    if (!t->scr[0].reg[6]) {
        listDel(t->task, 16, T_DAMP);
    }
}

static void ctTaskStart(CtTitleIntro *t)
{
    if (t->cell[CT_TI_C6E] || t->cell[CT_TI_C70]) {
        return;
    }
    if (!t->joy) {
        return;
    }
    t->cell[CT_TI_C70] =
        (uint16_t)((t->cell[CT_TI_C70] & 0xFF00) | ((t->cell[CT_TI_C70] + 1) & 0xFF));
    listAdd(t->task, 16, T_EXIT);
    if (!(t->joy & 0x30)) {
        t->exitFlag = 1;
    }
    listDel(t->task, 16, T_START);
}

static void ctSndMail(CtTitleIntro *t, int off, uint8_t v)
{
    if (t->snd.mail) {
        t->snd.mail(t->snd.ctx, off, v);
    }
}

static void ctSndPost(CtTitleIntro *t)
{
    if (t->snd.post) {
        t->snd.post(t->snd.ctx);
    }
}

static void ctTaskExit(CtTitleIntro *t)
{
    ctSndMail(t, 1, 0x40);
    ctSndMail(t, 2, 0x00);
    ctSndMail(t, 0, 0x81);
    ctSndPost(t);
    listSwap(t->task, 16, T_EXIT, T_FADE);
}

static void ctTaskFade(CtTitleIntro *t)
{
    if (--t->briCnt) {
        return;
    }
    t->briCnt = t->briPeriod;
    if (--t->bri) {
        return;
    }
    ctSndMail(t, 0, 0xF0);
    ctSndPost(t);
    t->done = 1;
    listDel(t->task, 16, T_FADE);
}

static void ctScriptCall(CtTitleIntro *t, int pg, uint16_t a)
{
    static const uint8_t hands[9] = {0x40, 0xB0, 0x0B, 0x02, 0x00, 0x01, 0x03, 0x80, 0x00};
    static const uint8_t fade[9] = {0x50, 0xC0, 0x10, 0x04, 0x00, 0x01, 0x00, 0x00, 0xFF};
    if (a == 0x5DA7) {
        t->mode = 2;
        t->scr[pg].reg[2] = 0xFFB9;
    } else if (a == 0x5DE9) {
        memcpy(t->job[0], hands, sizeof hands);
    } else if (a == 0x5DB4) {
        memcpy(t->job[0], fade, sizeof fade);
    }
}

static void ctScriptRun(CtTitleIntro *t, int pg)
{
    for (int guard = 0; guard < 4096; guard++) {
        uint8_t op = ovlScript(t->scr[pg].ip++);
        if (!(op & 0x80)) {
            int r = op & 0x0F, hi = op & 0xF0;
            if (hi & 0x20) {
                uint16_t v = t->scr[pg].reg[(ovlScript(t->scr[pg].ip++) & 0x1E) >> 1];
                t->scr[pg].reg[r] = (hi == 0x20) ? v : (uint16_t)(t->scr[pg].reg[r] + v);
            } else {
                uint16_t v = scr16(t->scr[pg].ip);
                t->scr[pg].ip = (uint16_t)(t->scr[pg].ip + 2);
                t->scr[pg].reg[r] = (hi == 0x00) ? v : (uint16_t)(t->scr[pg].reg[r] + v);
            }
            continue;
        }
        int hi = op & 0xF0, n = op & 0x0F;
        if (hi == 0x80 || hi == 0x90) {
            uint16_t lim = scr16(t->scr[pg].ip), tgt = scr16(t->scr[pg].ip + 2);
            if (pg == 0 && !t->scr[pg].ctr[n] && lim) {
                uint16_t a = tgt, end = (uint16_t)(t->scr[pg].ip - 1);
                int add = 0, ok = 1;
                while (a < end && ok) {
                    uint8_t b = ovlScript(a);
                    if (b & 0x80) {
                        ok = 0;
                    } else if (b & 0x20) {
                        a = (uint16_t)(a + 2);
                    } else {
                        if ((b & 0xF0) == 0x10 && (b & 0x0F) == 1) {
                            add += (int16_t)scr16((uint16_t)(a + 1));
                        } else if ((b & 0x0F) == 1) {
                            ok = 0;
                        }
                        a = (uint16_t)(a + 3);
                    }
                }
                if (ok && add) {
                    t->slideFrom = (int16_t)(t->scr[pg].reg[1] - add);
                    t->slideEnd = (int16_t)(t->scr[pg].reg[1] + add * lim);
                    t->slideOn = 1;
                }
            }
            if (t->scr[pg].ctr[n] && t->scr[pg].ctr[n] >= lim) {
                t->scr[pg].ctr[n] = 0;
                t->scr[pg].ip = (uint16_t)(t->scr[pg].ip + 4);
            } else {
                t->scr[pg].ctr[n]++;
                t->scr[pg].ip = tgt;
            }
            if (hi == 0x90) {
                return;
            }
            continue;
        }
        switch (n) {
        case 0x0:
            ctScriptCall(t, pg, scr16(t->scr[pg].ip));
            t->scr[pg].ip = (uint16_t)(t->scr[pg].ip + 2);
            break;
        case 0x1: {
            uint16_t a = scr16(t->scr[pg].ip);
            uint8_t v = ovlScript((uint16_t)(t->scr[pg].ip + 2));

            /* $6E blocks Start once the idle title starts its own fade into
               the attract demo; the script then adds the exit task itself. */
            if (a == 0x006E) {
                t->cell[CT_TI_C6E] = v;
            }
            t->scr[pg].ip = (uint16_t)(t->scr[pg].ip + 3);
            break;
        }
        case 0x2: {
            uint16_t a = scr16(t->scr[pg].ip), v = scr16((uint16_t)(t->scr[pg].ip + 2));
            if (a == 0x0072) {
                t->cell[CT_TI_C72] = v;
            }
            t->scr[pg].ip = (uint16_t)(t->scr[pg].ip + 4);
            break;
        }
        case 0x3:
            t->scr[pg].ret = (uint16_t)(t->scr[pg].ip + 2);
            t->scr[pg].ip = scr16(t->scr[pg].ip);
            break;
        case 0x4:
            t->scr[pg].ip = t->scr[pg].ret;
            break;
        case 0x5:
            t->scr[pg].ip++;
            break;
        case 0x6:
            t->scr[pg].ip = (uint16_t)(t->scr[pg].ip + 4);
            break;
        case 0x7:
            listDel(t->vbl, 8, scr16(t->scr[pg].ip));
            t->scr[pg].ip = (uint16_t)(t->scr[pg].ip + 2);
            break;
        case 0x8:
            listAdd(t->vbl, 8, scr16(t->scr[pg].ip));
            t->scr[pg].ip = (uint16_t)(t->scr[pg].ip + 2);
            break;
        case 0x9:
            listDel(t->task, 16, scr16(t->scr[pg].ip));
            t->scr[pg].ip = (uint16_t)(t->scr[pg].ip + 2);
            break;
        case 0xA:
            listAdd(t->task, 16, scr16(t->scr[pg].ip));
            t->scr[pg].ip = (uint16_t)(t->scr[pg].ip + 2);
            break;
        case 0xB:
            t->scr[pg].ip = (uint16_t)(t->scr[pg].ip + 2);
            break;
        case 0xC:
            return;
        case 0xD:
            t->scr[pg].ip = scr16(t->scr[pg].ip);
            return;
        case 0xE:
            t->scr[pg].ip = scr16(t->scr[pg].ip);
            break;
        default:
            t->scr[pg].ip--;
            t->done = 1;
            return;
        }
    }
}

void CtTitleIntroReset(CtTitleIntro *t)
{
    if (!t) {
        return;
    }
    uint8_t page = t->page;
    CtTitleSoundSink snd = t->snd;
    memset(t, 0, sizeof *t);
    t->page = page;
    t->snd = snd;
    t->frame = 0;
    memcpy(t->scr[0].reg, ctTitleSeedReg, sizeof t->scr[0].reg);
    memcpy(t->scr[0].ctr, ctTitleSeedCtr, sizeof t->scr[0].ctr);
    t->scr[0].ip = CT_TITLE_SEED_IP;
    t->scr[0].ret = CT_TITLE_SEED_RET;
    memcpy(t->task, ctTitleSeedTask, sizeof t->task);
    memcpy(t->vbl, ctTitleSeedVbl, sizeof t->vbl);
    memcpy(t->cell, ctTitleSeedCell, sizeof t->cell);
    memcpy(t->slide, ctTitleSeedSlide, sizeof t->slide);
    memcpy(t->tgt, ctTitleSeedTgt, sizeof t->tgt);
    memcpy(t->wave, ctTitleSeedWave, sizeof t->wave);
    memcpy(t->oam, ctTitleSeedOam, sizeof t->oam);
    memcpy(t->f, ctTitleSeedScratch, sizeof t->f);
    memcpy(t->palShadow, ctTitleSeedPalShadow, sizeof t->palShadow);
    t->mode = 7;
    t->tm = 0x01;
    t->ts = 0x10;

    t->bg1sc = 0x65;
    t->bg2sc = 0x60;
    t->bg12nba = 0x55;
    t->obsel = 0x02;
    t->cgadsub = 0x21;

    t->addSub = 1;
    t->stage = 2;

    t->sndBusy = CT_TITLE_SEED_SNDBUSY;
    t->sndCur = CT_TITLE_SEED_SNDCUR;
    t->sndReq = CT_TITLE_SEED_SNDREQ;
    t->bri = CT_TITLE_SEED_BRI;
    t->briPeriod = CT_TITLE_SEED_BRIPER;
    t->briCnt = CT_TITLE_SEED_BRICNT;

    for (int i = 0; i < 16; i++) {
        if (t->task[i] == T_COPY && t->cell[CT_TI_C11]) {
            t->anchorLo = 0;
            t->anchorHi = (uint8_t)(((t->cell[CT_TI_C11] - 1) & 0x1FF) >> 2) + 1;
            break;
        }
    }
    t->frame = -1;
}

void CtTitleIntroInput(CtTitleIntro *t, uint16_t joy)
{
    if (t) {
        t->joy = joy;
    }
}

void CtTitleIntroSetSoundSink(CtTitleIntro *t, const CtTitleSoundSink *s)
{
    if (!t) {
        return;
    }
    if (s) {
        t->snd = *s;
    } else {
        memset(&t->snd, 0, sizeof t->snd);
    }
}

void CtTitleIntroSetupSound(CtTitleIntro *t)
{
    if (!t) {
        return;
    }
    t->sndReq = 0x30;
    t->sndCur = 0x30;
    ctSndMail(t, 1, 0x30);
    ctSndMail(t, 0, 0x10);
    ctSndMail(t, 2, 0xFF);
    ctSndMail(t, 3, 0xFF);
    ctSndPost(t);

    if (t->snd.wait) {
        t->snd.wait(t->snd.ctx);
    }
}

int CtTitleIntroTick(CtTitleIntro *t)
{
    if (!t) {
        return 0;
    }

    for (int i = 0; i < 8; i++) {
        switch (t->vbl[i]) {
        case V_CGRAM:
            memcpy(t->l.cgram, t->palShadow, sizeof t->l.cgram);
            break;
        case V_OAM: {
            int hi = 0x200 + ((t->cell[CT_TI_C13] - 0x900) & 0x1F);
            uint8_t b = t->oam[hi];
            for (int k = (t->cell[CT_TI_C11] >> 2) & 3; k != 4; k++) {
                b = (uint8_t)((b >> 2) | 0x40);
            }
            t->oam[hi] = b;
            memcpy(t->l.oam, t->oam, sizeof t->l.oam);
            t->l.anchorLo = t->anchorLo;
            t->l.anchorHi = t->anchorHi;
            t->anchorLo = t->anchorHi = 0;
            t->l.squareLo = t->squareLo;
            t->l.squareHi = t->squareHi;
            t->squareLo = t->squareHi = 0;
            t->cell[CT_TI_C11] = 0;
            t->cell[CT_TI_C13] = 0x900;
            break;
        }
        case V_OAMCLR:
            memset(t->oam, 0xE0, 0x200);
            break;
        case V_M7:
            t->l.m7[0] = (int16_t)t->cell[CT_TI_C5A];
            t->l.m7[1] = (int16_t)t->cell[CT_TI_C5C];
            t->l.m7[2] = (int16_t)t->cell[CT_TI_C5E];
            t->l.m7[3] = (int16_t)t->cell[CT_TI_C60];
            t->l.bg1h = t->scr[0].reg[1];
            t->l.bg1v = t->scr[0].reg[2];
            break;
        case V_OFFS:
            memcpy(t->l.offs, t->wave, sizeof t->l.offs);
            memcpy(t->l.offsTail, t->waveTail, sizeof t->l.offsTail);
            t->l.bg3h = t->cell[CT_TI_C44];
            break;
        default:
            break;
        }
    }

    t->l.bri = t->bri ? t->bri : 0x80;
    t->cell[CT_TI_C08]++;
    uint16_t live[16];
    memcpy(live, t->task, sizeof live);
    for (int i = 0; i < 16; i++) {
        switch (live[i]) {
        case 0:
            break;
        case T_SCRIPT:
            ctScriptRun(t, 0);
            break;
        case T_SCRIPTB:
            ctScriptRun(t, 1);
            break;
        case T_PEND:
            ctTaskPendulum(t);
            break;
        case T_WAVE:
            ctTaskWave(t);
            break;
        case T_COPY:
            ctTaskCopyright(t);
            break;
        case T_CLOCK:
            ctTaskClock(t);
            break;
        case T_SPIRAL:
            ctTaskSpiral(t);
            break;
        case T_LETTERS:
            ctTaskLetters(t);
            break;
        case T_HANDS:
            ctTaskHands(t);
            break;
        case T_SQUARE:
            ctTaskSquare(t);
            break;
        case T_DAMP:
            ctTaskDamp(t);
            break;
        case T_MULSAVE:
            break;
        case T_START:
            ctTaskStart(t);
            break;
        case T_EXIT:
            ctTaskExit(t);
            break;
        case T_FADE:
            ctTaskFade(t);
            break;

        default:
            break;
        }
    }
    ctJobsRun(t);

    t->frame++;
    return !t->done;
}
