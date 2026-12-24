// Phase 52A. Additives to the map: labels, numbers, flashes, destructible objects (0801B058 to
// 0801BD2F).
#include "actor_types.h"

#define ACTORS (*(void *const *)0x0802da04)    // 030013B0, list of actors
#define WORLD (*(const uintptr_t *)0x0802dacc) // 03000F30
#define SOUND (*(const uintptr_t *)0x0802db04) // 030026BC
#define BASE_METHODS 0x080264a0
#define SPRITE_METHODS 0x08023ecc
#define OBJECT_TILES 0x06010000

#define LARGEST_FREE 0x0801e581 // largest block of free tiles, in bytes
#define RESERVE_TILES 0x0801dfbd
#define FREE_TILES 0x0801de75
#define ADD_ACTOR 0x0801e0c9
#define REMOVE_ACTOR 0x0801e0db
#define REPLACE_ACTOR 0x0801e153
#define FIRST_RESPONSE 0x0801e61b
#define MARK_CELLS 0x080051d1
#define CREATE_FLASH 0x08017aad

// Common heading of sprites.
typedef struct {
    uintptr_t methods;
    int32_t bottom; // +4
    uint8_t flags, pad9[3];
    uint16_t tile, tile_bytes; // +12, +14
} Sprite;
_Static_assert(sizeof(Sprite) == 16, "Sprite");

static void *allocate(unsigned bytes) { return CALL(void *(*)(unsigned), ALLOC)(bytes); }

static void add_actor(void *a) { CALL(void (*)(void *, void *), ADD_ACTOR)(ACTORS, a); }

static void remove_actor(void *a) { CALL(void (*)(void *, void *), REMOVE_ACTOR)(ACTORS, a); }

static int largest_free(void) { return CALL(int (*)(void *), LARGEST_FREE)(ACTORS); }

static int random_below(int n) { return CALL(int (*)(int), RANDOM_BELOW)(n); }

static void reserve_sprite(Sprite *s, int bytes) {
    s->methods = SPRITE_METHODS;
    s->tile_bytes = bytes;
    s->tile = CALL(int (*)(void *, unsigned), RESERVE_TILES)(ACTORS, bytes);
}

static void copy_words(uintptr_t source, uintptr_t target, unsigned words) {
    DMA3[0] = source;
    DMA3[1] = target;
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
    return attributes | ((uint32_t)x << 23 >> 7) | (uint8_t)y;
}

// Corner of sight, in the world.
static const Point *view_corner(void) { return (const Point *)(WORLD + 28); }

// Common light for both purposes of state; nothing if less than 1,024 bytes of tiles are free.
static void add_flash(const Point *p, uintptr_t frames, int speed) {
    add_actor(CALL(void *(*)(void *, const Point *, uintptr_t, int, int, int, int),
                   CREATE_FLASH)(0, p, frames, 4, speed, 1024, 40));
}

// 0801B058. Speed drawn by lot between 4,096 and 20,479.
void flash_random_speed(const uint8_t *effect) {
    if (largest_free() < 1024)
        return;
    add_flash((const Point *)(effect + 8), 0x08309b20, random_below(16384) + 4096);
}

// 0801B09A
void flash_fixed_speed(const uint8_t *effect) {
    if (largest_free() < 1024)
        return;
    add_flash((const Point *)(effect + 8), 0x0830dacc, 8192);
}

// Sprite fixed to four 256 bytes images, decompressed in the object.
typedef struct {
    Sprite sprite;
    uint8_t clock, pad17[3]; // +16
    uint8_t images[4][256];  // +20
} FourFrames;
_Static_assert(sizeof(FourFrames) == 0x414, "FourFrames");

// 0801B0F4
FourFrames *create_four_frames(FourFrames *f) {
    if (!f) {
        f = allocate(sizeof(FourFrames));
        if (!f)
            return 0;
    }
    reserve_sprite(&f->sprite, 256);
    f->sprite.methods = 0x0802572c;
    f->clock = 255; // the first image drawn is uploaded
    f->sprite.flags = 6;
    f->sprite.bottom = 0;
    CALL(void (*)(const void *, void *), UNPACK)((const void *)0x0802da10, f->images);
    return f;
}

// 0801B13E. One image every eight calls.
int draw_four_frames(FourFrames *f, uint32_t **oam) {
    put_sprite(oam, 0x40d82008, f->sprite.tile & 0x3ff);
    unsigned clock = ++f->clock;
    if (!(clock & 7))
        copy_words((uintptr_t)f->images[clock >> 3 & 3], f->sprite.tile * 32 + OBJECT_TILES, 64);
    return 0;
}

// 0801B194
int answer_four_frames(FourFrames *f, int question) {
    if (question < 4)
        return 0;
    f->clock = 255;
    return 2;
}

// 8-bit canvas (0802130C), preceded by its text context.
typedef struct {
    uint8_t align, spacing, pad2[2];
    int32_t x, y;                      // +4
    uintptr_t font;                    // +12
    Rect clip;                         // +16
    uintptr_t draw;                    // +32: drawing of a letter
    uint8_t *pixels;                   // +36
    uint8_t outline, colour, pad42[2]; // +40
    int32_t width, height, bytes;      // +44
} Canvas;
_Static_assert(sizeof(Canvas) == 56, "Canvas");

// 32 pixels wide empty canvas, centered text.
static void open_canvas(Canvas *c, int height, uintptr_t font, uintptr_t draw, int colour, int y) {
    CALL(void (*)(Canvas *, int, int), 0x0802130d)(c, 32, height);
    c->font = font;
    c->colour = colour;
    c->outline = 1;
    c->draw = draw;
    c->align = 1;
    c->x = 16;
    c->y = y;
    CALL(void (*)(void *, int, uint32_t), 0x080223c9)(c->pixels, 0, c->bytes);
}

static void close_canvas(Canvas *c) { CALL(void (*)(Canvas *, int), 0x0802135b)(c, 0); }

#define DRAW_FORMAT CALL(void (*)(Canvas *, const char *, ...), 0x0801fb89)

// Floating label above a point on the map.
typedef struct {
    uint16_t x, y;
    uint8_t target; // +4: number given to message 6
    uint8_t colour; // +5: 2 always hides the number
    uint8_t number; // +6
    uint8_t member; // +7: character that must be available
} LabelEntry;

typedef struct {
    Sprite sprite;
    Actor *target;           // +16: actor designated by the label
    const LabelEntry *entry; // +20
} Label;
_Static_assert(sizeof(Label) == 24, "Label");

// 0801B1C0. Number, or "?" if the character is not available.
void redraw_label(const Label *l) {
    Canvas c;
    open_canvas(&c, 16, 0x086946f8, 0x08021373, l->entry->colour, 12);
    const LabelEntry *e = l->entry;
    const uint8_t *party = *(const uint8_t *const *)0x0802dad0;
    if (e->colour != 2 && (*(const uint32_t *)(party + 28 * e->member + 32) & 1))
        DRAW_FORMAT(&c, "%d", e->number);
    else
        DRAW_FORMAT(&c, "?");
    CALL(void (*)(Canvas *, uintptr_t), 0x080217f5)(&c, l->sprite.tile * 32 + OBJECT_TILES);
    close_canvas(&c);
}

// 0801B248
Label *create_map_label(Label *l, const LabelEntry *entry) {
    if (!l) {
        l = allocate(sizeof(Label));
        if (!l)
            return 0;
    }
    reserve_sprite(&l->sprite, 512);
    l->sprite.methods = 0x080260a0;
    l->entry = entry;
    Actor *target = CALL(Actor * (*)(void *, int, int), FIRST_RESPONSE)(ACTORS, 6, entry->target);
    l->target = target;
    l->sprite.bottom = target->bottom + 1;
    l->sprite.flags = target->flags;
    redraw_label(l);
    return l;
}

// 0801B29C. Visible as designated actor.
int label_visible(const Label *l) { return CALL(Int1, method(l->target, 12))(l->target); }

// 0801B2AC. Oscillation with the game clock.
int draw_label(const Label *l, uint32_t **oam) {
    uint8_t clock = *(const uint32_t *)0x03000e20;
    int32_t wave = ((const int32_t *)0x087d6974)[clock] >> 14;
    const Point *view = view_corner();
    return put_sprite(
        oam, at_point(0x80006000, l->entry->x - view->x - 16, l->entry->y + wave - view->y - 8),
        (l->sprite.flags >> 4 & 3) << 10 | (l->sprite.tile & 0x3ff));
}

// 0801B320
int answer_label(const Label *l, int question) {
    (void)l;
    return question >= 4 ? 2 : 0;
}

// 0801B32C
void show_label(Label *l) {
    CALL(Void1, HIDE_SPRITE)(l); // 0801E0B6 reserves again tiles
    redraw_label(l);
}

// 0801B33C
int label_message(const Label *l, int kind) {
    if (kind == 9)
        redraw_label(l);
    return 0;
}

// Number that climbs for 16 images.
typedef struct Number {
    Sprite sprite;
    int32_t life, value, colour, large; // +16
    int32_t x8, y8;                     // +32: in 1/8 of pixel
} Number;
_Static_assert(sizeof(Number) == 40, "Number");

// 0801B37C. Redessine and extend the number; callers change value.
void redraw_number(Number *n) {
    Canvas c;
    open_canvas(&c, 8, n->large ? 0x08694422 : 0x08695dd0, 0x0802148d, n->colour, 7);
    n->sprite.flags = 4;
    n->life = 16;
    DRAW_FORMAT(&c, "%d", n->value);
    CALL(void (*)(Canvas *, uintptr_t, const Rect *), 0x08023b7d)
    (&c, n->sprite.tile * 32 + OBJECT_TILES, (const Rect *)0x0802dadc);
    close_canvas(&c);
}

// 0801B3EC
Number *create_number(Number *n, const Point *p, int value, int colour, int large) {
    if (!n) {
        n = allocate(sizeof(Number));
        if (!n)
            return 0;
    }
    reserve_sprite(&n->sprite, 256);
    n->sprite.methods = 0x08025a54;
    n->value = value;
    n->colour = colour;
    n->large = large;
    n->x8 = (p->x - 16) * 8;
    n->y8 = p->y * 8;
    redraw_number(n);
    return n;
}

// 0801B44E
void tick_number(Number *n) {
    if (!--n->life) {
        remove_actor(n);
        return;
    }
    n->y8 -= 4;
    n->sprite.bottom = (n->y8 >> 3) + 8;
}

// 0801B474
int draw_number(const Number *n, uint32_t **oam) {
    const Point *view = view_corner();
    return put_sprite(oam, at_point(0x40006000, (n->x8 >> 3) - view->x, (n->y8 >> 3) - view->y),
                      n->sprite.tile & 0x3ff);
}

// 0801B4CA
int answer_number(void) { return 1; }

// 0801B4CE. Message 8: disappears. Message 10: One more image.
int number_message(Number *n, int kind) {
    if (kind == 10)
        CALL(Void1, method(n, 8))(n);
    else if (kind == 8)
        remove_actor(n);
    return 0;
}

// 0801B4FA. Allowance refused: the ROM also adds the null address to the list.
Number *add_number(const Point *p, int value, int colour, int large) {
    if (largest_free() < 256)
        return 0;
    Number *n = create_number(0, p, value, colour, large);
    add_actor(n);
    return n;
}

// Eight pixels; all share the same tiles.
typedef struct {
    uintptr_t methods;
    int32_t bottom; // +4
    uint8_t flags, pad9[3];
    int32_t life;       // +12
    int32_t x256, y256; // +16
    int32_t dx, dy;     // +24
    Point screen;       // +32
} Shard;
_Static_assert(sizeof(Shard) == 40, "Shard");

typedef struct {
    uint8_t users, pad1;
    int16_t tile; // +2: -1 if free
} ShardTiles;
#define SHARD_TILES ((ShardTiles *)0x030013a4)

static void acquire_shard_tiles(void) {
    ShardTiles *s = SHARD_TILES;
    if (s->users++)
        return;
    int tile = (int16_t)CALL(int (*)(void *, unsigned), RESERVE_TILES)(ACTORS, 64);
    s->tile = tile;
    copy_words(0x08306fb0, tile * 32 + OBJECT_TILES, 16);
}

static void release_shard_tiles(void) {
    ShardTiles *s = SHARD_TILES;
    if (--s->users || s->tile == -1)
        return;
    CALL(void (*)(void *, int), FREE_TILES)(ACTORS, s->tile);
    s->tile = -1;
}

// 0801B55C
Shard *create_shard(Shard *s, const Point *p, const Point *speed) {
    if (!s) {
        s = allocate(sizeof(Shard));
        if (!s)
            return 0;
    }
    s->methods = 0x080244a0;
    s->x256 = (p->x - 4) * 256;
    s->y256 = (p->y - 4) * 256;
    s->dx = speed->x;
    s->dy = speed->y;
    acquire_shard_tiles();
    s->life = 32;
    s->flags = 40;
    return s;
}

// 0801B5D6
void destroy_shard(Shard *s, int release) {
    s->methods = 0x080244a0;
    release_shard_tiles();
    s->methods = BASE_METHODS;
    if (release)
        CALL(Void1, FREE)(s);
}

// 0801B61A
void tick_shard(Shard *s) {
    if (!--s->life) {
        remove_actor(s);
        return;
    }
    s->dx += 1;
    s->dy += 2;
    s->x256 += s->dx;
    s->y256 += s->dy;
}

// 0801B64C. Screen position and visibility, terminals in 0802DAF4.
int place_shard(Shard *s) {
    const Point *view = view_corner();
    const Rect *screen = (const Rect *)0x0802daf4;
    int32_t y = s->y256 >> 8;
    s->bottom = y;
    int32_t x = (s->x256 >> 8) - view->x;
    y -= view->y;
    s->screen.x = x;
    s->screen.y = y;
    return x >= screen->left && x < screen->right && y >= screen->top && y < screen->bottom;
}

// 0801B6A2
int draw_shard(const Shard *s, uint32_t **oam) {
    return put_sprite(oam, at_point(0x2000, s->screen.x, s->screen.y),
                      0x800 | (SHARD_TILES->tile & 0x3ff));
}

// 0801B6EA. Messages 8 and 9: Reissued tiles. Message 10: One more image.
int shard_message(Shard *s, int kind) {
    if (kind == 8)
        release_shard_tiles();
    else if (kind == 9)
        acquire_shard_tiles();
    else if (kind == 10)
        CALL(Void1, method(s, 8))(s);
    return 0;
}

// 0801B76A
int answer_shard(const Shard *s, int question) {
    (void)s;
    return question >= 3 ? 2 : 0;
}

// 0801B776
void hide_shard(void) { release_shard_tiles(); }

// 0801B7A4
void show_shard(void) { acquire_shard_tiles(); }

// Destructible object: replaces an actor on the map and relays his methods.
typedef struct BreakableEntry {
    uintptr_t condition; // +0: assessed by the caller (map_refresh)
    uint8_t target;      // +4: number given to message 6
    uint8_t hits;        // +5
    uint8_t weapons;     // +6 : bit 0 or 1 depending on the first byte of the blow table
    uint8_t pad7;
    void (*broken)(const struct BreakableEntry *); // +8
} BreakableEntry;

// Designated actor: a piece of card (080168C0) whose rectangle can be trembling.
typedef struct {
    uintptr_t methods;
    int32_t bottom; // +4
    uint8_t flags, pad9[3];
    uint16_t number, tile; // +12, +14
    int32_t solid;         // +16: 0 when hidden or broken
    const Rect *box;       // +20: start of the sheet
    Rect shown;            // +24
} Target;

typedef struct {
    uintptr_t methods;
    int32_t bottom; // +4
    uint8_t flags, pad9[3];
    uint8_t hits, weapons, pad14[2]; // +12
    Rect solid;                      // +16: half the opaque pixels in the world
    int32_t shake;                   // +32
    const BreakableEntry *entry;     // +36
    Target *target;                  // +40
} Breakable;
_Static_assert(sizeof(Breakable) == 44, "Breakable");

// Cases occupied (0) or released (1) in both masks on the card.
static void mark_solid(const Rect *box, int free) {
    uintptr_t map = WORLD;
    CALL(void (*)(const Rect *, uint32_t, int), MARK_CELLS)
    (box, *(const uint32_t *)(map + 108), free);
    CALL(void (*)(const Rect *, uint32_t, int), MARK_CELLS)
    (box, *(const uint32_t *)(map + 116), free);
}

// 0801B7FC. The tiles of the actor are reread in VRAM (4,096 pixels maximum).
Breakable *create_breakable(Breakable *b, const BreakableEntry *entry, Target *target) {
    if (!b) {
        b = allocate(sizeof(Breakable));
        if (!b)
            return 0;
    }
    uint8_t pixels[4096] __attribute__((aligned(4)));
    b->methods = 0x08025bc4;
    b->entry = entry;
    b->hits = entry->hits;
    b->weapons = entry->weapons;
    b->target = target;
    b->flags = target->flags;
    b->bottom = target->bottom;
    b->shake = 0;
    const Rect *box = target->box;
    int width = box->right - box->left, height = box->bottom - box->top;
    copy_words(target->tile * 32 + OBJECT_TILES, (uintptr_t)pixels,
               (unsigned)(width * height) >> 2);
    __asm__ volatile("" : : : "memory"); // DMA just filled in pixels

    Rect r = {box->right, box->bottom, box->left, box->top};
    for (int row = 0; row < height; row++) {
        int32_t y = box->top + row;
        for (int column = 0; column < width; column++) {
            if (!pixels[((row >> 3) * width + (row & 7)) * 8 + (column >> 3) * 64 + (column & 7)])
                continue;
            int32_t x = box->left + column;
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
    b->solid = r;
    if (target->solid)
        mark_solid(&b->solid, 0);
    return b;
}

// 0801B95C
void destroy_breakable(Breakable *b, int release) {
    b->methods = 0x08025bc4;
    if (b->target)
        CALL(Void2, method(b->target, 0))(b->target, 1);
    b->methods = BASE_METHODS;
    if (release)
        CALL(Void1, FREE)(b);
}

// 0801B988. Takes the place of the designated actor in the list (none if the allowance
// is refused).
Breakable *place_breakable(const BreakableEntry *entry) {
    Target *target = CALL(Target * (*)(void *, int, int), FIRST_RESPONSE)(ACTORS, 6, entry->target);
    Breakable *b = create_breakable(0, entry, target);
    CALL(void (*)(void *, void *, void *), REPLACE_ACTOR)(ACTORS, target, b);
    return b;
}

// 0801B9B4. Tremble after one shot, two out of four images, then resume its place.
void tick_breakable(Breakable *b) {
    if (!b->shake)
        return;
    int left = --b->shake;
    if (!left) {
        b->target->shown = *b->target->box;
        return;
    }
    if (left & 2)
        return;
    int dx = random_below(5) - 2, dy = random_below(3) - 1;
    Target *t = b->target;
    const Rect *box = t->box;
    t->shown = (Rect){box->left + dx, box->top + dy, box->right + dx, box->bottom + dy};
}

// 0801BA1E
int breakable_visible(const Breakable *b) { return CALL(Int1, method(b->target, 12))(b->target); }

// 0801BA2E
int draw_breakable(const Breakable *b, uint32_t **oam) {
    return CALL(Int2, method(b->target, 16))(b->target, (uintptr_t)oam);
}

// 0801BA3E
int answer_breakable(const Breakable *b, int question) {
    return CALL(Int2, method(b->target, 24))(b->target, question);
}

// 0801BA4E
void hide_breakable(const Breakable *b) { CALL(Void1, method(b->target, 28))(b->target); }

// 0801BA80
void show_breakable(const Breakable *b) { CALL(Void1, method(b->target, 32))(b->target); }

// Put the original actor back on the list and destroys.
static void restore_target(Breakable *b) {
    CALL(void (*)(void *, void *, void *), REPLACE_ACTOR)(ACTORS, b, b->target);
    b->target = 0;
    CALL(Void2, method(b, 0))(b, 1);
}

// 0801BAB6. Called by 0801E9C8, at the end of the break period.
void break_breakable(Breakable *b) {
    const BreakableEntry *entry = b->entry;
    mark_solid(&b->solid, 1);
    restore_target(b);
    entry->broken(entry);
}

// Breaking time: 12 bytes, methods 080242B4.
typedef struct {
    uintptr_t methods;
    int32_t delay;
    Breakable *owner;
} BreakTimer;

// 0801BB02. Four bursts; at the last stroke, sound, flash and timer.
void hit_breakable(Breakable *b) {
    Point centre = {(b->solid.left + b->solid.right) >> 1, (b->solid.top + b->solid.bottom) >> 1};
    const Point *speeds = (const Point *)0x0802db10;
    for (int i = 0; i < 4; i++)
        add_actor(create_shard(0, &centre, speeds + i));
    if (--b->hits) {
        b->shake = 23;
        return;
    }
    b->target->solid = 0;
    CALL(void (*)(uintptr_t, uintptr_t, int, int), PLAY_SOUND)(SOUND + 0x5c4, 0x084b8850, 64, 0);
    if (largest_free() >= 1024)
        add_flash(&centre, 0x08310ed0, random_below(4096) + 4096);
    int32_t *list = (int32_t *)((uintptr_t)ACTORS + 1552); // second list: number, then objects
    BreakTimer *t = allocate(sizeof(BreakTimer));
    if (t) {
        t->delay = 16;
        t->methods = 0x080242b4;
        t->owner = b;
    }
    int n = list[0]++; // the ROM also adds the address null
    list[1 + n] = (int32_t)t;
}

// The shot hits the low half, and its weapon is those that break the object.
static int breakable_struck(const Breakable *b, const uint8_t *m) {
    const Rect *area = (const Rect *)(m + 4);
    if (b->solid.left >= area->right || area->left >= b->solid.right ||
        b->solid.top >= area->bottom || area->top >= b->solid.bottom)
        return 0;
    return b->weapons & (**(const uint8_t *const *)(m + 28) ? 2 : 1);
}

// 0801BC0A. Messages 0 and 2: hit, hit probed. 4: relayed, then updated boxes. 21: the
// original actor takes over. The others are relayed.
int breakable_message(Breakable *b, int kind, const uint8_t *m) {
    Target *target = b->target;
    if (kind == 0) {
        if (!target->solid || !*(const uint32_t *)(m + 24) || !breakable_struck(b, m))
            return 0;
        hit_breakable(b);
        return 1;
    }
    if (kind == 2) {
        if (!target->solid || !m[0])
            return 0;
        return breakable_struck(b, m);
    }
    if (kind == 21) {
        restore_target(b);
        return 0;
    }
    int reply = CALL(Int3, method(target, 36))(target, kind, (void *)m);
    if (kind == 4)
        mark_solid(&b->solid, !b->target->solid);
    return reply;
}
