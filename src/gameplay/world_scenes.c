// ALFP 0 — test screen, world scenes and pallet melts.
#include "actor_types.h"

#pragma GCC optimize("no-ipa-ra")
typedef uintptr_t Word;
typedef uint8_t Byte;
#define ACTIVE ((Party *)0x030010ac)
#define MUSIC 0x030026c8u
#define PRESSED (*(volatile uint16_t *)0x030022b0)
#define HELD (*(volatile uint16_t *)0x030022ae)
#define MAPS ((const Byte(*)[56])0x0804eb80)
#define REG16(a) (*(volatile uint16_t *)(a))
#define REG8(a) (*(volatile Byte *)(a))
#define RUN CALL(int (*)(void *), 0x0801f7a5)
#define CHANGE CALL(Void1, 0x0801f77f)
#define ADD(a) CALL(void (*)(void *, Word), 0x0801e0c9)(EVENTS, a)
#define PRINT CALL(void (*)(void *, Word, ...), 0x0801fb89)
#define COPY_CANVAS CALL(void (*)(void *, Word), 0x08023b65)

static void *allocate(unsigned bytes) { return CALL(void *(*)(unsigned), ALLOC)(bytes); }

static void play(int index) {
    CALL(void (*)(Word, Word, int, int), PLAY_SOUND)(0x03002c80, 0x084b8658 + index * 12, 64, 0);
}

static void fade(Word methods, int start, int step) {
    Word *scene = allocate(12);
    if (scene) {
        scene[0] = methods;
        scene[1] = start;
        scene[2] = step;
    }
    RUN(scene);
}

typedef struct {
    Byte align, height, pad[2];
    int x, y;
    Word font;
    Rect clip;
    Word draw, pixels;
    Byte shadow, shade, pad42[2];
    int width, lines, size;
} Canvas;

typedef struct {
    Word methods;
    Byte state, closing, pad[2];
    int row, music, sample, map, variant;
    Canvas body, title;
} DebugMenu;
_Static_assert(sizeof(DebugMenu) == 140, "ALFP debug menu");

DebugMenu *create_debug_menu(DebugMenu *s) {
    if (!s)
        s = allocate(sizeof(*s));
    if (!s)
        return 0;
    s->state = s->closing = 0;
    s->methods = 0x08024374;
    CALL(void (*)(Canvas *, int, int), 0x0802130d)(&s->body, 160, 144);
    CALL(void (*)(Canvas *, int, int), 0x0802130d)(&s->title, 160, 24);
    s->row = s->music = s->sample = s->map = s->variant = 0;
    s->title.align = 1;
    s->title.font = 0x08694a54;
    s->title.shade = 2;
    s->title.shadow = s->body.shadow = 1;
    s->title.draw = s->body.draw = 0x08021373;
    s->title.x = 80;
    s->title.y = 16;
    s->body.font = 0x08695dd0;
    return s;
}

static void clear_canvas(Canvas *c) {
    CALL(void (*)(Word, int, int), 0x080223c9)(c->pixels, 0, c->size);
}

static void line(Canvas *c, int row, int selected) {
    c->shade = selected ? (row < 3 ? 41 : 4) : 2;
    c->x = row < 3 ? 0 : 8;
    c->y = 15 + row * 16;
}

void draw_debug_menu(DebugMenu *s) {
    Canvas *c = &s->body;
    clear_canvas(c);
    line(c, 0, s->row == 0);
    PRINT(c, 0x08009978, s->music);
    line(c, 1, s->row == 1);
    PRINT(c, 0x08009988, s->sample);
    const Byte *map = MAPS[s->map];
    line(c, 2, s->row >= 2);
    PRINT(c, 0x0800999c);
    line(c, 3, s->row == 2);
    PRINT(c, 0x080099a8, map[0]);
    line(c, 4, s->row == 3);
    PRINT(c, 0x080099b4, map[1]);
    line(c, 5, s->row == 4);
    PRINT(c, 0x080099c0, s->variant, map[2]);
    COPY_CANVAS(c, 0x06004f40);
}

void open_debug_menu(DebugMenu *s) {
    REG16(0x04000000) = 0x0c00;
    *(volatile Word *)0x03003914 = 0;
    DMA3[0] = 0x03003914;
    DMA3[1] = 0x06004000;
    REG16(0x040000dc) = 16;
    REG16(0x040000de) = 0x8500;
    REG16(0x03003910) = 256;
    DMA3[0] = 0x03003910;
    DMA3[1] = 0x0600f000;
    REG16(0x040000dc) = 1024;
    REG16(0x040000de) = 0x8100;
    clear_canvas(&s->title);
    CALL(Void2, 0x0801fae7)(&s->title, 0x080099ec);
    COPY_CANVAS(&s->title, 0x06004040);
    Rect area = {5, 0, 25, 3};
    CALL(void (*)(Rect *, Word, int), 0x0801f9b9)(&area, 0x0600f000, 257);
    area = (Rect){4, 4, 24, 18};
    CALL(void (*)(Rect *, Word, int), 0x0801f9b9)(&area, 0x0600f000, 317);
    draw_debug_menu(s);
    REG16(0x0400000c) = 0x1e83;
}

static void adjust(int *value, int limit) {
    if ((PRESSED & 32) && *value)
        --*value;
    if ((PRESSED & 16) && *value < limit)
        ++*value;
}

// Previous or next group, always on its first sheet.
static void change_group(DebugMenu *s, int count) {
    int group = MAPS[s->map][0];
    if (PRESSED & 32) {
        int i = s->map;
        while (i >= 0 && MAPS[i][0] == group)
            --i;
        if (i >= 0) {
            int previous = MAPS[i][0];
            while (i >= 0 && MAPS[i][0] == previous)
                --i;
            s->map = i + 1;
            s->variant = 0;
        }
    }
    if (PRESSED & 16) {
        int i = s->map;
        while (i < count && MAPS[i][0] == group)
            ++i;
        if (i < count) {
            s->map = i;
            s->variant = 0;
        }
    }
}

int tick_debug_menu(DebugMenu *s) {
    int count = CALL(int (*)(void), 0x0801f359)();
    switch (s->row) {
    case 0:
        adjust(&s->music, 43);
        if (PRESSED & 1)
            CALL(void (*)(Word, Word), 0x08020efd)(MUSIC, 0x084047ac + 20 * s->music);
        if (PRESSED & 2) {
            *(Byte *)(MUSIC + 5) = 0;
            return 0;
        }
        if (PRESSED & 256)
            CALL(void (*)(Word), 0x08020f47)(MUSIC);
        break;
    case 1:
        adjust(&s->sample, 63);
        if (PRESSED & 1)
            play(s->sample);
        break;
    case 2:
        change_group(s, count);
        break;
    case 3:
        if (((PRESSED & 32) || (HELD & 512)) && s->map) {
            --s->map;
            s->variant = 0;
        }
        if (((PRESSED & 16) || (HELD & 256)) && s->map < count - 1) {
            ++s->map;
            s->variant = 0;
        }
        break;
    case 4:
        adjust(&s->variant, MAPS[s->map][2]);
        break;
    }
    if (PRESSED & 64) {
        if (--s->row < 0)
            s->row = 4;
        draw_debug_menu(s);
        play(49);
    }
    if (PRESSED & 128) {
        if (++s->row > 4)
            s->row = 0;
        draw_debug_menu(s);
        play(49);
    }
    if (PRESSED & 2) {
        play(49);
        s->row = 0;
        s->closing = 2;
    }
    if ((PRESSED & 1) && s->row >= 2) {
        play(9);
        REG16(0x04000050) = 0x2f4f;
        REG8(0x04000053) = 0;
        s->closing = 2;
    }
    draw_debug_menu(s);
    return 0;
}

void blend_debug_menu(DebugMenu *s, int level) {
    if (s->row < 2)
        CALL(Void2, 0x0800c3c5)(s, level);
    else
        REG8(0x04000052) = level >> 1;
}

// The output by a card line builds the test group at level 40.
int leave_debug_menu(DebugMenu *s) {
    if (s->row < 2) {
        CHANGE(CALL(void *(*)(void *), 0x0800b7d1)(0));
        return 0;
    }
    const Byte *map = MAPS[s->map];
    int variant = CALL(int (*)(const Byte *, int), 0x0800429d)(map, s->variant);
    const Byte *spec = CALL(const Byte *(*)(const Byte *, int), 0x080042c9)(map, variant);
    CALL(Void1, 0x08008bc9)(ACTIVE);
    CALL(Void2, 0x0800905f)(ACTIVE, 1);
    for (int i = 0; i < 6; ++i) {
        Stats *p = &ACTIVE->roster[i];
        p->flags |= i == 5 ? 3 : 63;
        int level = CALL(Int1, 0x08008a95)(p);
        CALL(void (*)(Party *, int, int, int), 0x08008c45)(ACTIVE, i, level, 40);
        CALL(Void2, 0x08008af7)(p, 40);
    }
    CALL(Void2, 0x08008b3d)(&ACTIVE->roster[0], 53);
    CALL(Void2, 0x08008b3d)(&ACTIVE->roster[3], 128);
    ACTIVE->active = 1;
    ACTIVE->unknown[0] |= 4;
    Word *scene = allocate(4);
    if (scene)
        *scene = 0x08023d34;
    CHANGE(scene);
    *(uint16_t *)0x03000f14 = 0;
    *(Word *)0x03000f10 = 0;
    CALL(Actor * (*)(Word, int, int, const Byte *, int, int), 0x08004611)
    (0x03000f0c, map[0], map[1], spec + 48, s->variant, 1);
    fade(0x08023e40, 0, 4);
    return 0;
}

int tick_dialogue_script(void **s) {
    CALL(Void1, 0x0801e249)(*(void *const *)0x0802a9c0);
    return CALL(Int1, 0x0800872f)(s[1]);
}

typedef struct {
    unsigned size;
    Word init, methods;
    int second_index, second_offset;
} MenuSpec;

static void open_shortcut(const MenuSpec *menu, int sound) {
    play(sound);
    fade(0x08024acc, 256, 16);
    CALL(Void1, 0x0801e75b)(EVENTS);
    Word *s = allocate(menu->size);
    if (s) {
        CALL(Void1, menu->init)(s);
        s[0] = menu->methods;
        s[menu->second_index] = menu->methods + menu->second_offset;
    }
    RUN(s);
    CALL(Void1, 0x0801e7b5)(EVENTS);
    CALL(void (*)(Word, int), 0x08004d0b)(0x03000f30, 1);
    fade(0x080247f0, 0, 16);
}

int world_shortcuts(void) {
    static const MenuSpec region = {0x80b0, 0x0800febd, 0x0802581c, 1, 72};
    static const MenuSpec picker = {0x40c, 0x08010c11, 0x0802587c, 1, 72};
    static const MenuSpec members = {0x170, 0x0800e07d, 0x08024d70, 71, 108};
    CALL(Void1, 0x0801e1b5)(EVENTS);
    CALL(Void1, 0x0801f019)((void *)0x030021bc);
    const Word *map = *(const Word **)0x03000f80;
    unsigned keys = PRESSED;
    if (!map[15] && (ACTIVE->unknown[0] & 4) && (keys & 0x104))
        open_shortcut(keys & 0x100 ? &region : &picker, 45);
    else if ((keys & 8) && ACTIVE->roster[ACTIVE->active].hp.current)
        open_shortcut(&members, 48);
    return 0;
}

int draw_world_actors(void) {
    void *const *objects = (void *const *)0x0802a9dc;
    __asm__("" : "+r"(objects)); // keeps the base and the time difference of the ROM
    return CALL(Int1, 0x0801e2b7)(objects[1]);
}

// 512 24-bit source colors. The BGR555 conversion follows the mixture.
static inline __attribute__((always_inline)) void mix_palette(int red, int green, int blue,
                                                              int level) {
    if (level > 256)
        level = 256;
    if (level < 0)
        level = 0;
    const Byte *src = (const Byte *)0x0802a9e8;
    volatile uint16_t *palette = (volatile uint16_t *)0x05000000;
    int weight = 256 - level;
    red *= level;
    green *= level;
    blue *= level;
    for (int n = 512; n; --n, src += 3) {
        unsigned r = (weight * src[0] + red) >> 11;
        unsigned g = (weight * src[1] + green) >> 11;
        unsigned b = (weight * src[2] + blue) >> 11;
        *palette++ = r | (g << 5) | (b << 10);
    }
}

void tint_world_palette(int red, int green, int blue, int level) {
    mix_palette(red, green, blue, level);
}

// Both melts have a single component common to all three channels.
void world_from_black(int level) { mix_palette(0, 0, 0, 256 - level); }
void world_to_white(int level) { mix_palette(255, 255, 255, level); }

typedef struct {
    Word methods;
    int level, step;
} Fade;

static void advance_fade(Fade *s, int up) {
    Word table = s->methods;
    CALL(Void2, 0x080221db)(s, table + *(Word *)(table + 44));
    s->level += up ? s->step : -s->step;
    world_from_black(s->level);
}

int world_lighten(Fade *s) {
    advance_fade(s, 1);
    return s->level >= 256;
}

int tick_fade_actors(void) { return CALL(Int1, 0x0801e1b5)(EVENTS); }

int world_darken(Fade *s) {
    advance_fade(s, 0);
    return s->level <= 0;
}

Word *create_actor_scene(Word *s) {
    if (!s)
        s = allocate(8);
    if (!s)
        return 0;
    s[0] = 0x08024afc;
    s[1] = CALL(Word(*)(Word), 0x0801cdc9)(0);
    ADD(s[1]);
    play(48);
    return s;
}
