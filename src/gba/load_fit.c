#include <stdint.h>

extern void init_record(void *);
extern void read_storage(void *, void *, uint32_t, uint32_t);
extern uint32_t save_checksum(const uint8_t *, int);
extern void copy_block(void *, void *, uint32_t);
extern void *const storage;

void load_record(void *dst, uint32_t slot) {
    // Same battery frame as 08008F40, including eight reserve bytes.
    uint32_t record[92];
    uint32_t *buf = record;
    __asm__("" : "+l"(buf));
    init_record(record);
    uint32_t stride = 360;
    // Keep the Thumb multiplication to calculate the block address.
    __asm__("" : "+l"(stride));
    read_storage(storage, buf, 16 + stride * slot, 360);
    if (save_checksum((const uint8_t *)record, 356) == buf[89])
        copy_block(dst, buf, 356);
    else
        init_record(dst);
}
