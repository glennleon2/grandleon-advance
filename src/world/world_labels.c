#include "world_labels.h"

int world_label_x(int player_x, int camera_x, unsigned text_width)
{
    return player_x - camera_x - (int)(text_width / 2);
}

int world_label_y(int player_y, int camera_y)
{
    return player_y - camera_y + CT_WORLD_NAME_DY;
}

unsigned world_date_tick(uint8_t *idle, int moved)
{
    if (moved) {
        *idle = 0;
        return 0;
    }
    if (*idle >= CT_WORLD_DATE_IDLE) {
        return 1;
    }
    ++*idle;
    return 0;
}

static const char year_1999[] = "1999 A.D.";

const char *world_date_text(unsigned era, unsigned story, unsigned reveal_flags)
{
    static const char *const years[] = {"1000 A.D.",  "600 A.D.",   "2300 A.D.",  "65000000 B.C.",
                                        "12000 B.C.", "12000 B.C.", "12000 B.C.", year_1999};
    if ((era == 1 && !(reveal_flags & 1)) || (era == 2 && story < 0x36)) {
        return "?";
    }
    return era < 8 ? years[era] : "";
}

const char *world_era_name(unsigned era)
{
    return ct_era_names[era < 6 ? era : 5];
}

const char *world_scene_era_name(unsigned scene)
{
    enum { WORLD_1999 = 503 };

    unsigned era = scene < 512 ? ct_scene_era_indices[scene] : 0;
    /* The ROM's table has no name for an era it never saves in (DIV-013). */
    if (scene == WORLD_1999) {
        return year_1999;
    }
    return ct_save_era_names[era < 8 ? era : 0];
}

const char *world_chapter_name(unsigned story)
{
    unsigned i = 26;
    while (i) {
        --i;
        if (story >= ct_chapter_thresholds[i]) {
            return ct_chapter_names[i];
        }
    }
    return ct_chapter_names[0];
}

const char *world_entrance_name(unsigned scene, int x, int y)
{
    unsigned i;
    for (i = 0; i < ct_world_entrance_label_count; i++) {
        const CtWorldEntranceLabel *e = ct_world_entrance_labels + i;
        if (e->scene == scene && x >= e->x && x < e->x + 16 && y >= e->y && y < e->y + 16) {
            return ct_location_names[e->name];
        }
    }
    return "";
}
