#ifndef CTA_CAMERA_PAN_H
#define CTA_CAMERA_PAN_H
#include <stdint.h>

/* A camera move in whole pixels a frame. The screen can only show whole
   pixels, so a fractional speed reaches it as an uneven beat (1 2 1 2 2 1).
   Here each speed is held for several frames and the next differs by one, so
   the steps rise to the top speed and fall again without alternating. Every
   pan that does not belong to an event script goes through this: battle
   framing, E7 seeks, and the glide between two field framings. */
typedef struct CtPanAxis {
    int16_t at, target; /* pixels */
    int8_t speed;       /* pixels a frame, signed */
    uint8_t held;       /* frames at this speed */
    uint8_t limit;      /* top speed for the present target */
} CtPanAxis;

typedef struct CtCameraPan {
    CtPanAxis axis[2]; /* x, y */
} CtCameraPan;

enum {
    CT_PAN_SPEED = 6, /* the top speed of any pan */
    CT_PAN_HOLD = 4,  /* frames at each speed on the way up and down */
    CT_PAN_HASTE = 2  /* the same when something is out of view meanwhile */
};

/* Stand still at x,y. */
void camera_pan_reset(CtCameraPan *p, int x, int y);
/* Move the position to x,y and keep the speed. */
void camera_pan_place(CtCameraPan *p, int x, int y);
/* Aim at x,y. Each axis takes the lowest top speed that arrives within
   `frames`, or, given 0, as soon as the longer axis can. */
void camera_pan_retarget(CtCameraPan *p, int x, int y, int frames);
/* One frame, changing speed at most once in `hold` frames unless it turns. */
void camera_pan_step(CtCameraPan *p, int hold);
int camera_pan_settled(const CtCameraPan *p);
/* The smallest move of `at` that shows [lo,hi) in a view of `size` pixels:
   none while it fits, the low edge kept when it cannot fit. */
int camera_pan_fit(int at, int lo, int hi, int size);
#endif
