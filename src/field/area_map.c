#include "area_map.h"

typedef char
    AreaMapExploredFits[(CT_OPENING_SCENE_COUNT + 1) / 2 <= CT_SAVE_EXPLORED_BYTES ? 1 : -1];

static int area_map_scene_index(const CtOpeningScene *scene)
{
    if (!scene || scene->world_map || scene < ct_opening_scenes ||
        scene >= ct_opening_scenes + CT_OPENING_SCENE_COUNT) {
        return -1;
    }
    return (int)(scene - ct_opening_scenes);
}

static unsigned area_map_half(int position, int origin, int size)
{
    return size > 0 && (position - origin) * 2 >= size;
}

unsigned area_map_quarter(const CtOpeningScene *scene, int x, int y)
{
    return area_map_half(x, scene->x, scene->width) + 2 * area_map_half(y, scene->y, scene->height);
}

unsigned area_map_nearby(const CtOpeningScene *scene, int x, int y)
{
    return 1u << area_map_quarter(scene, x - AREA_MAP_REACH, y - AREA_MAP_REACH) |
           1u << area_map_quarter(scene, x + AREA_MAP_REACH, y - AREA_MAP_REACH) |
           1u << area_map_quarter(scene, x - AREA_MAP_REACH, y + AREA_MAP_REACH) |
           1u << area_map_quarter(scene, x + AREA_MAP_REACH, y + AREA_MAP_REACH);
}

void area_map_explore(uint8_t explored[CT_SAVE_EXPLORED_BYTES], const CtOpeningScene *scene, int x,
                      int y)
{
    int index = area_map_scene_index(scene);
    if (index < 0) {
        return;
    }
    explored[index >> 1] |= (uint8_t)(area_map_nearby(scene, x, y) << ((index & 1) * 4));
}

unsigned area_map_seen(const uint8_t explored[CT_SAVE_EXPLORED_BYTES], const CtOpeningScene *scene)
{
    int index = area_map_scene_index(scene);
    if (index < 0) {
        return AREA_MAP_QUARTERS_ALL;
    }
    return (explored[index >> 1] >> ((index & 1) * 4)) & AREA_MAP_QUARTERS_ALL;
}
