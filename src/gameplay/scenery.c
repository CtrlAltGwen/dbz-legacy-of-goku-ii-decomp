// Phase 52B. Sets of sprite, scale or flat decoration, two-choice panel, pallet melt and fixed
// image on screen.
#include "actor_types.h"

#define RESERVE_TILES 0x0801dfbd // (manager, bytes): tile number
#define RELEASE_TILES 0x0801de75 // (manager, tile)
#define COPY_TILES 0x0801f8c3    // (DMA3, destination, source, bytes)
#define DIVIDE 0x080223e1        // (Divisor, dividend)
#define VRAM_TILES 0x06010000
#define WORLD (*(const int32_t *const *)0x0802dfb4) // 03000F30
#define NO_TILE 0xffff

// Common header of sprites, as in actor.c.
typedef struct {
    uintptr_t methods;
    int32_t bottom; // +4
    uint8_t flags, pad9[3];
    uint16_t tile, tile_bytes; // +12, +14
} Sprite;
_Static_assert(sizeof(Sprite) == 16, "Sprite");

static int reserve_tiles(void *const *pool, unsigned bytes) {
    return CALL(int (*)(void *, unsigned), RESERVE_TILES)(*pool, bytes);
}

static void copy_tiles(int tile, const void *source, unsigned bytes) {
    CALL(void (*)(uintptr_t, uintptr_t, const void *, unsigned), COPY_TILES)
    (0x040000d4, VRAM_TILES + tile * 32, source, bytes);
}

static uint32_t at_point(uint32_t attributes, int32_t x, int32_t y) {
    return attributes | ((uint32_t)x << 23 >> 7) | (uint8_t)y;
}

// Priority (Bit 4 and 5 of the flags) and tile of the second word OAM.
static uint32_t second_word(uint32_t old, unsigned flags, unsigned tile) {
    return (old & ~0xfffu) | ((flags & 0x30) << 6) | (tile & 0x3ff);
}

// Sheet of a song, the same as PatchKind in actor.c.
typedef struct {
    Rect box;             // +0: in the map
    uint32_t attributes;  // +16
    uint16_t tile;        // +20: from the first tile of the group
    uint8_t flags, shown; // +22, +23
} PieceKind;
_Static_assert(sizeof(PieceKind) == 24, "PieceKind");

typedef struct {
    uint32_t packing, bytes; // pixels after
} PieceImage;

// Group of pieces of a map; the first carries the tiles of the others.
typedef struct {
    uint8_t unknown[36];
    int32_t count;           // +36
    const PieceKind *kinds;  // +40
    const PieceImage *image; // +44
} PieceGroup;

typedef struct {
    uintptr_t methods;
    int32_t bottom; // +4
    uint8_t flags, pad9[3];
    uint16_t number, tile; // +12, +14: NO_TILE tile when rendered
    int32_t shown;         // +16
    const PieceKind *kind; // +20
    Rect box;              // +24
} Piece;
_Static_assert(sizeof(Piece) == 40, "Piece");

// The first one is linked to his group, the other to the first.
typedef struct FlatPiece {
    Piece piece;
    union {
        const PieceGroup *group;
        struct FlatPiece *first;
    } link; // +40
} FlatPiece;
_Static_assert(sizeof(FlatPiece) == 44, "FlatPiece");

// Piece reduced according to its distance.
typedef struct ScaledPiece {
    Piece piece;
    int32_t width, height;      // +40
    int32_t x, y;               // +48 : middle and low, in the map
    int32_t screen_x, screen_y; // +56
    int32_t scale;              // +64 : 1024 = real size
    union {
        const PieceGroup *group;
        struct ScaledPiece *first;
    } link; // +68
} ScaledPiece;
_Static_assert(sizeof(ScaledPiece) == 72, "ScaledPiece");

static void init_piece(Piece *p, const PieceKind *kind, int number) {
    p->kind = kind;
    p->box = kind->box;
    p->flags = kind->flags;
    p->bottom = kind->box.bottom;
    p->shown = kind->shown != 0;
    p->number = number;
}

// 0801C9D8 and 0801D2D0, at the offset of the link.
static void load_piece(const Piece *p, const PieceGroup *group) {
    void *pixels = CALL(void *(*)(unsigned), ALLOC)(group->image->bytes);
    CALL(void (*)(const void *, void *), UNPACK)(group->image, pixels);
    copy_tiles(p->tile, pixels, group->image->bytes);
    CALL(Void1, FREE)(pixels);
}

static void take_tiles(Piece *p, const PieceGroup *group, void *const *pool) {
    p->tile = reserve_tiles(pool, group->image->bytes);
    load_piece(p, group);
}

static void restore_piece(Piece *p, const PieceGroup *group, void *const *pool) {
    if (p->tile == NO_TILE)
        take_tiles(p, group, pool);
}

static void destroy_piece(Piece *p, int self, uintptr_t methods, void *const *pool) {
    p->methods = methods;
    if (p->tile != NO_TILE)
        CALL(void (*)(void *, unsigned), RELEASE_TILES)(*pool, p->tile);
    p->methods = 0x080264a0;
    if (self)
        CALL(Void1, FREE)(p);
}

static void release_piece(Piece *p, void *const *pool) {
    CALL(void (*)(void *, unsigned), RELEASE_TILES)(*pool, p->tile);
    p->tile = NO_TILE;
}

// Message 4: Number * 2 + visible. Message 6: Makes the piece of this number.
static uintptr_t answer_piece(Piece *p, int kind, int32_t arg) {
    if (kind == 4 && arg >> 1 == p->number) {
        p->shown = arg & 1;
        return 1;
    }
    return kind == 6 && arg == p->number ? (uintptr_t)p : 0;
}

#define SCALED_POOL ((void *const *)0x0802dfb0) // 030013B0
#define FLAT_POOL ((void *const *)0x0802dfd0)   // 030013B0

// 0801C7C8. Common part; the link and tile are laid by the caller.
ScaledPiece *create_scaled_base(ScaledPiece *p, const PieceKind *kind, int number) {
    if (!p) {
        p = CALL(ScaledPiece * (*)(unsigned), ALLOC)(68);
        if (!p)
            return 0;
    }
    p->piece.methods = 0x08026444;
    init_piece(&p->piece, kind, number);
    p->x = (p->piece.box.left + p->piece.box.right) >> 1;
    p->width = p->piece.box.right - p->piece.box.left;
    p->y = p->piece.box.bottom;
    p->height = p->piece.box.bottom - p->piece.box.top;
    return p;
}

// 0801C822. Project the song and say if it touches the screen.
int place_scaled_piece(ScaledPiece *p) {
    if (!p->piece.shown)
        return 0;
    const int32_t *world = WORLD;
    const Rect *view = (const Rect *)(world + 3);
    int32_t x = p->x, y = p->y;
    if (x < view->left || x >= view->right || y < view->top || y >= view->bottom)
        return 0;
    const int32_t *m = world + 14; // two lines: x, y, constant
    int32_t across = m[0] * x + m[2] * y + m[4];
    int32_t depth = m[1] * x + m[3] * y + m[5];
    int32_t far = depth >> 10;
    if (far < -200 || far > 45)
        return 0;
    int32_t scale = 1024 - ((far * 0xe7e + 0xb5270) >> 10);
    p->scale = scale;
    int (*divide)(int, int) = CALL(int (*)(int, int), DIVIDE);
    int32_t width = p->width; // the place has a sprite twice as wide
    int32_t left = (divide(scale, across << 10) >> 10) + 120 - width;
    p->screen_x = left;
    if (left > 240 || left < -(width << 1))
        return 0;
    int32_t bottom = (divide(scale, ((depth + (25 << 13)) * 125 >> 10) << 10) >> 10) + 56;
    p->piece.bottom = bottom;
    int32_t height = p->height;
    int32_t top = bottom - height - divide(scale, height << 8);
    p->screen_y = top;
    return top <= 160 && top >= -(height << 1);
}

// Output of sprites: OAM, then matrices affines (maximum 16).
typedef struct {
    uint32_t *oam;
    uint16_t *matrix; // +4 : 32 bytes, one number every eight
    int32_t matrices; // +8
} SpriteOutput;

// 0801C918. Sprite affine in double size.
int draw_scaled_piece(const ScaledPiece *p, SpriteOutput *out) {
    int32_t n = out->matrices;
    if (n >= 16)
        return 0;
    uint32_t *o = out->oam;
    uint16_t *matrix = out->matrix;
    out->oam = o + 2;
    out->matrix = matrix + 16;
    out->matrices = n + 1;
    o[0] =
        (at_point(p->piece.kind->attributes & 0xfe00ff00, p->screen_x, p->screen_y) & 0xc1ffffff) |
        0x300 | (uint32_t)n << 27 >> 2;
    o[1] = second_word(o[1], p->piece.flags, p->piece.tile);
    matrix[3] = p->scale;
    matrix[7] = 0;
    matrix[11] = 0;
    matrix[15] = p->scale;
    return 0;
}

// 0801C9AC
uintptr_t scaled_piece_message(ScaledPiece *p, int kind, int32_t arg) {
    return answer_piece(&p->piece, kind, arg);
}

// 0801C9D8. Uncompress the image of the group and copy it in its tiles.
void load_scaled_group(ScaledPiece *p) { load_piece(&p->piece, p->link.group); }

// 0801CA74
ScaledPiece *create_scaled_piece(ScaledPiece *p, const PieceKind *kind, ScaledPiece *first,
                                 int number) {
    if (!p) {
        p = CALL(ScaledPiece * (*)(unsigned), ALLOC)(sizeof(ScaledPiece));
        if (!p)
            return 0;
    }
    create_scaled_base(p, kind, number);
    p->piece.methods = 0x0802631c;
    p->link.first = first;
    restore_piece(&first->piece, first->link.group, SCALED_POOL);
    p->piece.tile = first->piece.tile + p->piece.kind->tile;
    return p;
}

// 0801CACC
void release_scaled_piece(ScaledPiece *p) { (void)p; }

// 0801CACE
void restore_scaled_piece(ScaledPiece *p) {
    ScaledPiece *first = p->link.first;
    restore_piece(&first->piece, first->link.group, SCALED_POOL);
    p->piece.tile = first->piece.tile + p->piece.kind->tile;
}

// 0801CAFE. First piece of a group.
ScaledPiece *create_scaled_group(ScaledPiece *p, const PieceGroup *group) {
    if (!p) {
        p = CALL(ScaledPiece * (*)(unsigned), ALLOC)(sizeof(ScaledPiece));
        if (!p)
            return 0;
    }
    create_scaled_base(p, group->kinds, 0);
    p->piece.methods = 0x0802646c;
    p->link.group = group;
    take_tiles(&p->piece, group, SCALED_POOL);
    return p;
}

// 0801CB3E
void destroy_scaled_group(ScaledPiece *p, int self) {
    destroy_piece(&p->piece, self, 0x0802646c, SCALED_POOL);
}

// 0801CB68
void release_scaled_group(ScaledPiece *p) { release_piece(&p->piece, SCALED_POOL); }

// 0801CB7E
void restore_scaled_group(ScaledPiece *p) { restore_piece(&p->piece, p->link.group, SCALED_POOL); }

// 0801CBA2. Message 9: Reload image.
uintptr_t scaled_group_message(ScaledPiece *p, int kind, int32_t arg) {
    if (kind != 9)
        return answer_piece(&p->piece, kind, arg);
    load_piece(&p->piece, p->link.group);
    return 0;
}

// Panel of 144 × 40 to two lines, one of which is chosen.
typedef struct {
    Sprite sprite;
    uint8_t align, pad17[3]; // +16: beginning of the 56 bytes canvas
    int32_t text_x, text_y;  // +20
    uintptr_t font;          // +28
    uint32_t unknown[4];
    uintptr_t put; // +48
    void *pixels;  // +52
    uint8_t unknown56, colour, pad58[2];
    uint32_t size[3]; // +60
    int32_t choice;   // +72
} Panel;
_Static_assert(sizeof(Panel) == 76, "Panel");
#define CANVAS(p) ((void *)&(p)->align)
#define PANEL_GLOBALS ((const uintptr_t *)0x0802dfb8) // keys, sound, actors, settings

static void write_line(Panel *p, int line) {
    p->colour = p->choice == line ? 39 : 2;
    p->text_x = 72;
    p->text_y = 17 + 12 * line;
    unsigned language = *(const uint8_t *)(PANEL_GLOBALS[3] + 3);
    const uintptr_t *texts = (const uintptr_t *)(0x086c9044 + 380 + 60 * line);
    CALL(void (*)(void *, uintptr_t), 0x0801fae7)(CANVAS(p), texts[language]);
}

// 0801CBF0. Bottom, two lines, two marks, then ten blocks towards tiles.
void draw_panel(Panel *p) {
    static const uint8_t columns[] = {0, 32, 64, 96, 128, 144};
    CALL(void (*)(uintptr_t, void *), UNPACK)(0x08693590, p->pixels);
    write_line(p, 0);
    write_line(p, 1);
    Point mark = {8, 12 * p->choice + 11};
    void (*stamp)(void *, uintptr_t, const Point *) =
        CALL(void (*)(void *, uintptr_t, const Point *), 0x080215f1);
    stamp(CANVAS(p), 0x08696b84, &mark);
    mark.x = 128;
    stamp(CANVAS(p), 0x08696b84, &mark);
    uintptr_t target = VRAM_TILES + p->sprite.tile * 32;
    for (int row = 0; row < 2; row++) {
        for (int k = 0; k < 5; k++) {
            Rect area = {columns[k], row * 32, columns[k + 1], 32 + row * 8};
            CALL(void (*)(void *, uintptr_t, const Rect *), 0x08023b7d)(CANVAS(p), target, &area);
            target += (area.right - area.left) * (area.bottom - area.top);
        }
    }
}

// 0801CDC8
Panel *create_panel(Panel *p) {
    if (!p) {
        p = CALL(Panel * (*)(unsigned), ALLOC)(sizeof(Panel));
        if (!p)
            return 0;
    }
    p->sprite.tile_bytes = 144 * 40;
    p->sprite.tile = reserve_tiles((void *const *)&PANEL_GLOBALS[2], 144 * 40);
    p->sprite.methods = 0x080257c4;
    CALL(void (*)(void *, int, int), 0x0802130d)(CANVAS(p), 144, 40);
    p->font = 0x08695dd0;
    p->unknown56 = 1;
    p->put = 0x08021373;
    p->align = 1;
    p->choice = 0;
    p->sprite.flags = 0;
    p->sprite.bottom = 0;
    draw_panel(p);
    return p;
}

// 0801CE28. Up, down or SELECT changes the line.
void tick_panel(Panel *p) {
    if (!(*(const uint16_t *)(PANEL_GLOBALS[0] + 20) & 0xc4))
        return;
    p->choice = !p->choice;
    draw_panel(p);
    CALL(int (*)(uintptr_t, uintptr_t, int, int), PLAY_SOUND)
    (PANEL_GLOBALS[1] + 0x5c4, 0x084b8658 + 49 * 12, 64, 0);
}

// 0801CE98. Ten sprites in fixed place.
int draw_panel_sprites(const Panel *p, uint32_t **oam) {
    static const struct {
        uint32_t attributes, tile;
    } parts[] = {
        {0x80302070, 0},   {0x80502070, 32},  {0x80702070, 64},  {0x80902070, 96},
        {0x80b0a070, 128}, {0x40306090, 144}, {0x40506090, 152}, {0x40706090, 160},
        {0x40906090, 168}, {0x00b06090, 176},
    };
    uint32_t *o = *oam;
    unsigned tile = p->sprite.tile;
    for (int k = 0; k < 10; k++, o += 2) {
        o[0] = parts[k].attributes;
        o[1] = (o[1] & ~0xfffu) | ((tile + parts[k].tile) & 0x3ff);
    }
    *oam = o;
    return 0;
}

// Found 64 images of the palette: go in 32, back in 32.
typedef struct {
    uintptr_t methods;
    uint32_t unknown[2];
    int32_t left; // +12
} Fade;

// 0801CFE8. At zero object withdraws, then adjusts the palette one last time.
int tick_fade(Fade *f) {
    if (!--f->left)
        CALL(Void2, 0x0801e0db)(*(void *const *)0x0802dfc8, (uintptr_t)f);
    int32_t left = f->left;
    CALL(void (*)(int), 0x08009f3f)((left < 32 ? left : 64 - left) * 8);
    return 0;
}

// Fixed image on screen, in a single sprite.
typedef struct {
    Sprite sprite;
    uint32_t attributes; // +16
    int32_t placed;      // +20
} Picture;
_Static_assert(sizeof(Picture) == 24, "Picture");

// OAM shape and size, in 256 colors; zero for a size that does not exist.
static uint32_t picture_shape(int32_t width, int32_t height) {
    switch (width) {
    case 8:
        return height == 8 ? 0x2000 : height == 16 ? 0xa000 : height == 32 ? 0x4000a000 : 0;
    case 16:
        return height == 8 ? 0x6000 : height == 16 ? 0x40002000 : height == 32 ? 0x8000a000 : 0;
    case 32:
        return height == 8    ? 0x40006000
               : height == 16 ? 0x80006000
               : height == 32 ? 0x80002000
               : height == 64 ? 0xc000a000
                              : 0;
    case 64:
        return height == 32 ? 0xc0006000 : height == 64 ? 0xc0002000 : 0;
    }
    return 0;
}

// 0801D01C. size: width and height in pixels.
Picture *create_picture(Picture *p, const Point *at, const Point *size, int flags,
                        const void *pixels) {
    if (!p) {
        p = CALL(Picture * (*)(unsigned), ALLOC)(sizeof(Picture));
        if (!p)
            return 0;
    }
    int32_t bytes = size->x * size->y;
    p->sprite.tile_bytes = bytes;
    p->sprite.tile = reserve_tiles((void *const *)0x0802dfcc, bytes);
    p->sprite.methods = 0x0802536c;
    copy_tiles(p->sprite.tile, pixels, bytes);
    p->sprite.flags = flags;
    p->sprite.bottom = at->y + size->y;
    p->placed = 1;
    p->attributes = at_point(picture_shape(size->x, size->y), at->x, at->y);
    return p;
}

// 0801D132
void move_picture(Picture *p, const Point *at) {
    p->attributes = at_point(p->attributes & 0xfe00ff00, at->x, at->y);
    p->placed = 1;
}

// 0801D154
int draw_picture(const Picture *p, uint32_t **oam) {
    uint32_t *o = *oam;
    *oam = o + 2;
    o[0] = p->attributes;
    o[1] = second_word(o[1], p->sprite.flags, p->sprite.tile);
    return 0;
}

// 0801D206. Does the frame of the piece cut the view?
int flat_piece_visible(const FlatPiece *p) {
    if (!p->piece.shown)
        return 0;
    const Rect *view = (const Rect *)(WORLD + 3), *box = &p->piece.box;
    return box->left < view->right && view->left < box->right && box->top < view->bottom &&
           view->top < box->bottom;
}

// 0801D23E
int draw_flat_piece(const FlatPiece *p, uint32_t **oam) {
    const int32_t *camera = WORLD + 7;
    uint32_t *o = *oam;
    *oam = o + 2;
    o[0] = at_point(p->piece.kind->attributes & 0xfe00ff00, p->piece.box.left - camera[0],
                    p->piece.box.top - camera[1]);
    o[1] = second_word(o[1], p->piece.flags, p->piece.tile);
    return 0;
}

// 0801D2A4
uintptr_t flat_piece_message(FlatPiece *p, int kind, int32_t arg) {
    return answer_piece(&p->piece, kind, arg);
}

// 0801D2D0
void load_flat_group(FlatPiece *p) { load_piece(&p->piece, p->link.group); }

// 0801D34A
FlatPiece *create_flat_piece(FlatPiece *p, const PieceKind *kind, FlatPiece *first, int number) {
    if (!p) {
        p = CALL(FlatPiece * (*)(unsigned), ALLOC)(sizeof(FlatPiece));
        if (!p)
            return 0;
    }
    init_piece(&p->piece, kind, number);
    p->piece.methods = 0x08025394;
    p->link.first = first;
    restore_piece(&first->piece, first->link.group, FLAT_POOL);
    p->piece.tile = first->piece.tile + p->piece.kind->tile;
    return p;
}

// 0801D3C4
void release_flat_piece(FlatPiece *p) { (void)p; }

// 0801D3C6
void restore_flat_piece(FlatPiece *p) {
    FlatPiece *first = p->link.first;
    restore_piece(&first->piece, first->link.group, FLAT_POOL);
    p->piece.tile = first->piece.tile + p->piece.kind->tile;
}

// 0801D3F6
FlatPiece *create_flat_group(FlatPiece *p, const PieceGroup *group) {
    if (!p) {
        p = CALL(FlatPiece * (*)(unsigned), ALLOC)(sizeof(FlatPiece));
        if (!p)
            return 0;
    }
    init_piece(&p->piece, group->kinds, 0);
    p->piece.methods = 0x08025e30;
    p->link.group = group;
    take_tiles(&p->piece, group, FLAT_POOL);
    return p;
}

// 0801D47C
void destroy_flat_group(FlatPiece *p, int self) {
    destroy_piece(&p->piece, self, 0x08025e30, FLAT_POOL);
}

// 0801D4A6
void release_flat_group(FlatPiece *p) { release_piece(&p->piece, FLAT_POOL); }

// 0801D4BC
void restore_flat_group(FlatPiece *p) { restore_piece(&p->piece, p->link.group, FLAT_POOL); }

// 0801D4E0
uintptr_t flat_group_message(FlatPiece *p, int kind, int32_t arg) {
    if (kind != 9)
        return answer_piece(&p->piece, kind, arg);
    load_piece(&p->piece, p->link.group);
    return 0;
}
