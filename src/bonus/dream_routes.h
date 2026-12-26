#ifndef CTA_DREAM_ROUTES_H
#define CTA_DREAM_ROUTES_H
#include <stdint.h>
#include "event_vm.h"
#include "field_animation.h"

typedef struct CtDreamPortal {
    uint16_t scene;
    uint8_t era, tile_x, tile_y, mask, arrival_x, arrival_y, facing;
} CtDreamPortal;

extern const CtDreamPortal ct_dream_portals[];
extern const unsigned ct_dream_portal_count;
/* Find an armed DS portal at an overworld pixel position. */
const CtDreamPortal *dream_world_portal(unsigned era, unsigned flags, unsigned x, unsigned y);

/* Source file offsets include the DS actor-count byte. They deliberately do
   not masquerade as original EventProgram pointers with a different bias. */
typedef struct CtDreamRouteProgram {
    uint16_t scene, script, map, program_size;
    uint8_t actor_count;
    const uint16_t *functions;
    /* Only the six-byte display header is needed by the native map. */
    const uint8_t *program, *map_data;
    const uint8_t *scene_header;
    const uint16_t *palette;
    /* The six palette animation records of scene header byte 6: their $0520
       state on entry and their DS colours. */
    const uint8_t *palette_seed;
    const EventMapPaletteSequence *palette_sequences;
    /* The tile animation program of scene header bytes 10-11. */
    const CtTileDmaProgram *tile_program;
} CtDreamRouteProgram;

extern const CtDreamRouteProgram ct_dream_route_programs[];
extern const unsigned ct_dream_route_program_count;
const CtDreamRouteProgram *dream_route_program(unsigned scene);
const EventProgram *dream_event_program(unsigned scene);
extern const EventProgram ct_dream_event_programs[];

enum {
    CT_END_OF_TIME_SCENE = 464,
    CT_DREAM_GASPAR_OBJECT = 28,
    CT_DREAM_BUCKET_OBJECT = 9,
    CT_DREAM_END_OF_TIME_PC = 0x8000,
    CT_DREAM_WARNING_PC = 0x13AE,
    /* Added lines follow the source warning, one entry per closed rift. */
    CT_DREAM_RUMOUR_PC = 0x1432,
    CT_DREAM_RUMOUR_BYTES = 11,
    CT_DREAM_BUCKET_CHOICE_PC = 0x0CFF,
    CT_DREAM_BUCKET_BRANCH_PC = 0x0D03,
    CT_DREAM_BUCKET_TUNNEL_ENTRY_PC = 0x0D18,
    CT_DREAM_BUCKET_TUNNEL_BRANCH_PC = 0x0D1E,
    CT_DREAM_BUCKET_TUNNEL_DEST_PC = 0x0D23,
    CT_DREAM_BUCKET_RETURN_PC = 0x0D80,
    CT_END_OF_TIME_LAVOS_BRANCH_PC = 0x07A0,
    CT_END_OF_TIME_MESSAGE_BANK = 16,
};

extern const uint8_t ct_dream_gaspar_script[], ct_dream_bucket_script[];
extern const unsigned ct_dream_gaspar_script_size, ct_dream_bucket_script_size;
#endif
