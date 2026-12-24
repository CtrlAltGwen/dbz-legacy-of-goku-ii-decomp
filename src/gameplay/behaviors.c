// Actions of the behaviors of actors (08001B98 to 08003013). A rule, in ROM, describes an
// action: its method creates the object, receives responds to a blow. L is: +0 at the beginning,
// +4 at each image (not zero: finished), +8 at the output, +12 destruction.
#include "actor_types.h"
#include <stddef.h>

typedef struct {
    uintptr_t methods;
} Object;

typedef struct Rule Rule;
struct Rule {
    void *(*create)(const Rule *, Actor *);
    int (*receive)(const Rule *, Actor *, void *hit);
    void (*visit)(const Rule *, Actor *);
    uint32_t argument;      // +12: value, or number of girls rules
    const Rule *children[]; // +16
};

// Action at a value: speed, sound number, count or date.
typedef struct {
    uintptr_t methods;
    uint32_t value;
} ValueAction;

// Two actions depending on the player's position.
typedef struct {
    uintptr_t methods;
    int32_t reach;      // +4: distance to square
    Object *near, *far; // +8, +12
    int32_t outside;    // +16 : 1 if far is in progress
} RangeAction;

typedef struct {
    uintptr_t methods;
    int32_t index, count;
    Object *items[];
} SequenceAction;
typedef struct {
    uintptr_t methods;
    int32_t count;
    Object *items[];
} GroupAction;

// Loads to the player's position at the start.
typedef struct {
    uintptr_t methods;
    int32_t speed, reach, done; // +4, +8, +12
    Point unit, velocity;       // +16, +24
} RushAction;
_Static_assert(sizeof(RushAction) == 32, "RushAction");

typedef struct {
    uintptr_t methods;
    uint8_t count, pad[3]; // +4
    Point home;            // +8
} ShakeState;

typedef struct {
    uintptr_t methods;
    uint8_t timer, step, pad[2];
} Pulse;
typedef struct {
    uintptr_t methods;
    int32_t dx, dy;
} LaunchState;

// Read by 0801452C: the result is critical, gross damage, final damage.
typedef struct {
    uint8_t direction, pad[3];
    int32_t scale;
    uintptr_t attack;
    const Actor *source;
    int32_t result[3];
} Hit;

// Hit sent by +36 method.
typedef struct {
    uint8_t kind, pad[3];
    Rect area;                   // +4
    uint8_t direction, pad21[3]; // +20
    int32_t scale;               // +24
    uintptr_t attack;            // +28
    const Actor *source;         // +32
    uint32_t unused[3];
    const Actor *sender; // +48
} Strike;
_Static_assert(offsetof(Strike, sender) == 48, "Strike");

// Common objects, in RAM; only one copy of each.
#define FACE_RULE_ACTION ((void *)0x03000ea8)
#define PAUSE_STATE ((void *)0x03000eac)
#define PAUSE_ACTION ((void *)0x03000eb0)
#define REST_ACTION ((void *)0x03000eb4)
#define PATH_ACTION ((void *)0x03000eb8)
#define PULSE_ACTION ((void *)0x03000ebc)
#define POP_ACTION ((void *)0x03000ec0)
#define DEATH_ACTION ((void *)0x03000ec4)
#define IDLE_ACTION ((void *)0x03000ec8)
#define DONE_ACTION ((void *)0x03000ecc)
#define RUSH_STATE ((void *)0x03000ed0)
#define HELD_STATE ((void *)0x03000ed8)
#define HOLD_STATE ((void *)0x03000edc)
#define HOLD_ACTION ((void *)0x03000ee0)
#define THROW_STATE ((void *)0x03000ee4)
#define THROW_ACTION ((void *)0x03000ee8)

#define CLOCK (*(const uint32_t *)0x03000e20)
#define PRESSED (*(const uint16_t *)0x030022b0)
#define MANAGER 0x030013b0u
#define MIXER 0x03002c80u
#define SOUND(n) (0x084b8658u + 12 * (n))
#define ATTACK 0x08028f28u
#define PULSE_METHODS 0x08024ee0u
#define FLASH_METHODS 0x08024eb8u

static inline void notify(void *object, Actor *a, unsigned offset) {
    CALL(Void2, method(object, offset))(object, (uintptr_t)a);
}
static inline int advance(void *object, Actor *a) {
    return CALL(Int2, method(object, 4))(object, (uintptr_t)a);
}
static inline void enter(Actor *a, unsigned state) { CALL(Void2, method(a, 40))(a, state); }
static inline int in(Actor *a, unsigned state) { return CALL(Int2, method(a, 44))(a, state); }
static inline void *alloc(unsigned bytes) { return CALL(void *(*)(unsigned), ALLOC)(bytes); }
static inline unsigned below(unsigned n) { return CALL(unsigned (*)(unsigned), RANDOM_BELOW)(n); }
static inline void set_state_of(Actor *a, void *state) {
    CALL(Void2, 0x08014651)(a, (uintptr_t)state);
}
static inline void set_motion_of(Actor *a, void *motion) {
    CALL(Void2, 0x08014677)(a, (uintptr_t)motion);
}
static inline void reset_motion_of(Actor *a) { CALL(Void1, 0x080146d1)(a); }
static inline void bounds(Rect *r, const Actor *a) { CALL(Box, ACTOR_BOUNDS)(r, a); }
static inline void hit_area(Rect *r, const Actor *a) { CALL(Box, 0x0801521d)(r, a); }
static inline void occupy(Actor *a, unsigned free) { CALL(Void2, 0x08014cb9)(a, free); }
static inline int room(void) { return CALL(int (*)(uintptr_t), 0x0801e581)(MANAGER); }
static inline void add(void *object) {
    CALL(void (*)(uintptr_t, void *), 0x0801e0c9)(MANAGER, object);
}
static inline int strike(Actor *a, int type, Strike *m) {
    return CALL(Int3, method(a, 36))(a, type, m);
}
static inline int magnitude(int v) { return v < 0 ? -v : v; }

static inline void play(unsigned n, int volume) {
    CALL(void (*)(uintptr_t, uintptr_t, int, int), PLAY_SOUND)(MIXER, SOUND(n), volume, 0);
}

static Point center(const Actor *a) {
    Rect r;
    bounds(&r, a);
    return (Point){(r.left + r.right) >> 1, (r.top + r.bottom) >> 1};
}

// Distance from the centres, from the first actor to the second.
static Point gap(const Actor *from, const Actor *to) {
    Point b = center(to), a = center(from);
    return (Point){b.x - a.x, b.y - a.y};
}

static inline int square(Point p) { return p.x * p.x + p.y * p.y; }

static void *value_action(uintptr_t methods, uint32_t value) {
    ValueAction *o = alloc(8);
    if (o)
        *o = (ValueAction){methods, value};
    return o;
}

// Common part of the status entries: counter, priority, image and line animations of the file.
static inline void pose(Actor *a, unsigned timer, unsigned frame, unsigned row) {
    a->timer = timer;
    a->flags = 40;
    a->frame = frame;
    a->animations = (const Frame *const *)(a->sheet + row);
}

static Pulse *new_motion(uintptr_t methods, unsigned timer) {
    Pulse *o = alloc(8);
    if (o) {
        o->methods = methods;
        o->timer = timer;
    }
    return o;
}

// 08001B98. Move forward on the axis where the deviation is the smallest, until aligned
// to less than 3 pixels.
int tick_align(const ValueAction *o, Actor *a) {
    if (!FOCUS)
        return 0;
    Point d = gap(a, FOCUS), step = {0, 0};
    int speed = o->value, x = magnitude(d.x), y = magnitude(d.y);
    int upright = x > y, aligned = (upright ? y : x) < 3;
    if (aligned) {
        if (in(a, 1))
            enter(a, 0);
        a->direction = upright ? (d.x > 0 ? 3 : 2) : (d.y > 0 ? 0 : 1);
        return 1;
    }
    if (upright) {
        a->direction = d.y > 0 ? 0 : 1;
        step.y = d.y > 0 ? speed : -speed;
    } else {
        a->direction = d.x > 0 ? 3 : 2;
        step.x = d.x > 0 ? speed : -speed;
    }
    occupy(a, 1);
    Point next = {a->x256 + step.x, a->y256 + step.y};
    int free = CALL(int (*)(Actor *, const Point *), 0x08014e07)(a, &next);
    if (free) {
        if (!in(a, 1))
            enter(a, 1);
        a->x256 = next.x;
        a->y256 = next.y;
    } else if (in(a, 1)) {
        enter(a, 0);
    }
    occupy(a, 0);
    return !free;
}

// 08001D56
void *create_align(const Rule *r, Actor *a) {
    (void)a;
    return value_action(0x08024214, r->argument);
}

// Turns the actor towards the player (08014098). The ROM then destroys
// a following effect, here still absent.
static inline void face_focus(Actor *a) {
    struct {
        uintptr_t methods;
        Effect *next;
        const Actor *target;
    } effect = {0x08024f08, 0, FOCUS};
    CALL(Void2, 0x08014099)(&effect, (uintptr_t)a);
}

// 08001D74
int tick_face(void *o, Actor *a) {
    (void)o;
    face_focus(a);
    return 1;
}

// 08001DAA
void *create_face(const Rule *r, Actor *a) {
    (void)r;
    (void)a;
    return FACE_RULE_ACTION;
}

// 08001DAE
int receive_face(const Rule *r, Actor *a, void *hit) {
    (void)r;
    (void)hit;
    face_focus(a);
    return 0;
}

// 08001DF4
void begin_pause(void *o, Actor *a) {
    (void)o;
    set_state_of(a, PAUSE_STATE);
    reset_motion_of(a);
}

// 08001E08, 08001E2E, 08001ECC, 080023CC, 08002A24. Action finished from the first image.
int action_done(void) { return 1; }

// 08001E0C
void *create_pause(const Rule *r, Actor *a) {
    (void)r;
    (void)a;
    return PAUSE_ACTION;
}

// 08001E12
int receive_pause(const Rule *r, Actor *a, void *hit) {
    (void)r;
    (void)hit;
    set_state_of(a, PAUSE_STATE);
    return 0;
}

// 08001E24
void begin_rest_motion(void *o, Actor *a) {
    (void)o;
    reset_motion_of(a);
}

// 08001E32
void *create_rest_motion(const Rule *r, Actor *a) {
    (void)r;
    (void)a;
    return REST_ACTION;
}

// 08001E36
int receive_rest_motion(const Rule *r, Actor *a, void *hit) {
    (void)r;
    (void)hit;
    reset_motion_of(a);
    return 0;
}

// Next steps are arranged in the actor: step in progress, then number and table.
#define PATH(a) ((void **)((uint8_t *)(a) + 400))

// 08001E48
int tick_path(void *o, Actor *a) {
    (void)o;
    CALL(Void2, 0x08004247)(PATH(a), (uintptr_t)a);
    return 0;
}

// 08001E58
void end_path(void *o, Actor *a) {
    (void)o;
    void *step = *PATH(a);
    if (step)
        notify(step, a, 12);
}

// 08001E70
void *create_path(const Rule *r, Actor *a) {
    (void)r;
    (void)a;
    return PATH_ACTION;
}

// 08001E90
void *create_wait(const Rule *r, Actor *a) {
    (void)a;
    return value_action(0x0802407c, r->argument);
}

// 08001EAC
void begin_sound(const ValueAction *o, Actor *a) {
    (void)a;
    play(o->value, 64);
}

// 08001ED0
void *create_sound(const Rule *r, Actor *a) {
    (void)a;
    return value_action(0x080249e4, r->argument);
}

// 08001EE6
int receive_sound(const Rule *r, Actor *a, void *hit) {
    (void)a;
    (void)hit;
    play(r->argument, 64);
    return 0;
}

// 08001F08
void visit_sound(const Rule *r, Actor *a) {
    (void)a;
    play(r->argument, 64);
}

static inline void destroy(void *object) { CALL(Void1, method(object, 12))(object); }

static inline void free_range(RangeAction *o, int release, uintptr_t methods) {
    o->methods = methods;
    destroy(o->near);
    destroy(o->far);
    if (release)
        CALL(Void1, FREE)(o);
}

static inline RangeAction *init_range(RangeAction *o, int32_t reach, void *near, void *far,
                                      uintptr_t methods) {
    if (!o && !(o = alloc(20)))
        return 0;
    *o = (RangeAction){methods, reach, near, far, 1};
    return o;
}

// Girls' actions are created before the object, even if the place is missing.
static RangeAction *make_range(const Rule *r, Actor *a, uintptr_t methods) {
    int32_t reach = r->argument;
    void *near = r->children[0]->create(r->children[0], a);
    void *far = r->children[1]->create(r->children[1], a);
    return init_range(0, reach, near, far, methods);
}

static int switch_range(RangeAction *o, Actor *a, int outside) {
    Object *now = outside ? o->far : o->near;
    if (o->outside != outside) {
        o->outside = outside;
        notify(outside ? o->near : o->far, a, 8);
        notify(outside ? o->far : o->near, a, 0);
        now = outside ? o->far : o->near;
    }
    return advance(now, a);
}

// 08001F38
void free_distance(RangeAction *o, int release) { free_range(o, release, 0x080245f8); }

// 08001F66
RangeAction *init_distance(RangeAction *o, int32_t reach, void *near, void *far) {
    return init_range(o, reach, near, far, 0x080245f8);
}

static inline int beyond(const Actor *a, int32_t reach) {
    return !FOCUS || square(gap(a, FOCUS)) > reach;
}

// 08001F88. The ROM measures distance, but always starts with the near action.
void begin_distance(RangeAction *o, Actor *a) {
    o->outside = 0;
    notify(o->near, a, 0);
}

// 08002002
int tick_distance(RangeAction *o, Actor *a) { return switch_range(o, a, beyond(a, o->reach)); }

// 080020DC and 08002352
void end_range(RangeAction *o, Actor *a) { notify(o->outside ? o->far : o->near, a, 8); }

// 080020F6
void *create_distance(const Rule *r, Actor *a) { return make_range(r, a, 0x080245f8); }

// 0800212E
int receive_distance(const Rule *r, Actor *a, void *hit) {
    const Rule *child = r->children[beyond(a, r->argument)];
    return child->receive(child, a, hit);
}

// 080021A4
void free_behind(RangeAction *o, int release) { free_range(o, release, 0x080254c4); }

// 080021D2
RangeAction *init_behind(RangeAction *o, int32_t reach, void *near, void *far) {
    return init_range(o, reach, near, far, 0x080254c4);
}

// 080021F4. 0 if the player is within range without the actor turning his back.
int behind_or_far(const RangeAction *o, const Actor *a) {
    if (!FOCUS)
        return 1;
    Point d = gap(a, FOCUS);
    if (square(d) > o->reach)
        return 1;
    int away = magnitude(d.x) >= magnitude(d.y) ? (d.x < 0 ? 3 : 2) : (d.y < 0 ? 0 : 1);
    return a->direction == away;
}

// 080022A8
void begin_behind(RangeAction *o, Actor *a) {
    o->outside = behind_or_far(o, a);
    notify(o->outside ? o->far : o->near, a, 0);
}

// 080022CC
int tick_behind(RangeAction *o, Actor *a) { return switch_range(o, a, behind_or_far(o, a)); }

// 0800236C
void *create_behind(const Rule *r, Actor *a) { return make_range(r, a, 0x080254c4); }

// 080023AC
void begin_pulse(void *o, Actor *a) {
    (void)o;
    set_motion_of(a, new_motion(PULSE_METHODS, 0));
}

// 080023D0
void *create_pulse(const Rule *r, Actor *a) {
    (void)r;
    (void)a;
    return PULSE_ACTION;
}

// 080023D4
int receive_pulse(const Rule *r, Actor *a, void *hit) {
    (void)r;
    (void)hit;
    set_motion_of(a, new_motion(PULSE_METHODS, 0));
    return 0;
}

// Removes the behavior at the top of the controller stack (0800356C).
static inline void pop(Actor *a) { CALL(Void1, 0x0800356d)((uint8_t *)a + 412); }

// 08002400
int tick_pop(void *o, Actor *a) {
    (void)o;
    pop(a);
    return 0;
}

// 08002410
void *create_pop(const Rule *r, Actor *a) {
    (void)r;
    (void)a;
    return POP_ACTION;
}

// 08002414
int receive_pop(const Rule *r, Actor *a, void *hit) {
    (void)r;
    (void)hit;
    pop(a);
    return 1;
}

// 08002424
void visit_pop(const Rule *r, Actor *a) {
    (void)r;
    pop(a);
}

// 08002438
void free_sequence(SequenceAction *o, int release) {
    o->methods = 0x08024c8c;
    for (int i = 0; i < o->count; ++i)
        destroy(o->items[i]);
    if (release)
        CALL(Void1, FREE)(o);
}

// 0800246E. The number is reread after each creation, as in the ROM.
SequenceAction *init_sequence(SequenceAction *o, const Rule *r, Actor *a) {
    o->methods = 0x08024c8c;
    o->index = 0;
    o->count = r->argument;
    for (int i = 0; i < o->count; ++i)
        o->items[i] = r->children[i]->create(r->children[i], a);
    return o;
}

// 0800253A
void *create_sequence(const Rule *r, Actor *a) {
    SequenceAction *o = alloc(4 * r->argument + 16);
    return o ? init_sequence(o, r, a) : 0;
}

// 080025B8
void visit_all(const Rule *r, Actor *a) {
    for (int i = 0; i < (int32_t)r->argument; ++i)
        r->children[i]->visit(r->children[i], a);
}

// 080025E8
void *create_death(const Rule *r, Actor *a) {
    (void)r;
    (void)a;
    return DEATH_ACTION;
}

// 080025F0. Reward (08014E7A), then value +392 of the actor.
void visit_death(const Rule *r, Actor *a) {
    CALL(Void1, 0x08014e7b)(a);
    a->walk_speed = r->argument;
}

// 08002608
void begin_shake(ShakeState *s, Actor *a) {
    s->home = (Point){a->x256, a->y256};
    a->flags = 40;
    a->frame = 0;
    a->animations = (const Frame *const *)(a->sheet + 76);
    play(43, 16);
}

// 08002640. Tremble one in two images, then remain in place for the last sixteen.
void tick_shake(ShakeState *s, Actor *a) {
    if (!s->count)
        return;
    unsigned n = --s->count;
    if (n < 16) {
        a->x256 = s->home.x;
        a->y256 = s->home.y;
    } else if (n & 1) {
        a->x256 = below(1024) + s->home.x - 512;
        a->y256 = below(1024) + s->home.y - 512;
    }
}

// 08002694
void end_shake(ShakeState *s, Actor *a) {
    a->x256 = s->home.x;
    a->y256 = s->home.y;
    CALL(void (*)(uintptr_t, uintptr_t, int, int), 0x080200ff)(MIXER, SOUND(43), 16, 0);
    CALL(Void1, FREE)(s);
}

// 080026C6
void begin_shake_action(const ValueAction *o, Actor *a) {
    if (!o->value)
        return;
    ShakeState *s = alloc(16);
    if (s) {
        s->methods = 0x08024a18;
        s->count = o->value;
    }
    set_state_of(a, s);
}

// 080026EA. Same count as 08001E78 (wait_tick).
int tick_countdown(ValueAction *o, Actor *a) {
    (void)a;
    return !o->value || !--o->value;
}

// 08002702
void *create_shake(const Rule *r, Actor *a) {
    (void)a;
    return value_action(0x0802408c, r->argument);
}

// 0800272C
void free_group(GroupAction *o, int release) {
    o->methods = 0x080254d4;
    for (int i = 0; i < o->count; ++i)
        destroy(o->items[i]);
    if (release)
        CALL(Void1, FREE)(o);
}

// 08002762
GroupAction *init_group(GroupAction *o, const Rule *r, Actor *a) {
    o->methods = 0x080254d4;
    o->count = r->argument;
    for (int i = 0; i < o->count; ++i)
        o->items[i] = r->children[i]->create(r->children[i], a);
    return o;
}

// 08002796
void begin_group(GroupAction *o, Actor *a) {
    for (int i = 0; i < o->count; ++i)
        notify(o->items[i], a, 0);
}

// 080027C0. And bit to bit: all the shares move forward.
int tick_group_all(GroupAction *o, Actor *a) {
    int done = 1;
    for (int i = 0; i < o->count; ++i)
        done &= advance(o->items[i], a);
    return done;
}

// 080027F0
void end_group(GroupAction *o, Actor *a) {
    for (int i = 0; i < o->count; ++i)
        notify(o->items[i], a, 8);
}

// 0800281A. Or bit to bit: all shares advance.
int tick_group_any(GroupAction *o, Actor *a) {
    int done = 0;
    for (int i = 0; i < o->count; ++i)
        done |= advance(o->items[i], a);
    return done;
}

// 0800284A. Sss stops at the first finished action.
int tick_group_first(GroupAction *o, Actor *a) {
    for (int i = 0; i < o->count; ++i)
        if (advance(o->items[i], a))
            return 1;
    return 0;
}

static void *make_group(const Rule *r, Actor *a, uintptr_t methods) {
    GroupAction *o = alloc(4 * r->argument + 12);
    if (o) {
        init_group(o, r, a);
        o->methods = methods;
    }
    return o;
}

// 0800287E, 080028A0, 080028C6
void *create_group_all(const Rule *r, Actor *a) { return make_group(r, a, 0x080254d4); }
void *create_group_any(const Rule *r, Actor *a) { return make_group(r, a, 0x08025244); }
void *create_group_first(const Rule *r, Actor *a) { return make_group(r, a, 0x08024a04); }

// 080028F8
void begin_touch(ValueAction *o, Actor *a) {
    (void)a;
    o->value = CLOCK;
}

static inline void aim_strike(Strike *m, const Actor *a) {
    m->kind = 0;
    hit_area(&m->area, a);
    m->direction = a->direction;
    m->scale = 1024;
    m->attack = ATTACK;
    m->source = m->sender = a;
}

// 08002900. No more than 48 images, strike the area in front of the actor's box.
int tick_touch(ValueAction *o, Actor *a) {
    Actor *player = FOCUS;
    if (!player || CLOCK - o->value <= 48)
        return 0;
    Strike m;
    Rect box;
    aim_strike(&m, a);
    bounds(&box, a);
    switch (a->direction) {
    case 0:
        m.area.top = box.top;
        break;
    case 1:
        m.area.bottom = box.top;
        break;
    case 2:
        m.area.right = box.left;
        break;
    case 3:
        m.area.left = box.right;
        break;
    }
    if (strike(player, 1, &m)) {
        o->value = CLOCK;
        play(34 + below(3), 64);
        set_motion_of(a, new_motion(FLASH_METHODS, 12));
    }
    return 0;
}

// 080029D0. The date (+4) is set only at the beginning of the action.
void *create_touch(const Rule *r, Actor *a) {
    (void)r;
    (void)a;
    ValueAction *o = alloc(8);
    if (o)
        o->methods = 0x08024400;
    return o;
}

// 08002A04
void *create_idle(const Rule *r, Actor *a) {
    (void)r;
    (void)a;
    return IDLE_ACTION;
}

// 08002A08
int receive_idle(const Rule *r, Actor *a, void *hit) {
    (void)r;
    (void)hit;
    enter(a, 0);
    return 0;
}

// 08002A20
void *create_done(const Rule *r, Actor *a) {
    (void)r;
    (void)a;
    return DONE_ACTION;
}

static inline int divide(int by, int value) {
    return CALL(int (*)(int, int), 0x080223e1)(by, value);
}

// 08002A2C. Direction frozen at the start, in 1/256, reported to the largest of
// the two deviations.
void begin_rush(RushAction *o, Actor *a) {
    o->done = 0;
    if (!FOCUS)
        return;
    Point d = gap(a, FOCUS);
    int x = magnitude(d.x), y = magnitude(d.y), most = x > y ? x : y;
    a->direction = x > y ? (d.x > 0 ? 3 : 2) : (d.y > 0 ? 0 : 1);
    o->unit = (Point){d.x * 256, d.y * 256};
    if (most)
        o->unit = (Point){divide(most * 256, d.x * 65536), divide(most * 256, d.y * 65536)};
    o->velocity = (Point){o->unit.x * o->speed >> 8, o->unit.y * o->speed >> 8};
    set_state_of(a, RUSH_STATE);
}

// 08002B32. The image follows the remaining distance; only one shot leaves at less than 8 pixels.
int tick_rush(RushAction *o, Actor *a) {
    Actor *player = FOCUS;
    if (o->done || !player)
        return 1;
    a->x256 += o->velocity.x;
    a->y256 += o->velocity.y;
    Point d = gap(a, player);
    int left = (o->unit.x * d.x + o->unit.y * d.y) >> 8;
    if (left < -8) {
        a->frame = 3;
        if (square(d) > o->reach * o->reach)
            return o->done = 1;
    } else if (left >= 8) {
        a->frame = left < 16;
    } else if (a->frame != 2) {
        Strike m;
        aim_strike(&m, a);
        if (strike(player, 0, &m))
            play(34 + below(3), 64);
        a->frame = 2;
    }
    return 0;
}

// 08002C46
void *create_rush(const Rule *r, Actor *a) {
    (void)a;
    RushAction *o = alloc(32);
    if (o) {
        o->methods = 0x080240ac;
        o->speed = r->argument;
        o->reach = (int32_t)(uintptr_t)r->children[0];
    }
    return o;
}

// 08002C80. Status of the player selected.
void begin_held(void *s, Actor *a) {
    (void)s;
    pose(a, 240, 2, 108);
}

// 08002C94. Each press on A shortens the waiting time for 16 images.
void tick_held(void *s, Actor *a) {
    (void)s;
    int left = a->timer - 1;
    if (PRESSED & 1)
        left -= 16;
    if (left <= 0) {
        enter(a, 0);
        return;
    }
    a->frame = 2 + (left >> 4 & 1);
    a->timer = left;
}

// 08002CC6
void begin_hold(void *s, Actor *a) {
    (void)s;
    pose(a, 0, 0, 380);
    play(37 + below(2), 64);
}

static void drain(Actor *player, Actor *a, int scale, Hit *hit) {
    hit->direction = a->direction;
    hit->scale = scale;
    hit->attack = ATTACK;
    hit->source = a;
    CALL(void (*)(Actor *, Hit *), ROLL_DAMAGE)(player, hit);
    CALL(Void2, method(player, 64))(player, (uintptr_t)hit->result);
}

// 08002CFE. As long as the player is retained: a stroke to image 8, then a weaker one every 16
// images, whose final damage goes to the actor's +60 method.
void tick_hold(void *s, Actor *a) {
    (void)s;
    Actor *player = FOCUS;
    Hit hit;
    if (!player || player->state != HELD_STATE) {
        reset_motion_of(a);
        if (a->timer >= 8)
            a->timer = 8;
        a->frame = 3;
        if (!--a->timer)
            enter(a, 0);
        return;
    }
    unsigned timer = ++a->timer;
    if (timer < 8) {
        a->frame = timer >> 2;
    } else if (timer == 8) {
        play(34 + below(3), 64);
        play(0, 64);
        set_motion_of(a, new_motion(PULSE_METHODS, 0));
        drain(player, a, 256, &hit);
    } else if (!(timer & 15)) {
        drain(player, a, 128, &hit);
        CALL(Void2, method(a, 60))(a, hit.result[2]);
    }
}

// 08002E12
void end_hold(void *s, Actor *a) {
    (void)s;
    CALL(Void2, 0x080200d3)((void *)MIXER, SOUND(0));
    reset_motion_of(a);
}

// 08002E2C
void begin_hold_action(void *o, Actor *a) {
    (void)o;
    if (FOCUS)
        set_state_of(FOCUS, HELD_STATE);
    set_state_of(a, HOLD_STATE);
}

// 08002E4A
int hold_done(void *o, const Actor *a) {
    (void)o;
    return a->state != HOLD_STATE;
}

// 08002E5E
void *create_hold(const Rule *r, Actor *a) {
    (void)r;
    (void)a;
    return HOLD_ACTION;
}

// 08002E80 and 08002F82
void begin_throw(void *s, Actor *a) {
    (void)s;
    pose(a, 0, 0, 204);
}

// Advances the status of 32 images; returns the meter, or 0 once the state is gone.
static inline unsigned throw_step(Actor *a) {
    unsigned timer = ++a->timer;
    if (timer >= 32) {
        enter(a, 0);
        return 0;
    }
    a->frame = timer >> 3;
    return timer;
}

// 08002E92
void tick_throw(void *s, Actor *a) {
    (void)s;
    if (throw_step(a) != 8 || room() <= 64)
        return;
    Point from;
    CALL(void (*)(Point *, const Actor *), 0x0801528b)(&from, a);
    add(CALL(void *(*)(void *, const Point *, unsigned, const Actor *),
             0x0801ac79)(0, &from, a->direction, a));
}

// 08002EEE
void begin_throw_action(void *o, Actor *a) {
    (void)o;
    face_focus(a);
    set_state_of(a, THROW_STATE);
}

// 08002F2C
int throw_done(void *o, const Actor *a) {
    (void)o;
    return a->state != THROW_STATE;
}

// 08002F3E
void *create_throw(const Rule *r, Actor *a) {
    (void)r;
    (void)a;
    return THROW_ACTION;
}

// 08002F58. Vector multiplied by 1821/256.
LaunchState *init_launch_state(LaunchState *s, const Point *v) {
    if (!s && !(s = alloc(12)))
        return 0;
    s->methods = 0x080256b8;
    s->dx = v->x * 1821 >> 8;
    s->dy = v->y * 1821 >> 8;
    return s;
}

// 08002F94. Shoot 08018620 in the sixteenth image, shifted according to the direction.
void tick_launch_state(const LaunchState *s, Actor *a) {
    if (throw_step(a) != 16 || room() < 256)
        return;
    Point from;
    CALL(void (*)(Point *, const Actor *), 0x0801517f)(&from, a);
    const Point *shift = (const Point *)0x08028e5c + a->direction;
    from.x += shift->x;
    from.y += shift->y;
    add(CALL(void *(*)(void *, const Point *, const int32_t *, const Actor *),
             0x08018621)(0, &from, &s->dx, a));
}
