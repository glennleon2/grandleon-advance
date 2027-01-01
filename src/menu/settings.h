#ifndef CTA_SETTINGS_H
#define CTA_SETTINGS_H
#include <stdint.h>
#include "story_state.h"

/* The Config options, stored where the original keeps them ($2990-$2992 of
   the persistent system block, so every save file carries its own):
   $2990 bits 0-2 battle speed, 3 mono, 4 auto-run, 5 menu cursor memory, 6 Active,
   7 Skill/Item Info;
   $2991 bits 0-2 window colour, 3-5 battle message speed, 6 battle cursor
   memory, 7 tech/item cursor memory. Text speed is a GBA addition (the SNES
   always types one character a frame) in $2992 bits 4-5, which the original
   leaves clear. Battle Gauge is the original's $2992 bits 0-1 (Off 0,
   layouts 1/2); the DS panels have one layout, so the menu offers On (1, the
   New Game value; 2 also reads as On) and Off (0, the gauge hidden). Dialogue
   portraits are a GBA addition too, in $2992 bit 6, set when they are off. Bit 7
   marks a block this menu has written. Bit 2 disables the pseudo-3D boss stages. It
   is clear in older saves, keeping those stages enabled by default. The original
   Control Pad option is not offered. Bit 3 selects SNES dialogue, item, enemy and tech names when set. */
enum { CT_SCRIPT_BIT = 3 };

enum CtSetting {
    CT_SETTING_BATTLE_MODE,
    CT_SETTING_BATTLE_SPEED,
    CT_SETTING_MESSAGE_SPEED,
    CT_SETTING_BATTLE_GAUGE,
    CT_SETTING_TEXT_SPEED,
    CT_SETTING_PORTRAITS,
    CT_SETTING_SCRIPT,
    CT_SETTING_SOUND,
    CT_SETTING_WINDOW_COLOR,
    CT_SETTING_BATTLE_CURSOR,
    CT_SETTING_SKILL_CURSOR,
    CT_SETTING_MENU_CURSOR,
    CT_SETTING_SKILL_INFO,
    CT_SETTING_BOSSES_3D,
    CT_SETTING_AUTO_RUN,
    CT_SETTING_COUNT
};

/* Whether key bosses use their perspective stages; zero-filled older saves enable them. */
static inline int settings_bosses_3d(const uint8_t *system)
{
    enum { BOSSES_3D_DISABLED = 4 };

    return !(system[SAVED_GAUGE_OPTIONS] & BOSSES_3D_DISABLED);
}

/* Text speed values: characters typed per frame, or the whole page. */
enum CtTextSpeed { CT_TEXT_SLOW, CT_TEXT_NORMAL, CT_TEXT_FAST, CT_TEXT_INSTANT };

typedef struct CtSettingsMenu {
    uint8_t cursor;
} CtSettingsMenu;

/* Number of values an option takes; its current value (0-based, in the
   order the menu lists them) and setting it. */
unsigned settings_choices(unsigned id);
unsigned settings_get(const uint8_t *system, unsigned id);
void settings_set(uint8_t *system, unsigned id, unsigned value);
/* Up/Down choose an option, Left/Right change it (wrapping). Returns
   nonzero when B closes the screen. */
int settings_input(CtSettingsMenu *menu, uint8_t *system, uint16_t pressed);
/* The New Game configuration the original sets ($2990 $C4 or $84 for
   Wait, $2991 $A0, $2992 $01). */
void settings_new_game(uint8_t *system, int active);
/* Give a file from before the port kept $2991/$2992 their New Game values. */
void settings_loaded(uint8_t *system);
#endif
