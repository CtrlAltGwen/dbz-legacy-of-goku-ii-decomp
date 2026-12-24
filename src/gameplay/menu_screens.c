// Two-button screens, page screens, object lists, pick-up and box menu.
#include "actor_types.h"
#pragma GCC optimize("no-ipa-ra", "no-tree-loop-distribute-patterns")

#define KEYS ((const uint16_t *)0x0300229c) // [9] held, [10] supported
#define SOUND 0x030026bcu
#define ACTORS ((void *)0x030013b0)
#define SETTINGS ((uint8_t *)0x03001210) // [3]: language
#define LANGUAGE SETTINGS[3]
#define OWNED ((uint8_t *)0x030010ac) // [299 + n]: number of objects n
#define MUSIC ((uint8_t *)0x030026c8)
#define TEXTS ((const char *const(*)[5])0x086c9044) // five languages per text
#define INTRO ((const char *const(*)[2])0x086c857c) // two lines per page
#define SCENE_METHODS 0x08023bd0                    // common table, surrender to destruction
#define BUTTON_METHODS 0x0802603c
#define PLOT 0x08021373
#define FONT 0x08695dd0
#define VRAM 0x06000000u

#define REG16(n) (*(volatile uint16_t *)(0x04000000 + (n)))
#define REG8(n) (*(volatile uint8_t *)(0x04000000 + (n)))
#define DISPCNT REG16(0)
#define BLDCNT REG16(80)
#define BLEND_A REG8(82) // BLDALPHA, byte by byte as ROM
#define BLEND_B REG8(83)

#define PLAY(offset)                                                                               \
    CALL(void (*)(uint32_t, uint32_t, int, int), PLAY_SOUND)                                       \
    (SOUND + 0x5c4, 0x084b8658 + (offset), 64, 0)
#define ALLOCATE(bytes) CALL(void *(*)(unsigned), ALLOC)(bytes)
#define RELEASE(p) CALL(Void1, FREE)(p)
#define DECODE(from, to) CALL(void (*)(uint32_t, uint32_t), UNPACK)(from, to)
#define OPEN_SCENE CALL(Void1, 0x0801f77f)
#define RUN_SCENE CALL(int (*)(void *), 0x0801f7a5)
#define HOLD_ACTOR CALL(void (*)(uint32_t), 0x080159d7)
#define RESUME_ACTOR CALL(void (*)(uint32_t), 0x080159e9)
#define CLEAR_LAYERS CALL(Void1, 0x0800c259)

// Mixing the plans, seen from a single base address.
typedef struct {
    uint16_t control;
    uint8_t front, back; // +2
} Blend;

// 56 bytes drawing area, with its text.
typedef struct {
    uint8_t mode, line, pad2[2];      // mode: 0 left, 1 centered, 2 right; line: interline
    int32_t x, y;                     // +4
    uintptr_t font;                   // +12
    Rect area;                        // +16
    uintptr_t plot;                   // +32
    uint32_t pixels;                  // +36
    uint8_t colour, border, pad42[2]; // +40
    int32_t width, height;            // +44
    uint32_t size;                    // +52
} Canvas;
_Static_assert(sizeof(Canvas) == 56, "Canvas");

// Button: its number is compared to the button pressed from the screen.
typedef struct {
    uintptr_t methods;
    Canvas *canvas;              // +4
    uint8_t state, id, pad10[2]; // +8: 0 normal, 1 pressed, 2 turned off
    uint32_t tiles;              // +12
    const void *shape;           // +16
} Button;
_Static_assert(sizeof(Button) == 20, "Button");

// Button whose design is requested from a second object.
typedef struct {
    Button button;
    uintptr_t *painter; // +20
} OwnedButton;

// Common start of screens.
typedef struct {
    uintptr_t methods;
    uint8_t phase, step, pad6[2]; // +4: molten advance; step (2: closure)
} Screen;

static void canvas_init(Canvas *c, int width, int height) {
    CALL(void (*)(Canvas *, int, int), 0x0802130d)(c, width, height);
}

static void canvas_free(Canvas *c) { CALL(void (*)(Canvas *, int), 0x0802135b)(c, 0); }

static void clear_pixels(uint32_t pixels, uint32_t size) {
    CALL(void (*)(uint32_t, int, uint32_t), 0x080223c9)(pixels, 0, size);
}

static void draw_text(Canvas *c, const char *text) {
    CALL(void (*)(Canvas *, const char *), 0x0801fae7)(c, text);
}

static void draw_wrapped(Canvas *c, int width, const char *text) {
    CALL(void (*)(Canvas *, int, const char *), 0x0801fbb3)(c, width, text);
}

static void show(const Canvas *c, uint32_t tiles) {
    CALL(void (*)(const Canvas *, uint32_t), 0x08023b65)(c, tiles);
}

static void blit(Canvas *c, uint32_t pixels, const Rect *area) {
    CALL(void (*)(Canvas *, uint32_t, const Rect *), 0x08021679)(c, pixels, area);
}

// Colour 1 bordered with 2, with the ordinary pattern.
static void ink(Canvas *c) {
    c->border = 2;
    c->colour = 1;
    c->plot = PLOT;
}

// The barrier requires that the buffers be written before the copy, and then read them again.
static inline void start_dma(uint32_t from, uint32_t to, unsigned count, unsigned control) {
    __asm__ volatile("" : : "r"(from), "r"(to) : "memory");
    DMA3[0] = from;
    DMA3[1] = to;
    ((volatile uint16_t *)DMA3)[4] = count;
    ((volatile uint16_t *)DMA3)[5] = control;
    __asm__ volatile("" : : : "memory");
}

// First empty tile.
static void clear_tile(uint32_t to) {
    *(volatile uint32_t *)0x03003914 = 0;
    start_dma(0x03003914, to, 16, 0x8500);
}

// Fills a background card with the same box.
static void fill_map(uint32_t map, unsigned cell, unsigned count) {
    *(volatile uint16_t *)0x03003910 = cell;
    start_dma(0x03003910, map, count, 0x8100);
}

static void fill_words(uint32_t to, uint32_t bytes) {
    CALL(void (*)(uint32_t, uint32_t, uint32_t, uint32_t), 0x0801f91b)(0x040000d4, to, 0, bytes);
}

// Numbers the boxes of a rectangle of the map from a tile.
static void number_cells(int left, int top, int right, int bottom, uint32_t map, unsigned tile) {
    Rect r = {left, top, right, bottom};
    CALL(void (*)(const Rect *, uint32_t, unsigned), 0x0801f9b9)(&r, map, tile);
}

static void redraw(void *b) { CALL(Void1, method(b, 0))(b); }

static void put_button(void *b, Canvas *c, int id, int shape, uint32_t tiles, int enabled) {
    CALL(void (*)(void *, Canvas *, int, int, uint32_t, int), 0x0800ebbd)
    (b, c, id, shape, tiles, enabled);
}

static void enable_button(void *b) { CALL(Void1, 0x0800ec17)(b); }

static void disable_button(void *b) { CALL(Void1, 0x0800ec29)(b); }

// True when the button button button has just been released.
static int released(void *b, uint8_t *held) {
    return CALL(int (*)(void *, uint8_t *), 0x0800ec3b)(b, held);
}

static int pressed(void *b, uint8_t *held) {
    return CALL(int (*)(void *, uint8_t *), 0x0800ec89)(b, held);
}

typedef struct {
    uintptr_t methods;
    Actor *actor; // +4
} ActorScene;

// 0800A010.
void destroy_actor_scene(ActorScene *s, int release) {
    s->methods = 0x08024afc;
    CALL(void (*)(void *, void *), 0x0801e0db)(ACTORS, s->actor);
    s->methods = SCENE_METHODS;
    if (release)
        RELEASE(s);
}

// 0800A034. 3: cancel (B); 2 or 1: validate (A or START), depending on the actor's
// form; otherwise 0.
int actor_scene_keys(ActorScene *s) {
    CALL(Void1, method(s->actor, 8))(s->actor);
    unsigned keys = KEYS[10];
    if (keys & 2) {
        PLAY(588);
        return 3;
    }
    if (!(keys & 9))
        return 0;
    if (!s->actor->sheet)
        return 1;
    PLAY(576);
    return 2;
}

// 0800A0AC, without known call. Retains an actor as long as the object exists.
uint32_t *create_actor_hold(uint32_t *h, uint32_t actor) {
    if (!h) {
        h = ALLOCATE(4);
        if (!h)
            return 0;
    }
    *h = actor;
    HOLD_ACTOR(actor);
    return h;
}

// 0800A0D0, no known call.
void destroy_actor_hold(uint32_t *h, int release) {
    RESUME_ACTOR(*h);
    if (release)
        RELEASE(h);
}

typedef struct {
    uintptr_t methods;
    int32_t level, step; // +4
    uint32_t actor;      // +12
} HoldScene;

static HoldScene *create_hold(HoldScene *s, uint32_t actor, int level, uintptr_t methods) {
    if (!s) {
        s = ALLOCATE(16);
        if (!s)
            return 0;
    }
    s->level = level;
    s->step = 8;
    s->actor = actor;
    HOLD_ACTOR(actor);
    s->methods = methods;
    return s;
}

// 0800A0E8.
HoldScene *create_hold_from_full(HoldScene *s, uint32_t actor) {
    return create_hold(s, actor, 256, 0x08025414);
}

// 0800A126.
HoldScene *create_hold_from_zero(HoldScene *s, uint32_t actor) {
    return create_hold(s, actor, 0, 0x08025214);
}

// 0800A11E and 0800A15A.
int hold_scene_tick(HoldScene *s) { return CALL(int (*)(void *), 0x08009ec5)(s); }

typedef struct {
    Screen screen;
    int32_t clock;                 // +8 : 0 to 127 fixed page, 128 to 160 melted
    int32_t skipped;               // +12
    int32_t once;                  // +16: close after the last page
    int32_t page;                  // +20
    const char *const (*texts)[2]; // +24
    Canvas canvas;                 // +28
} IntroScreen;
_Static_assert(sizeof(IntroScreen) == 84, "IntroScreen");

// 0800A174.
IntroScreen *create_intro(IntroScreen *s, int once) {
    if (!s) {
        s = ALLOCATE(84);
        if (!s)
            return 0;
    }
    s->screen.phase = 0;
    s->screen.step = 0;
    s->screen.methods = 0x08023c40;
    canvas_init(&s->canvas, 240, 64);
    s->page = 0;
    s->clock = 0;
    s->skipped = 0;
    s->once = once;
    ink(&s->canvas);
    s->canvas.mode = 1;
    return s;
}

// 0800A1C4.
void destroy_intro(IntroScreen *s, int release) {
    s->screen.methods = 0x08023c40;
    canvas_free(&s->canvas);
    s->screen.methods = SCENE_METHODS;
    if (release)
        RELEASE(s);
}

static void draw_intro(IntroScreen *s, const char *text, uintptr_t font, int y, int line,
                       uint32_t tiles) {
    clear_pixels(s->canvas.pixels, s->canvas.size);
    s->canvas.font = font;
    s->canvas.x = 120;
    s->canvas.y = y;
    s->canvas.line = line;
    if (text)
        draw_text(&s->canvas, text);
    show(&s->canvas, tiles);
}

// 0800A1E8.
void draw_intro_small(IntroScreen *s, const char *text) {
    draw_intro(s, text, FONT, 16, 8, VRAM + 0x7c40);
}

// 0800A220.
void draw_intro_large(IntroScreen *s, const char *text) {
    draw_intro(s, text, 0x08693614, 24, 16, VRAM + 0x4040);
}

static void draw_intro_page(IntroScreen *s) {
    draw_intro_large(s, (*s->texts)[0]);
    draw_intro_small(s, (*s->texts)[1]);
}

// 0800A258.
void open_intro(IntroScreen *s) {
    clear_tile(VRAM + 0x4000);
    fill_map(VRAM + 0xe800, 256, 2048);
    fill_words(VRAM + 0x4040, 0x7800);
    number_cells(0, 6, 30, 14, VRAM + 0xf000, 257);
    number_cells(0, 10, 30, 18, VRAM + 0xe800, 497);
    REG16(10) = 0x1d83;
    REG16(12) = 0x1e83;
    DISPCNT = 0xe00;
    s->texts = INTRO;
    draw_intro_page(s);
}

// 0800A2FC.
void close_intro(IntroScreen *s) { (void)s; }

// 0800A2FE.
int tick_intro(IntroScreen *s) {
    if (!s->once && KEYS[10] & 3) {
        s->skipped = 1;
        PLAY(588);
    }
    int clock = ++s->clock;
    if (clock < 128) {
        if (s->skipped) {
            s->screen.step = 2;
            BLDCNT = 0x846;
        }
        if (KEYS[9] & 0x80)
            s->clock = 127;
    } else if (clock == 128) {
        const char *const(*old)[2] = s->texts++;
        int count = CALL(int (*)(void), 0x0801f3a9)();
        if (++s->page == count) {
            if (s->once) {
                s->screen.step = 2;
                BLDCNT = 0x2c4f;
                BLEND_A = 16;
                BLEND_B = 0;
                return 0;
            }
            s->texts = INTRO;
            s->page = 0;
        }
        // The headline remains displayed if it does not change.
        BLDCNT = (*s->texts)[0] == (*old)[0] ? 0xc42 : 0x846;
    } else if (clock <= 144) {
        BLEND_A = 144 - clock;
        BLEND_B = clock + 128;
        if (clock == 144)
            draw_intro_page(s);
    } else if (clock <= 160) {
        BLEND_A = clock + 112;
        BLEND_B = 160 - clock;
        if (clock == 160)
            s->clock = 0;
    }
    return 0;
}

// 0800A458.
int intro_result(IntroScreen *s) {
    (void)s;
    return 1;
}

// 0800A45C. Same screen, open from a black screen.
void open_intro_dark(IntroScreen *s) {
    for (int n = 16; n < 32; n += 2)
        REG16(n) = 0;
    fill_words(VRAM, 0x18000);
    BLDCNT = 0x2c4f;
    BLEND_A = 0;
    BLEND_B = 0;
    CLEAR_LAYERS(s);
    open_intro(s);
}

// 0800A49E, 0800A4A6 and 0800BB94.
void fade_half(void *s, int time) {
    (void)s;
    int level = time >> 1;
    Blend *blend = (Blend *)0x04000050;
    __asm__("" : "+r"(blend));
    blend->front = level;
}

typedef struct {
    Screen screen;
    uintptr_t painter;              // +8
    uint8_t held, answer, pad14[2]; // +12: button pressed; 1 or 2
    Canvas canvas;                  // +16
    OwnedButton first, second;      // +72, +96
} AskScreen;
_Static_assert(sizeof(AskScreen) == 120, "AskScreen");

// 0800A4C0.
AskScreen *create_ask(AskScreen *s) {
    if (!s) {
        s = ALLOCATE(120);
        if (!s)
            return 0;
    }
    s->screen.phase = 0;
    s->screen.step = 0;
    s->screen.methods = 0x08024740;
    s->painter = 0x08024740 + 52;
    canvas_init(&s->canvas, 152, 64);
    s->first.button.methods = BUTTON_METHODS;
    s->second.button.methods = BUTTON_METHODS;
    s->held = 0;
    s->first.painter = &s->painter;
    s->second.painter = &s->painter;
    return s;
}

static void write_at(Canvas *c, int mode, int x, int y, const char *text) {
    c->mode = mode;
    c->x = x;
    c->y = y;
    draw_text(c, text);
}

// 0800A50A.
void open_ask(AskScreen *s) {
    Canvas *c = &s->canvas;
    c->font = FONT;
    ink(c);
    DECODE(0x086a3ff4, c->pixels);
    write_at(c, 1, 72, 16, TEXTS[8][LANGUAGE]);
    write_at(c, 0, 57, 44, TEXTS[2][LANGUAGE]);
    write_at(c, 0, 105, 44, TEXTS[1][LANGUAGE]);
    show(c, VRAM + 0x8040);
    fill_map(VRAM + 0xe000, 260, 1024);
    number_cells(6, 6, 25, 14, VRAM + 0xe000, 0x201);
    number_cells(16, 9, 19, 13, VRAM + 0xe000, 0x299);
    put_button(&s->first, c, 1, 0, VRAM + 0xa640, 1);
    redraw(&s->first);
    number_cells(10, 9, 13, 13, VRAM + 0xe000, 0x2a5);
    put_button(&s->second, c, 1, 1, VRAM + 0xa940, 1);
    redraw(&s->second);
    REG16(8) = 0x1c80;
    BLDCNT = 0x3c5e;
    BLEND_A = 16;
    BLEND_B = 0;
}

// 0800A656. Fills 768 bytes with color 95.
void paint_ask(AskScreen *s, uint32_t *to) {
    (void)s;
    for (int n = 192; n; n--)
        *to++ = 0x95959595;
}

// 0800A662, no known call.
void dismiss_ask(AskScreen *s) {
    DISPCNT = 0x1e40;
    s->screen.step = 2;
}

static void answer_ask(AskScreen *s, int answer) {
    s->answer = answer;
    dismiss_ask(s);
}

// 0800A672.
int tick_ask(AskScreen *s) {
    if (s->held) {
        if (released(&s->first, &s->held))
            answer_ask(s, 1);
        if (released(&s->second, &s->held))
            answer_ask(s, 2);
    } else {
        pressed(&s->first, &s->held);
        pressed(&s->second, &s->held);
    }
    return 0;
}

// 0800A6CA.
int ask_result(AskScreen *s) {
    BLDCNT = 0x85f;
    return s->answer;
}

// 0800A6D4.
void fade_ask_in(AskScreen *s, int time) {
    BLEND_A = 16 - (time >> 1);
    if (time >= 16) {
        DISPCNT = 0x1f40;
        s->screen.phase = 32;
    }
}

// 0800A6F2.
void fade_ask_out(AskScreen *s, int time) {
    BLEND_A = 24 - (time >> 1);
    if (time <= 16)
        s->screen.phase = 0;
}

typedef struct {
    Screen screen;
    uint8_t held, pad9[3];     // +8: button pressed
    Canvas icon, label, title; // +12, +68, +124
    Button previous, next;     // +180, +200
    OwnedButton accept;        // +220
    uintptr_t accept_painter;  // +244
    OwnedButton cancel;        // +248
    uintptr_t cancel_painter;  // +272
    int32_t page;              // +276
    int32_t outcome;           // +280 : 0 close, 1 and 2 open another screen
    // Line screens.
    uintptr_t row_painter; // +284
    int32_t row;           // +288
    OwnedButton up, down;  // +292, +316
} PagedScreen;
_Static_assert(__builtin_offsetof(PagedScreen, page) == 276, "page");
_Static_assert(sizeof(PagedScreen) == 340, "PagedScreen");

static int ask_int(PagedScreen *s, unsigned offset) {
    return CALL(int (*)(void *), method(s, offset))(s);
}

static void tell_page(PagedScreen *s, unsigned offset, int page) {
    CALL(void (*)(void *, int), method(s, offset))(s, page);
}

// 0800A768.
PagedScreen *init_paged(PagedScreen *s) {
    s->screen.phase = 0;
    s->screen.step = 0;
    s->screen.methods = 0x08023f10;
    canvas_init(&s->icon, 32, 24);
    canvas_init(&s->label, 48, 8);
    canvas_init(&s->title, 192, 16);
    s->previous.methods = 0x08024064;
    s->next.methods = 0x08024064;
    s->accept.button.methods = 0x08025644;
    s->accept_painter = 0x08025644 + 8;
    s->accept.painter = &s->accept_painter;
    s->cancel.button.methods = 0x08025644;
    s->cancel_painter = 0x08025644 + 8;
    s->cancel.painter = &s->cancel_painter;
    s->page = 0;
    s->held = 0;
    s->outcome = 255;
    s->label.font = FONT;
    ink(&s->label);
    s->title.font = FONT;
    ink(&s->title);
    s->title.mode = 1;
    return s;
}

// 0800A81E. Re-issues the two cards from the frame.
void draw_paged_frame(PagedScreen *s) {
    (void)s;
    uint32_t map[320];
    DECODE(0x0802b08c, (uint32_t)map);
    start_dma((uint32_t)map, VRAM + 0xe000, 320, 0x8400);
    DECODE(0x0802b00c, (uint32_t)map);
    start_dma((uint32_t)map, VRAM + 0xe800, 320, 0x8400);
}

static void stamp_tab(PagedScreen *s, uint32_t packed, const Rect *area) {
    DECODE(packed, s->icon.pixels);
    blit(&s->title, s->icon.pixels, area);
}

// 0800A862. Band of tabs, title of page and boxes of map.
void draw_paged_tabs(PagedScreen *s) {
    const uint32_t *before = (const uint32_t *)0x0802b150, *after = (const uint32_t *)0x0802b164;
    Rect area;
    area.top = 3;
    area.bottom = 16;
    const char *title = TEXTS[CALL(int (*)(void *, int), method(s, 52))(s, s->page)][LANGUAGE];
    int page = s->page;
    int rest = ask_int(s, 48) - s->page - 1;
    clear_pixels(s->title.pixels, s->title.size);
    for (int i = 0; i < page; i++) {
        area.left = i * 16;
        area.right = i * 16 + 32;
        stamp_tab(s, before[page - i - 1], &area);
    }
    int start = s->page * 16 + 64;
    for (int i = rest - 1; i >= 0; i--) {
        area.left = i * 16 + start;
        area.right = area.left + 32;
        stamp_tab(s, after[i], &area);
    }
    area.left = s->page * 16;
    area.top = 0;
    area.right = area.left + 20;
    stamp_tab(s, 0x086a31c0, &area);
    area.left += 60;
    area.right = area.left + 20;
    stamp_tab(s, 0x086a3204, &area);
    // The middle of the tab chosen: 40 pixels on 16 lines.
    uint32_t *line = (uint32_t *)(s->title.pixels + page * 16 + 20);
    for (int y = 0; y < 16; y++) {
        uint32_t colour = y == 0 ? 0x86868686 : y == 1 ? 0x8e8e8e8e : 0x95959595;
        for (int x = 0; x < 10; x++)
            line[x] = colour;
        line += 48;
    }
    s->title.x = page * 16 + 40;
    s->title.y = 14;
    draw_text(&s->title, title);
    volatile uint16_t *cell = (volatile uint16_t *)(VRAM + 0xe0c6);
    for (int i = 0; i < s->page * 2; i++)
        *cell++ = 266;
    *cell++ = 280;
    int left = 16 - s->page * 2;
    for (int i = 0; i < 8; i++)
        *cell++ = 282;
    *cell++ = 281;
    while (--left)
        *cell++ = 266;
    show(&s->title, VRAM + 0x4b40);
}

static void draw_label(PagedScreen *s, int mode, int x, unsigned offset, uint32_t tiles) {
    clear_pixels(s->label.pixels, s->label.size);
    s->label.y = 7;
    s->label.x = x;
    s->label.mode = mode;
    draw_text(&s->label, TEXTS[ask_int(s, offset)][LANGUAGE]);
    show(&s->label, tiles);
}

// 0800AA7C. Three legends: left, center, right.
void draw_paged_labels(PagedScreen *s) {
    draw_label(s, 0, 0, 64, VRAM + 0x46c0);
    draw_label(s, 1, 24, 68, VRAM + 0x4840);
    draw_label(s, 2, 48, 72, VRAM + 0x49c0);
}

static void refresh_paged(PagedScreen *s, int page) {
    draw_paged_frame(s);
    draw_paged_tabs(s);
    tell_page(s, 56, page);
}

// 0800AB4E.
void open_paged(PagedScreen *s) {
    DISPCNT = 0xe00;
    REG16(10) = 0x1d83;
    REG16(12) = 0x1e83;
    Canvas ground;
    canvas_init(&ground, 216, 8);
    DECODE(0x086a32ec, ground.pixels);
    show(&ground, VRAM + 0x4000);
    canvas_free(&ground);
    put_button(&s->accept, &s->icon, 1, 9, VRAM + 0x5a40, 1);
    redraw(&s->accept);
    put_button(&s->cancel, &s->icon, 2, 8, VRAM + 0x5d40, 1);
    redraw(&s->cancel);
    put_button(&s->previous, &s->icon, 3, 5, VRAM + 0x5740, s->page != 0);
    redraw(&s->previous);
    int last = ask_int(s, 48) - 1;
    put_button(&s->next, &s->icon, 4, 4, VRAM + 0x58c0, last > s->page);
    redraw(&s->next);
    draw_paged_labels(s);
    refresh_paged(s, s->page);
}

// 0800AC66.
void close_paged(PagedScreen *s) {
    tell_page(s, 60, s->page);
    if (s)
        CALL(void (*)(void *, int), method(s, 0))(s, 1);
}

// 0800AC8C and 0800B098.
void paged_nothing(PagedScreen *s) { (void)s; }

// 0800AC8E.
void dismiss_paged(PagedScreen *s) {
    s->outcome = 0;
    s->screen.step = 2;
    BLDCNT = 0x2f4f;
}

static void leave_paged(PagedScreen *s, int outcome) {
    s->outcome = outcome;
    BLDCNT = 0x844;
    s->screen.step = 2;
}

// 0800ACA2.
int tick_paged(PagedScreen *s) {
    if (CALL(int (*)(void *, int), method(s, 84))(s, s->page))
        return 0;
    if (s->held) {
        if (released(&s->accept, &s->held))
            leave_paged(s, 1);
        if (released(&s->cancel, &s->held))
            leave_paged(s, 2);
        if (released(&s->previous, &s->held)) {
            tell_page(s, 60, s->page);
            if (!--s->page)
                disable_button(&s->previous);
            enable_button(&s->next);
            refresh_paged(s, s->page);
        }
        if (released(&s->next, &s->held)) {
            tell_page(s, 60, s->page);
            int last = ask_int(s, 48) - 1;
            if (last <= ++s->page)
                disable_button(&s->next);
            enable_button(&s->previous);
            refresh_paged(s, s->page);
        }
    } else {
        if (KEYS[10] & 10) {
            PLAY(588);
            dismiss_paged(s);
        }
        pressed(&s->accept, &s->held);
        pressed(&s->cancel, &s->held);
        pressed(&s->previous, &s->held);
        pressed(&s->next, &s->held);
    }
    return 0;
}

// 0800AE54.
void fade_paged_in(PagedScreen *s, int time) {
    BLEND_A = time;
    BLEND_B = 16 - time;
    if (time >= 16)
        s->screen.phase = 32;
}

// 0800AE68.
void fade_paged_out(PagedScreen *s, int time) {
    if (!s->outcome) {
        BLEND_A = time >> 1;
        return;
    }
    BLEND_A = time + 240;
    BLEND_B = 32 - time;
    if (time <= 16)
        s->screen.phase = 0;
}

// 0800AE90. 1 : closed; 0 : another screen opens.
int paged_result(PagedScreen *s) {
    if (!s->outcome)
        return 1;
    if (s->outcome == 1 || s->outcome == 2)
        OPEN_SCENE(CALL(void *(*)(void *), method(s, s->outcome == 1 ? 76 : 80))(s));
    return 0;
}

static void enable_if(void *b, int enabled) {
    if (enabled)
        enable_button(b);
    else
        disable_button(b);
}

// 0800AECA. Displays a page of lines and its two scroll buttons.
void show_rows(PagedScreen *s, int page) {
    put_button(&s->up, &s->icon, 5, 6, VRAM + 0x6040, 1);
    put_button(&s->down, &s->icon, 6, 7, VRAM + 0x6340, 1);
    int count = CALL(int (*)(void *, int), method(s, 92))(s, page);
    if (s->row >= count)
        s->row = count - 1;
    CALL(void (*)(void *, int, int), method(s, 96))(s, page, s->row);
    enable_if(&s->up, s->row != 0);
    enable_if(&s->down, s->row != count - 1);
    number_cells(3, 4, 5, 7, VRAM + 0xe000, 385);
    number_cells(3, 12, 5, 15, VRAM + 0xe000, 397);
    start_dma(VRAM + 0xe000, VRAM + 0xf000, 512, 0x8400);
}

// 0800AFAE.
int hide_rows(PagedScreen *s, int page) {
    return CALL(int (*)(void *, int, int), method(s, 100))(s, page, s->row);
}

// 0800AFC2 (0800B01A, noted as entry, is in the middle). True if the key was used.
int tick_rows(PagedScreen *s, int page) {
    if (CALL(int (*)(void *, int, int), method(s, 104))(s, page, s->row))
        return 1;
    if (!s->held)
        return pressed(&s->up, &s->held) || pressed(&s->down, &s->held);
    int step;
    if (released(&s->up, &s->held))
        step = -1;
    else if (released(&s->down, &s->held))
        step = 1;
    else
        return 0;
    hide_rows(s, page);
    s->row += step;
    refresh_paged(s, page);
    return 1;
}

// 0800B09A. Drawing of buttons 5 and 6.
void paint_row_button(PagedScreen *s, uint32_t to, int id) {
    (void)s;
    if (id == 5)
        DECODE(0x086a47c4, to);
    else if (id == 6)
        DECODE(0x086a47a0, to);
}

static void init_rows(PagedScreen *s, uintptr_t methods) {
    init_paged(s);
    s->up.button.methods = BUTTON_METHODS;
    s->down.button.methods = BUTTON_METHODS;
    s->row = 0;
    s->up.painter = &s->row_painter;
    s->down.painter = &s->row_painter;
    s->screen.methods = methods;
    s->row_painter = methods + 108;
}

typedef struct {
    uint8_t unknown[3], most; // +3: maximum number; one: no account displayed
    uint16_t name, text;      // +4, +6
    uint32_t unknown8[8];
    uint32_t icon, picture; // +40, +44
    int (*use)(int number); // +48: 1 consumed, 2 consumed later and screen closed
    uint32_t unknown52;
} Item;
_Static_assert(sizeof(Item) == 56, "Item");
#define ITEMS ((const Item *)0x08696bc8)

typedef struct {
    int32_t count;
    const Item *item;
    int32_t number;
} ItemRow;

typedef struct {
    int32_t count;
    ItemRow rows[50];
} ItemRows;

typedef struct {
    PagedScreen base;
    ItemRows list; // +340
} ItemScreen;
_Static_assert(sizeof(ItemScreen) == 944, "ItemScreen");

// 0800B0D4.
ItemScreen *create_item_screen(ItemScreen *s) {
    if (!s) {
        s = ALLOCATE(944);
        if (!s)
            return 0;
    }
    init_rows(&s->base, 0x08023dbc);
    s->list.count = 0;
    for (int i = 0; i < 50; i++) {
        int count = OWNED[299 + i];
        if (!count)
            continue;
        ItemRow *row = &s->list.rows[s->list.count++];
        row->count = count;
        row->item = &ITEMS[i];
        row->number = i;
    }
    return s;
}

// 0800B174.
int item_row_count(ItemScreen *s) {
    int count = s->list.count;
    return count ? count : 1;
}

static void draw_empty(Canvas *c, int text) {
    c->border = 5;
    write_at(c, 1, 104, 44, TEXTS[text][LANGUAGE]);
}

// 0800B182 (joint body of 0800B3E8 and 0800B3F4): three lines around the choice, and its
// description.
static void draw_items(const ItemRows *list, int chosen, int empty) {
    Canvas c, icon;
    canvas_init(&c, 208, 88);
    canvas_init(&icon, 32, 32);
    number_cells(2, 4, 28, 15, VRAM + 0xe000, 421);
    DECODE(0x086a45c0, c.pixels);
    c.font = FONT;
    c.colour = 1;
    c.plot = PLOT;
    c.line = 8;
    if (!list->count) {
        draw_empty(&c, empty);
    } else {
        int first = chosen - 1;
        if (first < 0)
            first = 0;
        int last = first + 2;
        if (list->count <= last) {
            last = list->count - 1;
            first = last - 2;
        }
        if (first < 0)
            first = 0;
        for (int i = first; i <= last; i++) {
            const ItemRow *row = &list->rows[i];
            int y = (i - first) * 28;
            Rect area;
            if (i == chosen) {
                if (row->item->picture) {
                    area = (Rect){144, 8, 176, 40};
                    DECODE(row->item->picture, icon.pixels);
                    blit(&c, icon.pixels, &area);
                }
                c.border = 2;
                c.mode = 1;
                c.x = 160;
                c.y = 55;
                draw_wrapped(&c, 80, TEXTS[row->item->text][LANGUAGE]);
                DECODE(0x086a3244, icon.pixels);
                c.border = 41;
            } else {
                DECODE(0x086a3278, icon.pixels);
                c.border = 2;
            }
            area = (Rect){32, y + 8, 48, y + 24};
            blit(&c, icon.pixels, &area);
            if (row->item->icon) {
                DECODE(row->item->icon, icon.pixels);
                blit(&c, icon.pixels, &area);
            }
            int single = row->item->most == 1;
            write_at(&c, 0, 52, y + (single ? 19 : 15), TEXTS[row->item->name][LANGUAGE]);
            if (!single) {
                c.x = 52;
                c.y = y + 23;
                CALL(void (*)(Canvas *, const char *, ...), 0x0801fb89)
                (&c, "%d/%d", row->count, row->item->most);
            }
        }
    }
    show(&c, VRAM + 0x6940);
    canvas_free(&icon);
    canvas_free(&c);
}

// 0800B3E8, no known call.
void draw_item_rows_from(ItemScreen *s, int row) { draw_items(&s->list, row, 44); }

// 0800B3F4.
void draw_item_rows(ItemScreen *s, int page, int row) {
    (void)page;
    draw_items(&s->list, row, 44);
}

// 0800B3FE. A: request confirmation and then use the chosen object.
int use_item_row(ItemScreen *s, int page, int chosen) {
    (void)page;
    if (!(KEYS[10] & 1) || !s->list.count)
        return 0;
    ItemRow *row = &s->list.rows[chosen];
    if (!row->item->use) {
        PLAY(228);
        return 0;
    }
    PLAY(108);
    if (RUN_SCENE(CALL(void *(*)(void *, const Item *), 0x0800e8c9)(0, row->item)) != 1)
        return 0;
    int used = row->item->use(row->number);
    if (used == 2) {
        dismiss_paged(&s->base);
    } else if (used == 1) {
        OWNED[299 + row->number]--;
        if (!--row->count) {
            int after = --s->list.count - chosen;
            if (after)
                start_dma((uint32_t)(row + 1), (uint32_t)row, after * 3, 0x8400);
        }
        CALL(Void1, method(s, 4))(s);
    }
    return 0;
}

// Number of pages and text numbers of the screen of objects. 0800B4C4.
int item_pages(void *s) {
    (void)s;
    return 1;
}
// 0800B4C8 and 0800B4D0.
int item_text_17(void *s) {
    (void)s;
    return 17;
}
// 0800B4CC and 0800B660.
int item_text_16(void *s) {
    (void)s;
    return 16;
}
// 0800B4D4 and 0800B658.
int item_text_4(void *s) {
    (void)s;
    return 4;
}

// 0800B4D8 and 0800B66E.
void *next_screen_e07c(void *s) {
    (void)s;
    return CALL(void *(*)(void *), 0x0800e07d)(0);
}

// 0800B4E2 and 0800B664.
void *next_screen_c3f4(void *s) {
    (void)s;
    return CALL(void *(*)(void *), 0x0800c3f5)(0);
}

typedef struct {
    uint8_t mark, pad1[3];           // image of the first list
    const uint8_t *finished, *known; // +4, +8: conditions
    const char *texts[5];            // +12
} Note;
_Static_assert(sizeof(Note) == 32, "Note");
#define NOTES ((const Note *)0x086d1298)

typedef struct {
    const char *text;
    uint32_t pixels;
} NoteRow;

typedef struct {
    int32_t count;
    NoteRow rows[43];
} NoteRows;

typedef struct {
    PagedScreen base;
    NoteRows open, finished; // +340, +688
    Canvas canvas;           // +1036
} NoteScreen;
_Static_assert(sizeof(NoteScreen) == 1092, "NoteScreen");

typedef struct {
    int32_t depth, values[16], failed;
} Stack;

static int holds(const uint8_t *condition) {
    Stack stack;
    stack.depth = 0;
    stack.failed = 0;
    CALL(void (*)(Stack *, const uint8_t *, void *), 0x08008309)(&stack, condition, 0);
    return stack.values[0];
}

static void add_note(NoteRows *list, const Note *note, uint32_t pixels) {
    NoteRow *row = &list->rows[list->count++];
    row->text = note->texts[LANGUAGE];
    row->pixels = pixels;
}

// 0800B4FC.
NoteScreen *create_note_screen(NoteScreen *s) {
    if (!s) {
        s = ALLOCATE(1092);
        if (!s)
            return 0;
    }
    init_rows(&s->base, 0x080240dc);
    s->open.count = 0;
    s->finished.count = 0;
    canvas_init(&s->canvas, 208, 88);
    s->canvas.font = FONT;
    s->canvas.colour = 1;
    s->canvas.plot = PLOT;
    for (const Note *note = NOTES; note < NOTES + 43; note++) {
        if (holds(note->finished))
            add_note(&s->finished, note, 0x086a0f14);
        else if (holds(note->known))
            add_note(&s->open, note, ((const uint32_t *)0x0802b194)[note->mark]);
    }
    return s;
}

// 0800B600. Three lines visible.
int note_row_count(NoteScreen *s, int page) {
    int count;
    if (page == 0)
        count = s->open.count;
    else if (page == 1)
        count = s->finished.count;
    else
        return 1;
    return count < 3 ? 1 : count - 2;
}

// 0800B632.
void draw_note_page(NoteScreen *s, int page, int row) {
    CALL(void (*)(void *, int), ((const uint32_t *)0x0802b1a0)[page])(s, row);
}

// 0800B646.
int no_note_action(void *s) {
    (void)s;
    return 0;
}
// 0800B64A.
int note_pages(void *s) {
    (void)s;
    return 2;
}
// 0800B64E.
int note_title(void *s, int page) {
    (void)s;
    return ((const uint16_t *)0x0802b18c)[page];
}
// 0800B65C.
int note_text_14(void *s) {
    (void)s;
    return 14;
}

// Text sequence measured by 0801FCAC.
typedef struct {
    const char *start, *next;
    int32_t width, last;
} Line;

// 0800B678 (joint body of 0800B7B8 and 0800B7C4).
static void draw_notes(NoteScreen *s, const NoteRows *list, int first, int empty) {
    Canvas *c = &s->canvas;
    number_cells(2, 4, 28, 15, VRAM + 0xe000, 421);
    DECODE(0x086a45c0, c->pixels);
    if (!list->count) {
        draw_empty(c, empty);
    } else {
        for (int i = 0; i < 3 && list->count > first + i; i++) {
            const NoteRow *row = &list->rows[first + i];
            int y = i * 29;
            Rect area = {28, y + 7, 44, y + 23};
            blit(c, row->pixels, &area);
            Line line;
            int lines = 0;
            line.next = row->text;
            do {
                CALL(void (*)(Canvas *, const char *, int, Line *), 0x0801fcad)
                (c, line.next, 152, &line);
                lines++;
            } while (!line.last);
            c->border = 41;
            c->mode = 0;
            c->line = 8;
            c->y = y + ((30 - lines * 8) >> 1) + 6;
            c->x = 48;
            draw_wrapped(c, 152, row->text);
        }
    }
    show(c, VRAM + 0x6940);
}

// 0800B7B8.
void draw_open_notes(NoteScreen *s, int row) { draw_notes(s, &s->open, row, 46); }

// 0800B7C4.
void draw_finished_notes(NoteScreen *s, int row) { draw_notes(s, &s->finished, row, 47); }

typedef struct {
    Screen screen;
    uint8_t chosen, result, clock, pad11; // +8
    int32_t frame;                        // +12
    Canvas canvas, ground, sprite;        // +16, +72, +128
} ChoiceScreen;
_Static_assert(sizeof(ChoiceScreen) == 184, "ChoiceScreen");
#define FRAMES ((const uint32_t *)0x086a1f98) // number, then images

// 0800B7D0.
ChoiceScreen *create_choice(ChoiceScreen *s) {
    if (!s) {
        s = ALLOCATE(184);
        if (!s)
            return 0;
    }
    s->screen.phase = 0;
    s->screen.step = 0;
    s->screen.methods = 0x08023d60;
    canvas_init(&s->canvas, 240, 160);
    canvas_init(&s->ground, 240, 160);
    canvas_init(&s->sprite, 32, 32);
    s->chosen = 0;
    s->clock = 100;
    s->frame = 255;
    s->canvas.font = FONT;
    s->canvas.colour = 1;
    s->canvas.plot = 0x0802148d;
    s->canvas.mode = 1;
    return s;
}

// 0800B834.
void draw_choice(ChoiceScreen *s) {
    Canvas *c = &s->canvas;
    CALL(void (*)(volatile uint32_t *, uint32_t, uint32_t, uint32_t), 0x0801f8c3)
    (DMA3, c->pixels, s->ground.pixels, 38400);
    c->x = 120;
    c->y = 119;
    c->border = s->chosen ? 2 : 41;
    draw_text(c, TEXTS[3][LANGUAGE]);
    c->x = 120;
    c->y = 135;
    c->border = s->chosen == 1 ? 41 : 2;
    draw_text(c, TEXTS[4][LANGUAGE]);
    Point at = {84, s->chosen * 16 + 112};
    void (*stamp)(Canvas *, uint32_t, const Point *) =
        CALL(void (*)(Canvas *, uint32_t, const Point *), 0x080215f1);
    stamp(c, 0x08696940, &at);
    at.x = 148;
    stamp(c, 0x08696940, &at);
}

static void copy_frame(ChoiceScreen *s, int frame) {
    CALL(void (*)(uint32_t, uint32_t), 0x08023b59)(s->sprite.pixels, FRAMES[frame + 1]);
}

// 0800B8CC.
void open_choice(ChoiceScreen *s) {
    REG16(12) = 0x1e83;
    DECODE(0x0869c570, s->ground.pixels);
    copy_frame(s, 0);
    clear_tile(VRAM + 0xd600);
    fill_map(VRAM + 0xe800, 856, 2048);
    draw_choice(s);
    CALL(void (*)(uint32_t, int), 0x080211f1)(0x03000e3c, 1);
    start_dma(0x086a85f8, 0x05000000, 256, 0x8000);
    number_cells(0, 0, 30, 20, VRAM + 0xf000, 256);
    show(&s->canvas, VRAM + 0x4000);
    number_cells(9, 3, 13, 7, VRAM + 0xf000, 912);
    show(&s->sprite, VRAM + 0xe400);
    number_cells(9, 14, 21, 18, VRAM + 0xe800, 0x359);
    CALL(Void1, method(s, 48))(s);
    DISPCNT = 0xc00;
}

// 0800B9C0.
void blend_choice(ChoiceScreen *s) {
    (void)s;
    BLDCNT = 0x85f;
    BLEND_A = 0;
    BLEND_B = 16;
}

// 0800B9D0. One image every four images, then the first until zero.
void animate_choice(ChoiceScreen *s) {
    int frame = (uint8_t)(s->clock + 1);
    __asm__("" : "+r"(frame));
    s->clock = frame;
    __asm__("" : "+r"(frame));
    frame >>= 2;
    __asm__("" : "+r"(frame));
    if (frame > 7)
        frame = 0;
    if (s->frame == frame)
        return;
    s->frame = frame;
    Canvas *sprite = &s->sprite;
    __asm__("" : "+r"(sprite));
    const uint32_t *frames = FRAMES;
    __asm__("" : "+r"(frames));
    frames += frame;
    __asm__("" : "+r"(frames));
    CALL(void (*)(uint32_t, uint32_t), 0x08023b59)(sprite->pixels, frames[1]);
    CALL(void (*)(const Canvas *, uint32_t), 0x08023b65)(sprite, VRAM + 0xe400);
}

// ROM Address Table (0802B1AC).
typedef struct {
    uint32_t unknown;
    const uint16_t *keys; // +4
    uint32_t sound;       // +8
} Shared;

// A bit isolated by two offsets, like the original compiler.
static inline __attribute__((always_inline)) unsigned bit(unsigned value, int rank) {
    value <<= 31 - rank;
    __asm__("" : "+r"(value));
    return value >> 31;
}

// 0800BA08.
__attribute__((optimize("no-gcse", "no-cse-follow-jumps"))) int tick_choice(ChoiceScreen *s) {
    const Shared *shared = (const Shared *)0x0802b1ac;
    __asm__ volatile("" : "+r"(shared));
    unsigned pressed = shared->keys[10];
    __asm__ goto("" : : : : table); // otherwise CCG only reads the address once
table:;
    const Shared *second = (const Shared *)0x0802b1ac;
    __asm__ volatile("" : "+r"(second));
    uint32_t voices = second->sound + 0x5c4, effects = 0x084b8658;
    __asm__("" : "+r"(voices), "+r"(effects));
    void (*play)(uint32_t, uint32_t, int, int) =
        CALL(void (*)(uint32_t, uint32_t, int, int), PLAY_SOUND);
    int none = 0;
    __asm__("" : "+l"(none));
    unsigned up = bit(pressed, 6);
    __asm__("" : "+l"(up));
    if (up)
        goto change;
    if (bit(pressed, 7))
        goto change;
    if (bit(pressed, 2)) {
        int other;
    change:
        other = 1;
        __asm__("" : "+l"(other));
        if (s->chosen) {
            __asm__("");
            other = 0;
        }
        s->chosen = other;
        play(voices, effects + 588, 64, none);
        draw_choice(s);
        CALL(void (*)(const Canvas *, uint32_t), 0x08023b65)(&s->canvas, VRAM + 0x4000);
    }
    shared = (const Shared *)0x0802b1ac;
    __asm__ volatile("" : "+r"(shared));
    pressed = shared->keys[10];
    if (pressed & 1)
        goto accept;
    __asm__("" : "+l"(pressed));
    if (bit(pressed, 3)) {
    accept:
        play(voices, effects + 108, 64, none);
        s->screen.step = 2;
        s->result = s->chosen;
    }
    return 0;
}

// 0800BAE4.
void fade_choice_out(ChoiceScreen *s, int time) {
    if (s->result == 3)
        BLEND_A = time >> 1;
    else
        CALL(void (*)(void *, int), 0x0800c3c5)(s, time);
}

typedef struct {
    uintptr_t methods;
    uint32_t unknown[4];
} OptionRow;

typedef struct {
    Screen screen;
    int32_t chosen;              // +8: 0 last line, 1 to 3 options, 4 and 5 following boxes
    Canvas canvas, value, title; // +12, +68, +124
    OptionRow rows[3];           // +180
    uint32_t settings;           // +240: settings at opening
} OptionScreen;
_Static_assert(sizeof(OptionScreen) == 244, "OptionScreen");

typedef struct {
    uint8_t mode, pad1;
    uint16_t text;
    int32_t x, y;
} OptionCell;
#define CELLS ((const OptionCell *)0x0802b1cc)

// 0800BBCC.
OptionScreen *create_options(OptionScreen *s) {
    if (!s) {
        s = ALLOCATE(244);
        if (!s)
            return 0;
    }
    s->screen.phase = 0;
    s->screen.step = 0;
    s->screen.methods = 0x080247c0;
    canvas_init(&s->canvas, 96, 88);
    canvas_init(&s->value, 8, 16);
    canvas_init(&s->title, 160, 24);
    CALL(void (*)(void *, void *, int, uint32_t), 0x0802257d)(s->rows, s->rows + 3, 20, 0x08026a95);
    __asm__ volatile("" : : : "memory");
    s->settings = *(const uint32_t *)SETTINGS;
    s->chosen = 0;
    s->title.mode = 1;
    s->title.font = 0x08694a54;
    ink(&s->title);
    s->title.x = 80;
    s->title.y = 16;
    s->canvas.font = FONT;
    s->canvas.colour = 1;
    s->canvas.plot = PLOT;
    return s;
}

// 0800BAFA.
int choice_result(ChoiceScreen *s) {
    if (s->result == 0)
        OPEN_SCENE(CALL(void *(*)(void *), 0x0800c9b5)(0));
    else if (s->result == 1)
        OPEN_SCENE(create_options(0));
    else if (s->result == 2)
        OPEN_SCENE(CALL(void *(*)(void *), 0x0800956d)(0));
    return 0;
}

// 0800BB30.
void open_choice_dark(ChoiceScreen *s) {
    DISPCNT = 0;
    for (int n = 16; n < 32; n += 2)
        REG16(n) = 0;
    CLEAR_LAYERS(s);
    open_choice(s);
    start_dma(0x086a87f8, 0x05000200, 256, 0x8000);
    if (MUSIC[5] != 1 || *(const uint32_t *)(MUSIC + 12) != 0x084048d8)
        CALL(void (*)(void *, uint32_t), 0x08020efd)(MUSIC, 0x084048d8);
}

// 0800BB86.
void blend_choice_dark(ChoiceScreen *s) {
    (void)s;
    BLDCNT = 0x284d;
    BLEND_A = 0;
    BLEND_B = 0;
}

// 0800BB9C.
int choice_shown(ChoiceScreen *s) {
    (void)s;
    BLDCNT = 0xc5f;
    return 0;
}

// 0800BC68. Saves the settings if they have changed.
void destroy_options(OptionScreen *s, int release) {
    s->screen.methods = 0x080247c0;
    if (s->settings != *(const uint32_t *)SETTINGS)
        CALL(Void1, 0x0800952b)(SETTINGS);
    canvas_free(&s->title);
    canvas_free(&s->value);
    canvas_free(&s->canvas);
    s->screen.methods = SCENE_METHODS;
    if (release)
        RELEASE(s);
}

// 0800BCB4, without known call (copyed at the end of 0800BCE4).
void draw_option_rows(OptionScreen *s) {
    for (int i = 0; i < 3; i++)
        CALL(void (*)(void *, int), method(&s->rows[i], 0))(&s->rows[i], s->chosen - 1 == i);
}

static void resize(Canvas *c, int width, int height) {
    c->width = width;
    c->height = height;
    c->size = width * height;
    c->area.right = width;
    c->area.bottom = height;
    clear_pixels(c->pixels, width * height);
}

static void draw_cells(OptionScreen *s, int from, int to) {
    for (int i = from; i < to; i++) {
        const OptionCell *cell = &CELLS[i];
        s->canvas.border = s->chosen == i ? 41 : 2;
        write_at(&s->canvas, cell->mode, cell->x, cell->y, TEXTS[cell->text][LANGUAGE]);
    }
}

// 0800BCE4.
void draw_options(OptionScreen *s) {
    clear_pixels(s->title.pixels, s->title.size);
    draw_text(&s->title, TEXTS[4][LANGUAGE]);
    show(&s->title, VRAM + 0x4040);
    resize(&s->canvas, 96, 88);
    draw_cells(s, 0, 4);
    show(&s->canvas, VRAM + 0x4f40);
    resize(&s->canvas, 192, 16);
    draw_cells(s, 4, 6);
    show(&s->canvas, VRAM + 0x7040);
    resize(&s->canvas, 96, 16);
    s->canvas.border = s->chosen == 0 ? 41 : 2;
    write_at(&s->canvas, 0, 0, 11, ((const char *const *)0x0802a964)[LANGUAGE]);
    show(&s->canvas, VRAM + 0x7c40);
    draw_option_rows(s);
}

// 0800BEA0.
void open_options(OptionScreen *s) {
    DISPCNT = 0xc00;
    clear_tile(VRAM + 0x4000);
    fill_map(VRAM + 0xf000, 256, 1024);
    number_cells(5, 0, 25, 3, VRAM + 0xf000, 257);
    number_cells(3, 4, 15, 15, VRAM + 0xf000, 317);
    number_cells(3, 16, 27, 18, VRAM + 0xf000, 449);
    number_cells(15, 4, 27, 6, VRAM + 0xf000, 497);
    number_cells(15, 7, 27, 10, VRAM + 0xf000, 0x20f);
    number_cells(15, 10, 27, 13, VRAM + 0xf000, 0x233);
    number_cells(15, 13, 27, 16, VRAM + 0xf000, 0x257);
    void (*set)(OptionRow *, Canvas *, Canvas *, uint32_t, int) =
        CALL(void (*)(OptionRow *, Canvas *, Canvas *, uint32_t, int), 0x0800edcb);
    set(&s->rows[0], &s->canvas, &s->value, VRAM + 0x83c0, 0);
    set(&s->rows[1], &s->canvas, &s->value, VRAM + 0x8cc0, 1);
    set(&s->rows[2], &s->canvas, &s->value, VRAM + 0x95c0, 2);
    draw_options(s);
    REG16(12) = 0x1e83;
}
