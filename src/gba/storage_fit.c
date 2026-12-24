#include "dma.h"

// Both references to the service table share the literal at 08021A44.
extern uint8_t *const mirror;
extern void *volatile services[], *volatile services_after[];
extern void stop_timer(void *);
extern void restart_timer(void *);
extern uint16_t program_page(uint32_t page, const uint8_t *src);

#define DMA ((volatile Dma *)0x040000d4)
#define IE (*(volatile uint16_t *)0x04000200)

// The caller provides positive size and aligned addresses. Truncated THRS at
// 16 bits without additional offsets.
static inline void transfer(void *dst, const void *src, unsigned size) {
    DMA->source = (uintptr_t)src;
    DMA->destination = (uintptr_t)dst;
    __asm__ volatile("strh %1, %0" : "=m"(DMA->count) : "l"(size >> 2));
    unsigned control = 33;
    __asm__("lsl %0, %0, #10" : "+l"(control) : : "cc");
    __asm__ volatile("strh %1, %0" : "=m"(DMA->control) : "l"(control) : "memory");
}

// 08021974. The scriptures are on pages of eight bytes.
void write_storage(const unsigned *device, int offset, const uint8_t *src, int size) {
    if (!*device)
        return;
    transfer(mirror + offset, src, size);
    stop_timer(services[1]);
    volatile unsigned saved_ie = IE;
    IE = 0x2040;
    for (int i = 0; i < size; i += 8) {
        unsigned page = (offset + i) >> 3;
        __asm__("" : "+l"(page));
        program_page((uint16_t)page, src + i);
    }
    __asm__ volatile("strh %1, %0" : "=m"(IE) : "l"(saved_ie));
    restart_timer(services_after[1]);
}

// 080219D6. The reading uses the mirror in RAM directly.
void read_storage(void *device, void *dst, int offset, unsigned size) {
    (void)device;
    transfer(dst, mirror + offset, size);
}
