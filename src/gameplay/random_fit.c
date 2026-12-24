// Compact variant of commands.c. The fixed link state to 03003890.
#include <stdint.h>
typedef uint32_t Word;
extern volatile Word state[2];

__attribute__((noinline)) Word next_random(void) {
    Word a = state[0], b = state[1];
    a = (a + 0x02cbbc71u) ^ b;
    Word low = b << 3;
    // Keep both offsets instead of a rotation by register.
    __asm__("" : "+l"(low));
    b = ((low | b >> 29) + 0x0632d80fu) ^ a;
    state[1] = b;
    state[0] = a;
    return a - b;
}

Word random_below(Word limit) { return ((next_random() & 65535) * limit) >> 16; }
