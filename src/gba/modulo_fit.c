#include <stdint.h>

// 080283A4. The game enters in ARM by bx pc at 080283A0. The last operand of the
// multiplications determines their duration on ARM7.
uint32_t modulo(uint32_t value) {
    uint32_t low, high;
    __asm__("umull %0,%1,%2,%3" : "=&r"(low), "=&r"(high) : "r"(0x80078071u), "r"(value));
    uint32_t quotient = high >> 15;
    __asm__("mla %0,%1,%2,%0" : "+r"(value) : "r"(-65521u), "r"(quotient));
    return value;
}
