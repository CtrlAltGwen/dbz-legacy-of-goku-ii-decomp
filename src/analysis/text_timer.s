.syntax unified
.cpu arm7tdmi
.arm
 @ 080000C0
    ldr sp, =0x03007e00
    ldr r4, =0x04000100
    ldr r0, =0x4014
    str r0, [r4, #0x104]
    mov r0, #0x800000
    str r0, [r4]
    add r0, pc, #1
    bx r0
.thumb
    ldr r5, =0x02000000
    ldr r6, =0x03001000
    ldr r0, =0x08693614
    str r0, [r6, #12]
    movs r0, #64
    str r0, [r6, #28]
    adr r0, count_letter
    adds r0, #1
    str r0, [r6, #32]

.macro measure mode, wrap
    movs r0, #\mode
    strb r0, [r6]
    movs r0, #15
    strb r0, [r6, #1]
    movs r0, #80
    str r0, [r6, #4]
    movs r0, #12
    str r0, [r6, #8]
    movs r0, #0
    str r0, [r6, #36]
    adds r0, r6, #0
.if \wrap
    movs r1, #40
    adr r2, sample
    ldr r3, =0x0801fbb3
.else
    adr r1, sample
    ldr r3, =0x0801fae7
.endif
    ldrh r7, [r4]
    bl call_text
    ldrh r0, [r4]
    subs r0, r0, r7
    ldr r1, [r6, #36]
    ldr r2, [r6, #4]
    ldr r3, [r6, #8]
    stmia r5!, {r0-r3}
.endm

.irp mode,0,1,2
    measure \mode, 0
    measure \mode, 1
.endr

.macro measure_width entry, string, count
    adds r0, r6, #0
    adr r1, \string
    movs r2, #\count
    ldr r3, =\entry
    ldrh r7, [r4]
    bl call_text
    ldrh r1, [r4]
    subs r1, r1, r7
    stmia r5!, {r0, r1}
.endm
    measure_width 0x0801fa71, empty, 0
    measure_width 0x0801fa71, sample, 9
    measure_width 0x0801fa97, empty, 0
    measure_width 0x0801fa97, sample, 0
    movs r0, #1
    str r0, [r5]
stop:
    b stop
call_text:
    bx r3

.balign 4
count_letter:
    ldr r3, [r0, #36]
    adds r3, #1
    str r3, [r0, #36]
    bx lr
.balign 4
empty:
    .word 0
sample:
    .asciz "Une ligne\nDeux mots"
.ltorg
