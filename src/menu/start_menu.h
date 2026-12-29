#ifndef CTA_START_MENU_H
#define CTA_START_MENU_H
#include <stdint.h>

typedef struct CtStartMenu {
    uint8_t cursor, valid_mask, plus_mask, top_plus, plus_select;
} CtStartMenu;

typedef struct CtSaveMenu {
    uint8_t cursor, valid_mask, confirm;
    uint8_t completion; /* records an ending in a file instead of saving the game */
    uint8_t result;     /* CtCompletionPrompt of the last file recorded, or 0 */
} CtSaveMenu;

enum CtStartAction {
    CT_START_NONE,
    CT_START_NEW_GAME,
    CT_START_CONTINUE,
    CT_START_TITLE,
    CT_START_NEW_GAME_PLUS,
    CT_START_EXTRAS,
    CT_START_ARENA
};

enum CtStartCursor {
    CT_START_CURSOR_NEW,
    CT_START_CURSOR_FIRST_FILE,
    CT_START_CURSOR_PLUS = 4,
    CT_START_CURSOR_EXTRAS,
    CT_START_CURSOR_ARENA
};

enum CtStartPicker {
    CT_START_PICK_NONE,
    CT_START_PICK_PLUS,
    CT_START_PICK_EXTRAS,
    CT_START_PICK_ARENA
};

/* What the save page's heading asks: WorldState.name_prompt while it is open. */
enum CtCompletionPrompt {
    CT_SAVE_PROMPT_LIST,
    CT_SAVE_PROMPT_OVERWRITE,
    CT_COMPLETION_LIST,
    CT_COMPLETION_CONFIRM,
    CT_COMPLETION_SAVED,
    CT_COMPLETION_FAILED
};

enum CtSaveMenuAction { CT_SAVE_MENU_NONE, CT_SAVE_MENU_WRITE, CT_SAVE_MENU_EXIT };

void start_menu_begin(CtStartMenu *menu, unsigned valid_mask, unsigned plus_mask);
unsigned start_menu_input(CtStartMenu *menu, uint16_t pressed);
unsigned start_menu_slot(const CtStartMenu *menu);
void save_menu_begin(CtSaveMenu *menu, unsigned valid_mask, unsigned slot);
unsigned save_menu_input(CtSaveMenu *menu, uint16_t pressed);
/* The save page as "Save completion data": only a file in valid_mask can be chosen. */
void completion_menu_begin(CtSaveMenu *menu, unsigned valid_mask, unsigned slot);
/* The CtCompletionPrompt that the page shows. */
unsigned save_menu_prompt(const CtSaveMenu *menu);
#endif
