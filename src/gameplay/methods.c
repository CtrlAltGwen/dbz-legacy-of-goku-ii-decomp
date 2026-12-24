// ALFP 0 — virtual methods, release of neighbouring objects and utilities.
#include "actor_types.h"

#pragma GCC optimize("no-ipa-ra")
typedef uintptr_t Word;
typedef Word (*Dispatch)(void *, Word);
typedef Word (*DispatchArg)(void *, Word, Word);

Word method_identity(Word self) { return self; }
int method_true(void) { return 1; }
int method_false(void) { return 0; }
Word field_14(const Word *o) { return o[5]; }

Word dispatch_04(void *o) { return CALL(Dispatch, 0x080221db)(o, method(o, 4)); }
Word dispatch_2c(void *o) { return CALL(Dispatch, 0x080221db)(o, method(o, 44)); }
Word dispatch_1c(void *o, Word arg) { return CALL(DispatchArg, 0x080221dd)(o, arg, method(o, 28)); }

Word motion_call(void *, void *actor) {
    return CALL(DispatchArg, 0x080221dd)(actor, 0, method(actor, 40));
}

void motion_detach(void *, void *actor) { CALL(Void1, 0x08014d97)(actor); }

static void start_motion(void *actor, Word table) {
    Word *motion = CALL(Word * (*)(unsigned), ALLOC)(8);
    if (motion) {
        motion[0] = table;
        *(uint8_t *)(motion + 1) = 12;
    }
    CALL(Void2, 0x08014677)(actor, (Word)motion);
}

void motion_4a58(void *, void *actor) { start_motion(actor, 0x08024a58); }
void motion_4eb8(void *, void *actor) { start_motion(actor, 0x08024eb8); }

void free_instance(void *o) { CALL(Void1, FREE)(o); }

void delete_instance(void *o) {
    if (o)
        CALL(DispatchArg, 0x080221dd)(o, 1, method(o, 0));
}

static void release_child(Word address) {
    void *child = (void *)address;
    CALL(Dispatch, 0x080221db)(child, method(child, 12));
}

static void release_fixed(Word *o, Word table, int count) {
    if (!o)
        return;
    o[0] = table;
    for (int i = 0; i < count; ++i)
        release_child(o[2 + i]);
    free_instance(o);
}

void release_41e4(Word *o) { release_fixed(o, 0x080241e4, 1); }
void release_45c8(Word *o) { release_fixed(o, 0x080245c8, 1); }
void release_45f8(Word *o) { release_fixed(o, 0x080245f8, 2); }
void release_5014(Word *o) { release_fixed(o, 0x08025014, 1); }
void release_54c4(Word *o) { release_fixed(o, 0x080254c4, 2); }

// The signed meter precedes the pointers and can change during a reminder.
static void release_list(Word *o, Word table, int index) {
    if (!o)
        return;
    o[0] = table;
    for (int i = 0; i < (int)o[index]; ++i)
        release_child(o[index + 1 + i]);
    free_instance(o);
}

void release_4c8c(Word *o) { release_list(o, 0x08024c8c, 2); }
void release_54d4(Word *o) { release_list(o, 0x080254d4, 1); }

void grant_active_xp(const Word *o) {
    const uint8_t *party = PARTY;
    CALL(void (*)(const void *, unsigned, Word), 0x08008cfd)(party, *party, o[2]);
}

void rect_midpoint(Point *out, const Rect *r) {
    *out = (Point){(r->left + r->right) >> 1, (r->top + r->bottom) >> 1};
}

static const uint8_t *roster_row(const uint8_t *stats) { return MEMBERS + 20 * stats[8]; }

Word roster_name(const uint8_t *stats) {
    return CALL(Word(*)(int), 0x0801f361)(roster_row(stats)[2]);
}

Word roster_model(const uint8_t *stats) {
    return CALL(Word(*)(int), 0x080061bd)(roster_row(stats)[1]);
}

Word localized_row(unsigned row) {
    unsigned language = *(const uint8_t *)0x03001213;
    return ((const Word *)0x086c9044)[5 * row + language];
}

void erase_list_word(Word *list, unsigned index) {
    unsigned remaining = --list[0] - index;
    if (!remaining)
        return;
    // DMA3 copies the following words to the left, in ascending order.
    *(volatile Word *)0x040000d4 = (Word)(list + index + 2);
    *(volatile Word *)0x040000d8 = (Word)(list + index + 1);
    *(volatile uint16_t *)0x040000dc = remaining;
    *(volatile uint16_t *)0x040000de = 0x8400;
}

void add_to_gauge(int16_t *gauge, int amount) {
    int sum = gauge[0] + amount;
    gauge[0] = sum > gauge[1] ? gauge[1] : sum;
}

Word *fixed_from_float(Word *out, Word bits) {
    Word scaled = CALL(Word(*)(Word, Word), 0x08028721)(bits, 0x43800000);
    *out = CALL(Word(*)(Word), 0x080286b5)(scaled);
    return out;
}

Word *new_point_motion(Word *o, const Point *point) {
    if (!o)
        o = CALL(Word * (*)(unsigned), ALLOC)(24);
    if (o) {
        o[1] = o[2] = o[3] = 0;
        o[0] = 0x08024f30;
        *(Point *)(o + 4) = *point;
    }
    return o;
}

Word *new_palette_fade(Word *o, Word duration) {
    if (!o)
        o = CALL(Word * (*)(unsigned), ALLOC)(0x40c);
    if (o) {
        CALL(Void1, 0x08010ffd)(o);
        o[0] = 0x08025444;
        o[0x101] = 0;
        o[0x102] = duration;
    }
    return o;
}
