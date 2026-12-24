// Phase 65A: functions designated by the cartridge descriptors (walks, dialogues, expressions)
// and small neighbouring constructors.
#include "actor_types.h"

#pragma GCC optimize("no-ipa-ra")

#define ALLOCATE CALL(void *(*)(unsigned), ALLOC)
#define SET_STATE CALL(void (*)(Actor *, void *), 0x08014651)
#define INIT_WANDER CALL(void *(*)(void *, int32_t), 0x08003b8d)
#define CREATE_BOUND_WANDER CALL(void *(*)(void *, const Rule *), 0x08003d93)
#define EVALUATE CALL(void (*)(int32_t *, uintptr_t, void *), 0x08008309)
#define SCRIPT_INIT CALL(void (*)(void *, uintptr_t, uint16_t *, const Point *, void *), 0x080086bd)
#define SCRIPT_DISPOSE CALL(void (*)(void *, int), 0x0800870b)
#define RUN_SCENE CALL(int (*)(void *), 0x0801f7a5)

// --- Behaviours created by a descriptor : function, then data ---

typedef struct {
    uintptr_t function;
    int32_t data;
} Rule;

static void change_state(Actor *a, int state) {
    CALL(void (*)(Actor *, int), method(a, 40))(a, state);
}

static uintptr_t *new_wander(const Rule *rule, uintptr_t methods) {
    uintptr_t *w = ALLOCATE(72);
    if (!w)
        return w;
    INIT_WANDER(w, rule->data);
    w[0] = methods;
    return w;
}

// 0800409C. As start_shy_wander (08004018), with other methods.
void *start_wander_550c(const Rule *rule, Actor *a) {
    change_state(a, 0);
    return new_wander(rule, 0x0802550c);
}

// 080040CE and 0800411C (copy without known caller)
void *start_bound_wander(const Rule *rule, Actor *a) {
    change_state(a, 0);
    return CREATE_BOUND_WANDER(0, rule);
}

// 080040EA
void *start_wander_50d4(const Rule *rule, Actor *a) {
    change_state(a, 0);
    return new_wander(rule, 0x080250d4);
}

// 08004138. The actor receives the status 03001340 directly.
void *start_wander_5db8(const Rule *rule, Actor *a) {
    SET_STATE(a, (void *)0x03001340);
    return new_wander(rule, 0x08025db8);
}

// Subject matter whose update is turn_toward_player (08004174); +4: duration.
static void *new_turn(const Rule *rule) {
    int32_t left = rule->data;
    uintptr_t *o = ALLOCATE(8);
    if (o) {
        o[0] = 0x080250f4;
        o[1] = left;
    }
    return o;
}

// 080041D4
void *start_turn_state0(const Rule *rule, Actor *a) {
    change_state(a, 0);
    return new_turn(rule);
}

// 080041FA
void *start_turn_state1(const Rule *rule, Actor *a) {
    change_state(a, 1);
    return new_turn(rule);
}

// --- Descriptor actions : expression to be evaluated or modal dialogue ---

typedef struct {
    uintptr_t unknown[2], function, data;
} BreakableEntry; // destructible object
typedef struct {
    uintptr_t unknown[4], function, data;
} ItemEntry; // ground object

static void evaluate(uintptr_t code, int32_t *context) {
    int32_t stack[22];
    stack[0] = 0;
    stack[17] = 0;
    EVALUATE(stack, code, context);
}

// Context of four null words.
static void evaluate_alone(uintptr_t code) {
    int32_t context[4];
    for (int i = 0; i < 4; i++)
        context[i] = 0;
    evaluate(code, context);
}

static void run_dialogue(uintptr_t commands, const Point *place, void *extra) {
    uint32_t script[7];
    uint16_t result = 0;
    SCRIPT_INIT(script, commands, &result, place, extra);
    uintptr_t *scene = ALLOCATE(8);
    if (scene) {
        scene[0] = 0x08024314;
        scene[1] = (uintptr_t)script;
    }
    RUN_SCENE(scene);
    SCRIPT_DISPOSE(script, 0);
}

// 080049CC, 08004A48 and 08008A34: no action.
void no_breakable_action(void) {}
void no_item_action(void) {}
void no_action(void) {}

// 080049CE
void evaluate_breakable(const BreakableEntry *e) { evaluate_alone(e->data); }

// 080049F2. The script receives the player's four words +400.
void talk_breakable(const BreakableEntry *e) {
    Point place = {-1, -1};
    run_dialogue(e->data, &place, (uint8_t *)FOCUS + 400);
}

// 08004A4A. Without known caller.
void evaluate_item(const ItemEntry *e) { evaluate_alone(e->data); }

// 08004A6E
void talk_item(const ItemEntry *e) {
    int32_t extra[4];
    for (int i = 0; i < 4; i++)
        extra[i] = 0;
    Point place = {-1, -1};
    run_dialogue(e->data, &place, extra);
}

// 08008A36
void evaluate_rule(const Rule *rule) { evaluate(rule->data, 0); }

// 08008A4E. Position (-1, -1) read in the cartridge.
void talk_rule(const Rule *rule) { run_dialogue(rule->data, (const Point *)0x0802a4dc, 0); }

// --- Offline copies of code embedded elsewhere, without known caller ---

typedef struct {
    uint8_t count, tiles;
    uint16_t first;
    const uint16_t *images[];
} TileImages;
typedef struct {
    int16_t image, delay;
    const TileImages *images;
} TileAnimation;

// 08005FDE. Next image of an animated tile; its first half-word is its duration.
void tick_tile_animation(TileAnimation *a) {
    if (--a->delay)
        return;
    if (++a->image >= a->images->count)
        a->image = 0;
    a->delay = a->images->images[a->image][0];
    CALL(Void1, 0x08005f9b)(a);
}

// 08007F44. Number of an expression: seven bits per byte, sign in bit 0.
int32_t read_packed_number(const uint8_t **code) {
    uint32_t x = 0;
    unsigned c;
    do {
        c = *(*code)++;
        x = (x << 7) + (c & 0x7f);
    } while (c & 0x80);
    int32_t half = (int32_t)x >> 1;
    return x & 1 ? -half : half;
}

// --- Builders, copyers and destroyers ---

// 08026A50
void *method_identity_26a50(void *self) { return self; }

// 08026A88. Fields are copied one after the other.
Point *copy_point(Point *to, const Point *from) {
    to->x = from->x;
    __asm__ volatile("" : : : "memory");
    to->y = from->y;
    return to;
}

static uintptr_t *construct_20(uintptr_t *o, uintptr_t methods) {
    if (!o && !(o = ALLOCATE(20)))
        return o;
    o[0] = methods;
    return o;
}

// 08026A94 and 08026AB0: 20 byte elements of options screens.
void *construct_option_row(void *o) { return construct_20(o, 0x08024068); }
void *construct_option_button(void *o) { return construct_20(o, 0x08024c78); }

// 08026B34. Eight bytes, left as is.
void *construct_pair(void *o) { return o ? o : ALLOCATE(8); }

// 08026B44. Backup recording of 356 bytes.
void *construct_record(void *r) {
    if (!r && !(r = ALLOCATE(356)))
        return r;
    CALL(Void1, 0x08008bc9)(r);
    return r;
}

// 08026EE0 and 080272A4. Same code as available_canvas_10: surface in +16, then base table.
void dispose_screen_canvas(uintptr_t *o, int release) {
    CALL(Void2, 0x0802135b)(o + 4, 0);
    o[0] = 0x08023bd0;
    if (release)
        CALL(Void1, FREE)(o);
}
