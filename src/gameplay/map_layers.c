// Map display: decor records, camera, collision grids, tile layers and flight inclined layer
// (08005040 to 08005FDD).
#include "map_display.h"

typedef struct {
    int32_t a, b, c, d, x, y;
} Matrix;
typedef struct {
    int32_t ab, cd, x, y;
} Line; // registers 04000020 to 0400002F

// Sheet of a tile layer: w × h grid compressed blocks of 32 × 32 squares.
typedef struct {
    uintptr_t create;
    int32_t scale_x, scale_y; // +4: camera step per pixel
    int32_t x, y;             // +12
    uint8_t w, h, pad22[2];   // +20
    const uint32_t *blocks[]; // +24
} TileSpec;
typedef struct {
    uintptr_t methods;
    uint8_t index, pad5[3];
    const TileSpec *spec;    // +8
    const uint8_t *shown[4]; // +12: 2 × 2 blocks visible
    uint8_t loaded[4];       // +28: block number of each memory box
    Point cell;              // +32
    uint8_t cache[4][2048];  // +40
} TileLayer;
_Static_assert(sizeof(TileLayer) == 0x2028, "TileLayer");

// Sloping layer: 32 × 32-box blocks of one byte, world repeated.
typedef struct {
    uintptr_t create;
    uint8_t w, h, pad6[2];
    const uint32_t *blocks[]; // +8
} AffineSpec;
typedef struct {
    uintptr_t methods;
    const AffineSpec *spec;  // +4
    const uint8_t *shown[9]; // +8: the 3 × 3 blocks around the camera
    int32_t loaded[9];       // +44
    Point cell;              // +80
    uint8_t cache[9][1024];  // +88
} AffineLayer;
_Static_assert(sizeof(AffineLayer) == 0x2458, "AffineLayer");

// Layer of one block, which can scroll alone.
typedef struct {
    uintptr_t create;
    int32_t scale, pad8;      // +4: not even on both axes
    int32_t x, y;             // +12
    int32_t speed_x, speed_y; // +20: per image
    const uint32_t *block;    // +28
} StillSpec;
typedef struct {
    uintptr_t methods;
    uint8_t index, pad5[3];
    const StillSpec *spec;
} StillLayer;

// Action area: common basis for manufacturers of map_screen.c.
typedef struct {
    uintptr_t create;
    uintptr_t (*source)(void);
    uint32_t box[2];
} ZoneSpec;
typedef struct {
    uintptr_t methods;
    uint32_t box[2];
    uintptr_t source;
} Zone;

// Animated tiles: the sheet gives the number of images, tiles per image and the first tile.
typedef struct {
    uint8_t count, tiles;
    uint16_t first;
    const uint8_t *images[];
} TileImages;
typedef struct {
    int16_t image;
    uint16_t delay;
    const TileImages *images;
} TileAnimation;

typedef struct {
    uint32_t source, target;
    uint16_t count, control;
} Dma;
#define DMA (*(volatile Dma *)0x040000d4)
enum { HALVES = 0x8000, WORDS = 0x8400 }; // immediate copy, by 16 or 32 bits
#define REG16(a) (*(volatile uint16_t *)(a))
#define SCREEN 0x0600e000        // tiles cards, 2 Kio per layer
#define AFFINE_SCREEN 0x0600f000 // 64 × 64 byte cells
#define SAVED (*(Display **)0x03000f2c)
#define NO_TILES ((const uint8_t *)0x08028fd4) // empty block
#define NO_CELLS ((const uint8_t *)0x080297ec)
#define IRQ_HANDLERS (*(uintptr_t *const *)0x080297e4)
#define DISPLAY (*(const Display *const *)0x080297e8)
#define COPY ((void (*)(void *, const void *, uint32_t))0x08022359)
#define UNPACK_TO ((void (*)(const void *, void *))UNPACK)
#define ALLOCATE ((void *(*)(uint32_t))ALLOC)

// Empty barriers: the value passes through a register; memory is reread. As in the ROM.
#define KEEP(v) __asm__("" : "+r"(v))
#define LINE(v) __asm__ volatile("" : "+r"(v))
#define RELOAD __asm__("" : : : "memory")
// A step of calculation, in the written order.
#define STEP(v, e)                                                                                 \
    do {                                                                                           \
        v = e;                                                                                     \
        LINE(v);                                                                                   \
    } while (0)

static inline __attribute__((always_inline)) void copy_dma(uint32_t source, uint32_t target,
                                                           unsigned count, unsigned control) {
    DMA.source = source;
    DMA.target = target;
    DMA.count = count;
    DMA.control = control;
}

// The same copy by words, the size in bytes.
static inline __attribute__((always_inline)) void send_words(const void *source, uint32_t target,
                                                             unsigned bytes) {
    Dma *dma = (Dma *)&DMA;
    KEEP(dma);
    dma->source = (uintptr_t)source;
    dma->target = target;
    dma->count = bytes >> 2;
    unsigned control = WORDS;
    __asm__("" : "+r"(control) : : "memory"); // the rest is written before departure
    dma->control = control;
}

// 08005040 : end image of layers, then animated tiles.
void display_end_frame(Display *d) {
    const uintptr_t *objects = (const uintptr_t *)0x08028fb4;
    KEEP(objects);
    ((void (*)(uintptr_t, Display *))0x08004b2f)(objects[0], d);
    ((void (*)(uintptr_t))0x0800613f)(objects[1]);
}

// 08005054: adds the action areas of a card card (number and list in +64).
void display_add_zones(Display *d, const uint32_t *map) {
    (void)d;
    ((void (*)(uintptr_t, uint32_t, uint32_t))0x0801ef9b)(*(const uintptr_t *)0x08028fbc, map[16],
                                                          map[17]);
}

// 08005064 and 08005088: Turn off or turn on a layer of decoration.
void display_hide_layer(Display *d, int layer) {
    unsigned control = d->control & ~(256u << layer);
    d->control = control;
    if (!d->suspended)
        REG16(0x04000000) = control;
}

void display_show_layer(Display *d, int layer) {
    unsigned control = d->control | 256u << layer;
    d->control = control;
    if (!d->suspended)
        REG16(0x04000000) = control;
}

// 080050B0: setting of a layer, added to the base of the type of card.
void display_set_layer(Display *d, int layer, int value) {
    d->layer_control[layer] = value;
    if (d->suspended)
        return;
    const uint16_t *base = (const uint16_t *)(0x08028fc4 + 8 * *(const int32_t *)(d->map + 60));
    REG16(0x04000008 + 2 * layer) = base[layer] + value;
}

// 080050D8: Place the camera in the card terminals; true if nothing has been fixed.
int display_move(Display *d, const Point *to) {
    Point p = *to;
    if (p.x < 0)
        p.x = 0;
    if (p.y < 0)
        p.y = 0;
    if (p.x >> 10 > d->max_x)
        p.x = d->max_x << 10;
    if (p.y >> 10 > d->max_y)
        p.y = d->max_y << 10;
    ((void (*)(Display *, const Point *))0x08004e69)(d, &p);
    return p.x == to->x && p.y == to->y;
}

// 0800513A: image shift from camera.
void display_shift(Display *d, const Point *by) {
    d->dx = by->x;
    d->dy = by->y;
    d->draw_x = (d->x + d->dx) >> 10;
    d->draw_y = (d->y + d->dy) >> 10;
}

// Position in 1/256 pixel, size in pixels: Are all affected boxes free?
static inline int box_clear(const uint32_t *grid, const Point *at, const uint8_t *size) {
    int x = at->x >> 8, y = at->y >> 8;
    Rect box = {x, y, x + size[0], y + size[1]};
    return ((int (*)(const Rect *, const uint32_t *))0x08004b5d)(&box, grid);
}

// 0800517C and 080051A6: the first and third grid.
int box_clear_first(const Display *d, const Point *at, const uint8_t *size) {
    return box_clear(d->grids[0], at, size);
}

int box_clear_third(const Display *d, const Point *at, const uint8_t *size) {
    return box_clear(d->grids[2], at, size);
}

// 080051D0: makes the squares covered by a rectangle in pixels free (bit up) or occupied.
__attribute__((optimize("O2"))) void fill_cells(const Rect *box, uint32_t *grid, int free) {
    int left = box->left < 0 ? 0 : box->left >> 3;
    int top = box->top < 0 ? 0 : box->top >> 3;
    int right = box->right >= 2048 ? 256 : (box->right + 7) >> 3;
    int bottom = box->bottom >= 2048 ? 256 : (box->bottom + 7) >> 3;
    if (left >= right)
        return;
    // By 32-box words rather than by box like the ROM.
    int word = left >> 5, words = ((right - 1) >> 5) - word;
    uint32_t first = ~0u << (left & 31), last = ~0u >> (-right & 31);
    if (!words)
        first &= last;
    for (int y = top; y < bottom; y++) {
        uint32_t *cell = grid + 8 * y + word, mask = first;
        for (int n = words;; mask = --n ? ~0u : last, cell++) {
            if (free)
                *cell |= mask;
            else
                *cell &= ~mask;
            if (!n)
                break;
        }
    }
}

// 08005250 : Puts the side display and gives it three new grids.
void display_save(Display *d) {
    Display *copy = ALLOCATE(sizeof(Display));
    if (copy)
        COPY(copy, d, sizeof(Display));
    SAVED = copy;
    for (int i = 0; i < 3; i++)
        d->grids[i] = ALLOCATE(8192);
}

// 0800528C: free these grids, copy back and reload the card.
void display_restore(Display *d) {
    for (int i = 0; i < 3; i++)
        CALL(Void1, FREE)(d->grids[i]);
    COPY(d, SAVED, sizeof(Display));
    CALL(Void1, FREE)(SAVED);
    SAVED = 0;
    ((void (*)(Display *, int))0x08004d0b)(d, 0);
}

// 08005318: tile layer; small card is decompressed in advance.
TileLayer *create_tile_layer(TileLayer *l, int index, const TileSpec *spec) {
    if (!l && !(l = ALLOCATE(sizeof(TileLayer))))
        return l;
    l->index = index;
    l->methods = 0x08023d18;
    l->spec = spec;
    for (int i = 0; i < 4; i++) {
        l->loaded[i] = 255;
        l->shown[i] = NO_TILES;
    }
    int count = spec->w * spec->h;
    if (count <= 4)
        for (int i = 0; i < count; i++)
            if (l->spec->blocks[i]) {
                l->loaded[i] = i;
                UNPACK_TO(l->spec->blocks[i], l->cache[i]);
            }
    return l;
}

// Box "i" of a table of words, the index added to the base as in the ROM.
static inline __attribute__((always_inline)) uintptr_t word_at(const void *base, int i) {
    uintptr_t at = 4 * i;
    LINE(at);
    at += (uintptr_t)base;
    LINE(at);
    return at;
}
#define SHOWN(l, i) ((TileLayer *)word_at(l, i))->shown[0]
#define BLOCK(l, i) ((const TileSpec *)word_at((l)->spec, i))->blocks[0]

// 08005386: selects the four blocks around a box and loads those missing.
void load_tile_blocks(TileLayer *l, const Point *cell) {
    uint32_t buffer[512];
    struct {
        int block[4];
    } wanted = *(const __typeof__(wanted) *)0x080297d4; // four times 255
    unsigned done = 0, used = 0;                        // one bit per block, one bit per memory box
    int y = 0;
    do {
        int row = cell->y + y;
        if (row < 0 || row >= l->spec->h) {
            done |= 3 << 2 * y;
            continue;
        }
        int x = 0;
        do {
            int i = 2 * y + x, column = cell->x + x, width;
            if (column < 0 || column >= (width = l->spec->w))
                done |= 1 << i;
            else
                wanted.block[i] = row * width + column;
        } while (++x < 2);
    } while (++y < 2);
    int i = 0;
    do {
        int block = wanted.block[i];
        if (block == 255)
            SHOWN(l, i) = NO_TILES;
        else if (!BLOCK(l, block)) {
            SHOWN(l, i) = NO_TILES;
            done |= 1 << i;
        } else {
            int k = 0;
            do
                if (l->loaded[k] == block) {
                    used |= 1 << k;
                    done |= 1 << i;
                    SHOWN(l, i) = l->cache[k];
                    break;
                }
            while (++k < 4);
        }
    } while (++i < 4);
    i = 0;
    do {
        if (done & 1 << i)
            continue;
        int k = 0;
        do {
            if (used & 1 << k)
                continue;
            used |= 1 << k;
            int block = wanted.block[i];
            l->loaded[k] = block;
            uint8_t *cache = l->cache[k];
            SHOWN(l, i) = cache;
            CALL(Void2, UNPACK)((void *)BLOCK(l, block), (uintptr_t)buffer);
            send_words(buffer, (uintptr_t)cache, 2048);
            break;
        } while (++k < 4);
    } while (++i < 4);
#ifdef TILE_LOAD_IN_PLACE
    // CCG 14.2 finishes early on ARM7TDMI. Keep the final cell update in sync with
    // the display interrupt when running at the original address.
    for (unsigned ticks = 8; ticks; --ticks)
        LINE(ticks);
#endif
    l->cell = *cell;
}

// Copy "rows" lines of double "count" boxes, 64 bytes per line d-screen. Offline:
// the loop keeps everything in records. It is twice as fast as the ROM, which also shifts
// the display: see ENGINE_SLOW.
static inline __attribute__((always_inline)) void send_rows(uint32_t source, uint32_t target,
                                                            unsigned count, int rows, int step) {
    for (; rows > 0; rows--, source += step, target += 64)
        copy_dma(source, target, count, HALVES);
}

static __attribute__((noinline, optimize("O2"))) void
send_affine_rows(uint32_t source, uint32_t target, unsigned count, int rows) {
    send_rows(source, target, count, rows, 32);
}

// Departure of a copy: "cratch" is carried in turn the arrival, number and mode (HALVES, taken
// from the registry address as in the ROM).
#define SEND_ROW(dma, from, to, cells, scratch)                                                    \
    do {                                                                                           \
        ((Dma *)dma)->source = from;                                                               \
        STEP(scratch, to);                                                                         \
        ((Dma *)dma)->target = scratch;                                                            \
        STEP(scratch, cells);                                                                      \
        ((Dma *)dma)->count = scratch;                                                             \
        scratch = dma >> 11;                                                                       \
        __asm__ volatile("" : "+r"(scratch) : : "memory");                                         \
        ((Dma *)dma)->control = scratch;                                                           \
    } while (0)

// 080054FC: Recomposes the 32 × 32-box screen, which loops from the four blocks.
void copy_tile_layer(const TileLayer *layer, const Point *at) {
    register const TileLayer *l __asm__("r0") = layer;
    register int row __asm__("r1");
    register int y __asm__("r2");
    register uint32_t target __asm__("r3");
    register uint32_t x __asm__("r4");
    uint32_t left; // 2 × x, then arrive
    uint32_t from, work;
    register uint32_t wide __asm__("ip"), kept __asm__("lr");
    volatile uint32_t to;
    LINE(l);
    STEP(x, (uint32_t)at->x << 24 >> 27);
    STEP(y, (uint32_t)at->y << 24 >> 27);
    STEP(target, SCREEN);
    STEP(target, 2048 * l->index + target);
    STEP(wide, 32 - x);
    STEP(row, y);
    if (row < 32) {
        STEP(kept, (uint16_t)wide);
        STEP(left, 2 * x);
        do {
            STEP(from, 64 * row);
            STEP(work, from + target);
            STEP(work, work + left);
            to = work;
            STEP(work, (uintptr_t)l->shown[0]);
            STEP(from, work + from);
            STEP(work, (uintptr_t)&DMA);
            STEP(from, from + left);
            SEND_ROW(work, from, to, kept, from);
            STEP(row, row + 1);
        } while (row < 32);
    }
    if (x) {
        STEP(row, y);
        if (row < 32) {
            STEP(kept, (uint16_t)x);
            do {
                STEP(from, 64 * row);
                STEP(work, (uintptr_t)l->shown[1]);
                STEP(left, from + target);
                STEP(from, work + from);
                STEP(work, (uintptr_t)&DMA);
                SEND_ROW(work, from, left, kept, left);
                STEP(row, row + 1);
            } while (row < 32);
        }
    }
    STEP(row, 0);
    if (y > 0) {
        STEP(wide, (uint16_t)wide);
        STEP(left, 2 * x);
        do {
            STEP(from, 64 * row);
            STEP(work, from + target);
            STEP(kept, work);
            STEP(work, (uintptr_t)l->shown[2]);
            STEP(kept, kept + left);
            STEP(from, work + from);
            STEP(work, (uintptr_t)&DMA);
            STEP(from, from + left);
            SEND_ROW(work, from, kept, wide, from);
            STEP(row, row + 1);
        } while (row < y);
    }
    if (x) {
        STEP(row, 0);
        if (y > 0) {
            STEP(x, (uint16_t)x);
            do {
                STEP(from, 64 * row);
                STEP(work, (uintptr_t)l->shown[3]);
                STEP(left, from + target);
                STEP(work, work + from);
                STEP(from, (uintptr_t)&DMA);
                ((Dma *)from)->source = work;
                ((Dma *)from)->target = left;
                ((Dma *)from)->count = x;
                left = from >> 11;
                __asm__ volatile("" : "+r"(left) : : "memory");
                ((Dma *)from)->control = left;
                STEP(row, row + 1);
            } while (row < y);
        }
    }
}

// The duration of "mols" depends on the multiple register: "value", because
// the other serves after.
static inline __attribute__((always_inline)) int times(int value, int by) {
    KEEP(value);
    value *= by;
    KEEP(value);
    __asm__("" : : "r"(by));
    return value;
}

// Position of a layer on an axis, added in the order of the ROM.
static inline __attribute__((always_inline)) int place(int scale, int camera, const int32_t *start,
                                                       const int32_t *shift) {
    int at = times(scale, camera);
    at += *start;
    KEEP(at);
    at += *shift;
    KEEP(at);
    return at;
}

static inline __attribute__((always_inline)) void set_scroll(int index, const volatile int *from_x,
                                                             const volatile int *from_y) {
    uint16_t *scroll = (uint16_t *)(0x04000000 + 4 * index);
    KEEP(scroll);
    scroll += 8;
    KEEP(scroll);
    int x = *from_x >> 10;
    KEEP(x);
    scroll[0] = x;
    int y = *from_y >> 10;
    KEEP(y);
    scroll[1] = y;
}

// The tile card covers the screen with 8 pixels left margin and 48 at the top. "volatile": as in
// the ROM, each position passes through the stack.
static inline __attribute__((always_inline)) void draw_tile_layer(TileLayer *l, const Display *d,
                                                                  int always) {
    volatile Point found, cell, at; // "found": unnecessary copy of the ROM
    (void)found;
    volatile int x, y;
    x = place(l->spec->scale_x, d->left, &l->spec->x, &d->dx);
    RELOAD;
    y = place(l->spec->scale_y, d->top, &l->spec->y, &d->dy);
    at.x = (x >> 10) - 8;
    at.y = (y >> 10) - 48;
    int column = at.x >> 8, row = at.y;
    found.x = column;
    row >>= 8;
    found.y = row;
    cell.y = row;
    int now = column;
    KEEP(now);
    cell.x = column;
    if (always || now != l->cell.x || cell.y != l->cell.y)
        load_tile_blocks(l, (const Point *)&cell);
    copy_tile_layer(l, (const Point *)&at);
    set_scroll(l->index, &x, &y);
}

// 080055FC (method +4) and 08005672 (method +8 each).
void start_tile_layer(TileLayer *l, const Display *d) { draw_tile_layer(l, d, 1); }
__attribute__((optimize("no-gcse"))) void tick_tile_layer(TileLayer *l, const Display *d) {
    draw_tile_layer(l, d, 0);
}

// 080056F8: manufacturer named by card cards.
TileLayer *make_tile_layer(int index, const TileSpec *spec) {
    return create_tile_layer(0, index, spec);
}

// 08005708: End of line interruption, prepares the inclination of the next line.
void load_affine_line(void) {
    int line = *(volatile uint8_t *)0x04000006 + 1;
    *(Line *)0x04000020 = ((const Line *)DISPLAY->grids[0])[line];
}

// 08005726: inclined layer; installs the above interruption.
AffineLayer *create_affine_layer(AffineLayer *l, const AffineSpec *spec) {
    if (!l && !(l = ALLOCATE(sizeof(AffineLayer))))
        return l;
    l->methods = 0x08024308;
    l->spec = spec;
    for (int i = 0; i < 9; i++) {
        l->loaded[i] = 255;
        l->shown[i] = NO_CELLS;
    }
    int count = l->spec->w * l->spec->h;
    if (count <= 9)
        for (int i = 0; i < count; i++)
            if (l->spec->blocks[i]) {
                l->loaded[i] = i;
                UNPACK_TO(l->spec->blocks[i], l->cache[i]);
            }
    IRQ_HANDLERS[1] = 0x08005709;
    REG16(0x04000200) |= 2;
    REG16(0x04000022) = 0;
    REG16(0x04000026) = 0;
    return l;
}

// 080057B0: stops the interruption; releases the object if requested.
void destroy_affine_layer(AffineLayer *l, int release) {
    REG16(0x04000200) &= ~2;
    l->methods = 0x080264c8;
    if (release)
        CALL(Void1, FREE)(l);
}

// 080057CE: Recomposes the 64 × 64-box screen with the nine blocks. The central block occupies
// a quarter of the screen according to the parity of its position; its neighbours go
// in opposite quarters.
void copy_affine_layer(const AffineLayer *l, const Display *d) {
    int base_x = d->x >> 10 & ~255, base_y = d->y >> 10 & ~255;
    int left = (d->left - base_x) >> 4, top = (d->top - base_y) >> 3; // pairs of boxes, lines
    int right = (d->right - base_x + 15) >> 4, bottom = (d->bottom - base_y + 7) >> 3;
    uint32_t across = base_x >> 3 & 32, down = base_y << 3 & 2048;
    int first = left > 0 ? left : 0, last = right < 16 ? right : 16;
    int from = top > 0 ? top : 0, to = bottom < 32 ? bottom : 32;
    int edge = left & 15;
    const uint8_t *const *shown = l->shown;

    for (int band = 0; band < 3; band++, shown += 3) {
        uint32_t target = AFFINE_SCREEN + (band == 1 ? down : down ^ 2048);
        int start = from, end = to;
        if (band == 0) {
            if (top >= 0)
                continue;
            start = top & 31;
            end = 32;
        } else if (band == 2) {
            if (bottom <= 32)
                break;
            start = 0;
            end = bottom & 31;
        }
        int rows = end - start;
        target += 64 * start;
        uint32_t from[3];
        for (int i = 0; i < 3; i++)
            from[i] = (uintptr_t)shown[i] + 32 * start;
        if (left < 0)
            send_affine_rows(from[0] + 2 * edge, target + (across ^ 32) + 2 * edge, 16 - edge,
                             rows);
        send_affine_rows(from[1] + 2 * first, target + across + 2 * first, last - first, rows);
        if (right > 16)
            send_affine_rows(from[2], target + (across ^ 32), right - 16, rows);
    }
}

// 08005B60: Chooses the nine blocks around a box, the world repeating itself, and
// charges those who are missing.
void load_affine_blocks(AffineLayer *l, const Point *cell) {
    uint32_t buffer[256];
    int wanted[9], *next = wanted;
    unsigned done = 0, used = 0;
    for (int dy = -1; dy <= 1; dy++) {
        int y = cell->y + dy, h = l->spec->h;
        if (y < 0)
            y += h;
        else if (y >= h)
            y -= h;
        for (int dx = -1; dx <= 1; dx++) {
            int x = cell->x + dx, w = l->spec->w;
            if (x < 0)
                x += w;
            else if (x >= w)
                x -= w;
            *next++ = y * w + x;
        }
    }
    for (int i = 0; i < 9; i++) {
        if (!l->spec->blocks[wanted[i]]) {
            l->shown[i] = NO_CELLS;
            done |= 1 << i;
            continue;
        }
        for (int k = 0; k < 9; k++)
            if (l->loaded[k] == wanted[i]) {
                used |= 1 << k;
                done |= 1 << i;
                l->shown[i] = l->cache[k];
                break;
            }
    }
    for (int i = 0; i < 9; i++) {
        if (done & 1 << i)
            continue;
        for (int k = 0; k < 9; k++) {
            if (used & 1 << k)
                continue;
            used |= 1 << k;
            l->loaded[k] = wanted[i];
            l->shown[i] = l->cache[k];
            UNPACK_TO(l->spec->blocks[wanted[i]], buffer);
            copy_dma((uintptr_t)buffer, (uintptr_t)l->cache[k], 256, WORDS);
            break;
        }
    }
    l->cell = *cell;
}

// 08005CA0: calculates the inclination records of lines 56 to 159 in the first grid.
void compute_affine_lines(AffineLayer *l, const Display *d) {
    (void)l;
    int back_x = d->x & 0x7ffff, back_y = d->y & 0x7ffff; // a screen of 512 pixels
    Matrix turn, world, m;
    ((void (*)(Matrix *, const int32_t *))0x08021a99)(&turn, &d->angle);
    Matrix move = {1024, 0, 0, 1024, -back_x, -back_y};
    ((void (*)(Matrix *, const Matrix *, const Matrix *))0x08021b1f)(&world, &move, &turn);
    world.x += 120 << 10;
    world.y += 140 << 10;
    ((void (*)(Matrix *, const Matrix *))0x08021d25)(&m, &world);
    int x = m.a * 120 + m.c * 140 + m.x, y = m.b * 120 + m.d * 140 + m.y;
    int far_x = m.c * 248 + x * 3, far_y = m.d * 248 + y * 3;
    int near_x = x - m.c * 200, near_y = y - m.d * 200;
    const int32_t *scale = (const int32_t *)0x08029bec, *depth = (const int32_t *)0x08029e6c;
    Line *line = (Line *)DISPLAY->grids[0] + 56;
    for (int n = 56; n < 160; n++, line++) {
        int s = *scale++, p = *depth++;
        int a = m.a * s >> 14, c = m.b * s >> 14;
        line->ab = a;
        line->cd = c;
        line->x = (((far_x * p >> 10) + near_x) * s >> 14) - a * 120;
        line->y = (((far_y * p >> 10) + near_y) * s >> 14) - c * 120;
    }
}

static inline void draw_affine_layer(AffineLayer *l, const Display *d, int always) {
    Point cell = {d->x >> 18, d->y >> 18};
    if (always || cell.x != l->cell.x || cell.y != l->cell.y)
        load_affine_blocks(l, &cell);
    copy_affine_layer(l, d);
    compute_affine_lines(l, d);
}

// 08005E14 (method +4) and then 08005E44 (method +8 each).
void start_affine_layer(AffineLayer *l, const Display *d) { draw_affine_layer(l, d, 1); }
void tick_affine_layer(AffineLayer *l, const Display *d) { draw_affine_layer(l, d, 0); }

// 08005E84: manufacturer named by the plugs; the layer number is not used.
AffineLayer *make_affine_layer(int index, const AffineSpec *spec) {
    (void)index;
    return create_affine_layer(0, spec);
}

// 08005E90, and 08005F48 for card cards.
StillLayer *create_still_layer(StillLayer *l, int index, const StillSpec *spec) {
    if (!l && !(l = ALLOCATE(sizeof(StillLayer))))
        return l;
    l->index = index;
    l->methods = 0x080240d0;
    l->spec = spec;
    return l;
}

StillLayer *make_still_layer(int index, const StillSpec *spec) {
    return create_still_layer(0, index, spec);
}

// 08005EAE (method +4): Send the block to the screen, then place the layer.
void start_still_layer(StillLayer *l, const Display *d) {
    uint32_t buffer[512];
    UNPACK_TO(l->spec->block, buffer);
    copy_dma((uintptr_t)buffer, SCREEN + 2048 * l->index, 512, WORDS);
    CALL(Void2, method(l, 8))(l, (uintptr_t)d);
}

// 08005EF2 (method +8): scrolling with the camera and over time.
void scroll_still_layer(const StillLayer *l, const Display *d) {
    volatile int x, y;
    x = place(l->spec->scale, d->left, &l->spec->x, &d->dx) + times(l->spec->speed_x, d->frames);
    RELOAD;
    y = place(l->spec->scale, d->top, &l->spec->y, &d->dy) + times(l->spec->speed_y, d->frames);
    set_scroll(l->index, &x, &y);
}

// 08005F74: base of the action zones.
Zone *create_zone(Zone *z, const ZoneSpec *spec) {
    z->methods = 0x08026494;
    z->box[0] = spec->box[0];
    z->box[1] = spec->box[1];
    z->source = spec->source();
    return z;
}

// 08005F90: animated tiles, first image.
void init_tile_animation(TileAnimation *a, const TileImages *images, int delay) {
    a->image = 0;
    a->delay = delay;
    a->images = images;
}

// 08005F9A: uncompress the current image and send it, 64 bytes per tile.
void draw_tile_animation(const TileAnimation *a) {
    uint32_t buffer[1024], *pixels = buffer;
    KEEP(pixels);
    ((void (*)(void *, const void *))0x08023b59)(pixels, a->images->images[a->image] + 4);
    unsigned bytes = 64 * a->images->tiles;
    KEEP(bytes);
    send_words(pixels, 0x06000000 + 64 * a->images->first, bytes);
}
