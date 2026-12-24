// Menu windows (0800DE5A to 0800FF09). Character selection, data sheet and
// techniques, adjusters, then two-button scenes: database and view.
#include "actor_types.h"
#pragma GCC optimize("no-ipa-ra", "no-tree-loop-distribute-patterns") // No memset: no libc

#define KEYS ((const volatile uint16_t *)0x0300229c) // [9] held, [10] supported, [11] released
#define VOICES 0x03002c80
#define MANAGER ((uint8_t *)0x030013b0)
#define ROSTER ((Party *)0x030010ac)
#define SETTINGS ((uint8_t *)0x03001210) // settings; language in +3
#define LANGUAGE SETTINGS[3]
#define TEXTS ((const char *const(*)[5])0x086c9044) // five languages per text
#define RECORDS ((const Record *)0x086d4114)        // 128 database records
#define FILL_WORD ((volatile uint32_t *)0x03003914)
#define IO16(n) (*(volatile uint16_t *)(0x04000000 + (n)))
#define IO8(n) (*(volatile uint8_t *)(0x04000000 + (n)))
#define FONT 0x08695dd0
#define SMALL_FONT 0x08693614
#define DRAW_SHADOW 0x08021373
#define SOUND_CLOSE 45
#define SOUND_SCROLL 46
#define SOUND_MOVE 49
#define SOUND_CHOOSE 57
#define SOUND_REFUSED 19

// 56 bytes drawing area, with its text.
typedef struct {
    uint8_t mode, spacing, pad2[2]; // 0 left, 1 centered, 2 right; interline
    int32_t x, y;                   // +4
    uintptr_t font;                 // +12
    uint32_t unknown16[4];
    uintptr_t plot;                   // +32
    uint8_t *pixels;                  // +36
    uint8_t shadow, colour, pad42[2]; // +40
    int32_t width, height;            // +44
    uint32_t size;                    // +52
} Canvas;
_Static_assert(sizeof(Canvas) == 56, "Canvas");

// Image of a button: header and then one image per state, size, keys that activate.
typedef struct {
    const uintptr_t *pixels;
    uint32_t width, height, keys;
} ButtonImage;

typedef struct {
    uintptr_t methods; // +0 : re-design
    Canvas *canvas;
    uint8_t state, value, pad10[2]; // +8: 0 at rest, 1 ink, 2 inactive
    uintptr_t vram;                 // +12
    const ButtonImage *image;       // +16
} Button;
_Static_assert(sizeof(Button) == 20, "Button");

// The same, with the object that provides the background image.
typedef struct {
    Button button;
    void *owner;
} OwnedButton;

typedef struct {
    uintptr_t methods;
    Canvas *canvas, *knob; // +4, +8
    uintptr_t vram;        // +12
    int32_t option;        // +16: adjustment number
} Slider;

// Choice of character.
typedef struct {
    uintptr_t methods;
    uint8_t unknown4, phase, pad6[2]; // +5 : 2 to close
    int32_t count;                    // +8
    struct {
        int32_t member;
        void *sprite;
    } entries[6];
    int32_t index;                      // +60
    void *shown;                        // +64
    void *cursor;                       // +68
    uint8_t changed, pressed, pad74[2]; // +72
    Actor *actor;                       // +76
    Canvas canvas;                      // +80
    Button buttons[4];                  // +136
} MemberMenu;
_Static_assert(__builtin_offsetof(MemberMenu, buttons) == 136, "MemberMenu");

// The characters present.
typedef struct {
    uint8_t base[276];
    int32_t index; // +276
    uint8_t unknown280[4];
    uintptr_t methods2, unknown288; // +284
    OwnedButton buttons[2];         // +292
    int32_t count, members[6];      // +340
} MemberPages;
_Static_assert(__builtin_offsetof(MemberPages, buttons) == 292, "buttons");
_Static_assert(__builtin_offsetof(MemberPages, members) == 344, "members");

// Two-button question.
typedef struct {
    uintptr_t methods;
    uint8_t unknown4, phase, pad6[2];
    uintptr_t methods2;                // +8
    uint8_t pressed, answer, pad14[2]; // +12
    Canvas canvas;                     // +16
    OwnedButton buttons[2];            // +72
    const void *subject;               // +120
} Question;
_Static_assert(sizeof(Question) == 124, "Question");

// Two-button stage.
typedef struct {
    uintptr_t methods, methods2;
    uint8_t pressed, ready, fade, choice; // +8
    int32_t closing;                      // +12
    Canvas canvas;                        // +16
    OwnedButton buttons[2];               // +72
} ButtonScene;
_Static_assert(sizeof(ButtonScene) == 120, "ButtonScene");

// Database: The records found are grouped by name.
typedef struct {
    const char *name[5], *text[5]; // five languages
    int32_t character;             // +40
    int32_t portrait, stats;       // +44, +48: 0 if absent
} Record;
_Static_assert(sizeof(Record) == 52, "Record");

typedef struct {
    ButtonScene scene;
    uint8_t scrolling, confirmed, detail, pad123; // +120
    int32_t found, records[128];                  // +124
    int32_t group_count;                          // +640
    struct {
        int32_t first, last;
    } groups[128];
    void *portrait, *sprite;           // +1668
    uint8_t *up, *down, *left, *right; // +1676: arrows, visible if +32 is not zero
    Canvas *text;                      // +1692
    int32_t group, record;             // +1696
    int32_t scroll, scroll_end;        // +1704
} Database;
_Static_assert(sizeof(Database) == 1712, "Database");

typedef struct {
    ButtonScene scene;
    uint8_t unknown120[32800];
    int32_t area[4]; // +32920
    int32_t unknown32936, unknown32940;
} ViewScene;
_Static_assert(sizeof(ViewScene) == 32944, "ViewScene");

static void *allocate(unsigned bytes) { return CALL(void *(*)(unsigned), ALLOC)(bytes); }

static void release(void *block) { CALL(Void1, FREE)(block); }

static void play(int n) {
    CALL(void (*)(uintptr_t, uintptr_t, int, int), PLAY_SOUND)(VOICES, 0x084b8658 + 12 * n, 64, 0);
}

static void stop_sound(int n) {
    CALL(void (*)(uintptr_t, uintptr_t), 0x080200d3)(VOICES, 0x084b8658 + 12 * n);
}

static void unpack(uintptr_t from, void *to) {
    CALL(void (*)(uintptr_t, void *), UNPACK)(from, to);
}

static void add_sprite(void *sprite) {
    CALL(void (*)(void *, void *), 0x0801e0c9)(MANAGER, sprite);
}

static void remove_sprite(void *sprite) {
    CALL(void (*)(void *, void *), 0x0801e0db)(MANAGER, sprite);
}

static void draw_sprites(void) { CALL(Void1, 0x0801e2b7)(MANAGER); }

static void free_sprites(void) { CALL(Void1, 0x0801e2e9)(MANAGER); }

static int invoke(void *object, unsigned offset) {
    return CALL(Int1, method(object, offset))(object);
}

static Canvas *create_canvas(Canvas *c, int width, int height) {
    return CALL(Canvas * (*)(Canvas *, int, int), 0x0802130d)(c, width, height);
}

static void destroy_canvas(Canvas *c, int whole) {
    CALL(void (*)(Canvas *, int), 0x0802135b)(c, whole);
}

static void write_text(Canvas *c, const char *text) {
    CALL(void (*)(Canvas *, const char *), 0x0801fae7)(c, text);
}

static void write_lines(Canvas *c, int width, const char *text) {
    CALL(void (*)(Canvas *, int, const char *), 0x0801fbb3)(c, width, text);
}

#define PRINT CALL(void (*)(Canvas *, const char *, ...), 0x0801fb89)

static const char *text(int n) { return TEXTS[n][LANGUAGE]; }

static const char *numbered_text(int n) { return CALL(const char *(*)(uint16_t), 0x08026909)(n); }

static void move_to(Canvas *c, int x, int y) {
    c->x = x;
    c->y = y;
}

static void write_at(Canvas *c, int x, int y, const char *t) {
    move_to(c, x, y);
    write_text(c, t);
}

static void copy_to_tiles(const Canvas *c, uintptr_t vram) {
    CALL(void (*)(const Canvas *, uintptr_t), 0x08023b65)(c, vram);
}

static void copy_whole(const Canvas *c, void *to) {
    CALL(void (*)(const Canvas *, void *), 0x080217f5)(c, to);
}

static void copy_image(Canvas *c, const void *pixels, const Rect *area) {
    CALL(void (*)(Canvas *, const void *, const Rect *), 0x08021679)(c, pixels, area);
}

static void clear_canvas(Canvas *c, int colour) {
    CALL(void (*)(void *, int, uint32_t), 0x080223c9)(c->pixels, colour, c->size);
}

// Consecutive boxes in a rectangle of the background map.
static void number_cells(const Rect *area, uintptr_t map, int first) {
    CALL(void (*)(const Rect *, uintptr_t, int), 0x0801f9b9)(area, map, first);
}

static inline void dma(uintptr_t from, uintptr_t to, unsigned count, unsigned control) {
    __asm__ volatile("" : : "r"(from), "r"(to) : "memory");
    DMA3[0] = from;
    DMA3[1] = to;
    ((volatile uint16_t *)DMA3)[4] = count;
    ((volatile uint16_t *)DMA3)[5] = control;
    __asm__ volatile("" : : : "memory");
}

static void clear_words(uintptr_t to, unsigned words) {
    *FILL_WORD = 0;
    dma((uintptr_t)FILL_WORD, to, words, 0x8500);
}

static void load_palettes(void) {
    dma(0x086a83f8, 0x05000000, 256, 0x8000);
    dma(0x086a87f8, 0x05000200, 256, 0x8000);
}

static void add_spark(int x, int y) {
    add_sprite(CALL(void *(*)(void *, int, int), 0x0801667d)(0, x, y));
}

// 0800EBBC
void init_menu_button(Button *b, Canvas *canvas, int value, int image, uintptr_t vram,
                      int enabled) {
    b->state = enabled ? 0 : 2;
    b->canvas = canvas;
    b->value = value;
    b->image = (const ButtonImage *)0x0802b2f8 + image;
    b->vram = vram;
}

// 0800EC16 and 0800EC28
void enable_menu_button(Button *b) {
    b->state = 0;
    invoke(b, 0);
}

void disable_menu_button(Button *b) {
    b->state = 2;
    invoke(b, 0);
}

// 0800EC3A. Released touch: makes 1 if this button is pressed.
int release_menu_button(Button *b, uint8_t *pressed) {
    if (b->value != *pressed || !(KEYS[11] & b->image->keys))
        return 0;
    b->state = 0;
    invoke(b, 0);
    play(SOUND_MOVE);
    *pressed = 0;
    return 1;
}

// 0800EC88. Pressed key: Returns 1 if it is the button, even if it is inactive.
int press_menu_button(Button *b, uint8_t *pressed) {
    if (!(KEYS[10] & b->image->keys))
        return 0;
    if (b->state == 2) {
        play(SOUND_REFUSED);
        return 1;
    }
    *pressed = b->value;
    b->state = 1;
    invoke(b, 0);
    return 1;
}

// 0800DE5A
void close_member_menu(void) {
    CALL(Void1, 0x0801e1b5)(MANAGER);
    free_sprites();
}

// 0800DE6C and 0800E872
void set_menu_fade(void *menu, int level) {
    (void)menu;
    int half = level >> 1;
    uint8_t *blend = (uint8_t *)0x04000050;
    __asm__("" : "+r"(blend));
    blend[2] = half;
}

// 0800DE74
int menu_answer_1(void) { return 1; }

static int previous_entry(MemberMenu *m) { return CALL(Int1, 0x0800d92f)(m); }

static int next_entry(MemberMenu *m) { return CALL(Int1, 0x0800d8f5)(m); }

// 0800DE78. Previous and next buttons.
void refresh_member_arrows(MemberMenu *m) {
    if (previous_entry(m) != -1)
        enable_menu_button(&m->buttons[2]);
    else
        disable_menu_button(&m->buttons[2]);
    if (next_entry(m) != -1)
        enable_menu_button(&m->buttons[3]);
    else
        disable_menu_button(&m->buttons[3]);
}

static void select_sprite(void *sprite, int selected) {
    CALL(Void2, method(sprite, 40))(sprite, selected);
}

// 0800DEC8
void show_member_entry(MemberMenu *m) {
    play(SOUND_MOVE);
    select_sprite(m->shown, 0);
    m->shown = m->entries[m->index].sprite;
    select_sprite(m->shown, 1);
    CALL(void (*)(void *, void *), 0x0801d133)(m->cursor, (uint8_t *)m->shown + 64);
}

// 0800DF1A
int tick_member_menu(MemberMenu *m) {
    draw_sprites();
    return CALL(Int1, 0x0800c335)(m);
}

// 0800DF2E. Validate, close, previous, next.
int member_menu_keys(MemberMenu *m) {
    if (!m->pressed) {
        for (int i = 0; i < 4; i++)
            press_menu_button(&m->buttons[i], &m->pressed);
        return 0;
    }
    if (release_menu_button(&m->buttons[0], &m->pressed)) {
        play(9);
        ROSTER->active = m->entries[m->index].member;
        Actor *actor = m->actor;
        int character = ROSTER->roster[ROSTER->active].unknown8;
        actor->sheet = CALL(const uint8_t *(*)(int), 0x080061bd)(MEMBERS[20 * character + 1]);
        CALL(Void1, 0x08015787)(m->actor);
        CALL(Void1, 0x08008e79)(ROSTER);
        m->phase = 2;
        m->changed = 1;
    }
    if (release_menu_button(&m->buttons[1], &m->pressed))
        m->phase = 2;
    if (release_menu_button(&m->buttons[2], &m->pressed)) {
        m->index = previous_entry(m);
        show_member_entry(m);
        refresh_member_arrows(m);
    }
    if (release_menu_button(&m->buttons[3], &m->pressed)) {
        m->index = next_entry(m);
        show_member_entry(m);
        refresh_member_arrows(m);
    }
    return 0;
}

// 0800E07C
MemberPages *create_member_pages(MemberPages *p) {
    if (!p) {
        p = allocate(368);
        if (!p)
            return 0;
    }
    CALL(Void1, 0x0800a769)(p);
    *(uintptr_t *)p = 0x08023fc8;
    p->methods2 = 0x08023fc8 + 108;
    p->unknown288 = 0;
    for (int i = 0; i < 2; i++) {
        p->buttons[i].button.methods = 0x0802603c;
        p->buttons[i].owner = &p->methods2;
    }
    p->count = 0;
    for (int i = 0; i < 6; i++)
        if (ROSTER->roster[i].flags & 1) {
            if (ROSTER->active == i)
                p->index = p->count;
            p->members[p->count++] = i;
        }
    return p;
}

// 0800E106. Number of pages of the character.
int member_page_count(const MemberPages *p, int n) { return p->members[n] == 5 ? 1 : 4; }

// Common bottom of pages: frame, 208 × 88 zone, large text.
static void begin_page(Canvas *c) {
    create_canvas(c, 208, 88);
    Rect frame = {2, 4, 28, 15};
    number_cells(&frame, 0x0600e000, 421);
    unpack(0x086a45c0, c->pixels);
    c->font = FONT;
    c->shadow = 1;
    c->plot = DRAW_SHADOW;
    c->mode = 0;
    c->spacing = 8;
    c->colour = 41;
}

static void write_body(Canvas *c, const char *t) {
    c->colour = 2;
    move_to(c, 32, 23);
    write_lines(c, 168, t);
}

static void end_page(Canvas *c) {
    copy_to_tiles(c, 0x06006940);
    destroy_canvas(c, 0);
}

// 0800E11C. One of the two techniques: image, name and description if known.
void draw_technique_page(const MemberPages *p, int n, int second) {
    int member = p->members[n];
    int known = ROSTER->roster[member].flags & (second ? 16 : 8);
    Canvas c;
    begin_page(&c);
    if (known) {
        uint8_t image[240] __attribute__((aligned(4)));
        unpack(0x086a7e4c, image);
        Rect frame = {31, 3, 51, 13};
        copy_image(&c, image, &frame);
        unpack(((const uint32_t(*)[2])0x0802b2c4)[member][second], image);
        Rect inside = {32, 4, 50, 12};
        copy_image(&c, image, &inside);
        write_at(&c, 56, 11, numbered_text(((const int32_t *)0x0802b294)[second] + member));
        write_body(&c, numbered_text(((const int32_t *)0x0802b29c)[second] + member));
    } else {
        write_at(&c, 32, 11, text(154));
        write_body(&c, text(155));
    }
    end_page(&c);
}

// 0800E294. Transformation.
void draw_form_page(const MemberPages *p, int n) {
    int member = p->members[n];
    int known = ROSTER->roster[member].flags & 4;
    Canvas c;
    begin_page(&c);
    if (known) {
        write_at(&c, 32, 11, numbered_text(member + 157));
        write_body(&c, numbered_text(member + 162));
    } else {
        write_at(&c, 32, 11, text(152));
        write_body(&c, text(153));
    }
    end_page(&c);
}

static void draw_gauge(Canvas *c, const Gauge *g, int title, int y, int colour) {
    write_at(c, 59, y, text(title));
    move_to(c, 136, y + 8);
    PRINT(c, "%d/%d", g->current, g->maximum);
    int length = CALL(int (*)(int, int), 0x080223e1)(g->maximum, g->current * 74);
    Rect bar = {62, y - 7, length + 62, y + 1};
    CALL(void (*)(Canvas *, const Rect *, int), 0x080217bb)(c, &bar, colour);
}

static void draw_strength(Canvas *c, const uint8_t *pixels, int value, int title, int y) {
    write_at(c, 59, y, text(title));
    move_to(c, 136, y + 8);
    PRINT(c, "%d/100", value);
    Rect bar = {62, y - 7, (value > 100 ? 75 : (value >> 2) * 3) + 62, y + 1};
    CALL(void (*)(Canvas *, const uint8_t *, const Rect *, int), 0x08021639)(c, pixels, &bar, 75);
}

// 0800E3CC. Level, gauges, characteristics and portrait.
void draw_stats_page(const MemberPages *p, int n) {
    const int32_t *member = &p->members[n];
    const Stats *s = &ROSTER->roster[*member];
    Canvas c, portrait, title;
    create_canvas(&c, 208, 88);
    create_canvas(&portrait, 64, 64);
    create_canvas(&title, 64, 8);
    c.font = FONT;
    c.colour = 2;
    c.shadow = 1;
    c.plot = DRAW_SHADOW;
    c.mode = 2;
    unpack(0x086a32a8, c.pixels);
    int level = CALL(int (*)(const Stats *), 0x08008a95)(s);
    title.font = FONT;
    title.colour = 41;
    title.shadow = 1;
    title.plot = DRAW_SHADOW;
    move_to(&title, 32, 6);
    title.mode = 1;
    clear_canvas(&title, 149);
    PRINT(&title, text(25), level);
    draw_gauge(&c, &s->hp, 26, 15, 5);
    draw_gauge(&c, &s->ki, 27, 31, 4);
    uint8_t *bar = allocate(*(const uint32_t *)0x086a0ed4);
    unpack(0x086a0ed0, bar);
    int strength = s->strength >> 8, power = s->power >> 8, endurance = s->endurance >> 8;
    if (*member == ROSTER->active) { // the values of the actor present, if there is
        const Actor *a = CALL(const Actor *(*)(uintptr_t, int, int),
                              0x0801e61b)(*(const uintptr_t *)(MANAGER + 3064), 7, 0);
        if (a) {
            strength = a->strength;
            power = a->power;
            endurance = a->endurance;
        }
    }
    draw_strength(&c, bar, strength, 28, 47);
    draw_strength(&c, bar, power, 29, 63);
    draw_strength(&c, bar, endurance, 30, 79);
    release(bar);
    move_to(&c, 208, 79);
    PRINT(&c, "%d", s->experience);
    if (level != 50) {
        move_to(&c, 208, 87);
        PRINT(&c, "%d", CALL(int (*)(const Stats *), 0x08008ab1)(s));
    }
    c.colour = 41;
    c.mode = 0;
    write_at(&c, 144, 79, text(31));
    if (level != 50)
        write_at(&c, 144, 87, text(32));
    unpack(CALL(uintptr_t(*)(int), 0x0801f361)(MEMBERS[20 * s->unknown8 + 3]), portrait.pixels);
    copy_image(&c, portrait.pixels, (const Rect *)0x0802b2a4);
    number_cells((const Rect *)0x0802b2b4, 0x0600e000, 421);
    Rect tab = {2 * n + 4, 3, 2 * n + 12, 4};
    number_cells(&tab, 0x0600e000, 707);
    copy_to_tiles(&c, 0x06006940);
    copy_to_tiles(&title, 0x0600b0c0);
    destroy_canvas(&title, 0);
    destroy_canvas(&portrait, 0);
    destroy_canvas(&c, 0);
}

// 0800E7E8
void draw_member_page(const MemberPages *p, int n, int page) {
    switch (page) {
    case 0:
        draw_stats_page(p, n);
        break;
    case 1:
        draw_form_page(p, n);
        break;
    case 2:
        draw_technique_page(p, n, 0);
        break;
    case 3:
        draw_technique_page(p, n, 1);
        break;
    }
}

// 0800E816, 0800E81A, 0800E822, 0800E834, 0800E838 and 0800E83C
int member_answer_0(void) { return 0; }
int member_count(const MemberPages *p) { return p->count; }
int member_title(const MemberPages *p, int n) { return (uint16_t)(p->members[n] + 48); }
int member_answer_14(void) { return 14; }
int member_answer_16(void) { return 16; }
int member_answer_17(void) { return 17; }

// 0800E840 and 0800E84A: nearby scenes.
void *create_next_pages(void) { return CALL(void *(*)(void *), 0x0800b4fd)(0); }

void *create_previous_pages(void) { return CALL(void *(*)(void *), 0x0800b0d5)(0); }

// 0800E854. United bottom or button image.
void member_button_background(const MemberPages *p, uint32_t *to, int image) {
    if (p->unknown288) {
        CALL(void (*)(const void *, uint32_t *, int), 0x0800b09b)(p, to, image);
        return;
    }
    for (int i = 0; i < 96; i++)
        to[i] = 0x95959595;
}

// 0800E87A
void enter_member_pages(void *p) {
    IO16(0x50) = 0x3e5f;
    IO8(0x52) = 0;
    IO8(0x53) = 0;
    CALL(Void1, 0x0800c259)(p);
    for (int i = 0x10; i < 0x20; i += 2)
        IO16(i) = 0;
    CALL(Void1, 0x0800ab4f)(p);
}

// 0800E8C8
Question *create_question(Question *q, const void *subject) {
    if (!q) {
        q = allocate(124);
        if (!q)
            return 0;
    }
    q->methods = 0x08024268;
    q->methods2 = 0x08024268 + 52;
    q->unknown4 = 0;
    q->phase = 0;
    create_canvas(&q->canvas, 152, 64);
    q->pressed = 0;
    for (int i = 0; i < 2; i++) {
        q->buttons[i].button.methods = 0x0802603c;
        q->buttons[i].owner = &q->methods2;
    }
    q->subject = subject;
    return q;
}

// 0800EDCA
void init_slider(Slider *s, Canvas *canvas, Canvas *knob, uintptr_t vram, int option) {
    s->canvas = canvas;
    s->knob = knob;
    s->vram = vram;
    s->option = option;
}

// 0800EDD6. Left and right, from 0 to 8.
int slider_keys(Slider *s) {
    unsigned keys = KEYS[10];
    int step = keys & 0x20 ? -1 : keys & 0x10 ? 1 : 0;
    if (!step)
        return 0;
    int value = CALL(int (*)(void *, int), 0x0800943b)(SETTINGS, s->option);
    if (step < 0 ? value == 0 : value >= 8) {
        play(SOUND_REFUSED);
        return 1;
    }
    CALL(void (*)(void *, int, int), 0x0800945f)(SETTINGS, s->option, value + step);
    CALL(Void2, method(s, 0))(s, 1);
    play(SOUND_MOVE);
    return 1;
}

// 0800EF34
ButtonScene *init_button_scene(ButtonScene *s) {
    if (!s) {
        s = allocate(120);
        if (!s)
            return 0;
    }
    s->methods = 0x08023c8c;
    s->methods2 = 0x08023c8c + 72;
    create_canvas(&s->canvas, 32, 24);
    s->buttons[0].button.methods = 0x0802603c;
    s->buttons[1].button.methods = 0x0802603c;
    s->fade = 0;
    s->choice = 0;
    s->closing = 0;
    s->pressed = 0;
    s->ready = 0;
    return s;
}

static void place_button(ButtonScene *s, int n, unsigned enabled, int image, uintptr_t vram) {
    OwnedButton *b = &s->buttons[n];
    b->owner = &s->methods2;
    init_menu_button(&b->button, &s->canvas, n + 1, image, vram, invoke(s, enabled));
    invoke(b, 0);
}

// 0800EF7A. Background, buttons, animated decor and pallets; `daughter` chooses
// the background box.
void open_button_scene(ButtonScene *s, int filled) {
    CALL(Void1, 0x0801e435)(MANAGER);
    clear_words(0x06000000, 16);
    dma(0x0802b50c, 0x0600e240, 16, 0x8400);
    CALL(void (*)(volatile uint32_t *, uintptr_t, uint32_t, unsigned), 0x0801f91b)
    (DMA3, 0x0600f800, filled ? 0x03890389 : 0, 2048);
    s->ready = 1;
    place_button(s, 0, 44, 11, 0x0600dc40);
    place_button(s, 1, 48, 10, 0x0600df40);
    uint16_t *cells = allocate(2048);
    unpack(0x0802b3d4, cells);
    CALL(void (*)(volatile uint32_t *, uintptr_t, void *, uint32_t), 0x0801f8c3)
    (DMA3, 0x0600e280, cells, *(const uint32_t *)0x0802b3d8);
    unpack(0x0802b468, cells);
    for (int i = 0; i < 1024; i++)
        cells[i] += 906;
    dma((uintptr_t)cells, 0x0600e800, 512, 0x8400);
    release(cells);
    Rect left = {0, 0, 4, 3}, right = {26, 0, 30, 3};
    number_cells(&left, 0x0600e800, 881);
    number_cells(&right, 0x0600e800, 893);
    IO16(0x08) = 0x1d80;
    IO16(0x0e) = 0x1f83;
    for (int x = 184; x <= 208; x += 8)
        add_spark(x, 152);
    for (int y = 104; y <= 128; y += 8)
        add_spark(232, y);
    IO16(0x10) = 0;
    IO16(0x12) = 0;
    IO16(0x1c) = 0;
    IO16(0x1e) = 0;
    add_sprite(CALL(void *(*)(void *, void *), 0x08016df9)(0, s));
    add_sprite(CALL(void *(*)(void *, void *), 0x08016fed)(0, s));
    free_sprites();
    draw_sprites();
    load_palettes();
}

// 0800F234
void begin_scene_close(ButtonScene *s) {
    IO16(0x50) = 0x3e5e;
    s->closing = 1;
}

// 0800F240
void cancel_button_scene(ButtonScene *s) {
    if (!s->fade)
        return;
    IO16(0x50) = 0x3f5f;
    play(SOUND_CLOSE);
    s->closing = 1;
}

// 0800F26E. Once closed: scene of the selected button, or 1 to finish.
int finish_button_scene(ButtonScene *s) {
    unsigned next;
    if (s->choice == 1)
        next = 52;
    else if (s->choice == 2)
        next = 56;
    else
        return 1;
    CALL(void (*)(int), 0x0801f77f)(invoke(s, next));
    return 0;
}

// 0800F2A2
void leave_button_scene(ButtonScene *s) {
    invoke(s, 60);
    CALL(Void1, 0x0801e1b5)(MANAGER);
    free_sprites();
}

static void check_choice(ButtonScene *s, int n) {
    if (!release_menu_button(&s->buttons[n].button, &s->pressed))
        return;
    play(SOUND_CHOOSE);
    s->choice = n + 1;
    begin_scene_close(s);
}

// 0800F2BE
int tick_button_scene(ButtonScene *s) {
    draw_sprites();
    invoke(s, 64);
    if (s->closing) {
        s->fade--;
        IO8(0x52) = s->fade;
        return s->fade ? 0 : invoke(s, 40);
    }
    if (s->pressed) {
        check_choice(s, 0);
        check_choice(s, 1);
    } else {
        if (KEYS[10] & 6)
            invoke(s, 28);
        if (s->ready) {
            press_menu_button(&s->buttons[0].button, &s->pressed);
            press_menu_button(&s->buttons[1].button, &s->pressed);
        }
    }
    if (s->fade < 16) {
        s->fade++;
        IO8(0x52) = s->fade;
    }
    return 0;
}

// 0800F3AE. Name and characteristics, or question marks.
void draw_record(const Record *r, Canvas *c) {
    c->font = FONT;
    c->colour = 5;
    c->shadow = 1;
    c->plot = DRAW_SHADOW;
    move_to(c, 120, 16);
    c->spacing = 8;
    c->mode = 1;
    write_text(c, r ? r->name[LANGUAGE] : text(33));
    c->colour = 2;
    move_to(c, 120, 34);
    if (r && r->stats) {
        const uint8_t *stats = (const uint8_t *)0x0803244c + 24 * r->stats;
        PRINT(c, text(34), *(const int32_t *)(stats + 4));
        for (int i = 0; i < 3; i++) {
            move_to(c, 120, 42 + 8 * i);
            PRINT(c, text(36 + i), stats[12 + i]);
        }
    } else {
        PRINT(c, text(35));
        for (int i = 0; i < 3; i++)
            write_at(c, 120, 42 + 8 * i, text(39 + i));
    }
    if (!r || !r->portrait) {
        move_to(c, 200, 34);
        write_lines(c, 64, text(42));
    }
}

// 0800F558. Bottom of buttons, requested by their drawing method.
void scene_button_background(void *scene, void *to, int image) {
    (void)scene;
    unpack(((const uintptr_t *)0x0802b54c)[image], to);
}

// 0800F56C
Database *create_database(Database *d) {
    if (!d) {
        d = allocate(1712);
        if (!d)
            return 0;
    }
    init_button_scene(&d->scene);
    d->scene.methods = 0x08024b28;
    d->scene.methods2 = 0x08024b28 + 72;
    d->found = 0;
    d->group_count = 0;
    const uint8_t *seen = (const uint8_t *)ROSTER + 282;
    for (int i = 0; i < 128; i++)
        if (seen[i >> 3] >> (i & 7) & 1)
            d->records[d->found++] = i;
    const char *last = 0;
    int language = LANGUAGE;
    for (int i = 0; i < d->found; i++) {
        const char *name = RECORDS[d->records[i]].name[language];
        if (name != last) {
            last = name;
            int n = d->group_count++;
            d->groups[n].first = i;
            d->groups[n].last = i;
        } else {
            d->groups[d->group_count - 1].last = i;
        }
    }
    d->sprite = 0;
    d->portrait = 0;
    d->text = 0;
    d->detail = 0;
    d->group = 0;
    d->confirmed = 0;
    d->record = d->group_count ? d->groups[0].first : -1;
    return d;
}

// 0800F642. Text of the card and its two arrows.
void scroll_record_text(Database *d) {
    Rect area = {0, d->scroll, 160, d->scroll + 64};
    CALL(void (*)(Canvas *, uintptr_t, const Rect *), 0x08023b7d)(d->text, 0x06009800, &area);
    *(int32_t *)(d->up + 32) = d->scroll > 0;
    *(int32_t *)(d->down + 32) = d->scroll < d->scroll_end;
}

// The screen area is also used for portrait and list.
static void resize(Canvas *c, int width, int height) {
    c->width = width;
    c->height = height;
    c->size = width * height;
}

static void draw_record_list(Database *d, Canvas *c) {
    resize(c, 160, 64);
    c->unknown16[2] = 160;
    c->unknown16[3] = 64;
    clear_canvas(c, 0);
    c->mode = 1;
    if (d->group_count) {
        int start = d->group - 2;
        if (d->group_count <= d->group + 3)
            start = d->group_count - 6;
        if (start < 0)
            start = 0;
        for (int i = 0; i < 6 && i + start < d->group_count; i++) {
            c->colour = d->group == i + start ? 2 : 11;
            write_at(c, 80, 9 * i + 12,
                     RECORDS[d->records[d->groups[i + start].first]].name[LANGUAGE]);
        }
    } else {
        c->colour = 5;
        write_at(c, 80, 32, text(43));
    }
    *(int32_t *)(d->up + 32) = d->group > 2;
    *(int32_t *)(d->down + 32) = d->group_count - 4 > d->group;
    copy_whole(c, (void *)0x06009800);
}

// 0800F68C. All screen: sheet, list or text, portrait and sprite.
void draw_database(Database *d) {
    const Record *r = d->record == -1 ? 0 : &RECORDS[d->records[d->record]];
    if (d->text) {
        destroy_canvas(d->text, 1);
        d->text = 0;
    }
    Canvas c;
    create_canvas(&c, 240, 160);
    unpack(0x0802b5f0, c.pixels);
    draw_record(r, &c);
    copy_whole(&c, (void *)0x06000040);
    if (!d->detail)
        draw_record_list(d, &c);
    if (d->portrait)
        remove_sprite(d->portrait);
    if (r && r->portrait) {
        uint8_t pixels[4096] __attribute__((aligned(4)));
        resize(&c, 64, 64);
        c.unknown16[2] = 64;
        c.unknown16[3] = 64;
        unpack(CALL(uintptr_t(*)(int), 0x0801f361)(r->portrait), c.pixels);
        copy_whole(&c, pixels);
        Point at = {168, 8}, size = {64, 64};
        d->portrait = CALL(void *(*)(void *, const Point *, const Point *, int, const uint8_t *),
                           0x0801d01d)(0, &at, &size, 0, pixels);
        add_sprite(d->portrait);
    } else {
        d->portrait = 0;
    }
    if (d->sprite)
        remove_sprite(d->sprite);
    if (r) {
        d->sprite = CALL(void *(*)(void *, const Record *), 0x08015c31)(0, r);
        if (d->detail)
            select_sprite(d->sprite, 1);
        add_sprite(d->sprite);
    } else {
        d->sprite = 0;
    }
    destroy_canvas(&c, 0);
    if (d->detail == 1) {
        Canvas *t = create_canvas(0, 160, d->scroll_end + 64);
        d->text = t;
        t->font = SMALL_FONT;
        t->colour = 2;
        move_to(t, 0, 14);
        t->spacing = 16;
        clear_canvas(t, 0);
        write_lines(t, 160, r->text[LANGUAGE]);
        scroll_record_text(d);
        return;
    }
    int several = d->group_count && d->groups[d->group].first != d->groups[d->group].last;
    *(int32_t *)(d->left + 32) = several;
    *(int32_t *)(d->right + 32) = several;
}

// 0800F9BE. After a melt: open or close the sheet text, otherwise end of the scene.
int database_faded(Database *d) {
    if (!d->confirmed)
        return finish_button_scene(&d->scene);
    if (d->detail) {
        d->detail = 0;
        d->confirmed = 0;
        stop_sound(SOUND_SCROLL);
    } else {
        const Record *r = &RECORDS[d->records[d->record]];
        // The rectangle, then the line measured: beginning, continuation, width, end of text.
        union {
            Rect area;
            struct {
                const char *start, *next;
                int32_t width, done;
            } line;
        } u = {{0, 0, 160, 64}};
        uint32_t context[9];
        CALL(void (*)(void *, uintptr_t, const Rect *), 0x0801fa3d)(context, SMALL_FONT, &u.area);
        u.line.next = r->text[LANGUAGE];
        int lines = 0;
        do {
            CALL(void (*)(void *, const char *, int, void *), 0x0801fcad)
            (context, u.line.next, 160, &u);
            __asm__ volatile("" : : : "memory");
            lines++;
        } while (!u.line.done);
        d->scroll_end = 16 * lines - 56;
        if (d->scroll_end < 0)
            d->scroll_end = 0;
        d->scroll = 0;
        d->scrolling = 0;
        d->detail = 1;
    }
    draw_database(d);
    d->scene.fade = 0;
    d->scene.choice = 0;
    d->scene.closing = 0;
    d->scene.pressed = 0;
    return 0;
}

// 0800FA78
void cancel_database(Database *d) {
    if (d->detail == 1) {
        begin_scene_close(&d->scene);
        IO16(0x50) = 0x3e41;
    } else {
        cancel_button_scene(&d->scene);
    }
}

static void select_group(Database *d, int n) {
    d->group = n;
    d->record = d->groups[n].first;
    draw_database(d);
    play(SOUND_MOVE);
}

// 0800FA94. High, low and A in the list.
void database_list_keys(Database *d) {
    if (KEYS[10] & 0x40 && d->group)
        select_group(d, d->group - 1);
    if (KEYS[10] & 0x80 && d->group_count - 1 > d->group)
        select_group(d, d->group + 1);
    if (d->group_count && KEYS[10] & 1) {
        begin_scene_close(&d->scene);
        IO16(0x50) = 0x3e41;
        d->confirmed = 1;
    }
}

// 0800FB3E. High and low held in the text, with continuous sound.
void database_text_keys(Database *d) {
    int moved = 0;
    if (KEYS[9] & 0x40 && d->scroll) {
        d->scroll--;
        scroll_record_text(d);
        moved = 1;
    }
    if (KEYS[9] & 0x80 && d->scroll < d->scroll_end) {
        d->scroll++;
        scroll_record_text(d);
        moved = 1;
    }
    if (d->scrolling != moved) {
        d->scrolling = moved;
        if (moved)
            play(SOUND_SCROLL);
        else
            stop_sound(SOUND_SCROLL);
    }
    if (KEYS[10] & 1)
        invoke(d, 28);
}

// 0800FBCE. Left and right between the records of the same name.
void tick_database(Database *d) {
    unsigned keys = KEYS[10];
    if (d->group_count && d->groups[d->group].first != d->groups[d->group].last) {
        if (keys & 0x20) {
            if (--d->record < d->groups[d->group].first)
                d->record = d->groups[d->group].last;
            draw_database(d);
            play(SOUND_MOVE);
        }
        if (KEYS[10] & 0x10) {
            if (++d->record > d->groups[d->group].last)
                d->record = d->groups[d->group].first;
            draw_database(d);
            play(SOUND_MOVE);
        }
    } else if (keys & 0x30) {
        play(SOUND_REFUSED);
    }
    if (d->detail)
        database_text_keys(d);
    else
        database_list_keys(d);
}

static void *add_arrow(uintptr_t place, int direction) {
    void *arrow = CALL(void *(*)(void *, uintptr_t, int), 0x08016f19)(0, place, direction);
    add_sprite(arrow);
    return arrow;
}

// 0800FCC0
void open_database(Database *d) {
    clear_words(0x06000000, 16);
    Rect screen = {0, 0, 30, 20};
    number_cells(&screen, 0x0600f800, 1);
    clear_words(0x0600f000, 512);
    Rect list = {5, 11, 25, 19};
    number_cells(&list, 0x0600f000, 608);
    d->up = add_arrow(0x0802baa8, 1);
    d->down = add_arrow(0x0802baa8, 0);
    d->left = add_arrow(0x0802bba8, 2);
    d->right = add_arrow(0x0802bba8, 3);
    draw_database(d);
    for (int x = 16; x <= 216; x += 200)
        for (int y = 104; y <= 136; y += 8)
            add_spark(x, y);
    IO16(0x08) = 0x1e83;
    IO16(0x0e) = 0x1f83;
    IO16(0x10) = 0;
    IO16(0x12) = 0;
    IO16(0x1c) = 0;
    IO16(0x1e) = 0;
    IO8(0x52) = 0;
    IO8(0x53) = 0;
    IO16(0x50) = 0x3f5f;
    IO16(0x00) = 0x1940;
    load_palettes();
}

// 0800FEBC
ViewScene *create_view_scene(ViewScene *v) {
    if (!v) {
        v = allocate(32944);
        if (!v)
            return 0;
    }
    init_button_scene(&v->scene);
    v->scene.methods = 0x080248a4;
    v->scene.methods2 = 0x080248a4 + 72;
    v->unknown32936 = 0;
    v->area[0] = 0;
    v->area[1] = 0;
    v->area[2] = 240;
    v->area[3] = 160;
    v->unknown32940 = CALL(int (*)(void *), 0x08009111)(ROSTER);
    *(ViewScene **)0x03001224 = v;
    return v;
}
