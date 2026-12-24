// Full frame screens: region map, sheet page, actor choice, fixed image, palette fades,
// logo, title, collected objects and start (0800FF0A to 08011B51).
#include "actor_types.h"

// no-ipa-ra: the "pop {r0} returns; bx r0" of the ROM change r0.
#pragma GCC optimize("no-ipa-ra", "no-delete-null-pointer-checks")
#define FAST                                                                                       \
    __attribute__((optimize("O2", "no-ipa-ra", "no-delete-null-pointer-checks",                    \
                            "no-tree-loop-distribute-patterns")))

#define KEYS ((uint8_t *)0x0300229c)
#define HELD (*(const uint16_t *)0x030022ae) // KEYS + 18
#define PRESSED (*(const uint16_t *)0x030022b0)
#define RELEASED (*(const uint16_t *)0x030022b2)
#define MUSIC 0x030026c8u
#define EFFECT_VOICES 0x03002c80u // 030026BC + 0x5C4
#define EFFECT_SOUND(n) (0x084b8658u + 12 * (n))
#define ACTORS ((uint8_t *)0x030013b0)
#define ACTIVE_PARTY ((Party *)0x030010ac)
#define SAVED ((uint8_t *)0x030010ac)
#define LANGUAGE (*(const uint8_t *)0x03001213)
#define STAGE ((const uint8_t *)0x03000f0c)      // group and map number
#define WORLD_SIZE ((const int32_t *)0x03000f84) // width and height of map
#define FONT 0x08693614u
#define MAP_CELLS 0x0600f000u
#define REG16(a) (*(volatile uint16_t *)(a))
#define REG8(a) (*(volatile uint8_t *)(a))

#define DIVIDE CALL(int (*)(int, int), 0x080223e1) // (Divisor, dividend)
#define ADD_ACTOR(a) CALL(void (*)(void *, void *), 0x0801e0c9)(ACTORS, a)
#define REMOVE_ACTOR(a) CALL(void (*)(void *, void *), 0x0801e0db)(ACTORS, a)
#define CLEAR_ACTORS() CALL(Void1, 0x0801e435)(ACTORS)
#define NOTIFY CALL(int (*)(void *, int, void *), 0x0801e5b7)
#define TAKE_TILES CALL(int (*)(void *, unsigned), 0x0801dfbd)
#define CHANGE_SCENE CALL(Void1, 0x0801f77f)
#define RUN_SCENE CALL(int (*)(void *), 0x0801f7a5)
#define FILL_WORDS CALL(void (*)(volatile uint32_t *, uintptr_t, uint32_t, uint32_t), 0x0801f91b)
#define COPY_WORDS                                                                                 \
    CALL(void (*)(volatile uint32_t *, uintptr_t, const void *, uint32_t), 0x0801f8c3)
#define UNPACK_TO CALL(void (*)(const void *, void *), 0x0801f845)
#define RELEASE CALL(Void1, FREE)
#define NUMBER_CELLS CALL(void (*)(const Rect *, uintptr_t, unsigned), 0x0801f9b9)
#define CREATE_CANVAS CALL(Canvas *(*)(Canvas *, int, int), 0x0802130d)
#define DESTROY_CANVAS CALL(void (*)(Canvas *, int), 0x0802135b)
#define TILE_CANVAS CALL(void (*)(Canvas *, uintptr_t), 0x080217f5)
#define BLIT CALL(void (*)(Canvas *, uintptr_t, const Rect *), 0x08023b7d)
#define EVALUATE CALL(void (*)(Value *, const uint8_t *, void *), 0x08008309)
#define INIT_SCENE CALL(Void1, 0x0800ef35)
#define ENTER_SCENE CALL(void (*)(void *, int), 0x0800ef7b)
#define CONFIRM_SCENE CALL(int (*)(void *), 0x0800f26f)

typedef struct {
    int32_t kind, size;
    uint8_t data[];
} Packed;

typedef struct {
    uint8_t align, line_height, pad2[2];
    int32_t x, y;   // +4
    uintptr_t font; // +12
    Rect clip;      // +16
    uintptr_t draw; // +32
} Text;
typedef struct {
    Text text;
    uint8_t *pixels;                 // +36
    uint8_t shadow, shade, pad42[2]; // +40
    int32_t width, height, size;     // +44
} Canvas;
_Static_assert(sizeof(Text) == 36, "Text");
_Static_assert(sizeof(Canvas) == 56, "Canvas");

typedef struct {
    const char *start, *end;
    int32_t width, last;
} Line;
typedef struct {
    int32_t status, values[16], loops, counters[4];
} Value;
_Static_assert(__builtin_offsetof(Value, loops) == 68, "Value");

// Common start of buttons (0800EF34). The second table follows the first of 72 bytes.
typedef struct {
    uintptr_t methods, second;
    uint8_t flags[4];     // +8
    int32_t closing;      // +12
    Canvas canvas;        // +16
    uint32_t buttons[12]; // +72
} Screen;
_Static_assert(sizeof(Screen) == 120, "Screen");

static void *allocate(unsigned bytes) { return CALL(void *(*)(unsigned), ALLOC)(bytes); }

static void set_methods(Screen *s, uintptr_t methods) {
    s->methods = methods;
    s->second = methods + 72;
}

static void play_effect(uintptr_t sound) {
    CALL(void (*)(uintptr_t, uintptr_t, int, int), PLAY_SOUND)(EFFECT_VOICES, sound, 64, 0);
}

static void stop_effect(uintptr_t sound) {
    CALL(void (*)(uintptr_t, uintptr_t), 0x080200d3)(EFFECT_VOICES, sound);
}

static inline __attribute__((always_inline)) void dma(uintptr_t from, uintptr_t to, unsigned count,
                                                      unsigned control) {
    __asm__ volatile("" : : "r"(from), "r"(to) : "memory");
    DMA3[0] = from;
    DMA3[1] = to;
    ((volatile uint16_t *)DMA3)[4] = count;
    ((volatile uint16_t *)DMA3)[5] = control;
    __asm__ volatile("" : : : "memory");
}

// Fillings from the two common words 03003914 and 03003910.
static inline __attribute__((always_inline)) void fill_words(uintptr_t to, uint32_t value,
                                                             unsigned count) {
    *(volatile uint32_t *)0x03003914 = value;
    dma(0x03003914, to, count, 0x8500);
}

static inline __attribute__((always_inline)) void fill_halves(uintptr_t to, unsigned value,
                                                              unsigned count) {
    *(volatile uint16_t *)0x03003910 = value;
    dma(0x03003910, to, count, 0x8100);
}

static inline __attribute__((always_inline)) void copy_halves(uintptr_t from, uintptr_t to,
                                                              unsigned count) {
    dma(from, to, count, 0x8000);
}

static void clear_vram(void) { FILL_WORDS(DMA3, 0x06000000, 0, 0x18000); }

// Empty the VRAM and darken everything except the sprites and the last decor.
static void darken_screen(void) {
    clear_vram();
    REG8(0x04000052) = 0;
    REG8(0x04000053) = 0;
    REG16(0x04000050) = 0x3f5f;
}

static void leave_moving_screen(void *s) {
    stop_effect(EFFECT_SOUND(46));
    if (s)
        CALL(Void2, method(s, 0))(s, 1);
}

static void confirm_if_pressed(void *s) {
    if (PRESSED & 1)
        CALL(Void1, method(s, 28))(s);
}

// 080248A4, 0802581C

typedef struct {
    uint8_t group, map;  // corresponding map
    uint16_t flag;       // +2: bit raised if area was visited
    Rect plain, visited; // +4, +20: in squares
    uint16_t cells[];    // +36: those of plain nature, then those of visited
} Area;
_Static_assert(sizeof(Area) == 36, "Area");

typedef struct {
    const Packed *tiles;
    const uint8_t *code;   // +4: expression executed at opening
    int32_t piece_count;   // +8
    const uint8_t *pieces; // +12: 24 bytes per piece
    const Packed *picture; // +16
    int32_t area_count;    // +20
    const Area *areas[];
} RegionSpec;

typedef struct {
    Screen screen;
    uint16_t cells[128][128]; // +120
    Rect limits;              // +0x8078: corner terminals of the view
    Rect inner;               // +0x8088
    Rect view;                // +0x8098: in pixels
    int32_t sounding;         // +0x80A8
    const RegionSpec *spec;   // +0x80AC
} RegionMap;
_Static_assert(__builtin_offsetof(RegionMap, view) == 0x8098, "view");
_Static_assert(sizeof(RegionMap) == 0x80b0, "RegionMap");

// 0800FF0A
void destroy_region_map(RegionMap *m, int free_self) {
    set_methods(&m->screen, 0x080248a4);
    *(RegionMap **)0x03001224 = 0;
    DESTROY_CANVAS(&m->screen.canvas, 0);
    m->screen.methods = 0x08023bd0;
    if (free_self)
        RELEASE(m);
}

static void clear_rect(Rect *r) {
    r->left = 0;
    r->top = 0;
    r->right = 0;
    r->bottom = 0;
}

static int is_empty(const Rect *r) { return r->left == r->right && r->top == r->bottom; }

// Boxes of areas visited, or others if bit 3 of l's byte 1 is lifted. Returns the area of
// the current map.
static const Area *draw_areas(RegionMap *m, const RegionSpec *spec) {
    const Area *here = 0;
    for (int i = 0; i < spec->area_count; i++) {
        const Area *a = spec->areas[i];
        const Rect *r;
        const uint16_t *cell = a->cells;
        if (SAVED[231 + (a->flag >> 3)] >> (a->flag & 7) & 1) {
            r = &a->visited;
            cell += (a->plain.right - a->plain.left) * (a->plain.bottom - a->plain.top);
        } else if (SAVED[1] & 8) {
            r = &a->plain;
        } else {
            continue;
        }
        if (!is_empty(r)) {
            Rect *all = &m->inner;
            if (is_empty(all)) {
                *all = *r;
            } else {
                if (r->left < all->left)
                    all->left = r->left;
                if (r->top < all->top)
                    all->top = r->top;
                if (r->right > all->right)
                    all->right = r->right;
                if (r->bottom > all->bottom)
                    all->bottom = r->bottom;
            }
        }
        if (STAGE[0] == a->group && STAGE[1] == a->map)
            here = a;
        for (int y = r->top; y < r->bottom; y++)
            for (int x = r->left; x < r->right; x++) {
                unsigned value = *cell++;
                if (value)
                    m->cells[y][x] = value;
            }
    }
    return here;
}

static void *new_marker(const uint8_t *piece, int number, int tile) {
    return CALL(void *(*)(void *, const uint8_t *, int, int), 0x080168c1)(0, piece, number, tile);
}

static void open_region(RegionMap *m, const RegionSpec *spec) {
    const Area *here = draw_areas(m, spec);
    int left = m->inner.left * 8, top = m->inner.top * 8;
    int right = m->inner.right * 8, bottom = m->inner.bottom * 8;
    m->limits = (Rect){left - 223, top - 143, right - 17, bottom - 17};
    m->inner = (Rect){left - 16, top - 16, right - 224, bottom - 144};

    // Place of character in the suspended card copy. Card missing from the map: the ROM reads
    // the address null.
    void *suspended = *(void **)(ACTORS + 0xbf8);
    const Actor *actor = CALL(const Actor *(*)(void *, int, int), 0x0801e61b)(suspended, 7, 0);
    Point at;
    CALL(void (*)(Point *, const Actor *), 0x0801517f)(&at, actor);
    const Rect *r = &here->plain;
    const int32_t *size = WORLD_SIZE;
    m->view.left = DIVIDE(size[0], (r->right - r->left) * 8 * at.x + (size[0] >> 1)) + r->left * 8;
    m->view.top = DIVIDE(size[1], (r->bottom - r->top) * 8 * at.y + (size[1] >> 1)) + r->top * 8;
    ADD_ACTOR(CALL(void *(*)(void *, const Rect *), 0x08016aff)(0, &m->view));
    m->view.left -= 120;
    m->view.top -= 80;
    m->view.right = m->view.left + 240;
    m->view.bottom = m->view.top + 160;

    void *buffer = allocate(spec->tiles->size);
    UNPACK_TO(spec->tiles, buffer);
    dma((uintptr_t)buffer, 0x06000000, (unsigned)spec->tiles->size >> 2, 0x8400);
    RELEASE(buffer);

    if (spec->piece_count) {
        int tile = TAKE_TILES(ACTORS, spec->picture->size);
        buffer = allocate(spec->picture->size);
        UNPACK_TO(spec->picture, buffer);
        COPY_WORDS(DMA3, tile * 32 + 0x06010000, buffer, spec->picture->size);
        RELEASE(buffer);
        const uint8_t *pieces = spec->pieces;
        uintptr_t *first = allocate(24);
        if (first) {
            CALL(void *(*)(void *, const uint8_t *, int, int), 0x080168c1)(first, pieces, 0, tile);
            *first = 0x080263a8;
        }
        ADD_ACTOR(first);
        for (int i = 1; i < spec->piece_count; i++)
            ADD_ACTOR(new_marker(spec->pieces + 24 * i, i, tile));
    }
    if (spec->code) {
        Value v;
        v.status = 0;
        v.loops = 0;
        EVALUATE(&v, spec->code, 0);
    }
}

// 0800FF38. In two pieces in the ROM: the suite is in 080102D4, after the constants.
void enter_region_map(RegionMap *m) {
    ENTER_SCENE(m, 0);
    FILL_WORDS(DMA3, (uintptr_t)m->cells, 0, sizeof m->cells);
    clear_rect(&m->inner);
    clear_rect(&m->limits);
    if (m->spec)
        open_region(m, m->spec);
    for (int i = 0; i < 4; i++)
        ADD_ACTOR(CALL(void *(*)(void *, int), 0x08016775)(0, i));
    REG16(0x0400000c) = 0x1e83;
    REG16(0x04000000) = 0x1d40;
}

// 080102F4
void leave_region_map(RegionMap *m) { leave_moving_screen(m); }

// A line of the screen, cut off at the column where the map of 32 boxes re-circle. from: block of
// 32 boxes of the view.
static inline __attribute__((always_inline)) void draw_row(uintptr_t from, uintptr_t to, int block,
                                                           int column) {
    if (block < 0)
        fill_halves(to + column * 2, 0, 32 - column);
    else
        copy_halves(from + column * 2, to + column * 2, 32 - column);
    if (column) {
        if (block >= 3)
            fill_halves(to, 0, column);
        else
            copy_halves(from + 64, to, column);
    }
}

// 0801031E. Under the last block, the ROM still erases the top lines instead of the bottom ones.
FAST void draw_region_map(RegionMap *m) {
    int x = m->view.left - 8, y = m->view.top - 48;
    int column = (x & 255) >> 3, row = (y & 255) >> 3;
    int block_x = x >> 8, block_y = y >> 8;
    uintptr_t from = (uintptr_t)m->cells + (block_y << 13) + (block_x << 6);
    if (block_y < 0)
        for (int i = row; i < 32; i++)
            fill_words(MAP_CELLS + i * 64, 0, 16);
    else
        for (int i = row; i < 32; i++)
            draw_row(from + i * 256, MAP_CELLS + i * 64, block_x, column);
    if (block_y >= 3)
        for (int i = row; i < 32; i++)
            fill_words(MAP_CELLS + i * 64, 0, 16);
    else
        for (int i = 0; i < row; i++)
            draw_row(from + 0x2000 + i * 256, MAP_CELLS + i * 64, block_x, column);
}

// 080105C0
void scroll_region_map(const RegionMap *m) {
    REG16(0x04000018) = m->view.left;
    REG16(0x0400001a) = m->view.top;
    REG16(0x0400001c) = m->view.left;
    REG16(0x0400001e) = m->view.top;
}

// 080105D8
void steer_region_map(RegionMap *m) {
    unsigned held = HELD;
    if (held & 0x20 && m->view.left > m->limits.left)
        m->view.left--;
    if (held & 0x10 && m->view.left < m->limits.right)
        m->view.left++;
    if (held & 0x40 && m->view.top > m->limits.top)
        m->view.top--;
    if (held & 0x80 && m->view.top < m->limits.bottom)
        m->view.top++;
    m->view.right = m->view.left + 240;
    m->view.bottom = m->view.top + 160;
    int moving = (held & 0xf0) != 0;
    if (moving != m->sounding) {
        m->sounding = moving;
        if (moving)
            play_effect(EFFECT_SOUND(46));
        else
            stop_effect(EFFECT_SOUND(46));
    }
    confirm_if_pressed(m);
}

// 080106A8
int region_map_x(const RegionMap *m) { return m->view.left >> 1; }

// 080106B2
int region_map_y(const RegionMap *m) { return m->view.top >> 1; }

// 08024964, 0802587C, 08024904

typedef struct {
    int32_t kind, direction;
    Rect box;      // +8: on screen
    Actor *marker; // +24: set by 08015CF4
} Target;

typedef struct {
    Screen screen;
    int32_t count; // +120
    Target targets[32];
    int32_t chosen;          // +0x3FC: 1 after a choice
    Actor *picked, *current; // +0x400
    uint8_t *cursor;         // +0x408: position in 1/256 to +0xC10
} Picker;
_Static_assert(__builtin_offsetof(Picker, picked) == 0x400, "picked");
_Static_assert(sizeof(Picker) == 0x40c, "Picker");

// 08010C10. The suspended card fills the list (message 20).
Picker *create_picker(Picker *p) {
    if (!p) {
        p = allocate(sizeof *p);
        if (!p)
            return p;
    }
    INIT_SCENE(p);
    set_methods(&p->screen, 0x08024964);
    p->count = 0;
    NOTIFY(*(void **)(ACTORS + 0xbf8), 20, &p->count);
    return p;
}

// 080106BC
Picker *new_picker(void) { return create_picker(0); }

// 080106C6
Screen *new_picture_screen(void) {
    Screen *s = allocate(sizeof *s);
    if (!s)
        return s;
    INIT_SCENE(s);
    set_methods(s, 0x08024b88);
    return s;
}

// 080106E8
void enter_dark_region_map(RegionMap *m) {
    darken_screen();
    enter_region_map(m);
}

// 52 bytes sheet (086D4114).
typedef struct {
    const char *name[5], *text[5]; // one language by rank
    uint32_t unknown40;
    int32_t portrait; // +44: number for 0801F360
    uint32_t unknown48;
} Entry;
_Static_assert(sizeof(Entry) == 52, "Entry");

typedef struct {
    Screen screen;
    uint8_t backed, sounding; // +120
    uint8_t pad122[2];
    int32_t scroll, last;     // +124: first line visible and its terminal, in pixels
    Canvas *page;             // +132
    const Entry *entry;       // +136
    uint32_t (*arrows[2])[9]; // +140: high and low, visible if +32 is not zero
} EntryPage;
_Static_assert(sizeof(EntryPage) == 148, "EntryPage");

// 0801073C. Note that the form has been viewed and counts its lines.
EntryPage *create_entry_page(EntryPage *p, int number) {
    if (!p) {
        p = allocate(sizeof *p);
        if (!p)
            return p;
    }
    INIT_SCENE(p);
    set_methods(&p->screen, 0x08024904);
    SAVED[282 + (number >> 3)] |= 1 << (number & 7);
    p->entry = (const Entry *)0x086d4114 + number;
    p->scroll = 0;
    p->page = 0;
    p->backed = 0;
    p->sounding = 0;
    Rect area = {0, 0, 160, 64};
    Text text;
    CALL(void (*)(Text *, uintptr_t, const Rect *), 0x0801fa3d)(&text, FONT, &area);
    Line line;
    line.end = p->entry->text[LANGUAGE];
    int lines = 0;
    do {
        CALL(void (*)(const Text *, const char *, int, Line *), 0x0801fcad)
        (&text, line.end, 160, &line);
        lines++;
    } while (!line.last);
    int last = lines * 16 - 56;
    p->last = last < 0 ? 0 : last;
    return p;
}

// 080107E8
void destroy_entry_page(EntryPage *p, int free_self) {
    set_methods(&p->screen, 0x08024904);
    if (p->page)
        DESTROY_CANVAS(p->page, 1);
    DESTROY_CANVAS(&p->screen.canvas, 0);
    p->screen.methods = 0x08023bd0;
    if (free_self)
        RELEASE(p);
}

// 0801081E. Writes all the text in a 160 pixels wide canvas. Allocation refused: not provided for
// by the ROM.
void write_entry_page(EntryPage *p) {
    Canvas *c = CREATE_CANVAS(0, 160, p->last + 64);
    p->page = c;
    c->text.font = FONT;
    c->shade = 2;
    c->text.x = 0;
    c->text.y = 14;
    c->text.line_height = 16;
    CALL(void (*)(uint8_t *, int, uint32_t), 0x080223c9)(c->pixels, 0, c->size);
    CALL(void (*)(Canvas *, int, const char *), 0x0801fbb3)(p->page, 160, p->entry->text[LANGUAGE]);
}

// 08010872
void draw_nothing(void) {}

// 08010874
void show_entry_page(EntryPage *p) {
    Rect area = {0, p->scroll, 160, p->scroll + 64};
    BLIT(p->page, 0x06009800, &area);
    (*p->arrows[0])[8] = p->scroll > 0;
    (*p->arrows[1])[8] = p->scroll < p->last;
}

// 080108BE
void steer_entry_page(EntryPage *p) {
    int moving = 0;
    if (HELD & 0x40 && p->scroll) {
        p->scroll--;
        show_entry_page(p);
        moving = 1;
    }
    if (HELD & 0x80 && p->scroll < p->last) {
        p->scroll++;
        show_entry_page(p);
        moving = 1;
    }
    if (p->sounding != moving) {
        p->sounding = moving;
        if (moving)
            play_effect(EFFECT_SOUND(46));
        else
            stop_effect(EFFECT_SOUND(46));
    }
    if (PRESSED & 2)
        p->backed = 1;
    confirm_if_pressed(p);
}

// 08010954. B: return to choice.
int confirm_entry_page(EntryPage *p) {
    if (!p->backed)
        return CONFIRM_SCENE(p);
    Picker *next = allocate(sizeof *next);
    if (next) {
        create_picker(next);
        set_methods(&next->screen, 0x0802587c);
    }
    CHANGE_SCENE(next);
    return 0;
}

static void add_side_mark(int x, int y) {
    ADD_ACTOR(CALL(void *(*)(void *, int, int), 0x0801667d)(0, x, y));
}

// 08010986. In two pieces in the ROM: the suite is in 08010B74, after the constants.
void enter_entry_page(EntryPage *p) {
    CLEAR_ACTORS();
    const void *portrait = CALL(const void *(*)(int), 0x0801f361)(p->entry->portrait);
    Canvas c;
    CREATE_CANVAS(&c, 240, 160);
    UNPACK_TO((const void *)0x0802bcd4, c.pixels);
    CALL(void (*)(const Entry *, Canvas *), 0x0800f3af)(p->entry, &c);
    TILE_CANVAS(&c, 0x06000000);
    DESTROY_CANVAS(&c, 0);
    if (portrait) {
        uint32_t tiles[1024];
        CREATE_CANVAS(&c, 64, 64);
        UNPACK_TO(portrait, c.pixels);
        TILE_CANVAS(&c, (uintptr_t)tiles);
        Point corner = {168, 8}, size = {64, 64};
        ADD_ACTOR(CALL(void *(*)(void *, const Point *, const Point *, int, const void *),
                       0x0801d01d)(0, &corner, &size, 0, tiles));
        DESTROY_CANVAS(&c, 0);
    }
    void *model = CALL(void *(*)(void *, const Entry *), 0x08015c31)(0, p->entry);
    ADD_ACTOR(model);
    CALL(Void2, method(model, 40))(model, 1);
    Rect cells = {0, 0, 30, 20};
    NUMBER_CELLS(&cells, 0x0600f800, 0);
    cells = (Rect){5, 11, 25, 19};
    NUMBER_CELLS(&cells, 0x0600f800, 608);
    REG16(0x0400000e) = 0x1f83;
    REG16(0x04000000) = 0x1840;
    for (int x = 16; x <= 216; x += 200)
        for (int y = 104; y <= 136; y += 8)
            add_side_mark(x, y);
    void *(*arrow)(void *, uintptr_t, int) = CALL(void *(*)(void *, uintptr_t, int), 0x08016f19);
    p->arrows[0] = arrow(0, 0x0802c144, 1);
    p->arrows[1] = arrow(0, 0x0802c144, 0);
    ADD_ACTOR(p->arrows[0]);
    ADD_ACTOR(p->arrows[1]);
    write_entry_page(p);
    show_entry_page(p);
}

// 08010BD0
void leave_entry_page(EntryPage *p) { leave_moving_screen(p); }

// 08010C50
void enter_picker(Picker *p) {
    ENTER_SCENE(p, 1);
    p->current = 0;
    p->chosen = 0;
    for (int i = 0; i < p->count; i++)
        ADD_ACTOR(CALL(void *(*)(void *, Target *), 0x08015cf5)(0, &p->targets[i]));
    p->cursor = CALL(uint8_t * (*)(void *), 0x08016bb1)(0);
    ADD_ACTOR(p->cursor);
    REG16(0x04000000) = 0x1940;
}

static void *new_region_map(void) { return CALL(void *(*)(void *), 0x0800febd)(0); }

// 08010CB6
void *region_map_after_picker(void) { return new_region_map(); }

// 08010CC0. The ROM compares the distance to a terminal that it never updates: the last frame
// that contains the point always takes away (a sum of two squares is never worth 0x7FFFFFFF).
void pick_target(Picker *p, const Point *at) {
    Actor *found = 0;
    for (int i = 0; i < p->count; i++) {
        const Rect *r = &p->targets[i].box;
        if (at->x >= r->left && at->x < r->right && at->y >= r->top && at->y < r->bottom)
            found = p->targets[i].marker;
    }
    if (p->current == found)
        return;
    if (p->current)
        CALL(Void1, 0x08015d69)(p->current);
    p->current = found;
    if (found)
        CALL(Void1, 0x08015d45)(found);
}

// 08010D70
void follow_cursor(Picker *p) {
    const int32_t *place = (const int32_t *)(p->cursor + 0xc10);
    Point at = {place[0] >> 8, place[1] >> 8};
    pick_target(p, &at);
}

// 08010DA6
void choose_target(Picker *p) {
    if (!(RELEASED & 1) || !p->current)
        return;
    p->picked = p->current;
    p->chosen = 1;
    CALL(Void1, 0x0800f235)(p);
    play_effect(EFFECT_SOUND(44));
    REG16(0x04000050) = 0x3f5f;
}

// 08010DEC
int confirm_picker(Picker *p) {
    if (!p->chosen)
        return CONFIRM_SCENE(p);
    int number = CALL(int (*)(const Actor *), 0x08015d75)(p->picked);
    CHANGE_SCENE(create_entry_page(0, number));
    return 0;
}

// 08010E1C
int picker_x(const Picker *p) { return *(const int32_t *)(p->cursor + 0xc10) >> 8 >> 2; }

// 08010E44
int picker_y(const Picker *p) { return *(const int32_t *)(p->cursor + 0xc14) >> 8 >> 2; }

// 08010E6C
void enter_dark_picker(Picker *p) {
    darken_screen();
    enter_picker(p);
}

// 08010EC0. Fixed image 0802C310, then the expression 0802C254.
void enter_picture_screen(Screen *s) {
    ENTER_SCENE(s, 1);
    const Packed *picture = (const Packed *)0x0802c310;
    void *buffer = allocate(picture->size);
    UNPACK_TO(picture, buffer);
    COPY_WORDS(DMA3, 0x06000000, buffer, picture->size);
    RELEASE(buffer);
    fill_words(MAP_CELLS, 0, 512);
    Rect cells = {2, 2, 28, 18};
    NUMBER_CELLS(&cells, MAP_CELLS, 0);
    REG16(0x0400000c) = 0x1e83;
    REG16(0x04000000) = 0x1d40;
    Value v;
    v.status = 0;
    v.loops = 0;
    EVALUATE(&v, (const uint8_t *)0x0802c254, 0);
    REG16(0x04000018) = 0;
    REG16(0x0400001a) = 0;
}

// 08010F4C
void *region_map_after_picture(void) { return new_region_map(); }

// 08010F56
void steer_picture_screen(Screen *s) { confirm_if_pressed(s); }

// 08010F88. Message 11 to all actors, and 12 to destruction.
uintptr_t *create_actor_wait(uintptr_t *w) {
    if (!w) {
        w = allocate(4);
        if (!w)
            return w;
    }
    *w = 0x08025600;
    NOTIFY(ACTORS, 11, 0);
    return w;
}

// 08010FB0
void destroy_actor_wait(uintptr_t *w, int free_self) {
    *w = 0x08025600;
    NOTIFY(ACTORS, 12, 0);
    *w = 0x08023bd0;
    if (free_self)
        RELEASE(w);
}

// Place the return 1 first and the return 0 after the end, like the ROM.
#define KEEP_BRANCHES                                                                              \
    __attribute__((optimize("O2", "no-schedule-insns", "no-if-conversion", "no-if-conversion2")))

// 08010FD6. Finishes when no actor answers message 10.
KEEP_BRANCHES int actors_are_done(void) {
    if (__builtin_expect(NOTIFY(*(void *const *)0x0802c864, 10, 0), 0)) {
        __asm__("");
        return 0;
    }
    return 1;
}

// Folded from the whole pallet.
typedef struct {
    uintptr_t methods;
    uint16_t colours[512]; // +4: pallet at the start
    int32_t time, length;  // +0x404
} PaletteFade;
_Static_assert(__builtin_offsetof(PaletteFade, time) == 0x404, "time");

typedef struct {
    uintptr_t methods;
    int32_t time, length;
} Timer;

typedef struct {
    uint32_t from, to;
    uint16_t count, control; // +8
} DmaRegisters;

// End of PaletteFade, seen from +0x400.
typedef struct {
    uint32_t last_colours;
    int32_t time, length; // +4
} FadeClock;

// 08010FFC
PaletteFade *init_palette_fade(PaletteFade *f) {
    f->methods = 0x08024540;
    copy_halves(0x05000000, (uintptr_t)f->colours, 256);
    copy_halves(0x05000200, (uintptr_t)(f->colours + 256), 256);
    return f;
}

static inline __attribute__((always_inline)) int clamp_level(int level) {
    if (level > 256)
        level = 256;
    else if (level < 0)
        level = 0;
    return level;
}

// Five-bit component, isolated by two offsets.
static inline __attribute__((always_inline)) int channel(uint32_t colour, int left) {
    colour <<= left;
    __asm__("" : "+l"(colour));
    return colour >> 27;
}

static inline __attribute__((always_inline)) void show_palette(const uint16_t *colours) {
    volatile DmaRegisters *dma = (volatile DmaRegisters *)DMA3;
    __asm__("" : "+l"(dma) : : "memory");
    dma->from = (uintptr_t)colours;
    dma->to = 0x05000000;
    unsigned count = (uintptr_t)dma >> 18,
             control = (uintptr_t)dma >> 11; // 0x100 and 0x8000, read on 16 bits
    dma->count = count;
    dma->control = control;
    dma->from = (uintptr_t)(colours + 256);
    dma->to = 0x05000200;
    dma->count = count;
    dma->control = control;
}

// Both melts run through the pallet by offset in bytes.
#define PALETTE_LOOP __attribute__((optimize("no-ivopts", "no-tree-loop-optimize")))

// 0801102A. 0 : black, 256 : starting colours.
PALETTE_LOOP void show_from_black(const PaletteFade *f, int level) {
    uint16_t out[512];
    level = clamp_level(level);
    int i = 0, end;
    do {
        int at = i * 2;
        __asm__("" : "+l"(at));
        int c = ((const PaletteFade *)((const uint8_t *)f + at))->colours[0];
        i++;
        int green = channel(c, 22), red = channel(c, 27), blue = channel(c, 17);
        green = green * level >> 8;
        red = red * level >> 8;
        blue = blue * level >> 8;
        red |= green << 5;
        red |= blue << 10;
        int mixed = red;
        __asm__("" : "+l"(mixed));
        uint8_t *to = (uint8_t *)out;
        __asm__ volatile("" : "+l"(to) : "l"(red));
        *(uint16_t *)(to + at) = mixed;
        end = 512;
        __asm__ volatile("" : "+l"(end));
    } while (i < end);
    show_palette(out);
}

// 080110AC. 0: starting colours, 256: white.
PALETTE_LOOP void show_to_white(const PaletteFade *f, int level) {
    uint16_t out[512];
    level = clamp_level(level);
    int white = level * 32 - level, kept = 256 - level;
    int i = 0;
    do {
        int at = i * 2;
        __asm__("" : "+l"(at));
        const uint8_t *from = (const uint8_t *)f;
        __asm__ volatile("" : "+l"(from));
        int c = ((const PaletteFade *)(from + at))->colours[0];
        i++;
        int green = channel(c, 22), red = channel(c, 27), blue = channel(c, 17);
        red = (red * kept + white) >> 8;
        green = (green * kept + white) >> 8;
        blue = (blue * kept + white) >> 8;
        red |= green << 5;
        red |= blue << 10;
        int mixed = red;
        __asm__("" : "+l"(mixed));
        uint8_t *to = (uint8_t *)out;
        __asm__ volatile("" : "+l"(to) : "l"(red));
        *(uint16_t *)(to + at) = mixed;
    } while (i < 512);
    show_palette(out);
}

static int advance_level(int32_t *time) {
    int now = ++time[0];
    return DIVIDE(time[1], now << 8);
}

// 08011142
KEEP_BRANCHES int fade_to_black(PaletteFade *f) {
    FadeClock *c = (FadeClock *)((uint8_t *)f + 0x400);
    __asm__("" : "+r"(c));
    show_from_black(f, 256 - DIVIDE(c->length, ++c->time << 8));
    if (__builtin_expect(c->time < c->length, 0)) {
        __asm__("");
        return 0;
    }
    return 1;
}

// 08011176
int fade_plain_in(Timer *t) {
    CALL(void (*)(int), 0x08009f31)(advance_level(&t->time));
    return t->time >= t->length;
}

// 0801119C
KEEP_BRANCHES int fade_to_white(PaletteFade *f) {
    FadeClock *c = (FadeClock *)((uint8_t *)f + 0x400);
    __asm__("" : "+r"(c));
    show_to_white(f, DIVIDE(c->length, ++c->time << 8));
    if (__builtin_expect(c->time < c->length, 0)) {
        __asm__("");
        return 0;
    }
    return 1;
}

static void whiten(int level) { CALL(void (*)(int), 0x08009f3f)(level); }

// 080111CC
int fade_plain_out(Timer *t) {
    whiten(256 - advance_level(&t->time));
    return t->time >= t->length;
}

// 080111F8. Go and return.
int flash_plain(Timer *t) {
    int now = ++t->time, length = t->length;
    if (now > length)
        now = length * 2 - now;
    whiten(DIVIDE(length, now << 8));
    return t->time >= t->length * 2;
}

// 0801123C, 08011264 and 08011330
int count_down(Timer *t) { return --t->time == 0; }

// 0801124C
int button_pressed(void) { return (PRESSED & 3) != 0; }

// Object information sheet, 56 bytes (08696BC8).
typedef struct {
    uint8_t kept, shown, unknown2, most; // Sucked in the bag, scene,...
    uint16_t name, text;                 // +4
    int32_t width, height;               // +8
    uint32_t unknown16[2];
    uint32_t icon[4]; // +24
    uint32_t unknown40[2];
    int (*use)(int); // +48
    uintptr_t take;
} Item;
_Static_assert(sizeof(Item) == 56, "Item");
#define ITEMS ((const Item *)0x08696bc8)

typedef struct {
    uintptr_t methods;
    int32_t time;
    const Item *item; // +8
    void *icon;
    Actor *actor; // +16
} ItemScene;
_Static_assert(sizeof(ItemScene) == 20, "ItemScene");

// 08011278. The character raises the object for 128 images.
ItemScene *create_item_scene(ItemScene *s, const Item *item) {
    if (!s) {
        s = allocate(sizeof *s);
        if (!s)
            return s;
    }
    s->methods = 0x08024be8;
    s->item = item;
    s->time = 128;
    Actor *actor = FOCUS;
    s->actor = actor;
    CALL(Void2, method(actor, 40))(actor, 11);
    return s;
}

// 080112B0. Image 112: The object appears above the head; 32: it disappears.
void tick_item_scene(ItemScene *s) {
    if (s->time == 112) {
        Point at;
        CALL(void (*)(Point *, const Actor *), 0x0801517f)(&at, s->actor);
        at.y -= 22 + s->item->height;
        at.x += 8 - (s->item->width >> 1);
        s->icon = CALL(void *(*)(void *, const uint32_t *, const Point *),
                       0x08015f89)(0, s->item->icon, &at);
        ADD_ACTOR(s->icon);
        play_effect(EFFECT_SOUND(s->item->name == 92 ? 3 : 4));
    }
    if (s->time == 32)
        REMOVE_ACTOR(s->icon);
}

#define CAMERA_MOTION (*(uintptr_t *)0x03001214)

// 08011354. Second kind of camera movement (03001084).
uintptr_t *create_shake_wait(uintptr_t *w, int length, int strength) {
    if (!w) {
        w = allocate(4);
        if (!w)
            return w;
    }
    *w = 0x08024df4;
    CALL(void (*)(uintptr_t, int, int), 0x080085d5)(0x03001084, length, strength);
    CAMERA_MOTION = 0x03001084;
    return w;
}

// 08011386
int shake_is_done(void) { return *(const int32_t *)0x03001090 == 0; }

// 080113A0. Camera displacement (03001070) to a point.
uintptr_t *create_pan_wait(uintptr_t *w, const Point *to, int speed) {
    if (!w) {
        w = allocate(4);
        if (!w)
            return w;
    }
    *w = 0x08025efc;
    CALL(void (*)(uintptr_t, const Point *, int), 0x080084fd)(0x03001070, to, speed);
    CAMERA_MOTION = 0x03001070;
    return w;
}

// 080113D2
int pan_result(void) {
    const int32_t *motion = (const int32_t *)0x03001070;
    __asm__("" : "+r"(motion));
    return motion[3];
}

typedef struct {
    uintptr_t methods;
    int32_t time;
    Canvas canvas; // +8: only for the title
} Intro;
_Static_assert(sizeof(Intro) == 64, "Intro");

static void load_intro_palette(void) { copy_halves(0x086a85f8, 0x05000000, 256); }

// 080113E4
Intro *create_logo(Intro *s) {
    if (!s) {
        s = allocate(8);
        if (!s)
            return s;
    }
    s->methods = 0x08023c70;
    s->time = 0;
    return s;
}

// 080113FE. The re-launch by the four buttons is cut during the logo.
void enter_logo(void) {
    Canvas c;
    clear_vram();
    CREATE_CANVAS(&c, 240, 160);
    UNPACK_TO((const void *)0x0869aea0, c.pixels);
    TILE_CANVAS(&c, 0x06000040);
    Rect cells = {0, 0, 30, 20};
    NUMBER_CELLS(&cells, 0x0600f800, 1);
    REG16(0x0400000e) = 0x1f83;
    REG16(0x0400001c) = 0;
    REG16(0x0400001e) = 0;
    REG16(0x04000000) = 0x800;
    REG16(0x04000050) = 0x2048;
    REG8(0x04000053) = 0;
    REG8(0x04000052) = 0;
    load_intro_palette();
    KEYS[1] = 0;
    DESTROY_CANVAS(&c, 0);
}

// 08011482
int tick_logo(Intro *s) {
    int t = ++s->time;
    if (t <= 16)
        REG8(0x04000052) = t;
    else if (t > 150 && t <= 166)
        REG8(0x04000052) = 166 - t;
    return t >= 180;
}

// 080114B6
void leave_logo(Intro *s) {
    KEYS[1] = 1;
    if (s)
        CALL(Void2, method(s, 0))(s, 1);
}

// 08011500
Intro *create_title(Intro *s) {
    if (!s) {
        s = allocate(sizeof *s);
        if (!s)
            return s;
    }
    s->methods = 0x08023c14;
    CREATE_CANVAS(&s->canvas, 240, 160);
    s->time = 0;
    return s;
}

static void draw_title_band(Intro *s, uintptr_t picture, uintptr_t to) {
    UNPACK_TO((const void *)picture, s->canvas.pixels);
    Rect band = {0, 40, 240, 128};
    BLIT(&s->canvas, to, &band);
}

// 0801152C
void enter_title(Intro *s) {
    clear_vram();
    fill_halves(0x0600f800, 1, 1024);
    fill_words(0x06000040, 0x02020202, 16);
    fill_words(0x06008040, 0x02020202, 16);
    Rect cells = {0, 5, 30, 16};
    NUMBER_CELLS(&cells, 0x0600f800, 2);
    draw_title_band(s, 0x0869a318, 0x06000080);
    draw_title_band(s, 0x0869a654, 0x06008080);
    REG16(0x0400000e) = 0x1f83;
    REG16(0x0400000c) = 0x1f8b;
    REG16(0x04000018) = 0;
    REG16(0x0400001a) = 0;
    REG16(0x0400001c) = 0;
    REG16(0x0400001e) = 0;
    REG16(0x04000000) = 0xc00;
    REG16(0x04000050) = 0x844;
    REG8(0x04000053) = 16;
    REG8(0x04000052) = 0;
    load_intro_palette();
}

// 0801161E. First image, melted towards the
// second, third replaces first, return, then extinction.
int tick_title(Intro *s) {
    int t = ++s->time;
    if (t <= 160)
        return 0;
    if (t <= 176) {
        REG8(0x04000053) = 176 - t;
        REG8(0x04000052) = t - 160;
    } else if (t == 320) {
        draw_title_band(s, 0x0869ba70, 0x06000080);
    } else if (t > 320 && t <= 336) {
        REG8(0x04000053) = t - 320;
        REG8(0x04000052) = 336 - t;
    } else if (t > 516) {
        return 1;
    } else if (t > 500) {
        REG8(0x04000053) = (516 - t) >> 1;
    }
    return 0;
}

static void show_item(const Item *item) { RUN_SCENE(create_item_scene(0, item)); }

// 08011708. Returns 0 if the bag already contains the permitted number.
int obtain_item(int number) {
    const Item *item = ITEMS + number;
    uint8_t *count = SAVED + 299 + number;
    if (*count >= item->most)
        return 0;
    if (item->unknown2)
        show_item(item);
    if (!item->kept)
        return item->use(number);
    ++*count;
    return 1;
}

// 08011758. Four records reference this entry outside the Ghidra inventory.
int show_obtained_item(int number) {
    show_item(ITEMS + number);
    return 1;
}

static Stats *active_member(void) { return &ACTIVE_PARTY->roster[ACTIVE_PARTY->active]; }

// Adds 1, 3 or 5 points (in 1/256) to one feature, 100 at most.
static int raise(uint16_t *value, int rank) {
    unsigned points = rank == 0 ? 1 : rank == 1 ? 3 : rank == 2 ? 5 : 0;
    unsigned sum = (uint16_t)(*value + (points << 8));
    *value = sum > 25600 ? 25600 : sum;
    play_effect(EFFECT_SOUND(7));
    CALL(void (*)(void), 0x080159fd)();
    return 1;
}

// 08011772. Objects 2 to 4.
int raise_strength(int number) {
    uint16_t *value = &active_member()->strength;
    return *value >= 25600 ? 0 : raise(value, number - 2);
}

// 080117D2. Objects 5 to 7.
int raise_power(int number) {
    uint16_t *value = &active_member()->power;
    return *value == 25600 ? 0 : raise(value, number - 5);
}

// 08011832. Objects 8 to 10.
int raise_endurance(int number) {
    uint16_t *value = &active_member()->endurance;
    return *value == 25600 ? 0 : raise(value, number - 8);
}

// 08011892. 11 and 43: 10% of the VPs; 12: 20%; 13: 30%; 21: 5 points.
int restore_hp(int number) {
    Gauge *hp = &active_member()->hp;
    int most = hp->maximum, gain;
    switch (number) {
    case 11:
    case 43:
        gain = most * 0x199a >> 16;
        break;
    case 12:
        gain = most * 0x3334 >> 16;
        break;
    case 13:
        gain = most * 0x4ccd >> 16;
        break;
    case 21:
        gain = 5;
        break;
    default:
        goto done;
    }
    gain += hp->current;
    hp->current = gain > most ? most : gain;
done:
    play_effect(EFFECT_SOUND(8));
    return 1;
}

// 08011938. 14: 10% of ki; 15: 20%; 16: 30%.
int restore_ki(int number) {
    Gauge *ki = &active_member()->ki;
    int part;
    unsigned sound = 16;
    switch (number) {
    case 14:
        part = 0x199a;
        break;
    case 15:
        part = 0x3334;
        break;
    case 16:
        part = 0x4ccd;
        sound = 15;
        break;
    default:
        return 1;
    }
    CALL(void (*)(Gauge *, int), 0x08026a59)(ki, ki->maximum * part >> 16);
    play_effect(EFFECT_SOUND(sound));
    return 1;
}

// 080119E4
int restore_all(void) {
    Stats *s = active_member();
    if (s->hp.current == s->hp.maximum && s->ki.current == s->ki.maximum)
        return 0;
    s->hp.current = s->hp.maximum;
    s->ki.current = s->ki.maximum;
    play_effect(EFFECT_SOUND(8));
    return 1;
}

static void play_music(uintptr_t tune) {
    CALL(void (*)(uintptr_t, uintptr_t), 0x08020efd)(MUSIC, tune);
}

// 08011A28
int play_item_music(void) {
    play_music(0x08404950);
    return 0;
}

typedef struct {
    uintptr_t create, source;
    int16_t left, top, right, bottom;
    uintptr_t data; // +16
} ZoneEntry;
typedef struct {
    int32_t count;
    void *zones[32];
} ZoneList;
#define ZONES ((ZoneList *)0x030021bc)

// 08011A38. The unlimited script area, which leaves immediately.
int add_item_script(void) {
    ZoneEntry entry;
    entry.source = 0x0801f2f1;
    entry.left = entry.top = -0x8000;
    entry.right = entry.bottom = 0x7fff;
    entry.data = 0x086ebf60;
    void *zone = CALL(void *(*)(const ZoneEntry *), 0x0801ebd9)(&entry);
    ZONES->zones[ZONES->count++] = zone;
    return 2;
}

// ---------------------------------------------------------------------------

// 08011A8C. Main program, called once and without return. SRAM cartridge lifts 0300103C.
__attribute__((noreturn)) void run_game(void) {
    volatile uint8_t *sram = (volatile uint8_t *)0x0e000000;
    __asm__("" : "+l"(sram));
    struct {
        uint32_t engine;
        uint8_t tried[4], saved[4];
    } frame;
    uint8_t *bytes;
    frame.saved[0] = sram[0];
    frame.saved[1] = sram[1];
    int i = 0, mask = 156;
    __asm__("" : "+l"(i), "+l"(mask));
    do {
        bytes = (uint8_t *)&frame;
        __asm__ volatile("" : "+l"(bytes) : : "memory");
        int value = i * 32;
        __asm__("" : "+l"(value));
        value -= i;
        value = value * 2 ^ mask;
        bytes[4] = value;
        value = 227;
        __asm__ volatile("" : "+l"(value));
        value *= i;
        __asm__("" : "+l"(value));
        bytes[5] = value + 37;
        __asm__("" : : : "memory");
        sram[0] = bytes[4];
        sram[1] = bytes[5];
        if (sram[0] != bytes[4])
            goto restore;
        __asm__("" : : : "memory");
        if (sram[1] != bytes[5])
            goto restore;
        i++;
        __asm__("" : "+l"(i));
    } while (i < 2);
    *(uint8_t *)0x0300103c = 1;
restore:
    bytes = (uint8_t *)&frame;
    __asm__ volatile("" : "+l"(bytes) : : "memory");
    sram[0] = bytes[8];
    sram[1] = bytes[9];
    uint32_t *engine = &frame.engine;
    __asm__ volatile("" : "+l"(engine) : "l"(&frame));
    CALL(Void1, 0x0801f6f9)(engine);
    RUN_SCENE(create_logo(0));
    const uint32_t *shared = (const uint32_t *)0x0802c888; // MUSIC, settings, ACTORS
    __asm__("" : "+l"(shared));
    int loaded = CALL(int (*)(uintptr_t), 0x080094ab)(shared[1]);
    CALL(void (*)(uint32_t), 0x0801e435)(shared[2]);
    if (!loaded)
        RUN_SCENE(CALL(void *(*)(void *), 0x0800d671)(0));
    uint32_t music = shared[0], tune = 0x084048d8;
    __asm__("" : "+l"(tune));
    if (*(const uint8_t *)(music + 5) != 1 || *(const uint32_t *)(music + 12) != tune)
        CALL(void (*)(uintptr_t, uintptr_t), 0x08020efd)(music, tune);
    RUN_SCENE(create_title(0));
    uintptr_t methods = 0x0802478c;
    __asm__("" : "+l"(methods));
    for (;;) {
        uintptr_t *scene = CALL(void *(*)(unsigned), ALLOC)(184);
        if (scene) {
            uintptr_t *made = scene;
            __asm__("" : "+l"(made));
            CALL(Void1, 0x0800b7d1)(made);
            *scene = methods;
        }
        CHANGE_SCENE(scene);
        CALL(int (*)(void), 0x0801f745)();
    }
}
