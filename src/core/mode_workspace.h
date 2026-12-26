#ifndef CTA_MODE_WORKSPACE_H
#define CTA_MODE_WORKSPACE_H
/* EWRAM shared by the title screen and battles, which never run at the same
   time. A battle only runs during field play, and every entry to the title
   passes title_start() (src/core/main.c), which resets the title machine and has
   CtTitleRenderBegin() rebuild the title renderer's caches. Battle entry
   (battle_hud_load in src/render/render.c) restarts the HUD background build and
   drops the dissolve cache. No interrupt or DMA reads either side after its
   mode ends: the title's palette and OAM copies are queued for the next
   VBlank only. */
#include "title_intro.h"
#include <stdint.h>

enum {
    CT_TITLE_LOGO_COLUMNS = 64, /* TRIGGER: 8-pixel source columns */
    CT_TITLE_LOGO_ROWS = 30,    /* the logo occupies BG1 lines 0..29 */
    CT_BATTLE_HUD_BACKGROUND_WORDS = 2048,
    CT_BATTLE_MENU_PANEL_TILES = 36, /* one 72x32 panel as 4bpp tiles */
    CT_BATTLE_DISSOLVE_TILES = 110,
};

/* The title machine and the title renderer's working copies. */
typedef struct CtTitleWorkspace {
    CtTitleIntro intro;
    uint16_t palette[512];
    uint16_t oam[512];
    uint16_t staged_oam[512];
    uint16_t last_cgram[256];
    uint8_t oam_seen[0x220];
    uint8_t advance_pixels[16][112];
} CtTitleWorkspace;

/* The battle HUD's prepared background, the menu form of a panel, and the
   dissolving enemy's tiles. */
typedef struct CtBattleWorkspace {
    uint32_t hud_background[CT_BATTLE_HUD_BACKGROUND_WORDS];
    uint32_t hud_menu_panel[CT_BATTLE_MENU_PANEL_TILES * 8];
    uint32_t dissolve_tiles[CT_BATTLE_DISSOLVE_TILES * 8];
} CtBattleWorkspace;

typedef union CtModeWorkspace {
    CtTitleWorkspace title;
    CtBattleWorkspace battle;
} __attribute__((aligned(4))) CtModeWorkspace;

/* Defined in src/core/main.c, which owns the boot phases that keep the modes apart. */
extern CtModeWorkspace g_mode_workspace;

#endif
