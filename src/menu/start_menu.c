#include "start_menu.h"
#include "game.h"
#include "menu_sound.h"

void start_menu_begin(CtStartMenu *m, unsigned valid_mask, unsigned plus_mask)
{
    unsigned i;
    m->valid_mask = (uint8_t)(valid_mask & 7);
    m->plus_mask = (uint8_t)(plus_mask & valid_mask & 7);
    m->cursor = 0;
    m->top_plus = 0;
    m->plus_select = 0;
    for (i = 0; i < 3; i++) {
        if (valid_mask & (1u << i)) {
            m->cursor = (uint8_t)(i + 1);
            break;
        }
    }
}

static unsigned start_menu_press(CtStartMenu *m, uint16_t pressed)
{
    static const uint8_t top_cursors[] = {CT_START_CURSOR_NEW, CT_START_CURSOR_PLUS,
                                          CT_START_CURSOR_ARENA, CT_START_CURSOR_EXTRAS};

    enum { TOP_COUNT = sizeof(top_cursors) / sizeof(top_cursors[0]) };

    if (m->plus_select) {
        /* C2/E67A..E6DC: NG+ opens a second occupied-file selection.
           New Game is disabled there; B returns to the top NG+ button. */
        unsigned slot = m->cursor > 0 && m->cursor < 4 ? m->cursor - 1 : 0, i;
        unsigned mask = m->plus_select == CT_START_PICK_PLUS ? m->plus_mask : m->valid_mask;
        if (pressed & GAME_KEY_B) {
            m->cursor = top_cursors[m->top_plus];
            m->plus_select = CT_START_PICK_NONE;
            return CT_START_NONE;
        }
        if (!(pressed & (GAME_KEY_RIGHT | GAME_KEY_LEFT)) &&
            (pressed & (GAME_KEY_UP | GAME_KEY_DOWN))) {
            unsigned step = pressed & GAME_KEY_DOWN ? 1 : 2;
            for (i = 0; i < 3; i++) {
                slot = (slot + step) % 3;
                if (mask & (1u << slot)) {
                    break;
                }
            }
            m->cursor = (uint8_t)(slot + 1);
        }
        if ((pressed & (GAME_KEY_A | GAME_KEY_START)) && (mask & (1u << slot))) {
            static const uint8_t actions[] = {CT_START_NONE, CT_START_NEW_GAME_PLUS,
                                              CT_START_EXTRAS, CT_START_ARENA};
            return actions[m->plus_select];
        }
        return CT_START_NONE;
    }
    /* Navigation precedes confirmation, then validate that exact choice.
       Simultaneous directions/confirm must never bypass a disabled slot. */
    unsigned row = m->cursor >= 4 ? 0 : m->cursor, i;
    if (m->cursor >= CT_START_CURSOR_PLUS) {
        for (i = 1; i < TOP_COUNT; ++i) {
            if (m->cursor == top_cursors[i]) {
                m->top_plus = (uint8_t)i;
                break;
            }
        }
    }
    /* C2:E9E5 gives Right, Left, Down, Up that priority. C2:E743
       settles past empty files; the visible empty bars cannot take focus.
       C2:E75D toggles the two top buttons horizontally after completion. */
    if (pressed & (GAME_KEY_RIGHT | GAME_KEY_LEFT)) {
        if (!row && m->valid_mask) {
            unsigned top = m->top_plus;
            do {
                top = (top + ((pressed & GAME_KEY_RIGHT) ? 1 : TOP_COUNT - 1)) % TOP_COUNT;
            } while (top_cursors[top] == CT_START_CURSOR_PLUS && !m->plus_mask);
            m->top_plus = (uint8_t)top;
            m->cursor = top_cursors[top];
        }
    } else if (pressed & (GAME_KEY_UP | GAME_KEY_DOWN)) {
        unsigned step = pressed & GAME_KEY_DOWN ? 1 : 3;
        for (i = 0; i < 4; i++) {
            row = (row + step) & 3;
            if (!row || (m->valid_mask & (1u << (row - 1)))) {
                break;
            }
        }
        m->cursor = row ? (uint8_t)row : top_cursors[m->top_plus];
    }
    if (pressed & GAME_KEY_B) {
        return CT_START_TITLE;
    }
    if (pressed & (GAME_KEY_A | GAME_KEY_START)) {
        if (!m->cursor) {
            return CT_START_NEW_GAME;
        }
        if (m->cursor == CT_START_CURSOR_EXTRAS || m->cursor == CT_START_CURSOR_ARENA) {
            if (m->valid_mask) {
                m->plus_select =
                    m->cursor == CT_START_CURSOR_ARENA ? CT_START_PICK_ARENA : CT_START_PICK_EXTRAS;
                for (i = 0; i < 3; ++i) {
                    if (m->valid_mask & (1u << i)) {
                        m->cursor = (uint8_t)(i + 1);
                        break;
                    }
                }
            }
            return CT_START_NONE;
        }
        if (m->cursor == 4) {
            if (m->plus_mask) {
                m->plus_select = 1;
                for (i = 0; i < 3; i++) {
                    if (m->plus_mask & (1u << i)) {
                        m->cursor = (uint8_t)(i + 1);
                        break;
                    }
                }
            }
            return CT_START_NONE;
        }
        if (m->valid_mask & (1u << (m->cursor - 1))) {
            return CT_START_CONTINUE;
        }
    }
    return CT_START_NONE;
}

unsigned start_menu_input(CtStartMenu *m, uint16_t pressed)
{
    uint8_t cursor = m->cursor, picking = m->plus_select;
    unsigned action;

    menu_sound_begin();
    action = start_menu_press(m, pressed);
    menu_sound_end(action != CT_START_NONE || cursor != m->cursor || picking != m->plus_select);
    return action;
}

unsigned start_menu_slot(const CtStartMenu *m)
{
    unsigned i;
    if (m->cursor > 0 && m->cursor < 4) {
        return m->cursor - 1;
    }
    for (i = 0; i < 3; i++) {
        if (m->plus_mask & (1u << i)) {
            return i;
        }
    }
    return 0;
}

void save_menu_begin(CtSaveMenu *m, unsigned valid_mask, unsigned slot)
{
    m->valid_mask = (uint8_t)(valid_mask & 7);
    m->cursor = (uint8_t)(slot < 3 ? slot : 0);
    m->confirm = 0;
    m->completion = 0;
    m->result = 0;
}

void completion_menu_begin(CtSaveMenu *m, unsigned valid_mask, unsigned slot)
{
    save_menu_begin(m, valid_mask, slot);
    m->completion = 1;
}

unsigned save_menu_prompt(const CtSaveMenu *m)
{
    if (!m->completion) {
        return m->confirm ? CT_SAVE_PROMPT_OVERWRITE : CT_SAVE_PROMPT_LIST;
    }
    if (m->confirm) {
        return CT_COMPLETION_CONFIRM;
    }
    return m->result ? m->result : CT_COMPLETION_LIST;
}

static unsigned save_menu_press(CtSaveMenu *m, uint16_t pressed)
{
    if (pressed) {
        m->result = 0;
    }
    if (pressed & GAME_KEY_UP) {
        m->cursor = (uint8_t)((m->cursor + 2) % 3);
        m->confirm = 0;
    }
    if (pressed & GAME_KEY_DOWN) {
        m->cursor = (uint8_t)((m->cursor + 1) % 3);
        m->confirm = 0;
    }
    if (pressed & (GAME_KEY_B | GAME_KEY_START)) {
        if (m->confirm) {
            m->confirm = 0;
            return CT_SAVE_MENU_NONE;
        }
        return CT_SAVE_MENU_EXIT;
    }
    if (pressed & GAME_KEY_A) {
        int occupied = (m->valid_mask & (1u << m->cursor)) != 0;

        if (m->completion && !occupied) {
            menu_sound_refused();
            return CT_SAVE_MENU_NONE;
        }
        if (m->confirm || !occupied) {
            m->confirm = 0;
            return CT_SAVE_MENU_WRITE;
        }
        m->confirm = 1;
    }
    return CT_SAVE_MENU_NONE;
}

/* Writing the file is answered by its own sound, once it is known to have worked. */
unsigned save_menu_input(CtSaveMenu *m, uint16_t pressed)
{
    uint8_t cursor = m->cursor, confirm = m->confirm;
    unsigned action;

    menu_sound_begin();
    action = save_menu_press(m, pressed);
    menu_sound_end(action != CT_SAVE_MENU_WRITE &&
                   (action != CT_SAVE_MENU_NONE || cursor != m->cursor || confirm != m->confirm));
    return action;
}
