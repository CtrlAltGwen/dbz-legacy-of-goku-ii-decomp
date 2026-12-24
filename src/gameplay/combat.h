#pragma once
#include <stdint.h>

typedef uint8_t Actor;
typedef struct {
    int32_t x, y;
} Point;
typedef struct {
    uint32_t direction, scale;
    const uint8_t *attack;
    Actor *source;
    int32_t result[3];
} Hit;

static inline __attribute__((always_inline)) uintptr_t method(const void *object, unsigned offset) {
    const uintptr_t *table = *(const uintptr_t *const *)object;
    return (uintptr_t)table + table[offset / 4];
}

typedef struct Rule Rule;
struct Rule {
    uintptr_t create;
    unsigned (*receive)(const Rule *, Actor *, Hit *);
    uintptr_t finish;
    uint32_t argument;
    const Rule *children[];
};

typedef struct {
    const Rule *action, *reaction;
} Behavior;
typedef struct {
    uintptr_t *instance;
    const Behavior *definition;
} Slot;
typedef struct {
    Actor *owner;
    int32_t depth;
    Slot stack[5];
    int32_t pending;
    uintptr_t *retired[];
} Controller;
