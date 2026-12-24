// Behaviours and journeys of actors, player states, animated tiles, small services.
#include "actor_types.h"

typedef struct {
    uintptr_t methods;
} Object;

#define ENGINE_SOUND 0x03002c80                                // 030026BC + 5C4
#define SOUNDS 0x084b8658                                      // 12 bytes by sound
#define DIVIDE CALL(int32_t (*)(int32_t, int32_t), 0x080223e1) // (Divisor, dividend)
#define ALLOCATE CALL(void *(*)(unsigned), ALLOC)
#define SET_STATE CALL(void (*)(Actor *, void *), 0x08014651)
#define ACTOR_BOX CALL(Box, ACTOR_BOUNDS)
#define MARK_CELLS CALL(void (*)(const Rect *, uint32_t *, int), 0x080051d1)
#define CELLS_FREE CALL(int (*)(const Rect *, const uint32_t *), 0x08004b5d)
#define MARK_OWN CALL(void (*)(Actor *, const Rect *, int), 0x08014dc5)
#define OWN_FREE CALL(int (*)(Actor *, const Rect *), 0x08014de1)
#define MARK_ACTOR CALL(void (*)(Actor *, int), 0x08014cb9)

// Current card (03000F30): two 8 pixels occupancy grids.
typedef struct {
    uint8_t pad[108];
    uint32_t *solid; // +108
    uint32_t unknown;
    uint32_t *enemies; // +116
} World;
#define WORLD (*(const World *const *)0x08028f14)

static void play(unsigned sound) {
    CALL(void (*)(uintptr_t, uintptr_t, int, int), PLAY_SOUND)(ENGINE_SOUND, sound, 64, 0);
}

static unsigned random_below(unsigned limit) {
    return CALL(unsigned (*)(unsigned), RANDOM_BELOW)(limit);
}

static void change_state(Actor *a, int state) {
    CALL(void (*)(Actor *, int), method(a, 40))(a, state);
}

static int is_in_state(Actor *a, int state) {
    return CALL(int (*)(Actor *, int), method(a, 44))(a, state);
}

static void need_state(Actor *a, int state) {
    if (!is_in_state(a, state))
        change_state(a, state);
}

static void mark_both(const Rect *r, int free) {
    const World *w = WORLD;
    MARK_CELLS(r, w->solid, free);
    MARK_CELLS(r, w->enemies, free);
}

static int overlap(const Rect *a, const Rect *b) {
    return a->left < b->right && b->left < a->right && a->top < b->bottom && b->top < a->bottom;
}

static int32_t absolute(int32_t v) { return v < 0 ? -v : v; }

static void box_centre(Point *p, const Actor *a) {
    Rect r;
    ACTOR_BOX(&r, a);
    p->x = (r.left + r.right) >> 1;
    p->y = (r.top + r.bottom) >> 1;
}

// Difference between the centres of two actors.
static void between(Point *d, const Actor *from, const Actor *to) {
    Point a, b;
    box_centre(&b, to);
    box_centre(&a, from);
    d->x = b.x - a.x;
    d->y = b.y - a.y;
}

// --- Back and load ---

typedef struct {
    uintptr_t methods;
    int32_t dx, dy;
} Drift; // passenger status of the aircraft

// 08003014. Turns the actor towards the player, then moves him towards him on one axis.
void begin_drift(void *state, Actor *a) {
    (void)state;
    struct {
        Effect link;
        const Actor *target;
    } face = {{0x08024f08, 0}, FOCUS};
    CALL(void (*)(void *, Actor *), 0x08014099)(&face, a);
    Point to, from;
    CALL(void (*)(Point *, const Actor *), 0x0801517f)(&to, FOCUS);
    CALL(void (*)(Point *, const Actor *), 0x0801517f)(&from, a);
    int32_t dx = to.x - from.x, dy = to.y - from.y;
    if (a->direction >= 2)
        dy = 0;
    else
        dx = 0;
    Drift *d = ALLOCATE(sizeof *d);
    if (d) {
        d->methods = 0x080256b8;
        d->dx = dx * 0x71d >> 8;
        d->dy = dy * 0x71d >> 8;
    }
    SET_STATE(a, d);
    // Missed dead branch (0800309A to 080030A2): the ROM releases here the following effect of
    // "face", field zeroed higher and never written since.
}

// 080030AA. True when the actor came back to rest.
int drift_done(void *state, Actor *a) {
    (void)state;
    return is_in_state(a, 0);
}

// 080030DC. Four four-step images.
void tick_four_poses(void *state, Actor *a) {
    (void)state;
    a->timer++;
    a->frame = a->timer >> 2 & 3;
}

typedef struct {
    uintptr_t methods;
    int32_t hit;          // +4 : the blow was
    int32_t speed, range; // +8, +12
    int32_t done;         // +16
    Point way, step;      // +20: direction in 1/256, +28: not
} Dash;

// 080030EA. Aims at the player's center.
void begin_dash(Dash *r, Actor *a) {
    r->hit = 0;
    r->done = 0;
    if (!FOCUS)
        return;
    Point d;
    between(&d, a, FOCUS);
    int32_t x = absolute(d.x), y = absolute(d.y), far;
    if (x > y) {
        a->direction = d.x > 0 ? 3 : 2;
        far = x;
    } else {
        a->direction = d.y > 0 ? 0 : 1;
        far = y;
    }
    r->way.x = d.x << 8;
    r->way.y = d.y << 8;
    if (far) {
        far <<= 8;
        int32_t way = DIVIDE(far, r->way.x << 8);
        r->way.y = DIVIDE(far, r->way.y << 8);
        r->way.x = way;
    }
    r->step.x = r->way.x * r->speed >> 8;
    r->step.y = r->way.y * r->speed >> 8;
    SET_STATE(a, (void *)0x03000ef0);
    play(SOUNDS + 12 * 43);
}

// The message received by the +36 method.
typedef struct {
    uint8_t kind, pad[3];
    Rect area;                   // +4
    uint8_t direction, pad21[3]; // +20
    uint32_t scale;              // +24
    uintptr_t attack;            // +28
    const Actor *source;         // +32
    uint32_t result[3];          // +36
    const Actor *sender;         // +48
} Strike;

// 0800320A. Advances to an obstacle, or beyond the player of more "range" pixels.
int tick_dash(Dash *r, Actor *a) {
    if (r->done)
        return 1;
    Actor *target = FOCUS;
    if (!target)
        return 1;
    Rect before, after;
    ACTOR_BOX(&before, a);
    a->x256 += r->step.x;
    a->y256 += r->step.y;
    ACTOR_BOX(&after, a);
    MARK_OWN(a, &before, 1);
    if (!OWN_FREE(a, &after)) {
        a->x256 -= r->step.x;
        a->y256 -= r->step.y;
        MARK_OWN(a, &before, 0);
        return 1;
    }
    MARK_OWN(a, &after, 0);
    Point d;
    between(&d, a, target);
    if ((r->way.x * d.x + r->way.y * d.y) >> 8 < 0 && d.x * d.x + d.y * d.y > r->range * r->range) {
        r->done = 1;
        return 1;
    }
    if (r->hit)
        return 0;
    Strike s;
    s.source = s.sender = a;
    s.direction = a->direction;
    s.attack = 0x08028f28;
    s.scale = 1024;
    s.kind = 0;
    CALL(Box, 0x0801521d)(&s.area, a);
    s.area.top = (s.area.top + s.area.bottom) >> 1;
    if (CALL(Int3, method(target, 36))(target, 1, &s)) {
        r->hit = 1;
        play(SOUNDS + 12 * (random_below(3) + 34));
    }
    return 0;
}

// 08003388. Cut the sound of the load.
void end_dash(void) {
    CALL(void (*)(uintptr_t, uintptr_t, int, int), 0x080200ff)
    (ENGINE_SOUND, SOUNDS + 12 * 43, 64, 0);
}

// 080033A4. Speed and range come from the rule.
Dash *create_dash(const int32_t *rule) {
    Dash *r = ALLOCATE(sizeof *r);
    if (!r)
        return r;
    r->methods = 0x0802593c;
    r->speed = rule[3];
    r->range = rule[4];
    return r;
}

// 080030BC, 0800345A and 08003B82. Fixed objects in IWRAM.
void *shared_state_eec(void) { return (void *)0x03000eec; }
void *shared_state_ef4(void) { return (void *)0x03000ef4; }
void *shared_state_ef8(void) { return (void *)0x03000ef8; }

// --- Behaviours: one rule creates action, the other receives blows ---

typedef struct Rule Rule;
struct Rule {
    void *(*create)(const Rule *, Actor *);
    int (*receive)(const Rule *, Actor *, void *);
};
typedef struct {
    const Rule *action, *reaction;
} Behavior;
#define BEHAVIORS ((const Behavior *)0x08031f34)

// 080033D0 and 080033E4. Rule referring to numbered behaviour.
void *create_numbered(const int32_t *rule, Actor *a) {
    const Rule *next = BEHAVIORS[rule[3]].action;
    return next->create(next, a);
}

int receive_numbered(const int32_t *rule, Actor *a, void *hit) {
    const Rule *next = BEHAVIORS[rule[3]].reaction;
    return next->receive(next, a, hit);
}

// 080033FC and 08003416. The number comes from the enemy's record (+384, then +8).
void *create_from_kind(const void *rule, Actor *a) {
    (void)rule;
    const Rule *next = BEHAVIORS[((const int32_t *)a->controller)[2]].action;
    return next->create(next, a);
}

int receive_from_kind(const void *rule, Actor *a, void *hit) {
    (void)rule;
    const Rule *next = BEHAVIORS[((const int32_t *)a->controller)[2]].reaction;
    return next->receive(next, a, hit);
}

typedef struct {
    Actor *owner;
    int32_t depth;
    struct {
        void *instance;
        const Behavior *definition;
    } stack[5];
    int32_t pending; // +48
    void *retired[];
} Control;

static void tell(void *instance, unsigned offset, Actor *a) {
    CALL(void (*)(void *, Actor *), method(instance, offset))(instance, a);
}

// 08003492. Leaves and then releases all behaviors.
void destroy_control(Control *c, int release) {
    CALL(Void1, 0x08003465)(c);
    for (int i = 0; i < c->depth; i++) {
        tell(c->stack[i].instance, 8, c->owner);
        void *instance = c->stack[i].instance;
        CALL(Void1, method(instance, 12))(instance);
    }
    if (release)
        CALL(Void1, FREE)(c);
}

// 08003530. Five levels at most.
void push_behavior(Control *c, int number) {
    if (c->depth >= 5)
        return;
    const Behavior *next = BEHAVIORS + number;
    void *instance = next->action->create(next->action, c->owner);
    int depth = c->depth++;
    c->stack[depth].instance = instance;
    c->stack[depth].definition = next;
    tell(instance, 0, c->owner);
}

// 0800356C. The action is released at the following step.
void pop_behavior(Control *c) {
    int depth = --c->depth;
    tell(c->stack[depth].instance, 8, c->owner);
    c->retired[c->pending++] = c->stack[depth].instance;
}

// --- Marches ---

// 080035E8. Not at random; turn back against a wall. Always returns 0.
int tick_stroll(void *state, Actor *a) {
    (void)state;
    unsigned direction = random_below(64);
    if ((int)direction < 4)
        a->direction = direction;
    unsigned variant = random_below(3);
    const Point *step = (const Point *)0x08028ea8 + 3 * a->direction + variant;
    Point next = {a->x256 + step->x, a->y256 + step->y};
    if (CALL(int (*)(const void *, const Point *, const uint8_t *), 0x0800517d)(WORLD, &next,
                                                                                a->size)) {
        a->x256 = next.x;
        a->y256 = next.y;
    } else {
        a->direction ^= 1;
    }
    return 0;
}

// 08003658
Object *create_stroll(const void *rule, Actor *a) {
    (void)rule;
    change_state(a, 1);
    Object *o = ALLOCATE(sizeof *o);
    if (o)
        o->methods = 0x08024d30;
    return o;
}

typedef struct {
    uint32_t zero;
    Point16 to;     // +4: arrival, in pixels
    uint16_t speed; // +8: in 1/256 of pixel per image
} Route;

typedef struct {
    uintptr_t methods;
    int32_t dx, dy;    // +4: not
    Point16 to;        // +12
    uint16_t steps;    // +16
    uint8_t direction; // +18
} Path;

// 08003680. Straight line travel; the length comes from the longest axis.
Path *init_path(Path *p, const Route *route, Actor *a) {
    p->methods = 0x08024460;
    int32_t dx = (route->to.x << 8) - a->x256, dy = (route->to.y << 8) - a->y256;
    int32_t x = absolute(dx), y = absolute(dy), far;
    p->to = route->to;
    if (x >= y) {
        far = x;
        p->direction = dx >= 0 ? 3 : 2;
    } else {
        far = y;
        p->direction = dy >= 0 ? 0 : 1;
    }
    p->steps = DIVIDE(route->speed, far << 8) >> 8;
    a->direction = p->direction;
    if (p->steps) {
        int32_t steps = p->steps << 8;
        p->dx = DIVIDE(steps, dx << 8);
        p->dy = DIVIDE(steps, dy << 8);
    } else {
        p->dx = p->dy = 0;
        p->steps = 1;
    }
    return p;
}

static void arrive(Actor *a, const Path *p) {
    a->x256 = p->to.x << 8;
    a->y256 = p->to.y << 8;
}

static void step_back(Actor *a, const Path *p) {
    a->x256 -= p->dx;
    a->y256 -= p->dy;
}

// 0800379C. One step; the actor waits if the player or an obstacle hinders him.
int tick_careful_path(Path *p, Actor *a) {
    Rect before, after, r;
    ACTOR_BOX(&before, a);
    a->x256 += p->dx;
    a->y256 += p->dy;
    ACTOR_BOX(&after, a);
    if (FOCUS) {
        CALL(Box, 0x0801599b)(&r, FOCUS);
        if (overlap(&r, &before) || overlap(&r, &after)) {
            step_back(a, p);
            return 0;
        }
    }
    mark_both(&before, 1);
    if (!CELLS_FREE(&after, WORLD->solid)) {
        mark_both(&before, 0);
        need_state(a, 0);
        step_back(a, p);
        return 0;
    }
    need_state(a, 1);
    a->direction = p->direction;
    mark_both(&after, 0);
    if (--p->steps)
        return 0;
    ACTOR_BOX(&r, a);
    mark_both(&r, 1);
    arrive(a, p);
    ACTOR_BOX(&r, a);
    mark_both(&r, 0);
    return 1;
}

// 08003964. The same step for an enemy, regardless of the player.
int tick_enemy_path(Path *p, Actor *a) {
    Rect before, after;
    ACTOR_BOX(&before, a);
    a->x256 += p->dx;
    a->y256 += p->dy;
    ACTOR_BOX(&after, a);
    MARK_OWN(a, &before, 1);
    if (!OWN_FREE(a, &after)) {
        MARK_OWN(a, &before, 0);
        need_state(a, 0);
        step_back(a, p);
        return 0;
    }
    need_state(a, 1);
    a->direction = p->direction;
    MARK_OWN(a, &after, 0);
    if (--p->steps)
        return 0;
    MARK_ACTOR(a, 1);
    arrive(a, p);
    MARK_ACTOR(a, 0);
    return 1;
}

// 08003A58. Contract journey (statement 1).
Path *create_walk_path(const Route *route, Actor *a) {
    Path *p = ALLOCATE(20);
    if (!p)
        return p;
    init_path(p, route, a);
    p->methods = 0x080254fc;
    change_state(a, 1);
    return p;
}

// 08003A8C. Accrued journey (statement 12, requested after statement 1).
Path *create_run_path(const Route *route, Actor *a) {
    Path *p = create_walk_path(route, a);
    if (!p)
        return p;
    p->methods = 0x080252bc;
    change_state(a, 12);
    return p;
}

// 08003AD2 and 08003AF8. Travels of 0800379C and 08003964; only the second changes the state.
Path *create_careful_path(const Route *route, Actor *a) {
    Path *p = ALLOCATE(20);
    if (!p)
        return p;
    init_path(p, route, a);
    p->methods = 0x080252cc;
    return p;
}

Path *create_enemy_path(const Route *route, Actor *a) {
    Path *p = create_walk_path(route, a);
    if (p)
        p->methods = 0x080250c4;
    return p;
}

typedef struct {
    uintptr_t methods;
    int16_t left;
} Countdown;
typedef struct {
    uint32_t create;
    int16_t delay;
    uint8_t direction;
} CountdownRule;

// 08003B3C. True once the account has passed under zero.
int countdown_done(Countdown *c) { return --c->left < 0; }

// 08003B4A. At rest, turned as the rule says.
Countdown *create_countdown(const CountdownRule *rule, Actor *a) {
    change_state(a, 0);
    a->direction = rule->direction;
    int delay = rule->delay;
    Countdown *c = ALLOCATE(sizeof *c);
    if (c) {
        c->methods = 0x08025f6c;
        c->left = delay;
    }
    return c;
}

// 08003B7C, 08003B7E.
void ignore_begin(void) {}
int never_done(void) { return 0; }

// --- Walk at random, one box of at least 8 pixels at a time ---

typedef struct {
    uintptr_t methods;
    uint8_t direction, distance; // +4, +5: length of the journey in pixels
    int32_t left, steps;         // +8: not remaining, +12: not by route
    uint32_t chance;             // +16: on 65536, in each image
    int32_t speed;               // +20
    Point step, end;             // +24, +32
    Rect from, ahead;            // +40 : starting right-of-way, +56 : boxes to be taken
} Wander;

typedef struct {
    Wander base;
    Rect limit;
} BoundWander; // +72
typedef struct {
    uint32_t zero;
    int32_t speed;
    uint16_t limit[4];
} WanderRule;

// 08003B8C
Wander *init_wander(Wander *w, int32_t speed) {
    w->methods = 0x08024470;
    int32_t distance = (speed * 32 + 0x7ff) & ~0x7ff;
    w->distance = distance >> 8;
    w->speed = speed;
    w->steps = DIVIDE(speed, distance + speed - 1);
    w->left = 0;
    w->chance = speed << 4;
    return w;
}

static void wander_event(Wander *w, unsigned offset, Actor *a) {
    CALL(void (*)(Wander *, Actor *), method(w, offset))(w, a);
}

// 08003BBC. Methods: +16 journey permitted, +20 arrival, +24 on, +28 stop.
int tick_wander(Wander *w, Actor *a) {
    if (!w->left) {
        if (!CALL(int (*)(uint32_t), 0x080218df)(w->chance))
            return 0;
        ACTOR_BOX(&w->from, a);
        unsigned direction = random_below(5);
        if (direction < 4)
            a->direction = direction;
        CALL(void (*)(Point *, const Actor *), 0x0801517f)(&w->end, a);
        int32_t sign = 1, distance = w->distance, speed = w->speed;
        direction = a->direction;
        if (direction < 4) {
            if (direction == 1 || direction == 2)
                sign = -1;
            speed *= sign;
            Rect r = w->from;
            if (direction < 2) {
                w->step = (Point){0, speed};
                w->end.y += distance * sign;
                if (sign > 0)
                    r.top = r.bottom, r.bottom += distance;
                else
                    r.bottom = r.top, r.top -= distance;
            } else {
                w->step = (Point){speed, 0};
                w->end.x += distance * sign;
                if (sign > 0)
                    r.left = r.right, r.right += distance;
                else
                    r.right = r.left, r.left -= distance;
            }
            w->ahead = r;
        }
        if (!CALL(int (*)(Wander *, Actor *), method(w, 16))(w, a))
            return 0;
        w->left = w->steps;
        w->direction = a->direction;
        wander_event(w, 24, a);
        if (!w->left)
            return 0;
    }
    a->x256 += w->step.x;
    a->y256 += w->step.y;
    a->direction = w->direction;
    if (--w->left) {
        wander_event(w, 24, a);
    } else {
        a->x256 = w->end.x << 8;
        a->y256 = w->end.y << 8;
        wander_event(w, 20, a);
        wander_event(w, 28, a);
    }
    return 0;
}

// 08003D22. Interrupted on the way: same method as when you arrived.
void end_wander(Wander *w, Actor *a) {
    if (w->left)
        wander_event(w, 20, a);
}

// 08003434 and 08003D36, and then 08003D5C.
void need_walk(void *state, Actor *a) {
    (void)state;
    need_state(a, 1);
}

void need_rest(void *state, Actor *a) {
    (void)state;
    need_state(a, 0);
}

// 08003D82
int wander_free(const Wander *w) { return CELLS_FREE(&w->ahead, WORLD->solid); }

static BoundWander *make_bound(BoundWander *w, const WanderRule *rule, uintptr_t methods) {
    if (!w) {
        w = ALLOCATE(sizeof *w);
        if (!w)
            return w;
    }
    init_wander(&w->base, rule->speed);
    w->base.methods = methods;
    w->limit = (Rect){rule->limit[0], rule->limit[1], rule->limit[2], rule->limit[3]};
    return w;
}

// 08003D92. Walk in a rectangle, eight times more often en route.
BoundWander *create_bound_wander(BoundWander *w, const WanderRule *rule) {
    w = make_bound(w, rule, 0x08026080);
    if (w)
        w->base.chance *= 8;
    return w;
}

// 08003EE0, 08003F8A and 0800404A. The one that avoids the player, the one of an enemy, and
// the first with rest.
BoundWander *create_shy_bound_wander(BoundWander *w, const WanderRule *rule) {
    return make_bound(w, rule, 0x08025f7c);
}

BoundWander *create_enemy_bound_wander(BoundWander *w, const WanderRule *rule) {
    return make_bound(w, rule, 0x08025dd8);
}

BoundWander *start_shy_bound_wander(const WanderRule *rule, Actor *a) {
    change_state(a, 0);
    return create_shy_bound_wander(0, rule);
}

// 08004018. The same without rectangle.
Wander *start_shy_wander(const WanderRule *rule, Actor *a) {
    change_state(a, 0);
    Wander *w = ALLOCATE(sizeof *w);
    if (!w)
        return w;
    init_wander(w, rule->speed);
    w->methods = 0x080252dc;
    return w;
}

static int inside(const BoundWander *w) {
    const Rect *r = &w->base.ahead;
    return w->limit.left <= r->left && w->limit.top <= r->top && w->limit.right >= r->right &&
           w->limit.bottom >= r->bottom;
}

// 08003DCE
int bound_wander_free(const BoundWander *w) { return inside(w) && wander_free(&w->base); }

// 08003E14. Reserve the boxes in front of the actor, unless the player occupies them.
int wander_take(const Wander *w) {
    Rect r;
    if (FOCUS) {
        CALL(Box, 0x0801599b)(&r, FOCUS);
        if (overlap(&r, &w->ahead))
            return 0;
    }
    mark_both(&w->from, 1);
    int free = wander_free(w);
    mark_both(free ? &w->ahead : &w->from, 0);
    return free;
}

// 08003E9C. Upon arrival, the actor only retains his hold.
void wander_settle(const Wander *w, Actor *a) {
    Rect r;
    mark_both(&w->ahead, 1);
    ACTOR_BOX(&r, a);
    mark_both(&r, 0);
}

// 08003F16
int bound_wander_take(const BoundWander *w) { return inside(w) && wander_take(&w->base); }

// 08003F3C, 08003F70 and 08003FC0. The same for an enemy.
int enemy_wander_take(const Wander *w, Actor *a) {
    MARK_OWN(a, &w->from, 1);
    int free = OWN_FREE(a, &w->ahead);
    MARK_OWN(a, free ? &w->ahead : &w->from, 0);
    return free;
}

void enemy_wander_settle(const Wander *w, Actor *a) {
    MARK_OWN(a, &w->ahead, 1);
    MARK_ACTOR(a, 0);
}

int enemy_bound_wander_take(const BoundWander *w, Actor *a) {
    return inside(w) && enemy_wander_take(&w->base, a);
}

// --- Animated tiles of the decor ---

typedef struct {
    uint8_t count, pad[3];
    const uint32_t *images[];
} TileAnimation;
typedef struct {
    int16_t image, delay;
    const TileAnimation *animation;
} AnimatedTile;
typedef struct {
    int32_t count;
    AnimatedTile items[];
} AnimatedTiles;
typedef struct {
    uint8_t pad[12];
    int32_t count; // +12
    const TileAnimation *const *animations;
    uint8_t pad20[52];
    const uint32_t *tiles;        // +72: tile numbers, compressed in differences
    const uint32_t *const *pages; // +76 : pages of 256 tiles, compressed
} TileSheet;
#define DRAW_TILE CALL(void (*)(AnimatedTile *), 0x08005f9b)
#define UNPACK_TO CALL(void (*)(const void *, void *), UNPACK)

// 08006012. The first deadlines are shifted from one image.
AnimatedTiles *init_animated_tiles(AnimatedTiles *t, const TileSheet *sheet) {
    t->count = 0;
    for (int i = 0; i < sheet->count; i++) {
        AnimatedTile *item = &t->items[t->count++];
        item->animation = sheet->animations[i];
        item->image = 0;
        item->delay = i + 1;
    }
    return t;
}

// 08006044. Copying the card tiles to video memory, page by page.
__attribute__((optimize("O2"))) void load_map_tiles(AnimatedTiles *t, const TileSheet *sheet) {
    uint16_t numbers[896];
    int count = (int32_t)sheet->tiles[1] / 2;
    UNPACK_TO(sheet->tiles, numbers);
    unsigned last = numbers[0];
    for (int i = 1; i < count; i++)
        numbers[i] = last = (uint16_t)(numbers[i] + last + 1);
    uint8_t *page = ALLOCATE(0x4000);
    uint32_t target = 0x06000000;
    const uint16_t *next = numbers, *end = numbers + count;
    while (next < end) {
        unsigned number = *next >> 8;
        UNPACK_TO(sheet->pages[number], page);
        do {
            DMA3[0] = (uintptr_t)page + (*next & 255) * 64;
            DMA3[1] = target;
            DMA3[2] = 0x84000010;
            target += 64;
        } while (++next < end && *next >> 8 == number);
    }
    CALL(Void1, FREE)(page);
    for (int i = 0; i < t->count; i++)
        DRAW_TILE(&t->items[i]);
}

// 0800613E. An image of all animated tiles.
__attribute__((optimize("O2"))) void tick_animated_tiles(AnimatedTiles *t) {
    AnimatedTile *item = t->items;
    for (int left = t->count; left > 0; left--, item++) {
        int delay = (uint16_t)item->delay - 1;
        item->delay = delay;
        if (delay)
            continue;
        const TileAnimation *animation = item->animation;
        int image = (int16_t)(item->image + 1);
        if (image >= animation->count)
            image = 0;
        item->image = image;
        item->delay = *animation->images[image];
        DRAW_TILE(item);
    }
}

// 080061A0 and 080061A2.
void ignore_tick(void) {}
void ignore_end(void) {}

// 080061A4. Object without data, including +4 and +8 methods.
Object *create_idle_object(void) {
    Object *o = ALLOCATE(sizeof *o);
    if (o)
        o->methods = 0x08023da0;
    return o;
}

// --- Player's States ---

// Stats.unknown8: character form; Party.countdown: increased during two poses.
#define TEAM ((Party *)PARTY)

// Character forms: 20 bytes each (0802A4E8).
typedef struct {
    uint8_t flags, sheet, pad[2];
    uint8_t up, down; // +4, +5: forms follow and previous
    uint8_t pad6[10];
    void *object; // +16
} Form;
#define FORMS ((const Form *)MEMBERS)

static void form_event(const Form *f, unsigned offset) {
    CALL(Void1, method(f->object, offset))(f->object);
}

// 08012456. Fall: loses bonuses, and the form if it is temporary.
void begin_fall(void *state, Actor *a) {
    CALL(void (*)(void *, Actor *), 0x08011c7d)(state, a);
    a->modifiers[0] = 0;
    a->modifiers[1] = 0;
    Stats *m = &TEAM->roster[TEAM->active];
    if (FORMS[m->unknown8].flags & 1) {
        form_event(&FORMS[m->unknown8], 12);
        m->unknown8 = FORMS[m->unknown8].down;
    }
}

// 080126A6. Advances by half a pixel in the direction looked.
void push_forward(void *state, Actor *a) {
    (void)state;
    const Point *step = (const Point *)0x0802c9fc + a->direction;
    a->x256 += step->x;
    a->y256 += step->y;
}

// 08012720. Switch to the next (up) or previous form.
void change_form(Actor *a, int up) {
    Stats *m = &TEAM->roster[TEAM->active];
    const Form *f = &FORMS[m->unknown8];
    form_event(f, 12);
    m->unknown8 = up ? f->up : f->down;
    a->sheet = CALL(const uint8_t *(*)(int), 0x080061bd)(FORMS[m->unknown8].sheet);
    change_state(a, 0);
    CALL(Void1, 0x08015787)(a);
    form_event(&FORMS[TEAM->roster[TEAM->active].unknown8], 8);
}

typedef struct {
    Point from, speed;
    int32_t bytes, image;
} Spark;

// 08012860. Three shrapnel in the sixteenth picture.
void tick_three_shots(void *state, Actor *a) {
    (void)state;
    unsigned timer = ++a->timer;
    if (timer > 48) {
        change_state(a, 0);
        return;
    }
    if (timer >= 32)
        return;
    a->frame = timer >> 4;
    if (timer != 16)
        return;
    const Spark *s = (const Spark *)0x0802ca34 + 3 * a->direction;
    for (int i = 0; i < 3; i++, s++) {
        Point p;
        CALL(void (*)(Point *, const Actor *), 0x0801517f)(&p, a);
        p.x += s->from.x;
        p.y += s->from.y;
        CALL(void (*)(const Point *, int, Actor *, const Point *, int), 0x080197bb)
        (&p, s->image, a, &s->speed, s->bytes);
    }
    play(SOUNDS + 12 * (random_below(2) + 13));
}

// 08012A3E and 08012B3C.
void ignore_12a3e(void) {}
void ignore_12b3c(void) {}

// 08012F70, 08012FAC and 08012FBE. Sound setting that increases the meter of the group.
void begin_charge_pose(void *state, Actor *a) {
    play(SOUNDS + 12 * 55);
    CALL(void (*)(void *, Actor *), 0x08011cd1)(state, a);
}

void tick_charge_pose(void *state, Actor *a) {
    TEAM->countdown += 8;
    CALL(void (*)(void *, Actor *), 0x08011ce3)(state, a);
}

void stop_charge_sound(void) {
    CALL(void (*)(uintptr_t, uintptr_t), 0x080200d3)(ENGINE_SOUND, SOUNDS + 12 * 55);
}

// 08012FD6. Sixty-four images, then the +20 method of the state.
void tick_form_pose(Object *state, Actor *a) {
    if (++a->timer >= 64) {
        CALL(void (*)(void *, Actor *), method(state, 20))(state, a);
        return;
    }
    TEAM->countdown += 20;
    a->frame = a->timer >> 4;
}

// 08013004
void end_form_pose(void *state, Actor *a) {
    (void)state;
    play(SOUNDS + 12 * 23);
    change_form(a, 1);
}

// --- Effects launched by scripts: grouped, or played immediately ---

static void play_effects(void) { CALL(Void1, 0x0801f7a5)(CALL(void *(*)(void *), 0x08010f89)(0)); }

// 08013AC2, 08013AC8
void begin_effect_group(int32_t *group) { *group = 1; }

void end_effect_group(int32_t *group) {
    play_effects();
    *group = 0;
}

// 08013ADC. Adds effect at the end of the actor chain.
void add_effect(const int32_t *group, Effect *effect, Actor *a) {
    if (!effect)
        return;
    Effect **link = &a->child;
    while (*link)
        link = &(*link)->next;
    *link = effect;
    if (!*group)
        play_effects();
}

// 0801528A. Departure of a shot: edge of the shot box, or position of the actor down.
void shot_origin(Point *out, const Actor *a) {
    Rect r;
    CALL(Box, 0x0801521d)(&r, a);
    int32_t x = (r.left + r.right) >> 1, y = (r.top + r.bottom) >> 1;
    switch (a->direction) {
    case 0:
        y = a->y256 >> 8;
        break;
    case 1:
        break;
    case 2:
        x = r.left;
        break;
    case 3:
        x = r.right;
        break;
    default: {
        int32_t swap = x;
        x = y;
        y = swap;
    } // like ROM
    }
    out->x = x;
    out->y = y;
}
