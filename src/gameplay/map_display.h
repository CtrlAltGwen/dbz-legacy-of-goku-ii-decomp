#pragma once
#include "actor_types.h"

// Display object 03000F30. The first 96 bytes are the camera of map.c; positions in 1/1024
// pixel.
typedef struct {
    int32_t angle;                    // +0: in 1/1024 steps, 256 steps per turn
    int32_t x, y;                     // +4
    int32_t left, top, right, bottom; // +12: screen in pixels
    int32_t draw_x, draw_y;           // +28: offset screen
    int32_t dx, dy;                   // +36
    int32_t last_left, last_top;      // +44
    int32_t frames;                   // +52
    int32_t matrix[6];                // +56
    const uint8_t *map;               // +80: card card, kind in +60
    int32_t width, height;            // +84
    uint16_t max_x, max_y;            // +92
    uint8_t alpha_b, alpha_a;
    uint16_t control; // +98 : DISPCNT
    uint16_t blend, pad102;
    int32_t suspended;        // +104: registers are no longer written
    uint32_t *grids[3];       // +108: 256 × 256 bits, one per 8 pixels box, raised if free
    int32_t layer_control[4]; // +120
} Display;
_Static_assert(sizeof(Display) == 136, "Display");
