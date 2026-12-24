// Projectiles and beams (0801911A to 0801AE53): three shots that strike, two shots to a target,
// a beam of scene, and the display of the player's second beam (creation and advance in
// special.c).
#include "actor_types.h"
#include <stddef.h>

// Common part of the shots, prepared by 0801AE6C.
typedef struct {
    uintptr_t methods;
    int32_t depth;               // +4 : bottom of box
    uint8_t priority, pad9[3];   // +8: bits 4 and 5 = OAM priority
    uint16_t tile, tile_bytes;   // +12, +14
    uintptr_t uploaded;          // +16
    uint8_t direction, pad21[3]; // +20
    uintptr_t frame;             // +24
    const Actor *owner;          // +28
    Point position;              // +32: in 1/256 of pixel
    Rect box;                    // +40
    Point screen;                // +56
    union {
        struct {            // right shot and small shot (76 bytes)
            Point velocity; // +64
            int32_t age;    // +72
        } line;
        struct {               // fan shot (84 bytes)
            Point velocity;    // +64
            int32_t age, step; // +72, +76
            uintptr_t images;  // +80
        } fan;
        struct {                  // target shooting (88 bytes)
            const Actor *target;  // +64
            Point velocity;       // +68
            uintptr_t images;     // +76
            int32_t leaving, age; // +80: images before removal, +84
        } aimed;
    } u;
} Shot;
_Static_assert(offsetof(Shot, u) == 64 && sizeof(Shot) == 88, "Shot");

// Beam; coordinates are in whole pixels.
typedef struct {
    uintptr_t methods;
    int32_t depth;
    uint8_t priority, pad9[3]; // +8
    uint16_t tile, tile_bytes; // +12
    uint8_t phase, blocked;    // +16: 0 load, 1 shot, 2 end; +17: point stopped
    uint8_t variant, pad19;
    int32_t clock, timer;      // +20, +24
    Point position, screen;    // +28, +36
    Point unit;                // +44
    int32_t length, direction; // +52, +56
    uintptr_t base;            // +60
    const Frame *charge;       // +64: image of the load
    const Frame *parts;        // +68: images of the beam drawn
} Beam;
_Static_assert(offsetof(Beam, parts) == 68, "Beam");

// Sent to all actors.
typedef struct {
    uint8_t kind, pad[3];
    Rect area;                   // +4
    uint8_t direction, pad21[3]; // +20
    int32_t scale;               // +24
    const uint8_t *attack;       // +28 : genre, then nature of the blow
    const void *source;          // +32
    uint32_t unused[3];
    const void *sender; // +48
} Strike;
_Static_assert(offsetof(Strike, sender) == 48, "Strike");

#define MANAGER 0x030013b0u
#define VIEW ((const Rect *)0x03000f3c)
#define MASK (*(const uint32_t *const *)0x03000fa0)
#define SHOT_INIT 0x0801ae6d
#define SHOT_BOUNDS 0x0801aea1
#define SHOT_RECEIVE 0x0801b015

static inline void bounds(Shot *s) { CALL(Void1, SHOT_BOUNDS)(s); }
static inline void retire(void *object) {
    CALL(void (*)(uintptr_t, void *), 0x0801e0db)(MANAGER, object);
}
static inline void add(void *object) {
    CALL(void (*)(uintptr_t, void *), 0x0801e0c9)(MANAGER, object);
}
static inline int room(void) { return CALL(int (*)(uintptr_t), 0x0801e581)(MANAGER); }
static inline int clear(const Rect *area) {
    return CALL(int (*)(const Rect *, const uint32_t *), 0x08004b5d)(area, MASK);
}

static inline int meet(const Rect *a, const Rect *b) {
    return a->left < b->right && b->left < a->right && a->top < b->bottom && b->top < a->bottom;
}

// A sound from the first number.
static void sound(unsigned first, unsigned count) {
    unsigned n = first + CALL(unsigned (*)(unsigned), RANDOM_BELOW)(count);
    CALL(void (*)(uintptr_t, uintptr_t, int, int), PLAY_SOUND)
    (0x03002c80, 0x084b8658 + 12 * n, 64, 0);
}

static Shot *prepare(Shot *s, unsigned bytes, unsigned tiles, const Actor *owner, uintptr_t methods,
                     const Point *origin) {
    if (!s && !(s = CALL(void *(*)(unsigned), ALLOC)(bytes)))
        return 0;
    CALL(void (*)(Shot *, unsigned, const Actor *), SHOT_INIT)(s, tiles, owner);
    s->methods = methods;
    s->position = (Point){origin->x * 256, origin->y * 256};
    s->priority = 40;
    return s;
}

static inline void move(Shot *s, const Point *velocity) {
    s->position.x += velocity->x;
    s->position.y += velocity->y;
}

// Remove the shot; a flash replaces it if 1024 bytes of tiles are free.
static void burst(Shot *s, uintptr_t image, int count, int rate) {
    Point center = {s->position.x >> 8, s->position.y >> 8};
    retire(s);
    sound(31, 2);
    if (room() >= 1024)
        add(CALL(void *(*)(void *, const Point *, uintptr_t, int, int, int, int),
                 0x08017aad)(0, &center, image, count, rate, 1024, 40));
}

static int strike(Strike *m, Shot *s, int kind, uintptr_t attack) {
    m->kind = kind;
    m->direction = s->direction;
    m->scale = 1024;
    m->attack = (const uint8_t *)attack;
    m->source = s->owner;
    m->sender = s;
    return CALL(int (*)(uintptr_t, int, Strike *), 0x0801e61b)(MANAGER, 0, m);
}

// A shot crosses one shot: 0 nothing, 1 shot stopped, 2 shot destroyed, 2 both.
static int struck(const Shot *s, int type, const Strike *m) {
    if (type == 0 && m->sender == s)
        return 0;
    if (m->attack[0] != 1 || !meet(&m->area, &s->box))
        return 0;
    if (type == 0)
        return 3;
    return m->attack[1] == 8 || m->attack[1] == 14 ? 2 : 1;
}

static inline int answer(void *s, int type, void *m) {
    return CALL(Int3, SHOT_RECEIVE)(s, type, m);
}

static inline int reaches(const Shot *s, const Probe *m) {
    return !s->u.aimed.leaving && m->sender == s->u.aimed.target && meet(&m->area, &s->box);
}

// 0801911A. A stroke is stopped only by the tip, and if it comes from the opposite direction.
int receive_beam(Beam *b, int type, const Strike *m) {
    if (type == 10)
        CALL(Void2, method(b, 40))(b, 0);
    if (type || m->sender == b || m->direction != (b->direction ^ 1))
        return 0;
    int x = b->position.x + b->unit.x * b->length, y = b->position.y + b->unit.y * b->length;
    Rect tip = {x - 12, y - 12, x + 12, y + 12};
    return meet(&m->area, &tip);
}

// 080191A8
int beam_layer(void *b, int layer) {
    (void)b;
    return layer >= 3;
}

// 080193C0
Shot *create_line_shot(Shot *s, const Point *origin, unsigned direction, const Actor *owner) {
    if (!(s = prepare(s, 76, 256, owner, 0x08024714, origin)))
        return 0;
    s->u.line.age = 0;
    s->frame = 0x0830d15c + 12 * direction;
    s->u.line.velocity = ((const Point *)0x0802d914)[direction];
    bounds(s);
    return s;
}

// 08019424
void burst_line_shot(Shot *s) { burst(s, 0x08309b20, 4, 8192); }

// 08019490
void tick_line_shot(Shot *s, int hits) {
    move(s, &s->u.line.velocity);
    bounds(s);
    if (!meet(&s->box, VIEW)) {
        retire(s);
        return;
    }
    if (clear(&s->box)) {
        if (!hits || !s->owner)
            return;
        Strike m;
        m.area = s->box;
        if (!strike(&m, s, 0, 0x08028f20))
            return;
        sound(34, 3);
    }
    burst_line_shot(s);
}

// 08019562
int receive_line_shot(Shot *s, int type, Strike *m) {
    if (type && type != 2)
        return answer(s, type, m);
    int result = struck(s, type, m);
    if (result & 2)
        burst_line_shot(s);
    return result & 1;
}

// 08019610
Shot *create_fan_shot(Shot *s, const Point *origin, unsigned kind, const Actor *owner,
                      const Point *velocity, unsigned tiles) {
    if (!(s = prepare(s, 84, tiles, owner, 0x080251c0, origin)))
        return 0;
    s->u.fan.velocity = *velocity;
    s->u.fan.age = s->u.fan.step = 0;
    s->u.fan.images = s->frame = 0x08310020 + 36 * kind;
    bounds(s);
    return s;
}

// 08019674
void burst_fan_shot(Shot *s) { burst(s, 0x0830e3fc, 3, 4096); }

// 080196DE. The contact area is a square of 16 pixels, not the image box.
void tick_fan_shot(Shot *s, int hits) {
    move(s, &s->u.fan.velocity);
    int age = ++s->u.fan.age;
    if (age > 16)
        s->u.fan.step = 1 + (age >> 4 & 1);
    s->frame = s->u.fan.images + 12 * s->u.fan.step;
    bounds(s);
    if (!meet(&s->box, VIEW)) {
        retire(s);
        return;
    }
    int x = s->position.x >> 8, y = s->position.y >> 8;
    Strike m;
    m.area = (Rect){x - 8, y - 8, x + 8, y + 8};
    if ((hits && strike(&m, s, 1, 0x08028f48)) || !clear(&m.area))
        burst_fan_shot(s);
}

// 080197BA
void launch_fan_shot(const Point *origin, unsigned kind, const Actor *owner, const Point *velocity,
                     int tiles) {
    if (room() >= tiles)
        add(create_fan_shot(0, origin, kind, owner, velocity, tiles));
}

static Shot *create_aimed(Shot *s, const Point *origin, const Point *velocity, const Actor *target,
                          unsigned tiles, uintptr_t methods, uintptr_t images) {
    if (!(s = prepare(s, 88, tiles, 0, methods, origin)))
        return 0;
    s->u.aimed.velocity = *velocity;
    s->u.aimed.target = target;
    s->u.aimed.age = s->u.aimed.leaving = 0;
    s->u.aimed.images = s->frame = images;
    bounds(s);
    sound(13, 2);
    return s;
}

// 08019808
Shot *create_aimed_shot(Shot *s, const Point *origin, const Point *velocity, unsigned direction,
                        const Actor *target) {
    return create_aimed(s, origin, velocity, target, 1024, 0x080255d4, 0x08305d68 + 48 * direction);
}

// 08019894, no known call.
void end_aimed_shot(Shot *s) {
    s->u.aimed.leaving = 16;
    s->frame = s->u.aimed.images + 36;
}

// 080198A0. Shooting continues to advance during its disappearance.
void tick_aimed_shot(Shot *s) {
    move(s, &s->u.aimed.velocity);
    if (s->u.aimed.leaving) {
        if (!--s->u.aimed.leaving)
            retire(s);
        return;
    }
    int image = ++s->u.aimed.age >> 2 & 3;
    s->frame = s->u.aimed.images + 12 * (image == 3 ? 1 : image);
    bounds(s);
}

// 080198EC
int receive_aimed_shot(Shot *s, int type, Probe *m) {
    if (type != 17)
        return answer(s, type, m);
    if (!reaches(s, m))
        return 0;
    end_aimed_shot(s);
    return 1;
}

// 08019950
Shot *create_small_aimed(Shot *s, const Point *origin, const Point *velocity, unsigned direction,
                         const Actor *target) {
    return create_aimed(s, origin, velocity, target, 256, 0x08025e80, 0x08308d54 + 48 * direction);
}

// 080199DC
void end_small_aimed(Shot *s) {
    s->u.aimed.leaving = 16;
    s->frame = 0x08308e14;
}

// 080199E6. The latter stops while he is gone.
void tick_small_aimed(Shot *s) {
    if (s->u.aimed.leaving) {
        if (!--s->u.aimed.leaving)
            retire(s);
        return;
    }
    move(s, &s->u.aimed.velocity);
    int image = ++s->u.aimed.age >> 3;
    if (image > 3)
        image = 2 + (image & 1);
    s->frame = s->u.aimed.images + 12 * image;
    bounds(s);
}

// 08019A34
int receive_small_aimed(Shot *s, int type, Probe *m) {
    if (type != 17)
        return answer(s, type, m);
    if (!reaches(s, m))
        return 0;
    end_small_aimed(s);
    return 1;
}

// 08019A98. Same object as the player's first beam (0801880C), other methods.
Beam *create_scene_beam(Beam *b, const Point *origin, unsigned priority, const Actor *owner) {
    if (!b && !(b = CALL(void *(*)(unsigned), ALLOC)(80)))
        return 0;
    CALL(void (*)(Beam *, const Point *, unsigned, const Actor *, int, int), 0x0801880d)
    (b, origin, priority, owner, 1024, 0);
    b->methods = 0x08025cd4;
    return b;
}

static inline Point beam_tip(const Beam *b) {
    return (Point){b->position.x + b->unit.x * b->length, b->position.y + b->unit.y * b->length};
}

// 08019AD6
void tick_scene_beam(Beam *b, uintptr_t hits) {
    if (b->phase > 2)
        return;
    if (b->phase == 1) {
        Point p = beam_tip(b);
        Rect tip = {p.x - 4, p.y - 4, p.x + 4, p.y + 4};
        if (clear(&tip) && meet(&tip, VIEW))
            b->length += 3;
        else
            b->blocked = 1;
    }
    CALL(Void2, 0x080189bb)(b, hits);
}

// 08019B68. An actor who touches the segment stops the tip.
int receive_scene_beam(Beam *b, int type, Probe *m) {
    if (type != 17)
        return receive_beam(b, type, (const Strike *)m);
    if (b->phase != 1)
        return 0;
    Point p = b->position, q = beam_tip(b);
    Rect line = {(q.x < p.x ? q.x : p.x) - 4, (q.y < p.y ? q.y : p.y) - 4,
                 (q.x > p.x ? q.x : p.x) + 4, (q.y > p.y ? q.y : p.y) + 4};
    if (!meet(&m->area, &line))
        return 0;
    b->blocked = 1;
    return 1;
}

// 0801A060
void advance_49(Beam *b) { CALL(Void2, 0x08019d8d)(b, 1); }

// 0801A064
int project_49(Beam *b) {
    b->screen = (Point){b->position.x - VIEW->left, b->position.y - VIEW->top};
    return 1;
}

static uint32_t *put(uint32_t *out, const Beam *b, uint32_t attributes, int x, int y, int tile) {
    out[0] = (attributes & 0xfe00ff00) | (x & 511) << 16 | (y & 255);
    out[1] = (out[1] & 0xfffff000) | (b->priority >> 4 & 3) << 10 | ((b->tile + tile) & 1023);
    return out + 2;
}

// A piece placed at at pixels from the start, along the beam.
static uint32_t *put_part(uint32_t *out, const Beam *b, const Frame *f, int at, int tile) {
    return put(out, b, f->attributes, b->screen.x + f->dx + b->unit.x * at,
               b->screen.y + f->dy + b->unit.y * at, tile);
}

// 0801A090. Start, point, then body in 32, 16 and 8 pixels pieces.
int draw_49(Beam *b, uint32_t **cursor) {
    uint32_t *out = *cursor;
    const Frame *f = b->parts;
    if (b->phase == 0) {
        f = b->charge;
        out = put(out, b, f->attributes, b->screen.x - f->dx, b->screen.y - f->dy, 0);
    } else if (b->phase <= 2) {
        int at = 0;
        if (b->phase == 1)
            out = put_part(out, b, f, 0, 0);
        out = put_part(out, b, f + 5, b->length, 16);
        for (; at < b->length - 25; at += 32)
            out = put_part(out, b, f + 4, at, 8);
        if (at < b->length - 9) {
            out = put_part(out, b, f + 3, at, 8);
            at += 16;
        }
        if (at < b->length - 1)
            out = put_part(out, b, f + 2, at, 8);
    }
    *cursor = out;
    return 0;
}

// 0801AC78
Shot *create_small_shot(Shot *s, const Point *origin, unsigned direction, const Actor *owner) {
    if (!(s = prepare(s, 76, 64, owner, 0x080253bc, origin)))
        return 0;
    s->u.line.age = 0;
    s->frame = 0x08313cf8;
    s->u.line.velocity = ((const Point *)0x0802d9e4)[direction];
    bounds(s);
    return s;
}

// 0801ACD2. Like straight shot, but it disappears without flash.
void tick_small_shot(Shot *s, int hits) {
    move(s, &s->u.line.velocity);
    s->frame = 0x08313cf8 + 12 * (++s->u.line.age >> 3 & 1);
    bounds(s);
    if (meet(&s->box, VIEW) && clear(&s->box)) {
        if (!hits || !s->owner)
            return;
        Strike m;
        m.area = s->box;
        if (!strike(&m, s, 0, 0x08028f20))
            return;
        sound(34, 3);
    }
    retire(s);
}

// 0801ADB6
int receive_small_shot(Shot *s, int type, Strike *m) {
    if (type && type != 2)
        return answer(s, type, m);
    int result = struck(s, type, m);
    if (result & 2)
        retire(s);
    return result & 1;
}
