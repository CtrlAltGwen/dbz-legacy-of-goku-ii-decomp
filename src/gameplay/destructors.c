// ALFP 0 — virtual destroyers and return to the base class table.
#include "actor_types.h"

#pragma GCC optimize("no-ipa-ra")
typedef uintptr_t Word;

static void finish(Word *o, int release) {
    if (release)
        CALL(Void1, FREE)(o);
}

#define BASE_DESTRUCTOR(name, table)                                                               \
    void dispose_##name(Word *o, int release) {                                                    \
        o[0] = table;                                                                              \
        finish(o, release);                                                                        \
    }                                                                                              \
    void reset_##name(Word *o) { o[0] = table; }

BASE_DESTRUCTOR(scene, 0x08023bd0)
BASE_DESTRUCTOR(64a0, 0x080264a0)
BASE_DESTRUCTOR(64c8, 0x080264c8)
BASE_DESTRUCTOR(4258, 0x08024258)
BASE_DESTRUCTOR(3d08, 0x08023d08)

void dispose_3ef4(Word *o, int release) {
    o[0] = 0x08023ef4;
    finish(o, release);
}

static void canvas(Word *p) { CALL(Void2, 0x0802135b)(p, 0); }

void dispose_canvas_08(Word *o, int release) {
    CALL(Void2, 0x0802135b)(o + 2, 0);
    o[0] = 0x08023bd0;
    if (release)
        CALL(Void1, FREE)(o);
}

void dispose_canvas_10(Word *o, int release) {
    canvas(o + 4);
    dispose_scene(o, release);
}

void dispose_canvas_50(Word *o, int release) {
    canvas(o + 20);
    dispose_scene(o, release);
}

void dispose_two_canvases(Word *o, int release) {
    canvas(o + 21);
    canvas(o + 7);
    dispose_scene(o, release);
}

// Three adjacent surfaces of 56 bytes, destroyed in reverse order.
static void three_canvases(Word *first) {
    canvas(first + 28);
    canvas(first + 14);
    canvas(first);
}

void dispose_canvases_10(Word *o, int release) {
    three_canvases(o + 4);
    dispose_scene(o, release);
}

void reset_canvases_0c(Word *o) {
    three_canvases(o + 3);
    reset_scene(o);
}

void dispose_canvases_0c(Word *o, int release) {
    reset_canvases_0c(o);
    finish(o, release);
}

void dispose_four_canvases(Word *o, int release) {
    canvas(o + 0x103);
    dispose_canvases_0c(o, release);
}

void reset_tiles(Word *o) {
    o[0] = 0x08023ecc;
    uint16_t tile = *(uint16_t *)(o + 3);
    if (tile != 0xffff)
        CALL(Void2, 0x0801de75)(EVENTS, tile);
    reset_64a0(o);
}

static void tile_canvas(Word *o, int release, unsigned index) {
    canvas(o + index);
    reset_tiles(o);
    finish(o, release);
}

void dispose_tile_canvas_7c(Word *o, int release) { tile_canvas(o, release, 31); }
void dispose_tile_canvas_10(Word *o, int release) { tile_canvas(o, release, 4); }
void dispose_tile_canvas_18(Word *o, int release) { tile_canvas(o, release, 6); }

void reset_callback(Word *o) {
    o[0] = 0x08026494;
    Word *child = (Word *)o[3];
    CALL(Void2, 0x080221db)(child, method(child, 0));
}

void dispose_callback(Word *o, int release) {
    reset_callback(o);
    finish(o, release);
}

void dispose_owner(Word *o, int release) {
    o[0] = 0x08024244;
    Word *child = (Word *)o[1];
    if (child)
        CALL(void (*)(void *, int, Word), 0x080221dd)(child, 1, method(child, 0));
    finish(o, release);
}

void dispose_derived_owner(Word *o, int release) {
    dispose_owner(o, 0);
    finish(o, release);
}

void dispose_player_scene(Word *o, int release) {
    CALL(Void1, 0x080159e9)((void *)o[3]);
    dispose_scene(o, release);
}

// The basic destroyer always receives zero to keep the storage.
#define DELEGATE(name, base)                                                                       \
    void dispose_##name(Word *o, int release) {                                                    \
        CALL(Void2, base)(o, 0);                                                                   \
        finish(o, release);                                                                        \
    }

DELEGATE(intro, 0x0800a1c5)
DELEGATE(path_effect, 0x080142a3)
DELEGATE(region_map, 0x0800ff0b)
DELEGATE(actor, 0x08014911)
DELEGATE(actor_resources, 0x0801460d)
DELEGATE(object_48, 0x0801889d)
DELEGATE(player, 0x08015803)

void reset_actor_base(Word *o) { CALL(Void2, 0x08014911)(o, 0); }

void dispose_actor_child(Word *o, int release) {
    Word *child = (Word *)o[88];
    if (child)
        CALL(Void2, 0x080221db)(child, method(child, 4));
    dispose_actor(o, release);
}
