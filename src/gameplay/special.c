#include "combat.h"
#include <stddef.h>

typedef struct {
    int32_t left, top, right, bottom;
} Rect;
typedef struct {
    uintptr_t table;
    int32_t depth;
    uint8_t priority, unused[3];
    uint16_t tile;
    uint16_t tile_bytes;
    uintptr_t uploaded;
    uint8_t direction, side, reserved[2];
    uintptr_t frame;
    Actor *owner;
    Point position;
    Rect box;
    Point screen;
    union {
        uint8_t phase;
        int32_t age;
    };
    union {
        int32_t counter;
        uintptr_t animation50;
    };
    union {
        Point velocity;
        struct {
            int32_t active, timer;
            uintptr_t animation;
            Point velocity;
        } charge;
        struct {
            Point velocity;
            int32_t height, rise, scale;
        } arc;
    } data;
} Special;

typedef struct {
    uintptr_t table;
    Special *shot;
} State;
typedef struct {
    Point offset;
    unsigned priority;
} Anchor;
_Static_assert(offsetof(Special, data) == 72 && sizeof(Special) == 92, "ALFP");
#define MANAGER 0x030013b0u

// 08017524 and 08017890. The short variant stops after the vector at +72.
static Special *create(Special *s, const Point *origin, unsigned priority, Actor *owner,
                       unsigned charged) {
    if (!s)
        s = ((Special * (*)(unsigned))0x0801f53d)(charged ? 92 : 80);
    if (!s)
        return 0;
    ((Special * (*)(Special *, unsigned, Actor *))0x0801ae6d)(s, 1024, owner);
    s->table = charged ? 0x0802466c : 0x0802552c;
    s->position = (Point){origin->x * 256, origin->y * 256};
    s->priority = priority;
    s->frame = charged ? 0x08303d44 : 0x08306f68;
    s->phase = 0;
    s->counter = charged ? 32 : 0;
    if (charged) {
        s->data.charge.active = 1;
        s->data.charge.timer = 0;
    }
    ((void (*)(Special *))0x0801aea1)(s);
    return s;
}

Special *create_46(Special *s, const Point *p, unsigned priority, Actor *a) {
    return create(s, p, priority, a, 1);
}

Special *create_47(Special *s, const Point *p, unsigned priority, Actor *a) {
    return create(s, p, priority, a, 0);
}

// 080129E0 and 08012ADC
static void enter(State *state, Actor *actor, unsigned charged) {
    ((void (*)(State *, Actor *))0x08011c0d)(state, actor);
    const Anchor *anchor = (const Anchor *)0x0802cb84 + (charged ? 0 : 4) + actor[16];
    Point p;
    ((void (*)(Point *, Actor *))0x0801517f)(&p, actor);
    p.x += anchor->offset.x;
    p.y += anchor->offset.y;
    state->shot = create(0, &p, anchor->priority, actor, charged);
    ((void (*)(uintptr_t, Special *))0x0801e0c9)(MANAGER, state->shot);
}

void enter_46(State *s, Actor *a) { enter(s, a, 1); }
void enter_47(State *s, Actor *a) { enter(s, a, 0); }

// 08012A2A and 08012B28. After launch, the manager keeps the projectile.
void special_exit(State *state) {
    if (state->shot)
        ((void (*)(uintptr_t, Special *))0x0801e0db)(MANAGER, state->shot);
}

// 0801783C and 08017A2C
void launch_46(Special *s, unsigned direction) {
    Point v = ((const Point *)0x0802d794)[direction];
    s->phase = 1;
    s->data.charge.animation = 0x08305d68 + direction * 48;
    s->data.charge.velocity = v;
    s->position.x += v.x * 8;
    s->position.y += v.y * 8;
}

void launch_47(Special *s, unsigned direction) {
    Point v = ((const Point *)0x0802d7c0)[direction];
    s->phase = 1;
    s->data.velocity = v;
    s->position.x += v.x * 4;
    s->position.y += v.y * 4;
}

static unsigned draw(unsigned n) { return ((unsigned (*)(unsigned))0x080218cd)(n); }

static void sound(unsigned first, unsigned count) {
    unsigned id = first + draw(count);
    typedef void (*Play)(uintptr_t, uintptr_t, unsigned, unsigned);
    ((Play)0x0802014d)(0x03002c80, 0x084b8658 + id * 12, 64, 0);
}

// 08012A40 and 08012B3E
static void update(State *state, Actor *actor, unsigned charged) {
    uint16_t *timer = (uint16_t *)(actor + 18);
    if (*timer) {
        if (++*timer >= 32)
            ((void (*)(Actor *, unsigned))method(actor, 40))(actor, 0);
        return;
    }
    if (*(volatile uint16_t *)0x030022b2 & 2) {
        *timer = 1;
        *(uint16_t *)(actor + 20) = 1;
        if (charged)
            launch_46(state->shot, actor[16]);
        else
            launch_47(state->shot, actor[16]);
        state->shot = 0;
        sound(13, 2);
    } else if (charged && !(*(volatile uint32_t *)0x03000e20 & 3)) {
        unsigned slot = *(volatile uint8_t *)0x030010ac;
        int16_t *ki = (int16_t *)(0x030010bcu + 28 * slot);
        *ki = *ki > 0 ? *ki - 1 : 0;
        if (!*ki)
            state->shot->data.charge.active = 0;
    }
}

void update_46(State *s, Actor *a) { update(s, a, 1); }
void update_47(State *s, Actor *a) { update(s, a, 0); }

typedef struct {
    uint32_t side;
    Rect box;
    Hit hit;
    Special *sender;
} Event;
typedef struct {
    uintptr_t table;
    int delay;
    Point position;
} Effect;
typedef struct {
    unsigned count;
    Effect *items[];
} Queue;
_Static_assert(offsetof(Event, sender) == 48, "ALFP event");

static void bounds(Special *s) { ((void (*)(Special *))0x0801aea1)(s); }

static void remove_special(Special *s) { ((void (*)(uintptr_t, Special *))0x0801e0db)(MANAGER, s); }

static void enqueue(uintptr_t table, Point position, int delay) {
    Queue *queue = (Queue *)(MANAGER + 0x610);
    Effect *effect = ((Effect * (*)(unsigned))0x0801f53d)(sizeof(Effect));
    if (effect)
        *effect = (Effect){table, delay, position};
    queue->items[queue->count++] = effect;
}

static void flash_at(Point *center, uintptr_t animation) {
    typedef void *(*Create)(void *, Point *, uintptr_t, unsigned, unsigned, unsigned, unsigned);
    void *flash = ((Create)0x08017aad)(0, center, animation, 4, 8192, 1024, 40);
    ((void (*)(uintptr_t, void *))0x0801e0c9)(MANAGER, flash);
}

static void scatter(Point center) {
    for (int i = 0; i < 6; i++) {
        Point p;
        p.x = center.x + (int)draw(32) - 16;
        p.y = center.y + (int)draw(32) - 16;
        enqueue(0x080245b8, p, 8 * i + draw(5));
    }
    enqueue(0x080243b0, center, 24);
    sound(20, 2);
}

// 0801757C. Side effects depend on the available space.
void explode_46(Special *s) {
    s->data.charge.timer = 16;
    s->phase = 2;
    s->frame = s->data.charge.animation + 36;
    bounds(s);
    if (((int (*)(uintptr_t))0x0801e581)(MANAGER) < 1024)
        return;
    Point v = s->data.charge.velocity;
    Point center = {(s->position.x + 8 * v.x) >> 8, (s->position.y + 8 * v.y) >> 8};
    flash_at(&center, 0x0830dacc);
    scatter(center);
}

static Rect square(Point p, int radius) {
    int x = p.x >> 8, y = p.y >> 8;
    return (Rect){x - radius, y - radius, x + radius, y + radius};
}

static unsigned hit_target(Special *s, unsigned charged) {
    Event e;
    e.side = 1;
    e.box = charged ? square(s->position, 12) : s->box;
    e.hit.direction = s->direction;
    e.hit.scale = charged ? s->counter : 1024;
    e.hit.attack = (const uint8_t *)(charged ? 0x08028f58 : 0x08028f60);
    e.hit.source = s->owner;
    e.sender = s;
    typedef unsigned (*Respond)(uintptr_t, unsigned, Event *);
    if (!((Respond)0x0801e61b)(MANAGER, charged ? 2 : 0, &e))
        return 0;
    if (charged) {
        e.box = square(s->position, 32);
        ((void (*)(uintptr_t, unsigned, Event *))0x0801e5b7)(MANAGER, 0, &e);
    }
    return 1;
}

static void fly(Special *s, unsigned interact, unsigned charged) {
    Point v = charged ? s->data.charge.velocity : s->data.velocity;
    s->position.x += v.x;
    s->position.y += v.y;
    bounds(s);
    const Rect *view = (const Rect *)0x03000f3c;
    if (s->box.left >= view->right || s->box.right <= view->left || s->box.top >= view->bottom ||
        s->box.bottom <= view->top) {
        remove_special(s);
        return;
    }
    unsigned hit = interact && hit_target(s, charged);
    if (!hit) {
        typedef unsigned (*Clear)(const Rect *, const uint32_t *);
        const uint32_t *mask = *(const uint32_t **)0x03000fa0;
        if (((Clear)0x08004b5d)(&s->box, mask))
            return;
    }
    if (!charged) {
        s->counter = 16;
        s->phase = 2;
    }
    if (hit)
        sound(34, 3);
    if (charged)
        explode_46(s);
}

// 080176B6. In phase 2, the ROM withdraws the shot if the result is NO zero.
void tick_46(Special *s, unsigned interact) {
    if (s->phase == 2) {
        if (--s->data.charge.timer)
            remove_special(s);
        return;
    }
    if (s->phase > 1)
        return;
    unsigned index = (++s->data.charge.timer >> 3) & 3;
    if (index == 3)
        index = 1;
    if (!s->phase) {
        s->frame = 0x08303d44 + 12 * index;
        s->counter += s->data.charge.active;
        bounds(s);
    } else {
        s->frame = s->data.charge.animation + 12 * index;
        fly(s, interact, 1);
    }
}

// 080178E0
void tick_47(Special *s, unsigned interact) {
    if (s->phase == 2) {
        int left = --s->counter;
        ((void (*)(int))0x08009f3f)(left * 16);
        if (!left)
            remove_special(s);
        else {
            s->frame = 0x08306f68 + 60 - 12 * (left >> 3);
            bounds(s);
        }
        return;
    }
    if (s->phase > 1)
        return;
    s->frame = 0x08306f68 + 12 * ((++s->counter >> 3) & 1);
    if (!s->phase)
        bounds(s);
    else {
        s->frame += 24;
        fly(s, interact, 0);
    }
}

// Statement 45. The charge belongs to the player's state, not the projectile.
typedef struct {
    uintptr_t table;
    int32_t power;
    Special *shot;
} State45;

// 080191BC
Special *create_45(Special *s, const Point *p, unsigned priority, Actor *owner) {
    if (!s)
        s = ((Special * (*)(unsigned))0x0801f53d)(sizeof(*s));
    if (!s)
        return 0;
    ((Special * (*)(Special *, unsigned, Actor *))0x0801ae6d)(s, 256, owner);
    s->table = 0x08025194;
    s->position = (Point){p->x * 256, (p->y - 8) * 256};
    s->priority = priority;
    s->frame = 0x0830cf38;
    s->counter = 0;
    s->data.arc.height = 2048;
    s->data.arc.rise = 512;
    s->data.arc.scale = 0;
    s->age = 0;
    bounds(s);
    return s;
}

// 08019312
void launch_45(Special *s, unsigned direction, int power) {
    s->counter = 1;
    s->frame = 0x0830cf50;
    const uint8_t *frame = (const uint8_t *)s->frame;
    volatile uint32_t *dma = (volatile uint32_t *)0x040000d4;
    dma[0] = *(const uint32_t *)(frame + 8);
    dma[1] = 0x06010000 + 32 * s->tile;
    volatile uint16_t *control = (volatile uint16_t *)(dma + 2);
    control[0] = frame[2] * frame[3] / 4;
    control[1] = 0x8400;
    bounds(s);
    s->priority = 39;
    if (power < 255)
        power = 255;
    if (power > 1024)
        power = 1024;
    if (direction == 1)
        s->position.y -= 2048;
    Point unit = ((const Point *)0x0802d8e8)[direction];
    s->data.arc.velocity = (Point){unit.x * power, unit.y * power - 512};
    s->data.arc.scale = 256 + 2 * power;
}

// 080128F8
void enter_45(State45 *state, Actor *actor) {
    ((void (*)(State45 *, Actor *))0x08011c0d)(state, actor);
    const Anchor *anchor = (const Anchor *)0x0802cb54 + actor[16];
    state->power = -180;
    Point p;
    ((void (*)(Point *, Actor *))0x0801517f)(&p, actor);
    p.x += anchor->offset.x;
    p.y += anchor->offset.y;
    state->shot = create_45(0, &p, anchor->priority, actor);
    ((void (*)(uintptr_t, Special *))0x0801e0c9)(MANAGER, state->shot);
}

// 08012948
void charge_45(State45 *state) { state->power += 30; }

// 08012950
void update_45(State45 *state, Actor *actor) {
    uint16_t *timer = (uint16_t *)(actor + 18);
    if (*timer) {
        if (++*timer >= 32)
            ((void (*)(Actor *, unsigned))method(actor, 40))(actor, 0);
    } else if (*(volatile uint16_t *)0x030022b2 & 2) {
        *timer = 1;
        *(uint16_t *)(actor + 20) = 1;
        launch_45(state->shot, actor[16], state->power);
        state->shot = 0;
        sound(13, 2);
    }
}

// 080129CC
void exit_45(State45 *state) {
    if (state->shot)
        remove_special(state->shot);
}

// 0801921E. Height decides the impact independently of sprite.
void tick_45(Special *s, unsigned interact) {
    if (!s->counter) {
        unsigned index = (++s->age >> 3) & 3;
        s->frame = 0x0830cf38 + 12 * (index == 3 ? 1 : index);
        bounds(s);
        return;
    }
    s->position.x += s->data.arc.velocity.x;
    s->position.y += s->data.arc.velocity.y;
    s->data.arc.velocity.y += 32;
    bounds(s);
    s->data.arc.rise -= 32;
    s->data.arc.height += s->data.arc.rise;
    if (s->data.arc.height >= 0)
        return;

    if (interact) {
        Event e;
        e.side = 2;
        e.box = s->box;
        e.hit.direction = s->direction;
        e.hit.scale = s->data.arc.scale;
        e.hit.attack = (const uint8_t *)0x08028f50;
        e.hit.source = s->owner;
        e.sender = s;
        typedef unsigned (*Respond)(uintptr_t, unsigned, Event *);
        if (((Respond)0x0801e5b7)(MANAGER, 0, &e))
            sound(34, 3);
    }
    Point center = {s->position.x >> 8, s->position.y >> 8};
    remove_special(s);
    flash_at(&center, 0x0830ccc8);
}

// Status 48. The coordinates of the beam are in whole pixels.
typedef struct {
    uintptr_t table;
    int32_t depth;
    uint8_t priority, unused[3];
    uint16_t tile, size;
    uint8_t phase, step, variant, padding;
    union {
        uintptr_t scene;
        int32_t age49;
    };
    int32_t timer;
    Point position, reserved, unit;
    int32_t length, direction;
    union {
        int32_t scale;
        uintptr_t base49;
    };
    uintptr_t middle, animation;
    union {
        uintptr_t frame;
        Actor *owner49;
    };
    Actor *owner;
} Beam;
typedef struct {
    uintptr_t table;
    int32_t fraction;
    Beam *beam;
} State48;
_Static_assert(offsetof(Beam, animation) == 68 && sizeof(Beam) == 80, "ALFP beam");

static void copy_tiles(Beam *b, unsigned offset, uintptr_t tiles, unsigned words) {
    volatile uint32_t *dma = (volatile uint32_t *)0x040000d4;
    dma[0] = tiles;
    dma[1] = 0x06010000 + 32 * b->tile + offset;
    volatile uint16_t *control = (volatile uint16_t *)(dma + 2);
    control[0] = words;
    control[1] = 0x8400;
}

static void beam_tiles(Beam *b, unsigned offset, uintptr_t frame, unsigned words) {
    copy_tiles(b, offset, *(const uintptr_t *)(frame + 8), words);
}

// 0801880C
Beam *create_48(Beam *b, const Point *p, unsigned priority, Actor *owner, int scale,
                unsigned variant) {
    if (!b)
        b = ((Beam * (*)(unsigned))0x0801f53d)(sizeof(*b));
    if (!b)
        return 0;
    b->table = 0x08023ecc;
    b->size = 768;
    b->tile = ((unsigned (*)(uintptr_t, unsigned))0x0801dfbd)(MANAGER, b->size);
    b->table = 0x08024f74;
    b->position = *p;
    b->priority = priority;
    b->depth = p->y;
    b->owner = owner;
    b->scale = scale;
    b->variant = variant;
    b->timer = b->step = b->phase = 0;
    b->length = 8;
    b->middle = b->animation = b->frame = variant ? 0x08307230 : 0x0830b4a4;
    b->scene = *(const uintptr_t *)0x03000e20;
    beam_tiles(b, 0, b->animation, 16);
    return b;
}

// 080188DC
void launch_48(Beam *b, unsigned direction, const Point *p) {
    b->direction = direction;
    b->position = *p;
    b->animation = b->frame = (b->variant ? 0x08307cd4 : 0x0830bf48) + 96 * direction;
    b->unit = ((const Point *)0x0802d8b0)[direction];
    beam_tiles(b, 0, b->animation, 64);
    beam_tiles(b, 256, b->animation + 24, 64);
    beam_tiles(b, 512, b->animation + 12, 64);
    b->phase = 1;
    b->middle = b->animation + 12;
    typedef void (*Play)(uintptr_t, uintptr_t, unsigned, unsigned);
    ((Play)0x0802014d)(0x03002c80, 0x084b8778, 64, 0);
}

// 08018980, called by the output method 08012C06.
void stop_48(Beam *b) {
    if (!b->phase)
        ((void (*)(uintptr_t, Beam *))0x0801e0db)(MANAGER, b);
    else if (b->phase == 1) {
        beam_tiles(b, 0, b->animation + 84, 16);
        b->phase = 2;
    }
}

static void play_sample(uintptr_t sample) {
    typedef void (*Play)(uintptr_t, uintptr_t, unsigned, unsigned);
    ((Play)0x0802014d)(0x03002c80, sample, 64, 0);
}

static void register_object(void *object) {
    ((void (*)(uintptr_t, void *))0x0801e0c9)(MANAGER, object);
}

static void pose(Actor *actor, unsigned offset) {
    actor[8] = 40;
    *(uint16_t *)(actor + 18) = *(uint16_t *)(actor + 20) = 0;
    *(uintptr_t *)(actor + 76) = *(uintptr_t *)(actor + 72) + offset;
}

static Point relative(Actor *actor, Point offset) {
    Point p;
    ((void (*)(Point *, Actor *))0x0801517f)(&p, actor);
    return (Point){p.x + offset.x, p.y + offset.y};
}

// The second beam moves the owner to +72 and reserves only 76 bytes.
Beam *create_49(Beam *b, const Point *p, unsigned priority, Actor *owner) {
    if (!b)
        b = ((Beam * (*)(unsigned))0x0801f53d)(76);
    if (!b)
        return 0;
    b->table = 0x08023ecc;
    b->size = 768;
    b->tile = ((unsigned (*)(uintptr_t, unsigned))0x0801dfbd)(MANAGER, 768);
    b->table = 0x08025eac;
    b->position = *p;
    b->priority = priority;
    b->depth = p->y;
    b->owner49 = owner;
    b->age49 = b->phase = 0;
    b->length = 8;
    b->base49 = b->middle = 0x08311100;
    b->timer = *(volatile int32_t *)0x03000e20;
    beam_tiles(b, 0, b->middle, 64);
    return b;
}

void launch_49(Beam *b, unsigned direction, const Point *p) {
    b->direction = direction;
    b->position = *p;
    b->animation = b->middle = 0x08311b18 + 84 * direction;
    b->unit = ((const Point *)0x0802d960)[direction];
    beam_tiles(b, 0, b->middle, 64);
    beam_tiles(b, 256, b->middle + 24, 64);
    beam_tiles(b, 512, b->middle + 60, 64);
    b->phase = 1;
    play_sample(0x084b88bc);
}

void stop_49(Beam *b) {
    if (!b->phase)
        ((void (*)(uintptr_t, Beam *))0x0801e0db)(MANAGER, b);
    else if (b->phase == 1)
        b->phase = 2;
}

static void destroy_beam(Beam *b, unsigned release, unsigned second) {
    b->table = second ? 0x08025eac : 0x08024f74;
    if (b->phase)
        ((void (*)(uintptr_t, uintptr_t))0x080200d3)(0x03002c80, second ? 0x084b88bc : 0x084b8778);
    b->table = 0x08023ecc;
    if (b->tile != 0xffff)
        ((void (*)(uintptr_t, unsigned))0x0801de75)(MANAGER, b->tile);
    b->table = 0x080264a0;
    if (release)
        ((void (*)(void *))0x0801f5c1)(b);
}

void destroy_48(Beam *b, unsigned release) { destroy_beam(b, release, 0); }
void destroy_49(Beam *b, unsigned release) { destroy_beam(b, release, 1); }
void exit_48(State48 *s) { stop_48(s->beam); }
void exit_49(State48 *s) { stop_49(s->beam); }

static void enter_beam(State48 *state, Actor *actor, unsigned second) {
    pose(actor, 364);
    const Anchor *anchor = (const Anchor *)(second ? 0x0802cc34 : 0x0802cbe4) + actor[16];
    Point p = relative(actor, anchor->offset);
    state->beam = second ? create_49(0, &p, anchor->priority, actor)
                         : create_48(0, &p, anchor->priority, actor, 1024, 0);
    register_object(state->beam);
    state->fraction = 0;
}

void enter_48(State48 *s, Actor *a) { enter_beam(s, a, 0); }
void enter_49(State48 *s, Actor *a) { enter_beam(s, a, 1); }

static void return_idle(Actor *actor) {
    ((void (*)(Actor *, unsigned))method(actor, 40))(actor, 0);
}

// 08012CF0
void cancel_48(State48 *state, Actor *actor) {
    (void)state;
    return_idle(actor);
}

static void update_beam(State48 *state, Actor *actor, unsigned second) {
    uint16_t *timer = (uint16_t *)(actor + 18);
    volatile uint16_t *held = (volatile uint16_t *)0x030022ae;
    if (++*timer < 24)
        return;
    if (*timer == 24) {
        if (*held & 2) {
            const Point *offsets = (const Point *)(second ? 0x0802cc64 : 0x0802cc14);
            Point p = relative(actor, offsets[actor[16]]);
            if (second)
                launch_49(state->beam, actor[16], &p);
            else
                launch_48(state->beam, actor[16], &p);
        } else {
            // The first return to rest does not shorten the flow.
            return_idle(actor);
        }
    }
    state->fraction += second ? 34 : 86;
    unsigned slot = *(volatile uint8_t *)0x030010ac;
    int16_t *ki = (int16_t *)(0x030010bcu + 28 * slot);
    int cost = state->fraction >> 8;
    *ki = *ki < cost ? 0 : *ki - cost;
    state->fraction &= 255;
    if (!*ki) {
        return_idle(actor);
        return;
    }
    *(uint16_t *)(actor + 20) = 1 + ((*timer >> 3) & 1);
    if (!(*held & 2))
        return_idle(actor);
}

void update_48(State48 *s, Actor *a) { update_beam(s, a, 0); }
void update_49(State48 *s, Actor *a) { update_beam(s, a, 1); }
void cancel_49(State48 *s, Actor *a) { cancel_48(s, a); }

typedef struct {
    uintptr_t table;
    int32_t depth;
    uint8_t priority, unused[3];
    uint16_t tile, size;
    Point position, screen;
    Rect box;
    uint32_t fraction, count, rate;
    const uint8_t *frame;
    uintptr_t loaded;
} Flash;
_Static_assert(sizeof(Flash) == 68, "ALFP flash");

static void flash_bounds(Flash *f) {
    int x = f->position.x - (int8_t)f->frame[0];
    int y = f->position.y - (int8_t)f->frame[1];
    f->box = (Rect){x, y, x + f->frame[2], y + f->frame[3]};
}

Flash *create_flash(Flash *f, const Point *p, const uint8_t *frame, unsigned count, unsigned rate,
                    unsigned size, unsigned priority) {
    if (!f)
        f = ((Flash * (*)(unsigned))0x0801f53d)(sizeof(*f));
    if (!f)
        return 0;
    f->table = 0x08023ecc;
    f->size = size;
    f->tile = ((unsigned (*)(uintptr_t, unsigned))0x0801dfbd)(MANAGER, size);
    f->table = 0x08024a7c;
    f->position = *p;
    f->frame = frame;
    f->count = count;
    f->rate = rate;
    f->fraction = f->loaded = 0;
    f->priority = priority;
    f->depth = p->y;
    flash_bounds(f);
    return f;
}

void tick_flash(Flash *f) {
    f->fraction += f->rate;
    if (f->fraction >> 16) {
        if (!--f->count) {
            ((void (*)(uintptr_t, Flash *))0x0801e0db)(MANAGER, f);
            return;
        }
        f->frame += 12;
        flash_bounds(f);
    }
    f->fraction &= 65535;
}

unsigned visible_flash(Flash *f) {
    const Rect *v = (const Rect *)0x03000f3c;
    f->screen = (Point){f->box.left - v->left, f->box.top - v->top};
    return f->box.left < v->right && v->left < f->box.right && f->box.top < v->bottom &&
           v->top < f->box.bottom;
}

static unsigned broadcast(Event *e) {
    return ((unsigned (*)(uintptr_t, unsigned, Event *))0x0801e5b7)(MANAGER, 0, e);
}

static int room_for_flash(void) { return ((int (*)(uintptr_t))0x0801e581)(MANAGER) > 1024; }

static void beam_contact(Beam *b, Point tip) {
    Point p = {tip.x + 4 * b->unit.x, tip.y + 4 * b->unit.y};
    if (!b->step && room_for_flash())
        register_object(
            create_flash(0, &p, (const uint8_t *)0x0830dacc, 4, 4096 + draw(16384), 1024, 40));
    uint32_t now = *(volatile uint32_t *)0x03000e20;
    if ((int32_t)(now - b->scene) > 0) {
        b->scene = now + draw(5) + 3;
        sound(34, 3);
        if (room_for_flash()) {
            p.x += (int)draw(32) - 16;
            p.y += (int)draw(32) - 16;
            register_object(
                create_flash(0, &p, (const uint8_t *)0x08309b20, 4, 4096 + draw(16384), 1024, 40));
        }
    }
    b->step = 1;
}

static unsigned clear_tip(Rect *box) {
    typedef unsigned (*Clear)(const Rect *, const uint32_t *);
    return ((Clear)0x08004b5d)(box, *(const uint32_t **)0x03000fa0);
}

static Rect beam_segment(Point p, Point tip) {
    return (Rect){(tip.x < p.x ? tip.x : p.x) - 6, (tip.y < p.y ? tip.y : p.y) - 6,
                  (tip.x > p.x ? tip.x : p.x) + 6, (tip.y > p.y ? tip.y : p.y) + 6};
}

// The second broadcast covers the segment before its possible growth.
static void extend_beam(Beam *b) {
    Point p = b->position;
    Point tip = {p.x + b->length * b->unit.x, p.y + b->length * b->unit.y};
    Event e;
    e.side = b->owner[0x16c];
    e.box = (Rect){tip.x - 8, tip.y - 8, tip.x + 8, tip.y + 8};
    e.hit.direction = b->direction;
    e.hit.scale = b->scale;
    e.hit.attack = (const uint8_t *)0x08028f68;
    e.hit.source = b->owner;
    e.sender = (Special *)b;
    if (!clear_tip(&e.box))
        b->step = 1;
    else if (broadcast(&e))
        beam_contact(b, tip);
    else if (((unsigned (*)(uintptr_t, Rect *))0x080284e1)(0x03000f3c, &e.box))
        b->length += 3;
    e.box = beam_segment(p, tip);
    broadcast(&e);
}

void tick_48(Beam *b, unsigned interact) {
    if (!b->phase) {
        if (++b->timer >= 4) {
            b->animation = b->frame + 12 + 12 * ((b->timer >> 2) & 1);
            if (b->middle != b->animation) {
                b->middle = b->animation;
                const uint8_t *f = (const uint8_t *)b->middle;
                beam_tiles(b, 0, b->middle, f[2] * f[3] / 4);
            }
        }
    } else if (b->phase == 1) {
        if (interact)
            extend_beam(b);
    } else if (b->phase == 2) {
        b->position.x += 3 * b->unit.x;
        b->position.y += 3 * b->unit.y;
        b->length -= 3;
        if (b->length < 0) {
            ((void (*)(uintptr_t, Beam *))0x0801e0db)(MANAGER, b);
            return;
        }
    }
    if (b->step) {
        uintptr_t frame = b->frame + 60 + 12 * ((++b->timer >> 2) & 1);
        if (frame != b->middle) {
            b->middle = frame;
            beam_tiles(b, 512, frame, 64);
        }
    }
}

// The second beam only diffuses one area, extended by eight pixels.
static void extend_49(Beam *b) {
    Point p = b->position;
    Point tip = {p.x + b->length * b->unit.x, p.y + b->length * b->unit.y};
    Rect box = {tip.x - 4, tip.y - 4, tip.x + 4, tip.y + 4};
    const Rect *v = (const Rect *)0x03000f3c;
    if (clear_tip(&box) && v->left < box.right && box.left < v->right && v->top < box.bottom &&
        box.top < v->bottom)
        b->length += 3;
    tip.x += 8 * b->unit.x;
    tip.y += 8 * b->unit.y;
    Event e;
    e.side = 1;
    e.box = beam_segment(p, tip);
    e.hit.direction = b->direction;
    e.hit.scale = 1024;
    e.hit.attack = (const uint8_t *)0x08028f70;
    e.hit.source = b->owner49;
    e.sender = (Special *)b;
    if (broadcast(&e)) {
        uint32_t now = *(volatile uint32_t *)0x03000e20;
        if ((int32_t)(now - b->timer) > 0) {
            b->timer = now + draw(6) + 4;
            sound(34, 3);
        }
    }
}

void tick_49(Beam *b, unsigned interact) {
    if (!b->phase) {
        b->middle = 0x08311100 + 12 * ((++b->age49 >> 2) & 1);
        if (b->middle != b->base49) {
            b->base49 = b->middle;
            const uint8_t *f = (const uint8_t *)b->middle;
            beam_tiles(b, 0, b->middle, f[2] * f[3] / 4);
        }
        return;
    }
    if (b->phase == 1 && interact)
        extend_49(b);
    if (b->phase == 2) {
        b->position.x += 3 * b->unit.x;
        b->position.y += 3 * b->unit.y;
        b->length -= 3;
        if (b->length < 8)
            ((void (*)(uintptr_t, Beam *))0x0801e0db)(MANAGER, b);
    }
    if (!b->phase || (++b->age49 & 3))
        return;
    if (b->age49 & 4) {
        beam_tiles(b, 0, b->middle + 12, 64);
        uintptr_t tiles = *(const uintptr_t *)(b->middle + 32);
        copy_tiles(b, 256, tiles + 64, 48);
        copy_tiles(b, 448, tiles, 16);
        beam_tiles(b, 512, b->middle + 72, 64);
    } else {
        beam_tiles(b, 0, b->middle, 64);
        beam_tiles(b, 256, b->middle + 24, 64);
        beam_tiles(b, 512, b->middle + 60, 64);
    }
}

// Orders 5 to 10. Availability thresholds and costs differ.
static void change_state(Actor *a, unsigned id) {
    ((void (*)(Actor *, unsigned))method(a, 40))(a, id);
}

#define READY(n, threshold)                                                                        \
    unsigned ready_##n(const int16_t *record) {                                                    \
        return *(volatile uint32_t *)0x03000f18 && record[2] >= threshold;                         \
    }
#define START(n, cost, id)                                                                         \
    void start_##n(int16_t *record, Actor *a) {                                                    \
        record[2] -= cost;                                                                         \
        change_state(a, id);                                                                       \
    }
READY(5, 6)
READY(6, 4)
READY(7, 12)
READY(8, 8)
READY(9, 5)
READY(10, 20)
START(7, 12, 44)
START(8, 2, 49)
START(9, 5, 50)
START(10, 10, 51)

static void strike(Event *e, Actor *a, Rect box, uintptr_t attack, unsigned scale) {
    e->side = 1;
    e->box = box;
    e->hit.direction = a[16];
    e->hit.scale = scale;
    e->hit.attack = (const uint8_t *)attack;
    e->hit.source = a;
    e->sender = (Special *)a;
}

static void screen_effect(unsigned duration) {
    uint32_t *effect = ((uint32_t * (*)(unsigned))0x0801f53d)(16);
    if (effect) {
        effect[0] = 0x08025cac;
        effect[3] = duration;
    }
    register_object(effect);
}

void start_5(int16_t *record, Actor *a) {
    record[2] -= 6;
    change_state(a, 5);
    Event e;
    strike(&e, a, (Rect){0, 0, 2048, 2048}, 0x08028f90, 0);
    broadcast(&e);
    screen_effect(32);
    play_sample(0x084b8838);
}

static Rect strike_box(Actor *a, const Rect *boxes) {
    Rect b = boxes[a[16]];
    Point p = relative(a, (Point){0, 0});
    return (Rect){b.left + p.x, b.top + p.y, b.right + p.x, b.bottom + p.y};
}

void start_6(int16_t *record, Actor *a) {
    record[2] -= 4;
    Event e;
    strike(&e, a, strike_box(a, (const Rect *)0x0802d748), 0x08028f40, 1024);
    change_state(a, 43);
    if (broadcast(&e))
        sound(34, 3);
    play_sample(0x084b87e4);
}

void enter_50(void *state, Actor *a) {
    (void)state;
    pose(a, 364);
    Event e;
    strike(&e, a, strike_box(a, (const Rect *)0x0802cc84), 0x08028f78, 1024);
    if (broadcast(&e))
        sound(34, 3);
    sound(37, 2);
}

void update_50(void *state, Actor *a) {
    (void)state;
    uint16_t tick = ++*(uint16_t *)(a + 18);
    if (tick < 16)
        *(uint16_t *)(a + 20) = tick >> 2;
    else if (tick > 32)
        return_idle(a);
}

void fire_50(void *state, Actor *a) {
    (void)state;
    if (*(uint16_t *)(a + 18) != 8)
        return;
    Point p = relative(a, ((const Point *)0x0802ccc4)[a[16]]);
    typedef void *(*Create)(void *, Point *, unsigned, Actor *);
    register_object(((Create)0x0801aac9)(0, &p, a[16], a));
}

Special *create_51(Special *s, const Point *p, Actor *owner) {
    if (!s)
        s = ((Special * (*)(unsigned))0x0801f53d)(92);
    if (!s)
        return 0;
    ((Special * (*)(Special *, unsigned, Actor *))0x0801ae6d)(s, 1024, owner);
    s->table = 0x08024fa0;
    s->position = (Point){p->x * 256, p->y * 256};
    s->priority = 39;
    s->frame = 0x083126a8;
    s->age = s->data.charge.timer = 0;
    s->counter = 5;
    s->data.charge.animation = 0;
    s->data.charge.active = 1;
    bounds(s);
    play_sample(0x084b88c8);
    return s;
}

static void end_charge_51(void) {
    ((void (*)(uintptr_t, unsigned, void *))0x0801e5b7)(MANAGER, 19, 0);
}

static void quiet_51(void) { ((void (*)(uintptr_t, uintptr_t))0x080200d3)(0x03002c80, 0x084b88c8); }

void launch_51(Special *s, const Point *p, unsigned direction) {
    s->position = (Point){p->x * 256, p->y * 256};
    s->data.charge.velocity = ((const Point *)0x0802d98c)[direction];
    s->data.charge.timer = 1;
    s->priority = 40;
    int index = s->age >> 6;
    s->frame = 0x083126e4 + 12 * (index > 4 ? 4 : index);
    end_charge_51();
    quiet_51();
    play_sample(0x084b88d4);
}

void stop_51(Special *s) {
    if (!s->data.charge.timer) {
        quiet_51();
        end_charge_51();
        remove_special(s);
    }
}

void enter_51(State *state, Actor *a) {
    pose(a, 380);
    Point p = relative(a, *(const Point *)0x0802ca2c);
    state->shot = create_51(0, &p, a);
    register_object(state->shot);
}

void exit_51(State *state) {
    if (state->shot)
        stop_51(state->shot);
}

void cancel_51(State *state, Actor *a) {
    (void)state;
    return_idle(a);
}

void update_51(State *state, Actor *a) {
    uint16_t *timer = (uint16_t *)(a + 18);
    if (!*timer) {
        if (!(*(volatile uint32_t *)0x03000e20 & 3)) {
            unsigned slot = *(volatile uint8_t *)0x030010ac;
            int16_t *ki = (int16_t *)(0x030010bcu + 28 * slot);
            *ki = *ki > 0 ? *ki - 1 : 0;
            if (!*ki)
                state->shot->data.charge.active = 0;
        }
        if (!(*(volatile uint16_t *)0x030022ae & 2)) {
            Point p = relative(a, ((const Point *)0x0802cce4)[a[16]]);
            state->shot->position = (Point){p.x * 256, p.y * 256};
            *timer = 8;
        }
    } else if (++*timer >= 32)
        return_idle(a);
    else {
        *(uint16_t *)(a + 20) = *timer >> 3;
        if (*timer == 16) {
            Point p = relative(a, ((const Point *)0x0802cd04)[a[16]]);
            launch_51(state->shot, &p, a[16]);
            state->shot = 0;
        }
    }
}

// Graphic objects share the first 12 bytes and the tile number.
typedef struct {
    uintptr_t table;
    int32_t depth;
    uint8_t priority, unused[3];
    uint16_t tile, size;
} SpriteHeader;

void destroy_sprite(SpriteHeader *s, unsigned release) {
    s->table = 0x08023ecc;
    if (s->tile != 0xffff)
        ((void (*)(uintptr_t, unsigned))0x0801de75)(MANAGER, s->tile);
    s->table = 0x080264a0;
    if (release)
        ((void (*)(void *))0x0801f5c1)(s);
}

static int overlaps(Rect a, Rect b) {
    return a.left < b.right && b.left < a.right && a.top < b.bottom && b.top < a.bottom;
}

static void sprite_entry(uint32_t **cursor, const uint8_t *frame, Point screen, unsigned tile,
                         unsigned level) {
    uint32_t *out = *cursor;
    *cursor += 2;
    out[0] =
        (*(const uint32_t *)(frame + 4) & 0xfe00ff00) | ((screen.x & 511) << 16) | (screen.y & 255);
    out[1] = (out[1] & 0xfffff000) | ((level & 3) << 10) | (tile & 1023);
}

static void sprite_dma(int tile, const uint8_t *frame, unsigned words) {
    volatile uint32_t *dma = (volatile uint32_t *)0x040000d4;
    dma[0] = *(const uint32_t *)(frame + 8);
    dma[1] = 0x06010000 + tile * 32;
    volatile uint16_t *control = (volatile uint16_t *)(dma + 2);
    control[0] = words;
    control[1] = 0x8400;
}

unsigned draw_flash(Flash *f, uint32_t **cursor) {
    sprite_entry(cursor, f->frame, f->screen, f->tile, 2);
    return (uintptr_t)f->frame != f->loaded;
}

void upload_flash(Flash *f) {
    f->loaded = (uintptr_t)f->frame;
    sprite_dma(f->tile, f->frame, f->frame[2] * f->frame[3] / 4);
}

unsigned receive_flash(Flash *f, unsigned type) {
    if (type == 9)
        f->loaded = 0;
    else if (type == 10)
        ((void (*)(Flash *))method(f, 8))(f);
    return 0;
}

unsigned flash_layer(void *object, int layer) {
    (void)object;
    return layer >= 2;
}

void advance_special(Special *s) { ((void (*)(Special *, unsigned))method(s, 40))(s, 1); }

unsigned draw_special(Special *s, uint32_t **cursor) {
    sprite_entry(cursor, (const uint8_t *)s->frame, s->screen, s->tile, s->priority >> 4);
    return s->frame != s->uploaded;
}

void upload_special(Special *s) {
    const uint8_t *f = (const uint8_t *)s->frame;
    s->uploaded = s->frame;
    sprite_dma(s->tile, f, f[2] * f[3] / 4);
}

unsigned special_layer(void *object, int layer) {
    (void)object;
    return layer >= 3;
}

unsigned receive_49(Beam *b, unsigned type) {
    if (type == 9) {
        b->base49 = 0;
        b->age49 = 3;
    } else if (type == 10)
        tick_49(b, 0);
    return 0;
}

unsigned layer_49(void *object, int layer) { return special_layer(object, layer); }

// The load particles share two blocks of tiles, one per image.
typedef struct {
    uint8_t users, unused;
    int16_t tile;
} SharedTile;
typedef struct {
    uintptr_t table;
    int32_t depth;
    uint8_t priority, unused[3];
    SharedTile *tiles;
    const uint8_t *frame;
    int32_t remaining;
    Point position, velocity;
    Rect box;
} Spark;
_Static_assert(sizeof(Spark) == 56 && sizeof(SharedTile) == 4, "ALFP spark");

void acquire_spark(Spark *s) {
    typedef void (*Acquire)(SharedTile *, uintptr_t, unsigned);
    ((Acquire)0x080264d5)(s->tiles, *(const uintptr_t *)(s->frame + 8), 64);
}

void release_spark(Spark *s) {
    SharedTile *t = s->tiles;
    if (!--t->users && t->tile != -1) {
        ((void (*)(uintptr_t, int))0x0801de75)(MANAGER, t->tile);
        t->tile = -1;
    }
}

Spark *create_spark(Spark *s, const Point *origin, const Point *velocity, int level) {
    if (!s)
        s = ((Spark * (*)(unsigned))0x0801f53d)(sizeof(*s));
    if (!s)
        return 0;
    s->table = 0x08025ed4;
    s->tiles = (SharedTile *)0x0300139c;
    s->frame = (const uint8_t *)0x083127a0;
    acquire_spark(s);
    s->remaining = 32;
    s->priority = 39;
    s->velocity = *velocity;
    s->position.x = origin->x - ((velocity->x * 8192) >> 8);
    s->position.y = origin->y - ((velocity->y * 8192) >> 8) - level * 1024;
    return s;
}

void destroy_spark(Spark *s, unsigned release) {
    s->table = 0x08025ed4;
    release_spark(s);
    s->table = 0x080264a0;
    if (release)
        ((void (*)(void *))0x0801f5c1)(s);
}

void tick_spark(Spark *s) {
    if (!--s->remaining) {
        ((void (*)(uintptr_t, Spark *))0x0801e0db)(MANAGER, s);
        return;
    }
    if (s->remaining == 16) {
        release_spark(s);
        s->frame += 12;
        ++s->tiles;
        acquire_spark(s);
    }
    s->position.x += s->velocity.x;
    s->position.y += s->velocity.y;
}

unsigned visible_spark(Spark *s) {
    const uint8_t *f = s->frame;
    int x = (s->position.x >> 8) - (int8_t)f[0];
    int y = (s->position.y >> 8) - (int8_t)f[1];
    s->box = (Rect){x, y, x + f[2], y + f[3]};
    s->depth = s->box.bottom;
    return overlaps(s->box, *(const Rect *)0x03000f3c);
}

unsigned draw_spark(Spark *s, uint32_t **cursor) {
    const Rect *v = (const Rect *)0x03000f3c;
    Point screen = {s->box.left - v->left, s->box.top - v->top};
    sprite_entry(cursor, s->frame, screen, s->tiles->tile, 2);
    return 0;
}

unsigned spark_layer(void *object, int layer) { return flash_layer(object, layer); }

unsigned receive_spark(Spark *s, unsigned type) {
    if (type == 9)
        sprite_dma(s->tiles->tile, s->frame, 16);
    else if (type == 19)
        ((void (*)(uintptr_t, Spark *))0x0801e0db)(MANAGER, s);
    return 0;
}

static void shot_event(Event *e, Special *s, uintptr_t attack, int scale) {
    e->side = 1;
    e->box = s->box;
    e->hit.direction = s->direction;
    e->hit.scale = scale;
    e->hit.attack = (const uint8_t *)attack;
    e->hit.source = s->owner;
    e->sender = s;
}

Special *create_50(Special *s, const Point *p, unsigned direction, Actor *owner) {
    if (!s)
        s = ((Special * (*)(unsigned))0x0801f53d)(80);
    if (!s)
        return 0;
    ((Special * (*)(Special *, unsigned, Actor *))0x0801ae6d)(s, 512, owner);
    s->table = 0x08024fcc;
    s->data.velocity = ((const Point *)0x0802d9b8)[direction];
    s->position = (Point){p->x * 256, p->y * 256};
    s->animation50 = s->frame = 0x08313be8 + direction * 36;
    s->priority = 40;
    s->age = 0;
    bounds(s);
    return s;
}

void impact_50(Special *s) {
    Point center = {s->position.x >> 8, s->position.y >> 8};
    remove_special(s);
    if (((int (*)(uintptr_t))0x0801e581)(MANAGER) >= 1024)
        flash_at(&center, 0x083134b8);
}

void tick_50(Special *s, unsigned interact) {
    int index = ++s->age >> 3;
    s->frame = s->animation50 + 12 * (index > 2 ? 2 : index);
    s->position.x += s->data.velocity.x;
    s->position.y += s->data.velocity.y;
    bounds(s);
    if (!overlaps(s->box, *(const Rect *)0x03000f3c)) {
        remove_special(s);
        return;
    }
    Event e;
    shot_event(&e, s, 0x08028f80, 1024);
    if (interact && broadcast(&e)) {
        play_sample(0x084b891c);
        impact_50(s);
    } else if (!clear_tip(&s->box))
        impact_50(s);
}

void destroy_51(Special *s, unsigned release) {
    s->table = 0x08024fa0;
    if (s->data.charge.timer)
        ((void (*)(uintptr_t, uintptr_t))0x080200d3)(0x03002c80, 0x084b88d4);
    destroy_sprite((SpriteHeader *)s, release);
}

// The +80 lock prevents the diffusion from recalling the explosion in a loop.
void explode_51(Special *s) {
    if (s->data.charge.animation)
        return;
    s->data.charge.animation = 1;
    Point center = {s->position.x >> 8, s->position.y >> 8};
    Event e;
    shot_event(&e, s, 0x08028f88, s->counter);
    int w = e.box.right - e.box.left, h = e.box.bottom - e.box.top;
    e.box.left -= w;
    e.box.top -= h;
    e.box.right += w;
    e.box.bottom += h;
    broadcast(&e);
    if (s->counter >= 128) {
        e.hit.attack = (const uint8_t *)0x08028f90;
        e.hit.scale = 0;
        e.box = (Rect){0, 0, 2048, 2048};
        broadcast(&e);
    }
    remove_special(s);
    screen_effect(64);
    if (((int (*)(uintptr_t))0x0801e581)(MANAGER) >= 1024)
        flash_at(&center, 0x0830dacc);
    scatter(center);
}

void tick_51(Special *s, unsigned interact) {
    if (!s->data.charge.timer) {
        s->counter += s->data.charge.active;
        int level = s->counter >> 6;
        level = (level > 3 ? 3 : level) + ((++s->age >> 2) & 1);
        s->frame = 0x083126a8 + 12 * level;
        bounds(s);
        if (s->data.charge.active) {
            Point v;
            v.x = (int)draw(800) - 400;
            v.y = (int)draw(640) - 320;
            if (*(volatile int *)(MANAGER + 4) < 124 &&
                ((int (*)(uintptr_t))0x0801e581)(MANAGER) >= 128)
                register_object(create_spark(0, &s->position, &v, level));
        }
        return;
    }
    s->position.x += s->data.charge.velocity.x;
    s->position.y += s->data.charge.velocity.y;
    bounds(s);
    if (interact) {
        Event e;
        shot_event(&e, s, 0x08028f88, s->counter);
        if (((unsigned (*)(uintptr_t, unsigned, Event *))0x0801e61b)(MANAGER, 2, &e)) {
            sound(34, 3);
            explode_51(s);
            return;
        }
    }
    if (!overlaps(s->box, *(const Rect *)0x03000f3c))
        remove_special(s);
}

unsigned receive_51(Special *s, unsigned type, Event *e) {
    if (type)
        return ((unsigned (*)(Special *, unsigned, Event *))0x0801b015)(s, type, e);
    if (!s->data.charge.timer || ((uint8_t)e->side != 1 && (uint8_t)e->side != 2) ||
        !overlaps(s->box, e->box))
        return 0;
    explode_51(s);
    return 1;
}
