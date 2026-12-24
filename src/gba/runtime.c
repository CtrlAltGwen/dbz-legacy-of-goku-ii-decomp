// Adapted from the ALGP routines of src/ui/text.c and src/gba/runtime.c.
#include "dma.h"

void dma_wait(volatile Dma *channel) {
    while (channel->control & 0x8000u) {
    }
}

// The ROM also programs the channel for a zero size. Callers must provide a positive
// multiple width size.
static inline void transfer(volatile Dma *channel, uint32_t dst, uint32_t src, unsigned bytes,
                            unsigned width) {
    do {
        unsigned chunk = bytes < 4096 ? bytes : 4096;
        channel->source = src;
        channel->destination = dst;
        channel->count = chunk / width;
        channel->control = width == 4 ? 0x8400 : 0x8000;
        dst += chunk;
        src += chunk;
        bytes -= chunk;
    } while (bytes);
}

void dma_copy_halves(volatile Dma *channel, uint32_t dst, uint32_t src, unsigned bytes) {
    transfer(channel, dst, src, bytes, 2);
}

void dma_copy_words(volatile Dma *channel, uint32_t dst, uint32_t src, unsigned bytes) {
    transfer(channel, dst, src, bytes, 4);
}

// Aligned addresses, blocks without cover.
void copy_block(uint8_t *dst, const uint8_t *src, unsigned bytes) {
    while (bytes--)
        *dst++ = *src++;
}

unsigned string_length(const uint8_t *text) {
    unsigned length = 0;
    while (text[length])
        ++length;
    return length;
}

// ROM Convention: quotient in r0 and remains in r1.
uint64_t unsigned_div10(uint32_t value) { return (value / 10u) | ((uint64_t)(value % 10u) << 32); }
