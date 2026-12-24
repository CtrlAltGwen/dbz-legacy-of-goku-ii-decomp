#ifndef KI_PLAYER_STATS_H
#define KI_PLAYER_STATS_H

#include <stdint.h>

typedef struct {
    int16_t current, maximum;
} Gauge;

typedef struct {
    Gauge hp, ki;
    uint8_t unknown8, selected;
    uint16_t strength, power, endurance;
    int32_t experience;
    uint32_t flags;
    uint8_t other[4];
} Stats;

typedef struct {
    uint8_t active;
    uint8_t unknown[7];
    uint32_t countdown;
    Stats roster[6];
} Party;

_Static_assert(sizeof(Stats) == 28, "ALFP character record");

#endif
