// 0801BA90, 08022F05, 0801FE84, 08022F02
#include "actor_types.h"

// Functions of the ROM render the hand by "pop {r0}, bx r0".
#pragma GCC optimize("no-ipa-ra")

#define ACTORS ((void *)0x030013b0) // Manager of actors
#define LANGUAGE (*(const uint8_t *)0x03001213)
#define TEXTS ((const char *const(*)[5])0x086c9044) // five languages per text

// 0801BA90. Re-establishes the hidden actor (+40) instead of the object to
// be broken, then destroys it.
void unmount_breakable(void *b) {
    void **target = (void **)((uint8_t *)b + 40);
    CALL(void (*)(void *, void *, void *), 0x0801e153)(ACTORS, b, *target);
    *target = 0;
    CALL(Void2, method(b, 0))(b, 1);
}

// 0801BD44. Clears the ten recent glyphs of a window (clear_fading dialogue.c). r0 is kept.
void *forget_glyphs(void *window) {
    uint8_t *glyph = (uint8_t *)window + 94;
    for (int i = 0; i < 10; i++)
        glyph[3 * i] = 0;
    return window;
}

// Sets of decoration, as in scenery.c.
typedef struct {
    Rect box;
    uint32_t attributes;  // +16
    uint16_t tile;        // +20
    uint8_t flags, shown; // +22, +23
} PieceKind;

typedef struct {
    uintptr_t methods;
    int32_t bottom; // +4
    uint8_t flags, pad9[3];
    uint16_t number, tile; // +12, +14: 0xffff when tiles are rendered
    int32_t shown;         // +16
    const PieceKind *kind; // +20
    Rect box;              // +24
} Piece;
_Static_assert(sizeof(Piece) == 40, "Piece");

typedef struct {
    uint8_t unknown[44];
    const uint32_t *image; // +44: format, then bytes
} PieceGroup;

static void take_group_tiles(Piece *p, const PieceGroup *group, uintptr_t load) {
    p->tile = CALL(int (*)(void *, unsigned), 0x0801dfbd)(ACTORS, group->image[1]);
    CALL(Void1, load)(p);
}

#define SCALED_LINK(p) (*(const PieceGroup *const *)((const uint8_t *)(p) + 68))
#define FLAT_LINK(p) (*(const PieceGroup *const *)((const uint8_t *)(p) + 40))
#define LOAD_SCALED 0x0801c9d9
#define LOAD_FLAT 0x0801d2d1

// 0801CA10. First piece of a group on scale: take its tiles and fill them.
void take_scaled_tiles(Piece *p) { take_group_tiles(p, SCALED_LINK(p), LOAD_SCALED); }

// 0801CA2C. First tile of the group, taken over if it had been returned.
int scaled_first_tile(Piece *p) {
    if (p->tile == 0xffff)
        take_group_tiles(p, SCALED_LINK(p), LOAD_SCALED);
    return p->tile;
}

// 0801D1C4. Common part of flat pieces, without link or tile.
Piece *create_flat_base(Piece *p, const PieceKind *kind, int number) {
    if (!p) {
        p = CALL(Piece * (*)(unsigned), ALLOC)(sizeof(Piece));
        if (!p)
            return 0;
    }
    p->methods = 0x08025b9c;
    p->kind = kind;
    p->box = kind->box;
    p->flags = kind->flags;
    p->bottom = kind->box.bottom;
    p->shown = kind->shown != 0;
    p->number = number;
    return p;
}

// 0801D308. Like 0801CA10, flat.
void take_flat_tiles(Piece *p) { take_group_tiles(p, FLAT_LINK(p), LOAD_FLAT); }

// 0801D324
int flat_first_tile(Piece *p) {
    if (p->tile == 0xffff)
        take_group_tiles(p, FLAT_LINK(p), LOAD_FLAT);
    return p->tile;
}

// Jauges, as in map_screen.c.
typedef struct {
    uint8_t sprite[16];
    uint8_t hp, pad17[3];    // +16
    uint8_t flash, pad21[3]; // +20
    const void *member;      // +24
    uintptr_t picture;       // +28
    int32_t speed, y;        // +32
} Status;
_Static_assert(sizeof(Status) == 40, "Status");

// 0801D52C. Forget what is displayed. r0 is kept.
Status *reset_status(Status *s) {
    s->hp = 255;
    s->flash = 0;
    s->member = 0;
    return s;
}

// 0801D580. Slides gauges: removed above -16, stopped at 8.
void slide_status(Status *s) {
    s->y += s->speed;
    if (s->y < -16) {
        CALL(void (*)(void *, void *), 0x0801e0db)(ACTORS, s);
    } else if (s->y > 8) {
        s->y = 8;
        s->speed = 0;
    }
}

// Small text, as in map_screen.c.
typedef struct {
    uint8_t sprite[12];
    uint16_t tile, tile_bytes; // +12
    uint8_t timer, pad17[3];   // +16
    int32_t text;              // +20
    uint8_t canvas[36];        // +24
    uint32_t pixels;           // +60
    uint32_t unknown64[3];
    uint32_t size; // +76
} Caption;
_Static_assert(sizeof(Caption) == 80, "Caption");

// 0801DBE0. Clear the canvas, write the text and send it into the tiles.
void render_caption(Caption *c) {
    CALL(void (*)(uint32_t, int, uint32_t), 0x080223c9)(c->pixels, 0, c->size);
    CALL(void (*)(void *, const char *), 0x0801fae7)(c->canvas, TEXTS[(uint16_t)c->text][LANGUAGE]);
    CALL(void (*)(void *, uint32_t), 0x08023b65)(c->canvas, c->tile * 32 + 0x06010000);
}

// 0801E80C. Width and height of a sprite based on its attributes OAM 0 and 1 (shape, size).
const Point *sprite_dimensions(uint32_t attributes) {
    return (const Point *)0x0802e8c0 + ((attributes >> 12 & 12) | attributes >> 30);
}

typedef struct {
    int32_t count;
    void *items[128];
} List;

// 0801E972. The actor returns his tiles (+28) and passes from assets (+4) to the waiting list
// (+0x40C). Absent from the assets, he gives the index -1 to 080269D4, as the ROM.
void suspend_actor(uint8_t *manager, void *actor) {
    List *actors = (List *)(manager + 4), *waiting = (List *)(manager + 0x40c);
    int index = -1;
    for (int i = 0; i < actors->count; i++)
        if (actors->items[i] == actor) {
            index = i;
            break;
        }
    CALL(Void1, method(actor, 28))(actor);
    CALL(void (*)(List *, int), 0x080269d5)(actors, index);
    int n = waiting->count++;
    waiting->items[n] = actor;
}

// Action zones, as in map_screen.c. The following constructors accept an
// object already allocated; the versions used by the cards (create_passage...) always allocate.
typedef struct {
    uintptr_t methods;
    int16_t left, top, right, bottom;
    uintptr_t source; // +12
} Zone;
_Static_assert(sizeof(Zone) == 16, "Zone");

typedef struct {
    uintptr_t create, source;
    int16_t left, top, right, bottom;
    uintptr_t data; // +16: direction (one byte), code or script
} ZoneEntry;

typedef struct {
    Zone zone;
    uint8_t direction, key; // +16
    const ZoneEntry *entry; // +20
} Passage;

typedef struct {
    Zone zone;
    uintptr_t code;     // +16
    int32_t context[4]; // +20
} ExpressionZone;

typedef struct {
    Zone zone;
    uint16_t result, pad18; // +16
    uintptr_t script;       // +20
} ScriptZone;

static void *place_zone(void *zone, const ZoneEntry *entry, unsigned bytes, uintptr_t methods) {
    Zone *z = zone;
    if (!z) {
        z = CALL(Zone * (*)(unsigned), ALLOC)(bytes);
        if (!z)
            return 0;
    }
    CALL(void (*)(Zone *, const ZoneEntry *), 0x08005f75)(z, entry);
    z->methods = methods;
    return z;
}

static Passage *finish_passage(Passage *p, const ZoneEntry *entry, unsigned direction,
                               uintptr_t keys) {
    p->entry = entry;
    p->direction = direction;
    p->key = ((const uint8_t *)keys)[direction];
    return p;
}

// 0801E9F0
Passage *init_passage(Passage *p, const ZoneEntry *entry) {
    p = place_zone(p, entry, sizeof(Passage), 0x080242c4);
    return p ? finish_passage(p, entry, (uint8_t)entry->data, 0x0802e928) : 0;
}

// 0801EAE0
ExpressionZone *init_expression_zone(ExpressionZone *z, const ZoneEntry *entry) {
    z = place_zone(z, entry, sizeof(ExpressionZone), 0x0802404c);
    if (!z)
        return 0;
    z->code = entry->data;
    for (int i = 0; i < 4; i++)
        z->context[i] = 0;
    return z;
}

// 0801EB68
ScriptZone *init_script_zone(ScriptZone *z, const ZoneEntry *entry) {
    z = place_zone(z, entry, sizeof(ScriptZone), 0x080242d0);
    if (!z)
        return 0;
    z->script = entry->data;
    z->result = 0;
    return z;
}

// 0801EC10
Zone *init_save_zone(Zone *z, const ZoneEntry *entry) {
    return place_zone(z, entry, sizeof(Zone), 0x08024058);
}

// 0801ED54
Zone *init_scene_zone(Zone *z, const ZoneEntry *entry) {
    return place_zone(z, entry, sizeof(Zone), 0x0802562c);
}

// 0801EE24
Passage *init_exit(Passage *p, const ZoneEntry *entry) {
    p = place_zone(p, entry, sizeof(Passage), 0x080245a0);
    return p ? finish_passage(p, entry, entry->data & 15, 0x0802e964) : 0;
}

// Sound voice, as in sound.c.
typedef struct {
    uint32_t unknown[4];
    uint8_t changes, mode, volume; // +16
    int8_t pan;                    // +19
    uint32_t unknown20[5];
    const void *sample; // +40
    void *owner;        // +44
    uint32_t pitch;     // +48
} Voice;
_Static_assert(__builtin_offsetof(Voice, pitch) == 48, "pitch");

// 080200A6. Prepares a voice at normal speed, all settings to apply. r0 is kept.
Voice *prepare_voice(Voice *v, const void *sample, int volume, int pan) {
    v->sample = sample;
    v->pitch = 0x4000;
    v->volume = volume;
    v->pan = pan;
    v->changes = 31;
    return v;
}

// 0801FE84 (mixture of a silent voice) and pairs of "bx lr" between 0802073C and 08020AB0.
void sound_nothing(void) {}

// 08022F02. End of formatting in memory: never error.
int format_finish(void) { return 0; }
