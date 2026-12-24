#include <stdint.h>

typedef uint32_t Word;
extern Word call_r3(Word object, Word event, Word arg, Word method);

// Both lists are run in reverse order. Each object returns zero to continue or the response
// that interrupts the course.
#define RESPOND(list)                                                                              \
    do {                                                                                           \
        Word object = (list)[i + 1];                                                               \
        Word table = *(Word *)object;                                                              \
        Word result = call_r3(object, event, arg, table + *(Word *)(table + 36));                  \
        if (__builtin_expect(result != 0, 0))                                                      \
            return result;                                                                         \
    } while (--i >= 0)

Word first_response(Word manager, Word event, Word arg) {
    int i = *(int *)(manager + 4) - 1;
    if (__builtin_expect(i >= 0, 1)) {
        Word *volatile first = (Word *)(manager + 4);
        RESPOND(first);
    }
    Word offset = 0x40c;
    __asm__("" : "+l"(offset));
    Word *second = (Word *)(manager + offset);
    i = second[0] - 1;
    if (__builtin_expect(i >= 0, 1))
        RESPOND(second);
    // Keep one exit path for both lists exhausted.
    __asm__ volatile("" : : : "memory");
    return 0;
}
