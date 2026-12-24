// Compact versions of dialogue.c for the four Thumb ALFP locations. The grouped readings and
// the two writings on one byte preserve access to the bus.
#include <stdint.h>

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
_Static_assert(sizeof(Text) == 36, "Text");

extern void *allocate(unsigned);
extern void dispatch(Text *, unsigned, int32_t *, uintptr_t);

// 0801FA3C
Text *init_text(Text *t, const uint16_t *font, const Rect *clip) {
    if (!t && !(t = allocate(sizeof *t)))
        return t;
    Rect *dst = &t->clip;
    __asm__ volatile("ldmia %0!, {r1,r2,r3}\n"
                     "stmia %1!, {r1,r2,r3}\n"
                     "ldmia %0!, {r3}\n"
                     "stmia %1!, {r3}\n"
                     "sub %0, #16"
                     : "+&l"(clip), "+l"(dst)
                     :
                     : "r1", "r2", "r3", "cc", "memory");
    t->font = font;
    ((volatile Text *)t)->align = 0;
    ((volatile Text *)t)->line_height = 0;
    register int x __asm__("r2"), y __asm__("r3");
    __asm__ volatile("ldmia %0!, {%1,%2}" : "+&l"(clip), "=l"(x), "=l"(y) : : "memory");
    t->x = x;
    t->y = y + 12;
    return t;
}

// 0801FABA
int glyph_width(const Text *t, unsigned c) { return t->font[t->font[c]] + 1; }

// 0801FC92
void draw_glyph(Text *t, unsigned c) {
    int32_t position[2] = {t->x, t->y - 12};
    dispatch(t, c, position, t->draw);
}

// 0801FAC8
void draw_chars(Text *t, const unsigned char *s, unsigned n, int32_t *position) {
    do
        dispatch(t, *s++, position, t->draw);
    while (--n);
}

// The loops in -O1 keep the cast in a register between two letters. Section dedicated to keeping
// the offsets of the four previous bodies.
#define WIDTH_FUNC __attribute__((section(".widths"), optimize("O1", "no-ivopts")))

// 0801FA70
WIDTH_FUNC int text_width_n(const Text *t, const unsigned char *s, unsigned n) {
    int width = 0;
    while (n--)
        width += t->font[t->font[*s++]] + 1;
    return width;
}

// 0801FA96
WIDTH_FUNC int text_width(const Text *t, const unsigned char *s) {
    int width = 0;
    while (*s)
        width += t->font[t->font[*s++]] + 1;
    return width;
}
