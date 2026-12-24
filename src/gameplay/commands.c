#include <stdint.h>

typedef uint32_t Word;
typedef struct {
    int16_t hp, hp_max, ki, ki_max;
    uint8_t form, selected;
    uint8_t rest[14], commands[4];
} Record;

static int enabled(void) { return *(volatile Word *)0x03000f18 != 0; }

static void transition(uint8_t *actor, Word state) {
    typedef void (*Change)(uint8_t *, Word);
    Word table = *(Word *)actor;
    ((Change)(table + *(Word *)(table + 40)))(actor, state);
}

// The trigger thresholds and immediate flows are distinct.
#define TECHNIQUE(id, minimum, cost, state)                                                        \
    unsigned ready_##id(Record *s) { return enabled() && s->ki >= minimum; }                       \
    void start_##id(Record *s, uint8_t *actor) {                                                   \
        s->ki -= cost;                                                                             \
        transition(actor, state);                                                                  \
    }

TECHNIQUE(0, 20, 10, 46)
TECHNIQUE(1, 6, 6, 47)
TECHNIQUE(2, 2, 2, 34)
TECHNIQUE(3, 12, 2, 48)
TECHNIQUE(4, 4, 4, 45)

static unsigned form_flags(Record *s) { return ((const uint8_t *)0x0802a4e8)[20 * s->form]; }

// 0801749E, 0801746C and 080174E8.
unsigned can_transform(Record *s) {
    unsigned flags = form_flags(s);
    if (flags & 2)
        return 0;
    if (flags & 1)
        return 1;
    return enabled() && !*(volatile Word *)0x030010b4 && s->ki >= 10;
}

void transform_11(Record *s, uint8_t *actor) { transition(actor, form_flags(s) & 1 ? 36 : 37); }

void transform_12(Record *s, uint8_t *actor) { transition(actor, form_flags(s) & 1 ? 36 : 35); }

// 08011FF2
typedef struct {
    Word assets[2];
    unsigned (*ready)(Record *);
    void (*start)(Record *, uint8_t *);
} Command;

void use_command(uint8_t *actor) {
    unsigned index = *(volatile uint8_t *)0x030010ac;
    Record *s = &((Record *)0x030010b8)[index];
    const Command *cmd = &((const Command *)0x0802a76c)[s->commands[s->selected]];
    if (cmd->ready(s))
        cmd->start(s, actor);
    else {
        typedef void (*Sound)(Word, Word, Word, Word);
        ((Sound)0x0802014d)(0x03002c80, 0x084b873c, 64, 0);
    }
}

// 0801E61A. Command A uses event 3 for interactions.
Word first_response(Word manager, Word event, Word argument) {
    typedef Word (*Handler)(Word, Word, Word);
    for (unsigned group = 0; group < 2; ++group) {
        volatile Word *list = (volatile Word *)(manager + (group ? 0x40c : 4));
        for (Word i = list[0]; i; --i) {
            Word object = list[i];
            Word table = *(Word *)object;
            Handler handle = (Handler)(table + *(Word *)(table + 36));
            Word result = handle(object, event, argument);
            if (result)
                return result;
        }
    }
    return 0;
}

// 080218AC. The operations are carried out modulo 2^32.
Word next_random(void) {
    volatile Word *state = (volatile Word *)0x03003890;
    Word a = state[0], b = state[1];
    a = (a + 0x02cbbc71u) ^ b;
    b = ((b << 3 | b >> 29) + 0x0632d80fu) ^ a;
    state[1] = b;
    state[0] = a;
    return a - b;
}

Word random_below(Word limit) { return ((next_random() & 65535) * limit) >> 16; }
Word random_test(Word threshold) { return (next_random() & 65535) < threshold; }

// 0801452C. Signed and unsigned offsets follow Thumb instructions.
void roll_damage(const uint8_t *target, Word *hit) {
    const Word *attack = (const Word *)hit[2];
    const uint8_t *source = (const uint8_t *)hit[3];
    unsigned kind = (*(const uint8_t *)attack != 0);
    Word stat = source[0x160 + kind];
    Word critical = kind ? 0 : random_test(164 * stat);
    hit[4] = critical;
    Word power = attack[1] * (1 + critical);
    Word scaled = (int32_t)((128u - target[0x162]) * power) >> 7;
    Word curve = (int32_t)(((26 * stat - 701) * stat + 115618) * stat) >> 8;
    Word varied = ((256 + random_below(26)) * scaled) >> 8;
    Word amount = (varied * curve) >> 18;
    hit[5] = (int32_t)(hit[1] * amount) >> 10;
    hit[6] = (int32_t)(hit[5] * target[0x163 + kind]) >> 7;
}

static Record *active_record(void) {
    return &((Record *)0x030010b8)[*(volatile uint8_t *)0x030010ac];
}

// 08015844
unsigned take_damage(uint8_t *actor, int32_t *result) {
    if (!result[2])
        return 0;
    ((void (*)(uint8_t *, int32_t *))0x0801444f)(actor, result);
    Record *s = active_record();
    s->hp = s->hp < result[2] ? 0 : s->hp - result[2];
    if (s->hp)
        return 0;
    *(Word *)(actor + 0x168) = 0;
    transition(actor, 33);
    Word *timer = ((Word * (*)(Word))0x0801f53d)(8);
    if (timer) {
        timer[1] = 200;
        timer[0] = 0x08023f00;
    }
    volatile Word *queue = (volatile Word *)0x030019c0;
    Word n = queue[0]++;
    queue[n + 1] = (Word)timer;
    return 1;
}

// 08015922
void heal_player(uint8_t *actor, int amount) {
    ((void (*)(uint8_t *, int))0x080144d3)(actor, amount);
    Record *s = active_record();
    int next = s->hp + amount;
    s->hp = next > s->hp_max ? s->hp_max : next;
}

// 08014E2C. PV local opponent and notification of defeat.
unsigned enemy_damage(uint8_t *actor, int32_t *result) {
    int32_t *hp = (int32_t *)(actor + 0x188);
    if (!*hp)
        return 1;
    ((void (*)(uint8_t *, int32_t *))0x0801444f)(actor, result);
    *hp -= result[2];
    if (*hp > 0)
        return 0;
    *hp = 0;
    ((Word(*)(Word, Word, uint8_t *))0x0801e5b7)(0x030013b0, 15, actor);
    Word *definition = *(Word **)(actor + 0x180);
    Word *callback = (Word *)definition[5];
    ((void (*)(Word *, uint8_t *))callback[2])(callback, actor);
    return 1;
}

// 08014E7A. The gain is placed in the queue of delayed events.
void queue_reward(uint8_t *actor) {
    int32_t amount = **(int32_t **)(actor + 0x180);
    if (!amount)
        return;
    if (amount > 5) {
        const int32_t *levels = (const int32_t *)0x0802a6a0;
        unsigned level = ((Word(*)(Record *))0x08008a95)(active_record());
        if (level == 50)
            return;
        int32_t span = levels[level] - levels[level - 1];
        if (amount < span / 128)
            amount = span / 128;
        if (amount > span / 2)
            amount = span / 2;
    }
    Word *reward = ((Word * (*)(Word))0x0801f53d)(12);
    if (reward) {
        reward[0] = 0x08024a6c;
        reward[1] = 1;
        reward[2] = amount;
    }
    volatile Word *queue = (volatile Word *)0x030019c0;
    Word n = queue[0]++;
    queue[n + 1] = (Word)reward;
}
