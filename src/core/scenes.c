#include <stdint.h>

// ALFP revision 0. Thumb pointers retain the low mode bit.
typedef uint32_t Word;
typedef Word (*Method)(Word);
typedef void (*Tick)(Word, Word);

static Word invoke(unsigned offset) {
    Word object = *(volatile Word *)0x03000e1c;
    Word table = *(Word *)object;
    Method method = (Method)(table + *(Word *)(table + offset));
    return method(object);
}

// 0801F744. Methods may replace the active object.
void run_scene(void) {
    const Word *services = (const Word *)0x087d561c;
    do {
        invoke(12);
        ((Method)0x08021089)(services[3]);
        ((Tick)0x080211f1)(services[1], 1);
        ((Method)0x0801f3ad)(services[2]);
    } while (!invoke(20));
}

// 08011B34. The prologue and previous checks remain in ROM.
_Noreturn void scene_loop(void) {
    for (;;) {
        Word object = ((Method)0x0801f53d)(0xb8);
        if (object) {
            ((Method)0x0800b7d1)(object);
            *(Word *)object = 0x0802478c;
        }
        ((Method)0x0801f77f)(object);
        run_scene();
    }
}

// The scenes of the world and dialogue share the same two methods. Read the table
// at each call, because the methods change the state.
static Word call_slot(Word object, unsigned offset) {
    Word table = *(volatile Word *)object;
    Method method = (Method)(table + *(Word *)(table + offset));
    return method(object);
}

// 08009E6C
Word world_update(Word object) {
    call_slot(*(volatile Word *)0x03001214, 0);
    call_slot(object, 28);
    ((Method)0x0801e2e9)(0x030013b0);
    return call_slot(object, 32);
}

// 08009EA0
Word world_finish(Word object) {
    call_slot(object, 36);
    ((Method)0x08005041)(0x03000f30);
    return call_slot(object, 40);
}

// 08009C28, 08024314
Word dialogue_update(Word object) {
    ((Method)0x0801e249)(0x030013b0);
    if (!*(volatile Word *)0x03001384) {
        typedef void (*Command)(Word, Word, Word);
        ((Command)0x0801e5b7)(0x030013b0, 10, 0);
    }
    return call_slot(object, 44);
}

// 0801E5B6. dialogue_update emits event 10. Visit both lists in reverse order.
Word broadcast_event(Word manager, Word event, Word argument) {
    typedef Word (*Handler)(Word, Word, Word);
    Word result = 0;
    for (unsigned group = 0; group < 2; ++group) {
        volatile Word *list = (volatile Word *)(manager + (group ? 0x40c : 4));
        for (Word i = list[0]; i; --i) {
            Word object = list[i];
            Word table = *(Word *)object;
            Handler handle = (Handler)(table + *(Word *)(table + 36));
            result |= handle(object, event, argument);
        }
    }
    return result;
}
