// Phase 52C. Actor Manager (object in 030013B0): lists, sprite tiles, display.
#include "actor_types.h"

// The beach of tiles, counted in blocks of 64 bytes. The nearby beaches form one chain,
// the beaches free another; 255 = none.
typedef struct {
    uint8_t used, pad;      // 0 free, 1 socket, 255 unused descriptor
    uint16_t start, size;   // +2, +4
    uint8_t after, before;  // +6, +7: neighbors; after chain also unused
    uint8_t next, previous; // +8, +9 : free beaches
} Range;
_Static_assert(sizeof(Range) == 10, "Range");
#define NONE 255
#define RANGES 138

typedef struct {
    int32_t count;
    void *items[128];
} List;
typedef struct {
    int32_t count;
    void *items[32];
} ShortList;

typedef struct {
    uint8_t free, unused, pad2[2]; // first free and unused beaches
    List actors;                   // +4
    List drawn;                    // +0x208: actors drawn in this image
    List waiting;                  // +0x40C: actors who have returned their tiles
    ShortList timed;               // +0x610: metered objects (+4)
    Range ranges[RANGES];          // +0x694
    void *saved;                   // +0xBF8: copy of this object
    void *saved_sounds;            // +0xBFC: current sounds
    uint8_t owner[512];            // +0xC00: range taken that starts at this block
} Manager;
_Static_assert(__builtin_offsetof(Manager, waiting) == 0x40c, "waiting");
_Static_assert(__builtin_offsetof(Manager, timed) == 0x610, "timed");
_Static_assert(__builtin_offsetof(Manager, ranges) == 0x694, "ranges");
_Static_assert(__builtin_offsetof(Manager, saved) == 0xbf8, "saved");
_Static_assert(sizeof(Manager) == 0xe00, "Manager");

typedef struct {
    uint32_t *oam;  // OAM buffer (0802E8B4)
    uint8_t *sound; // sound engine (030026BC), channels in +0x5C4
    Manager *manager;
} Engine;
#define ENGINE ((const Engine *)0x0802e8b4)

// Keep a value in its registry: otherwise, CCG folds addresses and constants.
#define KEEP(value) __asm__ volatile("" : "+r"(value))
// Method call as in the ROM: 080221DA contains "bx r1".
#define CALL_BY_R1 CALL(int (*)(void *, uintptr_t), 0x080221db)
typedef struct {
    uint32_t source, target;
    uint16_t count, control;
} Dma;
#define FAST __attribute__((optimize("O2")))
#define FILL_WORD (*(volatile uint32_t *)0x03003914)
#define EMPTY_ACTOR 0x030021b0 // neutral object of free boxes
#define EMPTY_TIMED 0x030013a8
#define COPY(to, from, size)                                                                       \
    CALL(void (*)(void *, const void *, unsigned), 0x08022359)(to, from, size)
#define BROADCAST CALL(int (*)(Manager *, int, void *), 0x0801e5b7)

static inline __attribute__((always_inline)) void dma(uintptr_t from, uintptr_t to, unsigned count,
                                                      unsigned control) {
    volatile uint32_t *d = DMA3;
    __asm__("" : "+l"(d)); // keep the address in a single register
    d[0] = from;
    d[1] = to;
    ((volatile uint16_t *)d)[4] = count;
    ((volatile uint16_t *)d)[5] = control;
}

// Removes an element like 080269D4: the suite moves back from a box.
static inline __attribute__((always_inline)) void erase(int32_t *count, void **item, int index) {
    int left = --*count - index;
    if (left)
        dma((uintptr_t)(item + 1), (uintptr_t)item, left, 0x8400);
}
#define ERASE CALL(void (*)(void *, int), 0x080269d5)

static int find(const List *list, const void *item) {
    for (int i = 0; i < list->count; i++)
        if (list->items[i] == item)
            return i;
    return -1;
}

static inline void append(List *list, void *item) {
    int n = list->count;
    list->count = n + 1;
    list->items[n] = item;
}

// 0801DD44. Range a beach in the top of the free.
void push_free_range(Manager *m, int index) {
    Range *r = &m->ranges[index];
    r->used = 0;
    r->previous = NONE;
    unsigned head = m->free;
    r->next = head;
    if (head != NONE)
        m->ranges[head].previous = index;
    m->free = index;
}

// 0801DD7A. Sorts a descriptor at the top of the unused ones.
void drop_range(Manager *m, int index) {
    Range *r = &m->ranges[index];
    r->used = NONE;
    r->before = NONE;
    unsigned head = m->unused;
    r->after = head;
    if (head != NONE)
        m->ranges[head].before = index;
    m->unused = index;
}

// 0801DDAE. Gathers a beach and its free neighbour who follows it; it takes its place.
void merge_ranges(Manager *m, int index, int next) {
    Range *r = &m->ranges[index], *n = &m->ranges[next];
    r->size += n->size;
    r->after = n->after;
    if (n->after != NONE)
        m->ranges[n->after].before = index;
    r->previous = n->previous;
    if (n->previous != NONE)
        m->ranges[n->previous].next = index;
    else
        m->free = index;
    r->next = n->next;
    if (n->next != NONE)
        m->ranges[n->next].previous = index;
    drop_range(m, next);
}

// 0801DE28. Gets a beach out of the free chain.
void unlink_range(Manager *m, int index) {
    const Range *r = &m->ranges[index];
    if (r->previous == NONE)
        m->free = r->next;
    else
        m->ranges[r->previous].next = r->next;
    if (r->next != NONE)
        m->ranges[r->next].previous = r->previous;
}

// 0801DE74. Makes tiles taken from fabric, and brings together the nearby free beaches.
FAST void free_tiles(Manager *m, int tile) {
    unsigned index = m->owner[tile >> 1];
    Range *r = &m->ranges[index];
    r->used = 0;
    unsigned after = r->after, before = r->before;
    Range *a = &m->ranges[after], *b = &m->ranges[before];
    if (before != NONE && !b->used) {
        if (after != NONE && !a->used) {
            unlink_range(m, after);
            b->size += r->size + a->size;
            b->after = a->after;
            if (a->after != NONE)
                m->ranges[a->after].before = r->before;
            drop_range(m, r->after);
        } else {
            b->size += r->size;
            b->after = after;
            if (after != NONE)
                a->before = before;
        }
        drop_range(m, index);
    } else if (after != NONE) {
        if (a->used)
            push_free_range(m, index);
        else
            merge_ranges(m, index, after);
    } else if (before != NONE) {
        push_free_range(m, index);
    } else {
        m->free = index;
        r->next = NONE;
        r->previous = NONE;
    }
}

// 0801DF9C. Common destroyer of sprites: makes their tiles.
void free_sprite_tiles(Actor *a) {
    free_tiles(ENGINE->manager, a->tile);
    a->tile = 0xffff;
}

// 0801DFBC. Take the free range of the right size, otherwise the end of the smallest that
// is enough. Returns the tile number, or -1.
FAST int take_tiles(Manager *m, int bytes) {
    int size = bytes >> 6, best_size = 0x7fffffff;
    unsigned best = NONE, index = m->free;
    if (index == NONE)
        return -1;
    Range *r;
    do {
        r = &m->ranges[index];
        int n = r->size;
        if (n < best_size) {
            if (n == size) {
                best = index;
                goto whole;
            }
            if (n > size) {
                best = index;
                best_size = n;
            }
        }
        index = r->next;
    } while (index != NONE);
    if (best == NONE)
        return -1;
    r = &m->ranges[best];
    unsigned fresh = m->unused;
    if (fresh == NONE) { // more descriptor: the whole range
    whole:
        r->used = 1;
        unlink_range(m, best);
        m->owner[r->start] = best;
        return r->start * 2;
    }
    Range *f = &m->ranges[fresh];
    unsigned head = f->after;
    m->unused = head;
    if (head != NONE)
        m->ranges[head].before = NONE;
    f->before = best;
    f->after = r->after;
    if (r->after != NONE)
        m->ranges[r->after].before = fresh;
    r->after = fresh;
    r->size -= size;
    f->used = 1;
    f->start = r->start + r->size;
    f->size = size;
    m->owner[f->start] = fresh;
    return f->start * 2;
}

// 0801E0B6
void take_sprite_tiles(Actor *a) { a->tile = take_tiles(ENGINE->manager, a->tile_bytes); }

// 0801E0C8
void append_actor(Manager *m, void *actor) { append(&m->actors, actor); }

// 0801E0DA. Removes an actor from his list, then calls his destroyer. Absent
// from both lists, he still loses a place in the second (index -1), like the ROM.
void remove_actor(Manager *m, void *actor) {
    List *list = &m->actors;
    int index = find(list, actor);
    if (index == -1) {
        list = &m->waiting;
        index = find(list, actor);
    }
    ERASE(list, index);
    list->items[list->count] = (void *)EMPTY_ACTOR;
    CALL(Void1, method(actor, 4))(actor);
}

// 0801E152. Replaces an actor; if he was waiting for his tiles, the new one joins the assets.
void replace_actor(Manager *m, void *old, void *actor) {
    int index = find(&m->actors, old);
    if (index != -1) {
        m->actors.items[index] = actor;
        return;
    }
    ERASE(&m->waiting, find(&m->waiting, old));
    append(&m->actors, actor);
}

// A step of a counter; at zero, the object leaves the list, concludes (+12) and then destroys
// (+8).
static inline __attribute__((always_inline)) void count_down(ShortList *list, void **item, int i) {
    int32_t *object = *item;
    if (--object[1])
        return;
    erase(&list->count, item, i);
    CALL(Void1, method(object, 12))(object);
    CALL(Void1, method(object, 8))(object);
}

// 0801E1B4. Each image: meters, then +8 method of actors, from last to first.
FAST void tick_actors(Manager *m) {
    int i = m->timed.count - 1;
    if (i >= 0) {
        void **item = &m->timed.items[i];
        do
            count_down(&m->timed, item--, i);
        while (--i >= 0);
    }
    i = m->actors.count - 1;
    if (i < 0)
        return;
    void **item = &m->actors.items[i];
    do {
        void *actor = *item--;
        CALL(Void1, method(actor, 8))(actor);
    } while (--i >= 0);
}

// 0801E248. Meters of the only objects with +4 method yes.
__attribute__((optimize("Os", "no-ivopts", "no-tree-loop-optimize", "no-schedule-insns2",
                        "no-reorder-blocks", "no-gcse", "no-tree-ch", "no-tree-pre", "no-tree-fre",
                        "no-tree-dominator-opts", "no-tree-sink"))) void
tick_timed(Manager *m) {
    ShortList *list = &m->timed;
    KEEP(list);
    int i = list->count - 1;
    if (i < 0)
        return;
    do {
        void **item = (void **)list + i;
        KEEP(item);
        void **volatile before = item; // on the stack, as the original
        item++;
        KEEP(item);
        int32_t *object = *item;
        if (CALL_BY_R1(object, method(object, 4)) && !--object[1]) {
            int left = --list->count - i;
            KEEP(left);
            if (left) {
                Dma *d = (Dma *)DMA3;
                KEEP(d);
                d->source = (uintptr_t)(before + 2);
                d->target = (uintptr_t)item;
                d->count = left;
                int control = 0x8400;
                KEEP(control);
                d->control = control;
                __asm__ volatile("" : : : "memory");
            }
            CALL_BY_R1(object, method(object, 12));
            CALL_BY_R1(object, method(object, 8));
        }
    } while (--i >= 0);
}

// 0801E2B6. Copy the OAM buffer (like 0801FA16), then method +20 of the actors drawn.
FAST void show_actors(Manager *m) {
    dma((uintptr_t)ENGINE->oam, 0x07000000, 256, 0x8400);
    List *drawn = &m->drawn;
    int i = drawn->count - 1;
    if (i >= 0) {
        void **item = &drawn->items[i];
        do {
            void *actor = *item--;
            CALL(Void1, method(actor, 20))(actor);
        } while (--i >= 0);
    }
    drawn->count = 0;
}

static inline void fill(uint32_t value, void *to, unsigned words) {
    FILL_WORD = value;
    dma((uintptr_t)&FILL_WORD, (uintptr_t)to, words, 0x8500);
}

// 0801E2E8. Sorts visible actors (+12) by priority and then by bottom (080282F8), and draws them
// (+16) in the OAM buffer; those responding yes are noted.
FAST void draw_actors(Manager *m) {
    struct {
        uint32_t *next, *start;
        int32_t unknown;
    } oam;
    List seen;
    void **end = seen.items;
    int i = m->actors.count - 1;
    if (i >= 0) {
        void **item = &m->actors.items[i];
        do {
            if (CALL(Int1, method(*item, 12))(*item))
                *end++ = *item;
            item--;
        } while (--i >= 0);
    }
    CALL(void (*)(void **, void **), 0x080283c5)(seen.items, end - 1);
    fill(0x200, ENGINE->oam, 256); // as 0801F9FC: hidden sprites
    oam.next = ENGINE->oam;
    oam.start = ENGINE->oam;
    oam.unknown = 0;
    for (void **item = seen.items; item != end; item++) {
        if (CALL(int (*)(void *, void *), method(*item, 16))(*item, &oam))
            append(&m->drawn, *item);
    }
}

// 0801E434. Destroy all and re-issue the lists and tiles.
void clear_actors(Manager *m) {
    for (int i = m->actors.count - 1; i >= 0; i--) {
        void *actor = m->actors.items[i];
        CALL(Void1, method(actor, 4))(actor);
    }
    for (int i = m->waiting.count - 1; i >= 0; i--) {
        void *actor = m->waiting.items[i];
        CALL(Void1, method(actor, 4))(actor);
    }
    for (int i = m->timed.count - 1; i >= 0; i--) {
        void *object = m->timed.items[i];
        CALL(Void1, method(object, 8))(object);
    }
    fill(EMPTY_ACTOR, m->actors.items, 128);
    fill(EMPTY_ACTOR, m->drawn.items, 128);
    fill(EMPTY_ACTOR, m->waiting.items, 128);
    fill(EMPTY_TIMED, m->timed.items, 32);
    m->actors.count = 0;
    m->drawn.count = 0;
    m->waiting.count = 0;
    m->timed.count = 0;
    fill(0xffffffff, m->ranges, sizeof(m->ranges) / 4);
    m->ranges[0].used = 0;
    m->ranges[0].start = 0;
    m->ranges[0].size = 512;
    for (int i = 1; i < RANGES; i++) {
        m->ranges[i].after = i + 1;
        m->ranges[i].before = i - 1;
    }
    m->ranges[1].before = NONE;
    m->ranges[RANGES - 1].after = NONE;
    m->free = 0;
    m->unused = 1;
}

// 0801E580. Larger free range, in bytes; 0 if the list of actors is full.
int largest_free_tiles(const Manager *m) {
    if (m->actors.count == 128)
        return 0;
    int best = 0;
    for (unsigned i = m->free; i != NONE; i = m->ranges[i].next)
        if (m->ranges[i].size > best)
            best = m->ranges[i].size;
    return best << 6;
}

static int count_list(const List *list, int kind, void *arg) {
    int total = 0;
    for (int i = list->count - 1; i >= 0; i--) {
        void *actor = list->items[i];
        if (CALL(Int3, method(actor, 36))(actor, kind, arg))
            total++;
    }
    return total;
}

// 0801E674. Number of active and then pending actors responding to a message.
int count_event(Manager *m, int kind, void *arg) {
    int total = count_list(&m->actors, kind, arg);
    return total + count_list(&m->waiting, kind, arg);
}

// 0801E6E0. Destroys metered objects whose +4 method responds yes, keep others.
void purge_timed(Manager *m) {
    ShortList kept;
    kept.count = 0;
    fill(EMPTY_TIMED, kept.items, 32);
    for (int i = 0; i < m->timed.count; i++) {
        void **item = &m->timed.items[i];
        if (CALL(Int1, method(*item, 4))(*item))
            CALL(Void1, method(*item, 8))(*item);
        else
            kept.items[kept.count++] = *item;
    }
    COPY(&m->timed, &kept, sizeof(kept));
}

// 0801E75A. Message 8, copy of the object and sounds in progress, then
// refurbishing without destroying anything. Copy refused: the ROM continues with a null pointer.
void suspend_actors(Manager *m) {
    BROADCAST(m, 8, 0);
    purge_timed(m);
    m->saved_sounds = CALL(void *(*)(void *), 0x08020229)(ENGINE->sound + 0x5c4);
    Manager *copy = CALL(Manager * (*)(unsigned), ALLOC)(sizeof(Manager));
    if (copy)
        COPY(copy, m, sizeof(Manager));
    m->saved = copy;
    m->timed.count = 0;
    m->actors.count = 0;
    m->waiting.count = 0;
    clear_actors(m);
}

// 0801E7B4. Return to copied state, then message 9.
void restore_actors(Manager *m) {
    clear_actors(m);
    void *copy = m->saved;
    COPY(m, copy, sizeof(Manager));
    CALL(Void1, FREE)(copy);
    CALL(void (*)(void *, void *), 0x08020281)(ENGINE->sound + 0x5c4, m->saved_sounds);
    BROADCAST(m, 9, 0);
}

// 0801E81E. Frees tiles until they have a range of this size. Actors receive by +24 a degree
// of increasing urgency: 1 = to destroy, 2 = makes its tiles (+28) and waits.
void make_tile_room(Manager *m, int bytes) {
    for (int urgency = 0; largest_free_tiles(m) < bytes; urgency++) {
        for (int i = m->actors.count - 1; i >= 0; i--) {
            void *actor = m->actors.items[i];
            int answer = CALL(int (*)(void *, int), method(actor, 24))(actor, urgency);
            if (answer == 1) {
                CALL(Void1, method(actor, 4))(actor);
            } else if (answer == 2) {
                CALL(Void1, method(actor, 28))(actor);
                append(&m->waiting, actor);
            } else {
                continue;
            }
            ERASE(&m->actors, i);
        }
        draw_actors(m);
        show_actors(m);
    }
}

// 0801E93E. The actors waiting are back active and take over their tiles (+32).
void resume_actors(Manager *m) {
    for (int i = m->waiting.count - 1; i >= 0; i--) {
        void *actor = m->waiting.items[i];
        append(&m->actors, actor);
        CALL(Void1, method(actor, 32))(actor);
    }
    m->waiting.count = 0;
}
