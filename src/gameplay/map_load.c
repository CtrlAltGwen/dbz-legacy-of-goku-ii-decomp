// ALFP 0 — entry into a map, decor layers and flight camera.
#include "map_display.h"

typedef uint32_t Word;
typedef Word (*Fn1)(Word);
typedef Word (*Fn2)(Word, Word);
typedef Word (*Fn3)(Word, Word, Word);
typedef Word (*Fn4)(Word, Word, Word, Word);
#define W(a) (*(Word *)(a))
#define H(a) (*(uint16_t *)(a))
#define B(a) (*(uint8_t *)(a))
#define IO16(a) (*(volatile uint16_t *)(a))
#define IO8(a) (*(volatile uint8_t *)(a))
#define DISPLAY ((Display *)0x03000f30)
#define LAYERS 0x03000f1c
#define PALETTES 0x03000fb8
#define MUSIC 0x030026c8
#define MODE W(0x03001214)
#define UNPACK_GRID CALL(void (*)(Word, Word), UNPACK)

int turn_toward_player(Word *action, Actor *a) {
    if (FOCUS) {
        int dx = FOCUS->x256 - a->x256;
        int dy = FOCUS->y256 - a->y256;
        if ((dx < 0 ? -dx : dx) < (dy < 0 ? -dy : dy))
            a->direction = dy > 0 ? 0 : 1;
        else
            a->direction = dx > 0 ? 3 : 2;
    }
    return --action[1] >> 31;
}

static void clear_words(Word dest, int count) {
    *(volatile Word *)0x03003914 = 0;
    DMA3[0] = 0x03003914;
    DMA3[1] = dest;
    IO16(0x040000dc) = count;
    IO16(0x040000de) = 0x8500;
}

Word init_scroll_layer(Word layer, int index, const Word *spec) {
    if (!layer)
        layer = CALL(Fn1, ALLOC)(4104);
    if (!layer)
        return 0;
    B(layer + 4) = index;
    W(layer) = 0x08023eb0;
    for (int i = 0; i < 2; ++i) {
        Word dest = layer + 8 + i * 2048;
        if (spec[i + 1])
            UNPACK_GRID(spec[i + 1], dest);
        else
            clear_words(dest, 512);
    }
    return layer;
}

Word new_scroll_layer(int index, const Word *spec) { return init_scroll_layer(0, index, spec); }

Word *init_layer_list(Word *layers) {
    if (!layers)
        layers = CALL(Word * (*)(int), ALLOC)(16);
    if (layers)
        for (int i = 0; i < 4; ++i)
            layers[i] = 0;
    return layers;
}

// The pixel rectangle includes three points in front of the player and two points in the back.
void flight_view(Display *d) {
    int32_t rotation[6], result[6];
    CALL(void (*)(int32_t *, int32_t *), 0x08021a99)(rotation, &d->angle);
    CALL(void (*)(int32_t *), 0x08021a59)(d->matrix);
    d->matrix[4] -= d->x;
    d->matrix[5] -= d->y;
    CALL(void (*)(int32_t *, int32_t *, int32_t *), 0x08021b1f)(result, d->matrix, rotation);
    for (int i = 0; i < 6; ++i)
        d->matrix[i] = result[i];

    int x = d->x >> 10, y = d->y >> 10;
    d->left = d->right = x;
    d->top = d->bottom = y;
    const int *sine = (const int *)0x087d6974;
    static const int8_t offsets[] = {-20, 20, 0, -82, 82};
    for (int i = 0; i < 5; ++i) {
        int a = (d->angle >> 10) + offsets[i], shift = i < 3 ? 8 : 10;
        int px = x + (sine[a & 255] >> shift);
        int py = y - (sine[(a + 64) & 255] >> shift);
        if (px < d->left)
            d->left = px;
        if (px > d->right)
            d->right = px;
        if (py < d->top)
            d->top = py;
        if (py > d->bottom)
            d->bottom = py;
    }
    ++d->right;
    ++d->bottom;
}

static void add(Word actor) { CALL(void (*)(void *, Word), 0x0801e0c9)(EVENTS, actor); }

void load_map_parts(Display *d, Word spec) {
    (void)d;
    CALL(Void1, 0x0801e435)(EVENTS);
    if (!W(spec + 36))
        return;
    int flight = W(spec + 60) != 0;
    Word first = CALL(Fn2, flight ? 0x0801caff : 0x0801d3f7)(0, spec);
    add(first);
    for (int i = 1; i < (int)W(spec + 36); ++i)
        add(CALL(Fn4, flight ? 0x0801ca75 : 0x0801d34b)(0, W(spec + 40) + 24 * i, first, i));
}

void show_map_layers(Display *d, int clear) {
    if (clear) {
        clear_words(0x05000000, 128);
        clear_words(0x05000200, 128);
    }
    Word spec = (Word)d->map;
    CALL(Fn2, 0x08006013)(PALETTES, spec);
    CALL(Fn2, 0x08004add)(LAYERS, spec);
    CALL(Fn2, 0x08006045)(PALETTES, spec);
    CALL(Fn2, 0x08004b0f)(LAYERS, (Word)d);
    const uint16_t *base = (const uint16_t *)(0x08028fc4 + 8 * W(spec + 60));
    for (int i = 0; i < 4; ++i)
        IO16(0x04000008 + i * 2) = base[i] + d->layer_control[i];
    IO16(0x04000050) = d->blend;
    IO8(0x04000052) = d->alpha_a;
    IO8(0x04000053) = d->alpha_b;
    IO16(0x04000000) = d->control;
}

void init_map_display(Display *d, Word spec, const Point *p, int clear) {
    d->angle = d->frames = 0;
    d->map = (const uint8_t *)spec;
    d->dx = d->dy = 0;
    d->suspended = 1;
    for (int i = 0; i < 3; ++i)
        if (!d->grids[i])
            d->grids[i] = CALL(Word * (*)(int), ALLOC)(8192);
    UNPACK_GRID(W(spec + 52), (Word)d->grids[0]);
    UNPACK_GRID(W(spec + 56), (Word)d->grids[1]);
    CALL(Fn4, 0x0801f8c3)((Word)DMA3, (Word)d->grids[2], (Word)d->grids[0], 8192);
    d->max_x = H(spec + 8) - 1;
    d->max_y = H(spec + 10) - 1;
    d->width = H(spec + 8) + 239;
    d->height = H(spec + 10) + 159;
    load_map_parts(d, spec);
    if (W(spec + 60)) {
        Point center = {(p->x + 112) * 1024, (p->y + 76) * 1024};
        CALL(void (*)(Display *, Point *), 0x08004eef)(d, &center);
        flight_view(d);
        d->control = 0x1741;
    } else {
        CALL(int (*)(Display *, const Point *), 0x08004ea1)(d, p);
        d->last_left = d->left;
        d->last_top = d->top;
        d->control = 0x1f40;
    }
    for (int i = 0; i < 4; ++i)
        d->layer_control[i] = B(spec + 4 + i);
    d->blend = H(spec);
    d->alpha_a = B(spec + 2);
    d->alpha_b = B(spec + 3);
    show_map_layers(d, clear);
    d->suspended = 0;
}

typedef struct {
    uint8_t area, room, variant, pad;
    Word record;
    uint16_t title, unused;
    int has_flag;
} MapState;

// 0800441C tests two patterns, then restores the bytes even in case of failure.
static void probe_memory(void) {
    volatile uint8_t *port = (volatile uint8_t *)0x0e000000;
    uint8_t a = port[0], b = port[1];
    int i;
    for (i = 0; i < 2; ++i) {
        uint8_t x = (62 * i) ^ 0x9c, y = 37 - 29 * i;
        port[0] = x;
        port[1] = y;
        if (port[0] != x || port[1] != y)
            break;
    }
    if (i == 2)
        B(0x0300103c) = 1;
    port[0] = a;
    port[1] = b;
}

static void transition(MapState *m, Word leave) {
    Word eval[22];
    for (int i = 0; i < 2; ++i) {
        Word code = i ? W(m->record + 48) : leave;
        if (code) {
            eval[0] = eval[17] = 0;
            CALL(Fn3, 0x08008309)((Word)eval, code, 0);
        }
    }
}

static void spawn_objects(MapState *m) {
    for (int i = 0; i < B(m->record + 4); ++i) {
        Word obj = W(W(m->record + 20) + i * 4);
        if (CALL(Fn1, 0x08008eab)(W(obj + 4)))
            add(CALL(Fn2, 0x080221db)(obj, W(obj)));
    }
}

static Word select_map(MapState *m, int area, int room, int variant, int play) {
    Word leave = m->record ? W(m->record + 52) : 0;
    m->area = area;
    m->room = room;
    m->record = CALL(Fn2, 0x080042f9)(m->area, m->room);
    if (play)
        m->has_flag = B(m->record + 8) != 0;
    m->variant = CALL(Fn2, 0x0800429d)(m->record, variant);
    return leave;
}

void load_play_map(MapState *m, int area, int room, const Point *p, int variant, int clear) {
    probe_memory();
    Word leave = select_map(m, area, room, variant, 1);
    CALL(Fn3, 0x080090a3)(0x030010ac, m->area, m->room);
    Word spec = CALL(Fn2, 0x080042c9)(m->record, m->variant);
    init_map_display(DISPLAY, spec, p, clear);
    for (int i = 0; i < B(m->record + 7); ++i)
        add(CALL(Fn2, 0x0801b249)(0, W(m->record + 32) + 8 * i));
    for (int i = 0; i < B(m->record + 5); ++i) {
        Word obj = W(W(m->record + 24) + 4 * i);
        if (CALL(Fn1, 0x08008eab)(W(obj)))
            CALL(Fn1, 0x0801b989)(obj);
    }
    for (int i = 0; i < B(m->record + 6); ++i) {
        Word obj = W(W(m->record + 28) + 4 * i);
        if (CALL(Fn1, 0x08008eab)(W(obj)))
            add(CALL(Fn2, 0x08016575)(0, obj));
    }
    CALL(Fn2, 0x08004385)((Word)m, 1);
    Word song = CALL(Fn1, 0x080042d5)(m->record);
    if (song == 255)
        B(MUSIC + 5) = 0;
    else {
        Word track = 0x084047ac + 20 * song;
        if (B(MUSIC + 5) != 1 || W(MUSIC + 12) != track)
            CALL(Fn2, 0x08020efd)(MUSIC, track);
    }
    spawn_objects(m);
    transition(m, leave);
}

Word enter_play_map(MapState *m, int area, int room, const Point16 *p, int variant, int clear) {
    Point origin = {p->x - 112, p->y - 76};
    load_play_map(m, area, room, &origin, variant, clear);
    const Party *party = (const Party *)0x030010ac;
    unsigned form = party->roster[party->active].unknown8;
    Word model = CALL(Fn1, 0x080061bd)(MEMBERS[20 * form + 1]);
    Word player;
    if (W(DISPLAY->map + 60)) {
        player = CALL(Fn3, 0x08015631)(0, model, (Word)p);
        MODE = 0x0300109c;
        add(player);
        add(CALL(Fn1, 0x0801c72d)(0));
    } else {
        player = CALL(Fn3, 0x080157b9)(0, model, (Word)p);
        W(0x0300106c) = player;
        MODE = 0x03001068;
        add(player);
        if (party->unknown[0] & 2)
            add(CALL(Fn1, 0x0801d539)(0));
    }
    Word title = CALL(Fn1, 0x08004333)(m->record);
    if (m->title != title) {
        m->title = title;
        if (title != 0xdd)
            add(CALL(Fn2, 0x0801d9f5)(0, title));
    }
    return player;
}

void load_scene_map(MapState *m, int area, int room, int variant, const Point *p, int objects) {
    Word leave = select_map(m, area, room, variant, 0);
    Word spec = CALL(Fn2, 0x080042c9)(m->record, m->variant);
    init_map_display(DISPLAY, spec, p, 1);
    transition(m, leave);
    if (objects)
        spawn_objects(m);
    MODE = 0x0300109c;
}
