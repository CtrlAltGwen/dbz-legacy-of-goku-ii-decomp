#include <stdint.h>
typedef struct {
    uint8_t x, y, glyph;
} Fading;
typedef struct {
    uint8_t pad[18];
    uint16_t held, pressed;
} Input;
typedef struct {
    const char *start, *end;
    int width, last;
} Line;
typedef struct {
    int32_t left, top, right, bottom;
} Rect;
typedef struct {
    uint8_t pad[12];
    uint16_t tile, size;
    const char *cursor, *end;
    int32_t lines, page_full;
    int32_t portrait, centered;
    int32_t first, pressed;
    int32_t open, width, tick;
    uintptr_t palette;
    int32_t x, y;
    uint8_t pen_x, pen_y, pad74[18];
    Fading fading[10];
    uint8_t pad122[2];
    union {
        uint8_t canvas[36];
        struct {
            int32_t unused, glyph_x, glyph_y;
        };
    };
    uint8_t *pixels;
    uint8_t shadow, shade, pad166[14];
    uintptr_t state;
} Window;
_Static_assert(__builtin_offsetof(Window, fading) == 92, "fading");
_Static_assert(__builtin_offsetof(Window, glyph_x) == 128, "glyph_x");
_Static_assert(__builtin_offsetof(Window, shade) == 165, "shade");
_Static_assert(__builtin_offsetof(Window, state) == 180, "state");

extern void fade_glyphs(Window *);
extern void blit_window(Window *);
extern void type_glyph(Window *);
extern uint64_t divide(int divisor, int dividend);
extern void play(uintptr_t, uintptr_t, unsigned, unsigned);
extern void draw_image(uintptr_t, uint8_t *);
extern void layout_line(void *, const char *, int, Line *);
extern int glyph_width(void *, unsigned);
extern void blit(void *, uintptr_t, const Rect *);
extern void draw_glyph(void *, unsigned);

#define GLOBAL ((const volatile uintptr_t *)0x0802db30)
__attribute__((section(".write"))) int write_window(Window *w) {
    unsigned keys = ((const Input *)GLOBAL[0])->pressed;
    if (keys & 1)
        w->pressed = 1;
    else
        w->pressed = (keys >> 1) & 1;
    if (((const Input *)GLOBAL[0])->held & 0x200 && w->y > 34)
        w->y -= 2;
    if (((const Input *)GLOBAL[0])->held & 0x100 && w->y < 126)
        w->y += 2;
    fade_glyphs(w);
    int speed = *(const uint8_t *)GLOBAL[3];
    int steps = 1;
    if (speed >= 4) {
        steps = speed - 3;
    } else if (!w->pressed) {
        ++w->tick;
        if (divide(5 - speed, w->tick) >> 32) {
            fade_glyphs(w);
            blit_window(w);
            return 0;
        }
    }
    do {
        type_glyph(w);
        fade_glyphs(w);
    } while (--steps);
    blit_window(w);
    return 0;
}
__attribute__((section(".type"))) void type_glyph(Window *w) {
    if (w->page_full) {
        if (w->pressed) {
            w->pressed = 0;
            play(GLOBAL[1] + 0x5c4, 0x084b86a0, 64, 0);
            if (!*w->end) {
                w->state = 0x0801be1b;
                return;
            }
            for (int i = 0; i < 10; ++i)
                w->fading[i].glyph = 0;
            draw_image(w->palette, w->pixels);
            w->page_full = 0;
            w->lines = 0;
            w->cursor = w->end;
            w->first = 1;
            return;
        }
    } else if (w->cursor == w->end) {
        Line line;
        layout_line(w->canvas, w->cursor, 144, &line);
        w->page_full = line.last;
        w->cursor = line.start;
        w->end = line.end;
        w->pen_y += 14;
        w->pen_x = w->centered ? ((144 - line.width) >> 1) + 8 : 8;
        if (w->first) {
            int count = 1;
            while (count < 4 && !line.last) {
                layout_line(w->canvas, line.end, 144, &line);
                ++count;
            }
            w->pen_y = w->centered ? (4 - count) * 7 + 15 : 15;
        }
        w->first = 0;
        if (++w->lines >= 4)
            w->page_full = 1;
    }
    if (w->cursor != w->end) {
        // The glyph enters row 8 of the line, at the position of the pen.
        w->fading[8].glyph = *w->cursor;
        w->fading[8].x = w->pen_x;
        w->fading[8].y = w->pen_y;
        w->pen_x += glyph_width(w->canvas, *(const uint8_t *)w->cursor);
        ++w->cursor;
    }
}

// Phase 31. Three blocks of 64, 64 and 32 columns on 64 lines from the canvas to the tiles of
// the window: 06010000 + 32 × tissue, then +4 Kio and +8 Kio. Placement only uses shared literal
// 0801BFE4.
#define VRAM 0x06010000
__attribute__((section(".blit"))) void blit_window(Window *w) {
    Rect r;
    void *canvas = w->canvas;
    r.right = 64;
    r.bottom = 64;
    r.left = 0;
    r.top = 0;
    blit(canvas, (w->tile << 5) + VRAM, &r);
    r.left = 64;
    r.right = 128;
    r.top = 0;
    r.bottom = 64;
    blit(canvas, (w->tile << 5) + VRAM + 0x1000, &r);
    r.top = 0;
    r.left = 128;
    r.right = 160;
    r.bottom = 64;
    blit(canvas, (w->tile << 5) + VRAM + 0x2000, &r);
}

// Re-doest the nine glyphs in the line, from the oldest (the palest tint, table 0802DB40 via
// the literal 0801BFE8) to the most recent, then pushes the line of a row.
// L的index remains explicit as in the ROM.
#define SHADES ((const uint8_t *)0x0802db40)
__attribute__((section(".fade"), optimize("no-ivopts", "no-tree-loop-optimize"))) void
fade_glyphs(Window *w) {
    for (int i = 0; i < 9; ++i) {
        Fading *f = &w->fading[i];
        if (f->glyph) {
            w->shade = SHADES[i];
            w->glyph_x = f->x;
            w->glyph_y = f->y;
            draw_glyph(w->canvas, f->glyph);
        }
        f->x = f[1].x;
        f->y = f[1].y;
        f->glyph = f[1].glyph;
    }
}

// Phase 32. Closing: An animation step, true to the last image.
__attribute__((section(".close"))) int close_window(Window *w) { return --w->open == 0; }

// Phase 32. Opening: eight animation images, then choosing the center (without portrait,
// or text starting with " ^") and switching to writing (0801BF4A).
__attribute__((section(".open"))) int open_window(Window *w) {
    if (++w->open >= 8) {
        if (!w->portrait)
            w->centered = 1;
        if (*w->cursor == '^') {
            ++w->cursor;
            w->centered = 1;
        }
        w->end = w->cursor;
        w->state = 0x0801bf4b;
    }
    return 0;
}
