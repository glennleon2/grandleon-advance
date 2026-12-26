#ifndef CTA_LAVOS_CORE_H
#define CTA_LAVOS_CORE_H
#include <stdint.h>

#include "battle_program.h"

/* The last fight's vortex (scene 479, $2A21 bit 0): its colours darken with the core's HP
   (D1/EA4B), the enemy techs 7B-7F lay a picture of an era over it (D1/ECF3), and the core's
   defeat runs effect 84 on both (CD/0DB1). The state here is the original's $CDC7-$CE13; the
   colours are the room's own pages in EventVm.system, where its palette records turn them.
   src/render/render_lavos_stage.inc shows the pictures. */
enum { CT_LAVOS_CORE_FX_DEFEAT = 0x84 };

typedef struct CtLavosCore {
    uint8_t on;            /* a fight with $2A21 bit 0 */
    uint8_t clock;         /* $7C */
    uint8_t level;         /* $CE0C: 8 the room's own green, 1 near black, 0 the defeat's */
    uint8_t blend_left;    /* $CE0D while $CE0A is set */
    uint8_t turn;          /* $CDC9: how far the room's record has turned the colours */
    uint8_t defeated;      /* $CE0E bit 7 and $CE13 = 3 */
    uint8_t era;           /* 1 + the picture the front layer shows, 0 none */
    uint8_t second_vortex; /* the front layer shows the vortex again (op 80 17 to 80 18) */
    uint8_t wave_clock;    /* $CDC7 */
    uint8_t white;         /* op 80 1A has whitened the room for good */
} CtLavosCore;

/* The fight's start (D1/F23E): the colours as the room's record has them now. */
void lavos_core_begin(CtLavosCore *core, const uint8_t *system);
/* A frame of the fight, after its palette records and effect program: the vortex's turn and
   colours, and what the program asked of the room. `effects` is whether a program or one of
   its colour records runs. */
void lavos_core_tick(CtLavosCore *core, uint8_t *system, CtBattleProgram *program, int effects,
                     unsigned hp, unsigned max_hp);
/* Whether the vortex has taken the defeat's colours (CD/0DD8). */
int lavos_core_settled(const CtLavosCore *core);

/* The front layer's wave, in pixels both across and down, at the wave table's entry `line`
   of its 32 (CE/E18E). */
enum { CT_LAVOS_WAVE_LINES = 32 };

int lavos_core_wave(const CtLavosCore *core, unsigned line);

#endif
