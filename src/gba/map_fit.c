// Phase 51. map_finish_layers (08004B2E) on its original location. Same work as in
// src/gameplay/map.c, with the cycle cost of the ROM: called to each image, the function shifts
// the display as soon as its duration changes.
#include <stdint.h>
typedef uint32_t Word;

extern void call_r2(Word object, Word camera, Word method); // 080221DC: BX r2

void map_finish_layers(Word *layers, Word *camera) {
    for (int i = 0; i < 4; i++) {
        Word object = layers[i];
        Word table = *(Word *)object;
        call_r2(object, (Word)camera, *(Word *)(table + 8) + table);
    }
    Word x = camera[3], y = camera[4];
    camera[11] = x;
    camera[12] = y;
    camera[13]++;
}
