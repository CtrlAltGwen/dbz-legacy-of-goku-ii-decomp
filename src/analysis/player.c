// Reading only mGBA regions, host side. No GBA pointer is dereferenced.
#include <stddef.h>
#include <stdint.h>

enum { EWRAM = 0x02000000, ROM = 0x08000000, MANAGER_SIZE = 0x810 };

typedef struct {
    uint32_t actor, sources;
    int32_t x256, y256;
} Player;

static uint32_t read32(const uint8_t *p) {
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int scan(const uint8_t *manager, unsigned source, const uint8_t *ram, const uint8_t *rom,
                size_t size, Player *out) {
    for (unsigned group = 0; group < 2; ++group) {
        const uint8_t *list = manager + (group ? 0x40c : 4);
        uint32_t n = read32(list);
        if (n > 256)
            return -1;
        for (; n; --n) {
            uint32_t actor = read32(list + 4 * n);
            uint32_t offset = actor - EWRAM;
            if ((offset & 3) || offset > 0x40000 - 0x160)
                continue;
            uint32_t table = read32(ram + offset);
            uint32_t index = table - ROM;
            if ((index & 3) || index > size - 0x28)
                continue;
            if (table + read32(rom + index + 0x24) != 0x08015a31)
                continue;
            if (out->actor && out->actor != actor)
                return -2;
            out->actor = actor;
            out->sources |= source;
            out->x256 = (int32_t)read32(ram + offset + 0x158);
            out->y256 = (int32_t)read32(ram + offset + 0x15c);
        }
    }
    return 0;
}

// 0 absent, 1 unique, -1 invalid data, -2 several separate candidates.
int locate_player(const uint8_t *ram, size_t nr, const uint8_t *internal, size_t ni,
                  const uint8_t *rom, size_t size, Player *out) {
    if (!out)
        return -1;
    *out = (Player){0};
    if (!ram || nr < 0x40000 || !internal || ni < 0x8000 || !rom || size < 0x28)
        return -1;
    Player found = {0};
    int status = scan(internal + 0x13b0, 1, ram, rom, size, &found);
    if (status)
        return status;
    uint32_t query = read32(internal + 0x1fa8);
    if (query) {
        uint32_t offset = query - EWRAM;
        if ((offset & 3) || offset > 0x40000 - MANAGER_SIZE)
            return -1;
        status = scan(ram + offset, 2, ram, rom, size, &found);
        if (status)
            return status;
    }
    *out = found;
    return found.actor != 0;
}

// The active sheet remains legible even if the player is absent from the lists.
typedef struct {
    int32_t active, hp, hp_max, ki, ki_max;
    int32_t strength, power, endurance, experience;
} Character;

static uint16_t read16(const uint8_t *p) { return p[0] | (uint16_t)p[1] << 8; }

static int read_slot(const uint8_t *internal, size_t size, unsigned slot, Character *out) {
    if (!out)
        return -1;
    *out = (Character){.active = -1};
    if (!internal || size <= 0x10ac)
        return -1;
    if (slot >= 6)
        return 0;
    size_t offset = 0x10b8 + 28 * slot;
    if (size < offset + 28)
        return -1;
    const uint8_t *record = internal + offset;
    *out = (Character){.active = slot,
                       .hp = (int16_t)read16(record),
                       .hp_max = (int16_t)read16(record + 2),
                       .ki = (int16_t)read16(record + 4),
                       .ki_max = (int16_t)read16(record + 6),
                       .strength = read16(record + 10),
                       .power = read16(record + 12),
                       .endurance = read16(record + 14),
                       .experience = (int32_t)read32(record + 16)};
    return 1;
}

int read_character(const uint8_t *internal, size_t size, Character *out) {
    unsigned slot = internal && size > 0x10ac ? internal[0x10ac] : 6;
    return read_slot(internal, size, slot, out);
}

static int changed(const Character *a, const Character *b) {
    return a->hp != b->hp || a->hp_max != b->hp_max || a->ki != b->ki || a->ki_max != b->ki_max ||
           a->strength != b->strength || a->power != b->power || a->endurance != b->endurance ||
           a->experience != b->experience;
}

// A bit by file modified. The first call publishes the six cards. A selection transition
// also publishes the old and new card.
int update_roster(const uint8_t *internal, size_t size, Character slots[6], int32_t *previous) {
    if (!internal || size < 0x10b8 + 6 * 28 || !slots || !previous)
        return -1;
    int32_t active = internal[0x10ac];
    if (active >= 6)
        active = -1;
    int mask = 0;
    for (int i = 0; i < 6; ++i) {
        Character next;
        read_slot(internal, size, i, &next);
        if (*previous == -2 || changed(&slots[i], &next) || ((*previous == i) != (active == i))) {
            mask |= 1 << i;
            slots[i] = next;
        }
    }
    *previous = active;
    return mask;
}

// ALFP table read only. Progress remains measurable at level 50.
int describe_xp(const uint8_t *rom, size_t size, int32_t xp, int32_t result[3]) {
    enum { TABLE = 0x2a6a0, LEVELS = 50 };
    if (!rom || !result || size < TABLE + 4 * LEVELS || xp < 0)
        return -1;
    const uint8_t *table = rom + TABLE;
    if (read32(table) != 0)
        return -1;
    int32_t level = 1, progress = xp, remaining = 0;
    uint32_t previous = 0;
    for (int i = 1; i < LEVELS; ++i) {
        uint32_t threshold = read32(table + 4 * i);
        if (threshold <= previous || threshold > INT32_MAX)
            return -1;
        if ((uint32_t)xp >= threshold) {
            level = i + 1;
            progress = xp - (int32_t)threshold;
        } else if (remaining == 0) {
            remaining = (int32_t)threshold - xp;
        }
        previous = threshold;
    }
    result[0] = level;
    result[1] = progress;
    result[2] = remaining;
    return 0;
}

// The three bytes of the object correspond to the strong weight bytes of the sheet. Each bit of
// the result indicates a difference (FOR, NRJ, END).
int compare_attributes(const uint8_t *ram, size_t size, uint32_t actor, const Character *record,
                       uint8_t values[3]) {
    uint32_t offset = actor - EWRAM;
    if (!ram || !record || !values || record->active < 0 || record->active >= 6 || (offset & 3) ||
        offset > 0x40000 - 0x163 || size < offset + 0x163)
        return -1;
    const int32_t raw[] = {record->strength, record->power, record->endurance};
    int differences = 0;
    for (unsigned i = 0; i < 3; ++i) {
        values[i] = ram[offset + 0x160 + i];
        if (values[i] != (raw[i] >> 8))
            differences |= 1 << i;
    }
    return differences;
}

// Searches independent of lists. A signature can survive the deactivation of the
// object. Never use it to fill Player.
int scan_signatures(const uint8_t *ram, size_t size, uint32_t result[3]) {
    if (!ram || size < 0x40000 || !result)
        return -1;
    uint32_t tables = 0, complete = 0, address = 0;
    for (uint32_t pos = 0; pos <= 0x40000 - 0x190; pos += 4) {
        const uint8_t *p = ram + pos;
        if (read32(p) != 0x08025ab4)
            continue;
        ++tables;
        if (read32(p + 0x180) == 0x03001370 && read32(p + 0x188) == 320 &&
            read32(p + 0x18c) == 640) {
            ++complete;
            address = EWRAM + pos;
        }
    }
    result[0] = tables;
    result[1] = complete;
    result[2] = complete == 1 ? address : 0;
    return 0;
}
