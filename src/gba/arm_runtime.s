@ ARM library delivered with the original compiler: calculations, copies
@ and memory erasures. Written in assembler from the beginning: routines continue one in
@ the other and use the retention as a meter. library.c gives the equivalent in C, compared
@ by tools/library_test.py; compiled, it is more
@ The 64-bit numbers are held in two registers, low and high.
    .syntax unified
    .cpu arm7tdmi
    .arm

.set copy_tail, 0x080223a8              @ end of copy_block (copy.s): last 0 to 3 bytes
.set copy_block, 0x0802235c
.set call_signal_handler, 0x08023bac
.set exit_program, 0x08023240


@ 08022254: multiply_signed(a, b) → 64 bits. Extends both signs, then multiplies.
    .section r_22254, "ax"
multiply_signed:
    asr     r3, r1, #31
    mov     r2, r1
    asr     r1, r0, #31
    b       multiply_64

@ 08022268: shift_right_signed(low, high, n), n from 0 to 63.
    .section r_22268, "ax"
shift_right_signed:
    subs    r3, r2, #32
    bpl     1f
    rsb     r3, r2, #32
    lsr     r0, r0, r2
    orr     r0, r0, r1, lsl r3
    asr     r1, r1, r2
    bx      lr
1:  asr     r0, r1, r3
    asr     r1, r1, #31
    bx      lr

@ 08023090 : shift_right_64(low, high, n), no sign.
    .section r_23090, "ax"
shift_right_64:
    subs    r3, r2, #32
    bpl     1f
    rsb     r3, r2, #32
    lsr     r0, r0, r2
    orr     r0, r0, r1, lsl r3
    lsr     r1, r1, r2
    bx      lr
1:  lsr     r0, r1, r3
    mov     r1, #0
    bx      lr

@ 08022FDC: negate_64(bottom, top).
    .section r_22fdc, "ax"
negate_64:
    rsbs    r0, r0, #0
    rsc     r1, r1, #0
    bx      lr

@ 08022F0C: multiply_64(a, b) → 64 bits low weight.
    .section r_22f0c, "ax"
multiply_64:
    push    {r4-r6, lr}
    mov     lr, r0
    umull   r0, ip, r2, lr
    mla     r1, r2, r1, ip
    mla     r1, r3, lr, r1
    pop     {r4-r6, lr}
    bx      lr

@ Division. r0 divider, r1 value then remains, r2 quotient. The divider is initially shifted
@ by 8, 16 or 24 bits. At each shift, eight bits to 1 enter at the top of
@ the quotient: they exit one by one with "adcs", and the hold says if there is still
@ an eight bit turn to do.
.macro TRY n                            @ A bit of the quotient: does the divider, staggered by n, hold in value?
    rsbs    ip, r0, r1, lsr #\n
    subcs   r1, r1, r0, lsl #\n
    adc     r2, r2, r2
.endm

.macro DIVIDE
    rsbs    ip, r0, r1, lsr #3          @ less than 8: three tests are sufficient
    bcc     3f
    rsbs    ip, r0, r1, lsr #8
    bcc     1f
    lsl     r0, r0, #8
    orr     r2, r2, #0xff000000
    rsbs    ip, r0, r1, lsr #4
    bcc     2f
    rsbs    ip, r0, r1, lsr #8
    bcc     1f
    lsl     r0, r0, #8
    orr     r2, r2, #0x00ff0000
    rsbs    ip, r0, r1, lsr #8
    lslcs   r0, r0, #8
    orrcs   r2, r2, #0x0000ff00
    rsbs    ip, r0, r1, lsr #4
    bcc     2f
    rsbs    ip, r0, #0                  @ Only a null divider arrives here with the restraint
    bcs     divide_by_zero
0:  lsrcs   r0, r0, #8                  @ next turn: 8 bit divider lower
1:  .irp    n, 7, 6, 5, 4
    TRY     \n
    .endr
2:  TRY     3
3:  TRY     2
    TRY     1
    rsbs    ip, r0, r1
    subcs   r1, r1, r0
    adcs    r2, r2, r2
    bcs     0b
.endm

@ 080223E4 : dividend_signed(divider, value) → quotient, rest. The rest takes the sign of
@ the value.
    .section r_223e4, "ax"
divide_signed:
    ands    r2, r0, #128, 8            @ 0x80000000, coded as original
    rsbmi   r0, r0, #0
    eors    r3, r2, r1, asr #32         @ bit 31 de r3 : sign of the quotient ; bit 30 : sign of the rest
    rsbcs   r1, r1, #0
    DIVIDE
    eors    r0, r2, r3, asr #31         @ gives signs; holdback receives bit 30
    add     r0, r0, r3, lsr #31
    rsbcs   r1, r1, #0
    bx      lr

@ 080224BC : dividend_unsigned(divider, value) → quotient, rest.
    .section r_224bc, "ax"
divide_unsigned:
    mov     r2, #0
    DIVIDE
    mov     r0, r2
    bx      lr

@ 08022F3C: null divider, signal 2, detail 2.
    .section r_22f3c, "ax"
divide_by_zero:
    mov     r0, #2
    mov     r1, #2
    b       raise_signal

@ 08023118: raise_signal(number, detail). Stops the program if the manager does not return 0.
    .section r_23118, "ax"
raise_signal:
    push    {r4, lr}
    bl      call_signal_handler
    cmp     r0, #0
    popeq   {r4, lr}
    bxeq    lr
    pop     {r4, lr}
    b       exit_program

@ 08028380 : dividend_by_100(value) → rest, quotient : the reverse order of the above divisions.
    .section r_28380, "ax"
divide_by_100:
    ldr     r3, inverse
    asr     r2, r0, #31
    smull   ip, r1, r3, r0
    mvn     r3, #99                     @ -100
    rsb     r1, r2, r1, asr #5
    mla     r0, r3, r1, r0
    bx      lr
inverse: .word 0x51eb851f               @ 2^37 / 100

@ Library data block: its address, and its second word.
    .section r_22fac, "ax"
library_data:
    ldr     r0, 1f
    bx      lr
1:  .word   0x030038b0
    .section r_22f4c, "ax"
library_data_4:
    push    {r4, lr}
    bl      library_data
    add     r0, r0, #4
    pop     {r4, lr}
    bx      lr


.macro SHIFTED n                        @ Offset source of n bytes: each word written is riding on two read words
1:  lsr     r3, ip, #(8 * \n)
    ldr     ip, [r1, #4]!
    subs    r2, r2, #4
    orr     r3, r3, ip, lsl #(32 - 8 * \n)
    str     r3, [r0], #4
    bcs     1b
    add     r1, r1, #\n
.endm

@ 080222A4: copy_bytes(target, source, size). Align the target, then continue in copy_block if
@ the source is aligned as well. The end of copy_block writes the last bytes.
    .section r_222a4, "ax"
copy_bytes:
    cmp     r2, #3
    bls     copy_tail
    ands    ip, r0, #3
    beq     2f
    ldrb    r3, [r1], #1                @ 3, 2 or 1 bytes for a staggered target of 1, 2 or 3
    cmp     ip, #2
    add     r2, r2, ip
    ldrbls  ip, [r1], #1
    strb    r3, [r0], #1
    ldrbcc  r3, [r1], #1
    sub     r2, r2, #4
    strbls  ip, [r0], #1
    strbcc  r3, [r0], #1
2:  ands    r3, r1, #3
    beq     copy_block                  @ 0802235C
    subs    r2, r2, #4
    bcc     copy_tail
    ldr     ip, [r1, -r3]!
    cmp     r3, #2
    beq     3f
    bhi     4f
    SHIFTED 1
    b       copy_tail
3:  SHIFTED 2
    b       copy_tail
4:  SHIFTED 3
    b       copy_tail

@ 080223CC: fill_bytes(target, byte, size). Repeats byte four times.
    .section r_223cc, "ax"
fill_bytes:
    and     r3, r1, #255
    mov     r1, r2
    orr     r2, r3, r3, lsl #8
    orr     r2, r2, r2, lsl #16
    b       fill_words

@ 08022F64: clear_bytes(target, size), then fill_words(target, size, word).
    .section r_22f64, "ax"
clear_bytes:
    mov     r2, #0
fill_words:
    cmp     r1, #4
    bcc     1f
    ands    ip, r0, #3
    beq     fill_aligned
    rsb     ip, ip, #4                  @ 1 to 3 bytes to align the target
    cmp     ip, #2
    strb    r2, [r0], #1
    strbge  r2, [r0], #1
    strbgt  r2, [r0], #1
    sub     r1, r1, ip
    b       fill_aligned
1:  lsls    ip, r1, #31                 @ hold: bit 1 of the size; sign: bit 0
    strbcs  r2, [r0], #1
    strbcs  r2, [r0], #1
    strbmi  r2, [r0], #1
    bx      lr

@ 080230BC: clear_aligned (target, size), then fill_aligned (target, size, word). Target aligned
@ with 4.
    .section r_230bc, "ax"
clear_aligned:
    mov     r2, #0
fill_aligned:
    stmfd   sp!, {lr}
    mov     r3, r2
    mov     ip, r2
    mov     lr, r2
    subs    r1, r1, #32
1:  stmiacs r0!, {r2, r3, ip, lr}
    stmiacs r0!, {r2, r3, ip, lr}
    subscs  r1, r1, #32
    bcs     1b
    lsls    r1, r1, #28                 @ remain less than 32 bytes: one bit of size for each writing
    stmiacs r0!, {r2, r3, ip, lr}       @ 16
    stmiami r0!, {r2, r3}               @ 8
    ldmfd   sp!, {lr}
    lsls    r1, r1, #2
    strcs   r2, [r0], #4                @ 4
    bxeq    lr
    strbmi  r2, [r0], #1                @ 2
    strbmi  r2, [r0], #1
    tst     r1, #64, 8                  @ 0x40000000; 1 byte left
    strbne  r2, [r0], #1
    bx      lr
