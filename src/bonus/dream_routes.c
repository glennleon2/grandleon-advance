#include "dream_routes.h"
#include "dream_progress.h"

const CtDreamPortal *dream_world_portal(unsigned era, unsigned flags, unsigned x, unsigned y)
{
    enum { ENTRANCE_CELL_PIXELS = 16 };

    for (unsigned index = 0; index < ct_dream_portal_count; index++) {
        const CtDreamPortal *portal = ct_dream_portals + index;
        if (portal->era == era && (flags & portal->mask) &&
            portal->tile_x == x / ENTRANCE_CELL_PIXELS &&
            portal->tile_y == y / ENTRANCE_CELL_PIXELS) {
            return portal;
        }
    }
    return 0;
}

const CtDreamRouteProgram *dream_route_program(unsigned scene)
{
    unsigned lo = 0, hi = ct_dream_route_program_count;
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        if (ct_dream_route_programs[mid].scene < scene) {
            lo = mid + 1;
        } else {
            hi = mid;
        }
    }
    return lo < ct_dream_route_program_count && ct_dream_route_programs[lo].scene == scene
               ? ct_dream_route_programs + lo
               : 0;
}

const EventProgram *dream_event_program(unsigned scene)
{
    const CtDreamRouteProgram *r = dream_route_program(scene);
    return r ? ct_dream_event_programs + (r - ct_dream_route_programs) : 0;
}
