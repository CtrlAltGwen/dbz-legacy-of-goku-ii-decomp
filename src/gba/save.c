#include "dma.h"

typedef struct {
    uint32_t payload[89];
    uint32_t checksum;
} SaveRecord;

// 080219EE. Adler-32, in 5552 bytes.
uint32_t save_checksum(const uint8_t *data, int length) {
    uint32_t a = 1, b = 0;
    while (length > 0) {
        int count = length > 5552 ? 5552 : length;
        length -= count;
        while (count--) {
            a += *data++;
            b += a;
        }
        a %= 65521;
        b %= 65521;
    }
    return a | (b << 16);
}

// 08008BC8. Unwritten areas retain their contents.
void init_record(uint32_t *dst) {
    volatile Dma *dma = (volatile Dma *)0x040000d4;
    volatile uint16_t *zero = (volatile uint16_t *)0x03003910;
    uint8_t *bytes = (uint8_t *)dst;
    bytes[1] = 0;
    dst[2] = 0;
    bytes[0] = 3;

    // Six characters of 28 bytes.
    dma->source = 0x0802a868;
    dma->destination = (uint32_t)(bytes + 12);
    dma->count = 42;
    dma->control = 0x8400;

    // The 16-bit DMA ignores the low bit of destination +299.
    for (unsigned offset = 180; offset <= 299; offset += 119) {
        *zero = 0;
        dma->source = (uint32_t)zero;
        dma->destination = (uint32_t)(bytes + offset);
        dma->count = 25;
        dma->control = 0x8100;
    }
}

// Only the init-c variant redirects this entry to init_record.
typedef void (*Init)(void *);
typedef void (*Read)(void *, void *, unsigned, unsigned);
typedef void (*Write)(void *, unsigned, const void *, unsigned);

// 08008F40. The game initializes a default record in case of error.
void load_record(uint32_t *dst, unsigned slot) {
    SaveRecord record;
    ((Init)0x08008bc9)(&record);
    ((Read)0x080219d7)((void *)0x0300389c, &record, 16 + slot * 360, sizeof record);
    if (save_checksum((const uint8_t *)record.payload, 356) != record.checksum)
        ((Init)0x08008bc9)(dst);
    else
        for (unsigned i = 0; i < 89; ++i)
            dst[i] = record.payload[i];
}

// 08008F90. Data transport is carried by the ROM.
void store_record(const uint32_t *src, unsigned slot) {
    SaveRecord record;
    ((Init)0x08008bc9)(&record);
    for (unsigned i = 0; i < 89; ++i)
        record.payload[i] = src[i];
    record.checksum = save_checksum((const uint8_t *)record.payload, 356);
    ((Write)0x08021975)((void *)0x0300389c, 16 + slot * 360, &record, sizeof record);
}
