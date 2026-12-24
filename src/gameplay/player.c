#include "player_stats.h"

static void restore(Gauge *g, int rate) {
    int next = g->current + ((g->maximum * rate) >> 16);
    g->current = next < g->maximum ? next : g->maximum;
}

// 08013518. Call via table at 08024490, input +4.
void regenerate(uint32_t unused, uint8_t *actor) {
    (void)unused;
    Party *party = (Party *)0x030010ac;
    uint32_t *timer = (uint32_t *)(actor + 0x184);
    if (party->countdown)
        --party->countdown;
    *timer += 110;
    if (*timer < 65536)
        return;
    restore(&party->roster[party->active].ki, 0x7ae);
    for (unsigned i = 0; i < 6; ++i) {
        if (i == party->active)
            continue;
        restore(&party->roster[i].ki, 0xccd);
        restore(&party->roster[i].hp, 0xccd);
    }
    *timer &= 0xffff;
}

// ALFP 0. The table starts at level 1, for 0 XP.
static const int32_t *const xp = (const int32_t *)0x0802a6a0;

// 08008A94
unsigned player_level(const Stats *s) {
    unsigned level = 50;
    while (s->experience < xp[level - 1])
        --level; // without limit: a negative experience reads before the table
    return level;
}

// 08008AB0
int32_t xp_remaining(const Stats *s) {
    unsigned level = player_level(s);
    return level == 50 ? 0 : xp[level] - s->experience;
}

// 08008ADA, 08008AEA, 08008AF6
int32_t xp_progress(const Stats *s, unsigned level) { return s->experience - xp[level - 1]; }

int32_t xp_threshold(unsigned level) { return xp[level - 1]; }

void set_level(Stats *s, unsigned level) { s->experience = xp[level - 1]; }

// 080134C8. The gauges in the menu also read these three bytes.
void init_player(uint32_t unused, uint8_t *actor) {
    (void)unused;
    Party *party = (Party *)0x030010ac;
    Stats *s = &party->roster[party->active];
    actor[0x160] = s->strength >> 8;
    actor[0x161] = s->power >> 8;
    actor[0x162] = s->endurance >> 8;
    actor[0x163] = actor[0x164] = 128;
    *(uint32_t *)(actor + 0x188) = 320;
    *(uint32_t *)(actor + 0x18c) = 640;
    *(uint32_t *)(actor + 0x184) = 0;
}
