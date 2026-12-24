// Drawing of buttons and menu controllers (0800ECD0 to 0800EF1D), then small functions from
// 08013AA4 to 08017AAB. These have no known callers: copies left offline?
#include "actor_types.h"
#pragma GCC optimize("no-ipa-ra")

#define UNPACK_RAW CALL(void (*)(void *, uintptr_t), 0x08023b59)
#define SETTINGS ((void *)0x03001210)
#define KNOB_IMAGES ((const uintptr_t *)0x086a40e0) // one header, then one image per state
#define SLIDER_IMAGES ((const uintptr_t *)0x086a42b4)
#define OBJECT_KINDS 0x08696bc8 // 56 bytes per object

// 56 bytes drawing area.
typedef struct {
    uint32_t unknown0[6];
    int32_t width24, height28; // +24: same values as +44
    uint32_t unknown32;
    uint8_t *pixels; // +36
    uint32_t unknown40;
    int32_t width, height; // +44
    uint32_t size;         // +52
} Canvas;
_Static_assert(sizeof(Canvas) == 56, "Canvas");

typedef struct {
    const uintptr_t *pixels; // one header, then one image per state
    int32_t width, height;
    uint32_t keys;
} ButtonImage;

typedef struct {
    uintptr_t methods;
    Canvas *canvas;                 // +4
    uint8_t state, value, pad10[2]; // +8
    uintptr_t vram;                 // +12
    const ButtonImage *image;       // +16
    void *owner;                    // +20: provides the background
} OwnedButton;
_Static_assert(sizeof(OwnedButton) == 24, "OwnedButton");

typedef struct {
    uintptr_t methods;
    Canvas *canvas, *knob; // +4, +8
    uintptr_t vram;        // +12
    int32_t option;        // +16
} Slider;

static void resize(Canvas *c, int width, int height) {
    c->width = c->width24 = width;
    c->height = c->height28 = height;
    c->size = width * height;
}

static void copy_to_tiles(const Canvas *c, uintptr_t vram) {
    CALL(void (*)(const Canvas *, uintptr_t), 0x08023b65)(c, vram);
}

// 0800ECD0. Background requested from the owner, image of the state above, then copy in
// video memory.
void draw_menu_button(OwnedButton *b) {
    uint32_t image[192];
    resize(b->canvas, b->image->width, b->image->height);
    CALL(void (*)(void *, void *, int), method(b->owner, 0))(b->owner, b->canvas->pixels, b->value);
    UNPACK_RAW(image, b->image->pixels[b->state + 1]);
    CALL(void (*)(Canvas *, const void *), 0x08023b71)(b->canvas, image);
    copy_to_tiles(b->canvas, b->vram);
}

// 0800ED2A. Fixed base of 768 bytes.
void fixed_button_background(void *button, void *to) {
    (void)button;
    CALL(void (*)(uintptr_t, void *), UNPACK)(0x086a2f00, to);
}

// Adjuster and cursor; `active` is 0 or 1 and selects images. The cursor moves 7 pixels.
static void compose_slider(Slider *s, int active) {
    int idle = 1 - active;
    resize(s->canvas, 96, 24);
    resize(s->knob, 8, 16);
    int value = CALL(int (*)(void *, int), 0x0800943b)(SETTINGS, s->option);
    UNPACK_RAW(s->knob->pixels, KNOB_IMAGES[idle + 1]);
    UNPACK_RAW(s->canvas->pixels, SLIDER_IMAGES[idle + 1]);
    int left = 16 + 7 * value;
    Rect area = {left, idle, left + 8, idle + 16};
    CALL(void (*)(Canvas *, const void *, const Rect *), 0x08021679)
    (s->canvas, s->knob->pixels, &area);
}

// 0800ED44
void draw_slider(Slider *s, int active) {
    compose_slider(s, active);
    copy_to_tiles(s->canvas, s->vram);
}

// 0800EE90. The same transparent pixels replaced by color 149.
void draw_filled_slider(Slider *s, int active) {
    compose_slider(s, active);
    CALL(void (*)(Canvas *, int), 0x080217a3)(s->canvas, 149);
    copy_to_tiles(s->canvas, s->vram);
}

// 08013AA4. Untie the sequence of a chain of effects and place it in `rest`.
void split_effects(Effect *effect, Effect **rest) {
    *rest = effect->next;
    effect->next = 0;
}

// 08013AAE. Adds an effect at the end of a chain.
void append_effect(Effect *effect, Effect **link) {
    while (*link)
        link = &(*link)->next;
    *link = effect;
}

// 080146C0
int actor_is_resting(const Actor *a) { return a->state == RESTING; }

// 08016020. Upper left corner of second image of an object, placed on the given point.
void item_corner(Point *out, int item, const Point *foot) {
    const int32_t *size = (const int32_t *)(OBJECT_KINDS + 56 * item + 24);
    *out = (Point){foot->x - (size[0] >> 1), foot->y - size[1]};
}

// 08017104
int answer_0(void) { return 0; }

// Drawn object: anchor signed from the image, position in pixels.
typedef struct {
    uint32_t unknown0[4];
    Point position; // +16
    uint32_t unknown24[2];
    Rect box; // +32
    uint32_t unknown48[3];
    const Frame *frame; // +60
} Placed;
_Static_assert(__builtin_offsetof(Placed, frame) == 60, "Placed");

// 08017A84
void frame_box(Placed *p) {
    const Frame *f = p->frame;
    int x = p->position.x - f->dx, y = p->position.y - f->dy;
    p->box = (Rect){x, y, x + f->width, y + f->height};
}
