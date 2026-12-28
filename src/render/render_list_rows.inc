/* Part of render.c: a list's rows, redrawn in menu_cache a few a frame.
   All the rows of a list take several frames to draw. A list that moves draws
   only the rows that change, LIST_ROWS_PER_FRAME at a time, and the screen keeps
   its picture until the last of them, so no frame is late while it scrolls. */
enum { LIST_ROWS_PER_FRAME = 2 };

typedef struct ListRows {
    const CtPortWindow *window; /* The panel behind the rows. */
    int left, right;            /* What a row may draw on, in whole words. */
    int y, pitch;
    void (*draw)(const WorldState *w, unsigned row, int y); /* Row `row` of the rows shown. */
} ListRows;

/* Bit n: row n shown still has its old text in menu_cache. */
static uint16_t list_stale;

static void list_rows_all_stale(unsigned rows)
{
    list_stale = (uint16_t)((1u << rows) - 1);
}

/* What row `row` clears: its own pitch, with the accent above the first row and
   the descenders' shadow below the last where the pitch is less. */
static ArtWindowBounds list_row_band(const ListRows *list, unsigned row)
{
    enum { TEXT_ROWS = CT_UI_FONT_BELOW + 1 };

    int top = list->y + (int)row * list->pitch;
    int last = !(list_stale >> (row + 1));
    int bottom = top + (last && list->pitch < TEXT_ROWS ? TEXT_ROWS : list->pitch);

    return (ArtWindowBounds){(unsigned)list->left, (unsigned)(row ? top : top - CT_UI_FONT_ABOVE),
                             (unsigned)list->right, (unsigned)bottom};
}

/* Redraw the next stale rows. Returns 1 on the first call that finds none: the
   caller draws what follows the rows, and the picture can be shown. */
static int list_rows_step(const ListRows *list, const WorldState *w)
{
    unsigned drawn = 0;

    for (unsigned row = 0; list_stale >> row; ++row) {
        int y = list->y + (int)row * list->pitch;

        if (!(list_stale & (1u << row))) {
            continue;
        }
        if (drawn++ == LIST_ROWS_PER_FRAME) {
            break;
        }
        port_window_region(list->window, list_row_band(list, row), 0);
        list->draw(w, row, y);
        list_stale &= (uint16_t)~(1u << row);
    }
    bitmap_unfinished = drawn != 0;
    return !drawn;
}
