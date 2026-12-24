// Menu screens: settings, pauses, backups, language and character choice.
#include "actor_types.h"
#pragma GCC optimize("no-ipa-ra", "no-tree-loop-distribute-patterns")

#define KEYS (((const uint16_t *)0x0300229c)[10]) // Pressed keys
#define ACTORS ((void *)0x030013b0)
#define STAGE 0x03000f0cu
#define ACTIVE_PARTY ((Party *)0x030010ac)
#define SETTINGS ((uint8_t *)0x03001210) // four bytes, last language
#define ZONES ((uint32_t *)0x030021bc)
#define TEXTS ((const char *const(*)[5])0x086c9044) // five languages per text
#define REG8(offset) (*(volatile uint8_t *)(0x04000000 + (offset)))
#define REG16(offset) (*(volatile uint16_t *)(0x04000000 + (offset)))
#define FRONT 0x0600f000u // screen cards
#define MIDDLE 0x0600e800u
#define GREY ((const uint8_t *)0x086a89f8) // colors of an unselected character

#define CREATE_CANVAS CALL(void *(*)(void *, int, int), 0x0802130d)
#define DESTROY_CANVAS CALL(Void2, 0x0802135b)
#define FILL CALL(void (*)(uint32_t, int, uint32_t), 0x080223c9)
#define COPY_CANVAS CALL(void (*)(const Canvas *, uintptr_t), 0x08023b65)
#define UNPACK_RAW CALL(void (*)(uint32_t, uintptr_t), 0x08023b59)
#define UNPACK_IMAGE CALL(void (*)(uintptr_t, uint32_t), UNPACK)
#define WRITE CALL(void (*)(Canvas *, const char *), 0x0801fae7)
#define WRITE_WRAPPED CALL(void (*)(Canvas *, int, const char *), 0x0801fbb3)
#define NUMBER_CELLS CALL(void (*)(const Rect *, uintptr_t, int), 0x0801f9b9)
#define ADD_ACTOR CALL(void (*)(void *, void *), 0x0801e0c9)
#define REMOVE_ACTOR CALL(void (*)(void *, void *), 0x0801e0db)
#define TICK_ACTORS CALL(Void1, 0x0801e1b5)
#define DRAW_ACTORS CALL(Void1, 0x0801e2e9)
#define SHOW_ACTORS CALL(Void1, 0x0801e2b7)
#define CHANGE_SCENE CALL(Void1, 0x0801f77f)
#define RUN_SCENE CALL(int (*)(void *), 0x0801f7a5)
#define NEW_TITLE CALL(void *(*)(void *), 0x0800b7d1)
#define SAVE_SETTINGS CALL(Void1, 0x0800952b)
#define NEW_PERSON CALL(Actor *(*)(void *, int, int, int), 0x08015ed5)
#define KIND_OBJECT CALL(int (*)(int), 0x080061bd)

enum {
    KEY_A = 1,
    KEY_B = 2,
    KEY_SELECT = 4,
    KEY_START = 8,
    KEY_RIGHT = 16,
    KEY_LEFT = 32,
    KEY_UP = 64,
    KEY_DOWN = 128
};
enum { SOUND_OK = 0x084b86c4, SOUND_REFUSED = 0x084b873c, SOUND_MOVE = 0x084b88a4 };

// 56 bytes drawing area, with its text.
typedef struct {
    uint8_t mode, spacing, pad2[2];   // text alignment, interline added
    int32_t x, y;                     // +4
    uintptr_t font;                   // +12
    Rect clip;                        // +16
    uintptr_t plot;                   // +32
    uint32_t pixels;                  // +36
    uint8_t colour, border, pad42[2]; // +40
    int32_t width, height;            // +44
    uint32_t size;                    // +52
} Canvas;
_Static_assert(sizeof(Canvas) == 56, "Canvas");

// Common header: melted input (0), run (1), melted output (2).
typedef struct {
    uintptr_t methods;
    uint8_t level, phase, pad6[2];
} Screen;

// 20-byte button.
typedef struct {
    uintptr_t methods;
    Canvas *canvas;
    uint8_t look, code, pad10[2];
    uintptr_t vram;
    const void *kind;
} Button;
_Static_assert(sizeof(Button) == 20, "Button");
#define BUTTON_METHODS 0x08024064

static void *allocate(unsigned bytes) { return CALL(void *(*)(unsigned), ALLOC)(bytes); }

static void sound(uint32_t which) {
    CALL(void (*)(uintptr_t, uint32_t, int, int), PLAY_SOUND)(0x03002c80, which, 64, 0);
}

static void number_cells(int left, int top, int right, int bottom, uintptr_t map, int first) {
    Rect r = {left, top, right, bottom};
    NUMBER_CELLS(&r, map, first);
}

// Barriers keep the order of the writings around the copy.
static inline void copy_dma(uintptr_t from, uintptr_t to, unsigned count, unsigned control) {
    __asm__ volatile("" : : : "memory");
    DMA3[0] = from;
    DMA3[1] = to;
    ((volatile uint16_t *)DMA3)[4] = count;
    ((volatile uint16_t *)DMA3)[5] = control;
    __asm__ volatile("" : : : "memory");
}

static inline void resize(Canvas *c, int side) {
    c->width = c->height = side;
    c->size = side * side;
    c->clip.right = side;
    c->clip.bottom = side;
}

static void clear_canvas(Canvas *c, int value) { FILL(c->pixels, value, c->size); }

static void use_font(Canvas *c) {
    c->font = 0x08695dd0;
    c->plot = 0x08021373;
    c->colour = 1;
}

static void write_at(Canvas *c, int x, int y, int text) {
    c->x = x;
    c->y = y;
    WRITE(c, TEXTS[text][SETTINGS[3]]);
}

static void set_button(Button *b, Canvas *c, int code, int kind, uintptr_t vram, int enabled) {
    CALL(void (*)(Button *, Canvas *, int, int, uintptr_t, int), 0x0800ebbd)
    (b, c, code, kind, vram, enabled);
}

static void draw_button(Button *b) { ((Void1)method(b, 0))(b); }

static void push_scene(uintptr_t methods, int value) {
    uint32_t *scene = allocate(12);
    if (scene) {
        scene[0] = methods;
        scene[1] = 0;
        scene[2] = value;
    }
    RUN_SCENE(scene);
}

static void blank_scene(void) {
    uint32_t *scene = allocate(4);
    if (scene)
        *scene = 0x08023d34;
    CHANGE_SCENE(scene);
}

// ---- Common to screens ----

// 0800C258 : gridded background that scrolls and palette of the decor
void load_menu_backdrop(void) {
    Canvas c;
    const int32_t *scroll = (const int32_t *)0x03001218;
    REG16(14) = 0x1f83;
    REG16(28) = scroll[1];
    REG16(30) = scroll[2];
    CREATE_CANVAS(&c, 128, 128);
    UNPACK_IMAGE(0x0869ff40, c.pixels);
    COPY_CANVAS(&c, 0x06000000);
    number_cells(0, 0, 16, 16, 0x0600f800, 0);
    number_cells(16, 0, 32, 16, 0x0600f800, 0);
    number_cells(0, 16, 16, 32, 0x0600f800, 0);
    number_cells(16, 16, 32, 32, 0x0600f800, 0);
    copy_dma(0x086a85f8, 0x05000000, 256, 0x8000);
    DESTROY_CANVAS(&c, 0);
}

// 0800C300: background scrolling, one pixel all four images
void scroll_menu_backdrop(void) {
    int32_t *scroll = (int32_t *)0x03001218;
    __asm__("" : "+r"(scroll));
    int left = --scroll[0];
    __asm__("" : "+r"(left) : : "memory");
    if (left > 0)
        return;
    scroll[0] = 4;
    int x = scroll[1], last = 127;
    __asm__("" : "+l"(last));
    scroll[1] = --x;
    __asm__("" : "+l"(x) : : "memory");
    if (x < 0)
        scroll[1] = last;
    int y = scroll[2] - 1;
    if (y < 0) {
        __asm__("");
        y = last;
    }
    scroll[2] = y;
    scroll++;
    uint16_t *offset = (uint16_t *)0x0400001c;
    __asm__("" : "+r"(offset), "+r"(scroll) : : "memory");
    x = scroll[0];
    y = scroll[1];
    __asm__("" : "+l"(x), "+l"(y));
    offset[0] = x;
    offset[1] = y;
}

// 0800C334: melted inlet, running, melted out
__attribute__((optimize("no-reorder-blocks"))) int tick_menu_phase(Screen *s) {
    CALL(int (*)(void), 0x080218ad)();
    unsigned phase = s->phase;
    __asm__ goto("" : : : : closing, running); // keep the three suites in written order
    if (phase > 1)
        goto closing;
    if (phase == 1)
        goto running;
    ((Void2)method(s, 28))(s, ++s->level);
    if (s->level < 32)
        return 0;
    s->phase = 1;
    return ((Int1)method(s, 32))(s);
closing:
    if (phase != 2)
        return 0;
    ((Void2)method(s, 40))(s, --s->level);
    int level = s->level, waiting = 0;
    __asm__("" : "+l"(waiting));
    if (level != waiting)
        return waiting;
    s->phase = level; // zero
    return ((Int1)method(s, 44))(s);
running:;
    Int1 run = (Int1)method(s, 36);
    int idle = 0;
    __asm__("" : "+l"(run) : "l"(idle));
    return run(s);
}

// 0800C3B6, 0800C3C4: mixing of both planes
void blend_menu(Screen *s, int level) {
    (void)s;
    level >>= 1;
    REG8(82) = level;
    REG8(83) = 16 - level;
}

// 0800D784, 0800D78C: foreground alone
void blend_menu_front(Screen *s, int level) {
    (void)s;
    REG8(82) = level >> 1;
}

// ---- Settings ----

typedef struct {
    Screen screen;
    int32_t choice; // +8
    uint8_t pad12[168];
    Button buttons[3]; // +180
    uint8_t saved[4];  // +240: settings at opening
} Options;
_Static_assert(__builtin_offsetof(Options, saved) == 240, "Options");
#define DRAW_OPTIONS CALL(Void1, 0x0800bce5)
#define TICK_CHOICE CALL(int (*)(Button *), 0x0800edd7)

static void refresh_options(Options *o) {
    DRAW_OPTIONS(o);
    sound(SOUND_MOVE);
}

// 0800BFE4
int tick_options(Options *o) {
    unsigned choice = o->choice;
    if (choice == 0) {
        if (KEYS & KEY_LEFT) {
            SETTINGS[3] = SETTINGS[3] ? SETTINGS[3] - 1 : 4;
            sound(SOUND_MOVE);
            DRAW_OPTIONS(o);
        }
        if (KEYS & KEY_RIGHT) {
            SETTINGS[3] = SETTINGS[3] < 4 ? SETTINGS[3] + 1 : 0;
            sound(SOUND_MOVE);
            DRAW_OPTIONS(o);
        }
    } else if (choice < 4) {
        TICK_CHOICE(&o->buttons[choice - 1]);
    } else if (choice < 6 && KEYS & (KEY_LEFT | KEY_RIGHT)) {
        o->choice = choice ^ 1;
        refresh_options(o);
    }
    if (KEYS & (KEY_A | KEY_START)) {
        sound(SOUND_OK);
        o->screen.phase = 2;
    }
    if (KEYS & KEY_UP) {
        if (o->choice == 5)
            o->choice = 3;
        else if (--o->choice < 0)
            o->choice = 4;
        refresh_options(o);
    }
    if (KEYS & KEY_DOWN) {
        if (++o->choice >= 5)
            o->choice = 0;
        refresh_options(o);
    }
    if (KEYS & KEY_SELECT) {
        if (++o->choice >= 6)
            o->choice = 0;
        refresh_options(o);
    }
    if (KEYS & KEY_B) {
        for (int i = 0; i < 4; i++)
            SETTINGS[i] = o->saved[i];
        CALL(Void2, 0x0800942b)(SETTINGS, SETTINGS[2]);
        CALL(Void2, 0x08009419)(SETTINGS, SETTINGS[1]);
        refresh_options(o);
        o->choice = 5;
        o->screen.phase = 2;
    }
    return 0;
}

// 0800C224
int leave_options(Options *o) {
    if (o->choice == 4) {
        RUN_SCENE(CALL(void *(*)(void *, int), 0x0800a175)(0, 0));
        ((Void1)method(o, 4))(o);
    } else {
        CHANGE_SCENE(NEW_TITLE(0));
    }
    return 0;
}

// ---- Break menu settings page ----

typedef struct {
    Screen screen;
    uint8_t pad8[4];
    Canvas canvas12, canvas68, canvas124;
    uint8_t pad180[100];
    int32_t way;        // +280: output requested, read by 0800AE90
    int32_t choice;     // +284
    Canvas gauge, mark; // +288, +344
    uint32_t saved;     // +400: settings at opening
    Button buttons[3];  // +404
} PauseOptions;
_Static_assert(__builtin_offsetof(PauseOptions, choice) == 284, "choice");
_Static_assert(sizeof(PauseOptions) == 464, "PauseOptions");

// 0800C3F4
PauseOptions *create_pause_options(PauseOptions *p) {
    if (!p && !(p = allocate(sizeof *p)))
        return 0;
    CALL(Void1, 0x0800a769)(p);
    p->screen.methods = 0x08024160;
    CREATE_CANVAS(&p->gauge, 96, 24);
    CREATE_CANVAS(&p->mark, 8, 16);
    for (int i = 0; i < 4; i++)
        ((uint8_t *)&p->saved)[i] = SETTINGS[i];
    CALL(void (*)(void *, void *, int, uintptr_t), 0x0802257d)
    (p->buttons, p + 1, sizeof(Button), 0x08026ab1);
    p->choice = 0;
    return p;
}

// 0800C464
void destroy_pause_options(PauseOptions *p, int release) {
    p->screen.methods = 0x08024160;
    if (p->saved != *(const uint32_t *)SETTINGS)
        SAVE_SETTINGS(SETTINGS);
    DESTROY_CANVAS(&p->mark, 0);
    DESTROY_CANVAS(&p->gauge, 0);
    DESTROY_CANVAS(&p->canvas124, 0);
    DESTROY_CANVAS(&p->canvas68, 0);
    DESTROY_CANVAS(&p->canvas12, 0);
    p->screen.methods = 0x08023bd0;
    if (release)
        CALL(Void1, FREE)(p);
}

// 0800C4CA, 0800C4CE, 0800C77A, 0800C77E, 0800C782
int pause_value_1(void) { return 1; }
int pause_value_4(void) { return 4; }
int pause_value_17(void) { return 17; }
int pause_value_14(void) { return 14; }

// 0800C4D2: no call found in the cartridge
void draw_pause_choices(PauseOptions *p) {
    for (int i = 0; i < 3; i++)
        ((Void2)method(&p->buttons[i], 0))(&p->buttons[i], p->choice == i);
}

static int choice_colour(const PauseOptions *p, int row) { return p->choice == row ? 41 : 2; }

// 0800C508
void draw_pause_options(PauseOptions *p) {
    static const uint8_t names[3] = {10, 11, 12}; // 0802B224
    Canvas c;
    CREATE_CANVAS(&c, 104, 64);
    use_font(&c);
    c.mode = 0;
    clear_canvas(&c, 149);
    for (int i = 0; i < 3; i++) {
        c.border = choice_colour(p, i);
        write_at(&c, 0, 24 * i + 11, names[i]);
    }
    COPY_CANVAS(&c, 0x06007e40);
    DESTROY_CANVAS(&c, 0);
    CREATE_CANVAS(&c, 208, 8);
    use_font(&c);
    clear_canvas(&c, 149);
    c.mode = 0;
    c.border = choice_colour(p, 3);
    write_at(&c, 0, 7, 18);
    c.mode = 2;
    c.border = choice_colour(p, 4);
    write_at(&c, 208, 7, 13);
    COPY_CANVAS(&c, 0x06009840);
    DESTROY_CANVAS(&c, 0);
    draw_pause_choices(p);
    copy_dma(0x0600e000, FRONT, 512, 0x8400);
}

// 0800C6A0
void start_pause_options(PauseOptions *p) {
    number_cells(2, 4, 15, 12, 0x0600e000, 505);
    number_cells(2, 14, 28, 15, 0x0600e000, 609);
    number_cells(16, 4, 28, 7, 0x0600e000, 397);
    number_cells(16, 7, 28, 10, 0x0600e000, 433);
    number_cells(16, 10, 28, 13, 0x0600e000, 469);
    for (int i = 0; i < 3; i++)
        CALL(void (*)(Button *, Canvas *, Canvas *, uintptr_t, int), 0x0800edcb)
        (&p->buttons[i], &p->gauge, &p->mark, 0x06006340 + 0x900 * i, i);
    draw_pause_options(p);
}

// 0800C786
void *open_pause_b0d4(void) { return CALL(void *(*)(void *), 0x0800b0d5)(0); }

// 0800C790
void *open_pause_b4fc(void) { return CALL(void *(*)(void *), 0x0800b4fd)(0); }

static int refresh_pause(PauseOptions *p) {
    draw_pause_options(p);
    sound(SOUND_MOVE);
    return 1;
}

// 0800C79A
int tick_pause_options(PauseOptions *p) {
    unsigned choice = p->choice;
    if (choice < 3) {
        if (TICK_CHOICE(&p->buttons[choice]))
            return 1;
    } else if (choice == 3) {
        if (KEYS & (KEY_A | KEY_START)) {
            // Field sheet on the stack: the whole map, a script.
            struct {
                uint32_t create, source;
                int16_t area[4];
                uint32_t script;
            } entry;
            entry.source = 0x0801f2f1;
            entry.area[0] = entry.area[1] = -32768;
            entry.area[2] = entry.area[3] = 32767;
            entry.script = 0x086eb818;
            __asm__("" : "=m"(entry.create)); // not initialized, as in the cartridge
            uint32_t zone = CALL(uint32_t(*)(const void *), 0x0801ebd9)(&entry);
            uint32_t n = ZONES[0];
            ZONES[0] = n + 1;
            ZONES[n + 1] = zone;
            CALL(Void1, 0x0800ac8f)(p);
        }
        if (KEYS & (KEY_LEFT | KEY_RIGHT)) {
            p->choice = 4;
            return refresh_pause(p);
        }
    } else if (choice == 4) {
        if (KEYS & (KEY_LEFT | KEY_RIGHT)) {
            p->choice = 3;
            return refresh_pause(p);
        }
        if (KEYS & (KEY_A | KEY_START)) {
            p->choice = 10;
            p->screen.phase = 2;
            sound(SOUND_OK);
            REG16(80) = 0x84e;
        }
    }
    if (KEYS & KEY_UP) {
        if (p->choice == 4)
            p->choice = 2;
        else if (--p->choice < 0)
            p->choice = 3;
        return refresh_pause(p);
    }
    if (KEYS & KEY_DOWN) {
        if (++p->choice > 3)
            p->choice = 0;
        return refresh_pause(p);
    }
    return 0;
}

// 0800C97C
int leave_pause_options(PauseOptions *p) {
    if (p->choice != 10)
        return CALL(Int1, 0x0800ae91)(p);
    RUN_SCENE(CALL(void *(*)(void *, int), 0x0800a175)(0, 0));
    p->choice = 3;
    ((Void1)method(p, 4))(p);
    return 0;
}

// ---- Choice of a backup ----

typedef struct {
    Screen screen;
    uint8_t erasing, code; // +8: erasure; +9: button pressed
    uint8_t clock, pad11;
    int32_t frame;                   // +12
    int32_t row;                     // +16: 0 to 2, 3 to exit
    uint8_t slots[3][356];           // +20: three parts
    uint8_t members[72];             // +1088
    Button play, erase;              // +1160, +1180
    Canvas title, icon, names, tile; // +1200, +1256, +1312, +1368
    uintptr_t vram;                  // +1424
    const uint32_t *animation;       // +1428
    Actor *people[3][6];             // +1432
    Actor *current;                  // +1504
} SaveMenu;
_Static_assert(__builtin_offsetof(SaveMenu, play) == 1160, "play");
_Static_assert(__builtin_offsetof(SaveMenu, vram) == 1424, "vram");
_Static_assert(sizeof(SaveMenu) == 1508, "SaveMenu");
#define SLOT_USED CALL(Int2, 0x080092bb)
#define SLOT_MEMBERS CALL(Int2, 0x080092fb)
#define SLOT_MEMBER CALL(Int2, 0x0800935f)
#define MEMBER_READY CALL(int (*)(void *, int, int), 0x0800933b)
#define ANY_SLOT CALL(Int1, 0x08009299)

// 0800C9B4
SaveMenu *create_save_menu(SaveMenu *s) {
    if (!s && !(s = allocate(sizeof *s)))
        return 0;
    s->screen.level = 0;
    s->screen.phase = 0;
    s->screen.methods = 0x08023f98;
    CALL(Void1, 0x08009225)(s->slots);
    s->play.methods = BUTTON_METHODS;
    s->erase.methods = BUTTON_METHODS;
    CREATE_CANVAS(&s->title, 176, 24);
    CREATE_CANVAS(&s->icon, 24, 24);
    CREATE_CANVAS(&s->names, 64, 112);
    CREATE_CANVAS(&s->tile, 32, 32);
    s->row = 0;
    s->code = 0;
    s->erasing = 0;
    s->clock = 100;
    s->frame = 255;
    use_font(&s->title);
    s->title.font = 0x08694a54;
    s->title.mode = 1;
    s->title.x = 88;
    s->title.y = 16;
    use_font(&s->names);
    s->names.border = 2;
    s->names.mode = 1;
    s->names.spacing = 8;
    s->current = 0;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < SLOT_MEMBERS(s->slots, i); j++) {
            int kind = CALL(int (*)(void *, int, int), 0x0800938d)(s->slots, i, j);
            Actor *a = NEW_PERSON(0, kind, 16 * j + 48, 40 * i + 56);
            s->people[i][j] = a;
            if (!MEMBER_READY(s->slots, i, j)) {
                a->direction = 1;
                if (a->remap != GREY)
                    CALL(void (*)(Actor *, const uint8_t *), 0x08014703)(a, GREY);
            }
            ADD_ACTOR(ACTORS, a);
        }
    return s;
}

// 0800CAFE
void destroy_save_menu(SaveMenu *s, int release) {
    s->screen.methods = 0x08023f98;
    for (int i = 0; i < 3; i++)
        for (int j = 0; j < SLOT_MEMBERS(s->slots, i); j++)
            REMOVE_ACTOR(ACTORS, s->people[i][j]);
    DRAW_ACTORS(ACTORS);
    SHOW_ACTORS(ACTORS);
    DESTROY_CANVAS(&s->tile, 0);
    DESTROY_CANVAS(&s->names, 0);
    DESTROY_CANVAS(&s->icon, 0);
    DESTROY_CANVAS(&s->title, 0);
    s->screen.methods = 0x08023bd0;
    if (release)
        CALL(Void1, FREE)(s);
}

// 0800CBA2
void select_save_row(SaveMenu *s) {
    Canvas *c = &s->tile;
    resize(c, 16);
    UNPACK_IMAGE(0x086a1fbc, c->pixels);
    COPY_CANVAS(c, 0x06007940);
    UNPACK_IMAGE(0x086a24ac, c->pixels);
    COPY_CANVAS(c, 0x06007a40);
    UNPACK_IMAGE(0x086a29d0, c->pixels);
    COPY_CANVAS(c, 0x06007b40);
    s->vram = 0x06007940 + s->row * 256;
    s->animation = ((const uint32_t *const *)0x0802b260)[s->row];
    UNPACK_RAW(c->pixels, s->animation[1]);
    COPY_CANVAS(c, s->vram);
    resize(c, 32);
    if (s->current)
        ((Void2)method(s->current, 40))(s->current, 0);
    if (!SLOT_USED(s->slots, s->row)) {
        s->current = 0;
        return;
    }
    Actor *a = s->people[0][SLOT_MEMBER(s->slots, s->row) + 6 * s->row];
    s->current = a;
    ((Void2)method(a, 40))(a, 1);
}

// 0800CCD0: box frame around a non-empty rectangle
void draw_save_frame(const SaveMenu *s, const Rect *r, int row) {
    (void)s;
    int width = r->right - r->left, height = r->bottom - r->top, n;
    uint16_t *p = (uint16_t *)((const uint32_t *)0x0802b254)[row] + 32 * r->top + r->left - 33;
    *p++ = 256;
    n = width;
    do
        *p++ = 257;
    while (--n);
    *p = 258;
    p += 31 - width;
    do {
        *p = 259;
        p += width + 1;
        *p = 261;
        p += 31 - width;
    } while (--height);
    *p++ = 262;
    n = width;
    do
        *p++ = 263;
    while (--n);
    *p = 264;
}

// 0800CD54
void draw_save_names(SaveMenu *s) {
    Canvas *c = &s->names;
    Rect r = {4, 3, 20, 19};
    clear_canvas(c, 0);
    *(uint16_t *)0x03003910 = 260;
    copy_dma(0x03003910, MIDDLE, 1024, 0x8100);
    CALL(void (*)(const Rect *, uintptr_t, int), 0x0801f975)(&r, FRONT, 260);
    for (int i = 0; i < 3; i++) {
        r.left = 5;
        r.top = 5 * i + 4;
        r.bottom = 5 * i + 8;
        if (SLOT_USED(s->slots, i)) {
            const char *name = CALL(const char *(*)(void *, int), 0x080092d1)(s->slots, i);
            struct {
                const char *start, *end;
                int32_t width, done;
            } line;
            Rect area = {0, 0, 64, 32};
            uint32_t box[9];
            int lines = 0;
            CALL(void (*)(void *, uintptr_t, const Rect *), 0x0801fa3d)(box, 0x08695dd0, &area);
            line.end = name;
            do {
                CALL(void (*)(void *, const char *, int, void *), 0x0801fcad)
                (box, line.end, 64, &line);
                lines++;
            } while (!line.done);
            c->y = 40 * i + 22 - 4 * lines;
            c->x = 32;
            WRITE_WRAPPED(c, 64, name);
            r.right = r.left + 2 * SLOT_MEMBERS(s->slots, i) + 2;
        } else {
            r.right = r.left + 4;
            NUMBER_CELLS(&r, FRONT, 497);
            c->y = 40 * i + 16;
            c->x = 32;
            WRITE_WRAPPED(c, 64, TEXTS[7][SETTINGS[3]]);
        }
        draw_save_frame(s, &r, i);
    }
    COPY_CANVAS(c, 0x060052c0);
}

// 0800CE84: title and buttons according to the mode
void draw_save_title(SaveMenu *s) {
    clear_canvas(&s->title, 0);
    clear_canvas(&s->tile, 0);
    clear_canvas(&s->icon, 0);
    Void1 raise = CALL(Void1, 0x0800ec17), disable = CALL(Void1, 0x0800ec29);
    int first = 149, second = 134;
    if (s->erasing) {
        s->title.border = 41;
        WRITE(&s->title, TEXTS[6][SETTINGS[3]]);
        raise(&s->play);
        disable(&s->erase);
        first = 5;
        second = 8;
    } else {
        s->title.border = 6;
        WRITE(&s->title, TEXTS[5][SETTINGS[3]]);
        disable(&s->play);
        (ANY_SLOT(s->slots) ? raise : disable)(&s->erase);
    }
    CALL(void (*)(Canvas *, uintptr_t, int, int), 0x080216b3)(&s->icon, 0x0802b244, first, second);
    COPY_CANVAS(&s->icon, 0x06004000);
    COPY_CANVAS(&s->title, 0x06004240);
}

// 0800CF8C
void start_save_menu(SaveMenu *s) {
    Canvas *c = &s->tile;
    resize(c, 32);
    UNPACK_IMAGE(0x086a33cc, c->pixels);
    COPY_CANVAS(c, 0x06007c40);
    *(uint32_t *)0x03003914 = 0;
    copy_dma(0x03003914, 0x06004100, 16, 0x8500);
    *(uint16_t *)0x03003910 = 260;
    copy_dma(0x03003910, MIDDLE, 2048, 0x8100);
    number_cells(4, 0, 26, 3, FRONT, 265);
    number_cells(20, 4, 28, 18, FRONT, 331);
    number_cells(0, 0, 4, 3, FRONT, 453);
    set_button(&s->play, c, 1, 9, 0x06007140, 1);
    number_cells(26, 0, 30, 3, FRONT, 469);
    set_button(&s->erase, c, 2, 8, 0x06007540, 1);
    draw_save_title(s);
    draw_save_names(s);
    select_save_row(s);
    number_cells(2, 5, 4, 7, FRONT, 485);
    number_cells(2, 10, 4, 12, FRONT, 489);
    number_cells(2, 15, 4, 17, FRONT, 493);
    REG16(10) = 0x1d83;
    REG16(12) = 0x1e83;
    REG16(0) = 0x1e40;
}

// 0800D0FA: animated marker and characters
void animate_save_menu(SaveMenu *s) {
    int frame = ++s->clock >> 2;
    if (frame > 7)
        frame = 0;
    if (s->frame != frame) {
        Canvas *c = &s->tile;
        s->frame = frame;
        UNPACK_RAW(c->pixels, s->animation[frame + 1]);
        resize(c, 16);
        COPY_CANVAS(c, s->vram);
        resize(c, 32);
    }
    TICK_ACTORS(ACTORS);
    DRAW_ACTORS(ACTORS);
}

// 0800D172
int tick_save_menu(SaveMenu *s) {
    SHOW_ACTORS(ACTORS);
    return tick_menu_phase(&s->screen);
}

static void next_row(SaveMenu *s) {
    if (++s->row >= 3)
        s->row = 0;
}

static void next_used_row(SaveMenu *s) {
    do
        next_row(s);
    while (!SLOT_USED(s->slots, s->row));
}

static void move_save_row(SaveMenu *s) {
    sound(SOUND_MOVE);
    select_save_row(s);
}

static void erase_save(SaveMenu *s) {
    for (int n = 0; n < SLOT_MEMBERS(s->slots, s->row); n++)
        REMOVE_ACTOR(ACTORS, s->people[0][6 * s->row + n]);
    s->current = 0;
    CALL(Void2, 0x080093e3)(s->slots, s->row);
    if (ANY_SLOT(s->slots)) {
        next_used_row(s);
    } else {
        s->erasing = 0;
        draw_save_title(s);
        s->row = 0;
    }
    select_save_row(s);
    draw_save_names(s);
}

// Next character in one direction; true if another is available.
static int change_member(SaveMenu *s, int n, int step) {
    int count = step > 0 ? SLOT_MEMBERS(s->slots, s->row) : 6;
    for (n += step; n >= 0 && n < count; n += step)
        if (MEMBER_READY(s->slots, s->row, n)) {
            CALL(void (*)(void *, int, int), 0x080093b7)(s->slots, s->row, n);
            move_save_row(s);
            return 1;
        }
    sound(SOUND_REFUSED);
    return 0;
}

// 0800D186
int control_save_menu(SaveMenu *s) {
    if (s->code) {
        int (*released)(Button *, uint8_t *) = CALL(int (*)(Button *, uint8_t *), 0x0800ec3b);
        if (released(&s->play, &s->code)) {
            s->erasing = 0;
            draw_save_title(s);
        }
        if (released(&s->erase, &s->code)) {
            s->erasing = 1;
            if (!SLOT_USED(s->slots, s->row))
                next_used_row(s);
            draw_save_title(s);
            select_save_row(s);
        }
        return 0;
    }
    CALL(void (*)(Button *, uint8_t *), 0x0800ec89)(&s->play, &s->code);
    CALL(void (*)(Button *, uint8_t *), 0x0800ec89)(&s->erase, &s->code);
    if (s->erasing) {
        if (KEYS & KEY_A) {
            sound(SOUND_OK);
            if (RUN_SCENE(CALL(void *(*)(void *), 0x0800a4c1)(0)) == 1)
                erase_save(s);
        }
        if (KEYS & KEY_UP) {
            do {
                if (--s->row < 0)
                    s->row = 2;
            } while (!SLOT_USED(s->slots, s->row));
            move_save_row(s);
        }
        if (KEYS & (KEY_DOWN | KEY_SELECT)) {
            next_used_row(s);
            move_save_row(s);
        }
    } else {
        if (KEYS & (KEY_A | KEY_START)) {
            s->screen.phase = 2;
            sound(SOUND_OK);
            REG16(80) = 0x3f5f;
            REG8(83) = 0;
        }
        if (KEYS & KEY_UP) {
            if (--s->row < 0)
                s->row = 2;
            move_save_row(s);
        }
        if (KEYS & (KEY_DOWN | KEY_SELECT)) {
            next_row(s);
            move_save_row(s);
        }
        if (SLOT_USED(s->slots, s->row)) {
            int n = SLOT_MEMBER(s->slots, s->row);
            if (KEYS & KEY_LEFT && change_member(s, n, -1))
                return 0;
            if (KEYS & KEY_RIGHT && change_member(s, n, 1))
                return 0;
        }
    }
    if (KEYS & KEY_B) {
        sound(SOUND_MOVE);
        s->row = 3;
        s->screen.phase = 2;
    }
    return 0;
}

// 0800D506
void fade_save_menu(SaveMenu *s, int level) {
    if (s->row == 3)
        blend_menu(&s->screen, level);
    else
        REG8(82) = level >> 1;
}

// 0800D51C: return to title, new part or cover
int leave_save_menu(SaveMenu *s) {
    if (s->row == 3) {
        CHANGE_SCENE(NEW_TITLE(0));
        return 0;
    }
    Party *party = ACTIVE_PARTY;
    Actor *(*load_map)(uintptr_t, int, int, const void *, int, int) =
        CALL(Actor * (*)(uintptr_t, int, int, const void *, int, int), 0x08004611);
    *(uint8_t *)0x030010a8 = s->row;
    *(uint16_t *)(STAGE + 8) = 0;
    *(uint32_t *)(STAGE + 4) = 0;
    if (SLOT_USED(s->slots, s->row)) {
        CALL(void (*)(void *, const void *, int), 0x08022359)(party, s->slots[s->row], 356);
        CALL(Void1, 0x08008e79)(party);
        const uint8_t *place = CALL(const uint8_t *(*)(Party *), 0x08009043)(party);
        blank_scene();
        load_map(STAGE, place[0], place[1], (uint8_t *)party + 352, ((uint8_t *)party)[4], 1);
        void *form = *(void *const *)(MEMBERS + 20 * party->roster[party->active].unknown8 + 16);
        ((Void1)method(form, 8))(form);
    } else {
        const uint8_t *place = (const uint8_t *)0x0804ec28;
        CALL(Void1, 0x08008bc9)(party);
        int exit = CALL(Int2, 0x0800429d)((void *)place, 0);
        const uint8_t *arrival =
            CALL(const uint8_t *(*)(const void *, int), 0x080042c9)(place, exit);
        blank_scene();
        Actor *a = load_map(STAGE, place[0], place[1], arrival + 48, exit, 1);
        ((Void2)method(a, 40))(a, 38);
    }
    push_scene(0x08023e40, 4);
    return 0;
}

// ---- Language choice ----

typedef struct {
    Screen screen;
    Canvas canvas; // +8
} LanguageMenu;
_Static_assert(sizeof(LanguageMenu) == 64, "LanguageMenu");

// 0800D670
LanguageMenu *create_language_menu(LanguageMenu *l) {
    if (!l && !(l = allocate(sizeof *l)))
        return 0;
    l->screen.level = 0;
    l->screen.phase = 0;
    l->screen.methods = 0x08024570;
    CREATE_CANVAS(&l->canvas, 240, 160);
    use_font(&l->canvas);
    l->canvas.font = 0x08693614;
    l->canvas.border = 2;
    l->canvas.mode = 1;
    return l;
}

// 0800D6B8
void draw_language_menu(LanguageMenu *l) {
    Canvas *c = &l->canvas;
    clear_canvas(c, 0);
    for (int i = 0; i < 5; i++) {
        c->y = 20 * i + 42;
        c->x = 120;
        c->border = SETTINGS[3] == i ? 41 : 2;
        WRITE(c, ((const char *const *)0x0802a964)[i]);
    }
    COPY_CANVAS(c, 0x06004000);
}

// 0800D70C
void start_language_menu(LanguageMenu *l) {
    REG16(80) = 0x3e5f;
    REG8(82) = 0;
    REG8(83) = 0;
    for (int offset = 16; offset < 32; offset += 2)
        REG16(offset) = 0;
    load_menu_backdrop();
    copy_dma(0x086a87f8, 0x05000200, 256, 0x8000);
    REG16(0) = 0xc00;
    REG16(12) = 0x1e83;
    number_cells(0, 0, 30, 20, FRONT, 256);
    draw_language_menu(l);
}

static void change_language(LanguageMenu *l, int allowed, int step) {
    if (allowed) {
        SETTINGS[3] += step;
        draw_language_menu(l);
    }
    sound(allowed ? SOUND_MOVE : SOUND_REFUSED);
}

// 0800D794
int tick_language_menu(LanguageMenu *l) {
    if (KEYS & KEY_UP)
        change_language(l, SETTINGS[3] != 0, -1);
    if (KEYS & KEY_DOWN)
        change_language(l, SETTINGS[3] < 4, 1);
    if (KEYS & (KEY_A | KEY_B)) {
        l->screen.phase = 2;
        sound(SOUND_OK);
    }
    return 0;
}

// 0800D84A
int leave_language_menu(void) {
    SAVE_SETTINGS(SETTINGS);
    return 1;
}

// ---- Choice of character ----

typedef struct {
    Screen screen;
    int32_t count; // +8
    struct {
        int32_t member;
        Actor *actor;
    } people[6];    // +12
    int32_t choice; // +60
    Actor *actor;   // +64 : chosen character
    void *picture;  // +68
    uint8_t flag72, flag73, pad74[2];
    Actor *focus;      // +76: player before opening
    Canvas canvas;     // +80
    Button buttons[4]; // +136
} MemberMenu;
_Static_assert(sizeof(MemberMenu) == 216, "MemberMenu");

// 0800D89C
MemberMenu *create_member_menu(MemberMenu *m) {
    if (!m && !(m = allocate(sizeof *m)))
        return 0;
    m->screen.level = 0;
    m->screen.phase = 0;
    m->screen.methods = 0x08024c48;
    m->count = 0;
    CREATE_CANVAS(&m->canvas, 32, 32);
    for (int i = 0; i < 4; i++)
        m->buttons[i].methods = BUTTON_METHODS;
    m->focus = FOCUS;
    CALL(Void1, 0x0801e75b)(ACTORS);
    m->flag73 = 0;
    m->flag72 = 0;
    return m;
}

static int member_ready(const MemberMenu *m, int i) {
    return ACTIVE_PARTY->roster[m->people[i].member].flags & 2;
}

// 0800D8F4: -1 if there is no
int next_ready_member(const MemberMenu *m) {
    for (int i = m->choice + 1; i < m->count; i++)
        if (member_ready(m, i))
            return i;
    return -1;
}

// 0800D92E: -1 if none
int previous_ready_member(const MemberMenu *m) {
    for (int i = m->choice - 1; i >= 0; i--)
        if (member_ready(m, i))
            return i;
    return -1;
}

static void place_button(MemberMenu *m, int i, int kind, uintptr_t vram, int enabled) {
    set_button(&m->buttons[i], &m->canvas, i + 1, kind, vram, enabled);
    draw_button(&m->buttons[i]);
}

static void load_image(int width, int height, uintptr_t image, uintptr_t vram, uintptr_t copy) {
    Canvas c;
    CREATE_CANVAS(&c, width, height);
    UNPACK_IMAGE(image, c.pixels);
    CALL(void (*)(Canvas *, uintptr_t), copy)(&c, vram);
    DESTROY_CANVAS(&c, 0);
}

// 0800D962
void start_member_menu(MemberMenu *m) {
    Party *party = ACTIVE_PARTY;
    CALL(void (*)(volatile uint32_t *, uintptr_t, uint32_t, unsigned), 0x0801f91b)
    (DMA3, 0x06000000, 0, 0x18000);
    int members = CALL(Int1, 0x08008da5)(party);
    int step = CALL(int (*)(int, int), 0x080223e1)(members, 144);
    if (step > 48)
        step = 48;
    int x = 112 - (step * (members - 1) >> 1);
    for (int i = 0; i < 6; i++) {
        const Stats *stats = &party->roster[i];
        if (!(stats->flags & 1))
            continue;
        if (party->active == i)
            m->choice = m->count;
        int n = m->count++;
        m->people[n].member = i;
        Actor *a = NEW_PERSON(0, KIND_OBJECT(MEMBERS[20 * stats->unknown8 + 1]), x, 83);
        m->people[n].actor = a;
        x += step;
        if (!member_ready(m, n)) {
            a->direction = 1;
            if (a->remap != GREY)
                CALL(void (*)(Actor *, const uint8_t *), 0x08014703)(a, GREY);
        }
    }
    for (int i = 0; i < m->count; i++)
        ADD_ACTOR(ACTORS, m->people[i].actor);
    Actor *chosen = m->people[m->choice].actor;
    m->actor = chosen;
    ((Void2)method(chosen, 40))(chosen, 1);
    ((Void1)method(m->actor, 12))(m->actor);
    Point offset = {16, 32};
    m->picture = CALL(void *(*)(void *, const void *, const Point *, int, uintptr_t),
                      0x0801d01d)(0, &m->actor->screen_x, &offset, 0, 0x08696984);
    ADD_ACTOR(ACTORS, m->picture);

    load_image(16, 16, 0x0869c4d0, 0x06000040, 0x080217f5);
    uint16_t *cell = (uint16_t *)0x0600f800;
    for (int y = 0; y < 32; y++)
        for (int column = 0; column < 32; column++)
            *cell++ = 1 + (column & 1) + 2 * (y & 1);
    number_cells(4, 6, 26, 13, MIDDLE, 8);
    load_image(176, 56, 0x0869c50c, 0x06000200, 0x08023b65);
    number_cells(8, 15, 16, 17, MIDDLE, 226);
    number_cells(19, 15, 27, 17, MIDDLE, 242);

    Canvas c;
    CREATE_CANVAS(&c, 64, 16);
    use_font(&c);
    c.border = 2;
    c.mode = 0;
    clear_canvas(&c, 0);
    write_at(&c, 5, 11, 21);
    COPY_CANVAS(&c, 0x06003880);
    clear_canvas(&c, 0);
    write_at(&c, 5, 11, 20);
    COPY_CANVAS(&c, 0x06003c80);
    DESTROY_CANVAS(&c, 0);
    number_cells(4, 3, 26, 4, MIDDLE, 258);
    CREATE_CANVAS(&c, 176, 8);
    use_font(&c);
    c.border = 41;
    c.mode = 1;
    clear_canvas(&c, 0);
    write_at(&c, 88, 7, 22);
    COPY_CANVAS(&c, 0x06004080);
    DESTROY_CANVAS(&c, 0);

    number_cells(16, 14, 19, 18, FRONT, 162);
    place_button(m, 0, 0, 0x06002880, 1);
    number_cells(5, 14, 8, 18, FRONT, 178);
    place_button(m, 1, 1, 0x06002c80, 1);
    number_cells(1, 8, 3, 11, FRONT, 194);
    place_button(m, 2, 5, 0x06003080, previous_ready_member(m) != -1);
    number_cells(27, 8, 29, 11, FRONT, 210);
    place_button(m, 3, 4, 0x06003480, next_ready_member(m) != -1);

    REG16(80) = 0x3e5f;
    REG8(82) = 0;
    REG8(83) = 0;
    for (int at = 16; at < 32; at += 2)
        REG16(at) = 0;
    REG16(10) = 0x1d83;
    REG16(12) = 0x1e83;
    REG16(14) = 0x1f83;
    REG16(0) = 0x1e40;
    copy_dma(0x086a85f8, 0x05000000, 256, 0x8000);
    copy_dma(0x086a87f8, 0x05000200, 256, 0x8000);
}

// 0800DE26
void leave_member_menu(MemberMenu *m) {
    CALL(Void1, 0x0801e7b5)(ACTORS);
    if (m->flag72)
        ((Void2)method(m->focus, 40))(m->focus, 0);
    ((Void2)method(m, 0))(m, 1);
}
