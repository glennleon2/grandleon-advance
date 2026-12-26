#include "camera_pan.h"

/* Pixels covered while slowing from `speed` to rest, after the last step at
   `speed`: every lower speed for `hold` frames. */
static int brake_length(int speed, int hold)
{
    return hold * speed * (speed - 1) / 2;
}

void camera_pan_reset(CtCameraPan *p, int x, int y)
{
    p->axis[0].at = p->axis[0].target = (int16_t)x;
    p->axis[1].at = p->axis[1].target = (int16_t)y;
    for (unsigned i = 0; i < 2; i++) {
        p->axis[i].speed = 0;
        p->axis[i].held = 0;
        p->axis[i].limit = CT_PAN_SPEED;
    }
}

void camera_pan_place(CtCameraPan *p, int x, int y)
{
    p->axis[0].at = (int16_t)x;
    p->axis[1].at = (int16_t)y;
}

/* The speed that crosses `distance` soonest: one more pays off only while it
   saves more frames than the extra speeding up and slowing down cost. */
static int quickest_limit(int distance, int hold)
{
    int limit = 1;

    while (limit < CT_PAN_SPEED && distance > hold * limit * (limit + 1)) {
        limit++;
    }
    return limit;
}

/* The lowest top speed that still crosses `distance` in `frames`. */
static int gentlest_limit(int distance, int hold, int frames)
{
    int limit = 1;

    while (limit < CT_PAN_SPEED && distance + hold * limit * (limit - 1) > frames * limit) {
        limit++;
    }
    return limit;
}

void camera_pan_retarget(CtCameraPan *p, int x, int y, int frames)
{
    int dx = x - p->axis[0].at, dy = y - p->axis[1].at;
    int longest;

    p->axis[0].target = (int16_t)x;
    p->axis[1].target = (int16_t)y;
    if (dx < 0) {
        dx = -dx;
    }
    if (dy < 0) {
        dy = -dy;
    }
    longest = dx > dy ? dx : dy;
    if (!longest) {
        return;
    }
    if (!frames) {
        int limit = quickest_limit(longest, CT_PAN_HOLD);
        frames = (longest + limit - 1) / limit + CT_PAN_HOLD * (limit - 1);
    }
    p->axis[0].limit = (uint8_t)gentlest_limit(dx, CT_PAN_HOLD, frames);
    p->axis[1].limit = (uint8_t)gentlest_limit(dy, CT_PAN_HOLD, frames);
}

static void axis_step(CtPanAxis *a, int hold)
{
    int left = a->target - a->at, speed = a->speed, sign = left < 0 ? -1 : 1;
    int next;

    if (!left && !speed) {
        return;
    }
    left *= sign;
    speed *= sign;
    if (a->held < 255) {
        a->held++;
    }
    if (speed < 0 || !left) {
        /* Moving away from a new target: stop before turning round. */
        next = speed < 0 ? speed + 1 : speed - 1;
    } else if (!speed) {
        next = 1;
    } else if (speed > 1 && left < speed + brake_length(speed, hold)) {
        next = speed - 1;
    } else if (speed > a->limit) {
        next = a->held >= hold ? speed - 1 : speed;
    } else if (speed < a->limit && a->held >= hold &&
               left >= hold * (speed + 1) + brake_length(speed + 1, hold)) {
        next = speed + 1;
    } else {
        next = speed;
    }
    if (next > left && next > 0 && left) {
        next = left;
    }
    if (next != speed) {
        a->held = 0;
    }
    a->at = (int16_t)(a->at + next * sign);
    a->speed = (int8_t)(a->at == a->target ? 0 : next * sign);
}

void camera_pan_step(CtCameraPan *p, int hold)
{
    axis_step(&p->axis[0], hold);
    axis_step(&p->axis[1], hold);
}

int camera_pan_settled(const CtCameraPan *p)
{
    return p->axis[0].at == p->axis[0].target && p->axis[1].at == p->axis[1].target &&
           !p->axis[0].speed && !p->axis[1].speed;
}

int camera_pan_fit(int at, int lo, int hi, int size)
{
    if (hi - lo > size) {
        return lo;
    }
    if (lo < at) {
        return lo;
    }
    if (hi > at + size) {
        return hi - size;
    }
    return at;
}
