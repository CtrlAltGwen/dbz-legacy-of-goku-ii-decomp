@ ARM routines copied from 087D6F2C to IWRAM at 03000000 during startup.
@ See fast_ram.c for C equivalents of the decoder, tile and mixer routines.
    .syntax unified
    .arm
    .section .fast_ram, "ax"

    to      .req r0         @ Next byte to write
    from    .req r1         @ next word of the flow
    table   .req r2         @ translation of the bytes read (unpack_mapped only)
    lwidth  .req r3         @ size of a literal byte: 7 or 8 bits
    lbase   .req r4         @ value added to the literal
    low     .req r5         @ number of low bits of a distance
    word    .req r6         @ word in progress, next bit in mind
    value   .req r7         @ result of read_bits
    bits    .req r8         @ number of bits requested at read_bits
    count   .req r9         @ bytes to copy
    left    .req r10        @ remaining bits in word
    part    .req r11
    dist    .req r12        @ distance from last copy

.macro BIT                  @ retained = next bit
    subs    left, left, #1
    ldrmi   word, [from], #4
    movmi   left, #31
    adds    word, word, word
.endm

.macro GAMMA                @ count = number d
    mov     count, #1
1:  BIT
    adc     count, count, count
    BIT
    bcs     1b
.endm

.macro READ n               @ value = n bits
    mov     bits, #\n
    bl      5f
.endm

.macro TRANSLATE mapped     @ the bytes read pass through the table; the bytes copied, not
    .if \mapped
    ldrb    value, [table, value]
    .endif
.endm

.macro COMPARE limit, more  @ a distance of at least "limit" lengthens the copy
    ldr     r8, \limit
    cmp     dist, r8
    addcs   count, count, #\more
    bcs     20f
.endm

@ Tags: 2 next byte, 5 read_bits, 10 to 19 commands, 20 and 21 copies, 30 the end.
.macro UNPACK mapped, far, middle
    push    {r4-r11, lr}
    mov     low, #8
    mov     left, #0
    mov     dist, #1
    b       2f

10: mov     bits, lwidth                @ 1: byte literal
    bl      5f
    add     value, value, lbase
    TRANSLATE \mapped
11: strb    value, [to], #1

2:  BIT
    bcs     10b
    BIT
    bcs     16f
    BIT
    bcc     14f

    READ    4                           @ 001: near byte, zero or setting
    subs    value, value, #1
    beq     11b                         @ 1: A zero, never translated
    bpl     13f                         @ 2 to 15 : byte already written, 1 to 14 above
    BIT
    bcc     12f
3:  mov     count, #64, 30              @ 256, coded as original. 0 then 1 : blocks of 256 bytes raw
4:  READ    8
    TRANSLATE \mapped
    strb    value, [to], #1
    subs    count, count, #1
    bne     4b
    BIT
    bcs     3b
    b       2b

12: mov     lbase, #0                   @ 0 then 0 : size of the literals, and their base if they have 7 bits
    BIT
    adc     lwidth, lbase, #7
    cmp     lwidth, #8
    beq     2b
    READ    8
    mov     lbase, value
    b       2b

13: ldrb    value, [to, -value]
    b       11b

14: READ    7                           @ 000: short copy, 2 to 5 bytes
    cmp     value, #0
    beq     15f
    mov     dist, value
    READ    2
    add     count, value, #2
    cmp     dist, #1
    bne     20f
    b       21f

15: READ    2                           @ zero distance: end, or new value of "low"
    cmp     value, #0
    beq     30f
    add     bits, value, #3
    bl      5f
    mov     low, value
    b       2b

16: GAMMA                               @ 01: long copy
    cmp     count, #2
    bne     17f
    GAMMA                               @ same distance as the previous one
    cmp     dist, #1
    bne     20f
    b       21f

17: sub     count, count, #3
    mov     bits, low
    bl      5f
    add     dist, value, count, lsl low
    GAMMA
    cmp     dist, #64, 22               @ 0x10000, coded as original
    addcs   count, count, #3
    bcs     20f
    COMPARE \far, 2
    COMPARE \middle, 1
    cmp     dist, #127
    bhi     20f
    add     count, count, #4
    cmp     dist, #1
    beq     21f

20: ldrb    r8, [to, -dist]             @ byte copy by byte: source can overlap target
    strb    r8, [to], #1
    subs    count, count, #1
    bne     20b
    b       2b

21: ldrb    r8, [to, -dist]             @ distance 1: same byte repeated
22: strb    r8, [to], #1
    subs    count, count, #1
    bne     22b
    b       2b

5:  cmp     left, #0                    @ read_bits: value = bits, riding on two words if necessary
    ldreq   word, [from], #4
    moveq   left, #32
    mov     part, bits
    cmp     part, left
    movhi   part, left
    rsb     value, part, #32
    lsr     value, word, value
    lsl     word, word, part
    sub     left, left, part
    subs    bits, bits, part
    bxeq    lr
    ldr     word, [from], #4
    rsb     left, bits, #32
    lsr     part, word, left
    add     value, part, value, lsl bits
    lsl     word, word, bits
    bx      lr

30: pop     {r4-r11, lr}
    bx      lr
.endm

@ 03000000 : unpack_bytes(to, from)
    .global unpack_bytes
unpack_bytes:
    UNPACK 0, far_distance, middle_distance


@ 0300029C : copy_mapped(to, from, table, size). Translated four pixels at a time; zero,
@ transparent, remains.
    .global copy_mapped
copy_mapped:
    push    {r4-r6}
    mov     ip, #255
1:  ldr     r4, [r1], #4
    ands    r5, ip, r4, lsr #24
    ldrbne  r5, [r2, r5]
    .irp    shift, 16, 8
    ands    r6, ip, r4, lsr #\shift
    ldrbne  r6, [r2, r6]
    orr     r5, r6, r5, lsl #8
    .endr
    ands    r6, ip, r4
    ldrbne  r6, [r2, r6]
    orr     r5, r6, r5, lsl #8
    str     r5, [r0], #4
    subs    r3, r3, #4
    bne     1b
    pop     {r4-r6}
    bx      lr

far_distance:       .word 0x37ff
middle_distance:    .word 0x27f

@ 030002F0: overlay_image(toile, image). Sets an image of the same size, without its null pixels.
    .global overlay_image
overlay_image:
    push    {r4, r5}
    ldr     r2, [r0, #52]
    ldr     r0, [r0, #36]
    sub     r0, r0, #4
    mov     r4, #255
1:  subs    r2, r2, #4
    bmi     2f
    add     r0, r0, #4
    ldr     r3, [r1], #4
    cmp     r3, #0                      @ four pixels transparent at once
    beq     1b
    ands    r5, r4, r3
    strbne  r5, [r0]
    .irp    n, 1, 2, 3
    ands    r5, r4, r3, lsr #(8 * \n)
    strbne  r5, [r0, #\n]
    .endr
    b       1b
2:  pop     {r4, r5}
    bx      lr

.macro TILE at, stride, a, b, c, d      @ a tile of 8 × 8 : eight lines taken in the canvas, 64 bytes after
    .rept   4
    ldm     \at, {\a, \b}
    add     \at, \at, \stride
    ldm     \at, {\c, \d}
    add     \at, \at, \stride
    stmia   r1!, {\a, \b, \c, \d}
    .endr
.endm

@ 03000348 : canvas_to_tiles(toile, tiles).
    .global canvas_to_tiles
canvas_to_tiles:
    push    {r4-r11}
    ldr     r2, [r0, #36]
    ldr     r3, [r0, #44]
    ldr     r4, [r0, #48]
1:  mov     r5, r3
    mov     r6, r2
2:  mov     r7, r6
    TILE    r7, r3, r8, r9, r10, r11
    add     r6, r6, #8
    subs    r5, r5, #8
    bne     2b
    add     r2, r2, r3, lsl #3
    subs    r4, r4, #8
    bne     1b
    pop     {r4-r11}
    bx      lr

@ Rectangle {left, top, right, bottom} in r2 → r7 first pixel, r8 width of canvas, r9 height,
@ r10 width, r11 pixels of canvas out of rectangle on each line.
.macro RECTANGLE whole
    push    {r4-r11}
    ldm     r2, {r3-r6}
    ldr     r7, [r0, #36]
    ldr     r8, [r0, #44]
    .if \whole                          @ tiles are those of the whole canvas: move to the rectangle
    mla     r1, r8, r4, r1
    add     r1, r1, r3, lsl #3
    .endif
    mla     r7, r8, r4, r7
    add     r7, r7, r3
    sub     r9, r6, r4
    sub     r10, r5, r3
    sub     r11, r8, r10
1:  mov     r2, r7
    mov     r3, r10
2:  mov     r0, r2
    TILE    r0, r8, r4, r5, r6, r12
    add     r2, r2, #8
    subs    r3, r3, #8
    bne     2b
    add     r7, r7, r8, lsl #3
    .if \whole
    add     r1, r1, r11, lsl #3
    .endif
    subs    r9, r9, #8
    bne     1b
    pop     {r4-r11}
    bx      lr
.endm

@ 030003D4 : rect_to_canvas_tiles(toile, tiles, rectangle). No known caller.
    .global rect_to_canvas_tiles
rect_to_canvas_tiles:
    RECTANGLE 1

@ 03000480 : rect_to_tiles(toile, tiles, rectangle). The tiles of the rectangle alone, after.
    .global rect_to_tiles
rect_to_tiles:
    RECTANGLE 0

@ 03000520
@ the retention of addition advance of one sample more).
.macro FETCH s                          @ s = sample, then advance
    ldrsb   \s, [r3]
    adds    r7, r7, r8
    adc     r3, r3, r4
.endm

.macro FOUR                             @ four words
    ldm     r1, {r5, r9, r10, r12}
    .irp    out, r5, r9, r10, r12
    FETCH   r0
    mla     \out, r6, r0, \out
    .endr
    stmia   r1!, {r5, r9, r10, r12}
.endm

.macro SLOW out                         @ not less than 1: the sample shall be read only if it changes
    mla     \out, r6, r0, \out
    adds    r7, r7, r8
    ldrsbcs r0, [r3, #1]!
.endm

.macro SLOW_FOUR
    ldm     r1, {r4, r5, r9, r12}
    .irp    out, r4, r5, r9, r12
    SLOW    \out
    .endr
    stmia   r1!, {r4, r5, r9, r12}
.endm

    .global mix_samples
mix_samples:
    push    {r4-r10}
    ldm     r0, {r3-r6}
    lsl     r7, r3, #18
    lsl     r8, r4, #18
    add     r3, r5, r3, asr #14
    asr     r4, r4, #14

    tst     r2, #1                      @ one word alone, then two, then four, then eight.
    beq     1f
    FETCH   r0
    ldr     r5, [r1]
    mla     r5, r6, r0, r5
    str     r5, [r1], #4
    subs    r2, r2, #1
    beq     5f
1:  cmp     r4, #0
    beq     6f
    tst     r2, #2
    beq     2f
    FETCH   r0
    FETCH   r5
    ldm     r1, {r9, r12}
    mla     r9, r6, r0, r9
    mla     r12, r6, r5, r12
    stmia   r1!, {r9, r12}
    subs    r2, r2, #2
    beq     5f
2:  tst     r2, #4
    bne     4f
3:  FOUR
4:  FOUR
    subs    r2, r2, #8
    bhi     3b
5:  pop     {r4-r10}
    bx      lr

6:  ldrsb   r0, [r3]
    tst     r2, #2
    beq     7f
    ldm     r1, {r9, r12}
    SLOW    r9
    SLOW    r12
    stmia   r1!, {r9, r12}
    subs    r2, r2, #2
    beq     5b
7:  tst     r2, #4
    bne     9f
8:  SLOW_FOUR
9:  SLOW_FOUR
    subs    r2, r2, #8
    bhi     8b
    pop     {r4-r10}
    bx      lr

.macro CLAMP s                          @ limit at [-128, 127]
    cmp     \s, #127
    movgt   \s, #127
    cmn     \s, #128
    mvnlt   \s, #127
.endm

@ 03000704 : split_channels(low, high, mixed, number). Two words give two bytes per way;
@ the mixture is reset to zero.
    .global split_channels
split_channels:
    push    {r4-r8}
    mov     r8, #0
    mov     ip, #0
1:  ldm     r2, {r4, r6}
    stmia   r2!, {r8, ip}
    asr     r5, r4, #22
    asr     r7, r6, #22
    lsl     r4, r4, #16
    lsl     r6, r6, #16
    asr     r4, r4, #22
    asr     r6, r6, #22
    .irp    s, r4, r5, r6, r7
    CLAMP   \s
    .endr
    and     r4, r4, #255
    orr     r4, r4, r6, lsl #8
    and     r5, r5, #255
    orr     r5, r5, r7, lsl #8
    strh    r4, [r0], #2
    strh    r5, [r1], #2
    subs    r3, r3, #2
    bgt     1b
    pop     {r4-r8}
    bx      lr

@ 03000958 : unpack_mapped(to, from, table). Same decompression, through a 256 bytes table.
    .section .fast_ram_mapped, "ax"
    .global unpack_mapped
unpack_mapped:
    UNPACK 1, mapped_far, mapped_middle
mapped_far:         .word 0x37ff
mapped_middle:      .word 0x27f
