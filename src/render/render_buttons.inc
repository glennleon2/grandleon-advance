/* Part of render.c: the DS button pictures beside the actions they perform.
   A page lays its buttons out while it draws its cached picture, labels
   included. The page overlay draws the pictures. A round one hovers over a
   shadow, level with its label on average; a wide one is no taller than its
   label and stays level with it. Both sit down, dark, while held. */
enum {
    /* Free in the menu palette, between the window ramp and the portraits. */
    BUTTON_PAGE_PALETTE = 112,
    /* The file pages' panels end at entry 160 and their faces start at 177.
       Entry 239 stays clear for the dimmed rows' shadow (FILE_DIM_SHADOW). */
    BUTTON_FILE_PALETTE = 160,
    /* Between the map pictures' colours and their windows'. */
    BUTTON_MAP_PALETTE = 184,
    BUTTON_LIMIT = 6,
    BUTTON_NONE = CT_BUTTON_COUNT,
    /* The visible widths of the pictures, and the space before a label. */
    BUTTON_ICON_ADVANCE = 17,
    BUTTON_WIDE_ADVANCE = 26,
    BUTTON_GAP = 8,
    BUTTON_LABEL_Y = 4,
    BUTTON_WIDE_Y = 4,
    BUTTON_STEP_FRAMES = 12,
    BUTTON_STEPS = 4,
    BUTTON_PRESS_FRAMES = 8
};

/* Where buttons rest in a page's title bar and in its footer. */
enum { FIELD_TITLE_BUTTON_Y = 4, FIELD_FOOTER_BUTTON_Y = 140 };

/* A picture with its action, or an action alone after BUTTON_NONE. A null
   label puts the next picture right beside this one. */
typedef struct ButtonLabel {
    uint8_t button;
    const char *label;
} ButtonLabel;

typedef struct PlacedButton {
    uint8_t button, x, y;
} PlacedButton;

static struct {
    PlacedButton placed[BUTTON_LIMIT];
    uint8_t count, palette;
} buttons;

static unsigned button_clock;
static uint8_t button_pressed[CT_BUTTON_COUNT];

/* Start a page's buttons with their colours. */
static void buttons_begin(unsigned base)
{
    buttons.count = 0;
    buttons.palette = (uint8_t)base;
    platform_copy16(ct_menu_icon_palette + 1, palette + base + 1, CT_MENU_ICON_COLOURS - 1);
    palette_dirty = 1;
}

/* Once a frame. A short tap still shows for BUTTON_PRESS_FRAMES. */
static void buttons_tick(uint16_t keys)
{
    static const uint16_t masks[CT_BUTTON_COUNT] = {
        GAME_KEY_A, GAME_KEY_B, GAME_KEY_L, GAME_KEY_R, GAME_KEY_START, GAME_KEY_SELECT,
    };
    ++button_clock;
    for (unsigned button = 0; button < CT_BUTTON_COUNT; ++button) {
        if (keys & masks[button]) {
            button_pressed[button] = BUTTON_PRESS_FRAMES;
        } else if (button_pressed[button]) {
            --button_pressed[button];
        }
    }
}

/* A value that changes whenever a page's buttons look different. */
static unsigned buttons_phase(void)
{
    unsigned phase = button_clock / BUTTON_STEP_FRAMES % BUTTON_STEPS;
    if (!buttons.count) {
        return 0;
    }
    for (unsigned button = 0; button < CT_BUTTON_COUNT; ++button) {
        phase = phase * 2 + (button_pressed[button] != 0);
    }
    return phase;
}

/* How far a button's picture is above its row: a pixel either way as a round
   one hovers, none for a wide one, and a pixel below while held. */
static int button_lift(unsigned button)
{
    static const int8_t lift[BUTTON_STEPS] = {-1, 0, 1, 0};
    if (button_pressed[button]) {
        return -1;
    }
    return button >= CT_BUTTON_ICONS ? 0 : lift[button_clock / BUTTON_STEP_FRAMES % BUTTON_STEPS];
}

/* A button's picture alone, dark while pressed, with its top at row y. */
static void button_picture(unsigned button, int x, int y, unsigned base)
{
    unsigned pressed = button_pressed[button] != 0;

    if (button >= CT_BUTTON_ICONS) {
        art_blit(ct_wide_buttons[(button - CT_BUTTON_ICONS) * 2 + pressed], CT_WIDE_BUTTON_W,
                 CT_WIDE_BUTTON_H, x, y, base, 0);
    } else {
        art_blit(ct_button_icons[button * 2 + pressed], CT_MENU_ICON_SIZE, CT_MENU_ICON_SIZE, x, y,
                 base, 0);
    }
}

/* A round button hovering about (x, y). A picture stays on the screen, so on its
   first row it only moves down. A wide button has no shadow and moves only when held. */
static void button_draw(unsigned button, int x, int y, unsigned base)
{
    enum {
        SHADOW_INSET = 3,
        SHADOW_WIDTH = 10,
        SHADOW_DROP = 15
    };

    int top = y - button_lift(button);

    if (button >= CT_BUTTON_ICONS) {
        button_picture(button, x, top, base);
        return;
    }
    if (top < 0) {
        top = 0;
    }
    for (int column = 0; column < SHADOW_WIDTH; ++column) {
        pixel(x + SHADOW_INSET + column, y + SHADOW_DROP, SHADOW);
    }
    button_picture(button, x, top, base);
}

/* The page's buttons, on the shown page. */
static void buttons_overlay(const WorldState *w)
{
    (void)w;
    for (unsigned i = 0; i < buttons.count; ++i) {
        const PlacedButton *at = buttons.placed + i;
        button_draw(at->button, at->x, at->y, buttons.palette);
    }
}

/* Take the buttons off a shown page: the cached picture's words under each,
   from the row a raised picture starts on to its shadow's. */
static void buttons_lift_off(uint8_t *page)
{
    enum { ABOVE = 1, ROWS = 18 };

    for (unsigned i = 0; i < buttons.count; ++i) {
        const PlacedButton *at = buttons.placed + i;
        int left = at->x & ~3;
        int right =
            (at->x + (at->button >= CT_BUTTON_ICONS ? CT_WIDE_BUTTON_W : CT_MENU_ICON_SIZE) + 3) &
            ~3;
        int top = at->y >= ABOVE ? at->y - ABOVE : 0;
        for (int y = top; y < top + ROWS && y < 160; ++y) {
            unsigned at_row = (unsigned)(y * 240 + left);
            platform_copy32((const uint8_t *)menu_cache + at_row, page + at_row,
                            (unsigned)(right - left) / 4);
        }
    }
}

static int button_label_width(const ButtonLabel *item)
{
    int width = item->button == BUTTON_NONE       ? 0
                : item->button >= CT_BUTTON_ICONS ? BUTTON_WIDE_ADVANCE
                                                  : BUTTON_ICON_ADVANCE;
    return width + (item->label ? (int)strlen(item->label) * CT_UI_FONT_ADVANCE + BUTTON_GAP : 0);
}

/* Place a button whose picture hovers about row y, and draw its label. Returns
   the column after both. */
static int button_place(int x, int y, const ButtonLabel *item, uint8_t ink)
{
    int right = x + button_label_width(item);
    if (item->button != BUTTON_NONE) {
        int wide = item->button >= CT_BUTTON_ICONS;
        if (buttons.count < BUTTON_LIMIT) {
            buttons.placed[buttons.count++] =
                (PlacedButton){item->button, (uint8_t)x, (uint8_t)(y + (wide ? BUTTON_WIDE_Y : 0))};
        }
        x += wide ? BUTTON_WIDE_ADVANCE : BUTTON_ICON_ADVANCE;
    }
    if (item->label) {
        art_text_colours(x, y + BUTTON_LABEL_Y, item->label, ink, SHADOW);
    }
    return right;
}

static void buttons_row(int x, int y, const ButtonLabel *items, unsigned count)
{
    for (unsigned i = 0; i < count; ++i) {
        x = button_place(x, y, items + i, INK);
    }
}

/* A row of buttons centred on the screen. */
static void buttons_centred(int y, const ButtonLabel *items, unsigned count)
{
    int width = -BUTTON_GAP;
    for (unsigned i = 0; i < count; ++i) {
        width += button_label_width(items + i);
    }
    buttons_row((WINDOW_BITMAP_WIDTH - width) / 2, y, items, count);
}

#define BUTTON_COUNT_OF(items) (sizeof(items) / sizeof *(items))
