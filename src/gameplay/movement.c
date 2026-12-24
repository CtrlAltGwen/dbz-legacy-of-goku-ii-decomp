#include <stdint.h>

typedef struct {
    int32_t x, y;
} Point;
typedef struct {
    int32_t left, top, right, bottom;
} Rect;

// 08004B5C. A bit to 1 allows the passage on the 8 pixels box.
unsigned tiles_clear(const Rect *r, const uint32_t *mask) {
    if (r->left < 0 || r->top < 0 || r->right > 2048 || r->bottom > 2048)
        return 0;
    for (int y = r->top >> 3; y < (r->bottom + 7) >> 3; ++y)
        for (int x = r->left >> 3; x < (r->right + 7) >> 3; ++x)
            if (!(mask[8 * y + (x >> 5)] & (1u << (x & 31))))
                return 0;
    return 1;
}

// 08005156
unsigned can_stand(const uint8_t *world, const Point *p, const uint8_t *size) {
    Rect bounds = {p->x, p->y, p->x + size[0], p->y + size[1]};
    return tiles_clear(&bounds, *(const uint32_t *const *)(world + 108));
}

// 0801519E
void actor_bounds(Rect *r, const uint8_t *actor) {
    const Point *p = (const Point *)(actor + 0x158);
    r->left = p->x >> 8;
    r->top = p->y >> 8;
    r->right = r->left + actor[0x154];
    r->bottom = r->top + actor[0x155];
}

// 08011E3C. Try displacement and then correct perpendicular axis.
void try_move(uint8_t *actor, const Point *target, unsigned axes) {
    const uint8_t *world = (const uint8_t *)0x03000f30;
    const uint8_t *size = actor + 0x154;
    Point *pos = (Point *)(actor + 0x158);
    Point pixel = {target->x >> 8, target->y >> 8};
    if (can_stand(world, &pixel, size)) {
        *pos = *target;
        return;
    }
    int32_t x = target->x;
    if ((axes & 1) && ((pixel.x & 7) < 2 || (pixel.x & 7) > 5)) {
        Point snap = {(pixel.x + 4) & ~7, pixel.y};
        if (can_stand(world, &snap, size)) {
            x = snap.x * 256;
            pixel.x = snap.x;
            *pos = (Point){x, target->y};
        }
    }
    if ((axes & 2) && ((pixel.y & 7) < 2 || (pixel.y & 7) > 5)) {
        Point snap = {pixel.x, (pixel.y + 4) & ~7};
        if (can_stand(world, &snap, size))
            *pos = (Point){x, snap.y * 256};
    }
}

// 08003760. Scenarized travel, with exact destination at the last step.
typedef struct {
    uint32_t header, dx, dy;
    int16_t end_x, end_y;
    uint16_t remaining;
} Motion;

unsigned scripted_step(Motion *m, uint8_t *actor) {
    Point *pos = (Point *)(actor + 0x158);
    pos->x = (uint32_t)pos->x + m->dx;
    pos->y = (uint32_t)pos->y + m->dy;
    if (--m->remaining)
        return 0;
    *pos = (Point){m->end_x * 256, m->end_y * 256};
    return 1;
}

// 08012148. Both axes are treated separately. Vertical displacement takes up the
// position obtained after the horizontal attempt.
void walk_input(uint32_t unused, uint8_t *actor) {
    (void)unused;
    volatile uint16_t *keys = (volatile uint16_t *)0x030022ae;
    const uint8_t *facing = (const uint8_t *)0x0802c938;
    const Point *pos = (const Point *)(actor + 0x158);
    const int32_t *speed = (const int32_t *)(actor + 0x188);
    unsigned held = keys[0];
    if (held & 0xf0) {
        unsigned direction = 0;
        if (held & 0x30) {
            int left = held & 0x20;
            Point next = {pos->x + (left ? -*speed : *speed), pos->y};
            try_move(actor, &next, 2);
            direction = left ? 1 : 2;
        }
        held = keys[0];
        if (held & 0xc0) {
            int up = held & 0x40;
            Point next = {pos->x, pos->y + (up ? -*speed : *speed)};
            try_move(actor, &next, 1);
            direction += up ? 3 : 6;
        }
        actor[16] = facing[4 * direction + actor[16]];
    } else {
        uintptr_t table = *(uintptr_t *)actor;
        typedef void (*Idle)(uint8_t *, unsigned);
        ((Idle)(table + *(uintptr_t *)(table + 40)))(actor, 0);
    }
    typedef void (*Action)(uint8_t *);
    unsigned pressed = keys[1];
    if (pressed & 1)
        ((Action)0x08011f01)(actor);
    else if (pressed & 2)
        ((Action)0x08011ff3)(actor);
}
