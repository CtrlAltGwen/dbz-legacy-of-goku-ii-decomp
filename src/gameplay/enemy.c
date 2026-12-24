#include "combat.h"

typedef struct {
    int32_t left, top, right, bottom;
} Rect;
typedef struct {
    uintptr_t table;
    int32_t step[2];
    uint32_t speed;
} Motion;
typedef struct {
    uintptr_t table;
    uint32_t value;
} Action;
typedef struct {
    Action action;
    Action *child;
} Gate;
typedef struct {
    uintptr_t table;
    int32_t index, count;
    Action *items[];
} Sequence;
typedef struct {
    uint32_t type;
    Rect area;
    Hit hit;
    Actor *sender;
} Event;

static unsigned random_below(unsigned limit) { return ((unsigned (*)(unsigned))0x080218cd)(limit); }

static void change_state(Actor *actor, unsigned state) {
    ((void (*)(Actor *, unsigned))method(actor, 40))(actor, state);
}

static unsigned in_state(Actor *actor, unsigned state) {
    return ((unsigned (*)(Actor *, unsigned))method(actor, 44))(actor, state);
}

static void bounds(Rect *out, Actor *actor) { ((void (*)(Rect *, Actor *))0x0801519f)(out, actor); }

// 08000DF4 and 08001A78. The tables of both actions contain the same signs.
static void begin_motion(Motion *m, Actor *actor, unsigned direction) {
    unsigned transverse = direction >> 1;
    unsigned speed = ((96 + random_below(64)) * m->speed) >> 7;
    const int32_t *axis = (const int32_t *)0x08028c40;
    m->step[transverse ^ 1] = axis[direction] * speed;
    m->step[transverse] = (int32_t)((random_below(32768) - 16384) * speed) >> 12;
    actor[16] = direction;
    change_state(actor, 2);
}

void start_bounce(Motion *m, Actor *actor) {
    *(uint32_t *)(actor + 0x168) = 0;
    begin_motion(m, actor, actor[0x18c]);
}

void start_pushback(Motion *m, Actor *actor) { begin_motion(m, actor, actor[0x18c] ^ 1); }

// Actors with the +0x18D flag ignore the dynamic mask.
static uint32_t *occupancy(void) { return *(uint32_t **)0x03000fa4; }

// 08014DC4 and 08014DE0
void mark_rect(Actor *actor, const Rect *rect, unsigned free) {
    typedef void (*Mark)(const Rect *, uint32_t *, unsigned);
    if (!actor[0x18d])
        ((Mark)0x080051d1)(rect, occupancy(), free);
}

unsigned fits_rect(Actor *actor, const Rect *rect) {
    typedef unsigned (*Fits)(const Rect *, const uint32_t *);
    return actor[0x18d] || ((Fits)0x08004b5d)(rect, occupancy());
}

// 08014CB8 and 08014E06
void mark_enemy(Actor *actor, unsigned free) {
    if (actor[0x18d])
        return;
    Rect rect;
    bounds(&rect, actor);
    mark_rect(actor, &rect, free);
}

unsigned fits_enemy(Actor *actor, const Point *pos) {
    int x = pos->x >> 8, y = pos->y >> 8;
    Rect rect = {x, y, x + actor[0x154], y + actor[0x155]};
    return fits_rect(actor, &rect);
}

// 08000E66 and 08001AE4. Release the old rectangle before the destination test.
unsigned step_enemy(Motion *m, Actor *actor) {
    if (!in_state(actor, 2))
        return 1;
    Rect before, after;
    Point *pos = (Point *)(actor + 0x158);
    bounds(&before, actor);
    pos->x += m->step[0];
    pos->y += m->step[1];
    bounds(&after, actor);
    mark_rect(actor, &before, 1);
    if (fits_rect(actor, &after)) {
        mark_rect(actor, &after, 0);
    } else {
        pos->x -= m->step[0];
        pos->y -= m->step[1];
        mark_rect(actor, &before, 0);
    }
    return 0;
}

// 08000EFC
void end_bounce(Motion *m, Actor *actor) {
    (void)m;
    *(uint32_t *)(actor + 0x168) = 1;
}

static unsigned overlaps(const Rect *a, const Rect *b) {
    return a->left < b->right && b->left < a->right && a->top < b->bottom && b->top < a->bottom;
}

static Actor *target(void) {
    Actor *player = *(Actor *volatile *)0x03001390;
    return player && *(uint32_t *)(player + 0x168) ? player : 0;
}

// 08000528 performs a first filtering. 080001A8 recalculates the area without this filter.
static unsigned aim(Actor *actor, Actor *player, Rect *area, unsigned check_range) {
    typedef void (*Box)(Rect *, Actor *);
    Box box = (Box)0x0801521d;
    Rect own, other;
    box(&other, player);
    box(&own, actor);
    int x = (own.left + own.right) >> 1;
    int y = (own.top + own.bottom) >> 1;
    *area = (Rect){own.left - 4, own.top, own.right + 3, own.bottom - 6};
    if (check_range && !overlaps(area, &other))
        return 0;
    int dx = ((other.left + other.right) >> 1) - x;
    int dy = ((other.top + other.bottom) >> 1) - y;
    if ((dx < 0 ? -dx : dx) > (dy < 0 ? -dy : dy)) {
        actor[16] = dx > 0 ? 3 : 2;
        if (dx > 0)
            area->left = x;
        else
            area->right = x;
        area->top = y;
        area->bottom = own.bottom + 3;
    } else {
        Rect feet;
        bounds(&feet, actor);
        actor[16] = dy > 0 ? 0 : 1;
        area->left = feet.left;
        area->right = feet.right;
        if (dy <= 0)
            area->bottom = feet.top;
    }
    return overlaps(area, &other);
}

unsigned melee_range(Action *action, Actor *actor) {
    (void)action;
    Actor *player = target();
    Rect area;
    return player && aim(actor, player, &area, 1);
}

// 080001A8. Event 0 transmits the attack report and direction to the player.
void melee_start(Action *action, Actor *actor) {
    Actor *player = target();
    if (!player)
        return;
    Event e;
    e.type = 0;
    aim(actor, player, &e.area, 0);
    e.hit.direction = actor[16];
    e.hit.scale = 1024;
    e.hit.attack = (const uint8_t *)0x08028f28;
    e.hit.source = e.sender = actor;
    typedef unsigned (*Receive)(Actor *, unsigned, Event *);
    if (((Receive)method(player, 36))(player, 0, &e)) {
        typedef void (*Sound)(uintptr_t, uintptr_t, unsigned, unsigned);
        uintptr_t mixer = *(volatile uintptr_t *)0x08028bb4;
        unsigned effect = 34 + random_below(3);
        ((Sound)0x0802014d)(mixer + 0x5c4, 0x084b8658 + 12 * effect, 64, 0);
    }
    change_state(actor, 6 + random_below(action->value));
}

unsigned melee_done(Action *action, Actor *actor) {
    (void)action;
    return in_state(actor, 0);
}

static void notify(Action *child, Actor *actor, unsigned offset) {
    ((void (*)(Action *, Actor *))method(child, offset))(child, actor);
}

static unsigned advance(Action *child, Actor *actor) {
    return ((unsigned (*)(Action *, Actor *))method(child, 4))(child, actor);
}

// 08000636, 08000656 and 080006B4. Activate the entry-level subbehavior.
void range_enter(Gate *gate, Actor *actor) {
    gate->action.value = melee_range(&gate->action, actor);
    if (gate->action.value)
        notify(gate->child, actor, 0);
}

unsigned range_tick(Gate *gate, Actor *actor) {
    unsigned active = melee_range(&gate->action, actor);
    if (active != gate->action.value) {
        gate->action.value = active;
        notify(gate->child, actor, active ? 0 : 8);
    }
    return active ? advance(gate->child, actor) : 0;
}

void range_exit(Gate *gate, Actor *actor) {
    if (gate->action.value)
        notify(gate->child, actor, 8);
}

// 08000742. The threshold is for the next low 16 bits.
unsigned chance_tick(Gate *gate, Actor *actor) {
    if (!((unsigned (*)(unsigned))0x080218df)(gate->action.value))
        return 0;
    return advance(gate->child, actor);
}

// 080024A6, 080024BC and 0800251E. Only one update per call.
void sequence_enter(Sequence *seq, Actor *actor) { notify(seq->items[seq->index], actor, 0); }

unsigned sequence_tick(Sequence *seq, Actor *actor) {
    if (seq->index >= seq->count)
        return 1;
    if (!advance(seq->items[seq->index], actor))
        return 0;
    notify(seq->items[seq->index], actor, 8);
    if (++seq->index >= seq->count)
        return 1;
    sequence_enter(seq, actor);
    return 0;
}

void sequence_exit(Sequence *seq, Actor *actor) {
    if (seq->index < seq->count)
        notify(seq->items[seq->index], actor, 8);
}

// 08001E78
unsigned wait_tick(Action *action, Actor *actor) {
    (void)actor;
    return !action->value || !--action->value;
}

// 080034DE. Build the new instance before leaving the previous one.
void replace_behavior(Controller *controller, unsigned index) {
    const Behavior *next = (const Behavior *)0x08031f34 + index;
    typedef uintptr_t *(*Create)(const Rule *, Actor *);
    uintptr_t *instance = ((Create)next->action->create)(next->action, controller->owner);
    Slot *slot = &controller->stack[controller->depth - 1];
    notify((Action *)slot->instance, controller->owner, 8);
    controller->retired[controller->pending++] = slot->instance;
    *slot = (Slot){instance, next};
    notify((Action *)instance, controller->owner, 0);
}

// 080007C0
unsigned switch_tick(Action *action, Actor *actor) {
    replace_behavior((Controller *)(actor + 0x19c), action->value);
    return 1;
}

// 08014F4C. The change in the status of the actor precedes the choice of behavior.
void enemy_tick(Actor *actor) {
    ((void (*)(Actor *))0x0801473f)(actor);
    ((void (*)(Controller *))0x080035a1)((Controller *)(actor + 0x19c));
}

// 08000814. The speed applies to the dominant axis, in units of 1/256 pixel.
static int component(int delta, unsigned speed, int distance) {
    typedef int (*Divide)(int, int);
    int scaled = (int32_t)((uint32_t)delta * 256u * speed) >> 8;
    return ((Divide)0x080223e1)(distance * 256, scaled * 256);
}

unsigned pursue(Action *action, Actor *actor) {
    Actor *player = *(Actor *volatile *)0x03001390;
    if (!player)
        return 0;
    Rect own, other;
    bounds(&other, player);
    bounds(&own, actor);
    int dx = ((other.left + other.right) >> 1) - ((own.left + own.right) >> 1);
    int dy = ((other.top + other.bottom) >> 1) - ((own.top + own.bottom) >> 1);
    int horizontal = dx < 0 ? -dx : dx;
    int vertical = dy < 0 ? -dy : dy;
    int distance = horizontal > vertical ? horizontal : vertical;
    actor[16] = horizontal > vertical ? (dx > 0 ? 3 : 2) : (dy > 0 ? 0 : 1);
    unsigned walking = distance >= 3;
    if (!in_state(actor, walking))
        change_state(actor, walking);
    if (!walking)
        return 0;
    mark_enemy(actor, 1);
    Point *pos = (Point *)(actor + 0x158);
    int x = pos->x + component(dx, action->value, distance);
    int y = pos->y + component(dy, action->value, distance);
    Point choices[] = {{x, y}, {x, pos->y}, {pos->x, y}};
    for (unsigned i = 0; i < 3; ++i) {
        if (fits_enemy(actor, &choices[i])) {
            *pos = choices[i];
            break;
        }
    }
    mark_enemy(actor, 0);
    return 0;
}
