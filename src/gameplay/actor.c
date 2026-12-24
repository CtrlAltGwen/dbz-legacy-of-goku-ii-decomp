// Actors and player: player table methods (08025AB4) and basic methods of the actors they call
// (phase 35). Starting point: Ghidra drafts of build/pseudo, corrected on
// disassembly. Other functions are called to their original address.
#include "actor_types.h"

// 0801521C. Collision box of the current direction, worldwide.
void hit_box(Rect *out, const Actor *a) {
    const int32_t *box = (const int32_t *)(a->sheet + a->direction * 16 + 12);
    int32_t x = a->x256 >> 8, y = a->y256 >> 8;
    out->left = box[0] + x;
    out->top = box[1] + y;
    out->right = box[2] + x;
    out->bottom = box[3] + y;
}

// 080152E8. Current image, screen position and camera visibility.
int place_frame(Actor *a) {
    const Frame *f = (const Frame *)((const uint8_t *)a->animations[a->direction] + a->frame * 12);
    a->current = f;
    int32_t x = (a->x256 >> 8) + f->dx, y = (a->y256 >> 8) + f->dy;
    int32_t right = x + f->width, bottom = y + f->height;
    const int32_t *camera = CAMERA;
    a->screen_x = x - camera[7];
    a->screen_y = y - camera[8];
    a->bottom = bottom;
    return x < camera[5] && camera[3] < right && y < camera[6] && camera[4] < bottom;
}

// 08014860. Upload pixels from image by DMA 3, in 32-bit words.
void upload_frame(const Actor *a) {
    DMA3[0] = a->source;
    DMA3[1] = a->tile * 32 + 0x06010000;
    ((volatile uint16_t *)DMA3)[4] = a->bytes >> 2;
    ((volatile uint16_t *)DMA3)[5] = 0x8400;
}

// 08014786. OAM attributes of the actor; uncompress and upload the image when it changes. Returns
// 1 if a new image is ready.
int draw_actor(Actor *a, uint32_t **oam) {
    uint8_t buffer[4096] __attribute__((aligned(4)));
    uint32_t *o = *oam;
    *oam = o + 2;
    uint32_t word = a->current->attributes;
    o[0] = word;
    word = (word & 0xfe00ffff) | ((uint32_t)a->screen_x << 23 >> 7);
    o[0] = word;
    word = (word >> 8 << 8) | ((uint32_t)a->screen_y & 0xff);
    o[0] = word;
    uint32_t second = (o[1] & ~0xc00u) | ((uint32_t)a->flags << 26 >> 30 << 10);
    o[1] = second;
    o[1] = (second >> 10 << 10) | (a->tile & 0x3ff);
    const Frame *f = a->current;
    if (a->shown == f)
        return 0;
    a->shown = f;
    a->bytes = f->width * f->height;
    a->source = (uintptr_t)f->pixels;
    if (a->dictionary) {
        // The dictionary is changed to r2, which 0801F86A transmits to the ARM routine of 03000958 for
        // format 1.
        CALL(void (*)(const void *, void *, const uint8_t *), UNPACK_PACKED)
        (f->pixels, buffer, a->dictionary);
    } else {
        if (!f->pixels[0]) {
            a->source = (uintptr_t)(f->pixels + 2);
            return 1;
        }
        CALL(void (*)(const void *, void *), UNPACK)(f->pixels, buffer);
    }
    a->source = a->vram;
    DMA3[0] = (uintptr_t)buffer;
    DMA3[1] = a->vram;
    ((volatile uint16_t *)DMA3)[4] = a->bytes >> 2;
    ((volatile uint16_t *)DMA3)[5] = 0x8400;
    return 1;
}

// 080148E0. Remove the sprite and forget the uploaded image.
void hide_actor(Actor *a) {
    CALL(Void1, HIDE_SPRITE)(a);
    a->shown = 0;
}

// 0801DD38. Default answer to a question: 2 for question 15.
int default_answer(const Actor *a, int question) {
    (void)a;
    return question == 15 ? 2 : 0;
}

// 080148B6. Question to actor: if his method +12 refuses, 2 from 13.
int ask_actor(Actor *a, int question) {
    if (CALL(Int1, method(a, 12))(a))
        return default_answer(a, question);
    return question >= 13 ? 2 : 0;
}

// 08014650. Leaves the current state (method +12) and enters the new (+0).
void set_state(Actor *a, void *state) {
    CALL(Void2, method(a->state, 12))(a->state, (uintptr_t)a);
    a->state = state;
    CALL(Void2, method(state, 0))(state, (uintptr_t)a);
}

// 0801473E. One image: movement (+4), then status (+4 and +8).
void tick_actor(Actor *a) {
    CALL(Void2, method(a->motion, 4))(a->motion, (uintptr_t)a);
    CALL(Void2, method(a->state, 4))(a->state, (uintptr_t)a);
    CALL(Void2, method(a->state, 8))(a->state, (uintptr_t)a);
}

// 08014910. Basic destroyer: warns the attached object (+0 with 1).
void destroy_actor(Actor *a) {
    a->methods = ACTOR_METHODS;
    if (a->child)
        CALL(Void2, method(a->child, 0))(a->child, 1);
    release_actor(a);
}

// 08015802. Destructor of the player, then release if requested.
void destroy_player(Actor *a, int self) {
    a->methods = PLAYER_METHODS;
    FOCUS = 0;
    destroy_actor(a);
    if (self)
        CALL(Void1, FREE)(a);
}

// 08015826. An image of the player: controller (+4), then actor.
void tick_player(Actor *a) {
    CALL(Void2, method(a->controller, 4))(a->controller, (uintptr_t)a);
    tick_actor(a);
}

// 08015978. Switch to the player's n-number.
void enter_state(Actor *a, int n) { set_state(a, STATES[n]); }

// 08015986. True if player is in n.
int in_state(const Actor *a, int n) { return a->state == STATES[n]; }

// 080158C6. Hit: the +64 method can absorb. Otherwise method +40 with 32, and a type 1 event
// (table 08023D24) enters the queue.
int receive_hit(Actor *a, const uint8_t *hit) {
    if (!*(const int32_t *)(hit + 8))
        return 0;
    if (CALL(Int2, method(a, 64))(a, (uintptr_t)hit))
        return 1;
    CALL(Void2, method(a, 40))(a, 32);
    uint8_t *events = EVENTS;
    uint32_t *event = CALL(uint32_t * (*)(unsigned), ALLOC)(8);
    if (event) {
        event[1] = 1;
        event[0] = 0x08023d24;
    }
    uint32_t *queue = (uint32_t *)(events + 0x610);
    queue[1 + queue[0]++] = (uintptr_t)event;
    return 0;
}

// 0801487E. Messages common to all actors.
uintptr_t actor_message(Actor *a, int kind, uintptr_t arg) {
    switch (kind) {
    case 5: // Does the actor have these collision boxes?
        return (uintptr_t)a->sheet == arg ? (uintptr_t)a : 0;
    case 9: // force the next upload
        a->shown = 0;
        return 0;
    case 13:
        CALL(Void2, method(a->state, 16))(a->state, (uintptr_t)a);
        return 0;
    }
    return 0;
}

// 08013B08. Remove the head effect, switch to the next and start it (message 11).
void next_effect(void *effects, Effect *effect, Actor *a) {
    (void)effects;
    a->child = effect->next;
    effect->next = 0;
    CALL(Void2, method(effect, 0))(effect, 1);
    CALL(Int3, method(a, 36))(a, 11, 0);
}

// 08014938. Basic messages: attached effect (10-12), if not common.
uintptr_t base_message(Actor *a, int kind, uintptr_t arg) {
    Effect *effect = a->child;
    switch (kind) {
    case 10: // one image, including effect
        if (!effect) {
            CALL(Void2, method(a->state, 4))(a->state, (uintptr_t)a);
            CALL(Void2, method(a->motion, 4))(a->motion, (uintptr_t)a);
            return 0;
        }
        CALL(Void2, method(effect, 8))(effect, (uintptr_t)a);
        CALL(Void2, method(a->state, 4))(a->state, (uintptr_t)a);
        CALL(Void2, method(a->motion, 4))(a->motion, (uintptr_t)a);
        if (!CALL(Int2, method(a->child, 12))(a->child, (uintptr_t)a))
            return 1;
        effect = a->child;
        if (!effect->next && CALL(Int1, method(effect, 16))(effect))
            return 0;
        next_effect(EFFECTS, a->child, a);
        return 1;
    case 11: // start effect
        if (effect)
            CALL(Void2, method(effect, 4))(effect, (uintptr_t)a);
        return 0;
    case 12: // delete effect
        if (effect)
            CALL(Void2, method(effect, 0))(effect, 1);
        a->child = 0;
        return 0;
    }
    return actor_message(a, kind, arg);
}

// Collision of a message with a box: right and low terminals excluded.
static int overlaps(const Rect *box, const Rect *area) {
    return area->left < box->right && box->left < area->right && area->top < box->bottom &&
           box->top < area->bottom;
}

// Damage to a 0 or 1 message that touches the player.
static int struck(Actor *a, Message *m, const Rect *box) {
    if (!overlaps(box, &m->area))
        return 0;
    if (a->vulnerable) {
        a->direction = m->sender->direction ^ 1;
        CALL(Void2, ROLL_DAMAGE)(a, (uintptr_t)m->damage);
        CALL(Void2, method(a, 56))(a, (uintptr_t)m->reply);
    }
    return 1;
}

// Object associated with the active character, which is called the +offset method.
static void notify_member(unsigned offset) {
    const uint8_t *party = PARTY;
    unsigned index = party[party[0] * 28 + 20];
    void *member = *(void *const *)(MEMBERS + index * 20 + 16);
    CALL(Void1, method(member, offset))(member);
}

// 0801536C. Messages from collision box actors: probe (17) and visible actors (20).
uintptr_t box_message(Actor *a, int kind, uintptr_t arg) {
    Rect box;
    if (kind == 17) {
        const Probe *probe = (const Probe *)arg;
        if (probe->sender == a)
            return 0;
        hit_box(&box, a);
        if (!overlaps(&box, &probe->area))
            return 0;
        if (CALL(Int2, method(a, 44))(a, 6) || CALL(Int2, method(a, 44))(a, 7) ||
            CALL(Int2, method(a, 44))(a, 8))
            return 1;
        return CALL(Int2, method(a, 44))(a, 16) && a->frame >= 5;
    }
    if (kind != 20)
        return base_message(a, kind, arg);
    if (!CALL(Int1, method(a, 12))(a))
        return 0;
    int found = CALL(int (*)(const void *), FIND_KIND)(a->sheet);
    if (found == -1)
        return 0;
    VisibleList *list = (VisibleList *)arg;
    Visible *v = &list->entries[list->count++];
    v->kind = found;
    v->direction = a->direction;
    const Frame *f = a->current;
    int32_t x = (a->x256 >> 8) + f->dx, y = (a->y256 >> 8) + f->dy;
    const int32_t *camera = CAMERA;
    v->screen.left = x - camera[7];
    v->screen.top = y - camera[8];
    v->screen.right = x + f->width - camera[7];
    v->screen.bottom = y + f->height - camera[8];
    return 0;
}

// 08015A30. Player +36 method: messages.
uintptr_t player_message(Actor *a, int kind, Message *m) {
    Rect box;
    switch (kind) {
    case 7:
        return (uintptr_t)a;
    case 0:
        if (m->kind != 0 && m->kind != 2)
            return 0;
        hit_box(&box, a);
        return struck(a, m, &box);
    case 1:
        if (m->kind != 0 && m->kind != 2)
            return 0;
        CALL(Box, ACTOR_BOUNDS)(&box, a);
        return struck(a, m, &box);
    case 2:
        if (m->kind != 0 && m->kind != 2)
            return 0;
        hit_box(&box, a);
        return overlaps(&box, &m->area);
    case 8:
        notify_member(12);
        FOCUS = 0;
        break;
    case 9:
        notify_member(8);
        FOCUS = a;
        break;
    case 20:
        return 0;
    }
    return box_message(a, kind, (uintptr_t)m);
}

// Most hand to the actor (method +40 with 0: rest state).

typedef struct {
    uintptr_t methods;
    uint8_t row; // +4: animation line (state 08011DC0)
} State;

typedef void (*StateMethod)(State *, Actor *);

static inline void begin(Actor *a, uint8_t flags, unsigned row) {
    a->timer = 0;
    a->flags = flags;
    a->frame = 0;
    a->animations = (const Frame *const *)(a->sheet + row);
}

static inline unsigned count(Actor *a) {
    unsigned t = (uint16_t)(a->timer + 1);
    a->timer = t;
    return t;
}

static inline void idle(Actor *a) { CALL(Void2, method(a, 40))(a, 0); }

static inline void finish(State *s, Actor *a) { CALL(StateMethod, method(s, 20))(s, a); }

static void play_sound(uintptr_t engine, uintptr_t sound) {
    CALL(void (*)(uintptr_t, uintptr_t, int, int), PLAY_SOUND)(engine + 0x5c4, sound, 64, 0);
}

// 0801469C. Switch to common waiting status (03001388).
void rest(Actor *a) { set_state(a, RESTING); }

#define BEGIN(address, flags, row)                                                                 \
    void begin_##address(State *s, Actor *a) {                                                     \
        (void)s;                                                                                   \
        begin(a, flags, row);                                                                      \
    }

BEGIN(11b64, 40, 252)
BEGIN(11be8, 40, 348)
BEGIN(11c0c, 40, 156)
BEGIN(11c44, 40, 140)
BEGIN(11c7c, 40, 124)
BEGIN(11cac, 20, 268)
BEGIN(11cd0, 40, 220)
BEGIN(11d8c, 40, 364)
BEGIN(131a8, 40, 380)
BEGIN(131e4, 40, 300)
BEGIN(13224, 40, 412)
BEGIN(13264, 40, 92)
BEGIN(13298, 40, 316)
BEGIN(132d4, 40, 332)
BEGIN(13310, 40, 284)

// Animation of fixed duration, then rest: image = counter >> shift.
#define TIMED(address, limit, shift)                                                               \
    void tick_##address(State *s, Actor *a) {                                                      \
        (void)s;                                                                                   \
        unsigned t = count(a);                                                                     \
        if (t >= limit)                                                                            \
            idle(a);                                                                               \
        else                                                                                       \
            a->frame = t >> shift;                                                                 \
    }

TIMED(11c1e, 32, 4)
TIMED(11c56, 64, 4)
TIMED(131bc, 96, 4)
TIMED(132ac, 48, 4)
TIMED(132e8, 56, 3)

// Loop animation of four images of 8.
#define LOOP4(address)                                                                             \
    void tick_##address(State *s, Actor *a) {                                                      \
        (void)s;                                                                                   \
        a->frame = (unsigned)(a->timer += 1) << 27 >> 30;                                          \
    }

LOOP4(11cc0)
LOOP4(13276)
LOOP4(13324)

// End: back to rest.
#define IDLE(address)                                                                              \
    void end_##address(State *s, Actor *a) {                                                       \
        (void)s;                                                                                   \
        idle(a);                                                                                   \
    }

IDLE(11e1e)
IDLE(13284)
IDLE(13332)

// 08011B76. Two images, the second after 16; rest after 96.
void tick_11b76(State *s, Actor *a) {
    (void)s;
    unsigned t = count(a);
    if (t > 96)
        idle(a);
    else
        a->frame = t > 16;
}

// 08011BA4
void tick_11ba4(State *s, Actor *a) {
    (void)s;
    unsigned t = count(a);
    if (t >= 256)
        idle(a);
    else if (t > 224)
        a->frame = (int32_t)(256 - t) >> 4;
    else if (t < 32)
        a->frame = t >> 4;
    else
        a->frame = (t << 27 >> 31) + 2;
}

// 08011BFC. Flash: bit 6 of the meter.
void tick_11bfc(State *s, Actor *a) {
    (void)s;
    unsigned t = a->timer + 1;
    a->timer = t;
    a->frame = t << 25 >> 31;
}

// 08011C8E. Two images of 16, then common waiting state.
void tick_11c8e(State *s, Actor *a) {
    (void)s;
    unsigned t = count(a);
    if (t >= 64)
        rest(a);
    else
        a->frame = t >> 4;
}

// 08011CE2. Opening then loop; 160, sound and end of state (+20).
void tick_11ce2(State *s, Actor *a) {
    unsigned t = count(a);
    if (t >= 160) {
        play_sound(*(const uintptr_t *)0x0802c894, 0x084b876c);
        finish(s, a);
    } else if (t < 32) {
        a->frame = t >> 4;
    } else {
        a->frame = (t << 27 >> 31) + 2;
    }
}

// 08011D2C, 0801325A. End: common waiting state.
void end_11d2c(State *s, Actor *a) {
    (void)s;
    rest(a);
}

void end_1325a(State *s, Actor *a) {
    (void)s;
    rest(a);
}

// 08011D44. Like 08011C7C, with line 236.
void begin_11d44(State *s, Actor *a) {
    begin_11c7c(s, a);
    a->animations = (const Frame *const *)(a->sheet + 236);
}

// 08011DA0. Image 0 during 8, then alternate images 1 and 2.
void tick_11da0(State *s, Actor *a) {
    (void)s;
    unsigned t = count(a);
    if (t < 8)
        a->frame = 0;
    else
        a->frame = (t << 28 >> 31) + 1;
}

// 08011DC0. Animated line specific to the status object, and one of two sounds.
void begin_11dc0(State *s, Actor *a) {
    a->timer = 0;
    a->flags = 40;
    a->frame = 0;
    a->animations = (const Frame *const *)(a->sheet + s->row * 16 + 76);
    uintptr_t engine = *(const uintptr_t *)0x0802c898;
    int n = CALL(int (*)(int), RANDOM_BELOW)(2);
    play_sound(engine, 0x084b8658 + (n + 37) * 12);
}

// 08011DFC. Four images of 4, then end of state (+20).
void tick_11dfc(State *s, Actor *a) {
    unsigned t = count(a);
    if (t >= 16)
        finish(s, a);
    else
        a->frame = t >> 2;
}

// 08013162. Resets the bytes +355 and +356, then as 08013224.
void begin_13162(State *s, Actor *a) {
    uint8_t *bytes = (uint8_t *)a + 352;
    bytes[3] = 0;
    bytes[4] = 0;
    begin_13224(s, a);
}

// 08013176. End: 08012720 with 0.
void end_13176(State *s, Actor *a) {
    (void)s;
    CALL(Void2, LEAVE_ATTACK)(a, 0);
}

// 08013182. Output: bytes +355 and +356 to 128.
void exit_13182(State *s, Actor *a) {
    (void)s;
    uint8_t *bytes = (uint8_t *)a + 352;
    bytes[3] = 128;
    bytes[4] = 128;
}

// 080131F8. Four images of 32, then alternating 3 and 4 depending on the meter.
void tick_131f8(State *s, Actor *a) {
    (void)s;
    unsigned t = count(a);
    if (t < 128)
        a->frame = t >> 5;
    else if ((uint8_t)(t + 128) > 240)
        a->frame = 3;
    else
        a->frame = 4;
}

// 08013238. Four images of 16, then end of state (+20).
void tick_13238(State *s, Actor *a) {
    unsigned t = count(a);
    if (t >= 64)
        finish(s, a);
    else
        a->frame = t >> 4;
}

// 08013344. Expectation: random start counter.
void begin_13344(State *s, Actor *a) {
    (void)s;
    a->timer = CALL(int (*)(int), RANDOM_BELOW)(255);
    a->flags = 40;
    a->frame = 0;
    a->animations = (const Frame *const *)(a->sheet + 76);
}

// 08013360. Expectation: image 1 for 15 images out of 256.
void tick_13360(State *s, Actor *a) {
    (void)s;
    unsigned t = a->timer + 1;
    a->timer = t;
    a->frame = (uint8_t)t > 240;
}

typedef struct {
    uint8_t pad[18];
    uint16_t held, pressed; // +18, +20: keys held, newly supported
} Keys;

// Global pointers with 0802C89C.
typedef struct {
    const Keys *keys;     // 0300229C
    uintptr_t sound;      // 030026BC
    void *actors;         // 030013B0: list of actors
    const uint8_t *scene; // 03000F0C: +12 non-zero in combat zone
    const uint8_t *world; // 03000F30: collision card
    void *party;          // 030010AC
    void *talk;           // 030021BC
} Globals;
#define GLOBALS ((const Globals *)0x0802c89c)
#define AHEAD 0x0802c8b8                       // area in front of the actor, 16 bytes per direction
#define REACH 0x0802c8f8                       // impact area, 16 bytes per direction
#define DASH ((const int32_t(*)[2])0x0802c95c) // no race by direction
#define CLOCK (*(volatile int32_t *)0x03000e20) // images from boot
#define LAST_ARROW (*(uint16_t *)0x03001274)    // last arrow supported
#define LAST_TIME (*(int32_t *)0x03001294)      // and his image
#define OFFSET_RECT 0x08028341
#define STRIKE 0x0801e5b7
#define QUERY 0x0801e61b
#define TALK 0x0801f0c7
#define USE_COMMAND 0x08011ff3
#define CAN_STAND 0x08005157
#define SHAKE 0x080085d5

// Shot: Type 1 message to the actors in the area of strike.
typedef struct {
    uint8_t kind, pad1[3];
    Rect area;                   // +4
    uint8_t direction, pad21[3]; // +20: damage starts
    int32_t power;               // +24
    uintptr_t table;             // +28
    const Actor *sender;         // +32
    uint8_t reply[12];           // +36
    const Actor *source;         // +48
} Strike;
_Static_assert(__builtin_offsetof(Strike, source) == 48, "source");

static inline void center(Point *p, const Actor *a) { actor_point(p, a); }

static inline void offset_rect(Rect *r, uintptr_t table, const Actor *a, const Point *p) {
    CALL(void (*)(Rect *, uintptr_t, const Point *), OFFSET_RECT)(r, table + a->direction * 16, p);
}

static inline int query(int kind, const Rect *r) {
    return CALL(int (*)(void *, int, const Rect *), QUERY)(GLOBALS->actors, kind, r);
}

// Normal and loaded hits: same message, different reach and table.
static int strike_a(Actor *a, uintptr_t reach, uintptr_t table) {
    Point p;
    Strike strike;
    strike.sender = a;
    strike.direction = a->direction;
    strike.source = a;
    strike.table = table;
    strike.power = 1024;
    strike.kind = 1;
    center(&p, a);
    offset_rect(&strike.area, reach, a, &p);
    if (CALL(int (*)(void *, int, Strike *), STRIKE)(GLOBALS->actors, 0, &strike)) {
        uintptr_t engine = GLOBALS->sound;
        int n = CALL(int (*)(int), RANDOM_BELOW)(3);
        play_sound(engine, 0x084b8658 + (n + 34) * 12);
        return 1;
    }
    return 0;
}

// 08011F00. Button A: Talk or examine out of combat; in combat, hit in front of you (sound if
// an actor is hit), otherwise examine, then attack 40 to 42.
void press_a(Actor *a) {
    Point p;
    Rect r;
    if (!*(const int32_t *)(GLOBALS->scene + 12)) {
        center(&p, a);
        offset_rect(&r, AHEAD, a, &p);
        query(3, &r);
        return;
    }
    if (!strike_a(a, REACH, 0x08028f28)) {
        Point q;
        Rect ahead;
        center(&q, a);
        offset_rect(&ahead, AHEAD, a, &q);
        if (query(3, &ahead))
            return;
        if (CALL(int (*)(void *), TALK)(GLOBALS->talk))
            return;
    }
    int n = CALL(int (*)(int), RANDOM_BELOW)(3);
    CALL(Void2, method(a, 40))(a, n + 40);
}

// Buttons A and B, common to the three states.
static void buttons(Actor *a) {
    unsigned pressed = GLOBALS->keys->pressed;
    if (pressed & 1)
        press_a(a);
    else if (pressed & 2)
        CALL(Void1, USE_COMMAND)(a);
}

typedef struct {
    uintptr_t methods;
    int32_t wait; // +4: waiting images
} Idle;

// 0801203E. Entry pending.
void begin_idle(Idle *s, Actor *a) {
    begin_13344((State *)s, a);
    s->wait = 0;
}

// 0801204C. Wait: rest after 1024 images if the plug allows, walk on an arrow, run on an arrow
// typed twice in less than 20 images.
void follow_idle(Idle *s, Actor *a) {
    if (++s->wait > 1024) {
        if (a->sheet[2] > 14 && *(const int32_t *)(a->sheet + 300))
            CALL(Void2, method(a, 40))(a, 14);
        else
            s->wait = 0;
    }
    if ((uint8_t)GLOBALS->keys->held >> 4) {
        if (GLOBALS->keys->pressed & 0x20)
            a->direction = 2;
        if (GLOBALS->keys->pressed & 0x10)
            a->direction = 3;
        if (GLOBALS->keys->pressed & 0x40)
            a->direction = 1;
        if (GLOBALS->keys->pressed & 0x80)
            a->direction = 0;
        CALL(Void2, method(a, 40))(a, 1);
    }
    unsigned arrow = GLOBALS->keys->pressed & 0xf0;
    if (arrow) {
        int32_t now = CLOCK;
        if ((uint32_t)(now - LAST_TIME) < 20 && !(arrow & ~-arrow) && (LAST_ARROW & arrow))
            CALL(Void2, method(a, 40))(a, 13);
        LAST_ARROW = arrow;
        LAST_TIME = now;
    }
    buttons(a);
}

static inline int stand(const Point *p, Actor *a) {
    return CALL(int (*)(const uint8_t *, const Point *, const uint8_t *), CAN_STAND)(GLOBALS->world,
                                                                                     p, a->size);
}

// 08012236. Race: as long as the arrow is held, advance of DASH × speed (+396) and unloads with
// the other arrows (+392). Against an obstacle: shaking, condition 31 and sound.
void follow_dash(State *s, Actor *a) {
    (void)s;
    if (LAST_ARROW & ~GLOBALS->keys->held) {
        CALL(Void2, method(a, 40))(a, 0);
    } else {
        int32_t *position = &a->x256;
        const int32_t *step = DASH[a->direction];
        int32_t speed = *(const int32_t *)((const uint8_t *)a + 396);
        int32_t x = position[0] + step[0] * speed;
        int32_t y = position[1] + step[1] * speed;
        Point p = {x >> 8, y >> 8};
        if (!stand(&p, a)) {
            CALL(void (*)(uintptr_t, int, int), SHAKE)(0x03001084, 8, 100);
            CALL(Void2, method(a, 40))(a, 31);
            play_sound(GLOBALS->sound, 0x084b8658 + 648);
        } else {
            position[0] = x;
            position[1] = y;
            int32_t side = *(const int32_t *)((const uint8_t *)a + 392);
            if ((GLOBALS->keys->held & 0x40) && a->direction != 1)
                y -= side;
            if ((GLOBALS->keys->held & 0x80) && a->direction != 0)
                y += side;
            if ((GLOBALS->keys->held & 0x20) && a->direction != 2)
                x -= side;
            if ((GLOBALS->keys->held & 0x10) && a->direction != 3)
                x += side;
            p = (Point){x >> 8, y >> 8};
            if (stand(&p, a)) {
                position[0] = x;
                position[1] = y;
            }
        }
    }
    buttons(a);
}

// 0801238E. Rest: an arrow returns to waiting.
void follow_rest(State *s, Actor *a) {
    (void)s;
    if ((uint8_t)GLOBALS->keys->held >> 4)
        CALL(Void2, method(a, 40))(a, 0);
    buttons(a);
}

// Phase 39. Attacks 40 to 42 each have their own line and indicator.
typedef struct {
    State state;
    uint32_t can_chain;
} Attack;

_Static_assert(__builtin_offsetof(Attack, can_chain) == 8, "ALFP attack flag");

// 080126C6
void begin_attack(Attack *attack, Actor *a) {
    attack->can_chain = 1;
    begin_11dc0(&attack->state, a);
}

// 080126D2. End of animation, via the +20 method.
void finish_attack(Attack *attack, Actor *a) {
    unsigned next = 0;
    if (attack->can_chain && (GLOBALS->keys->held & 1)) {
        const uint8_t *party = GLOBALS->party;
        const uint32_t *flags = (const uint32_t *)(party + 32 + 28 * party[0]);
        if (*flags & 4)
            next = 39;
    }
    CALL(Void2, method(a, 40))(a, next);
}

// 08012712. Method +16, called on message 13.
void cancel_combo(Attack *attack, Actor *a) {
    (void)a;
    attack->can_chain = 0;
}

// Phase 40. Status 39.
typedef struct {
    uintptr_t methods;
    uint32_t released, remaining;
} Charge;

typedef struct {
    uintptr_t methods;
    uint8_t timer, step, pad[2];
} ChargeMotion;

#define CHARGE_STEP ((const Point *)0x0802c99c)
#define CHARGE_REACH 0x0802c9bc
#define CHARGE_PASSABLE 0x0800517d

// Phase 41. Movement may also modify the sprite indices. 08014676
void set_motion(Actor *a, void *motion) {
    CALL(Void2, method(a->motion, 12))(a->motion, (uintptr_t)a);
    a->motion = motion;
    CALL(Void2, method(motion, 0))(motion, (uintptr_t)a);
}

// 080146D0. Restore dictionary before moving out. The ROM keeps the last conversion to +40.
void reset_motion_effect(Actor *a) {
    if (a->dictionary) {
        a->shown = 0;
        a->dictionary = a->base_dictionary;
    }
    set_motion(a, RESTING);
}

// 08014702
void remap_sprite(Actor *a, const uint8_t *map) {
    a->remap = map;
    if (!a->base_dictionary)
        a->dictionary = map;
    else if (!map)
        a->dictionary = a->base_dictionary;
    else {
        a->dictionary = a->mapped;
        for (unsigned i = 0; i < 256; ++i)
            a->mapped[i] = map[a->base_dictionary[i]];
    }
    a->shown = 0;
}

// 0801399C. Progression by steps to exceed 128 included.
void tick_charge_ramp(ChargeMotion *motion, Actor *a) {
    const uint8_t *const *maps = (const uint8_t *const *)0x0802cd2c;
    if (motion->timer > 128)
        return;
    motion->timer += motion->step;
    const uint8_t *map = maps[motion->timer >> 5];
    if (a->remap != map)
        remap_sprite(a, map);
}

// 08013A74. Four four-step bearings at full load.
void tick_charge_pulse(ChargeMotion *motion, Actor *a) {
    const uint8_t *const *maps = (const uint8_t *const *)0x0802cd78;
    ++motion->timer;
    const uint8_t *map = maps[(motion->timer >> 2) & 3];
    if (a->remap != map)
        remap_sprite(a, map);
}

// 080139C6 and 08013A96. +12 method common to both movements.
void free_charge_motion(ChargeMotion *motion, Actor *a) {
    (void)a;
    CALL(Void1, FREE)(motion);
}

static void charge_motion(Actor *a, uintptr_t methods) {
    ChargeMotion *motion = CALL(ChargeMotion * (*)(unsigned), ALLOC)(8);
    if (motion) {
        motion->methods = methods;
        motion->timer = 0;
        if (methods == 0x08025070)
            motion->step = 8;
    }
    set_motion(a, motion);
}

// 080124A8
void begin_charge(Charge *s, Actor *a) {
    begin_132d4((State *)s, a);
    s->remaining = 16;
    s->released = 0;
    charge_motion(a, 0x08025070);
}

// 080124D8. The +8 method ensures all the progress.
void tick_charge(Charge *s, Actor *a) {
    (void)s;
    (void)a;
}

// 080124DA
void follow_charge(Charge *s, Actor *a) {
    const uint8_t *party = GLOBALS->party;
    const uint8_t *form = MEMBERS + 20 * party[28 * party[0] + 20];
    if (!s->released) {
        if (GLOBALS->keys->held & 1) {
            if (a->frame < form[7])
                a->frame = count(a) >> 2;
            else if (s->remaining && !--s->remaining)
                charge_motion(a, 0x08024ee0);
            return;
        }
        s->released = 1;
        reset_motion_effect(a);
        if (s->remaining) {
            idle(a);
            return;
        }
        a->vulnerable = 0;
    }

    const Point *step = &CHARGE_STEP[a->direction];
    int32_t speed = *(const int32_t *)(form + 12);
    Point pos = {a->x256 + step->x * speed, a->y256 + step->y * speed};
    if (CALL(int (*)(const uint8_t *, Point *, const uint8_t *), CHARGE_PASSABLE)(GLOBALS->world,
                                                                                  &pos, a->size)) {
        a->x256 = pos.x;
        a->y256 = pos.y;
    }
    unsigned t = count(a);
    a->frame = t >> 2;
    // The Thumb registry offset uses low byte of the bit number.
    unsigned bit = (uint8_t)a->frame;
    if (!(t & 3) && bit < 8 && (form[8] & (1u << bit)))
        strike_a(a, CHARGE_REACH, 0x08028f38);
    if (a->frame >= form[6])
        idle(a);
}

// 0801267C
void exit_charge(Charge *s, Actor *a) {
    a->vulnerable = 1;
    if (!s->released)
        reset_motion_effect(a);
}

// 08012694. Message 13.
void cancel_charge(Charge *s, Actor *a) {
    (void)s;
    idle(a);
}

// Phase 42. Four player profiles (methods +0 and +4).
static Stats *active_stats(void) {
    Party *party = (Party *)0x030010ac;
    return &party->roster[party->active];
}

static void form_stats(Actor *a, unsigned strength, unsigned power, unsigned endurance, int walk,
                       int dash) {
    a->strength = strength;
    a->power = power;
    a->endurance = endurance;
    a->modifiers[0] = a->modifiers[1] = 128;
    a->walk_speed = walk;
    a->dash_speed = dash;
    a->form_timer = 0;
}

void init_form_135c8(void *self, Actor *a) {
    (void)self;
    form_stats(a, 100, 100, 100, 512, 832);
}

static void boost_form(Actor *a, unsigned bonus, unsigned power, int walk, int dash) {
    const Stats *s = active_stats();
    form_stats(a, (s->strength >> 8) + bonus, (s->power >> 8) + power, (s->endurance >> 8) + bonus,
               walk, dash);
}

void init_form_13682(void *self, Actor *a) {
    (void)self;
    boost_form(a, 15, 10, 192, 448);
}

void init_form_137a8(void *self, Actor *a) {
    (void)self;
    boost_form(a, 10, 10, 448, 768);
}

void init_form_138a2(void *self, Actor *a) {
    (void)self;
    boost_form(a, 6, 6, 448, 768);
}

static void heal_form(Stats *s) {
    int hp = s->hp.current + ((s->hp.maximum * 0x290) >> 16);
    s->hp.current = hp > s->hp.maximum ? s->hp.maximum : hp;
}

void tick_form_135fe(void *self, Actor *a) {
    (void)self;
    a->form_timer += 0xccd;
    if (a->form_timer < 65536)
        return;
    Stats *s = active_stats();
    if (!s->hp.current)
        return;
    heal_form(s);
    a->form_timer &= 0xffff;
}

static void drain_form(Actor *a, unsigned rate, int heal) {
    if (CALL(Int2, method(a, 44))(a, 36))
        return;
    a->form_timer += rate;
    if (a->form_timer < 65536)
        return;
    Stats *s = active_stats();
    if (heal) {
        if (!s->hp.current)
            return;
        heal_form(s);
    }
    s->ki.current = s->ki.current > 0 ? s->ki.current - 1 : 0;
    if (!s->ki.current && (heal || s->hp.current))
        CALL(Void2, method(a, 40))(a, 36);
    a->form_timer &= 0xffff;
}

void tick_form_136da(void *self, Actor *a) {
    (void)self;
    drain_form(a, 0x667, 0);
}

void tick_form_137fe(void *self, Actor *a) {
    (void)self;
    drain_form(a, 0xccd, 0);
}

void tick_form_138f8(void *self, Actor *a) {
    (void)self;
    drain_form(a, 0xccd, 1);
}

// Three tables share the same sound in +8 and +12.
void play_form_sound(void) { play_sound(GLOBALS->sound, 0x084b88ec); }

void stop_form_sound(void) {
    CALL(Void2, 0x080200d3)((void *)(GLOBALS->sound + 0x5c4), 0x084b88ec);
}

// Two temporary effects of three steps and a cycle of 32 steps.
static void countdown_remap(ChargeMotion *motion, Actor *a, const uint8_t *const *maps) {
    if (!--motion->timer) {
        reset_motion_effect(a);
        return;
    }
    const uint8_t *map = maps[motion->timer >> 2];
    if (a->remap != map)
        remap_sprite(a, map);
}

void tick_remap_139d4(ChargeMotion *motion, Actor *a) {
    countdown_remap(motion, a, (const uint8_t *const *)0x0802cd40);
}

void tick_remap_13a0c(ChargeMotion *motion, Actor *a) {
    countdown_remap(motion, a, (const uint8_t *const *)0x0802cd4c);
}

void tick_remap_cycle(ChargeMotion *motion, Actor *a) {
    const uint8_t *const *maps = (const uint8_t *const *)0x0802cd58;
    ++motion->timer;
    const uint8_t *map = maps[(motion->timer >> 2) & 7];
    if (a->remap != map)
        remap_sprite(a, map);
}

// Phase 43. Alternative waiting and short animations.
void begin_13378(State *s, Actor *a) {
    begin_13344(s, a);
    a->animations = (const Frame *const *)(a->sheet + 428);
}

void begin_13398(State *s, Actor *a) {
    (void)s;
    begin(a, 40, 108);
    a->frame = 2;
}

void tick_133ac(State *s, Actor *a) {
    (void)s;
    a->frame = 2;
    rest(a);
}

BEGIN(133bc, 40, 380)

void tick_133d0(State *s, Actor *a) {
    unsigned t = count(a);
    if (t < 16)
        a->frame = t >> 3;
    else
        tick_133ac(s, a);
}

void begin_133f2(State *s, Actor *a) {
    begin_133bc(s, a);
    a->frame = 3;
}

void tick_13408(State *s, Actor *a) {
    (void)s;
    if (count(a) >= 8)
        idle(a);
}

// Phase 44. Table status 08026274, with an object from table 080262B0.
typedef struct {
    uintptr_t methods;
    uint8_t body[1024];
    uint32_t elapsed, duration;
} WorldAnimation;

typedef struct {
    uintptr_t methods;
    WorldAnimation *animation;
} WorldState;

void begin_world_animation(WorldState *s, Actor *a) {
    begin(a, 40, 220);
    WorldAnimation *animation = CALL(WorldAnimation * (*)(unsigned), ALLOC)(sizeof *animation);
    if (animation) {
        CALL(Void1, 0x08010ffd)(animation);
        animation->duration = 180;
        animation->elapsed = 0;
        animation->methods = 0x080262b0;
    }
    s->animation = animation;
}

void tick_world_animation(WorldState *s, Actor *a) {
    unsigned t = count(a);
    a->frame = t < 32 ? t >> 4 : 2 + ((t >> 4) & 1);
    if (t > 120 && CALL(Int1, method(s->animation, 20))(s->animation))
        idle(a);
}

void exit_world_animation(WorldState *s) {
    if (s->animation)
        CALL(Void2, method(s->animation, 0))(s->animation, 1);
    s->animation = 0;
}

// Phase 45. Each effect starts with the table and the link to the next. +12 methods return 1 when
// the effect can end.
typedef struct {
    Effect link;
    uint32_t value;
} ValueEffect;

// 08013C60 and 08013C74. L-state 0 is requested but never expected.
void start_state_effect(ValueEffect *e, Actor *a) { CALL(Void2, method(a, 40))(a, e->value); }

int state_effect_done(ValueEffect *e, Actor *a) {
    return !e->value || !CALL(Int2, method(a, 44))(a, e->value);
}

// 08013C44 and 08013DA0.
int effect_done(const ValueEffect *e) { return e->value == 0; }

// 08014084 and 08014148. The counter is preceded by other parameters.
int effect_done_12(const uint32_t *words) { return words[3] == 0; }

int effect_done_24(const uint32_t *words) { return words[6] == 0; }

// 080140EC. The test is for the result of the decrementation.
int countdown_effect(ValueEffect *e) { return --e->value == 0; }

// Phase 46. An actor target is in 1/256 pixel, a point in pixels. At equal distance, only
// the target of an actor favours the horizontal.
static uint8_t facing(int32_t dx, int32_t dy, int horizontal_tie) {
    int32_t x = dx < 0 ? -dx : dx;
    int32_t y = dy < 0 ? -dy : dy;
    if (x > y || (horizontal_tie && x == y))
        return dx > 0 ? 3 : 2;
    return dy > 0 ? 0 : 1;
}

// 08014098
void face_effect_actor(const ValueEffect *e, Actor *a) {
    const Actor *target = (const Actor *)e->value;
    if (target)
        a->direction = facing(target->x256 - a->x256, target->y256 - a->y256, 1);
}

// 08013E44
typedef struct {
    Effect link;
    Point target;
} PointEffect;

void face_effect_point(const PointEffect *e, Actor *a) {
    a->direction = facing(e->target.x - (a->x256 >> 8), e->target.y - (a->y256 >> 8), 0);
    CALL(Void2, method(a, 40))(a, 5);
}

// 08014178 and 08014180
void set_effect_direction(const ValueEffect *e, Actor *a) { a->direction = e->value; }

void set_effect_flags(const ValueEffect *e, Actor *a) { a->flags = e->value; }

// 080140FC
void play_effect_sound(const ValueEffect *e) {
    play_sound(GLOBALS->sound, 0x084b8658 + 12 * e->value);
}

// 08013F78. Same movement as the first temporary phase 42 conversion.
void start_remap_effect(Effect *e, Actor *a) {
    (void)e;
    ChargeMotion *motion = CALL(ChargeMotion * (*)(unsigned), ALLOC)(8);
    if (motion) {
        motion->methods = 0x08024a58;
        motion->timer = 12;
    }
    set_motion(a, motion);
}

// Phase 48. Effects actions: target, fire, route, beam and camera.
#define ACTORS (*(void *const *)0x0802cd88) // 030013B0, list of actors
#define DIVIDE 0x080223e1                   // (Divisor, dividend)
#define MUZZLE 0x0801528b                   // start a shot, according to the direction
#define RESERVE 0x0801e81f                  // place for tiles d
#define ADD_ACTOR 0x0801e0c9
#define REMOVE_ACTOR 0x0801e0db
#define CREATE_BURST 0x08018229
#define SHAKER ((void *)0x03001084)

static void reserve_tiles(unsigned bytes) {
    CALL(void (*)(void *, unsigned), RESERVE)(ACTORS, bytes);
}

void image_box(Rect *out, const Actor *a);

static void add_actor(void *actor) { CALL(void (*)(void *, void *), ADD_ACTOR)(ACTORS, actor); }

static void muzzle(Point *p, const Actor *a) {
    CALL(void (*)(Point *, const Actor *), MUZZLE)(p, a);
}

static void middle(Point *p, const Rect *r) {
    p->x = (r->left + r->right) >> 1;
    p->y = (r->top + r->bottom) >> 1;
}

// speed is 1/65536 pixel per image on the longest axis. The speed obtained is 1/256 pixel.
static int32_t aim(Point *velocity, const Point *from, const Point *to, int32_t speed) {
    int32_t dx = to->x - from->x, dy = to->y - from->y;
    int32_t x = dx < 0 ? -dx : dx, y = dy < 0 ? -dy : dy;
    int32_t distance = x > y ? x : y;
    velocity->x = CALL(int32_t(*)(int32_t, int32_t), DIVIDE)(distance << 8, dx * speed);
    velocity->y = CALL(int32_t(*)(int32_t, int32_t), DIVIDE)(distance << 8, dy * speed);
    return distance;
}

typedef struct {
    Effect link;
    int32_t timer;       // +8
    const Actor *target; // +12
    int32_t speed;       // +16 : 1/65536 of pixel per image
} ShotEffect;

// 08013B3C and 08013C98. Turns towards the target and takes the shooting pose (state 5).
void begin_shot_effect(const ShotEffect *e, Actor *a) {
    ValueEffect facing_effect = {{0, 0}, (uintptr_t)e->target};
    face_effect_actor(&facing_effect, a);
    CALL(Void2, method(a, 40))(a, 5);
}

// Shooting starts when the meter reaches 16.
static void tick_shot(ShotEffect *e, Actor *a, unsigned tiles, uintptr_t create) {
    if (--e->timer != 16)
        return;
    Point from, to, velocity;
    Rect box;
    muzzle(&from, a);
    hit_box(&box, e->target);
    middle(&to, &box);
    aim(&velocity, &from, &to, e->speed);
    reserve_tiles(tiles);
    add_actor(CALL(void *(*)(void *, const Point *, const Point *, int, const Actor *),
                   create)(0, &from, &velocity, a->direction, e->target));
}

void tick_shot_13b7e(ShotEffect *e, Actor *a) { tick_shot(e, a, 0x400, 0x08019809); }

void tick_shot_13cda(ShotEffect *e, Actor *a) { tick_shot(e, a, 0x100, 0x08019951); }

// 08013DBC and 08013E1A. Sclat in the center of the image, staggered, or in one point.
static void burst(const Point *p) {
    add_actor(CALL(void *(*)(void *, const Point *, int), CREATE_BURST)(0, p, 39));
}

void burst_on_actor(const PointEffect *e, const Actor *a) {
    Rect image;
    Point p;
    image_box(&image, a);
    reserve_tiles(0x400);
    middle(&p, &image);
    p.x += e->target.x;
    p.y += e->target.y;
    burst(&p);
}

void burst_at_point(const PointEffect *e) {
    reserve_tiles(0x400);
    burst(&e->target);
}

// 08013EA6 and 08013F5A. Shooting to a point; the effect awaits the finish.
typedef struct {
    Effect link;
    Point target;   // +8
    int32_t speed;  // +16 : 1/65536 of pixel per image
    int32_t timer;  // +20
    int32_t flight; // +24: images before arrival
    void *shot;     // +28
} PointShotEffect;

void tick_point_shot(PointShotEffect *e, Actor *a) {
    if (!e->timer || --e->timer != 16)
        return;
    Point from, velocity;
    muzzle(&from, a);
    int32_t distance = aim(&velocity, &from, &e->target, e->speed);
    e->flight =
        CALL(int32_t(*)(int32_t, int32_t), DIVIDE)(e->speed, (distance << 16) + e->speed - 1);
    reserve_tiles(0x100);
    e->shot = CALL(void *(*)(void *, const Point *, const Point *, int, const Actor *),
                   0x08019951)(0, &from, &velocity, a->direction, 0);
    add_actor(e->shot);
}

int point_shot_done(PointShotEffect *e) {
    if (--e->flight)
        return 0;
    CALL(Void1, 0x080199dd)(e->shot);
    return 1;
}

// The first word of departure is zero, the speed is in 1/256.
typedef struct {
    uint32_t zero;
    int16_t x, y;  // +4: arrival, in pixels
    int16_t speed; // +8
} Route;

typedef struct {
    uintptr_t methods;
    int32_t dx, dy; // +4: not in 1/256 pixel
    int16_t x, y;   // +12
    uint16_t steps; // +16
} Path;

typedef struct {
    Effect link;
    int32_t done;  // +8
    Path *path;    // +12
    int32_t x, y;  // +16: arrival or offset
    int32_t speed; // +24
} PathEffect;

static void freeze(Actor *a) { CALL(Void1, method(a, 48))(a); }

static void thaw(Actor *a) { CALL(Void1, method(a, 52))(a); }

// 08013F9C. Race (state 12) with two pixels per image.
void begin_run_effect(PathEffect *e, Actor *a) {
    Route route = {0, e->x, e->y, 0x200};
    freeze(a);
    e->path = CALL(Path * (*)(const Route *, Actor *), 0x08003a8d)(&route, a);
}

// 0801426C. March (state 1) at one pixel per image.
void start_walk(PathEffect *e, const Point *to, Actor *a) {
    Route route = {0, to->x, to->y, 0x100};
    freeze(a);
    e->path = CALL(Path * (*)(const Route *, Actor *), 0x08003a59)(&route, a);
}

// 080143C0, 0801438A
void begin_walk_effect(PathEffect *e, Actor *a) { start_walk(e, (const Point *)&e->x, a); }

typedef struct {
    Effect link;
    int32_t done;
    Path *path;
    uint32_t value; // +16
    Point offset;   // +20
} StepEffect;

void begin_step_effect(StepEffect *e, Actor *a) {
    Point p;
    center(&p, a);
    p.x += e->offset.x;
    p.y += e->offset.y;
    start_walk((PathEffect *)e, &p, a);
}

// 08014360. Builder of the previous, on-site or allocated.
StepEffect *create_step_effect(StepEffect *e, uint32_t value, const Point *offset) {
    if (!e) {
        e = CALL(StepEffect * (*)(unsigned), ALLOC)(sizeof *e);
        if (!e)
            return 0;
    }
    e->link.next = 0;
    e->done = 0;
    e->path = 0;
    e->link.methods = 0x08025f54;
    e->value = value;
    e->offset = *offset;
    return e;
}

// 080141E4. Slide: neither the laying nor the steering changes.
void begin_slide_effect(PathEffect *e, Actor *a) {
    Route route = {0, e->x, e->y, (e->speed * 0x290) >> 8};
    uint8_t direction = a->direction;
    freeze(a);
    Path *path = CALL(Path * (*)(unsigned), ALLOC)(20);
    if (path) {
        CALL(void (*)(Path *, const Route *, Actor *), 0x08003681)(path, &route, a);
        path->methods = 0x0802465c;
    }
    e->path = path;
    a->direction = direction;
}

// 080141A8. A step of slipping; the last one puts the actor on the finish.
int step_slide(Path *path, Actor *a) {
    a->x256 += path->dx;
    a->y256 += path->dy;
    if (--path->steps)
        return 0;
    a->x256 = path->x << 8;
    a->y256 = path->y << 8;
    return 1;
}

// 080142DE, 08014326, 08014314 and 080142A2. Common journeys.
void tick_path_effect(PathEffect *e, Actor *a) {
    e->done = CALL(Int2, method(e->path, 8))(e->path, (uintptr_t)a);
    if (!e->done)
        return;
    thaw(a);
    CALL(Void2, method(e, 20))(e, (uintptr_t)a);
}

int path_effect_done(const PathEffect *e) { return e->done; }

void finish_path_effect(PathEffect *e, Actor *a) {
    (void)e;
    idle(a);
}

void destroy_path_effect(PathEffect *e, int self) {
    e->link.methods = 0x080252a4;
    if (e->path)
        CALL(Void1, method(e->path, 4))(e->path);
    e->link.methods = 0x08024244;
    if (e->link.next)
        CALL(Void2, method(e->link.next, 0))(e->link.next, 1);
    if (self)
        CALL(Void1, FREE)(e);
}

// 08014238. Place the actor in one point.
void place_effect(const PointEffect *e, Actor *a) {
    freeze(a);
    a->x256 = e->target.x << 8;
    a->y256 = e->target.y << 8;
    thaw(a);
}

// 08014158. Remove the actor from the list.
void remove_effect(const Effect *e, Actor *a) {
    (void)e;
    freeze(a);
    CALL(void (*)(void *, Actor *), REMOVE_ACTOR)(ACTORS, a);
}

// 08013FD4, 08014028
typedef struct {
    Effect link;
    void *beam;      // +8
    int32_t timer;   // +12
    int32_t release; // +16: Shooting starts at this value
} BeamEffect;

void begin_beam_effect(BeamEffect *e, Actor *a) {
    Rect box;
    Point p;
    hit_box(&box, a);
    middle(&p, &box);
    e->beam = CALL(void *(*)(void *, const Point *, int, Actor *), 0x08019a99)(0, &p, 0, a);
    add_actor(e->beam);
    CALL(Void2, method(a, 40))(a, 30);
}

void tick_beam_effect(BeamEffect *e, Actor *a) {
    if (!e->timer)
        return;
    --e->timer;
    if (e->timer == e->release) {
        Point p;
        const Point *offset = (const Point *)0x0802cd9c + a->direction;
        muzzle(&p, a);
        p.x += offset->x;
        p.y += offset->y;
        CALL(void (*)(void *, int, const Point *), 0x080188dd)(e->beam, a->direction, &p);
    } else if (!e->timer) {
        CALL(Void1, 0x08018981)(e->beam);
    }
}

// 08014128. Folded back and forth from the palette to a color.
typedef struct {
    Effect link;
    int32_t red, green, blue; // +8
    int32_t duration, timer;  // +20, +24
    int32_t turn, rate;       // +28, +32
} FadeEffect;

void tick_fade_effect(FadeEffect *e) {
    int32_t t = --e->timer;
    if (t > e->turn)
        t = e->duration - t;
    CALL(void (*)(int, int, int, int), 0x08009ed9)(e->red, e->green, e->blue, e->rate * t);
}

// 08014188 and 08014196. Screen screen set; duration in +12, force in +8.
void start_shake_effect(const PointEffect *e) {
    CALL(void (*)(void *, int, int), SHAKE)(SHAKER, e->target.y, e->target.x);
}

int shake_effect_done(void) { return *(const volatile int32_t *)0x03001090 == 0; }

// 08014334. True if an actor in the area responds to the probe (message 17).
int probe_effect(const Effect *e, const Actor *a) {
    (void)e;
    Probe probe;
    probe.sender = a;
    hit_box(&probe.area, a);
    return CALL(int (*)(void *, int, const Probe *), QUERY)(ACTORS, 17, &probe) != 0;
}

// 080143D0. Drop_reward event: notes the position of the loot in 0300104C, then calls
// the function rowed at the top of its plug.
typedef struct {
    Effect link;
    uint32_t first, second; // +8
    void *object;           // +16
} CallEffect;

void call_effect(const CallEffect *e) {
    ((uint32_t *)0x0300104c)[0] = e->first;
    ((uint32_t *)0x0300104c)[1] = e->second;
    CALL(Void1, *(const uintptr_t *)e->object)(e->object);
}

// Phase 49. Construction of actors, enemies and characters.
#define MARK_CELLS 0x080051d1                      // (rectangle, mask, free)
#define GROUND (*(uint32_t *const *)0x03000f9c)    // mask characters
#define OCCUPANCY (*(uint32_t *const *)0x03000fa4) // dynamic mask
#define TALKING (*(Actor **)0x0300138c)            // Character Who Speaks
#define ENEMY_STATES ((void *const *)0x0802cde4)
#define FIND_SHEET 0x080061bd
#define INIT_COMMANDS 0x08004229

// Number displayed above an actor.
typedef struct Number {
    uint8_t pad0[20];
    int32_t value; // +20
} Number;

typedef struct {
    int32_t reward, health;
    int32_t behaviour;      // +8
    uint8_t attributes[12]; // +12: five bytes copied into the actor
} Kind;
_Static_assert(sizeof(Kind) == 24, "Kind");

typedef struct {
    uint8_t actor[384];
    const Kind *kind;            // +384
    void *reward;                // +388
    int32_t health;              // +392
    uint8_t direction, detached; // +396, +397: detached from the dynamic mask
    uint8_t pad398[2];
    void *running; // +400: script in progress
    uint8_t pad404[8];
    void *control[21]; // +412: behaviour
} Enemy;
_Static_assert(__builtin_offsetof(Enemy, control) == 412 && sizeof(Enemy) == 496, "Enemy");

// Descriptors of the cartridge, with their manufacturer in +0.
typedef struct {
    uintptr_t create, unknown;
    int32_t kind;        // +8
    Point16 position;    // +12
    int32_t sheet;       // +16
    void *reward;        // +20
    uint32_t commands[]; // +24
} EnemyEntry;

typedef struct {
    uintptr_t create, unknown;
    Point16 position;    // +8
    const void *script;  // +12
    int32_t sheet;       // +16
    uint32_t commands[]; // +20
} PersonEntry;

static void mark(const Rect *r, uint32_t *cells, int available) {
    CALL(void (*)(const Rect *, uint32_t *, int), MARK_CELLS)(r, cells, available);
}

static void bounds(Rect *r, const Actor *a) { CALL(Box, ACTOR_BOUNDS)(r, a); }

static const uint8_t *find_sheet(int n) { return CALL(const uint8_t *(*)(int), FIND_SHEET)(n); }

// 0801517E. Position in pixels.
void actor_point(Point *p, const Actor *a) {
    p->x = a->x256 >> 8;
    p->y = a->y256 >> 8;
}

// 080151D8. Rectangle of the current image in the world.
void image_box(Rect *out, const Actor *a) {
    const Frame *f = a->current;
    int32_t x = (a->x256 >> 8) + f->dx, y = (a->y256 >> 8) + f->dy;
    out->left = x;
    out->top = y;
    out->right = x + f->width;
    out->bottom = y + f->height;
}

// 0801476E. Variant space_frame without position or visibility.
int select_frame(Actor *a) {
    a->current = (const Frame *)((const uint8_t *)a->animations[a->direction] + a->frame * 12);
    return 1;
}

// 080145BC. Common base: tiles, dictionary, image buffer and initial condition.
Actor *init_sprite(Actor *a, const uint8_t *sheet, void *state) {
    a->methods = 0x08023ecc;
    a->tile_bytes = *(const uint16_t *)sheet;
    a->tile = CALL(int (*)(void *, unsigned), 0x0801dfbd)(ACTORS, a->tile_bytes);
    a->methods = 0x08024d40;
    a->sheet = sheet;
    a->state = state;
    a->motion = RESTING;
    a->shown = 0;
    a->remap = 0;
    a->dictionary = *(const uint8_t *const *)(sheet + 8);
    a->base_dictionary = *(const uint8_t *const *)(sheet + 8);
    a->direction = 0;
    a->vram = CALL(uintptr_t(*)(unsigned), ALLOC)(*(const uint16_t *)sheet);
    CALL(Void2, method(a->state, 0))(a->state, (uintptr_t)a);
    return a;
}

// 0801460C. Leaves the state and movement, then renders the buffer and tiles.
void release_actor(Actor *a) {
    a->methods = 0x08024d40;
    CALL(Void2, method(a->state, 12))(a->state, (uintptr_t)a);
    CALL(Void2, method(a->motion, 12))(a->motion, (uintptr_t)a);
    CALL(void (*)(uintptr_t), FREE)(a->vram);
    a->methods = 0x08023ecc;
    if (a->tile != 0xffff)
        CALL(void (*)(void *, unsigned), 0x0801de75)(ACTORS, a->tile);
    a->methods = 0x080264a0;
}

// 080148F8. Actor without attached effect.
Actor *init_base(Actor *a, const uint8_t *sheet, void *state) {
    init_sprite(a, sheet, state);
    a->methods = ACTOR_METHODS;
    a->child = 0;
    return a;
}

// 08015148. Actor placed, with the ground right-of-way of its plug.
Actor *init_actor(Actor *a, const uint8_t *sheet, void *state, const Point16 *position) {
    init_base(a, sheet, state);
    a->methods = 0x08025334;
    a->size[0] = a->sheet[3];
    a->size[1] = a->sheet[4];
    a->x256 = position->x << 8;
    a->y256 = position->y << 8;
    return a;
}

static void init_target(Actor *a, int neutral) {
    a->methods = 0x08025a14;
    a->neutral = neutral;
    a->hit_time = 0;
    a->hit_number = 0;
    a->heal_time = 0;
    a->heal_number = 0;
    a->vulnerable = 1;
}

// 080143E8 and 08014428. Actor that can be touched, with or without characteristics.
Actor *init_fighter(Actor *a, const uint8_t *sheet, void *state, const Kind *kind,
                    const Point16 *position) {
    init_actor(a, sheet, state, position);
    init_target(a, 0);
    a->strength = kind->attributes[0];
    a->power = kind->attributes[1];
    a->endurance = kind->attributes[2];
    a->modifiers[0] = kind->attributes[3];
    a->modifiers[1] = kind->attributes[4];
    return a;
}

Actor *init_neutral(Actor *a, const uint8_t *sheet, void *state, const Point16 *position) {
    init_actor(a, sheet, state, position);
    init_target(a, 1);
    return a;
}

// Less than eight images after the previous one, the number displayed adds up.
static void show_number(const Point *p, int32_t *time, Number **number, int value, int colour,
                        int large) {
    int32_t now = CLOCK;
    if (now - *time < 8 && *number) {
        (*number)->value += value;
        CALL(Void1, 0x0801b37d)(*number);
        return;
    }
    *time = now;
    *number = CALL(Number * (*)(const Point *, int, int, int), 0x0801b4fb)(p, value, colour, large);
}

typedef struct {
    int32_t critical, unknown;
    int32_t amount; // +8
} Damage;

// 0801444E
int show_damage(Actor *a, const Damage *damage) {
    start_remap_effect(0, a);
    Rect box;
    hit_box(&box, a);
    Point p = {(box.left + box.right) >> 1, box.top};
    int critical = damage->critical != 0;
    show_number(&p, &a->hit_time, &a->hit_number, damage->amount, critical ? 39 : 5, critical);
    return 0;
}

// 080144D2
void show_heal(Actor *a, int amount) {
    Rect box;
    hit_box(&box, a);
    Point p = {(box.left + box.right) >> 1, box.top - 2};
    show_number(&p, &a->heal_time, &a->heal_number, amount, 4, 0);
}

// 08014A18. Character: The script is the player's controller.
Actor *create_person(Actor *a, const uint8_t *sheet, const void *script, const uint32_t *commands,
                     const Point16 *position) {
    if (!a) {
        a = CALL(Actor * (*)(unsigned), ALLOC)(388);
        if (!a)
            return 0;
    }
    create_walker(a, sheet, commands, position);
    a->methods = 0x08025a7c;
    *(uint16_t *)&a->neutral = 0;
    a->controller = (void *)script;
    a->hit_time = 0;
    a->hit_number = 0;
    a->heal_time = 0;
    a->heal_number = 0;
    Rect r;
    bounds(&r, a);
    mark(&r, GROUND, 0);
    mark(&r, OCCUPANCY, 0);
    return a;
}

// 08014B68
Actor *spawn_person(const PersonEntry *e) {
    return create_person(0, find_sheet(e->sheet), e->script, e->commands, &e->position);
}

// 08014B8C and 08014BB4. A character who reappears on the player does not block his boxes.
void free_person_cells(const Actor *a) {
    Rect r;
    bounds(&r, a);
    mark(&r, GROUND, 1);
    mark(&r, OCCUPANCY, 1);
}

void take_person_cells(const Actor *a) {
    Rect r, player;
    bounds(&r, a);
    if (FOCUS) {
        snap_box(&player, FOCUS);
        if (overlaps(&r, &player))
            return;
    }
    mark(&r, GROUND, 0);
    mark(&r, OCCUPANCY, 0);
}

// 08014A8A. Message 3: The player speaks to the character, who turns to him.
uintptr_t person_message(Actor *a, int kind, const Rect *area) {
    if (kind != 3)
        return box_message(a, kind, (uintptr_t)area);
    if (!a->controller)
        return 0;
    Rect r;
    bounds(&r, a);
    if (!overlaps(&r, area))
        return 0;
    const Actor *player = FOCUS;
    a->direction = player->direction ^ 1;
    play_sound(GLOBALS->sound, 0x084b88b0);
    Point delta = {player->x256 - a->x256, player->y256 - a->y256};
    idle(a);
    uint32_t script[7];
    CALL(void (*)(void *, const void *, void *, const Point *, void *), 0x080086bd)
    (script, a->controller, &a->neutral, &delta, &a->hit_time);
    TALKING = a;
    uintptr_t *scene = CALL(uintptr_t * (*)(unsigned), ALLOC)(8);
    if (scene) {
        scene[0] = 0x08024314;
        scene[1] = (uintptr_t)script;
    }
    CALL(Void1, 0x0801f7a5)(scene);
    TALKING = 0;
    CALL(Void2, 0x0800870b)(script, 0);
    return 1;
}

// 080150D2, 080150FC and 08014D96. Cases of an enemy in the dynamic mask.
static void mark_enemy(const Enemy *e, int available) {
    Rect r;
    bounds(&r, (const Actor *)e);
    mark(&r, OCCUPANCY, available);
}

void free_enemy_cells(const Enemy *e) {
    if (!e->detached)
        mark_enemy(e, 1);
}

void take_enemy_cells(const Enemy *e) {
    if (!e->detached)
        mark_enemy(e, 0);
}

void detach_enemy(Enemy *e) {
    if (e->detached)
        return;
    e->detached = 1;
    mark_enemy(e, 1);
}

// 08014C28
Enemy *create_enemy(Enemy *e, const EnemyEntry *entry, const Kind *kind) {
    if (!e) {
        e = CALL(Enemy * (*)(unsigned), ALLOC)(sizeof *e);
        if (!e)
            return 0;
    }
    Actor *a = (Actor *)e;
    init_fighter(a, find_sheet(entry->sheet), ENEMY_STATES[0], kind, &entry->position);
    a->methods = 0x08025754;
    CALL(void (*)(void *, const uint32_t *), INIT_COMMANDS)(&e->running, entry->commands);
    e->control[1] = 0;
    e->control[12] = 0;
    e->kind = kind;
    e->reward = entry->reward;
    e->detached = 0;
    e->direction = 0;
    e->health = kind->health;
    mark_enemy(e, 0);
    e->control[0] = e;
    CALL(void (*)(void *, int), 0x08003531)(e->control, e->kind->behaviour);
    return e;
}

// 08015126
Enemy *spawn_enemy(const EnemyEntry *entry) {
    return create_enemy(0, entry, (const Kind *)0x0803244c + entry->kind);
}

// 08014CE2
void destroy_enemy(Enemy *e, int self) {
    Actor *a = (Actor *)e;
    a->methods = 0x08025754;
    free_enemy_cells(e);
    CALL(Void2, 0x08003493)(e->control, 0);
    if (e->running)
        CALL(Void1, method(e->running, 4))(e->running);
    destroy_actor(a);
    if (self)
        CALL(Void1, FREE)(e);
}

// 08014D44. Event that will lay the spoil at the foot of the enemy.
typedef struct {
    uintptr_t methods;
    uint32_t value;
    Point position;
    void *reward;
} RewardEvent;

void drop_reward(const Enemy *e, uint32_t value) {
    Rect r;
    bounds(&r, (const Actor *)e);
    uint8_t *events = EVENTS;
    void *reward = e->reward;
    RewardEvent *event = CALL(RewardEvent * (*)(unsigned), ALLOC)(sizeof *event);
    if (event) {
        event->value = value;
        event->methods = 0x08023dac;
        event->reward = reward;
        event->position.x = (r.left + r.right) >> 1;
        event->position.y = r.bottom;
    }
    uint32_t *queue = (uint32_t *)(events + 0x610);
    queue[1 + queue[0]++] = (uintptr_t)event;
}

// 08014F08
void heal_enemy(Enemy *e, int amount) {
    show_heal((Actor *)e, amount);
    e->health += amount;
    if (e->health > e->kind->health)
        e->health = e->kind->health;
}

// 08014F2A and 08014F38
void enter_enemy_state(Actor *a, int n) { set_state(a, ENEMY_STATES[n]); }

int enemy_in_state(const Actor *a, int n) { return a->state == ENEMY_STATES[n]; }

// 08014F60. Hit (0), shot (2) and visible actors (20).
static int touched(const Actor *a, const Message *m) {
    if ((m->kind != 1 && m->kind != 2) || !a->vulnerable)
        return 0;
    Rect box;
    hit_box(&box, a);
    return overlaps(&box, &m->area);
}

uintptr_t enemy_message(Actor *a, int kind, Message *m) {
    Enemy *e = (Enemy *)a;
    if (kind == 0) {
        if (!touched(a, m))
            return 0;
        CALL(Void2, ROLL_DAMAGE)(a, (uintptr_t)m->damage);
        CALL(Void2, 0x080035c3)(e->control, (uintptr_t)m->damage);
        return 1;
    }
    if (kind == 2 && touched(a, m)) {
        const uint8_t *table = *(const uint8_t *const *)(m->damage + 8);
        return a->modifiers[*table != 0] != 0;
    }
    if (kind != 20)
        return box_message(a, kind, (uintptr_t)m);
    if (!CALL(Int1, method(a, 12))(a))
        return 0;
    int found = CALL(int (*)(const Kind *), 0x080091c9)(e->kind);
    if (found == -1)
        return 0;
    VisibleList *list = (VisibleList *)m;
    Visible *v = &list->entries[list->count++];
    v->kind = found;
    v->direction = a->direction;
    image_box(&v->screen, a);
    const int32_t *camera = CAMERA;
    v->screen.left -= camera[7];
    v->screen.top -= camera[8];
    v->screen.right -= camera[7];
    v->screen.bottom -= camera[8];
    return 0;
}

// Phase 50. Flight on the map, player creation, portraits, icons and extras.
#define START ((void *)0x03001354) // Common departure status
#define KEYS_HELD (*(const volatile uint16_t *)0x030022ae)
#define MAP ((int32_t *)0x03000f30)        // angle, X and Y in 1/1 024
#define SINE ((const int32_t *)0x087d6974) // 256 values, 1/65 536

typedef struct {
    uintptr_t methods;
    int32_t reversed;    // +4: reverse
    int32_t speed, turn; // +8, +12
} Flight;

// 080154D4
void begin_flight(void *self, Actor *a) {
    (void)self;
    a->timer = 0;
    a->flags = 20;
    a->frame = 0;
    a->direction = 1;
    a->animations = (const Frame *const *)(a->sheet + 268);
}

// 080154EC. Four images of eight frames.
void animate_flight(void *self, Actor *a) {
    (void)self;
    a->timer++;
    a->frame = a->timer >> 3 & 3;
}

// 080154FA. Up and down accelerate, left and right turn the map.
void steer_flight(Flight *f, Actor *a) {
    unsigned keys = KEYS_HELD;
    if (keys & 0x40)
        f->speed += 192;
    else if (keys & 0x80)
        f->speed -= 192;
    f->speed = f->speed * 15 / 16;
    if (f->speed > 0)
        f->reversed = 0;
    else if (f->speed < 0)
        f->reversed = 1;

    keys = KEYS_HELD;
    int32_t turn = keys & 0x10 ? 128 : keys & 0x20 ? -128 : 0;
    if (f->reversed)
        turn = -turn;
    turn += f->turn;
    turn -= turn >> 3;
    if (turn > 0)
        turn--;
    f->turn = turn;

    int32_t *map = MAP;
    map[0] += turn;
    int32_t angle = map[0] >> 10;
    Point p = {map[1], map[2]};
    p.x += SINE[angle & 255] * f->speed >> 16;
    p.y -= SINE[(angle + 64) & 255] * f->speed >> 16;
    CALL(void (*)(int32_t *, const Point *), 0x08004eef)(map, &p);
    a->x256 = ((p.x >> 10) - 8) << 8;
    a->y256 = ((p.y >> 10) - 4) << 8;
    CALL(Void1, 0x08004bc5)(map);

    turn = f->turn;
    int side = turn > 128 ? 1 : turn < -128 ? -1 : 0;
    a->animations = (const Frame *const *)(a->sheet + (side ? 396 : 268));
    if (side > 0)
        a->direction = f->reversed ? 2 : 1;
    else if (side < 0)
        a->direction = f->reversed ? 0 : 3;
    else
        a->direction = f->reversed ? 0 : 1;
}

// 08015786. Controller of the active character, then his method +0.
void attach_controller(Actor *a) {
    const uint8_t *party = PARTY;
    unsigned member = party[party[0] * 28 + 20];
    a->controller = *(void *const *)(MEMBERS + member * 20 + 16);
    CALL(Void2, method(a->controller, 0))(a->controller, (uintptr_t)a);
}

// 080157B8. 416 bytes player.
Actor *create_player(Actor *a, const uint8_t *sheet, const Point16 *position) {
    if (!a) {
        a = CALL(Actor * (*)(unsigned), ALLOC)(416);
        if (!a)
            return 0;
    }
    init_neutral(a, sheet, (void *)0x03001298, position);
    a->methods = PLAYER_METHODS;
    FOCUS = a;
    a->reset[0] = 0;
    a->reset[1] = 0;
    a->reset[2] = 0;
    a->reset[3] = 0;
    attach_controller(a);
    return a;
}

// 0801567C. Resumes the flight at a stop.
void restart_flight(Actor *a) {
    Flight *f = CALL(Flight * (*)(unsigned), ALLOC)(16);
    if (f) {
        f->methods = 0x08025d44;
        f->speed = 0;
        f->turn = 0;
        f->reversed = 0;
    }
    set_state(a, f);
}

// 08015630. Player in flight on the map.
Actor *create_flyer(Actor *a, const uint8_t *sheet, const Point16 *position) {
    if (!a) {
        a = CALL(Actor * (*)(unsigned), ALLOC)(416);
        if (!a)
            return 0;
    }
    create_player(a, sheet, position);
    a->methods = 0x080263e8;
    restart_flight(a);
    return a;
}

// 080156A0. Fixed position on screen: it is the card that moves.
int place_flyer(Actor *a) {
    select_frame(a);
    a->screen_x = a->current->dx + 112;
    a->screen_y = a->current->dy + 80;
    return 1;
}

// 080156C8
void tick_flyer(Actor *a) { tick_actor(a); }

// modal dialogue: 28 byte interpreter stays on the caller's stack.
static void talk(const void *text, const Point *delta) {
    uint32_t script[7];
    uint16_t flag = 0;
    CALL(void (*)(void *, const void *, void *, const Point *, void *), 0x080086bd)
    (script, text, &flag, delta, 0);
    uintptr_t *scene = CALL(uintptr_t * (*)(unsigned), ALLOC)(8);
    if (scene) {
        scene[0] = 0x08024314;
        scene[1] = (uintptr_t)script;
    }
    CALL(Void1, 0x0801f7a5)(scene);
    CALL(Void2, 0x0800870b)(script, 0);
}

// 080156E0. Event 08023F00: recharge the character's profile and then dialogue.
void refresh_member(void) {
    Actor *a = FOCUS;
    const uint8_t *party = PARTY;
    a->sheet = find_sheet(MEMBERS[party[party[0] * 28 + 20] * 20 + 1]);
    talk((const void *)0x086eb1d8, (const Point *)0x0802ce74);
}

// 08015744. Event 08023D24, added by receipt_hit.
void hit_dialogue(void) {
    Point delta = {-1, -1};
    talk((const void *)0x086eb588, &delta);
}

// 0801599A. Player's position rounded to eight pixels.
void snap_box(Rect *out, const Actor *a) {
    int32_t x = a->x256 >> 8, y = a->y256 >> 8;
    out->left = x & ~7;
    out->top = y & ~7;
    out->right = (x + 23) & ~7;
    out->bottom = (y + 15) & ~7;
}

// 080159D6 and 080159E8. Player out of reach, then again vulnerable.
void protect_player(Actor *a) {
    a->vulnerable = 0;
    set_state(a, (void *)0x03001290);
}

void expose_player(Actor *a) {
    a->vulnerable = 1;
    set_state(a, STATES[0]);
}

// 080159FC. Without active player, the actor who responds to message 7 is in lieu.
void refresh_controller(void) {
    Actor *a = FOCUS;
    if (!a) {
        void *list = *(void **)(EVENTS + 3064);
        if (!list)
            return;
        a = CALL(Actor * (*)(void *, int, void *), QUERY)(list, 7, 0);
        if (!a)
            return;
    }
    attach_controller(a);
}

// Portrait of a menu: centered in 80 pixels, based on d
typedef struct {
    uint8_t actor[336];
    int32_t x, y;   // +336, +340
    uint32_t clock; // +344
} Portrait;
_Static_assert(sizeof(Portrait) == 348, "Portrait");

// 52 bytes of a character or object.
typedef struct {
    uint32_t words[10];
    int32_t sheet; // +40
    uint32_t more[2];
} Card;
_Static_assert(sizeof(Card) == 52, "Card");

// 08015BF4. The images of 32 pixels high or lower are aligned to Y = 48.
void centre_portrait(Portrait *p) {
    Actor *a = (Actor *)p;
    const Frame *f = a->animations[a->direction];
    a->current = f;
    p->x = 40 - (f->width >> 1) - f->dx;
    p->y = f->height > 32 ? 40 - (f->height >> 1) - f->dy : 48;
}

// 08015C30
Portrait *create_portrait(Portrait *p, const Card *card) {
    if (!p) {
        p = CALL(Portrait * (*)(unsigned), ALLOC)(348);
        if (!p)
            return 0;
    }
    init_sprite((Actor *)p, find_sheet(card->sheet), START);
    ((Actor *)p)->methods = 0x08025c14;
    p->clock = 0;
    centre_portrait(p);
    return p;
}

// 08015C70, also 08015F42 for labels: current image around the point.
int place_portrait(Portrait *p) {
    Actor *a = (Actor *)p;
    select_frame(a);
    a->screen_x = p->x + a->current->dx;
    a->screen_y = p->y + a->current->dy;
    return 1;
}

// 08015C98. Change direction all 128 images.
void tick_portrait(Portrait *p) {
    Actor *a = (Actor *)p;
    tick_actor(a);
    a->direction = ((const uint8_t *)0x0802cf4c)[++p->clock >> 7 & 3];
    centre_portrait(p);
}

// 08015CBE. The status 1 exists only if the plug has the corresponding animation.
void enter_portrait_state(Actor *a, int n) {
    if (!n)
        set_state(a, START);
    else if (a->sheet[2] > 1 && *(const uint32_t *)(a->sheet + 92))
        set_state(a, (void *)0x03001344);
}

// Icon of a menu, connected to its location.
typedef struct {
    int32_t card, direction, x, y;
    uint32_t unknown[2];
    Actor *icon; // +24
} Slot;

// 08015CF4
Actor *create_icon(Actor *a, Slot *slot) {
    if (!a) {
        a = CALL(Actor * (*)(unsigned), ALLOC)(340);
        if (!a)
            return 0;
    }
    init_sprite(a, find_sheet(((const Card *)0x086d4114)[slot->card].sheet), START);
    a->methods = 0x08025c44;
    a->child = (Effect *)slot; // +336 : the location
    a->direction = slot->direction;
    a->screen_x = slot->x;
    a->screen_y = slot->y;
    slot->icon = a;
    return a;
}

// 08015D44 and 08015D68. Icon chosen, then released.
void select_icon(Actor *a) {
    uint32_t *motion = CALL(uint32_t * (*)(unsigned), ALLOC)(8);
    if (motion) {
        motion[0] = 0x08024ecc;
        *(uint8_t *)&motion[1] = 0;
    }
    set_motion(a, motion);
    a->flags = 24;
}

void release_icon(Actor *a) {
    a->flags = 40;
    reset_motion_effect(a);
}

// 08015D74
int icon_card(const Actor *a) { return ((const Slot *)a->child)->card; }

// 08015D7E
void reset_icon(Actor *a) { set_state(a, START); }

// 08015D98. Fixed on screen.
Actor *create_fixed(Actor *a, const uint8_t *sheet, const Point *position) {
    if (!a) {
        a = CALL(Actor * (*)(unsigned), ALLOC)(340);
        if (!a)
            return 0;
    }
    init_base(a, sheet, START);
    a->methods = 0x08025afc;
    a->screen_x = position->x;
    a->screen_y = position->y;
    a->bottom = position->y;
    a->flags = 24;
    return a;
}

// 08015DD6 and 08015DEC
void enter_fixed_state(Actor *a, int n) {
    set_state(a, ((void *const *)0x0802cf50)[n]);
    a->flags = 24;
}

int fixed_in_state(const Actor *a, int n) { return a->state == ((void *const *)0x0802cf50)[n]; }

// 08015E0C. 364 bytes figurant, with its command list in +352.
Actor *create_walker(Actor *a, const uint8_t *sheet, const uint32_t *commands,
                     const Point16 *position) {
    if (!a) {
        a = CALL(Actor * (*)(unsigned), ALLOC)(364);
        if (!a)
            return 0;
    }
    init_actor(a, sheet, START, position);
    a->methods = 0x08025c74;
    CALL(void (*)(void *, const uint32_t *), INIT_COMMANDS)((uint8_t *)a + 352, commands);
    return a;
}

// 08015E4A and 08015E58, common to characters and extras.
void enter_walker_state(Actor *a, int n) { set_state(a, ((void *const *)0x0802cf60)[n]); }

int walker_in_state(const Actor *a, int n) { return a->state == ((void *const *)0x0802cf60)[n]; }

// 08015E6C
void tick_walker(Actor *a) {
    CALL(void (*)(void *, Actor *), 0x08004247)((uint8_t *)a + 352, a);
    tick_actor(a);
}

typedef struct {
    uintptr_t create, unknown;
    Point16 position;    // +8
    int32_t sheet;       // +12
    uint32_t commands[]; // +16
} WalkerEntry;

// 08015E82
Actor *spawn_walker(const WalkerEntry *e) {
    return create_walker(0, find_sheet(e->sheet), e->commands, &e->position);
}

// 08015ED4. Label greyed in point (x, y), same arrangement as a portrait.
#define GREY ((const uint8_t *)0x086a8af8)
Actor *create_label(Actor *a, const uint8_t *sheet, int32_t x, int32_t y) {
    if (!a) {
        a = CALL(Actor * (*)(unsigned), ALLOC)(344);
        if (!a)
            return 0;
    }
    init_sprite(a, sheet, START);
    a->methods = 0x080260f0;
    ((Portrait *)a)->x = x;
    ((Portrait *)a)->y = y;
    if (a->remap != GREY)
        remap_sprite(a, GREY);
    return a;
}

// 08015F1A. Grey in 0 state, in colors in others.
void enter_label_state(Actor *a, int n) {
    set_state(a, ((void *const *)0x0802cfdc)[n]);
    const uint8_t *map = n ? 0 : GREY;
    if (a->remap != map)
        remap_sprite(a, map);
}

// Fixed images of the map and objects to pick up.
typedef struct {
    int32_t width, height;
    uint32_t attributes; // +8
    const void *pixels;  // +12: compressed
} Picture;

typedef struct {
    uintptr_t methods;
    int32_t bottom; // +4
    uint8_t flags, pad9[3];
    uint16_t tile, tile_bytes;  // +12, +14
    uint32_t attributes;        // +16
    const Picture *picture;     // +20
    Rect box;                   // +24: in the world
    int32_t screen_x, screen_y; // +40, +44
} Still;
_Static_assert(sizeof(Still) == 48, "Still");

// 56 bytes of an object.
typedef struct {
    uint8_t flags[8];    // +0: goes in the inventory, +2: dialog, +3: maximum
    Picture ground, air; // +8, +24
    uint32_t words[3];
    uintptr_t taken; // +52: called with object number
} ItemKind;
_Static_assert(sizeof(ItemKind) == 56, "ItemKind");
#define ITEM_KINDS ((const ItemKind *)0x08696bc8)

typedef struct {
    Still still;
    int32_t height, speed; // +48, +52: rebound, in 1/1 024 pixel
    int32_t landed;        // +56
    int32_t zone;          // +60 : picks up by an area
    int32_t kind;          // +64
} Item;

typedef struct ItemEntry {
    uintptr_t create;
    int32_t kind; // +4
    uint32_t unknown[2];
    uintptr_t taken; // +16
} ItemEntry;

typedef struct {
    Item item;
    const ItemEntry *entry; // +68
} PlacedItem;

// Area that picks up the object when the player acts.
typedef struct {
    uintptr_t methods;
    int16_t left, top, right, bottom;
    uintptr_t source; // +12 : 03002270, rendered by 0801F262
    Item *item;       // +16
} ItemZone;
#define ZONES (*(uint32_t *const *)0x0802cff0) // 030021BC: number, then zones

// 0801620C. Unwinds the image and copy in the tiles of the object.
void upload_still(const Still *s) {
    uint32_t canvas[14];
    const Picture *f = s->picture;
    CALL(void (*)(void *, int, int), 0x0802130d)(canvas, f->width, f->height);
    CALL(void (*)(const void *, uint32_t), UNPACK)(s->picture->pixels, canvas[9]);
    Rect area = {0, 0, s->picture->width, s->picture->height};
    CALL(void (*)(void *, uint32_t, const Rect *), 0x08023b7d)
    (canvas, s->tile * 32 + 0x06010000, &area);
    CALL(Void2, 0x0802135b)(canvas, 0);
}

// 08016254
Still *create_still(Still *s, const Picture *picture, const Point *corner) {
    if (!s) {
        s = CALL(Still * (*)(unsigned), ALLOC)(48);
        if (!s)
            return 0;
    }
    int bytes = picture->width * picture->height;
    s->methods = 0x08023ecc;
    s->tile_bytes = bytes;
    s->tile = CALL(int (*)(void *, unsigned), 0x0801dfbd)(ACTORS, bytes);
    s->methods = 0x08024aa4;
    s->picture = picture;
    s->attributes = picture->attributes;
    s->box.left = corner->x;
    s->box.top = corner->y;
    s->box.right = s->box.left + picture->width;
    s->box.bottom = s->box.top + picture->height;
    s->bottom = s->box.bottom;
    upload_still(s);
    return s;
}

// 08015F88. Same picture, foreground.
Still *create_front_still(Still *s, const Picture *picture, const Point *corner) {
    if (!s) {
        s = CALL(Still * (*)(unsigned), ALLOC)(48);
        if (!s)
            return 0;
    }
    create_still(s, picture, corner);
    s->methods = 0x08025114;
    s->flags = 24;
    return s;
}

// 080162C6. Screen position and visibility.
int place_still(Still *s) {
    const int32_t *camera = CAMERA;
    s->screen_x = s->box.left - camera[7];
    s->screen_y = s->box.top - camera[8];
    return s->box.left < camera[5] && camera[3] < s->box.right && s->box.top < camera[6] &&
           camera[4] < s->box.bottom;
}

// 0801631A. OAM attributes, as draw_actor.
int draw_still(const Still *s, uint32_t **oam) {
    uint32_t *o = *oam;
    *oam = o + 2;
    o[0] = (s->attributes & 0xfe00ff00) | ((uint32_t)s->screen_x << 23 >> 7) | (uint8_t)s->screen_y;
    o[1] = (o[1] & ~0xfffu) | ((uint32_t)s->flags << 26 >> 30 << 10) | (s->tile & 0x3ff);
    return 0;
}

// 0801636E. Question: 2 from 8 off the screen, 9 if not.
int ask_still(Still *s, int question) {
    int visible = CALL(Int1, method(s, 12))(s);
    return question >= (visible ? 9 : 8) ? 2 : 0;
}

// 08016394
void restore_still(Still *s) {
    CALL(Void1, HIDE_SPRITE)(s);
    upload_still(s);
}

// 080163A4. Message 9: Reload image.
int still_message(Still *s, int kind) {
    if (kind == 9)
        upload_still(s);
    return 0;
}

// 08015FBC
ItemZone *create_item_zone(ItemZone *z, Item *item) {
    if (!z) {
        z = CALL(ItemZone * (*)(unsigned), ALLOC)(20);
        if (!z)
            return 0;
    }
    uintptr_t source = CALL(uintptr_t(*)(void *), 0x0801f263)(z);
    z->left = item->still.box.left - 15;
    z->top = item->still.box.top - 7;
    z->right = item->still.box.right;
    z->bottom = item->still.box.bottom;
    z->methods = 0x080243a4;
    z->source = source;
    z->item = item;
    return z;
}

// 08016002. Picks up the object, then removes the area.
int use_item_zone(ItemZone *z) {
    CALL(Void1, method(z->item, 40))(z->item);
    CALL(Void2, 0x0801efc7)(ZONES, (uintptr_t)z);
    return 1;
}

// 08016042. The object is released: it bounces before landing.
Item *create_item(Item *item, int n, const Point *foot) {
    if (!item) {
        item = CALL(Item * (*)(unsigned), ALLOC)(68);
        if (!item)
            return 0;
    }
    const ItemKind *kind = &ITEM_KINDS[n];
    Point corner = {foot->x - (kind->air.width >> 1), foot->y - kind->air.height};
    create_still(&item->still, &kind->air, &corner);
    item->still.methods = 0x0802513c;
    item->height = 0x2000;
    item->kind = n;
    item->speed = 0x800;
    item->landed = 0;
    item->still.flags = 40;
    item->zone = !kind->flags[0] && !kind->flags[2];
    if (item->zone) {
        uint32_t *zones = ZONES;
        ItemZone *z = create_item_zone(0, item);
        zones[1 + zones[0]++] = (uintptr_t)z;
    }
    return item;
}

// 080160D6. A step of rebound, then position and visibility.
int place_item(Item *item) {
    if (!item->landed) {
        item->speed -= 128;
        item->height += item->speed;
        if (item->height < 0) {
            item->height = -item->height >> 1;
            item->speed = -item->speed >> 1;
            if (item->speed < 128) {
                item->height = 0;
                item->landed = 1;
                item->still.picture = &ITEM_KINDS[item->kind].ground;
                upload_still(&item->still);
            }
        }
    }
    int visible = place_still(&item->still);
    item->still.screen_y -= item->height >> 10;
    return visible;
}

// 0801617E. Removes the object and applies its effect.
int take_item(Item *item) {
    int n = item->kind;
    CALL(Void2, REMOVE_ACTOR)(ACTORS, (uintptr_t)item);
    return CALL(int (*)(int), ITEM_KINDS[n].taken)(n);
}

// 080161A0. Message 3: The player touches the object. Message 23: Is this the object n?
int item_message(Item *item, int kind, uintptr_t arg) {
    if (kind == 23)
        return item->kind == (int32_t)arg;
    if (kind != 3)
        return still_message(&item->still, kind);
    if (item->zone || !overlaps(&item->still.box, (const Rect *)arg))
        return 0;
    CALL(Void1, method(item, 40))(item);
    return 1;
}

// 08016528 and 08016556. Subject matter of a descriptor, with a function specific to the place.
PlacedItem *create_placed_item(PlacedItem *p, const ItemEntry *entry, const Point *foot) {
    if (!p) {
        p = CALL(PlacedItem * (*)(unsigned), ALLOC)(72);
        if (!p)
            return 0;
    }
    create_item(&p->item, entry->kind, foot);
    p->item.still.methods = 0x08025798;
    p->entry = entry;
    return p;
}

int take_placed_item(PlacedItem *p) {
    const ItemEntry *entry = p->entry;
    if (take_item(&p->item))
        CALL(void (*)(const ItemEntry *), entry->taken)(entry);
    return 0;
}

// 080163B6. Rectangle of opaque pixels, read in tiles. The top rendered is the middle of the
// rectangle. The line step uses height, like the ROM.
void solid_box(Rect *out, const Still *s) {
    uint8_t pixels[4096] __attribute__((aligned(4)));
    Rect r = {s->box.right, s->box.bottom, s->box.left, s->box.top};
    int width = s->box.right - s->box.left, height = s->box.bottom - s->box.top;
    CALL(void (*)(volatile uint32_t *, void *, uint32_t, unsigned), 0x0801f8c3)
    (DMA3, pixels, s->tile * 32 + 0x06010000, width * height);
    for (int row = 0; row < height; row++) {
        int32_t y = s->box.top + row;
        for (int column = 0; column < width; column++) {
            if (!pixels[((row >> 3) * height + (row & 7)) * 8 + (column >> 3) * 64 + (column & 7)])
                continue;
            int32_t x = s->box.left + column;
            if (x < r.left)
                r.left = x;
            if (y < r.top)
                r.top = y;
            if (x + 1 > r.right)
                r.right = x + 1;
            if (y + 1 > r.bottom)
                r.bottom = y + 1;
        }
    }
    r.top = (r.top + r.bottom) >> 1;
    *out = r;
}

// Phase 51A. Objects placed on the ground and small sprites of maps and menus.

// The object of a descriptor of the card, which occupies its cells while it is there.
typedef struct {
    uintptr_t condition; // +0: assessed by the appellant (0800453E)
    int32_t kind;        // +4
    Point corner;        // +8
    uintptr_t taken;     // +16
} SolidEntry;

typedef struct {
    Still still;
    const SolidEntry *entry; // +48
    Rect solid;              // +52: opaque pixels, worldwide
} SolidItem;
_Static_assert(sizeof(SolidItem) == 68, "SolidItem");

// Cases occupied (0) or released (1) in both masks on the card.
static void mark_solid(const Rect *box, int free) {
    uintptr_t map = *(const uintptr_t *)0x0802d004; // 03000F30
    CALL(void (*)(const Rect *, uint32_t, int), MARK_CELLS)
    (box, *(const uint32_t *)(map + 108), free);
    CALL(void (*)(const Rect *, uint32_t, int), MARK_CELLS)
    (box, *(const uint32_t *)(map + 116), free);
}

// 08016574
SolidItem *create_solid_item(SolidItem *s, const SolidEntry *entry) {
    if (!s) {
        s = CALL(SolidItem * (*)(unsigned), ALLOC)(68);
        if (!s)
            return 0;
    }
    create_still(&s->still, &ITEM_KINDS[entry->kind].ground, &entry->corner);
    s->still.methods = 0x080246ec;
    s->entry = entry;
    s->still.flags = 40;
    solid_box(&s->solid, &s->still);
    mark_solid(&s->solid, 0);
    return s;
}

// 080165D6. Message 3: The player takes it. Denied, the object is immediately rested.
int solid_item_message(SolidItem *s, int kind, const Rect *area) {
    if (kind != 3)
        return still_message(&s->still, kind);
    if (!overlaps(&s->solid, area))
        return 0;
    const SolidEntry *entry = s->entry;
    const ItemKind *item = &ITEM_KINDS[entry->kind];
    mark_solid(&s->solid, 1);
    CALL(Void2, REMOVE_ACTOR)(ACTORS, (uintptr_t)s);
    if (CALL(int (*)(int), item->taken)(entry->kind))
        CALL(void (*)(const SolidEntry *), entry->taken)(entry);
    else // denied allocation: the ROM also adds the null address to the list
        CALL(Void2, ADD_ACTOR)(ACTORS, (uintptr_t)create_solid_item(0, entry));
    return 1;
}

// Common header of the following sprites.
typedef struct {
    uintptr_t methods;
    int32_t bottom; // +4
    uint8_t flags, pad9[3];
    uint16_t tile, tile_bytes; // +12, +14
} Sprite;
_Static_assert(sizeof(Sprite) == 16, "Sprite");

static void reserve_sprite(Sprite *s, int bytes) {
    s->methods = 0x08023ecc;
    s->tile_bytes = bytes;
    s->tile = CALL(int (*)(void *, unsigned), 0x0801dfbd)(ACTORS, bytes);
}

static void copy_tiles(const Sprite *s, uintptr_t source, unsigned words) {
    DMA3[0] = source;
    DMA3[1] = s->tile * 32 + 0x06010000;
    ((volatile uint16_t *)DMA3)[4] = words;
    ((volatile uint16_t *)DMA3)[5] = 0x8400;
}

// OAM attributes; bits 12 to 31 of the second word are retained.
static int put_sprite(uint32_t **oam, uint32_t attributes, uint32_t second) {
    uint32_t *o = *oam;
    *oam = o + 2;
    o[0] = attributes;
    o[1] = (o[1] & ~0xfffu) | second;
    return 0;
}

static uint32_t at_point(uint32_t attributes, int32_t x, int32_t y) {
    return (attributes & 0xfe00ff00) | ((uint32_t)x << 23 >> 7) | (uint8_t)y;
}

// Eight steps: 0 to 3, then 3 to 0.
static int pulse(unsigned step) {
    int phase = step & 7;
    return phase < 4 ? phase : 7 - phase;
}

// A sprite of 8 pixels on the side, with eight images read in 03000C1C.
typedef struct {
    Sprite sprite;
    int32_t frame, x, y; // +16, +20, +24
} Flicker;
_Static_assert(sizeof(Flicker) == 28, "Flicker");

// 0801667C. The first image is drawn by lot.
Flicker *create_flicker(Flicker *f, int32_t x, int32_t y) {
    if (!f) {
        f = CALL(Flicker * (*)(unsigned), ALLOC)(28);
        if (!f)
            return 0;
    }
    reserve_sprite(&f->sprite, 256);
    f->sprite.methods = 0x08025e58;
    f->frame = CALL(int (*)(int), RANDOM_BELOW)(8);
    f->x = x;
    f->y = y;
    copy_tiles(&f->sprite, 0x03000c1c + f->frame * 64, 16);
    return f;
}

// 080166DE. Next image on average every four times.
void tick_flicker(Flicker *f) {
    if (!CALL(int (*)(unsigned), 0x080218df)(0x4000))
        return;
    f->frame = (f->frame + 1) & 7;
    copy_tiles(&f->sprite, 0x03000c1c + f->frame * 64, 16);
}

// 08016718
int draw_flicker(const Flicker *f, uint32_t **oam) {
    return put_sprite(oam, at_point(0x2000, f->x, f->y), f->sprite.tile & 0x3ff);
}

// View of a scrolling map: terminals, then part displayed.
typedef struct {
    int32_t unknown[2];
    Rect limits, view; // +8, +24
} MapView;
#define MAP_VIEW ((const MapView *)(*(const uintptr_t *)0x03001224 + 0x8080))

typedef struct {
    uint32_t attributes;
    uintptr_t pixels;
} ArrowKind;
#define ARROWS ((const ArrowKind *)0x0802d010) // low, top, left, right

// Arrow that beats as long as the card can scroll on its side.
typedef struct {
    Sprite sprite;
    uint8_t side, phase, clock; // +16, +17, +18
    const ArrowKind *kind;      // +20
} Arrow;
_Static_assert(sizeof(Arrow) == 24, "Arrow");

// 08016774
Arrow *create_arrow(Arrow *a, int side) {
    if (!a) {
        a = CALL(Arrow * (*)(unsigned), ALLOC)(24);
        if (!a)
            return 0;
    }
    reserve_sprite(&a->sprite, 128);
    a->sprite.methods = 0x080255ac;
    a->phase = 0;
    a->clock = 0;
    a->side = side;
    a->kind = &ARROWS[side];
    copy_tiles(&a->sprite, a->kind->pixels, 32);
    return a;
}

// 080167D6. Beyond side 3, the ROM keeps the second argument received: active.
void tick_arrow(Arrow *a, int active) {
    const MapView *m = MAP_VIEW;
    switch (a->side) {
    case 0:
        active = m->view.top < m->limits.bottom;
        break;
    case 1:
        active = m->view.top > m->limits.top;
        break;
    case 2:
        active = m->view.left > m->limits.left;
        break;
    case 3:
        active = m->view.left < m->limits.right;
        break;
    }
    int phase = 3;
    if (active)
        phase = pulse(++a->clock >> 2);
    else
        a->clock = 16;
    if (a->phase == phase)
        return;
    a->phase = phase;
    copy_tiles(&a->sprite, a->kind->pixels + phase * 128, 32);
}

// 0801687A. The position is already in the attributes.
int draw_arrow(const Arrow *a, uint32_t **oam) {
    return put_sprite(oam, a->kind->attributes, a->sprite.tile & 0x3ff);
}

// Piece of image placed on the map, shown or hidden by its number.
typedef struct {
    Rect box;             // +0: in the map
    uint32_t attributes;  // +16
    uint16_t tile;        // +20: from the common tiles
    uint8_t shown, pad23; // +22
} PatchKind;
_Static_assert(sizeof(PatchKind) == 24, "PatchKind");

typedef struct {
    uintptr_t methods;
    int32_t bottom; // +4
    uint8_t flags, pad9[3];
    uint16_t number, tile; // +12, +14
    int32_t shown;         // +16
    const PatchKind *kind; // +20
} Patch;
_Static_assert(sizeof(Patch) == 24, "Patch");

// 080168C0
Patch *create_patch(Patch *p, const PatchKind *kind, int number, int tile) {
    if (!p) {
        p = CALL(Patch * (*)(unsigned), ALLOC)(24);
        if (!p)
            return 0;
    }
    p->methods = 0x080261e0;
    p->kind = kind;
    p->number = number;
    p->tile = kind->tile + tile;
    p->shown = kind->shown != 0;
    p->flags = 40;
    p->bottom = kind->box.bottom;
    return p;
}

// 080168FA
int patch_visible(const Patch *p) { return p->shown && overlaps(&MAP_VIEW->view, &p->kind->box); }

// 08016936
int draw_patch(const Patch *p, uint32_t **oam) {
    const PatchKind *k = p->kind;
    const Rect *view = &MAP_VIEW->view;
    return put_sprite(oam,
                      at_point(k->attributes, k->box.left - view->left, k->box.top - view->top),
                      (p->tile & 0x3ff) | 0x800);
}

// 080169A6. Message 4: Number * 2 + visible. Message 6: Makes the piece of this number.
uintptr_t patch_message(Patch *p, int kind, int32_t arg) {
    if (kind == 4 && arg >> 1 == p->number) {
        p->shown = arg & 1;
        return 1;
    }
    return kind == 6 && arg == p->number ? (uintptr_t)p : 0;
}

// 080169D2. Destructor of the first piece: it makes the tiles common.
void destroy_first_patch(Patch *p, int self) {
    p->methods = 0x080263a8;
    CALL(void (*)(void *, unsigned), 0x0801de75)(ACTORS, p->tile);
    p->methods = 0x080264a0;
    if (self)
        CALL(Void1, FREE)(p);
}

// 8 pixels on the screen, on the side that beats.
typedef struct {
    Sprite sprite;
    int32_t clock, phase; // +16, +20
    Point screen;         // +24
} Marker;
_Static_assert(sizeof(Marker) == 32, "Marker");

typedef struct {
    Marker marker;
    Point corner; // +32: in the map
} MapMarker;
_Static_assert(sizeof(MapMarker) == 40, "MapMarker");
#define MARKER_PIXELS 0x0802d438

// 08016A14
Marker *create_marker(Marker *m, const Point *screen) {
    if (!m) {
        m = CALL(Marker * (*)(unsigned), ALLOC)(32);
        if (!m)
            return 0;
    }
    reserve_sprite(&m->sprite, 64);
    m->sprite.methods = 0x08026014;
    m->screen = *screen;
    m->clock = 0;
    m->phase = 0;
    m->sprite.flags = 39;
    m->sprite.bottom = m->screen.y;
    copy_tiles(&m->sprite, MARKER_PIXELS, 16);
    return m;
}

// 08016A7A. One image every eight frames.
void tick_marker(Marker *m) {
    int phase = pulse(++m->clock >> 3);
    if (m->phase == phase)
        return;
    m->phase = phase;
    copy_tiles(&m->sprite, MARKER_PIXELS + phase * 64, 16);
}

// 08016AB6
int draw_marker(const Marker *m, uint32_t **oam) {
    return put_sprite(oam, at_point(0x2000, m->screen.x, m->screen.y),
                      (m->sprite.tile & 0x3ff) | 0x800);
}

// 08016AFE. Point-centered marker on one point of the map.
MapMarker *create_map_marker(MapMarker *m, const Point *centre) {
    if (!m) {
        m = CALL(MapMarker * (*)(unsigned), ALLOC)(40);
        if (!m)
            return 0;
    }
    Point origin = {0, 0};
    create_marker(&m->marker, &origin);
    m->marker.sprite.methods = 0x08025f9c;
    m->corner.x = centre->x - 4;
    m->corner.y = centre->y - 4;
    return m;
}

// 08016B3C. Screen position and visibility, terminals in 0802D538.
int place_map_marker(MapMarker *m) {
    const Rect *view = &MAP_VIEW->view, *screen = (const Rect *)0x0802d538;
    int32_t x = m->corner.x - view->left, y = m->corner.y - view->top;
    m->marker.screen.x = x;
    m->marker.screen.y = y;
    return x >= screen->left && x < screen->right && y >= screen->top && y < screen->bottom;
}

// Phase 51B. Cursor, rules and arrows of a screen, then ray drawn by an actor. Cursor 32
// pixels side by side, with its three uncompressed images.
typedef struct {
    Sprite sprite;
    uint8_t images[3][1024]; // +16
    int32_t x, y;            // +3088: in 1/256 of pixel
    int32_t dx, dy;          // +3096
    int32_t step;            // +3104 : 0 to 4, one picture both steps
    int32_t pressed;         // +3108
} Cursor;
_Static_assert(sizeof(Cursor) == 3112, "Cursor");

// 08016BB0. Placed in the center of the screen.
Cursor *create_cursor(Cursor *p) {
    if (!p) {
        p = CALL(Cursor * (*)(unsigned), ALLOC)(sizeof(Cursor));
        if (!p)
            return 0;
    }
    reserve_sprite(&p->sprite, 1024);
    p->sprite.methods = 0x08025fc4;
    p->x = 120 << 8;
    p->y = 80 << 8;
    p->dx = 0;
    p->dy = 0;
    CALL(void (*)(const void *, void *), UNPACK)((const void *)0x0802d550, p->images[0]);
    copy_tiles(&p->sprite, (uintptr_t)p->images, 256);
    p->sprite.flags = 16;
    p->pressed = 0;
    p->step = 0;
    return p;
}

// 08016C30. Close the cursor, the arrows accelerate, the edges stop.
void tick_cursor(Cursor *c) {
    const uint8_t *keys = *(const uint8_t *const *)0x0802d548;
    if (*(const uint16_t *)(keys + 20) & 1) {
        c->pressed = 1;
        c->step = 0;
    }
    if (*(const uint16_t *)(keys + 22) & 1)
        c->pressed = 0;
    int moved = 0;
    if (c->pressed) {
        if (c->step < 4) {
            c->step++;
            moved = 1;
        }
    } else if (c->step) {
        c->step--;
        moved = 1;
    }
    if (moved && !(c->step & 1))
        copy_tiles(&c->sprite, (uintptr_t)c + 16 + (c->step >> 1) * 1024, 256);

    unsigned held = *(const uint16_t *)(keys + 18);
    if (held & 0x20)
        c->dx -= 128;
    if (held & 0x10)
        c->dx += 128;
    if (held & 0x40)
        c->dy -= 128;
    if (held & 0x80)
        c->dy += 128;
    c->x += c->dx;
    c->y += c->dy;
    c->dx = c->dx * 3 / 4;
    c->dy = c->dy * 3 / 4;
    if (c->x < 0x1000) {
        c->x = 0x1000;
        c->dx = 0;
    }
    if (c->x > 0xe000) {
        c->x = 0xe000;
        c->dx = 0;
    }
    if (c->y < 0x1000) {
        c->y = 0x1000;
        c->dy = 0;
    }
    if (c->y > 0x9000) {
        c->y = 0x9000;
        c->dy = 0;
    }
}

// 08016D78. Focused on its position.
int draw_cursor(const Cursor *c, uint32_t **oam) {
    return put_sprite(
        oam, 0x80002000 | ((uint32_t)(c->x >> 8) - 16) << 23 >> 7 | (uint8_t)((c->y >> 8) - 16),
        (c->sprite.tile & 0x3ff) | 0x400);
}

// Graduation rule that scrolls with a value read in another object.
typedef struct {
    Sprite sprite;
    uint32_t canvas[14]; // +16: pixels in [9], size in [13]
    int32_t value;       // +72
    void *source;        // +76
} Ruler;
_Static_assert(sizeof(Ruler) == 80, "Ruler");

static Ruler *create_ruler(Ruler *r, void *source, int width, int height, uintptr_t methods) {
    if (!r) {
        r = CALL(Ruler * (*)(unsigned), ALLOC)(80);
        if (!r)
            return 0;
    }
    reserve_sprite(&r->sprite, 256);
    r->sprite.methods = methods;
    CALL(void (*)(void *, int, int), 0x0802130d)(r->canvas, width, height);
    r->value = INT32_MIN; // force the first drawing
    r->source = source;
    r->sprite.flags = 8;
    r->sprite.bottom = 0;
    return r;
}

// Clear the rule if the value has changed, and say so.
static int clear_ruler(Ruler *r, unsigned offset) {
    int32_t value = CALL(Int1, method(r->source, offset))(r->source);
    if (r->value == value)
        return 0;
    r->value = value;
    CALL(void (*)(uint32_t, int, uint32_t), 0x080223c9)(r->canvas[9], 0, r->canvas[13]);
    return 1;
}

static void show_ruler(Ruler *r) {
    CALL(void (*)(void *, uint32_t), 0x080217f5)(r->canvas, r->sprite.tile * 32 + 0x06010000);
}

// 23 graduations, one every two points: length 1, 2 (of 4) or 3 (of 8). line and back are
// the steps between graduations and towards the end of a graduation.
static void draw_marks(const Ruler *r, uint8_t *first, int line, int back) {
    for (int i = 0; i < 23; i++, first += line) {
        unsigned n = r->value + i;
        if (!(n & 1))
            continue;
        first[0] = 4;
        if (!(n & 2))
            continue;
        first[-back] = 4;
        if (n & 4)
            first[-2 * back] = 4;
    }
}

// 08016DF8
Ruler *create_ruler_x(Ruler *r, void *source) { return create_ruler(r, source, 32, 8, 0x08026344); }

// 08016E4A. 25 points, two three-point edges, then graduations.
void tick_ruler_x(Ruler *r) {
    if (!clear_ruler(r, 32))
        return;
    uint8_t *p = (uint8_t *)r->canvas[9];
    for (int i = 0; i < 25; i++)
        p[162 + i] = 4;
    for (int i = 0; i < 96; i += 32) {
        p[66 + i] = 4;
        p[90 + i] = 4;
    }
    draw_marks(r, p + 131, 1, 32);
    show_ruler(r);
}

// 08016EDC
int draw_ruler_x(const Ruler *r, uint32_t **oam) {
    return put_sprite(oam, 0x40206004, r->sprite.tile & 0x3ff);
}

// 08016FEC. Vertical rule, 8 × 32.
Ruler *create_ruler_y(Ruler *r, void *source) { return create_ruler(r, source, 8, 32, 0x08026288); }

// 0801703E
void tick_ruler_y(Ruler *r) {
    if (!clear_ruler(r, 36))
        return;
    uint8_t *p = (uint8_t *)r->canvas[9];
    for (int i = 0; i < 200; i += 8)
        p[21 + i] = 4;
    for (int i = 0; i < 3; i++) {
        p[18 + i] = 4;
        p[210 + i] = 4;
    }
    draw_marks(r, p + 28, 8, 1);
    show_ruler(r);
}

// 080170C8
int draw_ruler_y(const Ruler *r, uint32_t **oam) {
    return put_sprite(oam, 0x4004a019, r->sprite.tile & 0x3ff);
}

// Small animated sprite 8 × 8 with one of four fixed places.
typedef struct {
    Sprite sprite;
    const uint8_t *images;   // +16: 64 bytes per image
    int32_t clock;           // +20
    int32_t shown;           // +24: image uploaded
    uint8_t place, pad29[3]; // +28
    int32_t active;          // +32
} Blinker;
_Static_assert(sizeof(Blinker) == 36, "Blinker");

// 08016F18. flags and bottom are not initialized, as in the ROM.
Blinker *create_blinker(Blinker *b, const uint8_t *images, int place) {
    if (!b) {
        b = CALL(Blinker * (*)(unsigned), ALLOC)(36);
        if (!b)
            return 0;
    }
    reserve_sprite(&b->sprite, 64);
    b->sprite.methods = 0x08025fec;
    b->clock = 0;
    b->place = place;
    b->active = 1;
    b->images = images;
    b->shown = -1;
    return b;
}

// 08016F5E. Images 0 to 3 then 3 to 0, four frames each; image 3 at rest.
void tick_blinker(Blinker *b) {
    int image = 3;
    if (b->active) {
        image = pulse(++b->clock >> 2);
    } else {
        b->clock = 16;
    }
    if (b->shown == image)
        return;
    b->shown = image;
    copy_tiles(&b->sprite, (uintptr_t)b->images + image * 64, 16);
}

// 08016FA8
int draw_blinker(const Blinker *b, uint32_t **oam) {
    return put_sprite(oam, ((const uint32_t *)0x0802d724)[b->place], b->sprite.tile & 0x3ff);
}

// Rayon: a series of sprites of eight pixels from its origin.
typedef struct {
    Sprite sprite;
    uint8_t frame, direction, hit, pad19; // +16; hit: an actor has already been hit
    int32_t x, y;                         // +20: origin, in pixels
    int32_t dx, dy;                       // +28: no eight pixels
    int32_t length;                       // +36
    const uint8_t *images;                // +40 : 256 bytes per image
    const Actor *sender;                  // +44
    int32_t range;                        // +48: maximum length
    uint8_t released, pad53[3];           // +52: 1 when the shooter stopped
} Beam;
_Static_assert(sizeof(Beam) == 56, "Beam");

#define BEAM_STEPS ((const int32_t(*)[2])0x0802d7f4)
#define BEAM_ATTRIBUTES ((const uint32_t *)0x0802d814)

// 08017C90
Beam *create_beam(Beam *b, const Point *from, const Actor *sender, int32_t range) {
    if (!b) {
        b = CALL(Beam * (*)(unsigned), ALLOC)(56);
        if (!b)
            return 0;
    }
    reserve_sprite(&b->sprite, 256);
    b->sprite.methods = 0x0802530c;
    b->x = from->x;
    b->y = from->y;
    unsigned direction = sender->direction;
    b->direction = direction;
    b->range = range;
    b->frame = 0;
    b->hit = 0;
    b->dx = BEAM_STEPS[direction][0];
    b->dy = BEAM_STEPS[direction][1];
    b->length = 8;
    b->images = (const uint8_t *)(direction < 2 ? 0x08308154 : 0x08307e54);
    b->sender = sender;
    b->released = 0;
    b->sprite.flags = 40;
    b->sprite.bottom = b->y;
    return b;
}

// 08017D0C. Nothing if less than 256 bytes of tiles are free. A refused allowance adds
// a null actor to the list, like the ROM.
Beam *fire_beam(const Point *from, const Actor *sender, int32_t range) {
    if (CALL(int (*)(void *), 0x0801e581)(ACTORS) < 256)
        return 0;
    Beam *b = create_beam(0, from, sender, range);
    add_actor(b);
    return b;
}

// 08017D3E. The radius extends to a wall or its range
// and strikes once; released, its origin moves forward until it disappears.
void step_beam(Beam *b, int strikes) {
    if (b->released) {
        if (b->released != 1)
            return;
        b->length -= 8;
        b->x += b->dx;
        b->y += b->dy;
        if (b->length <= 0)
            CALL(void (*)(void *, void *), REMOVE_ACTOR)(ACTORS, b);
        return;
    }
    Strike strike;
    int32_t tiles = b->length >> 3;
    Point tip = {b->x + b->dx * tiles, b->y + b->dy * tiles};
    strike.sender = b->sender;
    strike.direction = b->direction;
    strike.table = 0x08028f30;
    strike.power = 1024;
    strike.kind = 0;
    strike.source = (const Actor *)b;
    if (b->length < b->range) {
        strike.area = (Rect){tip.x - 4, tip.y - 4, tip.x + 4, tip.y + 4};
        if (CALL(int (*)(const Rect *, const void *),
                 0x08004b5d)(&strike.area, *(const void *const *)(GLOBALS->world + 112)))
            b->length += 8;
    }
    if (strikes && b->sender && !b->hit) {
        strike.area.left = (tip.x < b->x ? tip.x : b->x) - 4;
        strike.area.top = (tip.y < b->y ? tip.y : b->y) - 4;
        strike.area.right = (tip.x > b->x ? tip.x : b->x) + 4;
        strike.area.bottom = (tip.y > b->y ? tip.y : b->y) + 4;
        if (CALL(int (*)(void *, int, Strike *), STRIKE)(ACTORS, 0, &strike)) {
            b->hit = 1;
            uintptr_t engine = GLOBALS->sound;
            int n = CALL(int (*)(int), RANDOM_BELOW)(3);
            play_sound(engine, 0x084b8658 + (n + 34) * 12);
        }
    }
    b->sprite.bottom = tip.y > b->y ? tip.y : b->y;
}

// 08017E96. Four byte entry that joins 08017D3E.
void tick_beam(Beam *b) { step_beam(b, 1); }

// 08017E9A. Always visible.
int beam_visible(const Beam *b) {
    (void)b;
    return 1;
}

// 08017E9E. A sprite in steps of eight pixels, then the next image (0, 1, 2, 1).
int draw_beam(Beam *b, uint32_t **oam) {
    const int32_t *camera = (const int32_t *)GLOBALS->world;
    int32_t x = b->x - camera[3], y = b->y - camera[4];
    uint32_t attributes = BEAM_ATTRIBUTES[b->direction] & 0xfe00ff00;
    uint32_t *o = *oam;
    unsigned tile = 0;
    for (int32_t left = b->length; left > 0; left -= 8) {
        o[0] = attributes | (uint32_t)x << 23 >> 7 | (uint8_t)y;
        o[1] = (o[1] & ~0xfffu) | 0x800 | ((b->sprite.tile + tile) & 0x3ff);
        x += b->dx;
        y += b->dy;
        tile = (tile + 2) & 7;
        o += 2;
    }
    *oam = o;
    int image = ++b->frame & 3;
    if (image == 3)
        image = 1;
    copy_tiles(&b->sprite, (uintptr_t)b->images + image * 256, 64);
    return 0;
}

// 08017F84
int beam_message(Beam *b, int kind, const Actor *a) {
    if (kind == 10)
        step_beam(b, 0);
    else if (kind == 15 && b->sender == a)
        b->sender = 0;
    return 0;
}

// 08017FAA
int answer_beam(const Beam *b, int question) {
    (void)b;
    return question >= 3;
}
