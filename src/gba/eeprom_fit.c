#include <stdint.h>

typedef struct {
    uint32_t bytes;
    uint16_t pages, wait;
    uint8_t bits;
} Config;

#define CONFIG (*(const Config *volatile *)0x03003918)
#define PORT ((volatile uint16_t *)0x0d000000)
#define TIMEOUT (*(volatile uint8_t *)0x030038a4)

extern void serial_dma(const volatile uint16_t *, volatile uint16_t *, unsigned);
extern void begin_timeout(const void *);
extern void end_timeout(void);

// Each half-word DMA carries a bit of low weight, high bit first.
uint32_t read_page(uint16_t page, uint16_t *dst) {
    uint16_t frame[68];
    if (page >= CONFIG->pages)
        return 0x80ff;
    unsigned bits = CONFIG->bits;
    uint16_t *p = frame + bits + 2;
    *p = 0;
    uint8_t i = 0;
    do {
        __asm__("" : "+l"(i));
        *--p = page;
        page >>= 1;
    } while (++i < CONFIG->bits);
    frame[0] = frame[1] = 1;
    serial_dma(frame, PORT, bits + 3);
    serial_dma(PORT, frame, 68);
    p = frame + 4;
    __asm__ volatile("nop");
    for (int i = 3; i >= 0; --i) {
        uint16_t value = 0;
        for (uint8_t j = 0; j < 16; ++j) {
            __asm__("" : "+l"(j));
            value = (value << 1) | (*p++ & 1);
        }
        dst[i] = value;
        __asm__ volatile(".rept 5\n nop\n .endr");
    }
    return 0;
}

uint32_t write_page(uint16_t page, const uint16_t *src) {
    uint16_t frame[81];
    if (page >= CONFIG->pages)
        return 0x80ff;
    unsigned bits = CONFIG->bits;
    uint16_t *p = frame + bits + 66;
    *p = 0;
    for (unsigned i = 0; i < 4; ++i) {
        unsigned value = src[i];
        __asm__ volatile(".rept 8\n nop\n .endr");
        for (unsigned j = 0; j < 16; ++j) {
            __asm__ volatile(".rept 3\n nop\n .endr");
            *--p = value;
            value >>= 1;
        }
    }
    // Both profiles have an even number of bits (6 or 14). branches restore the cost per
    // pair without exceeding the place before verify_page.
    for (unsigned i = 0; i < bits; i += 2) {
        *--p = page;
        page >>= 1;
        __asm__ volatile(".rept 4\n b 1f\n 1:\n .endr\n .rept 2\n nop\n .endr");
        *--p = page;
        page >>= 1;
    }
    frame[0] = 1;
    frame[1] = 0;
    __asm__ volatile("nop");
    serial_dma(frame, PORT, bits + 67);
    begin_timeout((const void *)0x087d6ecc);
    unsigned status = 0;
    while (!(*PORT & 1)) {
        if (TIMEOUT) {
            if (!(*PORT & 1))
                status = 0xc001;
            break;
        }
    }
    end_timeout();
    return status;
}

uint32_t verify_page(uint16_t page, const uint16_t *src) {
    uint16_t actual[4];
    if (page >= CONFIG->pages)
        return 0x80ff;
    read_page(page, actual);
    __asm__ volatile(".rept 3\n nop\n .endr");
    for (unsigned i = 0; i < 4; ++i) {
        __asm__ volatile(".rept 8\n nop\n .endr");
        if (src[i] != actual[i])
            return 0x8000;
    }
    return 0;
}

#define REG16(address) (*(volatile uint16_t *)(address))
#define IME REG16(0x04000208)
#define IE REG16(0x04000200)
#define WAITCNT REG16(0x04000204)
#define TIMER (*(volatile uint16_t *volatile *)0x030038a8)
#define TIMER_ID (*(volatile uint8_t *)0x030038a0)
#define SAVED_IME REG16(0x030038ac)

// 08021EFC. DMA addresses are programmed before the command word.
void serial_dma(const volatile uint16_t *src, volatile uint16_t *dst, unsigned count) {
    uint16_t ime = IME;
    IME = 0;
    WAITCNT = (WAITCNT & 0xf8ff) | CONFIG->wait;
    volatile uint32_t *dma = (volatile uint32_t *)0x040000d4;
    dma[0] = (uintptr_t)src;
    dma[1] = (uintptr_t)dst;
    __asm__ volatile(".rept 6\n nop\n .endr");
    dma[2] = 0x80000000u | (uint16_t)count;
    while (REG16(0x040000de) & 0x8000) {
    }
    IME = ime;
}

// 08021E30. L-interruption of the selected counter positions TIMEOUT.
void begin_timeout(const void *config) {
    const uint16_t *settings = config;
    SAVED_IME = IME;
    IME = 0;
    volatile uint16_t *timer = TIMER;
    timer[1] = 0;
    REG16(0x04000202) = 8u << TIMER_ID;
    IE |= 8u << TIMER_ID;
    TIMEOUT = 0;
    REG16(0x030038a2) = settings[0];
    timer[0] = settings[1];
    TIMER = timer + 1;
    timer[1] = settings[2];
    TIMER = timer;
    IME = 1;
}

// 08021EB8. The ROM disables the interruption of the meter and then restores IME.
void end_timeout(void) {
    volatile uint16_t *irq = &IE;
    __asm__("" : "+l"(irq));
    irq[4] = 0;
    volatile uint16_t *timer = TIMER;
    timer[0] = 0;
    TIMER = timer + 1;
    timer[1] = 0;
    TIMER = timer;
    irq[0] &= ~(8u << TIMER_ID);
    irq[4] = SAVED_IME;
}

// 08021D90. An unknown capacity still selects the 4kbit profile.
uint32_t select_eeprom(uint16_t kbits) {
    CONFIG = (const Config *)(kbits == 64 ? 0x087d6ec0u : 0x087d6eb4u);
    return kbits != 4 && kbits != 64;
}

// 08021DD4. The flag remains raised until the next start_timeout.
void timeout_tick(void) {
    if (REG16(0x030038a2) && --REG16(0x030038a2) == 0)
        TIMEOUT = 1;
}

// 08021DF8
uint32_t select_timer(uint8_t id, uintptr_t *handler) {
    if (id > 3)
        return 1;
    TIMER_ID = id;
    TIMER = (volatile uint16_t *)(0x04000100u + 4u * TIMER_ID);
    *handler = (uintptr_t)timeout_tick & ~1u;
    return 0;
}
