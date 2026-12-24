.syntax unified
.cpu arm7tdmi
.thumb
 @ 08008BC8, 08008E44
.section .init_record,"ax"
.balign 4
    push {r4, r5}
    movs r2, #0
    strb r2, [r0, #1]
    str r2, [r0, #8]
    movs r1, #3
    strb r1, [r0]
    ldr r1, dma3
    ldr r4, roster
    adds r3, r0, #0
    adds r3, #12
    str r4, [r1]
    str r3, [r1, #4]
    movs r3, #42
    strh r3, [r1, #8]
    movs r3, #0x21
    lsls r3, r3, #10
    strh r3, [r1, #10]
    ldr r3, zero
    adds r4, r0, #0
    adds r4, #180
    strh r2, [r3]
    str r3, [r1]
    str r4, [r1, #4]
    movs r4, #25
    strh r4, [r1, #8]
    movs r5, #0x81
    lsls r5, r5, #8
    strh r5, [r1, #10]
    adds r0, #255
    adds r0, #44
    strh r2, [r3]
    str r3, [r1]
    str r0, [r1, #4]
    strh r4, [r1, #8]
    strh r5, [r1, #10]
    pop {r4, r5}
    bx lr
.org 0x8e44 - 0x8bc8
roster: .word 0x0802a868
dma3:   .word 0x040000d4
zero:   .word 0x03003910
