#include <stdint.h>

// The cursor and active command occupy offsets 8 and 24.
typedef struct {
    uintptr_t *commands;
    uint16_t *result;
    uint16_t index;
    uint8_t pad[14];
    uintptr_t *volatile active;
} Script;
typedef struct {
    uint16_t next;
    uint8_t kind;
} Command;

// Thumb gateways of the engine for indirect calls.
extern int call0(void *, uintptr_t);
extern void *call1(void *, uintptr_t, uintptr_t);

static inline uintptr_t method(uintptr_t *p, unsigned slot) {
    uintptr_t *table = (uintptr_t *)*p;
    return *p + table[slot];
}

static inline __attribute__((always_inline)) void destroy(Script *s) {
    uintptr_t *p = s->active;
    if (p)
        call1(p, 1, method(p, 0));
    s->active = 0;
}

// 0800872E. A call updates an active command or chains the immediate commands until
// the first wait or the end of the script.
int run_script(Script *s) {
    uintptr_t *factories = (uintptr_t *)0x0802a4b8;
    for (;;) {
        if (s->active) {
            uintptr_t *p = s->active;
            if (call0(p, method(p, 2)))
                destroy(s);
            return 0;
        }
        for (;;) {
            uintptr_t entry = s->commands[s->index];
            if (!(entry >> 16)) {
                s->index = entry;
                if (!*(volatile uint32_t *)0x030010a0)
                    *s->result = entry;
                return 1;
            }
            const Command *command = (const Command *)entry;
            s->index = command->next;
            uintptr_t *p = call1(s, entry, factories[command->kind]);
            s->active = p;
            if (call0(p, method(p, 1)))
                break;
            destroy(s);
        }
    }
}

typedef struct {
    uint32_t header[3];
    const uint16_t *font;
} Text;
typedef struct {
    const unsigned char *start, *end;
    int width, last;
} Line;

// 0801FCAC. The empty barriers separate the back-to-line and back-to-page tests. The last space
// and its width remain in r5/r7 to restore the two fields to multiple writing.
__attribute__((section(".layout"))) void layout_line(const Text *t, const unsigned char *s, int max,
                                                     volatile Line *line) {
    for (;;) {
        unsigned c = *s;
        if (!c) {
            line->last = 1;
            break;
        }
        if (c != 32) {
            __asm__ volatile("" : "+l"(c));
            if (c != 10) {
                __asm__ volatile("" : "+l"(c));
                if (c != 11)
                    break;
            }
        }
        ++s;
    }
    line->start = s;
    line->end = s;
    line->last = 0;
    line->width = 0;
    register const unsigned char *space __asm__("r5") = 0;
    register int space_width __asm__("r7") = 0;
    for (;;) {
        __asm__ volatile("" : "+l"(space), "+l"(space_width));
        const unsigned char *p = line->end;
        unsigned c = *p;
        if (!c) {
            line->last = 1;
            return;
        }
        if (c == 32) {
            space = p;
            space_width = line->width;
        } else {
            if (c == 10)
                return;
            if (c == 11) {
                line->last = 1;
                return;
            }
        }
        int width = t->font[t->font[c]];
        __asm__ volatile("" : "+l"(width) : : "memory");
        width += 1 + line->width;
        line->width = width;
        if (width > max) {
            if (space) {
                line->end = space;
                line->width = space_width;
            }
            return;
        }
        line->end = p + 1;
    }
}

// 0800890A. The +180 method indicates whether the window should be removed.
typedef struct {
    uintptr_t table;
    uintptr_t *window;
} Speech;
extern void remove_window(uintptr_t manager, uintptr_t *window);
extern void finish_window(uintptr_t manager);

__attribute__((section(".speech"))) int update_speech(Speech *s) {
    uintptr_t *window = s->window;
    if (!call0(window, window[45]))
        return 0;
    const volatile uintptr_t *globals = (const volatile uintptr_t *)0x0802a4c8;
    remove_window(globals[2], s->window);
    finish_window(globals[2]);
    return 1;
}
