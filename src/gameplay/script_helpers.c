// ALFP 0. Player resolution, script life and group progression.
#include "player_stats.h"

typedef uint32_t Word;
#define AT(a) (*(Word *)(a))
#define PLAYER AT(0x03001390)
#define GROUP (*(Party *const *)0x0802a110)
#define FORMS ((const uint8_t(*)[20])0x0802a4e8)
#define ALLOC ((void *(*)(unsigned))0x0801f53d)
#define RANDOM ((Word(*)(Word))0x080218cd)
#define LEVEL ((int (*)(Stats *))0x08008a95)
#define BROADCAST ((void (*)(Word, Word, Word))0x0801e5b7)

// 080061BC. 0 is the player, 1 to 6 is the cards, 7 and more are the models.
Word script_model(int id) {
    if (!id && PLAYER)
        return AT(PLAYER + 72);
    if (id < 7) {
        Party *p = GROUP;
        int n = id ? id - 1 : p->active;
        return ((Word(*)(Stats *))0x080268ed)(&p->roster[n]);
    }
    return ((const Word *)0x08692e68)[id - 7];
}

// 08006208
Word script_actor(int id) {
    if (!id && PLAYER)
        return PLAYER;
    return ((Word(*)(Word, Word, Word))0x0801e61b)(AT(0x0802a0f4), 5, script_model(id));
}

typedef struct {
    Word commands;
    uint16_t *result;
    uint16_t index, padding;
    Word point[2], context, active;
} Script;
_Static_assert(sizeof(Script) == 28, "ALFP script");

// 080086BC. The word to +10 is left intact.
Script *script_init(Script *s, Word commands, uint16_t *result, const Word *point, Word context) {
    if (!s)
        s = ALLOC(sizeof(*s));
    if (!s)
        return 0;
    s->commands = commands;
    s->result = result;
    s->point[0] = point[0];
    s->point[1] = point[1];
    s->active = 0;
    s->context = context;
    AT(0x030010a0) = 0;
    s->index = *result;
    AT(0x030010a4) = 1;
    BROADCAST(AT(0x0802a4b4), 13, 0);
    return s;
}

// 0800870A
void script_dispose(Script *s, int release) {
    AT(0x030010a4) = 0;
    BROADCAST(AT(0x0802a4b4), 14, 0);
    if (release)
        ((void (*)(Script *))0x0801f5c1)(s);
}

// 08008B04. Even if the only command available is the one already selected, the counter returns
// to it after a turn and the result is zero.
int next_command(Stats *s) {
    unsigned before = s->selected;
    if (!(s->flags & 0x78))
        return 0;
    do
        s->selected = (s->selected + 1) & 3;
    while (!(s->flags & (8u << s->selected)));
    return before != s->selected;
}

// 08008B3C. L-byte at +8 is an index in the shape table.
void select_form(Stats *s, int id) {
    for (unsigned i = 0; i < 22; ++i) {
        if (FORMS[i][1] == id) {
            s->unknown8 = i;
            return;
        }
    }
    ((void (*)(Word, Word, int, int))0x0801fd29)(0x08008b90, 0x08008b74, 461, 0);
}

typedef struct {
    uint16_t low, high;
} Growth;

// 08008C12. The ceiling of 100 in fixed point 8.8 occurs after truncation.
void grow_stat(const Growth *g, unsigned levels, uint16_t *value) {
    unsigned bonus = RANDOM((g->high - g->low + 1u) * levels);
    uint16_t next = *value + levels * g->low + bonus;
    *value = next > 25600 ? 25600 : next;
}

// 08008C44
void grow_player(Party *p, unsigned id, int from, int to) {
    Stats *s = &p->roster[id];
    unsigned a = s->strength >> 8, b = s->power >> 8, c = s->endurance >> 8;
    const Growth *g = (const Growth *)0x0802a910 + 3 * id;
    grow_stat(g, to - from, &s->strength);
    grow_stat(g + 1, to - from, &s->power);
    grow_stat(g + 2, to - from, &s->endurance);
    for (int level = from; level < to; ++level) {
        unsigned rate = 0xe14 + RANDOM(0x51f);
        int hp = s->hp.maximum;
        s->hp.current = s->hp.maximum = hp + ((hp * rate) >> 16);
        s->ki.current = s->ki.maximum = s->ki.maximum + RANDOM(3) + 2;
    }
    uint8_t *delta = (uint8_t *)0x0300103d;
    delta[0] = (s->strength >> 8) - a;
    delta[1] = (s->power >> 8) - b;
    delta[2] = (s->endurance >> 8) - c;
}

// 08008CFC
void award_experience(Party *p, unsigned id, int xp) {
    Stats *s = &p->roster[id];
    if (!s->hp.current)
        return;
    int before = LEVEL(s);
    s->experience += xp;
    int after = LEVEL(s);
    if (before == after)
        return;
    grow_player(p, id, before, after);
    Script script;
    uint16_t result = 0;
    script_init(&script, 0x086eb548, &result, (const Word *)0x0802a860, 0);
    ((void (*)(Word, Word, int, int))0x0802014d)(AT(0x0802a850) + 0x5c4, 0x084b879c, 64, 0);
    Word *scene = ALLOC(8);
    if (scene) {
        scene[0] = 0x08024314;
        scene[1] = (Word)&script;
    }
    ((void (*)(Word *))0x0801f7a5)(scene);
    if (PLAYER)
        ((void (*)(Word))0x08015787)(PLAYER);
    BROADCAST(AT(0x0802a858), 21, 0);
    ((void (*)(Word))0x080043eb)(AT(0x0802a85c));
    script_dispose(&script, 0);
}

static int count_flag(const Party *p, unsigned bit) {
    int count = 0;
    for (unsigned i = 0; i < 6; ++i)
        count += (p->roster[i].flags >> bit) & 1;
    return count;
}

int party_count_bit0(const Party *p) { return count_flag(p, 0); } // 08008DA4
int party_count_bit1(const Party *p) { return count_flag(p, 1); } // 08008DC2

static inline uint8_t *flag_byte(uint8_t *record, int index) { return record + 180 + (index >> 3); }
static inline unsigned mask(int index) { return 1u << (index & 7); }

int party_flag(uint8_t *p, int i) { return !!(*flag_byte(p, i) & mask(i)); } // 08008DE6
void party_set(uint8_t *p, int i) { *flag_byte(p, i) |= mask(i); }           // 08008E02
void party_clear(uint8_t *p, int i) { *flag_byte(p, i) &= ~mask(i); }        // 08008E18
void party_toggle(uint8_t *p, int i) { *flag_byte(p, i) ^= mask(i); }        // 08008E2E

// 08008E78
void revert_inactive(Party *p) {
    for (unsigned i = 0; i < 6; ++i) {
        if (i == p->active)
            continue;
        uint8_t *form = &p->roster[i].unknown8;
        if (FORMS[*form][0] & 1)
            *form = FORMS[*form][5];
    }
}

// 08008EAA. Immediate condition, indicator test or expression program.
int script_condition(Word code) {
    uint8_t *p = *(uint8_t *const *)0x0802a854;
    unsigned index = code & 0xffff;
    unsigned kind = code >> 16;
    if (kind == 0)
        return !code;
    if (kind <= 3) {
        int set = party_flag(p, index);
        if (kind == 3 && set)
            party_clear(p, index);
        return kind == 2 ? !set : set;
    }
    int32_t stack[22];
    stack[0] = stack[17] = 0;
    ((void (*)(int32_t *, Word, Word))0x08008309)(stack, code, 0);
    return stack[1] != 0;
}

// 08008F34
Word party_checksum(const void *p) { return ((Word(*)(const void *, int))0x080219ef)(p, 356); }
