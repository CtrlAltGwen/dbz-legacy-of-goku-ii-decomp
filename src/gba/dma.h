#pragma once
#include <stdint.h>

typedef struct {
    uint32_t source, destination;
    uint16_t count, control;
} Dma;
