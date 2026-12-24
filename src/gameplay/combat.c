#include "combat.h"

static unsigned clear_at(Actor *actor, Point p) {
    typedef unsigned (*Check)(uintptr_t, const Point *, const uint8_t *);
    return ((Check)0x08005157)(0x03000f30, &p, actor + 0x154);
}

// 08011D54, 08012434
void reset_motion(void *state, Actor *actor) {
    (void)state;
    *(uint16_t *)(actor + 18) = 0;
    actor[8] = 40;
    *(uint16_t *)(actor + 20) = 0;
    *(uintptr_t *)(actor + 76) = *(uintptr_t *)(actor + 72) + 108;
}

void enter_recoil(void *state, Actor *actor) {
    reset_motion(state, actor);
    actor[0x164] = actor[0x163] = 0;
}

// 08011D66. The meter is truncated at 16 bits before comparison.
void tick_recoil(void *state, Actor *actor) {
    (void)state;
    uint16_t tick = ++*(uint16_t *)(actor + 18);
    if (tick >= 32)
        ((void (*)(Actor *, unsigned))method(actor, 40))(actor, 0);
    else
        *(uint16_t *)(actor + 20) = tick >> 3;
}

// 080123E0. The collision is about the entire position, the step keeps its fraction.
void move_recoil(void *state, Actor *actor) {
    (void)state;
    const Point *vectors = (const Point *)0x0802c97c;
    Point *pos = (Point *)(actor + 0x158);
    Point v = vectors[actor[16]];
    Point next = {pos->x - v.x, pos->y - v.y};
    if (clear_at(actor, (Point){next.x >> 8, next.y >> 8}))
        *pos = next;
}

// 08012448
void leave_recoil(void *state, Actor *actor) {
    (void)state;
    actor[0x164] = actor[0x163] = 128;
}

// 08000180. The field tested is the scale of impact, before the final damage.
unsigned apply_hit(const Rule *rule, Actor *actor, Hit *hit) {
    (void)rule;
    if (!hit->scale)
        return 0;
    actor[0x18c] = hit->direction;
    typedef unsigned (*Damage)(Actor *, int32_t *, Hit *);
    return ((Damage)method(actor, 56))(actor, hit->result, hit);
}

// 08001654. The filter accepts one of the first two bytes of the attack.
unsigned filter_hit(const Rule *rule, Actor *actor, Hit *hit) {
    uint8_t kind = rule->argument;
    if (kind != hit->attack[1] && kind != hit->attack[0])
        return 0;
    const Rule *child = rule->children[0];
    return child->receive(child, actor, hit);
}

// 08001694. Both pointers are at offsets 12 and 16 of the rule.
unsigned terrain_hit(const Rule *rule, Actor *actor, Hit *hit) {
    Point pos = *(Point *)(actor + 0x158);
    Point v = ((const Point *)0x08028ce0)[(uint8_t)hit->direction];
    Point test = {(pos.x >> 8) + v.x, (pos.y >> 8) + v.y};
    const Rule *child = clear_at(actor, test) ? rule->children[0] : (const Rule *)rule->argument;
    return child->receive(child, actor, hit);
}

// 08002584. A non-zero answer stops the list.
unsigned sequence_hit(const Rule *rule, Actor *actor, Hit *hit) {
    for (int32_t i = 0; i < (int32_t)rule->argument; ++i) {
        const Rule *child = rule->children[i];
        if (child->receive(child, actor, hit))
            return 1;
    }
    return 0;
}

// 08003464. The objects removed remain alive until the next call.
void release_behaviors(Controller *controller) {
    for (int32_t i = 0; i < controller->pending; ++i) {
        uintptr_t *item = controller->retired[i];
        ((void (*)(uintptr_t *))method(item, 12))(item);
    }
    controller->pending = 0;
}

// 080035A0 and 080035C2. Read the top after cleaning.
void update_behavior(Controller *controller) {
    release_behaviors(controller);
    uintptr_t *item = controller->stack[controller->depth - 1].instance;
    ((void (*)(uintptr_t *, Actor *))method(item, 4))(item, controller->owner);
}

void dispatch_hit(Controller *controller, Hit *hit) {
    release_behaviors(controller);
    const Rule *rule = controller->stack[controller->depth - 1].definition->reaction;
    rule->receive(rule, controller->owner, hit);
}
