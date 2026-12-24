// ALFP 0. Map, graphic layers and camera.
#include <stdint.h>
typedef uint32_t Word;
typedef Word (*Fn1)(Word);
typedef Word (*Fn2)(Word, Word);
typedef Word (*Fn3)(Word, Word, Word);
#define W(a) (*(Word *)(a))
#define B(a) (*(uint8_t *)(a))
#define H(a) (*(uint16_t *)(a))
#define MANAGER W(0x08028f9c)
#define DISPLAY W(0x08028fa4)
#define ZONES W(0x08028fa8)

static Word method(Word object, unsigned offset) {
    Word table = W(object);
    return table + W(table + offset);
}

static Word construct(Word descriptor) { return ((Fn2)0x080221db)(descriptor, W(descriptor)); }

typedef struct {
    Word current;
    int8_t index;
    const Word *list;
} Sequence;

Sequence *map_sequence(Sequence *s, const Word *list) {
    if (!s)
        s = ((Sequence * (*)(Word))0x0801f53d)(sizeof(*s));
    if (s) {
        s->index = -1;
        s->current = 0;
        s->list = list;
    }
    return s;
}

void map_advance(Sequence *s, Word arg) {
    for (;;) {
        if (s->current) {
            if (!((Fn3)0x080221dd)(s->current, arg, method(s->current, 8)))
                return;
            ((Fn2)0x080221db)(s->current, method(s->current, 4));
        }
        ++s->index;
        if (s->index >= (int)s->list[0])
            s->index = 0;
        Word item = s->list[1 + s->index];
        s->current = ((Fn3)0x080221dd)(item, arg, W(item));
    }
}

static int evaluate_map(Word code) {
    int stack[22];
    stack[0] = stack[17] = 0;
    ((void (*)(int *, Word, Word))0x08008309)(stack, code, 0);
    return stack[1];
}

int map_variant(Word entry, int requested) {
    if (requested)
        return requested;
    Word code = W(entry + 40);
    return code ? evaluate_map(code) : 1;
}

Word map_layer_data(Word entry, int variant) { return W(W(entry + 44) + 4u * (variant - 1)); }

int map_value(Word entry) {
    Word value = W(entry + 36);
    return value >> 16 ? evaluate_map(value) : (int)value;
}

Word map_lookup(int a, int b) {
    int n = ((int (*)(void))0x0801f359)();
    Word entry = 0x0804eb80;
    for (int i = 0; i < n; ++i, entry += 56)
        if (B(entry) == a && B(entry + 1) == b)
            return entry;
    ((void (*)(Word, Word, int, int))0x0801fd29)(0x08004370, 0x08004358, 57, 0);
    return 0;
}

int map_field12(Word record) {
    Word value = W(record + 12);
    return value >> 16 ? evaluate_map(value) : (int)value;
}

void map_load_zones(Word map, int clear) {
    if (clear)
        ((Fn1)0x0801ef61)(ZONES);
    else
        ((Fn1)0x0801f151)(ZONES);
    ((Fn2)0x08005055)(DISPLAY, map_layer_data(W(map + 4), B(map + 2)));
    for (unsigned i = 0; i < B(W(map + 4) + 3); ++i) {
        Word pair = W(W(map + 4) + 16) + 8 * i;
        if (((Fn1)0x08008eab)(W(pair))) {
            Word zones = ZONES;
            Word object = construct(W(pair + 4));
            Word count = W(zones);
            W(zones) = count + 1;
            W(zones + 4 + 4 * count) = object;
        }
    }
}

void map_refresh(Word map) {
    for (unsigned i = 0; i < B(W(map + 4) + 5); ++i) {
        Word item = W(W(W(map + 4) + 24) + 4 * i);
        if (((Fn1)0x08008eab)(W(item)))
            ((Fn1)0x0801b989)(item);
    }
}

static void add(Word actor) { ((Fn2)0x0801e0c9)(MANAGER, actor); }

void map_spawn_item(Word map, int i, Word point) {
    Word entry = W(map + 4);
    if (i < B(entry + 6))
        add(((Fn3)0x08016529)(0, W(W(entry + 28) + 4 * i), point));
}

void map_spawn_actor(Word map, int i) {
    Word entry = W(map + 4);
    if (i < B(entry + 4))
        add(construct(W(W(entry + 20) + 4 * i)));
}

void map_place_actor(Word map, int i, const Word *xy, Word direction) {
    Word entry = W(map + 4);
    if (i >= B(entry + 4))
        return;
    Word actor = construct(W(W(entry + 20) + 4 * i));
    ((Fn2)0x080221db)(actor, method(actor, 48));
    W(actor + 344) = xy[0] << 8;
    W(actor + 348) = xy[1] << 8;
    ((Fn2)0x080221db)(actor, method(actor, 52));
    B(actor + 16) = direction;
    add(actor);
}

typedef struct {
    Word state[4];
} MapState;
#define SAVED (*(MapState *)0x03000efc)

void map_save(MapState *map) {
    SAVED = *map;
    ((Fn1)0x08005251)(DISPLAY);
    ((Fn1)0x0801e75b)(MANAGER);
}

void map_restore(MapState *map) {
    Word code = map->state[1] ? W(map->state[1] + 52) : 0;
    *map = SAVED;
    if (code)
        evaluate_map(code);
    ((Fn1)0x0800528d)(DISPLAY);
    ((Fn1)0x0801e7b5)(MANAGER);
}

// Two screens of 32 × 32 tiles. Transfer visible columns in pairs.
static void copy_columns(Word src, Word dst, unsigned words) {
    for (unsigned row = 0; row < 32; ++row) {
        *(volatile Word *)0x040000d4 = src + row * 64;
        *(volatile Word *)0x040000d8 = dst + row * 64;
        *(volatile uint16_t *)0x040000dc = words;
        *(volatile uint16_t *)0x040000de = 0x8400;
    }
}

void map_columns(Word layer, Word scroll) {
    unsigned page = (scroll >> 8) & 1;
    unsigned split = (scroll >> 3) & 30;
    Word dest = 0x0600e000 + 2048 * B(layer + 4);
    copy_columns(layer + 8 + page * 2048 + split * 2, dest + split * 2, (32 - split) / 2);
    if (split)
        copy_columns(layer + 8 + (page ^ 1) * 2048, dest, split / 2);
}

void map_scroll(Word layer, const Word *position) {
    int x = (int)(position[0] << 3) >> 10;
    Word reg = 0x04000010 + 4 * B(layer + 4);
    *(volatile uint16_t *)reg = x;
    *(volatile uint16_t *)(reg + 2) = 0;
    map_columns(layer, x);
}

Word map_layer_call(Word layer, Word arg) {
    return ((Fn3)0x080221dd)(layer, arg, method(layer, 4));
}

void map_create_layers(Word *layers, Word data) {
    for (unsigned i = 0; i < 4; ++i) {
        Word old = layers[i];
        if (old)
            ((Fn3)0x080221dd)(old, 1, method(old, 0));
        Word spec = W(data + 20 + 4 * i);
        layers[i] = ((Fn3)0x080221dd)(i, spec, W(spec));
    }
}

void map_update_layers(Word *layers, Word arg) {
    for (unsigned i = 0; i < 4; ++i)
        map_layer_call(layers[i], arg);
}

void map_finish_layers(Word *layers, Word camera) {
    for (unsigned i = 0; i < 4; ++i)
        ((Fn3)0x080221dd)(layers[i], camera, method(layers[i], 8));
    W(camera + 44) = W(camera + 12);
    W(camera + 48) = W(camera + 16);
    ++W(camera + 52);
}

typedef struct {
    Word unused;
    int x, y, left, top, right, bottom, draw_x, draw_y, dx, dy;
    Word other[10];
    int width, height;
    uint16_t max_x, max_y;
} Camera;
_Static_assert(sizeof(Camera) == 96, "ALFP camera");

void map_camera(Camera *c, const int *p) {
    c->x = p[0];
    c->y = p[1];
    c->left = p[0] >> 10;
    c->top = p[1] >> 10;
    c->right = c->left + 240;
    c->bottom = c->top + 160;
    c->draw_x = (c->x + c->dx) >> 10;
    c->draw_y = (c->y + c->dy) >> 10;
}

int map_clamp(Camera *c, const int *p) {
    int x = p[0] < 0 ? 0 : p[0] > c->max_x ? c->max_x : p[0];
    int y = p[1] < 0 ? 0 : p[1] > c->max_y ? c->max_y : p[1];
    int point[] = {x * 1024, y * 1024};
    map_camera(c, point);
    return x == p[0] && y == p[1];
}

static int wrap(int x, int length) {
    if (x < 0)
        return x + length * 1024;
    return (x >> 10) >= length ? x - length * 1024 : x;
}

void map_wrap(Camera *c, const int *p) {
    c->x = wrap(p[0], c->width);
    c->y = wrap(p[1], c->height);
}
