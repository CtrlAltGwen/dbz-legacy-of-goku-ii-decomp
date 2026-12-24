// Two-button question (table methods 08024268) and drawing of the simple button.
#include "actor_types.h"
#pragma GCC optimize("no-ipa-ra", "no-tree-loop-distribute-patterns")

#define LANGUAGE (*(const uint8_t *)0x03001213)
#define TEXTS ((const char *const(*)[5])0x086c9044) // five languages per text
#define IO16(n) (*(volatile uint16_t *)(0x04000000 + (n)))
#define IO8(n) (*(volatile uint8_t *)(0x04000000 + (n)))
#define MAP 0x0600e000u

// 56 bytes drawing area, with its text.
typedef struct {
    uint8_t mode, spacing, pad2[2];   // 0 left, 1 centered
    int32_t x, y;                     // +4
    uintptr_t font;                   // +12
    Rect area;                        // +16
    uintptr_t plot;                   // +32
    uint8_t *pixels;                  // +36
    uint8_t colour, border, pad42[2]; // +40
    int32_t width, height;            // +44
    uint32_t size;                    // +52
} Canvas;
_Static_assert(sizeof(Canvas) == 56, "Canvas");

// Width, height, keys; images: one header, then one per state.
typedef struct {
    const uintptr_t *pixels;
    int32_t width, height;
    uint32_t keys;
} ButtonImage;

typedef struct {
    uintptr_t methods; // +0 : re-design
    Canvas *canvas;
    uint8_t state, value, pad10[2]; // +8
    uintptr_t vram;                 // +12
    const ButtonImage *image;       // +16
} Button;
_Static_assert(sizeof(Button) == 20, "Button");
typedef struct {
    Button button;
    void *owner;
} OwnedButton;

// The subject of the question.
typedef struct {
    uint32_t unknown0;
    uint16_t name; // +4: text number
    uint8_t unknown6[38];
    uintptr_t picture; // +44: compressed image of 32 × 32
} Subject;
_Static_assert(__builtin_offsetof(Subject, picture) == 44, "picture");

typedef struct {
    uintptr_t methods;
    uint8_t fade, phase, pad6[2];      // +4: 32 melted finished, 0 when closed; phase 2: close
    uintptr_t methods2;                // +8: button bottom
    uint8_t pressed, answer, pad14[2]; // +12
    Canvas canvas;                     // +16
    OwnedButton buttons[2];            // +72
    const Subject *subject;            // +120
} Question;
_Static_assert(sizeof(Question) == 124, "Question");

static void unpack(uintptr_t from, void *to) {
    CALL(void (*)(uintptr_t, void *), UNPACK)(from, to);
}

static void show(const Canvas *c, uintptr_t vram) {
    CALL(void (*)(const Canvas *, uintptr_t), 0x08023b65)(c, vram);
}

static void write_at(Canvas *c, int x, int text) {
    c->x = x;
    c->y = 44;
    CALL(void (*)(Canvas *, const char *), 0x0801fae7)(c, TEXTS[text][LANGUAGE]);
}

static void number_cells(int left, int top, int right, int bottom, int first) {
    Rect r = {left, top, right, bottom};
    CALL(void (*)(const Rect *, uintptr_t, int), 0x0801f9b9)(&r, MAP, first);
}

static void put_button(Question *q, int n, uintptr_t vram) {
    OwnedButton *b = &q->buttons[n];
    CALL(void (*)(OwnedButton *, Canvas *, int, int, uintptr_t, int), 0x0800ebbd)
    (b, &q->canvas, 1, n, vram, 1);
    CALL(Void1, method(b, 0))(b);
}

// 0800E918. Name and image of the object, then both buttons.
void open_question(Question *q) {
    Canvas *c = &q->canvas;
    c->font = 0x08695dd0;
    c->border = 2;
    c->colour = 1;
    c->plot = 0x08021373;
    unpack(0x086a3ff4, c->pixels);
    c->mode = 1;
    c->x = 96;
    c->y = 16;
    CALL(void (*)(Canvas *, const char *, ...), 0x0801fb89)
    (c, TEXTS[45][LANGUAGE], TEXTS[q->subject->name][LANGUAGE]);
    c->mode = 0;
    write_at(c, 73, 2);
    write_at(c, 121, 1);

    Canvas picture;
    const Rect place = {8, 8, 40, 40};
    CALL(void (*)(Canvas *, int, int), 0x0802130d)(&picture, 32, 32);
    unpack(q->subject->picture, picture.pixels);
    CALL(void (*)(Canvas *, const void *, const Rect *), 0x08021679)(c, picture.pixels, &place);
    show(c, 0x0600b0c0);

    // Box 256 in the whole map.
    *(volatile uint16_t *)0x03003910 = 256;
    DMA3[0] = 0x03003910;
    DMA3[1] = MAP;
    ((volatile uint16_t *)DMA3)[4] = 1024;
    ((volatile uint16_t *)DMA3)[5] = 0x8100;
    number_cells(6, 6, 25, 14, 0x2c3);
    number_cells(18, 9, 21, 13, 0x35b);
    put_button(q, 0, 0x0600d6c0);
    number_cells(12, 9, 15, 13, 0x367);
    put_button(q, 1, 0x0600d9c0);

    IO16(0x08) = 0x1c80;
    IO16(0x50) = 0x2c4e;
    IO8(0x52) = 16;
    IO8(0x53) = 0;
    CALL(void (*)(Canvas *, int), 0x0802135b)(&picture, 0);
}

// 0800EAA8. United base of 32 × 24 under a button.
void question_button_background(void *q, uint32_t *to) {
    (void)q;
    for (int i = 0; i < 192; i++)
        to[i] = 0x95959595;
}

// 0800EAB4, no call or pointer known: firm without response.
void dismiss_question(Question *q) {
    IO16(0) = 0xe00;
    q->phase = 2;
}

static int released(OwnedButton *b, uint8_t *pressed) {
    return CALL(int (*)(OwnedButton *, uint8_t *), 0x0800ec3b)(b, pressed);
}

static void answer(Question *q, int n) {
    q->answer = n;
    IO16(0) = 0xe00;
    q->phase = 2;
}

// 0800EAC4. Response to the release of the key; both buttons are always examined.
int tick_question(Question *q) {
    if (q->pressed) {
        if (released(&q->buttons[0], &q->pressed))
            answer(q, 1);
        if (released(&q->buttons[1], &q->pressed))
            answer(q, 2);
    } else {
        for (int i = 0; i < 2; i++)
            CALL(int (*)(OwnedButton *, uint8_t *), 0x0800ec89)(&q->buttons[i], &q->pressed);
    }
    return 0;
}

// 0800EB1C. Returns 1 or 2 according to the button, 0 without response.
int question_answer(const Question *q) {
    IO16(0x50) = 0x84f;
    return q->answer;
}

// 0800EB26
void fade_question_in(Question *q, int step) {
    IO8(0x52) = 16 - (step >> 1);
    if (step >= 16) {
        IO16(0) = 0xf00;
        q->fade = 32;
    }
}

// 0800EBA4
void fade_question_out(Question *q, int step) {
    IO8(0x52) = 24 - (step >> 1);
    if (step <= 16)
        q->fade = 0;
}

// 0800EBDE. Method 0 of table 08024064: image of the state, copied in VRAM.
void draw_plain_button(Button *b) {
    Canvas *c = b->canvas;
    int width = b->image->width, height = b->image->height;
    c->width = width;
    c->height = height;
    c->size = width * height;
    c->area.right = width;
    c->area.bottom = height;
    CALL(void (*)(void *, uintptr_t), 0x08023b59)(c->pixels, b->image->pixels[b->state + 1]);
    show(c, b->vram);
}
