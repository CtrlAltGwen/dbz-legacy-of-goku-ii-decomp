#include <stdint.h>

// 080283A0. Modulo discount 65521 already available in the game.
extern uint32_t modulo(uint32_t value);

uint32_t save_checksum(const uint8_t *data, int length) {
    volatile int maximum = 5552;
    volatile int left = length;
    uint32_t a = 1, b = 0;
    // Initialize both batteries before the first length test.
    __asm__ volatile("" : "+l"(a), "+l"(b));
    while (length > 0) {
        int rem = left;
        volatile int *p = rem < maximum ? &left : &maximum;
        int n = *p;
        length = rem - n;
        left = length;
        while (n > 0) {
            a += *data;
            // An increment of pointer per byte as in the ROM.
            __asm__("" : "+l"(data) : "l"(a));
            data++;
            b += a;
            --n;
        }
        a = modulo(a);
        b = modulo(b);
    }
    return a | (b << 16);
}
