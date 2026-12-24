// ALFP 0 — party cards, visited locations and options.
#include "actor_types.h"

typedef uint8_t Byte;
typedef uint32_t Word;
typedef struct {
    Party party; // unknown[0] carries the indicators, [1.3] identify the map.
    Byte reserved[51], visited[121];
    Point16 position;
} Record;

typedef struct {
    Record slots[3];
    Stats *members[3][6];
} Saves;

_Static_assert(sizeof(Record) == 356 && sizeof(Saves) == 1140, "ALFP saves");
#define MAP ((Byte *)0x03000f0c)
#define EEPROM 0x0300389c
#define INIT CALL(void (*)(Record *), 0x08008bc9)
#define COPY CALL(void (*)(void *, const void *, unsigned), 0x08022359)
#define CHECK CALL(Word (*)(const void *, unsigned), 0x080219ef)
#define WRITE CALL(void (*)(Word, unsigned, const void *, unsigned), 0x08021975)
#define MODEL CALL(Word (*)(Word), 0x080061bd)

// 08008FD4. The position is truncated at 16 bits before calculating the sum.
void save_position(Record *r, const Point *point) {
    for (int i = 0; i < 3; ++i)
        r->party.unknown[i + 1] = MAP[i];
    r->position.x = point->x;
    r->position.y = point->y;
    r->party.unknown[0] |= 1;
    unsigned slot = *(Byte *)0x030010a8;
    struct {
        Record data;
        Word check;
    } page;
    INIT(&page.data);
    COPY(&page.data, r, sizeof(*r));
    page.check = CHECK(&page.data, sizeof(*r));
    WRITE(EEPROM, 16 + slot * sizeof(page), &page, sizeof(page));
}

Word restore_position(const Record *r) {
    COPY((void *)0x030010ac, r, sizeof(*r));
    return CALL(Word(*)(unsigned, unsigned), 0x080042f9)(r->party.unknown[1], r->party.unknown[2]);
}

void set_record_status(Record *r, int enabled) {
    Byte *flags = r->party.unknown;
    if (((*flags >> 1) & 1) == enabled)
        return;
    if (enabled) {
        *flags |= 2;
        int *status = CALL(int *(*)(int), 0x0801d539)(0);
        status[9] = -16;
        status[8] = 1;
        CALL(void (*)(Word, int *), 0x0801e0c9)(0x030013b0, status);
    } else {
        *flags &= ~2;
        CALL(void (*)(Word, int, int), 0x0801e61b)(0x030013b0, 18, 0);
    }
}

typedef struct {
    uint16_t key, bit;
} Place;
typedef struct {
    Word header[5];
    int count;
    const Place *places[];
} Area;
typedef struct {
    int count;
    const Area **areas;
} Atlas;

// The two bytes are contiguous, in the small-boutist order of the GBA. The group comparison and
// -O2 avoid delay in changing the card.
static __attribute__((optimize("O2"))) const Area *find_area(unsigned a, unsigned b,
                                                             unsigned *bit) {
    if ((a | b) > 255)
        return 0;
    unsigned key = a | (b << 8);
    const Atlas *atlas = (const Atlas *)0x08303af4;
    for (int i = 0; i < atlas->count; ++i) {
        const Area *area = atlas->areas[i];
        for (int j = 0; j < area->count; ++j) {
            const Place *p = area->places[j];
            if (p->key == key) {
                if (bit)
                    *bit = p->bit;
                return area;
            }
        }
    }
    return 0;
}

void mark_place(Record *r, unsigned a, unsigned b) {
    unsigned bit;
    if (find_area(a, b, &bit))
        r->visited[bit / 8] |= 1u << (bit % 8);
}

const Area *current_area(void) { return find_area(MAP[0], MAP[1], 0); }

int place_visited(const Record *r, unsigned a, unsigned b) {
    unsigned bit;
    return find_area(a, b, &bit) && (r->visited[bit / 8] & (1u << (bit % 8)));
}

#define CATALOG ((const Word(*)[13])0x086d4114)
int index_by_frame(Word frame) {
    for (int i = 0; i < 128; ++i)
        if (0x0803244c + CATALOG[i][12] * 24 == frame)
            return i;
    return -1;
}

int index_by_model(Word model) {
    for (int i = 0; i < 128; ++i)
        if (MODEL(CATALOG[i][10]) == model)
            return i;
    return -1;
}

// 08009224. Unused boxes in the directory retain their contents.
Saves *read_slots(Saves *s) {
    if (!s)
        s = CALL(Saves * (*)(unsigned), ALLOC)(sizeof(*s));
    if (!s)
        return 0;
    CALL(void (*)(Record *, Record *, unsigned, Word), 0x0802257d)
    (s->slots, s->slots + 3, sizeof(Record), 0x08026b45);
    for (int i = 0; i < 3; ++i) {
        Record *r = &s->slots[i];
        CALL(void (*)(Record *, int), 0x08008f41)(r, i);
        int n = 0;
        for (int j = 0; j < 6; ++j) {
            Stats *p = &r->party.roster[j];
            if (p->flags & 1)
                s->members[i][n++] = p;
        }
    }
    return s;
}

int slot_used(const Saves *s, int i) { return s->slots[i].party.unknown[0] & 1; }

int any_slot_used(const Saves *s) { return slot_used(s, 0) || slot_used(s, 1) || slot_used(s, 2); }

Word slot_location(const Saves *s, int i) {
    Word map = restore_position(&s->slots[i]);
    unsigned location = CALL(unsigned (*)(Word), 0x08004333)(map);
    return ((const Word(*)[5])0x086c9044)[location][*(Byte *)0x03001213];
}

int slot_count(const Saves *s, int i) {
    return slot_used(s, i) ? CALL(int (*)(const Party *), 0x08008da5)(&s->slots[i].party) : 0;
}

int member_bit0(const Saves *s, int i, int j) { return s->members[i][j]->flags & 1; }
int member_bit1(const Saves *s, int i, int j) { return (s->members[i][j]->flags >> 1) & 1; }

int slot_selection(const Saves *s, int i) {
    const Party *p = &s->slots[i].party;
    int n = 0;
    for (int j = 0; j < p->active; ++j)
        n += p->roster[j].flags & 1;
    return n;
}

Word member_model(const Saves *s, int i, int j) {
    return MODEL(((const Byte(*)[20])0x0802a4e8)[s->members[i][j]->unknown8][1]);
}

void select_member(Saves *s, int i, int n) {
    Party *p = &s->slots[i].party;
    for (int j = 0; j < 6; ++j)
        if ((p->roster[j].flags & 1) && --n < 0) {
            p->active = j;
            return;
        }
}

void erase_slot(Saves *s, int i) {
    INIT(&s->slots[i]);
    CALL(void (*)(Record *, int), 0x08008f91)(&s->slots[i], i);
}

// Options. The audio driver gets the entire value, the plug keeps low byte.
void option_effects(Byte *o, int value) {
    o[1] = value;
    CALL(void (*)(Word, int), 0x08020207)(0x03002c80, value);
}

void option_music(Byte *o, int value) {
    o[2] = value;
    CALL(void (*)(Word, int), 0x08020f79)(0x030026c8, value);
}

unsigned get_option(const Byte *o, unsigned i) { return i < 4 ? o[i] : 0; }

void put_option(Byte *o, unsigned i, int value) {
    if (i == 1)
        option_effects(o, value);
    else if (i == 2)
        option_music(o, value);
    else if (i < 4)
        o[i] = value;
}

typedef struct {
    Byte values[4];
    Word check;
} Options;
Word option_check(const Byte *o) { return CHECK(o, 4) + 0x12345678; }

int read_options(Byte *o) {
    Options page;
    CALL(void (*)(Word, Options *, int, unsigned), 0x080219d7)(EEPROM, &page, 0, sizeof(page));
    const Byte *v = page.values;
    int ok = option_check(v) == page.check && v[3] < 5 && v[0] <= 8 && v[2] <= 8 && v[1] <= 8;
    o[0] = ok ? v[0] : 4;
    o[1] = ok ? v[1] : 6;
    o[2] = ok ? v[2] : 4;
    o[3] = ok ? v[3] : 0;
    option_music(o, o[2]);
    option_effects(o, o[1]);
    return ok;
}

void write_options(const Byte *o) {
    Options page;
    for (int i = 0; i < 4; ++i)
        page.values[i] = o[i];
    page.check = option_check(o);
    WRITE(EEPROM, 0, &page, sizeof(page));
}
