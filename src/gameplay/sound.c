// Sound (noise, music, mix), image waiting, backup and matrices.
#include "actor_types.h"

// Without this, CCG believes r0 intact after a neighbouring function whose return is "pop {r0},
// bx r0".
#pragma GCC optimize("no-ipa-ra")

#define REG16(address) (*(volatile uint16_t *)(address))
#define REG32(address) (*(volatile uint32_t *)(address))

// Sound voice, as in services.c.
typedef struct {
    int32_t position, step;    // 1/16384 d
    uint32_t data;             // +8
    uint16_t left, right;      // +12
    uint8_t changes;           // +16: 1 active, 2 frequency, 4 starting, 8 sample, 16 volume
    uint8_t mode;              // +17 : 1 loop, 2 round trip, 4 back
    uint8_t volume;            // +18
    int8_t pan;                // +19
    uint16_t rate, pad22;      // +20
    uintptr_t mix;             // +24
    int32_t speed, start, end; // +28
    uintptr_t sample;          // +40
    void *owner;               // +44
    uint32_t pitch;            // +48
    uint8_t master, pad53[3];  // +52
    uint32_t pad56[2];
} Voice;
_Static_assert(sizeof(Voice) == 64, "Voice");

// Music track: one voice, the state of the effects, then the line read (from +88).
typedef struct Track Track;
struct Track {
    Voice voice;
    uint32_t pitch, target; // +64: frequency without vibrato, slide goal
    int8_t volume;          // +72
    uint8_t pan;            // +73
    uint8_t flags;          // +74: bits 0 and 1 effect at each step, 4 current note, 8 goal set
    uint8_t step;           // +75: not volume
    uint8_t volume_slide, slide, retrigger; // +76: last non-zero parameters
    uint8_t speed, depth, phase;            // +79 : vibrato
    uint8_t wait, pad83;                    // +82
    uintptr_t tick;                         // +84: effect of each step
    uint8_t mask, last_mask; // +88 : 0x11 note, 0x22 sample, 0x44 volume, 0x88 effect
    uint8_t note, sample, row_volume, effect, param, byte95; // +90
};
_Static_assert(sizeof(Track) == 96, "Track");

typedef struct {
    const uint8_t *const *patterns; // number of lines, then lines
    const uint8_t *order;           // +4: 255 at the end
    uintptr_t samples;              // +8: 12 byte cards
    const uint8_t *masks;           // +12: common masks
    uint8_t tempo, speed;           // +16
} Song;

#define TRACKS 15
#define EFFECTS_COUNT 16
typedef struct {
    uint8_t ticks, row, rows, speed, tempo, playing; // ticks: not remaining in line
    uint16_t length, left;                           // +6: step samples, remaining
    uint16_t pad10;
    const Song *song;     // +12
    int32_t order;        // +16
    const uint8_t *data;  // +20
    Track tracks[TRACKS]; // +24
} Player;
_Static_assert(sizeof(Player) == 1464, "Player");

// Sound engine (030026BC).
typedef struct {
    volatile int32_t busy, now;   // Now: Bytes played, advanced by the interruption of the DMA
    int32_t done;                 // +8
    Player music;                 // +12
    Voice effects[EFFECTS_COUNT]; // +1476
    uint32_t buffer[512];         // +2500
} Sound;
_Static_assert(__builtin_offsetof(Sound, buffer) == 0x9c4, "Sound");

// Table of interruptions (03000E3C).
typedef struct {
    uintptr_t handlers[14];
    union {
        int16_t seen; // +56: interruptions since the beginning of the waiting period
        volatile uint16_t seen_bits;
    };
    int16_t pad58;
    volatile int32_t slack; // +60
} Interrupts;
#define INTERRUPTS ((Interrupts *)0x03000e3c)
#define SOUND ((Sound *)0x030026bc)
#define MUSIC (&SOUND->music)

// Addresses of these two, placed in the cartridge.
typedef struct {
    Interrupts *interrupts;
    Sound *sound;
} Places;
#define PLACES ((Places *const)0x087d6964)

// Keep an address or index in a registry: CCG no longer folds it in each access.
#define HOLD(value) __asm__ volatile("" : "+l"(value))
// Cut a block: CCG forgets the constants already loaded. No code.
#define CUT(label)                                                                                 \
    __asm__ goto("" : : : : label);                                                                \
    __asm__ volatile("");                                                                          \
    label:
// Copy to a second registry, like the original compiler.
#define COPY(to, from) __asm__ volatile("" : "=&l"(to) : "0"(from), "l"(from))

#define PERIODS ((const uint32_t *)0x087d61ac)
#define UP ((const uint16_t *)0x087d648c)      // 14 bit reports
#define DOWN ((const uint16_t *)0x087d670c)    // 16 bits
#define FINE_UP ((const uint16_t *)0x087d640c) // 15 bits
#define FINE_DOWN ((const uint16_t *)0x087d668c)
#define WAVE ((const int8_t *)0x087d690c)
#define EFFECT_TABLE ((const uintptr_t *)0x087d638c)
#define SLIDES ((const uintptr_t *)0x087d694c)

// ROM addresses in the tracks: a track always keeps those in the cartridge.
#define TICK_VOLUME_DOWN 0x08020399
#define TICK_VOLUME_UP 0x080203c7
#define TICK_SLIDE_DOWN 0x08020479
#define TICK_SLIDE_UP 0x08020507
#define TICK_REACH_DOWN 0x080205b1
#define TICK_REACH_UP 0x080205f3
#define TICK_VIBRATO 0x080206a9
#define TICK_VIBRATO_DOWN 0x08020741
#define TICK_VIBRATO_UP 0x0802076b
#define TICK_RETRIGGER 0x08020985
#define TICK_DELAY 0x080209e5

#define UPDATE_VOICE CALL(void (*)(Voice *), 0x0801fe87)
#define MIX_VOICE CALL(void (*)(Voice *, uint32_t *, int), 0x0801ff23)
#define DIVIDE CALL(int (*)(int, int), 0x080223e1) // second argument divided by the first
#define COPY_MIX CALL(void (*)(uintptr_t, uintptr_t, const uint32_t *, int), 0x08023ba1)

typedef struct {
    volatile uint32_t source, target;
    volatile uint16_t count, control;
} Dma;
typedef struct {
    uint32_t source, target;
    uint16_t count, control;
} PlainDma;
#define DMA_3 ((Dma *)0x040000d4)

// Non-volatile records: each entry passes through WRITE, which keeps it order without extending
// the short values.
#define WRITE(place, value)                                                                        \
    do {                                                                                           \
        (place) = (value);                                                                         \
        __asm__("" : : : "memory");                                                                \
    } while (0)
typedef struct {
    uint16_t count, control;
} Timer;
#define TIMER_0 ((Timer *)0x04000100)
typedef struct {
    uint16_t enabled, seen, wait, pad6, master;
} InterruptControl;
#define INTERRUPT_CONTROL ((InterruptControl *)0x04000200)
typedef struct {
    uint16_t control, green, status;
    volatile uint8_t line, pad7;
} Display;
#define DISPLAY ((Display *)0x04000000)
typedef struct {
    uint16_t volume, mix, master, pad6[27];
    uint32_t dma_1_source;
} SoundControl;
#define SOUND_CONTROL ((SoundControl *)0x04000080)
// End of AMD 1 (left) and AMD 2 (right), starting from 040000C0.
typedef struct {
    uint32_t left;
    uint16_t left_count, left_control;
    uint32_t right_source, right;
    uint16_t right_count, right_control;
} SoundDma;

static inline __attribute__((always_inline)) void start_dma(uintptr_t from, uintptr_t to,
                                                            unsigned count, unsigned control) {
    __asm__ volatile("" : : : "memory");
    DMA_3->source = from;
    DMA_3->target = to;
    DMA_3->count = count;
    DMA_3->control = control;
    __asm__ volatile("" : : : "memory");
}

static inline __attribute__((always_inline)) void copy_voice(const Voice *from, Voice *to) {
    start_dma((uintptr_t)from, (uintptr_t)to, 16, 0x8400);
}

// 080200BC. Stop all voices.
void stop_effects(Voice *v) {
    for (int i = 0; i < EFFECTS_COUNT; i++, v++)
        v->changes &= ~1;
}

// 080200D2. Stop the first active voice that plays this sample.
void stop_effect(Voice *v, uintptr_t sample) {
    for (int i = 0; i < EFFECTS_COUNT; i++, v++) {
        if (v->changes & 1 && v->sample == sample) {
            v->changes &= ~1;
            return;
        }
    }
}

// 080200FE. Same thing, including volume and position.
void stop_exact_effect(Voice *v, uintptr_t sample, int volume, int pan) {
    for (int i = 0; i < EFFECTS_COUNT; i++, v++) {
        if (v->changes & 1 && v->sample == sample && v->volume == volume && v->pan == pan) {
            v->changes &= ~1;
            return;
        }
    }
}

// 0802014C. Plays a sample on the first free voice; zero if there is none.
Voice *play_effect(Voice *v, uintptr_t sample, int volume, int pan) {
    for (int i = 0; i < EFFECTS_COUNT; i++) {
        HOLD(i);
        if (__builtin_expect((v[i].changes << 31) != 0, 0))
            continue;
        HOLD(i);
        v += i;
        int pitch = 1 << 14;
        HOLD(pitch);
        v->sample = sample;
        v->pitch = pitch;
        v->volume = volume;
        v->pan = pan;
        v->changes = 31;
        int spare; // one copy too: the return of the ROM (pop, bx) lasts as much more
        COPY(spare, i);
        return v;
    }
    return 0;
}

// 0802017C. Copy one voice on the first free; no known caller.
void add_effect_voice(Voice *v, const Voice *from) {
    for (int i = 0; i < EFFECTS_COUNT; i++, v++) {
        if (v->changes & 1)
            continue;
        copy_voice(from, v);
        return;
    }
}

// 080201A6. Number of active voices; none known.
int count_effects(const Voice *v) {
    int count = 0;
    for (int i = 0; i < EFFECTS_COUNT; i++, v++)
        count += v->changes & 1;
    return count;
}

// 080201C0
void clear_effects(Voice *v) {
    for (int i = 0; i < EFFECTS_COUNT; i++) {
        HOLD(i);
        v[i].changes = 0;
    }
}

// 080201D2
void update_effects(Voice *v) {
    for (int i = 0; i < EFFECTS_COUNT; i++) {
        HOLD(i);
        UPDATE_VOICE(&v[i]);
    }
}

// 080201E8
void mix_effects(Voice *v, uint32_t *out, int count) {
    for (int i = 0; i < EFFECTS_COUNT; i++) {
        HOLD(i);
        MIX_VOICE(&v[i], out, count);
    }
}

// 08020206
void set_effects_volume(Voice *v, int volume) {
    for (int i = 0; i < EFFECTS_COUNT; i++, v++) {
        v->master = volume;
        v->changes |= 16;
    }
}

static inline int looping(const Voice *v) {
    return !(0x101 & ~*(const uint16_t *)&v->changes); // active and looped
}

// 08020228. Puts the voices aside in loop. Tas full: the ROM also writes at zero address.
Voice *suspend_effects(Voice *v) {
    Voice *saved = CALL(Voice * (*)(int), ALLOC)(EFFECTS_COUNT * sizeof(Voice)), *to = saved;
    __asm__("" : "+r"(to));
    clear_effects(saved);
    for (int i = 0; i < EFFECTS_COUNT; i++, v++) {
        if (!looping(v))
            continue;
        v->changes &= ~1;
        copy_voice(v, to);
        to->changes |= 1;
        to++;
    }
    return saved;
}

// 08020280. Re-set the voices set aside on the free voices, then release the copy.
void resume_effects(Voice *v, Voice *saved) {
    const Voice *from = saved;
    for (int i = 0; i < EFFECTS_COUNT; i++, from++)
        if (looping(from))
            add_effect_voice(v, from);
    CALL(void (*)(void *), FREE)(saved);
}

// Called every step for fifteen tracks: the size is given to speed, otherwise images change.
#pragma GCC push_options
#pragma GCC optimize("O2", "no-ipa-ra")

static inline void set_pitch(Track *t, uint32_t pitch) {
    t->pitch = pitch;
    t->voice.pitch = pitch;
    t->voice.changes |= 2;
}

static inline void set_volume(Track *t, unsigned volume) {
    t->volume = volume;
    t->voice.volume = volume;
    t->voice.changes |= 16;
}

// 080202D0. Effects 0 and without proper role: plays the note of the line, or changes only the
// volume.
void start_note(Track *t) {
    unsigned mask = t->mask;
    if (mask & 0x11) {
        unsigned note = t->note;
        if (note == 255) { // end of note
            t->flags &= ~4;
            t->voice.changes &= ~1;
            return;
        }
        uint32_t pitch = PERIODS[note];
        t->volume = t->row_volume;
        t->pitch = pitch;
        t->flags = 4;
        t->voice.pitch = pitch;
        t->voice.volume = t->row_volume;
        if (mask & 0x20) { // Same sample
            t->voice.changes |= 23;
        } else {
            t->voice.sample = MUSIC->song->samples + t->sample * 12;
            t->voice.changes |= 31;
        }
    } else if (mask & 0x44) {
        set_volume(t, t->row_volume);
    }
}

// 08020360. Effect 1: not per line.
void effect_speed(Track *t) {
    start_note(t);
    MUSIC->speed = t->param;
}

// 08020376. Effect 2: goes to the reason requested after this line.
void effect_jump(Track *t) {
    start_note(t);
    MUSIC->row = MUSIC->rows - 1;
    MUSIC->order = t->param - 1;
}

// 08020398
void lower_volume(Track *t) {
    int volume = (int8_t)(t->volume - t->step);
    if (volume <= 0) {
        volume = 0;
        t->flags &= ~3;
    }
    set_volume(t, volume);
}

// 080203C6
void raise_volume(Track *t) {
    int volume = (int8_t)(t->volume + t->step);
    if (volume >= 64) {
        volume = 64;
        t->flags &= ~3;
    }
    set_volume(t, volume);
}

// Volume parameter: x0 rises, 0x descends, xF and Fx only once. Returns 1 (mount) or 2 (down) if
// the effect continues at each step, 0 if it is finished, -1 if
// the parameter does not mean anything.
static int read_volume_slide(Track *t) {
    unsigned p = t->volume_slide, low = p & 15, high = p >> 4;
    if (!low) {
        t->step = high;
        return 1;
    }
    if (!high) {
        t->step = p;
        return 2;
    }
    if (low == 15) {
        t->step = high;
        raise_volume(t);
        return 0;
    }
    if (high == 15) {
        t->step = low;
        lower_volume(t);
        return 0;
    }
    return -1;
}

// A step of 15 is also taking action right away.
static void slide_at_once(Track *t, int way) {
    if (t->step != 15)
        return;
    if (way == 1)
        raise_volume(t);
    else
        lower_volume(t);
}

// 080203F4. Effect 4: Slide in volume.
void effect_volume_slide(Track *t) {
    start_note(t);
    if (t->param)
        t->volume_slide = t->param;
    int way = read_volume_slide(t);
    if (way <= 0)
        return;
    t->tick = way == 1 ? TICK_VOLUME_UP : TICK_VOLUME_DOWN;
    t->flags |= 1;
    slide_at_once(t, way);
}

// 08020478
void slide_down(Track *t) { set_pitch(t, t->pitch * DOWN[t->slide] >> 16); }

// 08020496. Effect 5: slip to the grave; Fx and Ex only once, Ex finer.
void effect_slide_down(Track *t) {
    start_note(t);
    if (t->param)
        t->slide = t->param;
    if (!(t->flags & 4))
        return;
    unsigned p = t->slide, high = p >> 4;
    if (high == 15) {
        set_pitch(t, t->pitch * DOWN[p & 15] >> 16);
    } else if (high == 14) {
        set_pitch(t, t->pitch * FINE_DOWN[p & 15] >> 16);
    } else {
        t->tick = TICK_SLIDE_DOWN;
        t->flags |= 1;
    }
}

// 08020506
void slide_up(Track *t) { set_pitch(t, t->pitch * UP[t->slide] >> 14); }

// 08020524. Effect 6: Sliding towards the eagle.
void effect_slide_up(Track *t) {
    start_note(t);
    if (t->param)
        t->slide = t->param;
    if (!(t->flags & 4))
        return;
    unsigned p = t->slide, high = p >> 4;
    if (high == 15) {
        set_pitch(t, t->pitch * UP[p & 15] >> 14);
    } else if (high == 14) {
        set_pitch(t, t->pitch * FINE_UP[p & 15] >> 15);
    } else {
        t->tick = TICK_SLIDE_UP;
        t->flags |= 1;
    }
}

// 080205B0. Get down to the goal.
void reach_down(Track *t) {
    uint32_t pitch = t->pitch * DOWN[t->slide] >> 16;
    if (pitch < t->target) {
        pitch = t->target;
        t->flags &= ~11;
    }
    set_pitch(t, pitch);
}

// 080205F2. Go up to the goal.
void reach_up(Track *t) {
    uint32_t pitch = t->pitch * UP[t->slide] >> 14;
    if (pitch > t->target) {
        pitch = t->target;
        t->flags &= ~11;
    }
    set_pitch(t, pitch);
}

// 08020634. Effect 7: slides to the note of the line without restarting it.
void effect_reach(Track *t) {
    if (t->param)
        t->slide = t->param;
    unsigned flags = t->flags, mask = t->mask;
    if (!(flags & 4))
        return;
    if (mask & 0x11) {
        if (t->note != 255) {
            t->target = PERIODS[t->note];
            flags |= 8;
        } else {
            flags = 0;
        }
    }
    if (flags & 8) {
        t->tick = t->target > t->pitch ? TICK_REACH_UP : TICK_REACH_DOWN;
        t->flags = flags | 1;
    }
    if (mask & 0x44)
        set_volume(t, t->row_volume);
}

// 080206A8. Vibrato: the frequency of the voice is different from that of the track.
void vibrate(Track *t) {
    unsigned phase = (t->phase + t->speed) & 63;
    t->phase = phase;
    int offset = t->depth * WAVE[phase] >> 6;
    t->voice.pitch =
        offset < 0 ? t->pitch * FINE_DOWN[-offset] >> 16 : t->pitch * FINE_UP[offset] >> 15;
    t->voice.changes |= 2;
}

// 080206F0. Effect 8: vibrato.
void effect_vibrato(Track *t) {
    start_note(t);
    if (!(t->flags & 4))
        return;
    if (t->mask & 0x11)
        t->phase = 0;
    unsigned p = t->param;
    if (p & 15)
        t->depth = (p & 15) * 4;
    if (p >> 4)
        t->speed = p >> 4;
    t->tick = TICK_VIBRATO;
    t->flags |= 1;
    vibrate(t);
}

// 08020740. Vibrato and volume that drops.
void vibrate_down(Track *t) {
    int volume = (int8_t)(t->volume - t->step);
    if (volume <= 0) {
        volume = 0;
        t->tick = TICK_VIBRATO;
    }
    set_volume(t, volume);
    vibrate(t);
}

// 0802076A. Vibrato and volume rising.
void vibrate_up(Track *t) {
    int volume = (int8_t)(t->volume + t->step);
    if (volume >= 64) {
        volume = 64;
        t->tick = TICK_VIBRATO;
    }
    set_volume(t, volume);
    vibrate(t);
}

// 08020794. Effect 11: Vibrato and volume slip.
void effect_vibrato_volume(Track *t) {
    start_note(t);
    if (t->param)
        t->volume_slide = t->param;
    if (!(t->flags & 4))
        return;
    if (t->mask & 0x11)
        t->phase = 0;
    int way = read_volume_slide(t);
    if (way > 0) {
        t->tick = way == 1 ? TICK_VIBRATO_UP : TICK_VIBRATO_DOWN;
        slide_at_once(t, way);
    } else if (!way) {
        t->tick = TICK_VIBRATO;
    }
    t->flags |= 1;
    vibrate(t);
}

// 08020858. Effect 12: slip to note and slide volume.
void effect_reach_volume(Track *t) {
    if (t->param)
        t->volume_slide = t->param;
    if (!(t->flags & 4))
        return;
    if (t->mask & 0x44)
        set_volume(t, t->row_volume);
    int way = read_volume_slide(t);
    if (way > 0)
        slide_at_once(t, way);
    else
        way = 0;
    if (t->mask & 0x11) {
        if (t->note == 255)
            return;
        t->target = PERIODS[t->note];
        t->flags |= 8;
    }
    // Without a goal, the ROM first chooses the volume alone, then crushes this choice.
    t->tick = SLIDES[t->target > t->pitch ? way : way + 3];
    t->flags |= 1;
}

// 08020958. Effect 15: 256-fold start peram samples.
void effect_offset(Track *t) {
    start_note(t);
    if (!(t->mask & 0x11))
        return;
    t->voice.position = t->param << 22;
    t->voice.changes &= ~4;
    t->voice.mode &= ~4;
}

// 08020984. Reissue the note when the account is out.
void retrigger(Track *t) {
    if (--t->wait)
        return;
    t->voice.changes |= 5;
    t->wait = t->retrigger & 15;
    t->flags |= 4;
}

// 080209B0. Effect 17: Repeated note.
void effect_retrigger(Track *t) {
    start_note(t);
    if (t->param)
        t->retrigger = t->param;
    t->tick = TICK_RETRIGGER;
    t->wait = t->retrigger & 15;
    t->flags = (t->flags & ~3) + 2;
}

// 080209E4
void delay_note(Track *t) {
    if (!--t->wait)
        start_note(t);
}

// 080209FC. Effect 27: delayed note.
void effect_delay(Track *t) {
    t->wait = t->param;
    t->tick = TICK_DELAY;
    t->flags = (t->flags & ~3) + 2;
}

// 08020A16. Tempo; no known caller.
void set_tempo(Player *p, int tempo) {
    p->tempo = tempo;
    p->length = DIVIDE(tempo, 40000);
}

// 08020A28. Effect 20: tempo.
void effect_tempo(Track *t) {
    start_note(t);
    set_tempo(MUSIC, t->param);
}

// 08020A46. Effect 21: vibrato four times thinner.
void effect_fine_vibrato(Track *t) {
    start_note(t);
    if (t->mask & 0x11)
        t->phase = 0;
    unsigned p = t->param;
    if (p & 15)
        t->depth = p & 15;
    if (p >> 4)
        t->speed = p >> 4;
    t->tick = TICK_VIBRATO;
    t->flags |= 1;
    vibrate(t);
}

// 08020A92. Effect 24: left-right position.
void effect_pan(Track *t) {
    start_note(t);
    t->pan = t->param;
    t->voice.pan = t->param;
    t->voice.changes |= 16;
}

// Sliding towards the goal and volume together. Goal achieved: remains the volume. Volume at
// the end: the ROM always installs the descent towards the goal, even when climbing.
static inline __attribute__((always_inline)) void reach_with_volume(Track *t, uint32_t pitch,
                                                                    int passed, int up) {
    if (passed) {
        set_pitch(t, t->target);
        t->flags &= ~8;
        t->tick = up ? TICK_VOLUME_UP : TICK_VOLUME_DOWN;
        if (up)
            raise_volume(t);
        else
            lower_volume(t);
        return;
    }
    set_pitch(t, pitch);
    int volume = (int8_t)(up ? t->volume + t->step : t->volume - t->step);
    if (up ? volume >= 64 : volume <= 0) {
        volume = up ? 64 : 0;
        t->tick = TICK_REACH_DOWN;
    }
    set_volume(t, volume);
}

// 08020AB2. Towards the acute, rising volume; the ROM stops below the goal, so immediately.
void reach_up_louder(Track *t) {
    uint32_t pitch = t->pitch * UP[t->slide] >> 14;
    reach_with_volume(t, pitch, pitch < t->target, 1);
}

// 08020B16
void reach_down_louder(Track *t) {
    uint32_t pitch = t->pitch * DOWN[t->slide] >> 16;
    reach_with_volume(t, pitch, pitch < t->target, 1);
}

// 08020BA8
void reach_up_softer(Track *t) {
    uint32_t pitch = t->pitch * UP[t->slide] >> 14;
    reach_with_volume(t, pitch, pitch > t->target, 0);
}

// 08020C0C
void reach_down_softer(Track *t) {
    uint32_t pitch = t->pitch * DOWN[t->slide] >> 16;
    reach_with_volume(t, pitch, pitch < t->target, 0);
}

// 08020C70. First step in a line.
void play_track_row(Track *t) {
    unsigned flags = t->flags & ~3;
    t->flags = flags;
    if (flags & 4 && t->voice.pitch != t->pitch) { // end of vibrato
        t->voice.pitch = t->pitch;
        t->voice.changes |= 2;
    }
    if (t->mask)
        CALL(void (*)(Track *), EFFECT_TABLE[t->mask & 0x88 ? t->effect : 0])(t);
}

// 08020CB4. No subsequent; bit 1 only requests an ongoing note.
void tick_track(Track *t) {
    unsigned flags = t->flags, kind = flags & 3;
    if (kind && (kind != 1 || flags & 4))
        CALL(void (*)(Track *), t->tick)(t);
}

// 08020CD0. Read the following line: track and mask, then fields announced by the mask.
void read_row(Player *p) {
    const uint8_t *data;
    if (++p->row >= p->rows) {
        const Song *song = p->song;
        int order = p->order + 1;
        if (song->order[order] == 255)
            order = 0;
        p->order = order;
        data = song->patterns[song->order[order]];
        p->row = 0;
        p->rows = *data++;
    } else {
        data = p->data;
    }
    for (int i = 0; i < TRACKS; i++)
        p->tracks[i].mask = 0;
    unsigned head;
    while ((head = *data++)) {
        Track *t = &p->tracks[(int)(head & 15) - 1];
        unsigned mask, kind = head >> 4;
        if (!kind)
            t->last_mask = mask = *data++;
        else if (kind == 1)
            mask = t->last_mask;
        else
            mask = p->song->masks[kind - 2];
        t->mask = mask;
        if (mask & 1)
            t->note = *data++;
        if (mask & 2)
            t->sample = *data++;
        if (mask & 4)
            t->row_volume = *data++;
        if (mask & 8) {
            t->effect = *data++;
            t->param = *data++;
        }
    }
    p->data = data;
}

// 08020DBC. A step from the music.
void tick_music(Player *p) {
    if (!--p->ticks) {
        read_row(p);
        for (int i = 0; i < TRACKS; i++)
            play_track_row(&p->tracks[i]);
        p->ticks = p->speed;
    } else {
        for (int i = 0; i < TRACKS; i++)
            tick_track(&p->tracks[i]);
    }
    for (int i = 0; i < TRACKS; i++)
        UPDATE_VOICE(&p->tracks[i].voice);
}

// 08020E44. No known caller.
void mix_tracks(Player *p, uint32_t *out, int count) {
    for (int i = 0; i < TRACKS; i++)
        MIX_VOICE(&p->tracks[i].voice, out, count);
}

#pragma GCC pop_options

// Track i, without multiplication.
static inline __attribute__((always_inline)) Track *track_at(Player *p, int i) {
    int at = i * 2;
    HOLD(at);
    at = (at + i) << 5;
    HOLD(at);
    uint8_t *t = (uint8_t *)p + at;
    HOLD(t);
    return (Track *)(t + 24);
}

// 08020E68. Adds count music samples, moving one step forward when necessary.
void mix_music(Player *p, uint32_t *out, int count) {
    if (p->playing != 1)
        return;
    for (;;) {
        int left = p->left;
        if (__builtin_expect(left >= count, 1)) {
            for (int i = 0; i < TRACKS; i++) {
                HOLD(i);
                MIX_VOICE(&track_at(p, i)->voice, out, count);
            }
            p->left -= count;
            return;
        }
        if (left) {
            volatile int part = left; // in the stack
            for (int i = 0; i < TRACKS; i++) {
                HOLD(i);
                Track *t = track_at(p, i);
                HOLD(t);
                MIX_VOICE(&t->voice, out, part);
            }
            left = p->left;
            out += left;
            count -= left;
        }
        tick_music(p);
        p->left = p->length;
    }
}

// 08020ED2
void clear_tracks(Player *p) {
    int i = 0, zero = 0;
    HOLD(i);
    HOLD(zero);
    Player *from; // one copy too: the return of the ROM (pop, bx) lasts as much more
    COPY(from, p);
    do {
        Track *t = track_at(from, i);
        HOLD(t);
        int flags = 74; // far from the track: three separate addresses
        HOLD(flags);
        ((uint8_t *)t)[flags] = zero;
        HOLD(zero);
        uint8_t *line = (uint8_t *)t + 80;
        HOLD(line);
        line[15] = zero;
        HOLD(zero);
        line[8] = zero;
        HOLD(zero);
        t->voice.changes = zero;
        i++;
        HOLD(i);
        t->voice.owner = t;
    } while (i < TRACKS);
}

// 08020EFC. Throw a piece.
void start_music(Player *p, const Song *song) {
    p->rows = 1;
    p->ticks = 1;
    p->row = 0;
    p->song = song;
    p->speed = song->speed;
    p->order = -1;
    clear_tracks(p);
    set_tempo(p, song->tempo);
    p->playing = 1;
}

// 08020F46. Cut the tracks; the next line will be the first of the following pattern.
void skip_pattern(Player *p) {
    clear_tracks(p);
    p->row = p->rows;
    p->ticks = 1;
}

// 08020F78
void set_music_volume(Player *p, int volume) {
    Track *t = p->tracks;
    for (int i = 0; i < TRACKS; i++, t++) {
        t->voice.master = volume;
        t->voice.changes |= 16;
    }
}

// 08020FA4. Prepare the buffers, the two DMAs of the sound and the clock 0.
void start_sound(Sound *s) {
    int none = 0;
    HOLD(none);
    s->now = none;
    s->done = none;
    s->busy = none;
    volatile uint32_t *zero = (volatile uint32_t *)0x03003914;
    HOLD(zero);
    *zero = none;
    PlainDma *dma = (PlainDma *)DMA_3;
    HOLD(dma);
    uintptr_t source;
    COPY(source, zero);
    WRITE(dma->source, source);
    int memory = 1 << 25;
    HOLD(memory);
    WRITE(dma->target, memory);
    WRITE(dma->count, (uintptr_t)dma >> 17); // 512
    int mode = 0x85;
    HOLD(mode);
    WRITE(dma->control, mode << 8);
    Voice *effects = s->effects;
    HOLD(effects);
    clear_effects(effects);
    Player *music = &s->music;
    HOLD(music);
    clear_tracks(music);
    SoundControl *sound = SOUND_CONTROL;
    HOLD(sound);
    unsigned on = 0x80;
    HOLD(on);
    int value = 0x9a0e; // int: the constant keeps its zeros of head
    HOLD(value);
    WRITE(sound->master, on);
    HOLD(on);
    WRITE(sound->mix, value);
    WRITE(sound->dma_1_source, on << 18);
    uintptr_t left = 0x040000a0;
    HOLD(left);
    SoundDma *output = (SoundDma *)(left + 32);
    HOLD(output);
    WRITE(output->left, left);
    int count = 4;
    HOLD(count);
    WRITE(output->left_count, count);
    value = 0xb660;
    HOLD(value);
    WRITE(output->left_control, value);
    WRITE(output->right_source, 0x02000600);
    WRITE(output->right, 0x040000a4);
    CUT(right);
    count = 4;
    HOLD(count);
    WRITE(output->right_count, count);
    value = 0xf660;
    HOLD(value);
    WRITE(output->right_control, value);
    WRITE(sound->volume, none);
    Places *places = PLACES;
    HOLD(places);
    uintptr_t handler = 0x03000798; // code of the ROM copied in IWRAM
    HOLD(handler);
    places->interrupts->handlers[10] = handler;
    InterruptControl *control = INTERRUPT_CONTROL;
    HOLD(control);
    unsigned bit = on << 3;
    HOLD(bit);
    bit |= control->enabled;
    CUT(again); // The address is reread, as in the ROM
    control = INTERRUPT_CONTROL;
    HOLD(control);
    WRITE(control->enabled, bit);
    uintptr_t before = (uintptr_t)control - 255;
    HOLD(before);
    value = (int16_t)0xfbe6;
    HOLD(value);
    Timer *timer = (Timer *)(before - 1);
    WRITE(timer->count, value);
    HOLD(on);
    WRITE(timer->control, on);
    set_music_volume(music, 4);
    set_effects_volume(effects, 8);
}

// 080211F0. Waits for one of the interruptions requested. Waiting for the image notes
// the remaining time.
void wait_interrupt(Interrupts *v, int mask) {
    if (mask << 31 < 0) { // bit 0 : image
        if (__builtin_expect(v->seen_bits << 31 < 0, 1)) {
            v->slack = 100; // image already passed
        } else {
            Display *display = DISPLAY;
            HOLD(display);
            int line = display->line;
            line -= 160;
            if (line < 0) {
                HOLD(line);
                line += 227;
            }
            v->slack = line * 0x70e4 >> 16;
        }
    }
    v->seen = 0;
    do
        __asm__ volatile("svc 2" : : : "r0", "r1", "r2", "r3", "cc", "memory");
    while (!(v->seen & mask));
    v->seen_bits &= ~mask;
}

// 0802105C. Cut the clock and DMA sound.
void cut_sound(void) {
    REG16(0x04000102) = 0;
    REG16(0x040000c6) = 0;
    REG16(0x040000d2) = 0;
}

// 0802103C. Cuts the sound after the end of the buffer.
void stop_sound(void) {
    wait_interrupt(INTERRUPTS, 0x400);
    cut_sound();
    REG16(0x04000084) = 0;
}

// 0802106A
void pause_sound(Sound *s) {
    (void)s;
    wait_interrupt(PLACES->interrupts, 0x400);
    Timer *timer = TIMER_0;
    HOLD(timer);
    WRITE(timer->control, 0);
}

// 08021080
void resume_sound(Sound *s) {
    (void)s;
    Timer *timer = TIMER_0;
    HOLD(timer);
    WRITE(timer->control, 0x80);
}

// Copy cut by the end of a ring: the preceding end, then the continuation.
static inline __attribute__((always_inline)) void copy_first(int at, int over,
                                                             const uint32_t *mixed,
                                                             volatile int *first,
                                                             volatile int *rest, uintptr_t base) {
    int wrapped = base == 0x02000200; // the ROM then pulls the left of the right
    HOLD(over);
    HOLD(base);
    *rest = over;
    uintptr_t right = at + base;
    HOLD(right);
    uintptr_t left = wrapped ? base << 16 : 0x02000000;
    HOLD(left);
    HOLD(mixed);
    left += at;
    HOLD(left);
    int count = *first;
    HOLD(count);
    COPY_MIX(left, right, mixed, count);
}

static inline __attribute__((always_inline)) void copy_rest(Sound *s, int first, uintptr_t left,
                                                            uintptr_t right, volatile int *rest) {
    int left_first = left == 0x02000000;
    int offset = 0x9c4; // mixture, after already copied samples
    HOLD(offset);
    const uint32_t *mixed = (const uint32_t *)((uint8_t *)s + first * 4 + offset);
    HOLD(mixed);
    if (left_first)
        HOLD(left);
    HOLD(right);
    if (!left_first)
        HOLD(left);
    int count = *rest;
    HOLD(count);
    COPY_MIX(left, right, mixed, count);
}

// 08021088. Mixes what has been played since the last passage, at least 64 samples. The left
// and right buffers form two rings of 1024 bytes; the right one begins with its second half.
void mix_sound(Sound *s) {
    volatile int remaining, stop, first, rest; // in the stack, like the ROM
    Voice *volatile voices;
    s->busy = 1;
    int now = s->now, at = s->done;
    int count = (unsigned)(now - at) << 22 >> 22;
    HOLD(count);
    remaining = count;
    if (count < 64)
        goto end;
    s->done = now;
    Voice *effects = s->effects;
    HOLD(effects);
    voices = effects;
    update_effects(effects);
    Player *music = &s->music;
    uint32_t *mixed = s->buffer;
    HOLD(mixed);
    do {
        int half = 1;
        HOLD(half);
        int part = remaining;
        half <<= 9; // 512
        HOLD(half);
        if (part > half)
            part = half;
        mix_music(music, mixed, part);
        mix_effects(voices, mixed, part);
        int stopped = at + part, limit = 1024;
        HOLD(stopped);
        HOLD(limit);
        stop = stopped;
        if (stopped > limit) {
            first = limit - at;
            copy_first(at, stopped - limit, mixed, &first, &rest, 0x02000200);
            copy_rest(s, first, 0x02000000, 0x02000600, &rest);
        } else if (limit = 512, at < limit) {
            HOLD(limit);
            if (stopped > limit) {
                first = limit - at;
                copy_first(at, stopped - limit, mixed, &first, &rest, 0x02000600);
                copy_rest(s, first, 0x02000200, 0x02000400, &rest);
            } else {
                uintptr_t base = 0x02000600;
                HOLD(base);
                COPY_MIX(at + 0x02000000, at + base, mixed, part);
            }
        } else {
            uintptr_t base = 0x02000200;
            HOLD(base);
            COPY_MIX(at + (base << 16), at + base, mixed, part);
        }
        unsigned high = (unsigned)stop << 22;
        HOLD(high);
        count = remaining;
        HOLD(count);
        at = high >> 22;
        HOLD(at);
        remaining = count -= part;
    } while (count);
    CUT(end);
    s->busy = 0;
}

// 080211D4. Interruption without effect.
void ignore_interrupt(void) {}

// 080211D6. Installs the copying switch in IWRAM and allows interruptions.
void start_interrupts(void) {
    volatile uint32_t *end = (volatile uint32_t *)0x03007fc0;
    InterruptControl *control = INTERRUPT_CONTROL;
    HOLD(end);
    end[15] = 0x03000824;
    HOLD(control);
    WRITE(control->enabled, 0x2000);
    int one = 1;
    WRITE(control->master, one);
    HOLD(one);
    WRITE(((Display *)(one << 26))->status, 24);
}

// 0802180C. Relaunch the console.
void restart_console(void) {
    stop_sound();
    REG16(0x04000208) = 0;
    REG16(0x04000000) = 0x80;
    for (uint32_t at = 0x04000010; at < 0x04000020; at += 2)
        REG16(at) = 0;
    __asm__ volatile("svc 0" : : : "r0", "r1", "r2", "r3", "cc", "memory");
}

// 08021838. Put the console on standby until Select, L and R together, then wait for them to
// be released.
void sleep_console(void) {
    const uint16_t *held = (const uint16_t *)(0x0300229c + 18);
    unsigned enabled = REG16(0x04000200), shown = REG16(0x04000000);
    REG16(0x04000000) = 0x80;
    for (int i = 0; i < 30; i++)
        wait_interrupt(INTERRUPTS, 1);
    REG16(0x04000200) = 0x3000;
    REG16(0x04000132) = 0xc304;
    __asm__ volatile("svc 3" : : : "r0", "r1", "r2", "r3", "cc", "memory");
    REG16(0x04000200) = enabled;
    REG16(0x04000132) = 0;
    REG16(0x04000000) = shown;
    do {
        wait_interrupt(INTERRUPTS, 1);
        CALL(void (*)(uintptr_t), 0x0801f3ad)(0x0300229c);
    } while (*held & 0x304);
}

#define SAVE_PLACES ((Places *)0x087d6d74)
#define SAVE_COPY (*(uint8_t **)0x03003898)

// 08021904. Reads all backup in a memory copy.
void load_save(int32_t *present) {
    int found;
    if (!CALL(int (*)(int), 0x08021d91)(64)) {
        found = 1;
        HOLD(found);
    } else {
        found = 0;
        HOLD(found);
    }
    *present = found;
    if (!found)
        return;
    Places *places = SAVE_PLACES;
    HOLD(places);
    uintptr_t *handler = &places->interrupts->handlers[6];
    HOLD(handler);
    CALL(int (*)(int, uintptr_t *), 0x08021df9)(3, handler);
    int one = 1;
    HOLD(one);
    int bytes = one << 13; // SAVE_BYTES
    HOLD(bytes);
    *handler |= one;
    uint8_t *copy = CALL(uint8_t * (*)(int), ALLOC)(bytes);
    SAVE_COPY = copy;
    pause_sound(places->sound); // nothing should cut off accesses: two interruptions remain
    InterruptControl *control = INTERRUPT_CONTROL;
    HOLD(control);
    unsigned enabled = control->enabled;
    WRITE(control->enabled, 0x2040);
    int i = 0;
    do
        CALL(int (*)(int, void *), 0x08021f7d)((uint16_t)(i >> 3), copy + i);
    while ((i += 8) < bytes);
    control = INTERRUPT_CONTROL;
    HOLD(control);
    WRITE(control->enabled, enabled);
    resume_sound(SAVE_PLACES->sound);
}

typedef struct {
    int32_t a, b, c, d, x, y;
} Matrix;
#define SINE ((const int32_t *)0x087d6974) // 256 angles, 16 bits

static inline int64_t multiply(int a, int b) {
    return CALL(int64_t(*)(int, int), 0x08022251)(a, b);
}

static inline int sum_products(int a, int b, int c, int d) {
    return (multiply(a, b) + multiply(c, d)) >> 10;
}

static inline void set_rotation(Matrix *m, int cosine, int sine) {
    m->a = m->d = cosine;
    m->b = -sine;
    m->c = sine;
    m->x = m->y = 0;
}

// 08021A58
void matrix_identity(Matrix *m) {
    m->a = m->d = 1024;
    m->b = m->c = m->x = m->y = 0;
}

// 08021A6E. Rotation, 256 angles; no known caller.
void matrix_turn(Matrix *m, int angle) {
    set_rotation(m, SINE[(angle + 64) & 255] >> 6, SINE[angle & 255] >> 6);
}

// 08021A98. Rotation, 1/1024 step angle.
void matrix_turn_fine(Matrix *m, const int32_t *angle) {
    int step = *angle >> 10, after = *angle & 1023, before = 1024 - after;
    int cosine = SINE[(step + 64) & 255] * before + SINE[(step + 65) & 255] * after;
    int sine = SINE[step & 255] * before + SINE[(step + 1) & 255] * after;
    set_rotation(m, cosine >> 16, sine >> 16);
}

// 08021AF2
void matrix_move(Matrix *m, const Point *p) {
    m->x += p->x << 10;
    m->y += p->y << 10;
}

// 08021B08. No known caller.
void matrix_move_back(Matrix *m, const Point *p) {
    m->x -= p->x << 10;
    m->y -= p->y << 10;
}

// 08021B1E. Product: m first, then n.
void matrix_multiply(Matrix *out, const Matrix *m, const Matrix *n) {
    Matrix r;
    r.a = sum_products(m->a, n->a, m->b, n->c);
    r.b = sum_products(m->a, n->b, m->b, n->d);
    r.c = sum_products(m->c, n->a, m->d, n->c);
    r.d = sum_products(m->c, n->b, m->d, n->d);
    r.x = sum_products(m->x, n->a, m->y, n->c) + n->x;
    r.y = sum_products(m->x, n->b, m->y, n->d) + n->y;
    *out = r;
}

// 08021C42. No known caller.
void matrix_scale(Matrix *m, const int32_t *scale) {
    int by = *scale;
    m->a = m->a * by >> 10;
    m->b = m->b * by >> 10;
    by = *scale; // relu: it can be part of the matrix
    m->c = m->c * by >> 10;
    m->d = m->d * by >> 10;
    by = *scale;
    m->x = m->x * by >> 10;
    m->y = m->y * by >> 10;
}

static inline void invert_move(Matrix *r, const Matrix *m) {
    r->x = (-m->x * r->a >> 10) - (m->y * r->c >> 10);
    r->y = (-m->x * r->b >> 10) - (m->y * r->d >> 10);
}

// 08021C7A. Inverse; no known caller.
void matrix_invert(Matrix *out, const Matrix *m) {
    Matrix r;
    int area = (m->a * m->d >> 10) - (m->b * m->c >> 10);
    r.a = DIVIDE(area, m->d << 10);
    r.b = DIVIDE(area, -m->b << 10);
    r.c = DIVIDE(area, -m->c << 10);
    r.d = DIVIDE(area, m->a << 10);
    invert_move(&r, m);
    *out = r;
}

// 08021D24. Inverse of a surface matrix 1.
void matrix_invert_unit(Matrix *out, const Matrix *m) {
    Matrix r = {m->d, -m->b, -m->c, m->a, 0, 0};
    invert_move(&r, m);
    *out = r;
}
