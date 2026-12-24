// Actions, reactions and states of enemies (08000306 to 08001B8F). A sheet (Definition) creates
// an action; the action chooses the state of the actor, who sets or follows a shot.
#include "actor_types.h"

typedef struct Definition Definition;
struct Definition {
    void *(*create)(const Definition *, Actor *);
    int (*receive)(const Definition *, Actor *, void *);
    void (*finish)(const Definition *, Actor *);
    uint32_t value;               // +12
    const Definition *children[]; // +16
};
typedef struct {
    uintptr_t methods;
    uint32_t value;
} Action;
typedef struct {
    uintptr_t methods;
    uint32_t unused[2], value;
} MotionAction;
typedef struct {
    uintptr_t methods;
    uint32_t value;
    void *child;
} Gate;

// Action Sheet 080249D4: beam offsets, initially then in image 8.
typedef struct {
    void *create;
    uint32_t unused[2];
    Point start[4], moved[4]; // +12, +44
} BeamKind;
typedef struct {
    uintptr_t methods;
    int32_t done;
    const BeamKind *kind;
} BeamAction;
typedef struct {
    uintptr_t methods;
    BeamAction *action;
    void *beam;
    const BeamKind *kind;
} BeamState;

typedef struct {
    uintptr_t methods;
    uint32_t kind;
    int32_t done;
} ShotAction;
typedef struct {
    uintptr_t methods;
    uint32_t kind;
    ShotAction *action;
    uint8_t *shot;
} ShotState;

#define MANAGER 0x030013b0
#define VOICES 0x03002c80
#define SOUND(n) (0x084b8658 + 12 * (n))
#define FREE_TILES() CALL(int (*)(uintptr_t), 0x0801e581)(MANAGER)
#define ADD_ACTOR(object) CALL(void (*)(uintptr_t, void *), 0x0801e0c9)(MANAGER, object)
#define SET_STATE(a, s) CALL(void (*)(Actor *, void *), 0x08014651)(a, s)
#define SET_MOTION(a, m) CALL(void (*)(Actor *, void *), 0x08014677)(a, m)
#define FREE_CELLS(a) CALL(void (*)(Actor *), 0x08014e7b)(a)
#define DROP_REWARD(a, n) CALL(void (*)(Actor *, uint32_t), 0x08014d45)(a, n)
#define PUSH_BEHAVIOR(a, n) CALL(void (*)(void *, uint32_t), 0x08003531)((uint8_t *)(a) + 412, n)
#define REPLACE_BEHAVIOR(a, n) CALL(void (*)(void *, uint32_t), 0x080034df)((uint8_t *)(a) + 412, n)

static void play(uintptr_t sound) {
    CALL(void (*)(uintptr_t, uintptr_t, int, int), PLAY_SOUND)(VOICES, sound, 64, 0);
}

static int below(int limit) { return CALL(int (*)(int), RANDOM_BELOW)(limit); }

static void change_state(Actor *a, int state) { CALL(Void2, method(a, 40))(a, state); }

static int in_state(Actor *a, int state) { return CALL(Int2, method(a, 44))(a, state); }

static void notify(void *child, Actor *a, unsigned offset) {
    CALL(void (*)(void *, Actor *), method(child, offset))(child, a);
}

static int advance(void *child, Actor *a) {
    return CALL(int (*)(void *, Actor *), method(child, 4))(child, a);
}

// Position of the actor plus a shift per direction.
static Point place(const Actor *a, const Point *offsets) {
    Point p;
    CALL(void (*)(Point *, const Actor *), 0x0801517f)(&p, a);
    p.x += offsets[a->direction].x;
    p.y += offsets[a->direction].y;
    return p;
}

static Point image_centre(const Actor *a) {
    Rect box;
    CALL(Box, 0x080151d9)(&box, a);
    return (Point){(box.left + box.right) >> 1, (box.top + box.bottom) >> 1};
}

static inline __attribute__((always_inline)) void begin(Actor *a, unsigned images) {
    a->timer = 0;
    a->flags = 40;
    a->frame = 0;
    a->animations = (const Frame *const *)(a->sheet + images);
}

// The ROM passes through a 08024F08 effect placed on the battery; it never follows to release.
static void face_focus(Actor *a) {
    struct {
        uintptr_t methods;
        void *next;
        Actor *target;
    } effect = {0x08024f08, 0, FOCUS};
    CALL(void (*)(void *, Actor *), 0x08014099)(&effect, a);
}

static Action *new_action(uintptr_t methods, uint32_t value) {
    Action *action = CALL(Action * (*)(unsigned), ALLOC)(8);
    if (action) {
        action->methods = methods;
        action->value = value;
    }
    return action;
}

static MotionAction *new_motion(uintptr_t methods, uint32_t value) {
    MotionAction *action = CALL(MotionAction * (*)(unsigned), ALLOC)(16);
    if (action) {
        action->methods = methods;
        action->value = value;
    }
    return action;
}

// 08000306, 080004C0, 080004F8, 080007D4, 080009CA, 080014B6 and 08001634.
void *create_melee_action(const Definition *d) { return new_action(0x080241d4, d->value); }
void *create_back_away(const Definition *d) { return new_action(0x080243c0, d->value); }
void *create_push_action(const Definition *d) { return new_action(0x08025004, d->value); }
void *create_switch_action(const Definition *d) { return new_action(0x080254a4, d->value); }
void *create_pursue_action(const Definition *d) { return new_action(0x0802406c, d->value); }
void *create_flee_slide(const Definition *d) { return new_action(0x08023e70, d->value); }
void *create_flee_axis(const Definition *d) { return new_action(0x080243e0, d->value); }

// 08000F06 and 08001B7A
void *create_bounce_action(const Definition *d) { return new_motion(0x080241f4, d->value); }
void *create_pushback_action(const Definition *d) { return new_motion(0x080245d8, d->value); }

// 08000334
void tick_frames_down(void *state, Actor *a) {
    (void)state;
    a->timer--;
    a->frame = a->timer >> 3 & 3;
}

// The difference between the ground centres, of the target character less the actor; makes
// the largest of the two axes.
static int gap(const Actor *focus, const Actor *a, Point *d) {
    Rect other, own;
    CALL(Box, ACTOR_BOUNDS)(&other, focus);
    CALL(Box, ACTOR_BOUNDS)(&own, a);
    d->x = ((other.left + other.right) >> 1) - ((own.left + own.right) >> 1);
    d->y = ((other.top + other.bottom) >> 1) - ((own.top + own.bottom) >> 1);
    int x = d->x < 0 ? -d->x : d->x, y = d->y < 0 ? -d->y : d->y;
    return x > y ? x : y;
}

static int horizontal(const Point *d) {
    return (d->x < 0 ? -d->x : d->x) > (d->y < 0 ? -d->y : d->y);
}

static int part_of(int delta, uint32_t speed, int distance) {
    int scaled = (int32_t)((uint32_t)delta * 256u * speed) >> 8;
    return CALL(int (*)(int, int), 0x080223e1)(distance * 256, scaled * 256);
}

// A step opposite the gap; choices = 3 also tries each axis alone. Returns 1 if
// the actor has moved.
static int step_away(Actor *a, uint32_t speed, const Point *d, int distance, int choices) {
    int moved = 0;
    CALL(Void2, 0x08014cb9)(a, 1);
    int dx = part_of(d->x, speed, distance), dy = part_of(d->y, speed, distance);
    int x = a->x256 - dx, y = a->y256 - dy;
    Point tries[] = {{x, y}, {x, a->y256}, {a->x256, y}};
    for (int i = 0; i < choices; i++)
        if (CALL(int (*)(Actor *, const Point *), 0x08014e07)(a, &tries[i])) {
            a->x256 = tries[i].x;
            a->y256 = tries[i].y;
            moved = 1;
            break;
        }
    CALL(Void2, 0x08014cb9)(a, 0);
    return moved;
}

// 08000342. Back up while looking at the character, in the state 03000E7C.
int back_away(const Action *action, Actor *a) {
    Point d;
    if (!FOCUS)
        return 1;
    int distance = gap(FOCUS, a, &d);
    a->direction = horizontal(&d) ? (d.x < 0 ? 2 : 3) : d.y < 0;
    if (!distance)
        return 0;
    if (a->state != (void *)0x03000e7c)
        SET_STATE(a, (void *)0x03000e7c);
    step_away(a, action->value, &d, distance, 3);
    return 0;
}

static void turn_away(Actor *a, const Point *d) {
    a->direction = horizontal(d) ? (d->x > 0 ? 2 : 3) : d->y > 0;
}

static void walk(Actor *a) {
    if (!in_state(a, 1))
        change_state(a, 1);
}

// 08001314. Ss away from back; renders 1 if none of the three tests pass.
int flee_slide(const Action *action, Actor *a) {
    Point d;
    if (!FOCUS)
        return 1;
    int distance = gap(FOCUS, a, &d);
    turn_away(a, &d);
    if (!distance)
        return 0;
    walk(a);
    return !step_away(a, action->value, &d, distance, 3);
}

// 080014D4. Same leak, on the only dominant axis.
int flee_axis(const Action *action, Actor *a) {
    Point d;
    if (!FOCUS)
        return 0;
    int distance = gap(FOCUS, a, &d);
    turn_away(a, &d);
    if (horizontal(&d))
        d.y = 0;
    else
        d.x = 0;
    if (!distance)
        return 0;
    walk(a);
    return !step_away(a, action->value, &d, distance, 1);
}

// 080004E4
int push_action_tick(const Action *action, Actor *a) {
    PUSH_BEHAVIOR(a, action->value);
    return 0;
}

// 0800050E, 080007EA and 080007FE: behaviour added or replaced by reaction.
int push_reaction(const Definition *d, Actor *a) {
    PUSH_BEHAVIOR(a, d->value);
    return 0;
}

int switch_reaction(const Definition *d, Actor *a) {
    REPLACE_BEHAVIOR(a, d->value);
    return 0;
}

void switch_on_finish(const Definition *d, Actor *a) { REPLACE_BEHAVIOR(a, d->value); }

static Gate *new_gate(uintptr_t methods, uint32_t value, void *child) {
    Gate *gate = CALL(Gate * (*)(unsigned), ALLOC)(12);
    if (gate) {
        gate->methods = methods;
        gate->value = value;
        gate->child = child;
    }
    return gate;
}

static void *create_child(const Definition *child, Actor *a) { return child->create(child, a); }

// 080006CA, 08001898 and 08000776. The child's card is in +12, or in +16 after the probability.
void *create_range_gate(const Definition *d, Actor *a) {
    return new_gate(0x080245c8, 0, create_child((const Definition *)d->value, a));
}

void *create_near_gate(const Definition *d, Actor *a) {
    return new_gate(0x08025014, 0, create_child((const Definition *)d->value, a));
}

void *create_chance_gate(const Definition *d, Actor *a) {
    return new_gate(0x080241e4, d->value, create_child(d->children[0], a));
}

// 080006F4 and 08000716. No known call.
void destroy_chance_gate(Gate *gate, int release) {
    gate->methods = 0x080241e4;
    CALL(Void1, method(gate->child, 12))(gate->child);
    if (release)
        CALL(Void1, FREE)(gate);
}

Gate *init_chance_gate(Gate *gate, uint32_t value, void *child) {
    if (!gate)
        return new_gate(0x080241e4, value, child);
    gate->methods = 0x080241e4;
    gate->value = value;
    gate->child = child;
    return gate;
}

// 08000732 and 08000766
void enter_chance_gate(Gate *gate, Actor *a) { notify(gate->child, a, 0); }

void exit_chance_gate(Gate *gate, Actor *a) { notify(gate->child, a, 8); }

// 08000798
int chance_reaction(const Definition *d, Actor *a, void *hit) {
    if (!CALL(int (*)(uint32_t), 0x080218df)(d->value))
        return 0;
    const Definition *child = d->children[0];
    return child->receive(child, a, hit);
}

// 080009E8. Flash and stroke of 32 × 32 pixels in the center of the image.
void strike_around(void *action, Actor *a) {
    (void)action;
    Point centre = image_centre(a);
    if (FREE_TILES() >= 1024)
        ADD_ACTOR(CALL(void *(*)(void *, const Point *, uintptr_t, int, int, int, int),
                       0x08017aad)(0, &centre, 0x0830dacc, 4, 8192, 1024, 40));
    struct {
        uint8_t kind, pad[3];
        Rect area;
        uint8_t direction, pad21[3];
        int32_t scale;
        uintptr_t attack;
        Actor *source;
        int32_t result[3];
        Actor *sender;
    } message;
    message.kind = 2;
    message.area = (Rect){centre.x - 16, centre.y - 16, centre.x + 16, centre.y + 16};
    message.direction = a->direction;
    message.scale = 1024;
    message.attack = 0x08028f30;
    message.source = message.sender = a;
    if (CALL(int (*)(uintptr_t, int, void *), 0x0801e5b7)(MANAGER, 0, &message))
        play(SOUND(34 + below(3)));
}

// 08000A9E and 08001678
int always_done(void) { return 1; }

int never_received(void) { return 0; }

// 08000AA2, 08001082, 08001174, 08001296, 080012B8, 080012DE and 08001674: joint
// actions, without data.
void *shared_action_e80(void) { return (void *)0x03000e80; }
void *shared_action_e88(void) { return (void *)0x03000e88; }
void *shared_action_e90(void) { return (void *)0x03000e90; }
void *shared_action_e98(void) { return (void *)0x03000e98; }
void *shared_action_e9c(void) { return (void *)0x03000e9c; }
void *shared_action_ea0(void) { return (void *)0x03000ea0; }
void *shared_action_ea4(void) { return (void *)0x03000ea4; }

// Beam: an action awaits the end of the state that carries it.
static BeamState *new_beam_state(BeamState *s, unsigned bytes) {
    return s ? s : CALL(BeamState * (*)(unsigned), ALLOC)(bytes);
}

// 08000AC0. The status of 12 bytes does not have a record.
BeamState *init_fixed_beam_state(BeamState *s, BeamAction *action) {
    s = new_beam_state(s, 12);
    if (s) {
        s->methods = 0x08025254;
        s->action = action;
        s->beam = 0;
    }
    return s;
}

// 080018C4
BeamState *init_kind_beam_state(BeamState *s, BeamAction *action, const BeamKind *kind) {
    s = new_beam_state(s, 16);
    if (s) {
        s->methods = 0x0802594c;
        s->action = action;
        s->beam = 0;
        s->kind = kind;
    }
    return s;
}

// 08000ADE and 080018E6
void enter_fixed_beam(BeamAction *action, Actor *a) {
    face_focus(a);
    SET_STATE(a, init_fixed_beam_state(0, action));
}

void enter_kind_beam(BeamAction *action, Actor *a) {
    face_focus(a);
    SET_STATE(a, init_kind_beam_state(0, action, action->kind));
}

// 08000B30 and 0800193A
int beam_action_done(const BeamAction *action) { return action->done; }

// 08000B34 and 0800193E
void *create_fixed_beam_action(void) { return new_action(0x080242e8, 0); }

void *create_kind_beam_action(const BeamKind *kind) {
    BeamAction *action = CALL(BeamAction * (*)(unsigned), ALLOC)(12);
    if (action) {
        action->methods = 0x080249d4;
        action->done = 0;
        action->kind = kind;
    }
    return action;
}

static void start_beam(BeamState *s, Actor *a, const Point *offsets, int last) {
    if (FREE_TILES() >= 768) {
        Point p = place(a, offsets);
        s->beam = CALL(void *(*)(void *, const Point *, int, const Actor *, int, int),
                       0x0801880d)(0, &p, a->direction == 1 ? 40 : 39, a, 12288, last);
        if (s->beam)
            ADD_ACTOR(s->beam);
    }
    if (!s->beam)
        change_state(a, 0);
}

static void follow_beam(BeamState *s, Actor *a, const Point *offsets) {
    CALL(void (*)(void *, Actor *), 0x08011da1)(s, a);
    if (a->timer == 8) {
        Point p = place(a, offsets);
        CALL(void (*)(void *, int, const Point *), 0x080188dd)(s->beam, a->direction, &p);
    }
}

// 08000B4A and 08001958
void begin_fixed_beam(BeamState *s, Actor *a) {
    begin(a, 156);
    start_beam(s, a, (const Point *)0x08028bd0, 1);
}

void begin_kind_beam(BeamState *s, Actor *a) {
    CALL(void (*)(void *, Actor *), 0x08011d8d)(s, a);
    start_beam(s, a, s->kind->start, 0);
}

// 08000BDE and 080019E2
void follow_beam_state(void *s, Actor *a) {
    (void)s;
    if (a->timer > 90)
        change_state(a, 0);
}

// 08000BF6 and 080019FA
void tick_fixed_beam(BeamState *s, Actor *a) { follow_beam(s, a, (const Point *)0x08028bf0); }

void tick_kind_beam(BeamState *s, Actor *a) { follow_beam(s, a, s->kind->moved); }

// 08000C40 and 08001A44
void exit_beam_state(BeamState *s) {
    s->action->done = 1;
    if (s->beam)
        CALL(Void1, 0x08018981)(s->beam);
    CALL(Void1, FREE)(s);
}

// 08000C74
ShotState *init_shot_state(ShotState *s, ShotAction *action, uint32_t kind) {
    if (!s)
        s = CALL(ShotState * (*)(unsigned), ALLOC)(16);
    if (s) {
        s->methods = 0x08025960;
        s->kind = kind;
        s->action = action;
        s->shot = 0;
    }
    return s;
}

// 08000C96
void enter_shot(ShotAction *action, Actor *a) {
    face_focus(a);
    SET_STATE(a, init_shot_state(0, action, action->kind));
    play(SOUND(25));
}

// 08000CFE
int shot_action_done(const ShotAction *action) { return action->done; }

// 08000D02
void exit_shot(void) { CALL(void (*)(uintptr_t, uintptr_t), 0x080200d3)(VOICES, SOUND(25)); }

// 08000D14
void *create_shot_action(const Definition *d) {
    ShotAction *action = CALL(ShotAction * (*)(unsigned), ALLOC)(12);
    if (action) {
        action->methods = 0x08024e4c;
        action->kind = d->value;
        action->done = 0;
    }
    return action;
}

// 08000D2E
void begin_shot_state(ShotState *s, Actor *a) {
    begin(a, 172);
    Point p = place(a, (const Point *)0x08028c20);
    s->shot = CALL(uint8_t * (*)(const Point *, Actor *, uint32_t), 0x08017d0d)(&p, a, s->kind);
    if (!s->shot)
        change_state(a, 0);
}

// 08000D92
void tick_shot_state(void *s, Actor *a) {
    (void)s;
    uint16_t t = ++a->timer;
    if (t < 60)
        a->frame = t >> 3 & 3;
    else
        change_state(a, 0);
}

// 08000DBA
void exit_shot_state(ShotState *s) {
    s->action->done = 1;
    if (s->shot)
        s->shot[52] = 1;
    CALL(Void1, FREE)(s);
}

// 08000F24. Release the boxes, announce the loot, remove the actor and put a spark.
void defeat_with_flash(const Definition *d, Actor *a) {
    Point centre = image_centre(a);
    FREE_CELLS(a);
    DROP_REWARD(a, d->value);
    CALL(void (*)(uintptr_t, Actor *), 0x0801e0db)(MANAGER, a);
    if (FREE_TILES() >= 1024)
        ADD_ACTOR(CALL(void *(*)(void *, const Point *, int), 0x08018229)(0, &centre, 40));
    play(SOUND(31 + below(2)));
}

// 08000FAA
int defeat_action_tick(const Action *action, Actor *a) {
    defeat_with_flash((const Definition *)action->value, a);
    return 0;
}

// 08000FB6
void *create_defeat_action(const Definition *d) { return new_action(0x080242f8, (uint32_t)d); }

// 0800167C
void defeat_quietly(const Definition *d, Actor *a) {
    (void)d;
    FREE_CELLS(a);
    DROP_REWARD(a, 1);
}

// 08000FDC and 08001098
void begin_pose_156(void *s, Actor *a) {
    (void)s;
    begin(a, 156);
}

void begin_pose_172(void *s, Actor *a) {
    (void)s;
    begin(a, 172);
}

// 08000FEE. Shooting from weapon, image 16.
void tick_muzzle_shot(void *s, Actor *a) {
    (void)s;
    uint16_t t = ++a->timer;
    if (t >= 32) {
        change_state(a, 0);
        return;
    }
    a->frame = t >> 4;
    if (t == 16) {
        Point p;
        CALL(void (*)(Point *, const Actor *), 0x0801528b)(&p, a);
        CALL(void (*)(const Point *, Actor *), 0x080181e1)(&p, a);
    }
}

// 08001032, 08001124 and 08001246. Common States 03000E84, 03000E8C and 03000E94.
void enter_muzzle_shot(void *action, Actor *a) {
    (void)action;
    face_focus(a);
    SET_STATE(a, (void *)0x03000e84);
}

void enter_line_shot(void *action, Actor *a) {
    (void)action;
    face_focus(a);
    SET_STATE(a, (void *)0x03000e8c);
}

void enter_puffs(void *action, Actor *a) {
    (void)action;
    face_focus(a);
    SET_STATE(a, (void *)0x03000e94);
}

// 08001070, 08001162 and 08001284
int muzzle_shot_done(void *action, const Actor *a) {
    (void)action;
    return a->state != (void *)0x03000e84;
}

int line_shot_done(void *action, const Actor *a) {
    (void)action;
    return a->state != (void *)0x03000e8c;
}

int puffs_done(void *action, const Actor *a) {
    (void)action;
    return a->state != (void *)0x03000e94;
}

// 080010AA. Right-hand shot 8.
void tick_line_state(void *s, Actor *a) {
    (void)s;
    uint16_t t = ++a->timer;
    if (t >= 32) {
        change_state(a, 0);
        return;
    }
    a->frame = t >> 3;
    if (t == 8 && FREE_TILES() >= 128) {
        Point p = place(a, (const Point *)0x08028c68);
        ADD_ACTOR(CALL(void *(*)(void *, const Point *, int, Actor *),
                       0x080193c1)(0, &p, a->direction, a));
    }
}

// 08001190
void begin_puffs(void *s, Actor *a) {
    (void)s;
    begin(a, 188);
    play(SOUND(63));
}

// 080011BA. One puff per image from the fourth.
void tick_puffs(void *s, Actor *a) {
    (void)s;
    uint16_t t = ++a->timer;
    if (t >= 128) {
        change_state(a, 0);
        return;
    }
    if (t < 4) {
        a->frame = 0;
        return;
    }
    a->frame = t >> 2 & 3;
    if (!a->frame)
        a->frame = 2;
    Point p = place(a, (const Point *)0x08028c98);
    CALL(void (*)(const Point *, Actor *), 0x080185d3)(&p, a);
}

// 0800122A
void exit_puffs(void) {
    CALL(void (*)(uintptr_t, uintptr_t, int, int), 0x080200ff)(VOICES, SOUND(63), 64, 0);
}

// 080012BC (no known call) and 080012E4: color movement for 12 images.
static int recolour(Actor *a, uintptr_t methods) {
    struct {
        uintptr_t methods;
        uint8_t timer;
    } *motion = CALL(void *(*)(unsigned), ALLOC)(8);
    if (motion) {
        motion->methods = methods;
        motion->timer = 12;
    }
    SET_MOTION(a, motion);
    return 0;
}

int recolour_tick(void *action, Actor *a) {
    (void)action;
    return recolour(a, 0x08024a58);
}

int recolour_reaction(const Definition *d, Actor *a) {
    (void)d;
    return recolour(a, 0x08024eb8);
}

static int overlap(const Rect *a, const Rect *b) {
    return a->left < b->right && b->left < a->right && a->top < b->bottom && b->top < a->bottom;
}

// 080016F4. Close range; the actor turns to the character as soon as the areas touch.
int near_focus(void *action, Actor *a) {
    (void)action;
    if (!FOCUS || !FOCUS->vulnerable)
        return 0;
    Rect other, own;
    CALL(Box, 0x0801521d)(&other, FOCUS);
    CALL(Box, 0x0801521d)(&own, a);
    int x = (own.left + own.right) >> 1, y = (own.top + own.bottom) >> 1;
    Rect zone = {own.left + 2, own.top + 2, own.right - 3, own.bottom - 6};
    if (!overlap(&zone, &other))
        return 0;
    Point d = {((other.left + other.right) >> 1) - x, ((other.top + other.bottom) >> 1) - y};
    if (horizontal(&d)) {
        a->direction = d.x > 0 ? 3 : 2;
        if (d.x > 0)
            zone.left = x;
        else
            zone.right = x;
        zone.top = y;
    } else {
        Rect feet;
        CALL(Box, ACTOR_BOUNDS)(&feet, a);
        zone.left = feet.left;
        zone.right = feet.right;
        a->direction = d.y <= 0;
        if (d.y > 0) {
            zone.top = own.top;
        } else {
            zone.top = own.top + 3;
            zone.bottom = feet.top;
        }
    }
    return overlap(&zone, &other);
}

// 08001804, 08001824 and 08001882. The child is active only within range.
void enter_near_gate(Gate *gate, Actor *a) {
    gate->value = near_focus(gate, a);
    if (gate->value)
        notify(gate->child, a, 0);
}

int tick_near_gate(Gate *gate, Actor *a) {
    uint32_t near = near_focus(gate, a);
    if (near != gate->value) {
        gate->value = near;
        notify(gate->child, a, near ? 0 : 8);
    }
    return near ? advance(gate->child, a) : 0;
}

void exit_near_gate(Gate *gate, Actor *a) {
    if (gate->value)
        notify(gate->child, a, 8);
}
