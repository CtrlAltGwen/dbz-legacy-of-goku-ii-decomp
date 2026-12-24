// ALFP 0 — formatting used by dialogues and text fields.
#include <stdint.h>

#pragma GCC optimize("no-ipa-ra")
typedef uint32_t Word;
typedef uint8_t Byte;

enum {
    LEFT = 1,
    PLUS = 2,
    SPACE = 4,
    ALT = 8,
    PRECISION = 16,
    LONG = 32,
    WIDE = 64,
    SHORT = 128,
    ZERO = 256,
    FLOATING = 512,
    NARROW = 1024
};

// The cartridge conversion functions use this 13-word block.
typedef struct {
    Word flags;
    const Byte *prefix;
    int precision, zeros[2];
    Word real[2];
    int (*put)(int, void *);
    int (*finish)(void *);
    const Byte *digits;
    int width;
    Word wide[2];
} Format;

_Static_assert(sizeof(Format) == 52, "format");
#define EMPTY ((const Byte *)0x08022d2c)
#define LOWER ((const Byte *)0x08022d34)
#define UPPER ((const Byte *)0x08022d1c)

int format_put(int c, void *stream) {
    Byte **cursor = stream;
    *(*cursor)++ = (Byte)c;
    return (Byte)c;
}

static int repeat(Format *f, void *stream, int c, int n) {
    for (int i = 0; i < n; ++i)
        f->put(c, stream);
    return n > 0 ? n : 0;
}

static int integer_digits(Byte *out, int spec, Format *f, Word value) {
    int shift = spec == 'o' ? 3 : (spec == 'x' || spec == 'X' || spec == 'p') ? 4 : 0;
    int n = 0;
    if (f->flags & WIDE) {
        uint64_t v = ((uint64_t)f->wide[1] << 32) | f->wide[0];
        while (v) {
            if (shift) {
                Word index = (Word)v & ((1u << shift) - 1);
                Word digit;
                // A zero address is the BIOS on the GBA.
                __asm__("ldrb %0, [%1, %2]" : "=l"(digit) : "l"(f->digits), "l"(index));
                out[n++] = digit;
                v = shift == 3 ? v >> 3 : v >> 4;
            } else {
                uint64_t q = ((uint64_t(*)(uint64_t))0x08022fe9)(v);
                out[n++] = '0' + (Word)v - 10 * (Word)q;
                v = q;
            }
        }
    } else {
        while (value) {
            if (shift) {
                out[n++] = shift == 3 ? '0' + (value & 7) : f->digits[value & 15];
                value >>= shift;
            } else {
                // The ROM divider returns the quotient in r0 and the rest in r1.
                uint64_t qr = ((uint64_t(*)(Word))0x08023135)(value);
                out[n++] = '0' + (Word)(qr >> 32);
                value = (Word)qr;
            }
        }
    }
    if (spec == 'o' && (f->flags & ALT))
        --f->precision;
    return n;
}

int format_number(void *stream, int spec, Format *f, Word value) {
    Byte buf[32];
    Word flags = f->flags;
    if (!(flags & (PRECISION | FLOATING)))
        f->precision = 1;
    f->zeros[0] = f->zeros[1] = -1;
    int n, extra = 0;
    if (flags & FLOATING) {
        n = ((int (*)(int, Byte *, Format *))0x08028a59)(spec, buf, f);
        for (int i = 0; i < 2; ++i)
            if (f->zeros[i] > 0)
                extra += f->zeros[i] - 1;
    } else {
        n = integer_digits(buf, spec, f, value);
        if (f->precision > n)
            extra = f->precision - n;
    }

    int padding = f->width - n - extra;
    const Byte *prefix = f->prefix ? f->prefix : EMPTY;
    for (const Byte *p = prefix; *p; ++p)
        --padding;
    int count = 0;
    if (!(flags & (LEFT | ZERO)))
        count += repeat(f, stream, ' ', padding);
    for (const Byte *p = prefix; *p; ++p) {
        f->put(*p, stream);
        ++count;
    }
    if ((flags & (LEFT | ZERO)) == ZERO)
        count += repeat(f, stream, '0', padding);
    if (flags & FLOATING) {
        // The converter markers represent two sequence of zeros.
        for (int i = 0; i < n; ++i) {
            if (buf[i] == '<' || buf[i] == '>') {
                int *run = &f->zeros[buf[i] == '>'];
                while (--*run >= 0) {
                    f->put('0', stream);
                    ++count;
                }
            } else {
                f->put(buf[i], stream);
                ++count;
            }
        }
    } else {
        count += repeat(f, stream, '0', extra) + n;
        while (n > 0)
            f->put(buf[--n], stream);
    }
    if (flags & LEFT)
        count += repeat(f, stream, ' ', padding);
    return count;
}

static int field(const Byte **text, Word **args) {
    const Byte *s = *text;
    int n = 0;
    if (*s == '*') {
        ++s;
        n = *(*args)++;
    } else {
        while (*s >= '0' && *s <= '9')
            n = n * 10 + *s++ - '0';
    }
    *text = s;
    return n;
}

static void store_count(Word address, Word flags, int count) {
    if (flags & NARROW)
        *(Byte *)address = count;
    else if (flags & SHORT) {
        *(Byte *)address = count;
        *(Byte *)(address + 1) = count >> 8;
    } else {
        *(Word *)address = count;
        if (flags & WIDE)
            *(Word *)(address + 4) = count >> 31;
    }
}

static Word integer_arg(Format *f, Word **args, Word flags, int spec) {
    Word value = 0;
    int sign = spec == 'd' || spec == 'i';
    if (flags & WIDE) {
        f->wide[0] = *(*args)++;
        f->wide[1] = *(*args)++;
    } else {
        value = *(*args)++;
        if (flags & NARROW)
            value = sign ? (int8_t)value : (uint8_t)value;
        if (flags & SHORT)
            value = sign ? (int16_t)value : (uint16_t)value;
    }
    f->prefix = EMPTY;
    if (sign) {
        if ((int)((flags & WIDE) ? f->wide[1] : value) < 0) {
            if (flags & WIDE) {
                f->wide[0] = -f->wide[0];
                f->wide[1] = ~f->wide[1] + (f->wide[0] == 0);
            } else
                value = -value;
            f->prefix = (const Byte *)0x08022d5c;
        } else if (flags & PLUS)
            f->prefix = (const Byte *)0x08022d60;
        else if (flags & SPACE)
            f->prefix = (const Byte *)0x08022d64;
    } else if (spec == 'x' || spec == 'X') {
        f->digits = spec == 'x' ? LOWER : UPPER;
        if ((flags & ALT) && value)
            f->prefix = (const Byte *)(spec == 'x' ? 0x08022d48 : 0x08022d30);
    } else if (spec == 'o' && (flags & ALT))
        f->prefix = (const Byte *)0x08022d50;
    return value;
}

int format_stream(void *stream, const Byte *s, Word **args, Format *f) {
    int count = 0;
    while (*s) {
        if (*s != '%') {
            f->put(*s++, stream);
            ++count;
            continue;
        }
        ++s;
        Word flags = 0;
        f->precision = 0;
        for (;; ++s) {
            if (*s == '+')
                flags |= PLUS;
            else if (*s == '-')
                flags = (flags & ~ZERO) | LEFT;
            else if (*s == ' ')
                flags |= SPACE;
            else if (*s == '#')
                flags |= ALT;
            else if (*s == '0')
                flags |= ZERO;
            else
                break;
        }
        int width = field(&s, args);
        if (width < 0 && s[-1] == '*') {
            flags ^= LEFT;
            width = -width;
        }
        if (width < 0)
            width = 0;
        if (*s == '.') {
            ++s;
            int precision = field(&s, args);
            if (precision >= 0) {
                f->precision = precision;
                flags |= PRECISION;
            }
        }
        if (*s == 'l' || *s == 'h') {
            int c = *s++;
            if (*s == c) {
                flags |= c == 'l' ? WIDE : NARROW;
                ++s;
            } else
                flags |= c == 'l' ? LONG : SHORT;
        } else if (*s == 'L' || *s == 'j')
            flags |= *s++ == 'j' ? WIDE : LONG;
        else if (*s == 'z' || *s == 't')
            ++s;
        if (!*s)
            break;
        int spec = *s++;
        Word value = 0;
        if (spec == 'n') {
            store_count(*(*args)++, flags, count);
            continue;
        } else if (spec == 'd' || spec == 'i' || spec == 'u' || spec == 'o' || spec == 'x' ||
                   spec == 'X') {
            value = integer_arg(f, args, flags, spec);
            if (flags & PRECISION)
                flags &= ~ZERO;
        } else if (spec == 'p') {
            value = *(*args)++;
            f->digits = LOWER;
            f->prefix = flags & ALT ? (const Byte *)0x08022d4c : EMPTY;
            f->precision = 8;
            flags |= PRECISION;
        } else if (spec == 'e' || spec == 'E' || spec == 'f' || spec == 'g' || spec == 'G') {
            if (!(flags & PRECISION))
                f->precision = 6;
            f->real[0] = *(*args)++;
            f->real[1] = *(*args)++;
            f->prefix = 0;
            flags |= FLOATING;
        } else {
            const Byte *str = 0;
            int length = 1;
            if (spec == 's') {
                str = (const Byte *)*(*args)++;
                length = 0;
                while ((!(flags & PRECISION) || length < f->precision) && str[length])
                    ++length;
            } else if (spec == 'c')
                spec = *(*args)++;
            if (!(flags & LEFT))
                count += repeat(f, stream, flags & ZERO ? '0' : ' ', width - length);
            if (str) {
                for (int i = 0; i < length; ++i)
                    f->put(str[i], stream);
            } else
                f->put(spec, stream);
            count += length;
            if (flags & LEFT)
                count += repeat(f, stream, ' ', width - length);
            continue;
        }
        f->width = width;
        f->flags = flags;
        count += format_number(stream, spec, f, value);
    }
    return f->finish(stream) ? -1 : count;
}

int format_buffer(Byte *out, const Byte *text, Word **args) {
    Format f;
    // First %x or %X, %llo uses the word already present to initial SP - 36. Retake this
    // location regardless of the arrangement chosen by CCG.
    const Byte *const *slot = (const Byte *const *)__builtin_dwarf_cfa() - 9;
    __asm__ volatile("ldr %0, [%1]" : "=l"(f.digits) : "l"(slot) : "memory");
    f.put = format_put;
    f.finish = (int (*)(void *))0x08022f03;
    int count = format_stream(&out, text, args, &f);
    *out = 0;
    return count;
}
