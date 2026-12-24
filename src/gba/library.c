// ARM library of the original compiler, behind relays "bx pc" (08022250 to 08023370, 0802837C).
// Compiled for comparison: the game keeps the originals. Routines that return their results
// in indicators or in more than two registers are in library.s.
#include <stdint.h>

// Two records rendered: r0 at the bottom, r1 at the top.
static uint64_t pair(uint32_t r0, uint32_t r1) { return (uint64_t)r1 << 32 | r0; }

#define RAISE ((uint64_t(*)(int, int))0x08023118)

// 08022F0C, without relays used
uint64_t multiply_64(uint64_t a, uint64_t b) { return a * b; }

// 08022254
int64_t multiply_signed(int32_t a, int32_t b) { return (int64_t)a * b; }

static uint32_t shift_right(uint32_t v, unsigned n) { return n < 32 ? v >> n : 0; }
static uint32_t shift_left(uint32_t v, unsigned n) { return n < 32 ? v << n : 0; }

// 08022268; `n` from 0 to 63
int64_t shift_right_signed(uint32_t low, int32_t high, unsigned n) {
    if (n >= 32)
        return pair(high >> (n - 32), high >> 31);
    return pair(low >> n | shift_left(high, 32 - n), high >> n);
}

// 08023090
uint64_t shift_right_64(uint32_t low, uint32_t high, unsigned n) {
    if (n >= 32)
        return pair(shift_right(high, n - 32), 0);
    return pair(low >> n | shift_left(high, 32 - n), high >> n);
}

// 08022FDC
int64_t negate_64(uint64_t v) { return -v; }

static uint64_t divide(uint32_t divisor, uint32_t value) {
    uint32_t quotient = 0, rest = 0;
    for (int bit = 31; bit >= 0; bit--) {
        rest = rest << 1 | (value >> bit & 1);
        quotient <<= 1;
        if (rest >= divisor) {
            rest -= divisor;
            quotient |= 1;
        }
    }
    return pair(quotient, rest);
}

// 080224BC. Divider first; renders quotient, then the rest. Zero: signal 2, code 2.
uint64_t divide_unsigned(uint32_t divisor, uint32_t value) {
    return divisor ? divide(divisor, value) : RAISE(2, 2);
}

// 080223E4. The rest takes the sign of the value.
uint64_t divide_signed(int32_t divisor, int32_t value) {
    if (!divisor)
        return RAISE(2, 2);
    uint64_t r = divide(divisor < 0 ? -(uint32_t)divisor : (uint32_t)divisor,
                        value < 0 ? -(uint32_t)value : (uint32_t)value);
    uint32_t quotient = r, rest = r >> 32;
    if ((divisor ^ value) < 0)
        quotient = -quotient;
    if (value < 0)
        rest = -rest;
    return pair(quotient, rest);
}

// 08028380. Stay by 100, then quotient: the reverse order of the previous two.
uint64_t divide_by_100(int32_t value) {
    int32_t quotient = (int32_t)((int64_t)value * 0x51eb851f >> 37) - (value >> 31);
    return pair(value - 100 * quotient, quotient);
}

// 080222A4
void copy_bytes(uint8_t *to, const uint8_t *from, uint32_t size) {
    while (size--)
        *to++ = *from++;
}

// 080230BC, 08022F64
void clear_bytes(uint8_t *to, uint32_t size) {
    while (size--)
        *to++ = 0;
}

// 080223CC
void fill_bytes(uint8_t *to, int value, uint32_t size) {
    while (size--)
        *to++ = value;
}

// 08022FAC and 08022F4C, without relays used
uint32_t library_data(void) { return 0x030038b0; }
uint32_t library_data_4(void) { return library_data() + 4; }

// 08023118. Displays the signal by 080231B0, then stops the program if requested.
void raise_signal(int number, int detail) {
    if (((int (*)(int, int))0x08023bac)(number, detail))
        ((void (*)(void))0x08023240)();
}

// 08023374
void library_nothing(void) {}
