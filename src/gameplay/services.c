// Basic services: action zones, controllers, piles, scenes, copies and sound voices.
#include "actor_types.h"

// Called everywhere and at each image. The pile can make the address null, as the ROM also
// dereferences.
#pragma GCC optimize("O2", "no-delete-null-pointer-checks")

#define ACTIVE_PARTY (*(const uint8_t *const *)0x0802e96c) // 030010AC
#define KEYS ((const Keys *)0x0300229c)
#define ZONES ((ZoneList *)0x030021bc)
#define REMOVE_ZONE CALL(void (*)(ZoneList *, void *), 0x0801efc7)
#define ACTOR_POINT CALL(void (*)(Point *, const Actor *), 0x0801517f)

// Manette (0300229C): last eight brackets in a ring.
typedef struct {
    uint8_t next, can_reset;
    uint16_t history[8];              // +2
    uint16_t held, pressed, released; // +18
} Keys;
_Static_assert(sizeof(Keys) == 24, "Keys");

// Action zone: rectangle in pixels and source that decides the trigger.
typedef struct {
    uintptr_t methods;
    int16_t left, top, right, bottom; // +4
    void *source;                     // +12
} Zone;

// List of map areas (030021BC).
typedef struct {
    int32_t count;
    Zone *zones[32];
    int32_t checks, changes, busy; // +132: Control number, modifications, ongoing control
} ZoneList;
_Static_assert(sizeof(ZoneList) == 144, "ZoneList");

// Source: table of methods, then clean data.
typedef struct {
    uintptr_t methods;
    union {
        uint8_t value;
        int32_t last;
    };
} Source;

typedef struct {
    volatile uint32_t source, target;
    volatile uint16_t count, control;
} Dma;
#define DMA_3 ((Dma *)0x040000d4)

// Keep a value in its registry: otherwise, CCG folds addresses and constants.
#define KEEP(value) __asm__ volatile("" : "+r"(value))
// Same value, without CCG knowing which one.
#define SAME(value)                                                                                \
    ({                                                                                             \
        KEEP(value);                                                                               \
        value;                                                                                     \
    })
// GCC options for functions set to the exact place of the original: loops as written, then
// scripts in the order of text.
#define LOOPS                                                                                      \
    __attribute__((optimize("no-ivopts", "no-tree-loop-optimize", "no-schedule-insns2", "no-gcse", \
                            "no-tree-pre", "no-tree-fre", "no-tree-dominator-opts", "no-tree-ch",  \
                            "no-tree-sink", "no-reorder-blocks")))
#define PLACED                                                                                     \
    __attribute__((noinline,                                                                       \
                   optimize("Os", "no-store-merging", "no-schedule-insns2", "no-reorder-blocks",   \
                            "no-tree-fre", "no-tree-pre", "no-tree-dominator-opts", "no-gcse")))

static inline void start_dma(Dma *d, uintptr_t from, uintptr_t to, unsigned count,
                             unsigned control) {
    __asm__ volatile("" : : "r"(from), "r"(to) : "memory");
    d->source = from;
    d->target = to;
    d->count = count;
    d->control = control;
    __asm__ volatile("" : : : "memory");
}

static inline int ask(void *object, void *argument) {
    return CALL(int (*)(void *, void *), method(object, 4))(object, argument);
}

static inline __attribute__((always_inline)) int call(void *object, unsigned offset) {
    return CALL(Int1, method(object, offset))(object);
}

// Method call as in the ROM: 080221DA contains "bx r1".
#define CALL_BY_R1 CALL(int (*)(void *, uintptr_t), 0x080221db)

static inline int inside(const Zone *z, Point p) {
    int x = (int16_t)p.x, y = (int16_t)p.y;
    return x >= z->left && x < z->right && y >= z->top && y < z->bottom;
}

// 0801F018. Proposes the player to the areas that contain it, from the last to the first.
void check_zones(ZoneList *list) {
    Actor *actor = FOCUS;
    if (!actor)
        return;
    const uint8_t *party = ACTIVE_PARTY;
    if (!*(const uint16_t *)(party + party[0] * 28 + 12))
        return; // more VPs
    Point p;
    ACTOR_POINT(&p, actor);
    list->checks++;
    list->busy = 1;
    for (int i = list->count - 1; i >= 0; i--) {
        Zone *z = list->zones[i];
        if (inside(z, p) && CALL(Int3, method(z->source, 4))(z->source, (int)z, actor))
            break;
    }
    list->busy = 0;
}

// 0801F0C6. True if an area that contains the player requests it (method +8 of its source).
int zone_wants_focus(ZoneList *list) {
    Actor *actor = FOCUS;
    if (!actor)
        return 0;
    Point p;
    ACTOR_POINT(&p, actor);
    for (int i = list->count - 1; i >= 0; i--) {
        Zone *z = list->zones[i];
        if (inside(z, p) && CALL(Int2, method(z->source, 8))(z->source, (uintptr_t)actor))
            return 1;
    }
    return 0;
}

// 0801F150. Removes areas whose +8 method renders zero.
void purge_zones(ZoneList *list) {
    for (int i = list->count - 1; i >= 0; i--) {
        Zone *z = list->zones[i];
        if (call(z, 8))
            continue;
        int after = --list->count - i;
        if (after)
            start_dma(DMA_3, (uintptr_t)&list->zones[i + 1], (uintptr_t)&list->zones[i],
                      (unsigned)after << 2 >> 2, 0x8400);
        if (z)
            CALL(void (*)(Zone *, int), method(z, 0))(z, 1);
    }
    list->checks = 1;
    list->busy = 0;
    list->changes++;
}

// 0801F1CC. Source on A: the area only acts if A has just been pressed.
int source_on_a(const Source *s, void *zone, void *actor) {
    (void)s;
    return KEYS->pressed & 1 ? ask(zone, actor) : 0;
}

// 0801F1F8. Source on A, player turned in the desired direction.
int source_on_a_facing(const Source *s, void *zone, Actor *actor) {
    return KEYS->pressed & 1 && s->value == actor->direction ? ask(zone, actor) : 0;
}

// 0801F222
int source_faces(const Source *s, const Actor *actor) { return s->value == actor->direction; }

// 0801F250. Permanent source.
int source_always(const Source *s, void *zone, void *actor) {
    (void)s;
    return ask(zone, actor);
}

// 0801F26C. Source at entrance: silent if previous check had already seen.
int source_on_entry(Source *s, void *zone, void *actor) {
    int now = ZONES->checks, previous = s->last;
    s->last = now;
    return now == previous + 1 ? 0 : ask(zone, actor);
}

// 0801F29E
Source *create_entry_source(void) {
    Source *s = CALL(Source * (*)(int), ALLOC)(8);
    if (s) {
        s->methods = 0x08024e24;
        s->last = 0;
    }
    return s;
}

// The area disappears after use, unless the list has changed during the action.
static inline int use_once(void *zone, void *actor, int changes) {
    if (!ask(zone, actor))
        return 0;
    if (ZONES->changes == changes)
        REMOVE_ZONE(ZONES, zone);
    return 1;
}

// 0801F2BC
int source_once(const Source *s, void *zone, void *actor) {
    (void)s;
    return use_once(zone, actor, ZONES->changes);
}

// 0801F2FC. Unique source, on keys held.
int source_once_held(const Source *s, void *zone, void *actor) {
    return KEYS->held & s->value ? use_once(zone, actor, ZONES->changes) : 0;
}

// Common sources, IWRAM rows (body of four or six bytes, placed on site).
#define SHARED_SOURCE(name, address)                                                               \
    void *name(void) { return (void *)(address); }
SHARED_SOURCE(get_source_a, 0x0300224c)        // 0801F1EC
SHARED_SOURCE(get_source_facing_0, 0x03002250) // 0801F232
SHARED_SOURCE(get_source_facing_1, 0x03002258) // 0801F236
SHARED_SOURCE(get_source_facing_3, 0x03002268) // 0801F23C
SHARED_SOURCE(get_source_facing_2, 0x03002260) // 0801F242
SHARED_SOURCE(get_source_always, 0x03002270)   // 0801F262
SHARED_SOURCE(get_source_once, 0x03002274)     // 0801F2F0
SHARED_SOURCE(get_source_held_0, 0x03002278)   // 0801F33A
SHARED_SOURCE(get_source_held_1, 0x03002280)   // 0801F33E
SHARED_SOURCE(get_source_held_2, 0x03002288)   // 0801F344
SHARED_SOURCE(get_source_held_3, 0x03002290)   // 0801F34A

// 0801F358
int get_327(void) {
    int n = 255;
    KEEP(n);
    return n + 72;
}

// 0801F3A8
int get_60(void) { return 60; }

// 0801F360. 1 : active character; 2 to 7 : character of this rank; beyond: fixed table.
uintptr_t name_by_number(int number) {
    const uintptr_t *table = (const uintptr_t *)0x086a97f8;
    if (!number)
        return 0;
    if (number > 7)
        return table[number + 1];
    const uint8_t *party = (const uint8_t *)table[0];
    int slot = number == 1 ? party[0] : number - 2;
    return CALL(uintptr_t(*)(const uint8_t *), 0x080268d1)(party + slot * 28 + 12);
}

// 0801F3AC. Read the controller; A, B, Select and Start together re-launch the console.
void read_keys(Keys *k) {
    unsigned up = *(volatile uint16_t *)0x04000130, old = k->held; // zero bit: hold key
    k->held = ~up;
    k->released = old & up;
    unsigned pressed = (uint16_t) ~(up | old);
    k->pressed = pressed;
    if (!pressed)
        return; // nothing new: recovery also requires support
    unsigned at = k->next;
    k->history[at++] = pressed;
    if (at >= 8)
        at = 0;
    k->next = at;
    *(uint32_t *)0x03002298 = *(volatile uint32_t *)0x03000e20; // time of last support
    if (!(up & 15) && k->can_reset && pressed & 15)
        CALL(Void1, 0x0802180d)(k);
}

// 0801F406
PLACED void clear_keys(Keys *k) {
    register int zero __asm__("r1") = 0;
    k->next = SAME(zero);
    k->held = SAME(zero);
    k->pressed = SAME(zero);
    k->released = SAME(zero);
    k->can_reset = SAME(zero);
}

// 0801F414. True if the last support is exactly this suite; no known caller.
int match_keys(const Keys *k, int count, const uint16_t *wanted) {
    if (!k->pressed)
        return 0;
    int at = k->next;
    do {
        if (--at < 0)
            at = 7;
        if (wanted[--count] != k->history[at])
            return 0;
    } while (count);
    return 1;
}

// Block of the pile: 16 bit links, in words since 02000000; size in words, without header.
typedef struct {
    uint16_t next, size, previous;
    uint8_t used, pad7;
    uint16_t next_free, previous_free; // +8: only when the block is free
} Block;
#define HEAP ((Block *)0x02000800)
#define FREE_BLOCKS (*(Block **)0x030022b4)
#define BLOCK(link) ((Block *)(0x02000000 + (link) * 4))
#define LINK(block) ((uint16_t)((uintptr_t)(block) >> 2))

// 0801F454
PLACED void init_heap(void) {
    register Block *b __asm__("r0") = HEAP;
    register Block **first __asm__("r1") = &FREE_BLOCKS;
    register int size __asm__("r2") = 0xfdfe;
    KEEP(b);
    KEEP(first);
    KEEP(size);
    *first = b;
    register int zero __asm__("r1") = 0;
    b->next = SAME(zero);
    b->size = size;
    b->previous = SAME(zero);
    b->used = SAME(zero);
    b->next_free = SAME(zero);
    b->previous_free = SAME(zero);
}

static inline void take(Block *b) {
    unsigned next = b->next_free, previous = b->previous_free;
    b->used = 1;
    if (previous)
        BLOCK(previous)->next_free = next;
    else
        FREE_BLOCKS = next ? BLOCK(next) : 0;
    if (next)
        BLOCK(next)->previous_free = previous;
}

static inline void push(Block *b) {
    Block *first = FREE_BLOCKS;
    if (first) {
        b->next_free = LINK(first);
        first->previous_free = LINK(b);
    } else {
        b->next_free = 0;
    }
    b->previous_free = 0;
    FREE_BLOCKS = b;
}

static inline void absorb(Block *b, const Block *next) {
    b->size += next->size + 2;
    unsigned after = next->next;
    b->next = after;
    if (after)
        BLOCK(after)->previous = next->previous;
}

static inline void absorb_free(Block *b, const Block *next) {
    unsigned self = next->previous;
    absorb(b, next);
    unsigned before = next->previous_free, after = next->next_free;
    b->previous_free = before;
    if (before)
        BLOCK(before)->next_free = self;
    else
        FREE_BLOCKS = b;
    b->next_free = after;
    if (after)
        BLOCK(after)->previous_free = self;
}

// 0801F46C. Mark a busy block and remove it from the free list.
void take_block(Block *b) { take(b); }

// 0801F4A4. Place a block at the top of the free list.
void push_block(Block *b) { push(b); }

// 0801F4CC. Gathers a block and its neighbour; no known caller.
void absorb_block(Block *b, const Block *next) { absorb(b, next); }

// 0801F4EE. Gathers a block and his free neighbour, from which he takes the place in the
// free list.
void absorb_free_block(Block *b, const Block *next) { absorb_free(b, next); }

// 0801F53C. Smaller enough block; the end of the block is given, the beginning remains free.
// Tas full: the ROM continues with the zero address block, without rendering zero.
void *allocate_block(int bytes) {
    int words = (bytes + 3) >> 2, smallest = 0x7fffffff;
    Block *b = FREE_BLOCKS, *best = 0;
    for (;;) {
        int size = b->size;
        if (size < smallest) {
            if (size == words) {
                take(b);
                return (uint8_t *)b + 8;
            }
            if (size > words) {
                best = b;
                smallest = size;
            }
        }
        unsigned next = b->next_free;
        if (!next)
            break;
        b = BLOCK(next);
    }
    int rest = best->size - words - 2;
    if (rest <= 0) {
        take(best);
        return (uint8_t *)best + 8;
    }
    Block *made = (Block *)((uint8_t *)best + rest * 4 + 8);
    unsigned after = best->next;
    made->next = after;
    if (after)
        BLOCK(after)->previous = LINK(made);
    made->size = words;
    made->previous = LINK(best);
    made->used = 1;
    best->next = LINK(made);
    best->size = rest;
    return (uint8_t *)made + 8;
}

// 0801F5C0. Release a block and bring it together to its free neighbours.
void free_block(void *data) {
    if (!data)
        return;
    Block *b = (Block *)((uint8_t *)data - 8);
    b->used = 0;
    Block *next = b->next ? BLOCK(b->next) : 0, *previous = b->previous ? BLOCK(b->previous) : 0;
    int before = previous && !previous->used;
    if (next && !next->used) {
        if (before) {
            take(next);
            previous->size += b->size + next->size + 4;
            unsigned after = next->next;
            previous->next = after;
            if (after)
                BLOCK(after)->previous = b->previous;
        } else {
            absorb_free(b, next);
        }
    } else if (before) {
        absorb(previous, b);
    } else if (next || previous) {
        push(b);
    } else { // last block: the heap becomes whole again
        FREE_BLOCKS = b;
        b->next_free = b->previous_free = 0;
    }
}

// 0801F696. Free bytes; none known.
int count_free_bytes(void) {
    const Block *b = FREE_BLOCKS;
    int total = 0;
    for (;;) {
        total += b->size * 4;
        if (!b->next_free)
            return total;
        b = BLOCK(b->next_free);
    }
}

// 0801F6C4. Number of blocks; no known caller.
int count_blocks(void) {
    int count = 1;
    for (unsigned link = HEAP->next; link; link = BLOCK(link)->next)
        count++;
    return count;
}

// Scenes (03000E1C): active scene, past images, stack of suspended scenes. Methods: +4 input,
// +8 output, +12 image, +16 frame return, +20 result.
typedef struct {
    void *current;
    uint32_t frames;
    int32_t depth;
    void *suspended[]; // +12
} Scenes;
#define SCENES ((volatile Scenes *)0x03000e1c)
#define NO_SCENE ((void *)0x030022b8) // empty scene, during the changes

// 0801F6E0. Weft return interrupt.
PLACED void frame_interrupt(void) {
    volatile Scenes *s = SCENES;
    KEEP(s);
    s->frames++;
    void *scene = s->current;
    CALL_BY_R1(scene, method(scene, 16));
}

// 0801F6F8. Prepares controller, pile, display and sound.
PLACED void *start_engine(void *self) {
    if (!self) {
        self = CALL(void *(*)(int), ALLOC)(1);
        if (!self)
            return 0;
    }
    const uintptr_t *objects = (const uintptr_t *)0x087d561c;
    KEEP(objects);
    clear_keys((Keys *)objects[2]);
    init_heap();
    CALL(void (*)(uintptr_t), 0x080211d7)(objects[1]);
    *(uint32_t *)objects[1] = 0x0801f6e1; // frame_interrupt
    *(volatile uint16_t *)0x04000200 |= 1;
    CALL(void (*)(uintptr_t), 0x08020fa5)(objects[3]);
    CALL(void (*)(uintptr_t), 0x08021905)(objects[0]);
    read_keys((Keys *)objects[2]);
    return self;
}

// 0801F77E. Replaces the active scene.
void change_scene(void *scene) {
    void *old = SCENES->current;
    SCENES->current = NO_SCENE;
    call(old, 8);
    call(scene, 4);
    SCENES->current = scene;
}

// 0801F7A4. Hangs the active scene, plays it until it results, then resumes.
int run_modal_scene(void *scene) {
    int depth = SCENES->depth;
    void *old = SCENES->current;
    SCENES->depth = depth + 1;
    SCENES->suspended[depth] = old;
    SCENES->current = NO_SCENE;
    call(scene, 4);
    SCENES->current = scene;
    int result = CALL(int (*)(void), 0x0801f745)();
    if (SCENES->depth) { // null if close_scenes has all closed
        void *last = SCENES->current;
        SCENES->current = NO_SCENE;
        call(last, 8);
        depth = SCENES->depth - 1;
        SCENES->depth = depth;
        SCENES->current = SCENES->suspended[depth];
    }
    return result;
}

// 0801F7F6. Closes the active scene and all suspended scenes.
void close_scenes(void) {
    void *scene = SCENES->current;
    SCENES->current = NO_SCENE;
    call(scene, 8);
    while (SCENES->depth) {
        int depth = SCENES->depth - 1;
        SCENES->depth = depth;
        call(SCENES->suspended[depth], 8);
    }
}

// Compressed data: format, size, and content.
typedef struct {
    int32_t kind, size;
    uint8_t data[];
} Packed;

// 0801F844
__attribute__((optimize("no-schedule-insns2"))) void unpack(const Packed *from, void *to) {
    int kind = from->kind;
    const uint8_t *data = from->data;
    KEEP(data);
    if (__builtin_expect(kind == 0, 0))
        goto plain;
    if (kind == 1)
        goto packed;
    KEEP(kind);
    if (__builtin_expect(kind != 2, 0))
        return;
packed:
    CALL(void (*)(void *, const void *), 0x08023b59)(to, data);
    return;
plain:
    CALL(void (*)(void *, const void *, int), 0x080222a1)(to, data, from->size);
}

// 0801F86A. Same thing through a dictionary.
void unpack_mapped(const Packed *from, void *to, const uint8_t *dictionary) {
    if (!from->kind)
        CALL(void (*)(void *, const void *, const uint8_t *, int), 0x08023b95)
        (to, from->data, dictionary, from->size);
    else if (from->kind == 1)
        CALL(void (*)(void *, const void *, const uint8_t *), 0x08023b89)
        (to, from->data, dictionary);
}

// 0801F8EC. Half-word filling, 4 Kio at a time; no known caller.
void dma_fill_halves(Dma *d, uintptr_t to, uint16_t value, uint32_t bytes) {
    do {
        uint32_t part = bytes < 0x1000 ? bytes : 0x1000;
        *(volatile uint16_t *)0x03003910 = value;
        start_dma(d, 0x03003910, to, part >> 1, 0x8100);
        to += part;
        bytes -= part;
    } while (bytes);
}

// 0801F91A. Word filling, 4 Kio at a time.
void dma_fill_words(Dma *d, uintptr_t to, uint32_t value, uint32_t bytes) {
    do {
        uint32_t part = bytes < 0x1000 ? bytes : 0x1000;
        *(volatile uint32_t *)0x03003914 = value;
        start_dma(d, 0x03003914, to, part >> 2, 0x8500);
        to += part;
        bytes -= part;
    } while (bytes);
}

// 0801F94C. Page displayed in image mode; none known caller.
uintptr_t shown_page(void) {
    return *(volatile uint16_t *)0x04000000 & 16 ? 0x06000000 : 0x0600a000;
}

// 0801F960. L , other page; no known caller.
uintptr_t hidden_page(void) {
    return *(volatile uint16_t *)0x04000000 & 16 ? 0x0600a000 : 0x06000000;
}

// 0801F974. Fills a rectangle with a map of 32 wide boxes.
void fill_map_cells(const Rect *r, uint16_t *map, uint16_t value) {
    int width = r->right - r->left;
    uint16_t *cell = map + r->top * 32 + r->left;
    for (int rows = r->top; rows < r->bottom; rows++) {
        uint16_t *next = cell + 32;
        for (int n = width; n > 0; n--)
            *cell++ = value;
        cell = next;
    }
}

// 0801F9B8. Numbers the boxes of a rectangle from value.
LOOPS void number_map_cells(const Rect *r, uint16_t *map, unsigned value) {
    int left = r->left;
    KEEP(left);
    register int right __asm__("r4") = r->right;
    KEEP(right);
    int columns = 32;
    KEEP(columns);
    right -= left;
    KEEP(right);
    right = columns - right; // from the end of a line to the beginning of the next
    KEEP(right);
    int row = r->top;
    KEEP(row);
    int first = row; // copy replaces the "bx lr" of the original: same duration
    KEEP(first);
    first *= 32;
    KEEP(first);
    uint16_t *cell = (uint16_t *)((first + left) * 2 + (uintptr_t)map);
    KEEP(cell);
    if (r->bottom <= row)
        return;
    register int step __asm__("r6") = right * 2;
    KEEP(step);
    do {
        int x = r->left;
        KEEP(x);
        right = r->right;
        KEEP(right);
        if (right > x) {
            do {
                unsigned number = value;
                KEEP(number);
                *cell = number;
                right = r->right;
                KEEP(right);
                cell++;
                KEEP(cell);
                value++;
                KEEP(value);
                x++;
                KEEP(x);
            } while (right > x);
        }
        int bottom = r->bottom;
        KEEP(bottom);
        cell = (uint16_t *)((uint8_t *)cell + step);
        KEEP(cell);
        row++;
        KEEP(row);
        if (bottom <= row)
            break;
    } while (1);
}

// 0801F9FC. Masks 128 sprites of a copy of the OAM.
void clear_oam(void *oam) {
    *(volatile uint32_t *)0x03003914 = 0x200;
    start_dma(DMA_3, 0x03003914, (uintptr_t)oam, 256, 0x8500);
}

// 0801FA16
PLACED void copy_oam(const void *oam) {
    register struct {
        uint32_t source, target;
        uint16_t count, control;
    } *d __asm__("r0") = (void *)DMA_3;
    KEEP(d);
    d->source = (uintptr_t)oam;
    d->target = 0x07000000;
    d->count = (uintptr_t)d >> 18; // 256, from the address
    int control = 0x8400;
    KEEP(control);
    d->control = control;
    __asm__ volatile("" : : : "memory");
}

// 56 bytes drawing area, with its text.
typedef struct {
    uint8_t mode, leading, pad2[2]; // 1: centred text; interline
    int32_t x, y;                   // +4
    uintptr_t font;                 // +12
    uint32_t unknown16[4];
    uintptr_t plot;                   // +32
    uint32_t pixels;                  // +36
    uint8_t colour, border, pad42[2]; // +40
    uint32_t unknown44[2];
    uint32_t size; // +52
} Canvas;
_Static_assert(sizeof(Canvas) == 56, "Canvas");

static void write_with(Canvas *c, int border, const char *text) {
    c->border = border;
    CALL(void (*)(Canvas *, const char *), 0x0801fae7)(c, text);
}

static void wrap_with(Canvas *c, int border, const char *text) {
    c->border = border;
    CALL(void (*)(Canvas *, int, const char *), 0x0801fbb3)(c, 220, text);
}

// 0801FD28. Error screen: file, line and message, then stop permanently.
__attribute__((noreturn)) void show_failure(const char *message, const char *file, int line,
                                            int kind) {
    volatile uint16_t *display = (volatile uint16_t *)0x04000000;
    *(volatile uint16_t *)0x04000208 = 0; // more interruptions
    CALL(void (*)(uintptr_t), 0x0802105d)(0x030026bc);
    init_heap();
    display[0] = 0x404;
    display[16] = 256;
    display[17] = 0;
    display[18] = 0;
    display[19] = 256;
    *(volatile uint32_t *)0x04000028 = 0;
    *(volatile uint32_t *)0x0400002c = 0;
    Canvas c;
    CALL(void (*)(Canvas *, int, int), 0x0802130d)(&c, 240, 160);
    CALL(void (*)(uint32_t, int, uint32_t), 0x080223c9)(c.pixels, 0, c.size);
    c.font = 0x087d5630;
    c.colour = 1;
    c.plot = 0x08021373;
    c.leading = 10;
    c.x = 120;
    c.y = 10;
    c.mode = 1;
    write_with(&c, 4, (const char *)0x0801fe34);
    c.x = 3;
    c.y = 30;
    c.mode = 0;
    write_with(&c, 3, (const char *)0x0801fe48);
    wrap_with(&c, 2, file);
    c.x = 3;
    write_with(&c, 3, (const char *)0x0801fe50);
    c.border = 2;
    CALL(void (*)(Canvas *, const char *, int), 0x0801fb89)(&c, (const char *)0x0801fe58, line);
    write_with(&c, 3, (const char *)(kind ? 0x0801fe60 : 0x0801fe70));
    wrap_with(&c, 2, message);
    start_dma(DMA_3, 0x087d619e, 0x05000000, 16, 0x8000);
    start_dma(DMA_3, c.pixels, 0x06000000, 9600, 0x8400);
    for (;;)
        ;
}

// Sample: loop terminals and frequency.
typedef struct {
    uint32_t data;
    uint8_t mode, pad5;
    uint16_t start, end, rate; // +6
} Sample;

typedef struct Voice Voice;
struct Voice {
    int32_t position, step; // 1/16384 d
    uint32_t data;          // +8
    uint16_t left, right;   // +12: volumes
    uint8_t changes;        // +16: 1 active, 2 frequency, 4 starting, 8 sample, 16 volume
    uint8_t mode;           // +17 : 1 loop, 2 round trip, 4 back
    uint8_t volume;         // +18
    int8_t pan;             // +19
    uint16_t rate, pad22;   // +20
    uintptr_t mix;          // +24
    int32_t speed;          // +28: absolute step value
    int32_t start, end;     // +32
    const Sample *sample;   // +40
    uint8_t *owner;         // +44
    uint32_t pitch;         // +48
    uint8_t master;         // +52
};
_Static_assert(__builtin_offsetof(Voice, master) == 52, "Voice");

// 0801FE86. Apply modified settings for one voice.
__attribute__((optimize("no-schedule-insns2", "no-gcse", "no-tree-pre", "no-tree-fre",
                        "no-tree-dominator-opts", "no-tree-sink", "no-reorder-blocks",
                        "no-crossjumping", "no-cse-follow-jumps"))) void
update_voice(Voice *v) {
    int changes = v->changes;
    KEEP(changes);
    int active = changes; // copy replaces the "bx lr" of the original: same duration
    KEEP(active);
    if (!(active & 1))
        return;
    if (changes & 16) {
        int volume = v->master;
        KEEP(volume);
        volume *= v->volume;
        int pan = v->pan;
        KEEP(pan);
        int left = 64;
        KEEP(left);
        left -= pan;
        KEEP(left);
        pan += 64;
        KEEP(pan);
        left = left * volume >> 10;
        KEEP(left);
        left = (uint16_t)left;
        KEEP(left);
        int right = pan * volume >> 10;
        KEEP(right);
        right = (uint16_t)right;
        KEEP(right);
        v->left = left;
        v->right = right;
        KEEP(right);
        if (!(right | left)) {
            v->mix = 0x0801fe85; // mute: immediate return
            KEEP(v);
        } else {
            v->mix = 0x03000520;
        }
    }
    if (changes & 8) {
        const Sample *s = v->sample;
        v->data = s->data;
        v->start = s->start << 14;
        v->end = s->end << 14;
        v->rate = s->rate;
        v->mode = s->mode;
    }
    if (changes & 4) {
        v->position = 0;
        int mode = v->mode, backwards = 4;
        KEEP(backwards);
        v->mode = mode & ~backwards;
    }
    if (changes & 2) {
        int speed = ((v->pitch * v->rate >> 14) * 0x1063 + 0x7ff) >> 12;
        KEEP(speed);
        v->speed = speed;
        if (v->mode & 4) {
            v->step = -speed;
            KEEP(v);
        } else {
            v->step = speed;
        }
    }
    v->changes = 1;
}

// BIOS Division.
static inline __attribute__((always_inline)) int divide(int value, int by) {
    register int r0 __asm__("r0") = value;
    register int r1 __asm__("r1") = by;
    __asm__ volatile("svc 6" : "+r"(r0), "+r"(r1) : : "r3", "cc");
    return r0;
}

// Mixture count samples; 080221DE contains "bx r3".
#define MIX(count)                                                                                 \
    CALL(void (*)(Voice *, uint32_t *, int, uintptr_t), 0x080221df)(v, out, count, v->mix)

// A copy without effect, therefore an instruction: replaces a jump that CCG does not have
// to make.
#define WAIT_ONE()                                                                                 \
    do {                                                                                           \
        int copy = count;                                                                          \
        KEEP(copy);                                                                                \
    } while (0)
// Block order: the rare case goes further.
#define RARE(test) __builtin_expect(test, 0)
#define OFTEN(test) __builtin_expect(test, 1)

// The voice reaches a limit: mixes the preceding one, then resumes to the given position.
#define MIX_PART(back)                                                                             \
    do {                                                                                           \
        int next = (back);                                                                         \
        uint32_t *from = out;                                                                      \
        KEEP(next);                                                                                \
        out += part;                                                                               \
        count -= part;                                                                             \
        CALL(void (*)(Voice *, uint32_t *, int, uintptr_t), 0x080221df)(v, from, part, v->mix);    \
        v->position = next;                                                                        \
    } while (0)

// 0801FF22. Adds count samples of one voice. All three modes are written in full, as the
// original.
__attribute__((optimize("O2", "no-schedule-insns2", "no-gcse", "no-tree-pre", "no-tree-fre",
                        "no-tree-dominator-opts", "no-tree-sink", "no-crossjumping",
                        "no-cse-follow-jumps", "no-tree-ch", "no-tree-loop-optimize",
                        "no-tree-tail-merge"))) void
mix_voice(Voice *v, uint32_t *out, int count) {
    int position, target, part;
    int changes = v->changes;
    KEEP(changes);
    if (!(changes & 1))
        return;
    int mode = v->mode;
    KEEP(mode);
    if (RARE(!(mode & 1)))
        goto once;
    if (RARE(!(mode & 2)))
        goto loop;
    do { // round-trip
        position = v->position;
        target = v->step * count;
        target += position;
        KEEP(target);
        if (v->mode & 4) {
            int start = v->start;
            KEEP(start);
            if (OFTEN(start <= target)) {
                MIX(count);
                v->position = target;
                return;
            }
            part = divide(position + v->speed - 1 - start, v->speed);
            KEEP(part);
            MIX_PART(v->start * 2 - v->position + v->speed * part);
            v->mode &= ~4;
            v->step = v->speed;
        } else {
            int end = v->end;
            KEEP(end);
            if (OFTEN(end > target)) {
                MIX(count);
                v->position = target;
                return;
            }
            part = divide(end + v->speed - 1 - position, v->speed);
            KEEP(part);
            MIX_PART(v->end * 2 - v->position - v->speed * part - 1);
            v->mode |= 4;
            v->step = -v->speed;
        }
    } while (count > 0);
    return;
loop:
    KEEP(v);
    do {
        position = v->position;
        target = v->step * count;
        target += position;
        KEEP(target);
        int end = v->end;
        KEEP(end);
        if (RARE(end > target))
            goto whole;
        part = divide(end + v->speed - 1 - position, v->speed);
        KEEP(part);
        MIX_PART(v->position + v->speed * part - (v->end - v->start));
        WAIT_ONE();
        if (count <= 0)
            return;
        WAIT_ONE();
        WAIT_ONE();
        WAIT_ONE();
    } while (1);
whole: // no bounds reached
    MIX(count);
    v->position = target;
    return;
once:
    WAIT_ONE();
    KEEP(v);
    position = v->position;
    target = v->step * count;
    target += position;
    KEEP(target);
    int end = v->end;
    KEEP(end);
    if (RARE(end > target))
        goto whole;
    WAIT_ONE();
    WAIT_ONE();
    WAIT_ONE();
    WAIT_ONE();
    WAIT_ONE();
    WAIT_ONE();
    WAIT_ONE();
    part = divide(end + v->speed - 1 - position, v->speed);
    KEEP(part);
    MIX(part);
    v->changes = 0; // end of sound
    if (v->owner)
        v->owner[74] &= ~4;
}
