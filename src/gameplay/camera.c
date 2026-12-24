// ALFP 0 — follow-up of the actor, programmed displacement and shaking.
#include "map_display.h"

#pragma GCC optimize("no-ipa-ra")
#define VIEW ((Display *)0x03000f30)
#define MOTION (*(void **)0x03001214)
#define MOVE CALL(int (*)(Display *, const Point *), 0x080050d9)
#define SHIFT CALL(void (*)(Display *, const Point *), 0x0800513b)
#define DIVIDE CALL(int (*)(int, int), 0x080223e1) // divider, dividend

typedef struct {
    uintptr_t methods;
    const Actor *actor;
} Follow;

typedef struct {
    uintptr_t methods;
    Point step;
    int done, remaining;
} Pan;

typedef struct {
    uintptr_t methods;
    uint8_t strength, period, countdown, pad;
    void *previous;
    int remaining;
    Point offset;
} Shake;

// 0800848C. The actor's center is aimed (120, 84) in the window.
void camera_follow(const Follow *f) {
    Rect box;
    CALL(Box, ACTOR_BOUNDS)(&box, f->actor);
    int x = ((box.left + box.right) / 2 - 120) * 1024;
    int y = ((box.top + box.bottom) / 2 - 84) * 1024;
    Point next = {VIEW->x + (((x - VIEW->x) * 3) >> 6), VIEW->y + (((y - VIEW->y) * 9) >> 7)};
    MOVE(VIEW, &next);
}

// 080084FC. The distance from the largest axis determines the number of steps. Even a zero
// or exactly divisible journey is given an additional step.
void camera_start_pan(Pan *p, const Point *target, int speed) {
    p->done = 0;
    int dx = target->x * 1024 - VIEW->x, dy = target->y * 1024 - VIEW->y;
    int ax = dx < 0 ? -dx : dx, ay = dy < 0 ? -dy : dy;
    p->remaining = (DIVIDE(speed, ax > ay ? ax : ay) >> 10) + 1;
    int divisor = p->remaining * 1024;
    p->step.x = DIVIDE(divisor, dx * 1024);
    p->step.y = DIVIDE(divisor, dy * 1024);
}

// 0800858C
void camera_tick_pan(Pan *p) {
    if (p->done)
        return;
    Point next = {VIEW->x + p->step.x, VIEW->y + p->step.y};
    MOVE(VIEW, &next);
    if (!--p->remaining)
        p->done = 1;
}

// 080085D4
Shake *camera_start_shake(Shake *s, int length, unsigned strength) {
    s->remaining = length;
    s->strength = (uint8_t)strength;
    s->previous = MOTION;
    s->period = (100 - s->strength) / 16 + 1;
    s->countdown = 1;
    MOTION = s;
    return s;
}

static int shake_axis(uint8_t strength) {
    uint32_t sample = CALL(uint32_t(*)(void), 0x080218ad)();
    return ((sample - 0x8000u) * strength) >> 19;
}

// 080085FA. The underlying movement continues during the shaking.
void camera_tick_shake(Shake *s) {
    void *previous = s->previous;
    CALL(Void1, method(previous, 0))(previous);
    if (!--s->remaining) {
        MOTION = s->previous;
        Point zero = {0, 0};
        SHIFT(VIEW, &zero);
        return;
    }
    if (!--s->countdown) {
        s->countdown = s->period;
        s->offset.x = shake_axis(s->strength);
        s->offset.y = shake_axis(s->strength);
    }
    SHIFT(VIEW, &s->offset);
}
