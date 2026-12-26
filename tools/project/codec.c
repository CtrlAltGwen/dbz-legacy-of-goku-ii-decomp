/* Compressed format of the game: strict decoder, and encoder using a near-optimal parse.
   The game's own reader is unpack() in src/gba/fast_ram.c. codec.py compiles this file on demand. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* --- Decoding --- */

typedef struct { const uint8_t *data; long size, pos; uint32_t word; int left, bad; } Bits;

static unsigned bit(Bits *b) {
    if (--b->left < 0) {
        b->left = 31;
        if (b->pos + 4 > b->size) { b->bad = 1; return 0; }
        const uint8_t *p = b->data + b->pos;
        b->word = p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24;
        b->pos += 4;
    }
    unsigned v = b->word >> 31;
    b->word <<= 1;
    return v;
}
static unsigned bits(Bits *b, unsigned n) {
    unsigned v = 0;
    while (n--) v = v << 1 | bit(b);
    return v;
}
static unsigned gamma_(Bits *b) {
    unsigned v = 1;
    do {
        v = v << 1 | bit(b);
        if (v >> 24) b->bad = 1;
    } while (bit(b) && !b->bad);
    return v;
}
static unsigned bias(unsigned d) {
    return d >= 0x10000 ? 3 : d >= 0x37ff ? 2 : d >= 0x27f ? 1 : d <= 127 ? 4 : 0;
}

/* Bytes written to `out` (at most `max`) or -1. `end` is the position after the last word read.
   A stream that reads a byte before setting `literal_bits` is rejected. */
long decode(const uint8_t *data, long size, uint32_t at, uint8_t *out, long max, uint32_t *end) {
    Bits b = { data, size, at, 0, 0, 0 };
    unsigned literal_bits = 0, base = 0, low = 8, d = 1, count;
    long o = 0;
    while (!b.bad) {
        if (bit(&b)) {
            if (!literal_bits || o >= max) return -1;
            out[o++] = bits(&b, literal_bits) + base;
            continue;
        }
        if (bit(&b)) {
            unsigned high = gamma_(&b);
            if (high == 2) count = gamma_(&b);
            else {
                d = ((high - 3) << low) + bits(&b, low);
                count = gamma_(&b) + bias(d);
            }
        } else if (bit(&b)) {
            int back = (int)bits(&b, 4) - 1;
            if (back >= 0) {
                if (back > o || o >= max) return -1;
                out[o] = back ? out[o - back] : 0;
                o++;
            } else if (bit(&b)) {
                do {
                    if (o + 256 > max) return -1;
                    for (int i = 0; i < 256; i++) out[o++] = bits(&b, 8);
                } while (bit(&b) && !b.bad);
            } else {
                literal_bits = 7 + bit(&b);
                base = literal_bits == 7 ? bits(&b, 8) : 0;
            }
            continue;
        } else {
            unsigned near = bits(&b, 7);
            count = bits(&b, 2);
            if (!near) {
                if (!count) {
                    *end = b.pos;
                    return b.bad ? -1 : o;
                }
                low = bits(&b, count + 3);
                if (low > 24) return -1;
                continue;
            }
            d = near;
            count += 2;
        }
        if (!d || d > o || count > max - o) return -1;
        for (; count; count--, o++) out[o] = out[o - d];
    }
    return -1;
}

/* --- Encoding ---
   Each position keeps the WAYS best arrivals with different current distances, since repeating
   the same distance costs almost nothing. The byte mode (7 bits + base, or 8) is chosen after
   a first parse, then the parse is repeated with those prices. */

enum { WAYS = 6, DEPTH = 1500, NICE = 1024, ALL = 128 };
enum { LITERAL, ZERO, NEAR, SAME, COPY, SHORT, RAW };
typedef struct { uint32_t cost, d; int32_t from; uint8_t way, kind; } Arrival;

static int gamma_cost(unsigned v) { return 2 * (31 - __builtin_clz(v)); }

static void reach(Arrival *a, uint32_t cost, uint32_t d, int from, int way, int kind) {
    int i, j;
    if (cost >= a[WAYS - 1].cost) return;
    for (i = 0; i < WAYS && a[i].cost <= cost; i++) if (a[i].d == d) return;
    for (j = i; j < WAYS - 1 && a[j].d != d; j++) {}
    for (; j > i; j--) a[j] = a[j - 1];
    a[i] = (Arrival){ cost, d, from, way, kind };
}

typedef struct { uint8_t *out; long max, pos; uint32_t word; int used; } Writer;
static void put(Writer *w, uint32_t v, int n) {
    while (n--) {
        w->word = w->word << 1 | (v >> n & 1);
        if (++w->used == 32) {
            if (w->pos + 4 <= w->max) for (int i = 0; i < 4; i++) w->out[w->pos + i] = w->word >> 8 * i;
            w->pos += 4;
            w->used = 0;
        }
    }
}
static void put_gamma(Writer *w, unsigned v) {
    for (int i = 30 - __builtin_clz(v); i >= 0; i--) { put(w, v >> i & 1, 1); put(w, i > 0, 1); }
}

/* Common length at distance `d`. A copy measured before ends at the same place when resumed
   further on. Remembering it avoids quadratic time on long runs. */
typedef struct { int32_t d, end; } Known;
static long match(const uint8_t *in, long n, long p, long d, Known *known) {
    Known *k = known + (d & 4095);
    if (k->d == d && k->end > p) return k->end - p;
    long q = p;
    while (q < n && in[q] == in[q - d]) q++;
    if (q - p >= 32) *k = (Known){ d, q };
    return q - p;
}

/* Lengths to try between `l` and `most`: all of them at first, then steps and the longest. */
static long next_length(long l, long most) {
    if (l < ALL || l >= most) return l + 1;
    long step = l + (l >> 3);
    return step < most ? step : most;
}

/* One complete parse. `mode[p]` is 8 for eight bits, otherwise 256 + base. */
static void parse(const uint8_t *in, long n, const uint16_t *mode, Arrival *best,
                  int32_t *head, int32_t *chain) {
    for (long i = 0; i < (n + 1) * WAYS; i++) best[i] = (Arrival){ UINT32_MAX, 0, 0, 0, 0 };
    best[0] = (Arrival){ 0, 1, -1, 0, 0 };
    static _Thread_local Known known[4096];
    memset(known, 0, sizeof known);
    for (int i = 0; i < 65536; i++) head[i] = -1;
    for (long p = 0; p < n; p++) {
        Arrival *a = best + p * WAYS;
        uint8_t c = in[p];
        int single = c == 0 ? ZERO : LITERAL, price = 10;
        if (mode[p] >= 256) { unsigned v = c - (mode[p] - 256u); price = v < 128 ? 8 : 26; }
        else price = 9;
        if (!c) price = 7;
        else for (int i = 1; i < 15 && i <= p; i++) if (in[p - i] == c) { price = 7; single = NEAR; break; }
        for (int w = 0; w < WAYS && a[w].cost != UINT32_MAX; w++) {
            reach(a + WAYS, a[w].cost + price, a[w].d, p, w, single);
            if (p + 256 <= n && !w) reach(a + 256 * WAYS, a[w].cost + 2057, a[w].d, p, w, RAW);
            if (a[w].d <= p) {
                long most = match(in, n, p, a[w].d, known);
                for (long l = 2; l <= most; l = next_length(l, most))
                    reach(a + l * WAYS, a[w].cost + 4 + gamma_cost(l), a[w].d, p, w, SAME);
            }
        }
        if (p + 1 >= n) break;
        uint32_t cost = a[0].cost;
        int key = c | in[p + 1] << 8, depth = DEPTH;
        long longest = 1;
        for (int32_t q = head[key]; q >= 0 && depth--; q = chain[q]) {
            long d = p - q;
            if (longest > 1 && (p + longest >= n || in[q + longest] != in[p + longest])) {
                if (p + longest >= n) break;
                continue;
            }
            long most = match(in, n, p, d, known);
            if (most <= longest) continue;
            if (d < 128) for (long l = 2; l <= 5 && l <= most; l++)
                reach(a + l * WAYS, cost + 12, d, p, 0, SHORT);
            int extra = bias(d), fixed = cost + 10 + gamma_cost((d >> 8) + 3);
            long l = longest - 3 > extra + 2 ? longest - 3 : extra + 2;
            for (; l <= most; l = next_length(l, most))
                reach(a + l * WAYS, fixed + gamma_cost(l - extra), d, p, 0, COPY);
            longest = most;
            if (longest >= NICE) break;
        }
        chain[p] = head[key];
        head[key] = p;
    }
}

/* Best sequence of modes for the bytes of the parse. Modes 0 to 128 are bases, 129 is eight bits.
   Fill mode[] with the mode in force at each position and return the cost of the bytes. */
static uint32_t choose(const uint8_t *in, long n, const uint8_t *is_literal, uint16_t *mode, uint8_t *from) {
    enum { MODES = 130 };
    uint32_t cost[MODES], next[MODES], low = 0;
    long count = 0, p;
    int which = -1;
    for (p = 0; p < n; p++) {
        if (!is_literal[p]) continue;
        uint32_t new_low = UINT32_MAX;
        int new_which = 0;
        for (int m = MODES - 1; m >= 0; m--) {
            uint32_t stay = count ? cost[m] : UINT32_MAX, enter = low + (m == 129 ? 9 : 17);
            uint32_t v = stay <= enter ? stay : enter;
            from[count * MODES + m] = stay <= enter ? m : which < 0 ? m : which;
            if (m < 129 && (in[p] < m || in[p] > m + 127)) v = 1u << 30;
            else v += m == 129 ? 9 : 8;
            next[m] = v;
            if (v < new_low) { new_low = v; new_which = m; }
        }
        memcpy(cost, next, sizeof cost);
        low = new_low;
        which = new_which;
        count++;
    }
    int m = which < 0 ? 129 : which;
    for (p = n - 1; p >= 0; p--) {
        mode[p] = m == 129 ? 8 : 256 + m;
        if (is_literal[p]) m = from[--count * MODES + m];
    }
    return low;
}

/* Stream size (written if it fits in `max`), or -1 when out of memory. */
long encode(const uint8_t *in, long n, uint8_t *out, long max) {
    enum { PASSES = 3 };
    Arrival *best = malloc((n + 1) * WAYS * sizeof *best);
    int32_t *head = malloc(65536 * sizeof *head), *chain = malloc((n + 1) * sizeof *chain);
    uint16_t *mode = malloc((n + 1) * 2 * sizeof *mode), *kept_mode = mode + n + 1;
    uint8_t *literal = malloc(n + 1), *from = malloc((n + 1) * 130);
    typedef struct { int32_t to; uint32_t d; uint8_t kind; } Step;
    Step *path = malloc((n + 1) * 2 * sizeof *path), *kept = path + n + 1;
    long result = -1;
    if (!best || !head || !chain || !mode || !literal || !from || !path) goto done;
    uint32_t least = UINT32_MAX;
    for (long p = 0; p < n; p++) mode[p] = 8;
    for (int pass = 0; pass < PASSES; pass++) {
        parse(in, n, mode, best, head, chain);
        memset(literal, 0, n + 1);
        uint32_t cost = 0;
        for (long p = n, w = 0; p > 0;) {
            Arrival *a = best + p * WAYS + w;
            path[a->from] = (Step){ p, a->d, a->kind };
            cost += a->cost - best[a->from * WAYS + a->way].cost;
            if (a->kind == LITERAL) {
                cost -= a->cost - best[a->from * WAYS + a->way].cost;
                literal[a->from] = 1;
            }
            w = a->way;
            p = a->from;
        }
        cost += choose(in, n, literal, mode, from);
        if (cost >= least) break;
        least = cost;
        memcpy(kept, path, (n + 1) * sizeof *path);
        memcpy(kept_mode, mode, (n + 1) * sizeof *mode);
    }
    Writer w = { out, max, 0, 0, 0 };
    int current = 0;
    for (long p = 0; p < n; p = kept[p].to) {
        Step s = kept[p];
        long l = s.to - p;
        if (s.kind == LITERAL) {
            if (current != kept_mode[p]) {
                current = kept_mode[p];
                put(&w, 1, 3); put(&w, 0, 5);
                if (current == 8) put(&w, 1, 1);
                else { put(&w, 0, 1); put(&w, current - 256, 8); }
            }
            put(&w, 1, 1);
            if (current == 8) put(&w, in[p], 8);
            else put(&w, in[p] - (current - 256), 7);
        } else if (s.kind == ZERO) { put(&w, 1, 3); put(&w, 1, 4); }
        else if (s.kind == NEAR) {
            int b = 1;
            while (in[p - b] != in[p]) b++;
            put(&w, 1, 3); put(&w, b + 1, 4);
        } else if (s.kind == SAME) { put(&w, 1, 2); put_gamma(&w, 2); put_gamma(&w, l); }
        else if (s.kind == SHORT) { put(&w, 0, 3); put(&w, s.d, 7); put(&w, l - 2, 2); }
        else if (s.kind == COPY) {
            put(&w, 1, 2);
            put_gamma(&w, (s.d >> 8) + 3);
            put(&w, s.d & 255, 8);
            put_gamma(&w, l - bias(s.d));
        } else {
            put(&w, 1, 3); put(&w, 1, 5);
            for (int i = 0; i < 256; i++) put(&w, in[p + i], 8);
            put(&w, 0, 1);
        }
    }
    put(&w, 0, 12);
    while (w.used) put(&w, 0, 1);
    result = w.pos;
done:
    free(best); free(head); free(chain); free(mode); free(literal); free(from); free(path);
    return result;
}
