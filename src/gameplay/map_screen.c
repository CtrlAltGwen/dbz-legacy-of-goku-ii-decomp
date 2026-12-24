// Phase 52D. Small displays (jauges, markers, titles) and map action areas.
#include "actor_types.h"

#define ACTORS ((void *)0x030013b0)         // list of actors
#define KEYS ((const uint16_t *)0x0300229c) // [9] held, [10] supported
#define SOUND 0x030026bcu
#define WORLD 0x03000f30u          // camera and map
#define STAGE ((void *)0x03000f0c) // stage in progress
#define ACTIVE_PARTY ((Party *)0x030010ac)
#define LANGUAGE (*(const uint8_t *)0x03001213)
#define TEXTS ((const char *const(*)[5])0x086c9044) // five languages per text
#define DIVIDE CALL(int (*)(int, int), 0x080223e1)  // (Divisor, dividend)
#define ADD_ACTOR CALL(Void2, 0x0801e0c9)
#define REMOVE_ACTOR CALL(void (*)(void *, void *), 0x0801e0db)
#define RUN_SCENE CALL(int (*)(void *), 0x0801f7a5)

// Common heading of sprites.
typedef struct {
    uintptr_t methods;
    int32_t bottom; // +4
    uint8_t flags, pad9[3];
    uint16_t tile, tile_bytes; // +12, +14
} Sprite;
_Static_assert(sizeof(Sprite) == 16, "Sprite");

// Display list: sprites, matrices and number of the next matrix.
typedef struct {
    uint32_t *oam;
    uint16_t *affine;
    uint32_t index;
} DrawList;

// 56 bytes drawing area, with its text.
typedef struct {
    uint8_t mode, pad1[3];
    int32_t x, y;   // +4
    uintptr_t font; // +12
    uint32_t unknown16[4];
    uintptr_t plot;                   // +32
    uint32_t pixels;                  // +36
    uint8_t colour, border, pad42[2]; // +40
    uint32_t unknown44[2];
    uint32_t size; // +52
} Canvas;
_Static_assert(sizeof(Canvas) == 56, "Canvas");

static void *allocate(unsigned bytes) { return CALL(void *(*)(unsigned), ALLOC)(bytes); }

static void reserve_sprite(Sprite *s, int bytes) {
    s->methods = 0x08023ecc;
    s->tile_bytes = bytes;
    s->tile = CALL(int (*)(void *, unsigned), 0x0801dfbd)(ACTORS, bytes);
}

// The barrier requires that the buffers of the stack be written before the copy, and that they be
// read again after.
static inline void copy_words(uintptr_t from, uintptr_t to, unsigned words) {
    __asm__ volatile("" : : "r"(from), "r"(to) : "memory");
    DMA3[0] = from;
    DMA3[1] = to;
    ((volatile uint16_t *)DMA3)[4] = words;
    ((volatile uint16_t *)DMA3)[5] = 0x8400;
    __asm__ volatile("" : : : "memory");
}

static void copy_tiles(const Sprite *s, uintptr_t from, unsigned words) {
    copy_words(from, s->tile * 32 + 0x06010000, words);
}

// A foreground sprite; bits 12 to 31 of the second word are preserved.
static inline uint32_t *put_front(uint32_t *o, uint32_t attributes, unsigned tile) {
    o[0] = attributes;
    o[1] = (o[1] & ~0xfffu) | (tile & 0x3ff);
    return o + 2;
}

// The same, keeping the priority already written.
static inline uint32_t *put_kept(uint32_t *o, uint32_t attributes, unsigned tile) {
    o[0] = attributes;
    o[1] = (o[1] & ~0x3ffu) | (tile & 0x3ff);
    return o + 2;
}

static int put_second_plane(uint32_t **oam, uint32_t attributes, unsigned tile) {
    uint32_t *o = *oam;
    *oam = put_front(o, attributes, tile);
    o[1] |= 0x800;
    return 0;
}

static void prepare_canvas(Canvas *c, int x, int y) {
    c->font = 0x08695dd0;
    c->border = 2;
    c->colour = 1;
    c->plot = 0x08021373;
    c->mode = 1;
    c->x = x;
    c->y = y;
}

static void write_text(Canvas *c, unsigned number) {
    CALL(void (*)(Canvas *, const char *), 0x0801fae7)(c, TEXTS[number][LANGUAGE]);
}

// True when the card travels in flight (central benchmark, no gauges).
static int flying_map(void) {
    return *(const int32_t *)(*(const uintptr_t *)(WORLD + 80) + 60) != 0;
}

// Horizontal bar 60 steps, which follows the PV of an actor and slides from the edge.
typedef struct {
    Sprite sprite;
    Actor *actor;               // +16
    uint8_t shown, start, span; // +20: length displayed, value zero, extended
    int8_t speed;               // +23
    int8_t y;                   // +24
    uint8_t pad25[3];
} SideBar;
_Static_assert(sizeof(SideBar) == 28, "SideBar");

// 0801C328. Point in percent.
SideBar *create_side_bar(SideBar *b, Actor *actor, int from, int to) {
    if (!b) {
        b = allocate(28);
        if (!b)
            return 0;
    }
    reserve_sprite(&b->sprite, 512);
    b->sprite.methods = 0x08025bec;
    b->actor = actor;
    b->shown = 255;
    b->sprite.flags = 4;
    b->sprite.bottom = 0;
    b->y = -8;
    b->speed = 1;
    int start = DIVIDE(100, from * 60);
    b->start = start;
    b->span = DIVIDE(100, to * 60) - start;
    return b;
}

// 0801C394. Withdrawn above the screen, stopped in y = 8.
void tick_side_bar(SideBar *b) {
    b->y += b->speed;
    if (b->y < -8) {
        REMOVE_ACTOR(ACTORS, b);
    } else if (b->y > 8) {
        b->y = 8;
        b->speed = 0;
    }
}

// 0801C3C4. Two sprites; pixels are redone when the length changes.
int draw_side_bar(SideBar *b, uint32_t **oam) {
    unsigned y = (uint8_t)b->y;
    uint32_t *o = put_front(*oam, 0x40a06000 | y, b->sprite.tile);
    *oam = put_front(o, 0x40c06000 | y, b->sprite.tile + 8);
    int length = b->start;
    if (b->actor) {
        const int32_t *life = (const int32_t *)&b->actor->controller; // +384 plug, +392 PV
        length += DIVIDE(((const int32_t *)life[0])[1], b->span * life[2]);
    }
    if (b->shown == length)
        return 0;
    b->shown = length;
    uint8_t pixels[512] __attribute__((aligned(4)));
    copy_words(0x086c4e7c, (uintptr_t)pixels, 128);
    const int32_t(*at)[4] = (const int32_t(*)[4])0x0802db60 + length;
    for (; length < 60; length++, at++) {
        pixels[(*at)[0]] = 1;
        pixels[(*at)[1]] = 1;
        pixels[(*at)[2]] = 1;
        pixels[(*at)[3]] = 1;
    }
    copy_tiles(&b->sprite, (uintptr_t)pixels, 128);
    return 0;
}

// 0801C490. 9 : re-design. 10 : move. 15 : actor disappears. 16 : go back.
int side_bar_message(SideBar *b, int kind, const Actor *actor) {
    switch (kind) {
    case 9:
        b->shown = 255;
        break;
    case 10:
        CALL(Void1, method(b, 8))(b);
        break;
    case 15:
        if (b->actor == actor)
            b->actor = 0;
        break;
    case 16:
        b->speed = -1;
        return 1;
    }
    return 0;
}

// 0801C4D2 and 0801D91E
int answer_from_4(const void *object, int question) {
    (void)object;
    return question >= 4 ? 2 : 0;
}

// Fixed point of 8 pixels on the screen.
typedef struct {
    Sprite sprite;
    uint32_t attributes; // +16
    uintptr_t pixels;    // +20
} Dot;
_Static_assert(sizeof(Dot) == 24, "Dot");

// 0801C500
Dot *create_dot(Dot *d, const Point *corner, uintptr_t pixels) {
    if (!d) {
        d = allocate(24);
        if (!d)
            return 0;
    }
    reserve_sprite(&d->sprite, 64);
    d->sprite.methods = 0x080244f0;
    d->attributes = (uint32_t)corner->x << 16 | corner->y | 0x2000;
    d->sprite.bottom = corner->y;
    d->sprite.flags = 40;
    d->pixels = pixels;
    copy_tiles(&d->sprite, pixels, 16);
    return d;
}

// 0801C56A
int draw_dot(const Dot *d, uint32_t **oam) {
    return put_second_plane(oam, d->attributes, d->sprite.tile);
}

// 0801C596. Message 9: reload pixels.
int dot_message(const Dot *d, int kind) {
    if (kind == 9)
        copy_tiles(&d->sprite, d->pixels, 16);
    return 0;
}

// A marker that places the centre of the view in a rectangle of the screen, turned with the map.
typedef struct {
    Sprite sprite;
    Point corner;             // +16
    int32_t scale_x, scale_y; // +24: pixels d-screen per card pixel, 22 bits
} Spot;
_Static_assert(sizeof(Spot) == 32, "Spot");

// 0801C5D0
Spot *create_spot(Spot *s, const Rect *area) {
    if (!s) {
        s = allocate(32);
        if (!s)
            return 0;
    }
    reserve_sprite(&s->sprite, 64);
    s->sprite.methods = 0x080260c8;
    s->corner.x = area->left - 8;
    s->corner.y = area->top - 8;
    const int32_t *size = (const int32_t *)(WORLD + 84);
    s->scale_x = DIVIDE(size[0], (area->right - area->left) << 22);
    s->scale_y = DIVIDE(size[1], (area->bottom - area->top) << 22);
    s->sprite.bottom = 0;
    s->sprite.flags = 41;
    copy_tiles(&s->sprite, 0x0802df2c, 16);
    return s;
}

// 0801C65C. A sprite and its matrix.
int draw_spot(const Spot *s, DrawList *list) {
    const int32_t *world = (const int32_t *)WORLD;
    uint32_t *o = list->oam;
    uint16_t *m = list->affine;
    uint32_t index = list->index;
    list->oam = o + 2;
    list->affine = m + 16;
    list->index = index + 1;
    int32_t x = ((world[1] >> 10) * s->scale_x >> 22) + s->corner.x;
    int32_t y = ((world[2] >> 10) * s->scale_y >> 22) + s->corner.y;
    put_kept(o, 0x2300 | ((uint32_t)x << 23 >> 7) | (uint8_t)y | index << 27 >> 2, s->sprite.tile);
    m[3] = world[14] >> 2;
    m[11] = world[15] >> 2;
    m[7] = world[16] >> 2;
    m[15] = world[17] >> 2;
    return 0;
}

// 0801C6EE. Message 9: Reload pixels.
int spot_message(const Spot *s, int kind) {
    if (kind == 9)
        copy_tiles(&s->sprite, 0x0802df2c, 16);
    return 0;
}

// 0801C72C. Fixed mark, placed during flight.
Sprite *create_centre_mark(Sprite *s) {
    if (!s) {
        s = allocate(16);
        if (!s)
            return 0;
    }
    reserve_sprite(s, 64);
    s->methods = 0x08025584;
    s->flags = 39;
    s->bottom = 0;
    copy_tiles(s, 0x0802df70, 16);
    return s;
}

// 0801C782
int draw_centre_mark(const Sprite *s, uint32_t **oam) {
    return put_second_plane(oam, 0x0077208b, s->tile);
}

// Active character's gauges: PV, Ki, experience, portrait and counter.
typedef struct {
    Sprite sprite;
    uint8_t hp, ki, progress;    // +16: lengths displayed
    uint8_t level, flash, count; // +19
    uint8_t pad22[2];
    const Stats *member; // +24
    uintptr_t picture;   // +28
    int32_t speed, y;    // +32
} Status;
_Static_assert(sizeof(Status) == 40, "Status");

typedef struct {
    uintptr_t picture, other, test, unknown;
} StatusForm;

static Stats *active_member(void) { return &ACTIVE_PARTY->roster[ACTIVE_PARTY->active]; }

// Forget what's displayed: everything will be redesigned.
static void forget_status(Status *s) {
    s->hp = 255;
    s->flash = 0;
    s->member = 0;
}

static void move_status(Status *s) {
    s->y += s->speed;
    if (s->y < -16) {
        REMOVE_ACTOR(ACTORS, s);
    } else if (s->y > 8) {
        s->y = 8;
        s->speed = 0;
    }
}

// 0801D538
Status *create_status(Status *s) {
    if (!s) {
        s = allocate(40);
        if (!s)
            return 0;
    }
    reserve_sprite(&s->sprite, 1280);
    s->sprite.methods = 0x08024518;
    s->sprite.flags = 4;
    s->sprite.bottom = 0;
    s->y = 8;
    s->speed = 0;
    forget_status(s);
    return s;
}

// 0801D5AC. The 0x200 key is switched to the following technique (08008B04).
void tick_status(Status *s) {
    if (KEYS[10] & 0x200 && CALL(int (*)(Stats *), 0x08008b05)(active_member()))
        CALL(void (*)(uintptr_t, uintptr_t, int, int), PLAY_SOUND)
        (SOUND + 0x5c4, 0x084b8910, 64, 0);
    move_status(s);
}

// Points of a gauge from the first empty step, three by step.
static inline void clear_marks(uint8_t *pixels, uintptr_t table, int from, int to) {
    const int32_t(*at)[4] = (const int32_t(*)[4])table + from;
    for (; from < to; from++, at++) {
        pixels[(*at)[0]] = 1;
        pixels[(*at)[1]] = 1;
        pixels[(*at)[2]] = 1;
    }
}

// 0801D612. Three sprites; pixels are redone when a value changes.
int draw_status(Status *s, uint32_t **oam) {
    unsigned y = (uint8_t)s->y, tile = s->sprite.tile;
    uint32_t *o = put_kept(*oam, 0x80086000 | y, tile);
    o = put_kept(o, 0x40282000 | y, tile + 16);
    *oam = put_kept(o, 0x80386000 | y, tile + 24);

    const Stats *member = active_member();
    unsigned hp = (uint8_t)DIVIDE(member->hp.maximum, member->hp.current * 48);
    unsigned ki = (uint8_t)DIVIDE(member->ki.maximum, member->ki.current * 49);
    int level = CALL(int (*)(const Stats *), 0x08008a95)(member);
    unsigned progress = 69;
    if (level != 50) {
        int gained = CALL(int (*)(const Stats *, int), 0x08008adb)(member, level) * 69;
        int next = CALL(int (*)(int), 0x08008aeb)(level + 1);
        progress = (uint8_t)DIVIDE(next - CALL(int (*)(int), 0x08008aeb)(level), gained);
    }
    if (s->member == member && s->level != level)
        s->flash = 36;
    s->level = level;
    s->member = member;
    if (s->flash)
        s->flash--;

    const StatusForm *form = (const StatusForm *)0x0802a76c + member->other[member->selected];
    uintptr_t picture =
        CALL(int (*)(const Stats *), form->test)(member) ? form->picture : form->other;
    int count = (int32_t)ACTIVE_PARTY->countdown >> 8;
    if (!(member->flags & 32) || count > 4)
        count = 4;
    if ((s->flash & 3) != 3 && s->hp == hp && s->ki == ki && s->progress == progress &&
        s->picture == picture && s->count == count)
        return 0;
    s->hp = hp;
    s->ki = ki;
    s->progress = progress;
    s->picture = picture;
    s->count = count;

    uint8_t pixels[1280] __attribute__((aligned(4)));
    copy_words(0x086c507c, (uintptr_t)pixels, 192);
    copy_words(picture, (uintptr_t)pixels + 768, 128);
    clear_marks(pixels, 0x0802dfe8, hp, 48);
    clear_marks(pixels, 0x0802e2e8, ki, 49);
    for (int n = ((const int32_t *)0x0802e870)[count]; n > 0; n--)
        pixels[((const int32_t *)0x0802e820)[n - 1]] = 1;
    unsigned colour = s->flash ? ((const uint8_t *)0x0802e884)[s->flash >> 2] : 1;
    const int32_t(*at)[2] = (const int32_t(*)[2])0x0802e5f8 + progress;
    for (; progress < 69; progress++, at++) {
        pixels[(*at)[0]] = colour;
        pixels[(*at)[1]] = colour;
    }
    copy_tiles(&s->sprite, (uintptr_t)pixels, 320);
    return 0;
}

// 0801D8CC. 9: Redesign. 10: Move forward. 18: Go back.
int status_message(Status *s, int kind) {
    if (kind == 9)
        forget_status(s);
    if (kind == 10)
        move_status(s);
    if (kind != 18)
        return 0;
    s->speed = -1;
    return 1;
}

// 0801D92A
void restore_status(Status *s) {
    CALL(Void1, HIDE_SPRITE)(s);
    forget_status(s);
}

// Title in large letters in the middle of the screen, which opens and then disappears.
typedef struct {
    Sprite sprite;
    uint8_t timer, pad17[3]; // +16: images remaining
    int32_t text;            // +20
} Banner;
_Static_assert(sizeof(Banner) == 24, "Banner");

// 0801D944. Background and text, cut into eight pieces of 32 × 16.
void render_banner(const Banner *b) {
    Canvas canvas;
    CALL(void (*)(Canvas *, int, int), 0x0802130d)(&canvas, 240, 16);
    CALL(void (*)(uintptr_t, uint32_t), UNPACK)(0x086935f0, canvas.pixels);
    prepare_canvas(&canvas, 120, 11);
    write_text(&canvas, b->text);
    Rect part = {0, 0, 32, 16};
    for (int i = 0; i < 8; i++) {
        if (i == 7)
            part.right = 240;
        CALL(void (*)(Canvas *, uint32_t, const Rect *), 0x08023b7d)
        (&canvas, b->sprite.tile * 32 + 0x06010000 + i * 512, &part);
        part.left += 32;
        part.right += 32;
    }
    CALL(void (*)(Canvas *, int), 0x0802135b)(&canvas, 0);
}

// 0801D9F4
Banner *create_banner(Banner *b, int text) {
    if (!b) {
        b = allocate(24);
        if (!b)
            return 0;
    }
    reserve_sprite(&b->sprite, 3840);
    b->sprite.methods = 0x080251ec;
    b->text = text;
    b->sprite.flags = 2;
    b->sprite.bottom = 0;
    b->timer = 240;
    render_banner(b);
    return b;
}

// Text of 128 × 8, shown as long as its meter is not zero.
typedef struct {
    Sprite sprite;
    uint8_t timer, pad17[3]; // +16
    int32_t text;            // +20
    Canvas canvas;           // +24
} Caption;
_Static_assert(sizeof(Caption) == 80, "Caption");

// 0801DB74
Caption *create_caption(Caption *c) {
    if (!c) {
        c = allocate(80);
        if (!c)
            return 0;
    }
    reserve_sprite(&c->sprite, 1024);
    c->sprite.methods = 0x08026120;
    CALL(void (*)(Canvas *, int, int), 0x0802130d)(&c->canvas, 128, 8);
    c->timer = 0;
    c->text = 0;
    c->sprite.bottom = 0;
    c->sprite.flags = 3;
    prepare_canvas(&c->canvas, 64, 7);
    return c;
}

// 0801DB14. Remove the title; in flight, the small text takes its place.
// An allowance refused adds the null address to the list, like the ROM.
void close_banner(Banner *b) {
    REMOVE_ACTOR(ACTORS, b);
    if (flying_map())
        ADD_ACTOR(ACTORS, (uintptr_t)create_caption(0));
}

// 0801DA3E. One less image; at zero, the title withdraws.
int banner_visible(Banner *b) {
    if (--b->timer)
        return 1;
    close_banner(b);
    return 0;
}

// 0801DA76. Eight sprites and their matrix, stretched during the last sixteen images.
int draw_banner(const Banner *b, DrawList *list) {
    uint32_t *o = list->oam;
    uint16_t *m = list->affine;
    list->affine = m + 16;
    uint32_t group = list->index++ << 27 >> 2;
    unsigned tile = b->sprite.tile;
    for (uint32_t x = 0; x < 7u << 21; x += 1 << 21, tile += 16)
        o = put_kept(o, (0x80006180 + x) | group, tile);
    list->oam = put_kept(o, 0x40e02180 | group, tile);
    m[3] = 256;
    m[7] = 0;
    m[11] = 0;
    m[15] =
        b->timer > 16 ? 256 : CALL(unsigned (*)(unsigned, unsigned), 0x080224b9)(b->timer, 4096);
    return 0;
}

// 0801DB08
int answer_from_2(const void *object, int question) {
    (void)object;
    return question >= 2 ? 2 : 0;
}

// 0801DB3A. Message 9: Redesign.
int banner_message(const Banner *b, int kind) {
    if (kind == 9)
        render_banner(b);
    return 0;
}

// 0801DC22
void tick_caption(Caption *c) {
    if (c->timer)
        c->timer--;
}

// 0801DC2E
int caption_visible(const Caption *c) { return c->timer != 0; }

// 0801DC3C. Four sprites of 32 × 8.
int draw_caption(const Caption *c, uint32_t **oam) {
    uint32_t *o = *oam;
    unsigned tile = c->sprite.tile;
    o = put_front(o, 0x40386090, tile);
    o = put_front(o, 0x40586090, tile + 8);
    o = put_front(o, 0x40786090, tile + 16);
    *oam = put_front(o, 0x40986090, tile + 24);
    return 0;
}

// 0801DCB2. Message 22: Show this text during two images.
int caption_message(Caption *c, int kind, int text) {
    if (kind != 22)
        return 0;
    c->timer = 2;
    if (c->text != text) {
        c->text = text;
        CALL(void (*)(uint32_t, int, uint32_t), 0x080223c9)(c->canvas.pixels, 0, c->canvas.size);
        write_text(&c->canvas, (uint16_t)c->text);
        CALL(void (*)(Canvas *, uint32_t), 0x08023b65)
        (&c->canvas, c->sprite.tile * 32 + 0x06010000);
    }
    return 1;
}

// 0801E9C8. Note the middle of the bottom of a rectangle in 0300104C, then remove the object
// that wears it.
typedef struct {
    uintptr_t methods;
    uint32_t unknown;
    uint8_t *owner; // +8: rectangle in +16
} OwnerLink;

uintptr_t drop_and_remove(const OwnerLink *link) {
    const Rect *box = (const Rect *)(link->owner + 16);
    Point foot = {(box->left + box->right) >> 1, box->bottom};
    *(Point *)0x0300104c = foot;
    return CALL(uintptr_t(*)(void *), 0x0801bab7)(link->owner);
}

// Card action area, created from a descriptor (rectangle in +8).
typedef struct {
    uintptr_t methods;
    int16_t left, top, right, bottom;
    uintptr_t source; // +12: rendered by the +4 function of the descriptor
} Zone;
_Static_assert(sizeof(Zone) == 16, "Zone");

typedef struct {
    uintptr_t create, source;
    int16_t left, top, right, bottom;
    uintptr_t data; // +16 : by type of zone
} ZoneEntry;

static void *new_zone(const ZoneEntry *entry, unsigned bytes, uintptr_t methods) {
    Zone *z = allocate(bytes);
    if (!z)
        return 0;
    CALL(void (*)(Zone *, const ZoneEntry *), 0x08005f75)(z, entry);
    z->methods = methods;
    return z;
}

// Crossing to another map: direction requested, then map and place of arrival.
typedef struct {
    uintptr_t create, source;
    int16_t left, top, right, bottom;
    uint8_t direction;      // +16: bits 4 to 7, direction of arrival + 1
    uint8_t map[2], option; // +17
    Point16 place;          // +20
} PassageEntry;

typedef struct {
    Zone zone;
    uint8_t direction, key;    // +16: direction and keys that open
    const PassageEntry *entry; // +20
} Passage;
_Static_assert(sizeof(Passage) == 24, "Passage");

// Melted scene: intensity and not.
static int run_fade(uintptr_t methods, int level, int step) {
    uintptr_t *scene = allocate(12);
    if (scene) {
        scene[0] = methods;
        scene[1] = level;
        scene[2] = step;
    }
    return RUN_SCENE(scene);
}

// Runs a scene created by the ROM; the null argument makes it allocate its object.
static int run_new(uintptr_t create, void *argument) {
    return RUN_SCENE(CALL(void *(*)(void *, void *), create)(0, argument));
}

static int key_held(const Passage *p) { return KEYS[9] & p->key; }

// Turns the actor, closes the screen and loads the finish; makes the new actor.
static Actor *enter_map(const Passage *p, Actor *actor, const Point16 *place) {
    const PassageEntry *e = p->entry;
    actor->direction = p->direction;
    run_new(0x0800a0e9, actor);
    return CALL(Actor * (*)(void *, int, int, const Point16 *, int, int),
                0x08004611)(STAGE, e->map[0], e->map[1], place, e->option, 1);
}

// 0801EA24. The actor keeps his shift from the corner of the area.
int use_passage(const Passage *p, Actor *actor) {
    if (!key_held(p))
        return 0;
    const PassageEntry *e = p->entry;
    Point at;
    CALL(void (*)(Point *, const Actor *), 0x0801517f)(&at, actor);
    Point16 place = {e->place.x - e->left + at.x, e->place.y - e->top + at.y};
    Actor *arrived = enter_map(p, actor, &place);
    arrived->direction = e->direction;
    run_new(0x0800a127, arrived);
    return 1;
}

static Passage *new_passage(const PassageEntry *entry, uintptr_t methods, unsigned direction) {
    Passage *p = new_zone((const ZoneEntry *)entry, 24, methods);
    if (!p)
        return 0;
    p->entry = entry;
    p->direction = direction;
    p->key = ((const uint8_t *)0x0802e928)[direction];
    return p;
}

// 0801EAAA
Passage *create_passage(const PassageEntry *entry) {
    return new_passage(entry, 0x080242c4, entry->direction);
}

// 0801EE5C. Arrival at a fixed point; in flight, a simple melt replaces the stage entry.
int use_exit(const Passage *p, Actor *actor) {
    if (!key_held(p))
        return 0;
    const PassageEntry *e = p->entry;
    Actor *arrived = enter_map(p, actor, &e->place);
    if (flying_map()) {
        run_fade(0x08023e40, 0, 4);
    } else {
        unsigned after = e->direction >> 4;
        arrived->direction = after ? after - 1 : e->direction;
        run_new(0x0800a127, arrived);
    }
    return 1;
}

// 0801EEE2. Same key table as create_passage (copy in 0802E964).
Passage *create_exit(const PassageEntry *entry) {
    return new_passage(entry, 0x080245a0, entry->direction & 15);
}

// Zone that evaluates a script expression, with four words to it.
typedef struct {
    Zone zone;
    uintptr_t code;     // +16
    int32_t context[4]; // +20
} ExpressionZone;
_Static_assert(sizeof(ExpressionZone) == 36, "ExpressionZone");

// 0801EB16
int use_expression_zone(ExpressionZone *z) {
    int32_t frame[23], *stack = frame + 1; // first word unused, as in the ROM
    stack[0] = 0;
    stack[17] = 0;
    CALL(void (*)(int32_t *, uintptr_t, int32_t *), 0x08008309)(stack, z->code, z->context);
    return 1;
}

// 0801EB32
ExpressionZone *create_expression_zone(const ZoneEntry *entry) {
    ExpressionZone *z = new_zone(entry, 36, 0x0802404c);
    if (!z)
        return 0;
    z->code = entry->data;
    for (int i = 0; i < 4; i++)
        z->context[i] = 0;
    return z;
}

// Area that initiates dialogue.
typedef struct {
    Zone zone;
    uint16_t result, pad18; // +16
    uintptr_t script;       // +20
} ScriptZone;
_Static_assert(sizeof(ScriptZone) == 24, "ScriptZone");

// Dialog modal ; save plays the backup sound once the script is prepared.
static void run_dialogue(uintptr_t commands, uint16_t *result, uintptr_t place, void *extra,
                         int save) {
    uint32_t script[7];
    CALL(void (*)(void *, uintptr_t, void *, uintptr_t, void *), 0x080086bd)
    (script, commands, result, place, extra);
    if (save)
        CALL(void (*)(uintptr_t, uintptr_t, int, int), PLAY_SOUND)
        (SOUND + 0x5c4, 0x084b86c4, 64, 0);
    uintptr_t *scene = allocate(8);
    if (scene) {
        scene[0] = 0x08024314;
        scene[1] = (uintptr_t)script;
    }
    RUN_SCENE(scene);
    CALL(void (*)(void *, int), 0x0800870b)(script, 0);
}

// 0801EB98
int use_script_zone(ScriptZone *z, Actor *actor) {
    run_dialogue(z->script, &z->result, 0x0802e92c, actor->reset, 0);
    return 1;
}

// 0801EBD8
ScriptZone *create_script_zone(const ZoneEntry *entry) {
    ScriptZone *z = new_zone(entry, 24, 0x080242d0);
    if (!z)
        return 0;
    z->script = entry->data;
    z->result = 0;
    return z;
}

// 0801EC38. Backup point: with several characters, a menu proposes to save (1) or open the screen
// 0800D89C (2).
int use_save_zone(const Zone *z, const Actor *actor) {
    (void)z;
    int choice = 1;
    if (CALL(int (*)(Party *), 0x08008da5)(ACTIVE_PARTY) > 1) {
        CALL(void (*)(void *, int), 0x0801e81f)(ACTORS, 0x1680);
        choice = run_new(0x08009fcd, 0);
        CALL(Void1, 0x0801e93f)(ACTORS);
    }
    if (choice == 1) {
        Point at;
        uint16_t result = 0;
        CALL(void (*)(Point *, const Actor *), 0x0801517f)(&at, actor);
        CALL(void (*)(Party *, const Point *), 0x08008fd5)(ACTIVE_PARTY, &at);
        run_dialogue(0x086eb2c0, &result, 0x0802e944, 0, 1);
    } else if (choice == 2) {
        run_fade(0x08024acc, 256, 16);
        run_new(0x0800d89d, 0);
        CALL(void (*)(uintptr_t, int), 0x08004d0b)(WORLD, 1);
        run_fade(0x080247f0, 0, 16);
    }
    return 1;
}

// 0801ED12
Zone *create_save_zone(const ZoneEntry *entry) { return new_zone(entry, 16, 0x08024058); }

// 0801ED7C. Sound, melted, screen 0800F56C, then back to the map.
int use_scene_zone(void) {
    CALL(void (*)(uintptr_t, uintptr_t, int, int), PLAY_SOUND)(SOUND + 0x5c4, 0x084b8874, 64, 0);
    run_fade(0x08023f68, 256, 16);
    CALL(Void1, 0x0801e75b)(ACTORS);
    run_new(0x0800f56d, 0);
    CALL(void (*)(uintptr_t, int), 0x08004d0b)(WORLD, 1);
    CALL(Void1, 0x0801e7b5)(ACTORS);
    run_fade(0x08023e40, 0, 16);
    return 1;
}

// 0801EDEA
Zone *create_scene_zone(const ZoneEntry *entry) { return new_zone(entry, 16, 0x0802562c); }

typedef struct {
    Zone zone;
    uintptr_t text; // +16
} SignalZone;

// 0801EF20. Diffuses message 22: the text of the place (see caption_message).
int use_signal_zone(const SignalZone *z) {
    CALL(void (*)(void *, int, uintptr_t), 0x0801e5b7)(ACTORS, 22, z->text);
    return 0;
}

// 0801EF32
SignalZone *create_signal_zone(const ZoneEntry *entry) {
    SignalZone *z = new_zone(entry, 20, 0x08024ff8);
    if (z)
        z->text = entry->data;
    return z;
}

// List of map areas (030021BC).
typedef struct {
    int32_t count;
    Zone *zones[32];
    int32_t unknown132, changes, unknown140;
} ZoneList;
_Static_assert(sizeof(ZoneList) == 144, "ZoneList");

static void destroy_zone(Zone *z) {
    if (z)
        CALL(void (*)(Zone *, int), method(z, 0))(z, 1);
}

// 0801EF60
void clear_zones(ZoneList *list) {
    for (int i = list->count - 1; i >= 0; i--)
        destroy_zone(list->zones[i]);
    list->count = 0;
    list->unknown132 = 1;
    list->unknown140 = 0;
    list->changes++;
}

// 0801EF9A
void add_zones(ZoneList *list, int count, const ZoneEntry *const *entries) {
    for (int i = 0; i < count; i++) {
        Zone *z = CALL(Zone * (*)(const ZoneEntry *), entries[i]->create)(entries[i]);
        list->zones[list->count++] = z;
    }
}

// 0801EFC6. Absence: The ROM still shifts the entire list of a word.
void remove_zone(ZoneList *list, Zone *z) {
    int count = list->count, at = -1;
    for (int i = 0; i < count; i++) {
        if (list->zones[i] == z) {
            at = i;
            break;
        }
    }
    list->count = --count;
    if (count != at) {
        uintptr_t gap = (uintptr_t)list + 4 + at * 4;
        copy_words(gap + 4, gap, count - at);
    }
    destroy_zone(z);
}
