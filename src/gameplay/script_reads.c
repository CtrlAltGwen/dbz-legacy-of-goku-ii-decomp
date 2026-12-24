// ALFP 0, table 0802A1A0, readings and commands. Same stack as in dialog.c.
#include <stdint.h>

typedef struct {
    int32_t status, values[16], loops, counters[4];
} Value;

#define REGISTERS ((const int32_t *)0x03001058)
#define CONTEXT (*(const int32_t **)0x03001054)
#define GLOBALS ((const uint8_t *const *)0x0802a0ec)
#define PLAYERS GLOBALS[9]

static inline void push(Value *v, int32_t x) { v->values[v->status++] = x; }

void get_register0(Value *v) { push(v, REGISTERS[0]); }
void get_register1(Value *v) { push(v, REGISTERS[1]); }
void get_register2(Value *v) { push(v, REGISTERS[2]); }
void get_register3(Value *v) { push(v, REGISTERS[3]); }
void get_context0(Value *v) { push(v, CONTEXT[0]); }
void get_context1(Value *v) { push(v, CONTEXT[1]); }
void get_context2(Value *v) { push(v, CONTEXT[2]); }
void get_context3(Value *v) { push(v, CONTEXT[3]); }

void get_global4_byte0(Value *v) { push(v, GLOBALS[4][0]); }
void get_global4_byte1(Value *v) { push(v, GLOBALS[4][1]); }
void get_global4_byte2(Value *v) { push(v, GLOBALS[4][2]); }
void get_active_player(Value *v) { push(v, PLAYERS[0]); }

void get_player_name(Value *v) {
    const int32_t *strings = (const int32_t *)0x086c9044;
    unsigned language = GLOBALS[8][3];
    push(v, strings[(48 + PLAYERS[0]) * 5 + language]);
}

static inline const int16_t *stats(void) {
    const uint8_t *players = PLAYERS;
    return (const int16_t *)(players + 12 + players[0] * 28);
}

void get_hp(Value *v) { push(v, stats()[0]); }
void get_hp_max(Value *v) { push(v, stats()[1]); }
void get_ki(Value *v) { push(v, stats()[2]); }
void get_ki_max(Value *v) { push(v, stats()[3]); }

// The following entries transform the top or consume arguments. Use the Thumb entry points of
// the ROM for engine services.
typedef uint32_t Word;
typedef Word (*Fn1)(Word);
typedef Word (*Fn2)(Word, Word);
typedef Word (*Fn3)(Word, Word, Word);
typedef Word (*Fn4)(Word, Word, Word, Word);
#define GLOBAL(i) ((Word)GLOBALS[i])
#define MEM(a) (*(Word *)(a))
#define BYTE(a) (*(uint8_t *)(a))
#define ALLOC(n) ((Word * (*)(Word))0x0801f53d)(n)
#define RUN(scene) ((void (*)(Word))0x0801f7a5)((Word)(scene))

static inline int32_t pop(Value *v) { return v->values[--v->status]; }
static inline int32_t *top(Value *v) { return &v->values[v->status - 1]; }

void script_random(Value *v) { *top(v) = ((Fn1)0x080218cd)(*top(v)); }

void script_chance(Value *v) {
    // The product overflows 32 bits before the arithmetic shift.
    int32_t scaled = (int32_t)((Word)*top(v) * 0x28f5d);
    *top(v) = ((Fn1)0x080218df)(scaled >> 8);
}

void script_flag(Value *v) { *top(v) = ((Fn2)0x08008de7)(GLOBAL(9), *top(v)); }

void script_not_flag(Value *v) { *top(v) = 1 - ((Fn2)0x08008de7)(GLOBAL(9), *top(v)); }

void script_item_count(Value *v) {
    int index = *top(v);
    Word count = PLAYERS[299 + index];
    *top(v) = count + ((Fn3)0x0801e675)(GLOBAL(2), 23, index);
}

void script_level(Value *v) { *top(v) = ((Fn1)0x08008a95)(GLOBAL(9) + 12 + 28u * *top(v)); }

void script_query_915a(Value *v) {
    int b = pop(v);
    int a = pop(v);
    push(v, ((Fn3)0x0800915b)(GLOBAL(9), a, b));
}

void script_hide_layer(Value *v) { ((Fn2)0x08005065)(GLOBAL(5), pop(v)); }
void script_show_layer(Value *v) { ((Fn2)0x08005089)(GLOBAL(5), pop(v)); }

void script_give_item(Value *v) {
    Word index = pop(v);
    Word handler = MEM(0x08696bc8 + index * 56 + 52);
    ((Fn2)0x080221db)(index, handler);
}

void script_set_flag(Value *v) { ((Fn2)0x08008e03)(GLOBAL(9), pop(v)); }
void script_clear_flag(Value *v) { ((Fn2)0x08008e19)(GLOBAL(9), pop(v)); }
void script_event4_on(Value *v) { ((Fn3)0x0801e61b)(GLOBAL(2), 4, 2u * pop(v) + 1); }
void script_event4_off(Value *v) { ((Fn3)0x0801e61b)(GLOBAL(2), 4, 2u * pop(v)); }

static inline Word find_actor(int id) { return ((Fn1)0x08006209)(id); }

static void pan(int x, int y, int duration) {
    int point[] = {x, y};
    RUN(((Fn3)0x080113a1)(0, (Word)point, duration));
}

void script_pan(Value *v) {
    int duration = pop(v);
    int y = pop(v);
    pan(pop(v), y, duration);
}

void script_pan_actor(Value *v) {
    int duration = pop(v);
    int box[4];
    ((Fn2)0x0801519f)((Word)box, find_actor(pop(v)));
    pan(((box[0] + box[2]) >> 1) - 120, ((box[1] + box[3]) >> 1) - 80, duration);
}

#define CAMERA MEM(0x03001214)
#define FOLLOW MEM(0x0300106c)
#define SAVE_MAP MEM(0x03001040)
#define PLAYER MEM(0x03001390)

void script_follow(Value *v) {
    MEM(GLOBAL(6) + 4) = find_actor(pop(v));
    CAMERA = GLOBAL(6);
}

void script_save_map(void) { SAVE_MAP = 1; }

static void fade_out(int duration) { RUN(((Fn2)0x08026af9)(0, duration)); }

static void run_timed(Word table, int duration) {
    Word *scene = ALLOC(12);
    if (scene) {
        scene[0] = table;
        scene[1] = 0;
        scene[2] = duration;
    }
    RUN(scene);
}

static void change_map(Value *v, int mode) {
    int point[2];
    point[1] = pop(v);
    point[0] = pop(v);
    int c = pop(v);
    int b = pop(v);
    int a = pop(v);
    fade_out(64);
    if (SAVE_MAP) {
        ((Fn1)0x0800483b)(GLOBAL(4));
        MEM(0x03001044) = CAMERA;
        MEM(0x03001048) = FOLLOW;
        SAVE_MAP = 0;
    }
    typedef void (*Change)(Word, int, int, int, const int *, int);
    ((Change)0x080046f1)(GLOBAL(4), a, b, c, point, mode);
    run_timed(0x080258dc, 16);
}

void script_map_mode1(Value *v) { change_map(v, 1); }
void script_map_mode0(Value *v) { change_map(v, 0); }

void script_restore_map(void) {
    fade_out(16);
    ((Fn1)0x08004853)(GLOBAL(4));
    run_timed(0x080258dc, 16);
    FOLLOW = MEM(0x03001048);
    CAMERA = MEM(0x03001044);
}

static void player_method(Word object, int arg) {
    Word table = MEM(object);
    ((Fn3)0x080221dd)(object, arg, table + MEM(table + 40));
}

static void enter_map(Value *v, int fade) {
    int16_t point[2];
    point[1] = pop(v);
    point[0] = pop(v);
    int c = pop(v);
    int b = pop(v);
    int a = pop(v);
    if (fade)
        MEM(0x030010a0) = 1;
    if (PLAYER)
        player_method(PLAYER, 0);
    if (fade)
        fade_out(64);
    else
        MEM(0x030010a0) = 1;
    typedef Word (*Enter)(Word, int, int, const int16_t *, int, int);
    Word actor = ((Enter)0x08004611)(GLOBAL(4), a, b, point, c, fade);
    if (fade) {
        player_method(actor, 38);
        run_timed(0x08023e40, 4);
        player_method(actor, 0);
    }
}

void script_enter_fade(Value *v) { enter_map(v, 1); }
void script_enter_direct(Value *v) { enter_map(v, 0); }
void script_fade_out(Value *v) { fade_out(pop(v)); }
void script_fade_in(Value *v) { run_timed(0x080258dc, pop(v)); }

void script_scene_25474(Value *v) {
    int arg = pop(v);
    Word *scene = ALLOC(0x40c);
    if (scene) {
        ((Fn1)0x08010ffd)((Word)scene);
        scene[0] = 0x08025474;
        scene[0x404 / 4] = 0;
        scene[0x408 / 4] = arg;
    }
    RUN(scene);
}

void script_scene_2590c(Value *v) { run_timed(0x0802590c, pop(v)); }
void script_scene_24c18(Value *v) { run_timed(0x08024c18, pop(v)); }

void script_obj_palette(void) {
    *(volatile Word *)0x040000d4 = 0x086a87f8;
    *(volatile Word *)0x040000d8 = 0x05000200;
    *(volatile uint16_t *)0x040000dc = 256;
    *(volatile uint16_t *)0x040000de = 0x8000;
}

#define MIXER (GLOBAL(0) + 0x5c4)
#define SOUND(index) (0x084b8658 + 12u * (index))

void script_play_sound(Value *v) { ((Fn4)0x0802014d)(MIXER, SOUND(pop(v)), 64, 0); }
void script_stop_sound(Value *v) { ((Fn2)0x080200d3)(MIXER, SOUND(pop(v))); }
void script_stop_sounds(void) { ((Fn1)0x080200bd)(MIXER); }

void script_music(Value *v) {
    Word track = 0x084047ac + 20u * pop(v);
    if (GLOBALS[1][5] != 1 || MEM(GLOBAL(1) + 12) != track)
        ((Fn2)0x08020efd)(GLOBAL(1), track);
}

void script_stop_music(void) { BYTE(GLOBAL(1) + 5) = 0; }

void script_spawn(Value *v) {
    int y = pop(v);
    int x = pop(v);
    int id = pop(v);
    *(int16_t *)0x03000c0c = x;
    *(int16_t *)0x03000c0e = y;
    MEM(0x03000c10) = id;
    Word actor = ((Fn1)0x08015e83)(0x03000c04);
    ((Fn2)0x0801e0c9)(GLOBAL(2), actor);
}

static void attach(Word actor, Word *effect) { ((Fn3)0x08013add)(GLOBAL(3), (Word)effect, actor); }

void script_effect_24f1c(Value *v) {
    int id = pop(v);
    if (find_actor(id) == MEM(0x0300138c))
        MEM(0x030010a0) = 1;
    Word actor = find_actor(id);
    Word *effect = ALLOC(8);
    if (effect) {
        effect[0] = 0x08024f1c;
        effect[1] = 0;
    }
    attach(actor, effect);
}

void script_effect_point(Value *v) {
    int point[2];
    point[1] = pop(v);
    point[0] = pop(v);
    Word actor = find_actor(pop(v));
    attach(actor, (Word *)((Fn2)0x08026acd)(0, (Word)point));
}

static void effect_xy(Value *v, Word table) {
    int y = pop(v);
    int x = pop(v);
    Word actor = find_actor(pop(v));
    Word *effect = ALLOC(24);
    if (effect) {
        effect[0] = table;
        effect[1] = effect[2] = effect[3] = 0;
        effect[4] = x;
        effect[5] = y;
    }
    attach(actor, effect);
}

void script_effect_24d04(Value *v) { effect_xy(v, 0x08024d04); }

void script_effect_262f4(Value *v) {
    int arg = pop(v);
    Word actor = find_actor(pop(v));
    Word *effect = ALLOC(12);
    if (effect) {
        effect[0] = 0x080262f4;
        effect[1] = 0;
        *(uint8_t *)&effect[2] = arg;
    }
    attach(actor, effect);
}

static void attach_arg(Word actor, Word table, Word arg) {
    Word *effect = ALLOC(12);
    if (effect) {
        effect[0] = table;
        effect[1] = 0;
        effect[2] = arg;
    }
    attach(actor, effect);
}

void script_effect_target(Value *v) {
    int id = pop(v);
    Word actor = find_actor(pop(v));
    attach_arg(actor, 0x08024f08, find_actor(id));
}

void script_effect_2606c(Value *v) {
    int arg = pop(v);
    attach_arg(find_actor(pop(v)), 0x0802606c, arg);
}

void script_effect_24d1c(Value *v) {
    int arg = pop(v);
    attach_arg(find_actor(pop(v)), 0x08024d1c, arg);
}

static void deprecated(Value *v, int count, Word message, int line) {
    v->status -= count;
    ((Fn4)0x0801fd29)(message, 0x080071e0, line, 0);
}

void script_old_special(Value *v) { deprecated(v, 2, 0x08007218, 653); }

static void effect_empty(Value *v, Word table) {
    Word actor = find_actor(pop(v));
    Word *effect = ALLOC(8);
    if (effect) {
        effect[0] = table;
        effect[1] = 0;
    }
    attach(actor, effect);
}

void script_effect_25708(Value *v) { effect_empty(v, 0x08025708); }

void script_old_follow(Value *v) { deprecated(v, 2, 0x08007528, 750); }

static void attach_pair(Word actor, Word table, int a, int b) {
    Word *effect = ALLOC(16);
    if (effect) {
        effect[0] = table;
        effect[1] = 0;
        effect[2] = a;
        effect[3] = b;
    }
    attach(actor, effect);
}

static void effect_pair(Value *v, Word table) {
    int b = pop(v);
    int a = pop(v);
    attach_pair(find_actor(pop(v)), table, a, b);
}

void script_effect_25290(Value *v) { effect_pair(v, 0x08025290); }

void script_begin_effects(void) { ((Fn1)0x08013ac3)(GLOBAL(3)); }
void script_end_effects(void) { ((Fn1)0x08013ac9)(GLOBAL(3)); }

void script_shake(Value *v) {
    int b = pop(v);
    int a = pop(v);
    Word sound = ((Fn4)0x0802014d)(MIXER, SOUND(43), 32, 0);
    RUN(((Fn3)0x08011355)(0, b, a));
    if (sound)
        BYTE(sound + 16) &= ~1u;
}

void script_old_image(Value *v) { deprecated(v, 1, 0x080077d0, 821); }

void script_scene_26148(void) {
    Word *scene = ALLOC(4);
    if (scene)
        scene[0] = 0x08026148;
    RUN(scene);
}

static void run_pair(Word table, Word arg) {
    Word *scene = ALLOC(8);
    if (scene) {
        scene[0] = table;
        scene[1] = arg;
    }
    RUN(scene);
}

void script_scene_241b8(Value *v) { run_pair(0x080241b8, pop(v)); }
void script_scene_25d00(Value *v) { run_pair(0x08025d00, pop(v)); }

static void form_method(int offset) {
    unsigned form = PLAYERS[20 + 28 * PLAYERS[0]];
    Word object = MEM(0x0802a4e8 + 20 * form + 16);
    Word table = MEM(object);
    ((Fn2)0x080221db)(object, table + MEM(table + offset));
}

static void switch_player(Value *v) {
    int id = pop(v);
    form_method(12);
    BYTE(GLOBAL(9)) = id;
    Word actor = PLAYER;
    if (actor) {
        MEM(actor + 72) = ((Fn1)0x080268ed)(GLOBAL(9) + 12 + PLAYERS[0] * 28);
        player_method(actor, 0);
        ((Fn1)0x08015787)(actor);
    }
    form_method(8);
}

void script_switch_reset(Value *v) {
    switch_player(v);
    ((Fn1)0x08008e79)(GLOBAL(9));
}

static void mark_cells(Value *v, int free, int middle) {
    int rect[4];
    for (int i = 3; i >= 0; --i)
        rect[i] = pop(v);
    Word map = GLOBAL(5);
    if (middle) {
        ((Fn3)0x080051d1)((Word)rect, MEM(map + 112), free);
        return;
    }
    ((Fn3)0x080051d1)((Word)rect, MEM(map + 108), free);
    ((Fn3)0x080051d1)((Word)rect, MEM(map + 116), free);
}

void script_free_cells(Value *v) { mark_cells(v, 1, 0); }
void script_block_cells(Value *v) { mark_cells(v, 0, 0); }

void script_change_form(Value *v) {
    int form = pop(v);
    int id = pop(v);
    Word actor = 0;
    if (PLAYERS[0] == id) {
        form_method(12);
        actor = PLAYER;
    }
    ((Fn2)0x08008b3d)(GLOBAL(9) + 12 + (uint8_t)id * 28, form);
    if (actor) {
        MEM(actor + 72) = ((Fn1)0x080061bd)(form);
        player_method(actor, 0);
        ((void (*)(void))0x080159fd)();
    }
    if (PLAYERS[0] == id)
        form_method(8);
}

void script_map_reset(void) {
    if (MEM(GLOBAL(10) + 140))
        MEM(0x030010a0) = 1;
    ((Fn2)0x08004385)(GLOBAL(4), 0);
}

void script_player_name_upper(Value *v) {
    const int32_t *strings = (const int32_t *)0x086c9044;
    push(v, strings[(54 + PLAYERS[0]) * 5 + GLOBALS[8][3]]);
}

void script_take_item(Value *v) { BYTE(GLOBAL(9) + 299 + pop(v))--; }

void script_take_items(Value *v) {
    int count = pop(v);
    BYTE(GLOBAL(9) + 299 + pop(v)) -= count;
}

void script_layer_control(Value *v) {
    int control = pop(v);
    ((Fn3)0x080050b1)(GLOBAL(5), pop(v), control);
}

static inline Word *player_flags(Value *v) { return (Word *)(GLOBAL(9) + 32 + 28u * pop(v)); }

void script_set_bit0(Value *v) { *player_flags(v) |= 1; }
void script_set_bit1(Value *v) { *player_flags(v) |= 2; }
void script_clear_bit1(Value *v) { *player_flags(v) &= ~2u; }
void script_set_bit5(Value *v) { *player_flags(v) |= 32; }

void script_set_ability(Value *v) {
    unsigned shift = (uint8_t)pop(v);
    *player_flags(v) |= shift < 32 ? 4u << shift : 0;
}

void script_map_arg(Value *v) { ((Fn2)0x080047c7)(GLOBAL(4), pop(v)); }

static void add_indicator(int id, int a, int b) {
    Word indicator = ((Fn4)0x0801c329)(0, find_actor(id), a, b);
    ((Fn2)0x0801e0c9)(GLOBAL(2), indicator);
}

void script_indicator(Value *v) { add_indicator(pop(v), 0, 100); }
void script_toggle(Value *v) { ((Fn2)0x0800905f)(GLOBAL(9), pop(v) != 0); }

void script_spawn_16042(Value *v) {
    int arg = pop(v);
    if ((int)((Fn1)0x0801e581)(GLOBAL(2)) >= 1024) {
        Word object = ((Fn3)0x08016043)(0, arg, 0x0300104c);
        ((Fn2)0x0801e0c9)(GLOBAL(2), object);
    }
}

void script_event16(void) { ((Fn3)0x0801e61b)(GLOBAL(2), 16, 0); }

void script_effect_target_point(Value *v) {
    int point[2];
    point[1] = pop(v);
    point[0] = pop(v);
    int id = pop(v);
    Word actor = find_actor(pop(v));
    attach(actor, (Word *)((Fn3)0x08014361)(0, find_actor(id), (Word)point));
}

void script_indicator_args(Value *v) {
    int b = pop(v);
    int a = pop(v);
    add_indicator(pop(v), a, b);
}

void script_clear_bit0(Value *v) { *player_flags(v) &= ~1u; }

// Boxes 57 and 5C share script_spawn_16042. Continue from 5D.
void script_effect_default(Value *v) {
    Word actor = find_actor(pop(v));
    attach_pair(actor, 0x08025098, MEM(0x0802a118), MEM(0x0802a11c));
}

void script_effect_25098(Value *v) { effect_pair(v, 0x08025098); }
void script_effect_2527c(Value *v) { effect_empty(v, 0x0802527c); }

static void effect_to_actor(Value *v, Word table) {
    Word speed = pop(v);
    int id = pop(v);
    Word actor = find_actor(pop(v));
    Word target = find_actor(id);
    Word *effect = ALLOC(20);
    if (effect) {
        effect[0] = table;
        effect[1] = 0;
        effect[2] = 32;
        effect[3] = target;
        effect[4] = speed * 0x7ae;
    }
    attach(actor, effect);
}

void script_effect_259c4(Value *v) { effect_to_actor(v, 0x080259c4); }

void script_scene_2478c(void) {
    MEM(0x030010a0) = 1;
    ((Fn1)0x0801e435)(GLOBAL(2));
    ((Fn1)0x0801ef61)(GLOBAL(10));
    ((void (*)(void))0x0801f7f7)();
    Word *scene = ALLOC(184);
    if (scene) {
        ((Fn1)0x0800b7d1)((Word)scene);
        scene[0] = 0x0802478c;
    }
    ((Fn1)0x0801f77f)((Word)scene);
}

static inline Word record(int index) { return GLOBAL(9) + 12 + 28u * index; }

void script_raise_level(Value *v) {
    int level = pop(v);
    int id = pop(v);
    if (level > 50)
        level = 50;
    Word s = record(id);
    int current = ((Fn1)0x08008a95)(s);
    if (current < level) {
        ((Fn4)0x08008c45)(GLOBAL(9), id, current, level);
        ((Fn2)0x08008af7)(s, level);
    }
}

void script_effect_24ef4(Value *v) {
    Word speed = pop(v);
    int y = pop(v);
    int x = pop(v);
    Word actor = find_actor(pop(v));
    Word *effect = ALLOC(32);
    if (effect) {
        effect[0] = 0x08024ef4;
        effect[1] = 0;
        effect[2] = x;
        effect[3] = y;
        effect[4] = speed * 0x7ae;
        effect[5] = 32;
        effect[6] = 64;
        effect[7] = 0;
    }
    attach(actor, effect);
}

void script_effect_256e0(Value *v) { effect_pair(v, 0x080256e0); }

static void add_object(Word object) { ((Fn2)0x0801e0c9)(GLOBAL(2), object); }

static void spawn_at(Value *v, int delta, Word data) {
    int point[2];
    point[1] = pop(v) + delta;
    point[0] = pop(v) + delta;
    add_object(((Fn3)0x0801c501)(0, (Word)point, data));
}

void script_spawn_small(Value *v) { spawn_at(v, -1, 0x0802a120); }
void script_spawn_large(Value *v) { spawn_at(v, -3, 0x0802a160); }

void script_spawn_rect(Value *v) {
    int rect[4];
    for (int i = 3; i >= 0; --i)
        rect[i] = pop(v);
    add_object(((Fn2)0x0801c5d1)(0, (Word)rect));
}

void script_replace_actor(Value *v) {
    int id = pop(v);
    Word actor = find_actor(pop(v));
    if (actor == MEM(0x0300138c))
        MEM(0x030010a0) = 1;
    int point[2];
    ((Fn2)0x0801517f)((Word)point, actor);
    int direction = BYTE(actor + 16);
    ((Fn2)0x0801e0db)(GLOBAL(2), actor);
    ((Fn4)0x080047e9)(GLOBAL(4), id, (Word)point, direction);
}

static inline int16_t *indexed_stats(int index) { return (int16_t *)record(index); }

void script_hp(Value *v) { *top(v) = indexed_stats(*top(v))[0]; }
void script_ki(Value *v) { *top(v) = indexed_stats(*top(v))[2]; }
void script_hp_max(Value *v) { *top(v) = indexed_stats(*top(v))[1]; }
void script_ki_max(Value *v) { *top(v) = indexed_stats(*top(v))[3]; }

static void set_stat(Value *v, int offset) {
    int value = pop(v);
    int16_t *s = indexed_stats(pop(v)) + offset;
    s[0] = value > s[1] ? s[1] : value < 0 ? 0 : value;
}

void script_set_hp(Value *v) { set_stat(v, 0); }
void script_set_ki(Value *v) { set_stat(v, 2); }

void script_play_volume(Value *v) {
    int volume = pop(v);
    ((Fn4)0x0802014d)(MIXER, SOUND(pop(v)), volume, 0);
}

void script_effect_256f4(Value *v) {
    int arg = pop(v);
    attach_arg(find_actor(pop(v)), 0x080256f4, arg);
}

void script_party_bit2(void) { BYTE(GLOBAL(9) + 1) |= 4; }
void script_party_bit3(void) { BYTE(GLOBAL(9) + 1) |= 8; }
void script_switch_player(Value *v) { switch_player(v); }
void script_reset_forms(void) { ((Fn1)0x08008e79)(GLOBAL(9)); }
void script_free_middle(Value *v) { mark_cells(v, 1, 1); }
void script_block_middle(Value *v) { mark_cells(v, 0, 1); }
void script_camera_default(void) { CAMERA = GLOBAL(7); }

void script_spawn_16a14(Value *v) {
    int point[2];
    point[1] = pop(v) + 15;
    point[0] = pop(v) + 15;
    add_object(((Fn2)0x08016a15)(0, (Word)point));
}

void script_effect_26394(Value *v) {
    int arg = pop(v);
    attach_arg(find_actor(pop(v)), 0x08026394, arg);
}

void script_map_off(void) { MEM(GLOBAL(4) + 12) = 0; }
void script_map_on(void) { MEM(GLOBAL(4) + 12) = 1; }

void script_spawn_15d98(Value *v) {
    int point[2];
    point[1] = pop(v);
    point[0] = pop(v);
    Word data = ((Fn1)0x080061bd)(pop(v));
    add_object(((Fn3)0x08015d99)(0, data, (Word)point));
}

void script_scene_24344(void) {
    Word *scene = ALLOC(84);
    if (scene) {
        ((Fn2)0x0800a175)((Word)scene, 1);
        scene[0] = 0x08024344;
    }
    RUN(scene);
    ((Fn4)0x0801f91b)(0x040000d4, 0x06000000, 0, 0x18000);
}

void script_transformed(Value *v) {
    unsigned form = PLAYERS[20 + 28 * PLAYERS[0]];
    push(v, BYTE(0x0802a4e8 + 20 * form) & 1);
}

void script_map_spawn(Value *v) {
    int arg = pop(v);
    if ((int)((Fn1)0x0801e581)(GLOBAL(2)) >= 1024)
        ((Fn3)0x080047a5)(GLOBAL(4), arg, 0x0300104c);
}

void script_party_args(Value *v) {
    int b = pop(v);
    ((Fn3)0x080090a3)(GLOBAL(9), pop(v), b);
}

void script_byte0(Value *v) { push(v, BYTE(0x0300103c)); }
void script_spawn_1b0f4(void) { add_object(((Fn1)0x0801b0f5)(0)); }
void script_byte1(Value *v) { push(v, BYTE(0x0300103d)); }
void script_byte2(Value *v) { push(v, BYTE(0x0300103e)); }
void script_byte3(Value *v) { push(v, BYTE(0x0300103f)); }
void script_effect_25a00(Value *v) { effect_pair(v, 0x08025a00); }

void script_effect_259d8(Value *v) {
    int duration = pop(v);
    int y = pop(v);
    int x = pop(v);
    int arg = pop(v);
    Word actor = find_actor(pop(v));
    Word *effect = ALLOC(36);
    if (effect) {
        effect[0] = 0x080259d8;
        effect[1] = 0;
        effect[2] = arg;
        effect[3] = x;
        effect[4] = y;
        effect[5] = effect[6] = duration;
        effect[7] = duration >> 1;
        effect[8] = ((Fn2)0x080223e1)(duration >> 1, 256);
    }
    attach(actor, effect);
}

void script_effect_250ac(Value *v) {
    int arg = pop(v);
    int y = pop(v);
    int x = pop(v);
    Word actor = find_actor(pop(v));
    Word *effect = ALLOC(28);
    if (effect) {
        effect[0] = 0x080250ac;
        effect[1] = effect[2] = effect[3] = 0;
        effect[4] = x;
        effect[5] = y;
        effect[6] = arg;
    }
    attach(actor, effect);
}

void script_effect_256cc(Value *v) {
    int arg = pop(v);
    Word actor = find_actor(pop(v));
    Word *effect = ALLOC(20);
    if (effect) {
        effect[0] = 0x080256cc;
        effect[1] = effect[2] = 0;
        effect[3] = arg;
        effect[4] = arg - 8;
    }
    attach(actor, effect);
}

void script_reset(void) { ((void (*)(void))0x08021839)(); }
void script_active_arg(Value *v) { ((Fn3)0x08008cfd)(GLOBAL(9), PLAYERS[0], pop(v)); }

void script_effect_259ec(Value *v) {
    int arg = pop(v);
    attach_arg(find_actor(pop(v)), 0x080259ec, arg);
}

void script_mark_id(Value *v) {
    Word data = ((Fn1)0x080061bd)(pop(v));
    int index = ((Fn1)0x080091f5)(data);
    if (index != -1)
        BYTE(GLOBAL(9) + 282 + (index >> 3)) |= 1u << (index & 7);
}

void script_effect_25084(Value *v) { effect_to_actor(v, 0x08025084); }

void script_pack_position(Value *v) {
    int point[2];
    ((Fn2)0x0801517f)((Word)point, find_actor(pop(v)));
    push(v, ((Word)point[0] << 16) | (uint16_t)point[1]);
}

void script_unpack_position(Value *v) {
    int packed = pop(v);
    int point[] = {packed >> 16, (int16_t)packed};
    Word actor = find_actor(pop(v));
    attach(actor, (Word *)((Fn2)0x08026acd)(0, (Word)point));
}

void script_effect_25d94(Value *v) { effect_xy(v, 0x08025d94); }
