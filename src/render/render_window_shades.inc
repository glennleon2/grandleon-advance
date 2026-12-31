/* Part of render.c (the dialogue windows' shades): included there, never compiled alone.

   The box and the small answers window have more colours than their two palettes, and
   window_shades.c writes them while the screen is drawn. Their colours follow the frame's
   fade here, as the palettes do. */

/* VCount retains the displayed page until the next presentation latch. */
static uint16_t shade_faded[CT_WINDOW_SHADE_PAGES][CT_WINDOW_SHADES_SHOWN][CT_WINDOW_SHADE_COLOURS];

/* The curves that flush_palette gave the window's palettes, or 0 for the colours as they are. */
static const uint8_t *window_shades_curves(void)
{
    enum { FIRST = 256 + WINDOW_PALETTE * 16 };

    if (faded_level == 15 && !(faded_flash & 31) && !fx_palette_active) {
        return 0;
    }
    for (unsigned span = 0; span < fx_plan_count; ++span) {
        if (fx_plan_end[span] > FIRST) {
            const uint8_t *curves = fx_plan_tab[span];
            return curves && !curves[FX_CURVE_BYTES] ? curves : 0;
        }
    }
    return 0;
}

/* After flush_palette: the frame's windows in its brightness and flash. */
static void window_shades_fade(void)
{
    unsigned count;
    WindowShades *shades = window_shades_published(&count);
    const uint8_t *curves = count ? window_shades_curves() : 0;
    unsigned page = window_shades_pending_page();

    for (unsigned i = 0; curves && i < count; ++i) {
        palette_map_span(shade_faded[page][i], shades[i].plan->colours, CT_WINDOW_SHADE_COLOURS,
                         (const uint8_t (*)[32])curves);
        shades[i].colours = shade_faded[page][i];
    }
}
