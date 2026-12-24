// Floating calculation simple precision, on bits. L-original (float.s) reports the limit cases in
// the word 030038B4; these versions assume, like the game, that no signal n-y is requested.
#include <stdint.h>

#define STATUS (*(uint32_t *)0x030038b4)
enum { INVALID = 1, OVERFLOW = 4, UNDERFLOW = 8, INEXACT = 16 };
#define SIGN 0x80000000u
#define INFINITE 0x7f800000u

static int is_nan(uint32_t v) { return (v & ~SIGN) > INFINITE; }
static int is_signalling(uint32_t v) { return is_nan(v) && !(v & 0x400000); }

// 080286B8. Towards zero; out of bounds, the nearest terminal, and zero if not a number.
int32_t float_to_int(uint32_t v) {
    int shift = 158 - (int)(v >> 23 & 255);
    uint32_t whole = SIGN | v << 8;
    if (shift <= 0 && v != 0xcf000000) {
        STATUS |= INVALID;
        return is_nan(v) ? 0 : v & SIGN ? INT32_MIN : INT32_MAX;
    }
    whole = shift < 32 ? whole >> shift : 0;
    return v & SIGN ? -whole : whole;
}

static uint32_t mantissa(uint32_t v, int *exponent) {
    uint32_t m = v & 0x7fffff;
    *exponent = v >> 23 & 255;
    if (*exponent)
        return m | 0x800000;
    for (*exponent = 1; !(m & 0x800000); --*exponent)
        m <<= 1;
    return m;
}

// 08028724. Product rounded to the nearest, even in case of equality.
uint32_t float_multiply(uint32_t a, uint32_t b) {
    uint32_t sign = (a ^ b) & SIGN;
    if (is_nan(a) || is_nan(b)) {
        if (!is_signalling(a) && !is_signalling(b))
            return is_nan(a) ? a : b;
        STATUS |= INVALID;
        return 0x7fc00000 | (a & SIGN);
    }
    int zero = !(a << 1) || !(b << 1);
    if ((a & INFINITE) == INFINITE || (b & INFINITE) == INFINITE) {
        if (!zero)
            return sign | INFINITE;
        STATUS |= INVALID;
        return 0x7fc00000 | (a & SIGN);
    }
    if (zero)
        return sign;

    int ea, eb;
    uint64_t product = (uint64_t)mantissa(a, &ea) * mantissa(b, &eb) << 16; // 1 in bit 62 or 63
    int exponent = ea + eb - 126;
    if (!(product >> 63)) {
        product <<= 1;
        exponent--;
    }
    if (exponent >= 255) {
        STATUS |= OVERFLOW | INEXACT;
        return sign | INFINITE;
    }
    int drop = 40, tiny = exponent <= 0;
    // The result is the smallest normal number, after 24 bits: nothing to report.
    int reaches_normal = exponent == 0 && product >= 0xffffff8000000000ull;
    if (tiny) {
        drop += 1 - exponent;
        exponent = 0;
    }
    uint32_t kept = 0;
    uint64_t rest = 1, half = 2; // smaller than half the last bit
    if (drop < 64) {
        kept = product >> drop;
        rest = product << (64 - drop);
        half = 1ull << 63;
    } else if (drop == 64) {
        rest = product;
        half = 1ull << 63;
    }
    if (tiny && rest && !reaches_normal) {
        // The original rounds to 24 bits: only what the offset then loses is an overrun.
        uint32_t full = product >> 40;
        uint64_t below = product << 24;
        if (below > 1ull << 63 || (below == 1ull << 63 && (full & 1)))
            full++;
        int shift = drop - 40;
        STATUS |= INEXACT;
        if (shift > 23 || full & ((1u << shift) - 1))
            STATUS |= UNDERFLOW;
    }
    // The 1st head of `kept` adds to the exhibitor.
    uint32_t bits = tiny ? kept : ((uint32_t)(exponent - 1) << 23) + kept;
    if (rest > half || (rest == half && (kept & 1)))
        bits++;
    if (bits >= INFINITE)
        STATUS |= OVERFLOW | INEXACT;
    return sign | bits;
}
