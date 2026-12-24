#include <stdint.h>

// ALFP 0 constructors, in the order of locations of 08023A38. The numeric names correspond to the
// original Thumb input addresses. Keep a single base pointer per field group on ARM7TDMI.
static inline uintptr_t base_address(uintptr_t addr) {
    __asm__("" : "+l"(addr));
    return addr;
}

#define WORD(addr) (*(volatile uint32_t *)(addr))
#define BYTE(addr) (*(volatile uint8_t *)(addr))
#define TABLE(name, addr, table)                                                                   \
    void name(void) { WORD(addr) = table; }
#define PAIR(name, addr, a, b)                                                                     \
    void name(void) {                                                                              \
        uintptr_t p = base_address(addr);                                                          \
        WORD(p) = a;                                                                               \
        WORD(p + 4) = b;                                                                           \
    }

static inline __attribute__((always_inline)) void group(uintptr_t base, uintptr_t table,
                                                        const uint8_t values[4]) {
    base = base_address(base);
#pragma GCC unroll 4
    for (unsigned i = 0; i < 4; ++i) {
        WORD(base + 8 * i) = table;
        BYTE(base + 8 * i + 4) = values[i];
    }
    // Three calls, two cycles per NOP to set the boot to ALFP.
    __asm__ volatile("nop" ::: "memory");
}

TABLE(init_0802338c, 0x03000e7c, 0x08025034)
TABLE(init_0802339c, 0x03000e80, 0x08024e3c)
PAIR(init_080233ac, 0x03000e84, 0x08025f2c, 0x080254b4)
PAIR(init_080233c8, 0x03000e8c, 0x08025664, 0x08024c7c)
PAIR(init_080233e4, 0x03000e94, 0x08025974, 0x08024e5c)
PAIR(init_08023400, 0x03000e9c, 0x080243d0, 0x080249c4)
TABLE(init_0802341c, 0x03000ea4, 0x08024204)
TABLE(init_0802342c, 0x03000ea8, 0x08024e6c)
PAIR(init_0802343c, 0x03000eac, 0x080240bc, 0x080245e8)
TABLE(init_08023458, 0x03000eb4, 0x080243f0)
TABLE(init_08023468, 0x03000eb8, 0x08023e80)
TABLE(init_08023478, 0x03000ebc, 0x080249f4)
TABLE(init_08023488, 0x03000ec0, 0x08024224)
TABLE(init_08023498, 0x03000ec4, 0x08024234)
TABLE(init_080234a8, 0x03000ec8, 0x0802409c)
TABLE(init_080234b8, 0x03000ecc, 0x08023e90)

void init_080234c8(void) {
    uintptr_t base = base_address(0x03000ed0);
    BYTE(base + 4) = 6;
    WORD(base + 0) = 0x08024a40;
}

void init_080234dc(void) {
    uintptr_t base = base_address(0x03000ed8);
    WORD(base + 0) = 0x08025690;
    WORD(base + 4) = 0x0802505c;
    WORD(base + 8) = 0x08024410;
}

PAIR(init_08023500, 0x03000ee4, 0x08025b88, 0x08025024)
TABLE(init_0802351c, 0x03000eec, 0x08024c9c)
TABLE(init_0802352c, 0x03000ef0, 0x080261cc)
TABLE(init_0802353c, 0x03000ef4, 0x08023ea0)
TABLE(init_0802354c, 0x03000ef8, 0x08024f54)

void init_0802355c(void) {
    uintptr_t base = base_address(0x03000f1c);
    WORD(base + 0) = 0;
    WORD(base + 4) = 0;
    WORD(base + 8) = 0;
    WORD(base + 12) = 0;
}

void init_08023570(void) {
    typedef void (*InitArray)(uintptr_t, uintptr_t, unsigned, uintptr_t);
    ((InitArray)0x0802257d)(0x03000f68, 0x03000f80, 8, 0x08026b35);
}

TABLE(init_0802358c, 0x03000fb8, 0x00000000)
TABLE(init_08023598, 0x03001068, 0x08025f28)
TABLE(init_080235a8, 0x03001070, 0x08024cac)
TABLE(init_080235b8, 0x03001084, 0x08024a14)
TABLE(init_080235c8, 0x0300109c, 0x080254e4)

void init_080235d8(void) { ((void (*)(uintptr_t))0x08008bc9)(0x030010ac); }

TABLE(init_080235e8, 0x03001228, 0x08024e7c)
TABLE(init_080235f8, 0x0300122c, 0x080263d0)
TABLE(init_08023608, 0x03001230, 0x08024608)
TABLE(init_08023618, 0x03001234, 0x08024cb0)
TABLE(init_08023628, 0x03001238, 0x08024e90)
TABLE(init_08023638, 0x0300123c, 0x0802461c)
TABLE(init_08023648, 0x03001240, 0x08024cc4)
TABLE(init_08023658, 0x03001244, 0x08026040)
TABLE(init_08023668, 0x03001248, 0x08025268)
TABLE(init_08023678, 0x0300124c, 0x08024420)
TABLE(init_08023688, 0x03001250, 0x080254e8)

void init_08023698(void) { group(0x03001254, 0x08025678, (const uint8_t[]){6, 7, 8, 10}); }

void init_080236c8(void) {
    uintptr_t base = base_address(0x03001278);
    WORD(base + 32) = 0x08025f40;
    WORD(base + 0) = 0x08025d80;
    WORD(base + 4) = 0x08025b74;
    WORD(base + 8) = 0x080256a4;
    WORD(base + 12) = 0x08025d6c;
    WORD(base + 16) = 0x08026058;
    WORD(base + 20) = 0x08025988;
    WORD(base + 40) = 0x080262e0;
    BYTE(base + 56) = 6;
    WORD(base + 52) = 0x08026230;
    BYTE(base + 68) = 7;
    WORD(base + 64) = 0x08026230;
    BYTE(base + 80) = 8;
    WORD(base + 76) = 0x08026230;
    BYTE(base + 92) = 18;
    WORD(base + 88) = 0x08026230;
    WORD(base + 24) = 0x08026380;
}

// Player states, including four techniques 45 to 48.
void init_08023754(void) {
    uintptr_t base = 0x030012dc;
    WORD(base + 20) = 0x08026208;
    WORD(base + 0) = 0x08025b5c;
    WORD(base + 4) = 0x0802625c;
    WORD(base + 8) = 0x080261a0;
    WORD(base + 52) = 0x0802621c;
    WORD(base + 28) = 0x08025d58;
    WORD(base + 36) = 0x08026308;
    WORD(base + 64) = 0x08026178;
    WORD(base + 12) = 0x08026248;
    WORD(base + 76) = 0x08026430;
    WORD(base + 16) = 0x080261b8;
    WORD(base + 44) = 0x0802618c;
}

TABLE(init_080237d8, 0x03001334, 0x08025b48)
TABLE(init_080237e8, 0x03001338, 0x08024630)
TABLE(init_080237f8, 0x0300133c, 0x08024cd8)
PAIR(init_08023808, 0x03001340, 0x0802599c, 0x08024ea4)
TABLE(init_08023824, 0x03001348, 0x08024434)
TABLE(init_08023834, 0x0300134c, 0x080259b0)
TABLE(init_08023844, 0x03001350, 0x08024cf0)
PAIR(init_08023854, 0x03001354, 0x08025048, 0x08025d30)
TABLE(init_08023870, 0x0300135c, 0x08024a2c)
PAIR(init_08023880, 0x03001360, 0x08025b34, 0x0802636c)
PAIR(init_0802389c, 0x03001368, 0x08026274, 0x00000000)

void init_080238b0(void) {
    uintptr_t base = base_address(0x03001370);
    WORD(base + 0) = 0x08024490;
    WORD(base + 4) = 0x080252fc;
    WORD(base + 8) = 0x0802571c;
    WORD(base + 12) = 0x08025104;
    WORD(base + 16) = 0x08024f64;
}

TABLE(init_080238e8, 0x03001388, 0x08024644)

// Manager's meters and file effects.
void init_080238f8(void) {
    WORD(0x030013b4) = 0;
    WORD(0x030015b8) = 0;
    WORD(0x030017bc) = 0;
    WORD(0x030019c0) = 0;
    WORD(0x03001fa8) = 0;
    WORD(0x030021b0) = 0x08023bec;
    WORD(0x030013ac) = 0;
    WORD(0x030013a8) = 0x08023ebc;
}

TABLE(init_08023944, 0x030021bc, 0x00000000)
TABLE(init_08023950, 0x0300224c, 0x080242dc)

void init_08023960(void) { group(0x03002250, 0x08025638, (const uint8_t[]){1, 0, 2, 3}); }

TABLE(init_08023994, 0x03002270, 0x080245ac)
TABLE(init_080239a4, 0x03002274, 0x08023d94)

void init_080239b4(void) { group(0x03002278, 0x08024e30, (const uint8_t[]){64, 128, 32, 16}); }

TABLE(init_080239e8, 0x030022b8, 0x08023cec)
