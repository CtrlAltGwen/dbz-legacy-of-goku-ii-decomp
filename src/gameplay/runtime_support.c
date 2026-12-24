// ALFP 0 — Relative tables, construction of tables and signals of runtime.
#include <stdint.h>

#pragma GCC optimize("no-ipa-ra")
typedef uintptr_t Word;
typedef void (*Constructor)(void *);
typedef void (*CopyConstructor)(void *, const void *);

static inline __attribute__((always_inline)) void invoke_slot(const Word *slot) {
    // The offset is relative to its own box. The relay bx r0 leaves the function address in r0 at the
    // start of the reminder.
    Word target = (Word)slot + *slot;
    ((void (*)(Word))target)(target);
}

// 080221F8. The last three boxes are in the opposite direction.
void run_finalizers(void) {
    const Word *slots = (const Word *)0x08023b40;
    for (int i = 2; i >= 0; --i)
        invoke_slot(slots + i);
}

// 080221E8. The BL at 080221EA leads to the following instruction.
void finish_runtime(void) { run_finalizers(); }

// 08022224. The hybrid ROM keeps the movements to the related manufacturers.
void run_initializers(void) {
    const Word *slots = (const Word *)0x08023a38;
    // Keep the terminals in records. The seven pairs, then the 52 single calls, also compensate for
    // the jump of the table builder to 0802257C.
    __asm__("" : "+l"(slots));
    const Word *mid = slots + 14, *end = slots + 66;
    do {
        invoke_slot(slots++);
        invoke_slot(slots++);
    } while (slots != mid);
    do {
        invoke_slot(slots++);
    } while (slots != end);
    // Reading 13 cycles ROM with WAITCNT = 4014. Total expected: 6450.
    __asm__ volatile("mov r3, pc; ldr r3, [r3]" ::: "r3");
}

// 0802257C, 080225A0
void construct_array(Word first, Word end, Word stride, Constructor init) {
    for (; first != end; first += stride)
        init((void *)first);
}

void copy_construct_array(Word dest, Word first, Word end, Word stride, CopyConstructor init) {
    for (; first < end; first += stride, dest += stride)
        init((void *)dest, (const void *)first);
}

// 08023378. Operation 3 of Thumb debug output, one byte at a time.
void debug_character(uint8_t value) {
    register Word op __asm__("r0") = 3;
    register uint8_t *address __asm__("r1") = &value;
    __asm__ volatile("svc 0xab" : "+r"(op), "+r"(address) : : "memory", "cc");
}

static const uint8_t *arithmetic_message(Word detail) {
    if (detail & 0x04000000)
        return (const uint8_t *)0x080232f8;
    if (detail & 0x08000002)
        return (const uint8_t *)0x08023310;
    if (detail & 0x10000000)
        return (const uint8_t *)0x08023320;
    if (detail & 0x20000000)
        return (const uint8_t *)0x0802332c;
    if (detail & 0x40000000)
        return (const uint8_t *)0x08023338;
    return (const uint8_t *)0x080232f0;
}

// 08023258. The thirteen messages in the cartridge occupy 23 bytes each.
int print_signal(unsigned number, Word detail) {
    const uint8_t *message = (const uint8_t *)0x08023360;
    const uint8_t *suffix = (const uint8_t *)0x080232f0;
    if (number - 1 < 13) {
        message = (const uint8_t *)0x087d6d7c + (number - 1) * 23;
        if (number == 2)
            suffix = arithmetic_message(detail);
        if (number == 8)
            suffix = (const uint8_t *)detail;
        if (number == 9 && detail == 1)
            message = (const uint8_t *)0x08023348;
    }
    debug_character('\n');
    while (*message)
        debug_character(*message++);
    while (*suffix)
        debug_character(*suffix++);
    debug_character('\n');
    return 1;
}

// 080231B0. The BL at 080231BE directly joins the default branch. No replacement handle
// is installed in this cartridge.
int dispatch_signal(unsigned number, Word detail) { return print_signal(number, detail); }

static void raise_runtime_signal(unsigned number, Word detail) {
    ((void (*)(unsigned, Word))0x08023115)(number, detail);
}

// 08022F28 and 08022290
int raise_simple_signal(unsigned number) {
    raise_runtime_signal(number, 0);
    return 0;
}

int pure_virtual_call(void) { return raise_simple_signal(12); }

// 080231F4. The BL at 08023208 keeps r0 = 0. The exception code is the fifth argument, on
// the stack. The return takes r0 and r1.
uint64_t arithmetic_fault(Word, Word, Word, Word, Word detail) {
    raise_runtime_signal(2, detail & 0x7c000000);
    return 0;
}
