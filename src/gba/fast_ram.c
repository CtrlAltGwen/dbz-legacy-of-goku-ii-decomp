// Routines that the start copy from 087D6F2C to 03000000 (Rapid RAM). Compiled in ARM
// for comparison only: the game keeps the originals, whose duration counts.
#include <stdint.h>

// 56 bytes drawing area.
typedef struct {
    uint32_t unknown0[9];
    uint8_t *pixels; // +36
    uint32_t unknown40;
    int32_t width, height, size; // +44
} Canvas;
_Static_assert(sizeof(Canvas) == 56, "Canvas");
typedef struct {
    int32_t left, top, right, bottom;
} Rect;

// --- Decompression : 32-bit words, read from the strong bit to the weak bit ---

typedef struct {
    const uint32_t *next;
    uint32_t word;
    int left;
} Bits;

static inline unsigned read_bit(Bits *b) {
    if (--b->left < 0) {
        b->word = *b->next++;
        b->left = 31;
    }
    unsigned bit = b->word >> 31;
    b->word <<= 1;
    return bit;
}

static unsigned read_bits(Bits *b, unsigned count) {
    unsigned value = 0;
    while (count--)
        value = value << 1 | read_bit(b);
    return value;
}

// At least 2: a 1, then bits followed each by a continuation bit.
static unsigned read_gamma(Bits *b) {
    unsigned value = 1;
    do
        value = value << 1 | read_bit(b);
    while (read_bit(b));
    return value;
}

static inline __attribute__((always_inline)) uint8_t *unpack(uint8_t *to, const uint32_t *from,
                                                             const uint8_t *table) {
    Bits b = {from, 0, 0};
    // `literal_bits` is read in a non-initialized register if the stream does not fix it first.
    unsigned literal_bits = 0, literal_base = 0, low_bits = 8, distance = 1, count;
#define WRITE(v)                                                                                   \
    do {                                                                                           \
        unsigned value_ = (v);                                                                     \
        *to++ = table ? table[value_] : value_;                                                    \
    } while (0)
    for (;;) {
        if (read_bit(&b)) { // 1 : byte
            WRITE(read_bits(&b, literal_bits) + literal_base);
            continue;
        }
        if (read_bit(&b)) { // 01: copy
            unsigned high = read_gamma(&b);
            if (high == 2) { // same distance
                count = read_gamma(&b);
            } else {
                distance = ((high - 3) << low_bits) + read_bits(&b, low_bits);
                count = read_gamma(&b);
                if (distance >= 0x10000)
                    count += 3;
                else if (distance >= 0x37ff)
                    count += 2;
                else if (distance >= 0x27f)
                    count += 1;
                else if (distance <= 127)
                    count += 4;
            }
        } else if (read_bit(&b)) { // 001: near byte, zero or setting
            int back = (int)read_bits(&b, 4) - 1;
            if (back == 0) {
                *to++ = 0; // never translated by the table
            } else if (back > 0) {
                *to = to[-back];
                to++;
            } else if (read_bit(&b)) { // blocks of 256 bytes gross
                do
                    for (int i = 0; i < 256; i++)
                        WRITE(read_bits(&b, 8));
                while (read_bit(&b));
            } else {
                literal_base = 0;
                literal_bits = 7 + read_bit(&b);
                if (literal_bits == 7)
                    literal_base = read_bits(&b, 8);
            }
            continue;
        } else { // 000: short copy, fine or fine
            unsigned near = read_bits(&b, 7);
            count = read_bits(&b, 2);
            if (!near) {
                if (!count)
                    return to;
                low_bits = read_bits(&b, count + 3);
                continue;
            }
            distance = near;
            count += 2;
        }
        do {
            *to = to[-(int)distance];
            to++;
        } while (--count);
    }
#undef WRITE
}

// 03000000
uint8_t *unpack_bytes(uint8_t *to, const uint32_t *from) { return unpack(to, from, 0); }

// 03000958. Bytes read pass through a table; copies, no.
uint8_t *unpack_mapped(uint8_t *to, const uint32_t *from, const uint8_t *table) {
    return unpack(to, from, table);
}

// --- Images ---

// 0300029C. Copy by translating non-zero bytes; `six` multiple of four, not zero.
void copy_mapped(uint32_t *to, const uint32_t *from, const uint8_t *table, int size) {
    do {
        uint32_t in = *from++, out = 0;
        for (int shift = 0; shift < 32; shift += 8) {
            uint8_t byte = in >> shift;
            if (byte)
                out |= (uint32_t)table[byte] << shift;
        }
        *to++ = out;
    } while ((size -= 4) != 0);
}

// 030002F0. Sets a picture of the same size; null bytes are transparent.
void overlay_image(Canvas *c, const uint32_t *image) {
    uint8_t *to = c->pixels;
    for (int left = c->size - 4; left >= 0; left -= 4, to += 4) {
        uint32_t word = *image++;
        for (int i = 0; i < 4; i++) {
            uint8_t byte = word >> (8 * i);
            if (byte)
                to[i] = byte;
        }
    }
}

// Row after row of tiles of 8 × 8, 64 bytes each; `skip` words skipped after each row.
static inline __attribute__((always_inline)) void
copy_tiles(const uint8_t *from, int stride, int width, int height, uint32_t *to, int skip) {
    do {
        const uint8_t *tile = from;
        int columns = width;
        do {
            const uint8_t *line = tile;
            for (int y = 0; y < 8; y++, line += stride) {
                *to++ = ((const uint32_t *)line)[0];
                *to++ = ((const uint32_t *)line)[1];
            }
            tile += 8;
        } while ((columns -= 8) != 0);
        from += stride * 8;
        to += skip;
    } while ((height -= 8) != 0);
}

// 03000348
void canvas_to_tiles(const Canvas *c, uint32_t *tiles) {
    copy_tiles(c->pixels, c->width, c->width, c->height, tiles, 0);
}

// 030003D4, without known caller. Only the rectangle changes in tiles throughout the area.
void rect_to_canvas_tiles(const Canvas *c, uint8_t *tiles, const Rect *r) {
    int width = r->right - r->left;
    copy_tiles(c->pixels + c->width * r->top + r->left, c->width, width, r->bottom - r->top,
               (uint32_t *)(tiles + c->width * r->top + r->left * 8), (c->width - width) * 2);
}

// 03000480. The rectangle alone, tiles in the suite.
void rect_to_tiles(const Canvas *c, uint32_t *tiles, const Rect *r) {
    copy_tiles(c->pixels + c->width * r->top + r->left, c->width, r->right - r->left,
               r->bottom - r->top, tiles, 0);
}

// --- Sound ---

typedef struct {
    int32_t position, step;
    const int8_t *samples;
    int32_t volume;
} Mix; // 14 bit fraction

// 03000520. Adds one voice to the mixture. Zero sample adds eight, as the original.
void mix_samples(const Mix *m, int32_t *out, unsigned count) {
    const int8_t *at = m->samples + (m->position >> 14);
    uint32_t fraction = (uint32_t)m->position << 18, step = (uint32_t)m->step << 18;
    if (!count)
        count = 8;
    do {
        *out++ += m->volume * *at;
        fraction += step;
        at += (m->step >> 14) + (fraction < step);
    } while (--count);
}

static int clamp_sample(int v) { return v > 127 ? 127 : v < -128 ? -128 : v; }

// 03000704. A word carries both tracks, on 16 bits; two words give two bytes by way
// and are erased.
void split_channels(uint16_t *low, uint16_t *high, uint32_t *mix, int count) {
    do {
        uint32_t a = mix[0], b = mix[1];
        *mix++ = 0;
        *mix++ = 0;
        *low++ = (clamp_sample((int16_t)a >> 6) & 255) | clamp_sample((int16_t)b >> 6) << 8;
        *high++ = (clamp_sample((int32_t)a >> 22) & 255) | clamp_sample((int32_t)b >> 22) << 8;
    } while ((count -= 2) > 0);
}
