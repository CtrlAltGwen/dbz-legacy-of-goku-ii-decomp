// ALFP 0 — constructors of global objects (called run_initiators) and end of programme, installed
// on site.
#include <stdint.h>

#define KEEP(value) __asm__ volatile("" : "+r"(value))
// The table is loaded before the object address and stays in r0, as in the
// original; run_initializers does nothing about it.
#define SET_TABLE(address, methods)                                                                \
    do {                                                                                           \
        table = methods;                                                                           \
        KEEP(table);                                                                               \
        *(volatile uint32_t *)(address) = table;                                                   \
    } while (0)

// 080239F8, 08023A08 and 08023A28. The global object receives its table of methods.
uint32_t init_080239f8(void) {
    uint32_t table;
    SET_TABLE(0x03000ef8, 0x08023d08);
    return table;
}

uint32_t init_08023a08(void) {
    uint32_t table;
    SET_TABLE(0x030013a8, 0x08024258);
    volatile uint32_t *second = (volatile uint32_t *)0x030021b0;
    KEEP(second);
    SET_TABLE(second, 0x080264a0);
    return table;
}

uint32_t init_08023a28(void) {
    uint32_t table;
    SET_TABLE(0x030022b8, 0x08023bd0);
    return table;
}

// 08023238. Response from the signal display: nothing more to do.
int program_end(void) { return 0; }
