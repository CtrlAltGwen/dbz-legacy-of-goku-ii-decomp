#include <stdint.h>

// 08017170. The table at 0802D738 gives access to the flag at 03000F18.
extern volatile uint32_t *const globals[];

unsigned ready_2(const int16_t *record) {
    if (__builtin_expect(!globals[2][3], 1))
        return 0;
    return record[2] >= 2;
}

// 080221DC contains bx r2. The method receives the actor and the new state.
extern void call_r2(void *actor, uint32_t state, uintptr_t method);

void start_2(int16_t *record, uint32_t **actor) {
    record[2] -= 2;
    // Finish the flow before re-use r0 for the actor.
    __asm__ volatile("" : "+l"(actor) : : "memory");
    uint32_t *table = *actor;
    call_r2(actor, 34, (uintptr_t)table + table[10]);
}
