// Drawings derived from the common object of 0801AE6C, and plotted by a radius.
#include "actor_types.h"

#define RESERVE_TILES CALL(int (*)(void *, unsigned), 0x0801dfbd)
#define RELEASE_TILES CALL(void (*)(void *, int), 0x0801de75)
#define FREE_TILES CALL(int (*)(void *), 0x0801e581)
#define ADD_ACTOR CALL(void (*)(void *, void *), 0x0801e0c9)
#define REMOVE_ACTOR CALL(void (*)(void *, void *), 0x0801e0db)
#define DROP_TILES CALL(Void1, 0x0801df9d) // method +28: makes tiles
#define INIT_SHOT CALL(void (*)(void *, unsigned, const Actor *), 0x0801ae6d)
#define SHOT_BOUNDS CALL(Void1, 0x0801aea1)
#define SHOT_MESSAGE CALL(uintptr_t (*)(void *, int, void *), 0x0801b015)
#define CREATE_SHARD CALL(void *(*)(void *, const Point *, const Point *), 0x0801b55d)
#define CREATE_FLASH                                                                               \
    CALL(void *(*)(void *, const Point *, uintptr_t, int, int, int, int), 0x08017aad)
#define RANDOM CALL(int (*)(int), RANDOM_BELOW)
#define NO_TILE 0xffff
#define NOW (*(const volatile int32_t *)0x03000e20) // images from boot

typedef struct {
    uintptr_t sound; // 030026BC
    void *actors;    // 030013B0: Operators
    Point steps[4];  // speed, direction or burst
} Globals;
#define PUFF_GLOBALS ((const Globals *)0x0802d854)
#define LOB_GLOBALS ((const Globals *)0x0802d87c)

// Common object of the shooting.
typedef struct {
    uintptr_t methods;
    int32_t bottom;                    // +4
    uint8_t flags, pad9[3];            // +8
    uint16_t tile, tile_bytes;         // +12, +14
    const Frame *uploaded;             // +16
    uint8_t direction, side, pad22[2]; // +20
    const Frame *frame;                // +24
    Actor *owner;                      // +28
    Point position;                    // +32: in 1/256 of pixel
    Rect box;                          // +40
    Point screen;                      // +56
} Shot;
_Static_assert(sizeof(Shot) == 64, "Shot");

// Five-image shot, which hits the active player once.
typedef struct {
    Shot shot;
    int32_t hit;            // +64
    uint8_t step, pad69[3]; // +68
    Point velocity;         // +72
    int32_t clock;          // +80
    const Frame *images;    // +84
} Puff;
_Static_assert(sizeof(Puff) == 88, "Puff");

// Shooting that falls and bursts touching the ground.
typedef struct {
    Shot shot;
    Point velocity;       // +64
    int32_t clock;        // +72
    int32_t height, rise; // +76, +80
} Lob;
_Static_assert(sizeof(Lob) == 84, "Lob");

// Hit: read by roll_damage, which fills out result.
typedef struct {
    uint8_t direction, pad1[3];
    int32_t power;
    uintptr_t table;
    const Actor *sender;
    struct {
        int32_t result[3];
        const void *source;
    } reply; // +16
} Hit;
typedef struct {
    uint8_t kind, pad1[3];
    Rect area; // +4
    Hit hit;   // +20
} Strike;
_Static_assert(sizeof(Strike) == 52, "Strike");

// Common tiles for all Puffs, in 03001394.
typedef struct {
    uint8_t users, pad1;
    int16_t tile;  // +2: -1 if none
    int32_t heard; // +4 : last sound image
} Shared;
#define SHARED ((Shared *)0x03001394)
#define PUFF_PIXELS 0x08309b50u
#define PUFF_IMAGES ((const Frame *)0x0830ae50)

static void play_hit(uintptr_t engine, int number) {
    CALL(void (*)(uintptr_t, uintptr_t, int, int), PLAY_SOUND)
    (engine + 0x5c4, 0x084b8658 + number * 12, 64, 0);
}

// 08018228. Four images in one point, at a speed drawn by lot.
void *create_burst_flash(void *s, const Point *p, int flags) {
    if (!s) {
        s = CALL(void *(*)(unsigned), ALLOC)(68);
        if (!s)
            return 0;
    }
    int rate = RANDOM(4096) + 4096;
    CREATE_FLASH(s, p, 0x08309b20, 4, rate, 1024, flags);
    *(uintptr_t *)s = 0x08024698;
    return s;
}

// The first user reserves and loads the common tiles.
static void share_tiles(void) {
    Shared *shared = SHARED;
    if (shared->users++)
        return;
    int tile = (int16_t)RESERVE_TILES(PUFF_GLOBALS->actors, 0x1300);
    shared->tile = tile;
    DMA3[0] = PUFF_PIXELS;
    DMA3[1] = tile * 32 + 0x06010000;
    ((volatile uint16_t *)DMA3)[4] = 0x4c0;
    ((volatile uint16_t *)DMA3)[5] = 0x8400;
}

static void unshare_tiles(void) {
    Shared *shared = SHARED;
    if (--shared->users || shared->tile == -1)
        return;
    RELEASE_TILES(PUFF_GLOBALS->actors, shared->tile);
    shared->tile = -1;
}

// 08018278. Part in the direction of the shooter, with a random deviation.
Puff *create_puff(Puff *p, const Point *from, Actor *owner) {
    if (!p) {
        p = CALL(Puff * (*)(unsigned), ALLOC)(sizeof(Puff));
        if (!p)
            return 0;
    }
    INIT_SHOT(p, 64, owner);
    p->shot.methods = 0x08025558;
    DROP_TILES(p);
    share_tiles();
    int32_t x = from->x, y = from->y;
    unsigned direction = owner->direction;
    p->clock = 0;
    p->shot.position.x = x << 8;
    p->shot.position.y = y << 8;
    p->step = 0;
    p->hit = 0;
    p->images = PUFF_IMAGES + direction * 5;
    p->shot.frame = p->images;
    const Point *step = &PUFF_GLOBALS->steps[direction];
    p->velocity.x = RANDOM(192) + step->x - 96;
    p->velocity.y = RANDOM(192) + step->y - 96;
    p->shot.flags = 40;
    SHOT_BOUNDS(p);
    return p;
}

// 08018336
void destroy_puff(Puff *p, int self) {
    p->shot.methods = 0x08025558;
    unshare_tiles();
    p->shot.methods = 0x08023ecc;
    if (p->shot.tile != NO_TILE)
        RELEASE_TILES(PUFF_GLOBALS->actors, p->shot.tile);
    p->shot.methods = 0x080264a0;
    if (self)
        CALL(Void1, FREE)(p);
}

// 0801838C. One image all four frames; square of 16 pixels that hits.
void tick_puff(Puff *p, int strikes) {
    p->shot.position.x += p->velocity.x;
    p->shot.position.y += p->velocity.y;
    unsigned step = (uint8_t)(++p->clock >> 2);
    p->step = step;
    if (step > 4) {
        REMOVE_ACTOR(PUFF_GLOBALS->actors, p);
        return;
    }
    p->shot.frame = p->images + step;
    SHOT_BOUNDS(p);
    if (!strikes || !p->shot.owner || p->hit)
        return;
    Actor *target = FOCUS;
    if (!target || !target->vulnerable)
        return;
    int32_t left = (p->shot.position.x >> 8) - 8, top = (p->shot.position.y >> 8) - 8;
    Rect body;
    CALL(Box, 0x0801521d)(&body, target);
    if (body.left >= left + 16 || left >= body.right || body.top >= top + 16 || top >= body.bottom)
        return;

    Hit hit;
    hit.sender = p->shot.owner;
    hit.direction = p->shot.direction;
    hit.table = 0x08028f30;
    hit.power = 51; // 51.2 converted in full by the ROM
    hit.reply.source = p;
    p->hit = 1;
    if (NOW - SHARED->heard > 128) {
        uintptr_t engine = PUFF_GLOBALS->sound;
        play_hit(engine, RANDOM(3) + 34);
        SHARED->heard = NOW;
    }
    CALL(void (*)(Actor *, Hit *), ROLL_DAMAGE)(target, &hit);
    CALL(void (*)(Actor *, void *), method(target, 64))(target, &hit.reply);
}

// 080184B8. The tiles are deduced from the place of the image in the common block.
int draw_puff(const Puff *p, uint32_t **oam) {
    uint32_t *o = *oam;
    const Frame *f = p->shot.frame;
    *oam = o + 2;
    o[0] = (f->attributes & 0xfe00ff00) | ((uint32_t)p->shot.screen.x << 23 >> 7) |
           (uint8_t)p->shot.screen.y;
    unsigned tile = SHARED->tile + ((int32_t)((uintptr_t)f->pixels - PUFF_PIXELS) >> 5);
    o[1] = (o[1] & ~0xfffu) | (tile & 0x3ff) | (p->shot.flags >> 4 & 3) << 10;
    return 0;
}

// 08018560. Messages 8 and 9: Makes and then resumes the common tiles.
uintptr_t puff_message(Puff *p, int kind, void *arg) {
    if (kind == 9) {
        share_tiles();
        return 0;
    }
    if (kind == 8) {
        unshare_tiles();
        return 0;
    }
    return SHOT_MESSAGE(p, kind, arg);
}

// 080185D2. It takes 5,120 bytes of tiles and four places in the list.
void spawn_puff(const Point *from, Actor *owner) {
    void *actors = PUFF_GLOBALS->actors;
    if (FREE_TILES(actors) < 5120 || 128 - ((const int32_t *)actors)[1] < 4)
        return;
    ADD_ACTOR(actors, create_puff(0, from, owner));
}

#define LOB_IMAGES ((const Frame *)0x0830b240)

// 08018620
Lob *create_lob(Lob *l, const Point *from, const Point *velocity, Actor *owner) {
    if (!l) {
        l = CALL(Lob * (*)(unsigned), ALLOC)(sizeof(Lob));
        if (!l)
            return 0;
    }
    INIT_SHOT(l, 256, owner);
    l->shot.methods = 0x080246c0;
    l->velocity = *velocity;
    l->clock = 0;
    l->shot.position.x = from->x << 8;
    l->shot.position.y = from->y << 8;
    l->height = 2048;
    l->rise = 512;
    l->shot.frame = LOB_IMAGES;
    l->shot.flags = 39;
    l->velocity.y -= 512;
    SHOT_BOUNDS(l);
    return l;
}

// 0801868A. Remove the object, then add four sparks, a spark and a sound.
void burst_lob(Lob *l) {
    const Globals *g = LOB_GLOBALS;
    Point centre = {(l->shot.box.left + l->shot.box.right) >> 1,
                    (l->shot.box.top + l->shot.box.bottom) >> 1};
    REMOVE_ACTOR(g->actors, l);
    for (int i = 0; i < 4; i++)
        ADD_ACTOR(g->actors, CREATE_SHARD(0, &centre, &g->steps[i]));
    if (FREE_TILES(g->actors) >= 1024)
        ADD_ACTOR(g->actors, create_burst_flash(0, &centre, 40));
    uintptr_t engine = g->sound;
    play_hit(engine, RANDOM(2) + 20);
}

// 08018754. Images 0, 1, 2, 1 ; hit while touching the ground.
void tick_lob(Lob *l, int strikes) {
    l->shot.position.x += l->velocity.x;
    l->shot.position.y += l->velocity.y;
    l->velocity.y += 32;
    int image = ++l->clock >> 2 & 3;
    if (image == 3)
        image = 1;
    l->shot.frame = LOB_IMAGES + image;
    SHOT_BOUNDS(l);
    l->rise -= 32;
    l->height += l->rise;
    if (l->height >= 0)
        return;
    if (strikes && l->shot.owner) {
        Strike s;
        s.kind = 2;
        s.area = l->shot.box;
        s.hit.sender = l->shot.owner;
        s.hit.direction = l->shot.direction;
        s.hit.table = 0x08028f20;
        s.hit.power = 1024;
        s.hit.reply.source = l;
        CALL(int (*)(void *, int, Strike *), 0x0801e5b7)(LOB_GLOBALS->actors, 0, &s);
    }
    burst_lob(l);
}

// 080187EC
uintptr_t lob_message(Lob *l, int kind, void *arg) { return SHOT_MESSAGE(l, kind, arg); }

// Range of actions 48 and 49 (created in 0801880C), in whole pixels.
typedef struct {
    uintptr_t methods;
    int32_t bottom;                      // +4
    uint8_t flags, pad9[3];              // +8
    uint16_t tile, tile_bytes;           // +12, +14
    uint8_t phase, step, variant, pad19; // +16: 0 waiting, 1 holding, 2 released
    int32_t scene, clock;                // +20, +24
    Point position, screen;              // +28, +36
    Point unit;                          // +44: not d
    int32_t length;                      // +52
    int32_t direction, scale;            // +56, +60
    const Frame *uploaded, *frame;       // +64, +68
    const Frame *images;                 // +72 : eight images per direction
    Actor *owner;                        // +76
} Ray;
_Static_assert(sizeof(Ray) == 80, "Ray");
#define SCREEN ((const Rect *)0x0802d8d0) // 0, 0, 240, 160

// 08018CBC
void advance_ray(Ray *r) { CALL(Void2, method(r, 40))(r, 1); }

// 08018CCC. Always visible.
int project_ray(Ray *r) {
    const int32_t *world = *(const int32_t *const *)0x0802d8ac;
    r->screen.x = r->position.x - world[3];
    r->screen.y = r->position.y - world[4];
    return 1;
}

// Add an image if it touches the screen.
static uint32_t *put_image(const Ray *r, uint32_t *o, const Frame *f, int32_t x, int32_t y,
                           unsigned tile) {
    const Rect *screen = SCREEN;
    if (x >= screen->right || screen->left >= x + f->width || y >= screen->bottom ||
        screen->top >= y + f->height)
        return o;
    o[0] = (f->attributes & 0xfe00ff00) | ((uint32_t)x << 23 >> 7) | (uint8_t)y;
    o[1] = (o[1] & ~0xfffu) | ((r->tile + tile) & 0x3ff) | (r->flags >> 4 & 3) << 10;
    return o + 2;
}

static uint32_t *put_part(const Ray *r, uint32_t *o, int image, int32_t at, unsigned tile) {
    const Frame *f = &r->images[image];
    return put_image(r, o, f, r->screen.x + f->dx + r->unit.x * at,
                     r->screen.y + f->dy + r->unit.y * at, tile);
}

// 08018CF8. Start, point, then body in 32, 16 and 8 pixels pieces.
int draw_ray(const Ray *r, uint32_t **oam) {
    uint32_t *o = *oam;
    if (r->phase == 0) {
        const Frame *f = r->frame;
        *oam = put_image(r, o, f, r->screen.x - f->dx, r->screen.y - f->dy, 0);
        return 0;
    }
    if (r->phase > 2)
        return 0;
    o = put_part(r, o, r->phase == 1 ? 0 : 7, 0, 0);
    o = put_part(r, o, 1, r->length, 16);
    int32_t at = 0;
    for (; at < r->length - 25; at += 32)
        o = put_part(r, o, 4, at, 8);
    if (at < r->length - 9) {
        o = put_part(r, o, 3, at, 8);
        at += 16;
    }
    if (at < r->length - 1)
        o = put_part(r, o, 2, at, 8);
    *oam = o;
    return 0;
}
