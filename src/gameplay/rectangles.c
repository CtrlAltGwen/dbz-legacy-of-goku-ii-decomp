// Rectangles (left, top, right, bottom), from 08028470 to 08028507.
#include "actor_types.h"

// Keep a value in his registry: otherwise, CCG will rearrange the copies.
#define KEEP(value) __asm__ volatile("" : "+r"(value))
// Copy by groups of four registers (ldmia, stmia), as the original compiler.
#define COPY_RECT(to, from)                                                                        \
    do {                                                                                           \
        register int c1 __asm__("r1") = (from)->left, c2 __asm__("r2") = (from)->top;              \
        register int c3 __asm__("r3") = (from)->right, c4 __asm__("r5") = (from)->bottom;          \
        __asm__("" : "+r"(c1), "+r"(c2), "+r"(c3), "+r"(c4));                                      \
        (to)->left = c1;                                                                           \
        (to)->top = c2;                                                                            \
        (to)->right = c3;                                                                          \
        (to)->bottom = c4;                                                                         \
    } while (0)

// 08028470. Common part of `a` and `b`; `out` may be one of both.
__attribute__((optimize("O2", "no-schedule-insns2", "no-gcse"))) void
rect_common(Rect *out, const Rect *a, const Rect *b) {
    Rect r;
    Rect *copy = &r;
    KEEP(copy);
    COPY_RECT(copy, b);
    if (r.left < a->left)
        r.left = a->left;
    if (r.top < a->top)
        r.top = a->top;
    if (r.right > a->right)
        r.right = a->right;
    if (r.bottom > a->bottom)
        r.bottom = a->bottom;
    register Rect *to __asm__("r6") = out;
    KEEP(to);
    copy = &r + 1;
    __asm__ volatile("" : "+r"(copy) : : "memory");
    copy--;
    KEEP(copy);
    COPY_RECT(to, copy);
}

// 080284B4. Expands the rectangle to the point.
void rect_include(Rect *r, const Point *p) {
    if (r->left > p->x)
        r->left = p->x;
    if (r->top > p->y)
        r->top = p->y;
    if (r->right < p->x)
        r->right = p->x;
    if (r->bottom < p->y)
        r->bottom = p->y;
}

// 080284E0. True if both overlap; a common edge is not enough.
int rects_overlap(const Rect *a, const Rect *b) {
    return a->left < b->right && b->left < a->right && a->top < b->bottom && b->top < a->bottom;
}
