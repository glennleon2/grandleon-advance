/* The attract demo plays one song from its first room to its last. The original spends 14
   seconds of it on black screens while rooms, captions and battles load; loading takes the
   GBA a few refreshes, and the demo would end that much before its song. Each part of the
   demo waits here, on the black screen before it, for the original's place in the song.
   A fight waits on its still field, as the original does while it loads.
   See "Keeping to the song" in docs/attract-demo.md. */
#include "attract_cues.h"

typedef struct {
    uint16_t scene;   /* the room entered, or the room that calls the caption or sequence */
    uint16_t refresh; /* since the demo began */
    uint8_t kind;
} AttractCue;

static const AttractCue cues[] = {
    {501, 74, ATTRACT_CUE_ROOM},
    {366, 321, ATTRACT_CUE_ROOM},
    {366, 593, ATTRACT_CUE_CAPTION},
    {28, 732, ATTRACT_CUE_ROOM},
    {27, 1100, ATTRACT_CUE_ROOM},
    {173, 1404, ATTRACT_CUE_ROOM},
    {173, 1733, ATTRACT_CUE_FIGHT},
    {173, 2083, ATTRACT_CUE_FIGHT_CLOSE},
    {173, 2286, ATTRACT_CUE_CAPTION},
    {274, 2422, ATTRACT_CUE_ROOM},
    {219, 2725, ATTRACT_CUE_ROOM},
    {503, 2911, ATTRACT_CUE_ROOM},
    {433, 3307, ATTRACT_CUE_CAPTION},
    {165, 3441, ATTRACT_CUE_ROOM},
    {125, 4248, ATTRACT_CUE_ROOM},
    {125, 4469, ATTRACT_CUE_FIGHT},
    {125, 5071, ATTRACT_CUE_FIGHT_CLOSE},
    {433, 5275, ATTRACT_CUE_CAPTION},
    {230, 5416, ATTRACT_CUE_ROOM},
    {498, 5773, ATTRACT_CUE_ROOM},
    {433, 6016, ATTRACT_CUE_SEQUENCE},
    {433, 6523, ATTRACT_CUE_CAPTION},
    {107, 6680, ATTRACT_CUE_SEQUENCE},
    {135, 7038, ATTRACT_CUE_ROOM},
    {135, 7281, ATTRACT_CUE_FIGHT},
    {135, 7788, ATTRACT_CUE_FIGHT_CLOSE},
    {499, 7951, ATTRACT_CUE_ROOM},
    {432, 8236, ATTRACT_CUE_ROOM},
    {496, 8559, ATTRACT_CUE_ROOM},
};

enum { CUE_COUNT = sizeof(cues) / sizeof(cues[0]) };

static uint32_t demo_began;
static uint8_t next_cue;

void attract_cues_begin(uint32_t refresh)
{
    demo_began = refresh;
    next_cue = 0;
}

int attract_cue_waits(AttractCueKind kind, uint16_t scene, uint32_t refresh)
{
    const AttractCue *cue = cues + next_cue;

    if (next_cue == CUE_COUNT || cue->kind != kind || cue->scene != scene) {
        return 0;
    }
    if (refresh - demo_began < cue->refresh) {
        return 1;
    }
    next_cue++;
    return 0;
}
