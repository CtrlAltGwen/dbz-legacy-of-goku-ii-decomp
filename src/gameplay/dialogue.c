// Script interpreter and dialog commands d
#include <stdint.h>

#define ALLOCATE ((void *(*)(unsigned))0x0801f53d)
#define EVALUATE ((void (*)(Value *, const void *, uint32_t))0x08008309)
#define UNPACK ((void (*)(char *, const void *))0x08023b59)
#define FORMAT ((void (*)(char *, const char *, void *))0x080221a1)
#define TEXT_BOX ((void (*)(void *, const char *, unsigned, void *))0x08008813)

#define MUTE (*(volatile uint32_t *)0x030010a0)
#define SETTINGS (*(uint8_t *const *)0x0802a4c8)
#define FACTORIES ((const uintptr_t *)0x0802a4b8)

typedef struct {
    uint16_t next;
    uint8_t kind, speaker, compressed, pad[3];
    const char *text[5];
    uint8_t arguments[];
} Command;

typedef struct {
    uintptr_t *commands;
    uint16_t *result;
    uint16_t index;
    uint8_t pad[10];
    uint32_t context;  // +20, transmitted to expressions
    uintptr_t *active; // +24
} Script;

// Machine of 08008308 (88 bytes): depth of pile, values, then pile of loops.
typedef struct {
    int32_t status, values[16], loops, counters[4];
} Value;
_Static_assert(sizeof(Value) == 88, "Value");

typedef struct {
    uintptr_t table;
    uint16_t *target;
} Branch;
typedef struct {
    uintptr_t table;
    uint32_t state;
    char text[2048];
} Speech;

static inline uintptr_t method(const uintptr_t *object, unsigned offset) {
    const uintptr_t table = *object;
    return table + *(const uintptr_t *)(table + offset);
}

// ROM Gateways: r0 object, then r1 function or r1 argument and r2 function.
static inline int call0(void *object, uintptr_t fn) {
    return ((int (*)(void *, uintptr_t))0x080221db)(object, fn);
}
static inline void *call1(void *object, uintptr_t argument, uintptr_t fn) {
    return ((void *(*)(void *, uintptr_t, uintptr_t))0x080221dd)(object, argument, fn);
}

static inline void destroy(Script *s) {
    uintptr_t *active = s->active;
    if (active)
        call1(active, 1, method(active, 0));
    s->active = 0;
}

// 0800872E. Returns 1 at the end of the script, 0 as long as an order is waiting.
int run_script(Script *s) {
    for (;;) {
        if (s->active) {
            if (call0(s->active, method(s->active, 8)))
                destroy(s);
            return 0;
        }
        for (;;) {
            uintptr_t entry = s->commands[s->index];
            if (!(entry >> 16)) {
                s->index = entry;
                if (!MUTE)
                    *s->result = entry;
                return 1;
            }
            const Command *c = (const Command *)entry;
            s->index = c->next;
            s->active = call1(s, entry, FACTORIES[c->kind]);
            if (call0(s->active, method(s->active, 4)))
                break;
            destroy(s);
        }
    }
}

// 080087CC. Type 0: evaluate expression and, if it results, change index.
Branch *create_branch(Branch *b, const uint8_t *command, uint16_t *target, uint32_t context) {
    if (!b && !(b = ALLOCATE(sizeof *b)))
        return b;
    b->table = 0x08024448;
    b->target = target;
    Value v;
    v.status = 0;
    v.loops = 0;
    EVALUATE(&v, command + 3, context);
    if (v.status == 1)
        *b->target = v.values[0];
    return b;
}

static inline const char *choose(const Command *c, char *buffer) {
    unsigned language = SETTINGS[3];
    if (!(c->compressed & 1 << language))
        return c->text[language];
    UNPACK(buffer, c->text[language]);
    return buffer;
}

// 08008934. Type 1: text, decompressed in object if necessary.
Speech *create_speech(Speech *s, const Command *c, void *place) {
    if (!s && !(s = ALLOCATE(sizeof *s)))
        return s;
    s->table = 0x08024454;
    TEXT_BOX(s, choose(c, s->text), c->speaker, place);
    return s;
}

// 0800898A. Type 2: text formatted with expression values at +28.
Speech *create_formatted(Speech *s, const Command *c, void *place, uint32_t context) {
    if (!s && !(s = ALLOCATE(sizeof *s)))
        return s;
    s->table = 0x08025dac;
    char buffer[2048];
    const char *format = choose(c, buffer);
    Value v;
    v.status = 0;
    v.loops = 0;
    EVALUATE(&v, c->arguments, context);
    int32_t *values = v.values;
    FORMAT(s->text, format, &values);
    TEXT_BOX(s, s->text, c->speaker, place);
    return s;
}

// 08008674, 08008684, 08008692: manufactures of types 0 to 2.
Branch *make_branch(Script *s, const uint8_t *command) {
    return create_branch(0, command, &s->index, s->context);
}
Speech *make_speech(Script *s, const Command *command) {
    return create_speech(0, command, (uint8_t *)s + 12);
}
Speech *make_formatted(Script *s, const Command *command) {
    return create_formatted(0, command, (uint8_t *)s + 12, s->context);
}

// 080086A2. Type 3: continue in another command table.
uintptr_t *make_jump(Script *s, const Command *command) {
    s->commands = *(uintptr_t *const *)((const uint8_t *)command + 4);
    s->index = 0;
    uintptr_t *done = ALLOCATE(4);
    if (done)
        *done = 0x08024f48;
    return done;
}

// The text, canvas and window rotate to each image: optimized for speed, so as not to exceed the
// time of calculation of the original routines.
#pragma GCC optimize("O2", "no-tree-loop-distribute-patterns") // No memset: no libc
#define INLINE static inline __attribute__((always_inline))

// 0801FA3C, 0802130C

typedef struct {
    int32_t left, top, right, bottom;
} Rect;

typedef struct {
    uint8_t align, line_height, pad[2]; // 0 left alignment, 1 center, 2 right
    int32_t x, y;                       // y: base line, 12 pixels below the top of the letters
    const uint16_t *font;               // +12
    Rect clip;                          // +16
    uintptr_t draw;                     // +32: drawing of a letter (context, code, position)
} Text;

typedef struct {
    Text text;
    uint8_t *pixels;                 // +36
    uint8_t shadow, shade, pad42[2]; // +40: shadow or outline, +41: tint of letters
    int32_t width, height, size;     // +44
} Canvas;

typedef struct {
    const char *start, *end;
    int32_t width, last;
} Line;

_Static_assert(sizeof(Text) == 36, "Text");
_Static_assert(sizeof(Canvas) == 56, "Canvas");

INLINE int advance(const Text *t, unsigned c) { return t->font[t->font[c]] + 1; }

// Direct call from the drawing pointer (ROM is 080221DE: same number of jumps).
INLINE void draw_char(Text *t, unsigned c, int32_t *position) {
    ((void (*)(Text *, unsigned, int32_t *))t->draw)(t, c, position);
}

// 0801FA3C. Initializes (or allocates) a text context on a rectangle.
Text *init_text(Text *t, const uint16_t *font, const Rect *clip) {
    if (!t && !(t = ALLOCATE(sizeof *t)))
        return t;
    t->clip = *clip;
    t->font = font;
    t->align = 0;
    t->line_height = 0;
    t->x = clip->left;
    t->y = clip->top + 12;
    return t;
}

// 0801FA70. Width of first letters n.
__attribute__((noinline)) int
text_width_n(const Text *t, const char *s,
             unsigned n) { // offline: fewer stack records in draw_text
    int width = 0;
    while (n--)
        width += advance(t, *(const uint8_t *)s++);
    return width;
}

// 0801FA96. Width of a chain.
int text_width(const Text *t, const char *s) {
    int width = 0;
    while (*s)
        width += advance(t, *(const uint8_t *)s++);
    return width;
}

// 0801FABA. Advance a letter.
int glyph_width(const Text *t, unsigned c) { return advance(t, c); }

// 0801FAC8. Draws letters (at least one) to the given heading.
void draw_chars(Text *t, const char *s, unsigned n, int32_t *position) {
    do
        draw_char(t, *(const uint8_t *)s++, position);
    while (--n);
}

INLINE int32_t aligned_x(const Text *t, int width) {
    switch (t->align) {
    case 1:
        return t->x - ((width + 1) >> 1);
    case 2:
        return t->x - width;
    default:
        return t->x; // beyond 2, the ROM reads a non-initialized pile word
    }
}

// 0801FAE6. Draws a line-by-line text ('/n'), according to the alignment. Aligned to the left,
// the last line moves x: calls ss on.
void draw_text(Text *t, const char *s) {
    // Three living values during drawing (context, letter, end of line): they remain
    // in registers, as in the ROM.
    const uint8_t *p = (const uint8_t *)s;
    for (;;) {
        const uint8_t *end = p;
        while (*end && *end != '\n')
            ++end;
        if (end != p) {
            int width = text_width_n(t, (const char *)p, end - p);
            int32_t position[2];
            position[1] = t->y - 12;
            position[0] = aligned_x(t, width);
            if (t->align == 0 && !*end)
                t->x += width;
            do
                draw_char(t, *p++, position);
            while (p != end);
        }
        if (!*end)
            return;
        t->y += t->line_height;
        p = end + 1;
    }
}

// 0801FB88. As raw_text, after formatting (%s, %d...) in 256 bytes.
void draw_format(Text *t, const char *format, ...) {
    char buffer[256];
    __builtin_va_list arguments;
    __builtin_va_start(arguments, format);
    FORMAT(buffer, format, &arguments);
    __builtin_va_end(arguments);
    draw_text(t, buffer);
}

// 0801FBB2. Draws a text cut to the spaces on max pixels, up to the bottom of the rectangle;
// the lines above the rectangle are blown.
void draw_wrapped(Text *t, int max, const char *s) {
    int32_t position[2];
    position[1] = t->y - 12;
    while (position[1] < t->clip.bottom) {
        while (*s == ' ')
            ++s;
        if (!*s)
            return;
        const char *end = s, *space = 0;
        int width = 0;
        for (;;) {
            unsigned c = *(const uint8_t *)end;
            if (!c)
                break;
            if (c == '\n') {
                ++end;
                break;
            }
            if (c == ' ')
                space = end;
            width += advance(t, c);
            if (width > max) {
                if (space)
                    end = space;
                break;
            }
            ++end;
        }
        unsigned n = end - s;
        if (n && position[1] > t->clip.top - 16) {
            position[0] = aligned_x(t, text_width_n(t, s, n));
            do
                draw_char(t, *(const uint8_t *)s++, position);
            while (--n);
        }
        position[1] += t->line_height;
        t->y += t->line_height;
        s = end;
    }
}

// 0801FC92. Draws a letter to the context position.
void draw_glyph(Text *t, unsigned c) {
    int32_t position[2] = {t->x, t->y - 12};
    draw_char(t, c, position);
}

// 0801FCAC. Layout of a line of max pixels. Jump the spaces, '/n' and 0x0B of the head; cut to
// the last space if possible. last is 1 at the end of the text or on 0x0B (end of page).
void layout_line(const Text *t, const char *s, int max, Line *line) {
    while (*s == ' ' || *s == '\n' || *s == 11)
        ++s;
    line->start = line->end = s;
    line->last = 0;
    line->width = 0;
    const char *space = 0;
    int space_width = 0;
    for (;;) {
        unsigned c = *(const uint8_t *)line->end;
        if (!c || c == 11) {
            line->last = 1;
            return;
        }
        if (c == '\n')
            return;
        if (c == ' ') {
            space = line->end;
            space_width = line->width;
        }
        line->width += advance(t, c);
        if (line->width > max) {
            if (space) {
                line->end = space;
                line->width = space_width;
            }
            return;
        }
        ++line->end;
    }
}

#define FREE ((void (*)(void *))0x0801f5c1)
#define INTERSECT ((void (*)(Rect *, const Rect *, const Rect *))0x08028471)
#define BLIT ((void (*)(Canvas *, uintptr_t, const Rect *))0x08023b7d)
#define DRAW_LETTER 0x08021241     // ROM address in the web
#define WHOLE ((Rect *)0x03003880) // shared rectangle: 0, 0, width, height

INLINE const uint16_t *glyph(const Text *t, unsigned c) {
    unsigned index = t->font[c];
    return index ? t->font + index : 0;
}

// 0802130C. Creates (or allocates) a web of w × h pixels, without cast iron.
Canvas *create_canvas(Canvas *c, int w, int h) {
    if (!c && !(c = ALLOCATE(sizeof *c)))
        return c;
    Rect clip = {0, 0, w, h};
    init_text(&c->text, 0, &clip);
    c->width = w;
    c->height = h;
    c->size = w * h;
    c->pixels = ALLOCATE(w * h);
    c->text.draw = DRAW_LETTER;
    c->shade = 0;
    return c;
}

// 0802135A. Free pixels, then canvas if requested.
void destroy_canvas(Canvas *c, int free_self) {
    FREE(c->pixels);
    if (free_self)
        FREE(c);
}

// 08021240. Simple letter, slit to the rectangle of context; advance x.
void draw_letter(Canvas *c, unsigned code, int32_t *position) {
    const uint16_t *g = glyph(&c->text, code);
    if (!g)
        return;
    int width = *g++;
    Rect box = {position[0], position[1], position[0] + width, position[1] + 16}, r;
    INTERSECT(&r, &box, &c->text.clip);
    if (r.left < r.right && r.top < r.bottom) {
        int columns = r.right - r.left, shift = r.top - position[1];
        unsigned mask = (1u << (r.bottom - r.top)) - 1;
        const uint16_t *column = g + (r.left - position[0]);
        uint8_t *row = c->pixels + r.top * c->width + r.left;
        for (int i = 0; i < columns; ++i, ++row) {
            unsigned bits = (*column++ >> shift) & mask;
            for (uint8_t *p = row; bits; bits >>= 1, p += c->width)
                if (bits & 1)
                    *p = c->shade;
        }
    }
    position[0] += width + 1;
}

// Draws foreground (teeth) and background (shade or contour) columns.
INLINE void draw_columns(Canvas *c, uint8_t *row, int columns, const uint16_t *front,
                         const uint16_t *back, int shift, unsigned mask) {
    for (int i = 0; i < columns; ++i, ++row) {
        unsigned a = (*front++ >> shift) & mask, b = (*back++ >> shift) & mask;
        for (uint8_t *p = row; a | b; a >>= 1, b >>= 1, p += c->width) {
            if (a & 1)
                *p = c->shade;
            else if (b & 1)
                *p = c->shadow;
        }
    }
}

// 08021372. Letter with shadow (one pixel on the right and bottom, color +40).
void draw_letter_shadow(Canvas *c, unsigned code, int32_t *position) {
    const uint16_t *g = glyph(&c->text, code);
    if (!g)
        return;
    int width = *g++;
    Rect box = {position[0], position[1], position[0] + width + 1, position[1] + 16}, r;
    INTERSECT(&r, &box, &c->text.clip);
    if (r.left < r.right && r.top < r.bottom) {
        uint16_t shadow[32];
        shadow[0] = 0;
        for (int i = 0; i < width; ++i)
            shadow[i + 1] = g[i] << 1;
        int first = r.left - position[0];
        // The last column reads g[width], beyond the letter, like the ROM.
        draw_columns(c, c->pixels + r.top * c->width + r.left, r.right - r.left, g + first,
                     shadow + first, r.top - position[1], (1u << (r.bottom - r.top)) - 1);
    }
    position[0] += width + 1;
}

// 0802148C. Letter with outline of a pixel (left, right, top, bottom; color +40).
void draw_letter_outline(Canvas *c, unsigned code, int32_t *position) {
    const uint16_t *g = glyph(&c->text, code);
    if (!g)
        return;
    int width = *g++;
    Rect box = {position[0] - 1, position[1], position[0] - 1 + width + 2, position[1] + 16}, r;
    INTERSECT(&r, &box, &c->text.clip);
    if (r.left < r.right && r.top < r.bottom) {
        uint16_t outline[32]; // Outline[d] : column x - 1 + d
        for (int j = 0; j < width + 2; ++j)
            outline[j] = 0;
        for (int i = 0; i < width; ++i) {
            outline[i] |= g[i];
            outline[i + 2] |= g[i];
            outline[i + 1] |= (g[i] >> 1) | (g[i] << 1);
        }
        int first = r.left - position[0]; // -1 if left column is visible
        int shift = r.top - position[1];
        unsigned mask = (1u << (r.bottom - r.top)) - 1;
        uint8_t *row = c->pixels + r.top * c->width + r.left;
        const uint16_t *back = outline + first + 1, *front = g + first;
        unsigned a = first >= 0 ? (*front >> shift) & mask : 0;
        for (int i = 0; i < r.right - r.left; ++i, ++row) {
            unsigned b = (*back++ >> shift) & mask;
            for (uint8_t *p = row; a | b; a >>= 1, b >>= 1, p += c->width) {
                if (a & 1)
                    *p = c->shade;
                else if (b & 1)
                    *p = c->shadow;
            }
            a = (*++front >> shift) & mask; // reads also beyond the letter
        }
    }
    position[0] += width + 1;
}

// 080215F0. Image (width, height 16 bits, then pixels), without trimming.
void draw_image(Canvas *c, const uint16_t *image, const int32_t *position) {
    uint8_t *row = c->pixels + position[1] * c->width + position[0];
    const uint8_t *source = (const uint8_t *)(image + 2);
    for (int y = 0; y < image[1]; ++y, row += c->width) {
        uint8_t *p = row;
        for (int x = 0; x < image[0]; ++x, ++p) {
            uint8_t v = *source++;
            if (v)
                *p = v;
        }
    }
}

// 08021638. Copy a rectangle of a given step source, 0 transparent.
void copy_rect(Canvas *c, const uint8_t *source, const Rect *r, int stride) {
    int w = r->right - r->left, h = r->bottom - r->top;
    if (w * h == 0)
        return; // 32-bit product, like the ROM
    uint8_t *p = c->pixels + r->top * c->width + r->left;
    do {
        int n = w;
        do {
            uint8_t v = *source++;
            if (v)
                *p = v;
            ++p;
        } while (--n);
        p += c->width - w;
        source += stride - w;
    } while (--h);
}

// 08021678. As copy_rect, contiguous source (not = width of rectangle).
void copy_rect_packed(Canvas *c, const uint8_t *source, const Rect *r) {
    uint8_t *p = c->pixels + r->top * c->width + r->left;
    int w = r->right - r->left, h = r->bottom - r->top;
    do {
        int n = w;
        do {
            uint8_t v = *source++;
            if (v)
                *p = v;
            ++p;
        } while (--n);
        p += c->width - w;
    } while (--h);
}

// 080216B2. Rounded frame of three pixels around a rectangle (contour, net).
void draw_frame(Canvas *c, const Rect *r, unsigned outer, unsigned inner) {
    int w = r->right - r->left, h = r->bottom - r->top, gap = c->width - w - 6, n;
    uint8_t o = outer, in = inner;
    uint8_t *p = c->pixels + (r->top - 3) * c->width + r->left - 1;
    n = w + 2;
    do
        *p++ = o;
    while (--n);
    p += gap + 3;
    *p++ = o;
    *p++ = o;
    n = w;
    do
        *p++ = in;
    while (--n);
    *p++ = o;
    *p++ = o;
    p += gap + 1;
    *p++ = o;
    *p++ = o;
    *p++ = in;
    n = w;
    do
        *p++ = o;
    while (--n);
    *p++ = in;
    *p++ = o;
    *p++ = o;
    p += gap;
    for (int y = 0; y < h; ++y) {
        p[0] = o;
        p[1] = in;
        p[2] = o;
        p += 3 + w;
        p[0] = o;
        p[1] = in;
        p[2] = o;
        p += 3 + gap;
    }
    *p++ = o;
    *p++ = o;
    *p++ = in;
    n = w;
    do
        *p++ = o;
    while (--n);
    *p++ = in;
    *p++ = o;
    *p++ = o;
    p += gap + 1;
    *p++ = o;
    *p++ = o;
    n = w;
    do
        *p++ = in;
    while (--n);
    *p++ = o;
    *p++ = o;
    p += gap + 3;
    n = w + 2;
    do
        *p++ = o;
    while (--n);
}

// 080217A2. Replaces transparent pixels with a color.
void fill_transparent(Canvas *c, unsigned color) {
    uint8_t *p = c->pixels;
    int n = c->size;
    do {
        if (!*p)
            *p = color;
        ++p;
    } while (--n);
}

// 080217BA. Fills a rectangle, including a straight edge.
void fill_rect(Canvas *c, const Rect *r, unsigned color) {
    int w = r->right - r->left;
    for (int y = r->top; y < r->bottom; ++y) {
        uint8_t *p = c->pixels + c->width * y + r->left;
        int n = w + 1; // by four, the same bytes written
        for (; n >= 4; n -= 4, p += 4)
            p[0] = p[1] = p[2] = p[3] = color;
        while (n-- > 0)
            *p++ = color;
    }
}

// 080217F4. Sends all the canvas in VRAM (08023B7C).
void blit_canvas(Canvas *c, uintptr_t destination) {
    WHOLE->right = c->width;
    WHOLE->bottom = c->height;
    BLIT(c, destination, WHOLE);
}

// 080244C8

#define DRAW_IMAGE ((void (*)(uintptr_t, uint8_t *))0x0801f845)
#define PLAY ((void (*)(uintptr_t, uintptr_t, unsigned, unsigned))0x0802014d)
#define DIVIDE ((uint64_t(*)(int, int))0x080223e1) // r1 / r0: quotient r0, rest r1
#define VRAM_OBJ 0x06010000

typedef struct {
    uint8_t x, y, glyph;
} Fading;
typedef struct {
    uint8_t pad[18];
    uint16_t held, pressed;
} Input;

typedef struct {
    uintptr_t table;
    uint32_t zero4;
    uint8_t zero8, pad9[3];
    uint16_t tile, size;
    const char *cursor, *end;   // +16, +20
    int32_t lines, page_full;   // +24, +28
    int32_t portrait, centered; // +32, +36
    int32_t first, pressed;     // +40, +44
    int32_t open, width, tick;  // +48, +52, +56
    uintptr_t palette;          // +60
    int32_t x, y;               // +64, +68
    uint8_t pen_x, pen_y;       // +72
    uint8_t pad74[2];
    int32_t sprite_x[4]; // +76 to +88
    Fading fading[10];   // +92
    uint8_t pad122[2];
    Canvas canvas;   // +124 : canvas 160×64
    uintptr_t state; // +180
} Window;
_Static_assert(__builtin_offsetof(Window, fading) == 0x5c, "fading");
_Static_assert(__builtin_offsetof(Window, canvas) == 0x7c, "canvas");
_Static_assert(__builtin_offsetof(Window, state) == 0xb4, "state");
_Static_assert(sizeof(Window) == 0xb8, "taille");

static inline const uintptr_t *dialogue_globals(void) { return (const uintptr_t *)0x0802a4c8; }
static inline const uintptr_t *window_globals(void) { return (const uintptr_t *)0x0802db30; }

static inline void clear_fading(Window *w) {
    for (int i = 0; i < 10; ++i)
        w->fading[i].glyph = 0;
}

// 0801BD5A. Copy the three slices of the canvas (64, 64 and 32 pixels) in VRAM.
void blit_window(Window *w) {
    Rect r = {0, 0, 64, 64};
    BLIT(&w->canvas, VRAM_OBJ + w->tile * 32, &r);
    r = (Rect){64, 0, 128, 64};
    BLIT(&w->canvas, VRAM_OBJ + w->tile * 32 + 0x1000, &r);
    r = (Rect){128, 0, 160, 64};
    BLIT(&w->canvas, VRAM_OBJ + w->tile * 32 + 0x2000, &r);
}

// 0801BDC2. Redeem the recent glyphs with the shade of their row and then shift the line.
void fade_glyphs(Window *w) {
    static const uint8_t *const shades = (const uint8_t *)0x0802db40;
    for (int i = 0; i < 9; ++i) {
        Fading *f = &w->fading[i];
        if (f->glyph) {
            w->canvas.shade = shades[i];
            w->canvas.text.x = f->x;
            w->canvas.text.y = f->y;
            draw_glyph(&w->canvas.text, f->glyph);
        }
        f->x = f[1].x;
        f->y = f[1].y;
        f->glyph = f[1].glyph;
    }
}

// 0801BE1A. Closing: reduces the window, 1 when it is gone.
int close_window(Window *w) { return --w->open == 0; }

// 0801BE2A. A step in the typewriter.
void type_glyph(Window *w) {
    if (w->page_full) {
        if (w->pressed) {
            w->pressed = 0;
            PLAY(window_globals()[1] + 0x5c4, 0x084b86a0, 64, 0);
            if (!*w->end) {
                w->state = 0x0801be1b;
                return;
            }
            clear_fading(w);
            DRAW_IMAGE(w->palette, w->canvas.pixels);
            w->page_full = 0;
            w->lines = 0;
            w->cursor = w->end;
            w->first = 1;
            return;
        }
    } else if (w->cursor == w->end) {
        Line line;
        layout_line(&w->canvas.text, w->cursor, 144, &line);
        w->page_full = line.last;
        w->cursor = line.start;
        w->end = line.end;
        w->pen_y += 14;
        w->pen_x = w->centered ? ((144 - line.width) >> 1) + 8 : 8;
        if (w->first) {
            int count = 1;
            while (count < 4 && !line.last) {
                layout_line(&w->canvas.text, line.end, 144, &line);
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
        w->pen_x += glyph_width(&w->canvas.text, *(const uint8_t *)w->cursor);
        ++w->cursor;
    }
}

// 0801BF4A. Writing state: keys, moving the box, text speed.
int write_window(Window *w) {
    const Input *input = (const Input *)window_globals()[0];
    w->pressed = (input->pressed & 1) || (input->pressed & 2) ? 1 : 0;
    if (input->held & 0x200 && w->y > 34)
        w->y -= 2;
    if (input->held & 0x100 && w->y < 126)
        w->y += 2;
    fade_glyphs(w);
    unsigned speed = *(const uint8_t *)window_globals()[3];
    int steps = 1;
    if (speed >= 4) {
        steps = speed - 3;
    } else if (!w->pressed) {
        ++w->tick;
        if (DIVIDE(5 - speed, w->tick) >> 32) {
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

// 0801BFF8. Opening on eight images, then choosing the center.
int open_window(Window *w) {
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

// 0801C028. Window construction.
Window *create_window(Window *w, unsigned size, const char *text, const int32_t *position,
                      int style, uintptr_t portrait, int right) {
    if (!w && !(w = ALLOCATE(sizeof *w)))
        return w;
    w->table = 0x08023ecc;
    w->size = size;
    w->tile = ((unsigned (*)(uintptr_t, unsigned))0x0801dfbd)(window_globals()[2], size);
    w->table = 0x080244c8;
    create_canvas(&w->canvas, 160, 64);
    w->cursor = text;
    w->centered = 0;
    w->lines = 0;
    w->page_full = 0;
    w->first = 1;
    w->x = position[0];
    w->y = position[1];
    w->zero8 = 0;
    w->zero4 = 0;
    w->tick = 0;
    w->canvas.text.font = (const uint16_t *)0x08693614;
    w->canvas.text.line_height = 15;
    w->portrait = 0;
    if (portrait) {
        w->width = 224;
        w->portrait = 1;
        // The canvas is first used as a 64×64 square to decode the portrait.
        w->canvas.width = 64;
        w->canvas.size = 0x1000;
        w->canvas.height = 64;
        w->canvas.text.clip.right = 64;
        w->canvas.text.clip.bottom = 64;
        DRAW_IMAGE(portrait, w->canvas.pixels);
        Rect r = {0, 0, 64, 64};
        BLIT(&w->canvas, VRAM_OBJ + w->tile * 32 + 0x2800, &r);
        w->canvas.width = 160;
        w->canvas.height = 64;
        w->canvas.size = 0x2800;
        w->canvas.text.clip.right = 160;
        w->canvas.text.clip.bottom = 64;
        int x = w->x - 112;
        if (right) {
            w->sprite_x[3] = x;
            w->sprite_x[0] = x + 64;
            w->sprite_x[1] = x + 128;
            w->sprite_x[2] = x + 192;
        } else {
            w->sprite_x[0] = x;
            w->sprite_x[1] = x + 64;
            w->sprite_x[3] = x + 160;
            w->sprite_x[2] = x + 128;
        }
    } else {
        w->width = 160;
        int x = w->x - 80;
        w->sprite_x[0] = x;
        w->sprite_x[1] = x + 64;
        w->sprite_x[2] = x + 128;
    }
    w->palette = window_globals()[7 + style];
    DRAW_IMAGE(w->palette, w->canvas.pixels);
    blit_window(w);
    w->open = 1;
    w->state = 0x0801bff9;
    clear_fading(w);
    return w;
}

// 0801C162. Method +16: four 64×64 affines sprites and their matrix.
typedef struct {
    uint32_t *oam;
    uint16_t *affine;
    uint32_t index;
} Sprites;

static inline uint32_t *sprite(uint32_t *oam, uint32_t base, int32_t x, unsigned tile, unsigned y,
                               uint32_t group) {
    uint32_t word = (((uint32_t)(x / 8) & 0x1ff) << 16 | base) & ~0xffu;
    oam[0] = base;
    oam[0] = word | y;
    oam[1] = (oam[1] & ~0x3ffu) | (tile & 0x3ff);
    oam[0] = ((word | y) & ~(31u << 25)) | group;
    return oam + 2;
}

int draw_window(Window *w, Sprites *s) {
    if (!w->open)
        return 0;
    uint32_t *oam = s->oam;
    uint16_t *affine = s->affine;
    s->affine += 16;
    uint32_t group = (s->index++ & 31) << 25;
    uint16_t scale = (uint16_t)DIVIDE(w->open, 0x800);
    int k = w->open - 8, shift = w->x * k;
    unsigned y = (w->y + 224) & 0xff;
    oam = sprite(oam, 0xc0002100, w->open * w->sprite_x[0] + k * 32 - shift, w->tile, y, group);
    oam =
        sprite(oam, 0xc0002100, w->open * w->sprite_x[1] + k * 32 - shift, w->tile + 128, y, group);
    oam =
        sprite(oam, 0xc000a100, w->open * w->sprite_x[2] + k * 16 - shift, w->tile + 256, y, group);
    if (w->portrait)
        oam = sprite(oam, 0xc0002100, w->open * w->sprite_x[3] + k * 32 - shift, w->tile + 320, y,
                     group);
    affine[3] = scale;
    affine[7] = 0;
    affine[11] = 0;
    affine[15] = scale;
    s->oam = oam;
    return 0;
}

// 08008812. Position, style and portrait of the box, then window creation.
static int style_for(int speaker) {
    int style = speaker > 2 ? 2 : speaker;
    if ((unsigned)(speaker - 2) <= 5 && *(const uint8_t *)dialogue_globals()[1] == speaker - 2)
        style = 1;
    switch (speaker) {
    case 26:
    case 28:
    case 29:
    case 30:
    case 31:
    case 32:
    case 38:
    case 39:
    case 40:
    case 49:
    case 50:
    case 53:
    case 70:
    case 84:
    case 86:
    case 96:
        style = 3;
    }
    return style;
}

void open_text_box(Speech *s, const char *text, int speaker, const int32_t *place) {
    const uintptr_t *g = dialogue_globals();
    unsigned size = speaker ? 224 : 160;
    int32_t position[2] = {g[3], g[4]};
    int right = 0;
    if (!speaker) {
        position[1] = 120;
    } else if (speaker == 1) {
        if (place[1] >= 0)
            position[1] = 120;
        right = (uint32_t)place[0] >> 31;
    } else {
        if (place[1] < 0)
            position[1] = 120;
        right = (place[0] >> 31) + 1;
    }
    if (*text == '!') {
        position[1] = 40;
        ++text;
    }
    if (*text == '@') {
        position[1] = 80;
        ++text;
    }
    if (*text == '#') {
        position[1] = 120;
        ++text;
    }
    int style = style_for(speaker);
    // Release the memory space of objects (VRAM) for the new window if necessary.
    ((void (*)(uintptr_t, unsigned))0x0801e81f)(g[2], size << 6);
    uintptr_t portrait = ((uintptr_t(*)(int))0x0801f361)(speaker);
    Window *w = create_window(0, size << 6, text, position, style, portrait, right);
    s->state = (uint32_t)w;
    ((void (*)(uintptr_t, Window *))0x0801e0c9)(g[2], w);
}

// 0800890A. Method +8 of text objects: Advances the window until it closes.
int update_speech(Speech *s) {
    Window *w = (Window *)s->state;
    if (!call0(w, w->state))
        return 0;
    const uintptr_t *g = dialogue_globals();
    ((void (*)(uintptr_t, Window *))0x0801e0db)(g[2], (Window *)s->state);
    ((void (*)(uintptr_t))0x0801e93f)(g[2]);
    return 1;
}

// 08008308, 0802A3E8, 0802A1A0, 0802A464
// The numbers are coded on 7 bits per byte (bit 7 : suite), strong weights first, then in zigzag
// (bit 0 : sign).

#define CONTEXT (*(void **)0x03001054)    // context of variables 4 to 7
#define REGISTERS ((int32_t *)0x03001058) // variables 0 to 3
#define PLAYERS (*(uint8_t **)0x0802a460) // active sheet: byte 0, 28 bytes to +12
#define OPCODES ((const uintptr_t *)0x0802a3e8)
#define GETTERS ((const uintptr_t *)0x0802a1a0)
#define SETTERS ((const uintptr_t *)0x0802a464)
#define FAIL ((void (*)(const char *, const char *, int, int))0x0801fd29)

typedef const uint8_t *Code;

static inline int32_t *top(Value *v) { return &v->values[v->status - 1]; }
static inline void push(Value *v, int32_t x) { v->values[v->status++] = x; }
static inline int32_t pop(Value *v) { return v->values[--v->status]; }

static inline void get(Value *v, unsigned index) { call0(v, GETTERS[index]); }
static inline void set(int32_t x, unsigned index) {
    ((void (*)(int32_t, uintptr_t))0x080221db)(x, SETTERS[index]);
}

static inline int32_t varint(Code *pc) {
    uint32_t x = 0;
    unsigned c;
    do {
        c = *(*pc)++;
        x = (x << 7) + (c & 0x7f);
    } while (c & 0x80);
    return x & 1 ? -((int32_t)x >> 1) : (int32_t)x >> 1;
}

// Two operands: the result replaces the first.
#define BINARY(name, expr)                                                                         \
    void name(Value *v) {                                                                          \
        --v->status;                                                                               \
        int32_t a = v->values[v->status - 1];                                                      \
        int32_t b = v->values[v->status];                                                          \
        v->values[v->status - 1] = (expr);                                                         \
    }

void op_byte(Value *v, Code *pc) {
    int32_t x = *(*pc)++;
    push(v, x);
} // 00, 08007F68
void op_number(Value *v, Code *pc) {
    int32_t x = varint(pc);
    push(v, x);
}                                                     // 01, 08007F7E
void op_get(Value *v, Code *pc) { get(v, *(*pc)++); } // 02, 08007FB2
void op_set(Value *v, Code *pc) {                     // 03, 08007FC8
    unsigned index = *(*pc)++;
    set(pop(v), index);
}
BINARY(op_and, a &&b)                            // 04, 08007FEA
BINARY(op_or, (a | b) != 0)                      // 05, 0800800A
void op_negate(Value *v) { *top(v) = -*top(v); } // 06, 08008024
BINARY(op_add, a + b)                            // 07, 08008032
BINARY(op_subtract, a - b)                       // 08, 08008046
BINARY(op_multiply, a *b)                        // 09, 0800805A
void op_divide(Value *v) {                       // 0A, 0800806E
    --v->status;
    int32_t *a = &v->values[v->status - 1];
    *a = (int32_t)DIVIDE(v->values[v->status], *a);
}
BINARY(op_equal, a == b)         // 0B, 08008086
BINARY(op_different, a != b)     // 0C, 080080A0
BINARY(op_greater, a > b)        // 0D, 080080BA
BINARY(op_greater_equal, a >= b) // 0E, 080080D4
BINARY(op_less, a < b)           // 0F, 080080EE
BINARY(op_less_equal, a <= b)    // 10, 08008108
void op_jump(Value *v, Code *pc) {
    (void)v;
    *pc += **pc + 1;
}                                       // 12, 08008122
void op_jump_zero(Value *v, Code *pc) { // 13, 0800812E
    int32_t x = pop(v);
    unsigned offset = *(*pc)++;
    if (!x)
        *pc += offset;
}
void op_drop(Value *v) { --v->status; } // 14, 0800814C

// 15 to 1A: reading the variable, then writing the value ± 1.
void op_increment(Value *v, Code *pc) { // 15, 08008154 : x++;
    unsigned index = *(*pc)++;
    get(v, index);
    set(pop(v) + 1, index);
}
void op_pre_increment(Value *v, Code *pc) { // 16, 08008184 : ++x
    unsigned index = *(*pc)++;
    get(v, index);
    set(++*top(v), index);
}
void op_post_increment(Value *v, Code *pc) { // 17, 080081B4 : x++
    unsigned index = *(*pc)++;
    get(v, index);
    set(*top(v) + 1, index);
}
void op_decrement(Value *v, Code *pc) { // 18, 080081E0 : x--;
    unsigned index = *(*pc)++;
    get(v, index);
    set(pop(v) - 1, index);
}
void op_pre_decrement(Value *v, Code *pc) { // 19, 08008210 : --x
    unsigned index = *(*pc)++;
    get(v, index);
    set(--*top(v), index);
}
void op_post_decrement(Value *v, Code *pc) { // 1A, 08008248 : x--
    unsigned index = *(*pc)++;
    get(v, index);
    set(*top(v) - 1, index);
}

// 1B, 08008274: Depletes the number of loop turns.
void op_loop(Value *v) {
    int32_t x = pop(v);
    v->counters[v->loops++] = x;
}
// 1C, 08008290: end of loop, return of next byte as long as there are still towers.
void op_repeat(Value *v, Code *pc) {
    int32_t *counter = &v->counters[v->loops - 1];
    unsigned back = *(*pc)++;
    if (--*counter)
        *pc -= back;
    else
        --v->loops;
}
// 1D, 080082BE: stack n numbers (n = 0: 232 turns, like the ROM).
void op_numbers(Value *v, Code *pc) {
    unsigned n = *(*pc)++;
    do {
        int32_t x = varint(pc);
        push(v, x);
    } while (--n);
}

// 08008308. Runs an expression; without context, a stack block takes place.
void evaluate(Value *v, Code code, void *context) {
    uint8_t local[16];
    CONTEXT = context ? context : local;
    v->status = 0;
    v->loops = 0;
    for (;;) {
        uintptr_t op = OPCODES[*code++];
        if (!op)
            return;
        call1(v, (uintptr_t)&code, op);
    }
}

// Variable scriptures (table 0802A464).
void set_register0(int32_t x) { REGISTERS[0] = x; }           // 00, 08008348
void set_register1(int32_t x) { REGISTERS[1] = x; }           // 01, 0800834E
void set_register2(int32_t x) { REGISTERS[2] = x; }           // 02, 08008354
void set_register3(int32_t x) { REGISTERS[3] = x; }           // 03, 0800835A
void set_context0(int32_t x) { ((int32_t *)CONTEXT)[0] = x; } // 04, 08008360
void set_context1(int32_t x) { ((int32_t *)CONTEXT)[1] = x; } // 05, 08008368
void set_context2(int32_t x) { ((int32_t *)CONTEXT)[2] = x; } // 06, 08008370
void set_context3(int32_t x) { ((int32_t *)CONTEXT)[3] = x; } // 07, 08008378
void set_readonly(void) {                                     // 08 to 0C, 08008380
    FAIL((const char *)0x08008470, (const char *)0x08008438, 26, 0);
}

static inline int16_t *stats(void) {
    uint8_t *players = PLAYERS;
    return (int16_t *)(players + players[0] * 28 + 12);
}
void set_hp(int32_t x) { // 0D, 08008390
    int16_t *s = stats();
    s[0] = s[1] < x ? s[1] : x < 0 ? 0 : x;
}
void set_hp_max(int32_t x) { // 0E, 080083BA
    int16_t *s = stats();
    s[1] = x;
    if (s[0] > (int16_t)x)
        s[0] = x;
}
void set_ki(int32_t x) { // 0F, 080083DC
    int16_t *s = stats();
    s[2] = s[3] < x ? s[3] : x < 0 ? 0 : x;
}
void set_ki_max(int32_t x) { // 10, 0800840A
    int16_t *s = stats();
    s[3] = x;
    if (s[2] > (int16_t)x)
        s[2] = s[3];
}
