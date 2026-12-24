// ALFP 0 — coin rule 08000158, next to apply_hit (combat.c).
#include "combat.h"

// 08000158. The actor +60 method receives a fraction (argument on 65536) of the gross damage.
unsigned apply_hit_fraction(const Rule *rule, Actor *actor, Hit *hit) {
    if (!hit->scale)
        return 0;
    typedef void (*Receive)(Actor *, uint32_t);
    Receive receive = (Receive)method(actor, 60);
    receive(actor, rule->argument * hit->result[1] >> 16);
    return 0;
}
