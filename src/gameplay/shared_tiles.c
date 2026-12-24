// Tiles shared between several objects, counted per user. 080264D4.
#include "actor_types.h"

typedef struct {
    uint8_t users, unused;
    int16_t tile;
} SharedTile;
_Static_assert(sizeof(SharedTile) == 4, "SharedTile");

// 080264D4. The first user reserves the tiles and copies the image;
// the following are only counted. In the absence of space, the number is -1 and
// the copy leaves anyway, 32 bytes before the tiles of the objects.
void acquire_shared_tiles(SharedTile *t, const void *image, unsigned bytes) {
    if (t->users++)
        return;
    t->tile = CALL(int (*)(void *, unsigned), 0x0801dfbd)((void *)0x030013b0, bytes);
    DMA3[0] = (uintptr_t)image;
    DMA3[1] = 0x06010000 + t->tile * 32;
    DMA3[2] = 0x84000000 | (bytes >> 2 & 0xffff);
}
