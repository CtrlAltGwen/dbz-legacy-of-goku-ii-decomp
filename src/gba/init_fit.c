#include <stdint.h>

typedef struct {
    uint32_t source, destination, command;
} DmaWords;

// In place version of 08008BC8. The first two bytes are written together.
void init_record_fit(void *dst) {
    volatile DmaWords *dma = (volatile DmaWords *)0x040000d4;
    volatile uint16_t *zero = (volatile uint16_t *)0x03003910;
    uint8_t *bytes = dst;
    *(uint16_t *)dst = 3;
    ((uint32_t *)dst)[2] = 0;

    // One word program the length and control of each transfer.
    dma->source = 0x0802a868;
    dma->destination = (uint32_t)(bytes + 12);
    dma->command = 0x8400002a;

    bytes += 180;
    // Keep the intermediate pointer in a low Thumb registry.
    __asm__("" : "+l"(bytes));
    *zero = 0;
    dma->source = (uint32_t)zero;
    dma->destination = (uint32_t)bytes;
    dma->command = 0x81000019;

    *zero = 0;
    dma->source = (uint32_t)zero;
    dma->destination = (uint32_t)(bytes + 119);
    dma->command = 0x81000019;
}
