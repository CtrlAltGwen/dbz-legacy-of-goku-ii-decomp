#include "combat.h"
#include <stddef.h>

typedef struct {
    int32_t left, top, right, bottom;
} Rect;
typedef struct {
    int8_t x, y;
    uint8_t width, height;
    uint32_t attributes, tiles;
} Frame;
typedef struct {
    uintptr_t table;
    int32_t depth;
    uint8_t priority, unused[3];
    uint16_t tile, size;
    const Frame *uploaded;
    uint8_t direction, side, padding[2];
    const Frame *frame;
    Actor *owner;
    Point position;
    Rect box;
    Point screen, velocity;
    int32_t age, impact;
    const Frame *animation;
} Shot;
typedef struct {
    uint32_t side;
    Rect box;
    Hit hit;
    Shot *sender;
} Event;

_Static_assert(sizeof(Shot) == 84 && offsetof(Shot, impact) == 76, "ALFP projectile");
_Static_assert(offsetof(Event, sender) == 48, "ALFP event");

#define MANAGER 0x030013b0u
#define VIEW ((const Rect *)0x03000f3c)
#define IMPACT ((const Frame *)0x08308e14)

static void sound(unsigned first, unsigned count) {
    unsigned id = first + ((unsigned (*)(unsigned))0x080218cd)(count);
    typedef void (*Play)(uintptr_t, uintptr_t, unsigned, unsigned);
    ((Play)0x0802014d)(0x030026bc + 0x5c4, 0x084b8658 + id * 12, 64, 0);
}

// 0801AEA0. The anchor is signed. The display sort uses the lower edge.
void shot_bounds(Shot *s) {
    const Frame *f = s->frame;
    int x = (s->position.x >> 8) - f->x;
    int y = (s->position.y >> 8) - f->y;
    s->box = (Rect){x, y, x + f->width, y + f->height};
    s->depth = s->box.bottom;
}

// 0801AECE. Only the edge in the direction of firing leads to the removal.
unsigned shot_in_view(const Shot *s) {
    switch (s->direction) {
    case 0:
        return s->box.top < VIEW->bottom;
    case 1:
        return s->box.bottom > VIEW->top;
    case 2:
        return s->box.right > VIEW->left;
    case 3:
        return s->box.left < VIEW->right;
    default:
        return 0;
    }
}

static unsigned overlaps(const Rect *a, const Rect *b) {
    return a->left < b->right && b->left < a->right && a->top < b->bottom && b->top < a->bottom;
}

// 0801AF3A. The drawing requires overlap on both axes.
unsigned shot_project(Shot *s) {
    if (!overlaps(&s->box, VIEW))
        return 0;
    s->screen = (Point){s->box.left - VIEW->left, s->box.top - VIEW->top};
    return 1;
}

// 0801AE6C. Without owner, the direction and camp remain intact.
Shot *shot_init(Shot *s, unsigned size, Actor *owner) {
    s->table = 0x08023ecc;
    s->size = size;
    uintptr_t pool = *(const uintptr_t *)0x0802da04;
    s->tile = ((unsigned (*)(uintptr_t, unsigned))0x0801dfbd)(pool, size);
    s->table = 0x080253e8;
    s->uploaded = 0;
    s->owner = owner;
    if (owner) {
        s->direction = owner[16];
        s->side = owner[0x16c];
    }
    return s;
}

// 08017FB8
Shot *ki_create(Shot *s, const Point *origin, Actor *owner) {
    if (!s)
        s = ((Shot * (*)(unsigned))0x0801f53d)(sizeof(*s));
    if (!s)
        return 0;
    shot_init(s, 256, owner);
    s->table = 0x08025168;
    s->position = (Point){origin->x * 256, origin->y * 256};
    s->age = s->impact = 0;
    s->frame = s->animation = (const Frame *)0x08308d54 + 4 * s->direction;
    s->velocity = ((const Point *)0x0802d830)[s->direction];
    s->priority = 40;
    shot_bounds(s);
    sound(13, 2);
    return s;
}

// 08018044
void ki_impact(Shot *s) {
    s->impact = 16;
    s->frame = IMPACT;
}

// 0801B014. Type 10 moves the shot forward without questioning the actors.
unsigned shot_receive(Shot *s, unsigned type, void *data) {
    switch (type) {
    case 9:
        s->uploaded = 0;
        break;
    case 10:
        ((void (*)(Shot *, unsigned))method(s, 40))(s, 0);
        break;
    case 15:
        if (s->owner == data)
            s->owner = 0;
        break;
    }
    return 0;
}

// 08018142. Request 2 may indicate contact without destroying the shot.
unsigned ki_receive(Shot *s, unsigned type, Event *e) {
    if (type != 0 && type != 2)
        return shot_receive(s, type, e);
    if (s->impact || (!type && e->sender == s) || e->hit.attack[0] != 1 ||
        !overlaps(&s->box, &e->box))
        return 0;
    if (type == 2 && e->hit.attack[1] != 14)
        return 1;
    ki_impact(s);
    return type == 0;
}

static void remove_shot(Shot *s) { ((void (*)(uintptr_t, Shot *))0x0801e0db)(MANAGER, s); }

// 0801804E. An impact animation freezes the projectile for sixteen calls.
void ki_tick(Shot *s, unsigned interact) {
    if (s->impact) {
        if (!--s->impact)
            remove_shot(s);
        return;
    }
    s->position.x += s->velocity.x;
    s->position.y += s->velocity.y;
    int index = ++s->age >> 3;
    if (index > 3)
        index = 2 + (index & 1);
    s->frame = s->animation + index;
    shot_bounds(s);
    if (!shot_in_view(s)) {
        remove_shot(s);
        return;
    }
    typedef unsigned (*Clear)(const Rect *, const uint32_t *);
    const uint32_t *mask = *(const uint32_t **)0x03000fa0;
    if (!((Clear)0x08004b5d)(&s->box, mask)) {
        ki_impact(s);
        return;
    }
    if (!interact || !s->owner)
        return;
    Event e;
    e.side = s->side;
    e.box = s->box;
    e.hit.direction = s->direction;
    e.hit.scale = 1024;
    e.hit.attack = (const uint8_t *)0x08028f30;
    e.hit.source = s->owner;
    e.sender = s;
    typedef unsigned (*Respond)(uintptr_t, unsigned, Event *);
    if (((Respond)0x0801e61b)(MANAGER, 0, &e)) {
        sound(34, 3);
        ki_impact(s);
    }
}

// 080181E0
void ki_spawn(const Point *origin, Actor *owner) {
    if (((int (*)(uintptr_t))0x0801e581)(MANAGER) >= 256) {
        Shot *s = ki_create(0, origin, owner);
        ((void (*)(uintptr_t, Shot *))0x0801e0c9)(MANAGER, s);
    }
}

// The first flow is made by start_2 before input.
void ki_enter(uint8_t *state, Actor *actor) {
    ((void (*)(uint8_t *, Actor *))0x08011c0d)(state, actor);
    state[4] = 0;
    *(uint16_t *)(actor + 18) = 8;
}

void ki_input(uint8_t *state) {
    if (*(volatile uint16_t *)0x030022b0 & 2)
        state[4] = 1;
}

void ki_fire(uint8_t *state, Actor *actor) {
    uint16_t *timer = (uint16_t *)(actor + 18);
    uint16_t *pose = (uint16_t *)(actor + 20);
    uint8_t slot = *(volatile uint8_t *)0x030010ac;
    if (++*timer >= 32) {
        int16_t *ki = (int16_t *)(0x030010bcu + 28u * slot);
        if (!state[4] || *ki <= 2) {
            ((void (*)(Actor *, unsigned))method(actor, 40))(actor, 0);
            return;
        }
        state[4] = 0;
        *ki -= 2;
        *pose = 3 - *pose;
        *timer = 16;
    } else if (*timer == 16) {
        *pose = 1;
    }
    if ((*timer & 15) == 0) {
        Point origin;
        ((void (*)(Point *, Actor *))0x0801528b)(&origin, actor);
        if (!slot && actor[16] >= 2)
            origin.y += 2;
        ki_spawn(&origin, actor);
    }
}
