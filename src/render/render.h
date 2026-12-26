#ifndef CTA_RENDER_H
#define CTA_RENDER_H
#include "world.h"
#include "extras.h"
void render_init(void);
/* Memory for the audio reserve in a fight: free from one battle script to the next. */
struct AudioReservePage *render_battle_audio_pages(void);
void render_frame(WorldState *world);
/* True when the next frame is the Magus stage's. Callable with any IWRAM bank
   loaded; otherwise render_frame draws the frame from the field bank. */
int render_stage_frame_ready(const WorldState *world);
/* The stage's frame. PLATFORM_BANK_STAGE must be loaded first. */
void stage_render_frame(WorldState *world);
/* Another native sequence has replaced VRAM/OAM; rebuild on next field. */
void render_invalidate(void);
/* Map source BG bits to the resident field layers, including composites. */
unsigned render_field_plane_mask(unsigned source_planes);
/* Let go of the battle effects' cache in attract_scratch(). */
void render_battle_scratch_release(void);
/* Source BG `plane` of the loaded room as one 32x32 screen map, from a cell of the room. */
void render_field_plane_map(unsigned plane, int column, int row, uint16_t map[32 * 32]);
/* Cached bitmap contents; render_frame presents it when world.menu is 11. */
void render_extras(const CtExtrasState *extras);
/* Independent bitmap overlay; does not mutate the frozen WorldState. */
void render_developer_menu(unsigned cursor, unsigned last, unsigned error);
void render_developer_leave(void);
/* Boot attract playback and field menus never own this scratch concurrently. */
void *render_storage_scratch(void);
#endif
