// Types, addresses and macros common to actors and the engine.
#pragma once
#include <stdint.h>
#include "player_stats.h"

typedef struct {
    int32_t left, top, right, bottom;
} Rect;
typedef struct {
    int32_t x, y;
} Point;
typedef struct {
    int16_t x, y;
} Point16;

// Animation image: signed offset, size, OAM attributes, pixels.
typedef struct {
    int8_t dx, dy;
    uint8_t width, height;
    uint32_t attributes;    // +4: attributes 0 and 1 of the OAM
    const uint32_t *pixels; // +8: null word then raw pixels, otherwise compressed
} Frame;

// Effect attached to an actor; the following effects form a chain.
typedef struct Effect {
    uintptr_t methods;
    struct Effect *next;
} Effect;

typedef struct Actor Actor;
struct Actor {
    uintptr_t methods;              // +0
    int32_t bottom;                 // +4 : bottom of the picture in the world
    uint8_t flags, pad9[3];         // +8: bits 4 and 5 = OAM priority
    uint16_t tile, tile_bytes;      // +12, +14
    uint8_t direction, pad17;       // +16
    uint16_t timer;                 // +18: images passed in the state
    uint16_t frame, pad22;          // +20
    void *state;                    // +24: current condition (methods object)
    void *motion;                   // +28
    const Frame *shown;             // +32: Last image uploaded
    const uint8_t *dictionary;      // +36: if not zero, pixels in second compressed format
    const uint8_t *remap;           // +40 : Index conversion table
    const uint8_t *base_dictionary; // +44 : dictionary of origin
    uintptr_t vram;                 // +48
    uintptr_t source;               // +52
    uint32_t bytes;                 // +56
    const Frame *current;           // +60
    int32_t screen_x, screen_y;     // +64, +68
    const uint8_t *sheet;           // +72: character profile (boxes in +12, animations)
    const Frame *const *animations; // +76: a list of images by direction
    uint8_t mapped[256];            // +80: dictionary after conversion
    Effect *child;                  // +336: current effect
    uint8_t size[4];                // +340: ground right-of-way, for can_stand
    int32_t x256, y256;             // +344, +348: position in 1/256 of pixel
    uint8_t strength, power, endurance, modifiers[2], pad357[3];
    int32_t vulnerable;             // +360
    int32_t neutral;                // +364: 1 after init_neutral
    int32_t hit_time;               // +368: Last damage displayed
    struct Number *hit_number;      // +372
    int32_t heal_time;              // +376
    struct Number *heal_number;     // +380
    void *controller;               // +384
    uint32_t form_timer;            // +388
    int32_t walk_speed, dash_speed; // +392, +396
    int32_t reset[4];               // +400: reset to zero at player creation
};
_Static_assert(__builtin_offsetof(Actor, sheet) == 72, "sheet");
_Static_assert(__builtin_offsetof(Actor, timer) == 18, "timer");
_Static_assert(__builtin_offsetof(Actor, child) == 336, "child");
_Static_assert(__builtin_offsetof(Actor, x256) == 344, "x256");
_Static_assert(__builtin_offsetof(Actor, vulnerable) == 360, "vulnerable");
_Static_assert(__builtin_offsetof(Actor, controller) == 384, "controller");

void release_actor(Actor *a);
void snap_box(Rect *out, const Actor *a);
Actor *create_walker(Actor *a, const uint8_t *sheet, const uint32_t *commands,
                     const Point16 *position);
void actor_point(Point *p, const Actor *a);

// Message received by method +36: type, rectangle, damage, transmitter.
typedef struct {
    uint8_t kind, pad[3]; // 0 or 2: touch actors
    Rect area;            // +4
    uint8_t damage[12];   // +20: read by roll_damage
    const Actor *sender;  // +32
    uint8_t reply[];      // +36: transmitted to method +56
} Message;

// Message 17: An actor is searching an area.
typedef struct {
    const Actor *sender;
    Rect area; // +4
} Probe;

// Message 20: List of visible actors, seven words per entry.
typedef struct {
    int32_t kind, direction;
    Rect screen;
    int32_t unused;
} Visible;
typedef struct {
    int32_t count;
    Visible entries[];
} VisibleList;

// The methods are arranged in offsets relative to the beginning of their table.
static inline uintptr_t method(const void *object, unsigned offset) {
    uintptr_t table = *(const uintptr_t *)object;
    return table + *(const int32_t *)(table + offset);
}
#define CALL(type, address) ((type)(address))
typedef void (*Void1)(void *);
typedef void (*Void2)(void *, uintptr_t);
typedef int (*Int1)(void *);
typedef int (*Int2)(void *, uintptr_t);
typedef int (*Int3)(void *, int, void *);
typedef void (*Box)(Rect *, const Actor *);

#define FREE 0x0801f5c1
#define ALLOC 0x0801f53d
#define ROLL_DAMAGE 0x0801452d
#define ACTOR_BOUNDS 0x0801519f
#define FIND_KIND 0x080091f5
#define RANDOM_BELOW 0x080218cd
#define PLAY_SOUND 0x0802014d
#define LEAVE_ATTACK 0x08012721
#define RESTING ((void *)0x03001388) // common waiting state
#define HIDE_SPRITE 0x0801e0b7
#define UNPACK 0x0801f845
#define UNPACK_PACKED 0x0801f86b

#define PLAYER_METHODS 0x08025ab4
#define ACTOR_METHODS 0x08025df8
#define STATES ((void *const *)0x0802ce7c)     // Player states by number
#define EVENTS (*(uint8_t *const *)0x0802ce6c) // 030013B0
#define CAMERA (*(const int32_t *const *)0x0802ce60)
#define PARTY (*(const uint8_t *const *)0x0802ce70) // active character, then 28 bytes
#define MEMBERS ((const uint8_t *)0x0802a4e8)       // 20 bytes per character
#define FOCUS (*(Actor **)0x03001390)               // active player
#define EFFECTS (*(void *const *)0x0802cdcc)        // 03001384
#define DMA3 ((volatile uint32_t *)0x040000d4)
